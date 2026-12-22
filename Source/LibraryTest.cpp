#include "Application.h"
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "ProjectCatalog.h"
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
	files->rootFolder = &root;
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
	auto frame = [&] {
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({1000, 500});
		library.Update();
		code.Dialogs();
		ImGui::Render();
	};
	auto click = [&](ImVec2 pos, ImGuiKey modifier = ImGuiKey_None, int button = ImGuiMouseButton_Left) {
		io.AddMousePosEvent(pos.x, pos.y);
		if (modifier) io.AddKeyEvent(modifier, true);
		io.AddMouseButtonEvent(button, true);
		frame();
		io.AddMouseButtonEvent(button, false);
		frame();
		if (modifier) io.AddKeyEvent(modifier, false);
		frame();
	};
	auto drag = [&](ImVec2 from, ImVec2 to) {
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
	for (int i = 0; i < 4; ++i) frame();
	auto childWindow = [](const char* name) {
		for (auto* window : ImGui::GetCurrentContext()->Windows)
			if (strstr(window->Name, name)) return window;
		throw std::runtime_error(std::string("Missing child window: ") + name);
	};

	auto* view = childWindow("Library##BoxView");
	const auto grid = view->DC.CursorStartPos;
	const auto tree = childWindow("Library##Hierarchy")->DC.CursorStartPos;
	const auto tile = [&](int column) { return ImVec2(grid.x + 30 + column * 68, grid.y + 24); };
	auto& context = *ImGui::GetCurrentContext();
	auto popup = [&]() {
		Require(!context.OpenPopupStack.empty() && context.OpenPopupStack.back().Window, "Expected an open menu");
		return context.OpenPopupStack.back().Window;
	};
	auto checkFocus = [&](const char* expected) {
		frame();
		io.AddInputCharactersUTF8("Sample");
		frame();
		const auto& input = context.InputTextState;
		Require(context.ActiveId == input.ID && input.TextA.Data && !strcmp(input.TextA.Data, expected),
			std::string("Expected immediate keyboard input: ") + expected);
		ImGui::ClosePopupToLevel(0, true);
		frame();
	};
	// The folder menu ends with Rename. Typing should replace the name immediately.
	click(tile(0), ImGuiKey_None, ImGuiMouseButton_Right);
	auto* menu = popup();
	click({menu->Pos.x + 30, menu->Pos.y + menu->Size.y - menu->WindowPadding.y - 6});
	checkFocus("Sample");
	for (int row : {0, 2}) // Folder and Material
	{
		click({grid.x + 320, grid.y + 120}, ImGuiKey_None, ImGuiMouseButton_Right);
		menu = popup();
		click({menu->DC.CursorStartPos.x + 10, menu->DC.CursorStartPos.y + 6});
		auto* submenu = popup();
		Require(submenu->Pos.x > menu->Pos.x + menu->Size.x, "New submenu overlaps its parent");
		click({submenu->DC.CursorStartPos.x + 10, submenu->DC.CursorStartPos.y + 6 + row * ImGui::GetTextLineHeightWithSpacing()});
		checkFocus("Sample");
	}

	// At maximum zoom C moves to the second row, below the fold.
	pugi::xml_document settings;
	auto node = settings.append_child("Library");
	library.SaveZoom(node);
	Require(node.attribute("zoom").as_float() == .25f, "Unexpected default Library zoom");
	auto loadZoom = [&](float value) {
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
		view->ContentSize.y < 120, "Zero zoom did not produce compact full-width rows");
	ImGui::ClosePopupToLevel(0, true);
	frame();
	drag({grid.x + 450, grid.y + 38}, {grid.x + 450, grid.y + 12});
	Require(fs::exists("Assets/Group/A.txt") && fs::exists("Assets/Group/C.txt") &&
		fs::exists("Assets/B.txt"), "Zoom lost selection or list drop failed");
	loadZoom(.25f);
	puts("PASS Library zoom slider, settings, large tiles, list rows and retained selection");

	const ImVec2 group{tree.x + 75, tree.y + 24};
	drag(tile(1), group);
	Require(fs::exists("Assets/Group/B.txt"), "Folder tree drop failed");
	click(group);
	Require(files->currentFolder->path == "Assets/Group", "Tree navigation failed");
	frame();
	// A filter changes the order used by range selection and dragging.
	// The magnifying glass is part of the input's click target.
	click({grid.x + 36, grid.y - 17});
	io.AddInputCharactersUTF8("c.TXT");
	frame();
	loadZoom(0);
	loadZoom(.25f);
	drag(tile(0), {tree.x + 48, tree.y + 6});
	Require(fs::exists("Assets/C.txt") && !fs::exists("Assets/Group/C.txt"), "Filtered root drop failed");
	code.NewBehaviour("Assets/Group");
	frame();
	frame();
	checkFocus("Assets/Group/Sample.cs");
	puts("PASS Library submenu spacing and initial focus for rename, folder, material and behaviour");
	ImGui::DestroyContext();
	EditorProperties::Instance()->codeEditor = nullptr;
	puts("PASS Library range selection, Ctrl toggle, grid and tree drops, navigation and search");
}

