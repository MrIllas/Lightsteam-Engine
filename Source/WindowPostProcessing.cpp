#include "WindowPostProcessing.h"
#include "CameraAsset.h"
#include "ComponentCamera.h"
#include "GameObject.h"
#include "InspectorReference.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "PlayerAPI.h"
#include "PostProfile.h"

WindowPostProcessing::WindowPostProcessing(ModuleScene& scene) : scene(scene)
{
	name = "Post-Processing";
}

void WindowPostProcessing::Update()
{
	ImGui::DockBesideScene(name.c_str());
	if (BeginWindow())
	{
		GameObject* root = SceneProperties::Instance()->root;
		if (scene.Locked() || !root) ImGui::TextWrapped("Open a scene to edit its post-processing.");
		else
		{
			if (scene.Playing()) ImGui::TextDisabled("Post-processing is read-only during Play.");
			ImGui::BeginDisabled(scene.Playing());
			Draw(*root);
			ImGui::EndDisabled();
			if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
		}
	}
	ImGui::End();
	materials.StoreFinishedEdit();
}

void WindowPostProcessing::Draw(GameObject& root)
{
	const std::string& path = scene.Path(false);
	ImGui::TextWrapped("%s", path.empty() ? "Unsaved scene" : path.c_str());
	const bool fallback = !PlayerAPI::GetSettings().graphics.Active().postProcessing.empty();
	if (Inspector::AssetField("Asset", root.postProcessing, RESOURCE_TYPE::RENDER_PROFILE, false,
		{.empty = fallback ? "Project default" : "None"})) error.clear();
	CameraAsset* asset = PostProfile::Find(root);
	if (ImGui::Button("New")) Create(nlohmann::ordered_json::object());
	ImGui::SetItemTooltip("Create an empty asset for this scene.");
	ImGui::SameLine();
	ImGui::BeginDisabled(!asset || !asset->problem.empty());
	if (ImGui::Button("Duplicate")) Create(asset->Settings());
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Give this scene its own copy. Changes here then leave other scenes alone.");
	// The buttons can link another asset.
	asset = PostProfile::Find(root);
	if (!asset)
	{
		if (!root.postProcessing.empty()) ImGui::TextWrapped("The post-processing asset is missing. Choose another one.");
		else ImGui::TextWrapped("This scene has no effects. Choose New to create an asset for them.");
		return;
	}
	if (root.postProcessing.empty())
		ImGui::TextWrapped("%s is the project default. Changes affect every scene without its own asset.", asset->GetName().c_str());
	const ComponentCamera* main = CameraProperties::Instance()->Main();
	if (main && !main->camera.options.postProcessing)
		ImGui::TextWrapped("Post-processing is off on %s, so the game does not show these effects.", main->owner->name.c_str());
	ImGui::Separator();
	try
	{
		editor.Draw(*asset, materials, column);
	}
	catch (const std::exception& e)
	{
		error = e.what();
	}
}

void WindowPostProcessing::Create(const nlohmann::ordered_json& settings)
{
	try
	{
		scene.CreatePostProcessing(scene.Path(false), settings);
		error.clear();
	}
	catch (const std::exception& e)
	{
		error = e.what();
	}
}
