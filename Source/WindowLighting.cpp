#include "WindowLighting.h"
#include "NumberField.h"
#include "InspectorReference.h"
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
#include "Pipelines/RayTracing/RayLighting.h"
#include "Renderer.h"
#include "PlayerAPI.h"
#include "SceneLighting.h"
#include "DynamicIrradiance.h"
#include "ResourceTexture.h"

#include <algorithm>

namespace
{
	using Json = nlohmann::ordered_json;

	void Color(Json& data, const char* key, const char* label)
	{
		std::array<float, 3> rgb = data.at(key).get<std::array<float, 3>>();
		if (ImGui::ColorEdit3(label, rgb.data()))
			data[key] = rgb;
	}

	void Number(Json& data, const char* key, const char* label, float min, float max, float step = .01f)
	{
		float value = data.at(key);
		if (ImGui::DragNumber(label, &value, step, min, max, "", ImGuiSliderFlags_AlwaysClamp))
			data[key] = value;
	}

	bool Toggle(Json& data, const char* key, const char* label)
	{
		bool value = data.at(key);
		if (ImGui::Checkbox(label, &value))
			data[key] = value;
		return value;
	}

	void Position(Json& data, const char* key, const char* label, float minimum)
	{
		std::array<float, 3> v = data.at(key).get<std::array<float, 3>>();
		if (ImGui::DragNumbers(label, v.data(), 3, .1f, minimum, 1e6f, "", ImGuiSliderFlags_AlwaysClamp))
			data[key] = v;
	}