void TestMoves(ProjectFolder& root)
{
	auto& resources = *ResourceProperties::Instance();
	auto* group = root.children.at(0);
	const std::string script = "Assets/Group/Deep/Behaviour.cs";
	GameFiles::write(script, "class Behaviour {}");
	auto& project = Authoring::project();
	Require(project.refresh().ok, "Cannot discover script");
	const auto document = project.buffers().at(script);
	Require(project.edit(script, document.revision, "// unsaved").ok, "Cannot edit script");
	const std::vector<Move> rename{{&root, group->path, &root, "Renamed"}};
	Require(!LibraryFiles::Apply(rename, resources).empty() && fs::exists(script), "Moved a dirty script");
	Require(project.reload(script, project.buffers().at(script).revision).ok, "Cannot reload script");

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
	Require(project.buffers().at(moved).id == document.id, "Nested script UUID changed");
	Require(LibraryFiles::Apply({{deep, moved, deep, "Other.cs"}}, resources).empty(), "Script rename failed");
	const auto& after = project.buffers().at(deep->path + "/Other.cs");
	Require(after.id == document.id && after.text == document.text, "Rename changed script identity or class");
	const auto caseChange = LibraryFiles::Apply({{deep, after.path, deep, "other.cs"}}, resources);
	Require(caseChange.empty() && project.buffers().at(deep->path + "/other.cs").id == document.id,
		"Case-only rename failed: " + caseChange);
	Require(LibraryFiles::Apply({{group, deep->path, &root, "Deep"}}, resources).empty() &&
		deep->parent == &root && deep->GetFile("Assets/Deep/other.cs") &&
		project.buffers().at("Assets/Deep/other.cs").id == document.id, "Folder move lost a script");
	const auto unicode = Projects::utf8(fs::path(L"\u97f3\u58f0"));
	Require(LibraryFiles::Apply({{&root, deep->path, &root, unicode}}, resources).empty() &&
		project.buffers().at(deep->path + "/other.cs").id == document.id, "UTF-8 folder lost a script");

	GameFiles::write("Assets/B.txt", "existing");
	const std::vector<Move> batch{{group, group->path + "/A.txt", &root, "A.txt"},
		{group, group->path + "/B.txt", &root, "B.txt"}};
	Require(!LibraryFiles::Apply(batch, resources).empty() && fs::exists(group->path + "/A.txt") &&
		GameFiles::read("Assets/B.txt") == "existing", "Collision overwrote an asset or partially moved a batch");

	// Deny delete sharing on the second source so the first must roll back.
	fs::remove("Assets/B.txt");
	HANDLE lock = CreateFileW(L"Assets/Renamed/B.txt", GENERIC_READ, FILE_SHARE_READ,
		nullptr, OPEN_EXISTING, 0, nullptr);
	Require(lock != INVALID_HANDLE_VALUE, "Could not lock test source");
	const auto error = LibraryFiles::Apply(batch, resources);
	CloseHandle(lock);
	Require(!error.empty() && fs::exists("Assets/Renamed/A.txt") && fs::exists("Assets/Renamed/A.txt.meta") &&
		!fs::exists("Assets/A.txt"), "Batch rollback failed");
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
	Graphics::initialize(window, false);
	ImGui::CreateContext();
	Graphics::initUI();
	TextureImporter importer;
	LibraryThumbnails cache;
	ResourceTexture texture("preview");
	const auto file = fs::temp_directory_path() / (LS_UUID::Generate() + ".tga");
	texture.SetAssetsFile(Projects::utf8(file));

	// A 256 x 64 uncompressed TGA, in BGR order. A monochrome icon loader
	// would turn this white, and a square stretch would lose the 4:1 ratio.
	std::string image(18, '\0');
	image[2] = 2;
	image[13] = 1;
	image[14] = 64;
	image[16] = 24;
	for (int i = 0; i < 256 * 64; ++i) image.append("\x11\x33\x55", 3);
	GameFiles::write(file, image);
	cache.BeginFrame();
	const auto preview = cache.Get(texture);
	Require(preview.handle && preview.width == 128 && preview.height == 32, "Thumbnail dimensions failed");
	Require(Graphics::readCenter(preview.handle) == 0xff113355, "Thumbnail color changed");
	Require(Graphics::uiTexture(preview.handle) != 0, "Missing ImGui texture");
	Require(cache.Get(texture).handle == preview.handle && texture.GetRC() == 0, "Preview cache or ownership failed");
	cache.BeginFrame();
	const auto large = cache.Get(texture, 129);
	Require(large.handle && large.width == 256 && large.height == 64 && !Graphics::isTexture(preview.handle),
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
		Require(newest.handle && Graphics::isTexture(large.handle) == (i < 64),
			"Large thumbnails did not respect the original cache budget");
	}
	fs::remove(file);
	cache.Clear();
	Require(!Graphics::isTexture(newest.handle), "Thumbnail survived cache clear");
	Graphics::shutdownUI();
	ImGui::DestroyContext();
	Graphics::shutdown();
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
	fs::create_directories("Assets/Group");
	for (const auto* file : {"Assets/A.txt", "Assets/B.txt", "Assets/C.txt"}) GameFiles::write(file, file);
	ProjectFolder root("Assets", "Assets", nullptr);
	ProjectManager::Init(root);
	TestGrid(root);
	TestMoves(root);
	if (gpu) TestLibraryThumbnails();
	ProjectManager::CleanUp();
	fs::current_path(previous);
	fs::remove_all(fixture);
	return 0;
}
