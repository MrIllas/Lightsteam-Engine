#include "WindowLighting.h"
#include "BakedLightingEditor.h"
#include "CameraAsset.h"
#include "ComponentCamera.h"
#include "ComponentLight.h"
#include "ComponentReflectionProbe.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "ModuleCamera3D.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "Renderer.h"
#include "SceneLighting.h"
#include "ResourceTexture.h"

#include <algorithm>

namespace
{
	using Json = nlohmann::ordered_json;

	bool Asset(const char* label, std::string& id, RESOURCE_TYPE kind, const char* empty)
	{
		auto* pool = ResourceProperties::Instance();
		auto* item = pool->Find<Resource>(id.c_str());
		std::string current = item ? item->GetAssetsFile() : (id.empty() ? empty : "Missing asset");
		auto before = id;
		if (ImGui::BeginCombo(label, current.c_str()))
		{
			if (ImGui::Selectable(empty, id.empty())) id.clear();
			auto assets = pool->GetResourcePool<Resource>(kind);
			std::ranges::sort(assets, {}, &Resource::GetAssetsFile);
			for (auto* asset : assets)
			{
				if (ImGui::Selectable(asset->GetAssetsFile().c_str(), asset->GetUUID() == id)) id = asset->GetUUID();
			}
			ImGui::EndCombo();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (auto* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
			{
				auto* target = pool->Find<Resource>(static_cast<const char*>(payload->Data));
				if (target && target->GetType() == kind) id = target->GetUUID();
			}
			ImGui::EndDragDropTarget();
		}
		return before != id;
	}

	void Color(Json& data, const char* key, const char* label)
	{
		auto rgb = data.at(key).get<std::array<float, 3>>();
		if (ImGui::ColorEdit3(label, rgb.data())) data[key] = rgb;
	}

	void Number(Json& data, const char* key, const char* label, float min, float max, float step = .01f)
	{
		float value = data.at(key);
		if (ImGui::DragFloat(label, &value, step, min, max, "%.3f", ImGuiSliderFlags_AlwaysClamp)) data[key] = value;
	}

	template<class T>
	void Gather(GameObject& node, CO_TYPE type, std::vector<T*>& parts)
	{
		if (auto* part = node.GetComponent<T>(type)) parts.push_back(part);
		for (auto* child : node.children) Gather(*child, type, parts);
	}

	void Sun(GameObject& root, Json& data)
	{
		std::vector<ComponentLight*> lights;
		Gather(root, LIGHT, lights);
		std::erase_if(lights, [](auto* light) { return light->settings.type != LightType::Directional; });
		auto current = data.at("sun").get<std::string>();
		ComponentLight* selected = nullptr;
		for (auto* light : lights)
		{
			if (light->owner->uuid == current) selected = light;
		}
		const char* automatic = "Automatic (brightest directional)";
		if (ImGui::BeginCombo("Sun", selected ? selected->owner->name.c_str() : (current.empty() ? automatic : "Missing sun")))
		{
			if (ImGui::Selectable(automatic, current.empty())) data["sun"] = "";
			for (auto* light : lights)
			{
				ImGui::PushID(light);
				if (ImGui::Selectable(light->owner->name.c_str(), light == selected)) data["sun"] = light->owner->uuid;
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		if (!selected)
		{
			ImGui::TextWrapped("Choose a directional light to edit its rotation, color and shadows here.");
			return;
		}
		if (ImGui::SmallButton("Select in scene")) SceneProperties::Instance()->Select(selected->owner, false);
		if (!selected->active || !selected->owner->active) ImGui::TextDisabled("Sun is disabled. Using automatic selection.");
		auto& light = selected->settings;
		if (auto* transform = selected->owner->GetComponent<ComponentTransform>(TRANSFORM))
			ImGui::DragFloat3("Local rotation", transform->rotation.ptr(), .2f);
		ImGui::ColorEdit3("Light color", light.color.ptr());
		ImGui::DragFloat("Intensity", &light.intensity, .02f, 0, 1e6f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::Checkbox("Cast shadows", &light.shadows);
		if (light.shadows)
		{
			ImGui::SliderFloat("Strength", &light.shadow.strength, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::DragFloat("Shadow distance", &light.shadow.distance, .25f, .1f, 1e6f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::Checkbox("Soft shadows", &light.shadow.filtered);
		}
	}
}

WindowLighting::WindowLighting(ModuleScene& scene) : scene(scene)
{
	name = "Lighting";
}

void WindowLighting::Update()
{
	ImGui::DockBesideScene(name.c_str());
	if (BeginWindow())
	{
		auto* root = SceneProperties::Instance()->root;
		if (scene.Locked() || !root) ImGui::TextWrapped("Open a scene to edit its lighting.");
		else
		{
			if (scene.Playing()) ImGui::TextDisabled("Lighting is read-only during Play.");
			ImGui::BeginDisabled(scene.Playing());
			Draw(*root);
			ImGui::EndDisabled();
			if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
		}
	}
	ImGui::End();
}

void WindowLighting::Draw(GameObject& root)
{
	const auto& path = scene.Path(false);
	ImGui::TextWrapped("%s", path.empty() ? "Unsaved scene" : path.c_str());
	if (Asset("Lighting asset", root.lighting, RESOURCE_TYPE::LIGHTING, "Use camera settings")) error.clear();
	if (ImGui::Button("New lighting asset"))
	{
		try
		{
			scene.CreateLighting(path);
			error.clear();
		}
		catch (const std::exception& e)
		{
			error = e.what();
		}
	}
	ImGui::SetItemTooltip("Create a separate asset using this scene's ambient color and camera environment.");
	auto* asset = CameraAsset::Find(root.lighting, RESOURCE_TYPE::LIGHTING);
	if (!asset && !root.lighting.empty()) ImGui::TextWrapped("Lighting reference is missing. Choose another asset.");
	if (!ImGui::BeginTabBar("LightingTabs")) return;
	for (auto tab : {"Environment", "Reflections", "Baked", "Diagnostics"})
	{
		if (!ImGui::BeginTabItem(tab)) continue;
		try
		{
			if (std::string_view(tab) == "Environment")
			{
				if (!asset)
				{
					ImGui::TextWrapped("This scene uses camera settings. Create an asset to share the sky, sun and fog across views.");
					ImGui::ColorEdit3("Ambient", root.ambient.ptr());
				}
				else if (!asset->problem.empty()) ImGui::TextWrapped("%s", asset->problem.c_str());
				else Environment(root, *asset);
			}
			else if (std::string_view(tab) == "Reflections") Reflections(root);
			else if (std::string_view(tab) == "Baked") Baked(root);
			else Diagnostics(root);
		}
		catch (const std::exception& e)
		{
			error = e.what();
		}
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();
}

void WindowLighting::Environment(GameObject& root, CameraAsset& asset)
{
	auto data = asset.Settings();
	const bool readOnly = !FileSystemProperties::Instance()->CanUserWrite(asset.GetAssetsFile());
	if (readOnly) ImGui::TextDisabled("This lighting asset is read-only.");
	ImGui::BeginDisabled(readOnly);
	ImGui::SeparatorText("Sky and ambient light");
	auto sky = data.at("skybox").get<std::string>();
	if (Asset("Skybox", sky, RESOURCE_TYPE::SKYBOX, "Built-in daylight")) data["skybox"] = sky;
	if (sky.empty())
	{
		Number(data, "daylight", "Daylight (0 disables)", 0, 8);
		bool track = data.at("followSun");
		if (ImGui::Checkbox("Follow sun", &track)) data["followSun"] = track;
	}
	Number(data, "rotation", "Sky rotation", -360, 360, .25f);
	Number(data, "exposure", "Sky multiplier", 0, 64);
	Color(data, "tint", "Sky tint");
	Color(data, "ambient", "Ambient");
	Number(data, "irradianceIntensity", "Diffuse light", 0, 64);
	Number(data, "specularIntensity", "Reflections", 0, 64);
	ImGui::SeparatorText("Directional light");
	Sun(root, data);
	ImGui::SeparatorText("Fog");
	Color(data, "fogColor", "Fog color");
	Number(data, "fogDensity", "Density", 0, 2, .001f);
	Number(data, "fogHeight", "Height", -1e6f, 1e6f, .05f);
	Number(data, "fogFalloff", "Falloff", 0, 10);
	ImGui::EndDisabled();
	if (data != asset.Settings())
	{
		asset.Store(data);
		error.clear();
	}
}

void WindowLighting::Baked(GameObject& root)
{
	if (scene.Playing()) return;
	RenderScene world;
	Renderer::Collect(&root, world);
	Camera environment;
	if (auto* main = CameraProperties::Instance()->Main()) environment.CopyView(main->camera);
	environment.options.overrideEnvironment = false;
	SceneLighting::Resolve(environment, world);
	baker.Draw(root, environment);
	ImGui::SeparatorText("Diffuse light probes");
	BakedLightingEditor::Probes(root);
}

void WindowLighting::Reflections(GameObject& root)
{
	std::vector<ComponentReflectionProbe*> probes;
	Gather(root, REFLECTION_PROBE, probes);
	ImGui::TextWrapped("Add a Reflection Probe component to a scene object. Each receiver uses up to two nearby boxes and the sky outside them.");
	for (auto* probe : probes)
	{
		ImGui::PushID(probe);
		if (ImGui::TreeNode(probe->owner->name.c_str()))
		{
			if (ImGui::SmallButton("Select in scene")) SceneProperties::Instance()->Select(probe->owner, false);
			EditorProperties::Instance()->reflectionCapture.Draw(*probe);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
}

void WindowLighting::Diagnostics(GameObject& root)
{
	RenderScene world;
	Renderer::Collect(&root, world);
	ImGui::Text("Active lights   %zu", world.lights.size());
	ImGui::Text("Shadow requests   %zu", world.shadows.size());
	ImGui::Text("Local reflection probes   %zu", world.reflections.size());
	ImGui::Text("Diffuse probes   %s", world.lightProbes ? "Present" : "None");
	ImGui::Text("Scene environment   %s", world.lighting ? "Linked" : "Camera settings");
	for (size_t i = 0; i < world.lights.size(); ++i)
	{
		if (uint32_t(world.lights[i].spot[3]) == world.sunId)
			ImGui::Text("Sun   %s", world.lightOwners[i]->name.c_str());
	}
	for (auto* item : CameraProperties::Instance()->gameCameras)
	{
		const auto& view = item->camera;
		if (view.options.overrideEnvironment) ImGui::TextWrapped("%s overrides the environment.", item->owner->name.c_str());
		if (view.options.clear == CameraOptions::Clear::SolidColor)
			ImGui::TextWrapped("%s clears to a solid color. Choose Skybox for a visible sky.", item->owner->name.c_str());
	}
}
