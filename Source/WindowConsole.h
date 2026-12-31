#pragma once
#include "Window.h"
#include <vector>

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
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
	WindowConsole(bool enabled = false);
	~WindowConsole();

	void Update() override;
	// Shows recent messages over the Game while it plays, and over the Scene otherwise.
	void DrawMessages(bool playing);
	bool ReportPlay(Authoring::Result result);

	void LoadFilters(const pugi::xml_node& settings);
	void SaveFilters(pugi::xml_node settings) const;

private:
	struct Message
	{
		unsigned index;
		unsigned count;
		double expires;
	};
	unsigned nextMessage = 0;
	std::vector<Message> messages;
	void CollectMessages(double now);

	struct PlayIssue
	{
		std::string message;
		std::string path;
		int line = 0;
		int column = 0;
	};
	PlayIssue playIssue;
	void DrawPlayIssue();

	// A count or timestamp in front of a collapsed message can change while it is selected.
	struct TextPoint
	{
		size_t message = std::string::npos;
		size_t fromEnd = 0;
	};
	TextPoint anchor;
	TextPoint caret;
	std::string search;
	bool follow = true;
	float previousScroll = 0;
	size_t readingMessage = 0;
	float readingOffset = 0;

	bool SearchGUI();
	void DrawLogText(bool searchChanged);
	void ClearLogs();
	void ClearGUI();
	void LogGUI();
	void SourceGUI(const char* source, const char* iconLabel, bool& visible);
	void DrawOptions() override;

private:
	Loggs* loggs;
	bool ownsLogs = true;

	// TODO - Save/Load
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
