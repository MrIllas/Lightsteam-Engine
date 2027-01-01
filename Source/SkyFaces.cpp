#include "SkyFaces.h"
#include "TextureImporter.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include <algorithm>

namespace
{
	constexpr const char* keys[] = {"front", "back", "right", "left", "top", "bottom"};

	ResourceTexture* FindFaceTexture(const nlohmann::ordered_json& values, const char* key)
	{
		const std::string& id = values.at(key).get_ref<const std::string&>();
		return ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	}
}

std::array<uint64_t, 6> SkyFaces::Revisions(const nlohmann::ordered_json& values)
{
	std::array<uint64_t, 6> revisions{};
	for (size_t i = 0; i < revisions.size(); ++i)
	{
		ResourceTexture* resource = FindFaceTexture(values, keys[i]);
		if (resource)
			revisions[i] = resource->pixelRevision;
	}
	return revisions;
}

bool SkyFaces::Load(const nlohmann::ordered_json& values)
{
	size_t i = 0;
	for (const char* key : keys)
	{
		SkyFaces::Face& face = faces[i++];
		ResourceTexture* resource = FindFaceTexture(values, key);
		if (!resource || resource->GetProjectFile().empty())
			return false;
		if (!TextureImporter::DecodeLighting(resource->GetProjectFile(), resource->linear, face.width, face.height, face.pixels))
			return false;
	}
	return true;
}

float3 SkyFaces::Sample(const float3& d) const
{
	const float3 a = d.Abs();
	size_t index;
	float u, v;
	if (a.z >= a.x && a.z >= a.y)
	{
		index = d.z >= 0 ? 0 : 1;
		u = d.x / d.z;
		v = d.y / a.z;
	}
	else if (a.x >= a.y)
	{
		index = d.x >= 0 ? 2 : 3;
		u = -d.z / d.x;
		v = d.y / a.x;
	}
	else
	{
		index = d.y >= 0 ? 4 : 5;
		u = d.x / a.y;
		v = -d.z / d.y;
	}
	const SkyFaces::Face& face = faces[index];
	const int x = std::clamp(int((u * .5f + .5f) * face.width), 0, face.width - 1);
	const int y = std::clamp(int((v * .5f + .5f) * face.height), 0, face.height - 1);
	return face.pixels[size_t(y) * face.width + x].xyz();
}
