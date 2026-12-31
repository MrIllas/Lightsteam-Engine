#define IMGUI_DEFINE_MATH_OPERATORS
#include "AssetEditor.h"
#include "EditorDrawer.h"
#include "External/PugiXml/src/pugixml.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

namespace
{
	constexpr size_t historyLimit = 100;
	constexpr ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
}

AssetEditor::AssetEditor(const char* title) : Window(false)
{
	name = title;
	// Panels only dock beside panels of the same editor.
	panelClass.ClassId = ImHashStr(title);
	panelClass.DockingAllowUnclassed = false;
	panelClass.DockingAlwaysTabBar = true;
	panelClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
}

#pragma region Window

void AssetEditor::Update()
{
	BeginFrame();
	const bool visible = docked ? BeginEditorBackdrop(name.c_str(), area) : BeginFloating();
	if (visible)
	{
		if (!docked) DrawHeader();
		DrawToolbar();
		DrawDockSpace();
	}
	ImGui::End();
	if (visible) DrawPanels();
	Record();
}

bool AssetEditor::BeginFloating()
{
	const ImVec2 room = ImGui::GetMainViewport()->WorkSize;
	if (moveToMouse)
	{
		ImGui::SetNextWindowPos(floatingPos);
		ImGui::SetNextWindowSize(ImMin(floatingSize, room));
		ImGui::SetNextWindowFocus();
	}
	ImGui::SetNextWindowSize(ImMin(floatingSize, room), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints({640, 360}, {FLT_MAX, FLT_MAX});
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | barFlags;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	const bool visible = ImGui::Begin(name.c_str(), nullptr, flags);
	ImGui::PopStyleVar();
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (followMouse)
	{
		// The tab that the user dragged is gone. Hand the drag over to the window.
		ImGui::StartMouseMovingWindow(window);
		ImGui::GetCurrentContext()->ActiveIdClickOffset = ImGui::GetMousePos() - floatingPos;
	}
	moveToMouse = followMouse = false;
	floatingSize = window->SizeFull;
	return visible;
}

void AssetEditor::DrawHeader()
{
	ImRect room = EditorDrawer::DrawHeader(name.c_str());
	const float size = ImGui::GetFontSize();
	const ImVec2 corner(room.Max.x - size, room.GetCenter().y - size * .5f);
	const bool close = ImGui::CloseButton(ImGui::GetID("##Close"), corner - ImGui::GetStyle().FramePadding);
	room.Max.x -= size + ImGui::GetStyle().ItemSpacing.x;
	if (EditorDrawer::OptionsButton(room)) ImGui::OpenPopup("##EditorOptions");
	if (ImGui::BeginPopup("##EditorOptions"))
	{
		if (ImGui::MenuItem("Move to Main Window")) Dock();
		if (ImGui::MenuItem("Close")) Close();
		ImGui::EndPopup();
	}
	const std::string title = AssetName() + (unsaved ? " *" : "");
	ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), room.Min, room.Max, room.Max.x, title.c_str(), nullptr, nullptr);
	ImGui::SetCursorPos({0, EditorDrawer::HeaderHeight()});
	if (close) Close();
}

