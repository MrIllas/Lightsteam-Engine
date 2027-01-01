#include "WindowAbout.h"

#include <SDL3/SDL.h>
#include "Graphics.h"
#include "Nlohmann/detail/abi_macros.hpp"
#include "assimp/version.h"
#include "PhysFS/include/physfs.h"
#include "PugiXml/src/pugixml.hpp"

#include "ImGuiFileDialog/ImGuiFileDialog.h"

#include "Globals.h"

WindowAbout::WindowAbout(bool enabled) : Window(enabled)
{
	name = "About";

	vEngine = "v.";
	vEngine += std::to_string(ENGINE_VERSION_MAJOR);
	vEngine += ".";
	vEngine += std::to_string(ENGINE_VERSION_MINOR);
	vEngine += ".";
	vEngine += std::to_string(ENGINE_VERSION_PATCH);

	// Versions
	const int version = SDL_GetVersion();

	PHYSFS_Version versionPhys;
	PHYSFS_getLinkedVersion(&versionPhys);

	vSdl = "SDL " + std::to_string(SDL_VERSIONNUM_MAJOR(version)) + "." + std::to_string(SDL_VERSIONNUM_MINOR(version)) + "." +
		std::to_string(SDL_VERSIONNUM_MICRO(version));
	vImGui = "DearImGui " + std::string(ImGui::GetVersion());
	vImGuiFileDialog = "ImGuiFileDialog " + std::string(IGFD_VERSION);
	vImGuiColorTextEdit = "ImGuiColorTextEdit " + std::string("22dd074");
	vMathGeoLib = "MathGeoLib 1.5";
	vJolt = "Jolt Physics 5.7.0";
	vVulkan = "Vulkan " + Graphics::ApiVersion();
	vNlohmann = "Nlohmann ";
	vNlohmann += std::to_string(NLOHMANN_JSON_VERSION_MAJOR) + "." + std::to_string(NLOHMANN_JSON_VERSION_MINOR) + "." +
		std::to_string(NLOHMANN_JSON_VERSION_PATCH);
	vAssimp =
		"Assimp " + std::to_string(aiGetVersionMajor()) + "." + std::to_string(aiGetVersionMinor()) + "." + std::to_string(aiGetVersionPatch());
	vPhysfs = "PhysFS " + std::to_string(versionPhys.major) + "." + std::to_string(versionPhys.minor) + "." + std::to_string(versionPhys.patch);

	vPugiXml = "PugiXML " + std::to_string(PUGIXML_VERSION / 1000) + "." + std::to_string(PUGIXML_VERSION / 10 % 100) + "." +
		std::to_string(PUGIXML_VERSION % 10);
}

WindowAbout::~WindowAbout()
{
}

void WindowAbout::Update()
{
	if (BeginWindow())
	{
		ImGui::Text("Lightsteam Engine \n");
		ImGui::SameLine();
		ImGui::Text(vEngine.c_str());

		ImGui::Spacing();
		ImGui::Text("A 3D engine as light as steam.");
		ImGui::Spacing();
		ImGui::TextURL("Made by Robert Recorda i Illas (MrIllas)", "https://github.com/MrIllas/Lightsteam-Engine");

		ImGui::NewLine();
		ThirdPartyLibs();

		ImGui::NewLine();
		MyLicense();
	}
	ImGui::End();
}

#pragma region Text
void WindowAbout::ThirdPartyLibs()
{
	ImGui::Text("3rd Party Libraries used: ");
	ImGui::BulletText("");
	ImGui::TextURL(vSdl.c_str(), "https://libsdl.org/index.php", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vImGui.c_str(), "https://github.com/ocornut/imgui", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vImGuiFileDialog.c_str(), "https://github.com/aiekick/ImGuiFileDialog", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vImGuiColorTextEdit.c_str(), "https://github.com/goossens/ImGuiColorTextEdit", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL("Vulkan Memory Allocator", "https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vVulkan.c_str(), "https://www.vulkan.org", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vNlohmann.c_str(), "https://github.com/nlohmann/json", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vMathGeoLib.c_str(), "https://github.com/juj/MathGeoLib", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vJolt.c_str(), "https://github.com/jrouwe/JoltPhysics", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vAssimp.c_str(), "https://github.com/assimp/assimp", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vPhysfs.c_str(), "https://github.com/icculus/physfs", 1, 0);

	ImGui::BulletText("");
	ImGui::TextURL(vPugiXml.c_str(), "https://pugixml.org", 1, 0);
}

void WindowAbout::MyLicense()
{
	ImGui::Text("License: ");
	ImGui::NewLine();
	ImGui::TextWrapped("MIT License");
	ImGui::NewLine();
	ImGui::TextWrapped("Copyright (c) 2026 Robert Recorda i Illas");
	ImGui::NewLine();
	ImGui::TextWrapped(
		"Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files(the \"Software\"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions : ");
	ImGui::NewLine();
	ImGui::TextWrapped(
		"The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.");
	ImGui::NewLine();
	ImGui::TextWrapped(
		"THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.");
}
#pragma endregion About Text
