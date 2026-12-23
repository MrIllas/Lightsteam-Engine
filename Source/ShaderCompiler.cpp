#define NOMINMAX
#include "ShaderCompiler.h"
#include "BaseShaders.h"
#include "ShaderFormat.h"
#include <windows.h>
#include <wrl/client.h>
#include <dxcapi.h>
#include <spirv_reflect.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>

namespace
{
	using Microsoft::WRL::ComPtr;

	void Check(HRESULT result, const char* operation)
	{
		if (FAILED(result)) throw std::runtime_error(std::string("Shader compiler: ") + operation + " failed (" + std::to_string(result) + ")");
	}

	// Lightsteam.hlsl is part of the editor. DXC reports every other name as a missing file.
	class Includes : public IDxcIncludeHandler
	{
	public:
		explicit Includes(IDxcUtils* utils) : utils(utils) {}
		HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** result) override
		{
			*result = nullptr;
			if (std::filesystem::path(name).filename() != L"Lightsteam.hlsl") return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
			ComPtr<IDxcBlobEncoding> blob;
			const auto& text = InEngineShaders::library;
			const auto status = utils->CreateBlob(text.data(), UINT32(text.size()), DXC_CP_UTF8, &blob);
			if (SUCCEEDED(status)) *result = blob.Detach();
			return status;
		}
		// The handler lives on the stack for one compilation.
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
		{
			if (id != __uuidof(IUnknown) && id != __uuidof(IDxcIncludeHandler))
			{
				*object = nullptr;
				return E_NOINTERFACE;
			}
			*object = this;
			return S_OK;
		}
		ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
		ULONG STDMETHODCALLTYPE Release() override { return 1; }

