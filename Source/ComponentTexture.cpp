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

	if (TextureImporter::checkers.id == 0) TextureImporter::CheckerImage();
	checkersTexture = TextureImporter::checkers;
}

ComponentTexture::~ComponentTexture()
{
	if (!texture.resUuid.empty())
	{
		ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(texture.resUuid.c_str());
		
		if (resource && resource->texture && resource->texture->texture.id==texture.id)
		{
			resource->DecreaseRC();
		}
	}
}

void ComponentTexture::Init()
{
	checkersTexture = TextureImporter::checkers;
}

void ComponentTexture::Update()
{
	if (!active) return;
}

void ComponentTexture::UpdateGUI()
{
	ImGui::NewLine();
	ImGui::Checkbox("Checkers Texture", &isCheckers);

	//Texture Path
	ImGui::NewLine();
	std::string txt = "Texture Path: ";
	if (this->texture.id == 0 && !isCheckers) txt += "No texture loaded, using debug texture";
	else if (!isCheckers) txt += this->texture.path;
	else txt += checkersTexture.path;
	ImGui::Text(txt.c_str());

	TextureDrop();

	//Texture Width and Height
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

	//Texture ID
	txt = "Texture ID: ";
	if (isCheckers || (this->texture.w == 0 && this->texture.h)) txt += std::to_string(checkersTexture.id);
	else txt += std::to_string(texture.id);
	ImGui::Text(txt.c_str());
}

void ComponentTexture::TextureDrop()
{
	ImGui::ImageButton("texture.id", Graphics::uiTexture(texture.id), { 100, 100 });

	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			if (auto* res = ResourceProperties::Instance()->Find<ResourceTexture>(static_cast<const char*>(payload->Data)))
			{
                auto next=TextureImporter::ImportFromProject(res);
                if (next.id) {
                    auto* old=ResourceProperties::Instance()->Find<ResourceTexture>(texture.resUuid.c_str());
                    if (old && old->texture && old->texture->texture.id==texture.id) old->DecreaseRC();
                    texture=std::move(next);
                }
			}	
		}
		ImGui::EndDragDropTarget();
	}
}

void ComponentTexture::SetTexture(Texture texture)
{
	this->texture = texture;
}

void ComponentTexture::SetTexture(unsigned int id, std::string path)
{
	this->texture.id = id;
	this->texture.path = path;
}

void ComponentTexture::SetTextureUuid(std::string uuid)
{
	this->texture.resUuid = uuid;
}

Texture ComponentTexture::GetTexture()
{
	if (!Graphics::isTexture(this->texture.id))
	{
		return checkersTexture;
	}

	if (isCheckers) return this->checkersTexture;
	else if (this->texture.w == 0 && this->texture.h == 0) return this->checkersTexture;
	else return this->texture;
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

    auto* pool=ResourceProperties::Instance();
    auto next=TextureImporter::ImportFromProject(pool->Find<ResourceTexture>(texUuid.c_str()));
    if (!texUuid.empty() && !next.id) {
        if (texture.id) return;
        next.resUuid=texUuid;
        next.path=texToLoad;
    }
    auto* old=pool->Find<ResourceTexture>(texture.resUuid.c_str());
    if (old && old->texture && old->texture->texture.id==texture.id) old->DecreaseRC();
    texture=std::move(next);
	isCheckers = data.GetBool("Checkers");
}

#pragma endregion Save & Load
