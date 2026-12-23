#include "Graphics.h"
#include <spirv_reflect.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

namespace Graphics
{
	namespace
	{
		struct Module
		{
			SpvReflectShaderModule data{};
			std::string label;
			Module(const std::vector<uint32_t>& code, bool vertex) : label(vertex ? "Vertex shader - " : "Fragment shader - ")
			{
				if (code.size() < 6 || code[0] != 0x07230203 || code[1] > 0x10600 || !code[3] || code[4]) Fail("invalid SPIR-V header");
				for (size_t i = 5; i < code.size();)
				{
					auto words = code[i] >> 16;
					if (!words || words > code.size() - i) Fail("invalid SPIR-V instruction length");
					i += words;
				}
				if (spvReflectCreateShaderModule(code.size() * 4, code.data(), &data) != SPV_REFLECT_RESULT_SUCCESS)
				{
					Fail("invalid SPIR-V module");
				}
			}
			Module(const Module&) = delete;
			~Module() { spvReflectDestroyShaderModule(&data); }
			[[noreturn]] void Fail(const std::string& reason) const { throw std::runtime_error(label + reason); }
		};

		std::string Quote(const std::string& name)
		{
			return "'" + name + "'";
		}

		void CheckModule(const Module& m, const std::string& entry, bool vertex)
		{
			const auto& d = m.data;
			if (d.entry_point_count != 1 || !d.entry_point_name || entry != d.entry_point_name ||
				d.shader_stage != (vertex ? SPV_REFLECT_SHADER_STAGE_VERTEX_BIT : SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT))
			{
				m.Fail("missing entry point " + Quote(entry));
			}
			if (d.push_constant_block_count || d.spec_constant_count) m.Fail("push constants and specialization constants are not supported");
			for (uint32_t i = 0; i < d.capability_count; ++i)
			{
				switch (d.capabilities[i].value)
				{
					case SpvCapabilityShader:
					case SpvCapabilityMatrix:
					case SpvCapabilityImageQuery:
					case SpvCapabilityDerivativeControl:
					case SpvCapabilityDemoteToHelperInvocation:
						break;
					case SpvCapabilityFloat64:
						m.Fail("double precision is not supported");
					default:
						m.Fail("unsupported shader feature (SPIR-V capability " + std::to_string(d.capabilities[i].value) + ")");
				}
			}
		}

		Uniform ReadUniform(const Module& m, const SpvReflectBlockVariable& member)
		{
			const std::string name = member.name ? member.name : "";
			auto unsupported = [&]
			{
				m.Fail("uniform " + Quote(name) + " has an unsupported type. Use float, int, uint, bool, float2, float3, float4 or float4x4");
			};
			if (name.empty() || !member.type_description || member.array.dims_count || member.member_count) unsupported();
			const auto flags = member.type_description->type_flags;
			const auto& n = member.numeric;
			const bool real = flags & SPV_REFLECT_TYPE_FLAG_FLOAT;
			if (n.scalar.width != 32) unsupported();
			if (flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
			{
				if (!real || n.matrix.row_count != 4 || n.matrix.column_count != 4 || n.matrix.stride != 16) unsupported();
				return {name, FieldType::Matrix, member.offset};
			}
			if (flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
			{
				if (!real || n.vector.component_count < 2 || n.vector.component_count > 4) unsupported();
				return {name, FieldType(uint32_t(FieldType::Float2) + n.vector.component_count - 2), member.offset};
			}
			if (real) return {name, FieldType::Float, member.offset};
			if (!(flags & SPV_REFLECT_TYPE_FLAG_INT)) unsupported();
			return {name, n.scalar.signedness ? FieldType::Int : FieldType::UInt, member.offset};
		}

		bool SameUniforms(const std::vector<Uniform>& a, const std::vector<Uniform>& b)
		{
			return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Uniform& x, const Uniform& y)
			{
				return x.name == y.name && x.type == y.type && x.offset == y.offset;
			});
		}

		void ReadMaterialBlock(const Module& m, const SpvReflectDescriptorBinding& d, Program& program)
		{
			if (d.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER || d.count != 1)
			{
				m.Fail(Quote(d.name ? d.name : "") + " is not supported. Declare material uniforms outside a cbuffer");
			}
			std::vector<Uniform> uniforms;
			for (uint32_t i = 0; i < d.block.member_count; ++i)
			{
				uniforms.push_back(ReadUniform(m, d.block.members[i]));
			}
			if (uniforms.empty() || d.block.padded_size > 65536) m.Fail("material uniforms exceed the supported size");
			if (program.blockSize && (program.blockSize != d.block.padded_size || !SameUniforms(program.uniforms, uniforms)))
			{
				m.Fail("material uniforms differ between the two stages");
			}
			program.blockSize = d.block.padded_size;
			program.uniforms = std::move(uniforms);
		}

		using Slots = std::map<std::string, uint32_t>;

		void AddSlot(const Module& m, Slots& slots, const SpvReflectDescriptorBinding& d)
		{
			auto [it, inserted] = slots.emplace(d.name, d.binding);
			if (!inserted && it->second != d.binding) m.Fail(it->first + " has a different binding in each stage");
		}

