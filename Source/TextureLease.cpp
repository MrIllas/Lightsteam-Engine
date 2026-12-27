#include "TextureLease.h"
#include "CameraAsset.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include <map>

namespace
{
	std::map<std::string, Graphics::Handle> builtins;
}

TextureLease::TextureLease(std::string id) : id(std::move(id))
{
}

TextureLease::~TextureLease()
{
	Release();
}

void TextureLease::Release()
{
	if (!resource) return;
	// A resource that changed since the last lookup may already be deleted.
	auto* current = revision == Resource::Changes() ? resource : ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (current && current->serial == serial) current->DecreaseRC();
	resource = nullptr;
}

void TextureLease::Acquire()
{
	revision = Resource::Changes();
	resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (!resource) return;
	try
	{
		if (!TextureImporter::ImportFromProject(resource).id) resource = nullptr;
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not load texture '%s': %s", resource->GetName().c_str(), e.what());
		resource = nullptr;
	}
	if (resource) serial = resource->serial;
}

Graphics::TextureBinding TextureLease::Binding()
{
	if (id.empty()) return {};
	if (IsBuiltin(id)) return Builtin(id);
	if (auto* feed = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE))
	{
		feed->Generate(Graphics::FrameCount() + 1);
		if (!feed->image) return Builtin("black");
		return {feed->image, false};
	}
	if (revision != Resource::Changes() || (resource && !resource->texture))
	{
		Release();
		Acquire();
	}
	if (!resource) return {};
	return {resource->texture->texture.id, resource->linear};
}

bool TextureLease::IsBuiltin(const std::string& id)
{
	return id == "white" || id == "black" || id == "gray" || id == "bump";
}

Graphics::TextureBinding TextureLease::Builtin(const std::string& id)
{
	auto& handle = builtins[id];
	if (!handle)
	{
		uint8_t pixel[4] = {255, 255, 255, 255};
		if (id == "black") pixel[0] = pixel[1] = pixel[2] = 0;
		if (id == "gray") pixel[0] = pixel[1] = pixel[2] = 128;
		if (id == "bump") pixel[0] = pixel[1] = 128;
		handle = Graphics::CreateTexture(1, 1, pixel);
	}
	return {handle, id == "bump"};
}

void TextureLease::ReleaseBuiltins()
{
	for (auto& [id, handle] : builtins)
	{
		Graphics::Destroy(handle);
	}
	builtins.clear();
}
