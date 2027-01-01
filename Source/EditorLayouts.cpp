#include "EditorLayouts.h"
#include "Tools/NlohmannUtilities.h"
#include "EditorWorkspace.h"
#include "GameConfig.h"
#include "PanelMaximizer.h"
#include "ProjectCatalog.h"
#include "Window.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include "SDL3/SDL.h"

#include <memory>
#include <sstream>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;

	std::string Trim(const std::string& value)
	{
		const size_t first = value.find_first_not_of(" \t");
		if (first == std::string::npos)
			return {};
		return value.substr(first, value.find_last_not_of(" \t") - first + 1);
	}
}

std::string EditorLayouts::CaptureDocking()
{
	// A layout should not change the user's table columns, sorting or other settings.
	std::istringstream settings(ImGui::SaveIniSettingsToMemory());
	ImGui::MarkIniSettingsDirty();
	std::string line, result;
	bool include = false;
	while (std::getline(settings, line))
	{
		if (line.starts_with('['))
			include = line.starts_with("[Window]") || line == "[Docking][Data]";
		if (include)
			result += line + '\n';
	}
	return result;
}

void EditorLayouts::Load(std::filesystem::path path)
{
	presets.clear();
	try
	{
		if (path.empty())
		{
			std::unique_ptr<char, decltype(&SDL_free)> prefs(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
			if (!prefs)
				throw std::runtime_error(SDL_GetError());
			const size_t key = std::hash<std::string>{}(Projects::Utf8(std::filesystem::current_path()));
			path = Projects::FromUtf8(prefs.get()) / "Workspaces" / (std::to_string(key) + ".json");
		}
		if (std::filesystem::exists(path))
		{
			nlohmann::ordered_json data = Json::parse(GameFiles::Read(path));
			if (!data.is_object())
				throw std::runtime_error("Invalid layout list.");
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& titleEntry : data.items())
			{
				const std::string& title = titleEntry.key();
				nlohmann::ordered_json& item = titleEntry.value();
				EditorLayouts::Layout& layout = presets[title];
				item.at("docking").get_to(layout.docking);
				item.at("panels").get_to(layout.panels);
				if (layout.panels.erase("Scene")) layout.panels.insert("Scene Editor");
			}
		}
		file = std::move(path);
	}
	catch (const std::exception& e)
	{
		file.clear();
		presets.clear();
		error = std::string("Could not load saved layouts. ") + e.what();
	}
}

std::vector<std::string> EditorLayouts::Names() const
{
	std::vector<std::string> names;
	for (const std::pair<const std::string, EditorLayouts::Layout>& titleEntry : presets)
	{
		const std::string& title = titleEntry.first;
		names.push_back(title);
	}
	return names;
}

void EditorLayouts::Store(Presets next)
{
	Json data = Json::object();
	for (const std::pair<const std::string, EditorLayouts::Layout>& titleEntry : next)
	{
		const std::string& title = titleEntry.first;
		const EditorLayouts::Layout& layout = titleEntry.second;
		data[title] = {{"docking", layout.docking}, {"panels", layout.panels}};
	}
	GameFiles::Replace(file, data.dump());
	presets = std::move(next);
}

void EditorLayouts::Save(const std::string& title, const std::vector<Window*>& windows)
{
	Layout layout;
	layout.docking = CaptureDocking();
	for (const Window* window : windows)
	{
		if (window->enabled && !window->Backdrop())
			layout.panels.insert(window->name);
	}
	std::map<std::string, EditorLayouts::Layout> next = presets;
	next[title] = std::move(layout);
	Store(std::move(next));
}

void EditorLayouts::Remove(const std::string& title)
{
	std::map<std::string, EditorLayouts::Layout> next = presets;
	next.erase(title);
	Store(std::move(next));
}

void EditorLayouts::Request(const std::string& title)
{
	pending = title;
}

bool EditorLayouts::Pending() const
{
	return pending.has_value();
}

