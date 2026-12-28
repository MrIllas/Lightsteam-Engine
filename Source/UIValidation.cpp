#include "ModuleAudio.h"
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
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ScriptRuntime.h"
#include "ModuleUI.h"
#include "ModuleInput.h"
#include "ModuleCamera3D.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "MeshQueries.h"
#include "RuntimeObjects.h"
#include "RenderTarget.h"
#include "Renderer.h"
#include "ComponentMeshRenderer.h"
#include "ResourceMesh.h"
#include "SceneFormat.h"
#include <chrono>
#include <stdexcept>

namespace
{
	void check(bool ok, const char* message)
	{
		if (!ok)
			throw std::runtime_error(message);
	}

	Scripts::Json fired = Scripts::Json::array(); // Every event since the last clear.

	void Finish(ModuleUI& ui)
	{
		for (auto& event : ui.FinishEvents())
		{
			fired.push_back(event);
		}
	}

	// Sends the input of a frame without scripts.
	void Send(ModuleUI& ui, uint8_t* keys, uint8_t* mouse, float& wheel, float x, float y)
	{
		ui.Input(keys, mouse, wheel, x, y);
		Finish(ui);
	}

	// Sends input to one canvas the way a frame of the game does.
	struct Player
	{
		ModuleUI& ui;
		Camera& camera;
		GameObject root{"Root", false};
		uint8_t keys[SDL_SCANCODE_COUNT] = {}, mouse[MAX_MOUSE_BUTTONS + 1] = {};

		Player(ModuleUI& ui, Camera& camera) : ui(ui), camera(camera) {}
		GameObject* AddCanvas(const char* preset)
		{
			auto* canvas = UI::Create(&root, preset);
			UI::Part(canvas, UI_CANVASSCALER)->properties["scaling"] = "Constant";
			return canvas;
		}
		void Point(int button, KEY_STATE state, float x, float y, float wheel = 0)
		{
			mouse[button] = state;
			Send(ui, keys, mouse, wheel, x, y);
			mouse[button] = KEY_IDLE;
			ui.Frame(&root, 640, 480, camera);
		}
		void Press(SDL_Scancode key, SDL_Scancode held = SDL_SCANCODE_UNKNOWN)
		{
			keys[held] = KEY_REPEAT;
			keys[key] = KEY_DOWN;
			float wheel = 0;
			Send(ui, keys, mouse, wheel, -1, -1);
			keys[key] = keys[held] = KEY_IDLE;
			ui.Frame(&root, 640, 480, camera);
		}
		size_t Count(GameObject* source, const char* event)
		{
			return std::ranges::count_if(fired, [&](auto& e) { return e["source"] == source->uuid && e["event"] == event; });
		}
	};

	void ControlValidation(ModuleUI& ui, Camera& camera)
	{
		Player player(ui, camera);
		auto* canvas = player.AddCanvas("Canvas");
		auto* slider = UI::Create(canvas, "Slider");
		auto* toggle = UI::Create(canvas, "Toggle");
		UI::Part(toggle, UI_RECTTRANSFORM)->properties["y"] = 150.f;
		auto& bar = UI::Part(slider, UI_SLIDER)->properties;
		bar["step"] = .35f;
		ui.Frame(&player.root, 640, 480, camera);
		fired.clear();
		const auto box = ui.Lookup(slider->uuid)->box;
		const float end = box.x + box.w - 1, middle = box.y + box.h * .5f;
		for (auto state : {KEY_DOWN, KEY_REPEAT, KEY_REPEAT, KEY_UP})
			player.Point(SDL_BUTTON_LEFT, state, end, middle);
		check(bar.at("value") == 1.f && player.Count(slider, "OnValueChanged") == 1, "Slider step passed the maximum or repeated its event");
		bar["value"] = 0.f;
		bar["step"] = .5f;
		player.Press(SDL_SCANCODE_RIGHT);
		check(bar.at("value") == .5f, "Arrow key did not move a slider with a large step");

		fired.clear();
		player.Press(SDL_SCANCODE_TAB, SDL_SCANCODE_RSHIFT);
		check(ui.focus == toggle->uuid && player.Count(slider, "OnBlur") == 1, "Tab did not move the focus");
		ui.Command(slider, "Slider", {{"$focus", true}});
		Finish(ui);
		check(player.Count(toggle, "OnDeselect") == 1 && player.Count(slider, "OnFocus") == 1, "Focus from a script fired no events");

		player.Point(SDL_BUTTON_RIGHT, KEY_DOWN, end, middle);
		check(ui.ConsumesMouse(SDL_BUTTON_RIGHT) && !ui.ConsumesMouse(SDL_BUTTON_MIDDLE), "Right click on the UI leaked to the game");
		player.Point(SDL_BUTTON_RIGHT, KEY_DOWN, 5, 5);
		check(!ui.ConsumesMouse(SDL_BUTTON_RIGHT), "The UI consumed a click next to it");

		auto* field = UI::Create(canvas, "Input Field");
		UI::Assign(UI::Part(field, UI_INPUTFIELD)->properties, {{"content", "secret"}, {"password", true}});
		ui.Frame(&player.root, 640, 480, camera);
		ui.Command(field, "InputField", {{"$focus", true}});
		player.Press(SDL_SCANCODE_A, SDL_SCANCODE_LCTRL);
		player.Press(SDL_SCANCODE_X, SDL_SCANCODE_LCTRL);
		check(UI::Part(field, UI_INPUTFIELD)->properties.at("content") == "secret", "Cut erased a password it cannot copy");
		puts("PASS slider steps, focus events, mouse buttons and password fields");
	}

