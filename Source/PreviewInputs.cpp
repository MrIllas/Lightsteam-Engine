#include "PreviewInputs.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ResourceMaterial.h"
#include "ResourceModel.h"
#include "ResourceShader.h"
#include "ResourceTexture.h"
#include "Shader.h"

namespace
{
	std::filesystem::file_time_type Modified(const std::string& path)
	{
		// A missing file has its own stamp, so the picture is made again when it returns.
		std::error_code error;
		const std::filesystem::file_time_type time = std::filesystem::last_write_time(Projects::FromUtf8(path), error);
		return error ? std::filesystem::file_time_type::min() : time;
	}

	std::string Stamp(const std::string& id)
	{
		Resource* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		if (!resource)
			return {};
		std::string stamp = std::to_string(resource->serial) + ":" + resource->GetProjectFile();
		if (const ResourceMaterial* material = dynamic_cast<ResourceMaterial*>(resource))
		{
			stamp += ":" + std::to_string(material->Revision());
		}
		else if (const ResourceModel* model = dynamic_cast<ResourceModel*>(resource))
		{
			stamp += ":" + std::to_string(model->ClipRevision());
		}
		else if (const ResourceTexture* texture = dynamic_cast<ResourceTexture*>(resource))
		{
			stamp += ":" + std::to_string(texture->pixelRevision);
		}
		else if (const ResourceShader* shader = dynamic_cast<ResourceShader*>(resource))
		{
			if (shader->GetShader())
				stamp += ":" + std::to_string(shader->GetShader()->Revision());
		}
		return stamp;
	}

	std::string Models()
	{
		std::string list;
		for (const ResourceModel* model : ResourceProperties::Instance()->GetResourcePool<ResourceModel>(RESOURCE_TYPE::MODEL))
		{
			list += model->GetProjectFile() + "\n";
		}
		return list;
	}
}

void PreviewInputs::AddFile(const std::string& path)
{
	files.try_emplace(path, Modified(path));
}

void PreviewInputs::AddAsset(const std::string& id)
{
	if (!id.empty())
		assets.try_emplace(id, Stamp(id));
}

void PreviewInputs::AddMaterial(const Material& material)
{
	AddAsset(material.uuid);
	AddAsset(material.ShaderId());
	for (const std::pair<const std::string, ShaderValue>& property : material.Values())
	{
		if (const TextureReference* texture = std::get_if<TextureReference>(&property.second))
			AddAsset(texture->id);
	}
}

void PreviewInputs::AddModels()
{
	models = Models();
	modelLookup = Resource::Changes();
}

bool PreviewInputs::Changed()
{
	for (const std::pair<const std::string, std::string>& asset : assets)
	{
		if (Stamp(asset.first) != asset.second)
			return true;
	}
	for (const std::pair<const std::string, std::filesystem::file_time_type>& file : files)
	{
		if (Modified(file.first) != file.second)
			return true;
	}
	if (!modelLookup || modelLookup == Resource::Changes())
		return false;
	modelLookup = Resource::Changes();
	return Models() != models;
}
