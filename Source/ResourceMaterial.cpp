#include "ResourceMaterial.h"
#include "GameConfig.h"
#include "Material.h"
#include "ModuleFileSystem.h"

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
	SetName(ProjectManager::GetFilename(assetsFile));
	try
	{
		const auto path = std::string(PROJECT_MATERIALS) + "/" + uuid + ".material";
		const auto source = GameFiles::Read(assetsFile);
		Material staged(name, Material::InitialShader());
		// An empty file becomes a default material.
		if (!source.empty()) staged.Load(nlohmann::ordered_json::parse(source));
		staged.uuid = uuid;
		staged.name = name;
		const auto text = staged.Save().dump(4);
		GameFiles::Write(path, text);
		if (source.empty()) GameFiles::Replace(assetsFile, text);
		SetProjectFile(path);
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
	if (projectFile.empty()) throw std::runtime_error(problem.empty() ? "The material is not imported." : problem);
	target.Load(nlohmann::ordered_json::parse(GameFiles::Load(projectFile)));
	target.uuid = uuid;
	if (!name.empty()) target.name = name;
}

std::shared_ptr<Material> ResourceMaterial::Get()
{
	if (auto loaded = material.lock()) return loaded;
	try
	{
		auto next = std::make_shared<Material>();
		Read(*next);
		material = next;
		problem.clear();
		return next;
	}
	catch (const std::exception& e)
	{
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Could not load material '%s': %s", name.c_str(), e.what());
		return nullptr;
	}
}

bool ResourceMaterial::Editable() const
{
	return FileSystemProperties::Instance()->IsAssetPath(assetsFile) &&
		FileSystemProperties::Instance()->CanUserWrite(assetsFile);
}

void ResourceMaterial::Store()
{
	auto loaded = material.lock();
	if (!loaded) return;
	if (!Editable())
	{
		throw std::runtime_error("Materials in Packages are read-only. Create a material in a project asset folder.");
	}
	const auto text = loaded->Save().dump(4);
	GameFiles::Write(projectFile, text);
	GameFiles::Replace(assetsFile, text);
	NotifyEdited();
}

bool ResourceMaterial::Stored() const
{
	const std::shared_ptr<Material> loaded = material.lock();
	if (!loaded) return true;
	Material saved;
	Read(saved);
	return saved.Save() == loaded->Save();
}

void ResourceMaterial::Reload()
{
	NotifyEdited();
	auto loaded = material.lock();
	if (!loaded) return;
	try
	{
		Read(*loaded);
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not reload material '%s': %s", name.c_str(), e.what());
	}
}