	// Dropping the events is what happens when a script handles them.
	void HandledValidation(ModuleUI& ui, Camera& camera)
	{
		Player player(ui, camera);
		auto* canvas = player.AddCanvas("Canvas");
		auto* slider = UI::Create(canvas, "Slider");
		auto* toggle = UI::Create(canvas, "Toggle");
		auto* view = UI::Create(canvas, "Scroll View");
		UI::Part(toggle, UI_RECTTRANSFORM)->properties["y"] = 200.f;
		UI::Part(view, UI_RECTTRANSFORM)->properties["y"] = -150.f;
		UI::Part(view->children.front(), UI_RECTTRANSFORM)->properties["height"] = 900.f;
		ui.Frame(&player.root, 640, 480, camera);
		auto handle = [&](GameObject* node, KEY_STATE state, float wheel)
		{
			const auto box = ui.Lookup(node->uuid)->box;
			player.mouse[SDL_BUTTON_LEFT] = state;
			ui.Input(player.keys, player.mouse, wheel, box.x + box.w * .75f, box.y + box.h * .5f);
			player.mouse[SDL_BUTTON_LEFT] = KEY_IDLE;
			ui.events.clear();
		};
		const auto& bar = UI::Part(slider, UI_SLIDER)->properties;
		const float value = bar.at("value");
		for (auto state : {KEY_DOWN, KEY_REPEAT, KEY_UP})
		{
			handle(slider, state, 0);
			handle(toggle, state, 0);
		}
		handle(view, KEY_IDLE, -1);
		check(bar.at("value") == value, "A handled press moved the slider");
		check(!UI::Part(toggle, UI_TOGGLE)->properties.value("checked", false), "A handled click changed the toggle");
		check(UI::Part(view, UI_SCROLLVIEW)->properties.value("offset", 0.f) == 0, "A handled wheel moved the Scroll View");
		puts("PASS handled events stop presses, clicks and scrolling");
	}

	void ScrollValidation(ModuleUI& ui, Camera& camera)
	{
		Player player(ui, camera);
		auto* view = UI::Create(player.AddCanvas("Canvas"), "Scroll View");
		auto* content = view->children.front();
		UI::Assign(UI::Part(content, UI_RECTTRANSFORM)->properties, {{"minY", 1.f}, {"height", 500.f}, {"pivotY", 1.f}});
		ui.Frame(&player.root, 640, 480, camera);
		const float hidden = ui.Lookup(content->uuid)->box.h - ui.Lookup(view->uuid)->box.h;
		for (int i = 0; i < 30; ++i)
			player.Point(SDL_BUTTON_LEFT, KEY_IDLE, 320, 240, -1);
		const float offset = UI::Part(view, UI_SCROLLVIEW)->properties.at("offset");
		check(hidden > 0 && fabsf(offset - hidden) < .01f, "Scroll View moved past its content");
		player.Point(SDL_BUTTON_LEFT, KEY_IDLE, 320, 240, 30);
		check(UI::Part(view, UI_SCROLLVIEW)->properties.at("offset") == 0.f, "Scroll View did not return to the start");
		puts("PASS scroll limits");
	}

