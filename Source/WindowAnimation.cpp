#define NOMINMAX
#include "WindowAnimation.h"
#include "InspectorReference.h"
#include "AnimationValidation.h"
#include "AnimationWidgets.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ModuleResources.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleFileSystem.h"
#include "ResourceModel.h"
#include "GameObject.h"
#include "GameConfig.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <filesystem>
#include <cmath>

using namespace AnimationWidgets;

WindowAnimation::WindowAnimation(const char* title) : Window(false)
{
	name = title;
}

void WindowAnimation::Update()
{
	if (BeginWindow())
	{
		SceneProperties* scene = SceneProperties::Instance();
		GameObject* object = scene->GetSelectedGO();
		if (object && name != "Timeline")
		{
			GameObject* ancestor = object;
			while (ancestor->parent && ancestor->parent != scene->root && !ancestor->GetComponent(ANIMATOR))
				ancestor = ancestor->parent;
			if (ancestor->GetComponent(ANIMATOR))
				object = ancestor;
		}
		if (!object || object == scene->root)
			ImGui::TextDisabled("Select a scene node to begin.");
		else if (EditorProperties::Instance()->hierarchy.Protected(object))
		{
			preview = record = false;
			ImGui::TextDisabled("Unlock the node to edit its animation.");
		}
		else
		{
			if (selection != object->uuid)
			{
				selection = object->uuid;
				source.clear();
				destination.clear();
				bone.clear();
				message.clear();
				preview = record = false;
				activeTrack = 0;
				recorded.clear();
			}
			Draw(*object);
			if (!message.empty())
				ImGui::TextWrapped("%s", message.c_str());
		}
	}
	ImGui::End();
}

void WindowAnimation::Draw(GameObject& object)
{
	const Inspector::ObjectPicker::Subject subject(object.uuid);
	ImGui::TextUnformatted(object.name.c_str());
	ImGui::Separator();
	if (name == "Timeline")
	{
		ComponentDirector* director = object.GetComponent<ComponentDirector>(DIRECTOR);
		if (director)
			Timeline(*director);
		else if (ImGui::Button("Add Director"))
			object.CreateComponent(DIRECTOR);
		return;
	}
	ComponentAnimator* animator = object.GetComponent<ComponentAnimator>(ANIMATOR);
	if (!animator)
	{
		if (object.GetComponent(TRANSFORM) && ImGui::Button("Add Animator"))
			object.CreateComponent(ANIMATOR);
		return;
	}
	animator->Resolve();
	if (!animator->rig)
	{
		ImGui::TextDisabled("Load a skeleton or a standalone animation");
		ImGui::TextUnformatted("Skeleton (.skeleton)");
		Assets(animator->settings, ".skeleton", animator);
		ImGui::TextUnformatted("Clip (.lsanim)");
		LoadClip(*animator);
		const std::string id = Inspector::AssetButton("Choose an animated model", RESOURCE_TYPE::MODEL);
		if (ResourceProperties::Instance()->Find<ResourceModel>(id.c_str()))
		{
			animator->settings["model"] = id;
			animator->Reset();
		}
		return;
	}
	Graph(*animator);
}

