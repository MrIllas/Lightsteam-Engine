#include "ModuleUI.h"
#include "Application.h"
#include "GameObject.h"
#include "CameraAsset.h"
#include "Prefabs.h"
#include "Physics.h"
#include "Renderer.h"
#include "SceneFormat.h"
#include "ComponentCamera.h"
#include "ComponentTransform.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "ModuleCamera3D.h"
#include "ScriptRuntime.h"
#include "GameTime.h"
#include "PlayerAPI.h"
#include "NativeWindow/NativeWindowProperties.h"
#include <chrono>
#include <sstream>

using UI::Part;

using UI::Json;
ModuleUI::ModuleUI(Application* application) : Module(application, true)
{
	name = "UI";
}
bool ModuleUI::Init()
{
	gamepads = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
	return true;
}
bool ModuleUI::CleanUp()
{
	for (auto [id, gamepad] : controllers)
		SDL_CloseGamepad(gamepad);
	controllers.clear();
	if (gamepads)
		SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
	gamepads = false;
	renderer.Shutdown();
	clay.Reset();
	canvases.clear();
	styles.sheets.clear();
	return true;
}
bool ModuleUI::HasOverlay(GameObject* n) const
{
	if (!n || !n->active)
		return false;
	if (auto c = Part(n, UI_CANVAS); c && c->properties.value("mode", "") == "Overlay")
		return true;
	for (auto* child : n->children)
		if (HasOverlay(child))
			return true;
	return false;
}
static Json Properties(ComponentUI* c)
{
	return c->properties;
}
static UI::Rect Anchored(UI::Rect parent, const Json& p, float scale)
{
	float l = p.value("minX", .5f), b = p.value("minY", .5f), r = p.value("maxX", .5f), t = p.value("maxY", .5f);
	float px = p.value("pivotX", .5f), py = p.value("pivotY", .5f);
	float w = std::max(0.f, (parent.w * (r - l) + p.value("width", 0.f) * scale) * p.value("scaleX", 1.f));
	float h = std::max(0.f, (parent.h * (t - b) + p.value("height", 0.f) * scale) * p.value("scaleY", 1.f));
	return {parent.x + parent.w * std::lerp(l, r, px) + p.value("x", 0.f) * scale - px * w,
			parent.y + parent.h * (1 - std::lerp(b, t, py)) - p.value("y", 0.f) * scale - (1 - py) * h, w, h};
}
static ComponentUI* Control(GameObject* node)
{
	if (auto* text = Part(node, UI_TEXT); text && !text->links.empty())
		return text;
	for (auto type : {UI_INPUTFIELD, UI_DROPDOWN, UI_SLIDER, UI_SCROLLBAR, UI_TOGGLE, UI_BUTTON, UI_DRAGGABLE, UI_DROPTARGET,
					  UI_SCROLLVIEW, UI_TOOLTIP})
		if (auto c = Part(node, type))
			return c;
	return nullptr;
}
static std::string Option(const Json& p)
{
	std::istringstream input(p.value("options", ""));
	std::string s;
	int i = 0;
	while (std::getline(input, s, '|'))
		if (i++ == p.value("index", 0))
			return s;
	return {};
}
void ModuleUI::Layout(UI::Canvas& canvas, GameObject* node, UI::Rect rect, UI::Rect clip, float scale, float alpha, bool input,
					  std::vector<std::string>& sources, float angle)
{
	if (auto group = Part(node, UI_CANVASGROUP))
	{
		if (group->properties.value("modal", false))
		{
			canvas.settings["modal"] = true;
			for (auto& item : canvas.items)
				if (item.node != node)
					item.input = false;
		}
		auto& p = group->properties;
		alpha *= p.value("opacity", 1.f);
		input = input && p.value("interactable", true) && p.value("blocksInput", true);
	}
	if (auto mask = Part(node, UI_RECTMASK))
	{
		float pad = mask->properties.value("padding", 0.f) * scale;
		clip = clip.Intersect({rect.x + pad, rect.y + pad, rect.w - 2 * pad, rect.h - 2 * pad});
	}
	if (auto safe = Part(node, UI_SAFEAREA))
	{
		auto& p = safe->properties;
		float x = p.value("left", 0.f) * scale, y = p.value("top", 0.f) * scale;
		rect = {rect.x + x, rect.y + y, rect.w - x - p.value("right", 0.f) * scale, rect.h - y - p.value("bottom", 0.f) * scale};
	}
	if (!previewOnly && Part(node, UI_LISTVIEW) && !GameTime::IsStopped())
		BindList(node, rect, scale);
	auto layout = Part(node, UI_LAYOUTGROUP);
	if (!layout)
		layout = Part(node, UI_GRIDLAYOUTGROUP);
	std::vector<UI::Cell> cells;
	if (layout)
	{
		for (auto* child : node->children)
		{
			auto t = Part(child, UI_RECTTRANSFORM);
			auto le = Part(child, UI_LAYOUTELEMENT);
			if (!child->active || !t || !t->properties.value("visible", true) || Part(child, UI_CANVAS, true) ||
				(le && le->properties.value("ignore", false)))
				continue;
			auto settings = Properties(t);
			sources.push_back(settings.value("style", ""));
			auto styled = styles.Resolve(child, sources, int(canvas.area.w), "normal");
			sources.pop_back();
			for (auto key : {"width", "height"})
				if (styled.contains(key))
					settings[key] = styled[key];
			auto b = Anchored(rect, settings, scale);
			UI::Cell cell{b};
			if (le)
			{
				auto& p = le->properties;
				cell.growX = p.value("growWidth", false);
				cell.growY = p.value("growHeight", false);
				cell.minW = p.value("minWidth", 0.f) * scale;
				cell.minH = p.value("minHeight", 0.f) * scale;
				cell.maxW = p.value("maxWidth", 0.f) * scale;
				cell.maxH = p.value("maxHeight", 0.f) * scale;
			}
			cells.push_back(cell);
		}
		auto p = Properties(layout);
		if (!canvas.items.empty() && canvas.items.back().node == node)
			for (auto k : {"padding", "spacing"})
				if (canvas.items.back().style.contains(k))
					p[k] = canvas.items.back().style[k];
		clay.ArrangeGroup(node->uuid, rect, p, scale, cells);
	}
	size_t index = 0;
	for (auto* child : node->children)
	{
		if (!child->active || Part(child, UI_CANVAS, true))
			continue;
		auto t = Part(child, UI_RECTTRANSFORM);
		if (!t || !t->properties.value("visible", true))
			continue;
		auto p = Properties(t);
		auto le = Part(child, UI_LAYOUTELEMENT);
		bool driven = layout && (!le || !le->properties.value("ignore", false));
		auto control = Control(child);
		std::string state;
		if (control)
		{
			state = !control->properties.value("interactable", true) ? "disabled"
					: pressed == child->uuid						 ? "pressed"
					: hover == child->uuid							 ? "hover"
					: focus == child->uuid							 ? "focused"
					: control->properties.value("checked", false)	 ? "selected"
																	 : "normal";
		}
		sources.push_back(p.value("style", ""));
		auto style = styles.Resolve(child, sources, int(canvas.area.w), state);
		if (control && !style.contains("background"))
		{
			auto tint = control->properties.value(state, "");
			if (!tint.empty())
				style["background"] = tint;
		}
		if (control && !style.contains("background"))
		{
			auto* base = Part(child, UI_IMAGE);
			if (!base)
				base = Part(child, UI_SHAPE);
			if (base)
				style["background"] = base->properties.value("color", "").empty()
										  ? (base->properties.value("texture", "").empty() ? "#314962" : "#ffffff")
										  : base->properties.value("color", "");
		}
		styles.Animate(child, style, state, control ? control->properties.value("fade", 0.f) : 0.f);
		for (auto k : {"width", "height", "x", "y", "rotation"})
			if (style.contains(k))
				p[k] = style[k];
		if (style.contains("scale"))
			p["scaleX"] = p["scaleY"] = style["scale"];
		UI::Rect box = driven ? cells.at(index++).rect : Anchored(rect, p, scale);
		if (auto fit = Part(child, UI_CONTENTSIZEFITTER); fit && Part(child, UI_TEXT))
		{
			auto size = renderer.Measure(Part(child, UI_TEXT)->properties, scale);
			if (fit->properties.value("horizontal", true))
				box.w = size.x;
			if (fit->properties.value("vertical", true))
				box.h = size.y;
		}
		if (auto aspect = Part(child, UI_ASPECTRATIOFITTER))
		{
			float ratio = std::max(.001f, aspect->properties.value("ratio", 1.f));
			if (aspect->properties.value("fitWidth", true))
				box.h = box.w / ratio;
			else
				box.w = box.h * ratio;
		}
		if (auto scroll = Part(node, UI_SCROLLVIEW))
		{
			float d = scale * scroll->properties.value("offset", 0.f);
			if (scroll->properties.value("direction", "") == "Vertical")
				box.y -= d;
			else
				box.x -= d;
		}
		if (child->name == "Label")
		{
			if (auto field = Part(node, UI_INPUTFIELD))
			{
				auto& f = field->properties;
				std::string value = f.value("content", "");
				if (f.value("password", false))
					value.assign(SDL_utf8strlen(value.c_str()), '*');
				if (editing == node->uuid && focus == editing)
				{
					size_t start = std::min(caret, selection), end = std::max(caret, selection);
					if (f.value("password", false))
					{
						auto raw = f.value("content", "");
						start = SDL_utf8strnlen(raw.c_str(), std::min(start, raw.size()));
						end = SDL_utf8strnlen(raw.c_str(), std::min(end, raw.size()));
					}
					if (start != end && end <= value.size())
					{
						value.insert(end, "]");
						value.insert(start, "[");
					}
					else if (start <= value.size() && fmod(GameTime::GetElapsed(), 1.) < .6)
						value.insert(start, "|");
				}
				style["content"] = value.empty() ? f.value("placeholder", "") : value;
				style["literal"] = true;
			}
			if (auto dropdown = Part(node, UI_DROPDOWN))
				style["content"] = Option(dropdown->properties);
		}
		if (child->name == "Fill" || child->name == "Handle")
		{
			for (auto type : {UI_SLIDER, UI_PROGRESSBAR, UI_SCROLLBAR})
				if (auto bar = Part(node, type))
				{
					auto& v = bar->properties;
					float low = v.value("minimum", 0.f), high = v.value("maximum", 1.f);
					float frac = std::clamp((v.value("value", 0.f) - low) / std::max(.00001f, high - low), 0.f, 1.f);
					bool handle = child->name == "Handle";
					if (v.value("direction", "") == "Vertical")
					{
						box.y += box.h * (1 - frac) - (handle ? 6 * scale : 0);
						box.h = handle ? 12 * scale : box.h * frac;
					}
					else if (handle)
					{
						box.x += box.w * frac - 6 * scale;
						box.w = 12 * scale;
					}
					else
						box.w *= frac;
				}
		}
		if (auto* anchor = Part(child, UI_WORLDANCHOR))
		{
			auto* target = Scripts::Find(SceneProperties::Instance()->root, anchor->properties.value("target", ""));
			auto* transform = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			if (transform)
			{
				auto pos = transform->GetWorldMatrix().Transposed().TranslatePart();
				pos.y += anchor->properties.value("offset", 0.f);
				auto projected = CameraProperties::Instance()->gameView.frustum.ViewProjMatrix().Mul(float4(pos, 1));
				if (projected.w <= .0001f)
				{
					sources.pop_back();
					continue;
				}
				box.x =
					canvas.area.x + canvas.area.w * (.5f + .5f * projected.x / projected.w) - box.w * .5f + p.value("x", 0.f) * scale;
				box.y =
					canvas.area.y + canvas.area.h * (.5f - .5f * projected.y / projected.w) - box.h * .5f - p.value("y", 0.f) * scale;
			}
		}
		bool show = child->name != "Checkmark" || !Part(node, UI_TOGGLE) || Part(node, UI_TOGGLE)->properties.value("checked", false);
		if (canvas.settings.value("pixelPerfect", false))
			box = {roundf(box.x), roundf(box.y), roundf(box.w), roundf(box.h)};
		float a = angle + p.value("rotation", 0.f);
		float opacity = alpha * style.value("opacity", 1.f);
		if (show)
		{
			canvas.items.push_back(
				{child, box, clip, scale, opacity, a, style, state, input && state != "disabled", driven, child->uuid});
			Layout(canvas, child, box, clip, scale, opacity, input, sources, a);
		}
		sources.pop_back();
	}
}
void ModuleUI::Frame(GameObject* root, int w, int h, Camera& camera)
{
	auto start = std::chrono::steady_clock::now();
	canvases.clear();
	if (!root || w <= 0 || h <= 0)
		return;
	if (rootId != root->uuid || generation != app->scene->generation)
	{
		ResetScene();
		rootId = root->uuid;
		generation = app->scene->generation;
	}
	clay.Begin();
	frameWidth = w;
	frameHeight = h;
	auto& config = PlayerAPI::GetSettings();
	auto collect = [&](auto& self, GameObject* node) -> void
	{
		if (!node->active)
			return;
		if (auto c = Part(node, UI_CANVAS, true))
		{
			if (!c->active)
				return;
			auto settings = Properties(c);
			auto mode = settings.value("mode", "Overlay");
			UI::Rect box{0, 0, float(w), float(h)};
			if (mode == "Camera")
			{
				auto* target = Scripts::Find(root, settings.value("camera", ""));
				auto* view = target ? target->GetComponent<ComponentCamera>(CAMERA) : nullptr;
				auto v = (view ? view->camera : camera).options.Viewport(w, h);
				box = {float(v.x), float(v.y), float(v.width), float(v.height)};
			}
			if (mode == "World" || mode == "Texture")
			{
				box.w = std::clamp(settings.value("width", 1920.f), 1.f, 16384.f);
				box.h = std::clamp(settings.value("height", 1080.f), 1.f, 16384.f);
				if (mode == "Texture")
					if (auto* asset = CameraAsset::Find(settings.value("target", ""), RESOURCE_TYPE::RENDER_TEXTURE))
					{
						auto& data = asset->Settings();
						box.w = data.value("width", 1024.f);
						box.h = data.value("height", 1024.f);
					}
			}
			auto backend = settings.value("backend", "Project");
			if (backend == "Project")
				backend = config.uiBackend;
			float scale = 1;
			if (auto scaler = Part(node, UI_CANVASSCALER))
			{
				auto& p = scaler->properties;
				auto method = p.value("scaling", "Screen");
				if (method == "Screen")
				{
					float x = box.w / std::max(1.f, p.value("referenceWidth", 1920.f)),
						  y = box.h / std::max(1.f, p.value("referenceHeight", 1080.f));
					scale = expf(std::lerp(logf(x), logf(y), std::clamp(p.value("match", .5f), 0.f, 1.f)));
				}
				if (method == "Physical")
					scale = SDL_GetWindowDisplayScale(NativeWindowProperties::Instance()->window) * 96 /
							std::max(1.f, p.value("dpi", 96.f));
				scale *= p.value("factor", 1.f);
			}
			scale = std::clamp(scale * config.uiScale, .001f, 100.f);
			if (auto t = Part(node, UI_RECTTRANSFORM); t && UI::CanvasOf(node->parent))
			{
				auto* parent = Lookup(node->parent->uuid);
				box = Anchored(parent ? parent->box : box, t->properties, parent ? parent->scale : scale);
			}
			auto& cv = canvases.emplace_back(UI::Canvas{node, box, settings, backend == "CPU"});
			cv.scale = scale;
			std::vector<std::string> sources{config.uiTheme, settings.value("style", "")};
			Layout(cv, node, box, box, scale, 1, settings.value("receiveInput", true), sources, 0);
			auto count = cv.items.size();
			for (size_t i = 0; i < count; ++i)
			{
				if (cv.items[i].id == popup)
				{
					auto item = cv.items[i];
					auto* dropdown = Part(item.node, UI_DROPDOWN);
					if (!dropdown)
						continue;
					auto options = dropdown->properties.value("options", "");
					int total = 1 + int(std::count(options.begin(), options.end(), '|'));
					int rows = std::min({total, 10, std::max(1, int(box.h / std::max(1.f, item.box.h)) - 1)});
					int start = std::clamp(selectedOption - rows + 1, 0, total - rows);
					float y = item.box.y + item.box.h;
					if (y + rows * item.box.h > box.y + box.h)
						y = std::max(box.y, item.box.y - rows * item.box.h);
					item.clip = box;
					std::istringstream labels(options);
					std::string option;
					for (int j = 0; j < start + rows && std::getline(labels, option, '|'); ++j)
					{
						if (j < start)
							continue;
						item.box.y = y;
						y += item.box.h;
						item.style = {{"option", j}, {"content", option}, {"background", j == selectedOption ? "#4673ae" : "#202837"}};
						cv.items.push_back(item);
					}
				}
				else if (cv.items[i].id == hover)
				{
					auto item = cv.items[i];
					auto* tooltip = Part(item.node, UI_TOOLTIP);
					if (!tooltip || GameTime::GetElapsed() - hoverTime < tooltip->properties.value("delay", .4f))
						continue;
					item.box.y += item.box.h;
					item.clip = box;
					item.input = false;
					item.style = {{"option", -1}, {"content", tooltip->properties.value("content", "")}, {"background", "#202837"}};
					cv.items.push_back(item);
				}
			}
		}
		for (auto* child : node->children)
			self(self, child);
	};
	collect(collect, root);
	std::stable_sort(canvases.begin(), canvases.end(),
					 [](auto& a, auto& b)
					 {
						 auto order = [](const UI::Canvas& c)
						 {
							 return std::tuple(c.settings.value("mode", "") == "Overlay", c.settings.value("layer", 0),
											   c.settings.value("order", 0));
						 };
						 return order(a) < order(b);
					 });
	renderer.stats.elements = 0;
	for (auto& c : canvases)
		renderer.stats.elements += c.items.size();
	renderer.stats.layoutMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
void ModuleUI::Draw(int w, int h, Camera& camera)
{
	if (canvases.empty())
		return;
	Graphics::Viewport(0, 0, w, h, nullptr, false);
	for (auto& c : canvases)
		if (c.settings.value("mode", "") != "Texture")
			renderer.Draw(c, w, h, camera);
}
void ModuleUI::DrawTextures(Camera& camera)
{
	for (auto& c : canvases)
	{
		if (c.settings.value("mode", "") != "Texture")
			continue;
		auto* asset = CameraAsset::Find(c.settings.value("target", ""), RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset)
			continue;
		auto target = asset->NextImage();
		if (!target)
			continue;
		Graphics::BeginTarget(target);
		float clear[4] = {};
		Graphics::Viewport(0, 0, int(c.area.w), int(c.area.h), clear, true);
		renderer.Draw(c, int(c.area.w), int(c.area.h), camera);
		Graphics::EndTarget();
		asset->Publish(Graphics::FrameCount());
	}
}
UI::Element* ModuleUI::Lookup(const std::string& id)
{
	for (auto& c : canvases)
		for (auto& e : c.items)
			if (e.id == id)
				return &e;
	return nullptr;
}

void ModuleUI::Handle(const SDL_Event& event)
{
	if (gamepads && event.type == SDL_EVENT_GAMEPAD_ADDED && !controllers.contains(event.gdevice.which))
	{
		if (auto* device = SDL_OpenGamepad(event.gdevice.which))
			controllers.emplace(event.gdevice.which, device);
	}
	if (event.type == SDL_EVENT_GAMEPAD_REMOVED)
	{
		auto found = controllers.find(event.gdevice.which);
		if (found != controllers.end())
		{
			SDL_CloseGamepad(found->second);
			controllers.erase(found);
		}
	}
	if (GameTime::IsStopped() || (!app->game && !Scripts::gameFocused))
		return;
	if (event.type == SDL_EVENT_TEXT_INPUT && !focus.empty() && event.text.text)
		textInput += event.text.text;
	if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
		pad.insert(event.gbutton.button);
}
void ModuleUI::Fire(GameObject* node, const std::string& event, Json value)
{
	if (!node || events.size() > 1024)
		return;
	Json route = Json::array();
	for (auto* n = node; n; n = n->parent)
	{
		auto* c = Control(n);
		if (n == node)
		{
			if (event == "OnBind")
				c = Part(n, UI_LISTVIEW);
			else if (event == "OnBeginDrag" || event == "OnDrag" || event == "OnEndDrag")
				c = Part(n, UI_DRAGGABLE);
			else if (event == "OnDrop")
				c = Part(n, UI_DROPTARGET);
		}
		if (!c)
			continue;
		route.push_back({{"id", n->uuid}, {"token", c->uuid}, {"bindings", c->properties.value("events", Json::array())}});
	}
	if (!route.empty())
		events.push_back({{"event", event}, {"value", value}, {"source", node->uuid}, {"route", route}});
}
void ModuleUI::Input(uint8_t* keys, uint8_t* buttons, float& wheel, float x, float y)
{
	consumeMouse = consumeKeys = false;
	if (Scripts::syntheticInput)
	{
		auto& data = *Scripts::syntheticInput;
		textInput += data.value("text", "");
		if (data.contains("pad"))
			pad.insert(data.at("pad").get<int>());
		if (auto* item = Lookup(data.value("ui", "")))
		{
			x = item->box.x + item->box.w * .5f;
			y = item->box.y + item->box.h * .5f;
		}
	}
	auto text = std::exchange(textInput, {});
	auto gamepad = std::exchange(pad, {});
	std::vector<UI::Element*> targets;
	UI::Element* hit = nullptr;
	GameObject* scroll = nullptr;
	float hx = x, hy = y;
	for (auto& canvas : canvases)
	{
		if (!canvas.settings.value("receiveInput", true))
			continue;
		if (canvas.settings.value("modal", false))
		{
			targets.clear();
			hit = nullptr;
			scroll = nullptr;
			consumeKeys = consumeMouse = true;
		}
		float px = x, py = y;
		auto mode = canvas.settings.value("mode", "");
		auto& camera = CameraProperties::Instance()->gameView;
		LineSegment ray;
		if (mode == "Texture" || mode == "World")
		{
			auto& pointer = Part(canvas.root, UI_CANVAS)->pointerRay;
			if (pointer)
			{
				auto& p = *pointer;
				ray = LineSegment(float3(p[0], p[1], p[2]), float3(p[3], p[4], p[5]));
			}
			else
			{
				if (frameWidth < 1 || frameHeight < 1 || x < 0 || y < 0)
					continue;
				ray = camera.ScreenPointToRay({2 * x / frameWidth - 1, 1 - 2 * y / frameHeight});
			}
		}
		if (mode == "Texture")
		{
			auto direction = (ray.b - ray.a).Normalized();
			Scripts::RayQuery query{{ray.a.x, ray.a.y, ray.a.z}, {direction.x, direction.y, direction.z}, ray.Length(), -1, 0, 2, 1};
			const Scripts::RayResult* hits = nullptr;
			auto* root = SceneProperties::Instance()->root;
			if (Physics::Cast(root, query, &hits) < 1)
				continue;
			auto* surface = Part(Scripts::Find(root, hits[0].owner), UI_UISURFACE);
			if (!surface || surface->properties.value("canvas", "") != canvas.root->uuid)
				continue;
			px = hits[0].uv[0] * canvas.area.w;
			py = (1 - hits[0].uv[1]) * canvas.area.h;
		}
		if (mode == "World")
		{
			if (!canvas.root->GetComponent(TRANSFORM))
				continue;
			auto basis = UI::WorldMatrix(canvas, camera);
			if (fabsf(basis.Determinant3()) < 1.e-16f)
				continue;
			auto inverse = basis.Inverted();
			auto a = inverse.TransformPos(ray.a), b = inverse.TransformPos(ray.b);
			if (fabsf(b.z - a.z) < .00001f)
				continue;
			float t = -a.z / (b.z - a.z);
			if (t < 0 || t > 1 || (!canvas.settings.value("doubleSided", false) && a.z < 0))
				continue;
			auto local = a + (b - a) * t;
			px = canvas.area.w * .5f + local.x;
			py = canvas.area.h * .5f - local.y;
		}
		for (auto& item : canvas.items)
		{
			auto* c = Control(item.node);
			if (!item.input || !c || (dragging && item.id == pressed))
				continue;
			if (!item.style.contains("option") && c->properties.value("navigation", "") != "None")
				targets.push_back(&item);
			float radians = item.angle * DEGTORAD;
			float centerX = item.box.x + item.box.w * .5f, centerY = item.box.y + item.box.h * .5f;
			float localX = centerX + cosf(radians) * (px - centerX) - sinf(radians) * (py - centerY);
			float localY = centerY + sinf(radians) * (px - centerX) + cosf(radians) * (py - centerY);
			if (!item.box.Contains(localX, localY) || !item.clip.Contains(px, py))
				continue;
			hit = &item;
			hx = localX;
			hy = localY;
			if (c->type == UI_SCROLLVIEW)
				scroll = item.node;
		}
	}
	auto resolve = [&](const std::string& id) -> GameObject*
	{
		if (id.empty())
			return nullptr;
		for (auto c = canvases.rbegin(); c != canvases.rend(); ++c)
		{
			if (!c->settings.value("receiveInput", true))
				continue;
			for (auto& item : c->items)
				if (item.input && item.id == id && Control(item.node))
					return item.node;
			if (c->settings.value("modal", false))
				break;
		}
		return nullptr;
	};
	auto* hot = hit ? hit->node : nullptr;
	auto* current = resolve(focus);
	auto passesThrough = [](GameObject* node)
	{
		auto* canvas = Part(UI::CanvasOf(node), UI_CANVAS);
		return Control(node)->properties.value("passThrough", false) || (canvas && canvas->properties.value("passThrough", false));
	};
	if (hit && hit->style.contains("option"))
		selectedOption = hit->style.at("option");
	auto setFocus = [&](GameObject* node)
	{
		if (current == node)
			return;
		if (auto* previous = Part(current, UI_INPUTFIELD))
			Fire(current, "OnEndEdit", previous->properties.at("content"));
		editing.clear();
		popup.clear();
		Fire(current, "OnBlur");
		Fire(current, "OnDeselect");
		current = node;
		focus = node ? node->uuid : "";
		Fire(node, "OnFocus");
		Fire(node, "OnSelect");
		auto* window = NativeWindowProperties::Instance()->window;
		if (!window || Scripts::syntheticInput)
			return;
		if (Part(node, UI_INPUTFIELD))
			SDL_StartTextInput(window);
		else if (!app->editor)
			SDL_StopTextInput(window);
	};
	std::string id = hot ? hot->uuid : "";
	if (hover != id)
	{
		hoverTime = GameTime::GetElapsed();
		Fire(resolve(hover), "OnPointerExit");
		hover = id;
		Fire(hot, "OnPointerEnter");
	}
	if (scroll && wheel != 0)
	{
		auto& p = Part(scroll, UI_SCROLLVIEW)->properties;
		p["offset"] = std::max(0.f, p.value("offset", 0.f) - wheel * p.value("speed", 38.f));
		Fire(scroll, "OnScroll", wheel);
		wheel = 0;
	}
	if (buttons[1] == KEY_DOWN)
	{
		setFocus(hot);
		pressed = id;
		pressX = lastX = hx;
		pressY = lastY = hy;
		dragging = false;
		Fire(hot, "OnPointerDown");
	}
	auto* held = resolve(pressed);
	if (held && !passesThrough(held))
		consumeMouse = true;
	if (hot && !passesThrough(hot) && buttons[1])
		consumeMouse = true;
	auto change = [&](ComponentUI* bar, float fraction)
	{
		auto& p = bar->properties;
		float low = p.value("minimum", 0.f), high = p.value("maximum", 1.f);
		float value = std::lerp(low, high, std::clamp(fraction, 0.f, 1.f));
		float step = p.value("step", 0.f);
		if (step > 0)
			value = low + roundf((value - low) / step) * step;
		if (value != p.value("value", 0.f))
		{
			p["value"] = std::clamp(value, std::min(low, high), std::max(low, high));
			Fire(bar->owner, "OnValueChanged", p["value"]);
		}
	};
	if (held && buttons[1])
	{
		auto* c = Control(held);
		auto* e = Lookup(pressed);
		if (c->type == UI_SLIDER || c->type == UI_SCROLLBAR)
		{
			auto b = e->box;
			change(c, c->properties.value("direction", "") == "Vertical" ? 1 - (hy - b.y) / std::max(1.f, b.h)
																		 : (hx - b.x) / std::max(1.f, b.w));
		}
		if (Part(held, UI_DRAGGABLE) && (dragging || hypotf(hx - pressX, hy - pressY) > 3))
		{
			if (!dragging)
				Fire(held, "OnBeginDrag");
			dragging = true;
			auto& r = Part(held, UI_RECTTRANSFORM)->properties;
			r["x"] = r.value("x", 0.f) + (hx - lastX) / e->scale;
			r["y"] = r.value("y", 0.f) - (hy - lastY) / e->scale;
			Fire(held, "OnDrag");
			lastX = hx;
			lastY = hy;
		}
	}
	auto activate = [&](GameObject* n)
	{
		if (!n)
			return;
		auto* c = Control(n);
		auto& p = c->properties;
		if (c->type == UI_TOGGLE)
		{
			auto group = p.value("group", "");
			bool next = !p.value("checked", false);
			if (!group.empty())
			{
				auto* g = Part(Scripts::Find(SceneProperties::Instance()->root, group), UI_TOGGLEGROUP);
				if (!g || !g->properties.value("allowNone", false))
					next = true;
				for (auto& canvas : canvases)
					for (auto& item : canvas.items)
					{
						auto other = Part(item.node, UI_TOGGLE);
						if (other && other != c && other->properties.value("group", "") == group &&
							other->properties.value("checked", false))
						{
							other->properties["checked"] = false;
							Fire(item.node, "OnValueChanged", false);
						}
					}
			}
			p["checked"] = next;
			Fire(n, "OnValueChanged", next);
		}
		if (c->type == UI_DROPDOWN)
		{
			if (popup == n->uuid)
			{
				if (selectedOption >= 0 && selectedOption != p.value("index", 0))
				{
					p["index"] = selectedOption;
					Fire(n, "OnValueChanged", selectedOption);
				}
				popup.clear();
			}
			else
			{
				popup = n->uuid;
				selectedOption = p.value("index", 0);
			}
		}
		if (c->type == UI_TEXT)
		{
			for (auto& [rect, link] : c->links)
			{
				if (UI::Rect{rect[0], rect[1], rect[2], rect[3]}.Contains(hx, hy))
					Fire(n, "OnLink", link);
			}
		}
		Fire(n, "OnClick");
	};
	if (buttons[1] == KEY_UP)
	{
		Fire(held, "OnPointerUp");
		if (dragging)
		{
			Fire(held, "OnEndDrag");
			if (Part(hot, UI_DROPTARGET))
				Fire(hot, "OnDrop", pressed);
		}
		else if (hot && held == hot)
		{
			activate(hot);
			if (lastTarget == id && GameTime::GetElapsed() - lastClick < .35)
				Fire(hot, "OnDoubleClick");
			lastTarget = id;
			lastClick = GameTime::GetElapsed();
		}
		pressed.clear();
		dragging = false;
	}
	if (!buttons[1])
		pressed.clear();
	auto down = [&](int k, int code) { return keys[k] == KEY_DOWN || gamepad.contains(code); };
	bool prev = down(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP), next = down(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
	bool left = down(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT), right = down(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
	if (auto* dropdown = Part(current, UI_DROPDOWN); dropdown && popup == focus && (next || prev))
	{
		auto options = dropdown->properties.value("options", "");
		int count = 1 + int(std::count(options.begin(), options.end(), '|'));
		selectedOption = (selectedOption + (prev ? -1 : 1) + count) % count;
		next = prev = false;
		consumeKeys = true;
	}
	if ((left || right) && current && (Part(current, UI_SLIDER) || Part(current, UI_SCROLLBAR)))
	{
		auto* c = Control(current);
		auto& v = c->properties;
		float lo = v.value("minimum", 0.f);
		change(c, (v.value("value", 0.f) - lo) / std::max(.0001f, v.value("maximum", 1.f) - lo) + (left ? -.1f : .1f));
		left = right = false;
		consumeKeys = true;
	}
	if (current)
	{
		auto nav = Control(current)->properties.value("navigation", "");
		if (nav == "Vertical" || Part(current, UI_INPUTFIELD))
			left = right = false;
		if (nav == "Horizontal")
			prev = next = false;
	}
	if (!targets.empty() && (prev || next || left || right || keys[SDL_SCANCODE_TAB] == KEY_DOWN))
	{
		auto pos = std::find_if(targets.begin(), targets.end(), [&](auto* t) { return t->node == current; });
		int size = int(targets.size());
		bool back = prev || left || (keys[SDL_SCANCODE_TAB] && keys[SDL_SCANCODE_LSHIFT]);
		int i = pos == targets.end() ? 0 : (int(pos - targets.begin()) + (back ? -1 : 1) + size) % size;
		GameObject* dest = targets[i]->node;
		if (pos != targets.end() && (prev || next || left || right))
		{
			auto b = (*pos)->box;
			float best = std::numeric_limits<float>::max();
			for (auto* candidate : targets)
			{
				auto box = candidate->box;
				float dx = box.x - b.x + (box.w - b.w) * .5f;
				float dy = box.y - b.y + (box.h - b.h) * .5f;
				float forward = prev ? -dy : next ? dy : left ? -dx : dx;
				if (forward <= 0)
					continue;
				float distance = (dx * dx + dy * dy) / forward;
				if (distance < best)
				{
					best = distance;
					dest = candidate->node;
				}
			}
		}
		if (current && (prev || next || left || right) && Control(current)->properties.value("navigation", "") == "Explicit")
		{
			auto target = Control(current)->properties.value(prev ? "up" : next ? "down" : left ? "left" : "right", "");
			dest = resolve(target);
		}
		if (dest)
		{
			setFocus(dest);
			Fire(dest, "OnNavigate");
		}
		consumeKeys = true;
	}
	if (Part(current, UI_INPUTFIELD))
		EditText(current, keys, std::move(text));
	if (current && (down(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH) ||
					(!Part(current, UI_INPUTFIELD) && keys[SDL_SCANCODE_SPACE] == KEY_DOWN)))
	{
		Fire(current, "OnSubmit");
		if (Part(current, UI_INPUTFIELD))
			Fire(current, "OnEndEdit", Part(current, UI_INPUTFIELD)->properties["content"]);
		else
			activate(current);
		consumeKeys = true;
	}
	if (current && down(SDL_SCANCODE_ESCAPE, SDL_GAMEPAD_BUTTON_EAST))
	{
		Fire(current, "OnCancel");
		setFocus(nullptr);
		consumeKeys = true;
	}
}
Json ModuleUI::Command(GameObject* node, const std::string& key, const Json& data)
{
	auto* c = Part(node, UI::Type(key), true);
	if (!c)
		throw std::runtime_error("Missing UI component " + key);
	if (data.is_null())
		return c->properties;
	if (c->type == UI_CANVAS && data.contains("$ray"))
	{
		auto& ray = data.at("$ray");
		if (ray.is_null())
		{
			c->pointerRay.reset();
			return true;
		}
		auto p = ray.get<std::array<float, 6>>();
		const float3 direction(p[3] - p[0], p[4] - p[1], p[5] - p[2]);
		if (!std::isfinite(direction.LengthSq()) || direction.LengthSq() < 1e-12f)
			throw std::runtime_error("Expected a finite nonzero UI pointer ray.");
		c->pointerRay = p;
		return true;
	}
	if (data.contains("$capture"))
	{
		if (data.at("$capture").get<bool>())
			pressed = node->uuid;
		else if (pressed == node->uuid)
			pressed.clear();
		return true;
	}
	if (data.contains("$focus"))
	{
		focus = node->uuid;
		return true;
	}
	if (data.contains("$rect"))
	{
		if (auto* e = Lookup(node->uuid))
		{
			auto b = e->box;
			return Json::array({b.x, b.y, b.w, b.h});
		}
		return nullptr;
	}
	if (c->type == UI_CANVAS && data.value("mode", "") == "World" && !node->GetComponent(TRANSFORM))
		node->CreateComponent(TRANSFORM);
	styles.Override(*c, data);
	return true;
}

void ModuleUI::MatchTarget(int& w, int& h, float& x, float& y)
{
	auto* target = CameraProperties::Instance()->gameView.renderer;
	if (Scripts::syntheticInput || !target || w <= 0 || h <= 0 || target->size.x <= 0 || target->size.y <= 0)
		return;
	x *= target->size.x / w;
	y *= target->size.y / h;
	w = int(target->size.x);
	h = int(target->size.y);
}
void ModuleUI::ResetScene()
{
	styles.ResetPlayback();
	rootId.clear();
	focus.clear();
	hover.clear();
	pressed.clear();
	events.clear();
	canvases.clear();
	textInput.clear();
	pad.clear();
	dragging = false;
	lastClick = -1;
	popup.clear();
	lastTarget.clear();
	editing.clear();
	caret = selection = 0;
	consumeMouse = consumeKeys = false;
}

void ModuleUI::BindList(GameObject* node, UI::Rect rect, float scale)
{
	auto& p = Part(node, UI_LISTVIEW)->properties;
	auto* view = Part(node, UI_SCROLLVIEW);
	if (!view || rect.w <= 0 || rect.h <= 0)
		return;
	bool vertical = p.value("direction", "Vertical") != "Horizontal";
	float w = std::max(1.f, p.value("cellWidth", 120.f));
	float h = std::max(1.f, p.value("cellHeight", 40.f));
	int lanes = std::clamp(p.value("columns", 1), 1, 256);
	int count = std::clamp(p.value("count", 0), 0, 10000000);
	float stride = vertical ? h : w, visible = (vertical ? rect.h : rect.w) / scale;
	float maximum = std::max(0.f, ((count + lanes - 1) / lanes) * stride - visible);
	float offset = std::clamp(view->properties.value("offset", 0.f), 0.f, maximum);
	view->properties["offset"] = offset;
	view->properties["direction"] = vertical ? "Vertical" : "Horizontal";
	int start = std::min(count, int(offset / stride) * lanes);
	int total = std::min({count - start, (int(std::min(4096.f, ceilf(visible / stride))) + 1) * lanes, 4096});
	auto prefab = p.value("prefab", "");
	std::vector<GameObject*> pool;
	for (auto* child : node->children)
	{
		auto* t = Part(child, UI_RECTTRANSFORM, true);
		if (!t || t->pooledIndex < 0)
			continue;
		child->active = false;
		if (t->pooledTemplate == prefab)
			pool.push_back(child);
	}
	Json rows;
	if (!prefab.empty() && pool.size() < total)
	{
		try
		{
			rows = Prefabs::Load(prefab);
			Prefabs::StripLinks(rows);
			for (auto& row : rows)
				for (auto& part : row.at("Components"))
				{
					int type = part.at("Type");
					if (!UI::IsType(type) || type == UI_CANVAS || type == UI_LISTVIEW)
						return;
				}
		}
		catch (const std::exception&)
		{
			return;
		}
	}
	for (int i = 0; i < total; ++i)
	{
		GameObject* item = nullptr;
		if (i < pool.size())
			item = pool[i];
		else if (prefab.empty())
			item = UI::Create(node, "Text");
		else
		{
			auto instance = SceneFormat::Instantiate(rows, true);
			node->AddChildren(instance.get());
			item = instance.release();
		}
		if (i >= pool.size())
			Scripts::RegisterUI(item);
		item->active = true;
		int index = start + i;
		auto* t = UI::Attach(item, UI_RECTTRANSFORM);
		if (t->pooledIndex != index)
		{
			t->pooledIndex = index;
			t->pooledTemplate = prefab;
			if (prefab.empty())
				Part(item, UI_TEXT, true)->properties["content"] = std::to_string(index + 1);
			Fire(node, "OnBind", {{"index", index}, {"item", item->uuid}});
		}
		auto& r = t->properties;
		r["minX"] = r["maxX"] = r["pivotX"] = 0.f;
		r["minY"] = r["maxY"] = r["pivotY"] = 1.f;
		r["width"] = w;
		r["height"] = h;
		r["x"] = (vertical ? index % lanes : index / lanes) * w;
		r["y"] = -(vertical ? index / lanes : index % lanes) * h;
	}
}

void ModuleUI::EditText(GameObject* node, uint8_t* keys, std::string text)
{
	auto& p = Part(node, UI_INPUTFIELD)->properties;
	auto value = p.value("content", "");
	consumeKeys = true;
	if (editing != node->uuid)
	{
		editing = node->uuid;
		caret = selection = value.size();
	}
	auto trim = [&](size_t& pos)
	{
		pos = std::min(pos, value.size());
		while (pos && pos < value.size() && (value[pos] & 0xc0) == 0x80)
			--pos;
	};
	trim(caret);
	trim(selection);
	bool ctrl = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
	bool shift = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
	auto down = [&](SDL_Scancode code) { return keys[code] == KEY_DOWN; };
	auto next = [&](size_t pos)
	{
		if (pos < value.size())
			++pos;
		while (pos < value.size() && (value[pos] & 0xc0) == 0x80)
			++pos;
		return pos;
	};
	auto previous = [&](size_t pos)
	{
		if (pos)
			--pos;
		trim(pos);
		return pos;
	};
	if (down(SDL_SCANCODE_HOME) || down(SDL_SCANCODE_END) || down(SDL_SCANCODE_LEFT) || down(SDL_SCANCODE_RIGHT))
	{
		if (down(SDL_SCANCODE_HOME))
			caret = 0;
		if (down(SDL_SCANCODE_END))
			caret = value.size();
		if (down(SDL_SCANCODE_LEFT))
			caret = previous(caret);
		if (down(SDL_SCANCODE_RIGHT))
			caret = next(caret);
		if (!shift)
			selection = caret;
	}
	if (ctrl && down(SDL_SCANCODE_A))
	{
		caret = value.size();
		selection = 0;
	}
	bool cut = ctrl && down(SDL_SCANCODE_X);
	if (ctrl && !Scripts::syntheticInput)
	{
		if ((cut || down(SDL_SCANCODE_C)) && !p.value("password", false))
		{
			auto start = std::min(caret, selection);
			SDL_SetClipboardText(value.substr(start, std::max(caret, selection) - start).c_str());
		}
		if (down(SDL_SCANCODE_V))
		{
			if (auto* raw = SDL_GetClipboardText())
			{
				text += raw;
				SDL_free(raw);
			}
		}
	}
	bool integer = p.value("validation", "") == "Integer";
	std::erase_if(text, [&](unsigned char c) { return c < 32 || (integer && !isdigit(c)); });
	if (caret == selection)
	{
		if (down(SDL_SCANCODE_BACKSPACE))
			selection = previous(caret);
		if (down(SDL_SCANCODE_DELETE))
			selection = next(caret);
	}
	if (cut || !text.empty() || down(SDL_SCANCODE_BACKSPACE) || down(SDL_SCANCODE_DELETE))
	{
		auto start = std::min(caret, selection);
		value.erase(start, std::max(caret, selection) - start);
		size_t length = SDL_utf8strlen(value.c_str());
		auto limit = size_t(std::max(0, p.value("limit", 256)));
		size_t bytes = 0;
		while (bytes < text.size() && length < limit)
		{
			++bytes;
			while (bytes < text.size() && (text[bytes] & 0xc0) == 0x80)
				++bytes;
			++length;
		}
		value.insert(start, text, 0, bytes);
		caret = selection = start + bytes;
	}
	if (value != p.value("content", ""))
	{
		p["content"] = value;
		Fire(node, "OnTextChanged", value);
		Fire(node, "OnValueChanged", value);
	}
}
void ModuleUI::PreviewPrefab(GameObject* root, int width, int height)
{
	canvases.clear();
	UI::Rect box{0, 0, float(width), float(height)};
	auto& cv = canvases.emplace_back(UI::Canvas{root, box, UI::Defaults(UI_CANVAS), false});
	std::vector<std::string> sources{PlayerAPI::GetSettings().uiTheme};
	Layout(cv, root, box, box, 1, 1, false, sources, 0);
}
void ModuleUI::DrawPreview(GameObject* root, int width, int height, Camera& camera, bool spatialOnly)
{
	ModuleUI preview(app);
	preview.previewOnly = true;
	preview.styles = styles;
	preview.Frame(root, width, height, camera);
	Graphics::Viewport(0, 0, width, height, nullptr, false);
	for (auto& canvas : preview.canvases)
	{
		auto mode = canvas.settings.value("mode", "");
		if (mode == "Texture" || (spatialOnly && mode != "World"))
			continue;
		renderer.Draw(canvas, width, height, camera);
	}
	preview.clay.Reset();
	preview.renderer.Shutdown();
}
