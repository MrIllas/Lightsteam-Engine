#include "AudioEditor.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"
#include "InspectorReference.h"
#include "UIEditor.h"
#include "GameObject.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "SceneSettings.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "Camera.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include "imgui_internal.h"

namespace UIEditor
{
	using UI::Json;
	using UI::Part;
	static const std::map<std::string, std::vector<std::string>> choices = {{"mode", {"Overlay", "Camera", "World", "Texture"}},
		{"scaling", {"Screen", "Constant", "Physical", "Custom"}}, {"backend", {"Project", "GPU", "CPU"}},
		{"direction", {"Horizontal", "Vertical", "Radial"}}, {"align", {"Left", "Center", "Right", "Start", "End"}},
		{"vertical", {"Top", "Center", "Bottom"}}, {"shape", {"Rectangle", "Circle"}}, {"imageType", {"Simple", "Sliced", "Tiled", "Filled"}},
		{"navigation", {"Automatic", "Horizontal", "Vertical", "Explicit", "None"}}, {"validation", {"Text", "Integer"}},
		{"overflow", {"Visible", "Clip", "Ellipsis"}}};
	static bool Select(const char* label, std::string& value, const std::vector<std::string>& values)
	{
		bool edited = false;
		if (ImGui::BeginCombo(label, value.c_str()))
		{
			for (const std::string& item : values)
				if (ImGui::Selectable(item.c_str(), item == value))
				{
					value = item;
					edited = true;
				}
			ImGui::EndCombo();
		}
		return edited;
	}
	static bool EditText(CO_TYPE type, const std::string& key, std::string& value)
	{
		const char* label = key.c_str();
		if (choices.contains(key))
			return Select(label, value, choices.at(key));
		if (key == "group" || key == "canvas" || key == "camera" || (key == "target" && type != UI_CANVAS) ||
			((key == "up" || key == "down" || key == "left" || key == "right") && type != UI_SAFEAREA))
			return Inspector::SceneField(label, value, {}, "object", "");
		using R = RESOURCE_TYPE;
		const RESOURCE_TYPE kind = UI::AssetType(type, key);
		if (kind == R::UNKNOWN)
			return ImGui::InputText(label, &value);
		return Inspector::AssetField(label, value, kind);
	}
	static bool Bindings(Json& events)
	{
		bool changed = false;
		if (ImGui::SmallButton("+ Event"))
		{
			events.push_back({{"event", "OnClick"}, {"target", ""}, {"method", ""}});
			changed = true;
		}
		for (size_t i = 0; i < events.size(); ++i)
		{
			nlohmann::ordered_json& binding = events[i];
			ImGui::PushID(int(i));
			changed |= Select("Event", binding["event"].get_ref<std::string&>(),
				{"OnClick", "OnValueChanged", "OnSubmit", "OnCancel", "OnPointerEnter", "OnPointerExit", "OnPointerDown", "OnPointerUp",
					"OnDoubleClick", "OnFocus", "OnBlur", "OnNavigate", "OnSelect", "OnDeselect", "OnBeginDrag", "OnDrag", "OnEndDrag",
					"OnDrop", "OnScroll", "OnTextChanged", "OnEndEdit"});
			changed |= Inspector::SceneField("Target", binding["target"].get_ref<std::string&>(), {}, "object", "");
			changed |= ImGui::InputTextWithHint("Method", "Public method on target", &binding["method"].get_ref<std::string&>());
			bool remove = ImGui::SmallButton("Remove event");
			ImGui::PopID();
			if (remove)
			{
				events.erase(i);
				return true;
			}
		}
		return changed;
	}
	void PreserveRect(ModuleUI& ui, GameObject* child, GameObject* parent)
	{
		ComponentUI* transform = Part(child, UI_RECTTRANSFORM);
		UI::Element* item = ui.Lookup(child->uuid);
		UI::Element* target = ui.Lookup(parent->uuid);
		ComponentUI* element = Part(child, UI_LAYOUTELEMENT);
		bool driven = Part(parent, UI_LAYOUTGROUP) || Part(parent, UI_GRIDLAYOUTGROUP);
		if (!transform || !item || (driven && !(element && element->properties.value("ignore", false))))
			return;
		UI::Rect box;
		float scale = 0;
		if (target)
		{
			box = target->box;
			scale = target->scale;
		}
		else
		{
			for (UI::Canvas& canvas : ui.canvases)
				if (canvas.root == parent)
				{
					box = canvas.area;
					scale = canvas.scale;
				}
		}
		nlohmann::ordered_json& p = transform->properties;
		float sx = p.value("scaleX", 1.f), sy = p.value("scaleY", 1.f);
		if (scale <= 0 || sx <= 0 || sy <= 0)
			return;
		UI::Rect b = item->box;
		float l = p.value("minX", .5f), r = p.value("maxX", .5f), t = p.value("maxY", .5f), bottom = p.value("minY", .5f);
		float px = p.value("pivotX", .5f), py = p.value("pivotY", .5f);
		float x = b.x + px * b.w - box.x - box.w * std::lerp(l, r, px);
		float y = box.y + box.h * (1 - std::lerp(bottom, t, py)) - b.y - (1 - py) * b.h;
		UI::Styles::Override(*transform,
			{{"x", x / scale}, {"y", y / scale}, {"width", (b.w / sx - box.w * (r - l)) / scale},
				{"height", (b.h / sy - box.h * (t - bottom)) / scale}});
	}
	// Gives each node its own value back when the user cancels the object picker.
	static bool RestoreNodes(CO_TYPE type, const std::string& key, const std::vector<GameObject*>& selection)
	{
		Json saved = Json::array();
		for (GameObject* node : selection)
		{
			const ComponentUI* part = Part(node, type, true);
			saved.push_back({{"value", part->properties.at(key)}, {"overridden", part->overrides.contains(key)}});
		}
		if (!Inspector::ObjectPicker::Instance().Restore(saved))
			return false;
		for (size_t i = 0; i < selection.size(); ++i)
		{
			const Json& state = saved.at(i);
			UI::Styles::Override(*Part(selection[i], type, true), {{key, state.at("value")}}, !state.at("overridden").get<bool>());
		}
		return true;
	}
	void Fields(CO_TYPE type, const std::vector<GameObject*>& selection)
	{
		GameObject* first = selection.front();
		nlohmann::ordered_json fields = Part(first, type, true)->properties;
		nlohmann::ordered_json defaults = UI::Defaults(type);
		bool driven = Part(first->parent, UI_LAYOUTGROUP) || Part(first->parent, UI_GRIDLAYOUTGROUP);
		if (type == UI_RECTTRANSFORM)
		{
			if (driven)
				ImGui::TextDisabled("Position controlled by layout");
			else if (ImGui::Button("Anchor presets"))
				ImGui::OpenPopup("Anchors");
			if (ImGui::BeginPopup("Anchors"))
			{
				for (int row = 0; row < 4; ++row)
					for (int col = 0; col < 4; ++col)
					{
						if (col)
							ImGui::SameLine();
						ImGui::PushID(row * 4 + col);
						const char* label = "+";
						if (col == 3)
							label = "<>";
						else if (row == 3)
							label = "^v";
						if (ImGui::Button(label, {34, 30}))
						{
							for (GameObject* n : selection)
							{
								Json patch = {{"minX", col == 3 ? 0.f : col * .5f}, {"maxX", col == 3 ? 1.f : col * .5f},
									{"minY", row == 3 ? 0.f : 1.f - row * .5f}, {"maxY", row == 3 ? 1.f : 1.f - row * .5f}};
								if (col == 3)
									patch["width"] = 0.f;
								if (row == 3)
									patch["height"] = 0.f;
								UI::Styles::Override(*Part(n, type, true), patch);
							}
							ImGui::CloseCurrentPopup();
						}
						ImGui::PopID();
					}
				ImGui::EndPopup();
			}
		}
		ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .54f);
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& kEntry : fields.items())
		{
			const std::string& k = kEntry.key();
			nlohmann::ordered_json& value = kEntry.value();
			ImGui::PushID(k.c_str());
			const char* label = k.c_str();
			bool edit = false, reset = false;
			ImGui::BeginDisabled(type == UI_RECTTRANSFORM && driven && (k == "x" || k == "y"));
			nlohmann::ordered_json v = value;
			Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
			picker.Watch();
			if (v.is_boolean())
				edit = ImGui::Checkbox(label, &v.get_ref<bool&>());
			else if (defaults.at(k).is_number_float())
			{
				float number = v.get<float>();
				edit = ImGui::DragNumber(label, &number, .05f, -100000, 100000, "", ImGuiSliderFlags_AlwaysClamp);
				v = number;
			}
			else if (v.is_number())
			{
				int number = v.get<int>();
				edit = ImGui::DragInt(label, &number, 1, -1000000, 1000000, "%d", ImGuiSliderFlags_AlwaysClamp);
				v = number;
			}
			else if (k.starts_with("sound"))
				edit = AudioEditor::Pick(label, v);
			else if (v.is_string())
				edit = EditText(type, k, v.get_ref<std::string&>());
			else if (k == "events")
				edit = Bindings(v);
			const bool cancelled = RestoreNodes(type, k, selection);
			if (ComponentUI* rect = Part(first, UI_RECTTRANSFORM, true))
			{
				std::string key = k == "color" && type != UI_TEXT ? "background" : k;
				if (rect->inherited.contains(key))
				{
					std::string& id = rect->inherited.at(key);
					Resource* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str());
					ImGui::TextDisabled("From %s", resource ? resource->GetName().c_str() : id.c_str());
				}
			}
			if (ImGui::BeginPopupContextItem("ResetUI"))
			{
				if (ImGui::MenuItem("Reset property"))
				{
					v = defaults.at(k);
					edit = true;
					reset = true;
				}
				ImGui::EndPopup();
			}
			if (edit && !cancelled)
				for (GameObject* n : selection)
				{
					if (k == "mode" && v == "World" && !n->GetComponent(TRANSFORM))
						n->CreateComponent(TRANSFORM);
					UI::Styles::Override(*Part(n, type, true), {{k, v}}, reset);
				}
			ImGui::EndDisabled();
			ImGui::PopID();
		}
		ImGui::PopItemWidth();
	}
	bool SceneTool::Active() const
	{
		return active;
	}

	bool SceneTool::Dragging() const
	{
		return drag >= 0;
	}

	void SceneTool::Toggle()
	{
		active = !active;
		drag = -1;
		target.clear();
	}
	enum HANDLE
	{
		HANDLE_NONE = -1,
		HANDLE_CORNERS = 4, // The first four handles are the corners.
		HANDLE_PIVOT = HANDLE_CORNERS,
		HANDLE_ANCHOR_MIN,
		HANDLE_ANCHOR_MAX,
		HANDLE_BODY
	};
	static std::pair<const char*, const char*> HandleFields(int handle)
	{
		if (handle == HANDLE_PIVOT)
			return {"pivotX", "pivotY"};
		if (handle == HANDLE_ANCHOR_MIN)
			return {"minX", "minY"};
		return {"maxX", "maxY"};
	}
	static GameObject* FindCanvas(GameObject* node)
	{
		if (!node || Part(node, UI_CANVAS))
			return node;
		for (GameObject* child : node->children)
			if (GameObject* canvas = FindCanvas(child))
				return canvas;
		return nullptr;
	}
	static bool IsSnapping(bool snap)
	{
		return snap && !ImGui::GetIO().KeyShift;
	}
	ImVec2 SceneTool::View::ToScreen(float x, float y) const
	{
		return {origin.x + x * scale, origin.y + y * scale};
	}
	float2 SceneTool::View::ToCanvas(const ImVec2& point) const
	{
		return {(point.x - origin.x) / scale, (point.y - origin.y) / scale};
	}
	bool SceneTool::Visible(const UI::Canvas& canvas, GameObject* root) const
	{
		return canvas.root == root || (!isolate && canvas.settings.value("mode", "") == "Overlay");
	}
	void SceneTool::DrawCanvases(ModuleUI& ui, GameObject* root, Camera& camera, int w, int h)
	{
		texture.Resize(w, h);
		texture.Begin();
		float clear[4] = {.012f, .018f, .03f, 1};
		Graphics::Viewport(0, 0, w, h, clear, true);
		for (UI::Canvas& canvas : ui.canvases)
		{
			if (!Visible(canvas, root))
				continue;
			nlohmann::ordered_json mode = canvas.settings["mode"];
			canvas.settings["mode"] = "Overlay";
			ui.renderer.Draw(canvas, w, h, camera);
			canvas.settings["mode"] = mode;
		}
		texture.End();
	}
	void SceneTool::DrawHighlights(const ModuleUI& ui, const SceneProperties& scene, const SceneSettings& settings, GameObject* root,
		const View& view, const UI::Element* selected) const
	{
		if (!settings.gizmos || !settings.outline)
			return;
		auto outline = [&](GameObject* node, const UI::Rect& box)
		{
			if (!node || box.w <= 0 || box.h <= 0 || (scene.hidden && scene.hidden(node)))
				return;
			const SceneHighlight highlight = settings.Highlight(node);
			if (highlight == SceneHighlight::None)
				return;
			const float thickness = highlight == SceneHighlight::Child ? 1.f : 2.f;
			ImGui::GetWindowDrawList()->AddRect(view.ToScreen(box.x, box.y), view.ToScreen(box.x + box.w, box.y + box.h),
				SceneSettings::HighlightColor(highlight), 0.f, thickness);
		};
		for (const UI::Canvas& canvas : ui.canvases)
		{
			if (!Visible(canvas, root))
				continue;
			outline(canvas.root, canvas.area);
			for (const UI::Element& item : canvas.items)
			{
				// EditSelected draws the active frame and its handles last.
				if (&item != selected)
					outline(item.node, item.box.Intersect(item.clip));
			}
		}
	}
	void SceneTool::MoveView(const UI::Element* focused, const ImVec2& size, int w, int h, float fit)
	{
		ImGuiIO& io = ImGui::GetIO();
		zoom = std::clamp(zoom * powf(1.12f, io.MouseWheel), .05f, 40.f);
		if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
		{
			pan.x += io.MouseDelta.x;
			pan.y += io.MouseDelta.y;
		}
		if (io.WantTextInput || !ImGui::IsKeyChordPressed(ImGuiKey_F))
			return;
		Focus(focused, size, w, h, fit);
	}
	void SceneTool::Focus(const UI::Element* focused, const ImVec2& size, int w, int h, float fit)
	{
		zoom = 1;
		pan = {};
		if (!focused)
			return;
		const UI::Rect& box = focused->box;
		const float fill = .65f * (std::min)(size.x / (std::max)(box.w, 1.f), size.y / (std::max)(box.h, 1.f));
		zoom = std::clamp(fill / fit, .05f, 40.f);
		pan = {(w * .5f - box.x - box.w * .5f) * fit * zoom, (h * .5f - box.y - box.h * .5f) * fit * zoom};
	}
	void SceneTool::BeginDrag(int handle, const UI::Element& item)
	{
		ComponentUI* transform = Part(item.node, UI_RECTTRANSFORM);
		drag = handle;
		target = item.id;
		start = ImGui::GetMousePos();
		original = transform->properties;
		originalOverrides = transform->overrides;
		originalBox = item.box;
	}
	// Draws the handles and returns the one under the mouse.
	int SceneTool::DrawHandles(const UI::Element& item, const UI::Rect& area, const View& view) const
	{
		ImDrawList* list = ImGui::GetWindowDrawList();
		const ImVec2 mouse = ImGui::GetMousePos();
		const nlohmann::ordered_json& properties = Part(item.node, UI_RECTTRANSFORM)->properties;
		int hit = HANDLE_NONE;
		for (int i = HANDLE_ANCHOR_MAX; i >= 0; --i)
		{
			const bool anchor = i > HANDLE_PIVOT;
			const UI::Rect& box = anchor ? area : item.box;
			float x = float(i % 2), y = float(i / 2);
			if (i >= HANDLE_CORNERS)
			{
				const std::pair<const char*, const char*> fieldXPair = HandleFields(i);
				const char* const& fieldX = fieldXPair.first;
				const char* const& fieldY = fieldXPair.second;
				x = properties.value(fieldX, anchor ? 0.f : .5f);
				y = 1 - properties.value(fieldY, anchor ? 0.f : .5f);
			}
			const ImVec2 handle = view.ToScreen(box.x + box.w * x, box.y + box.h * y);
			list->AddCircleFilled(handle, anchor ? 6.f : 4.f, anchor ? IM_COL32(255, 173, 68, 240) : IM_COL32_WHITE);
			if (hypotf(handle.x - mouse.x, handle.y - mouse.y) <= 7)
				hit = i;
		}
		return hit;
	}
	// The move that brings an edge or the center onto the nearest one of the parent or a sibling.
	float SceneTool::Align(
		const ModuleUI& ui, const UI::Element& item, const UI::Rect& moved, const UI::Rect& area, const View& view, bool horizontal) const
	{
		float best = 5.f / view.scale, correction = 0, guide = 0;
		bool matched = false;
		auto compare = [&](const UI::Rect& other)
		{
			for (float t : {0.f, .5f, 1.f})
				for (float u : {0.f, .5f, 1.f})
				{
					const float edge = horizontal ? moved.x + t * moved.w : moved.y + t * moved.h;
					const float otherEdge = horizontal ? other.x + u * other.w : other.y + u * other.h;
					if (fabsf(edge - otherEdge) >= best)
						continue;
					best = fabsf(edge - otherEdge);
					correction = otherEdge - edge;
					guide = otherEdge;
					matched = true;
				}
		};
		compare(area);
		for (const UI::Canvas& canvas : ui.canvases)
			for (const UI::Element& sibling : canvas.items)
				if (sibling.node != item.node && sibling.node->parent == item.node->parent)
					compare(sibling.box);
		if (matched)
		{
			const ImVec2 from = horizontal ? view.ToScreen(guide, area.y) : view.ToScreen(area.x, guide);
			const ImVec2 to = horizontal ? view.ToScreen(guide, area.y + area.h) : view.ToScreen(area.x + area.w, guide);
			ImGui::GetWindowDrawList()->AddLine(from, to, IM_COL32(69, 229, 198, 250));
		}
		return correction / item.scale;
	}
	void SceneTool::Drag(const ModuleUI& ui, const UI::Element& item, const UI::Rect& area, const View& view)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		ComponentUI* transform = Part(item.node, UI_RECTTRANSFORM);
		nlohmann::ordered_json& properties = transform->properties;
		float dx = (mouse.x - start.x) / (view.scale * item.scale);
		float dy = (start.y - mouse.y) / (view.scale * item.scale);
		if (IsSnapping(snap))
		{
			dx = roundf(dx);
			dy = roundf(dy);
		}
		auto move = [&](const char* key, float by)
		{
			properties[key] = original.value(key, 0.f) + by;
			transform->overrides[key] = true;
		};
		if (drag == HANDLE_BODY)
		{
			if (IsSnapping(snap))
			{
				const UI::Rect moved{originalBox.x + dx * item.scale, originalBox.y - dy * item.scale, originalBox.w, originalBox.h};
				dx += Align(ui, item, moved, area, view, true);
				dy -= Align(ui, item, moved, area, view, false);
			}
			move("x", dx);
			move("y", dy);
		}
		else if (drag < HANDLE_CORNERS)
		{
			const bool right = drag % 2, top = drag < 2;
			const float pivotX = properties.value("pivotX", .5f), pivotY = properties.value("pivotY", .5f);
			move("width", right ? dx : -dx);
			move("height", top ? dy : -dy);
			move("x", dx * (right ? pivotX : 1 - pivotX));
			move("y", dy * (top ? pivotY : 1 - pivotY));
		}
		else
		{
			const UI::Rect& box = drag == HANDLE_PIVOT ? item.box : area;
			const float2 point = view.ToCanvas(mouse);
			const std::pair<const char*, const char*> fieldXPair = HandleFields(drag);
			const char* const& fieldX = fieldXPair.first;
			const char* const& fieldY = fieldXPair.second;
			properties[fieldX] = std::clamp((point.x - box.x) / (std::max)(1.f, box.w), 0.f, 1.f);
			properties[fieldY] = std::clamp(1 - (point.y - box.y) / (std::max)(1.f, box.h), 0.f, 1.f);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			properties = original;
			transform->overrides = originalOverrides;
			drag = HANDLE_NONE;
		}
	}
	void SceneTool::EditSelected(const ModuleUI& ui, const UI::Element& item, const UI::Rect& area, const View& view, bool locked, bool click)
	{
		const ImVec2 low = view.ToScreen(item.box.x, item.box.y);
		const ImVec2 high = view.ToScreen(item.box.x + item.box.w, item.box.y + item.box.h);
		selectionMin = low;
		selectionMax = high;
		ImGui::GetWindowDrawList()->AddRect(low, high, SceneSettings::HighlightColor(SceneHighlight::Selected), 0.f, 2.f);
		if (item.driven || locked)
			return;
		int handle = DrawHandles(item, area, view);
		if (handle == HANDLE_NONE && ImGui::GetIO().KeyAlt && ImRect(low, high).Contains(ImGui::GetMousePos()))
			handle = HANDLE_BODY;
		if (click && handle != HANDLE_NONE)
			BeginDrag(handle, item);
		if (drag != HANDLE_NONE && target == item.id && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1))
			Drag(ui, item, area, view);
	}
	GameObject* SceneTool::Hit(ModuleUI& ui, SceneProperties& scene, GameObject* root, const View& view) const
	{
		const float2 point = view.ToCanvas(ImGui::GetMousePos());
		GameObject* hit = root;
		for (UI::Canvas& canvas : ui.canvases)
		{
			if (canvas.root != root)
				continue;
			for (UI::Element& item : canvas.items)
				if (item.box.Contains(point.x, point.y) && item.clip.Contains(point.x, point.y) && !(scene.hidden && scene.hidden(item.node)))
					hit = item.node;
		}
		return hit;
	}
	bool SceneTool::Draw(ModuleUI& ui, SceneProperties& scene, Camera& camera, ImVec2 size, bool input, const SceneSettings& sceneSettings)
	{
		selectionMin = selectionMax = {};
		if (!active || !Graphics::Recording())
			return false;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			drag = HANDLE_NONE;
		if (input)
			ImGui::InvisibleButton("##CanvasArea", size);
		else
			ImGui::Dummy(size);
		const bool hovered = input && ImGui::IsItemHovered();
		GameObject* selected = scene.GetSelectedGO();
		Inspector::ReferencePick& reference = EditorProperties::Instance()->referencePick;
		GameObject* root = UI::CanvasOf(selected);
		ImDrawList* list = ImGui::GetWindowDrawList();
		if (!root)
			root = FindCanvas(scene.root);
		const bool preview = !root && scene.root && scene.root->children.size() == 1 && Part(scene.root->children.front(), UI_RECTTRANSFORM);
		if (preview)
			root = scene.root;
		if (!root)
		{
			reference.Point(nullptr, hovered);
			reference.locate.clear();
			const char* hint = "Create a Canvas in Find";
			list->AddText({origin.x + (size.x - ImGui::CalcTextSize(hint).x) * .5f, origin.y + size.y * .5f}, IM_COL32_WHITE, hint);
			return true;
		}
		const nlohmann::ordered_json settings = preview ? UI::Defaults(UI_CANVAS) : Part(root, UI_CANVAS, true)->properties;
		const int w = std::clamp(settings.value("width", 1920), 1, 4096), h = std::clamp(settings.value("height", 1080), 1, 4096);
		if (preview)
			ui.PreviewPrefab(root, w, h);
		else
			ui.Frame(scene.root, w, h, camera);
		DrawCanvases(ui, root, camera, w, h);
		const UI::Element* item = selected ? ui.Lookup(selected->uuid) : nullptr;
		const float fit = .9f * (std::min)(size.x / w, size.y / h);
		if (!reference.locate.empty())
		{
			if (reference.locate == root->uuid)
				Focus(nullptr, size, w, h, fit);
			else if (const UI::Element* element = ui.Lookup(reference.locate))
				Focus(element, size, w, h, fit);
			reference.locate.clear();
		}
		else if (hovered)
			MoveView(item, size, w, h, fit);
		const float scale = fit * zoom;
		const View view{{origin.x + (size.x - w * scale) * .5f + pan.x, origin.y + (size.y - h * scale) * .5f + pan.y}, scale};
		const ImVec2 corner = view.ToScreen(float(w), float(h));
		list->AddImage((ImTextureID)Graphics::UiTexture(texture.GetTexture()), view.origin, corner, {0, 1}, {1, 0});
		list->AddRect(view.origin, corner, IM_COL32(144, 168, 200, 255));
		DrawHighlights(ui, scene, sceneSettings, root, view, item);
		const bool click = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		const bool picking = reference.Active();
		if (picking)
		{
			const bool overCanvas = hovered && ImRect(view.origin, corner).Contains(ImGui::GetMousePos());
			reference.Point(overCanvas ? Hit(ui, scene, root, view) : nullptr, hovered);
		}
		const std::string id = reference.Highlight();
		if (!id.empty())
		{
			if (const UI::Element* element = ui.Lookup(id))
			{
				const UI::Rect& box = element->box;
				list->AddRect(view.ToScreen(box.x, box.y), view.ToScreen(box.x + box.w, box.y + box.h), IM_COL32(255, 164, 64, 255), 0.f, 2.f);
			}
		}
		if (picking)
			return true;
		if (item && Part(selected, UI_RECTTRANSFORM) && !(scene.hidden && scene.hidden(selected)))
		{
			const UI::Element* parent = ui.Lookup(selected->parent->uuid);
			const UI::Rect area = parent ? parent->box : UI::Rect{0, 0, float(w), float(h)};
			EditSelected(ui, *item, area, view, scene.locked && scene.locked(selected), click);
		}
		if (click && drag == HANDLE_NONE)
		{
			GameObject* hit = Hit(ui, scene, root, view);
			scene.Select(hit, ImGui::GetIO().KeyCtrl);
			UI::Element* picked = ui.Lookup(hit->uuid);
			if (picked && !picked->driven && !(scene.locked && scene.locked(hit)))
				BeginDrag(HANDLE_BODY, *picked);
		}
		return true;
	}
} // namespace UIEditor
