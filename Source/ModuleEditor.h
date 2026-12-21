#ifndef __ModuleEditor_H__
#define __ModuleEditor_H__

#include "Module.h"
#include "BuildWindow.h"

#include <iostream>
#include <vector>
#include <unordered_map>
#include <string_view>
#include <cstdint>

class Application;

class Window;
class WindowCodeEditor;


enum COLORMODE
{
	LightMode = 0,
	DarkMode,
	ClassicMode
};

struct EditorProperties
{
public:
	COLORMODE colorMode = COLORMODE::DarkMode;

	static EditorProperties* Instance();

	static void Delete();

	void SwitchColorMode();

	WindowCodeEditor* codeEditor = nullptr;

private:
	static EditorProperties* instance;
};

class ModuleEditor : public Module
{
public:
	ModuleEditor(Application* app, bool start_enabled = true);

	virtual ~ModuleEditor();

	bool Init();
	bool Start();
	bool CleanUp();

	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void DrawEditorGui();

	uint64_t Icon(std::string_view label) const;

private:
	void LoadIcons();
	std::unordered_map<std::string_view, unsigned int> icons;
	std::vector<unsigned int> iconTextures;
	void BeginRender();
	void EndRender();

	void UpdateWindows();

	void MainMenuBar();
	void SubMenuBar();
	BuildWindow buildWindow;

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

private:
	std::vector<Window*> windows;
	int windowViewPoolOff;
	int windowGameCount;

	EditorProperties* eProps = nullptr;
};

#endif // __ModuleEditor_H__