		void ReadDescriptors(const Module& m, Program& program, Slots& textures, Slots& samplers)
		{
			for (uint32_t i = 0; i < m.data.descriptor_binding_count; ++i)
			{
				const auto& d = m.data.descriptor_bindings[i];
				const std::string name = d.name ? d.name : "";
				if (d.count != 1 || d.array.dims_count) m.Fail(Quote(name) + " is an array. Texture arrays are not supported");
				if (d.set == 0 || d.set == 2)
				{
					const auto expected = d.set ? sizeof(ObjectData) : sizeof(ViewData);
					if (d.binding || d.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER || d.block.padded_size != expected)
					{
						m.Fail(Quote(name) + " does not match the engine data. Include Lightsteam.hlsl instead of declaring it");
					}
					(d.set ? program.usesObject : program.usesView) = true;
				}
				else if (d.set != 1) m.Fail(Quote(name) + " uses an unsupported descriptor set");
				else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
				{
					if (d.image.dim != SpvDim2D || d.image.arrayed || d.image.ms) m.Fail(Quote(name) + " must be a Texture2D");
					AddSlot(m, textures, d);
				}
				else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER) AddSlot(m, samplers, d);
				else if (d.binding == materialBlockBinding) ReadMaterialBlock(m, d, program);
				else m.Fail(Quote(name) + " is not supported. Use plain uniforms, Texture2D and SamplerState");
			}
		}

		void ReadTextures(Program& program, const Slots& textures, const Slots& samplers)
		{
			if (textures.size() > maxTextures) throw std::runtime_error("A shader can use at most " + std::to_string(maxTextures) + " textures");
			for (auto& [name, binding] : textures)
			{
				program.textures.push_back({name, binding});
			}
			std::ranges::sort(program.textures, {}, &TextureField::binding);
			for (auto& [name, binding] : samplers)
			{
				auto owner = std::ranges::find_if(program.textures, [&](const TextureField& t)
				{
					return name == "sampler" + t.name || name == "sampler_" + t.name;
				});
				if (owner == program.textures.end())
				{
					throw std::runtime_error("Name the SamplerState " + Quote(name) + " after a texture that the shader samples, for example 'sampler_albedo' for 'albedo'");
				}
				if (owner->sampler != unused) throw std::runtime_error("Texture " + Quote(owner->name) + " has two samplers");
				owner->sampler = binding;
			}
			std::map<uint32_t, bool> bindings;
			for (auto& field : program.textures)
			{
				const bool repeated = !bindings.emplace(field.binding, true).second || (field.sampler != unused && !bindings.emplace(field.sampler, true).second);
				if (repeated || field.binding >= materialBlockBinding || (field.sampler != unused && field.sampler >= materialBlockBinding))
				{
					throw std::runtime_error("Invalid texture binding for " + Quote(field.name));
				}
			}
		}

		struct StageField
		{
			std::string semantic;
			SpvReflectFormat format;
		};
		using Interface = std::map<uint32_t, StageField>;

		// DXC names stage variables after their semantics, for example in.var.TEXCOORD0.
		Interface ReadInterface(const Module& m, SpvReflectInterfaceVariable** variables, uint32_t count)
		{
			Interface fields;
			for (uint32_t i = 0; i < count; ++i)
			{
				const auto& v = *variables[i];
				if (v.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) continue;
				std::string semantic = v.name ? v.name : "";
				semantic = semantic.substr(semantic.rfind('.') + 1);
				if (v.array.dims_count || v.member_count || v.numeric.matrix.column_count || v.location >= 32 ||
					(v.component && v.component != UINT32_MAX) || v.numeric.scalar.width != 32 ||
					!fields.emplace(v.location, StageField{semantic, v.format}).second)
				{
					m.Fail("unsupported stage variable " + Quote(semantic));
				}
			}
			return fields;
		}

		void ReadInputs(const Module& m, Program& program)
		{
			for (auto& [location, field] : ReadInterface(m, m.data.input_variables, m.data.input_variable_count))
			{
				const char* names[] = {"POSITION", "NORMAL", "TEXCOORD"};
				size_t index = 0;
				while (index < 3 && field.semantic != names[index] && field.semantic != std::string(names[index]) + "0")
				{
					++index;
				}
				if (index == 3) m.Fail("input " + Quote(field.semantic) + " is not available. Meshes supply POSITION, NORMAL and TEXCOORD0");
				if (field.format != SPV_REFLECT_FORMAT_R32_SFLOAT && field.format != SPV_REFLECT_FORMAT_R32G32_SFLOAT &&
					field.format != SPV_REFLECT_FORMAT_R32G32B32_SFLOAT && field.format != SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT)
				{
					m.Fail("input " + Quote(field.semantic) + " must use float components");
				}
				if (program.inputs[index] != unused) m.Fail("input " + Quote(field.semantic) + " is declared twice");
				program.inputs[index] = location;
			}
		}

		void CheckStages(const Module& vertex, const Module& fragment)
		{
			const auto outputs = ReadInterface(vertex, vertex.data.output_variables, vertex.data.output_variable_count);
			for (auto& [location, field] : ReadInterface(fragment, fragment.data.input_variables, fragment.data.input_variable_count))
			{
				auto it = outputs.find(location);
				if (it == outputs.end() || it->second.format != field.format || it->second.semantic != field.semantic)
				{
					fragment.Fail("input " + Quote(field.semantic) + " does not match a vertex output. Use the same struct in both functions");
				}
			}
			const auto colors = ReadInterface(fragment, fragment.data.output_variables, fragment.data.output_variable_count);
			if (colors.size() != 1 || !colors.contains(0) || colors.at(0).format != SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT)
			{
				fragment.Fail("return one float4 color with the SV_Target semantic");
			}
		}
	}

	Program Reflect(ProgramCode code)
	{
		Program program;
		static_cast<ProgramCode&>(program) = std::move(code);
		const Module vertex(program.vertex, true), fragment(program.fragment, false);
		CheckModule(vertex, program.vertexEntry, true);
		CheckModule(fragment, program.fragmentEntry, false);
		Slots textures, samplers;
		ReadDescriptors(vertex, program, textures, samplers);
		ReadDescriptors(fragment, program, textures, samplers);
		ReadTextures(program, textures, samplers);
		ReadInputs(vertex, program);
		CheckStages(vertex, fragment);
		return program;
	}
}
