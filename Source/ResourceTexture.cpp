#include "ResourceTexture.h"

#include "TextureImporter.h"

#include "Graphics.h"

ResourceTexture::ResourceTexture(std::string uuid) : Resource(uuid, RESOURCE_TYPE::TEXTURE)
{
}

ResourceTexture::~ResourceTexture()
{
}

void ResourceTexture::CleanInstance()
{
	if (texture != nullptr)
	{
		LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading texture '%s' from memory!", projectFile.c_str());

		Graphics::Destroy(texture->texture.id);
		RELEASE(texture);
	}
}

void ResourceTexture::SetLinear(bool value)
{
	linear = value;
	Save();
	NotifyChanged();
}

nlohmann::JsonData ResourceTexture::SaveUnique(nlohmann::JsonData data)
{
	if (!sprites.empty())
		data.data["Sprites"] = sprites;
	if (linear) data.SetBool("Linear", true);
	return data;
}

void ResourceTexture::LoadUnique(nlohmann::JsonData data)
{
	if (data.data.contains("Sprites") && data.data.at("Sprites").is_object())
		sprites = data.data.at("Sprites");
	linear = data.data.value("Linear", false);
}