void EditorLayouts::Apply(const std::vector<Window*>& windows, PanelMaximizer& maximizer)
{
	if (!pending)
		return;
	try
	{
		const Layout layout = pending->empty() ? Layout{} : presets.at(*pending);
		if (!pending->empty() && !layout.docking.contains("[Docking][Data]"))
			throw std::runtime_error("Missing docking data.");

		maximizer.Reset();
		// The focused tab from the old layout would override the new dock's saved selection.
		ImGui::SetWindowFocus(nullptr);
		// ImGui replaces the dock tree here. Never invalidate a window during its Update.
		if (pending->empty())
		{
			EditorWorkspace::ResetDocking();
			for (Window* panel : windows)
			{
				ImGui::ClearWindowSettings(panel->name.c_str());
				panel->tabBarHidden = false;
				panel->ResetLayout();
			}
		}
		else
			ImGui::LoadIniSettingsFromMemory(layout.docking.data(), layout.docking.size());
		for (Window* window : windows)
		{
			if (window->Backdrop())
				continue;
			window->enabled = window->Unsaved() || layout.panels.contains(window->name);
			window->keepFocus = window->enabled;
		}
		ImGui::MarkIniSettingsDirty();
	}
	catch (const std::exception& e)
	{
		error = std::string("Could not switch layouts. ") + e.what();
	}
	pending.reset();
}

void EditorLayouts::SaveAs()
{
	name.clear();
	saveAs = true;
}

void EditorLayouts::Menu()
{
	if (!ImGui::BeginMenu("Layouts"))
		return;
	if (ImGui::MenuItem("Save Layout...", nullptr, false, !file.empty()))
		SaveAs();
	if (ImGui::MenuItem("Restore Default Layout"))
		Request({});
	if (!presets.empty())
	{
		ImGui::Separator();
		for (const std::pair<const std::string, EditorLayouts::Layout>& titleEntry : presets)
		{
			const std::string& title = titleEntry.first;
			ImGui::PushID(title.c_str());
			if (ImGui::MenuItem(title.c_str()))
				Request(title);
			ImGui::PopID();
		}
		ImGui::Separator();
		if (ImGui::BeginMenu("Delete Layout"))
		{
			for (const std::pair<const std::string, EditorLayouts::Layout>& titleEntry : presets)
			{
				const std::string& title = titleEntry.first;
				if (ImGui::MenuItem(title.c_str()))
				{
					name = title;
					deleting = true;
				}
			}
			ImGui::EndMenu();
		}
	}
	ImGui::EndMenu();
}

void EditorLayouts::Dialogs(const std::vector<Window*>& windows, PanelMaximizer& maximizer)
{
	if (saveAs || deleting)
	{
		ImGui::OpenPopup(deleting ? "Delete Layout" : "Save Layout");
		saveAs = false;
		deleting = false;
	}
	const bool remove = ImGui::IsPopupOpen("Delete Layout");
	const int flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
	if (ImGui::BeginPopupModal(remove ? "Delete Layout" : "Save Layout", nullptr, flags))
	{
		bool entered = false;
		if (remove)
			ImGui::Text("Delete the saved layout \"%s\"?", name.c_str());
		else
		{
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
			entered = ImGui::InputTextWithHint("##LayoutName", "Layout name", &name, ImGuiInputTextFlags_EnterReturnsTrue);
		}
		const std::string trimmed = Trim(name);
		const bool replace = presets.contains(trimmed);
		if (!remove && replace)
			ImGui::TextUnformatted("A layout with this name already exists.");
		if (trimmed.contains("##"))
			ImGui::TextUnformatted("Choose a name without ##.");
		const bool valid = !trimmed.empty() && !trimmed.contains("##") && !file.empty();
		ImGui::BeginDisabled(!valid);
		const char* action = replace ? "Replace" : "Save";
		if (ImGui::Button(remove ? "Delete" : action) || (valid && entered && !replace))
		{
			try
			{
				if (remove)
					Remove(name);
				else
				{
					maximizer.Restore();
					Save(trimmed, windows);
				}
			}
			catch (const std::exception& e)
			{
				error = std::string("Could not update saved layouts. ") + e.what();
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	if (!error.empty() && !ImGui::IsPopupOpen("Layout error"))
		ImGui::OpenPopup("Layout error");
	if (ImGui::BeginPopupModal("Layout error", nullptr, flags))
	{
		ImGui::TextWrapped("%s", error.c_str());
		if (ImGui::Button("OK"))
		{
			error.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}
