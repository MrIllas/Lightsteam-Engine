#define NOMINMAX
#include "ShaderCompiler.h"
#include "RenderingPackage.h"
#include "GameConfig.h"
#include "GraphicsDepth.h"
#include "ShaderFormat.h"
#include "ShaderManager.h"
#include "ShaderProblem.h"
#include "ProjectCatalog.h"
#include <windows.h>
#include <wrl/client.h>
#include <dxcapi.h>
#include <spirv_reflect.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace
{
	using Microsoft::WRL::ComPtr;

	constexpr size_t maxBuiltinBytes = 8 * 1024 * 1024;

	// Detect accidental corruption before passing the local cache to SPIR-V reflection.
	uint32_t Checksum(std::string_view bytes)
	{
		uint32_t hash = 2166136261u;
		for (unsigned char byte : bytes)
		{
			hash = (hash ^ byte) * 16777619u;
		}
		return hash;
	}

	std::optional<CompiledShader> ReadBuiltin(const std::filesystem::path& file, const std::string& source, const std::string& name)
	{
		std::ifstream input(file, std::ios::binary | std::ios::ate);
		if (!input)
			return {};
		const std::streamoff size = input.tellg();
		if (size <= std::streamoff(sizeof(uint32_t)) || size > std::streamoff(maxBuiltinBytes))
			return {};
		input.seekg(0);
		uint32_t checksum = 0;
		std::string bytes(size_t(size) - sizeof(checksum), '\0');
		if (!input.read(bytes.data(), std::streamsize(bytes.size())) || !input.read(reinterpret_cast<char*>(&checksum), sizeof(checksum)) ||
			checksum != Checksum(bytes))
		{
			return {};
		}
		std::optional<CompiledShader> cached = Shader::DecodeCache(bytes, source, name);
		if (!cached || cached->name != name || !cached->includes.empty() || !cached->program.generator.empty())
			return {};
		return cached;
	}

	void Check(HRESULT result, const char* operation)
	{
		if (FAILED(result))
			throw std::runtime_error(std::string("Shader compiler: ") + operation + " failed (" + std::to_string(result) + ")");
	}

	// DXC handles conditional includes and resolves nested names. Only the engine library
	// and readable shader includes in the project are available to the compiler.
	class Includes : public IDxcIncludeHandler
	{
	public:
		Includes(IDxcUtils* utils, const std::string& path, CompiledShader& shader, const Shader::IncludeAccess& canRead)
			: utils(utils), directory(Projects::FromUtf8(path).parent_path()), shader(shader), canRead(canRead)
		{
		}
		HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** result) override
		{
			*result = nullptr;
			try
			{
				const std::filesystem::path file(name);
				if (file.has_root_path())
					throw std::runtime_error("Shader includes must use relative paths");
				if (++count > 128)
					throw std::runtime_error("Too many shader includes. Check for an include cycle");
				std::string include = Projects::Utf8(file.lexically_normal());
				std::ranges::replace(include, '\\', '/');
				const std::string* text = RenderingPackage::Include(include);
				if (!text)
				{
					std::string key = Projects::Utf8((directory / file).lexically_normal());
					// Dependency keys use the same separator as the Library access checks.
					std::ranges::replace(key, '\\', '/');
					std::map<std::string, std::string>::iterator it = shader.includes.find(key);
					if (it == shader.includes.end())
					{
						unresolved = key;
						it = shader.includes.emplace(key, Shader::ReadInclude(key, canRead)).first;
						unresolved.clear();
					}
					text = &it->second;
				}
				ComPtr<IDxcBlobEncoding> blob;
				const long status = utils->CreateBlob(text->data(), UINT32(text->size()), DXC_CP_UTF8, &blob);
				if (SUCCEEDED(status))
					*result = blob.Detach();
				return status;
			}
			catch (const std::exception& e)
			{
				problem = e.what();
				return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
			}
		}
		std::string problem;
		std::string unresolved;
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
		ULONG STDMETHODCALLTYPE AddRef() override
		{
			return 1;
		}
		ULONG STDMETHODCALLTYPE Release() override
		{
			return 1;
		}

	private:
		IDxcUtils* utils;
		std::filesystem::path directory;
		CompiledShader& shader;
		const Shader::IncludeAccess& canRead;
		unsigned count = 0;
	};

	// A bad entry name or signature is diagnosed at the generated call site.
	// Point that call back to the pragma the author can edit.
	void AppendStages(std::string& code, const ShaderSource& source, const std::string& label, bool rays)
	{
		constexpr const char* generated = "#line 1 \"Lightsteam.generated\"\n";
		code += generated;
		std::string stages;
		if (!source.generatorEntry.empty())
		{
			code += "#define LS_GENERATOR " + source.generatorEntry + "\n";
			stages = RenderingPackage::Read("Internal/GeneratorStage.hlsl");
		}
		else if (source.meshLine)
		{
			code += "#define LS_MESH_VERTEX " + source.vertexEntry + "\n";
			code += "#define LS_MESH_FRAGMENT " + source.fragmentEntry + "\n";
			stages = RenderingPackage::Read("Internal/MeshStages.hlsl");
		}
		else
		{
			code += "#define LS_SURFACE " + source.surfaceEntry + "\n";
			if (!source.deformEntry.empty())
				code += "#define LS_DEFORM " + source.deformEntry + "\n";
			stages = RenderingPackage::Read("Internal/SurfaceStages.hlsl");
		}
		if (rays)
		{
			stages += "\n#if LS_PASS == 6\n";
			if (!source.raySurfaceEntry.empty())
				stages += "#define LS_RAY_SURFACE " + source.raySurfaceEntry + "\n";
			stages += RenderingPackage::Read("Internal/RaySurface.hlsl");
			stages += "\n#endif\n";
		}
		std::istringstream lines(stages);
		std::string line;
		while (std::getline(lines, line))
		{
			int pragma = 0;
			if (line.contains("LS_SURFACE("))
				pragma = source.surfaceLine;
			else if (line.contains("LS_MESH_VERTEX("))
				pragma = source.vertexLine;
			else if (line.contains("LS_MESH_FRAGMENT("))
				pragma = source.fragmentLine;
			else if (line.contains("LS_RAY_SURFACE("))
				pragma = source.raySurfaceLine;
			else if (line.contains("LS_DEFORM("))
				pragma = source.deformLine;
			else if (line.contains("LS_GENERATOR("))
				pragma = source.generatorLine;
			if (pragma)
				code += "#line " + std::to_string(pragma) + " \"" + label + "\"\n";
			code += line + '\n';
			if (pragma)
				code += generated;
		}
	}

	ShaderProblem CompilationProblem(const CompiledShader& shader, const std::string& message)
	{
		// A valid include can also introduce a resource layout rejected during reflection.
		ShaderProblem problem(message);
		for (const std::pair<const std::string, std::string>& fileEntry : shader.includes)
		{
			const std::string& file = fileEntry.first;
			problem.includes.push_back(file);
		}
		return problem;
	}

	std::vector<uint32_t> CompileStage(const std::string& code, const std::string& entry, const wchar_t* profile, const std::string& path,
		CompiledShader& shader, const Shader::IncludeAccess& canRead)
	{
		ComPtr<IDxcUtils> utils;
		ComPtr<IDxcCompiler3> compiler;
		Check(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)), "initialization");
		Check(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)), "initialization");
		const std::wstring function(entry.begin(), entry.end());
		const std::wstring block = std::to_wstring(Graphics::materialBlockBinding);
		const wchar_t* arguments[] = {L"-spirv", L"-fspv-target-env=vulkan1.3", L"-HV", L"2021", L"-fvk-bind-globals", block.c_str(), L"1",
			L"-auto-binding-space", L"1", L"-Wno-unknown-pragmas", L"-T", profile, L"-E", function.c_str()};
		const DxcBuffer source{code.data(), code.size(), DXC_CP_UTF8};
		Includes includes(utils.Get(), path, shader, canRead);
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
			if (!includes.problem.empty())
				text += "\n" + includes.problem;
			ShaderProblem problem = CompilationProblem(shader, text.empty() ? "Shader compilation failed without a message" : text);
			if (!includes.unresolved.empty())
				problem.includes.push_back(includes.unresolved);
			throw problem;
		}
		ComPtr<IDxcBlob> object;
		Check(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr), "output");
		const unsigned int* words = static_cast<const uint32_t*>(object->GetBufferPointer());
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
		~Reflection()
		{
			spvReflectDestroyShaderModule(&module);
		}
	};

	// DXC numbers textures and samplers separately in each stage and skips unused ones.
	// Give each name one binding so both stages share a descriptor set.
	void AssignBindings(std::vector<uint32_t>& vertex, std::vector<uint32_t>& fragment)
	{
		Reflection stages[] = {Reflection(vertex), Reflection(fragment)};
		std::map<std::string, uint32_t> textures, samplers;
		auto visit = [&]<class Action>(Action action)
		{
			for (Reflection& stage : stages)
			{
				for (uint32_t i = 0; i < stage.module.descriptor_binding_count; ++i)
				{
					SpvReflectDescriptorBinding& d = stage.module.descriptor_bindings[i];
					if (d.set != 1 || !d.name)
						continue;
					if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
						action(stage.module, d, textures);
					else if (d.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER)
						action(stage.module, d, samplers);
				}
			}
		};
		visit([](SpvReflectShaderModule&, const SpvReflectDescriptorBinding& d, std::map<std::string, unsigned int>& slots)
		{
			slots.emplace(d.name, 0);
		});
		if (textures.size() > Graphics::maxTextures || samplers.size() > Graphics::maxTextures)
		{
			throw std::runtime_error("A shader can use at most " + std::to_string(Graphics::maxTextures) + " textures");
		}
		uint32_t next = 0;
		for (std::pair<const std::string, unsigned int>& nameEntry : textures)
		{
			unsigned int& binding = nameEntry.second;
			binding = next++;
		}
		next = Graphics::maxTextures;
		for (std::pair<const std::string, unsigned int>& nameEntry : samplers)
		{
			unsigned int& binding = nameEntry.second;
			binding = next++;
		}
		visit([](SpvReflectShaderModule& module, const SpvReflectDescriptorBinding& d, std::map<std::string, unsigned int>& slots)
		{
			if (spvReflectChangeDescriptorBindingNumbers(&module, &d, slots.at(d.name), SPV_REFLECT_SET_NUMBER_DONT_CHANGE) !=
				SPV_REFLECT_RESULT_SUCCESS)
			{
				throw std::runtime_error(std::string("Cannot assign a binding to ") + d.name);
			}
		});
		auto copy = [](Reflection& stage, std::vector<uint32_t>& code)
		{
			const unsigned int* words = spvReflectGetCode(&stage.module);
			code.assign(words, words + spvReflectGetCodeSize(&stage.module) / sizeof(uint32_t));
		};
		copy(stages[0], vertex);
		copy(stages[1], fragment);
	}

	void CheckProperties(const std::vector<ShaderProperty>& properties, const Graphics::Program& program)
	{
		using Graphics::FieldType;
		for (const ShaderProperty& property : properties)
		{
			std::vector<Graphics::Uniform>::const_iterator uniform =
				std::ranges::find(program.uniforms, property.name, &Graphics::Uniform::name);
			const bool isUniform = uniform != program.uniforms.end();
			const bool isTexture = std::ranges::contains(program.textures, property.name, &Graphics::TextureField::name);
			const char* expected = nullptr;
			switch (property.type)
			{
				case PropertyType::Texture:
					if (isUniform)
						expected = "Texture2D";
					break;
				case PropertyType::Color:
				case PropertyType::Vector:
					if (isTexture || (isUniform && (uniform->type < FieldType::Float2 || uniform->type > FieldType::Float4)))
						expected = "float4";
					break;
				default:
					if (isTexture || (isUniform && uniform->type > FieldType::UInt))
						expected = property.type == PropertyType::Int ? "int" : "float";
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

static CompiledShader CompileCached(
	const std::string& source, const std::string& path, std::optional<GraphicsPipeline> target, const Shader::IncludeAccess& canRead = {})
{
	// Only registered built-ins can select a file in the shared editor cache.
	for (const ShaderManager::Builtin& builtin : ShaderManager::Builtins())
	{
		if (path != builtin.name || source != builtin.Source())
			continue;
		std::unique_ptr<char, decltype(&SDL_free)> root(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
		if (!root)
			return ShaderCompiler::Compile(source, path, target);
		std::string name = path;
		std::ranges::replace(name, '/', '-');
		if (target)
			name += std::string(".") + GraphicsPipelineName(*target);
		const std::filesystem::path file = Projects::FromUtf8(root.get()) / "Shaders" / (name + ".lssbin");
		return ShaderCompiler::CompileBuiltin(source, path, file, target);
	}
	// Editor-owned programs are shared by all preview views. User shaders must
	// resolve pipeline conditionals exactly as they will in the selected player.
	if (!target)
		target = ProjectGraphicsPipeline();
	return ShaderCompiler::Compile(source, path, target, canRead);
}

CompiledShader ShaderCompiler::CompileEditor(const std::string& source, const std::string& path)
{
	return CompileCached(source, path, {});
}

CompiledShader ShaderCompiler::CompileForPlayer(
	const std::string& source, const std::string& path, GraphicsPipeline pipeline, const Shader::IncludeAccess& canRead)
{
	return CompileCached(source, path, pipeline, canRead);
}

CompiledShader ShaderCompiler::CompileBuiltin(
	const std::string& source, const std::string& name, const std::filesystem::path& file, std::optional<GraphicsPipeline> target)
{
	const std::string key = target ? std::string(GraphicsPipelineName(*target)) + "\n" + source : source;
	if (std::optional<CompiledShader> cached = ReadBuiltin(file, key, name))
		return std::move(*cached);

	CompiledShader shader = Compile(source, name, target);
	if (shader.name != name || !shader.includes.empty() || !shader.program.generator.empty())
	{
		throw std::runtime_error("Invalid built-in shader " + name);
	}
	try
	{
		std::string bytes = Shader::Encode(shader, key, name);
		const uint32_t checksum = Checksum(bytes);
		bytes.append(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
		if (bytes.size() <= maxBuiltinBytes)
			GameFiles::Replace(file, bytes);
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "Saving shader cache for %s failed. %s\n", name.c_str(), e.what());
	}
	return shader;
}

CompiledShader ShaderCompiler::Compile(
	const std::string& text, const std::string& path, std::optional<GraphicsPipeline> target, const Shader::IncludeAccess& canRead)
{
	ShaderSource source = ShaderFormat::Parse(text, path);
	std::string label = path;
	std::ranges::replace(label, '\\', '/');
	CompiledShader shader;
	shader.name = std::move(source.name);
	if (shader.name == Shader::shadow && path != Shader::shadow)
		throw std::runtime_error(path + ":1: error: Lightsteam/Shadow is reserved for the built-in depth pass");
	if (ShaderManager::IsPrivatePass(shader.name) && path != shader.name)
		throw std::runtime_error(path + ":1: error: " + shader.name + " is reserved for a private rendering pass");
	shader.properties = std::move(source.properties);
	shader.features = source.features;
	shader.state = source.state;
	shader.boundsPadding = source.boundsPadding.value_or(source.deformEntry.empty() && !source.meshLine ? 0.f : -1.f);
	std::string code;
	if (target)
	{
		switch (*target)
		{
			case GraphicsPipeline::Rasterized:
				code = RenderingPackage::Read("Rasterized/Pipeline.hlsl");
				break;
			case GraphicsPipeline::RayTracing:
				code = RenderingPackage::Read("RayTracing/Pipeline.hlsl");
				break;
			case GraphicsPipeline::Polyx:
				code = RenderingPackage::Read("Polyx/Pipeline.hlsl");
				break;
		}
	}
	if (source.extended)
		code += "#define LIGHTSTEAM_EXTENDED\n";
	code += "#line " + std::to_string(source.codeLine) + " \"" + label + "\"\n" + source.code + "\n";
	const bool generated = !source.surfaceEntry.empty() || source.meshLine;
	const bool raySurface = (!target || *target == GraphicsPipeline::RayTracing) &&
		(source.meshLine || !source.deformEntry.empty() || !source.raySurfaceEntry.empty());
	if (generated || !source.generatorEntry.empty())
		AppendStages(code, source, label, raySurface);
	if (!source.generatorEntry.empty())
	{
		std::vector<unsigned int> spirv = CompileStage(code, "LS_Generate", L"cs_6_0", path, shader, canRead);
		try
		{
			shader.program = Graphics::ReflectGenerator(std::move(spirv));
		}
		catch (const std::exception& e)
		{
			throw CompilationProblem(shader, path + ":" + std::to_string(source.codeLine) + ": error: " + e.what());
		}
		return shader;
	}
	auto stage = [&](int pass)
	{
		if (!source.extended)
			return code;
		return "#define LS_PASS " + std::to_string(pass) + "\n" + code;
	};
	const std::string vertexEntry = generated ? "LS_Vertex" : source.vertexEntry;
	const std::string fragmentEntry = generated ? "LS_Fragment" : source.fragmentEntry;
	const std::vector<unsigned int> vertex = CompileStage(stage(0), vertexEntry, L"vs_6_0", path, shader, canRead);
	auto compile = [&](int pass, const std::string& entry)
	{
		Graphics::ProgramCode program;
		program.vertexEntry = pass == 6 ? "LS_RayVertex" : vertexEntry;
		program.fragmentEntry = entry;
		// Motion consumes the previous skinned position in a second vertex stream.
		const bool ownVertex = pass == 5 || pass == 6 || (generated && pass == 2);
		program.vertex = ownVertex ? CompileStage(stage(pass), program.vertexEntry, L"vs_6_0", path, shader, canRead) : vertex;
		program.fragment = CompileStage(stage(pass), entry, L"ps_6_0", path, shader, canRead);
		try
		{
			AssignBindings(program.vertex, program.fragment);
			const bool depthOnly = pass == 1 || shader.name == Shader::shadow;
			Graphics::Program reflected;
			if (depthOnly)
				reflected = Graphics::ReflectDepth(std::move(program));
			else if (pass == 6)
				reflected = Graphics::ReflectRaySurface(std::move(program));
			else
				reflected = Graphics::Reflect(std::move(program));
			if (reflected.instanced != (pass == 5))
				throw std::runtime_error("Unexpected instance layout");
			CheckProperties(shader.properties, reflected);
			return reflected;
		}
		catch (const std::exception& e)
		{
			throw CompilationProblem(shader, path + ":" + std::to_string(source.codeLine) + ": error: " + e.what());
		}
	};
	shader.program = compile(0, fragmentEntry);
	auto addPass = [&](ShaderPass pass, int mode)
	{
		std::map<ShaderPass, std::string>::iterator it = source.passEntries.find(pass);
		if (it != source.passEntries.end())
			shader.passes.emplace(pass, compile(mode, it->second));
		else if (generated && pass != ShaderPass::Shadow)
			shader.passes.emplace(pass, compile(mode, fragmentEntry));
	};
	addPass(ShaderPass::Depth, 1);
	addPass(ShaderPass::Shadow, 1);
	addPass(ShaderPass::Motion, 2);
	addPass(ShaderPass::Selection, 3);
	addPass(ShaderPass::Capture, 4);
	if (generated)
		shader.passes.emplace(ShaderPass::Instanced, compile(5, fragmentEntry));
	if (raySurface)
		shader.passes.emplace(ShaderPass::RaySurface, compile(6, "LS_RayFragment"));
	return shader;
}
