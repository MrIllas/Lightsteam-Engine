#include "CommandPalette.h"

#include "AssetEditor.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ModuleCamera3D.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "PanelEditor.h"
#include "ProjectHistory.h"
#include "WindowCodeEditor.h"
#include "WindowGame.h"
#include "WindowHierarchy.h"
#include "WindowLibrary.h"
#include "WindowProjectSettings.h"
#include "WindowScene.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <sstream>

void CommandPalette::Open()
{
	requested = true;
}

void CommandPalette::ProjectCommands(ModuleEditor& editor, Commands& commands)
{
	WindowProjectSettings* project = editor.projectSettings;
	ProjectHistory* history = editor.history;
	const ModuleScene& scene = project->scene;
	const std::string stopped = scene.Playing() ? "Stop Play first" : "";
	const std::string unlocked = scene.Locked() ? "Finish editing the prefab first" : stopped;
	const std::string available = history->Switching() ? "Finish the pending scene change" : unlocked;
	commands.push_back({"New Scene", "File", [history]
	{
		history->Switch({});
	}, "", available});
	commands.push_back({"Open Scene", "File", [project]
	{
		project->Choose("Open Scene");
	}, "", available});
	commands.push_back({scene.editingPrefab ? "Save Prefab" : "Save Scene", "File", [project]
	{
		project->SaveCurrent();
	}, "Ctrl+S", stopped});
	commands.push_back({"Save Scene As...", "File", [project]
	{
		project->Choose("Save Scene As");
	}, "", available});
	commands.push_back({"Build Settings", "File", [&editor, project]
	{
		project->OpenCategory("General");
		editor.OpenPanel(*project);
	}, "Ctrl+Shift+B"});
	const std::string build = project->loaded ? available : "Project settings could not be loaded";
	for (bool run : {false, true})
	{
		commands.push_back({run ? "Build and Run" : "Build Game", "File", [&editor, project, run]
		{
			editor.OpenPanel(*project);
			project->Build(run);
		}, run ? "Ctrl+B" : "", build, "export"});
	}

	std::string blocked = available;
	if (blocked.empty() && !history->CanEdit())
		blocked = "Wait for project history to be ready";
	PanelEditor* focused = editor.tabs.Focused();
	AssetEditor* asset = dynamic_cast<AssetEditor*>(focused);
	for (bool redo : {false, true})
	{
		std::string label = redo ? "Redo" : "Undo";
		if (focused)
		{
			if (!asset)
				break;
			commands.push_back({label, asset->name, [asset, redo]
			{
				if (redo)
					asset->Redo();
				else
					asset->Undo();
			}, redo ? "Ctrl+Y" : "Ctrl+Z", asset->CanUndo(redo) ? "" : "Nothing to " + label});
			continue;
		}
		const ProjectHistory::Json* group = history->Next(0, redo);
		std::string reason = blocked;
		if (group)
			label += " " + group->value("label", "");
		else if (reason.empty())
			reason = redo ? "Nothing to redo" : "Nothing to undo";
		commands.push_back({label, "Edit", [history, redo]
		{
			history->Request(0, redo);
		}, redo ? "Ctrl+Y" : "Ctrl+Z", reason});
	}
	commands.push_back({"Refresh Assets", "Edit", [history]
	{
		history->Perform([history]
		{
			history->Refresh();
		});
	}, "", blocked});

	WindowCodeEditor* code = editor.eProps->codeEditor;
	commands.push_back({"Compile Scripts", "Code Editor > Scripts", [&editor, code]
	{
		editor.OpenPanel(*code);
		code->Report(Authoring::GetProject().Compile());
	}, "", "", "C# rebuild"});
	commands.push_back({"New Behaviour...", "Code Editor > File", [&editor, code]
	{
		editor.OpenPanel(*code);
		code->NewBehaviour("Assets");
	}, "", "", "create script C#"});
	commands.push_back({"Save File", "Code Editor > File", [code]
	{
		code->RequestSave(code->activePath);
	}, "Ctrl+S", code->tabs.contains(code->activePath) ? "" : "Open a file in Code Editor first"});
	commands.push_back({"Save All Files", "Code Editor > File", [code]
	{
		code->RequestSave({});
	}, "Ctrl+Shift+S"});
}

