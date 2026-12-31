#include "AudioEditor.h"
#include "NumberField.h"
#include "InspectorReference.h"
#include "WindowConfiguration.h"

#include "Application.h"
#include <algorithm>
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleRenderer3D.h"
#include "ModuleCamera3D.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"

#include "ComponentCamera.h"
#include "GameObject.h"

#include "Graphics.h"
#include <SDL3/SDL.h>

#include "GPUDetect/DeviceId.h"
#include "ProjectHistory.h"

WindowConfiguration::WindowConfiguration(ModuleAI& ai, bool enabled) : WindowSettings(enabled)
{
	name = "Configuration";

	nativeWindowProps = NativeWindowProperties::Instance();
	rProps = RenderProperties::Instance();
	eProps = EditorProperties::Instance();
	cProps = CameraProperties::Instance();
	resProps = ResourceProperties::Instance();
	time = Time::Instance();

	GetCaps();

	vRamBudget = 0;
	vRamCurrentUsage = 0;
	vRamAvailable = 0;
	vRamReserve = 0;

	ram = SDL_GetSystemRAM();

	cpuCount = SDL_GetNumLogicalCPUCores();

	cache = SDL_GetCPUCacheLineSize();

	getGraphicsDeviceInfo(0, 0, 0, &vRamBudget, &vRamCurrentUsage, &vRamAvailable, &vRamReserve);

	auto toggle = [](const char* label, bool& value, std::function<void()> apply = {})
	{
		return Toggle(label, value, [label, &value, apply]
		{
			if (apply) apply();
			LOG(LOG_TYPE::ENGINE, "%s '%s'", label, value ? "ON" : "OFF");
		});
	};
	static constexpr auto diagnostics = "Diagnostics";
	static constexpr auto assistant = "Ember";
	categories = {
		{"Editor", {{"Undo / Redo history length", []
					 {
						 if (ProjectHistory::current) ProjectHistory::current->Configure(false);
					 },
						"operations Ctrl Z Ctrl Y"},
					   {"Editor theme", [this] { DrawTheme(); }, "Lightsteam Ember Light mode Dark mode Classic mode"}}},
		{"General", {{"Task history per conversation", []
					  {
						  if (ProjectHistory::current) ProjectHistory::current->Configure(true);
					  },
						 "Ember undo redo tasks"},
						{"AI", [this, &ai] { ember.Draw(ai); }, "provider profile API key model server URL LLM local OpenAI Anthropic DeepSeek OpenCode Ollama LM Studio llama.cpp Unsloth Studio "
																"test connection tokens reasoning effort temperature streaming timeout automatic corrections requests per run verbosity conversation compact detailed "
																"auto-testing auto testing gameplay background play",
							true}},
			assistant},
		{"Usage", {{"Token usage", [this, &ai] { usage.Draw(ai); }, "provider subscription plan account OpenCode Go DeepSeek balance allowance limits weekly monthly reset total tokens spent models cost price chart history project", true}}, assistant},
		{"Image Generation", {{"Image generation", [this, &ai] { ember.DrawImages(ai); }, "image model provider checkpoint ComfyUI quality aspect resolution transparent", true}}, assistant},
		{"Sub-agents", {{"Sub-agents", [this, &ai] { skills.DrawSubagents(ai); }, "subagents team roles parallel workers delegation profiles effort mini embers animations", true}}, assistant},
		{"Skills", {{"Skills", [this, &ai] { skills.Draw(ai.skills); }, "import instructions manual automatic text only", true}}, assistant},
		{"Approvals", {{"Action approvals", [this, &ai] { ember.DrawApprovals(ai); }, "ask automatic custom scripts game play builds allow deny task actions", true}}, assistant},
		{"Permission", {{"Window permissions", [this, &ai] { ember.DrawPermissions(ai); }, "access allow scene game hierarchy inspector library code editor console configuration project settings about", true}}, assistant},
		{"Application", {{"Cap FPS", [this]
																																																																																																																																																																																								   {
																																																																																																																																																																																									   DrawFrameLimit(*time);
																																																																																																																																																																																									   if (!time->capEnabled && rProps->vsync)
																																																																																																																																																																																									   {
																																																																																																																																																																																										   ImGui::TextDisabled("VSync is enabled in Rendering.");
																																																																																																																																																																																									   }
																																																																																																																																																																																								   },
																																																																																																																																																																																									  "frame limit"},
																																																																																																																																																																																									 {"Performance", [this] { DrawHistory(); }, "framerate FPS frame time", true}}},
		{"Native Window", {{"Brightness", [this]
							{
								ImGui::SliderNumber("##value", &nativeWindowProps->brightness, 0.1f, 1.0f, "", ImGuiSliderFlags_AlwaysClamp);
								if (ImGui::IsItemDeactivatedAfterEdit()) LOG(LOG_TYPE::ENGINE, "Brightness set to '%.2f'", nativeWindowProps->brightness);
							}},
							  {"Window size", [this]
							   {
								   SDL_GetWindowSize(nativeWindowProps->window, &nativeWindowProps->w, &nativeWindowProps->h);
								   ImGui::Text("%d x %d", nativeWindowProps->w, nativeWindowProps->h);
							   },
								  "resolution"},
							  toggle("Fullscreen", nativeWindowProps->fullscreen, [this] { nativeWindowProps->ToggleFullscreen(); }), toggle("Fullscreen Desktop", nativeWindowProps->fullScreenDesktop, [this] { nativeWindowProps->ToggleFullscreenDesktop(); }), toggle("Borderless", nativeWindowProps->borderless, [this] { nativeWindowProps->ToggleBorderless(); }), toggle("Resizable", nativeWindowProps->resizable, [this] { nativeWindowProps->ToggleResizable(); })}},
		{"Rendering", {toggle("VSync", rProps->vsync, [this] { rProps->ToggleVsync(); })}}, {"Game", {{"Main camera", [this] { DrawCamera(); }}}}, {"Input", {{"Mouse position", []
																																																																																																																																																  {
																																																																																																																																																	  if (ImGui::IsMousePosValid()) ImGui::Text("%g, %g", ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y);
																																																																																																																																																	  else ImGui::TextDisabled("Outside window");
																																																																																																																																																  }},
																																																																																																																																																	{"Mouse motion", [] { ImGui::Text("%g, %g", ImGui::GetIO().MouseDelta.x, ImGui::GetIO().MouseDelta.y); }}, {"Mouse wheel", [] { ImGui::Text("%g", ImGui::GetIO().MouseWheel); }}, {"Key", []
																																																																																																																																																																																													   {
																																																																																																																																																																																														   for (auto c : ImGui::GetIO().InputQueueCharacters)
																																																																																																																																																																																														   {
																																																																																																																																																																																															   ImGui::Text("'%c' (0x%04X)", (c > ' ' && c <= 255) ? (char)c : '?', c);
																																																																																																																																																																																														   }
																																																																																																																																																																																													   },
																																																																																																																																																																																														  "keyboard"}},
																																																																																																																																														  diagnostics},
		{"Audio", {{"Playback", [] { AudioEditor::Diagnostics(); }, "audio streaming voices mixer underruns", true}}, diagnostics},
		{"Hardware", {{"CPU cores", [this] { ImGui::Text("%llu", cpuCount); }}, {"System RAM", [this] { ImGui::Text("%.1f GB", ram / 1000.0); }}, {"Cache", [this] { ImGui::Text("%llu bytes", cache); }}, {"CPU capabilities", [this] { ImGui::TextWrapped("%s", strCaps.c_str()); }}, {"Vulkan", [] { ImGui::TextUnformatted(Graphics::ApiVersion().c_str()); }}, {"GPU", [] { ImGui::TextWrapped("%s", Graphics::DeviceName().c_str()); }}, {"VRAM budget", [this] { ImGui::Text("%llu MB", vRamBudget >> 20); }}, {"VRAM usage", [this] { ImGui::Text("%llu MB", vRamCurrentUsage >> 20); }}, {"VRAM available", [this] { ImGui::Text("%llu MB", vRamAvailable >> 20); }}, {"VRAM reserved", [this] { ImGui::Text("%llu MB", vRamReserve >> 20); }}}, diagnostics}, {"Active Resources", {{"Resources", [this] { DrawResources(); }, "references ID project file total", true}}, diagnostics}};
}