void AssetEditor::DrawToolbar()
{
	const float frame = ImGui::GetFrameHeight();
	const float height = ImTrunc(frame * 4 / 3);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	if (ImGui::BeginChild("##Toolbar", {0, height}, 0, barFlags))
	{
		const ImVec2 size = ImGui::GetWindowSize();
		const float top = ImTrunc((height - frame) * .5f);
		ImGui::SetCursorPos({8, top});
		ImGui::BeginDisabled(!unsaved || !CanSave());
		if (ImGui::Button("Save")) Save();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Save (Ctrl+S)");
		ImGui::SameLine();
		DrawTools();
		// The chat opens in the main window, so a separate editor has no button for it.
		if (docked)
		{
			const char* chat = "Ember Chat";
			const float width = ImGui::CalcTextSize(chat).x + 2 * ImGui::GetStyle().FramePadding.x;
			ImGui::SetCursorPos({ImMax(8.f, size.x - width - 8), top});
			if (ImGui::ToggleButton(chat, chatOpen) && toggleChat) toggleChat();
		}
		const ImVec2 bottom = ImGui::GetWindowPos() + ImVec2(0, height - 1);
		ImGui::GetWindowDrawList()->AddRectFilled(bottom, bottom + ImVec2(size.x, 1), ImGui::GetColorU32(ImGuiCol_Border));
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::SetCursorPos({0, ImGui::GetItemRectMax().y - ImGui::GetWindowPos().y});
}

void AssetEditor::DrawDockSpace()
{
	const ImGuiID root = ImHashStr((name + "/Panels").c_str());
	const ImVec2 size = ImMax(ImGui::GetContentRegionAvail(), ImVec2(1, 1));
	if (layoutReset || !ImGui::DockBuilderGetNode(root))
	{
		ImGui::DockBuilderRemoveNode(root);
		ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(root, size);
		BuildLayout(root);
		ImGui::DockBuilderFinish(root);
		for (Panel& panel : panels) panel.open = true;
		layoutReset = false;
	}
	ImGui::DockSpace(root, size, 0, &panelClass);
}

std::string AssetEditor::PanelName(const char* title) const
{
	return std::string(title) + "##" + name;
}

void AssetEditor::AddPanel(const char* title, std::function<void()> draw, ImGuiWindowFlags flags)
{
	panels.push_back({title, PanelName(title), std::move(draw), flags});
}

void AssetEditor::DockPanel(const char* title, ImGuiID node) const
{
	ImGui::DockBuilderDockWindow(PanelName(title).c_str(), node);
}

void AssetEditor::DrawPanels()
{
	// The last panel stays, because its tab bar has the button that brings the others back.
	const bool closable = std::ranges::count_if(panels, &Panel::open) > 1;
	for (Panel& panel : panels)
	{
		if (!panel.open) continue;
		ImGui::SetNextWindowClass(&panelClass);
		ImGui::SetNextWindowSize({360, 420}, ImGuiCond_FirstUseEver);
		if (panel.dockTo)
		{
			ImGui::SetNextWindowDockID(std::exchange(panel.dockTo, 0));
			ImGui::SetNextWindowFocus();
		}
		if (ImGui::Begin(panel.window.c_str(), closable ? &panel.open : nullptr, panel.flags | ImGuiWindowFlags_NoFocusOnAppearing))
		{
			DrawPanelMenu(panel);
			panel.draw();
		}
		ImGui::End();
	}
}

void AssetEditor::DrawPanelMenu(Panel& panel)
{
	bool pressed = false;
	if (const ImGuiTabBar* bar = ImGui::BeginWindowTabBar())
	{
		pressed = panel.menu.TabButton(*bar);
		ImGui::DockNodeEndAmendTabBar();
	}
	// The panel can have an add menu of its own.
	ImGui::PushID("Panels");
	if (pressed) panel.menu.Open();
	const ImGuiDockNode* node = ImGui::GetWindowDockNode();
	if (node) panel.menu.Draw([this, node] { return Addable(*node); });
	ImGui::PopID();
}

AddMenu::Entries AssetEditor::Addable(const ImGuiDockNode& node)
{
	AddMenu::Entries entries;
	for (Panel& panel : panels)
	{
		const ImGuiWindow* window = ImGui::FindWindowByName(panel.window.c_str());
		if (panel.open && window && window->DockNode == &node) continue;
		AddMenu::Entry entry{panel.title, panel.title};
		if (panel.open) entry.tip = "Already open. Moves it here.";
		entry.add = [&panel, id = node.ID]
		{
			panel.open = true;
			panel.dockTo = id;
		};
		entries.push_back(std::move(entry));
	}
	return entries;
}

void AssetEditor::Dock()
{
	docked = true;
}

void AssetEditor::Float(ImVec2 position, bool dragged)
{
	docked = false;
	floatingPos = position;
	moveToMouse = true;
	followMouse = dragged;
}

bool AssetEditor::Dragged() const
{
	const ImGuiWindow* moving = ImGui::GetCurrentContext()->MovingWindow;
	return !docked && moving && moving->RootWindowDockTree == ImGui::FindWindowByName(name.c_str());
}

bool AssetEditor::Owns(const ImGuiWindow* window) const
{
	if (!window) return false;
	const ImGuiWindow* root = window->RootWindowDockTree;
	if (root == ImGui::FindWindowByName(name.c_str())) return true;
	for (const Panel& panel : panels)
	{
		// The user can also drag a panel out of the editor.
		const ImGuiWindow* floating = ImGui::FindWindowByName(panel.window.c_str());
		if (floating && floating->RootWindowDockTree == root) return true;
	}
	return false;
}

#pragma endregion

#pragma region Document

void AssetEditor::SetDocument(Json opened)
{
	document = std::move(opened);
	recorded = saved = document;
	done.clear();
	undone.clear();
	edited = unsaved = false;
}

void AssetEditor::Record()
{
	if (!edited || Changing() || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
	edited = false;
	if (document == recorded) return;
	done.push_back(std::move(recorded));
	if (done.size() > historyLimit) done.erase(done.begin());
	undone.clear();
	recorded = document;
	unsaved = document != saved;
}

void AssetEditor::Restore(std::vector<Json>& from, std::vector<Json>& to)
{
	if (edited || from.empty()) return;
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

void AssetEditor::HistoryMenu()
{
	if (ImGui::MenuItem("Undo", "Ctrl+Z", false, !done.empty())) Undo();
	if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !undone.empty())) Redo();
}

void AssetEditor::Shortcuts()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	if (context.IO.WantTextInput || context.ActiveId || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) Undo();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) Redo();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) Save();
	else Keys();
}

