#include "Graphics.h"
#include "ComponentTexture.h"
#include <stdint.h>

#include "TextureImporter.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "ModuleResources.h"
#include "ResourceTexture.h"

ComponentTexture::ComponentTexture(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = TESTING;

	isCheckers = false;

	if (TextureImporter::checkers.id == 0)
		TextureImporter::CheckerImage();
	checkersTexture = TextureImporter::checkers;
}

ComponentTexture::~ComponentTexture()
{
	if (!texture.resUuid.empty())
	{
		ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(texture.resUuid.c_str());

		if (resource && resource->texture && resource->texture->texture.id == texture.id)
		{
			resource->DecreaseRC();
		}
	}
}

void ComponentTexture::Init()
{
	checkersTexture = TextureImporter::checkers;
}

void ComponentTexture::UpdateGUI()
{
	ImGui::NewLine();
	ImGui::Checkbox("Checkers Texture", &isCheckers);

	// Texture Path
	ImGui::NewLine();
	std::string txt = "Texture Path: ";
	if (this->texture.id == 0 && !isCheckers)
		txt += "No texture loaded, using debug texture";
	else if (!isCheckers)
		txt += this->texture.path;
	else
		txt += checkersTexture.path;
	ImGui::Text(txt.c_str());

	TextureDrop();

	// Texture Width and Height
	txt = "Size: ";
	if (isCheckers || (this->texture.w == 0 && this->texture.h))
	{
		txt += std::to_string(checkersTexture.w);
		txt += " x ";
		txt += std::to_string(checkersTexture.h);
	}
	else
	{
		txt += std::to_string(texture.w);
		txt += " x ";
		txt += std::to_string(texture.h);
	}
	ImGui::Text(txt.c_str());

	// Texture ID
	txt = "Texture ID: ";
	if (isCheckers || (this->texture.w == 0 && this->texture.h))
		txt += std::to_string(checkersTexture.id);
	else
		txt += std::to_string(texture.id);
	ImGui::Text(txt.c_str());
}

void ComponentTexture::TextureDrop()
{
	ImGui::ImageButton("texture.id", Graphics::UiTexture(texture.id), {100, 100});

	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			if (ResourceTexture* res = ResourceProperties::Instance()->Find<ResourceTexture>(static_cast<const char*>(payload->Data)))
			{
				Texture next = TextureImporter::ImportFromProject(res);
				if (next.id)
				{
					ResourceTexture* old = ResourceProperties::Instance()->Find<ResourceTexture>(texture.resUuid.c_str());
					if (old && old->texture && old->texture->texture.id == texture.id)
						old->DecreaseRC();
					texture = std::move(next);
				}
			}
		}
		ImGui::EndDragDropTarget();
	}
}

#pragma region Save/Load
nlohmann::ordered_json ComponentTexture::SaveUnique(nlohmann::JsonData data)
{
	data.SetString("Path", texture.path);
	data.SetString("Texture Uuid", texture.resUuid);
	data.SetBool("Checkers", isCheckers);

	return data.data;
}

void ComponentTexture::LoadUnique(nlohmann::JsonData data)
{
	std::string texToLoad(data.GetString("Path"));

	std::string texUuid = data.GetString("Texture Uuid");

	ResourceProperties* pool = ResourceProperties::Instance();
	Texture next = TextureImporter::ImportFromProject(pool->Find<ResourceTexture>(texUuid.c_str()));
	if (!texUuid.empty() && !next.id)
	{
		if (texture.id)
			return;
		next.resUuid = texUuid;
		next.path = texToLoad;
	}
	ResourceTexture* old = pool->Find<ResourceTexture>(texture.resUuid.c_str());
	if (old && old->texture && old->texture->texture.id == texture.id)
		old->DecreaseRC();
	texture = std::move(next);
	isCheckers = data.GetBool("Checkers");
}

#pragma endregion Save& Load
