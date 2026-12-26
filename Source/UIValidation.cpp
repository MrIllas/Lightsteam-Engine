#include "Application.h"
#include "CameraAsset.h"
#include "UIEditor.h"
#include "GraphicsTest.h"
#include "WindowCodeEditor.h"
#include "ModuleEditor.h"
#include "InspectorPlay.h"
#include "Authoring.h"
#include "GameTime.h"
#include "GameBuilder.h"
#include "ModuleScene.h"
#include "ScriptRuntime.h"
#include "ModuleUI.h"
#include "ModuleInput.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "RenderTarget.h"
#include "SceneFormat.h"
#include <chrono>
#include <stdexcept>

void UIValidation(Application& app)
{
	auto check = [](bool ok, const char* message)
	{
		if (!ok)
			throw std::runtime_error(message);
	};
	auto& ui = *app.ui;
	auto& camera = CameraProperties::Instance()->gameView;
	GameObject root("Root", false);
	auto* canvas = UI::Create(&root, "Canvas");
	auto& config = UI::Part(canvas, UI_CANVAS)->properties;
	UI::Part(canvas, UI_CANVASSCALER)->properties["scaling"] = "Constant";
	auto* group = UI::Create(canvas, "Vertical Group");
	auto* button = UI::Create(group, "Button");
	auto* toggle = UI::Create(group, "Toggle");
	auto& rect = UI::Part(button, UI_RECTTRANSFORM)->properties;
	rect["classes"] = "primary";
	config["style"] = "preview";
	check(ui.styles.Edit("preview", ".primary { background-color: #ff0000; }").empty(), "Valid stylesheet rejected");
	check(!ui.styles.Edit("preview", ".primary { broken: 1; }").empty(), "Invalid style accepted");
	ui.Frame(&root, 640, 480, camera);
	auto* first = ui.Lookup(button->uuid);
	auto* second = ui.Lookup(toggle->uuid);
	check(first && second && first->box.y < second->box.y && first->box.w > 0, "Clay layout failed");
	check(first->style.value("background", "") == "#ff0000", "Last valid style lost");
	{
		std::string source = "/* Heading */ @media (max-width: 720px) { Button { /* tint */ color: #ff0000; width: 120px; } }";
		std::vector<UI::Declaration> fields;
		UI::Parse(source, &fields);
		check(fields.size() == 2 && source.substr(fields[0].offset, fields[0].length) == "#ff0000" &&
				  source.substr(fields[1].offset, fields[1].length) == "120px",
			  "Visual editing lost stylesheet source offsets");
	}
	uint8_t keys[SDL_SCANCODE_COUNT] = {}, mouse[8] = {};
	float wheel = 0;
	for (auto state : {KEY_DOWN, KEY_UP})
	{
		mouse[1] = state;
		ui.Input(keys, mouse, wheel, second->box.x + 5, second->box.y + 5);
		check(ui.consumeMouse, "UI click leaked to game");
	}
	check(UI::Part(toggle, UI_TOGGLE)->properties.at("checked") == true && !ui.events.empty(), "Toggle click failed");
	auto* parent = UI::Create(canvas, "Panel");
	auto* moved = UI::Create(canvas, "UI Node");
	auto& anchored = UI::Part(moved, UI_RECTTRANSFORM)->properties;
	anchored["minX"] = .1f;
	anchored["maxX"] = .7f;
	anchored["pivotY"] = .9f;
	UI::Part(parent, UI_RECTTRANSFORM)->properties["y"] = -80.f;
	ui.Frame(&root, 640, 480, camera);
	auto old = ui.Lookup(moved->uuid)->box;
	UIEditor::PreserveRect(ui, moved, parent);
	moved->SetParent(parent);
	ui.Frame(&root, 640, 480, camera);
	auto next = ui.Lookup(moved->uuid)->box;
	check(fabsf(old.x - next.x) + fabsf(old.y - next.y) + fabsf(old.w - next.w) + fabsf(old.h - next.h) < .001f,
		  "UI reparent changed rendered bounds");
	parent->active = false;
	group->active = false;
	auto* shape = UI::Create(canvas, "Shape");
	UI::Part(shape, UI_SHAPE)->properties["color"] = "#ff0000";
	auto* label = UI::Create(canvas, "Text");
	UI::Part(label, UI_RECTTRANSFORM)->properties["y"] = 80;
	UI::Part(label, UI_TEXT)->properties["content"] = "<b>Bold</b> <color=#00ff00>menu</color>";
	auto* distanceField = UI::Create(canvas, "Text");
	UI::Part(distanceField, UI_RECTTRANSFORM)->properties["y"] = -80;
	UI::Part(distanceField, UI_TEXT)->properties["sdf"] = true;
	UI::Part(distanceField, UI_TEXT)->properties["content"] = "Score 42";
	RenderTarget target;
	target.Resize(320, 240);
	for (bool cpu : {false, true})
	{
		config["backend"] = cpu ? "CPU" : "GPU";
		std::vector<double> samples;

		for (int trial = 0; trial <= 12; ++trial)
		{
			auto start = std::chrono::steady_clock::now();
			auto frame = Graphics::BeginFrame();
			check(frame.Recording(), "Missing UI frame");
			ui.renderer.Begin();
			ui.Frame(&root, 320, 240, camera);
			auto handle = target.GetTexture();
			target.Begin();
			float clear[4] = {};
			Graphics::Viewport(0, 0, 320, 240, clear, true);
			ui.Draw(320, 240, camera);
			target.End();
			Graphics::Present(frame, nullptr);
			if (trial > 0)
			{
				if (trial == 12)
					Graphics::FinishFrames();
				samples.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
				continue;
			}
			auto pixels = Graphics::Test::Rgba(handle);
			auto pixel = pixels.at(120 * 320 + 160);
			check(std::count_if(pixels.begin(), pixels.end(), [](uint32_t color) { return (color & 0xff00) > 0x5000; }) > 8,
				  "Text did not render");
			auto& stats = ui.renderer.stats;
			printf("UI,%s,center=%08x,batches=%zu,layout=%.3fms,draw=%.3fms\n", cpu ? "CPU" : "GPU", pixel, stats.batches,
				   stats.layoutMs, stats.drawMs);
			fflush(stdout);
			check((pixel >> 24) > 245 && (pixel & 0xff) > 245 && (pixel & 0xffff00) == 0, "UI color mismatch");
			check(stats.cpuLayers == size_t(cpu) && stats.batches > 0, "UI backend switch failed");
		}
		std::sort(samples.begin(), samples.end());
		auto& measured = ui.renderer.stats;
		printf("UI,%s,warm median frame=%.3fms,layout=%.3fms,submit=%.3fms,cache=%zu bytes,draws=%zu\n", cpu ? "CPU" : "GPU",
			   samples[6], measured.layoutMs, measured.drawMs, measured.cacheBytes, measured.batches);
	}
	{
		auto saved = camera.frustum;
		camera.Move(float3(0, 0, 4));
		camera.LookAt(float3::zero);
		camera.Fit(320, 240);
		canvas->active = false;
		auto* world = UI::Create(&root, "World Canvas");
		auto* toggle = UI::Create(world, "Toggle");
		auto& settings = UI::Part(world, UI_CANVAS)->properties;
		settings["width"] = 320;
		settings["height"] = 240;
		UI::Part(world, UI_CANVASSCALER)->properties["scaling"] = "Constant";
		for (auto backend : {"GPU", "CPU"})
		{
			settings["backend"] = backend;
			auto frame = Graphics::BeginFrame();
			check(frame.Recording(), "Missing spatial UI frame");
			ui.renderer.Begin();
			ui.Frame(&root, 320, 240, camera);
			auto handle = target.GetTexture();
			target.Begin();
			float clear[4] = {};
			Graphics::Viewport(0, 0, 320, 240, clear, true);
			ui.Draw(320, 240, camera);
			target.End();
			Graphics::Present(frame, nullptr);
			auto pixels = Graphics::Test::Rgba(handle);
			check((pixels.at(120 * 320 + 160) >> 24) > 0, "World canvas failed to render");
			mouse[1] = KEY_IDLE;
			ui.Input(keys, mouse, wheel, 160, 120);
			check(ui.hover == toggle->uuid, "Screen ray missed world UI");
			ui.Command(world, "Canvas", {{"$ray", {0.f, 0.f, -4.f, 0.f, 0.f, 4.f}}});
			ui.Input(keys, mouse, wheel, 160, 120);
			check(ui.hover.empty(), "Single-sided UI accepted a back-face hit");
			ui.Command(world, "Canvas", {{"$ray", {0.f, 0.f, 4.f, 0.f, 0.f, -4.f}}});
			bool previous = UI::Part(toggle, UI_TOGGLE)->properties.at("checked");
			for (auto state : {KEY_DOWN, KEY_UP})
			{
				mouse[1] = state;
				ui.Input(keys, mouse, wheel, -1, -1);
			}
			check(UI::Part(toggle, UI_TOGGLE)->properties.at("checked") != previous, "Script ray missed world UI");
			ui.Command(world, "Canvas", {{"$ray", nullptr}});
		}
		world->active = false;
		canvas->active = true;
		camera.frustum = saved;
		puts("PASS world-space CPU and GPU rendering, screen and custom rays, back-face rejection");
	}
	{
		auto id = UI::Json::parse(GameFiles::Read("Assets/Screen.rendertexture.meta")).at("UUID").get<std::string>();
		auto* feed = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
		check(feed != nullptr, "UI render texture was not imported");
		auto* screen = UI::Create(&root, "Texture Canvas");
		UI::Part(screen, UI_CANVAS)->properties["target"] = id;
		UI::Part(screen, UI_CANVASSCALER)->properties["scaling"] = "Constant";
		auto* tile = UI::Create(screen, "Shape");
		UI::Part(tile, UI_SHAPE)->properties["color"] = "#0000ff";
		auto* monitor = UI::Create(canvas, "Image");
		UI::Part(monitor, UI_IMAGE)->properties["texture"] = id;
		for (bool cpu : {false, true})
		{
			config["backend"] = cpu ? "CPU" : "GPU";
			UI::Part(screen, UI_CANVAS)->properties["backend"] = cpu ? "GPU" : "CPU";
			auto frame = Graphics::BeginFrame();
			check(frame.Recording(), "Missing texture UI frame");
			ui.renderer.Begin();
			ui.Frame(&root, 320, 240, camera);
			ui.DrawTextures(camera);
			auto handle = target.GetTexture();
			target.Begin();
			float clear[4] = {};
			Graphics::Viewport(0, 0, 320, 240, clear, true);
			ui.Draw(320, 240, camera);
			target.End();
			Graphics::Present(frame, nullptr);
			auto pixels = Graphics::Test::Rgba(handle);
			auto center = pixels.at(120 * 320 + 160);
			check(feed->image && (center & 0x00ff0000) > 0x00e00000 && (center & 0xff) < 20, "Live UI render texture failed");
			check(ui.renderer.stats.gpuComposites == size_t(cpu), "CPU live texture composition was not reported");
		}
		screen->active = monitor->active = false;
		puts("PASS mixed CPU and GPU canvases, live render textures and compositor statistics");
	}
	{
		auto* ghost = UI::Create(&root, "Camera Canvas");
		auto* tint = UI::Create(ghost, "Shape");
		UI::Part(ghost, UI_CANVASSCALER)->properties["scaling"] = "Constant";
		UI::Part(tint, UI_SHAPE)->properties["color"] = "#00ff0080";
		UI::Assign(UI::Part(tint, UI_RECTTRANSFORM)->properties, {{"width", 80}, {"height", 80}});
		auto saved = camera.options.rect;
		camera.options.rect = {0, 0, .5f, 1};
		canvas->active = false;
		for (auto backend : {"GPU", "CPU"})
		{
			UI::Part(ghost, UI_CANVAS)->properties["backend"] = backend;
			auto frame = Graphics::BeginFrame();
			check(frame.Recording(), "Missing camera UI frame");
			ui.renderer.Begin();
			ui.Frame(&root, 320, 240, camera);
			auto handle = target.GetTexture();
			target.Begin();
			float clear[4] = {};
			Graphics::Viewport(0, 0, 320, 240, clear, true);
			ui.Draw(320, 240, camera);
			target.End();
			Graphics::Present(frame, nullptr);
			auto pixels = Graphics::Test::Rgba(handle);
			int middle = pixels.at(120 * 320 + 80) >> 24;
			int adjacent = pixels.at(120 * 320 + 81) >> 24;
			check(abs(middle - 128) < 3 && abs(adjacent - middle) < 3, "Translucent UI triangle seam");
			check(pixels.at(120 * 320 + 160) == 0, "Camera UI ignored the viewport");
		}
		camera.options.rect = saved;
		ghost->active = false;
		canvas->active = true;
		puts("PASS translucent edges and camera viewport on CPU and GPU");
	}
	{
		auto* drop = UI::Create(canvas, "UI Node");
		auto* drag = UI::Create(canvas, "UI Node");
		UI::Attach(drop, UI_DROPTARGET);
		UI::Attach(drag, UI_DRAGGABLE);
		UI::Part(drop, UI_RECTTRANSFORM)->properties["x"] = 120.f;
		UI::Part(drag, UI_RECTTRANSFORM)->properties["x"] = -120.f;
		ui.Frame(&root, 640, 480, camera);
		ui.events.clear();
		for (auto state : {KEY_DOWN, KEY_REPEAT, KEY_UP})
		{
			mouse[1] = state;
			ui.Input(keys, mouse, wheel, state == KEY_DOWN ? 200.f : 440.f, 240);
			ui.Frame(&root, 640, 480, camera);
		}
		check(std::ranges::any_of(ui.events, [&](auto& e)
								  { return e["source"] == drop->uuid && e["event"] == "OnDrop" && e["value"] == drag->uuid; }),
			  "Dragged control obscured the drop target");
		drag->active = drop->active = false;
		mouse[1] = KEY_IDLE;
		auto* modal = UI::Create(&root, "Canvas");
		UI::Part(modal, UI_CANVAS)->properties["modal"] = true;
		auto* action = UI::Create(modal, "Toggle");
		ui.Frame(&root, 640, 480, camera);
		ui.focus.clear();
		for (auto pad : {SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_SOUTH})
		{
			Scripts::Json command = {{"pad", int(pad)}};
			Scripts::syntheticInput = &command;
			ui.Input(keys, mouse, wheel, -1, -1);
			Scripts::syntheticInput = nullptr;
		}
		check(ui.focus == action->uuid && ui.consumeKeys && ui.consumeMouse &&
				  UI::Part(action, UI_TOGGLE)->properties.at("checked") == true,
			  "Modal gamepad input failed");
		modal->active = false;
		puts("PASS drag, drop, modal input capture and simulated gamepad navigation");
	}
	auto* input = UI::Create(canvas, "Input Field");
	ui.Frame(&root, 640, 480, camera);
	ui.focus = input->uuid;
	mouse[1] = 0;
	Scripts::Json synthetic = {{"text", "A\xc3\xa9"}};
	Scripts::syntheticInput = &synthetic;
	ui.Input(keys, mouse, wheel, -1, -1);
	synthetic.clear();
	keys[SDL_SCANCODE_BACKSPACE] = KEY_DOWN;
	ui.Input(keys, mouse, wheel, -1, -1);
	keys[SDL_SCANCODE_BACKSPACE] = KEY_IDLE;
	Scripts::syntheticInput = nullptr;
	check(UI::Part(input, UI_INPUTFIELD)->properties.at("content") == "A", "UTF-8 editing failed");
	auto* dropdown = UI::Create(canvas, "Dropdown");
	ui.Frame(&root, 640, 480, camera);
	ui.focus = dropdown->uuid;
	for (int code : {SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN})
	{
		keys[code] = KEY_DOWN;
		ui.Input(keys, mouse, wheel, -1, -1);
		keys[code] = KEY_IDLE;
		ui.Frame(&root, 640, 480, camera);
	}
	check(UI::Part(dropdown, UI_DROPDOWN)->properties.at("index") == 1, "Dropdown navigation failed");
	for (auto& preset : UI::Presets())
		check(UI::Create(canvas, preset) != nullptr, "Missing UI preset");
	ui.Frame(&root, 640, 480, camera);
	UI::ClayUtilities clay;
	auto layout = UI::Defaults(UI_LAYOUTGROUP);
	for (int count : {100, 1000, 10000})
	{
		std::vector<UI::Cell> cells(count);
		for (auto& cell : cells)
			cell.rect = {0, 0, 20, 20};
		auto start = std::chrono::steady_clock::now();
		auto original = cells;
		UI::Rect box{0, 0, 640, float(count * 32)};
		check(!clay.ArrangeGroup("test", box, layout, 1, cells), "Changed layout reused stale bounds");
		check(cells.back().rect.y > cells.front().rect.y, "Clay stress layout failed");
		printf("UI,Clay,%d,%.3fms\n", count,
			   std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		auto expected = cells.back().rect;
		start = std::chrono::steady_clock::now();
		check(clay.ArrangeGroup("test", box, layout, 1, original) && original.back().rect == expected, "Layout cache failed");
		printf("UI,cached group,%d,%.3fms\n", count,
			   std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		box.w *= .5f;
		check(!clay.ArrangeGroup("test", box, layout, 1, cells), "Resize did not invalidate layout");
	}
	clay.Reset();
	ui.canvases.clear();
	ui.events.clear();
	auto snapshot = Scripts::Snapshot(&root);
	SceneFormat::Validate({{"GameObjects", snapshot}}, true);
	auto copy = SceneFormat::Instantiate(snapshot, true);
	check(copy && copy->uuid != root.uuid && ui.HasOverlay(copy.get()), "Camera-free UI failed to round-trip");
	auto* authored = app.scene->Authored();
	auto* list = UI::Create(authored, "List View");
	UI::Part(list, UI_LISTVIEW)->properties["count"] = 10000;
	auto& editor = *EditorProperties::Instance()->codeEditor;
	const std::string path = "Assets/Controls.lssui";
	auto& tab = editor.DocumentTab(path);
	check(!tab.shaderId.empty(), "Stylesheet document has no resource UUID");
	app.scene->Play({}, "");
	app.scene->inspection = std::make_unique<InspectorPlay>(*app.scene, Authoring::GetProject());
	auto* playing = SceneProperties::Instance()->root;
	auto* runtimeList = Scripts::Find(playing, list->uuid);
	check(runtimeList && runtimeList != list, "Play did not isolate UI components");
	ui.Frame(playing, 1280, 720, camera);
	auto size = runtimeList->children.size();
	check(size > 1 && size < 30, "ListView did not limit instances to the viewport");
	auto* firstRow = runtimeList->children.front();
	UI::Part(runtimeList, UI_SCROLLVIEW)->properties["offset"] = 4000.f;
	ui.Frame(playing, 1280, 720, camera);
	check(runtimeList->children.size() == size && runtimeList->children.front() == firstRow &&
			  UI::Part(firstRow, UI_RECTTRANSFORM)->pooledIndex == 100,
		  "ListView failed to recycle");
	check(ui.styles.Edit("preview", ".primary { opacity: 0.6; }").empty(), "Play edit rejected");
	auto* keep = InspectorPlay::Current(*app.scene);
	keep->Set(*runtimeList, UI_LISTVIEW, {}, true);
	UI::Part(runtimeList, UI_LISTVIEW)->properties["count"] = 240;
	const std::string draft = "Button { opacity: 0.4; }";
	tab.editor.ReplacePreservingView(draft);
	tab.fileDirty = tab.Text() != tab.savedText;
	check(tab.fileDirty && ui.styles.Edit(tab.shaderId, tab.Text()).empty(), "Stylesheet edit in Play failed");
	GameTime::Pause();
	app.scene->Stop();
	check(UI::Part(list, UI_LISTVIEW)->properties.at("count") == 240, "Keep on Stop lost a UI component change");
	check(UI::Part(list, UI_SCROLLVIEW)->properties.value("offset", 0.f) == 0, "Stop kept a transient change");
	check(tab.fileDirty && tab.Text() == draft && tab.editor.CanUndo(), "Stop reset an unsaved stylesheet");
	check(GameFiles::Read(path) != draft && editor.Save(path) && GameFiles::Read(path) == draft, "Explicit stylesheet save failed");
	puts("PASS stylesheet document, Keep on Stop, independent transient UI state");
	check(list->children.empty(), "Play pool leaked to authored scene");
	check(ui.styles.Resolve(button, {"preview"}, 640, "").value("opacity", 0.f) == .6f, "Stop discarded edited style");
	ui.styles.sheets.erase("preview");
	GameBuilder::Settings settings;
	settings.game.product = "CanvasTest";
	settings.game.width = 640;
	settings.game.height = 360;
	for (auto backend : {"GPU", "CPU"})
	{
		GameObject menu("Menu", false);
		auto* overlay = UI::Create(&menu, "Canvas");
		auto& fields = UI::Part(overlay, UI_CANVAS)->properties;
		fields["backend"] = backend;
		fields["style"] = tab.shaderId;
		auto* panel = UI::Create(overlay, "Panel");
		auto* action = UI::Create(panel, "Button");
		UI::Part(action->children.front(), UI_TEXT)->properties["content"] = "Start";
		UI::Json data = {{"GameObjects", Scripts::Snapshot(&menu)}};
		std::string filename = std::string("Assets/Scenes/Canvas") + backend + ".sc";
		GameFiles::Write(filename, data.dump());
		settings.game.scenes.push_back(filename);
	}
	auto executable = GameBuilder::Build(settings);
	SDL_setenv_unsafe("LIGHTSTEAM_VERIFY_BUILD", "1", 1);
	GameBuilder::Launch(executable);
	puts("PASS standalone camera-free GPU and CPU menu scenes");
}
