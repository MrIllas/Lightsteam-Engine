#pragma once
#include "Window.h"

// #include "Globals.h"


class Loggs;

class WindowConsole : public Window
{
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
	WindowConsole(bool enabled = false);
	~WindowConsole();

	void Update() override;

private:
	void DrawLogText();
	size_t anchor = 0;
	size_t caret = 0;


	void ClearGUI();
	void LogGUI();
	void EmberGUI();
	void DrawOptions() override;

private:
	Loggs* loggs;

	// TODO - Save/Load
	int lastSize = 0;
	bool scrollDown = false;
	bool showTime = true;
	bool collapse = false;


	bool logError = true;
	bool logAttention = true;
	bool logEngine = true;
	bool logSuccess = true;
	bool logEmber = true;
};
