#include "AudioEditor.h"
#include "WindowProjectSettings.h"
#include "Authoring.h"
#include "EditorTheme.h"
#include "ModuleScene.h"
#include "GameTime.h"
#include "PlayerAPI.h"
#include "PrefabEditor.h"
#include "SceneFormat.h"
#include "ModuleResources.h"
#include "ImGuiUtilities.h"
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
	auto changed = [this] { dirty = true; };
	static constexpr char buildGroup[] = "Build Settings";
	categories = {
		{"Game UI",
		 {{"Rendering backend",
		   [this]
		   {
			   if (ImGui::BeginCombo("##backend", settings.game.uiBackend.c_str()))
			   {
				   for (auto label : {"GPU", "CPU"})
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
			   auto& id = settings.game.uiTheme;
			   auto* pool = ResourceProperties::Instance();
			   auto* theme = pool->Find<Resource>(id.c_str());
			   if (!ImGui::BeginCombo("##theme", theme ? theme->GetName().c_str() : "Default"))
				   return;
			   if (ImGui::Selectable("Default", id.empty()))
			   {
				   id.clear();
				   dirty = true;
			   }
			   for (auto& [key, asset] : pool->resources)
			   {
				   if (!asset || asset->GetType() != RESOURCE_TYPE::UI_THEME)
					   continue;
				   if (ImGui::Selectable((asset->GetName() + "##" + key).c_str(), key == id))
				   {
					   id = key;
					   dirty = true;
				   }
			   }
			   ImGui::EndCombo();
		   }},
		  {"UI scale",
		   [this]
		   {
			   if (ImGui::SliderFloat("##scale", &settings.game.uiScale, .5f, 3.f))
				   dirty = true;
		   }},
		  Toggle("Reduced motion", settings.game.reducedMotion, changed)}},
		{"Player", {{"Product name", [this] { DrawText(settings.game.product); }}, {"Company", [this] { DrawText(settings.game.company); }}, {"Version", [this] { DrawText(settings.game.version); }}, {"Application icon", [this] { DrawText(settings.icon, "Application icon"); }, ".ico"}}},
		{"Layers", {{"Layer names", [this]
					 {
						 auto& layers = settings.game.layers;
						 const auto defaults = GameConfig{}.layers;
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
					 },
					   "physics raycast mask", true}}},
		{"Rendering", {{"Default profile", [this]
		{
			if (ImGui::RenderProfileCombo("##renderProfile", settings.game.renderProfile))
				dirty = true;
		}, "rendering lighting style shader camera polyx"},
		{"Profile asset", [this]
		{
			auto& id = settings.game.renderProfileAsset;
			auto* pool = ResourceProperties::Instance();
			auto* profile = pool->Find<Resource>(id.c_str());
			const auto name = profile ? profile->GetName() : (id.empty() ? "None" : "Missing profile");
			if (!ImGui::BeginCombo("##renderProfileAsset", name.c_str())) return;
			if (ImGui::Selectable("None", id.empty()))
			{
				id.clear();
				dirty = true;
			}
			for (const auto& [key, asset] : pool->resources)
			{
				if (!asset || asset->GetType() != RESOURCE_TYPE::RENDER_PROFILE) continue;
				if (ImGui::Selectable((asset->GetName() + "##" + key).c_str(), key == id))
				{
					id = key;
					dirty = true;
				}
			}
			ImGui::EndCombo();
		}, "rendering materials full screen effects profile palette"},
		{"Standard 3D quality", [this]
		{
			auto& quality = settings.game.standardQuality;
			dirty |= ImGui::SliderFloat("Render scale", &quality.renderScale, .5f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			dirty |= ImGui::Checkbox("Dynamic resolution", &quality.dynamicResolution);
			if (quality.dynamicResolution)
			{
				dirty |= ImGui::SliderFloat("Minimum scale", &quality.minRenderScale, .5f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				dirty |= ImGui::SliderFloat("GPU budget", &quality.frameBudget, 1, 100, "%.2f ms", ImGuiSliderFlags_AlwaysClamp);
			}
			dirty |= ImGui::Checkbox("Temporal upscaling", &quality.temporalUpscaling);
			ImGui::SetItemTooltip("Uses temporal anti-aliasing at full scale. Replaces MSAA and FXAA where supported.");
			const char* aa[] = {"Camera", "Off", "FXAA", "MSAA 2x", "MSAA 4x"};
			int index = quality.antiAliasing == 4 ? 4 : quality.antiAliasing + 1;
			if (ImGui::Combo("Anti-aliasing", &index, aa, IM_ARRAYSIZE(aa)))
			{
				quality.antiAliasing = index == 4 ? 4 : index - 1;
				dirty = true;
			}
			const char* caps[] = {"Per light", "128", "256", "512", "1024"};
			int limit = 0;
			while (limit < 4 && quality.shadowResolution > (64 << limit)) ++limit;
			if (ImGui::Combo("Shadow limit", &limit, caps, IM_ARRAYSIZE(caps)))
			{
				quality.shadowResolution = limit ? 64 << limit : 0;
				dirty = true;
			}
			if (ImGui::DragFloat("Shadow range", &quality.shadowDistance, .5f, 0, 1e6f, "%.1f m", ImGuiSliderFlags_AlwaysClamp))
			{
				if (quality.shadowDistance < .1f) quality.shadowDistance = 0;
				dirty = true;
			}
			ImGui::SetItemTooltip("Zero keeps each light's shadow distance.");
			dirty |= ImGui::Checkbox("Cache static shadows", &quality.cacheShadows);
			dirty |= ImGui::SliderFloat("Soft shadows (PCSS)", &quality.softShadows, 0, 12, "%.1f texels", ImGuiSliderFlags_AlwaysClamp);
			dirty |= ImGui::SliderFloat("Sun contact shadows", &quality.contactShadows, 0, 2, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
			dirty |= ImGui::SliderFloat("Screen reflections", &quality.screenReflections, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			dirty |= ImGui::Checkbox("Ground-truth AO (GTAO)", &quality.gtao);
			dirty |= ImGui::SliderFloat("Ambient occlusion", &quality.ambientOcclusion, 0, 2, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			if (quality.ambientOcclusion > 0)
			{
				dirty |= ImGui::DragFloat("Occlusion radius", &quality.occlusionRadius, .01f, .01f, 10.f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
				dirty |= ImGui::SliderInt("Occlusion samples", &quality.occlusionSamples, 4, 16, "%d", ImGuiSliderFlags_AlwaysClamp);
			}
		}, "resolution shadows MSAA FXAA SSAO", true}}},
		{"Time", {
			{"Game time", [this] { DrawGameTime(); }, "elapsed delta frame count pause", true},
			{"World speed", [this] { DrawWorldSpeed(); }, "simulation scale multiplier pause"},
			{"World time", [this] { DrawWorldTime(); }, "elapsed delta frame count fixed steps effective speed dropped pause", true}
		}},
		{"Audio", {{"Playback", [this]
		{
			if (AudioEditor::Settings(settings.game)) dirty = true;
		}, "sample rate buffer active virtual voices doppler music crossfade", true}}},
		{"Physics", {{"Gravity", [this]
					  {
						  if (ImGui::DragFloat3("##gravity", settings.game.gravity.data(), 0.05f, -1e6f, 1e6f, "%.2f m/s2", ImGuiSliderFlags_AlwaysClamp))
						  {
							  dirty = true;
							  pendingInput = ImGui::GetActiveID();
						  }
					  },
						"physics acceleration metres"},
						{"Layer collisions", [this] { DrawCollisionMatrix(); }, "physics collision matrix ignore", true}}},
		{"General", {{"Scenes in build", [this] { DrawScenes(); }, "startup add open scene remove up down", true}, {"Additional resources", [this] { DrawResources(); }, "assets clear", true}, Toggle("Development build", settings.game.development, changed), Toggle("Include debug symbols", settings.symbols, changed), Toggle("Compress game data", settings.game.compressed, changed), {"Output folder", [this] { DrawText(settings.output, "Output folder"); }}, {"Build", [this] { DrawBuild(); }, "Build and Run Show in Explorer Windows x64 Vulkan", true}}, buildGroup}, {"Display", {{"Resolution", [this]
																																																																																																																																																	{
																																																																																																																																																		auto& game = settings.game;
																																																																																																																																																		int size[] = {game.width, game.height};
																																																																																																																																																		if (ImGui::InputInt2("##size", size))
																																																																																																																																																		{
																																																																																																																																																			game.width = size[0];
																																																																																																																																																			game.height = size[1];
																																																																																																																																																			dirty = true;
																																																																																																																																																			pendingInput = ImGui::GetActiveID();
																																																																																																																																																		}
																																																																																																																																																	},
																																																																																																																																																	   "width height"},
																																																																																																																																																	  {"Window mode", [this]
																																																																																																																																																	   {
																																																																																																																																																		   auto& mode = settings.game.mode;
																																																																																																																																																		   if (ImGui::BeginCombo("##mode", mode.c_str()))
																																																																																																																																																		   {
																																																																																																																																																			   for (auto option : {"Windowed", "Borderless", "Fullscreen"})
																																																																																																																																																			   {
																																																																																																																																																				   if (ImGui::Selectable(option, mode == option))
																																																																																																																																																				   {
																																																																																																																																																					   mode = option;
																																																																																																																																																					   dirty = true;
																																																																																																																																																				   }
																																																																																																																																																			   }
																																																																																																																																																			   ImGui::EndCombo();
																																																																																																																																																		   }
																																																																																																																																																	   },
																																																																																																																																																		  "Windowed Borderless Fullscreen"},
																																																																																																																																																	  Toggle("VSync", settings.game.vsync, changed)},
																																																																																																																																														  buildGroup},
		{"AGENTS.md", {{"Instructions", [this] { instructions.Draw(); }, "project AI Markdown skills", true}}, "Ember"}};
	Load();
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
	if (ImGui::DragFloat("##speed", &scale, 0.01f, 0, WorldTime::maxScale, "%.3fx", ImGuiSliderFlags_AlwaysClamp))
	{
		WorldTime::SetScale(scale);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Set to zero to pause the world. Resets to 1x on Stop.");
}

void WindowProjectSettings::DrawWorldTime()
{
	ImGui::SeparatorText("World time");
	const auto& world = WorldTime::Get();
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

void WindowProjectSettings::Load()
{
	try
	{
		settings = GameBuilder::LoadSettings();
		if (GameTime::IsStopped())
			PlayerAPI::Configure(settings.game);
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
	if (!loaded || !dirty) return;
	dirty = saveFailed = false;
	pendingInput = 0;
	try
	{
		if (ProjectHistory::current) ProjectHistory::current->CheckSettings();
		settings.game.ValidateLayers();
		settings.game.ValidatePhysics();
		GameBuilder::SaveSettings(settings);
		if (GameTime::IsStopped())
			PlayerAPI::Configure(settings.game);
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
	if (status.empty()) return true;
	ImGui::PushStyleColor(ImGuiCol_Text, failed ? EditorTheme::Error : EditorTheme::Success);
	ImGui::TextWrapped("%s", status.c_str());
	ImGui::PopStyleColor();
	if (!loaded && ImGui::Button("Retry loading")) Load();
	if (saveFailed && ImGui::Button("Retry saving")) dirty = true;
	return true;
}

void WindowProjectSettings::DrawText(std::string& value, const char* picker)
{
	if (picker) ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() * 1.8f);
	if (ImGui::InputText("##value", &value))
	{
		dirty = true;
		pendingInput = ImGui::GetActiveID();
	}
	if (picker)
	{
		ImGui::SameLine();
		if (ImGui::Button("...")) Choose(picker);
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
	if (loaded && ProjectHistory::current && !ProjectHistory::current->ReadyToBuild(run)) return;
	OpenCategory("General");
	if (!loaded) return;
	try
	{
		if (ProjectHistory::current) ProjectHistory::current->CheckSettings();
		GameBuilder::SaveSettings(settings);
		dirty = saveFailed = false;
		pendingInput = 0;
		auto result = Authoring::GetProject().Build(settings);
		if (!result.ok) throw std::runtime_error(result.Message());
		lastBuild = result.data.at("executable").get<std::string>();
		if (run) GameBuilder::Launch(lastBuild);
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
	auto& scenes = settings.game.scenes;
	auto found = std::find(scenes.begin(), scenes.end(), path);
	selectedScene = int(found - scenes.begin());
	if (found == scenes.end()) scenes.push_back(path);
	std::erase(settings.disabledScenes, path);
}

void WindowProjectSettings::Choose(const std::string& action)
{
	if (!dialog.empty()) return;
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
	else if (action == "Save Scene As") config.flags = ImGuiFileDialogFlags_ConfirmOverwrite;
	else config.flags = ImGuiFileDialogFlags_ReadOnlyFileNameField;
	config.flags |= ImGuiFileDialogFlags_Modal;
	ImGuiFileDialog::Instance()->OpenDialog(action, action, filter, config);
}

void WindowProjectSettings::HandleDialog()
{
	auto picker = ImGuiFileDialog::Instance();
	if (dialog.empty() || !picker->Display(dialog, ImGuiWindowFlags_NoCollapse, {540, 360})) return;
	try
	{
		if (picker->IsOk())
		{
			if (dialog == "Output folder" || dialog == "Application icon") dirty = true;
			if (dialog == "Output folder") settings.output = picker->GetCurrentPath();
			else if (dialog == "Application icon") settings.icon = picker->GetFilePathName();
			else
			{
				const auto selected = picker->GetFilePathName();
				const auto relative = fs::relative(std::u8string(selected.begin(), selected.end())).generic_u8string();
				const std::string path(relative.begin(), relative.end());
				if (!SceneFormat::IsAssetPath(path))
				{
					throw std::runtime_error("Choose a .sc file in a project asset folder.");
				}
				if (dialog == "Add Scene") AddScene(path);
				else if (dialog == "Open Scene") ProjectHistory::current->Switch(path);
				else
				{
					auto result = Authoring::GetProject().SceneFile(scene, path, dialog == "Save Scene As");
					if (!result.ok) sceneError = result.Message();
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		sceneError = e.what();
	}
	picker->Close();
	dialog.clear();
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
	auto result = Authoring::GetProject().SceneFile(scene, scene.CurrentPath(), true);
	if (!result.ok) sceneError = result.Message();
}

void WindowProjectSettings::FileMenu()
{
	ImGui::BeginDisabled(scene.Playing());
	ImGui::BeginDisabled(scene.Locked());
	for (bool create : {true, false})
	{
		if (ImGui::MenuItem(create ? "New Scene" : "Open Scene..."))
		{
			if (create) ProjectHistory::current->Switch({});
			else Choose("Open Scene");
		}
		if (scene.Locked() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			ImGui::SetTooltip("Return from prefab editing before switching scenes.");
		}
	}
	ImGui::EndDisabled();
	if (ImGui::MenuItem(scene.editingPrefab ? "Save Prefab" : "Save Scene", "Ctrl+S")) SaveCurrent();
	if (ImGui::MenuItem("Save Scene As...", nullptr, false, !scene.Locked())) Choose("Save Scene As");
	ImGui::EndDisabled();
	ImGui::Separator();
	if (ImGui::MenuItem("Build Settings...", "Ctrl+Shift+B")) OpenCategory("General");
	if (ImGui::MenuItem("Build Game")) Build(false);
	if (ImGui::MenuItem("Build and Run", "Ctrl+B")) Build(true);
	ImGui::Separator();
}

// Keep action buttons reachable when docked in a narrow panel.
static void SameLineIfFits(const char* label)
{
	const auto& style = ImGui::GetStyle();
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	const float width = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2 + style.ItemSpacing.x;
	if (ImGui::GetItemRectMax().x + width <= right) ImGui::SameLine();
}

void WindowProjectSettings::DrawScenes()
{
	ImGui::SeparatorText("Scenes in build");
	ImGui::TextWrapped("Builds use saved scenes and materials. The first checked scene starts the game.");
	auto& scenes = settings.game.scenes;
	if (ImGui::BeginListBox("##scenes", {-1, ImGui::GetTextLineHeightWithSpacing() * 5}))
	{
		int buildIndex = 0;
		for (int i = 0; i < int(scenes.size()); ++i)
		{
			ImGui::PushID(i);
			auto& disabled = settings.disabledScenes;
			bool enabled = std::find(disabled.begin(), disabled.end(), scenes[i]) == disabled.end();
			if (ImGui::Checkbox("##enabled", &enabled))
			{
				dirty = true;
				if (enabled) std::erase(disabled, scenes[i]);
				else disabled.push_back(scenes[i]);
			}
			ImGui::SameLine();
			auto label = (enabled ? std::to_string(buildIndex) : "-") + "   " + scenes[i];
			if (enabled && buildIndex++ == 0) label += "   (Startup)";
			if (ImGui::Selectable(label.c_str(), selectedScene == i)) selectedScene = i;
			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	ImGui::BeginDisabled(scene.CurrentPath().empty());
	if (ImGui::Button("Add Open Scene")) AddScene(scene.CurrentPath());
	ImGui::EndDisabled();
	SameLineIfFits("Add Scene...");
	if (ImGui::Button("Add Scene...")) Choose("Add Scene");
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
		auto& ids = settings.include;
		auto& resources = ResourceProperties::Instance()->resources;
		for (auto& [id, resource] : resources)
		{
			if (!resource || resource->GetAssetsFile().empty() || resource->GetType() == RESOURCE_TYPE::UNKNOWN ||
				resource->GetType() == RESOURCE_TYPE::SCENE || resource->GetType() == RESOURCE_TYPE::SCRIPT ||
				IsEditorDocument(resource->GetType())) continue;
			auto match = std::find(ids.begin(), ids.end(), id);
			bool enabled = match != ids.end();
			if (ImGui::Checkbox((resource->GetAssetsFile() + "##" + id).c_str(), &enabled))
			{
				dirty = true;
				if (enabled) ids.push_back(id);
				else ids.erase(match);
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
	auto& ignored = settings.game.ignoredCollisions;
	const auto& layers = settings.game.layers;
	std::vector<int> named;
	for (int i = 0; i < int(layers.size()); ++i)
	{
		if (!layers[i].empty()) named.push_back(i);
	}
	const ImGuiTableFlags flags = ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_HighlightHoveredColumn;
	if (!ImGui::BeginTable("##collisions", int(named.size()) + 1, flags, {0, ImGui::GetFrameHeightWithSpacing() * (named.size() + 6)})) return;
	ImGui::TableSetupScrollFreeze(1, 0);
	ImGui::TableSetupColumn("##layer", ImGuiTableColumnFlags_NoHide);
	for (auto column = named.rbegin(); column != named.rend(); ++column)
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
		for (auto column = named.rbegin(); column != named.rend() && *column >= row; ++column)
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
				if (collides) std::erase_if(ignored, match);
				else ignored.push_back({row, *column});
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
	if (ImGui::Button("Build")) Build(false);
	SameLineIfFits("Build and Run");
	if (ImGui::Button("Build and Run")) Build(true);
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
	if (!dialog.empty() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B)) OpenCategory("General");
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B)) Build(true);
	if (!ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) || scene.Playing()) return;
	if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive()) return;
	if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::GetDragDropPayload()) return;

	auto* focused = ImGui::GetCurrentContext()->NavWindow;
	if (!focused) return;
	const std::string_view panel = focused->RootWindow->Name;
	if (panel == "Scene" || panel == "Hierarchy" || panel == "Inspector") SaveCurrent();
}

void WindowProjectSettings::Dialogs()
{
	HandleDialog();
	// Commit once on focus loss, including a direct switch between two text fields.
	if (!pendingInput || ImGui::GetActiveID() != pendingInput) SavePending();
	if (!sceneError.empty()) ImGui::OpenPopup("Scene error");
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
