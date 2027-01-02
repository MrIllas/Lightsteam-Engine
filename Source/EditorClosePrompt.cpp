#include "EditorClosePrompt.h"
#include "Application.h"
#include "AssetEditor.h"
#include "EditorTabs.h"
#include "EditorTheme.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "PrefabEditor.h"
#include "ProjectHistory.h"
#include "WindowCodeEditor.h"
#include "WindowProjectSettings.h"

#include <algorithm>
#include <utility>

EditorClosePrompt::EditorClosePrompt(Application& app, ProjectHistory& history, WindowProjectSettings& settings, EditorTabs& tabs)
	: app(app), history(history), settings(settings), tabs(tabs)
{
}

bool EditorClosePrompt::CanClose()
{
	if (!items.empty() || !history.CanQuit())
		return false;
	ModuleScene& scene = *app.scene;
	if (scene.editingPrefab && !PrefabEditor::Unsaved(scene))
		PrefabEditor::DiscardForClose(scene);
	history.CaptureEdit();
	error.clear();
	Collect();
	if (!items.empty())
		return false;
	history.Quit();
	return true;
}

void EditorClosePrompt::Collect()
{
	const std::vector<Item> previous = std::move(items);
	items.clear();
	ModuleScene& scene = *app.scene;
	// The prefab comes first, because the scene only returns when it closes.
	if (scene.editingPrefab && PrefabEditor::Unsaved(scene))
	{
		Item& item = items.emplace_back("Prefab: " + PrefabEditor::CurrentPath());
		item.save = [&scene](std::string& message)
		{
			return PrefabEditor::SaveForClose(scene, message);
		};
		item.discard = [&scene]
		{
			PrefabEditor::DiscardForClose(scene);
		};
	}
	if (history.Dirty())
	{
		Item& item = items.emplace_back("Scene: " + history.UnsavedSceneLabel());
		item.scene = true;
		item.save = [this](std::string& message)
		{
			return history.SaveSceneForClose(message);
		};
		item.discard = [this]
		{
			history.Discard();
		};
	}
	for (PanelEditor* panels : tabs.Editors())
	{
		AssetEditor* editor = dynamic_cast<AssetEditor*>(panels);
		if (!editor || !editor->Unsaved())
			continue;
		Item& item = items.emplace_back(editor->name + ": " + editor->TabName());
		item.save = [editor](std::string& message)
		{
			return editor->SaveForClose(message);
		};
		item.discard = [editor]
		{
			editor->DiscardForClose();
		};
	}
	WindowCodeEditor& code = *EditorProperties::Instance()->codeEditor;
	for (const std::string& path : code.UnsavedPaths())
	{
		Item& item = items.emplace_back("Code: " + path);
		item.save = [&code, path](std::string& message)
		{
			return code.SaveForClose(path, message);
		};
		item.discard = [&code, path]
		{
			code.DiscardForClose(path);
		};
	}
	for (Item& item : items)
	{
		const std::vector<Item>::const_iterator last = std::ranges::find(previous, item.label, &Item::label);
		if (last != previous.end())
			item.checked = last->checked;
	}
}

void EditorClosePrompt::Draw()
{
	constexpr const char* title = "Unsaved Changes";
	if (items.empty() || namingScene)
		return;
	if (!ImGui::IsPopupOpen(title))
	{
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
			return;
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowSizeConstraints({0, 0}, {ImGui::GetFontSize() * 40, ImGui::GetMainViewport()->Size.y * .8f});
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
		return;
	DrawItems();
	const bool save = ImGui::Button("Save", {110, 0});
	if (ImGui::IsWindowAppearing())
		ImGui::SetItemDefaultFocus();
	ImGui::SameLine();
	const bool discard = ImGui::Button("Don't Save", {110, 0});
	ImGui::SameLine();
	const bool cancel = ImGui::Button("Cancel", {110, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (save)
		Save();
	else if (discard)
		Discard();
	else if (cancel)
		items.clear();
	if (items.empty() || namingScene)
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}

void EditorClosePrompt::DrawItems()
{
	ImGui::TextUnformatted("Save changes before closing?");
	ImGui::TextDisabled("Checked items are saved. Unchecked items are discarded.");
	if (!error.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
		ImGui::TextWrapped("%s", error.c_str());
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
	}
	const float height = ImMin(ImGui::GetFrameHeightWithSpacing() * float(items.size()) + 4.f, ImGui::GetFontSize() * 16.f);
	if (ImGui::BeginChild("##items", {ImGui::GetFontSize() * 36, height}, ImGuiChildFlags_Borders))
	{
		for (Item& item : items)
		{
			ImGui::PushID(item.label.c_str());
			ImGui::Checkbox("##save", &item.checked);
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(item.label.c_str());
			ImGui::SetItemTooltip("%s", item.label.c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
}

void EditorClosePrompt::Save()
{
	error.clear();
	// An unchecked prefab closes first, because the scene cannot save behind it.
	if (app.scene->editingPrefab && !items.front().checked)
	{
		items.front().discard();
		items.erase(items.begin());
	}
	// Save everything before discarding, so that a failed save does not lose the other items.
	bool untitled = false;
	for (const Item& item : items)
	{
		if (!item.checked)
			continue;
		if (item.scene && app.scene->CurrentPath().empty())
			untitled = true;
		else if (!item.save(error))
		{
			Collect();
			return;
		}
	}
	if (!untitled)
	{
		DiscardUnchecked();
		Close();
		return;
	}
	namingScene = true;
	settings.sceneSaveFinished = [this](bool saved, const std::string& message)
	{
		SceneSaved(saved, message);
	};
	settings.Choose("Save Scene As");
}

void EditorClosePrompt::Discard()
{
	for (Item& item : items)
		item.checked = false;
	DiscardUnchecked();
	Close();
}

void EditorClosePrompt::DiscardUnchecked()
{
	for (const Item& item : items)
	{
		if (!item.checked)
			item.discard();
	}
}

void EditorClosePrompt::SceneSaved(bool saved, const std::string& message)
{
	namingScene = false;
	if (saved)
	{
		DiscardUnchecked();
		Close();
		return;
	}
	error = message;
	// Without a message, the user cancelled the file dialog and keeps working.
	if (message.empty())
		items.clear();
	else
		Collect();
}

void EditorClosePrompt::Close()
{
	// This asks CanClose again, which opens the prompt for anything that is still unsaved.
	items.clear();
	app.StopEngine();
}
