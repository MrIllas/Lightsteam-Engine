#include "PanelMaximizer.h"
#include "GameTime.h"
#include "Window.h"

#include <algorithm>
#include <climits>

namespace
{
	ImGuiWindow* Find(const Window& panel)
	{
		return ImGui::FindWindowByName(panel.name.c_str());
	}

	ImGuiDockNode* Root(const ImGuiWindow* window)
	{
		return window && window->DockNode ? ImGui::DockNodeGetRootNode(window->DockNode) : nullptr;
	}

	int TabOrder(const ImGuiTabItem& tab)
	{
		return tab.Window && tab.Window->DockOrder >= 0 ? tab.Window->DockOrder : INT_MAX;
	}
}

PanelMaximizer::PanelMaximizer(const std::vector<Window*>& windows) : windows(windows)
{
}

void PanelMaximizer::BeginPanels()
{
	if (afterPlay && GameTime::IsStopped())
	{
		requested = afterPlay;
		afterPlay = nullptr;
	}

	if (requested)
	{
		Restore();
	}
	else if (panel && (!panel->enabled || Dragged() || LayoutChanged()))
	{
		// Manual changes take priority over returning to the previous panel on Stop.
		afterPlay = nullptr;
		Restore();
	}

	if (Window* toggled = ToggledPanel())
	{
		afterPlay = nullptr;
		requested = toggled == panel ? nullptr : toggled;
		Restore();
	}
}

void PanelMaximizer::EndPanels()
{
	if (!tabOrder.empty()) RestoreTabs();

	// A panel that just opened needs a frame to receive its dock node.
	if (requested && (!requested->enabled || Maximize(*requested))) requested = nullptr;

	// Maximization is temporary. Keep the saved layout untouched until it is restored.
	if (panel) ImGui::GetCurrentContext()->SettingsDirtyTimer = 0.0f;
}

void PanelMaximizer::PlayStarted(Window& game)
{
	if (!panel || panel == &game) return;

	afterPlay = panel;
	requested = &game;
}

void PanelMaximizer::Forget(Window& closed)
{
	if (afterPlay == &closed)
	{
		afterPlay = nullptr;
	}
	if (requested == &closed)
	{
		requested = nullptr;
	}
	if (panel == &closed)
	{
		Restore();
	}
}

bool PanelMaximizer::Maximize(Window& target)
{
	ImGuiContext& context = *ImGui::GetCurrentContext();
	ImGuiWindow* window = Find(target);
	ImGuiDockNode* root = Root(window);
	if (!root || !root->HostWindow) return false;

	for (Window* other : windows)
	{
		ImGuiWindow* neighbor = Find(*other);
		if (other == &target || !other->enabled || Root(neighbor) != root) continue;

		other->enabled = false;
		other->hidden = true;
		neighbor->DockTabWantClose = true; // Leave the node now instead of after an idle frame.
	}

	panel = &target;
	rootId = root->ID;
	dockOrder = window->DockOrder;
	windowPos = window->Pos;
	windowSize = window->SizeFull;

	// An empty central node still takes space. The remaining panel fills the layout without it.
	centralId = 0;
	if (root->CentralNode && root->CentralNode != window->DockNode)
	{
		centralId = root->CentralNode->ID;
		root->CentralNode->SetLocalFlags(root->CentralNode->LocalFlags & ~ImGuiDockNodeFlags_CentralNode);
	}

	if (root->IsFloatingNode()) MaximizeFloating(*root, *window);

	// The tab moves away from the cursor, so do not treat the held button as a drag.
	context.MovingWindow = nullptr;
	ImGui::ClearActiveID();
	ImGui::FocusWindow(window);
	return true;
}

void PanelMaximizer::MaximizeFloating(ImGuiDockNode& root, const ImGuiWindow& window)
{
	const ImGuiPlatformMonitor* monitor = ImGui::GetViewportPlatformMonitor(window.Viewport);
	rootPos = root.Pos;
	rootSize = root.Size;
	root.Pos = monitor->WorkPos;
	root.Size = monitor->WorkSize;
	root.AuthorityForPos = root.AuthorityForSize = ImGuiDataAuthority_DockNode;
}

void PanelMaximizer::Reset()
{
	Restore();
	requested = nullptr;
	afterPlay = nullptr;
	tabOrder.clear();
}

