#include "AssetEditor.h"

#include <exception>
#include <utility>

namespace
{
	constexpr size_t historyLimit = 100;
}

void AssetEditor::Update()
{
	PanelEditor::Update();
	Record();
}

void AssetEditor::DrawTools()
{
	ImGui::BeginDisabled(!unsaved || !CanSave());
	if (ImGui::Button("Save"))
		Save();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Save (Ctrl+S)");
	ImGui::SameLine();
}

void AssetEditor::SetDocument(Json opened)
{
	document = std::move(opened);
	recorded = saved = document;
	done.clear();
	undone.clear();
	edited = unsaved = false;
}

void AssetEditor::Edited()
{
	edited = true;
	unsaved = document != saved;
}

void AssetEditor::Record()
{
	if (!edited || Changing() || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left))
		return;
	edited = false;
	if (document == recorded)
		return;
	done.push_back(std::move(recorded));
	if (done.size() > historyLimit)
		done.erase(done.begin());
	undone.clear();
	recorded = document;
}

void AssetEditor::Restore(std::vector<Json>& from, std::vector<Json>& to)
{
	if (edited || from.empty())
		return;
	to.push_back(std::move(document));
	document = std::move(from.back());
	from.pop_back();
	recorded = document;
	unsaved = document != saved;
	DocumentChanged();
}

void AssetEditor::Undo()
{
	Restore(done, undone);
}

void AssetEditor::Redo()
{
	Restore(undone, done);
}

bool AssetEditor::CanUndo(bool redo) const
{
	return !edited && !(redo ? undone : done).empty();
}

void AssetEditor::HistoryMenu()
{
	if (ImGui::MenuItem("Undo", "Ctrl+Z", false, CanUndo(false)))
		Undo();
	if (ImGui::MenuItem("Redo", "Ctrl+Y", false, CanUndo(true)))
		Redo();
}

void AssetEditor::Shortcuts()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	if (context.IO.WantTextInput || context.ActiveId || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
		return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
		Undo();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y))
		Redo();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
		Save();
	else
		Keys();
}

bool AssetEditor::Save()
{
	if (!unsaved)
		return true;
	if (!CanSave())
		return false;
	try
	{
		Write();
	}
	catch (const std::exception& e)
	{
		error = "Could not save " + AssetName() + ". " + e.what();
		return false;
	}
	saved = document;
	unsaved = false;
	return true;
}

void AssetEditor::Discard()
{
	document = recorded = saved;
	done.clear();
	undone.clear();
	edited = unsaved = false;
	DocumentChanged();
}

bool AssetEditor::SaveForClose(std::string& message)
{
	if (!unsaved)
		return true;
	if (Save())
	{
		error.clear();
		return true;
	}
	message = error.empty() ? "Cannot save " + AssetName() + "." : error;
	error.clear();
	return false;
}

void AssetEditor::DiscardForClose()
{
	if (unsaved)
		Discard();
}

void AssetEditor::Close()
{
	Settle([this]
	{
		enabled = false;
	});
}

void AssetEditor::Settle(std::function<void()> next)
{
	if (!unsaved)
	{
		next();
		return;
	}
	afterSettling = std::move(next);
	asking = true;
}

void AssetEditor::Dialogs()
{
	const std::string question = "Unsaved Changes##" + name;
	const std::string problem = "Save Error##" + name;
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
	if (asking)
		ImGui::OpenPopup(question.c_str());
	asking = false;
	bool settled = false;
	if (ImGui::BeginPopupModal(question.c_str(), nullptr, flags))
	{
		ImGui::Text("Save the changes to \"%s\"?", AssetName().c_str());
		ImGui::Spacing();
		ImGui::BeginDisabled(!CanSave());
		const bool save = ImGui::Button("Save");
		ImGui::EndDisabled();
		ImGui::SameLine();
		const bool discard = ImGui::Button("Don't Save");
		ImGui::SameLine();
		const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		if (discard)
			Discard();
		settled = discard || (save && Save());
		if (save || discard || cancel)
			ImGui::CloseCurrentPopup();
		if ((save || cancel) && !settled)
			afterSettling = {};
		ImGui::EndPopup();
	}
	if (settled)
	{
		const std::function<void()> next = std::exchange(afterSettling, {});
		if (next)
			next();
	}

	if (!error.empty() && !ImGui::IsPopupOpen(problem.c_str()))
		ImGui::OpenPopup(problem.c_str());
	if (ImGui::BeginPopupModal(problem.c_str(), nullptr, flags))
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

bool AssetEditor::Unsaved() const
{
	return unsaved;
}

std::string AssetEditor::TabName() const
{
	return AssetName();
}

void AssetEditor::Keys()
{
}

bool AssetEditor::CanSave() const
{
	return true;
}

bool AssetEditor::Changing() const
{
	return false;
}
