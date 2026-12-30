#include "Window.h"

namespace
{
	constexpr const char* optionsId = "##WindowOptions";

	ImGuiTabBar* BeginWindowTabBar()
	{
		auto* node = ImGui::GetWindowDockNode();
		if (!node || node->VisibleWindow != ImGui::GetCurrentWindow() || !ImGui::DockNodeBeginAmendTabBar(node))
		{
			return nullptr;
		}
		return node->TabBar;
	}
}

bool BeginEditorBackdrop(const char* name, ImVec2 inset)
{
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(viewport->Pos);
	ImGui::SetNextWindowSize({viewport->Size.x - inset.x, viewport->Size.y - inset.y});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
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

	// Floating panels use the same tab controls and per-tab close buttons as docked panels.
	ImGuiWindowClass windowClass;
	windowClass.DockingAlwaysTabBar = true;
	windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
	ImGui::SetNextWindowClass(&windowClass);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
	const bool visible = ImGui::Begin(name.c_str(), &enabled, flags);
	ImGui::PopStyleVar();
	if (!visible)
	{
		return false;
	}

	if (auto* bar = BeginWindowTabBar())
	{
		const bool clicked = ImGui::WindowTabButton(optionsId, "Icon.More", "...", bar->BarRect.GetWidth());
		ImGui::DockNodeEndAmendTabBar();

		// Each panel owns its popup, even when several panels share a tab bar.
		if (clicked)
		{
			ImGui::OpenPopup(optionsId);
		}
		if (ImGui::BeginPopup(optionsId))
		{
			DrawOptions();
			ImGui::EndPopup();
		}
	}
	return true;
}

bool Window::DrawLock(bool& locked, bool canLock)
{
	auto* bar = BeginWindowTabBar();
	if (!bar)
	{
		return false;
	}
	bool clicked = false;
	if (const auto* options = ImGui::TabBarFindTabByID(bar, ImGui::GetID(optionsId)))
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
