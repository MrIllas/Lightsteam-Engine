#pragma once
#include "Window.h"

class WindowAbout : public Window
{
public:
	WindowAbout(bool enabled = false);
	~WindowAbout();

	void Update() override;

public:
	// About Text
	void ThirdPartyLibs();
	void MyLicense();

private:
	// Engine version
	std::string vEngine;

	// Lib versions
	std::string vSdl;
	std::string vImGui;
	std::string vImGuiFileDialog;
	std::string vImGuiColorTextEdit;
	std::string vMathGeoLib;
	std::string vJolt;
	std::string vVulkan;
	std::string vNlohmann;
	std::string vAssimp;
	std::string vPhysfs;
	std::string vPugiXml;
};
