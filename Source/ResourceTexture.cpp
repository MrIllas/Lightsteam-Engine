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
		
		Graphics::destroy(texture->texture.id);
		RELEASE(texture);
	}
}

nlohmann::JsonData ResourceTexture::SaveUnique(nlohmann::JsonData data)
{
	

	return data;
}