	void Volumes(Json& regions, bool fog)
	{
		ImGui::PushID(fog ? "FogVolumes" : "ProbeVolumes");
		const int maximum = fog ? Graphics::fogVolumeCount : Graphics::detailVolumeCount;
		int remove = -1;
		for (int i = 0; i < int(regions.size()); ++i)
		{
			ImGui::PushID(i);
			if (ImGui::TreeNode("##region", "%s %d", fog ? "Local fog" : "Probe detail volume", i + 1))
			{
				nlohmann::ordered_json& region = regions.at(i);
				Position(region, "center", "Center", -1e6f);
				if (fog)
				{
					Position(region, "extents", "Half extents", .001f);
					Color(region, "color", "Color");
					Number(region, "density", "Density", 0, 2, .001f);
					Number(region, "fade", "Edge fade", 0, 1);
				}
				else
					Number(region, "spacing", "Probe spacing", .1f, 1000, .05f);
				if (ImGui::Button("Remove"))
					remove = i;
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (remove >= 0)
			regions.erase(regions.begin() + remove);
		if (int(regions.size()) < maximum && ImGui::Button(fog ? "Add local fog" : "Add probe detail volume"))
		{
			Json region = {{"center", {0.f, 1.f, 0.f}}};
			if (fog)
			{
				region["extents"] = {3.f, 1.f, 3.f};
				region["color"] = {.7f, .78f, .87f};
				region["density"] = .1f;
				region["fade"] = .35f;
			}
			else
				region["spacing"] = 1.f;
			regions.push_back(region);
		}
		ImGui::PopID();
	}

	template<class T> void Gather(GameObject& node, CO_TYPE type, std::vector<T*>& parts)
	{
		if (T* part = node.GetComponent<T>(type))
			parts.push_back(part);
		for (GameObject* child : node.children)
			Gather(*child, type, parts);
	}

	std::vector<ComponentLight*> DirectionalLights(GameObject& root)
	{
		std::vector<ComponentLight*> lights;
		Gather(root, LIGHT, lights);
		std::erase_if(lights, [](const ComponentLight* light)
		{
			return light->settings.type != LightType::Directional;
		});
		return lights;
	}

	void Sun(GameObject& root, Json& data)
	{
		const std::vector<ComponentLight*> lights = DirectionalLights(root);
		std::string current = data.at("sun");
		Inspector::FieldOptions options;
		options.empty = "Automatic (brightest directional)";
		options.title = "Select Sun in Scene";
		options.items = []
		{
			std::vector<Inspector::PickerItem> items;
			for (const ComponentLight* light : DirectionalLights(*SceneProperties::Instance()->root))
				items.push_back(Inspector::NodeItem(*light->owner));
			return items;
		};
		if (Inspector::SceneField("Sun", current, {}, "object", "", false, options))
			data["sun"] = current;
		ComponentLight* selected = nullptr;
		for (ComponentLight* light : lights)
		{
			if (light->owner->uuid == current)
				selected = light;
		}
		if (!selected)
		{
			ImGui::TextWrapped("Choose a directional light to edit its rotation, color and shadows here.");
			return;
		}
		if (ImGui::SmallButton("Select in scene"))
			SceneProperties::Instance()->Select(selected->owner, false);
		if (!selected->active || !selected->owner->active)
			ImGui::TextDisabled("Sun is disabled. Using automatic selection.");
		LightSettings& light = selected->settings;
		if (ComponentTransform* transform = selected->owner->GetComponent<ComponentTransform>(TRANSFORM))
			ImGui::DragNumbers("Local rotation", transform->rotation.ptr(), 3, .2f);
		ImGui::ColorEdit3("Light color", light.color.ptr());
		ImGui::Checkbox("Physical units", &light.physicalUnits);
		ImGui::DragNumber(light.physicalUnits ? "Illuminance (lux)" : "Intensity", &light.intensity, light.physicalUnits ? 10.f : .02f, 0, 1e6f,
			"", ImGuiSliderFlags_AlwaysClamp);
		bool temperature = light.kelvin > 0;
		if (ImGui::Checkbox("Color temperature", &temperature))
			light.kelvin = temperature ? 6500.f : 0.f;
		if (temperature)
			ImGui::SliderFloat("Kelvin", &light.kelvin, 1000, 40000, "%.0f K", ImGuiSliderFlags_AlwaysClamp);
		ImGui::Checkbox("Cast shadows", &light.shadows);
		if (light.shadows)
		{
			ImGui::SliderNumber("Strength", &light.shadow.strength, 0, 1, "", ImGuiSliderFlags_AlwaysClamp);
			ImGui::DragNumber("Shadow distance", &light.shadow.distance, .25f, .1f, 1e6f, "", ImGuiSliderFlags_AlwaysClamp);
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
	if (BeginWindow())
	{
		GameObject* root = SceneProperties::Instance()->root;
		if (scene.Locked() || !root)
			ImGui::TextWrapped("Open a scene to edit its lighting.");
		else
		{
			if (scene.Playing())
				ImGui::TextDisabled("Lighting is read-only during Play.");
			ImGui::BeginDisabled(scene.Playing());
			Draw(*root);
			ImGui::EndDisabled();
			if (!error.empty())
				ImGui::TextWrapped("%s", error.c_str());
		}
	}
	ImGui::End();
}

void WindowLighting::Draw(GameObject& root)
{
	const std::string& path = scene.Path(false);
	ImGui::TextWrapped("%s", path.empty() ? "Unsaved scene" : path.c_str());
	if (Inspector::AssetField("Lighting asset", root.lighting, RESOURCE_TYPE::LIGHTING, false, {.empty = "Use camera settings"}))
		error.clear();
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
	CameraAsset* asset = CameraAsset::Find(root.lighting, RESOURCE_TYPE::LIGHTING);
	if (!asset && !root.lighting.empty())
		ImGui::TextWrapped("Lighting reference is missing. Choose another asset.");
	if (!ImGui::BeginTabBar("LightingTabs"))
		return;
	for (const char* tab : {"Environment", "Reflections", "Baked", "Diagnostics"})
	{
		if (!ImGui::BeginTabItem(tab))
			continue;
		try
		{
			if (std::string_view(tab) == "Environment")
			{
				if (!asset)
				{
					ImGui::TextWrapped("This scene uses camera settings. Create an asset to share the sky, sun and fog across views.");
					ImGui::ColorEdit3("Ambient", root.ambient.ptr());
				}
				else if (!asset->problem.empty())
					ImGui::TextWrapped("%s", asset->problem.c_str());
				else
					Environment(root, *asset);
			}
			else if (std::string_view(tab) == "Reflections")
				Reflections(root);
			else if (std::string_view(tab) == "Baked")
				Baked(root);
			else
				Diagnostics(root);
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
	const Inspector::ObjectPicker::Subject subject(asset.GetUUID());
	nlohmann::ordered_json data = asset.Settings();
	const bool readOnly = !FileSystemProperties::Instance()->CanUserWrite(asset.GetAssetsFile());
	if (readOnly)
		ImGui::TextDisabled("This lighting asset is read-only.");
	ImGui::BeginDisabled(readOnly);
	ImGui::SeparatorText("Sky and ambient light");
	std::string sky = data.at("skybox").get<std::string>();
	if (Inspector::AssetField("Skybox", sky, RESOURCE_TYPE::SKYBOX, false, {.empty = "Built-in daylight"}))
		data["skybox"] = sky;
	if (sky.empty())
	{
		Number(data, "daylight", "Daylight (0 disables)", 0, 8);
		if (Toggle(data, "atmosphere", "Atmospheric scattering"))
		{
			Number(data, "turbidity", "Turbidity", 1, 10);
			Number(data, "aerialPerspective", "Aerial perspective", 0, 1);
		}
		else
			Toggle(data, "followSun", "Follow sun");
	}
	if (Toggle(data, "clouds", "Cloud layer"))
	{
		Number(data, "cloudCoverage", "Coverage", 0, 1);
		Number(data, "cloudSpeed", "Drift speed", -1, 1, .001f);
		Number(data, "cloudHeight", "Cloud base", 1, 100000, 1);
		Number(data, "cloudShadows", "Cloud shadows", 0, 1);
		if (Toggle(data, "volumetricClouds", "Volumetric clouds"))
			Number(data, "cloudDepth", "Layer thickness", 1, 100000, 1);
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
	const bool volume = Toggle(data, "volumetricFog", "Volumetric fog");
	if (volume)
		Number(data, "volumeDensity", "Volume density", 0, 2, .001f);
	const bool shafts = Toggle(data, "lightShafts", "Light shafts");
	if (shafts)
		Number(data, "shaftStrength", "Shaft intensity", 0, 64);
	Volumes(data.at("localFog"), true);
	if (volume || shafts || !data.at("localFog").empty())
	{
		Number(data, "volumeDistance", "Scattering distance", .1f, 10000, .2f);
	}
	ImGui::SeparatorText("Indirect lighting");
	if (Toggle(data, "dynamicGI", "Dynamic diffuse GI"))
	{
		Position(data, "giCenter", "Grid center", -1e6f);
		Number(data, "giSpacing", "Probe spacing", .1f, 1000, .05f);
		Number(data, "giStrength", "Bounce intensity", 0, 64);
		Volumes(data.at("giVolumes"), false);
		bool adaptive = Toggle(data, "giAdaptive", "Refine near occluders");
		int count = Graphics::irradianceCount +
			Graphics::detailProbeCount * (adaptive ? Graphics::detailVolumeCount : int(data.at("giVolumes").size()));
		const int budget = PlayerAPI::GetSettings().graphics.Active().giBudget;
		ImGui::TextWrapped("A 5 x 4 x 5 grid and 3 x 3 x 3 detail volumes replace the bake inside their bounds. "
						   "Updating %d probes takes at least %d frames.",
			count, (count + budget - 1) / budget);
	}
	ImGui::EndDisabled();
	if (data != asset.Settings())
	{
		Inspector::StoreSettings(asset, data);
		error.clear();
	}
}

void WindowLighting::Baked(GameObject& root)
{
	if (scene.Playing())
		return;
	RenderScene world;
	Renderer::Collect(&root, world);
	Camera environment;
	if (ComponentCamera* main = CameraProperties::Instance()->Main())
		environment.CopyView(main->camera);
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
	ImGui::TextWrapped(
		"Add a Reflection Probe component to a scene object. Each receiver uses up to two nearby boxes and the sky outside them.");
	for (ComponentReflectionProbe* probe : probes)
	{
		ImGui::PushID(probe);
		if (ImGui::TreeNode(probe->owner->name.c_str()))
		{
			if (ImGui::SmallButton("Select in scene"))
				SceneProperties::Instance()->Select(probe->owner, false);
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
	ImGui::Text("Sky GPU   %.3f ms", Graphics::GpuMilliseconds("sky"));
	ImGui::Text("Fog GPU   %.3f ms", Graphics::GpuMilliseconds("fog"));
	if (ProjectGraphicsPipeline() == GraphicsPipeline::RayTracing && Graphics::RayQueriesSupported())
	{
		ImGui::Text("Ray queries GPU   %.3f ms", Graphics::GpuMilliseconds("rayQueries"));
		ImGui::Text("Ray hit textures   %s", Graphics::RayTexturesSupported() ? "Native" : "Reduced resolution");
		ImGui::Text("Ray surface inputs   %s", Graphics::RaySurfacesSupported() ? "Shader vertices" : "Mesh and material only");
	}
	if (const std::shared_ptr<DynamicIrradiance>& grid = world.dynamicIrradiance)
	{
		ImGui::Text("Dynamic GI CPU   %.3f ms, %d probes", grid->Milliseconds(), grid->Updated());
		ImGui::Text("GI samples   %zu bytes per view", sizeof(Graphics::ViewData::giProbes));
	}
	for (size_t i = 0; i < world.lights.size(); ++i)
	{
		if (uint32_t(world.lights[i].spot[3]) == world.sunId)
			ImGui::Text("Sun   %s", world.lightOwners[i]->name.c_str());
	}
	for (ComponentCamera* item : CameraProperties::Instance()->gameCameras)
	{
		const Camera& view = item->camera;
		if (view.stats.rendered && ProjectGraphicsPipeline() == GraphicsPipeline::RayTracing)
		{
			const CameraStats& stats = view.stats;
			ImGui::TextWrapped("%s last render   Ray shadows %s   Reflections %s   Diffuse GI %s", item->owner->name.c_str(),
				stats.rayShadowsActive ? "active" : "inactive", stats.rayReflectionsActive ? "active" : "inactive",
				stats.rayGIActive ? "active" : "inactive");
		}
		if (view.options.overrideEnvironment)
			ImGui::TextWrapped("%s overrides the environment.", item->owner->name.c_str());
		if (view.options.clear == CameraOptions::Clear::SolidColor)
			ImGui::TextWrapped("%s clears to a solid color. Choose Skybox for a visible sky.", item->owner->name.c_str());
	}
}