	private:
		IDxcUtils* utils;
	};

	std::vector<uint32_t> CompileStage(const std::string& code, const std::string& entry, bool vertex)
	{
		ComPtr<IDxcUtils> utils;
		ComPtr<IDxcCompiler3> compiler;
		Check(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)), "initialization");
		Check(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)), "initialization");
		const std::wstring function(entry.begin(), entry.end());
		const std::wstring block = std::to_wstring(Graphics::materialBlockBinding);
		const wchar_t* arguments[] = {L"-spirv", L"-fspv-target-env=vulkan1.3", L"-HV", L"2021",
			L"-fvk-bind-globals", block.c_str(), L"1", L"-auto-binding-space", L"1", L"-Wno-unknown-pragmas",
			L"-T", vertex ? L"vs_6_0" : L"ps_6_0", L"-E", function.c_str()};
		const DxcBuffer source{code.data(), code.size(), DXC_CP_UTF8};
		Includes includes(utils.Get());
		ComPtr<IDxcResult> result;
		Check(compiler->Compile(&source, arguments, UINT32(std::size(arguments)), &includes, IID_PPV_ARGS(&result)), "compilation");
		HRESULT status = E_FAIL;
		Check(result->GetStatus(&status), "status");
		if (FAILED(status))
		{
			ComPtr<IDxcBlobUtf8> errors;
			result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
			std::string text = errors ? std::string(errors->GetStringPointer(), errors->GetStringLength()) : "";
			while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
			{
				text.pop_back();
			}
			throw std::runtime_error(text.empty() ? "Shader compilation failed without a message" : text);
		}
		ComPtr<IDxcBlob> object;
		Check(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr), "output");
		const auto* words = static_cast<const uint32_t*>(object->GetBufferPointer());
		return {words, words + object->GetBufferSize() / sizeof(uint32_t)};
	}

	struct Reflection
	{
		SpvReflectShaderModule module{};
		explicit Reflection(const std::vector<uint32_t>& code)
		{
			if (spvReflectCreateShaderModule(code.size() * 4, code.data(), &module) != SPV_REFLECT_RESULT_SUCCESS)
			{
				throw std::runtime_error("Cannot read the compiled shader");
			}
		}
		Reflection(const Reflection&) = delete;
		~Reflection() { spvReflectDestroyShaderModule(&module); }
	};

	// DXC numbers textures and samplers separately in each stage and skips unused ones.
	// Give each name one binding so both stages share a descriptor set.
	void AssignBindings(std::vector<uint32_t>& vertex, std::vector<uint32_t>& fragment)
	{
		Reflection stages[] = {Reflection(vertex), Reflection(fragment)};
		std::map<std::string, uint32_t> textures, samplers;
		auto visit = [&](auto action)
		{
			for (auto& stage : stages)
			{
				for (uint32_t i = 0; i < stage.module.descriptor_binding_count; ++i)
				{
					auto& d = stage.module.descriptor_bindings[i];
					if (d.set != 1 || !d.name) continue;
					if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE) action(stage.module, d, textures);
					else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER) action(stage.module, d, samplers);
				}
			}
		};
		visit([](SpvReflectShaderModule&, const SpvReflectDescriptorBinding& d, auto& slots)
		{
			slots.emplace(d.name, 0);
		});
		if (textures.size() > Graphics::maxTextures || samplers.size() > Graphics::maxTextures)
		{
			throw std::runtime_error("A shader can use at most " + std::to_string(Graphics::maxTextures) + " textures");
		}
		uint32_t next = 0;
		for (auto& [name, binding] : textures)
		{
			binding = next++;
		}
		next = Graphics::maxTextures;
		for (auto& [name, binding] : samplers)
		{
			binding = next++;
		}
		visit([](SpvReflectShaderModule& module, const SpvReflectDescriptorBinding& d, auto& slots)
		{
			if (spvReflectChangeDescriptorBindingNumbers(&module, &d, slots.at(d.name), SPV_REFLECT_SET_NUMBER_DONT_CHANGE) != SPV_REFLECT_RESULT_SUCCESS)
			{
				throw std::runtime_error(std::string("Cannot assign a binding to ") + d.name);
			}
		});
		auto copy = [](Reflection& stage, std::vector<uint32_t>& code)
		{
			const auto* words = spvReflectGetCode(&stage.module);
			code.assign(words, words + spvReflectGetCodeSize(&stage.module) / sizeof(uint32_t));
		};
		copy(stages[0], vertex);
		copy(stages[1], fragment);
	}

	void CheckProperties(const CompiledShader& shader)
	{
		using Graphics::FieldType;
		for (auto& property : shader.properties)
		{
			auto uniform = std::ranges::find(shader.program.uniforms, property.name, &Graphics::Uniform::name);
			const bool isUniform = uniform != shader.program.uniforms.end();
			const bool isTexture = std::ranges::contains(shader.program.textures, property.name, &Graphics::TextureField::name);
			const char* expected = nullptr;
			switch (property.type)
			{
				case PropertyType::Texture:
					if (isUniform) expected = "Texture2D";
					break;
				case PropertyType::Color:
				case PropertyType::Vector:
					if (isTexture || (isUniform && (uniform->type < FieldType::Float2 || uniform->type > FieldType::Float4))) expected = "float4";
					break;
				default:
					if (isTexture || (isUniform && uniform->type > FieldType::UInt)) expected = property.type == PropertyType::Int ? "int" : "float";
					break;
			}
			if (expected)
			{
				throw std::runtime_error("property '" + property.name + "' has type " + ShaderValues::TypeName(property.type) +
					". Declare it as " + expected + " in the HLSL code");
			}
		}
	}
}

CompiledShader ShaderCompiler::Compile(const std::string& text, const std::string& path)
{
	auto source = ShaderFormat::Parse(text, path);
	std::string label = path;
	std::ranges::replace(label, '\\', '/');
	const auto code = "#line " + std::to_string(source.codeLine) + " \"" + label + "\"\n" + source.code + "\n";
	Graphics::ProgramCode program;
	program.vertexEntry = source.vertexEntry;
	program.fragmentEntry = source.fragmentEntry;
	program.vertex = CompileStage(code, source.vertexEntry, true);
	program.fragment = CompileStage(code, source.fragmentEntry, false);
	try
	{
		AssignBindings(program.vertex, program.fragment);
		CompiledShader shader{std::move(source.name), std::move(source.properties), source.state, Graphics::Reflect(std::move(program))};
		CheckProperties(shader);
		return shader;
	}
	catch (const std::exception& e)
	{
		throw std::runtime_error(path + ":" + std::to_string(source.codeLine) + ": error: " + e.what());
	}
}