void CommandPalette::Panels(ModuleEditor& editor, Commands& commands)
{
	auto panel = [&](const char* title, const std::string& location)
	{
		if (Window* window = editor.PanelByTitle(title))
		{
			const char* label = window->name == "Find Usages" ? "Open Find Usages Panel" : title;
			const bool blocked = editor.wasPlaying && dynamic_cast<PanelEditor*>(window);
			commands.push_back({label, location, [&editor, window]
			{
				editor.OpenPanel(*window);
			}, "", blocked ? "Stop Play first" : "", "open show window panel"});
		}
	};
	for (const ModuleEditor::WindowMenu& menu : editor.WindowMenus())
	{
		for (const std::vector<const char*>& group : menu.groups)
		{
			for (const char* title : group)
				panel(title, menu.title);
		}
	}
	commands.push_back({"Hide or Restore Tools", "View", [&editor]
	{
		editor.ToggleTools();
	}, "Ctrl+Space"});
	panel("Docs", "Help");
	panel("About", "Help");
	EditorLayouts& layouts = editor.layouts;
	commands.push_back({"Save Layout...", "View > Layouts", [&layouts]
	{
		layouts.SaveAs();
	}});
	commands.push_back({"Restore Default Layout", "View > Layouts", [&layouts]
	{
		layouts.Request({});
	}});
	for (const std::string& name : layouts.Names())
	{
		commands.push_back({"Load Layout " + name, "View > Layouts", [&layouts, name]
		{
			layouts.Request(name);
		}});
	}

	WindowLibrary* library = static_cast<WindowLibrary*>(editor.PanelByTitle("Library"));
	commands.push_back({"Search All Assets", "Library", [library]
	{
		library->SearchAllAssets();
	}, "", "", "find files project"});
	const std::string path = library->UsageTarget();
	commands.push_back({"Find Usages", "Library > Selected asset", [library, path]
	{
		library->findUsages(path);
	}, "", path.empty() ? "Select one asset in Library first" : "", "references dependencies"});

	for (Window* window : editor.windows)
	{
		WindowSettings* settings = dynamic_cast<WindowSettings*>(window);
		if (!settings)
			continue;
		for (const WindowSettings::Category& category : settings->categories)
		{
			std::string location = settings->name;
			if (category.group)
				location += std::string(" > ") + category.group;
			std::string reason = settings->PageEnabled(category) ? "" : "Project settings could not be loaded";
			for (const WindowSettings::Setting& row : category.settings)
			{
				auto open = [&editor, settings, page = category.label, label = row.label]
				{
					settings->OpenCategory(page);
					settings->revealSetting = label;
					editor.OpenPanel(*settings);
				};
				commands.push_back({row.label, location + " > " + category.label, open, "", reason, row.keywords});
			}
		}
	}
}

