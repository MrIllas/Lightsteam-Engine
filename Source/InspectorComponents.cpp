#include "AudioEditor.h"
#include "BakedLightingEditor.h"
#include "BakedLighting.h"
#include "UIEditor.h"
#include "InspectorComponents.h"
#include "ModuleEditor.h"
#include "WindowCodeEditor.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ComponentRigidbody.h"
#include "ComponentLight.h"
#include "ComponentCamera.h"
#include "ComponentCharacterController.h"
#include "ResourceMaterial.h"
#include "Material.h"
#include "ShaderManager.h"
#include "ResourceMesh.h"
#include "ModuleResources.h"
#include "Physics.h"
#include "LSUUID.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <stdexcept>

namespace Inspector
{
	namespace
	{
		const char* Icon(CO_TYPE type)
		{
			switch (type)
			{
				case TRANSFORM:
					return "Hierarchy.axis-x";
				case MESH_RENDERER:
					return "Hierarchy.cube";
				case RIGIDBODY:
					return "Scene.weight";
				case CHARACTER_CONTROLLER:
					return "Scene.capsule";
				case REFLECTION_PROBE:
				case LIGHT:
					return "Hierarchy.sun";
				case CAMERA:
					return "Hierarchy.camera";
				case SCRIPT:
					return "Hierarchy.file-code";
				case AUDIO_SOURCE:
				case MUSIC_PLAYER:
				case AUDIO_LISTENER:
					return "Vault.Music";
				case COLLIDERS:
					return "Hierarchy.box";
				case JOINTS:
					return "Scene.link";
				default:
					return "Hierarchy.square-dashed";
			}
		}

		void Check(const Authoring::Result& result)
		{
			if (!result.ok) throw std::runtime_error(result.Message());
		}

		void OpenScript(const std::string& id)
		{
			for (auto& [path, doc] : Authoring::GetProject().Buffers())
				if (doc.id == id)
				{
					ScriptUI::Open(path);
					return;
				}
		}

		template <class T> void Replace(std::vector<T>& list, const Json& value)
		{
			auto it = std::ranges::find(list, value.at("instanceId").get<std::string>(), &T::instanceId);
			if (it == list.end()) throw std::runtime_error("Entry no longer exists");
			*it = value.get<T>();
		}

		// Native components usually use the node ID. Controllers and repeated
		// entries have their own IDs, which change when pasted on another node.
		std::map<std::string, std::string> Bindings(GameObject& object)
		{
			std::map<std::string, std::string> result;
			if (auto* controller = object.GetComponent(CHARACTER_CONTROLLER)) result["controller"] = controller->uuid;
			for (auto type : {SCRIPT, JOINTS, COLLIDERS, AUDIO_SOURCE})
			{
				auto* group = object.GetComponent(type);
				if (!group) continue;
				std::map<std::string, int> seen;
				auto data = group->Save();
				for (auto& entry : data.at("Entries"))
				{
					std::string kind = entry.at(type == SCRIPT ? "className" : "shape");
					auto key = std::to_string(type) + "/" + kind + "/" + std::to_string(seen[kind]++);
					result[key] = entry.at("instanceId");
				}
			}
			return result;
		}

		MaterialSlot& SlotFor(GameObject& node, CO_TYPE type)
		{
			if (type == PARTICLE_EMITTER) return node.GetComponent<ComponentParticleEmitter>(type)->materialSlot;
			return node.GetComponent<ComponentMeshRenderer>(type)->Slot();
		}

		Json Pasted(const Clip& copy, GameObject* destination, const std::string& id)
		{
			auto data = copy.value;
			if (copy.type == SCRIPT)
			{
				for (auto& [field, record] : data["fields"].items())
					if (record.value("reference", false))
					{
						copy.Remap(record["value"], *destination, id);
					}
			}
			data[copy.kind.empty() ? "UUID" : "instanceId"] = id;
			return data;
		}
	} // namespace

	Clip::Clip(const Section& part, GameObject& node, Json data, std::string tag, size_t index)
		: type(part.type), kind(part.kind), owner(node.uuid), property(std::move(tag)), instance(part.Id(index)),
		  value(std::move(data))
	{
		if (type == SCRIPT)
			for (auto& [key, id] : Bindings(node))
				references[id] = key;
		if ((type == MESH_RENDERER || type == PARTICLE_EMITTER) && property.empty() && ScriptUI::Scene().Playing())
		{
			auto& slot = SlotFor(node, type);
			if (auto surface = slot.GetSharedMaterial()) material = surface->Save();
			if (!ResourceProperties::Instance()->Find<ResourceMaterial>(slot.MaterialId().c_str()))
			{
				if (type == PARTICLE_EMITTER) value["Burst"]["material"] = "";
				else value["Material Uuid"] = "";
			}
		}
	}

	void Clip::Remap(Json& v, GameObject& node, const std::string& id) const
	{
		if (v.is_array())
			for (auto& item : v)
				Remap(item, node, id);
		if (!v.is_string()) return;
		if (v == owner)
			v = node.uuid;
		else if (v == instance)
			v = id;
		else if (node.uuid != owner && references.contains(v.get<std::string>()))
		{
			const auto& key = references.at(v.get<std::string>());
			auto targets = Bindings(node);
			if (!targets.contains(key)) throw std::runtime_error(node.name + " has no matching component for a copied reference.");
			v = targets.at(key);
		}
	}

