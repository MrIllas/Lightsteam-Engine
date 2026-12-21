#pragma once
#include "Window.h"

// Windows headers can define min and max before this window is included.
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "ImGuiColorTextEdit/TextEditor.h"
#pragma pop_macro("max")
#pragma pop_macro("min")

class ResourceShader;
struct ResourceProperties;

struct EditorData
{
	std::string lastSave;
	bool edited = false;
	bool saveError = false;

	bool compilationError = false;
};

class WindowShaderText : public Window
{
public:
	WindowShaderText(bool enabled = false);
	~WindowShaderText() override;

	void Start() override;
	void Update() override;

	void SetResource(std::string resourceUuid);

private:
	void MenuBar();

	void SaveAction();

private:
	TextEditor editor;
	EditorData editorData;

	ResourceShader* currentResource = nullptr;

	ResourceProperties* resInstance = nullptr;
};

