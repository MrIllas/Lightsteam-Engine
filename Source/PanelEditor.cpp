#define IMGUI_DEFINE_MATH_OPERATORS
#include "PanelEditor.h"
#include "EditorDrawer.h"
#include "External/PugiXml/src/pugixml.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	constexpr ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
}

PanelEditor::PanelEditor(const char* title) : Window(false)
{
	name = title;
	// Panels only dock beside panels of the same editor.
	panelClass.ClassId = ImHashStr(title);
	panelClass.DockingAllowUnclassed = false;
	panelClass.DockingAlwaysTabBar = true;
	panelClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
}

void PanelEditor::Update()
{
	BeginFrame();
	const bool visible = docked ? BeginEditorBackdrop(name.c_str(), area) : BeginFloating();
	if (visible)
	{
		if (!docked) DrawHeader();
		DrawToolbar();
		DrawDockSpace();
		DrawPanels();
		DrawDialogs();
	}
	ImGui::End();
}

bool PanelEditor::BeginFloating()
{
	const ImVec2 room = ImGui::GetMainViewport()->WorkSize;
	if (moveToMouse)
	{
		ImGui::SetNextWindowPos(floatingPos);
		ImGui::SetNextWindowFocus();
	}
	ImGui::SetNextWindowSize(ImMin(floatingSize, room), moveToMouse ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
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

void PanelEditor::DrawHeader()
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
	const std::string title = TabName() + (Unsaved() ? " *" : "");
	ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), room.Min, room.Max, room.Max.x, title.c_str(), nullptr, nullptr);
	ImGui::SetCursorPos({0, EditorDrawer::HeaderHeight()});
	if (close) Close();
}

void PanelEditor::DrawToolbar()
{
	const float frame = ImGui::GetFrameHeight();
	const float height = ImTrunc(frame * 4 / 3);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	if (ImGui::BeginChild("##Toolbar", {0, height}, 0, barFlags))
	{
		const ImVec2 size = ImGui::GetWindowSize();
		const float top = ImTrunc((height - frame) * .5f);
		ImGui::SetCursorPos({8, top});
		DrawTools();
		const ImVec2 bottom = ImGui::GetWindowPos() + ImVec2(0, height - 1);
		ImGui::GetWindowDrawList()->AddRectFilled(bottom, bottom + ImVec2(size.x, 1), ImGui::GetColorU32(ImGuiCol_Border));
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::SetCursorPos({0, ImGui::GetItemRectMax().y - ImGui::GetWindowPos().y});
}

void PanelEditor::DrawDockSpace()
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
		if (layoutReset)
		{
			for (Panel& panel : panels)
			{
				panel.open = true;
				panel.dockTo = 0;
			}
		}
		layoutReset = false;
	}
	ImGui::DockSpace(root, size, 0, &panelClass);
}

std::string PanelEditor::PanelName(const char* title) const
{
	return std::string(title) + "##" + name;
}

void PanelEditor::AddPanel(const char* title, std::function<void()> draw, ImGuiWindowFlags flags)
{
	panels.push_back({title, PanelName(title), std::move(draw), flags});
}

void PanelEditor::DockPanel(const char* title, ImGuiID node) const
{
	ImGui::DockBuilderDockWindow(PanelName(title).c_str(), node);
}

void PanelEditor::RevealPanel(const char* title)
{
	for (Panel& panel : panels)
	{
		if (panel.window != PanelName(title)) continue;
		panel.open = true;
		panel.focus = true;
		return;
	}
}

void PanelEditor::DrawPanels()
{
	// The last panel stays, because its tab bar has the button that brings the others back.
	const bool closable = std::ranges::count_if(panels, &Panel::open) > 1;
	for (Panel& panel : panels)
	{
		if (!panel.open) continue;
		ImGui::SetNextWindowClass(&panelClass);
		ImGui::SetNextWindowSize({360, 420}, ImGuiCond_FirstUseEver);
		if (std::exchange(panel.focus, false)) ImGui::SetNextWindowFocus();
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

void PanelEditor::DrawPanelMenu(Panel& panel)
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

AddMenu::Entries PanelEditor::Addable(const ImGuiDockNode& node)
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

void PanelEditor::Dock()
{
	docked = true;
	if (selectTab) selectTab();
}

void PanelEditor::Float(ImVec2 position, bool dragged)
{
	docked = false;
	floatingPos = position;
	moveToMouse = true;
	followMouse = dragged;
}

bool PanelEditor::Dragged() const
{
	const ImGuiWindow* moving = ImGui::GetCurrentContext()->MovingWindow;
	return !docked && moving && moving->RootWindowDockTree == ImGui::FindWindowByName(name.c_str());
}

bool PanelEditor::Owns(const ImGuiWindow* window) const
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

void PanelEditor::LoadSettings(const pugi::xml_node& settings)
{
	docked = !settings.attribute("floating").as_bool();
	const ImVec2 size(settings.attribute("width").as_float(), settings.attribute("height").as_float());
	if (std::isfinite(size.x) && std::isfinite(size.y) && size.x >= 1 && size.y >= 1) floatingSize = size;
	const std::string closed = settings.attribute("closed").as_string();
	for (Panel& panel : panels) panel.open = !closed.contains(std::string(";") + panel.title + ";");
	if (!panels.empty() && std::ranges::none_of(panels, &Panel::open)) panels.front().open = true;
	// A tab in the main window waits until the user opens it again.
	if (docked) enabled = false;
}

void PanelEditor::SaveSettings(pugi::xml_node settings) const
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
