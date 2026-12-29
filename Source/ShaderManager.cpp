#include "ShaderManager.h"
#include "GameConfig.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

#include "ProjectManager.h"

#include "BaseShaders.h"
#include "TexelSplattingShader.h"

#include <memory>
#include "LSUUID.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ShaderProblem.h"
#include "TextureLease.h"

namespace
{
	const ShaderManager::Builtin builtins[] = {
		{Shader::lit, InEngineShaders::lit, "Shaders/Lit.lssbin", true},
		{Shader::unlit, InEngineShaders::unlit, "Shaders/Unlit.lssbin", true},
		{Shader::pbr, InEngineShaders::pbr, "Shaders/PBR.lssbin", true},
		{Shader::layeredPbr, InEngineShaders::layeredPbr, "Shaders/LayeredPBR.lssbin", true},
		{Shader::glass, InEngineShaders::glass, "Shaders/Glass.lssbin", true},
		{Shader::cel, InEngineShaders::cel, "Shaders/Cel.lssbin", true},
		{Shader::decal, InEngineShaders::decal, "Shaders/Decal.lssbin", true},
		{Shader::flat, InEngineShaders::flat, "Shaders/Flat.lssbin", true},
		{Shader::vertexLit, InEngineShaders::vertexLit, "Shaders/VertexLit.lssbin", true},
		{Shader::matCap, InEngineShaders::matCap, "Shaders/MatCap.lssbin", true},
		{Shader::resolve, InEngineShaders::resolve, "Shaders/Resolve.lssbin", false},
		{Shader::temporal, InEngineShaders::temporal, "Shaders/Temporal.lssbin", false},
		{Shader::bloom, InEngineShaders::bloom, "Shaders/Bloom.lssbin", false},
		{Shader::depthRange, InEngineShaders::depthRange, "Shaders/DepthRange.lssbin", false},
		{Shader::occlusion, InEngineShaders::occlusion, "Shaders/Occlusion.lssbin", false},
		{Shader::shadow, InEngineShaders::shadow, "Shaders/Shadow.lssbin", false},
		{Shader::splat, InEngineShaders::splat, "Shaders/TexelSplat.lssbin", false},
		{Shader::error, InEngineShaders::error, "Shaders/Error.lssbin", false},
		{Shader::skybox, InEngineShaders::skybox, "Shaders/Skybox.lssbin", false},
		{Shader::volume, InEngineShaders::volume, "Shaders/Volume.lssbin", false},
		{Shader::ui, InEngineShaders::ui, "Shaders/UI.lssbin", false},
		{Shader::gizmos, InEngineShaders::gizmos, "Shaders/Gizmos.lssbin", false},
		{Shader::grid, InEngineShaders::grid, nullptr, false},
		{Shader::selection, InEngineShaders::selection, "Shaders/Selection.lssbin", false},
		{Shader::outline, InEngineShaders::outline, nullptr, false},
		{Shader::debug, InEngineShaders::debug, nullptr, false}};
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
		for (auto& builtin : builtins)
		{
			if (name == builtin.name) return &builtin;
		}
		return nullptr;
	}

	CompiledShader LoadPackagedShader(const std::string& path)
	{
		try
		{
			return Shader::Decode(GameFiles::Load(path));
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
			auto compiled = packaged ? LoadPackagedShader(builtin.package) : Shader::Compile(builtin.source, builtin.name);
			shader = std::make_unique<Shader>(std::move(compiled), builtin.name);
		}
		return shader.get();
	}
}

std::span<const ShaderManager::Builtin> ShaderManager::Builtins()
{
	return builtins;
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
		if (resource->GetAssetsFile().empty()) compiled = LoadPackagedShader(resource->GetProjectFile());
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
		entries.push_back({resource->GetUUID(), resource->GetName()});
	}
	return entries;
}