	void CameraDepthValidation(ModuleUI& ui, GameObject& root, GameObject* world, RenderTarget& target)
	{
		auto* panel = UI::Create(world, "Shape");
		UI::Part(panel, UI_SHAPE)->properties["color"] = "#00ff00";
		auto& settings = UI::Part(world, UI_CANVAS)->properties;
		settings["depthTest"] = true;

		Meshe surface;
		surface.vertices = {{float3(-1, -1, 0), float3::unitZ, float2(0, 0)},
			{float3(1, -1, 0), float3::unitZ, float2(1, 0)},
			{float3(0, 1, 0), float3::unitZ, float2(0, 1)}};
		surface.indices = {0, 1, 2};
		ResourceMesh mesh("test-post-depth");
		mesh.meshRenderer = new MeshRenderer(std::move(surface));
		mesh.IncreaseRC();
		GameObject blocker("Opaque occluder");
		auto* renderer = static_cast<ComponentMeshRenderer*>(blocker.CreateComponent(MESH_RENDERER));
		renderer->SetResourceMesh(&mesh);
		auto material = std::make_shared<Material>("Depth reference", Shader::unlit);
		material->Set("color", float4(1, 0, 0, 1));
		renderer->SetMaterial(material);

		for (bool orthographic : {false, true})
		{
			Camera view;
			view.Configure({{"profile", orthographic ? 5 : 0}, {"projection", int(orthographic)},
				{"pixelRows", 60}, {"orthographicSize", 1.5f}, {"fxaa", !orthographic}});
			view.Move(float3(0, 0, 4));
			view.LookAt(float3::zero);
			view.Fit(320, 240);
			for (auto backend : {"GPU", "CPU"})
			{
				settings["backend"] = backend;
				for (float z : {-1.f, 1.f})
				{
					blocker.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, z);
					RenderScene scene;
					scene.AddMesh(renderer);
					auto frame = Graphics::BeginFrame();
					check(frame.Recording(), "Missing world UI depth frame");
					ui.renderer.Begin();
					ui.Frame(&root, 320, 240, view);
					Camera presented;
					view.Presented(presented, 320, 240);
					auto* transform = world->GetComponent<ComponentTransform>(TRANSFORM);
					const auto original = transform->position;
					transform->position.x = .02f;
					const auto pivot = UI::WorldMatrix(ui.canvases.front(), presented).TranslatePart();
					check(fabsf(pivot.x - (orthographic ? 0.f : .02f)) < .0001f && transform->position.x == .02f,
						"World canvas did not preserve independent Polyx and Standard positions");
					transform->position = original;
					target.Begin();
					Renderer::DrawStack({&view}, 320, 240, scene);
					ui.Draw(320, 240, view);
					target.End();
					Graphics::Present(frame, nullptr);
					uint32_t pixel = Graphics::ReadCenter(target.GetTexture()) & 0x00ffffff;
					if (z > 0) check(pixel == 0xff, "World UI drew through resolved opaque depth");
					else check(pixel == 0xff00, "Resolved depth hid world UI in front of geometry");
				}
			}
		}
		puts("PASS world-space CPU/GPU canvas depth after FXAA and orthographic Polyx");
	}

	void WorldDragValidation(ModuleUI& ui, Camera& camera)
	{
		const auto saved = camera.frustum;
		camera.Move(float3(0, 0, 4));
		camera.LookAt(float3::zero);
		camera.Fit(640, 480);
		Player player(ui, camera);
		auto* canvas = player.AddCanvas("World Canvas");
		auto* slider = UI::Create(canvas, "Slider");
		auto* window = UI::Create(canvas, "Window");
		UI::Part(window, UI_RECTTRANSFORM)->properties["y"] = 300.f;
		ui.Frame(&player.root, 640, 480, camera);
		auto drag = [&](KEY_STATE state, const std::array<float, 2>& at)
		{
			ui.Command(canvas, "Canvas", {{"$ray", {at[0], at[1], 4.f, at[0], at[1], -4.f}}});
			player.Point(SDL_BUTTON_LEFT, state, -1, -1);
		};
		// The canvas is one unit for each size in the settings, so rays hit it at the center of the elements.
		const auto world = UI::WorldMatrix(ui.canvases.front(), camera);
		auto place = [&](GameObject* node) -> std::array<float, 2>
		{
			const auto& box = ui.Lookup(node->uuid)->box;
			const auto& area = ui.canvases.front().area;
			const auto point = world.TransformPos(box.x + box.w * .5f - area.w * .5f, area.h * .5f - box.y - box.h * .5f, 0);
			return {point.x, point.y};
		};
		auto& bar = UI::Part(slider, UI_SLIDER)->properties;
		const auto grip = place(slider);
		drag(KEY_DOWN, grip);
		const float value = bar.at("value");
		check(fabsf(value - .5f) < .02f, "World slider ignored the pointer");
		ui.Command(canvas, "Canvas", {{"$ray", {0.f, 0.f, 4.f, 0.f, 0.f, 8.f}}});
		player.Point(SDL_BUTTON_LEFT, KEY_REPEAT, 600, 20);
		check(bar.at("value") == value, "World slider jumped when the pointer left the canvas");
		drag(KEY_UP, grip);

		const auto& moved = UI::Part(window, UI_RECTTRANSFORM)->properties;
		const float x = moved.value("x", 0.f), y = moved.value("y", 0.f);
		auto held = place(window);
		drag(KEY_DOWN, held);
		drag(KEY_REPEAT, held);
		check(moved.value("x", 0.f) == x && moved.value("y", 0.f) == y, "World window jumped when it was grabbed");
		held[0] += .1f;
		drag(KEY_REPEAT, held);
		const float scale = world.Col3(0).Length();
		check(fabsf(moved.value("x", 0.f) - x - .1f / scale) < .5f && fabsf(moved.value("y", 0.f) - y) < .5f,
			  "World window did not follow the pointer");
		drag(KEY_UP, held);

		// Ember names the element that it clicks.
		ui.Command(canvas, "Canvas", {{"$ray", nullptr}});
		Scripts::Json named = {{"ui", slider->uuid}};
		Scripts::syntheticInput = &named;
		player.Point(SDL_BUTTON_LEFT, KEY_IDLE, -1, -1);
		Scripts::syntheticInput = nullptr;
		check(ui.hover == slider->uuid, "Named world element was not under the pointer");
		camera.frustum = saved;
		puts("PASS world-space sliders and dragging");
	}

	void ImportValidation(ModuleUI& ui, Camera& camera)
	{
		Player player(ui, camera);
		auto* canvas = player.AddCanvas("Canvas");
		auto* button = UI::Create(canvas, "Button");
		auto& resources = ResourceProperties::Instance()->resources;
		auto* sheet = new Resource("imported", RESOURCE_TYPE::UI_STYLE);
		sheet->SetName("Before");
		resources["imported"] = sheet;
		check(ui.styles.Edit("imported", "Button { opacity: 0.3; }").empty() &&
				  ui.styles.Edit("importing", "@import \"After.lssui\";").empty(),
			  "Import rule rejected");
		auto opacity = [&] { return ui.styles.Resolve(button, {"importing"}, 640, "").value("opacity", 1.f); };
		check(opacity() == 1, "Missing stylesheet import applied");
		sheet->SetName("After");
		Resource::NotifyChanged();
		check(opacity() == .3f, "Renamed stylesheet was not imported");
		for (auto id : {"imported", "importing"})
			ui.styles.Invalidate(id);
		resources.erase("imported");
		delete sheet;
		puts("PASS stylesheet imports");
	}

	void TextValidation(ModuleUI& ui)
	{
		auto text = UI::Defaults(UI_TEXT);
		text["content"] = "Menu";
		const auto line = ui.renderer.Measure(text, 1, 0);
		text["content"] = "Menu\nMenu";
		check(fabsf(ui.renderer.Measure(text, 1, 0).y - 2 * line.y) < 1, "Content size ignored a line break");
		UI::Assign(text, {{"content", "<color=#ff0000>Menu</color>"}, {"richText", true}});
		check(ui.renderer.Measure(text, 1, 0).x == line.x, "Content size included rich text tags");
		UI::Assign(text, {{"content", "Menu Menu Menu"}, {"richText", false}});
		check(ui.renderer.Measure(text, 1, line.x + 4).y >= 2.5f * line.y, "Content size ignored wrapping");

		// The default font stands in for one that is not imported yet.
		text = UI::Defaults(UI_TEXT);
		UI::Assign(text, {{"content", "Menu"}, {"font", "late-font"}});
		check(ui.renderer.Measure(text, 1, 0).x == line.x, "Missing font has no fallback");
		auto* font = new Resource("late-font", RESOURCE_TYPE::UI_FONT);
		font->SetAssetsFile("C:/Windows/Fonts/consola.ttf");
		ResourceProperties::Instance()->resources["late-font"] = font;
		ui.renderer.Begin();
		check(ui.renderer.Measure(text, 1, 0).x != line.x, "Imported font did not replace the fallback");
		ResourceProperties::Instance()->resources.erase("late-font");
		delete font;
		puts("PASS text measurement and font reload");
	}

	void PrefabValidation()
	{
		// A prefab opens as the only child of an empty root.
		GameObject root("Root", false);
		auto* panel = new GameObject("Panel", false);
		root.AddChildren(panel);
		UI::Attach(panel, UI_RECTTRANSFORM);
		auto* button = UI::Create(panel, "Button");
		check(button->parent == panel && root.children.size() == 1, "A UI prefab gained a Canvas");
		puts("PASS nodes added to a UI prefab");
	}

	void MaskValidation(ModuleUI& ui, Camera& camera, RenderTarget& target)
	{
		Player player(ui, camera);
		auto* canvas = player.AddCanvas("Canvas");
		UI::Part(canvas, UI_CANVAS)->properties["backend"] = "GPU";
		auto* mask = UI::Create(canvas, "Panel");
		const auto image = UI::Json::parse(GameFiles::Read("Assets/White.tga.meta"));
		UI::Attach(mask, UI_MASK)->properties["texture"] = image.at("UUID");
		for (float x : {-60.f, 0.f, 60.f})
		{
			auto* shape = UI::Create(mask, "Shape");
			UI::Assign(UI::Part(shape, UI_RECTTRANSFORM)->properties, {{"x", x}, {"width", 40.f}, {"height", 40.f}});
			UI::Part(shape, UI_SHAPE)->properties["color"] = "#ff0000";
		}
		auto frame = Graphics::BeginFrame();
		check(frame.Recording(), "Missing masked UI frame");
		ui.renderer.Begin();
		ui.Frame(&player.root, 320, 240, camera);
		auto handle = target.GetTexture();
		target.Begin();
		float clear[4] = {};
		Graphics::Viewport(0, 0, 320, 240, clear, true);
		ui.Draw(320, 240, camera);
		target.End();
		Graphics::Present(frame, nullptr);
		auto pixels = Graphics::Test::Rgba(handle);
		for (int x : {100, 160, 220})
			check((pixels.at(120 * 320 + x) & 0xff) > 245, "Masked shape is missing");
		check(ui.renderer.stats.cpuLayers == 1, "Masked shapes did not share a layer");
		puts("PASS masked elements share one CPU layer");
	}

	// The scene must be playing, because the clicks test the meshes of the current scene.
	void OcclusionValidation(ModuleUI& ui, Camera& camera)
	{
		const auto saved = camera.frustum;
		camera.Move(float3(0, 1000, 4));
		camera.LookAt(float3(0, 1000, 0));
		camera.Fit(640, 480);
		auto* root = SceneProperties::Instance()->root;
		auto* canvas = UI::Create(root, "World Canvas");
		UI::Part(canvas, UI_CANVASSCALER)->properties["scaling"] = "Constant";
		canvas->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 1000, 0);
		auto* toggle = UI::Create(canvas, "Toggle");
		auto* wall = RuntimeObjects::Primitive("Cube").release();
		root->AddChildren(wall);
		wall->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 1000, 2);
		// A ray reaches this canvas only, because the scene also has an overlay.
		ui.Command(canvas, "Canvas", {{"$ray", {0.f, 1000.f, 4.f, 0.f, 1000.f, -4.f}}});
		uint8_t keys[SDL_SCANCODE_COUNT] = {}, mouse[MAX_MOUSE_BUTTONS + 1] = {};
		float wheel = 0;
		auto hovered = [&]
		{
			MeshQueries::Invalidate();
			ui.Frame(root, 640, 480, camera);
			Send(ui, keys, mouse, wheel, -1, -1);
			return ui.hover == toggle->uuid;
		};
		check(!hovered(), "World UI took the pointer through a wall");
		UI::Part(canvas, UI_CANVAS)->properties["depthTest"] = false;
		check(hovered(), "World UI drawn over the wall ignored the pointer");
		UI::Part(canvas, UI_CANVAS)->properties["depthTest"] = true;
		wall->active = false;
		check(hovered(), "World UI in sight ignored the pointer");
		canvas->active = false;
		camera.frustum = saved;
		puts("PASS world UI behind geometry");
	}
}

