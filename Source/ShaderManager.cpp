#include "ShaderManager.h"
#include "GameConfig.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

#include "ProjectManager.h"

#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
#include "RenderingPackage.h"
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
#define LS_BUILTIN(id, source, package, selectable) {Shader::id, nullptr, package, selectable}
#else
#define LS_BUILTIN(id, source, package, selectable) {Shader::id, source, package, selectable}
#endif
	const ShaderManager::Builtin builtins[] = {LS_BUILTIN(lit, "Shaders/Lit.shader", "Shaders/Lit.lssbin", true),
		LS_BUILTIN(unlit, "Shaders/Unlit.shader", "Shaders/Unlit.lssbin", true),
		LS_BUILTIN(pbr, "Shaders/PBR.shader", "Shaders/PBR.lssbin", true),
		LS_BUILTIN(layeredPbr, "Shaders/LayeredPBR.shader", "Shaders/LayeredPBR.lssbin", true),
		LS_BUILTIN(glass, "Shaders/Glass.shader", "Shaders/Glass.lssbin", true),
		LS_BUILTIN(cel, "Shaders/Cel.shader", "Shaders/Cel.lssbin", true),
		LS_BUILTIN(decal, "Shaders/Decal.shader", "Shaders/Decal.lssbin", true),
		LS_BUILTIN(flat, "Shaders/Flat.shader", "Shaders/Flat.lssbin", true),
		LS_BUILTIN(vertexLit, "Shaders/VertexLit.shader", "Shaders/VertexLit.lssbin", true),
		LS_BUILTIN(matCap, "Shaders/MatCap.shader", "Shaders/MatCap.lssbin", true),
		LS_BUILTIN(resolve, "Internal/Resolve.shader", "Shaders/Resolve.lssbin", false),
		LS_BUILTIN(temporal, "Internal/Temporal.shader", "Shaders/Temporal.lssbin", false),
		LS_BUILTIN(bloom, "Internal/Bloom.shader", "Shaders/Bloom.lssbin", false),
		LS_BUILTIN(depthRange, "Internal/DepthRange.shader", "Shaders/DepthRange.lssbin", false),
		LS_BUILTIN(occlusion, "Internal/Occlusion.shader", "Shaders/Occlusion.lssbin", false),
		LS_BUILTIN(shadow, "Internal/Shadow.shader", "Shaders/Shadow.lssbin", false),
#if LIGHTSTEAM_HAS_POLYX
		LS_BUILTIN(splat, "Polyx/TexelSplat.shader", "Shaders/TexelSplat.lssbin", false),
#endif
		LS_BUILTIN(error, "Internal/Error.shader", "Shaders/Error.lssbin", false),
		LS_BUILTIN(skybox, "Internal/Skybox.shader", "Shaders/Skybox.lssbin", false),
		LS_BUILTIN(volume, "Internal/Volume.shader", "Shaders/Volume.lssbin", false),
		LS_BUILTIN(ui, "Internal/UI.shader", "Shaders/UI.lssbin", false),
		LS_BUILTIN(gizmos, "Internal/Gizmos.shader", "Shaders/Gizmos.lssbin", false), LS_BUILTIN(grid, "Internal/Grid.shader", nullptr, false),
		LS_BUILTIN(selection, "Internal/Selection.shader", "Shaders/Selection.lssbin", false),
		LS_BUILTIN(outline, "Internal/Outline.shader", nullptr, false), LS_BUILTIN(debug, "Internal/Debug.shader", nullptr, false)};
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
		if (name == Shader::splat && ProjectGraphicsPipeline() != GraphicsPipeline::Polyx)
			return nullptr;
#endif
		for (const ShaderManager::Builtin& builtin : builtins)
		{
			if (name == builtin.name)
				return &builtin;
		}
		return nullptr;
	}

	CompiledShader LoadPackagedShader(const std::string& path, const std::string& name)
	{
		try
		{
			CompiledShader shader = Shader::Decode(GameFiles::Load(path));
			if (shader.name != name)
				throw std::runtime_error("Expected shader " + name + ", found " + shader.name);
			return shader;
		}
		catch (const std::exception& error)
		{
			throw std::runtime_error(path + ": " + error.what());
		}
	}

	Shader* LoadBuiltin(const ShaderManager::Builtin& builtin)
	{
		std::unique_ptr<Shader>& shader = loaded[builtin.name];
		if (!shader)
		{
			if (packaged && !builtin.package)
				return nullptr;
			CompiledShader compiled =
				packaged ? LoadPackagedShader(builtin.package, builtin.name) : Shader::Compile(builtin.Source(), builtin.name);
			shader = std::make_unique<Shader>(std::move(compiled), builtin.name);
		}
		return shader.get();
	}
}

