#include "ComponentUI.h"
#include "Tools/NlohmannUtilities.h"
#include "GameObject.h"

ComponentUI::ComponentUI(GameObject* node, CO_TYPE kind, std::string id) : Component(node, id), properties(UI::Defaults(kind))
{
	type = kind;
}

UI::Json ComponentUI::SaveUnique(nlohmann::JsonData data)
{
	data.data["UI"] = properties;
	if (!overrides.empty())
		data.data["UIOverrides"] = overrides;
	return data.data;
}

void ComponentUI::LoadUnique(nlohmann::JsonData data)
{
	properties = UI::Defaults(type);
	UI::Assign(properties, data.data.at("UI"));
	overrides = UI::Json::object();
	if (data.data.contains("UIOverrides"))
	{
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& kEntry : data.data.at("UIOverrides").items())
		{
			const std::string& k = kEntry.key();
			if (properties.contains(k))
				overrides[k] = true;
		}
	}
}

namespace UI
{
	bool IsType(int type)
	{
		return type >= UI_CANVAS && type <= UI_LISTVIEW;
	}
	CO_TYPE Type(std::string_view name)
	{
		for (int i = UI_CANVAS; i <= UI_LISTVIEW; ++i)
			if (name == ComponentTypeToString(CO_TYPE(i)))
				return CO_TYPE(i);
		return NONE;
	}

	Json Defaults(CO_TYPE type)
	{
		Json p = Json::object();
		switch (type)
		{
			case UI_CANVAS:
				return {{"mode", "Overlay"}, {"backend", "Project"}, {"camera", ""}, {"target", ""}, {"overlayCamera", false}, {"style", ""},
					{"layer", 0}, {"order", 0}, {"receiveInput", true}, {"passThrough", false}, {"modal", false}, {"pixelPerfect", false},
					{"depthTest", true}, {"doubleSided", false}, {"pixelsPerUnit", 100.f}, {"width", 1920.f}, {"height", 1080.f}};
			case UI_CANVASSCALER:
				return {{"scaling", "Screen"}, {"referenceWidth", 1920.f}, {"referenceHeight", 1080.f}, {"match", 0.5f}, {"factor", 1.f},
					{"dpi", 96.f}};
			case UI_RECTTRANSFORM:
				return {{"x", 0.f}, {"y", 0.f}, {"width", 200.f}, {"height", 52.f}, {"minX", 0.5f}, {"minY", 0.5f}, {"maxX", 0.5f},
					{"maxY", 0.5f}, {"pivotX", 0.5f}, {"pivotY", 0.5f}, {"scaleX", 1.f}, {"scaleY", 1.f}, {"rotation", 0.f}, {"id", ""},
					{"classes", ""}, {"style", ""}, {"animation", ""}, {"visible", true}};
			case UI_CANVASGROUP:
				return {{"modal", false}, {"opacity", 1.f}, {"interactable", true}, {"blocksInput", true}};
			case UI_TEXT:
				return {{"content", "Text"}, {"font", ""}, {"fallback", ""}, {"fontSize", 24.f}, {"color", ""}, {"align", "Center"},
					{"vertical", "Center"}, {"wrap", true}, {"autoSize", false}, {"minSize", 10.f}, {"richText", true}, {"overflow", "Clip"},
					{"maxCharacters", -1}, {"spacing", 0.f}, {"wordSpacing", 0.f}, {"lineSpacing", 0.f}, {"sdf", false}};
			case UI_SHAPE:
				return {{"shape", "Rectangle"}, {"color", ""}, {"radius", 0.f}, {"border", 0.f}, {"borderColor", "#ffffff"}};
			case UI_IMAGE:
				return {{"texture", ""}, {"atlas", ""}, {"sprite", ""}, {"material", ""}, {"color", ""}, {"imageType", "Simple"},
					{"aspect", false}, {"u", 0.f}, {"v", 0.f}, {"uw", 1.f}, {"vh", 1.f}, {"slice", 8.f}, {"fill", 1.f},
					{"direction", "Horizontal"}};
			case UI_GRADIENT:
				return {{"endColor", "#000000"}, {"direction", "Vertical"}};
			case UI_SHADOW:
				return {{"color", "#00000088"}, {"offsetX", 2.f}, {"offsetY", 3.f}, {"blur", 0.f}};
			case UI_OUTLINE:
				return {{"color", "#000000"}, {"size", 1.f}};
			case UI_LAYOUTGROUP:
				return {{"direction", "Vertical"}, {"padding", 8.f}, {"spacing", 8.f}, {"align", "Center"}, {"expand", true}};
			case UI_GRIDLAYOUTGROUP:
				return {{"columns", 4}, {"cellWidth", 64.f}, {"cellHeight", 64.f}, {"spacing", 4.f}, {"padding", 4.f}};
			case UI_LAYOUTELEMENT:
				return {{"ignore", false}, {"growWidth", false}, {"growHeight", false}, {"minWidth", 0.f}, {"minHeight", 0.f},
					{"maxWidth", 0.f}, {"maxHeight", 0.f}};
			case UI_CONTENTSIZEFITTER:
				return {{"horizontal", true}, {"vertical", true}};
			case UI_ASPECTRATIOFITTER:
				return {{"ratio", 1.f}, {"fitWidth", true}};
			case UI_SAFEAREA:
				return {{"left", 0.f}, {"top", 0.f}, {"right", 0.f}, {"bottom", 0.f}};
			case UI_WORLDANCHOR:
				return {{"target", ""}, {"offset", 0.f}};
			case UI_UISURFACE:
				return {{"canvas", ""}};
			case UI_BILLBOARD:
				return {{"verticalOnly", false}};
			case UI_DISTANCESCALER:
				return {{"distance", 10.f}};
			case UI_LISTVIEW:
				return {{"prefab", ""}, {"count", 0}, {"cellWidth", 120.f}, {"cellHeight", 40.f}, {"columns", 1}, {"direction", "Vertical"}};
			case UI_MASK:
				return {{"texture", ""}, {"invert", false}};
			case UI_RECTMASK:
				return {{"padding", 0.f}};
			case UI_TOGGLEGROUP:
				return {{"allowNone", false}};
			case UI_TOOLTIP:
				return {{"content", "Tooltip"}, {"delay", 0.4f}};
			case UI_SCROLLVIEW:
				p = {{"offset", 0.f}, {"speed", 38.f}, {"direction", "Vertical"}};
				break;
			case UI_TOGGLE:
				p = {{"checked", false}, {"group", ""}};
				break;
			case UI_INPUTFIELD:
				p = {{"content", ""}, {"placeholder", "Enter text"}, {"limit", 256}, {"password", false}, {"validation", "Text"}};
				break;
			case UI_DROPDOWN:
				p = {{"options", "One|Two|Three"}, {"index", 0}};
				break;
			case UI_PROGRESSBAR:
			case UI_SLIDER:
			case UI_SCROLLBAR:
				p = {{"minimum", 0.f}, {"maximum", 1.f}, {"value", 0.5f}, {"step", 0.f}, {"direction", "Horizontal"}};
				break;
			default:
				break;
		}
		p.update(Json{{"interactable", type != UI_PROGRESSBAR}, {"passThrough", false}, {"normal", ""}, {"hover", "#4774ac"},
			{"pressed", "#204370"}, {"disabled", "#586174"}, {"focused", "#578fcf"}, {"selected", "#258273"}, {"fade", 0.1f},
			{"navigation", "Automatic"}, {"up", ""}, {"down", ""}, {"left", ""}, {"right", ""}, {"soundClick", ""}, {"soundHover", ""},
			{"soundSelect", ""}, {"soundChange", ""}, {"soundSubmit", ""}, {"events", Json::array()}});
		return p;
	}

