#include "Gizmos.h"
#include "../ModuleResources.h"
#include "../ResourceTexture.h"
#include "../TextureImporter.h"
#include "../ResourceMesh.h"
#include "../MeshRenderer.h"
#include "../MeshImporter.h"
#include "imgui.h"

namespace Gizmos
{
	namespace
	{
		struct Asset
		{
			Resource* resource;
			int frame;
		};
		std::map<std::string, Asset> retained[2];

		bool Retain(Resource* resource)
		{
			std::map<std::string, Gizmos::Asset>& assets = retained[Detail::view.game];
			std::string id = resource->GetUUID();
			std::map<std::string, Gizmos::Asset>::iterator found = assets.find(id);
			if (found == assets.end() || found->second.resource != resource)
			{
				if (ResourceTexture* texture = dynamic_cast<ResourceTexture*>(resource))
				{
					if (!TextureImporter::ImportFromProject(texture).id)
						return false;
				}
				else
				{
					MeshImporter::ImportMeshFromProject(static_cast<ResourceMesh*>(resource));
					resource->IncreaseRC();
				}
			}
			assets[id] = {resource, ImGui::GetFrameCount()};
			return true;
		}

		ImU32 Tint()
		{
			return ImGui::ColorConvertFloat4ToU32({color.x, color.y, color.z, color.w});
		}
	}

	void Detail::ReleaseAssets(bool game, bool all)
	{
		std::map<std::string, Gizmos::Asset>& assets = retained[game];
		for (std::map<std::string, Gizmos::Asset>::iterator it = assets.begin(); it != assets.end();)
		{
			if (!all && it->second.frame == ImGui::GetFrameCount())
			{
				++it;
				continue;
			}
			Resource* resource = ResourceProperties::Instance()->Find<Resource>(it->first.c_str());
			if (resource && resource == it->second.resource && resource->GetRC())
				resource->DecreaseRC();
			it = assets.erase(it);
		}
	}

	bool Detail::Project(float3 world, float2& pixel)
	{
		float4 p = view.projection.Mul(float4(world, 1));
		if (p.w <= 0 || p.z < -p.w || p.z > p.w)
			return false;
		pixel = view.origin + float2((1 + p.x / p.w) * view.size.x, (1 - p.y / p.w) * view.size.y) * .5f;
		return true;
	}

	void DrawText(float2 pixels, const std::string& text)
	{
		float2 p = Detail::view.origin + pixels;
		ImGui::GetWindowDrawList()->AddText({p.x, p.y}, Tint(), text.c_str());
	}

	void DrawLabel(float3 position, const std::string& text)
	{
		float2 p;
		if (Detail::Project(matrix.TransformPos(position), p))
		{
			DrawText(p - Detail::view.origin, text);
		}
	}

	uint64_t Detail::IconTexture(ResourceTexture* texture)
	{
		if (!texture || !Retain(texture) || !texture->texture)
			return 0;
		return Graphics::UiTexture(texture->texture->texture.id);
	}

	void DrawIcon(float3 position, ResourceTexture* texture, float pixels)
	{
		float2 p;
		if (!texture || pixels <= 0 || !Detail::Project(matrix.TransformPos(position), p))
			return;
		uint64_t id = Detail::IconTexture(texture);
		if (!id)
			return;
		float h = pixels * .5f;
		ImGui::GetWindowDrawList()->AddImage((ImTextureID)id, {p.x - h, p.y - h}, {p.x + h, p.y + h}, {0, 1}, {1, 0}, Tint());
	}

	void DrawMesh(ResourceMesh* resource, float3 position, Quat rotation, float3 scale)
	{
		if (!resource || !Retain(resource))
			return;
		Detail::Mesh(resource->meshRenderer->Geometry(), float4x4::FromTRS(position, rotation, scale));
	}
}