void PanelMaximizer::Restore()
{
	if (!panel) return;

	ImGuiContext* context = ImGui::GetCurrentContext();
	ImGuiWindow* window = Find(*panel);

	if (ImGuiDockNode* central = ImGui::DockContextFindNodeByID(context, centralId))
	{
		central->SetLocalFlags(central->LocalFlags | ImGuiDockNodeFlags_CentralNode);
	}

	// A lone floating panel keeps following the cursor while its tab is dragged.
	ImGuiDockNode* root = ImGui::DockContextFindNodeByID(context, rootId);
	const bool following = Dragged() && window->DockNode == root;
	if (!following) window->Pos = windowPos;

	if (root && root->IsFloatingNode())
	{
		root->Size = rootSize;
		root->AuthorityForSize = ImGuiDataAuthority_DockNode;
		if (!following)
		{
			root->Pos = rootPos;
			root->AuthorityForPos = ImGuiDataAuthority_DockNode;
		}
	}
	if (window->DockNode && window->DockNode != root)
	{
		// The dock tree updates next frame. Give the panel its place back right away.
		window->DockNode->Pos = windowPos;
		window->DockNode->Size = windowSize;
	}
	window->SizeFull = windowSize;
	window->DockOrder = dockOrder;

	tabOrder.clear();
	for (Window* other : windows)
	{
		if (ImGuiWindow* neighbor = Find(*other)) tabOrder.emplace_back(neighbor, neighbor->DockOrder);
		if (!other->hidden) continue;

		// Only a panel opened by the user takes the focus.
		other->keepFocus = !other->enabled;
		other->enabled = true;
		other->hidden = false;
	}

	panel = nullptr;
	ImGui::MarkIniSettingsDirty();
}

void PanelMaximizer::RestoreTabs()
{
	// Returning tabs are appended after the ones that stayed. Put them back in order.
	for (const auto& [window, order] : tabOrder)
	{
		window->DockOrder = order;
	}
	for (const auto& [window, order] : tabOrder)
	{
		if (!window->DockNode || !window->DockNode->TabBar) continue;

		auto& tabs = window->DockNode->TabBar->Tabs;
		std::stable_sort(tabs.begin(), tabs.end(), [](const ImGuiTabItem& a, const ImGuiTabItem& b)
		{
			return TabOrder(a) < TabOrder(b);
		});
	}
	tabOrder.clear();
}

Window* PanelMaximizer::ToggledPanel() const
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
	{
		// The close button, the options menu and the empty tab bar have their own IDs.
		for (Window* candidate : windows)
		{
			const ImGuiWindow* window = candidate->enabled ? Find(*candidate) : nullptr;
			if (window && window->DockNode && context.HoveredId == window->TabId) return candidate;
		}
	}

	if (context.IO.WantTextInput || context.OpenPopupStack.Size > 0) return nullptr;

	// Own Space while Shift is held, so keyboard navigation does not activate an item with it.
	if (context.IO.KeyMods == ImGuiMod_Shift)
	{
		ImGui::SetKeyOwner(ImGuiKey_Space, ImHashStr("PanelMaximizer"));
	}

	return ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_Space) ? HoveredPanel() : nullptr;
}

Window* PanelMaximizer::HoveredPanel() const
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiWindow* hovered = context.HoveredWindow;
	if (!hovered) return nullptr;

	for (Window* candidate : windows)
	{
		const ImGuiWindow* window = candidate->enabled ? Find(*candidate) : nullptr;
		if (!window) continue;
		if (hovered->RootWindow == window) return candidate;

		// The dock host owns the tab bar above the panel.
		const ImGuiDockNode* node = window->DockNode;
		if (node && node->VisibleWindow == window && node->HostWindow == hovered &&
			node->Rect().Contains(context.IO.MousePos)) return candidate;
	}
	return nullptr;
}

bool PanelMaximizer::LayoutChanged() const
{
	for (const Window* other : windows)
	{
		if (other == panel || !other->enabled) continue;

		const ImGuiWindow* window = Find(*other);
		const bool opened = !window || !window->WasActive;
		const ImGuiDockNode* root = Root(window);
		if (opened || (root && root->ID == rootId)) return true;
	}
	return false;
}

bool PanelMaximizer::Dragged() const
{
	const ImGuiWindow* moving = ImGui::GetCurrentContext()->MovingWindow;
	return moving && moving == Find(*panel) && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
}