void WindowAnimation::LoadClip(ComponentAnimator& animator)
{
	const std::string id = Inspector::ClipButton("Add clip");
	if (id.empty())
		return;
	try
	{
		animator.LinkClip(id);
		message.clear();
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

void WindowAnimation::Assets(Json& data, const char* extension, ComponentAnimator* animator)
{
	ImGui::PushID(extension);
	ImGui::SetNextItemWidth(155);
	ImGui::InputTextWithHint("##asset", "New asset name", &assetName);
	ImGui::SameLine();
	try
	{
		if (ImGui::Button("Save as asset"))
		{
			if (assetName.empty() ||
				!std::ranges::all_of(assetName, [](unsigned char ch)
			{
				return std::isalnum(ch) || ch == '_' || ch == '-' || ch == ' ';
			}))
				throw std::runtime_error("Choose a filename with letters, digits, spaces, underscores or dashes.");
			std::string path = "Assets/" + assetName + extension;
			if (std::filesystem::exists(path) || std::filesystem::exists(path + ".meta"))
				throw std::runtime_error("An asset already has that name.");
			nlohmann::ordered_json saved = animator ? animator->ExportAsset(extension, assetSlot - 1) : data;
			saved.erase("sequence");
			GameFiles::Write(path, saved.dump(2));
			ProjectManager::FolderSystemUpdate(FileSystemProperties::Instance()->rootFolder);
			ResourceProperties::Instance()->requestFullFolderFileCheck = true;
			message = "Saved " + path;
		}
		ImGui::SameLine();
		Inspector::FieldOptions options;
		options.title = std::string("Load ") + extension;
		options.filter = [extension](Resource& resource)
		{
			return resource.GetAssetsFile().ends_with(extension);
		};
		const std::string id = Inspector::AssetButton("Load asset", RESOURCE_TYPE::ANIMATION_DATA, options);
		if (!id.empty())
		{
			Resource* asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			if (!asset || asset->GetType() != RESOURCE_TYPE::ANIMATION_DATA || !asset->GetAssetsFile().ends_with(extension) ||
				!FileSystemProperties::Instance()->CanUserRead(asset->GetAssetsFile()))
				throw std::runtime_error(std::string("Expected ") + extension);
			nlohmann::ordered_json saved = Json::parse(GameFiles::Read(asset->GetAssetsFile()));
			if (!saved.is_object())
				throw std::runtime_error("Invalid animation asset");
			nlohmann::ordered_json original = data;
			try
			{
				if (animator)
				{
					animator->ApplyAsset(extension, saved, assetSlot - 1);
					if (std::string_view(extension) == ".animator")
						data["controller"] = id;
				}
				else
				{
					Animation::ValidateSettings(saved, true);
					data = saved;
					data["sequence"] = id;
				}
			}
			catch (...)
			{
				data = original;
				if (animator)
					animator->Reset();
				throw;
			}
			message = "Loaded " + asset->GetName();
		}
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
	ImGui::PopID();
}

void WindowAnimation::Ruler(float& time, float length, const Json& marks)
{
	length = std::max(.001f, length);
	float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
	ImVec2 top = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##ruler", {width, 52});
	if (ImGui::IsItemActive())
	{
		float x = (ImGui::GetMousePos().x - top.x) / width;
		time = std::clamp(std::round(x * length * fps) / fps, 0.f, length);
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(top, {top.x + width, top.y + 52}, IM_COL32(27, 30, 37, 255), 3);
	float step = std::max(1.f, std::ceil(length * fps * 70 / width));
	for (float frame = 0; frame <= length * fps; frame += step)
	{
		float x = top.x + width * frame / (fps * length);
		draw->AddLine({x, top.y}, {x, top.y + 52}, IM_COL32(80, 85, 96, 165));
		draw->AddText({x + 4, top.y + 3}, IM_COL32(176, 182, 198, 255), std::to_string(int(frame)).c_str());
	}
	for (const nlohmann::ordered_json& marker : marks)
	{
		float x = top.x + width * marker.value("time", marker.value("start", 0.f)) / length;
		if (marker.contains("end"))
		{
			float end = top.x + width * marker.at("end").get<float>() / length;
			draw->AddLine({x, top.y + 33}, {end, top.y + 33}, teal, 2);
			draw->AddLine({end, top.y + 28}, {end, top.y + 38}, teal, 2);
		}
		draw->AddQuadFilled({x, top.y + 27}, {x + 5, top.y + 33}, {x, top.y + 39}, {x - 5, top.y + 33}, teal);
	}
	float x = top.x + width * std::clamp(time / length, 0.f, 1.f);
	draw->AddLine({x, top.y}, {x, top.y + 52}, accent, 2);
}
