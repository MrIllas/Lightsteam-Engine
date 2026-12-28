#include "AssetVault.h"
#include "Application.h"
#include "WindowCodeEditor.h"
#include "EmberTranscript.h"
#include "JsonDocument.h"
#include "WindowLibrary.h"
#include "WindowHierarchy.h"
#include "WindowScene.h"
#include "WindowGame.h"
#include "ComponentUI.h"
#include "GameTime.h"
#include "ImGuizmo/ImGuizmo.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "ProjectCatalog.h"
#include "ProjectCreation.h"
#include "Primitives.h"
#include "GameBuilder.h"
#include "GameObject.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "ResourceModel.h"
#include "MeshImporter.h"
#include "Material.h"
#include "assimp/scene.h"
#include "SceneFormat.h"
#include "Renderer.h"
#include <SDL3/SDL.h>
#include "LSUUID.h"
#include "imgui_internal.h"
#include <stdexcept>

namespace fs = std::filesystem;
using LibraryFiles::Move;

namespace
{
	void Require(bool condition, const std::string& message)
	{
		if (!condition) throw std::runtime_error(message);
	}

	// Run the real widgets with synthetic input, without a display or Vulkan device.
	void TestGrid(ProjectFolder& root)
	{
		Application app(nullptr);
		WindowCodeEditor code(app);
		EditorProperties::Instance()->codeEditor = &code;
		auto* files = FileSystemProperties::Instance();
		GameFiles::Write("Packages/Primitives/sample.txt", "sample");
		ProjectManager::FolderSystemUpdate(files->packagesFolder, true);
		LibraryThumbnails thumbnails;
		WindowLibrary library(thumbnails, true);
		library.Start();

		ImGui::CreateContext();
		auto& io = ImGui::GetIO();
		io.DisplaySize = {1100, 600};
		io.IniFilename = nullptr;
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		io.ConfigInputTrickleEventQueue = false;
		io.Fonts->Build();
		auto frame = [&]
		{
			ImGui::NewFrame();
			ImGui::SetNextWindowPos({0, 0});
			ImGui::SetNextWindowSize({1000, 500});
			library.Update();
			if (code.enabled) code.Update();
			code.Dialogs();
			ImGui::Render();
		};
		auto click = [&](ImVec2 pos, ImGuiKey modifier = ImGuiKey_None, int button = ImGuiMouseButton_Left)
		{
			io.AddMousePosEvent(pos.x, pos.y);
			if (modifier) io.AddKeyEvent(modifier, true);
			io.AddMouseButtonEvent(button, true);
			frame();
			io.AddMouseButtonEvent(button, false);
			frame();
			if (modifier) io.AddKeyEvent(modifier, false);
			frame();
		};
		const auto shortcut = [&](ImGuiKey key, bool ctrl = true)
		{
			if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
			io.AddKeyEvent(key, true);
			frame();
			io.AddKeyEvent(key, false);
			if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
			frame();
		};
		auto drag = [&](ImVec2 from, ImVec2 to)
		{
			io.AddMousePosEvent(from.x, from.y);
			io.AddMouseButtonEvent(0, true);
			frame();
			io.AddMousePosEvent(from.x + 12, from.y);
			frame();
			io.AddMousePosEvent(to.x, to.y);
			frame();
			frame();
			io.AddMouseButtonEvent(0, false);
			frame();
			frame();
		};
		// Allow the floating dock node, tab bar and child windows to settle.
		for (int i = 0; i < 4; ++i)
		{
			frame();
		}
		auto childWindow = [](const char* name)
		{
			for (auto* window : ImGui::GetCurrentContext()->Windows)
			{
				if (strstr(window->Name, name)) return window;
			}
			throw std::runtime_error(std::string("Missing child window: ") + name);
		};

		auto* view = childWindow("Library##BoxView");
		const auto grid = view->DC.CursorStartPos;
		const auto tree = childWindow("Library##Hierarchy")->DC.CursorStartPos;
		const auto tile = [&](int column) { return ImVec2(grid.x + 30 + column * 68, grid.y + 24); };
		auto& context = *ImGui::GetCurrentContext();
		auto popup = [&]()
		{
			Require(!context.OpenPopupStack.empty() && context.OpenPopupStack.back().Window, "Expected an open menu");
			return context.OpenPopupStack.back().Window;
		};
		auto checkFocus = [&](const char* expected, const char* action = "Rename")
		{
			frame();
			io.AddInputCharactersUTF8("Sample");
			frame();
			const auto& input = context.InputTextState;
			Require(context.ActiveId == input.ID && input.TextA.Data && !strcmp(input.TextA.Data, expected),
				std::string("Expected immediate keyboard input after ") + action + ": " + expected);
			ImGui::ClosePopupToLevel(0, true);
			frame();
		};
		// Rename precedes Delete at the end of the folder menu. Typing should replace the name immediately.
		click(tile(0), ImGuiKey_None, ImGuiMouseButton_Right);
		auto* menu = popup();
		click({menu->Pos.x + 30, menu->Pos.y + menu->Size.y - menu->WindowPadding.y - 6 - ImGui::GetTextLineHeightWithSpacing()});
		checkFocus("Sample");
		// Follow the hovered menu ID so adding a template cannot silently
		// change which create dialog this test exercises.
		auto choose = [&](ImGuiWindow* window, const char* label)
		{
			const auto id = window->GetID(label);
			const float bottom = window->Pos.y + window->Size.y;
			ImVec2 cursor{window->DC.CursorStartPos.x + 10, window->DC.CursorStartPos.y + 6};
			for (; cursor.y < bottom; cursor.y += ImGui::GetTextLineHeightWithSpacing())
			{
				io.AddMousePosEvent(cursor.x, cursor.y);
				frame();
				if (context.HoveredId != id) continue;
				if (popup() == window) click(cursor);
				return;
			}
			throw std::runtime_error(std::string("Missing Library menu item: ") + label);
		};
		for (const char* label : {"Folder", "Skybox", "Material", "Shader", "Shader Include", "Text File", "JSON File", "Audio"})
		{
			click({grid.x + 320, grid.y + 120}, ImGuiKey_None, ImGuiMouseButton_Right);
			menu = popup();
			click({menu->DC.CursorStartPos.x + 10, menu->DC.CursorStartPos.y + 6});
			auto* submenu = popup();
			Require(submenu->Pos.x > menu->Pos.x + menu->Size.x, "New submenu overlaps its parent");
			choose(submenu, label);
			if (!strcmp(label, "Audio"))
			{
				frame();
				frame();
				auto* audio = popup();
				Require(audio != submenu, "Audio submenu did not open");
				choose(audio, "Playlist");
			}
			checkFocus("Sample", label);
		}

		// At maximum zoom C moves to the second row, below the fold.
		pugi::xml_document settings;
		auto node = settings.append_child("Library");
		library.SaveZoom(node);
		Require(node.attribute("zoom").as_float() == .25f, "Unexpected default Library zoom");
		auto loadZoom = [&](float value)
		{
			node.attribute("zoom") = value;
			library.LoadZoom(node);
			frame();
			frame();
		};
		click(tile(3));
		loadZoom(1);
		Require(view->ScrollMax.y > 0 && view->Scroll.y >= view->ScrollMax.y - 1,
			"Zoom did not keep the selected asset visible");
		loadZoom(.25f);

		// The folder precedes A, B and C. Select the range, then toggle B off.
		click(tile(1));
		click(tile(3), ImGuiMod_Shift);
		click(tile(2), ImGuiMod_Ctrl);

		// Drive the Library's own options menu, then move the same selection in list mode.
		auto* dock = ImGui::FindWindowByName("Library")->DockNode;
		Require(dock && dock->TabBar, "Missing Library tab bar");
		const auto bar = dock->TabBar->BarRect;
		// ImGui's overlapping tab buttons require a hover frame before the press.
		const ImVec2 button{bar.Max.x - 10, bar.GetCenter().y};
		io.AddMousePosEvent(button.x, button.y);
		frame();
		click(button);
		auto* options = popup();
		const auto middle = options->Pos.x + options->Size.x / 2;
		const float sliderY = options->Pos.y + options->Size.y - options->WindowPadding.y - 9;
		drag({middle, sliderY}, {middle + 89, sliderY});
		library.SaveZoom(node);
		Require(node.attribute("zoom").as_float() == 1, "Zoom slider did not reach maximum");
		Require(view->ContentSize.y > 512, "Maximum zoom did not produce large tiles");
		drag({middle + 89, sliderY}, {middle - 89, sliderY});
		library.SaveZoom(node);
		Require(node.attribute("zoom").as_float(-1) == 0 && view->ContentSize.x > 600 &&
				view->ContentSize.y < 120,
			"Zero zoom did not produce compact full-width rows");
		ImGui::ClosePopupToLevel(0, true);
		frame();
		drag({grid.x + 40, grid.y + 38}, {grid.x + 450, grid.y + 12});
		Require(fs::exists("Assets/Group/A.txt") && fs::exists("Assets/Group/C.txt") &&
				fs::exists("Assets/B.txt"),
			"Zoom lost selection or list drop failed");
		loadZoom(.25f);
		puts("PASS Library zoom slider, settings, large tiles, list rows and retained selection");

		const ImVec2 group{tree.x + 75, tree.y + 24};
		drag(tile(1), group);
		Require(fs::exists("Assets/Group/B.txt"), "Folder tree drop failed");
		click(group);
		Require(files->currentFolder->path == "Assets/Group", "Tree navigation failed");
		frame();
		const auto* folders = childWindow("Library##Hierarchy");
		click({tree.x + 75, folders->DC.CursorMaxPos.y - 6});
		Require(files->currentFolder->path == "Packages/Primitives" && files->currentFolder->ReadOnly(),
			"Cannot browse read-only package, opened " + files->currentFolder->path);
		click(tile(0));
		shortcut(ImGuiKey_F2, false);
		shortcut(ImGuiKey_D);
		Require(context.OpenPopupStack.empty() && !fs::exists("Packages/Primitives/sample 1.txt"),
			"Library shortcuts allowed a read-only package edit");
		drag(tile(0), group);
		Require(fs::exists("Packages/Primitives/sample.txt") && !fs::exists("Assets/Group/sample.txt"),
			"Moved a package file");
		click(group);
		frame();
		puts("PASS Library package navigation and move protection");

		// Group holds A, B and C. Moving a selection shows exactly what it contains.
		const ImVec2 assets{tree.x + 48, tree.y + 6};
		const auto located = [](const std::string& folder, const std::string& names)
		{
			for (char name : names)
			{
				if (!fs::exists(folder + "/" + name + ".txt")) return false;
			}
			return true;
		};
		const auto open = [&](ImVec2 folder)
		{
			click(folder);
			frame();
		};
		const ImVec2 corner{tile(2).x + 70, tile(2).y + 90};
		drag(corner, tile(1));
		drag(tile(1), assets);
		Require(located("Assets", "BC") && located("Assets/Group", "A"), "Box selection missed or added a tile");
		open(assets);
		drag(corner, tile(1));
		drag(tile(1), tile(0));
		Require(located("Assets/Group", "ABC"), "Box selection in the parent folder failed");
		open(group);

		click(tile(0));
		io.AddKeyEvent(ImGuiMod_Shift, true);
		drag(corner, tile(2));
		io.AddKeyEvent(ImGuiMod_Shift, false);
		frame();
		drag(tile(0), assets);
		Require(located("Assets", "AC") && located("Assets/Group", "B"), "Shift did not add to the box selection");
		open(assets);
		click(tile(1));
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		drag(corner, tile(1));
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		frame();
		drag(tile(2), tile(0));
		Require(located("Assets/Group", "BC") && located("Assets", "A"), "Ctrl did not toggle the box selection");
		drag(tile(1), tile(0));
		open(group);

		// Escape restores the selection held before the drag.
		click(tile(0));
		io.AddKeyEvent(ImGuiMod_Shift, true);
		io.AddMousePosEvent(corner.x, corner.y);
		io.AddMouseButtonEvent(0, true);
		frame();
		io.AddMousePosEvent(tile(1).x, tile(1).y);
		frame();
		io.AddKeyEvent(ImGuiKey_Escape, true);
		frame();
		io.AddKeyEvent(ImGuiKey_Escape, false);
		io.AddKeyEvent(ImGuiMod_Shift, false);
		io.AddMouseButtonEvent(0, false);
		frame();
		drag(tile(0), assets);
		Require(located("Assets", "A") && located("Assets/Group", "BC"), "Escape did not restore the selection");
		open(assets);
		drag(tile(1), tile(0));
		open(group);
		loadZoom(0);

		// In list view, the space after a name selects instead of moving.
		drag({grid.x + 450, grid.y + 12}, {grid.x + 460, grid.y + 38});
		Require(located("Assets/Group", "ABC"), "Dragging beside a name moved the asset");
		drag({grid.x + 30, grid.y + 12}, assets);
		Require(located("Assets", "AB") && located("Assets/Group", "C"), "List box selection failed");
		open(assets);
		click({grid.x + 450, grid.y + 38});
		click({grid.x + 450, grid.y + 64}, ImGuiMod_Shift);
		drag({grid.x + 30, grid.y + 38}, {grid.x + 30, grid.y + 12});
		Require(located("Assets/Group", "ABC"), "Clicking beside a name did not select its row");
		loadZoom(.25f);
		open(group);
		puts("PASS Library box selection, modifiers, Escape and list rows");

		click(tile(0));
		shortcut(ImGuiKey_C);
		shortcut(ImGuiKey_V);
		shortcut(ImGuiKey_V);
		Require(located("Assets/Group", "ABC") && fs::exists("Assets/Group/A 1.txt") && fs::exists("Assets/Group/A 2.txt"),
			"Copy did not number its names");
		// The last copy is selected, so it can be cut straight away.
		shortcut(ImGuiKey_X);
		Require(fs::exists("Assets/Group/A 2.txt"), "Cut moved the asset before pasting");
		open(assets);
		click({grid.x + 600, grid.y + 300});
		shortcut(ImGuiKey_V);
		Require(fs::exists("Assets/A 2.txt") && !fs::exists("Assets/Group/A 2.txt"), "Cut and paste did not move the asset");
		shortcut(ImGuiKey_V);
		Require(!fs::exists("Assets/A 3.txt"), "A cut item was pasted twice");
		shortcut(ImGuiKey_X);
		io.AddKeyEvent(ImGuiKey_Escape, true);
		frame();
		io.AddKeyEvent(ImGuiKey_Escape, false);
		open(group);
		click({grid.x + 600, grid.y + 300});
		shortcut(ImGuiKey_V);
		Require(fs::exists("Assets/A 2.txt") && !fs::exists("Assets/Group/A 2.txt"), "Escape did not cancel the cut");
		puts("PASS Library cut, copy, paste, numbered names and cancelled cut");

		// Clicking a folder and dragging it straight away must not open it.
		open(assets);
		click(tile(0));
		drag(tile(0), tile(1));
		Require(files->currentFolder == &root, "Dragging a folder after a click opened it");
		for (int i = 0; i < 30; ++i)
		{
			frame();
		}
		click(tile(0));
		click(tile(0));
		frame();
		Require(files->currentFolder->path == "Assets/Group", "Double-click did not open the folder");
		puts("PASS Library folder drag after a click, and double-click");

		// Tree rows: Assets, Group, Inner, Other. Inner starts closed.
		fs::create_directories("Assets/Group/Inner/Deep");
		fs::create_directories("Assets/Other");
		ProjectManager::FolderSystemUpdate(&root, true);
		open(assets);
		open(group);
		const auto row = [&](int index) { return ImVec2(tree.x + 95, tree.y + 6 + index * ImGui::GetTextLineHeightWithSpacing()); };
		const auto hold = [&](ImVec2 from, ImVec2 to, int frames)
		{
			io.AddMousePosEvent(from.x, from.y);
			io.AddMouseButtonEvent(0, true);
			frame();
			io.AddMousePosEvent(from.x + 12, from.y);
			frame();
			io.AddMousePosEvent(to.x, to.y);
			for (int i = 0; i < frames; ++i)
			{
				frame();
			}
		};
		const auto release = [&]
		{
			io.AddMouseButtonEvent(0, false);
			frame();
			frame();
		};

		const auto toolbar = childWindow("Library##Browser")->DC.CursorStartPos;
		drag(tile(1), {toolbar.x + 8, toolbar.y + 8});
		Require(fs::exists("Assets/A 1.txt") && !fs::exists("Assets/Group/A 1.txt"), "Dropping on the parent arrow failed");

		hold(tile(1), row(2), 60);
		io.AddMousePosEvent(row(3).x + 20, row(3).y);
		frame();
		frame();
		release();
		Require(fs::exists("Assets/Group/Inner/Deep/A.txt"), "Hovering a closed tree folder during a drag did not open it");

		drag(row(4), row(2));
		Require(fs::exists("Assets/Group/Inner/Other") && !fs::exists("Assets/Other"), "Dragging a tree folder into a tree folder failed");
		drag(tile(0), assets);
		Require(fs::exists("Assets/Inner/Other") && !fs::exists("Assets/Group/Inner"), "Dragging a folder tile into the tree failed");

		open(assets);
		click(tile(0));
		loadZoom(1);
		const float bottom = view->InnerRect.Max.y - 3;
		hold({grid.x + 30, grid.y + 24}, {grid.x + 30, bottom}, 90);
		Require(context.DragDropActive && view->Scroll.y > 100, "Dragging near the edge did not scroll");
		io.AddMousePosEvent(grid.x + 30, view->InnerRect.Min.y + 3);
		for (int i = 0; i < 180; ++i)
		{
			frame();
		}
		Require(context.DragDropActive && view->Scroll.y < 100, "Dragging near the top did not scroll back");
		io.AddMousePosEvent(1050, 550);
		release();
		loadZoom(.25f);

		// Leave A, B and C in Group for the following tests.
		fs::rename("Assets/Inner/Deep/A.txt", "Assets/Group/A.txt");
		fs::remove_all("Assets/Inner");
		fs::remove("Assets/A 1.txt");
		fs::remove("Assets/A 2.txt");
		ProjectManager::FolderSystemUpdate(&root, true);
		open(group);
		puts("PASS Library parent arrow, tree folder drags, hover to open and edge scrolling");

		// A filter changes the order used by range selection and dragging.
		// The magnifying glass is part of the input's click target.
		click({grid.x + 36, grid.y - 17});
		io.AddInputCharactersUTF8("c.TXT");
		frame();
		loadZoom(0);
		loadZoom(.25f);
		drag(tile(0), {tree.x + 48, tree.y + 6});
		Require(fs::exists("Assets/C.txt") && !fs::exists("Assets/Group/C.txt"), "Filtered root drop failed");

		// Copy B, then use the folder tree's search shortcut to filter Group to A.
		open(group);
		click(tile(1));
		shortcut(ImGuiKey_C);
		open(group);
		shortcut(ImGuiKey_F);
		frame();
		io.AddInputCharactersUTF8("B");
		frame();
		shortcut(ImGuiKey_A);
		io.AddInputCharactersUTF8("A");
		frame();
		Require(context.ActiveId == childWindow("Library##Browser")->GetID("##search") &&
				context.InputTextState.TextA.Data && !strcmp(context.InputTextState.TextA.Data, "A"),
			"Ctrl+F or text selection in Library search failed");
		click({grid.x + 600, grid.y + 300});
		shortcut(ImGuiKey_A);
		shortcut(ImGuiKey_D);
		Require(fs::exists("Assets/Group/A 1.txt") && !fs::exists("Assets/Group/B 1.txt"),
			"Duplicate did not use only the filtered selection");
		shortcut(ImGuiKey_F2, false);
		frame();
		io.AddInputCharactersUTF8("Renamed");
		frame();
		shortcut(ImGuiKey_Enter, false);
		Require(fs::exists("Assets/Group/Renamed.txt") && !fs::exists("Assets/Group/A 1.txt") &&
				fs::exists("Assets/Group/A.txt"), "F2 did not rename the new copy and keep its extension");
		open(group);
		click({grid.x + 600, grid.y + 300});
		shortcut(ImGuiKey_V);
		Require(fs::exists("Assets/Group/B 1.txt"), "Duplicate replaced the Library clipboard");
		shortcut(ImGuiKey_A);
		shortcut(ImGuiKey_F2, false);
		Require(context.OpenPopupStack.empty(), "F2 renamed a multiple selection");
		shortcut(ImGuiKey_D);
		Require(fs::exists("Assets/Group/A 1.txt") && fs::exists("Assets/Group/B 2.txt") &&
				fs::exists("Assets/Group/B 3.txt") && fs::exists("Assets/Group/Renamed 1.txt"),
			"Ctrl+D did not duplicate the whole selection");
		puts("PASS Library search focus, filtered select all, F2, duplicate and clipboard preservation");

		// Exercise the real editor save shortcut and warning, including cancellation.
		const std::string draft = "Assets/Invalid.JSON";
		GameFiles::Write(draft, "[1,]");
		code.OpenDocument(draft);
		for (int i = 0; i < 5; ++i)
		{
			frame();
		}
		io.AddInputCharactersUTF8("x");
		frame();
		auto saveDraft = [&]
		{
			io.AddKeyEvent(ImGuiMod_Ctrl, true);
			io.AddKeyEvent(ImGuiKey_S, true);
			frame();
			io.AddKeyEvent(ImGuiKey_S, false);
			io.AddKeyEvent(ImGuiMod_Ctrl, false);
			frame();
			frame();
			auto* warning = popup();
			Require(strstr(warning->Name, "Invalid JSON"), "Expected JSON save warning");
			return ImVec2(warning->Pos.x + warning->WindowPadding.x,
				warning->Pos.y + warning->Size.y - warning->WindowPadding.y - ImGui::GetFrameHeight() / 2);
		};
		auto buttons = saveDraft();
		click({buttons.x + 12, buttons.y});
		Require(GameFiles::Read(draft) == "[1,]", "Cancelled save changed JSON on disk");
		buttons = saveDraft();
		click({buttons.x + ImGui::CalcTextSize("Cancel").x + 35, buttons.y});
		Require(GameFiles::Read(draft).contains('x'), "Save Anyway did not persist invalid JSON");
		code.enabled = false;
		fs::remove(draft);

		TextEditor json;
		json.SetLanguage(TextEditor::LookupLanguage("JSON"));
		Require(json.GetLanguageName() == "JSON", "Missing JSON highlighter");
		const std::string compact = R"({"z":[{},1.00],"a":"a \" b","z":123456789012345678901})";
		json.SetText(compact);
		auto contents = [&] { return json.GetSectionText({0, 0}, {json.GetLineCount(), 0}); };
		Require(JsonDocument::Format(json, false) && contents().starts_with("{\n    \"z\": [\n        {}"),
			"JSON indentation or key order failed");
		const auto pretty = contents();
		Require(JsonDocument::Format(json, true) && contents() == compact, "Minification changed JSON tokens");
		json.Undo();
		Require(contents() == pretty, "Minify was not undoable");
		json.Undo();
		Require(contents() == compact, "Format was not undoable");
		json.SetText("[1,]");
		Require(!JsonDocument::Format(json, false) && contents() == "[1,]", "Formatting changed invalid JSON");
		Require(!JsonDocument::Validate("// comment\ntrue").empty() &&
				JsonDocument::Validate("[\n  1,]").contains("Line 2, column 5"),
			"JSON validation or location failed");
		puts("PASS JSON syntax, validation, formatting, undo, cancel and Save Anyway");
		code.NewBehaviour("Assets/Group");
		frame();
		frame();
		checkFocus("Assets/Group/Sample.cs");
		puts("PASS Library submenu spacing and focus for rename, folder, skybox, material, text, JSON and playlist");

		// The Vault must leave heading markers literal in TXT, even for uppercase extensions.
		ImGui::NewFrame();
		ImGui::SetNextWindowSize({500, 300});
		ImGui::Begin("Document preview test");
		EmberTranscript transcript;
		auto height = [&](int id, const char* text, const char* file)
		{
			const float before = ImGui::GetCursorPosY();
			transcript.Message(id, false, text, nullptr, file);
			return ImGui::GetCursorPosY() - before;
		};
		const float normal = height(0, "A heading", "Note.txt");
		const float literal = height(1, "# Heading", "Note.TXT");
		const float heading = height(2, "# Heading", "Note.md");
		ImGui::End();
		ImGui::Render();
		Require(std::abs(literal - normal) < 1.f && heading > literal, "Vault formatted TXT as Markdown");
		puts("PASS Vault literal TXT and Markdown heading rendering");
		files->currentFolder = &root;
		ImGui::DestroyContext();
		EditorProperties::Instance()->codeEditor = nullptr;
		puts("PASS Library range selection, Ctrl toggle, grid and tree drops, navigation and search");
	}

	void TestSceneStartup(ProjectFolder& root)
	{
		GameBuilder::Settings settings;
		const std::string main = "Assets/Scenes/Main.sc";
		const std::string other = "Assets/Levels/Start.sc";
		Require(Projects::StartupScene(settings, true) == main, "Empty project did not create Main");
		auto scene = GameFiles::Read(main);
		auto rows = nlohmann::ordered_json::parse(scene).at("GameObjects");
		Require(rows.size() == 3 && rows.at(1).at("Name") == "Main Camera" && rows.at(2).at("Name") == "Directional Light",
			"Missing initial camera or light");
		Require(GameBuilder::LoadSettings().game.scenes == std::vector<std::string>{main}, "Missing initial build scene");
		GameFiles::Write(other, scene);
		settings.game.scenes = {main, other};
		settings.disabledScenes = {main};
		Require(Projects::StartupScene(settings, true) == other, "Disabled scene used for startup");
		GameFiles::Write(Projects::lastSceneFile, main);
		Require(Projects::StartupScene(settings, true) == main, "Last edited scene was ignored");
		fs::remove(main);
		settings.game.scenes.clear();
		Require(Projects::StartupScene(settings, true) == other && !fs::exists(main), "Existing scene was ignored");
		Require(!SceneFormat::IsAssetPath("Assets/../Outside.sc") && !SceneFormat::IsAssetPath("Other/Level.sc"),
			"Scene outside Assets accepted");
		settings.game.scenes = {other};
		settings.disabledScenes = {other};
		GameBuilder::SaveSettings(settings);
		ProjectManager::FolderSystemUpdate(&root, true);
		auto error = LibraryFiles::Apply({{&root, "Assets/Levels", &root, "Maps"}}, *ResourceProperties::Instance());
		Require(error.empty(), "Cannot rename scene folder: " + error);
		auto moved = GameBuilder::LoadSettings();
		Require(moved.game.scenes.at(0) == "Assets/Maps/Start.sc" && moved.disabledScenes == moved.game.scenes,
			"Folder rename lost disabled scene");
		puts("PASS initial scene, build order, last scene, missing scene fallback and disabled scene folder rename");
	}

	void TestMoves(ProjectFolder& root)
	{
		auto& resources = *ResourceProperties::Instance();
		auto* group = root.children.at(0);
		const std::string script = "Assets/Group/Deep/Behaviour.cs";
		GameFiles::Write(script, "class Behaviour {}");
		auto& project = Authoring::GetProject();
		Require(project.Refresh().ok, "Cannot discover script");
		const auto document = project.Buffers().at(script);
		Require(project.Edit(script, document.revision, "// unsaved").ok, "Cannot edit script");
		const std::vector<Move> rename{{&root, group->path, &root, "Renamed"}};
		Require(!LibraryFiles::Apply(rename, resources).empty() && fs::exists(script), "Moved a dirty script");
		Require(project.Reload(script, project.Buffers().at(script).revision).ok, "Cannot reload script");

		Resource asset("asset-id", RESOURCE_TYPE::UNKNOWN);
		asset.SetAssetsFile("Assets/Group/A.txt");
		asset.Save();
		resources.resources.emplace(asset.GetUUID(), &asset);
		Require(LibraryFiles::Apply(rename, resources).empty(), "Folder rename failed");
		Require(asset.GetAssetsFile() == "Assets/Renamed/A.txt", "Live resource retained old path");
		Resource loaded("", RESOURCE_TYPE::UNKNOWN);
		loaded.SetAssetsFile(asset.GetAssetsFile());
		Require(loaded.Load() && loaded.GetUUID() == asset.GetUUID() && loaded.GetAssetsFile() == asset.GetAssetsFile(),
			"Resource sidecar lost its path or identity");
		resources.resources.erase(asset.GetUUID());

		ProjectManager::FolderSystemUpdate(group);
		auto* deep = group->children.at(0);
		ProjectManager::FolderSystemUpdate(deep);
		Require(!LibraryFiles::Apply({{&root, group->path, deep, "Renamed"}}, resources).empty(), "Accepted cycle");
		const auto moved = deep->path + "/Behaviour.cs";
		Require(project.Buffers().at(moved).id == document.id, "Nested script UUID changed");
		Require(LibraryFiles::Apply({{deep, moved, deep, "Other.cs"}}, resources).empty(), "Script rename failed");
		const auto& after = project.Buffers().at(deep->path + "/Other.cs");
		Require(after.id == document.id && after.text == document.text, "Rename changed script identity or class");
		const auto caseChange = LibraryFiles::Apply({{deep, after.path, deep, "other.cs"}}, resources);
		Require(caseChange.empty() && project.Buffers().at(deep->path + "/other.cs").id == document.id,
			"Case-only rename failed: " + caseChange);
		Require(LibraryFiles::Apply({{group, deep->path, &root, "Deep"}}, resources).empty() &&
				deep->parent == &root && deep->GetFile("Assets/Deep/other.cs") &&
				project.Buffers().at("Assets/Deep/other.cs").id == document.id,
			"Folder move lost a script");
		const auto unicode = Projects::Utf8(fs::path(L"\u97f3\u58f0"));
		Require(LibraryFiles::Apply({{&root, deep->path, &root, unicode}}, resources).empty() &&
				project.Buffers().at(deep->path + "/other.cs").id == document.id,
			"UTF-8 folder lost a script");

		GameFiles::Write("Assets/B.txt", "existing");
		const std::vector<Move> batch{{group, group->path + "/A.txt", &root, "A.txt"},
			{group, group->path + "/B.txt", &root, "B.txt"}};
		Require(!LibraryFiles::Apply(batch, resources).empty() && fs::exists(group->path + "/A.txt") &&
				GameFiles::Read("Assets/B.txt") == "existing",
			"Collision overwrote an asset or partially moved a batch");

		// Deny delete sharing on the second source so the first must roll back.
		fs::remove("Assets/B.txt");
		HANDLE lock = CreateFileW(L"Assets/Renamed/B.txt", GENERIC_READ, FILE_SHARE_READ,
			nullptr, OPEN_EXISTING, 0, nullptr);
		Require(lock != INVALID_HANDLE_VALUE, "Could not lock test source");
		const auto error = LibraryFiles::Apply(batch, resources);
		CloseHandle(lock);
		Require(!error.empty() && fs::exists("Assets/Renamed/A.txt") && fs::exists("Assets/Renamed/A.txt.meta") &&
				!fs::exists("Assets/A.txt"),
			"Batch rollback failed");
		puts("PASS Library folder and script renames, metadata, dirty edits, cycles, collisions and rollback");
	}
}

