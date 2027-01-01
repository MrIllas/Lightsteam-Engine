#include "ResourceMaterial.h"
#include "GameConfig.h"
#include "Material.h"
#include "ModuleFileSystem.h"
#include "ShaderManager.h"

#include <stdexcept>

ResourceMaterial::ResourceMaterial(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MATERIAL)
{
}

ResourceMaterial::~ResourceMaterial()
{
}

void ResourceMaterial::ImportToProject()
{
	NotifyEdited();
	importedShader.clear();
	SetName(ProjectManager::GetFilename(assetsFile));
	try
	{
		const std::string path = std::string(PROJECT_MATERIALS) + "/" + uuid + ".material";
		const std::string source = GameFiles::Read(assetsFile);
		Material staged(name, Material::InitialShader());
		// An empty file becomes a default material.
		if (!source.empty())
			staged.Load(nlohmann::ordered_json::parse(source));
		staged.uuid = uuid;
		staged.name = name;
		const std::string text = staged.Save().dump(4);
		GameFiles::Write(path, text);
		if (source.empty())
			GameFiles::Replace(assetsFile, text);
		SetProjectFile(path);
		importedShader = staged.ShaderId();
		problem.clear();
	}
	catch (const std::exception& e)
	{
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Could not import material '%s': %s", assetsFile.c_str(), e.what());
	}
}

void ResourceMaterial::Read(Material& target) const
{
	if (projectFile.empty())
		throw std::runtime_error(problem.empty() ? "The material is not imported." : problem);
	target.Load(nlohmann::ordered_json::parse(GameFiles::Load(projectFile)));
	target.uuid = uuid;
	if (!name.empty())
		target.name = name;
}

std::shared_ptr<Material> ResourceMaterial::Get()
{
	if (std::shared_ptr<Material> loaded = material.lock())
		return loaded;
	try
	{
		std::shared_ptr<Material> next = std::make_shared<Material>();
		Read(*next);
		importedShader = next->ShaderId();
		material = next;
		problem.clear();
		return next;
	}
	catch (const std::exception& e)
	{
		importedShader.clear();
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Could not load material '%s': %s", name.c_str(), e.what());
		return nullptr;
	}
}

Shader* ResourceMaterial::GetShader()
{
	if (std::shared_ptr<Material> loaded = Loaded())
		return loaded->GetShader();
	if (importedShader.empty())
	{
		const std::shared_ptr<Material> loaded = Get();
		return loaded ? loaded->GetShader() : nullptr;
	}
	return ShaderManager::IsPrivatePass(importedShader) ? nullptr : ShaderManager::Find(importedShader);
}

bool ResourceMaterial::Editable() const
{
	return FileSystemProperties::Instance()->IsAssetPath(assetsFile) && FileSystemProperties::Instance()->CanUserWrite(assetsFile);
}

void ResourceMaterial::Store()
{
	const std::shared_ptr<Material> loaded = material.lock();
	if (!loaded)
		return;
	if (!Editable())
	{
		throw std::runtime_error("Materials in Packages are read-only. Create a material in a project asset folder.");
	}
	const std::string text = loaded->Save().dump(4);
	GameFiles::Write(projectFile, text);
	GameFiles::Replace(assetsFile, text);
	importedShader = loaded->ShaderId();
	NotifyEdited();
}

bool ResourceMaterial::Stored() const
{
	const std::shared_ptr<Material> loaded = material.lock();
	if (!loaded)
		return true;
	Material saved;
	Read(saved);
	return saved.Save() == loaded->Save();
}

void ResourceMaterial::Reload()
{
	NotifyEdited();
	importedShader.clear();
	const std::shared_ptr<Material> loaded = material.lock();
	if (!loaded)
		return;
	try
	{
		Read(*loaded);
		importedShader = loaded->ShaderId();
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not reload material '%s': %s", name.c_str(), e.what());
	}
}

std::shared_ptr<Material> ResourceMaterial::Loaded() const
{
	return material.lock();
}

const std::string& ResourceMaterial::Problem() const
{
	return problem;
}

uint64_t ResourceMaterial::Revision() const
{
	return revision;
}

void ResourceMaterial::NotifyEdited()
{
	++revision;
}
