#include "ModuleAudio.h"
#include "ModuleUI.h"
#include "Application.h"
#include "GameObject.h"
#include "CameraAsset.h"
#include "Prefabs.h"
#include "Physics.h"
#include "RenderPipeline.h"
#include "SceneFormat.h"
#include "ComponentCamera.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "ModuleCamera3D.h"
#include "ScriptRuntime.h"
#include "GameTime.h"
#include "Material.h"
#include "MeshQueries.h"
#include "PlayerAPI.h"
#include "NativeWindow/NativeWindowProperties.h"
#include <chrono>
#include <sstream>

using UI::Json;
using UI::Part;

ModuleUI::ModuleUI(Application* application) : Module(application, true)
{
	name = "UI";
}
bool ModuleUI::Init()
{
	gamepads = !app->Offscreen() && SDL_InitSubSystem(SDL_INIT_GAMEPAD);
	return true;
}
bool ModuleUI::CleanUp()
{
	for (std::pair<const unsigned int, SDL_Gamepad*> idEntry : controllers)
	{
		SDL_Gamepad*& gamepad = idEntry.second;
		SDL_CloseGamepad(gamepad);
	}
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
	if (ComponentUI* c = Part(n, UI_CANVAS); c && c->properties.value("mode", "") == "Overlay")
		return true;
	for (GameObject* child : n->children)
		if (HasOverlay(child))
			return true;
	return false;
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
	if (ComponentUI* text = Part(node, UI_TEXT); text && !text->links.empty())
		return text;
	for (CO_TYPE type :
		{UI_INPUTFIELD, UI_DROPDOWN, UI_SLIDER, UI_SCROLLBAR, UI_TOGGLE, UI_BUTTON, UI_DRAGGABLE, UI_DROPTARGET, UI_SCROLLVIEW, UI_TOOLTIP})
		if (ComponentUI* c = Part(node, type))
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
static bool Arranged(GameObject* node)
{
	ComponentUI* element = Part(node, UI_LAYOUTELEMENT);
	return !element || !element->properties.value("ignore", false);
}
static bool Shown(GameObject* node)
{
	ComponentUI* rect = Part(node, UI_RECTTRANSFORM);
	return node->active && rect && rect->properties.value("visible", true) && !Part(node, UI_CANVAS, true);
}
static ComponentUI* LayoutOf(GameObject* node)
{
	ComponentUI* group = Part(node, UI_LAYOUTGROUP);
	return group ? group : Part(node, UI_GRIDLAYOUTGROUP);
}
std::vector<UI::Cell> ModuleUI::ArrangeChildren(
	UI::Canvas& canvas, GameObject* node, UI::Rect rect, float scale, std::vector<std::string>& sources)
{
	std::vector<UI::Cell> cells;
	ComponentUI* layout = LayoutOf(node);
	if (!layout)
	{
		return cells;
	}
	for (GameObject* child : node->children)
	{
		if (!Shown(child) || !Arranged(child))
		{
			continue;
		}
		nlohmann::ordered_json settings = Part(child, UI_RECTTRANSFORM)->properties;
		sources.push_back(settings.value("style", ""));
		const nlohmann::ordered_json styled = styles.Resolve(child, sources, int(canvas.area.w), "normal");
		sources.pop_back();
		for (const char* key : {"width", "height"})
		{
			if (styled.contains(key))
			{
				settings[key] = styled[key];
			}
		}
		UI::Cell cell{Anchored(rect, settings, scale)};
		if (ComponentUI* element = Part(child, UI_LAYOUTELEMENT))
		{
			nlohmann::ordered_json& p = element->properties;
			cell.growX = p.value("growWidth", false);
			cell.growY = p.value("growHeight", false);
			cell.minW = p.value("minWidth", 0.f) * scale;
			cell.minH = p.value("minHeight", 0.f) * scale;
			cell.maxW = p.value("maxWidth", 0.f) * scale;
			cell.maxH = p.value("maxHeight", 0.f) * scale;
		}
		cells.push_back(cell);
	}
	nlohmann::ordered_json settings = layout->properties;
	if (!canvas.items.empty() && canvas.items.back().node == node)
	{
		for (const char* key : {"padding", "spacing"})
		{
			if (canvas.items.back().style.contains(key))
			{
				settings[key] = canvas.items.back().style[key];
			}
		}
	}
	clay.ArrangeGroup(node->uuid, rect, settings, scale, cells);
	return cells;
}
const char* ModuleUI::ControlState(GameObject* node, const ComponentUI& control) const
{
	if (!control.properties.value("interactable", true))
	{
		return "disabled";
	}
	if (pressed == node->uuid)
	{
		return "pressed";
	}
	if (hover == node->uuid)
	{
		return "hover";
	}
	if (focus == node->uuid)
	{
		return "focused";
	}
	return control.properties.value("checked", false) ? "selected" : "normal";
}
Json ModuleUI::ResolveStyle(UI::Canvas& canvas, GameObject* node, const std::string& state, const std::vector<std::string>& sources)
{
	nlohmann::ordered_json style = styles.Resolve(node, sources, int(canvas.area.w), state);
	ComponentUI* control = Control(node);
	if (!control)
	{
		styles.Animate(node, style, state, 0);
		return style;
	}
	for (const char* key : {"soundClick", "soundHover", "soundSelect", "soundChange", "soundSubmit"})
	{
		std::string cue = control->properties.value(key, "");
		if (cue.empty() && !control->overrides.contains(key))
			cue = style.value(key, "");
		control->sounds[key] = cue;
	}
	const std::string tint = control->properties.value(state, "");
	if (!style.contains("background") && !tint.empty())
	{
		style["background"] = tint;
	}
	ComponentUI* base = Part(node, UI_IMAGE);
	if (!base)
	{
		base = Part(node, UI_SHAPE);
	}
	// Fades between states need a color to start from.
	if (!style.contains("background") && base)
	{
		const std::string color = base->properties.value("color", "");
		const char* fallback = base->properties.value("texture", "").empty() ? "#314962" : "#ffffff";
		style["background"] = color.empty() ? fallback : color;
	}
	styles.Animate(node, style, state, control->properties.value("fade", 0.f));
	return style;
}
void ModuleUI::FitContent(GameObject* node, const Json& style, float scale, UI::Rect& box)
{
	ComponentUI* fitter = Part(node, UI_CONTENTSIZEFITTER);
	ComponentUI* text = Part(node, UI_TEXT);
	if (fitter && text)
	{
		const bool horizontal = fitter->properties.value("horizontal", true);
		nlohmann::ordered_json settings = text->properties;
		if (style.contains("fontSize"))
		{
			settings["fontSize"] = style["fontSize"];
		}
		const bool wraps = !horizontal && settings.value("wrap", true);
		const float2 size = renderer.Measure(settings, scale, wraps ? box.w : 0);
		if (horizontal)
		{
			box.w = size.x;
		}
		if (fitter->properties.value("vertical", true))
		{
			box.h = size.y;
		}
	}
	if (ComponentUI* aspect = Part(node, UI_ASPECTRATIOFITTER))
	{
		const float ratio = std::max(.001f, aspect->properties.value("ratio", 1.f));
		if (aspect->properties.value("fitWidth", true))
		{
			box.h = box.w / ratio;
		}
		else
		{
			box.w = box.h * ratio;
		}
	}
}
// Shows the text of an Input Field with its caret or selection.
void ModuleUI::DescribeField(GameObject* node, Json& style) const
{
	nlohmann::ordered_json& field = Part(node, UI_INPUTFIELD)->properties;
	const std::string content = field.value("content", "");
	const bool password = field.value("password", false);
	std::string value = content;
	if (password)
	{
		value.assign(SDL_utf8strlen(content.c_str()), '*');
	}
	if (editing == node->uuid && focus == editing)
	{
		size_t start = std::min(caret, selection), end = std::max(caret, selection);
		if (password)
		{
			start = SDL_utf8strnlen(content.c_str(), std::min(start, content.size()));
			end = SDL_utf8strnlen(content.c_str(), std::min(end, content.size()));
		}
		if (start != end && end <= value.size())
		{
			value.insert(end, "]");
			value.insert(start, "[");
		}
		else if (start <= value.size() && fmod(GameTime::GetElapsed(), 1.) < .6)
		{
			value.insert(start, "|");
		}
	}
	style["content"] = value.empty() ? field.value("placeholder", "") : value;
	style["literal"] = true;
}
// The Fill and Handle children of a bar follow its value.
static void FollowValue(GameObject* bar, GameObject* part, float scale, UI::Rect& box)
{
	const bool handle = part->name == "Handle";
	if (!handle && part->name != "Fill")
	{
		return;
	}
	for (CO_TYPE type : {UI_SLIDER, UI_PROGRESSBAR, UI_SCROLLBAR})
	{
		ComponentUI* component = Part(bar, type);
		if (!component)
		{
			continue;
		}
		nlohmann::ordered_json& p = component->properties;
		const float low = p.value("minimum", 0.f), high = p.value("maximum", 1.f);
		const float fraction = std::clamp((p.value("value", 0.f) - low) / std::max(.00001f, high - low), 0.f, 1.f);
		const float size = 12 * scale;
		if (p.value("direction", "") == "Vertical")
		{
			box.y += box.h * (1 - fraction) - (handle ? size * .5f : 0);
			box.h = handle ? size : box.h * fraction;
		}
		else if (handle)
		{
			box.x += box.w * fraction - size * .5f;
			box.w = size;
		}
		else
		{
			box.w *= fraction;
		}
	}
}
// False when the target is behind the camera.
static bool FollowTarget(
	const UI::Canvas& canvas, const ComponentUI& anchor, const Json& rect, float scale, UI::Rect& box, int width, int height)
{
	GameObject* target = Scripts::Find(SceneProperties::Instance()->root, anchor.properties.value("target", ""));
	ComponentTransform* transform = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	if (!transform)
	{
		return true;
	}
	const Camera& camera = CameraProperties::Instance()->gameView;
	const CameraMapping view = camera.Mapping(width, height);
	const float4x4 world = transform->GetWorldMatrix().Transposed();
	float3 position = RenderPipeline::For(camera.Pipeline()).VisualWorld(camera, view, target, world).TranslatePart();
	position.y += anchor.properties.value("offset", 0.f);
	const float4 projected = view.lens.ViewProjMatrix().Mul(float4(position, 1));
	if (projected.w <= .0001f)
	{
		return false;
	}
	const float x = .5f + .5f * projected.x / projected.w, y = .5f - .5f * projected.y / projected.w;
	UI::Rect area = canvas.area;
	if (canvas.settings.value("mode", "Overlay") == "Overlay")
		area = {float(view.content.x), float(view.content.y), float(view.content.width), float(view.content.height)};
	box.x = area.x + area.w * x - box.w * .5f + rect.value("x", 0.f) * scale;
	box.y = area.y + area.h * y - box.h * .5f - rect.value("y", 0.f) * scale;
	return true;
}
void ModuleUI::Layout(UI::Canvas& canvas, GameObject* node, UI::Rect rect, UI::Rect clip, float scale, float alpha, bool input,
	std::vector<std::string>& sources, float angle)
{
	if (ComponentUI* group = Part(node, UI_CANVASGROUP))
	{
		nlohmann::ordered_json& p = group->properties;
		if (p.value("modal", false))
		{
			canvas.settings["modal"] = true;
			for (UI::Element& item : canvas.items)
			{
				if (item.node != node)
				{
					item.input = false;
				}
			}
		}
		alpha *= p.value("opacity", 1.f);
		input = input && p.value("interactable", true) && p.value("blocksInput", true);
	}
	if (ComponentUI* mask = Part(node, UI_RECTMASK))
	{
		const float padding = mask->properties.value("padding", 0.f) * scale;
		clip = clip.Intersect({rect.x + padding, rect.y + padding, rect.w - 2 * padding, rect.h - 2 * padding});
	}
	if (ComponentUI* safe = Part(node, UI_SAFEAREA))
	{
		nlohmann::ordered_json& p = safe->properties;
		const float x = p.value("left", 0.f) * scale, y = p.value("top", 0.f) * scale;
		rect = {rect.x + x, rect.y + y, rect.w - x - p.value("right", 0.f) * scale, rect.h - y - p.value("bottom", 0.f) * scale};
	}
	if (!previewOnly && Part(node, UI_LISTVIEW) && !GameTime::IsStopped())
	{
		BindList(node, rect, scale);
	}
	const std::vector<UI::Cell> cells = ArrangeChildren(canvas, node, rect, scale, sources);
	size_t index = 0;
	for (GameObject* child : node->children)
	{
		if (!Shown(child))
		{
			continue;
		}
		nlohmann::ordered_json p = Part(child, UI_RECTTRANSFORM)->properties;
		const bool driven = LayoutOf(node) && Arranged(child);
		ComponentUI* control = Control(child);
		const std::string state = control ? ControlState(child, *control) : "";
		sources.push_back(p.value("style", ""));
		nlohmann::ordered_json style = ResolveStyle(canvas, child, state, sources);
		for (const char* key : {"width", "height", "x", "y", "rotation"})
		{
			if (style.contains(key))
			{
				p[key] = style[key];
			}
		}
		if (style.contains("scale"))
		{
			p["scaleX"] = p["scaleY"] = style["scale"];
		}
		UI::Rect box = driven ? cells.at(index++).rect : Anchored(rect, p, scale);
		FitContent(child, style, scale, box);
		if (ComponentUI* scroll = Part(node, UI_SCROLLVIEW))
		{
			const float offset = scale * scroll->properties.value("offset", 0.f);
			const bool vertical = scroll->properties.value("direction", "") == "Vertical";
			if (vertical)
			{
				box.y -= offset;
			}
			else
			{
				box.x -= offset;
			}
		}
		if (child->name == "Label" && Part(node, UI_INPUTFIELD))
		{
			DescribeField(node, style);
		}
		if (ComponentUI* dropdown = Part(node, UI_DROPDOWN); dropdown && child->name == "Label")
		{
			style["content"] = Option(dropdown->properties);
		}
		FollowValue(node, child, scale, box);
		ComponentUI* anchor = Part(child, UI_WORLDANCHOR);
		ComponentUI* toggle = child->name == "Checkmark" ? Part(node, UI_TOGGLE) : nullptr;
		const bool visible = !anchor || FollowTarget(canvas, *anchor, p, scale, box, frameWidth, frameHeight);
		if (visible && (!toggle || toggle->properties.value("checked", false)))
		{
			if (canvas.settings.value("pixelPerfect", false))
			{
				box = {roundf(box.x), roundf(box.y), roundf(box.w), roundf(box.h)};
			}
			const float childAngle = angle + p.value("rotation", 0.f);
			const float opacity = alpha * style.value("opacity", 1.f);
			canvas.items.push_back(
				{child, box, clip, scale, opacity, childAngle, style, state, input && state != "disabled", driven, child->uuid});
			Layout(canvas, child, box, clip, scale, opacity, input, sources, childAngle);
		}
		sources.pop_back();
	}
}
UI::Rect ModuleUI::CanvasArea(GameObject* root, const Json& settings, Camera& camera) const
{
	const std::string mode = settings.value("mode", "Overlay");
	if (mode == "Camera")
	{
		GameObject* target = Scripts::Find(root, settings.value("camera", ""));
		ComponentCamera* view = target ? target->GetComponent<ComponentCamera>(CAMERA) : nullptr;
		const CameraRect area = (view ? view->camera : camera).Mapping(frameWidth, frameHeight).content;
		return {float(area.x), float(area.y), float(area.width), float(area.height)};
	}
	if (mode == "Texture")
	{
		if (CameraAsset* asset = CameraAsset::Find(settings.value("target", ""), RESOURCE_TYPE::RENDER_TEXTURE))
		{
			const nlohmann::ordered_json& data = asset->Settings();
			return {0, 0, data.value("width", 1024.f), data.value("height", 1024.f)};
		}
	}
	if (mode == "World" || mode == "Texture")
	{
		return {0, 0, std::clamp(settings.value("width", 1920.f), 1.f, 16384.f), std::clamp(settings.value("height", 1080.f), 1.f, 16384.f)};
	}
	return {0, 0, float(frameWidth), float(frameHeight)};
}
static float CanvasScale(GameObject* node, const UI::Rect& area)
{
	float scale = 1;
	if (ComponentUI* scaler = Part(node, UI_CANVASSCALER))
	{
		nlohmann::ordered_json& p = scaler->properties;
		const std::string method = p.value("scaling", "Screen");
		if (method == "Screen")
		{
			const float x = area.w / std::max(1.f, p.value("referenceWidth", 1920.f));
			const float y = area.h / std::max(1.f, p.value("referenceHeight", 1080.f));
			scale = expf(std::lerp(logf(x), logf(y), std::clamp(p.value("match", .5f), 0.f, 1.f)));
		}
		if (method == "Physical")
		{
			SDL_Window* window = NativeWindowProperties::Instance()->window;
			const float dpi = window ? SDL_GetWindowDisplayScale(window) * 96 : 96.f;
			scale = dpi / std::max(1.f, p.value("dpi", 96.f));
		}
		scale *= p.value("factor", 1.f);
	}
	return std::clamp(scale * PlayerAPI::GetSettings().uiScale, .001f, 100.f);
}
void ModuleUI::AddDropdown(UI::Canvas& canvas, UI::Element item) const
{
	ComponentUI* dropdown = Part(item.node, UI_DROPDOWN);
	if (!dropdown)
	{
		return;
	}
	const UI::Rect& area = canvas.area;
	const std::string options = dropdown->properties.value("options", "");
	const int total = 1 + int(std::count(options.begin(), options.end(), '|'));
	const int rows = std::min({total, 10, std::max(1, int(area.h / std::max(1.f, item.box.h)) - 1)});
	const int start = std::clamp(selectedOption - rows + 1, 0, total - rows);
	float y = item.box.y + item.box.h;
	if (y + rows * item.box.h > area.y + area.h)
	{
		y = std::max(area.y, item.box.y - rows * item.box.h);
	}
	item.clip = area;
	std::istringstream labels(options);
	std::string option;
	for (int i = 0; i < start + rows && std::getline(labels, option, '|'); ++i)
	{
		if (i < start)
		{
			continue;
		}
		item.box.y = y;
		y += item.box.h;
		item.style = {{"option", i}, {"content", option}, {"background", i == selectedOption ? "#4673ae" : "#202837"}};
		canvas.items.push_back(item);
	}
}
void ModuleUI::AddTooltip(UI::Canvas& canvas, UI::Element item) const
{
	ComponentUI* tooltip = Part(item.node, UI_TOOLTIP);
	if (!tooltip || GameTime::GetElapsed() - hoverTime < tooltip->properties.value("delay", .4f))
	{
		return;
	}
	item.box.y += item.box.h;
	item.clip = canvas.area;
	item.input = false;
	item.style = {{"option", -1}, {"content", tooltip->properties.value("content", "")}, {"background", "#202837"}};
	canvas.items.push_back(item);
}
void ModuleUI::CollectCanvases(GameObject* root, GameObject* node, Camera& camera)
{
	if (!node->active)
	{
		return;
	}
	if (ComponentUI* component = Part(node, UI_CANVAS, true))
	{
		if (!component->active)
		{
			return;
		}
		const GameConfig& config = PlayerAPI::GetSettings();
		nlohmann::ordered_json& settings = component->properties;
		UI::Rect area = CanvasArea(root, settings, camera);
		const float scale = CanvasScale(node, area);
		if (ComponentUI* rect = Part(node, UI_RECTTRANSFORM); rect && UI::CanvasOf(node->parent))
		{
			UI::Element* parent = Lookup(node->parent->uuid);
			area = Anchored(parent ? parent->box : area, rect->properties, parent ? parent->scale : scale);
		}
		const std::string backend = settings.value("backend", "Project");
		UI::Canvas& canvas =
			canvases.emplace_back(UI::Canvas{node, area, settings, (backend == "Project" ? config.uiBackend : backend) == "CPU"});
		canvas.scale = scale;
		if (settings.value("mode", "") == "World" && node->GetComponent(TRANSFORM))
		{
			canvas.distance = camera.frustum.pos.Distance(UI::WorldMatrix(canvas, camera).TranslatePart());
		}
		std::vector<std::string> sources{config.uiTheme, settings.value("style", "")};
		Layout(canvas, node, area, area, scale, 1, settings.value("receiveInput", true), sources, 0);
		const size_t count = canvas.items.size();
		for (size_t i = 0; i < count; ++i)
		{
			if (canvas.items[i].id == popup)
			{
				AddDropdown(canvas, canvas.items[i]);
			}
			else if (canvas.items[i].id == hover)
			{
				AddTooltip(canvas, canvas.items[i]);
			}
		}
	}
	for (GameObject* child : node->children)
	{
		CollectCanvases(root, child, camera);
	}
}
void ModuleUI::Frame(GameObject* root, int w, int h, Camera& camera)
{
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	canvases.clear();
	if (!root || w <= 0 || h <= 0)
	{
		return;
	}
	if (rootId != root->uuid || generation != app->scene->generation)
	{
		ResetScene();
		rootId = root->uuid;
		generation = app->scene->generation;
	}
	clay.Begin();
	frameWidth = w;
	frameHeight = h;
	CollectCanvases(root, root, camera);
	// Later canvases draw over earlier ones and take their input.
	std::ranges::stable_sort(canvases, {}, [](const UI::Canvas& canvas)
	{
		const nlohmann::ordered_json& p = canvas.settings;
		return std::tuple(p.value("mode", "") == "Overlay", p.value("layer", 0), p.value("order", 0), -canvas.distance);
	});
	renderer.stats.elements = 0;
	for (UI::Canvas& canvas : canvases)
	{
		renderer.stats.elements += canvas.items.size();
	}
	renderer.stats.layoutMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
static void DrawCanvas(UI::Renderer& renderer, UI::Canvas& canvas, int width, int height, Camera& camera)
{
	if (canvas.settings.value("mode", "") != "World")
	{
		renderer.Draw(canvas, width, height, camera);
		return;
	}
	Camera presented;
	const CameraRect area = camera.Presented(presented, width, height);
	Graphics::Viewport(area.x, area.y, area.width, area.height, nullptr, false);
	renderer.Draw(canvas, area.width, area.height, presented);
	Graphics::Viewport(0, 0, width, height, nullptr, false);
}

void ModuleUI::Draw(int w, int h, Camera& camera)
{
	if (canvases.empty())
		return;
	Graphics::Viewport(0, 0, w, h, nullptr, false);
	for (UI::Canvas& c : canvases)
		if (c.settings.value("mode", "") != "Texture")
			DrawCanvas(renderer, c, w, h, camera);
}
UI::Element* ModuleUI::Lookup(const std::string& id)
{
	for (UI::Canvas& c : canvases)
		for (UI::Element& e : c.items)
			if (e.id == id)
				return &e;
	return nullptr;
}

void ModuleUI::Handle(const SDL_Event& event)
{
	if (gamepads && event.type == SDL_EVENT_GAMEPAD_ADDED && !controllers.contains(event.gdevice.which))
	{
		if (SDL_Gamepad* device = SDL_OpenGamepad(event.gdevice.which))
			controllers.emplace(event.gdevice.which, device);
	}
	if (event.type == SDL_EVENT_GAMEPAD_REMOVED)
	{
		std::map<unsigned int, SDL_Gamepad*>::iterator found = controllers.find(event.gdevice.which);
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
// What the control does after these events, unless a script handles them first.
static bool HasAction(const std::string& event)
{
	return event == "OnPointerDown" || event == "OnClick" || event == "OnScroll" || event == "OnSubmit" || event == "OnCancel";
}
void ModuleUI::Fire(GameObject* node, const std::string& event, Json value)
{
	if (!node || events.size() > 1024)
		return;
	if (ComponentUI* control = Control(node); control && !GameTime::IsStopped())
	{
		if (event == "OnSelect")
			app->audio->Cue(control->sounds.value("soundSelect", ""), "UI");
		if (event == "OnPointerEnter")
			app->audio->Cue(control->sounds.value("soundHover", ""), "UI");
		if (event == "OnValueChanged")
			app->audio->Cue(control->sounds.value("soundChange", ""), "UI");
	}
	Json route = Json::array();
	for (GameObject* n = node; n; n = n->parent)
	{
		ComponentUI* c = Control(n);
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
		events.push_back({{"event", event}, {"value", value}, {"source", node->uuid}, {"route", route}, {"action", HasAction(event)}});
}
// The center of an element on the screen, or nothing when it is behind the camera.
std::optional<float2> ModuleUI::ScreenPosition(const std::string& id) const
{
	Camera camera;
	const CameraRect area = CameraProperties::Instance()->gameView.Presented(camera, frameWidth, frameHeight);
	for (const UI::Canvas& canvas : canvases)
	{
		const std::vector<UI::Element>::const_iterator item = std::ranges::find(canvas.items, id, &UI::Element::id);
		if (item == canvas.items.end())
		{
			continue;
		}
		const float x = item->box.x + item->box.w * .5f, y = item->box.y + item->box.h * .5f;
		if (canvas.settings.value("mode", "") != "World" || !canvas.root->GetComponent(TRANSFORM))
		{
			return float2(x, y);
		}
		const float3 world = UI::WorldMatrix(canvas, camera).TransformPos(x - canvas.area.w * .5f, canvas.area.h * .5f - y, 0);
		const float4 projected = camera.frustum.ViewProjMatrix().Mul(float4(world, 1));
		if (projected.w <= .0001f)
		{
			return {};
		}
		return float2(
			area.x + area.width * (.5f + .5f * projected.x / projected.w), area.y + area.height * (.5f - .5f * projected.y / projected.w));
	}
	return {};
}
// The pointer in the space of a canvas, or nothing when it does not reach the canvas.
std::optional<float2> ModuleUI::PointerOn(const UI::Canvas& canvas, float x, float y) const
{
	const std::string mode = canvas.settings.value("mode", "");
	if (mode != "Texture" && mode != "World")
	{
		return float2(x, y);
	}
	Camera camera;
	CameraRect area = CameraProperties::Instance()->gameView.Presented(camera, frameWidth, frameHeight);
	LineSegment ray;
	if (const std::optional<std::array<float, 6>>& pointer = Part(canvas.root, UI_CANVAS)->pointerRay)
	{
		const std::array<float, 6>& p = *pointer;
		ray = LineSegment(float3(p[0], p[1], p[2]), float3(p[3], p[4], p[5]));
	}
	else
	{
		x -= area.x;
		y -= area.y;
		if (frameWidth < 1 || frameHeight < 1 || x < 0 || y < 0 || x >= area.width || y >= area.height)
		{
			return {};
		}
		ray = camera.ScreenPointToRay({2 * x / area.width - 1, 1 - 2 * y / area.height});
	}
	return mode == "Texture" ? PointerOnSurface(canvas, ray) : PointerInWorld(canvas, ray, camera);
}

std::optional<float2> ModuleUI::PointerOnSurface(const UI::Canvas& canvas, const LineSegment& ray) const
{
	const float3 direction = (ray.b - ray.a).Normalized();
	const Scripts::RayQuery query{{ray.a.x, ray.a.y, ray.a.z}, {direction.x, direction.y, direction.z}, ray.Length(), -1, 0, 2, 1};
	const Scripts::RayResult* hits = nullptr;
	GameObject* root = SceneProperties::Instance()->root;
	if (Physics::Cast(root, query, &hits) < 1)
	{
		return {};
	}
	ComponentUI* surface = Part(Scripts::Find(root, hits[0].owner), UI_UISURFACE);
	if (!surface || surface->properties.value("canvas", "") != canvas.root->uuid)
	{
		return {};
	}
	return float2(hits[0].uv[0] * canvas.area.w, (1 - hits[0].uv[1]) * canvas.area.h);
}

// Matches the depth test of the renderer, which transparent materials do not take part in.
static bool Covered(const float3& from, const float3& to)
{
	return MeshQueries::Occluded(SceneProperties::Instance()->root, from, to, [](GameObject* object)
	{
		std::shared_ptr<Material> material = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->GetSharedMaterial();
		return !material || !material->Transparent();
	});
}

std::optional<float2> ModuleUI::PointerInWorld(const UI::Canvas& canvas, const LineSegment& ray, Camera& camera) const
{
	if (!canvas.root->GetComponent(TRANSFORM))
	{
		return {};
	}
	const float4x4 basis = UI::WorldMatrix(canvas, camera);
	if (fabsf(basis.Determinant3()) < 1.e-16f)
	{
		return {};
	}
	const float4x4 inverse = basis.Inverted();
	const float3 a = inverse.TransformPos(ray.a), b = inverse.TransformPos(ray.b);
	if (fabsf(b.z - a.z) < .00001f)
	{
		return {};
	}
	const float t = -a.z / (b.z - a.z);
	if (t < 0 || t > 1 || (!canvas.settings.value("doubleSided", false) && a.z < 0))
	{
		return {};
	}
	const float3 local = a + (b - a) * t;
	const float2 point(canvas.area.w * .5f + local.x, canvas.area.h * .5f - local.y);
	const bool inside = canvas.area.Contains(point.x, point.y);
	if (inside && canvas.settings.value("depthTest", true) && Covered(ray.a, ray.a + (ray.b - ray.a) * t))
	{
		return {};
	}
	return point;
}

// Elements rotate around their centre, so this turns the pointer back instead.
static float2 Unrotate(const UI::Element& item, const float2& point)
{
	const float radians = item.angle * DEGTORAD;
	const float2 center(item.box.x + item.box.w * .5f, item.box.y + item.box.h * .5f);
	const float2 offset = point - center;
	return {center.x + cosf(radians) * offset.x - sinf(radians) * offset.y, center.y + sinf(radians) * offset.x + cosf(radians) * offset.y};
}

ModuleUI::Reach ModuleUI::FindReach(float x, float y)
{
	Reach reach;
	for (UI::Canvas& canvas : canvases)
	{
		if (!canvas.settings.value("receiveInput", true))
		{
			continue;
		}
		if (canvas.settings.value("modal", false))
		{
			reach = {};
			reach.modal = true;
		}
		const std::optional<float2> point = PointerOn(canvas, x, y);
		for (UI::Element& item : canvas.items)
		{
			// Dropping needs the target below a dragged element, which still follows the pointer.
			if (point && item.id == pressed)
			{
				pointer = *point;
				if (dragging)
				{
					continue;
				}
			}
			ComponentUI* control = Control(item.node);
			if (!item.input || !control)
			{
				continue;
			}
			if (!item.style.contains("option") && control->properties.value("navigation", "") != "None")
			{
				reach.targets.push_back(&item);
			}
			// Navigation still reaches a canvas that the pointer is not on.
			if (!point || !item.clip.Contains(point->x, point->y))
			{
				continue;
			}
			const float2 local = Unrotate(item, *point);
			if (!item.box.Contains(local.x, local.y))
			{
				continue;
			}
			reach.hit = &item;
			reach.pointer = *point;
			if (control->type == UI_SCROLLVIEW)
			{
				reach.scroll = item.node;
			}
		}
	}
	return reach;
}
// An element that takes input now, which excludes everything below a modal canvas.
GameObject* ModuleUI::Reachable(const std::string& id)
{
	if (id.empty())
	{
		return nullptr;
	}
	for (std::reverse_iterator<std::vector<UI::Canvas>::iterator> canvas = canvases.rbegin(); canvas != canvases.rend(); ++canvas)
	{
		if (!canvas->settings.value("receiveInput", true))
		{
			continue;
		}
		for (UI::Element& item : canvas->items)
		{
			if (item.input && item.id == id && Control(item.node))
			{
				return item.node;
			}
		}
		if (canvas->settings.value("modal", false))
		{
			return nullptr;
		}
	}
	return nullptr;
}
static bool PassesThrough(GameObject* node)
{
	ComponentUI* canvas = Part(UI::CanvasOf(node), UI_CANVAS);
	return Control(node)->properties.value("passThrough", false) || (canvas && canvas->properties.value("passThrough", false));
}
void ModuleUI::SetFocus(GameObject* node)
{
	const std::string id = node ? node->uuid : "";
	if (focus == id)
	{
		return;
	}
	GameObject* current = Reachable(focus);
	if (ComponentUI* field = Part(current, UI_INPUTFIELD))
	{
		Fire(current, "OnEndEdit", field->properties.at("content"));
	}
	editing.clear();
	popup.clear();
	Fire(current, "OnBlur");
	Fire(current, "OnDeselect");
	focus = id;
	Fire(node, "OnFocus");
	Fire(node, "OnSelect");
	SDL_Window* window = NativeWindowProperties::Instance()->window;
	if (!window || Scripts::syntheticInput)
	{
		return;
	}
	if (Part(node, UI_INPUTFIELD))
	{
		SDL_StartTextInput(window);
	}
	else if (!app->editor)
	{
		SDL_StopTextInput(window);
	}
}
void ModuleUI::SetHover(GameObject* node)
{
	const std::string id = node ? node->uuid : "";
	if (hover == id)
	{
		return;
	}
	hoverTime = GameTime::GetElapsed();
	Fire(Reachable(hover), "OnPointerExit");
	hover = id;
	Fire(node, "OnPointerEnter");
}
void ModuleUI::SetValue(ComponentUI& bar, float fraction)
{
	nlohmann::ordered_json& p = bar.properties;
	const float low = p.value("minimum", 0.f), high = p.value("maximum", 1.f);
	const float step = p.value("step", 0.f);
	float value = std::lerp(low, high, std::clamp(fraction, 0.f, 1.f));
	if (step > 0)
	{
		value = low + roundf((value - low) / step) * step;
	}
	// The last step can pass the maximum.
	value = std::clamp(value, std::min(low, high), std::max(low, high));
	if (value != p.value("value", 0.f))
	{
		p["value"] = value;
		Fire(bar.owner, "OnValueChanged", value);
	}
}
void ModuleUI::Scroll(GameObject* node, float wheel)
{
	nlohmann::ordered_json& p = Part(node, UI_SCROLLVIEW)->properties;
	float offset = p.value("offset", 0.f) - wheel * p.value("speed", 38.f);
	// A List View limits its own offset, because it only holds the rows in view.
	if (!Part(node, UI_LISTVIEW))
	{
		offset = std::min(offset, ScrollLimit(node));
	}
	p["offset"] = std::max(0.f, offset);
}
// Nested views clip their own content, so it does not count for the outer one.
static bool ScrollsWith(GameObject* node, GameObject* view)
{
	for (GameObject* parent = node->parent; parent; parent = parent->parent)
	{
		if (parent == view)
		{
			return true;
		}
		if (Part(parent, UI_RECTMASK) || Part(parent, UI_SCROLLVIEW))
		{
			return false;
		}
	}
	return false;
}
// The offset that brings the end of the content into view.
float ModuleUI::ScrollLimit(GameObject* node)
{
	nlohmann::ordered_json& p = Part(node, UI_SCROLLVIEW)->properties;
	const UI::Element* view = Lookup(node->uuid);
	const bool vertical = p.value("direction", "") == "Vertical";
	float hidden = 0;
	for (UI::Canvas& canvas : canvases)
	{
		for (UI::Element& item : canvas.items)
		{
			if (item.style.contains("option") || !ScrollsWith(item.node, node))
			{
				continue;
			}
			const float right = item.box.x + item.box.w - view->box.x - view->box.w;
			const float bottom = item.box.y + item.box.h - view->box.y - view->box.h;
			hidden = std::max(hidden, vertical ? bottom : right);
		}
	}
	return p.value("offset", 0.f) + hidden / view->scale;
}
bool ModuleUI::ConsumesMouse(int button) const
{
	return button > 0 && button <= MAX_MOUSE_BUTTONS && (consumedButtons & (1 << button));
}
bool ModuleUI::ConsumesWheel() const
{
	return consumedButtons != 0;
}
// A press that starts on the UI belongs to it until the release. The game keeps all others.
void ModuleUI::ConsumeButtons(const uint8_t* buttons, GameObject* hot, GameObject* held, bool modal)
{
	for (int button = 1; button <= MAX_MOUSE_BUTTONS; ++button)
	{
		const uint8_t bit = 1 << button;
		if (modal || (buttons[button] == KEY_DOWN && hot && !PassesThrough(hot)))
		{
			consumedButtons |= bit;
		}
		else if (buttons[button] == KEY_DOWN || buttons[button] == KEY_IDLE)
		{
			consumedButtons &= ~bit;
		}
	}
	if (held && !PassesThrough(held))
	{
		consumedButtons |= 1 << SDL_BUTTON_LEFT;
	}
}
void ModuleUI::UsePointer(const Reach& reach, const uint8_t* buttons)
{
	GameObject* hot = reach.hit ? reach.hit->node : nullptr;
	const unsigned char left = buttons[SDL_BUTTON_LEFT];
	if (left == KEY_DOWN)
	{
		SetFocus(hot);
		pressed = hot ? hot->uuid : "";
		pointer = reach.pointer;
		grab.reset();
		holding = dragging = false;
		Fire(hot, "OnPointerDown");
	}
	GameObject* held = Reachable(pressed);
	ConsumeButtons(buttons, hot, held, reach.modal);
	if (held && holding && left != KEY_IDLE)
	{
		HoldPointer(held);
	}
	if (left == KEY_UP)
	{
		ReleasePointer(held, reach);
	}
	if (left == KEY_UP || left == KEY_IDLE)
	{
		pressed.clear();
		holding = dragging = false;
	}
}
void ModuleUI::HoldPointer(GameObject* held)
{
	ComponentUI* control = Control(held);
	const UI::Element& element = *Lookup(pressed);
	if (control->type == UI_SLIDER || control->type == UI_SCROLLBAR)
	{
		const UI::Rect& box = element.box;
		const float2 local = Unrotate(element, pointer);
		const float x = (local.x - box.x) / std::max(1.f, box.w);
		const float y = 1 - (local.y - box.y) / std::max(1.f, box.h);
		SetValue(*control, control->properties.value("direction", "") == "Vertical" ? y : x);
	}
	if (!Part(held, UI_DRAGGABLE))
	{
		return;
	}
	if (!grab)
	{
		grab = lastDrag = pointer;
	}
	if (!dragging && grab->Distance(pointer) <= 3)
	{
		return;
	}
	if (!dragging)
	{
		Fire(held, "OnBeginDrag");
	}
	dragging = true;
	nlohmann::ordered_json& p = Part(held, UI_RECTTRANSFORM)->properties;
	p["x"] = p.value("x", 0.f) + (pointer.x - lastDrag.x) / element.scale;
	p["y"] = p.value("y", 0.f) - (pointer.y - lastDrag.y) / element.scale;
	lastDrag = pointer;
	Fire(held, "OnDrag");
}
void ModuleUI::ReleasePointer(GameObject* held, const Reach& reach)
{
	GameObject* hot = reach.hit ? reach.hit->node : nullptr;
	Fire(held, "OnPointerUp");
	if (dragging)
	{
		Fire(held, "OnEndDrag");
		if (Part(hot, UI_DROPTARGET))
		{
			Fire(hot, "OnDrop", pressed);
		}
		return;
	}
	if (!hot || held != hot)
	{
		return;
	}
	FireLinks(hot, Unrotate(*reach.hit, reach.pointer));
	Fire(hot, "OnClick");
	if (lastTarget == hot->uuid && GameTime::GetElapsed() - lastClick < .35)
	{
		Fire(hot, "OnDoubleClick");
	}
	lastTarget = hot->uuid;
	lastClick = GameTime::GetElapsed();
}
void ModuleUI::ActivateToggle(ComponentUI& toggle)
{
	const std::string group = toggle.properties.value("group", "");
	bool checked = !toggle.properties.value("checked", false);
	if (!group.empty())
	{
		ComponentUI* owner = Part(Scripts::Find(SceneProperties::Instance()->root, group), UI_TOGGLEGROUP);
		if (!owner || !owner->properties.value("allowNone", false))
		{
			checked = true;
		}
		for (UI::Canvas& canvas : canvases)
		{
			for (UI::Element& item : canvas.items)
			{
				ComponentUI* other = Part(item.node, UI_TOGGLE);
				if (other && other != &toggle && other->properties.value("group", "") == group && other->properties.value("checked", false))
				{
					other->properties["checked"] = false;
					Fire(item.node, "OnValueChanged", false);
				}
			}
		}
	}
	toggle.properties["checked"] = checked;
	Fire(toggle.owner, "OnValueChanged", checked);
}
// Opens the list, or takes the selected option when it is open.
void ModuleUI::ActivateDropdown(ComponentUI& dropdown)
{
	nlohmann::ordered_json& p = dropdown.properties;
	if (popup != dropdown.owner->uuid)
	{
		popup = dropdown.owner->uuid;
		selectedOption = p.value("index", 0);
		return;
	}
	if (selectedOption >= 0 && selectedOption != p.value("index", 0))
	{
		p["index"] = selectedOption;
		Fire(dropdown.owner, "OnValueChanged", selectedOption);
	}
	popup.clear();
}
void ModuleUI::FireLinks(GameObject* node, const float2& point)
{
	ComponentUI* control = Control(node);
	if (control->type != UI_TEXT)
	{
		return;
	}
	for (std::pair<std::array<float, 4>, std::string>& rectEntry : control->links)
	{
		std::array<float, 4>& rect = rectEntry.first;
		std::string& link = rectEntry.second;
		if (UI::Rect{rect[0], rect[1], rect[2], rect[3]}.Contains(point.x, point.y))
		{
			Fire(node, "OnLink", link);
		}
	}
}
void ModuleUI::Activate(GameObject* node)
{
	ComponentUI* control = Control(node);
	if (control->type == UI_TOGGLE)
	{
		ActivateToggle(*control);
	}
	else if (control->type == UI_DROPDOWN)
	{
		ActivateDropdown(*control);
	}
}
void ModuleUI::RunAction(const std::string& id, const std::string& event, const Json& value)
{
	GameObject* node = Reachable(id);
	if (!node)
	{
		return;
	}
	if (event == "OnPointerDown")
	{
		// A script can release the pointer or give it to another control.
		if (GameObject* held = Reachable(pressed))
		{
			holding = true;
			HoldPointer(held);
		}
	}
	else if (event == "OnClick")
	{
		ComponentUI* control = Control(node);
		if (control)
		{
			std::string clip = control->sounds.value("soundClick", "");
			if (value.is_object() && value.value("submit", false) && !control->sounds.value("soundSubmit", "").empty())
				clip = control->sounds.at("soundSubmit");
			app->audio->Cue(clip, "UI");
		}
		Activate(node);
	}
	else if (event == "OnScroll")
	{
		Scroll(node, value.get<float>());
	}
	else if (event == "OnSubmit" && !Part(node, UI_INPUTFIELD))
	{
		Fire(node, "OnClick", {{"submit", true}});
	}
	else if (event == "OnCancel" && focus == id)
	{
		SetFocus(nullptr);
	}
}
// Runs every waiting action when there are no scripts to handle the events. Returns the events.
Json ModuleUI::FinishEvents()
{
	Json finished = Json::array();
	while (!events.empty())
	{
		for (nlohmann::ordered_json& event : std::exchange(events, Json::array()))
		{
			if (event.at("action"))
			{
				RunAction(event.at("source"), event.at("event"), event.at("value"));
			}
			finished.push_back(std::move(event));
		}
	}
	return finished;
}
GameObject* ModuleUI::NextTarget(const Targets& targets, GameObject* current, bool back) const
{
	const std::vector<UI::Element*>::const_iterator found = std::ranges::find(targets, current, &UI::Element::node);
	if (found == targets.end())
	{
		return targets.front()->node;
	}
	const size_t step = back ? targets.size() - 1 : 1;
	return targets[(found - targets.begin() + step) % targets.size()]->node;
}
GameObject* ModuleUI::TargetTowards(const Targets& targets, GameObject* current, const std::string& direction)
{
	if (current && Control(current)->properties.value("navigation", "") == "Explicit")
	{
		return Reachable(Control(current)->properties.value(direction, ""));
	}
	const std::vector<UI::Element*>::const_iterator found = std::ranges::find(targets, current, &UI::Element::node);
	if (found == targets.end())
	{
		return targets.front()->node;
	}
	const bool back = direction == "up" || direction == "left";
	const bool vertical = direction == "up" || direction == "down";
	const UI::Rect& from = (*found)->box;
	GameObject* best = NextTarget(targets, current, back);
	float nearest = std::numeric_limits<float>::max();
	for (const UI::Element* target : targets)
	{
		const UI::Rect& box = target->box;
		const float x = box.x - from.x + (box.w - from.w) * .5f;
		const float y = box.y - from.y + (box.h - from.h) * .5f;
		const float forward = (vertical ? y : x) * (back ? -1 : 1);
		// Prefers targets that are close and straight ahead.
		const float distance = (x * x + y * y) / forward;
		if (forward > 0 && distance < nearest)
		{
			nearest = distance;
			best = target->node;
		}
	}
	return best;
}
static bool IsPressed(const uint8_t* keys, SDL_Scancode key, const std::set<int>& gamepad, SDL_GamepadButton button)
{
	return keys[key] == KEY_DOWN || gamepad.contains(button);
}
void ModuleUI::Navigate(const Targets& targets, const uint8_t* keys, const std::set<int>& gamepad)
{
	GameObject* current = Reachable(focus);
	bool up = IsPressed(keys, SDL_SCANCODE_UP, gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP);
	bool down = IsPressed(keys, SDL_SCANCODE_DOWN, gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
	bool left = IsPressed(keys, SDL_SCANCODE_LEFT, gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
	bool right = IsPressed(keys, SDL_SCANCODE_RIGHT, gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
	if (ComponentUI* dropdown = Part(current, UI_DROPDOWN); dropdown && popup == focus && (up || down))
	{
		const std::string options = dropdown->properties.value("options", "");
		const int count = 1 + int(std::count(options.begin(), options.end(), '|'));
		selectedOption = (selectedOption + (up ? -1 : 1) + count) % count;
		up = down = false;
		consumeKeys = true;
	}
	if ((left || right) && (Part(current, UI_SLIDER) || Part(current, UI_SCROLLBAR)))
	{
		ComponentUI& bar = *Control(current);
		const float low = bar.properties.value("minimum", 0.f);
		const float range = std::max(.0001f, bar.properties.value("maximum", 1.f) - low);
		// A smaller move than one step would round back to the same value.
		const float move = std::max(.1f, bar.properties.value("step", 0.f) / range);
		SetValue(bar, (bar.properties.value("value", 0.f) - low) / range + (left ? -move : move));
		left = right = false;
		consumeKeys = true;
	}
	if (current)
	{
		const std::string navigation = Control(current)->properties.value("navigation", "");
		if (navigation == "Vertical" || Part(current, UI_INPUTFIELD))
		{
			left = right = false;
		}
		if (navigation == "Horizontal")
		{
			up = down = false;
		}
	}
	std::string direction;
	if (up)
	{
		direction = "up";
	}
	else if (down)
	{
		direction = "down";
	}
	else if (left)
	{
		direction = "left";
	}
	else if (right)
	{
		direction = "right";
	}
	if (targets.empty() || (direction.empty() && keys[SDL_SCANCODE_TAB] != KEY_DOWN))
	{
		return;
	}
	const bool shift = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
	GameObject* target = direction.empty() ? NextTarget(targets, current, shift) : TargetTowards(targets, current, direction);
	if (target)
	{
		SetFocus(target);
		Fire(target, "OnNavigate");
	}
	consumeKeys = true;
}
void ModuleUI::Input(uint8_t* keys, uint8_t* buttons, float& wheel, float x, float y)
{
	consumeKeys = false;
	if (Scripts::syntheticInput)
	{
		const nlohmann::ordered_json& data = *Scripts::syntheticInput;
		textInput += data.value("text", "");
		if (data.contains("pad"))
		{
			pad.insert(data.at("pad").get<int>());
		}
		if (const std::optional<float2> center = ScreenPosition(data.value("ui", "")))
		{
			x = center->x;
			y = center->y;
		}
	}
	std::string text = std::exchange(textInput, {});
	const std::set<int> gamepad = std::exchange(pad, {});
	const ModuleUI::Reach reach = FindReach(x, y);
	consumeKeys = reach.modal;
	if (reach.hit && reach.hit->style.contains("option"))
	{
		selectedOption = reach.hit->style.at("option");
	}
	SetHover(reach.hit ? reach.hit->node : nullptr);
	if (reach.scroll && wheel != 0)
	{
		Fire(reach.scroll, "OnScroll", wheel);
		wheel = 0;
	}
	UsePointer(reach, buttons);
	Navigate(reach.targets, keys, gamepad);

	GameObject* current = Reachable(focus);
	if (!current)
	{
		return;
	}
	ComponentUI* field = Part(current, UI_INPUTFIELD);
	if (field)
	{
		EditText(current, keys, std::move(text));
	}
	const bool space = !field && keys[SDL_SCANCODE_SPACE] == KEY_DOWN;
	if (space || IsPressed(keys, SDL_SCANCODE_RETURN, gamepad, SDL_GAMEPAD_BUTTON_SOUTH))
	{
		Fire(current, "OnSubmit");
		if (field)
		{
			Fire(current, "OnEndEdit", field->properties["content"]);
		}
		else
		{
			FireLinks(current, reach.pointer);
		}
		consumeKeys = true;
	}
	if (IsPressed(keys, SDL_SCANCODE_ESCAPE, gamepad, SDL_GAMEPAD_BUTTON_EAST))
	{
		Fire(current, "OnCancel");
		consumeKeys = true;
	}
}
Json ModuleUI::Command(GameObject* node, const std::string& key, const Json& data)
{
	ComponentUI* c = Part(node, UI::Type(key), true);
	if (!c)
		throw std::runtime_error("Missing UI component " + key);
	if (data.is_null())
		return c->properties;
	if (c->type == UI_CANVAS && data.contains("$ray"))
	{
		const nlohmann::ordered_json& ray = data.at("$ray");
		if (ray.is_null())
		{
			c->pointerRay.reset();
			return true;
		}
		std::array<float, 6> p = ray.get<std::array<float, 6>>();
		const float3 direction(p[3] - p[0], p[4] - p[1], p[5] - p[2]);
		if (!std::isfinite(direction.LengthSq()) || direction.LengthSq() < 1e-12f)
			throw std::runtime_error("Expected a finite nonzero UI pointer ray.");
		c->pointerRay = p;
		return true;
	}
	if (data.contains("$capture"))
	{
		if (data.at("$capture").get<bool>())
		{
			pressed = node->uuid;
			grab.reset();
			holding = true;
			dragging = false;
		}
		else if (pressed == node->uuid)
			pressed.clear();
		return true;
	}
	if (data.contains("$focus"))
	{
		// A script can destroy the focused node before the next layout.
		GameObject* root = node;
		while (root->parent)
		{
			root = root->parent;
		}
		if (!Scripts::Find(root, focus))
		{
			focus.clear();
		}
		SetFocus(node);
		return true;
	}
	if (data.contains("$rect"))
	{
		if (UI::Element* e = Lookup(node->uuid))
		{
			UI::Rect b = e->box;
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
	Renderer* target = CameraProperties::Instance()->gameView.renderer;
	if ((Scripts::syntheticInput && !app->Offscreen()) || !target || w <= 0 || h <= 0 || target->size.x <= 0 || target->size.y <= 0)
		return;
	x *= target->size.x / w;
	y *= target->size.y / h;
	w = int(target->size.x);
	h = int(target->size.y);
}
void ModuleUI::ResetScene()
{
	textureConflicts.clear();
	styles.ResetPlayback();
	rootId.clear();
	focus.clear();
	hover.clear();
	pressed.clear();
	events.clear();
	canvases.clear();
	textInput.clear();
	pad.clear();
	holding = dragging = false;
	lastClick = -1;
	popup.clear();
	lastTarget.clear();
	editing.clear();
	caret = selection = 0;
	grab.reset();
	consumedButtons = 0;
	consumeKeys = false;
}

void ModuleUI::BindList(GameObject* node, UI::Rect rect, float scale)
{
	nlohmann::ordered_json& p = Part(node, UI_LISTVIEW)->properties;
	ComponentUI* view = Part(node, UI_SCROLLVIEW);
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
	std::string prefab = p.value("prefab", "");
	std::vector<GameObject*> pool;
	for (GameObject* child : node->children)
	{
		ComponentUI* t = Part(child, UI_RECTTRANSFORM, true);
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
			for (nlohmann::ordered_json& row : rows)
				for (nlohmann::ordered_json& part : row.at("Components"))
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
			std::unique_ptr<GameObject> instance = SceneFormat::Instantiate(rows, true);
			node->AddChildren(instance.get());
			item = instance.release();
		}
		if (i >= pool.size())
			Scripts::RegisterUI(item);
		item->active = true;
		int index = start + i;
		ComponentUI* t = UI::Attach(item, UI_RECTTRANSFORM);
		if (t->pooledIndex != index)
		{
			t->pooledIndex = index;
			t->pooledTemplate = prefab;
			if (prefab.empty())
				Part(item, UI_TEXT, true)->properties["content"] = std::to_string(index + 1);
			Fire(node, "OnBind", {{"index", index}, {"item", item->uuid}});
		}
		nlohmann::ordered_json& r = t->properties;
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
	nlohmann::ordered_json& p = Part(node, UI_INPUTFIELD)->properties;
	std::string value = p.value("content", "");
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
	auto down = [&](SDL_Scancode code)
	{
		return keys[code] == KEY_DOWN;
	};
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
	const bool password = p.value("password", false);
	const bool cut = ctrl && down(SDL_SCANCODE_X) && !password;
	if (ctrl && !Scripts::syntheticInput)
	{
		if ((cut || down(SDL_SCANCODE_C)) && !password)
		{
			uint64_t start = std::min(caret, selection);
			SDL_SetClipboardText(value.substr(start, std::max(caret, selection) - start).c_str());
		}
		if (down(SDL_SCANCODE_V))
		{
			if (char* raw = SDL_GetClipboardText())
			{
				text += raw;
				SDL_free(raw);
			}
		}
	}
	bool integer = p.value("validation", "") == "Integer";
	std::erase_if(text, [&](unsigned char c)
	{
		return c < 32 || (integer && !isdigit(c));
	});
	if (caret == selection)
	{
		if (down(SDL_SCANCODE_BACKSPACE))
			selection = previous(caret);
		if (down(SDL_SCANCODE_DELETE))
			selection = next(caret);
	}
	if (cut || !text.empty() || down(SDL_SCANCODE_BACKSPACE) || down(SDL_SCANCODE_DELETE))
	{
		uint64_t start = std::min(caret, selection);
		value.erase(start, std::max(caret, selection) - start);
		size_t length = SDL_utf8strlen(value.c_str());
		size_t limit = size_t(std::max(0, p.value("limit", 256)));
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
	UI::Canvas& cv = canvases.emplace_back(UI::Canvas{root, box, UI::Defaults(UI_CANVAS), false});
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
	for (UI::Canvas& canvas : preview.canvases)
	{
		std::string mode = canvas.settings.value("mode", "");
		if (mode == "Texture" || (spatialOnly && mode != "World"))
			continue;
		DrawCanvas(renderer, canvas, width, height, camera);
	}
	preview.clay.Reset();
	preview.renderer.Shutdown();
}