bool AssetEditor::Save()
{
	if (!unsaved) return true;
	if (!CanSave()) return false;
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

void AssetEditor::Close()
{
	Settle([this] { enabled = false; });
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
	if (asking) ImGui::OpenPopup(question.c_str());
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
		if (discard) Discard();
		settled = discard || (save && Save());
		if (save || discard || cancel) ImGui::CloseCurrentPopup();
		if ((save || cancel) && !settled) afterSettling = {};
		ImGui::EndPopup();
	}
	if (settled)
	{
		const std::function<void()> next = std::exchange(afterSettling, {});
		if (next) next();
	}

	if (!error.empty() && !ImGui::IsPopupOpen(problem.c_str())) ImGui::OpenPopup(problem.c_str());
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

void AssetEditor::LoadSettings(const pugi::xml_node& settings)
{
	docked = !settings.attribute("floating").as_bool();
	const ImVec2 size(settings.attribute("width").as_float(), settings.attribute("height").as_float());
	if (std::isfinite(size.x) && std::isfinite(size.y) && size.x >= 1 && size.y >= 1) floatingSize = size;
	const std::string closed = settings.attribute("closed").as_string();
	for (Panel& panel : panels) panel.open = !closed.contains(std::string(";") + panel.title + ";");
	// A tab in the main window waits until the user opens it again.
	if (docked) enabled = false;
}

void AssetEditor::SaveSettings(pugi::xml_node settings) const
{
	for (const char* attribute : {"floating", "width", "height", "closed"})
	{
		if (!settings.attribute(attribute)) settings.append_attribute(attribute);
	}
	settings.attribute("floating") = !docked;
	settings.attribute("width") = floatingSize.x;
	settings.attribute("height") = floatingSize.y;
	std::string closed = ";";
	for (const Panel& panel : panels)
	{
		if (!panel.open) closed += std::string(panel.title) + ";";
	}
	settings.attribute("closed") = closed.c_str();
}

#pragma endregion