// Optional hardware check. Keep the input and filesystem suite usable on CI
// machines without a display or the Vulkan SDK.
static void TestLibraryThumbnails()
{
	Require(SDL_Init(SDL_INIT_VIDEO), SDL_GetError());
	auto* window = SDL_CreateWindow("Thumbnail test", 320, 240, SDL_WINDOW_HIDDEN | SDL_WINDOW_VULKAN);
	if (!window) throw std::runtime_error(SDL_GetError());
	Graphics::Initialize(window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr);
	ImGui::CreateContext();
	Graphics::InitUI();
	TextureImporter importer;
	LibraryThumbnails cache;
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {320, 240};
	io.Fonts->Build();
	ImGui::NewFrame();
	ImGui::Begin("Font samples");
	auto font = GameFiles::Binaries() / "Roboto-Medium.ttf";
	auto at = ImGui::GetCursorScreenPos();
	Require(cache.fonts.Tile(font, at, 120, false), "Failed to render Lightsteam font tile");
	Require(cache.fonts.Tile(font, {at.x, at.y + 128}, 20, true), "Failed to render Ls font row");
	Require(!cache.fonts.Tile(font.parent_path() / "Missing.ttf", at, 20, true), "Missing font did not fall back");
	ImGui::End();
	ImGui::EndFrame();
	puts("PASS Library font tile, list sample and missing font fallback");
	ResourceTexture texture("preview");
	const auto file = fs::temp_directory_path() / (LS_UUID::Generate() + ".tga");
	texture.SetAssetsFile(Projects::Utf8(file));

	// A 256 x 64 uncompressed TGA, in BGR order. A monochrome icon loader
	// would turn this white, and a square stretch would lose the 4:1 ratio.
	std::string image(18, '\0');
	image[2] = 2;
	image[13] = 1;
	image[14] = 64;
	image[16] = 24;
	for (int i = 0; i < 256 * 64; ++i)
	{
		image.append("\x11\x33\x55", 3);
	}
	GameFiles::Write(file, image);
	cache.BeginFrame();
	const auto preview = cache.Get(texture);
	Require(preview.handle && preview.width == 128 && preview.height == 32, "Thumbnail dimensions failed");
	Require(Graphics::ReadCenter(preview.handle) == 0xff113355, "Thumbnail color changed");
	Require(Graphics::UiTexture(preview.handle) != 0, "Missing ImGui texture");
	Require(cache.Get(texture).handle == preview.handle && texture.GetRC() == 0, "Preview cache or ownership failed");
	cache.BeginFrame();
	const auto large = cache.Get(texture, 129);
	Require(large.handle && large.width == 256 && large.height == 64 && !Graphics::IsTexture(preview.handle),
		"Large zoom did not replace the low-resolution thumbnail");
	cache.BeginFrame();
	Require(cache.Get(texture, 60).handle == large.handle, "Zooming out unnecessarily reloaded a preview");
	// The original 256-slot budget holds 64 large thumbnails.
	LibraryThumbnails::Preview newest;
	for (int i = 1; i <= 64; ++i)
	{
		cache.BeginFrame();
		ResourceTexture other(std::to_string(i));
		other.SetAssetsFile(texture.GetAssetsFile());
		newest = cache.Get(other, 256);
		Require(newest.handle && Graphics::IsTexture(large.handle) == (i < 64),
			"Large thumbnails did not respect the original cache budget");
	}
	fs::remove(file);
	cache.Clear();
	Require(!Graphics::IsTexture(newest.handle), "Thumbnail survived cache clear");
	Graphics::ShutdownUI();
	ImGui::DestroyContext();
	Graphics::Shutdown();
	SDL_DestroyWindow(window);
	SDL_Quit();
	puts("PASS Library thumbnail color, aspect ratio, reuse and eviction");
}