const std::string& ShaderManager::Builtin::Source() const
{
#if defined(LIGHTSTEAM_PLAYER_PIPELINE)
	throw std::logic_error("Shader sources require the editor.");
#else
	return RenderingPackage::Read(path);
#endif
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
	const std::map<std::string, std::map<std::string, std::filesystem::file_time_type>>::iterator found =
		failedIncludes.find(resource.GetUUID());
	return found != failedIncludes.end() && found->second.contains(path);
}

void ShaderManager::RefreshIncludes()
{
	using namespace std::chrono;
	static std::chrono::steady_clock::time_point next = steady_clock::time_point{};
	const std::chrono::steady_clock::time_point now = steady_clock::now();
	if (packaged || now < next)
		return;
	next = now + milliseconds(500);

	ResourceProperties* resources = ResourceProperties::Instance();
	std::erase_if(failedIncludes, [&](const std::pair<const std::string, std::map<std::string, std::filesystem::file_time_type>>& entry)
	{
		const ResourceShader* shader = resources->Find<ResourceShader>(entry.first.c_str());
		return !shader || shader->Problem().empty();
	});
	IncludeTimes times;
	for (ResourceShader* resource : resources->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
	{
		if (resource->GetAssetsFile().empty())
			continue;
		std::map<std::string, std::map<std::string, std::filesystem::file_time_type>>::iterator failed =
			failedIncludes.find(resource->GetUUID());
		if (failed != failedIncludes.end())
		{
			const bool changed =
				std::ranges::any_of(failed->second, [](const std::pair<const std::string, std::filesystem::file_time_type>& entry)
			{
				return IncludeTime(entry.first) != entry.second;
			});
			if (changed)
				ImportToProject(resource);
			continue;
		}
		const Shader* shader = resource->GetShader();
		if (!shader)
			continue;
		bool changed = false;
		for (const std::pair<const std::string, std::string>& pathEntry : shader->Includes())
		{
			const std::string& path = pathEntry.first;
			const std::string& content = pathEntry.second;
			std::pair<std::map<std::string, std::filesystem::file_time_type>::iterator, bool> itPair = times.try_emplace(path);
			std::map<std::string, std::filesystem::file_time_type>::iterator& it = itPair.first;
			bool& fresh = itPair.second;
			if (fresh)
				it->second = IncludeTime(path);
			const std::map<std::string, std::filesystem::file_time_type>::iterator previous = includeTimes.find(path);
			if (previous == includeTimes.end())
			{
				try
				{
					if (Shader::ReadInclude(path) != content)
						changed = true;
				}
				catch (const std::exception&)
				{
					changed = true;
				}
			}
			else if (previous->second != it->second)
				changed = true;
		}
		if (changed)
			ImportToProject(resource);
	}
	includeTimes.swap(times);
}

// Stage beside the destination so
// a failed write cannot truncate the source or the last working binary.
static bool WriteShaderFile(const std::string& path, const char* data, size_t size)
{
	const std::string temporary = path + "." + LS_UUID::Generate() + ".tmp";
	std::ofstream out(temporary, std::ios::binary);
	if (out)
		out.write(data, static_cast<std::streamsize>(size));
	out.close();
	std::error_code error;
	if (out)
	{
		std::filesystem::rename(temporary, path, error);
		if (!error)
			return true;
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
	std::string ProjectCacheKey(const std::string& source)
	{
		// After a pipeline switch, even an unchanged shader may include a
		// different helper, declare different resources or need a ray pass.
		return std::string(GraphicsPipelineName(ProjectGraphicsPipeline())) + "\n" + source;
	}

	void WarnIncompletePasses(const CompiledShader& shader, const std::string& path)
	{
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
		if (!shader.program.usesObject || shader.features.Has(ShaderFeature::Decal))
			return;
		std::string missing;
		auto check = [&](ShaderPass pass, const char* name)
		{
			if (shader.passes.contains(pass))
				return;
			if (!missing.empty())
				missing += ", ";
			missing += name;
		};
		if (shader.state.depthWrite)
			check(ShaderPass::Depth, "depth and shadow coverage");
		check(ShaderPass::Motion, "motion");
		check(ShaderPass::Selection, "picking");
		if (shader.state.depthWrite)
			check(ShaderPass::Capture, "normal and ink capture");
		if (!missing.empty())
		{
			LOG(LOG_TYPE::ATTENTION,
				"%s has no matching passes for %s. For mesh materials use the #pragma mesh template, #pragma surface or explicit passes.",
				path.c_str(), missing.c_str());
		}
		if (ProjectGraphicsPipeline() == GraphicsPipeline::Polyx &&
			(shader.features.Has(ShaderFeature::Refraction) || shader.features.Has(ShaderFeature::Subsurface)))
		{
			LOG(LOG_TYPE::ATTENTION,
				"%s uses refraction or subsurface diffusion. Polyx does not run these screen effects. Provide a fallback for the Game view.",
				path.c_str());
		}
#endif
	}

	bool SaveProgram(ResourceShader* resource, const CompiledShader& shader, const std::string& source)
	{
		std::string path = std::string(PROJECT_SHADERS) + "/" + resource->GetUUID() + ".lssbin";
		std::string bytes = Shader::Encode(shader, ProjectCacheKey(source), resource->GetAssetsFile());
		if (!WriteShaderFile(path, bytes.data(), bytes.size()))
			return false;
		resource->SetProjectFile(path);
		resource->binaryFormat = shader.program.generator.empty() ? ShaderManager::VulkanFormat : ShaderManager::GeneratorFormat;
		resource->SetName(shader.name);
		resource->SetVersion(LS_UUID::Generate());
		return true;
	}

	void Report(ResourceShader* resource, const std::exception& e)
	{
		resource->SetProblem(e.what());
		const std::string id = resource->GetUUID();
		failedIncludes.erase(id);
		if (const ShaderProblem* problem = dynamic_cast<const ShaderProblem*>(&e))
		{
			for (const std::string& path : problem->includes)
			{
				if (!FileSystemProperties::Instance()->CanUserRead(path))
					continue;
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
	if (const Shader* shader = resource.GetShader())
		return shader->IsGenerator();
	return resource.binaryFormat == GeneratorFormat;
}

bool ShaderManager::ImportToProject(ResourceShader* resource)
{
	try
	{
		const std::string path = resource->GetAssetsFile();
		const std::string source = GameFiles::Read(path);
		CompiledShader compiled = Shader::Compile(source, path);
		WarnIncompletePasses(compiled, path);
		const bool saved = SaveProgram(resource, compiled, source);
		if (Shader* shader = resource->GetShader())
		{
			shader->Replace(std::move(compiled));
			resource->SetProblem({});
		}
		else
			resource->SetShader(std::make_unique<Shader>(std::move(compiled), resource->GetUUID()));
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
	if (Shader* shader = resource->GetShader())
		return shader;
	if (!resource->Problem().empty())
		return nullptr;
	try
	{
		CompiledShader compiled;
		if (resource->GetAssetsFile().empty())
			compiled = LoadPackagedShader(resource->GetProjectFile(), resource->GetName());
		else
		{
			const std::string path = resource->GetAssetsFile();
			const std::string source = GameFiles::Read(path);
			const std::string cache = resource->GetProjectFile();
			std::optional<CompiledShader> cached;
			if (CurrentFormat(resource->binaryFormat) && !cache.empty() && ProjectManager::Exists(cache))
			{
				cached = Shader::DecodeCache(GameFiles::Read(cache), ProjectCacheKey(source), path);
			}
			compiled = cached ? std::move(*cached) : Shader::Compile(source, path);
			WarnIncompletePasses(compiled, path);
			if (!cached)
				SaveProgram(resource, compiled, source);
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
	if (const ShaderManager::Builtin* builtin = FindBuiltin(id))
		return LoadBuiltin(*builtin);
	ResourceShader* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
	return resource ? ImportFromProject(resource) : nullptr;
}

std::string ShaderManager::Problem(const std::string& id)
{
	if (FindBuiltin(id))
		return {};
	ResourceShader* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
	return resource ? resource->Problem() : "Missing shader: " + id;
}

std::string ShaderManager::FindId(const std::string& name)
{
	std::string id;
	for (ShaderManager::Entry& entry : List())
	{
		if (entry.id == name && !FindBuiltin(name))
			return entry.id;
		if (entry.name != name)
			continue;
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
	for (const ShaderManager::Builtin& builtin : builtins)
	{
		if (builtin.selectable)
			entries.push_back({builtin.name, builtin.name});
	}
	for (ResourceShader* resource : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
	{
		const std::string name = resource->GetName();
		if (!IsPrivatePass(name))
			entries.push_back({resource->GetUUID(), name});
	}
	return entries;
}
