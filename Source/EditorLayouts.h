#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

class Window;
class PanelMaximizer;

class EditorLayouts
{
public:
	void Load(std::filesystem::path path = {});
	std::vector<std::string> Names() const;
	void Save(const std::string& name, const std::vector<Window*>& windows);
	void Remove(const std::string& name);

	void Menu();
	void SaveAs();
	void Dialogs(const std::vector<Window*>& windows, PanelMaximizer& maximizer);

	// An empty name requests the factory layout. Apply only between frames.
	void Request(const std::string& name);
	bool Pending() const;
	void Apply(const std::vector<Window*>& windows, PanelMaximizer& maximizer, const Window* keepOpen = nullptr);

private:
	struct Layout
	{
		std::string docking;
		std::set<std::string> panels;
	};
	using Presets = std::map<std::string, Layout>;
	static Layout Default(const std::vector<Window*>& windows);
	void Store(Presets next);

	std::filesystem::path file;
	Presets presets;
	std::optional<std::string> pending;
	std::string name;
	std::string error;
	bool saveAs = false;
	bool deleting = false;
};
