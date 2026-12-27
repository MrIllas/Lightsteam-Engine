#include "InspectorComponents.h"
#include "WindowCodeEditor.h"
#include "ComponentScript.h"
#include "ComponentCamera.h"
#include "ComponentMeshRenderer.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "ModuleResources.h"
#include "GameObject.h"
#include "Physics.h"
#include "GameConfig.h"
#include <algorithm>
#include <stdexcept>

namespace Inspector
{
	namespace
	{
		bool HiddenKey(const std::string& key)
		{
			return key == "UUID" || key == "Type" || key == "Active" || key == "Entries" || key == "instanceId" || key == "shape" ||
				   key == "enabled" || key == "Model Uuid";
		}
		std::string Title(const std::string& key)
		{
			if (key == "Mesh Uuid") return "Mesh";
			if (key == "Material Uuid") return "Material";
			if (key == "connected") return "Connected to";
			if (key == "trigger") return "Is Trigger";
			if (key == "fov") return "Field of View";
			if (key == "aspectMode") return "Aspect Ratio";
			if (key == "near") return "Near Clip";
			if (key == "far") return "Far Clip";
			if (key == "viewport") return "X / Y / W / H";
			return Label(key);
		}
		bool Reference(const std::string& key, Json& value, bool mixed)
		{
			auto id = value.get<std::string>();
			bool joint = key == "connected";
			auto* resources = ResourceProperties::Instance();
			auto* root = SceneProperties::Instance()->root;
			auto* object = joint && !id.empty() ? Scripts::Find(root, id) : nullptr;
			auto* asset = resources->Find<Resource>(id.c_str());
			auto type = key == "Mesh Uuid" ? RESOURCE_TYPE::MESH : RESOURCE_TYPE::MATERIAL;
			if (key == "skybox") type = RESOURCE_TYPE::SKYBOX;
			if (key == "targetTexture") type = RESOURCE_TYPE::RENDER_TEXTURE;
			std::string preview = "Missing / runtime instance";
			if (mixed) preview = "-";
			else if (id.empty()) preview = "None";
			else if (object) preview = object->name;
			else if (asset) preview = asset->GetName();
			auto assign = [&](const std::string& uuid)
			{
				if (uuid.empty())
					value = "";
				else if (joint)
				{
					if (Scripts::Find(root, uuid)) value = uuid;
				}
				else if (auto* a = resources->Find<Resource>(uuid.c_str()); a && a->GetType() == type)
					value = uuid;
			};
			if (ImGui::BeginCombo("##Reference", preview.c_str()))
			{
				if (ImGui::Selectable("None", id.empty())) assign("");
				if (joint)
				{
					for (auto& row : Scripts::Snapshot(root))
					{
						std::string uuid = row.at("UUID");
						if (ImGui::Selectable((row.value("Name", "") + "##" + uuid).c_str(), id == uuid)) assign(uuid);
					}
				}
				else
					for (auto& [uuid, a] : resources->resources)
					{
						if (!a || a->GetType() != type) continue;
						auto name = a->GetName();
						if (name.empty()) name = uuid;
						if (ImGui::Selectable((name + "##" + uuid).c_str(), id == uuid)) assign(uuid);
					}
				ImGui::EndCombo();
			}
			if (ImGui::BeginDragDropTarget())
			{
				const char* payload = "ContentBrowserItem";
				if (joint) payload = "Nodes";
				else if (type == RESOURCE_TYPE::MESH) payload = "MeshCFF";
				if (auto p = ImGui::AcceptDragDropPayload(payload)) assign(static_cast<const char*>(p->Data));
				ImGui::EndDragDropTarget();
			}
			if (!joint && !id.empty() && (!asset || asset->GetType() != type))
				ImGui::TextColored({1, .6f, .2f, 1}, "Missing asset");
			return value != id;
		}
	} // namespace

