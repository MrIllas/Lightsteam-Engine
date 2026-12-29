#include "ShaderManager.h"
#include "GameConfig.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

#include "ProjectManager.h"

#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
#include "BaseShaders.h"
#include "Pipelines/Polyx/TexelSplattingShader.h"
#endif

#include <memory>
#include "LSUUID.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ShaderProblem.h"
#include "TextureLease.h"

namespace
{
	// Game packages already contain compiled shaders. Only the editor needs HLSL.
#if defined(LIGHTSTEAM_PLAYER_PIPELINE)
	const std::string noSource;
#define LS_BUILTIN(id, package, selectable) {Shader::id, noSource, package, selectable}
#else
#define LS_BUILTIN(id, package, selectable) {Shader::id, InEngineShaders::id, package, selectable}
#endif
	const ShaderManager::Builtin builtins[] = {
		LS_BUILTIN(lit, "Shaders/Lit.lssbin", true),
		LS_BUILTIN(unlit, "Shaders/Unlit.lssbin", true),
		LS_BUILTIN(pbr, "Shaders/PBR.lssbin", true),
		LS_BUILTIN(layeredPbr, "Shaders/LayeredPBR.lssbin", true),
		LS_BUILTIN(glass, "Shaders/Glass.lssbin", true),
		LS_BUILTIN(cel, "Shaders/Cel.lssbin", true),
		LS_BUILTIN(decal, "Shaders/Decal.lssbin", true),
		LS_BUILTIN(flat, "Shaders/Flat.lssbin", true),
		LS_BUILTIN(vertexLit, "Shaders/VertexLit.lssbin", true),
		LS_BUILTIN(matCap, "Shaders/MatCap.lssbin", true),
		LS_BUILTIN(resolve, "Shaders/Resolve.lssbin", false),
		LS_BUILTIN(temporal, "Shaders/Temporal.lssbin", false),
		LS_BUILTIN(bloom, "Shaders/Bloom.lssbin", false),
		LS_BUILTIN(depthRange, "Shaders/DepthRange.lssbin", false),
		LS_BUILTIN(occlusion, "Shaders/Occlusion.lssbin", false),
		LS_BUILTIN(shadow, "Shaders/Shadow.lssbin", false),
#if LIGHTSTEAM_HAS_POLYX
		LS_BUILTIN(splat, "Shaders/TexelSplat.lssbin", false),
#endif
		LS_BUILTIN(error, "Shaders/Error.lssbin", false),
		LS_BUILTIN(skybox, "Shaders/Skybox.lssbin", false),
		LS_BUILTIN(volume, "Shaders/Volume.lssbin", false),
		LS_BUILTIN(ui, "Shaders/UI.lssbin", false),
		LS_BUILTIN(gizmos, "Shaders/Gizmos.lssbin", false),
		LS_BUILTIN(grid, nullptr, false),
		LS_BUILTIN(selection, "Shaders/Selection.lssbin", false),
		LS_BUILTIN(outline, nullptr, false),
		LS_BUILTIN(debug, nullptr, false)};
#undef LS_BUILTIN
	std::map<std::string, std::unique_ptr<Shader>> loaded;
	using IncludeTimes = std::map<std::string, std::filesystem::file_time_type>;
	IncludeTimes includeTimes;
	std::map<std::string, IncludeTimes> failedIncludes;
	bool packaged = false;

	std::filesystem::file_time_type IncludeTime(const std::string& path)
	{
		std::error_code error;
		return std::filesystem::last_write_time(std::u8string(path.begin(), path.end()), error);
	}

	const ShaderManager::Builtin* FindBuiltin(const std::string& name)
	{
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
		// The editor can export any pipeline, but can only draw with the running one.
		if (name == Shader::splat && ProjectGraphicsPipeline() != GraphicsPipeline::Polyx) return nullptr;
#endif
		for (auto& builtin : builtins)
		{
			if (name == builtin.name) return &builtin;
		}
		return nullptr;
	}

	CompiledShader LoadPackagedShader(const std::string& path, const std::string& name)
	{
		try
		{
			auto shader = Shader::Decode(GameFiles::Load(path));
			if (shader.name != name) throw std::runtime_error("Expected shader " + name + ", found " + shader.name);
			return shader;
		}
		catch (const std::exception& error)
		{
			throw std::runtime_error(path + ": " + error.what());
		}
	}