	void Assign(Json& fields, const Json& patch)
	{
		if (!patch.is_object())
			throw std::invalid_argument("Expected UI property object");
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : patch.items())
		{
			const std::string& key = keyEntry.key();
			const nlohmann::ordered_json& v = keyEntry.value();
			nlohmann::ordered_json::iterator it = fields.find(key);
			if (it == fields.end() || (it->type() != v.type() && !(v.is_number() && it->is_number())))
				throw std::invalid_argument("Invalid UI property " + key);
			if (v.is_number() && (!std::isfinite(v.get<double>()) || std::abs(v.get<double>()) > 10000000))
				throw std::invalid_argument("UI value out of range");
			if (key == "events")
				for (const nlohmann::ordered_json& e : v)
					for (const char* k : {"event", "target", "method"})
						if (!e.at(k).is_string())
							throw std::invalid_argument("Invalid UI event");
			if (it->is_number_float())
				*it = v.get<float>();
			else if (it->is_number_integer())
				*it = v.get<int>();
			else
				*it = v;
		}
	}
	RESOURCE_TYPE AssetType(CO_TYPE type, const std::string& key)
	{
		using R = RESOURCE_TYPE;
		static const std::map<std::string, R> types = {{"soundClick", R::AUDIO_CLIP}, {"soundHover", R::AUDIO_CLIP},
			{"soundSelect", R::AUDIO_CLIP}, {"soundChange", R::AUDIO_CLIP}, {"soundSubmit", R::AUDIO_CLIP}, {"style", R::UI_STYLE},
			{"texture", R::TEXTURE}, {"atlas", R::UI_ATLAS}, {"font", R::UI_FONT}, {"fallback", R::UI_FONT}, {"target", R::RENDER_TEXTURE},
			{"animation", R::UI_ANIMATION}, {"prefab", R::PREFAB}, {"material", R::MATERIAL}};
		// Only the target of a Canvas is an asset. Others are GameObjects.
		if (key == "target" && type != UI_CANVAS)
		{
			return R::UNKNOWN;
		}
		std::map<std::string, RESOURCE_TYPE>::const_iterator found = types.find(key);
		return found == types.end() ? R::UNKNOWN : found->second;
	}
	ComponentUI* Part(GameObject* node, CO_TYPE type, bool includeDisabled)
	{
		if (!node || !IsType(type))
			return nullptr;
		ComponentUI* c = node->GetComponent<ComponentUI>(type);
		return c && (includeDisabled || c->active) ? c : nullptr;
	}
	void ForEachReference(Json& component, const std::function<void(Json&)>& visit)
	{
		if (!component.contains("UI"))
		{
			return;
		}
		nlohmann::ordered_json& properties = component.at("UI");
		for (const char* key : {"camera", "canvas", "group", "up", "down", "left", "right"})
		{
			if (properties.contains(key))
			{
				visit(properties.at(key));
			}
		}
		// The target of a Canvas is an asset.
		if (component.at("Type") == UI_WORLDANCHOR && properties.contains("target"))
		{
			visit(properties.at("target"));
		}
		if (properties.contains("events"))
		{
			for (nlohmann::ordered_json& binding : properties.at("events"))
			{
				visit(binding.at("target"));
			}
		}
	}
	GameObject* CanvasOf(GameObject* node)
	{
		for (; node; node = node->parent)
			if (Part(node, UI_CANVAS, true))
				return node;
		return nullptr;
	}
	ComponentUI* Attach(GameObject* node, CO_TYPE type)
	{
		if (!node || !IsType(type))
			return nullptr;
		if (ComponentUI* c = Part(node, type, true))
			return c;
		if (type == UI_BILLBOARD || type == UI_UISURFACE || type == UI_DISTANCESCALER)
		{
			if (!node->GetComponent(TRANSFORM))
				node->CreateComponent(TRANSFORM);
		}
		else if (type == UI_CANVASSCALER)
			Attach(node, UI_CANVAS);
		else if (type != UI_CANVAS && type != UI_RECTTRANSFORM && !Part(node, UI_CANVAS, true))
			Attach(node, UI_RECTTRANSFORM);
		return static_cast<ComponentUI*>(node->CreateComponent(type));
	}
	const std::vector<std::string>& Presets()
	{
		static const std::vector<std::string> names = {"Canvas", "Camera Canvas", "World Canvas", "Texture Canvas", "UI Node", "Panel", "Text",
			"Image", "Shape", "Separator", "Button", "Toggle", "Checkbox", "Radio Button", "Slider", "Health Bar", "Inventory Grid",
			"Progress Bar", "Scrollbar", "Dropdown", "Input Field", "Horizontal Group", "Vertical Group", "Grid Group", "Scroll View", "Spacer",
			"Tooltip", "Window", "Modal", "Tab Group", "List View"};
		return names;
	}
	// World and Texture canvases have their own place, so controls only join them when asked to.
	static GameObject* FindScreenCanvas(GameObject* node)
	{
		if (!node->active)
		{
			return nullptr;
		}
		if (const ComponentUI* canvas = Part(node, UI_CANVAS))
		{
			const std::string mode = canvas->properties.value("mode", "Overlay");
			if (mode == "Overlay" || mode == "Camera")
			{
				return node;
			}
		}
		for (GameObject* child : node->children)
		{
			if (GameObject* found = FindScreenCanvas(child))
			{
				return found;
			}
		}
		return nullptr;
	}
	GameObject* Create(GameObject* parent, const std::string& preset)
	{
		if (!parent || std::find(Presets().begin(), Presets().end(), preset) == Presets().end())
			return nullptr;
		bool canvas = preset.ends_with("Canvas");
		// A prefab opened by itself has no canvas, but its nodes already belong to the UI.
		if (!canvas && !CanvasOf(parent) && !Part(parent, UI_RECTTRANSFORM, true))
		{
			while (parent->parent)
				parent = parent->parent;
			GameObject* existing = FindScreenCanvas(parent);
			parent = existing ? existing : Create(parent, "Canvas");
		}
		GameObject* n = new GameObject(preset, preset == "World Canvas");
		parent->AddChildren(n);
		auto set = [&](CO_TYPE t, Json patch = Json::object())
		{
			Assign(Attach(n, t)->properties, patch);
		};
		if (canvas)
		{
			set(UI_CANVAS, {{"mode", preset == "Canvas" ? "Overlay" : preset.substr(0, preset.find(' '))}});
			set(UI_CANVASSCALER);
			if (CanvasOf(parent))
				set(UI_RECTTRANSFORM);
			return n;
		}
		set(UI_RECTTRANSFORM);
		auto child = [&](std::string name, CO_TYPE t, Json patch = Json::object())
		{
			GameObject* c = new GameObject(name, false);
			n->AddChildren(c);
			Assign(Attach(c, UI_RECTTRANSFORM)->properties, {{"width", 0}, {"height", 0}, {"minX", 0}, {"minY", 0}, {"maxX", 1}, {"maxY", 1}});
			Assign(Attach(c, t)->properties, patch);
			return c;
		};
		if (preset == "Panel" || preset == "Window" || preset == "Modal" || preset == "Separator")
		{
			set(UI_SHAPE, {{"color", "#202837ef"}, {"radius", 8}});
			set(UI_RECTTRANSFORM, {{"width", 440}, {"height", preset == "Separator" ? 2 : 310}});
			if (preset == "Window")
				set(UI_DRAGGABLE);
			if (preset == "Modal")
				set(UI_CANVASGROUP, {{"modal", true}});
		}
		else if (preset.ends_with("Group") || preset == "Inventory Grid")
		{
			set(UI_RECTTRANSFORM, {{"width", 460}, {"height", 360}});
			if (preset == "Grid Group" || preset == "Inventory Grid")
				set(UI_GRIDLAYOUTGROUP);
			else
				set(UI_LAYOUTGROUP, {{"direction", preset == "Vertical Group" ? "Vertical" : "Horizontal"}});
			if (preset == "Tab Group")
			{
				set(UI_TOGGLEGROUP);
				set(UI_RECTTRANSFORM, {{"height", 64}});
				for (int i = 0; i < 2; ++i)
				{
					GameObject* tab = Create(n, "Radio Button");
					tab->name = "Tab " + std::to_string(i + 1);
					Part(tab, UI_TOGGLE)->properties["checked"] = i == 0;
					Part(tab->children.back(), UI_TEXT)->properties["content"] = tab->name;
				}
			}
		}
		else if (preset == "Scroll View" || preset == "List View")
		{
			set(UI_RECTTRANSFORM, {{"width", 420}, {"height", 300}});
			set(UI_RECTMASK);
			set(UI_SCROLLVIEW);
			set(UI_SHAPE);
			if (preset == "List View")
				set(UI_LISTVIEW);
			else
				child("Content", UI_LAYOUTGROUP);
		}
		else if (preset == "Toggle" || preset == "Checkbox" || preset == "Radio Button")
		{
			set(UI_TOGGLE);
			set(UI_SHAPE);
			if (preset == "Radio Button")
			{
				Attach(parent, UI_TOGGLEGROUP);
				set(UI_TOGGLE, {{"group", parent->uuid}});
			}
			GameObject* mark = child("Checkmark", UI_SHAPE, {{"color", "#54dfb2"}, {"radius", 6}});
			Assign(Part(mark, UI_RECTTRANSFORM)->properties,
				{{"width", 20}, {"height", 20}, {"minX", 0}, {"maxX", 0}, {"minY", 0.5}, {"maxY", 0.5}, {"x", 20}});
			child("Label", UI_TEXT, {{"content", "Option"}});
		}
		else if (preset == "Health Bar" || preset == "Progress Bar" || preset == "Slider" || preset == "Scrollbar")
		{
			bool progress = preset == "Progress Bar" || preset == "Health Bar";
			set(progress ? UI_PROGRESSBAR : Type(preset));
			set(UI_SHAPE);
			child("Fill", UI_IMAGE, {{"color", "#34b897"}});
			if (!progress)
				child("Handle", UI_SHAPE, {{"color", "#ffffff"}});
		}
		else if (preset == "Button" || preset == "Dropdown" || preset == "Input Field")
		{
			set(preset == "Input Field" ? UI_INPUTFIELD : Type(preset));
			set(UI_IMAGE);
			child("Label", UI_TEXT, {{"content", preset}});
		}
		else if (preset == "Spacer")
			set(UI_LAYOUTELEMENT, {{"growWidth", true}, {"growHeight", true}});
		else if (preset == "Tooltip")
		{
			set(UI_TOOLTIP);
			set(UI_SHAPE);
			child("Label", UI_TEXT, {{"content", "Hover for help"}});
		}
		else if (CO_TYPE t = Type(preset); t != NONE)
			set(t);
		return n;
	}
} // namespace UI