int LibraryTest(bool gpu)
{
	const auto previous = fs::current_path();
	const auto fixture = fs::temp_directory_path() / ("Lightsteam-Library-" + LS_UUID::Generate());
	Require(fs::create_directory(fixture), "Cannot create isolated test project");
	fs::current_path(fixture);
	AssetVault::Test(fixture / "Vault");
	fs::create_directories("Assets/Group");
	for (const auto* file : {"Assets/A.txt", "Assets/B.txt", "Assets/C.txt"})
	{
		GameFiles::Write(file, file);
	}
	auto& root = *FileSystemProperties::Instance()->rootFolder;
	ProjectManager::Init(root);
	TestGrid(root);
	TestMoves(root);
	TestSceneStartup(root);

	fs::create_directories("Assets/Added/Deep");
	Require(LibraryFiles::FindFolder("Assets/Maps") && !LibraryFiles::FindFolder("Assets/Maps/Start.sc"),
		"Inspector did not distinguish a known folder from its file");
	Require(!root.ContainsPath("Assets/Added"), "Inspecting a known path rescanned the Library");
	Require(LibraryFiles::FindFolder("Assets/Added/Deep"), "Folder lookup missed an externally added directory");
	puts("PASS Library indexed lookups and discovery on a miss");
	if (gpu) TestLibraryThumbnails();
	ProjectManager::CleanUp();
	FileSystemProperties::Delete();
	fs::current_path(previous);
	fs::remove_all(fixture);
	return 0;
}