	Shader* LoadBuiltin(const ShaderManager::Builtin& builtin)
	{
		auto& shader = loaded[builtin.name];
		if (!shader)
		{
			if (packaged && !builtin.package) return nullptr;
			auto compiled = packaged ? LoadPackagedShader(builtin.package, builtin.name) : Shader::Compile(builtin.source, builtin.name);
			shader = std::make_unique<Shader>(std::move(compiled), builtin.name);
		}
		return shader.get();
	}
}

std::span<const ShaderManager::Builtin> ShaderManager::Builtins()
{
	return builtins;
}

bool ShaderManager::IsPrivatePass(const std::string& id)
{
#if LIGHTSTEAM_HAS_POLYX
	return id == Shader::splat;
#else
	return false;
#endif
}

void ShaderManager::Init(bool player)
{
	packaged = player;
	// Every other shader falls back to this one, so a broken install must stop here.
	LoadBuiltin(*FindBuiltin(Shader::error));
}

void ShaderManager::Shutdown()
{
	includeTimes.clear();
	failedIncludes.clear();
	loaded.clear();
	Resource::NotifyChanged();
	TextureLease::ReleaseBuiltins();
}

bool ShaderManager::FailedInclude(const ResourceShader& resource, const std::string& path)
{
	const auto found = failedIncludes.find(resource.GetUUID());
	return found != failedIncludes.end() && found->second.contains(path);
}