void UIValidation(Application& app)
{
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
		Send(ui, keys, mouse, wheel, second->box.x + 5, second->box.y + 5);
		check(ui.ConsumesMouse(SDL_BUTTON_LEFT), "UI click leaked to game");
	}
	check(UI::Part(toggle, UI_TOGGLE)->properties.at("checked") == true && !fired.empty(), "Toggle click failed");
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
			Send(ui, keys, mouse, wheel, 160, 120);
			check(ui.hover == toggle->uuid, "Screen ray missed world UI");
			ui.Command(world, "Canvas", {{"$ray", {0.f, 0.f, -4.f, 0.f, 0.f, 4.f}}});
			Send(ui, keys, mouse, wheel, 160, 120);
			check(ui.hover.empty(), "Single-sided UI accepted a back-face hit");
			ui.Command(world, "Canvas", {{"$ray", {0.f, 0.f, 4.f, 0.f, 0.f, -4.f}}});
			bool previous = UI::Part(toggle, UI_TOGGLE)->properties.at("checked");
			for (auto state : {KEY_DOWN, KEY_UP})
			{
				mouse[1] = state;
				Send(ui, keys, mouse, wheel, -1, -1);
			}
			check(UI::Part(toggle, UI_TOGGLE)->properties.at("checked") != previous, "Script ray missed world UI");
			ui.Command(world, "Canvas", {{"$ray", nullptr}});
		}
		toggle->active = false;
		CameraDepthValidation(ui, root, world, target);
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
			Renderer::RenderFeeds({}, {}, Graphics::FrameCount() + 1, &ui);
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
		// The camera owns the update clock. A Texture Canvas can opt into its
		// publication, but an independent writer must not overwrite the image.
		auto original = feed->Settings();
		auto settings = original;
		settings["interval"] = 3;
		settings["updateMode"] = 1;
		feed->Store(settings);
		UI::Assign(UI::Part(tile, UI_RECTTRANSFORM)->properties, {{"width", 32}, {"height", 16}});
		auto& panel = UI::Part(screen, UI_CANVAS)->properties;
		panel["backend"] = "GPU";
		Camera source;
		source.Configure({{"targetTexture", id}, {"renderMode", 2}, {"background", {1, 0, 0, 1}}});
		auto publish = [&](uint64_t time, bool due)
		{
			auto frame = Graphics::BeginFrame();
			check(frame.Recording(), "Missing texture camera frame");
			ui.renderer.Begin();
			ui.Frame(&root, 320, 240, camera);
			auto revision = CameraAsset::revision;
			Renderer::RenderFeeds({&source}, {}, time, &ui);
			Graphics::Present(frame, nullptr);
			check(CameraAsset::revision == revision + (due ? 1 : 0), "Unexpected number of texture publishers");
		};
		publish(100, true);
		check(ui.textureConflicts.contains(id) && Graphics::ReadCenter(feed->image) == 0xff0000ff,
			"Independent canvas replaced camera output");
		panel["overlayCamera"] = true;
		publish(101, false);
		check(ui.textureConflicts.empty() && Graphics::ReadCenter(feed->image) == 0xff0000ff,
			"Overlay bypassed the camera update interval");
		publish(103, true);
		auto pixels = Graphics::Test::Rgba(feed->image);
		check((pixels.at(32 * 128 + 64) & 0x00ffffff) == 0x00ff0000 && (pixels.at(4 * 128 + 4) & 0x00ffffff) == 0xff,
			"Texture overlay lost either the canvas or the camera image");
		settings["updateMode"] = 2;
		feed->Store(settings);
		publish(104, false);
		source.requested = true;
		publish(105, true);
		check(!source.requested && feed->image && feed->lastUpdate == 105, "Manual texture overlay was not consumed once");
		publish(106, false);
		feed->Store(original);
		puts("PASS texture camera ownership, canvas overlay, interval and manual publication");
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
		fired.clear();
		for (auto state : {KEY_DOWN, KEY_REPEAT, KEY_UP})
		{
			mouse[1] = state;
			Send(ui, keys, mouse, wheel, state == KEY_DOWN ? 200.f : 440.f, 240);
			ui.Frame(&root, 640, 480, camera);
		}
		check(std::ranges::any_of(fired, [&](auto& e)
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
			Send(ui, keys, mouse, wheel, -1, -1);
			Scripts::syntheticInput = nullptr;
		}
		check(ui.focus == action->uuid && ui.consumeKeys && ui.ConsumesMouse(SDL_BUTTON_LEFT) &&
				  UI::Part(action, UI_TOGGLE)->properties.at("checked") == true,
			  "Modal gamepad input failed");
		modal->active = false;
		puts("PASS drag, drop, modal input capture and simulated gamepad navigation");
	}
	ControlValidation(ui, camera);
	HandledValidation(ui, camera);
	ScrollValidation(ui, camera);
	WorldDragValidation(ui, camera);
	ImportValidation(ui, camera);
	TextValidation(ui);
	PrefabValidation();
	MaskValidation(ui, camera, target);
	auto* input = UI::Create(canvas, "Input Field");
	ui.Frame(&root, 640, 480, camera);
	ui.focus = input->uuid;
	mouse[1] = 0;
	Scripts::Json synthetic = {{"text", "A\xc3\xa9"}};
	Scripts::syntheticInput = &synthetic;
	Send(ui, keys, mouse, wheel, -1, -1);
	synthetic.clear();
	keys[SDL_SCANCODE_BACKSPACE] = KEY_DOWN;
	Send(ui, keys, mouse, wheel, -1, -1);
	keys[SDL_SCANCODE_BACKSPACE] = KEY_IDLE;
	Scripts::syntheticInput = nullptr;
	check(UI::Part(input, UI_INPUTFIELD)->properties.at("content") == "A", "UTF-8 editing failed");
	auto* dropdown = UI::Create(canvas, "Dropdown");
	ui.Frame(&root, 640, 480, camera);
	ui.focus = dropdown->uuid;
	for (int code : {SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN})
	{
		keys[code] = KEY_DOWN;
		Send(ui, keys, mouse, wheel, -1, -1);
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
	fired.clear();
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
	OcclusionValidation(ui, camera);
	auto* keep = InspectorPlay::Current(*app.scene);
	keep->Set(*runtimeList, UI_LISTVIEW, {}, true);
	UI::Part(runtimeList, UI_LISTVIEW)->properties["count"] = 240;
	auto cueId = UI::Json::parse(GameFiles::Read("Assets/Signal.wav.meta")).at("UUID").get<std::string>();
	const std::string draft = "Button { opacity: 0.4; --cue: " + cueId + "; sound-click: var(--cue); }";
	tab.editor.ReplacePreservingView(draft);
	tab.fileDirty = tab.Text() != tab.savedText;
	check(tab.fileDirty && ui.styles.Edit(tab.shaderId, tab.Text()).empty(), "Stylesheet edit in Play failed");
	{
		auto* menu = UI::Create(playing, "Canvas");
		UI::Part(menu, UI_CANVAS)->properties["style"] = tab.shaderId;
		auto* action = UI::Create(menu, "Button");
		ui.Frame(playing, 1280, 720, camera);
		auto* control = UI::Part(action, UI_BUTTON);
		check(control->sounds.at("soundClick") == cueId, "Stylesheet cue failed to resolve");
		ui.RunAction(action->uuid, "OnSubmit", nullptr);
		ui.FinishEvents();
		check(app.audio->Stats().at("counts").at(cueId) == 1, "Submit should play one click");
		UI::Styles::Override(*control, {{"soundClick", ""}});
		ui.Frame(playing, 1280, 720, camera);
		ui.RunAction(action->uuid, "OnClick", nullptr);
		check(app.audio->Stats().at("counts").at(cueId) == 1, "Disabled click sound played");
		puts("PASS menu sound inheritance, single submit cue and silent override");
	}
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
