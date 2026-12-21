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
#include "GameTime.h"

#include "Graphics.h"
#include <SDL3/SDL.h>

#include "GPUDetect/DeviceId.h"

WindowConfiguration::WindowConfiguration(bool enabled) : Window(enabled)
{
	name = "Configuration";

	nativeWindowProps = NativeWindowProperties::Instance();
	rProps = RenderProperties::Instance();
	eProps = EditorProperties::Instance();
	cProps = CameraProperties::Instance();
	resProps = ResourceProperties::Instance();
	time = Time::Instance();

	GetCaps();

	VRamBudget = 0;
	VRamCurrentUsage = 0;
	VRamAvailable = 0;
	VRamReserve = 0;

	ram = SDL_GetSystemRAM();

	cpuCount = SDL_GetNumLogicalCPUCores();

	cache = SDL_GetCPUCacheLineSize();

	getGraphicsDeviceInfo(0, 0, 0, &VRamBudget, &VRamCurrentUsage, &VRamAvailable, &VRamReserve);
}

WindowConfiguration::~WindowConfiguration()
{

}

void WindowConfiguration::Update()
{
	if (ImGui::Begin("Configuration", &enabled))
	{
		if (ImGui::CollapsingHeader("Application")) ApplicationHeader();
		if (ImGui::CollapsingHeader("Native Window")) NativeWindowHeader();
		if (ImGui::CollapsingHeader("Input")) InputHeader();
		if (ImGui::CollapsingHeader("Rendering")) RenderingHeader();
		if (ImGui::CollapsingHeader("Active Resource")) ActiveResourceHeader();
		if (ImGui::CollapsingHeader("Game")) GameHeader();
		if (ImGui::CollapsingHeader("Editor")) EditorHeader();
	}
	ImGui::End();
}

#pragma region Configurations
void WindowConfiguration::ApplicationHeader()
{
	const auto& io = ImGui::GetIO();
	framerateQueue[historyPosition] = io.Framerate;
	millisecondsQueue[historyPosition] = io.DeltaTime * 1000.0f;
	historyPosition = (historyPosition + 1) % historySize;

	char overlay[64];
	snprintf(overlay, sizeof(overlay), "Framerate: %.1f FPS", io.Framerate);
	const float upper = (std::max)(float(Time::maxFrameCap),
		*std::max_element(framerateQueue.begin(), framerateQueue.end()));
	ImGui::PlotHistogram("##fps", framerateQueue.data(), historySize, historyPosition, overlay, 0, upper, ImVec2(0, 160));
	snprintf(overlay, sizeof(overlay), "Frame time: %.2f ms", io.DeltaTime * 1000.0f);
	ImGui::PlotHistogram("##ms", millisecondsQueue.data(), historySize, historyPosition, overlay, 0, 100, ImVec2(0, 160));

	DrawFrameLimit(*time);
	if (!time->capEnabled && rProps->vsync)
		ImGui::TextDisabled("VSync is enabled in Rendering.");
}

void WindowConfiguration::DrawFrameLimit(Time& settings)
{
	if (ImGui::Checkbox("Cap FPS", &settings.capEnabled))
		LOG(LOG_TYPE::ENGINE, "FPS cap %s", settings.capEnabled ? "enabled" : "disabled");
	ImGui::BeginDisabled(!settings.capEnabled);
	ImGui::SetNextItemWidth(-1);
	ImGui::SliderInt("##fpsLimit", &settings.frameCap, 1, Time::maxFrameCap, "%d FPS", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemDeactivatedAfterEdit()) LOG(LOG_TYPE::ENGINE, "FPS limit set to %d", settings.frameCap);
	ImGui::EndDisabled();
}