	bool Objects::Control(const std::string& key, const Json& shape, const std::vector<Json*>& cells, float delta)
	{
		Json before = *cells.front(), value = before;
		const bool mixed = std::ranges::any_of(cells, [&](auto* v) { return *v != before; });
		bool changed = false;
		const bool script = shape.is_object();
		auto kind = script ? shape.value("kind", "") : "";
		if (value.is_boolean())
		{
			bool on = value;
			changed = Toggle("##Value", on, mixed);
			value = on;
		}
		else if (!script && (key == "Mesh Uuid" || key == "Material Uuid" || key == "connected" || key == "skybox" || key == "targetTexture"))
			changed = Reference(key, value, mixed);
		else if (!script && key == "constraints")
		{
			int bits = value;
			for (int i = 0; i < 6; ++i)
			{
				if (i % 3)
					ImGui::SameLine();
				else
				{
					ImGui::TextUnformatted(i ? "Rotation" : "Position");
					ImGui::SameLine();
				}
				ImGui::PushID(i);
				int flag = 1 << i;
				bool enabled = bits & flag;
				const char* axes[] = {"X", "Y", "Z"};
				const bool differs = std::ranges::any_of(cells, [&](auto* v) { return ((v->template get<int>() ^ bits) & flag) != 0; });
				if (Toggle(axes[i % 3], enabled, differs))
				{
					for (auto* v : cells)
						*v = (v->template get<int>() & ~flag) | (enabled ? flag : 0);
					changed = true;
				}
				ImGui::PopID();
			}
			return changed;
		}
		else if (!script && (key == "Normals" || key == "type" || key == "direction"))
		{
			static const char* normals[] = {"Off", "Vertex", "Face", "Both"};
			static const char* light[] = {"Directional", "Point", "Spot"};
			static const char* axis[] = {"X", "Y", "Z"};
			auto choices = light;
			int count = IM_ARRAYSIZE(light);
			if (key == "Normals")
			{
				choices = normals;
				count = IM_ARRAYSIZE(normals);
			}
			else if (key == "direction")
			{
				choices = axis;
				count = IM_ARRAYSIZE(axis);
			}
			int index = 0;
			if (key == "type")
			{
				for (int j = 0; j < count; ++j)
					if (value == choices[j]) index = j;
			}
			else
				index = value;
			if (mixed) index = -1;
			changed = ImGui::Combo("##Choice", &index, choices, count);
			if (changed) value = key == "type" ? Json(choices[index]) : Json(index);
		}
		else if (!script && (key == "projection" || key == "aspectMode" || key == "clearFlags" || key == "renderMode"))
		{
			const char* choices = "Perspective\0Orthographic\0";
			if (key == "aspectMode") choices = "Automatic\0" "16:9\0" "16:10\0" "4:3\0" "21:9\0" "1:1\0Custom\0";
			if (key == "clearFlags") choices = "Solid Color\0Skybox\0Depth Only\0Don't Clear\0";
			if (key == "renderMode") choices = "Main Only\0Always\0Render Texture\0";
			int index = mixed ? -1 : value.get<int>();
			changed = ImGui::Combo("##Choice", &index, choices);
			if (changed) value = index;
		}
		else if (!script && key == "cullingMask")
		{
			unsigned bits = value.get<int>();
			const char* preview = "Custom";
			if (mixed) preview = "-";
			else if (bits == 0) preview = "Nothing";
			else if (bits == ~0u) preview = "Everything";
			if (ImGui::BeginCombo("##Mask", preview))
			{
				if (ImGui::Selectable("Everything"))
				{
					bits = ~0u;
					changed = true;
				}
				if (ImGui::Selectable("Nothing"))
				{
					bits = 0;
					changed = true;
				}
				for (int i = 0; i < 32; ++i)
				{
					auto label = std::to_string(i);
					if (cameraLayers) label += "  " + cameraLayers->layers[i];
					if (ImGui::Selectable(label.c_str(), (bits & (1u << i)) != 0, ImGuiSelectableFlags_NoAutoClosePopups))
					{
						bits ^= 1u << i;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			value = int(bits);
		}
		else if (!script && (key == "background" || key == "viewport"))
		{
			float v[4] = {value.at(0), value.at(1), value.at(2), value.at(3)};
			if (key == "background") changed = ImGui::ColorEdit4("##Color", v);
			else changed = ImGui::DragFloat4("##Rect", v, .005f, 0, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			for (int i = 0; i < 4; ++i) value[i] = v[i];
		}
		else if (!script && key == "color")
		{
			float rgb[] = {value.at(0), value.at(1), value.at(2)};
			changed = ImGui::ColorEdit3("##Value", rgb, ImGuiColorEditFlags_Float);
			for (int i = 0; i < 3; ++i)
				value[i] = rgb[i];
		}
		else if ((!script && (value.is_array() || value.is_object())) || (kind == "vector" && shape.value("name", "") != "Color"))
		{
			std::vector<std::string> axes = {"X", "Y", "Z"};
			if (script) axes = shape.at("axes").get<std::vector<std::string>>();
			bool integer = script && shape.value("integral", false);
			double minimum = integer ? -2147483648. : -1e30;
			if (key == "size") minimum = .0001;
			return Vector(cells, axes, delta, integer, minimum);
		}
		else if (value.is_number() && (!script || (!shape.value("range", false) && shape.value("name", "") != "Int64" &&
												   shape.value("name", "") != "UInt64")))
		{
			double lo = -1e30, hi = 1e30;
			std::string unit;
			if (script)
			{
				if (shape.contains("min") && shape.at("min").is_number()) lo = shape.at("min");
				if (shape.contains("max") && shape.at("max").is_number()) hi = shape.at("max");
			}
			else
			{
				lo = 0;
				hi = 1e9;
				if (key == "depth") lo = -1e9;
				if (key == "customAspect" || key == "orthographicSize" || key == "near" || key == "far") lo = .0001;
				if (key == "fov")
				{
					lo = 1;
					hi = 179;
					unit = " deg";
				}
				if (key == "mass")
				{
					lo = .0001;
					unit = " kg";
				}
				if (key == "radius" || key == "height")
				{
					lo = .0001;
					unit = " m";
				}
				if (key == "spotAngle" || key == "innerSpotAngle")
				{
					lo = key == "spotAngle" ? 1 : 0;
					hi = 179;
					unit = " deg";
				}
				if (key == "range") lo = .001;
				if (key == "linearDamping" || key == "angularDamping") hi = 1000;
				if (key == "bounciness") hi = 1;
				if (key == "friction") hi = 100;
				if (key == "slopeLimit") hi = 89;
				if (key == "minLimit" || key == "motorSpeed") lo = -1e9;
			}
			bool integral = script && shape.value("integral", false);
			if (integral)
			{
				lo = (std::max)(lo, -2147483648.);
				hi = (std::min)(hi, 4294967295.);
			}
			return Number(cells, delta, lo, hi, integral ? 1 : .02, unit, integral);
		}
		else if (script)
		{
			if (snapshot.is_null() && (kind == "object" || kind == "component" || kind == "script" || kind == "collection"))
				snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
			try
			{
				changed = ScriptUI::Property(shape, value, snapshot);
			}
			catch (...)
			{
				ImGui::PopItemFlag();
				throw;
			}
			ImGui::PopItemFlag();
		}
		else
			ImGui::TextUnformatted(value.dump().c_str());

		if (!changed) return false;
		for (auto* target : cells)
			if (before.is_structured())
				Merge(*target, before, value);
			else
				*target = value;
		return true;
	}

	void Objects::WriteScript(Section& part, size_t i, const std::string& key, const Json& value, bool reset)
	{
		auto id = part.Id(i);
		if (playing)
		{
			auto& shape = Types().at(part.kind).at("fields").at(key);
			if (snapshot.is_null()) snapshot = Scripts::Snapshot(SceneProperties::Instance()->root);
			Authoring::Project::CheckField(shape, value, snapshot, Types());
			Scripts::Invoke({{"op", "editInspector"}, {"id", id}, {"field", key}, {"type", shape.at("type")}, {"value", value}});
			Physics::Invalidate();
		}
		else
		{
			if (reset && !part.data[i].at("fields").contains(key)) return;
			auto result = reset ? project.ResetField(scene, id, key) : project.SetField(scene, id, key, value);
			if (!result.ok) throw std::runtime_error(result.Message());
		}
	}

	void Objects::Fields(Section& part, bool all)
	{
		const bool script = part.type == SCRIPT;
		auto& first = part.data[0];
		if (script && (!Types().contains(part.kind) || Types().at(part.kind).at("assetId") != first.at("assetId")))
		{
			ImGui::TextWrapped("Missing script %s. Reassign or compile it to edit its fields.", part.kind.c_str());
			return;
		}
		if (part.type == ANIMATOR || part.type == DIRECTOR || part.type == PARTICLE_EMITTER)
		{
			if (nodes.size() == 1) nodes.front()->GetComponent(part.type)->UpdateGUI();
			else ImGui::TextDisabled("Select one object to edit its animation");
			return;
		}
		if (part.type == TESTING)
		{
			if (nodes.size() == 1 && !playing) nodes.front()->GetComponent(TESTING)->UpdateGUI();
			return;
		}
		if (script && playing && !live.contains(part.Id(0)))
		{
			ImGui::TextDisabled("No live instance");
			return;
		}
		auto* camera = part.type == CAMERA && nodes.size() == 1 ? nodes.front()->GetComponent<ComponentCamera>(CAMERA) : nullptr;
		if (camera && (all || Match("Main Camera", panel.filter)))
		{
			bool main = camera->isMainCamera;
			ImGui::BeginDisabled(main || !camera->Eligible());
			if (ImGui::Checkbox("Main Camera", &main)) camera->MakeMain();
			ImGui::EndDisabled();
		}
		bool expanded = true;
		auto container = part.Container();
		auto fields = [&](Json& data) -> Json& { return container.empty() ? data : data.at(container); };
		auto initial = part.Defaults();
		const auto& schema = script ? Types().at(part.kind).at("fields") : fields(first);
		for (auto& [key, record] : schema.items())
		{
			if (part.type == MESH_RENDERER && key == "Skin") continue;
			if (script ? record.at("hidden").get<bool>() : HiddenKey(key)) continue;
			if (part.type == CAMERA)
			{
				if (all)
				{
					const char* section = nullptr;
					if (key == "projection") section = "Projection";
					if (key == "clearFlags") section = "Environment";
					if (key == "renderMode") section = "Rendering";
					if (key == "viewport") section = "Viewport Rect";
					if (section) expanded = ImGui::CollapsingHeader(section, ImGuiTreeNodeFlags_DefaultOpen);
					if (!expanded) continue;
				}
				if (key == "fov" && schema.at("projection") != 0) continue;
				if (key == "orthographicSize" && schema.at("projection") == 0) continue;
				if (key == "customAspect" && schema.at("aspectMode") != 6) continue;
				if (key == "skybox" && schema.at("clearFlags") != 1) continue;
				if (key == "background" && schema.at("clearFlags") > 1) continue;
				if (key == "targetTexture" && schema.at("renderMode") != 2) continue;
			}
			auto label = script ? Label(key) : Title(key);
			auto header = script ? record.value("header", "") : "";
			if (!all && !Match(label, panel.filter) && !Match(header, panel.filter) && !Match(key, panel.filter)) continue;
			if (!header.empty()) ImGui::SeparatorText(header.c_str());
			auto defaultValue = script ? record.at("default") : fields(initial).at(key);
			std::vector<Json> values;
			for (auto& data : part.data)
			{
				auto& props = fields(data);
				if (!script)
					values.push_back(props.at(key));
				else if (props.contains(key) && props.at(key).at("type") == record.at("type"))
					values.push_back(props.at(key).at("value"));
				else
					values.push_back(defaultValue);
			}
			std::vector<Json*> cells;
			for (auto& value : values)
				cells.push_back(&value);
			std::vector<std::string> path{nodes.front()->uuid, "Components", std::to_string(part.type)};
			if (part.Entry())
			{
				path.push_back("Entries");
				path.push_back(part.Id(0));
			}
			if (!container.empty()) path.push_back(container);
			path.push_back(key);
			bool overridden = PrefabEditor::Property(sources, path, false);
			ImGui::PushID(key.c_str());
			{
				Row row(label, column, overridden,
						values.front().is_number() ||
							(script ? record.value("kind", "") == "vector" : values.front().is_structured()));
				bool changed = false, reset = false;
				try
				{
					changed = Control(script ? "" : key, script ? record : Json{}, cells, row.drag);
					if (script)
					{
						ScriptUI::Mark(key.c_str());
						auto tip = record.value("tooltip", "");
						if (!tip.empty()) ImGui::SetItemTooltip("%s", tip.c_str());
					}
				}
				catch (const std::exception& e)
				{
					ImGui::TextWrapped("%s", e.what());
				}
				auto& clip = panel.property;
				std::string tag = script ? record.value("type", "") : std::to_string(part.type) + "/" + key;
				if (row.context || (ImGui::IsItemHovered() && ImGui::IsMouseReleased(1))) ImGui::OpenPopup("Property");
				if (ImGui::BeginPopup("Property"))
				{
					if (ImGui::MenuItem("Reset"))
					{
						reset = true;
						changed = true;
						std::ranges::fill(values, defaultValue);
					}
					if (ImGui::MenuItem("Copy Value")) clip = Clip(part, *nodes[0], values.front(), tag);
					if (ImGui::MenuItem("Paste Value", nullptr, false, clip.property == tag))
					{
						try
						{
							const bool remap = script && Authoring::Project::IsReferenceField(record);
							for (size_t i = 0; i < values.size(); ++i)
							{
								values[i] = clip.value;
								if (remap)
									clip.Remap(values[i], *nodes[i], part.Id(i));
							}
							changed = true;
						}
						catch (const std::exception& e)
						{
							Error(e.what());
							changed = false;
						}
					}
					PrefabEditor::Property(sources, path, true);
					ImGui::EndPopup();
				}
				if (changed)
				{
					for (size_t i = 0; i < values.size(); ++i)
						try
						{
							if (script)
								WriteScript(part, i, key, values[i], reset);
							else
							{
								auto next = part.data[i];
								fields(next)[key] = values[i];
								Assign(part, i, next);
								fields(part.data[i])[key] = values[i];
							}
						}
						catch (const std::exception& e)
						{
							Error(e.what());
							break;
						}
				}
			}
			ImGui::PopID();
		}
		if (camera && all && ImGui::CollapsingHeader("Statistics"))
		{
			const auto& view = camera->camera;
			const auto& stats = view.stats;
			ImGui::TextDisabled("%s", stats.rendered ? "Rendering" : "Idle");
			if (stats.height)
			{
				ImGui::Text("Output %d x %d   Aspect %.3f", stats.width, stats.height, float(stats.width) / stats.height);
				if (view.frustum.type == PerspectiveFrustum)
					ImGui::Text("FOV %.2f H / %.2f V", math::RadToDeg(view.frustum.horizontalFov), view.options.fov);
				ImGui::Text("Meshes %d visible / %d culled", stats.visible, stats.culled);
				ImGui::Text("%zu draw calls / %zu triangles", stats.calls, stats.triangles);
			}
		}
		if (script && !playing)
			for (auto& [key, saved] : first.at("fields").items())
				if (!schema.contains(key) || saved.at("type") != schema.at(key).at("type"))
				{
					ImGui::TextWrapped("Saved field '%s' is missing or has changed type.", key.c_str());
					if (ImGui::SmallButton(("Reset override##" + key).c_str()))
						ScriptUI::Report(project.ResetField(scene, part.Id(0), key));
				}
		if (nodes.size() == 1 && part.type == MESH_RENDERER && all)
		{
			auto* resource = nodes[0]->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->Resource();
			if (resource && resource->meshRenderer)
			{
				const auto& mesh = resource->meshRenderer->mesh;
				ImGui::TextDisabled("%zu vertices   %zu indices   %u faces", mesh.vertices.size(), mesh.indices.size(),
									unsigned(mesh.numFaces));
			}
		}
	}
} // namespace Inspector