void CommandPalette::SceneCommands(ModuleEditor& editor, Commands& commands)
{
	using Authoring::Control;
	const bool stopped = GameTime::IsStopped();
	const bool paused = GameTime::IsPaused();
	const bool prefab = editor.projectSettings->scene.editingPrefab;
	const std::string play = prefab ? "Finish editing the prefab first" : stopped ? "" : "Already playing";
	commands.push_back({"Play", "Play", [&editor]
	{
		editor.StartPlay();
	}, "F5", play});
	commands.push_back({"Stop", "Play", []
	{
		ScriptUI::SetControl(Control::Stop);
	}, "F5", stopped ? "Start Play first" : ""});
	commands.push_back({paused ? "Resume" : "Pause", "Play", [paused]
	{
		ScriptUI::SetControl(paused ? Control::Resume : Control::Pause);
	}, "F6", stopped ? "Start Play first" : ""});
	commands.push_back({"Step Frame", "Play", []
	{
		ScriptUI::SetControl(Control::Tick);
	}, "F7", paused ? "" : "Pause Play first", "step frame"});

	commands.push_back({editor.inspecting ? "Return to Game" : "Inspect Scene", "Play", [&editor]
	{
		editor.SwitchCamera();
	}, "F8", stopped ? "Start Play first" : ""});
	commands.push_back({"Game Aspect Ratio", "Game", [&editor]
	{
		editor.gameView->OpenSettings();
	}, "", "", "view settings resolution camera statistics"});
	commands.push_back({"Fullscreen", "Scene Editor", [&editor]
	{
		editor.ToggleFullscreen();
	}, "F11", "", "borderless window"});
	WindowScene* view = static_cast<WindowScene*>(editor.PanelByTitle("Scene Editor"));
	commands.push_back({"Snap Settings", "Scene Editor > Toolbar", [&editor, view]
	{
		editor.OpenPanel(*view);
		view->toolbar.openSnaps = true;
	}, "", "", "snapping grid distance angle increment"});
	auto toggle = [&](const char* title, bool& value)
	{
		commands.push_back({title, "Scene Editor > Toolbar", [&editor, view, &value]
		{
			value = !value;
			editor.OpenPanel(*view);
		}, "", "", "toggle"});
	};
	toggle("Snap Movement", view->settings.snaps.move);
	toggle("Snap Rotation", view->settings.snaps.rotate);
	toggle("Snap Scale", view->settings.snaps.scale);
	toggle("Show Grid", view->settings.gridVisible);
	toggle("Show Gizmos", view->settings.gizmos);

	WindowHierarchy* hierarchy = static_cast<WindowHierarchy*>(editor.PanelByTitle("Hierarchy"));
	EditorHierarchy& tree = editor.eProps->hierarchy;
	SceneProperties* scene = SceneProperties::Instance();
	GameObject* object = scene->GetSelectedGO();
	ComponentTransform* transform = object ? object->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	ComponentCamera* camera = object ? object->GetComponent<ComponentCamera>(CAMERA) : nullptr;
	commands.push_back({"Focus Selection", "Scene Editor", [&editor, view]
	{
		editor.OpenPanel(*view);
		EditorHierarchy::Focus();
	}, "F", object ? "" : "Select an object first", "frame"});
	std::string blocked;
	if (!stopped)
		blocked = "Stop Play first";
	else if (!object)
		blocked = "Select an object first";
	else if (tree.Locked(object))
		blocked = "Unlock the selected object first";
	std::string align = blocked;
	if (align.empty() && !transform)
		align = "Select an object with a Transform";
	commands.push_back({"Align Selection to View", "Scene Editor", [transform]
	{
		if (!ModuleCamera3D::AlignToView(*transform, CameraProperties::Instance()->editorCamera.frustum))
		{
			LOG(LOG_TYPE::ATTENTION, "Cannot align to the Scene view. Check the parent scale.");
		}
	}, "G", align, "camera"});
	ComponentCamera* current = CameraProperties::Instance()->Main();
	if (blocked.empty())
	{
		if (!camera || !camera->Eligible())
			blocked = "Select an active screen camera";
		else if (camera->isMainCamera)
			blocked = "Already the main camera";
		else if (current && tree.Locked(current->owner))
			blocked = "Unlock the main camera first";
	}
	commands.push_back({"Set Main Camera", "Inspector > Camera", [camera]
	{
		camera->MakeMain();
	}, "", blocked});

	GameObject* parent = object ? object : scene->root;
	std::string reason;
	if (!stopped)
		reason = "Stop Play first";
	else if (!parent || scene->loadSceneRequest)
		reason = "Wait for the scene to load";
	else if (prefab && parent == scene->root)
		reason = "Select a parent inside the prefab";
	else if (tree.Locked(parent))
		reason = "Unlock the parent first";
	for (const WindowHierarchy::Creation& item : hierarchy->Creations())
	{
		std::string location = "Scene Editor > New";
		if (*item.group)
			location += std::string(" > ") + item.group;
		if (*item.category)
			location += std::string(" > ") + item.category;
		std::string name = "Create " + item.name;
		if (std::string_view(item.group) == "Light Node")
			name += " Light";
		commands.push_back({name, location, [scene, parent, &item]
		{
			const size_t count = parent->children.size();
			item.create(parent);
			if (parent->children.size() > count)
			{
				scene->Select(parent->children.back(), false);
			}
		}, "", reason, "add node"});
	}
}