void WindowConfiguration::NativeWindowHeader()
{
	ImGui::SliderFloat("Brightness", &nativeWindowProps->brightness, 0.1f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemDeactivatedAfterEdit()) LOG(LOG_TYPE::ENGINE, "Brightness set to '%.2f'", nativeWindowProps->brightness);

	SDL_GetWindowSize(nativeWindowProps->window, &nativeWindowProps->w, &nativeWindowProps->h);
	ImGui::Text("Window Size -> ( %i, %i )", nativeWindowProps->w, nativeWindowProps->h);

	if (ImGui::Checkbox("Fullscreen", &nativeWindowProps->fullscreen))
	{
		nativeWindowProps->ToggleFullscreen();
		LOG(LOG_TYPE::ENGINE, "Fullscreen '%s'", nativeWindowProps->fullscreen ? "ON" : "OFF");

	}
	if (ImGui::Checkbox("Fullscreen Desktop", &nativeWindowProps->fullScreenDesktop))
	{
		nativeWindowProps->ToggleFullscreenDesktop();
		LOG(LOG_TYPE::ENGINE, "Fullscreen Desktop '%s'", nativeWindowProps->fullScreenDesktop ? "ON" : "OFF");
	}
	if (ImGui::Checkbox("Borderless", &nativeWindowProps->borderless))
	{
		nativeWindowProps->ToggleBorderless();
		LOG(LOG_TYPE::ENGINE, "Borderless '%s'", nativeWindowProps->borderless ? "ON" : "OFF");
	}
	if (ImGui::Checkbox("Resizable", &nativeWindowProps->resizable))
	{
		nativeWindowProps->ToggleResizable();
		LOG(LOG_TYPE::ENGINE, "Resizable '%s'", nativeWindowProps->resizable ? "ON" : "OFF");
	}
}

void WindowConfiguration::InputHeader()
{
	const auto& io = ImGui::GetIO();
	if (ImGui::IsMousePosValid())
	{
		ImGui::Text("Mouse position: (%g, %g)", io.MousePos.x, io.MousePos.y);
		ImGui::Spacing();
		ImGui::Text("Mouse motion: (%g,  %g)", io.MouseDelta.x, io.MouseDelta.y);
		ImGui::Spacing();
		ImGui::Text("Mouse Wheel: %g", io.MouseWheel);
		ImGui::Spacing();
		ImGui::Text("Key: "); //ImGui::Text("Chars queue:");
		for (int i = 0; i < io.InputQueueCharacters.Size; i++) 
		{ 
			ImWchar c = io.InputQueueCharacters[i]; 
			ImGui::SameLine();  
			ImGui::Text("\'%c\' (0x%04X)", (c > ' ' && c <= 255) ? (char)c : '?', c); 
		}
	}
}

void WindowConfiguration::RenderingHeader()
{
	if (ImGui::Checkbox("Vsync ", &rProps->vsync))
	{
		rProps->ToggleVsync(); 
		LOG(LOG_TYPE::ENGINE, "Vsync '%s'", rProps->vsync ? "ON" : "OFF");
	}

	if (ImGui::Checkbox("Wireframe", &rProps->wireframe))
	{

		LOG(LOG_TYPE::ENGINE, "Wireframe '%s'", rProps->wireframe ? "ON" : "OFF");
	}

	if (ImGui::Checkbox("DepthTest", &rProps->depthTest))
	{

		LOG(LOG_TYPE::ENGINE, "Depth Test '%s'", rProps->depthTest ? "ON" : "OFF");
	}

	if (ImGui::Checkbox("Cull Face", &rProps->cullFace))
	{

		LOG(LOG_TYPE::ENGINE, "Cull Face '%s'", rProps->cullFace ? "ON" : "OFF");
	}


	ImGui::Separator();
	ImGui::Text("CPU cores: %i ", cpuCount);
	ImGui::Text("System RAM: %.1f Gb", (ram / 1000.0f));
	ImGui::Text("Cache: %i Bytes", (int)cache);
	ImGui::Text("%s", strCaps.c_str());

	/*ImGui::Text("Caps: %s", strCaps);*/
	ImGui::Separator();

	ImGui::Text("Vulkan: %s", Graphics::apiVersion().c_str());
	ImGui::Text("GPU: %s", Graphics::deviceName().c_str());

	ImGui::Text("VRam Budget: %i Mb", (int) (VRamBudget / (1024.f * 1024.f)));
	ImGui::Text("VRam Usage: %i Mb", (int)(VRamCurrentUsage / (1024.f * 1024.f)));
	ImGui::Text("VRam Available: %i Mb", (int) (VRamAvailable / (1024.f * 1024.f)));
	ImGui::Text("VRAM Reserved: %i Mb", (int) (VRamReserve / (1024.f * 1024.f)));
}

