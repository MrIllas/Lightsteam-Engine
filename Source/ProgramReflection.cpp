#include "GraphicsDepth.h"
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
			Module(const std::vector<uint32_t>& code, const char* stage) : label(std::string(stage) + " shader - ")
			{
				if (code.size() < 6 || code[0] != 0x07230203 || code[1] > 0x10600 || !code[3] || code[4])
					Fail("invalid SPIR-V header");
				for (size_t i = 5; i < code.size();)
				{
					unsigned int words = code[i] >> 16;
					if (!words || words > code.size() - i)
						Fail("invalid SPIR-V instruction length");
					i += words;
				}
				if (spvReflectCreateShaderModule(code.size() * 4, code.data(), &data) != SPV_REFLECT_RESULT_SUCCESS)
				{
					Fail("invalid SPIR-V module");
				}
			}
			Module(const Module&) = delete;
			~Module()
			{
				spvReflectDestroyShaderModule(&data);
			}
			[[noreturn]] void Fail(const std::string& reason) const
			{
				throw std::runtime_error(label + reason);
			}
		};

		std::string Quote(const std::string& name)
		{
			return "'" + name + "'";
		}

		bool CheckModule(const Module& m, const std::string& entry, SpvReflectShaderStageFlagBits stage)
		{
			const SpvReflectShaderModule& d = m.data;
			if (d.entry_point_count != 1 || !d.entry_point_name || entry != d.entry_point_name || d.shader_stage != stage)
			{
				m.Fail("missing entry point " + Quote(entry));
			}
			bool fogBlend = false;
			bool extended = false;
			for (unsigned i = 0; i < d.spec_constant_count; ++i)
			{
				const SpvReflectSpecializationConstant& field = d.spec_constants[i];
				if (field.default_value_size != 4 || !field.name)
					break;
				if (!fogBlend && stage == SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT && field.constant_id == 0x4c53 &&
					std::strcmp(field.name, "LS_FogBlend") == 0)
					fogBlend = true;
				else if (!extended && stage != SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT && field.constant_id == 0x4c54 &&
					std::strcmp(field.name, "LS_ExtendedLighting") == 0)
					extended = true;
				else
					break;
			}
			if (d.spec_constant_count != unsigned(fogBlend) + unsigned(extended) ||
				(d.push_constant_block_count && stage != SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT))
			{
				m.Fail("custom push constants and specialization constants are not supported");
			}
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
			return extended;
		}

		Uniform ReadUniform(const Module& m, const SpvReflectBlockVariable& member)
		{
			const std::string name = member.name ? member.name : "";
			auto unsupported = [&]
			{
				m.Fail("uniform " + Quote(name) + " has an unsupported type. Use float, int, uint, bool, float2, float3, float4 or float4x4");
			};
			if (name.empty() || !member.type_description || member.array.dims_count || member.member_count)
				unsupported();
			const SpvReflectTypeFlags flags = member.type_description->type_flags;
			const SpvReflectNumericTraits& n = member.numeric;
			const bool real = flags & SPV_REFLECT_TYPE_FLAG_FLOAT;
			if (n.scalar.width != 32)
				unsupported();
			if (flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
			{
				if (!real || n.matrix.row_count != 4 || n.matrix.column_count != 4 || n.matrix.stride != 16)
					unsupported();
				return {name, FieldType::Matrix, member.offset};
			}
			if (flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
			{
				if (!real || n.vector.component_count < 2 || n.vector.component_count > 4)
					unsupported();
				return {name, FieldType(uint32_t(FieldType::Float2) + n.vector.component_count - 2), member.offset};
			}
			if (real)
				return {name, FieldType::Float, member.offset};
			if (!(flags & SPV_REFLECT_TYPE_FLAG_INT))
				unsupported();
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
			if (uniforms.empty() || d.block.padded_size > 65536)
				m.Fail("material uniforms exceed the supported size");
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
			std::pair<std::map<std::string, unsigned int>::iterator, bool> itPair = slots.emplace(d.name, d.binding);
			std::map<std::string, unsigned int>::iterator& it = itPair.first;
			bool& inserted = itPair.second;
			if (!inserted && it->second != d.binding)
				m.Fail(it->first + " has a different binding in each stage");
		}

		void ReadDescriptors(const Module& m, Program& program, Slots& textures, Slots& samplers, bool& objectResource, bool rayVertex = false)
		{
			for (uint32_t i = 0; i < m.data.descriptor_binding_count; ++i)
			{
				const SpvReflectDescriptorBinding& d = m.data.descriptor_bindings[i];
				const std::string name = d.name ? d.name : "";
				if (d.count != 1 || d.array.dims_count)
					m.Fail(Quote(name) + " is an array. Texture arrays are not supported");
				if (rayVertex && d.set == 3 && !d.binding && name == "LS_RayOutput" &&
					d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER && !program.raySurface)
				{
					program.raySurface = true;
				}
				else if (d.set == 0 && d.binding != 0)
				{
					const bool clusters = ((d.binding == 1 && name == "LS_ClusterData") || (d.binding == 12 && name == "LS_RayResults")) &&
						d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER;
					const bool viewImage =
						((d.binding == 2 && name == "LS_ShadowAtlas") || (d.binding == 4 && name == "LS_Environment") ||
							(d.binding == 6 && name == "LS_PrimaryProbe") || (d.binding == 7 && name == "LS_SecondaryProbe") ||
							(d.binding == 8 && name == "LS_OpaqueColor") || (d.binding == 9 && name == "LS_OpaqueDepth") ||
							(d.binding == 10 && name == "LS_OcclusionDepth") || (d.binding == 11 && name == "LS_DepthRange")) &&
						d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE && d.image.dim == SpvDim2D && !d.image.arrayed &&
						!d.image.ms && d.type_description && (d.type_description->type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT);
					const bool viewSampler =
						((d.binding == 3 && name == "LS_ShadowSampler") || (d.binding == 5 && name == "LS_EnvironmentSampler")) &&
						d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER;
					if (d.binding == 8)
						program.readsOpaqueColor = true;
					if (d.binding == 9)
						program.readsOpaqueDepth = true;
					if (d.binding == 11)
						program.readsHierarchy = true;
					if (!clusters && !viewImage && !viewSampler)
						m.Fail("unknown engine resource " + Quote(name));
					program.usesView = true;
				}
				else if (d.set == 2 && d.binding != 0)
				{
					const bool atlas = d.binding == 1 && name == "LS_Lightmap" &&
						d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE && d.image.dim == SpvDim2D && !d.image.arrayed &&
						!d.image.ms && d.type_description && (d.type_description->type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT);
					const bool coordinates = d.binding == 2 && name == "LS_BakeCoordinates" &&
						m.data.shader_stage == SPV_REFLECT_SHADER_STAGE_VERTEX_BIT &&
						d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER;
					if (!atlas && !coordinates)
						m.Fail("unknown object resource " + Quote(name));
					objectResource = true;
				}
				else if (d.set == 0 || d.set == 2)
				{
					static_assert(maxInstances == 64 && sizeof(InstanceData) == 256);
					static_assert(irradianceCapacity == 154 && sizeof(IrradianceProbe) == 64);
					static_assert(fogVolumeCount == 4 && sizeof(LocalFog) == 48);
					static_assert(sizeof(ViewData) <= 16384);
					const bool instanced = d.set == 2 && name == "LightsteamInstances";
					const uint64_t objectSize = instanced ? maxInstances * sizeof(InstanceData) : sizeof(ObjectData);
					const uint64_t expected = d.set ? objectSize : sizeof(ViewData);
					if (d.binding || d.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER || d.block.padded_size != expected)
					{
						m.Fail(Quote(name) + " does not match the engine data. Include Lightsteam.hlsl instead of declaring it");
					}
					if (d.set == 2)
					{
						if (program.usesObject && program.instanced != instanced)
							m.Fail("inconsistent instance data between stages");
						program.usesObject = true;
						program.instanced = instanced;
					}
					else
						program.usesView = true;
				}
				else if (d.set != 1)
					m.Fail(Quote(name) + " uses an unsupported descriptor set");
				else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
				{
					if (d.image.dim != SpvDim2D || d.image.arrayed || d.image.ms)
						m.Fail(Quote(name) + " must be a Texture2D");
					if (!d.type_description || !(d.type_description->type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT))
					{
						m.Fail(Quote(name) + " must sample floating-point values. Use Texture2D<float4> for normalized or sRGB textures");
					}
					AddSlot(m, textures, d);
				}
				else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER)
					AddSlot(m, samplers, d);
				else if (d.binding == materialBlockBinding)
					ReadMaterialBlock(m, d, program);
				else
					m.Fail(Quote(name) + " is not supported. Use plain uniforms, Texture2D and SamplerState");
			}
		}

		void ReadTextures(Program& program, const Slots& textures, const Slots& samplers)
		{
			if (textures.size() > maxTextures)
				throw std::runtime_error("A shader can use at most " + std::to_string(maxTextures) + " textures");
			for (const std::pair<const std::string, unsigned int>& nameEntry : textures)
			{
				const std::string& name = nameEntry.first;
				const unsigned int& binding = nameEntry.second;
				program.textures.push_back({name, binding});
			}
			std::ranges::sort(program.textures, {}, &TextureField::binding);
			for (const std::pair<const std::string, unsigned int>& nameEntry : samplers)
			{
				const std::string& name = nameEntry.first;
				const unsigned int& binding = nameEntry.second;
				std::vector<Graphics::TextureField>::iterator owner = std::ranges::find_if(program.textures, [&](const TextureField& t)
				{
					return name == "sampler" + t.name || name == "sampler_" + t.name;
				});
				if (owner == program.textures.end())
				{
					throw std::runtime_error("Name the SamplerState " + Quote(name) +
						" after a texture that the shader samples, for example 'sampler_albedo' for 'albedo'");
				}
				if (owner->sampler != unused)
					throw std::runtime_error("Texture " + Quote(owner->name) + " has two samplers");
				owner->sampler = binding;
			}
			std::map<uint32_t, bool> bindings;
			for (Graphics::TextureField& field : program.textures)
			{
				const bool repeated =
					!bindings.emplace(field.binding, true).second || (field.sampler != unused && !bindings.emplace(field.sampler, true).second);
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
				const SpvReflectInterfaceVariable& v = *variables[i];
				if (v.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN)
					continue;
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
			for (std::pair<const unsigned int, Graphics::StageField>& locationEntry :
				ReadInterface(m, m.data.input_variables, m.data.input_variable_count))
			{
				const unsigned int& location = locationEntry.first;
				Graphics::StageField& field = locationEntry.second;
				const char* names[] = {"POSITION", "NORMAL", "TEXCOORD", "TANGENT", "COLOR", "TEXCOORD1", "PREVIOUSPOSITION"};
				static_assert(std::size(names) == std::tuple_size_v<decltype(program.inputs)>);
				size_t index = 0;
				while (index < std::size(names) && field.semantic != names[index] &&
					(index == 5 || field.semantic != std::string(names[index]) + "0"))
				{
					++index;
				}
				if (index == std::size(names))
				{
					m.Fail("input " + Quote(field.semantic) +
						" is not available. Meshes supply POSITION, NORMAL, TEXCOORD0, TANGENT, COLOR0 and TEXCOORD1");
				}
				if (field.format != SPV_REFLECT_FORMAT_R32_SFLOAT && field.format != SPV_REFLECT_FORMAT_R32G32_SFLOAT &&
					field.format != SPV_REFLECT_FORMAT_R32G32B32_SFLOAT && field.format != SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT)
				{
					m.Fail("input " + Quote(field.semantic) + " must use float components");
				}
				if (program.inputs[index] != unused)
					m.Fail("input " + Quote(field.semantic) + " is declared twice");
				program.inputs[index] = location;
			}
		}

		void CheckStages(const Module& vertex, const Module& fragment, bool depthOnly)
		{
			const std::map<unsigned int, Graphics::StageField> outputs =
				ReadInterface(vertex, vertex.data.output_variables, vertex.data.output_variable_count);
			for (std::pair<const unsigned int, Graphics::StageField>& locationEntry :
				ReadInterface(fragment, fragment.data.input_variables, fragment.data.input_variable_count))
			{
				const unsigned int& location = locationEntry.first;
				Graphics::StageField& field = locationEntry.second;
				std::map<unsigned int, Graphics::StageField>::const_iterator it = outputs.find(location);
				if (it == outputs.end() || it->second.format != field.format || it->second.semantic != field.semantic)
				{
					fragment.Fail("input " + Quote(field.semantic) + " does not match a vertex output. Use the same struct in both functions");
				}
			}
			const std::map<unsigned int, Graphics::StageField> colors =
				ReadInterface(fragment, fragment.data.output_variables, fragment.data.output_variable_count);
			if (depthOnly)
			{
				if (!colors.empty())
				{
					fragment.Fail(
						"depth and shadow passes have no color target. Remove SV_Target and use void with clip, or return a float with SV_Depth");
				}
				return;
			}
			if (colors.size() != 1 || !colors.contains(0) || colors.at(0).format != SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT)
			{
				fragment.Fail("return one float4 color with the SV_Target semantic");
			}
		}
	}

	static Program ReflectGraphics(ProgramCode code, bool depthOnly, bool raySurface = false)
	{
		Program program;
		static_cast<ProgramCode&>(program) = std::move(code);
		const Module vertex(program.vertex, "Vertex"), fragment(program.fragment, "Fragment");
		CheckModule(vertex, program.vertexEntry, SPV_REFLECT_SHADER_STAGE_VERTEX_BIT);
		program.specializesLighting = CheckModule(fragment, program.fragmentEntry, SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT);
		Slots textures, samplers;
		bool objectResource = false;
		ReadDescriptors(vertex, program, textures, samplers, objectResource, raySurface);
		if (raySurface && !program.raySurface)
			vertex.Fail("missing generated ray vertex stream");
		ReadDescriptors(fragment, program, textures, samplers, objectResource);
		if (objectResource && !program.usesObject)
			vertex.Fail("baked lighting resources require engine object data. Use the lighting helpers");
		ReadTextures(program, textures, samplers);
		ReadInputs(vertex, program);
		CheckStages(vertex, fragment, depthOnly);
		return program;
	}

	Program Reflect(ProgramCode code)
	{
		return ReflectGraphics(std::move(code), false);
	}

	Program ReflectRaySurface(ProgramCode code)
	{
		Graphics::Program program = ReflectGraphics(std::move(code), false, true);
		if (program.vertexEntry != "LS_RayVertex" || program.fragmentEntry != "LS_RayFragment" || program.instanced ||
			program.inputs[6] != unused)
			throw std::runtime_error("Invalid ray surface program");
		return program;
	}

	Program ReflectDepth(ProgramCode code)
	{
		return ReflectGraphics(std::move(code), true);
	}

	Program ReflectGenerator(std::vector<uint32_t> code)
	{
		const Module module(code, "Compute");
		CheckModule(module, "LS_Generate", SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT);
		const SpvReflectShaderModule& data = module.data;
		const SpvReflectEntryPoint::LocalSize& group = data.entry_points[0].local_size;
		if (group.x != 8 || group.y != 8 || group.z != 1)
		{
			module.Fail("texture generators require an 8 by 8 workgroup");
		}
		if (data.push_constant_block_count != 1)
			module.Fail("expected the generated dispatch parameters");
		const SpvReflectBlockVariable& block = data.push_constant_blocks[0];
		if (block.offset || block.size != 16 || block.member_count != 3 || block.members[0].offset || block.members[1].offset != 8 ||
			block.members[2].offset != 12)
		{
			module.Fail("invalid dispatch parameter layout");
		}
		if (data.descriptor_binding_count != 1)
		{
			module.Fail("texture generators cannot use extra uniforms, textures or buffers");
		}
		const SpvReflectDescriptorBinding& target = data.descriptor_bindings[0];
		if (!target.name || std::strcmp(target.name, "LS_Output") || target.set || target.binding ||
			target.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE || target.count != 1 || target.array.dims_count ||
			target.image.dim != SpvDim2D || target.image.arrayed || target.image.ms || target.image.image_format != SpvImageFormatRgba8)
		{
			module.Fail("expected a single RGBA8 output texture");
		}
		Program program;
		program.generator = std::move(code);
		return program;
	}
}