CommandPalette::Commands CommandPalette::Results(ModuleEditor& editor) const
{
	// Rebuild only while open. Selection, loaded scenes and command availability can
	// change between frames, so callbacks must never outlive the current frame.
	Commands commands;
	Panels(editor, commands);
	ProjectCommands(editor, commands);
	SceneCommands(editor, commands);
	if (search.empty())
		return commands;

	std::istringstream input(search);
	std::vector<std::string> tokens;
	for (std::string word; input >> word;)
		tokens.push_back(word);
	std::erase_if(commands, [&](Command& command)
	{
		std::string details = command.location + " " + command.keywords + " " + command.shortcut;
		for (const std::string& token : tokens)
		{
			if (const char* hit = ImStristr(command.name.c_str(), nullptr, token.c_str(), nullptr))
			{
				if (hit != command.name.c_str())
					++command.rank;
			}
			else if (ImStristr(details.c_str(), nullptr, token.c_str(), nullptr))
				command.rank += 2;
			else
				return true;
		}
		if (ImStricmp(command.name.c_str(), search.c_str()) == 0)
			command.rank = -1;
		return false;
	});
	std::stable_sort(commands.begin(), commands.end(), [](const Command& left, const Command& right)
	{
		return left.rank < right.rank;
	});
	return commands;
}

std::function<void()> CommandPalette::DrawResults(Commands& commands, bool reset)
{
	const int count = int(commands.size());
	if (!count)
	{
		ImGui::TextDisabled("No matching commands");
		return {};
	}
	const bool next = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
	const bool previous = ImGui::IsKeyPressed(ImGuiKey_UpArrow);
	if (reset || selected >= count)
		selected = 0;
	if (next)
		selected = (selected + 1) % count;
	if (previous)
		selected = (selected + count - 1) % count;
	const bool enter = !reset && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));

	std::function<void()> run;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float line = ImGui::GetTextLineHeightWithSpacing();
	ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
	for (int i = 0; i < count; ++i)
	{
		Command& command = commands[i];
		const bool active = selected == i;
		const bool enabled = command.unavailable.empty();
		ImGui::PushID(i);
		ImVec2 pos = ImGui::GetCursorScreenPos();
		const float right = pos.x + ImGui::GetContentRegionAvail().x - 6;
		const bool clicked = ImGui::Selectable("##Command", active, ImGuiSelectableFlags_NoAutoClosePopups, {0, 2 * line});
		if (active && (reset || next || previous))
			ImGui::SetScrollHereY();
		if (enabled && (clicked || (enter && active)))
			run = command.run;
		if (ImGui::IsItemVisible())
		{
			const ImU32 muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
			const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
			const float end = right - ImGui::CalcTextSize(command.shortcut.c_str()).x;
			pos.x += 6;
			list->AddText({end, pos.y}, muted, command.shortcut.c_str());
			list->PushClipRect(pos, {ImMax(pos.x, end - 6), pos.y + line}, true);
			list->AddText(pos, enabled ? text : muted, command.name.c_str());
			list->PopClipRect();
			const std::string detail = enabled ? command.location : command.unavailable + "  -  " + command.location;
			list->AddText({pos.x, pos.y + line}, enabled ? muted : text, detail.c_str());
			if (ImGui::IsItemHovered() &&
				(ImGui::CalcTextSize(command.name.c_str()).x > end - pos.x - 6 || ImGui::CalcTextSize(detail.c_str()).x > right - pos.x))
			{
				ImGui::SetTooltip("%s\n%s", command.name.c_str(), detail.c_str());
			}
		}
		ImGui::PopID();
	}
	ImGui::PopItemFlag();
	return run;
}

void CommandPalette::Draw(ModuleEditor& editor)
{
	constexpr const char* title = "Command Palette";
	if (requested)
	{
		requested = false;
		search.clear();
		selected = 0;
		ImGui::OpenPopup(title);
	}
	if (!ImGui::IsPopupOpen(title))
		return;

	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float font = ImGui::GetFontSize();
	const float width = ImMin(42 * font, viewport->WorkSize.x * .95f);
	const float height = ImMin(30 * font, viewport->WorkSize.y * .85f);
	ImGui::SetNextWindowSize({width, height});
	ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Appearing, {.5f, .5f});
	bool open = true;
	if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings))
		return;
	const bool appearing = ImGui::IsWindowAppearing();
	const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (appearing || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0)))
		ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(-1);
	const bool changed = ImGui::InputTextWithHint("##Command", "Search commands, panels and settings...", &search);
	ImGui::Separator();
	std::function<void()> run;
	if (ImGui::BeginChild("Results", {0, -ImGui::GetFrameHeightWithSpacing()}))
	{
		Commands commands = Results(editor);
		run = DrawResults(commands, changed || appearing);
	}
	ImGui::EndChild();
	ImGui::Separator();
	ImGui::TextDisabled("Up / Down to select    Enter to run    Esc to close");
	if (run || escape)
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	if (run && !escape)
		run();
}