void WindowConfiguration::EditorHeader()
{
	if (ImGui::RadioButton("Light mode", (eProps->colorMode == COLORMODE::LightMode ? true : false)))
	{
		eProps->colorMode = COLORMODE::LightMode;
		eProps->SwitchColorMode();
		LOG(LOG_TYPE::ENGINE, "Light mode 'ON'");
	}
	if (ImGui::RadioButton("Dark mode", (eProps->colorMode == COLORMODE::DarkMode ? true : false)))
	{
		eProps->colorMode = COLORMODE::DarkMode;
		eProps->SwitchColorMode();
		LOG(LOG_TYPE::ENGINE, "Dark mode 'ON'");
	}
	if (ImGui::RadioButton("Classic mode", (eProps->colorMode == COLORMODE::ClassicMode ? true : false)))
	{
		eProps->colorMode = COLORMODE::ClassicMode;
		eProps->SwitchColorMode();
		LOG(LOG_TYPE::ENGINE, "Classic mode 'ON'");
	}
}

void WindowConfiguration::GameHeader()
{
	//Simulation time
	ImGui::Text("Simulation Time");
	std::string times = "Game Time Since Start: " + std::to_string(GameTime::GetGameTimeSinceStart());
	ImGui::Text(times.c_str());
	times = "Game Time Delta Time: " + std::to_string(GameTime::GetGameTimeDeltaTime());
	ImGui::Text(times.c_str());
	times = "Frame Count: " + std::to_string(GameTime::GetFrameCount());
	ImGui::Text(times.c_str());
	
	ImGui::Separator();
	
	//Cameras
	if (cProps->gameCameras.size() == 0)
	{
		ImGui::Text("There are no game objects with a Camera component.");
	}
	else
	{
		std::string aux = cProps->gameCameras.at(cProps->mainCameraId)->owner->GetUUName();
		aux += "##";
		aux += std::to_string(cProps->mainCameraId);

		std::string auxLabel = "Cameras: ";
		auxLabel += std::to_string(cProps->gameCameras.size());

		if (ImGui::BeginCombo(auxLabel.c_str(), aux.c_str()))
		{
			for (int i = 0; i < cProps->gameCameras.size(); ++i)
			{
				aux = cProps->gameCameras.at(i)->owner->name;
				aux += "##";
				aux += std::to_string(i);

				if (ImGui::Selectable(aux.c_str()))
				{	//Sets new game camera
					cProps->gameCameras.at(cProps->mainCameraId)->isMainCamera = false;

					cProps->mainCameraId = i;
					cProps->gameCameras.at(i)->isMainCamera = true;
				}
			}

			ImGui::EndCombo();
		}
	}
}

void WindowConfiguration::ActiveResourceHeader()
{
	uint total = 0;

	ImGui::Columns(3, 0);
	for (auto const& res : resProps->resources)
	{
		if (res.second != nullptr)
		{
			/*if (res.second->GetType() == RESOURCE_TYPE::MODEL)
			{
				ResourceModel* model = (ResourceModel*) resProps->resources[res.first];
				if (model == nullptr) continue;

				for (ResourceMesh* m : model->meshes)
				{
					if (m->GetRC() > 0)
					{
						ImGui::Text(std::to_string(m->GetRC()).c_str());
						ImGui::NextColumn();
						ImGui::Text(m->GetName().c_str());
						ImGui::NextColumn();
						ImGui::Text(m->GetProjectFile().c_str());
						ImGui::NextColumn();
						total++;
					}
				}
			}
			else
			{*/
				if (res.second->GetRC() > 0)
				{
					ImGui::Text(std::to_string(res.second->GetRC()).c_str());
					ImGui::NextColumn();
					ImGui::Text(res.first.c_str());
					ImGui::NextColumn();
					ImGui::Text(res.second->GetProjectFile().c_str());
					ImGui::NextColumn();
					total++;
				}
			//}
		}
	}
	ImGui::Columns(1);

	std::string totalText = "Total: ";
	totalText += std::to_string(total);
	ImGui::Text(totalText.c_str());
}

#pragma endregion Configuration methods

void WindowConfiguration::GetCaps()
{
	strCaps = "Caps: ";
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