void TestModelInputs(const std::string& materialId)
{
	aiMaterial absent, found;
	aiString known("SlotProbe.png"), missing("AbsentProbe.png");
	found.AddProperty(&known, AI_MATKEY_TEXTURE_DIFFUSE(0));
	absent.AddProperty(&missing, AI_MATKEY_TEXTURE_DIFFUSE(0));
	aiMaterial* materials[] = {&absent, &found, &absent, &found, &absent};
	auto* folder = FileSystemProperties::Instance()->rootFolder;
	auto item = std::make_unique<ProjectItem>("Assets/SlotProbe.material", "SlotProbe.material", "material", true);
	item->resUuid = materialId;
	folder->projectItem.push_back(item.get());
	std::vector<std::string> slots;
	try
	{
		slots = MeshImporter::GetMaterials(materials, unsigned(std::size(materials)));
	}
	catch (...)
	{
		folder->projectItem.pop_back();
		throw;
	}
	folder->projectItem.pop_back();
	Require(slots == std::vector<std::string>{"", materialId, "", materialId, ""}, "Shifted material slots");

	aiMesh triangle;
	triangle.mNumVertices = 3;
	triangle.mVertices = new aiVector3D[3]{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	triangle.mNumFaces = 1;
	triangle.mFaces = new aiFace[1];
	triangle.mFaces[0].mNumIndices = 3;
	triangle.mFaces[0].mIndices = new unsigned[3]{0, 1, 2};
	auto mesh = MeshImporter::GenerateMesh(&triangle);
	for (const auto& v : mesh.vertices)
	{
		Require(v.normal.LengthSq() == 0 && v.texCoords.LengthSq() == 0, "Nondeterministic vertex defaults");
	}
	triangle.mFaces[0].mNumIndices = 2;
	bool rejected = false;
	try
	{
		MeshImporter::GenerateMesh(&triangle);
	}
	catch (const std::exception&)
	{
		rejected = true;
	}
	Require(rejected, "Accepted a line as a triangle");

	// The same cube is one metre wide when its file declares metres, and one centimetre when it declares centimetres.
	auto width = [](const std::string& path)
	{
		ResourceModel model(LS_UUID::Generate());
		model.SetAssetsFile(path);
		MeshImporter::ImportToProject(&model);
		Require(model.meshes.size() == 1, "Cannot import " + path);
		std::unique_ptr<ResourceMesh> imported(model.meshes.front());
		ResourceProperties::Instance()->resources.erase(imported->GetUUID());
		return MeshImporter::LoadMesh(imported->GetProjectFile()).localAABB.Size().x;
	};
	const std::string cube = (fs::path(Primitives::folder) / Primitives::shapes[0].file).generic_string();
	auto content = GameFiles::Read(cube);
	auto declare = [&content](const std::string& key, double unit)
	{
		// The value is the first double after the name of the property.
		const auto name = content.find(key);
		Require(name != std::string::npos, "Missing FBX unit");
		const double metres = 100;
		const std::string current(reinterpret_cast<const char*>(&metres), sizeof(metres));
		const auto value = content.find(current, name);
		Require(value != std::string::npos && value - name < 80, "Primitive is not declared in metres");
		std::memcpy(content.data() + value, &unit, sizeof(unit));
	};
	declare("UnitScaleFactor", 1);
	const std::string centimetres = "Assets/UnitProbe.fbx";
	GameFiles::Write(centimetres, content);
	Require(std::abs(width(cube) - 1) < 1e-5f, "Primitive cube is not one metre wide");
	Require(std::abs(width(centimetres) - .01f) < 1e-6f, "Import ignored the unit of the file");
	fs::remove(centimetres);
	puts("PASS metric model import");

	Material probe;
	probe.Set("albedo", TextureReference{materialId});
	const auto saved = probe.Save();
	for (auto broken : {"Shader", "Properties", "Format"})
	{
		auto malformed = saved;
		malformed.erase(broken);
		rejected = false;
		try
		{
			probe.Load(malformed);
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		Require(rejected && probe.Save() == saved, "Failed material load changed live state");
	}
	puts("PASS RND-006/007/008/009 slot gaps, default vertices, topology and material rollback");
}

void TestPrimitives(Application& app)
{
	auto* packages = FileSystemProperties::Instance()->packagesFolder;
	auto* preview = packages->GetFile("Packages/MaterialPreview.fbx");
	Require(packages->ReadOnly() && preview, "Missing material preview in the Packages root");
	auto* previewModel = ResourceProperties::Instance()->Find<ResourceModel>(preview->resUuid.c_str());
	Require(previewModel && previewModel->meshes.size() == 1, "Material preview must import as one mesh");

	auto* scene = SceneProperties::Instance();
	auto* editor = ImGui::GetCurrentContext();
	auto* context = ImGui::CreateContext();
	ImGui::SetCurrentContext(context);
	auto& io = ImGui::GetIO();
	auto restore = [editor](ImGuiContext* temporary)
	{
		temporary->IO.BackendRendererUserData = nullptr;
		ImGui::DestroyContext(temporary);
		ImGui::SetCurrentContext(editor);
	};
	std::unique_ptr<ImGuiContext, decltype(restore)> temporary(context, restore);
	// Scene resizing registers its framebuffer with the running editor's Vulkan backend.
	io.BackendRendererUserData = editor->IO.BackendRendererUserData;
	io.IniFilename = nullptr;
	io.DisplaySize = {1000, 600};
	io.ConfigInputTrickleEventQueue = false;
	io.Fonts->Build();
	WindowHierarchy hierarchy(true);
	hierarchy.Start();
	LibraryThumbnails thumbnails;
	WindowLibrary library(thumbnails, true);
	library.Start();
	WindowScene viewport(app, true);
	WindowGame game(app, true);
	game.Start();
	game.revealCamera = [&](GameObject* object) { hierarchy.Reveal(object); };
	bool dragTest = false;
	bool gameTest = false;
	auto frame = [&]
	{
		ImGui::NewFrame();
		ImGuizmo::BeginFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({400, 500});
		if (gameTest)
		{
			CameraProperties::Instance()->boundToken = 0;
			game.Update();
		}
		else if (!dragTest) hierarchy.Update();
		else
		{
			library.Update();
			ImGui::SetNextWindowPos({400, 0});
			ImGui::SetNextWindowSize({600, 500});
			viewport.Update();
		}
		ImGui::Render();
	};
	auto click = [&](ImVec2 pos, int button = ImGuiMouseButton_Left)
	{
		io.AddMousePosEvent(pos.x, pos.y);
		frame();
		io.AddMouseButtonEvent(button, true);
		frame();
		io.AddMouseButtonEvent(button, false);
		frame();
		frame();
	};
	auto clickMenuRow = [&](int row, float offset = 0.f)
	{
		Require(!context->OpenPopupStack.empty(), "Missing Hierarchy popup");
		const auto start = context->OpenPopupStack.back().Window->DC.CursorStartPos;
		const float y = start.y + offset + row * ImGui::GetTextLineHeightWithSpacing();
		click({start.x + 15, y + ImGui::GetTextLineHeight() * .5f});
	};
	auto choose = [&](ImVec2 pos, int index)
	{
		click(pos, ImGuiMouseButton_Right);
		clickMenuRow(0);
		const auto& style = ImGui::GetStyle();
		clickMenuRow(4, style.ItemSpacing.y + ImMax(1.f, style.SeparatorSize));
		Require(context->OpenPopupStack.Size == 3, "Missing Hierarchy > New > Primitives submenu");
		clickMenuRow(index);
	};
	frame();
	frame();
	auto child = [&](const char* name)
	{
		for (auto* window : context->Windows)
		{
			if (strstr(window->Name, name)) return window;
		}
		throw std::runtime_error(name);
	};
	auto folderA = EditorHierarchy::AddFolder(scene->root, {}, "First");
	auto folderB = EditorHierarchy::AddFolder(scene->root, {}, "Second");
	frame();
	auto* rows = child("HierarchyRows");
	const float line = ImGui::GetFrameHeight();
	const float firstRow = rows->DC.CursorStartPos.y + float(scene->root->children.size() + 1) * line;
	io.AddMousePosEvent(100, firstRow + line * 1.5f);
	frame();
	io.AddMouseButtonEvent(0, true);
	frame();
	io.AddMousePosEvent(110, firstRow + line * 1.5f);
	frame();
	io.AddMousePosEvent(100, firstRow + 2);
	frame();
	frame();
	io.AddMouseButtonEvent(0, false);
	frame();
	Require(EditorHierarchy::Folders(scene->root).begin().key() == folderB, "Folder reorder failed");
	EditorHierarchy::Dissolve(scene->root, folderA);
	EditorHierarchy::Dissolve(scene->root, folderB);
	frame();
	choose({100, 250}, 0);
	auto* parent = scene->GetSelectedGO();
	Require(parent && parent->name == "Cube" && parent->parent == scene->root, "Cannot place root primitive");
	const auto id = parent->uuid;
	const auto start = child("HierarchyRows")->DC.CursorStartPos;
	const float height = ImGui::GetFrameHeight();
	const float y = start.y + (float(scene->root->children.size()) + .5f) * height;
	for (int i = 0; i < static_cast<int>(std::size(Primitives::shapes)); ++i)
	{
		if (i == 1) click({start.x + height, y});
		choose({start.x + 80, y}, i);
		auto* object = scene->GetSelectedGO();
		Require(object && object->parent == parent && object->name == Primitives::shapes[i].name &&
				!object->HasChildren(),
			"Primitive placement failed");
	}
	dragTest = true;
	frame();
	frame();
	auto* folders = child("Library##Hierarchy");
	click({folders->DC.CursorStartPos.x + 70, folders->DC.CursorMaxPos.y - 6 - ImGui::GetFrameHeight()});
	const auto grid = child("Library##BoxView")->DC.CursorStartPos;
	io.AddMousePosEvent(grid.x + 25, grid.y + 25);
	io.AddMouseButtonEvent(0, true);
	frame();
	io.AddMousePosEvent(grid.x + 40, grid.y + 25);
	frame();
	io.AddMousePosEvent(600, 150);
	frame();
	frame();
	io.AddMouseButtonEvent(0, false);
	frame();
	auto* dropped = scene->GetSelectedGO();
	Require(dropped && dropped != parent && dropped->name == "Cube" && dropped->parent == scene->root &&
			!dropped->HasChildren(),
		"Library drop did not place a primitive");
	scene->Select(parent, true);
	const auto* toolbar = child("Scene##Toolbar");
	click({toolbar->InnerRect.Max.x - 24, toolbar->InnerRect.GetCenter().y});
	Require(!context->OpenPopupStack.empty() && parent->selected && dropped->selected, "Scene toolbar changed selection");
	const auto* view = child("Scene##Viewport");
	const ImVec2 emptySpace(view->InnerRect.Min.x + 30, view->InnerRect.Min.y + 30);
	// Synthetic ImGui frames alone do not submit the Scene's one-pixel selection pass.
	auto clickScene = [&]
	{
		const auto token = Graphics::BeginFrame();
		Require(token.Recording(), "Cannot record Scene selection");
		click(emptySpace);
		RenderScene snapshot;
		Renderer::Collect(scene->root, snapshot);
		CameraProperties::Instance()->editorCamera.renderer->Render(false, true, snapshot, nullptr);
		Graphics::Present(token, nullptr);
		Graphics::FinishFrames();
		frame();
	};
	clickScene();
	Require(parent->selected && dropped->selected, "Closing a Scene popup cleared selection");
	clickScene();
	Require(!scene->GetSelectedGO(), "Empty Scene click kept a selection");
	puts("PASS Scene toolbar, popup dismissal and empty-space deselection");
	{
		gameTest = true;
		auto* cameras = CameraProperties::Instance();
		auto* initial = cameras->Main();
		Require(initial && cameras->gameCameras.size() == 1, "Expected one initial Game camera");
		initial->active = false;
		auto* other = static_cast<ComponentCamera*>(dropped->CreateComponent(CAMERA));
		other->camera.options.mode = CameraOptions::Mode::Always;
		frame();
		frame();
		Require(game.VisibleViewport().GetWidth() > 0 && cameras->boundToken == other->token && !other->isMainCamera,
			"Game lost its Always camera fallback");
		other->camera.options.mode = CameraOptions::Mode::Texture;
		auto* canvas = UI::Create(scene->root, "Canvas");
		frame();
		Require(game.VisibleViewport().GetWidth() > 0 && !cameras->boundToken, "Game lost its camera-free UI overlay");
		scene->root->RemoveChildren(canvas);
		delete canvas;
		frame();
		frame();
		Require(game.VisibleViewport().GetWidth() == 0 && initial->isMainCamera && !initial->active && !cameras->Visible(),
			"Game changed the scene without an explicit camera choice");
		auto* setup = child("##CameraSetup");
		auto activate = [&](ComponentCamera* camera, const char* action)
		{
			ImGui::ActivateItemByID(ImHashStr(action, 0, setup->GetID(camera->owner->uuid.c_str())));
			frame();
		};
		activate(initial, "Show in Hierarchy");
		Require(scene->GetSelectedGO() == initial->owner && !initial->active, "Reveal changed the inactive camera");
		activate(other, "Make Main");
		Require(!other->isMainCamera, "A texture camera became Main");
		other->camera.options.mode = CameraOptions::Mode::MainOnly;
		GameTime::Play();
		activate(other, "Make Main");
		ImGui::ActivateItemByID(setup->GetID("Create Main Camera"));
		frame();
		GameTime::Stop();
		Require(initial->isMainCamera && cameras->gameCameras.size() == 2, "Game edited cameras during Play");
		activate(other, "Make Main");
		frame();
		Require(cameras->Main() == other && game.VisibleViewport().GetWidth() > 0, "Make Main did not restore the Game view");
		dropped->DeleteComponent(CAMERA);
		frame();
		ImGui::ActivateItemByID(setup->GetID("Create Main Camera"));
		frame();
		frame();
		auto* added = cameras->Main();
		Require(added && added != initial && added->owner->parent == scene->root && added->owner->name != initial->owner->name &&
				added->owner->GetComponent(AUDIO_LISTENER) && game.VisibleViewport().GetWidth() > 0,
			"Create Main Camera did not restore Game with a unique scene camera");
		scene->UnselectGO();
		scene->root->RemoveChildren(added->owner);
		delete added->owner;
		initial->active = true;
		initial->MakeMain();
		cameras->boundToken = 0;
		puts("PASS Game camera recovery, inactive reveal, Play guard, Always fallback and UI overlay");
	}
	temporary.reset();
	auto settings = GameBuilder::LoadSettings();
	const auto& path = settings.game.scenes.at(0);
	Require(app.scene->SaveScene(path) && app.scene->LoadScene(path), "Cannot reload primitive scene");
	parent = Scripts::Find(scene->root, id);
	Require(parent && parent->children.size() == std::size(Primitives::shapes), "Lost primitive children");
	for (auto* object : parent->children)
	{
		auto* surface = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		Require(surface && surface->GetSharedMaterial() && surface->Resource(), "Missing primitive components");
	}
	const auto copy = Projects::Duplicate(fs::current_path(), fs::temp_directory_path() / ("Lightsteam-Copy-" + LS_UUID::Generate()), "Copy");
	GameFiles::Write(copy / Primitives::folder / Primitives::shapes[0].file, "older copy");
	GameFiles::Write(copy / Primitives::materialPreview, "older preview");
	Projects::PrepareEditor(copy);
	const auto previewMeta = std::string(Primitives::materialPreview) + ".meta";
	Require(GameFiles::Read(copy / Primitives::materialPreview) == GameFiles::Read(Primitives::materialPreview) &&
			GameFiles::Read(copy / previewMeta) == GameFiles::Read(previewMeta),
		"Material preview refresh did not preserve the packaged mesh and its IDs");
	for (const auto& file : fs::directory_iterator(Primitives::folder))
	{
		Require(GameFiles::Read(copy / file.path()) == GameFiles::Read(file.path()), "Package changed on duplication");
	}
	fs::remove_all(copy);
	Require(fs::is_regular_file(GameBuilder::Build(settings)), "Primitive export failed");
	TestModelInputs(parent->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->MaterialId());
	auto* a = parent->children[0];
	auto* b = parent->children[1];
	for (auto* child : parent->children)
	{
		child->active = (child == a || child == b);
	}
	auto move = [](GameObject* node, float z)
	{
		node->GetComponent<ComponentTransform>(TRANSFORM)->position = {0, 0, z};
	};
	parent->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->active = false;
	move(parent, 1);
	move(a, 5);
	move(b, 2);
	LineSegment ray(float3(0, 0, 0), float3(0, 0, 10));
	Require(scene->Intersect(parent, ray) && scene->GetSelectedGO() == b, "Nearest primitive was not selected");
	b->active = false;
	Require(scene->Intersect(parent, ray) && scene->GetSelectedGO() == a, "Inactive pick");
	b->active = true;
	auto* first = a->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	auto* second = b->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	second->AssignMesh(first->Resource()->GetUUID());
	move(b, 5);
	Require(scene->Intersect(parent, ray) && scene->GetSelectedGO() == a, "Unstable pick tie");
	move(parent, -5);
	Require(scene->Intersect(parent, ray) && scene->GetSelectedGO() == a, "Ray inside bounds");
	parent->active = false;
	Require(!scene->Intersect(parent, ray), "Inactive parent pick");
	auto* views = CameraProperties::Instance();
	auto* original = views->Main();
	Require(original != nullptr, "Missing main camera");
	auto* alternative = static_cast<ComponentCamera*>(a->CreateComponent(CAMERA));
	Require(!alternative->Eligible(), "Inactive parent camera");
	parent->active = true;
	views->boundToken = 0;
	auto epoch = app.scene->generation;
	Require(views->Bind(epoch, {160, 90}), "Cannot latch camera");
	Require(views->OwnsGameView(*original) && !views->OwnsGameView(*alternative),
		"Camera history was assigned to the wrong initial view");
	auto bound = views->boundToken;
	auto* target = views->gameView.renderer;
	original->isMainCamera = false;
	alternative->isMainCamera = true;
	views->mainCameraId = int(views->gameCameras.size() - 1);
	Require(views->Main() == alternative && views->Bound(epoch) && bound == original->token &&
			!views->Bound(epoch + 1),
		"Incorrect camera switch or stale scene");
	Require(views->OwnsGameView(*original) && !views->OwnsGameView(*alternative),
		"A late camera switch transferred the current frame's history");
	original->active = false;
	Require(!views->Bound(epoch), "Disabled camera stayed bound");
	views->boundToken = 0;
	Require(!views->OwnsGameView(*original) && !views->OwnsGameView(*alternative),
		"A newly selected camera inherited a different camera's pre-bind history");
	Require(views->Bind(epoch, {160, 90}) && views->boundToken == alternative->token, "Late switch lost");
	Require(!views->OwnsGameView(*original) && views->OwnsGameView(*alternative),
		"The new camera did not own the bound view");
	const auto frozen = views->gameView.frustum.pos;
	move(a, 8);
	alternative->SyncTransform();
	Require(!alternative->camera.frustum.pos.Equals(frozen) && views->Bind(epoch, {160, 90}) &&
			views->gameView.frustum.pos.Equals(frozen),
		"Input changed a bound camera pose");
	views->boundToken = 0;
	Require(!views->OwnsGameView(*original) && views->OwnsGameView(*alternative),
		"The previous frame's camera lost history before Bind");
	Require(views->Bind(epoch, {160, 90}) && views->gameView.frustum.pos.Equals(alternative->camera.frustum.pos),
		"Camera motion was not applied on the following frame");
	app.scene->NewScene();
	Require(!views->Bound(epoch) && views->gameView.renderer == target, "Camera deletion invalidated target");
	const auto& created = app.scene->Authored()->children;
	Require(created.size() == 2 && created[0]->name == "Main Camera" && created[1]->name == "Directional Light" &&
			created[1]->GetComponent(LIGHT) && app.scene->CurrentPath().empty(),
		"New scene does not match the scene of a new project");
	Require(views->gameCameras.size() == 1 && views->Main() && views->Main()->owner == created[0], "New scene has no main camera");
	puts("PASS RND-011/016 nearest, tie, inside, disabled parent, switch, epoch and deletion");
	puts("PASS Hierarchy primitives, Library drop, selection, parenting, reload, duplication and export");
}
