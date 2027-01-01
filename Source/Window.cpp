#include "Window.h"

#include <utility>

namespace
{
	constexpr const char* optionsId = "##WindowOptions";

	// Name that ImGui gives to the triangle it draws in Begin when the tab bar is hidden.
	constexpr const char* unhideId = "#UNHIDE";

	const ImGuiDockNode* HiddenTabBarNode()
	{
		const ImGuiDockNode* node = ImGui::GetWindowDockNode();
		return node && node->IsHiddenTabBar() ? node : nullptr;
	}
}

bool BeginEditorBackdrop(const char* name, const ImRect& area)
{
	ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
	ImGui::SetNextWindowPos(area.Min);
	ImGui::SetNextWindowSize(area.GetSize());
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
		ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing;
	const bool visible = ImGui::Begin(name, nullptr, flags);
	ImGui::PopStyleVar(3);
	ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
	return visible;
}

bool Window::BeginWindow(ImGuiWindowFlags flags, ImVec2 padding)
{
	if (keepFocus)
	{
		flags |= ImGuiWindowFlags_NoFocusOnAppearing;
		keepFocus = false;
	}

	// Tabs cannot be switched without their bar. It stays visible after the windows separate.
	const ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
	const bool sharesTabs = window && window->DockNode && window->DockNode->Windows.Size > 1;
	if (sharesTabs)
	{
		tabBarHidden = false;
	}

	// Floating panels use the same tab controls and per-tab close buttons as docked panels.
	ImGuiWindowClass windowClass;
	windowClass.DockingAlwaysTabBar = true;
	windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
	if (tabBarHidden)
	{
		windowClass.DockNodeFlagsOverrideSet |= ImGuiDockNodeFlags_HiddenTabBar;
	}
	ImGui::SetNextWindowClass(&windowClass);
	if (dockTo)
	{
		ImGui::SetNextWindowDockID(std::exchange(dockTo, 0));
		// ImGui undocks a window that also gets a position.
		ImGui::GetCurrentContext()->NextWindowData.HasFlags &= ~ImGuiNextWindowDataFlags_HasPos;
	}
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
	const bool visible = ImGui::Begin(name.c_str(), &enabled, flags);
	ImGui::PopStyleVar();
	if (!visible)
	{
		return false;
	}

	// The project settings own the hidden tab bar state. Clear ImGui's own copy so
	// double-clicks and workspace files do not bring a hidden bar back later.
	if (ImGuiDockNode* node = ImGui::GetWindowDockNode())
	{
		node->WantHiddenTabBarToggle = false;
		if (node->LocalFlags & ImGuiDockNodeFlags_HiddenTabBar)
		{
			node->SetLocalFlags(node->LocalFlags & ~ImGuiDockNodeFlags_HiddenTabBar);
			ImGui::MarkIniSettingsDirty();
		}
	}

	bool openOptions = false;
	bool openPanels = false;
	if (HiddenTabBarNode())
	{
		// ImGui moves the window when the triangle is dragged. The window class makes it ignore single clicks.
		if (ImGui::GetHoveredID() == ImGui::GetID(unhideId))
		{
			if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{
				tabBarHidden = false;
			}
			openOptions = ImGui::IsMouseReleased(ImGuiMouseButton_Right);
		}
	}
	else if (const ImGuiTabBar* bar = ImGui::BeginWindowTabBar())
	{
		openPanels = addable && panelMenu.TabButton(*bar);
		openOptions = ImGui::WindowTabButton(optionsId, "Icon.More", "...", bar->BarRect.GetWidth());
		ImGui::DockNodeEndAmendTabBar();
	}

	// Each panel owns its popup, even when several panels share a tab bar.
	if (openOptions)
	{
		ImGui::OpenPopup(optionsId);
	}
	if (ImGui::BeginPopup(optionsId))
	{
		DrawOptionsMenu(sharesTabs);
		ImGui::EndPopup();
	}
	// The panel can have an add menu of its own.
	ImGui::PushID("Panels");
	if (openPanels)
		panelMenu.Open();
	panelMenu.Draw([this]
	{
		return addable(*this);
	});
	ImGui::PopID();
	return true;
}

void Window::DrawOptionsMenu(bool sharesTabs)
{
	const bool toggled = ImGui::MenuItem(tabBarHidden ? "Unhide" : "Hide", nullptr, false, !sharesTabs);
	if (HasOptions())
	{
		ImGui::Separator();
		DrawOptions();
	}
	// The close button is on the tab.
	if (tabBarHidden)
	{
		ImGui::Separator();
		if (ImGui::MenuItem("Close"))
		{
			enabled = false;
		}
	}
	if (toggled)
	{
		tabBarHidden = !tabBarHidden;
	}
}

bool Window::DrawLock(bool& locked, bool canLock)
{
	if (const ImGuiDockNode* node = HiddenTabBarNode())
	{
		// The lock moves to the options menu. Tint the triangle so a locked window is still recognizable.
		if (locked)
		{
			const float size = ImTrunc(ImGui::GetFontSize() * .7f);
			const ImVec2 corner = node->Pos;
			ImDrawList* draw = ImGui::GetWindowDrawList();
			draw->PushClipRect(corner, {corner.x + size, corner.y + size});
			draw->AddTriangleFilled(corner, {corner.x + size, corner.y}, {corner.x, corner.y + size}, ImGui::GetColorU32(ImGuiCol_TextLink));
			draw->PopClipRect();
		}
		return false;
	}

	ImGuiTabBar* bar = ImGui::BeginWindowTabBar();
	if (!bar)
	{
		return false;
	}
	bool clicked = false;
	if (const ImGuiTabItem* options = ImGui::TabBarFindTabByID(bar, ImGui::GetID(optionsId)))
	{
		const float right = options->Offset - ImGui::GetStyle().ItemInnerSpacing.x;
		// Tab buttons can activate on drag hover. Keep the current drop target stable.
		ImGui::BeginDisabled((!canLock && !locked) || ImGui::GetDragDropPayload() != nullptr);
		const char* icon = locked ? "Hierarchy.lock" : "Hierarchy.lock-open";
		clicked = ImGui::WindowTabButton("##WindowLock", icon, locked ? "Unlock" : "Lock", right);
		if (clicked)
		{
			locked = !locked;
		}
		ImGui::SetItemTooltip(locked ? "Unlock %s" : "Lock %s to this selection", name.c_str());
		ImGui::EndDisabled();
	}
	ImGui::DockNodeEndAmendTabBar();
	return clicked;
}

void Window::Start()
{
}

void Window::Update()
{
}

Window::Window(bool enabled)
{
	name = "NONE";
	this->enabled = enabled;
}

bool Window::HasOptions() const
{
	return false;
}

void Window::DrawOptions()
{
}

void Window::DockTo(ImGuiID node)
{
	dockTo = node;
}

bool Window::Backdrop() const
{
	return false;
}

bool Window::Unsaved() const
{
	return false;
}

void Window::ResetLayout()
{
}

const char* Window::SettingsKey() const
{
	return name.c_str();
}