void ShaderManager::RefreshIncludes()
{
	using namespace std::chrono;
	static auto next = steady_clock::time_point{};
	const auto now = steady_clock::now();
	if (packaged || now < next) return;
	next = now + milliseconds(500);

	auto* resources = ResourceProperties::Instance();
	std::erase_if(failedIncludes, [&](const auto& entry)
	{
		const auto* shader = resources->Find<ResourceShader>(entry.first.c_str());
		return !shader || shader->Problem().empty();
	});
	IncludeTimes times;
	for (auto* resource : resources->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
	{
		if (resource->GetAssetsFile().empty()) continue;
		auto failed = failedIncludes.find(resource->GetUUID());
		if (failed != failedIncludes.end())
		{
			const bool changed = std::ranges::any_of(failed->second, [](const auto& entry)
			{
				return IncludeTime(entry.first) != entry.second;
			});
			if (changed) ImportToProject(resource);
			continue;
		}
		const auto* shader = resource->GetShader();
		if (!shader) continue;
		bool changed = false;
		for (const auto& [path, content] : shader->Includes())
		{
			auto [it, fresh] = times.try_emplace(path);
			if (fresh) it->second = IncludeTime(path);
			const auto previous = includeTimes.find(path);
			if (previous == includeTimes.end())
			{
				try
				{
					if (Shader::ReadInclude(path) != content) changed = true;
				}
				catch (const std::exception&)
				{
					changed = true;
				}
			}
			else if (previous->second != it->second) changed = true;
		}
		if (changed) ImportToProject(resource);
	}
	includeTimes.swap(times);
}

// Stage beside the destination so
// a failed write cannot truncate the source or the last working binary.
static bool WriteShaderFile(const std::string& path, const char* data, size_t size)
{
	const auto temporary = path + "." + LS_UUID::Generate() + ".tmp";
	std::ofstream out(temporary, std::ios::binary);
	if (out) out.write(data, static_cast<std::streamsize>(size));
	out.close();
	std::error_code error;
	if (out)
	{
		std::filesystem::rename(temporary, path, error);
		if (!error) return true;
	}
	std::filesystem::remove(temporary, error);
	LOG(LOG_TYPE::ERRO, "Could not write shader file '%s'", path.c_str());
	return false;
}

bool ShaderManager::SaveSource(ResourceShader* resource, const std::string& text)
{
	return WriteShaderFile(resource->GetAssetsFile(), text.data(), text.size());
}

namespace
{
	bool SaveProgram(ResourceShader* resource, const CompiledShader& shader, const std::string& source)
	{
		std::string path = std::string(PROJECT_SHADERS) + "/" + resource->GetUUID() + ".lssbin";
		auto bytes = Shader::Encode(shader, source, resource->GetAssetsFile());
		if (!WriteShaderFile(path, bytes.data(), bytes.size())) return false;
		resource->SetProjectFile(path);
		resource->binaryFormat = shader.program.generator.empty() ? ShaderManager::VulkanFormat : ShaderManager::GeneratorFormat;
		resource->SetName(shader.name);
		resource->SetVersion(LS_UUID::Generate());
		return true;
	}

	void Report(ResourceShader* resource, const std::exception& e)
	{
		resource->SetProblem(e.what());
		const auto id = resource->GetUUID();
		failedIncludes.erase(id);
		if (const auto* problem = dynamic_cast<const ShaderProblem*>(&e))
		{
			for (const auto& path : problem->includes)
			{
				if (!FileSystemProperties::Instance()->CanUserRead(path)) continue;
				failedIncludes[id][path] = IncludeTime(path);
			}
		}
		LOG(LOG_TYPE::ERRO, "Shader compilation failed: %s", e.what());
	}
}

bool ShaderManager::CurrentFormat(uint32_t format)
{
	return format == VulkanFormat || format == GeneratorFormat;
}

bool ShaderManager::IsGenerator(const ResourceShader& resource)
{
	if (const auto* shader = resource.GetShader()) return shader->IsGenerator();
	return resource.binaryFormat == GeneratorFormat;
}

bool ShaderManager::ImportToProject(ResourceShader* resource)
{
	try
	{
		const auto path = resource->GetAssetsFile();
		const auto source = GameFiles::Read(path);
		auto compiled = Shader::Compile(source, path);
		const bool saved = SaveProgram(resource, compiled, source);
		if (auto* shader = resource->GetShader())
		{
			shader->Replace(std::move(compiled));
			resource->SetProblem({});
		}
		else resource->SetShader(std::make_unique<Shader>(std::move(compiled), resource->GetUUID()));
		failedIncludes.erase(resource->GetUUID());
		return !saved;
	}
	catch (const std::exception& e)
	{
		Report(resource, e);
		return true;
	}
}

Shader* ShaderManager::ImportFromProject(ResourceShader* resource)
{
	if (auto shader = resource->GetShader()) return shader;
	if (!resource->Problem().empty()) return nullptr;
	try
	{
		CompiledShader compiled;
		if (resource->GetAssetsFile().empty()) compiled = LoadPackagedShader(resource->GetProjectFile(), resource->GetName());
		else
		{
			const auto path = resource->GetAssetsFile();
			const auto source = GameFiles::Read(path);
			const auto cache = resource->GetProjectFile();
			std::optional<CompiledShader> cached;
			if (CurrentFormat(resource->binaryFormat) && !cache.empty() && ProjectManager::Exists(cache))
			{
				cached = Shader::DecodeCache(GameFiles::Read(cache), source, path);
			}
			compiled = cached ? std::move(*cached) : Shader::Compile(source, path);
			if (!cached) SaveProgram(resource, compiled, source);
		}
		resource->SetShader(std::make_unique<Shader>(std::move(compiled), resource->GetUUID()));
		return resource->GetShader();
	}
	catch (const std::exception& e)
	{
		Report(resource, e);
		return nullptr;
	}
}

Shader* ShaderManager::Find(const std::string& id)
{
	if (auto* builtin = FindBuiltin(id)) return LoadBuiltin(*builtin);
	auto* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
	return resource ? ImportFromProject(resource) : nullptr;
}

std::string ShaderManager::Problem(const std::string& id)
{
	if (FindBuiltin(id)) return {};
	auto* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
	return resource ? resource->Problem() : "Missing shader: " + id;
}

std::string ShaderManager::FindId(const std::string& name)
{
	std::string id;
	for (auto& entry : List())
	{
		if (entry.id == name && !FindBuiltin(name)) return entry.id;
		if (entry.name != name) continue;
		if (!id.empty() && id != entry.id)
		{
			throw std::runtime_error("Ambiguous shader '" + name + "'. Choose its asset UUID or rename it. Matches: " + id + ", " + entry.id);
		}
		id = entry.id;
	}
	return id;
}

std::vector<ShaderManager::Entry> ShaderManager::List()
{
	std::vector<Entry> entries;
	for (auto& builtin : builtins)
	{
		if (builtin.selectable) entries.push_back({builtin.name, builtin.name});
	}
	for (auto* resource : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
	{
		const auto name = resource->GetName();
		if (!IsPrivatePass(name)) entries.push_back({resource->GetUUID(), name});
	}
	return entries;
}
