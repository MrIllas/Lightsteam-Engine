#include "GameTime.h"
#include "PanelMaximizer.h"
#include "Window.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

// --panel-test runs real docking with synthetic input, without a display or Vulkan device.
namespace
{
	constexpr ImGuiID Dockspace = 0x4C534550;

	void Require(bool condition, const std::string& message)
	{
		if (!condition) throw std::runtime_error(message);
	}

	class TestPanel : public Window
	{
	public:
		TestPanel(const char* title, bool enabled = true) : Window(enabled)
		{
			name = title;
		}

		void Update() override
		{
			if (BeginWindow())
			{
				if (showLock)
				{
					DrawLock(locked, canLock);
				}
				if (input) ImGui::InputText("##Input", text, sizeof(text));
				if (ImGui::Button("Activate")) ++activations;
				for (int i = 0; i < 200; ++i)
				{
					ImGui::Text("Row %d", i);
				}
			}
			ImGui::End();
		}

		bool showLock = false;
		bool canLock = false;
		bool locked = false;
		bool input = false;
		char text[32] = "";
		int activations = 0;
	};

	class Fixture
	{
	public:
		explicit Fixture(bool emptyCentralNode = false)
		{
			ImGui::CreateContext();
			ImGuiIO& io = ImGui::GetIO();
			io.DisplaySize = {1280, 720};
			io.DeltaTime = 1.0f / 60.0f;
			io.IniFilename = nullptr;
			io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
			io.ConfigInputTrickleEventQueue = false;
			io.Fonts->Build();
			ImGui::GetStyle().WindowMenuButtonPosition = ImGuiDir_None;
			ImGui::GetCurrentContext()->SettingsLoaded = true;

			for (Window* panel : {&scene, &game, &inspector, &library, &console, &docs, &loose, &groupA, &groupB})
			{
				panels.push_back(panel);
			}

			beforePanels = [this, emptyCentralNode] { Build(emptyCentralNode); };
			Frame();
			Settle();
		}

		~Fixture()
		{
			GameTime::Stop();
			ImGui::DestroyContext();
		}

		void Frame()
		{
			ImGui::NewFrame();
			if (beforePanels)
			{
				beforePanels();
				beforePanels = nullptr;
			}
			ImGui::DockSpaceOverViewport(Dockspace);
			if (ImGui::BeginMainMenuBar()) ImGui::EndMainMenuBar();
			maximizer.BeginPanels();
			for (Window* panel : panels)
			{
				if (panel->enabled) panel->Update();
			}
			maximizer.EndPanels();
			ImGui::Render();
		}

		// Also lets the double-click time expire between gestures.
		void Settle()
		{
			for (int i = 0; i < 30; ++i)
			{
				Frame();
			}
		}

		void MoveTo(ImVec2 position)
		{
			ImGui::GetIO().AddMousePosEvent(position.x, position.y);
			Frame();
			Frame();
		}

		void Button(bool down)
		{
			ImGui::GetIO().AddMouseButtonEvent(0, down);
			Frame();
		}

		void DoubleClick(ImVec2 position)
		{
			MoveTo(position);
			Button(true);
			Button(false);
			Button(true);
			Frame();
			Button(false);
		}

		void ShiftSpace(ImGuiKey extra = ImGuiKey_None)
		{
			ImGuiIO& io = ImGui::GetIO();
			io.AddKeyEvent(ImGuiMod_Shift, true);
			if (extra) io.AddKeyEvent(extra, true);
			Frame();
			io.AddKeyEvent(ImGuiKey_Space, true);
			Frame();
			io.AddKeyEvent(ImGuiKey_Space, false);
			io.AddKeyEvent(ImGuiMod_Shift, false);
			if (extra) io.AddKeyEvent(extra, false);
			Frame();
			Frame();
		}

		static ImGuiWindow* Get(const Window& panel)
		{
			return ImGui::FindWindowByName(panel.name.c_str());
		}

