#pragma once

#include <functional>
#include <string>
#include <vector>

class Application;
class EditorTabs;
class ProjectHistory;
class WindowProjectSettings;

// Lists the unsaved work when the editor closes. Closing continues after the user saves or discards it.
class EditorClosePrompt
{
public:
	EditorClosePrompt(Application& app, ProjectHistory& history, WindowProjectSettings& settings, EditorTabs& tabs);

	// Returns false while something keeps the editor open. Unsaved work opens the prompt.
	bool CanClose();
	void Draw();

private:
	struct Item
	{
		std::string label;
		// Returns false and sets the message when it cannot save.
		std::function<bool(std::string& message)> save;
		std::function<void()> discard;
		bool scene = false;
		bool checked = true;
	};

	void Collect();
	void DrawItems();
	void Save();
	void Discard();
	void DiscardUnchecked();
	void SceneSaved(bool saved, const std::string& message);
	void Close();

	Application& app;
	ProjectHistory& history;
	WindowProjectSettings& settings;
	EditorTabs& tabs;
	std::vector<Item> items;
	std::string error;
	bool namingScene = false; // The user is choosing a file for an untitled scene.
};
