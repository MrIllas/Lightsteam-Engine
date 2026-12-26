#include "ShaderManager.h"
#include "GameConfig.h"
#include <filesystem>
#include <fstream>
#include <map>

#include "ProjectManager.h"

#include "BaseShaders.h"

#include <memory>
#include "LSUUID.h"
#include "ModuleResources.h"
#include "TextureLease.h"

namespace
{
	const ShaderManager::Builtin builtins[] = {
		{Shader::lit, InEngineShaders::lit, "Shaders/Lit.lssbin", true},
		{Shader::unlit, InEngineShaders::unlit, "Shaders/Unlit.lssbin", true},
		{Shader::error, InEngineShaders::error, "Shaders/Error.lssbin", false},
		{Shader::skybox, InEngineShaders::skybox, "Shaders/Skybox.lssbin", false},
		{"Lightsteam/UI", InEngineShaders::ui, "Shaders/UI.lssbin", false},
		{Shader::gizmos, InEngineShaders::gizmos, "Shaders/Gizmos.lssbin", false},
		{Shader::grid, InEngineShaders::grid, nullptr, false},
		{Shader::selection, InEngineShaders::selection, nullptr, false},
		{Shader::outline, InEngineShaders::outline, nullptr, false},
		{Shader::debug, InEngineShaders::debug, nullptr, false}};
	std::map<std::string, std::unique_ptr<Shader>> loaded;
	bool packaged = false;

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
	loaded.clear();
	Resource::NotifyChanged();
	TextureLease::ReleaseBuiltins();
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
		auto bytes = Shader::Encode(shader, source);
		if (!WriteShaderFile(path, bytes.data(), bytes.size())) return false;
		resource->SetProjectFile(path);
		resource->binaryFormat = ShaderManager::VulkanFormat;
		resource->SetName(shader.name);
		resource->SetVersion(LS_UUID::Generate());
		return true;
	}

	void Report(ResourceShader* resource, const std::exception& e)
	{
		resource->SetProblem(e.what());
		LOG(LOG_TYPE::ERRO, "Shader compilation failed: %s", e.what());
	}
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
			if (resource->binaryFormat == VulkanFormat && !cache.empty() && ProjectManager::Exists(cache))
			{
				cached = Shader::DecodeCache(GameFiles::Read(cache), source);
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
	for (auto& entry : List())
	{
		if (entry.name == name) return entry.id;
	}
	return {};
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