		static ImVec2 Tab(const Window& panel)
		{
			const ImRect rect = Get(panel)->DC.DockTabItemRect;
			return {rect.Min.x + 12, rect.GetCenter().y};
		}

		static ImVec2 Center(const Window& panel)
		{
			return Get(panel)->Rect().GetCenter();
		}

		static bool Visible(const Window& panel)
		{
			const ImGuiWindow* window = Get(panel);
			return window && window->Active && !window->Hidden && window->DockNode &&
				window->DockNode->VisibleWindow == window;
		}

		static int TabOrder(const Window& panel)
		{
			const ImGuiWindow* window = Get(panel);
			ImGuiTabBar* bar = window->DockNode ? window->DockNode->TabBar : nullptr;
			ImGuiTabItem* tab = bar ? ImGui::TabBarFindTabByID(bar, window->TabId) : nullptr;
			return tab ? ImGui::TabBarGetTabOrder(bar, tab) : -1;
		}

		static ImRect Workspace()
		{
			return ImGui::DockBuilderGetNode(Dockspace)->Rect();
		}

		static bool Fills(const Window& panel, const ImRect& area)
		{
			const ImRect rect = Get(panel)->Rect();
			return rect.Min.x == area.Min.x && rect.Min.y == area.Min.y &&
				rect.Max.x == area.Max.x && rect.Max.y == area.Max.y;
		}

		// ImGui's own serialized layout, plus what is actually on screen.
		std::string Layout() const
		{
			std::string layout = ImGui::SaveIniSettingsToMemory();
			for (const Window* panel : panels)
			{
				const ImGuiWindow* window = Get(*panel);
				layout += panel->name + (panel->enabled ? " open" : " closed");
				if (window && panel->enabled)
				{
					const ImRect rect = window->Rect();
					layout += Visible(*panel) ? " visible" : " behind";
					layout += " tab " + std::to_string(TabOrder(*panel));
					layout += " scroll " + std::to_string(window->Scroll.y);
					for (float value : {rect.Min.x, rect.Min.y, rect.Max.x, rect.Max.y})
					{
						layout += " " + std::to_string(value);
					}
				}
				layout += "\n";
			}
			return layout;
		}

		void RequireLayout(const std::string& expected, const std::string& message) const
		{
			const std::string current = Layout();
			if (current == expected) return;
			printf("--- expected\n%s\n--- current\n%s\n", expected.c_str(), current.c_str());
			throw std::runtime_error(message);
		}

		TestPanel scene{"Scene"}, game{"Game"}, inspector{"Inspector"}, library{"Library"}, console{"Console"};
		TestPanel docs{"Docs", false}, loose{"Loose"}, groupA{"Group A"}, groupB{"Group B"};
		std::vector<Window*> panels;
		PanelMaximizer maximizer{panels};

	private:
		void Build(bool emptyCentralNode)
		{
			ImGui::DockBuilderAddNode(Dockspace, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(Dockspace, {1280, 700});
			ImGuiID center = Dockspace;
			const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.25f, nullptr, &center);
			const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.3f, nullptr, &center);
			const ImGuiID middle = emptyCentralNode ? bottom : center;
			for (const char* title : {"Game", "Scene", "Docs"})
			{
				ImGui::DockBuilderDockWindow(title, middle);
			}
			ImGui::DockBuilderDockWindow("Inspector", right);
			for (const char* title : {"Library", "Console"})
			{
				ImGui::DockBuilderDockWindow(title, bottom);
			}
			ImGui::DockBuilderFinish(Dockspace);

			ImGuiID left = ImGui::DockBuilderAddNode();
			const ImGuiID group = left;
			ImGui::DockBuilderSetNodePos(group, {300, 120});
			ImGui::DockBuilderSetNodeSize(group, {400, 260});
			const ImGuiID other = ImGui::DockBuilderSplitNode(left, ImGuiDir_Right, 0.4f, nullptr, &left);
			ImGui::DockBuilderDockWindow("Group A", left);
			ImGui::DockBuilderDockWindow("Group B", other);
			ImGui::DockBuilderFinish(group);