	bool Section::Entry() const
	{
		return !kind.empty();
	}

	std::string Section::Id(size_t index) const
	{
		return data[index].at(Entry() ? "instanceId" : "UUID");
	}

	const Json& Objects::Types() const
	{
		return play ? play->Types() : project.Types();
	}

	std::string Section::Container() const
	{
		switch (type)
		{
			case CAMERA:
				return "Camera";
			case LIGHT:
				return "Light";
			case RIGIDBODY:
				return "Rigidbody";
			case CHARACTER_CONTROLLER:
				return "Character";
			case SCRIPT:
				return "fields";
			default:
				return {};
		}
	}

	Json Section::Defaults() const
	{
		Json result = data.front();
		if (UI::IsType(type))
			result["UI"] = UI::Defaults(type);
		switch (type)
		{
			case CAMERA:
				result["Camera"] = Camera{}.Settings();
				break;
			case REFLECTION_PROBE:
				result["ReflectionProbe"] = {{"texture", ""}, {"extents", {5.f, 3.f, 5.f}}, {"fade", 1.f}, {"intensity", 1.f},
					{"priority", 0}, {"captureMode", 0}, {"captureSize", 128}, {"refreshFrames", 1}, {"planeTolerance", .08f}};
				break;
			case LIGHT:
				result["Light"] = LightSettings{}.Save();
				break;
			case RIGIDBODY:
				result["Rigidbody"] = RigidbodySettings{}.Save();
				break;
			case CHARACTER_CONTROLLER:
				result["Character"] = CharacterSettings{}.Save();
				break;
			case TRANSFORM:
				result["Position"] = result["Rotation"] = Json::array({0.f, 0.f, 0.f});
				result["Scale"] = Json::array({1.f, 1.f, 1.f});
				break;
			case PARTICLE_EMITTER:
				result["Burst"] = ComponentParticleEmitter(nullptr, "").Save().at("Burst");
				break;
			case MESH_RENDERER:
				result["Mesh Uuid"] = result["Model Uuid"] = result["Material Uuid"] = "";
				result["sortingLayer"] = 0;
				result["sortingOrder"] = 0;
				result["ink"] = 0;
				result["lods"] = Json::array();
				result["MaterialOverrides"] = Json::object();
				result.erase("MaterialOverrideSemantics");
				result.erase("Lightmap");
				result["polyxSnap"] = 0;
				result["polyxReveal"] = 0;
				result["polyxYaw"] = 0.f;
				result["polyxStatic"] = true;
				result["castShadows"] = result["receiveShadows"] = true;
				result["Normals"] = 0;
				result["Normals_Magnitude"] = .25f;
				break;
			case SCRIPT:
				result["fields"] = Json::object();
				break;
			case AUDIO_SOURCE:
				if (Entry()) result = Audio::Source();
				break;
			case MUSIC_PLAYER: result["Audio"] = Audio::Player(); break;
			case AUDIO_LISTENER: result["Audio"] = {{"overrideCamera", false}}; break;
			case COLLIDERS:
				if (Entry()) result = ColliderSettings{Id(0), kind}.Describe();
				break;
			case JOINTS:
				if (Entry()) result = ComponentJoints::Initial(kind).Save();
				break;
			default:
				break;
		}
		result[Entry() ? "enabled" : "Active"] = true;
		return result;
	}

	void Objects::Error(const std::string& message)
	{
		panel.message = message;
		LOG(LOG_TYPE::ATTENTION, "Inspector: %s", message.c_str());
	}

