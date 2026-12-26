#include "UIEditor.h"
#include "GameObject.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "Camera.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include "imgui_internal.h"

namespace UIEditor
{
	using UI::Json;
	using UI::Part;
	static const std::map<std::string, std::vector<std::string>> choices = {
		{"mode", {"Overlay", "Camera", "World", "Texture"}},
		{"scaling", {"Screen", "Constant", "Physical", "Custom"}},
		{"backend", {"Project", "GPU", "CPU"}},
		{"direction", {"Horizontal", "Vertical", "Radial"}},
		{"align", {"Left", "Center", "Right", "Start", "End"}},
		{"vertical", {"Top", "Center", "Bottom"}},
		{"shape", {"Rectangle", "Circle"}},
		{"imageType", {"Simple", "Sliced", "Tiled", "Filled"}},
		{"navigation", {"Automatic", "Horizontal", "Vertical", "Explicit", "None"}},
		{"validation", {"Text", "Integer"}},
		{"overflow", {"Visible", "Clip", "Ellipsis"}}};
	static bool Select(const char* label, std::string& value, const std::vector<std::string>& values)
	{
		bool edited = false;
		if (ImGui::BeginCombo(label, value.c_str()))
		{
			for (auto& item : values)
				if (ImGui::Selectable(item.c_str(), item == value))
				{
					value = item;
					edited = true;
				}
			ImGui::EndCombo();
		}
		return edited;
	}
	static bool NodeField(const char* label, std::string& value)
	{
		bool edited = false;
		auto root = SceneProperties::Instance()->root;
		auto lookup = Scripts::Find(root, value);
		if (ImGui::BeginCombo(label, lookup ? lookup->name.c_str() : "None"))
		{
			if (ImGui::Selectable("None"))
			{
				edited = true;
				value.clear();
			}
			auto visit = [&](auto& self, GameObject* node) -> void
			{
				ImGui::PushID(node);
				if (ImGui::Selectable(node->name.c_str(), node == lookup))
				{
					edited = true;
					value = node->uuid;
				}
				for (auto* c : node->children)
					self(self, c);
				ImGui::PopID();
			};
			visit(visit, root);
			ImGui::EndCombo();
		}
		return edited;
	}
	static bool EditText(CO_TYPE type, const std::string& key, std::string& value)
	{
		auto label = key.c_str();
		if (choices.contains(key))
			return Select(label, value, choices.at(key));
		if (key == "group" || key == "canvas" || key == "camera" || (key == "target" && type != UI_CANVAS) ||
			((key == "up" || key == "down" || key == "left" || key == "right") && type != UI_SAFEAREA))
			return NodeField(label, value);
		using R = RESOURCE_TYPE;
		static const std::map<std::string, R> resources = {
			{"style", R::UI_STYLE},			{"texture", R::TEXTURE},  {"atlas", R::UI_ATLAS},
			{"font", R::UI_FONT},			{"fallback", R::UI_FONT}, {"target", R::RENDER_TEXTURE},
			{"animation", R::UI_ANIMATION}, {"prefab", R::PREFAB},	  {"material", R::MATERIAL}};
		if (!resources.contains(key))
			return ImGui::InputText(label, &value);
		auto* pool = ResourceProperties::Instance();
		auto* selected = pool->Find<Resource>(value.c_str());
		bool changed = false;
		if (ImGui::BeginCombo(label, selected ? selected->GetName().c_str() : "None"))
		{
			if (ImGui::Selectable("None"))
			{
				value.clear();
				changed = true;
			}
			for (auto& [id, r] : pool->resources)
			{
				if (!r || (r->GetType() != resources.at(key) && !(key == "texture" && r->GetType() == R::RENDER_TEXTURE)))
					continue;
				if (ImGui::Selectable((r->GetName() + "##" + id).c_str(), value == id))
				{
					value = id;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		return changed;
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
			auto& binding = events[i];
			ImGui::PushID(int(i));
			changed |=
				Select("Event", binding["event"].get_ref<std::string&>(),
					   {"OnClick",	   "OnValueChanged", "OnSubmit",  "OnCancel", "OnPointerEnter", "OnPointerExit", "OnPointerDown",
						"OnPointerUp", "OnDoubleClick",	 "OnFocus",	  "OnBlur",	  "OnNavigate",		"OnSelect",		 "OnDeselect",
						"OnBeginDrag", "OnDrag",		 "OnEndDrag", "OnDrop",	  "OnScroll",		"OnTextChanged", "OnEndEdit"});
			changed |= NodeField("Target", binding["target"].get_ref<std::string&>());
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
		auto* transform = Part(child, UI_RECTTRANSFORM);
		auto* item = ui.Lookup(child->uuid);
		auto* target = ui.Lookup(parent->uuid);
		auto* element = Part(child, UI_LAYOUTELEMENT);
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
			for (auto& canvas : ui.canvases)
				if (canvas.root == parent)
				{
					box = canvas.area;
					scale = canvas.scale;
				}
		}
		auto& p = transform->properties;
		float sx = p.value("scaleX", 1.f), sy = p.value("scaleY", 1.f);
		if (scale <= 0 || sx <= 0 || sy <= 0)
			return;
		auto b = item->box;
		float l = p.value("minX", .5f), r = p.value("maxX", .5f), t = p.value("maxY", .5f), bottom = p.value("minY", .5f);
		float px = p.value("pivotX", .5f), py = p.value("pivotY", .5f);
		float x = b.x + px * b.w - box.x - box.w * std::lerp(l, r, px);
		float y = box.y + box.h * (1 - std::lerp(bottom, t, py)) - b.y - (1 - py) * b.h;
		UI::Styles::Override(*transform, {{"x", x / scale},
										  {"y", y / scale},
										  {"width", (b.w / sx - box.w * (r - l)) / scale},
										  {"height", (b.h / sy - box.h * (t - bottom)) / scale}});
	}
	void Fields(CO_TYPE type, const std::vector<GameObject*>& selection)
	{
		auto* first = selection.front();
		auto fields = Part(first, type, true)->properties;
		auto defaults = UI::Defaults(type);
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
						if (ImGui::Button(col == 3 ? "<>" : row == 3 ? "^v" : "+", {34, 30}))
						{
							for (auto n : selection)
							{
								auto& p = Part(n, type, true)->properties;
								p["minX"] = col == 3 ? 0.f : col * .5f;
								p["maxX"] = col == 3 ? 1.f : col * .5f;
								p["minY"] = row == 3 ? 0.f : 1.f - row * .5f;
								p["maxY"] = row == 3 ? 1.f : 1.f - row * .5f;
								if (col == 3)
									p["width"] = 0;
								if (row == 3)
									p["height"] = 0;
							}
							ImGui::CloseCurrentPopup();
						}
						ImGui::PopID();
					}
				ImGui::EndPopup();
			}
		}
		ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .54f);
		for (auto& [k, value] : fields.items())
		{
			ImGui::PushID(k.c_str());
			auto label = k.c_str();
			bool edit = false, reset = false;
			ImGui::BeginDisabled(type == UI_RECTTRANSFORM && driven && (k == "x" || k == "y"));
			auto v = value;
			if (v.is_boolean())
				edit = ImGui::Checkbox(label, &v.get_ref<bool&>());
			else if (defaults.at(k).is_number_float())
			{
				float number = v.get<float>();
				edit = ImGui::DragFloat(label, &number, .05f, -100000, 100000, "%.3f", ImGuiSliderFlags_AlwaysClamp);
				v = number;
			}
			else if (v.is_number())
			{
				int number = v.get<int>();
				edit = ImGui::DragInt(label, &number, 1, -1000000, 1000000, "%d", ImGuiSliderFlags_AlwaysClamp);
				v = number;
			}
			else if (v.is_string())
				edit = EditText(type, k, v.get_ref<std::string&>());
			else if (k == "events")
				edit = Bindings(v);
			if (auto* rect = Part(first, UI_RECTTRANSFORM, true))
			{
				auto key = k == "color" && type != UI_TEXT ? "background" : k;
				if (rect->inherited.contains(key))
				{
					auto& id = rect->inherited.at(key);
					auto* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str());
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
			if (edit)
				for (auto n : selection)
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
	void SceneTool::Toolbar()
	{
		if (ImGui::SmallButton(active ? "3D" : "2D / Rect"))
		{
			active = !active;
			drag = -1;
			target.clear();
		}
		if (active)
		{
			ImGui::SameLine();
			ImGui::Checkbox("Snap", &snap);
			ImGui::SameLine();
			ImGui::Checkbox("Isolate", &isolate);
		}
	}
	bool SceneTool::Draw(ModuleUI& ui, SceneProperties& scene, Camera& camera, ImVec2 size)
	{
		if (!active || !Graphics::Recording())
			return false;
		auto origin = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##CanvasArea", size);
		auto* selected = scene.GetSelectedGO();
		auto* root = UI::CanvasOf(selected);
		auto* list = ImGui::GetWindowDrawList();
		auto& io = ImGui::GetIO();
		if (!root)
		{
			auto find = [&](auto& self, GameObject* node) -> GameObject*
			{
				if (!node)
					return nullptr;
				if (Part(node, UI_CANVAS))
					return node;
				for (auto* c : node->children)
					if (auto p = self(self, c))
						return p;
				return nullptr;
			};
			root = find(find, scene.root);
		}
		bool preview = !root && scene.root && scene.root->children.size() == 1 && Part(scene.root->children.front(), UI_RECTTRANSFORM);
		if (preview)
			root = scene.root;
		if (!root)
		{
			list->AddText({origin.x + 16, origin.y + 16}, IM_COL32_WHITE, "Create a Canvas in the Hierarchy");
			return true;
		}
		auto p = preview ? UI::Defaults(UI_CANVAS) : Part(root, UI_CANVAS, true)->properties;
		int w = std::clamp(p.value("width", 1920), 1, 4096), h = std::clamp(p.value("height", 1080), 1, 4096);
		if (preview)
			ui.PreviewPrefab(root, w, h);
		else
			ui.Frame(scene.root, w, h, camera);
		texture.Resize(w, h);
		texture.Begin();
		float clear[4] = {.012f, .018f, .03f, 1};
		Graphics::Viewport(0, 0, w, h, clear, true);
		for (auto& canvas : ui.canvases)
		{
			if (canvas.root != root && (isolate || canvas.settings.value("mode", "") != "Overlay"))
				continue;
			auto mode = canvas.settings["mode"];
			canvas.settings["mode"] = "Overlay";
			ui.renderer.Draw(canvas, w, h, camera);
			canvas.settings["mode"] = mode;
		}
		texture.End();
		bool hovered = ImGui::IsItemHovered();
		float fit = .9f * std::min(size.x / w, size.y / h);
		if (hovered)
		{
			zoom = std::clamp(zoom * powf(1.12f, io.MouseWheel), .05f, 40.f);
			if (ImGui::IsMouseDown(2))
			{
				pan.x += io.MouseDelta.x;
				pan.y += io.MouseDelta.y;
			}
			if (ImGui::IsKeyPressed(ImGuiKey_F))
			{
				zoom = 1;
				pan = {};
				if (selected)
					if (auto item = ui.Lookup(selected->uuid))
					{
						auto b = item->box;
						zoom = std::clamp(.65f * std::min(size.x / std::max(b.w, 1.f), size.y / std::max(b.h, 1.f)) / fit, .05f, 40.f);
						pan = {(w * .5f - b.x - b.w * .5f) * fit * zoom, (h * .5f - b.y - b.h * .5f) * fit * zoom};
					}
			}
		}
		float z = fit * zoom;
		ImVec2 a{origin.x + (size.x - w * z) * .5f + pan.x, origin.y + (size.y - h * z) * .5f + pan.y};
		auto point = [&](float x, float y) { return ImVec2{a.x + x * z, a.y + y * z}; };
		list->AddImage((ImTextureID)Graphics::UiTexture(texture.GetTexture()), a, point(float(w), float(h)), {0, 1}, {1, 0});
		list->AddRect(a, point(float(w), float(h)), IM_COL32(144, 168, 200, 255));
		bool click = hovered && ImGui::IsMouseClicked(0);
		auto m = io.MousePos;
		auto item = selected ? ui.Lookup(selected->uuid) : nullptr;
		if (item && Part(selected, UI_RECTTRANSFORM))
		{
			auto& props = Part(selected, UI_RECTTRANSFORM)->properties;
			auto b = item->box;
			auto lo = point(b.x, b.y), hi = point(b.x + b.w, b.y + b.h);
			list->AddRect(lo, hi, IM_COL32(67, 192, 255, 255), 0.f, 2.f);
			bool writable = !item->driven && !(scene.locked && scene.locked(selected));
			auto parent = ui.Lookup(selected->parent->uuid);
			auto pr = parent ? parent->box : UI::Rect{0, 0, float(w), float(h)};
			for (int i = 6; i >= 0 && writable; --i)
			{
				auto handle = point(b.x + (i % 2) * b.w, b.y + ((i / 2) % 2) * b.h);
				if (i == 4)
					handle = point(b.x + b.w * props.value("pivotX", .5f), b.y + b.h * (1 - props.value("pivotY", .5f)));
				if (i >= 5)
					handle = point(pr.x + pr.w * props.value(i == 5 ? "minX" : "maxX", 0.f),
								   pr.y + pr.h * (1 - props.value(i == 5 ? "minY" : "maxY", 0.f)));
				list->AddCircleFilled(handle, i >= 5 ? 6.f : 4.f, i >= 5 ? IM_COL32(255, 173, 68, 240) : IM_COL32_WHITE);
				if (click && hypotf(handle.x - m.x, handle.y - m.y) <= 7)
					drag = i;
			}
			if (click && writable && drag == -1 && ImRect(lo, hi).Contains(m) && io.KeyAlt)
				drag = 7;
			if (click && drag != -1)
			{
				target = selected->uuid;
				start = m;
				original = props;
				originalBox = b;
				originalOverrides = Part(selected, UI_RECTTRANSFORM)->overrides;
			}
			if (drag != -1 && target == selected->uuid && writable && ImGui::IsMouseDragging(0, 1))
			{
				auto offset = [&](float delta)
				{
					float v = delta / (z * item->scale);
					return snap && !io.KeyShift ? roundf(v) : v;
				};
				float dx = offset(m.x - start.x), dy = offset(start.y - m.y);
				auto* transform = Part(selected, UI_RECTTRANSFORM);
				auto move = [&](const char* k, float by)
				{
					props[k] = original.value(k, 0.f) + by;
					transform->overrides[k] = true;
				};
				if (drag == 7)
				{
					if (snap && !io.KeyShift)
					{
						const UI::Rect moved{originalBox.x + dx * item->scale, originalBox.y - dy * item->scale, originalBox.w,
											 originalBox.h};
						auto align = [&](bool horizontal)
						{
							float best = 5.f / z, correction = 0, guide = 0;
							bool matched = false;
							auto compare = [&](UI::Rect other)
							{
								for (float t : {0.f, .5f, 1.f})
									for (float u : {0.f, .5f, 1.f})
									{
										float edge = horizontal ? moved.x + t * moved.w : moved.y + t * moved.h;
										float targetEdge = horizontal ? other.x + u * other.w : other.y + u * other.h;
										if (fabsf(edge - targetEdge) >= best)
											continue;
										best = fabsf(edge - targetEdge);
										correction = targetEdge - edge;
										guide = targetEdge;
										matched = true;
									}
							};
							compare(pr);
							for (auto& cv : ui.canvases)
								for (auto& sibling : cv.items)
									if (sibling.node != selected && sibling.node->parent == selected->parent)
										compare(sibling.box);
							if (matched)
							{
								auto from = horizontal ? point(guide, pr.y) : point(pr.x, guide);
								auto to = horizontal ? point(guide, pr.y + pr.h) : point(pr.x + pr.w, guide);
								list->AddLine(from, to, IM_COL32(69, 229, 198, 250));
							}
							return correction / item->scale;
						};
						dx += align(true);
						dy -= align(false);
					}
					move("x", dx);
					move("y", dy);
				}
				else if (drag < 4)
				{
					float px = props.value("pivotX", .5f), py = props.value("pivotY", .5f);
					move("width", drag % 2 ? dx : -dx);
					move("height", drag < 2 ? dy : -dy);
					move("x", dx * (drag % 2 ? px : 1 - px));
					move("y", dy * (drag < 2 ? py : 1 - py));
				}
				else
				{
					bool pivot = drag == 4;
					auto ref = pivot ? b : pr;
					props[pivot		  ? "pivotX"
						  : drag == 5 ? "minX"
									  : "maxX"] = std::clamp(((m.x - a.x) / z - ref.x) / std::max(1.f, ref.w), 0.f, 1.f);
					props[pivot		  ? "pivotY"
						  : drag == 5 ? "minY"
									  : "maxY"] = std::clamp(1 - ((m.y - a.y) / z - ref.y) / std::max(1.f, ref.h), 0.f, 1.f);
				}
				if (ImGui::IsKeyPressed(ImGuiKey_Escape))
				{
					props = original;
					transform->overrides = originalOverrides;
					drag = -1;
				}
			}
		}
		if (click && drag == -1)
		{
			GameObject* hit = root;
			for (auto& canvas : ui.canvases)
				if (canvas.root == root)
					for (auto& it : canvas.items)
					{
						float x = (m.x - a.x) / z, y = (m.y - a.y) / z;
						if (it.box.Contains(x, y) && it.clip.Contains(x, y) && !(scene.hidden && scene.hidden(it.node)))
							hit = it.node;
					}
			scene.Select(hit, io.KeyCtrl);
			if (auto picked = ui.Lookup(hit->uuid); picked && !picked->driven && !(scene.locked && scene.locked(hit)))
			{
				drag = 7;
				target = hit->uuid;
				start = m;
				original = Part(hit, UI_RECTTRANSFORM)->properties;
				originalBox = picked->box;
				originalOverrides = Part(hit, UI_RECTTRANSFORM)->overrides;
			}
		}
		if (!ImGui::IsMouseDown(0))
			drag = -1;
		return true;
	}
} // namespace UIEditor