			ImGui::SetNextWindowPos({760, 100});
			ImGui::SetNextWindowSize({240, 200});
			ImGui::Begin("Loose");
			ImGui::End();
		}

		std::function<void()> beforePanels;
	};

	void TestDocked(bool emptyCentralNode)
	{
		Fixture f(emptyCentralNode);
		for (TestPanel* panel : {&f.scene, &f.game, &f.inspector, &f.library, &f.console})
		{
			// Select the tab and give the panel some state first.
			f.MoveTo(f.Tab(*panel));
			f.Button(true);
			f.Button(false);
			Require(!f.maximizer.Maximized(), "A single click maximized " + panel->name);
			ImGui::SetScrollY(f.Get(*panel), 120);
			f.Settle();
			const std::string layout = f.Layout();
			Require(f.Visible(*panel), panel->name + " was not selected");

			f.DoubleClick(f.Tab(*panel));
			Require(f.maximizer.Maximized() == panel, "Double-click did not maximize " + panel->name);
			Require(f.Fills(*panel, f.Workspace()), panel->name + " does not fill the workspace");
			Require(f.Get(*panel)->DockNode->Windows.Size == 1, "Neighboring tabs stayed next to " + panel->name);
			for (Window* other : {(Window*)&f.scene, (Window*)&f.game, (Window*)&f.inspector, (Window*)&f.library, (Window*)&f.console})
			{
				Require(other == panel || !f.Get(*other)->Active, other->name + " stayed visible");
			}
			for (Window* floating : {(Window*)&f.loose, (Window*)&f.groupA, (Window*)&f.groupB})
			{
				Require(f.Visible(*floating), floating->name + " was hidden by a docked panel");
			}
			f.Settle();
			Require(ImGui::GetCurrentContext()->SettingsDirtyTimer == 0.0f, "Maximized layout could be saved");

			f.DoubleClick(f.Tab(*panel));
			Require(!f.maximizer.Maximized(), "Double-click did not restore " + panel->name);
			f.Settle();
			f.RequireLayout(layout, "Restoring " + panel->name + " changed the layout");
		}
		printf("PASS docked panels maximize and restore%s\n", emptyCentralNode ? " around an empty center" : "");
	}

	void TestInstantRestore()
	{
		Fixture f;
		const ImRect before = f.Get(f.inspector)->Rect();
		f.DoubleClick(f.Tab(f.scene));
		f.Settle();
		f.MoveTo(f.Tab(f.scene));
		f.Button(true);
		f.Button(false);
		f.Button(true);
		Require(f.Get(f.inspector)->Active, "Neighbors did not return with the double-click");
		f.Frame();
		Require(f.Fills(f.inspector, before) && f.Visible(f.inspector), "Restoring took more than one extra frame");
		f.Button(false);
		puts("PASS instant transition");
	}

	void TestTargets()
	{
		Fixture f;
		const std::string layout = f.Layout();
		const ImRect bar = f.Get(f.scene)->DockNode->TabBar->BarRect;
		f.DoubleClick({bar.Max.x - 80, bar.GetCenter().y});
		Require(!f.maximizer.Maximized(), "Empty tab bar space maximized a panel");
		f.DoubleClick({bar.Max.x - 10, bar.GetCenter().y});
		Require(!f.maximizer.Maximized(), "The options menu maximized a panel");
		if (ImGui::GetCurrentContext()->OpenPopupStack.Size > 0) ImGui::ClosePopupToLevel(0, true);
		f.Settle();
		f.DoubleClick(f.Center(f.scene));
		Require(!f.maximizer.Maximized(), "Panel contents maximized a panel");
		f.Settle();
		f.RequireLayout(layout, "Ignored double-clicks changed the layout");

		const ImRect tab = f.Get(f.inspector)->DC.DockTabItemRect;
		f.DoubleClick({tab.Max.x - 10, tab.GetCenter().y});
		Require(!f.maximizer.Maximized() && !f.inspector.enabled, "The close button did not just close its panel");
		puts("PASS only the tab itself reacts to double-clicks");
	}

	void TestWindowLock()
	{
		Fixture f;
		ImGui::SetLabelIconProvider(nullptr, [](void*, const char*) -> ImTextureID { return 1; });
		f.inspector.showLock = true;
		f.loose.showLock = true;
		f.Settle();
		auto click = [&](TestPanel& panel, bool menu)
		{
			auto* node = f.Get(panel)->DockNode;
			auto* bar = node->TabBar;
			auto* lock = ImGui::TabBarFindTabByID(bar, ImHashStr("##WindowLock", 0, node->ID));
			auto* options = ImGui::TabBarFindTabByID(bar, ImHashStr("##WindowOptions", 0, node->ID));
			Require(lock && options && lock->Width == options->Width, "Missing or mismatched window buttons");
			Require(lock->Offset + lock->Width + ImGui::GetStyle().ItemInnerSpacing.x == options->Offset &&
					options->Offset + options->Width == bar->BarRect.GetWidth(), "Window buttons moved apart");
			auto* button = menu ? options : lock;
			f.MoveTo({bar->BarRect.Min.x + button->Offset + button->Width * .5f, bar->BarRect.GetCenter().y});
			f.Button(true);
			f.Button(false);
		};
		click(f.inspector, false);
		Require(!f.inspector.locked, "Disabled lock accepted a click");
		f.inspector.canLock = true;
		click(f.inspector, false);
		Require(f.inspector.locked && !f.maximizer.Maximized(), "Lock click did not just lock the panel");
		click(f.inspector, true);
		Require(f.inspector.locked && !ImGui::GetCurrentContext()->OpenPopupStack.empty(), "Lock blocked the options menu");
		ImGui::ClosePopupToLevel(0, true);
		f.Settle();
		f.DoubleClick(f.Tab(f.inspector));
		f.Settle();
		f.inspector.canLock = false;
		click(f.inspector, false);
		Require(!f.inspector.locked && f.maximizer.Maximized() == &f.inspector, "Could not unlock a maximized panel");
		f.loose.canLock = true;
		click(f.loose, false);
		Require(f.loose.locked && !f.inspector.locked, "Floating lock affected another panel");
		puts("PASS window lock, disabled state and adjacent options menu");
	}

	void TestShortcut()
	{
		Fixture f;
		f.MoveTo(f.Center(f.inspector));
		f.ShiftSpace();
		Require(f.maximizer.Maximized() == &f.inspector, "Shift+Space did not maximize the hovered panel");
		f.MoveTo(f.Tab(f.inspector));
		f.ShiftSpace();
		Require(!f.maximizer.Maximized(), "Shift+Space over the tab bar did not restore");
		f.Settle();
		f.MoveTo(f.Center(f.inspector));
		f.ShiftSpace(ImGuiMod_Ctrl);
		Require(!f.maximizer.Maximized(), "Ctrl+Shift+Space maximized a panel");

		GameTime::Play();
		f.ShiftSpace();
		Require(f.maximizer.Maximized() == &f.inspector, "Shift+Space is unavailable during Play");
		f.ShiftSpace();
		GameTime::Stop();
		f.Settle();
		Require(!f.maximizer.Maximized(), "Shift+Space did not restore during Play");

		// Keyboard navigation activates the highlighted button with Space.
		ImGui::FocusWindow(f.Get(f.inspector));
		ImGui::SetNavID(f.Get(f.inspector)->GetID("Activate"), ImGuiNavLayer_Main, 0, {});
		ImGui::SetNavCursorVisible(true);
		f.ShiftSpace();
		Require(f.maximizer.Maximized() == &f.inspector && !f.inspector.activations, "Shift+Space activated a button");
		f.ShiftSpace();
		f.Settle();

		f.inspector.input = true;
		f.Settle();
		const ImGuiWindow* window = f.Get(f.inspector);
		f.MoveTo({window->DC.CursorStartPos.x + 20, window->DC.CursorStartPos.y + 8});
		f.Button(true);
		f.Button(false);
		f.Frame();
		Require(ImGui::GetIO().WantTextInput, "Expected an active text field");
		f.ShiftSpace();
		Require(!f.maximizer.Maximized(), "Shift+Space maximized a panel while typing");
		puts("PASS Shift+Space");
	}

	void TestOpenAndClose()
	{
		Fixture f;
		// Maximize the second tab, so the first one returns after it.
		f.DoubleClick(f.Tab(f.game));
		f.Settle();
		f.docs.enabled = true;
		f.Settle();
		Require(!f.maximizer.Maximized() && f.Visible(f.docs) && f.Visible(f.inspector) && f.Visible(f.library),
			"Opening a panel did not restore the layout around it");
		Require(ImGui::GetCurrentContext()->NavWindow == f.Get(f.docs), "The opened panel has no focus");
		Require(f.TabOrder(f.scene) == 0 && f.TabOrder(f.game) == 1 && f.TabOrder(f.docs) == 2,
			"Opening a panel changed the tab order");
		f.docs.enabled = false;
		ImGui::FocusWindow(f.Get(f.scene));
		f.Settle();

		// A hidden neighbor opens the same way as a closed panel.
		f.DoubleClick(f.Tab(f.scene));
		f.Settle();
		Require(!f.console.enabled && f.console.hidden, "Hidden panels must look closed to the View menu");
		f.console.enabled = true;
		f.Settle();
		Require(!f.maximizer.Maximized() && f.Visible(f.console) && !f.console.hidden &&
				ImGui::GetCurrentContext()->NavWindow == f.Get(f.console),
			"A hidden panel did not open");

		f.DoubleClick(f.Tab(f.scene));
		f.Settle();
		const ImRect tab = f.Get(f.scene)->DC.DockTabItemRect;
		f.MoveTo({tab.Max.x - 10, tab.GetCenter().y});
		f.Button(true);
		f.Button(false);
		f.Settle();
		Require(!f.maximizer.Maximized() && !f.scene.enabled && f.Visible(f.game) && f.Visible(f.inspector),
			"Closing the maximized panel did not restore the others");
		f.scene.enabled = true;
		f.Settle();
		Require(f.Get(f.scene)->DockNode == f.Get(f.game)->DockNode, "The closed panel lost its place");
		puts("PASS opening and closing panels while maximized");
	}

	void TestDragging()
	{
		Fixture f;
		const ImVec2 size = f.Get(f.inspector)->Size;
		f.DoubleClick(f.Tab(f.inspector));
		f.Settle();
		const ImVec2 start = f.Tab(f.inspector);
		f.MoveTo(start);
		f.Button(true);
		f.MoveTo({start.x + 30, start.y + 60});
		f.MoveTo({500, 300});
		Require(!f.maximizer.Maximized() && f.Visible(f.scene) && f.Visible(f.library), "Dragging did not restore the layout");
		Require(ImGui::GetCurrentContext()->MovingWindow == f.Get(f.inspector), "The dragged panel stopped following the cursor");
		f.Button(false);
		f.Settle();
		const ImGuiWindow* window = f.Get(f.inspector);
		Require(window->DockNode->IsFloatingNode() && window->Size.x <= size.x && window->Size.y <= size.y,
			"The dragged panel did not undock at its previous size");
		puts("PASS dragging a maximized tab");
	}

	void TestFloating()
	{
		Fixture f;
		const std::string layout = f.Layout();
		const ImGuiPlatformMonitor& monitor = ImGui::GetCurrentContext()->FallbackMonitor;
		const ImRect screen(monitor.WorkPos.x, monitor.WorkPos.y,
			monitor.WorkPos.x + monitor.WorkSize.x, monitor.WorkPos.y + monitor.WorkSize.y);
		for (TestPanel* panel : {&f.loose, &f.groupA, &f.groupB})
		{
			f.DoubleClick(f.Tab(*panel));
			f.Settle();
			Require(f.maximizer.Maximized() == panel && f.Fills(*panel, screen), panel->name + " does not fill its monitor");
			Require(f.Visible(f.scene) && f.Visible(f.inspector), "A floating panel hid the docked layout");
			f.DoubleClick(f.Tab(*panel));
			f.Settle();
			f.RequireLayout(layout, "Restoring " + panel->name + " changed its place");
		}

		const ImVec2 size = f.Get(f.loose)->Size;
		f.DoubleClick(f.Tab(f.loose));
		f.Settle();
		const ImVec2 start = f.Tab(f.loose);
		f.MoveTo(start);
		f.Button(true);
		f.MoveTo({start.x + 200, start.y + 150});
		Require(!f.maximizer.Maximized() && f.Get(f.loose)->Size.x == size.x && f.Get(f.loose)->Size.y == size.y,
			"Dragging a floating panel did not restore its size");
		Require(f.Get(f.loose)->Rect().Contains(ImGui::GetIO().MousePos), "The floating panel left the cursor");
		f.Button(false);
		puts("PASS floating panels");
	}

	void TestPlay()
	{
		Fixture f;
		const std::string layout = f.Layout();
		auto play = [&]
		{
			GameTime::Play();
			f.game.enabled = true;
			f.maximizer.PlayStarted(f.game);
			f.Settle();
		};

		play();
		Require(!f.maximizer.Maximized(), "Play maximized Game from the normal layout");
		GameTime::Stop();
		f.Settle();

		f.DoubleClick(f.Tab(f.scene));
		play();
		Require(f.maximizer.Maximized() == &f.game && f.Fills(f.game, f.Workspace()), "Play did not maximize Game");
		GameTime::Stop();
		f.Settle();
		Require(f.maximizer.Maximized() == &f.scene && f.Fills(f.scene, f.Workspace()), "Stop did not return to Scene");
		f.DoubleClick(f.Tab(f.scene));
		f.Settle();
		f.RequireLayout(layout, "Play changed the layout");

		f.DoubleClick(f.Tab(f.scene));
		play();
		f.DoubleClick(f.Tab(f.game));
		f.Settle();
		GameTime::Stop();
		f.Settle();
		Require(!f.maximizer.Maximized(), "Stop ignored a manual restore");

		f.DoubleClick(f.Tab(f.scene));
		play();
		f.DoubleClick(f.Tab(f.game));
		f.Settle();
		f.DoubleClick(f.Tab(f.library));
		f.Settle();
		GameTime::Stop();
		f.Settle();
		Require(f.maximizer.Maximized() == &f.library, "Stop ignored a manually maximized panel");
		puts("PASS Play and Stop");
	}

	void TestShutdown()
	{
		std::string saved;
		std::string layout;
		{
			Fixture f(true);
			layout = f.Layout();
			f.DoubleClick(f.Tab(f.inspector));
			f.Settle();

			// The editor restores right before ImGui saves its settings on exit.
			f.maximizer.Restore();
			saved = ImGui::SaveIniSettingsToMemory();
			Require(f.scene.enabled && f.library.enabled && !f.docs.enabled, "Closing the editor lost open panels");
		}
		if (!layout.starts_with(saved)) printf("--- expected\n%s\n--- saved\n%s\n", layout.c_str(), saved.c_str());
		Require(layout.starts_with(saved), "Closing the editor saved the maximized layout");
		puts("PASS the normal layout is saved on exit");
	}
}

int PanelMaximizerTest()
{
	TestDocked(false);
	TestDocked(true);
	TestInstantRestore();
	TestTargets();
	TestWindowLock();
	TestShortcut();
	TestOpenAndClose();
	TestDragging();
	TestFloating();
	TestPlay();
	TestShutdown();
	return 0;
}