	void Objects::Keep(const Section* part)
	{
		if (!play) return;
		using State = InspectorPlay::State;
		bool on = false, off = false, unavailable = false;
		auto type = part ? part->type : NONE;
		auto key = [&](size_t i) { return part && part->Entry() ? part->Id(i) : std::string{}; };
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			auto state = play->Get(*nodes[i], type, key(i));
			unavailable |= state == State::Unavailable;
			on |= state == State::On || state == State::Mixed;
			off |= state == State::Off || state == State::Mixed;
		}
		bool value = on && !off;
		ImGui::BeginDisabled(!on && !off);
		if (Toggle(part ? "Keep##part" : "Keep on Stop##node", value, on && off))
			for (size_t i = 0; i < nodes.size(); ++i)
				play->Set(*nodes[i], type, key(i), value);
		const char* hint = "Keep node properties and every component on each selected node. Resets on Stop.";
		if (unavailable) hint = "Keep applies only to unlocked objects and components from the original scene.";
		else if (part) hint = "Bring the final values of this component back to the scene when Play stops.";
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", hint);
		ImGui::EndDisabled();
	}

	void Objects::Header(const GameConfig& config)
	{
		cameraLayers = &config;
		auto* first = nodes.front();
		const bool root = !first->parent;
		const bool anyRoot = std::ranges::any_of(nodes, [](auto* o) { return !o->parent; });
		auto width = ImGui::GetContentRegionAvail().x;
		ImGui::BeginDisabled(locked);
		bool active = first->active;
		if (Toggle("##Active", active, std::ranges::any_of(nodes, [&](auto* o) { return o->active != active; })))
			for (auto* o : nodes)
				o->active = active;
		ImGui::SetItemTooltip("Node active");
		ImGui::SameLine();
		const auto layerWidth = std::clamp(width * .32f, 68.f, 180.f);
		const auto nameWidth = (std::max)(45.f, ImGui::GetContentRegionAvail().x - layerWidth - ImGui::GetStyle().ItemSpacing.x);
		if (nodes.size() == 1)
		{
			ImGui::SetNextItemWidth(nameWidth);
			ImGui::InputText("##Name", &first->name);
			if (ImGui::IsItemDeactivated() && first->name.empty()) first->name = "NoName";
		}
		else
		{
			ImGui::AlignTextToFramePadding();
			ImGui::Text("%zu objects", nodes.size());
		}
		ImGui::SameLine(width - layerWidth);
		ImGui::SetNextItemWidth(layerWidth);
		const bool mixed = std::ranges::any_of(nodes, [&](auto* o) { return o->layer != first->layer; });
		if (ImGui::BeginCombo("##Layer", mixed ? "-" : config.layers.at(first->layer).c_str()))
		{
			ImGui::SeparatorText("Layer");
			for (int i = 0; i < config.layers.size(); ++i)
				if (!config.layers[i].empty() && ImGui::Selectable(config.layers[i].c_str(), !mixed && i == first->layer))
					for (auto* o : nodes)
						o->layer = i;
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("Layer");
		ImGui::EndDisabled();
		if (playing)
		{
			ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "Play");
			ImGui::SameLine();
			Keep();
		}
		if (locked) ImGui::TextDisabled("Selection contains locked objects");
		const char* label = width >= 330 ? "+ Add Component" : "+ Add";
		const float reserve = (playing || anyRoot) ? 0.f
												   : ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2 +
														 ImGui::GetStyle().ItemSpacing.x;
		ImGui::SetNextItemWidth((std::max)(36.f, width - reserve));
		ImGui::InputTextWithHint("##Find", "Filter properties...", &panel.filter, ImGuiInputTextFlags_EscapeClearsAll);
		if (!playing && !anyRoot)
		{
			ImGui::SameLine();
			ImGui::BeginDisabled(locked);
			if (ImGui::Button(label))
			{
				panel.dropScript.clear();
				panel.findComponent.clear();
				ImGui::OpenPopup("Components");
			}
			AttachDrop();
			AddPopup();
			ImGui::EndDisabled();
		}
	}

	void Objects::AttachDrop()
	{
		auto* window = ImGui::GetCurrentWindow();
		if (!ImGui::BeginDragDropTargetCustom(window->InnerRect, ImGui::GetID("DropScript"))) return;
		if (auto* p = ImGui::AcceptDragDropPayload("ScriptPath"))
		{
			panel.dropScript = static_cast<const char*>(p->Data);
			panel.findComponent.clear();
			std::vector<std::string> options;
			for (auto& [name, info] : Types().items())
				if (info.at("path") == panel.dropScript) options.push_back(name);
			if (options.size() == 1)
				pending = [this, name = options.front()] { Add(SCRIPT, name); };
			else
				ImGui::OpenPopup("Components");
		}
		ImGui::EndDragDropTarget();
	}

	void Objects::AddPopup()
	{
		ImGui::SetNextWindowSizeConstraints({260, 0}, {480, ImGui::GetFontSize() * 28});
		if (!ImGui::BeginPopup("Components")) return;
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##Find", "Find a component...", &panel.findComponent);
		struct Choice
		{
			CO_TYPE type;
			std::string group, name, detail;
		};
		std::vector<Choice> choices;
		auto option = [&](CO_TYPE type, std::string group, std::string name, std::string detail)
		{
			if (type != SCRIPT && !panel.dropScript.empty()) return;
			if (type != SCRIPT && type != COLLIDERS && type != JOINTS && type != AUDIO_SOURCE &&
				std::ranges::all_of(nodes, [&](auto* o) { return o->GetComponent(type); }))
				return;
			if (Match(group + " " + name, panel.findComponent)) choices.push_back({type, group, name, detail});
		};
		for (int i = UI_CANVAS; i <= UI_LISTVIEW; ++i)
			option(CO_TYPE(i), "UI", ComponentTypeToString(CO_TYPE(i)), "Lightsteam UI");
		option(DIRECTOR, "Animation", "Director", "Play a cinematic sequence");
		option(PARTICLE_EMITTER, "Effects", "Particle Emitter", "Emit particles from an animation or script");
		option(ANIMATOR, "Animation", "Animator", "Play and blend animation clips");
		option(AUDIO_SOURCE, "Audio", "AudioSource", "Play a clip from this object");
		option(AUDIO_LISTENER, "Audio", "Audio Listener", "Listen from this object");
		option(MUSIC_PLAYER, "Audio", "Music Player", "Play a track or playlist");
		option(TRANSFORM, "Spatial", "Transform", "Local position, rotation and scale");
		option(MESH_RENDERER, "Rendering", "Mesh Renderer", "Draw a mesh with a material");
		option(CAMERA, "Rendering", "Camera", "Add a game viewpoint");
		option(REFLECTION_PROBE, "Lighting", "Reflection Probe", "Capture local reflections inside a box");
		option(LIGHT, "Lighting", "Light", "Directional, point, spot or area lighting");
		option(RIGIDBODY, "Physics", "Rigidbody", "Simulate motion and contacts");
		option(CHARACTER_CONTROLLER, "Physics", "Character Controller", "Move a capsule against the world");
		for (auto shape : ComponentColliders::shapes)
			option(COLLIDERS, "Physics / Colliders", shape, "Add a collision or trigger shape");
		for (auto shape : ComponentJoints::shapes)
			option(JOINTS, "Physics / Joints", shape, "Constrain motion relative to a body or the world");
		for (auto& [name, info] : Types().items())
			if (panel.dropScript.empty() || info.at("path") == panel.dropScript)
				option(SCRIPT, "C# scripts", name, info.value("path", ""));
		auto& cursor = panel.cursor;
		if (ImGui::IsWindowAppearing() || ImGui::IsItemEdited()) cursor = 0;
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) --cursor;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) ++cursor;
		cursor = std::clamp(cursor, 0, (std::max)(0, int(choices.size()) - 1));
		std::string group;
		for (int i = 0; i < choices.size(); ++i)
		{
			auto& choice = choices[i];
			if (group != choice.group)
			{
				group = choice.group;
				ImGui::SeparatorText(group.c_str());
			}
			ImGui::PushID(i);
			if (ImGui::Selectable(choice.name.c_str(), i == cursor) || (i == cursor && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			{
				pending = [this, choice]
				{
					Add(choice.type, choice.type == SCRIPT || choice.type == COLLIDERS || choice.type == JOINTS || choice.type == AUDIO_SOURCE ? choice.name : "");
				};
				ImGui::CloseCurrentPopup();
			}
			if (i == cursor && (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow)))
				ImGui::SetScrollHereY();
			ImGui::SetItemTooltip("%s", choice.detail.c_str());
			ImGui::PopID();
		}
		if (choices.empty()) ImGui::TextDisabled("No matching components");
		ImGui::Separator();
		if (ImGui::Selectable("New behaviour...")) ScriptUI::NewBehaviour("Assets");
		if (ImGui::Selectable("Compile Scripts")) ScriptUI::Report(project.Compile());
		if (panel.component.type != NONE)
		{
			bool available = !panel.component.kind.empty() ||
							 std::ranges::any_of(nodes, [&](auto* o) { return !o->GetComponent(panel.component.type); });
			if (ImGui::MenuItem("Paste Component as New", nullptr, false, available))
				pending = [this] { Add(panel.component.type, panel.component.kind, &panel.component); };
			if (!available && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("Every selected object already has this component.");
		}
		ImGui::EndPopup();
	}

	void Objects::CheckScriptPaste(const std::string& kind, const Json& value, const Json& objects) const
	{
		const auto& schema = Types().at(kind).at("fields");
		for (const auto& [key, field] : value.at("fields").items())
		{
			if (!schema.contains(key) || schema.at(key).at("type") != field.at("type"))
			{
				throw std::runtime_error("Field no longer matches the compiled script: " + key);
			}
			Authoring::Project::CheckField(schema.at(key), field.at("value"), objects, Types());
		}
	}

	void Objects::Add(CO_TYPE type, std::string kind, const Clip* copy)
	{
		if (playing || locked) return;
		for (size_t index = 0; index < nodes.size(); ++index)
		{
			auto* o = nodes[index];
			if (!o->parent) continue;
			std::string id;
			if (type == AUDIO_SOURCE)
			{
				if (!o->GetComponent(TRANSFORM)) o->CreateComponent(TRANSFORM);
				auto* sources = o->GetComponent<ComponentAudio>(type);
				if (!sources) sources = static_cast<ComponentAudio*>(o->CreateComponent(type));
				else sources->settings.push_back(Audio::Source());
				id = sources->settings.back().at("instanceId");
			}
			else if (type == COLLIDERS)
				id = ComponentColliders::Add(o, kind).instanceId;
			else if (type == JOINTS)
				id = ComponentJoints::Add(o, kind).instanceId;
			else if (type == SCRIPT)
			{
				auto result = project.Attach(scene, o->uuid, kind);
				if (!result.ok)
				{
					Error(result.Message());
					continue;
				}
				id = result.data.at("instanceId");
			}
			else
			{
				if (o->GetComponent(type)) continue;
				if (!UI::IsType(type) && type != TRANSFORM && !o->GetComponent(TRANSFORM))
					o->CreateComponent(TRANSFORM);
				Component* component = UI::IsType(type) ? UI::Attach(o, type) : o->CreateComponent(type);
				if (!component) continue;
				id = component->uuid;
			}
			if (copy)
			{
				Section added{type, kind, kind};
				try
				{
					auto value = Pasted(*copy, o, id);
					if (type == SCRIPT)
					{
						CheckScriptPaste(kind, value, Scripts::Snapshot(scene.Authored()));
					}
					Assign(added, index, std::move(value));
					if (!copy->material.is_null())
						MaterialEditor::ApplySnapshot(SlotFor(*o, type), copy->material);
				}
				catch (...)
				{
					if (type == SCRIPT)
						project.ChangeScript(scene, id, Authoring::Change::Remove);
					else if (type == AUDIO_SOURCE)
					{
						auto& entries = o->GetComponent<ComponentAudio>(type)->settings;
						entries.erase(entries.size() - 1);
						if (entries.empty()) o->DeleteComponent(type);
					}
					else if (type == COLLIDERS)
						o->GetComponent<ComponentColliders>(type)->entries.pop_back();
					else if (type == JOINTS)
						o->GetComponent<ComponentJoints>(type)->entries.pop_back();
					else
						o->DeleteComponent(type);
					throw;
				}
			}
			panel.reveal.insert(id);
			panel.reveal.insert(o->GetComponent(type)->uuid);
		}
		panel.filter.clear();
		panel.scroll = true;
	}

	void Objects::Assign(Section& part, size_t i, Json value)
	{
		auto* node = nodes.at(i);
		auto* c = node->GetComponent(part.type);
		if (part.type == SCRIPT)
		{
			if (playing) throw std::runtime_error("Use live field editing during Play.");
			Replace(static_cast<ComponentScript*>(c)->entries, value);
		}
		else if (part.type == AUDIO_SOURCE && part.Entry())
		{
			auto* entry = static_cast<ComponentAudio*>(c)->Find(value.at("instanceId"));
			if (!entry) throw std::runtime_error("Missing AudioSource");
			*entry = value;
		}
		else if (part.type == COLLIDERS && part.Entry())
			Replace(static_cast<ComponentColliders*>(c)->entries, value);
		else if (part.type == JOINTS && part.Entry())
		{
			auto target = value.value("connected", "");
			auto* root = SceneProperties::Instance()->root;
			if (!target.empty() && (!Scripts::Find(root, target) || node->uuid == target || root->uuid == target))
				throw std::runtime_error("Choose another object in this scene for the joint.");
			Replace(static_cast<ComponentJoints*>(c)->entries, value);
		}
		else if (part.type == CAMERA)
		{
			static_cast<ComponentCamera*>(c)->ApplySettings(value.at("Camera"));
			c->active = value.at("Active");
		}
		else if (part.type == MESH_RENDERER)
		{
			auto* m = static_cast<ComponentMeshRenderer*>(c);
			auto mesh = value.value("Mesh Uuid", ""), material = value.value("Material Uuid", "");
			auto* pool = ResourceProperties::Instance();
			auto* target = pool->Find<ResourceMesh>(mesh.c_str());
			if (!mesh.empty() && !target) throw std::runtime_error("Missing mesh");
			if (!material.empty() && material != m->MaterialId() && !pool->Find<ResourceMaterial>(material.c_str()))
				throw std::runtime_error("Missing material");
			m->SetLods(value.value("lods", Json::array()));
			if (!value.contains("Lightmap")) m->lightmap.reset();
			else if (!m->lightmap || m->lightmap->Save() != value.at("Lightmap"))
				m->lightmap = std::make_unique<BakedSurface>(value.at("Lightmap"));
			if (!m->properties.values.empty() || value.contains("MaterialOverrides"))
				m->properties.Load(value.value("MaterialOverrides", Json::object()),
					value.value("MaterialOverrideSemantics", Json::object()));
			m->SetRenderOptions(value);
			m->active = value.at("Active");
			if (m->Resource() != target || mesh.empty()) m->AssignMesh(mesh);
			if (m->MaterialId() != material) m->AssignMaterial(material);
			m->SetNormals(Debug_Normals(value.at("Normals").get<int>()), value.at("Normals_Magnitude"));
		}
		else
			c->Load({value});
		if (playing) Physics::Invalidate();
	}

	void Objects::Action(Section part, const std::string& action)
	{
		auto type = part.type;
		std::vector<Json> prepared;
		if (action == "Paste")
		{
			if (type == SCRIPT) snapshot = Scripts::Snapshot(scene.Authored());
			for (size_t i = 0; i < nodes.size(); ++i)
			{
				auto value = Pasted(panel.component, nodes[i], part.Id(i));
				if (type == SCRIPT)
				{
					CheckScriptPaste(part.kind, value, snapshot);
				}
				if (type == JOINTS && value.value("connected", "") == nodes[i]->uuid)
					throw std::runtime_error("A joint cannot connect an object to itself.");
				prepared.push_back(std::move(value));
			}
		}
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			auto* node = nodes[i];
			auto* c = node->GetComponent(type);
			auto id = part.Id(i);
			if (action == "Remove")
			{
				if (!part.Entry())
					node->DeleteComponent(type);
				else if (type == AUDIO_SOURCE)
				{
					auto& entries = static_cast<ComponentAudio*>(c)->settings.get_ref<Json::array_t&>();
					std::erase_if(entries, [&](auto& e) { return e.at("instanceId") == id; });
					if (entries.empty()) node->DeleteComponent(type);
				}
				else if (type == SCRIPT)
					Check(project.ChangeScript(scene, id, Authoring::Change::Remove));
				else
				{
					auto erase = [&](auto& entries)
					{
						std::erase_if(entries, [&](auto& item) { return item.instanceId == id; });
						return entries.empty();
					};
					bool empty = type == COLLIDERS ? erase(static_cast<ComponentColliders*>(c)->entries)
												   : erase(static_cast<ComponentJoints*>(c)->entries);
					if (empty) node->DeleteComponent(type);
				}
				continue;
			}
			auto value = action == "Reset" ? part.Defaults() : std::move(prepared[i]);
			value[part.Entry() ? "instanceId" : "UUID"] = id;
			if (type == SCRIPT)
			{
				value["assetId"] = part.data[i].at("assetId");
				value["className"] = part.kind;
			}
			Assign(part, i, value);
			if (action == "Paste" && !panel.component.material.is_null())
				MaterialEditor::ApplySnapshot(SlotFor(*node, type), panel.component.material);
		}
	}

	void Objects::Menu(Section& part)
	{
		auto type = part.type;
		auto id = part.Id(0);
		const bool group = !part.Entry() && (type == COLLIDERS || type == JOINTS || type == AUDIO_SOURCE);
		auto item = [](const char* label, bool enabled, const char* why)
		{
			bool selected = ImGui::MenuItem(label, nullptr, false, enabled);
			if (!enabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
			return selected;
		};
		if (type == SCRIPT)
		{
			if (ImGui::MenuItem("Open Source")) OpenScript(part.data[0].at("assetId"));
			if (!locked && !playing && ImGui::BeginMenu("Reassign"))
			{
				for (auto& [name, info] : Types().items())
					if (ImGui::MenuItem(name.c_str()))
						for (size_t i = 0; i < nodes.size(); ++i)
							ScriptUI::Report(project.ChangeScript(scene, part.Id(i), Authoring::Change::Reassign, name));
				ImGui::EndMenu();
			}
			if (!locked && !playing)
			{
				for (auto action : {Authoring::Change::Up, Authoring::Change::Down})
					if (ImGui::MenuItem(action == Authoring::Change::Up ? "Move Up" : "Move Down"))
						pending = [this, part, action]
						{
							for (size_t i = 0; i < nodes.size(); ++i)
								Check(project.ChangeScript(scene, part.Id(i), action));
						};
			}
			ImGui::Separator();
		}
		bool editable = !locked && !playing;
		if (item("Reset", editable && !group, "Reset individual entries in Edit mode."))
			pending = [this, part] { Action(part, "Reset"); };
		if (item("Copy Component", !group, "Copy an individual entry."))
			panel.component = Clip(part, *nodes.front(), part.data.front());
		const bool same = type == panel.component.type && part.kind == panel.component.kind;
		if (item("Paste Component Values", same && editable, "Copy a compatible component and stop Play."))
			pending = [this, part] { Action(part, "Paste"); };
		if (item("Paste Component as New", same && editable && part.Entry(),
				 "This component cannot repeat or the clipboard is incompatible."))
			pending = [this] { Add(panel.component.type, panel.component.kind, &panel.component); };
		if (item("Duplicate", part.Entry() && editable, "Only scripts, colliders and joints can repeat."))
			pending = [this, part]
			{
				for (size_t i = 0; i < nodes.size(); ++i)
				{
					Clip copy(part, *nodes[i], part.data[i], {}, i);
					std::vector<GameObject*> one{nodes[i]};
					Objects single{panel, scene, column, one};
					single.Add(part.type, part.kind, &copy);
				}
			};
		bool required = std::ranges::any_of(nodes, [&](auto* o)
		{
			if (type == RIGIDBODY) return o->GetComponent(JOINTS) != nullptr;
			return type == TRANSFORM &&
				   std::ranges::any_of(o->components, [](auto& x) { return x.first != TRANSFORM && x.first != SCRIPT; });
		});
		ImGui::Separator();
		std::string why = "Another component requires this one, or Play is running.";
		if (editable && !required && !Types().empty())
		{
			auto rows = Scripts::Snapshot(scene.Authored());
			if (project.Validate(rows).ok)
			{
				std::set<std::string> removing;
				for (size_t i = 0; i < nodes.size(); ++i)
					removing.insert(part.Id(i));
				for (auto& row : rows)
				{
					auto& list = row.at("Components").get_ref<Json::array_t&>();
					std::erase_if(list, [&](Json& c)
					{
						if (c.at("Type") != type) return false;
						if (!part.Entry()) return removing.contains(c.at("UUID"));
						auto& entries = c.at("Entries").get_ref<Json::array_t&>();
						auto count = std::erase_if(entries, [&](const Json& e) { return removing.contains(e.at("instanceId")); });
						return count && entries.empty();
					});
				}
				auto check = project.Validate(rows);
				if (!check.ok)
				{
					required = true;
					why = check.Message();
				}
			}
		}
		if (item("Remove Component", editable && !required, why.c_str())) pending = [this, part] { Action(part, "Remove"); };
	}

	void Objects::Draw(Section part, bool parentMatch)
	{
		auto type = part.type;
		auto id = part.Id(0);
		const bool group = !part.Entry() && (type == COLLIDERS || type == JOINTS || type == AUDIO_SOURCE);
		auto& first = part.data.front();
		bool all = parentMatch || Match(part.title, panel.filter);
		if (!all)
		{
			auto contains = [&](auto&& self, const Json& data) -> bool
			{
				for (auto& [k, v] : data.items())
				{
					if (GraphicsField(type, k) == FieldScope::Hidden) continue;
					if (MatchesField(type, k, panel.filter) || ((v.is_object() || v.is_array()) && self(self, v)) ||
						(k == "shape" && Match(v.get<std::string>(), panel.filter)))
						return true;
				}
				return false;
			};
			bool found = contains(contains, first);
			if (type == SCRIPT && Types().contains(part.kind))
				for (auto& [k, f] : Types().at(part.kind).at("fields").items())
					if (!f.at("hidden").get<bool>() && (Match(Label(k), panel.filter) || Match(f.value("header", ""), panel.filter)))
						found = true;
			if (type == COLLIDERS && group && Match("Friction Bounciness", panel.filter)) found = true;
			if (type == MESH_RENDERER)
			{
				found |= Match("Shader Blend Cull Depth write Render state", panel.filter);
				if (auto material = nodes.front()->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->GetSharedMaterial())
					if (auto* shader = material->GetShader())
						for (const auto& property : shader->Properties())
							found |= Match(property.name, panel.filter) || Match(property.label, panel.filter);
			}
			if (!found) return;
		}

		drewSection = true;
		ImGui::PushID(id.c_str());
		auto it = panel.expanded.try_emplace(id, true).first;
		if (panel.reveal.erase(id))
		{
			it->second = true;
			if (panel.scroll && !group)
			{
				ImGui::SetScrollHereY(.15f);
				panel.scroll = false;
			}
		}
		const bool expanded = it->second || !panel.filter.empty();
		const auto p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight();
		auto* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(p, {p.x + width, p.y + h}, ImGui::GetColorU32(ImGuiCol_Header), ImGui::GetStyle().FrameRounding);
		float buttons = h * 2 + 12 + (play ? h + ImGui::CalcTextSize("Keep").x + 10 : 0);
		float titleWidth = (std::max)(26.f, width - buttons);
		ImGui::InvisibleButton("##Open", {titleWidth, h});
		bool hovered = ImGui::IsItemHovered();
		if (hovered) list->AddRectFilled(p, {p.x + titleWidth, p.y + h}, ImGui::GetColorU32(ImGuiCol_HeaderHovered));
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("Component actions");
		if (type == SCRIPT && hovered && ImGui::IsMouseDoubleClicked(0)) OpenScript(first.at("assetId"));
		if (ImGui::IsItemDeactivated() && hovered && !ImGui::IsMouseDragPastThreshold(0)) it->second = !it->second;
		if (type == SCRIPT && !playing && !locked && nodes.size() == 1)
		{
			if (ImGui::BeginDragDropSource())
			{
				ImGui::SetDragDropPayload("InspectorScript", id.c_str(), id.size() + 1);
				ImGui::TextUnformatted(part.title.c_str());
				ImGui::EndDragDropSource();
			}
			if (ImGui::BeginDragDropTarget())
			{
				if (auto* payload = ImGui::AcceptDragDropPayload("InspectorScript"))
					pending = [this, id, from = std::string(static_cast<const char*>(payload->Data))]
					{
						auto& list = nodes.front()->GetComponent<ComponentScript>(SCRIPT)->entries;
						auto src = std::ranges::find(list, from, &ScriptEntry::instanceId);
						auto dst = std::ranges::find(list, id, &ScriptEntry::instanceId);
						if (src == list.end() || dst == list.end()) return;
						if (src < dst) std::rotate(src, src + 1, dst + 1);
						if (dst < src) std::rotate(dst, src, src + 1);
					};
				ImGui::EndDragDropTarget();
			}
		}
		auto color = ImGui::GetColorU32(ImGuiCol_Text);
		float f = ImGui::GetFontSize(), top = p.y + (h - f) * .5f;
		list->PushClipRect(p, {p.x + titleWidth, p.y + h}, true);
		ImGui::RenderArrow(list, {p.x + 4, top + f * .08f}, color, expanded ? ImGuiDir_Down : ImGuiDir_Right, .85f);
		float x = p.x + f + 6;
		if (auto icon = ImGui::GetLabelIcon(Icon(type)))
		{
			list->AddImage(icon, {x, top}, {x + f, top + f}, {0, 0}, {1, 1}, color);
			x += f + 6;
		}
		list->AddText({x, top}, color, part.title.c_str());
		list->PopClipRect();
		if (hovered && x + ImGui::CalcTextSize(part.title.c_str()).x > p.x + titleWidth) ImGui::SetTooltip("%s", part.title.c_str());
		if (play)
		{
			ImGui::SameLine(0, 4);
			Keep(&part);
		}
		ImGui::BeginDisabled(locked);
		ImGui::SameLine(0, 4);
		auto enabled = part.Entry() ? "enabled" : "Active";
		bool value = first.at(enabled);
		const bool mixed = std::ranges::any_of(part.data, [&](const Json& data) { return data.at(enabled) != value; });
		if (Toggle("##Enabled", value, mixed))
		{
			try
			{
				for (size_t i = 0; i < nodes.size(); ++i)
				{
					part.data[i][enabled] = value;
					if (!part.Entry())
						nodes[i]->GetComponent(type)->active = value;
					else if (playing && type == SCRIPT)
						Scripts::Invoke({{"op", "editInspector"}, {"id", part.Id(i)}, {"enabled", value}});
					else
						Assign(part, i, part.data[i]);
				}
				if (playing) Physics::Invalidate();
			}
			catch (const std::exception& e)
			{
				Error(e.what());
			}
		}
		ImGui::SetItemTooltip("Enabled");
		ImGui::SameLine(0, 4);
		auto at = ImGui::GetCursorScreenPos();
		if (ImGui::Button("##More", {h, h})) ImGui::OpenPopup("Component actions");
		for (int i = -1; i <= 1; ++i)
			list->AddCircleFilled({at.x + h * .5f, at.y + h * (.5f + i * .21f)}, 1.4f, color);
		if (ImGui::BeginPopup("Component actions"))
		{
			Menu(part);
			ImGui::EndPopup();
		}
		ImGui::EndDisabled();
		if (expanded && group)
		{
			ImGui::Indent(10);
			std::map<std::string, int> seen;
			for (auto& sample : first.at("Entries"))
			{
				const std::string shape = sample.at("shape");
				int ordinal = seen[shape]++;
				Section entry{type, Label(shape) + (ordinal ? " " + std::to_string(ordinal + 1) : ""), shape};
				for (auto& data : part.data)
				{
					int n = 0;
					for (auto& row : data.at("Entries"))
						if (row.at("shape") == shape && n++ == ordinal)
						{
							entry.data.push_back(type == COLLIDERS ? row.get<ColliderSettings>().Describe() : row);
							break;
						}
				}
				if (entry.data.size() == nodes.size()) Draw(std::move(entry), all);
			}
			ImGui::Unindent(10);
		}
		else if (expanded)
		{
			ImGui::BeginDisabled(locked);
			if (Audio::IsAudio(type))
			{
				auto data = part.Entry() ? first : first.at("Audio");
				auto old = data;
				AudioEditor::Fields(type, data, nodes.front());
				if (data != old)
				{
					for (size_t i = 0; i < nodes.size(); ++i)
					{
						auto& dest = part.Entry() ? part.data[i] : part.data[i].at("Audio");
						for (auto& [k, v] : data.items())
							if (!old.contains(k) || v != old.at(k)) dest[k] = v;
						Assign(part, i, part.data[i]);
					}
				}
			}
			else if (UI::IsType(type))
				UIEditor::Fields(type, nodes);
			else
				Fields(part, all);
			if (type == MESH_RENDERER)
			{
				std::vector<ComponentMeshRenderer*> meshes;
				for (auto* o : nodes)
					meshes.push_back(o->GetComponent<ComponentMeshRenderer>(type));
				try
				{
					if (!playing && meshes.size() == 1 && (all || Match("Baked indirect lightmap", panel.filter)))
						BakedLightingEditor::Surface(*meshes.front());
					panel.materials.Draw(meshes, playing, all ? "" : panel.filter, column);
				}
				catch (const std::exception& e)
				{
					Error(e.what());
				}
			}
			ImGui::EndDisabled();
		}
		ImGui::PopID();
	}

	void Objects::Body()
	{
		auto* first = nodes.front();
		if (nodes.size() == 1 && !first->parent)
		{
			if (ImGui::Button("Open Lighting")) EditorProperties::Instance()->openLighting();
			return;
		}
		if (!playing && nodes.size() == 1)
		{
			sources = PrefabEditor::Sources(*first);
			ImGui::BeginDisabled(locked);
			PrefabEditor::Inspector(*first);
			ImGui::EndDisabled();
		}
		for (auto& [type, c] : first->components)
		{
			if (type == SCRIPT) continue;
			Section part{type, ComponentTypeToString(type)};
			for (auto* o : nodes)
			{
				auto* match = o->GetComponent(type);
				if (!match) break;
				auto data = match->Save();
				if (type == MESH_RENDERER)
					for (auto key : {"Material Uuid", "Mesh Uuid", "Model Uuid"})
						if (!data.contains(key)) data[key] = "";
				part.data.push_back(std::move(data));
			}
			if (part.data.size() == nodes.size()) Draw(std::move(part));
		}
		auto* scripts = first->GetComponent<ComponentScript>(SCRIPT);
		if (!scripts || scripts->entries.empty()) return;
		if (playing && Scripts::Running())
		{
			auto ids = Json::array();
			for (auto* node : nodes)
				if (auto* group = node->GetComponent<ComponentScript>(SCRIPT))
					for (auto& e : group->entries)
						ids.push_back(e.instanceId);
			live = Scripts::Invoke({{"op", "inspect"}, {"ids", ids}});
		}
		std::map<std::string, int> seen;
		for (auto& sample : scripts->entries)
		{
			int ordinal = seen[sample.className]++;
			Section part{SCRIPT, sample.className + (ordinal ? " " + std::to_string(ordinal + 1) : ""), sample.className};
			for (auto* o : nodes)
			{
				auto* group = o->GetComponent<ComponentScript>(SCRIPT);
				if (!group) break;
				int n = 0;
				for (auto& e : group->entries)
				{
					if (e.className != sample.className || e.assetId != sample.assetId || n++ != ordinal) continue;
					Json data = e;
					if (playing && live.contains(e.instanceId))
					{
						auto& info = live.at(e.instanceId);
						data["enabled"] = info.at("enabled");
						if (info.at("failed") == true && part.data.empty()) part.title += " (faulted)";
						if (Types().contains(e.className))
							for (auto& [key, f] : Types().at(e.className).at("fields").items())
							{
								if (!info.at("values").contains(key)) continue;
								data["fields"][key] = {{"type", f.at("type")}, {"value", info.at("values").at(key)},
									{"reference", Authoring::Project::IsReferenceField(f)}};
							}
					}
					part.data.push_back(std::move(data));
					break;
				}
			}
			if (part.data.size() == nodes.size()) Draw(std::move(part));
		}
	}
} // namespace Inspector
