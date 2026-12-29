#pragma once

#include <functional>
#include <string>
#include <vector>

class ModuleEditor;

class CommandPalette
{
public:
	void Open();
	void Draw(ModuleEditor& editor);

private:
	struct Command
	{
		std::string name, location;
		std::function<void()> run;
		std::string shortcut, unavailable, keywords;
		int rank = 0;
	};
	using Commands = std::vector<Command>;
	static void ProjectCommands(ModuleEditor& editor, Commands& commands);
	static void Panels(ModuleEditor& editor, Commands& commands);
	static void SceneCommands(ModuleEditor& editor, Commands& commands);
	Commands Results(ModuleEditor& editor) const;
	std::function<void()> DrawResults(Commands& commands, bool reset);

	std::string search;
	int selected = 0;
	bool requested = false;
};
