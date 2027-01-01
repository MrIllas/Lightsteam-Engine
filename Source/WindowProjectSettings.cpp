#include "AudioEditor.h"
#include "NumberField.h"
#include "WindowProjectSettings.h"
#include "Authoring.h"
#include "EditorTheme.h"
#include "InspectorReference.h"
#include "ModuleScene.h"
#include "GameTime.h"
#include "Graphics.h"
#include "PlayerAPI.h"
#include "PrefabEditor.h"
#include "SceneFormat.h"
#include "ModuleResources.h"
#include "Tools/ImGuiUtilities.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ImGuiFileDialog/ImGuiFileDialog.h"
#include <algorithm>
#include <shellapi.h>
#include <string_view>
#include "ProjectHistory.h"

namespace fs = std::filesystem;

WindowProjectSettings::WindowProjectSettings(ModuleScene& scene) : scene(scene)
{
	name = "Project Settings";
	auto changed = [this]
	{
		dirty = true;
	};
	static constexpr char buildGroup[] = "Build Settings";
	categories = {{"Game UI",
					  {{"Rendering backend",
						   [this]
	{
		if (ImGui::BeginCombo("##backend", settings.game.uiBackend.c_str()))
		{
			for (const char* label : {"GPU", "CPU"})
				if (ImGui::Selectable(label, settings.game.uiBackend == label))
				{
					settings.game.uiBackend = label;
					dirty = true;
				}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("CPU rasterizes UI. Live textures and final composition use Vulkan.");
	}},
						  {"Theme",
							  [this]
	{
		if (Inspector::AssetField("##theme", settings.game.uiTheme, RESOURCE_TYPE::UI_THEME, false, {.empty = "Default"}))
			ApplyChoice();
	}},
						  {"UI scale",
							  [this]
	{
		if (ImGui::SliderNumber("##scale", &settings.game.uiScale, .5f, 3.f))
			dirty = true;
	}},
						  Toggle("Reduced motion", settings.game.reducedMotion, changed)}},
		{"Player",
			{{"Product name",
				 [this]
	{
		DrawText(settings.game.product);
	}},
				{"Company",
					[this]
	{
		DrawText(settings.game.company);
	}},
				{"Version",
					[this]
	{
		DrawText(settings.game.version);
	}},
				{"Application icon",
					[this]
	{
		DrawText(settings.icon, "Application icon");
	}, ".ico"}}},
		{"Layers",
			{{"Layer names",
				[this]
	{
		std::array<std::string, 32>& layers = settings.game.layers;
		const std::array<std::string, 32> defaults = GameConfig{}.layers;
		for (int i = 0; i < int(layers.size()); ++i)
		{
			ImGui::PushID(i);
			ImGui::Text("%2d", i);
			ImGui::SameLine();
			ImGui::BeginDisabled(!defaults[i].empty());
			DrawText(layers[i]);
			ImGui::EndDisabled();
			ImGui::PopID();
		}
	}, "physics raycast mask", true}}},
		{"Graphics",
			{{"Rendering pipeline",
				 [this]
	{
		DrawPipeline();
	}, "rasterized ray tracing polyx restart", true},
				{"Graphics profiles",
					[this]
	{
		DrawProfiles();
	}, "quality preview default duplicate include in build", true},
				{"Profile settings",
					[this]
	{
		DrawProfileSettings();
	}, "quality post processing effects palette resolution upscaling shadows MSAA FXAA SSAO lighting probes", true},
				{"Display",
					[]
	{
		ImGui::SeparatorText("Display");
	}, "window resolution vsync", true},
				{"Resolution",
					[this]
	{
		GameConfig& game = settings.game;
		int size[] = {game.width, game.height};
		if (ImGui::InputInt2("##size", size))
		{
			game.width = size[0];
			game.height = size[1];
			dirty = true;
			pendingInput = ImGui::GetActiveID();
		}
	}, "width height"},
				{"Window mode",
					[this]
	{
		std::string& mode = settings.game.mode;
		if (ImGui::BeginCombo("##mode", mode.c_str()))
		{
			for (const char* option : {"Windowed", "Borderless", "Fullscreen"})
			{
				if (ImGui::Selectable(option, mode == option))
				{
					mode = option;
					dirty = true;
				}
			}
			ImGui::EndCombo();
		}
	}, "Windowed Borderless Fullscreen"},
				Toggle("VSync", settings.game.vsync, changed)}},
		{"Time",
			{{"Game time",
				 [this]
	{
		DrawGameTime();
	}, "elapsed delta frame count pause", true},
				{"World speed",
					[this]
	{
		DrawWorldSpeed();
	}, "simulation scale multiplier pause"},
				{"World time",
					[this]
	{
		DrawWorldTime();
	}, "elapsed delta frame count fixed steps effective speed dropped pause", true}}},
		{"Audio",
			{{"Playback",
				[this]
	{
		if (AudioEditor::Settings(settings.game))
			dirty = true;
	}, "sample rate buffer active virtual voices doppler music crossfade", true}}},
		{"Physics",
			{{"Gravity",
				 [this]
	{
		if (ImGui::DragNumbers("##gravity", settings.game.gravity.data(), 3, 0.05f, -1e6f, 1e6f, " m/s2", ImGuiSliderFlags_AlwaysClamp))
		{
			dirty = true;
			pendingInput = ImGui::GetActiveID();
		}
	}, "physics acceleration metres"},
				{"Layer collisions",
					[this]
	{
		DrawCollisionMatrix();
	}, "physics collision matrix ignore", true}}},
		{"General",
			{{"Scenes in build",
				 [this]
	{
		DrawScenes();
	}, "startup add open scene remove up down", true},
				{"Additional resources",
					[this]
	{
		DrawResources();
	}, "assets clear", true},
				Toggle("Development build", settings.game.development, changed), Toggle("Include debug symbols", settings.symbols, changed),
				Toggle("Compress game data", settings.game.compressed, changed),
				{"Output folder",
					[this]
	{
		DrawText(settings.output, "Output folder");
	}},
				{"Build",
					[this]
	{
		DrawBuild();
	}, "Build and Run Show in Explorer Windows x64 Vulkan", true}},
			buildGroup},
		{"AGENTS.md",
			{{"Instructions",
				[this]
	{
		instructions.Draw();
	}, "project AI Markdown skills", true}},
			"Ember"}};
	Load(true);
}

void WindowProjectSettings::DrawGameTime()
{
	ImGui::SeparatorText("Game time");
	ImGui::Text("Elapsed: %.3f s", GameTime::GetElapsed());
	ImGui::Text("Delta: %.6f s", GameTime::GetDeltaTime());
	ImGui::Text("Frames: %d", GameTime::GetFrameCount());
	ImGui::Text("Editor pause: %s", GameTime::IsPaused() ? "Yes" : "No");
}

void WindowProjectSettings::DrawWorldSpeed()
{
	float scale = WorldTime::RequestedScale();
	ImGui::BeginDisabled(!scene.Playing());
	if (ImGui::DragNumber("##speed", &scale, 0.01f, 0, WorldTime::maxScale, "x", ImGuiSliderFlags_AlwaysClamp))
	{
		WorldTime::SetScale(scale);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Set to zero to pause the world. Resets to 1x on Stop.");
}

void WindowProjectSettings::DrawWorldTime()
{
	ImGui::SeparatorText("World time");
	const WorldTime& world = WorldTime::Get();
	const double gameDelta = GameTime::GetDeltaTime();
	const double effective = gameDelta > 0 ? world.delta / gameDelta : 0;
	ImGui::Text("Elapsed: %.3f s", world.elapsed);
	ImGui::Text("Delta: %.6f s", world.delta);
	ImGui::Text("Frames: %d", world.frameCount);
	ImGui::Text("World pause: %s", world.scale == 0 ? "Yes" : "No");
	ImGui::Text("Effective speed: %.3fx", effective);
	ImGui::Text("Fixed steps this frame: %d", world.steps);
	ImGui::Text("Total fixed steps: %lld", world.fixedStepCount);
	ImGui::Text("Discarded time: %.6f s", world.droppedTime);
}

void WindowProjectSettings::Load(bool startup)
{
	try
	{
		settings = GameBuilder::LoadSettings();
		if (GameTime::IsStopped())
		{
			if (startup)
				PlayerAPI::Configure(settings.game);
			else
				PlayerAPI::ApplySettings(settings.game);
		}
		loaded = true;
		status.clear();
	}
	catch (const std::exception& e)
	{
		Report(std::string("Cannot read BuildSettings.json. ") + e.what(), true);
	}
}

void WindowProjectSettings::SavePending()
{
	if (!loaded || !dirty)
		return;
	dirty = saveFailed = false;
	pendingInput = 0;
	try
	{
		if (ProjectHistory::current)
			ProjectHistory::current->CheckSettings();
		settings.game.ValidateLayers();
		settings.game.ValidatePhysics();
		GameBuilder::SaveSettings(settings);
		if (GameTime::IsStopped())
			PlayerAPI::ApplySettings(settings.game);
		status.clear();
	}
	catch (const std::exception& e)
	{
		saveFailed = true;
		Report(std::string("Cannot save BuildSettings.json. ") + e.what(), true);
	}
}

bool WindowProjectSettings::DrawStatus()
{
	if (status.empty())
		return true;
	ImGui::PushStyleColor(ImGuiCol_Text, failed ? EditorTheme::Error : EditorTheme::Success);
	ImGui::TextWrapped("%s", status.c_str());
	ImGui::PopStyleColor();
	if (!loaded && ImGui::Button("Retry loading"))
		Load();
	if (saveFailed && ImGui::Button("Retry saving"))
		dirty = true;
	return true;
}

void WindowProjectSettings::DrawText(std::string& value, const char* picker)
{
	if (picker)
		ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() * 1.8f);
	if (ImGui::InputText("##value", &value))
	{
		dirty = true;
		pendingInput = ImGui::GetActiveID();
	}
	if (picker)
	{
		ImGui::SameLine();
		if (ImGui::Button("..."))
			Choose(picker);
		ImGui::SetItemTooltip("Choose %s", picker);
	}
}

void WindowProjectSettings::Report(std::string message, bool error)
{
	failed = error;
	status = std::move(message);
	LOG(error ? LOG_TYPE::ERRO : LOG_TYPE::SUCCESS, "%s", status.c_str());
}

void WindowProjectSettings::Build(bool run)
{
	if (loaded && settings.game.graphics.pipeline != ProjectGraphicsPipeline())
	{
		OpenCategory("Graphics");
		Report("Restart the engine to activate the selected rendering pipeline before building.", true);
		return;
	}
	if (loaded && ProjectHistory::current && !ProjectHistory::current->ReadyToBuild(run))
		return;
	OpenCategory("General");
	if (!loaded)
		return;
	try
	{
		if (ProjectHistory::current)
			ProjectHistory::current->CheckSettings();
		GameBuilder::SaveSettings(settings);
		dirty = saveFailed = false;
		pendingInput = 0;
		Authoring::Result result = Authoring::GetProject().Build(settings);
		if (!result.ok)
			throw std::runtime_error(result.Message());
		lastBuild = result.data.at("executable").get<std::string>();
		if (run)
			GameBuilder::Launch(lastBuild);
		Report((run ? "Launched " : "Built ") + lastBuild.string(), false);
	}
	catch (const std::exception& e)
	{
		Report(e.what(), true);
	}
}

void WindowProjectSettings::AddScene(const std::string& path)
{
	dirty = true;
	std::vector<std::string>& scenes = settings.game.scenes;
	std::vector<std::string>::iterator found = std::find(scenes.begin(), scenes.end(), path);
	selectedScene = int(found - scenes.begin());
	if (found == scenes.end())
		scenes.push_back(path);
	std::erase(settings.disabledScenes, path);
}

void WindowProjectSettings::Choose(const std::string& action)
{
	if (!dialog.empty())
		return;
	dialog = action;
	IGFD::FileDialogConfig config;
	config.path = fs::is_directory("Assets/Scenes") ? "Assets/Scenes" : "Assets";
	const char* filter = ".sc";
	if (action == "Output folder")
	{
		config.path = ".";
		filter = nullptr;
	}
	else if (action == "Application icon")
	{
		config.path = ".";
		filter = ".ico";
	}
	else if (action == "Save Scene As")
		config.flags = ImGuiFileDialogFlags_ConfirmOverwrite;
	else
		config.flags = ImGuiFileDialogFlags_ReadOnlyFileNameField;
	config.flags |= ImGuiFileDialogFlags_Modal;
	ImGuiFileDialog::Instance()->OpenDialog(action, action, filter, config);
}

void WindowProjectSettings::HandleDialog()
{
	IGFD::FileDialog* picker = ImGuiFileDialog::Instance();
	if (dialog.empty() || !picker->Display(dialog, ImGuiWindowFlags_NoCollapse, {540, 360}))
		return;
	const std::string action = dialog;
	bool sceneSaved = false;
	std::string sceneSaveError;
	try
	{
		if (picker->IsOk())
		{
			if (action == "Output folder" || action == "Application icon")
				dirty = true;
			if (action == "Output folder")
				settings.output = picker->GetCurrentPath();
			else if (action == "Application icon")
				settings.icon = picker->GetFilePathName();
			else
			{
				const std::string selected = picker->GetFilePathName();
				const std::u8string relative = fs::relative(std::u8string(selected.begin(), selected.end())).generic_u8string();
				const std::string path(relative.begin(), relative.end());
				if (!SceneFormat::IsAssetPath(path))
				{
					throw std::runtime_error("Choose a .sc file in a project asset folder.");
				}
				if (action == "Add Scene")
					AddScene(path);
				else if (action == "Open Scene")
					ProjectHistory::current->Switch(path);
				else
				{
					Authoring::Result result = Authoring::GetProject().SceneFile(scene, path, action == "Save Scene As");
					if (!result.ok)
					{
						sceneError = result.Message();
						sceneSaveError = sceneError;
					}
					else if (action == "Save Scene As")
						sceneSaved = true;
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		sceneError = e.what();
		sceneSaveError = sceneError;
	}
	picker->Close();
	dialog.clear();
	if (action == "Save Scene As" && sceneSaveFinished)
	{
		std::function<void(bool, const std::string&)> finished = std::move(sceneSaveFinished);
		sceneSaveFinished = {};
		finished(sceneSaved, sceneSaveError);
	}
}

void WindowProjectSettings::SaveCurrent()
{
	if (scene.editingPrefab)
	{
		PrefabEditor::RequestSave();
		return;
	}
	if (scene.CurrentPath().empty())
	{
		Choose("Save Scene As");
		return;
	}
	Authoring::Result result = Authoring::GetProject().SceneFile(scene, scene.CurrentPath(), true);
	if (!result.ok)
		sceneError = result.Message();
}

void WindowProjectSettings::FileMenu()
{
	ImGui::BeginDisabled(scene.Playing());
	ImGui::BeginDisabled(scene.Locked());
	for (bool create : {true, false})
	{
		if (ImGui::MenuItem(create ? "New Scene" : "Open Scene..."))
		{
			if (create)
				ProjectHistory::current->Switch({});
			else
				Choose("Open Scene");
		}
		if (scene.Locked() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			ImGui::SetTooltip("Return from prefab editing before switching scenes.");
		}
	}
	ImGui::EndDisabled();
	if (ImGui::MenuItem(scene.editingPrefab ? "Save Prefab" : "Save Scene", "Ctrl+S"))
		SaveCurrent();
	if (ImGui::MenuItem("Save Scene As...", nullptr, false, !scene.Locked()))
		Choose("Save Scene As");
	ImGui::EndDisabled();
	ImGui::Separator();
	if (ImGui::MenuItem("Build Settings...", "Ctrl+Shift+B"))
		OpenCategory("General");
	if (ImGui::MenuItem("Build Game"))
		Build(false);
	if (ImGui::MenuItem("Build and Run", "Ctrl+B"))
		Build(true);
	ImGui::Separator();
}

// Keep action buttons reachable when docked in a narrow panel.
static void SameLineIfFits(const char* label)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	const float width = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2 + style.ItemSpacing.x;
	if (ImGui::GetItemRectMax().x + width <= right)
		ImGui::SameLine();
}

void WindowProjectSettings::DrawPipeline()
{
	GraphicsSettings& graphics = settings.game.graphics;
	const GraphicsPipeline running = ProjectGraphicsPipeline();
	ImGui::SeparatorText("Rendering pipeline");
	ImGui::BeginDisabled(!GameTime::IsStopped());
	GraphicsPipeline next = graphics.pipeline;
	if (ImGui::GraphicsPipelineCombo("##pipeline", next))
	{
		graphics.SetPipeline(next);
		dirty = true;
	}
	if (running != graphics.pipeline)
	{
		ImGui::TextWrapped("%s is running. Restart the engine to activate %s and edit its profiles.", GraphicsPipelineName(running),
			GraphicsPipelineName(graphics.pipeline));
		if (ImGui::Button("Keep current pipeline"))
		{
			graphics.SetPipeline(running);
			dirty = true;
		}
	}
	else
	{
		ImGui::TextWrapped("Applies to the whole project. Changing the pipeline requires an engine restart.");
	}
	ImGui::EndDisabled();
}

void WindowProjectSettings::DrawProfiles()
{
	GraphicsSettings& graphics = settings.game.graphics;
	if (graphics.pipeline != ProjectGraphicsPipeline())
		return;
	ImGui::SeparatorText("Graphics profiles");
	ImGui::BeginDisabled(!GameTime::IsStopped());
	if (ImGui::BeginCombo("##preview", graphics.Active().name.c_str()))
	{
		for (const GraphicsProfile& profile : graphics.profiles)
		{
			if (profile.pipeline != graphics.pipeline)
				continue;
			ImGui::PushID(profile.id.c_str());
			const bool selected = graphics.Active().id == profile.id;
			std::string label = profile.name;
			if (profile.startup)
				label += "  (Default)";
			else if (profile.includeInBuild)
				label += "  (In build)";
			if (ImGui::Selectable(label.c_str(), selected) && !selected && graphics.Select(profile.id))
			{
				PlayerAPI::ApplySettings(settings.game);
			}
			if (selected)
				ImGui::SetItemDefaultFocus();
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("Preview any profile of this pipeline. Set as Default changes the game startup profile.");
	DrawProfileActions();
	GraphicsProfile& active = graphics.Active();
	if (active.startup)
	{
		ImGui::TextDisabled("Default profile. Always included in builds.");
	}
	else
	{
		if (ImGui::Button("Set as Default"))
		{
			graphics.SetDefault(active.id);
			dirty = true;
		}
		SameLineIfFits("Include in Build   ");
		dirty |= ImGui::Checkbox("Include in Build", &active.includeInBuild);
	}
	ImGui::EndDisabled();
}

void WindowProjectSettings::DrawProfileActions()
{
	GraphicsSettings& graphics = settings.game.graphics;
	const GraphicsProfile& active = graphics.Active();
	const bool only = std::ranges::none_of(graphics.profiles, [&](const GraphicsProfile& item)
	{
		return item.pipeline == graphics.pipeline && item.id != active.id;
	});
	for (std::string_view action : {"New", "Duplicate", "Rename", "Delete"})
	{
		const bool remove = action == "Delete";
		const bool rename = action == "Rename";
		const bool duplicate = action == "Duplicate";
		if (action != "New")
			SameLineIfFits(action.data());
		const std::string title = std::string(action) + " graphics profile";
		ImGui::BeginDisabled(remove && only);
		if (ImGui::Button(action.data()))
		{
			profileName = rename ? active.name : duplicate ? active.name + " Copy" : "";
			ImGui::OpenPopup(title.c_str());
		}
		ImGui::EndDisabled();
		if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			continue;
		bool valid = true;
		bool enter = false;
		if (remove)
		{
			ImGui::Text("Delete profile \"%s\"?", active.name.c_str());
		}
		else
		{
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(20 * ImGui::GetFontSize());
			enter = ImGui::InputText("Name", &profileName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			valid = profileName.find_first_not_of(" \t\r\n") != std::string::npos;
			if (valid &&
				std::ranges::any_of(graphics.profiles, [&](const GraphicsProfile& item)
			{
				return item.pipeline == graphics.pipeline && item.name == profileName && (!rename || item.id != active.id);
			}))
			{
				valid = false;
				ImGui::TextDisabled("This pipeline already has a profile with that name.");
			}
		}
		ImGui::BeginDisabled(!valid);
		const bool commit = ImGui::Button(remove ? "Delete" : rename ? "Rename" : "Create") || enter;
		ImGui::EndDisabled();
		if (commit && valid)
		{
			if (remove)
			{
				const std::string id = active.id;
				graphics.Remove(id);
			}
			else if (rename)
				graphics.Active().name = profileName;
			else
				graphics.Create(profileName, duplicate);
			dirty = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		break;
	}
}

void WindowProjectSettings::ApplyChoice()
{
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	chosen = !picker.Cancelling();
	if (GameTime::IsStopped())
		PlayerAPI::ApplySettings(settings.game);
	picker.WhenDone("Project settings", [this]
	{
		if (chosen)
			dirty = true;
		chosen = false;
		SavePending();
	});
}

void WindowProjectSettings::DrawPostProcessing(std::string& id)
{
	if (Inspector::AssetField("Default post-processing", id, RESOURCE_TYPE::RENDER_PROFILE))
		ApplyChoice();
	ImGui::SetItemTooltip("Used by every scene without its own post-processing asset.");
}

void WindowProjectSettings::DrawProfileSettings()
{
	GraphicsSettings& graphics = settings.game.graphics;
	if (graphics.pipeline != ProjectGraphicsPipeline())
		return;
	GraphicsProfile& profile = graphics.Active();
	ImGui::PushID(profile.id.c_str());
	ImGui::SeparatorText(GraphicsPipelineName(graphics.pipeline));
	ImGui::TextDisabled("Editing %s", profile.name.c_str());
	ImGui::BeginDisabled(!GameTime::IsStopped());
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .5f);
	DrawPostProcessing(profile.postProcessing);
	if (graphics.pipeline == GraphicsPipeline::Polyx)
	{
		DrawPolyxQuality(profile.polyx);
	}
	else
	{
		if (graphics.pipeline == GraphicsPipeline::RayTracing)
			DrawRayQuality(profile.rays);
		DrawForwardQuality(profile.quality);
	}
	if (ImGui::CollapsingHeader("Lighting budgets", ImGuiTreeNodeFlags_DefaultOpen))
	{
		dirty |=
			ImGui::SliderInt("GI probes per frame", &profile.giBudget, 1, Graphics::irradianceCapacity, "%d", ImGuiSliderFlags_AlwaysClamp);
		dirty |= ImGui::SliderInt("Volumetric steps", &profile.volumeSteps, 4, 64, "%d", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Set up the atmosphere, fog and indirect lighting in the Lighting window.");
	}
	ImGui::PopItemWidth();
	ImGui::EndDisabled();
	ImGui::PopID();
}

void WindowProjectSettings::DrawScenes()
{
	ImGui::SeparatorText("Scenes in build");
	ImGui::TextWrapped("Builds use saved scenes and materials. The first checked scene starts the game.");
	std::vector<std::string>& scenes = settings.game.scenes;
	if (ImGui::BeginListBox("##scenes", {-1, ImGui::GetTextLineHeightWithSpacing() * 5}))
	{
		int buildIndex = 0;
		for (int i = 0; i < int(scenes.size()); ++i)
		{
			ImGui::PushID(i);
			std::vector<std::string>& disabled = settings.disabledScenes;
			bool enabled = std::find(disabled.begin(), disabled.end(), scenes[i]) == disabled.end();
			if (ImGui::Checkbox("##enabled", &enabled))
			{
				dirty = true;
				if (enabled)
					std::erase(disabled, scenes[i]);
				else
					disabled.push_back(scenes[i]);
			}
			ImGui::SameLine();
			std::string label = (enabled ? std::to_string(buildIndex) : "-") + "   " + scenes[i];
			if (enabled && buildIndex++ == 0)
				label += "   (Startup)";
			if (ImGui::Selectable(label.c_str(), selectedScene == i))
				selectedScene = i;
			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	ImGui::BeginDisabled(scene.CurrentPath().empty());
	if (ImGui::Button("Add Open Scene"))
		AddScene(scene.CurrentPath());
	ImGui::EndDisabled();
	SameLineIfFits("Add Scene...");
	if (ImGui::Button("Add Scene..."))
		Choose("Add Scene");
	SameLineIfFits("Remove");
	ImGui::BeginDisabled(selectedScene < 0);
	if (ImGui::Button("Remove"))
	{
		dirty = true;
		std::erase(settings.disabledScenes, scenes[selectedScene]);
		scenes.erase(scenes.begin() + selectedScene);
		selectedScene = -1;
	}
	ImGui::EndDisabled();
	SameLineIfFits("Up");
	ImGui::BeginDisabled(selectedScene < 1);
	if (ImGui::Button("Up"))
	{
		dirty = true;
		std::swap(scenes[selectedScene], scenes[selectedScene - 1]);
		--selectedScene;
	}
	ImGui::EndDisabled();
	SameLineIfFits("Down");
	ImGui::BeginDisabled(selectedScene < 0 || selectedScene + 1 >= int(scenes.size()));
	if (ImGui::Button("Down"))
	{
		dirty = true;
		std::swap(scenes[selectedScene], scenes[selectedScene + 1]);
		++selectedScene;
	}
	ImGui::EndDisabled();
}

void WindowProjectSettings::DrawResources()
{
	if (ImGui::CollapsingHeader("Additional resources"))
	{
		ImGui::TextWrapped("Include assets loaded dynamically. Scene dependencies are included automatically.");
		std::vector<std::string>& ids = settings.include;
		std::map<std::string, Resource*>& resources = ResourceProperties::Instance()->resources;
		for (std::pair<const std::string, Resource*>& idEntry : resources)
		{
			const std::string& id = idEntry.first;
			Resource*& resource = idEntry.second;
			if (!resource || resource->GetAssetsFile().empty() || resource->GetType() == RESOURCE_TYPE::UNKNOWN ||
				resource->GetType() == RESOURCE_TYPE::SCENE || resource->GetType() == RESOURCE_TYPE::SCRIPT ||
				IsEditorDocument(resource->GetType()))
				continue;
			std::vector<std::string>::iterator match = std::find(ids.begin(), ids.end(), id);
			bool enabled = match != ids.end();
			if (ImGui::Checkbox((resource->GetAssetsFile() + "##" + id).c_str(), &enabled))
			{
				dirty = true;
				if (enabled)
					ids.push_back(id);
				else
					ids.erase(match);
			}
		}
		if (ImGui::Button("Clear additional resources"))
		{
			ids.clear();
			dirty = true;
		}
	}
}

void WindowProjectSettings::DrawCollisionMatrix()
{
	ImGui::TextWrapped("Checked layers collide with each other. Name more layers on the Layers page.");
	std::vector<std::array<int, 2>>& ignored = settings.game.ignoredCollisions;
	const std::array<std::string, 32>& layers = settings.game.layers;
	std::vector<int> named;
	for (int i = 0; i < int(layers.size()); ++i)
	{
		if (!layers[i].empty())
			named.push_back(i);
	}
	const ImGuiTableFlags flags = ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_HighlightHoveredColumn;
	if (!ImGui::BeginTable("##collisions", int(named.size()) + 1, flags, {0, ImGui::GetFrameHeightWithSpacing() * (named.size() + 6)}))
		return;
	ImGui::TableSetupScrollFreeze(1, 0);
	ImGui::TableSetupColumn("##layer", ImGuiTableColumnFlags_NoHide);
	for (std::reverse_iterator<std::vector<int>::iterator> column = named.rbegin(); column != named.rend(); ++column)
	{
		ImGui::TableSetupColumn(layers[*column].c_str(), ImGuiTableColumnFlags_AngledHeader);
	}
	ImGui::TableAngledHeadersRow();
	for (int row : named)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(layers[row].c_str());
		// Each pair appears once, like a triangle.
		for (std::reverse_iterator<std::vector<int>::iterator> column = named.rbegin(); column != named.rend() && *column >= row; ++column)
		{
			ImGui::TableNextColumn();
			ImGui::PushID(row * 32 + *column);
			auto match = [&](const std::array<int, 2>& pair)
			{
				return pair == std::array{row, *column} || pair == std::array{*column, row};
			};
			bool collides = std::ranges::none_of(ignored, match);
			if (ImGui::Checkbox("##collides", &collides))
			{
				dirty = true;
				if (collides)
					std::erase_if(ignored, match);
				else
					ignored.push_back({row, *column});
			}
			ImGui::SetItemTooltip("%s and %s", layers[row].c_str(), layers[*column].c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndTable();
}

void WindowProjectSettings::DrawBuild()
{
	ImGui::SeparatorText("Windows x64 / Vulkan");
	const bool pending = settings.game.graphics.pipeline != ProjectGraphicsPipeline();
	if (pending)
		ImGui::TextWrapped("Restart the engine to apply the pipeline change before building.");
	ImGui::BeginDisabled(pending);
	if (ImGui::Button("Build"))
		Build(false);
	SameLineIfFits("Build and Run");
	if (ImGui::Button("Build and Run"))
		Build(true);
	ImGui::EndDisabled();
	if (!lastBuild.empty())
	{
		SameLineIfFits("Show in Explorer");
		if (ImGui::Button("Show in Explorer"))
		{
			ShellExecuteW(nullptr, L"open", lastBuild.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		}
	}
}

void WindowProjectSettings::Shortcuts()
{
	if (!dialog.empty() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
		return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B))
		OpenCategory("General");
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B))
		Build(true);
	if (!ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) || scene.Playing())
		return;
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	if (picker.HasFocus())
	{
		picker.Finish([this]
		{
			SaveCurrent();
		});
		return;
	}
	if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive())
		return;
	if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::GetDragDropPayload())
		return;

	ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
	if (!focused)
		return;
	const std::string_view panel = focused->RootWindow->Name;
	if (panel == "Scene Editor" || panel == "##SceneFind" || panel == "Hierarchy" || panel == "Inspector")
	{
		picker.Finish([this]
		{
			SaveCurrent();
		});
	}
}

void WindowProjectSettings::Dialogs()
{
	HandleDialog();
	// Commit once on focus loss, including a direct switch between two text fields.
	const bool typing = pendingInput && ImGui::GetActiveID() == pendingInput;
	if (!typing && !Inspector::ObjectPicker::Instance().Trying())
		SavePending();
	if (!sceneError.empty())
		ImGui::OpenPopup("Scene error");
	if (ImGui::BeginPopupModal("Scene error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(sceneError.c_str());
		if (ImGui::Button("OK"))
		{
			sceneError.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

const char* WindowProjectSettings::SettingsKey() const
{
	return "ProjectSettings";
}

bool WindowProjectSettings::PageEnabled(const Category& page) const
{
	return loaded || (page.group && strcmp(page.group, "Ember") == 0);
}
