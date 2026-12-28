#pragma once
#include "Window.h"

class Application;
class Loggs;
namespace Authoring
{
	struct Result;
}
namespace pugi
{
	class xml_node;
}

class WindowConsole : public Window
{
	friend void EmberEditorTest(Application&, int);
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
	WindowConsole(bool enabled = false);
	~WindowConsole();

	void Update() override;
	bool ReportPlay(Authoring::Result result);

	void LoadFilters(const pugi::xml_node& settings);
	void SaveFilters(pugi::xml_node settings) const;

private:
	struct PlayIssue
	{
		std::string message;
		std::string path;
		int line = 0;
		int column = 0;
	};
	PlayIssue playIssue;
	void DrawPlayIssue();
	void DrawLogText();
	size_t anchor = 0;
	size_t caret = 0;


	void ClearGUI();
	void LogGUI();
	void SourceGUI(const char* source, const char* iconLabel, bool& visible);
	void DrawOptions() override;

private:
	Loggs* loggs;
	bool ownsLogs = true;

	// TODO - Save/Load
	int lastSize = 0;
	bool scrollDown = false;
	bool showTime = true;
	bool collapse = false;


	bool logError = true;
	bool logAttention = true;
	bool logEngine = true;
	bool logSuccess = true;

	// Message sources, saved with each project
	bool showEmber = false;
	bool showEngine = false;
};