void WindowConfiguration::DrawHistory()
{
	const auto& io = ImGui::GetIO();
	framerateQueue[historyPosition] = io.Framerate;
	millisecondsQueue[historyPosition] = io.DeltaTime * 1000.0f;
	historyPosition = (historyPosition + 1) % historySize;

	char overlay[64];
	snprintf(overlay, sizeof(overlay), "Framerate: %.1f FPS", io.Framerate);
	const float upper = (std::max)(float(Time::maxFrameCap),
		*std::max_element(framerateQueue.begin(), framerateQueue.end()));
	ImGui::PlotHistogram("##fps", framerateQueue.data(), historySize, historyPosition, overlay, 0, upper, ImVec2(-1, 120));
	snprintf(overlay, sizeof(overlay), "Frame time: %.2f ms", io.DeltaTime * 1000.0f);
	ImGui::PlotHistogram("##ms", millisecondsQueue.data(), historySize, historyPosition, overlay, 0, 100, ImVec2(-1, 120));
}

void WindowConfiguration::DrawFrameLimit(Time& settings)
{
	if (ImGui::Checkbox("##cap", &settings.capEnabled))
	{
		LOG(LOG_TYPE::ENGINE, "FPS cap %s", settings.capEnabled ? "enabled" : "disabled");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(!settings.capEnabled);
	ImGui::SetNextItemWidth(-1);
	ImGui::SliderInt("##fpsLimit", &settings.frameCap, 1, Time::maxFrameCap, "%d FPS", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemDeactivatedAfterEdit()) LOG(LOG_TYPE::ENGINE, "FPS limit set to %d", settings.frameCap);
	ImGui::EndDisabled();
}

void WindowConfiguration::DrawTheme()
{
	static const char* themes[] = {"Light mode", "Dark mode", "Classic mode", "Lightsteam Ember"};
	int mode = int(eProps->colorMode);
	if (ImGui::Combo("##theme", &mode, themes, IM_ARRAYSIZE(themes)))
	{
		eProps->colorMode = static_cast<COLORMODE>(mode);
		LOG(LOG_TYPE::ENGINE, "%s 'ON'", themes[mode]);
	}
}

void WindowConfiguration::DrawCamera()
{
	const auto& cameras = cProps->gameCameras;
	if (cameras.empty())
	{
		ImGui::TextWrapped("There are no game objects with a Camera component.");
		return;
	}
	Inspector::FieldOptions options;
	options.empty = "Select camera";
	options.optional = false;
	options.title = "Select Camera in Scene";
	options.items = [this]
	{
		std::vector<Inspector::PickerItem> items;
		for (const ComponentCamera* camera : cProps->gameCameras)
		{
			if (camera->Eligible()) items.push_back(Inspector::NodeItem(*camera->owner));
		}
		return items;
	};
	const ComponentCamera* main = cProps->Main();
	std::string id = main ? main->owner->uuid : "";
	if (!Inspector::SceneField("##camera", id, {}, "object", "", false, options)) return;
	for (ComponentCamera* camera : cameras)
	{
		if (camera->owner->uuid == id && camera->Eligible()) camera->MakeMain();
	}
}

void WindowConfiguration::DrawResources()
{
	int total = 0;
	if (ImGui::BeginTable("Resources", 3, ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg))
	{
		ImGui::TableSetupColumn("Refs", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("ID");
		ImGui::TableSetupColumn("Project file");
		ImGui::TableHeadersRow();
		for (auto& [id, resource] : resProps->resources)
		{
			if (!resource || resource->GetRC() <= 0) continue;
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(std::to_string(resource->GetRC()).c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(id.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(resource->GetProjectFile().c_str());
			++total;
		}
		ImGui::EndTable();
	}
	ImGui::Text("Total: %d", total);
}

void WindowConfiguration::GetCaps()
{
	strCaps.clear();
	strCaps += SDL_HasMMX() ? "MMX " : "";
	strCaps += SDL_HasSSE() ? "SSE " : "";
	strCaps += SDL_HasSSE2() ? "SSE2 " : "";
	strCaps += SDL_HasSSE3() ? "SSE3 " : "";
	strCaps += SDL_HasSSE41() ? "SSE41 " : "";
	strCaps += SDL_HasSSE42() ? "SSE42 " : "";
	strCaps += SDL_HasAVX() ? "AVX " : "";
	strCaps += SDL_HasAVX2() ? "AVX2 " : "";
	strCaps += SDL_HasAltiVec() ? "AltiVec " : "";
}
