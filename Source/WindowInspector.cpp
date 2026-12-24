#include "WindowInspector.h"
#include "PrefabEditor.h"
#include "WindowCodeEditor.h"

#include "ModuleScene.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ComponentLight.h"
#include "ComponentTransform.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"

#include "ImGui/misc/cpp/imgui_stdlib.h"

namespace
{
	using Selection = std::vector<GameObject*>;

	template<class Read>
	bool Mixed(const Selection& objects, Read read)
	{
		auto first = read(objects.front());
		return std::ranges::any_of(objects, [&](auto* object) { return read(object) != first; });
	}

	template<class Field>
	void SharedToggle(const Selection& objects, const char* name, Field field)
	{
		bool value = field(objects.front());
		ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, Mixed(objects, field));
		if (ImGui::Checkbox(name, &value))
		{
			for (auto* object : objects)
			{
				field(object) = value;
			}
		}
		ImGui::PopItemFlag();
	}

	template<class Field>
	void SharedNumber(const Selection& objects, const char* name, Field field, float low = -FLT_MAX, float high = FLT_MAX, const char* unit = "%.3f")
	{
		float value = field(objects.front());
		auto format = Mixed(objects, field) ? "-" : unit;
		if (ImGui::DragFloat(name, &value, .05f, low, high, format, ImGuiSliderFlags_AlwaysClamp))
		{
			for (auto* object : objects)
			{
				field(object) = value;
			}
		}
	}

	template<class Field>
	void SharedVector(const Selection& objects, const char* name, Field field, float minimum = -FLT_MAX)
	{
		ImGui::PushID(name);
		ImGui::TextUnformatted(name);
		const float width = (std::max)(16.f, ImGui::GetContentRegionAvail().x / 3 - 25);
		for (int i = 0; i < 3; ++i)
		{
			if (i) ImGui::SameLine();
			ImGui::SetNextItemWidth(width);
			SharedNumber(objects, i == 0 ? "X" : i == 1 ? "Y" : "Z", [&](GameObject* o) -> float& { return field(o)[i]; }, minimum);
		}
		ImGui::PopID();
	}

	void SharedLights(const Selection& objects)
	{
		auto settings = [](GameObject* o) -> LightSettings& { return o->GetComponent<ComponentLight>(LIGHT)->settings; };
		auto type = [&](GameObject* o) { return settings(o).type; };
		if (ImGui::BeginCombo("Type", Mixed(objects, type) ? "-" : LightSettings::TypeName(type(objects.front()))))
		{
			for (auto value : {LightType::Directional, LightType::Point, LightType::Spot})
			{
				if (!ImGui::Selectable(LightSettings::TypeName(value))) continue;
				for (auto* object : objects)
				{
					settings(object).type = value;
				}
			}
			ImGui::EndCombo();
		}
		auto color = settings(objects.front()).color;
		if (ImGui::ColorEdit3(Mixed(objects, [&](GameObject* o) { return settings(o).color.Equals(color); }) ? "Color (-)" : "Color", &color.x))
		{
			for (auto* object : objects)
			{
				settings(object).color = color;
			}
		}
		SharedNumber(objects, "Intensity", [&](GameObject* o) -> float& { return settings(o).intensity; }, 0, 1e6f);
		SharedNumber(objects, "Range", [&](GameObject* o) -> float& { return settings(o).range; }, .001f, 1e6f);
		SharedNumber(objects, "Spot angle", [&](GameObject* o) -> float& { return settings(o).spotAngle; }, 1, 179);
		const bool angleChanged = ImGui::IsItemEdited();
		SharedNumber(objects, "Inner angle", [&](GameObject* o) -> float& { return settings(o).innerSpotAngle; }, 0, 179);
		if (angleChanged || ImGui::IsItemEdited())
		{
			for (auto* object : objects)
			{
				auto& light = settings(object);
				light.innerSpotAngle = (std::min)(light.innerSpotAngle, light.spotAngle);
			}
		}
	}

	void SharedColliders(const Selection& objects)
	{
		auto list = [](GameObject* o) -> auto& { return o->GetComponent<ComponentColliders>(COLLIDERS)->entries; };
		for (size_t i = 0; i < list(objects.front()).size(); ++i)
		{
			auto& shape = list(objects.front())[i].shape;
			if (!std::ranges::all_of(objects, [&](auto* o) { return list(o).size() > i && list(o)[i].shape == shape; })) continue;
			auto item = [&](GameObject* o) -> auto& { return list(o)[i]; };
			ImGui::PushID(int(i));
			ImGui::SeparatorText(shape.c_str());
			SharedToggle(objects, "Enabled", [&](GameObject* o) -> bool& { return item(o).enabled; });
			SharedToggle(objects, "Trigger", [&](GameObject* o) -> bool& { return item(o).trigger; });
			if (shape == "MeshCollider") SharedToggle(objects, "Convex", [&](GameObject* o) -> bool& { return item(o).convex; });
			SharedNumber(objects, "Friction", [&](GameObject* o) -> float& { return item(o).friction; }, 0);
			SharedNumber(objects, "Bounciness", [&](GameObject* o) -> float& { return item(o).bounciness; }, 0, 1);
			if (shape != "MeshCollider")
			{
				SharedVector(objects, "Center", [&](GameObject* o) -> auto& { return item(o).center; });
				if (shape == "BoxCollider") SharedVector(objects, "Size", [&](GameObject* o) -> auto& { return item(o).size; }, .0001f);
				else SharedNumber(objects, "Radius", [&](GameObject* o) -> float& { return item(o).radius; }, .0001f);
				if (shape == "CapsuleCollider")
				{
					SharedNumber(objects, "Height", [&](GameObject* o) -> float& { return item(o).height; }, .0001f);
					int direction = item(objects.front()).direction;
					if (Mixed(objects, [&](auto* o) { return item(o).direction; })) direction = -1;
					if (ImGui::Combo("Direction", &direction, "X\0Y\0Z\0"))
					{
						for (auto* object : objects)
						{
							item(object).direction = direction;
						}
					}
				}
			}
			ImGui::PopID();
		}
	}

	void SharedRigidbody(const Selection& objects)
	{
		auto settings = [](GameObject* o) -> RigidbodySettings& { return o->GetComponent<ComponentRigidbody>(RIGIDBODY)->settings; };
		SharedNumber(objects, "Mass", [&](GameObject* o) -> float& { return settings(o).mass; }, .0001f, 1e9f, "%.3f kg");
		SharedNumber(objects, "Linear damping", [&](GameObject* o) -> float& { return settings(o).linearDamping; }, 0, 1e6f);
		SharedNumber(objects, "Angular damping", [&](GameObject* o) -> float& { return settings(o).angularDamping; }, 0, 1e6f);
		SharedToggle(objects, "Use gravity", [&](GameObject* o) -> bool& { return settings(o).useGravity; });
		SharedToggle(objects, "Kinematic", [&](GameObject* o) -> bool& { return settings(o).isKinematic; });
		SharedToggle(objects, "Interpolate", [&](GameObject* o) -> bool& { return settings(o).interpolate; });
		SharedToggle(objects, "Continuous collision", [&](GameObject* o) -> bool& { return settings(o).continuous; });
		constexpr const char* locks[] = {"Freeze position X", "Freeze position Y", "Freeze position Z", "Freeze rotation X", "Freeze rotation Y", "Freeze rotation Z"};
		for (int i = 0; i < 6; ++i)
		{
			auto locked = [&](GameObject* o) { return (settings(o).constraints & (1 << i)) != 0; };
			bool value = locked(objects.front());
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, Mixed(objects, locked));
			const bool changed = ImGui::Checkbox(locks[i], &value);
			ImGui::PopItemFlag();
			if (!changed) continue;
			for (auto* object : objects)
			{
				auto& constraints = settings(object).constraints;
				constraints = value ? constraints | (1 << i) : constraints & ~(1 << i);
			}
		}
	}

	void SharedCharacters(const Selection& objects)
	{
		auto settings = [](GameObject* o) -> CharacterSettings& { return o->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER)->settings; };
		SharedVector(objects, "Center", [&](GameObject* o) -> auto& { return settings(o).center; });
		SharedNumber(objects, "Radius", [&](GameObject* o) -> float& { return settings(o).radius; }, .0001f, 1e6f, "%.3f m");
		SharedNumber(objects, "Height", [&](GameObject* o) -> float& { return settings(o).height; }, .0001f, 1e6f, "%.3f m");
		SharedNumber(objects, "Slope limit", [&](GameObject* o) -> float& { return settings(o).slopeLimit; }, 0, 90, "%.0f deg");
		SharedNumber(objects, "Step offset", [&](GameObject* o) -> float& { return settings(o).stepOffset; }, 0, 1e6f, "%.3f m");
		SharedNumber(objects, "Push force", [&](GameObject* o) -> float& { return settings(o).pushForce; }, 0, 1e9f, "%.1f N");
	}

	void SharedJoints(const Selection& objects)
	{
		auto list = [](GameObject* o) -> auto& { return o->GetComponent<ComponentJoints>(JOINTS)->entries; };
		for (size_t i = 0; i < list(objects.front()).size(); ++i)
		{
			auto& first = list(objects.front())[i];
			if (!std::ranges::all_of(objects, [&](auto* o) { return list(o).size() > i && list(o)[i].shape == first.shape; })) continue;
			auto item = [&](GameObject* o) -> auto& { return list(o)[i]; };
			ImGui::PushID(int(i));
			ImGui::SeparatorText(first.shape.c_str());
			SharedToggle(objects, "Enabled", [&](GameObject* o) -> bool& { return item(o).enabled; });
			SharedVector(objects, "Anchor", [&](GameObject* o) -> auto& { return item(o).anchor; });
			SharedNumber(objects, "Break force", [&](GameObject* o) -> float& { return item(o).breakForce; }, 0, FLT_MAX, "%.1f N");
			SharedToggle(objects, "Collide with connected object", [&](GameObject* o) -> bool& { return item(o).collideConnected; });
			if (first.HasAxis()) SharedToggle(objects, "Use limits", [&](GameObject* o) -> bool& { return item(o).useLimits; });
			if (first.HasMotor())
			{
				SharedToggle(objects, "Use motor", [&](GameObject* o) -> bool& { return item(o).useMotor; });
				SharedNumber(objects, "Motor speed", [&](GameObject* o) -> float& { return item(o).motorSpeed; }, -1e9f, 1e9f);
				SharedNumber(objects, first.shape == "HingeJoint" ? "Motor torque" : "Motor force", [&](GameObject* o) -> float& { return item(o).motorForce; }, 0, 1e9f);
			}
			ImGui::PopID();
		}
	}

	template<class Asset>
	void SharedAsset(const Selection& objects, const char* label, RESOURCE_TYPE type, auto read, auto assign)
	{
		auto* pool = ResourceProperties::Instance();
		auto id = read(objects.front());
		auto* current = pool->Find<Asset>(id.c_str());
		std::string preview = current ? current->GetName() : "None";
		if (Mixed(objects, read)) preview = "-";
		if (ImGui::BeginCombo(label, preview.c_str()))
		{
			bool changed = ImGui::Selectable("None");
			if (changed) id.clear();
			for (auto* asset : pool->GetResourcePool<Asset>(type))
			{
				ImGui::PushID(asset);
				if (ImGui::Selectable(asset->GetName().c_str()))
				{
					id = asset->GetUUID();
					changed = true;
				}
				ImGui::PopID();
			}
			if (changed)
			{
				for (auto* object : objects)
				{
					assign(object, id);
				}
			}
			ImGui::EndCombo();
		}
	}

	void SharedInspector(const Selection& objects, const GameConfig& config)
	{
		ImGui::Text("%zu objects", objects.size());
		SharedToggle(objects, "Active", [](GameObject* o) -> bool& { return o->active; });
		const auto layer = objects.front()->layer;
		if (ImGui::BeginCombo("Layer", Mixed(objects, [](auto* o) { return o->layer; }) ? "-" : config.layers.at(layer).c_str()))
		{
			for (int i = 0; i < int(config.layers.size()); ++i)
			{
				if (config.layers[i].empty() || !ImGui::Selectable(config.layers[i].c_str())) continue;
				for (auto* object : objects)
				{
					object->layer = i;
				}
			}
			ImGui::EndCombo();
		}
		for (auto& [type, component] : objects.front()->components)
		{
			if (!std::ranges::all_of(objects, [&](GameObject* o) { return o->GetComponent(type); })) continue;
			if (!ImGui::CollapsingHeader(ComponentTypeToString(type), ImGuiTreeNodeFlags_DefaultOpen)) continue;
			ImGui::PushID(int(type));
			SharedToggle(objects, "Active", [&](GameObject* o) -> bool& { return o->GetComponent(type)->active; });
			if (type == TRANSFORM)
			{
				auto transform = [](GameObject* o) { return o->GetComponent<ComponentTransform>(TRANSFORM); };
				SharedVector(objects, "Position", [&](GameObject* o) -> auto& { return transform(o)->position; });
				SharedVector(objects, "Rotation", [&](GameObject* o) -> auto& { return transform(o)->rotation; });
				SharedVector(objects, "Scale", [&](GameObject* o) -> auto& { return transform(o)->localScale; });
			}
			if (type == LIGHT) SharedLights(objects);
			if (type == COLLIDERS) SharedColliders(objects);
			if (type == RIGIDBODY) SharedRigidbody(objects);
			if (type == CHARACTER_CONTROLLER) SharedCharacters(objects);
			if (type == JOINTS) SharedJoints(objects);
			if (type == SCRIPT) ScriptUI::SharedFields(ScriptUI::Scene(), objects);
			if (type == MESH_RENDERER)
			{
				auto mesh = [](GameObject* o) { return o->GetComponent<ComponentMeshRenderer>(MESH_RENDERER); };
				SharedAsset<ResourceMesh>(objects, "Mesh", RESOURCE_TYPE::MESH, [&](GameObject* o) -> std::string
				{
					auto* resource = mesh(o)->Resource();
					return resource ? resource->GetUUID() : "";
				}, [&](GameObject* o, const auto& id) { mesh(o)->AssignMesh(id); });
				SharedAsset<ResourceMaterial>(objects, "Material", RESOURCE_TYPE::MATERIAL,
					[&](GameObject* o) { return mesh(o)->MaterialId(); },
					[&](GameObject* o, const auto& id) { mesh(o)->AssignMaterial(id); });
			}
			ImGui::PopID();
		}
	}
}

namespace
{
	void PhysicsMenu(GameObject* object)
	{
		ImGui::SeparatorText("Physics");
		for (auto type : {RIGIDBODY, CHARACTER_CONTROLLER})
		{
			if (object->GetComponent(type) || !ImGui::Selectable(ComponentTypeToString(type))) continue;
			if (!object->GetComponent(TRANSFORM)) object->CreateComponent(TRANSFORM);
			object->CreateComponent(type);
		}
		ImGui::SeparatorText("Colliders");
		for (const char* shape : ComponentColliders::shapes)
		{
			if (ImGui::Selectable(shape)) ComponentColliders::Add(object, shape);
		}
		ImGui::SeparatorText("Joints");
		for (const char* shape : ComponentJoints::shapes)
		{
			if (ImGui::Selectable(shape)) ComponentJoints::Add(object, shape);
		}
	}
}

// Keep the component chooser editor-only. Scripts can repeat even when the container exists.
void GameObject::UpdateComponentMenuGUI()
{
	ImGui::NewLine();
	ImGui::Separator();
	ImGui::NewLine();
	if (!ImGui::BeginCombo("##add", "Add Component", ImGuiComboFlags_PopupAlignLeft)) return;
	for (int i = TRANSFORM; i < LAST; ++i)
	{
		auto type = static_cast<CO_TYPE>(i);
		if (type == RETIRED_MATERIAL) continue;
		if (type == RIGIDBODY || type == CHARACTER_CONTROLLER || type == JOINTS) continue;
		if (type == COLLIDERS) PhysicsMenu(this);
		else if (type == SCRIPT)
		{
			auto& project = Authoring::GetProject();
			ImGui::SeparatorText("C# scripts");
			for (auto& [name, info] : project.Types().items())
			{
				if (ImGui::Selectable(name.c_str())) ScriptUI::Report(project.Attach(ScriptUI::Scene(), uuid, name));
			}
			if (ImGui::Selectable("New behaviour...")) ScriptUI::NewBehaviour("Assets");
		}
		else if (!GetComponent(type) && ImGui::Selectable(ComponentTypeToString(type))) CreateComponent(type);
	}
	ImGui::EndCombo();
}

WindowInspector::WindowInspector(const GameConfig& config) : config(config)
{
	name = "Inspector";
}

WindowInspector::~WindowInspector()
{
}

void WindowInspector::Start()
{
	sceneInstance = SceneProperties::Instance();
}

void WindowInspector::DrawOptions()
{
	if (ImGui::Checkbox("Show Debug", &showDebug))
	{
		expandDebug = showDebug;
	}
}

void WindowInspector::Update()
{
	if (BeginWindow())
	{
		auto objects = previewObject ? std::vector<GameObject*>{previewObject} : EditorHierarchy::Selection();
		auto& scene = ScriptUI::Scene();
		auto& tree = EditorProperties::Instance()->hierarchy;
		bool locked = std::ranges::any_of(objects, [&](auto* object) { return tree.Protected(object); });
		if (locked) ImGui::TextDisabled("Selection contains locked objects");
		ImGui::BeginDisabled(locked);
		if (objects.size() > 1)
		{
			ImGui::BeginDisabled(scene.Playing());
			SharedInspector(objects, config);
			ImGui::EndDisabled();
		}
		else if (!objects.empty())
		{
			auto* go = objects.front();
			ImGui::BeginDisabled(scene.Playing());
			float windowWidth = ImGui::GetWindowWidth(); // Window Inspector width.

			if (ImGui::InputText("##Name", &go->name))
			{
				if (go->name.size() == 0) go->name = "NoName";
			}
			auto layerName = [&](int i) { return std::to_string(i) + "  " + config.layers.at(i); };
			if (ImGui::BeginCombo("Layer", layerName(go->layer).c_str()))
			{
				for (int i = 0; i < int(config.layers.size()); ++i)
				{
					if (!config.layers[i].empty() && ImGui::Selectable(layerName(i).c_str(), i == go->layer))
					{
						go->layer = i;
					}
				}
				ImGui::EndCombo();
			}
			ImGui::EndDisabled();

			if (showDebug)
			{
				if (expandDebug) ImGui::SetNextItemOpen(true);
				expandDebug = false;
				if (ImGui::CollapsingHeader("Debug"))
				{
					ImGui::Text("UUID: %s", go->uuid.c_str());
				}
			}

			if (go == sceneInstance->root)
			{
				ImGui::BeginDisabled(scene.Playing());
				ImGui::SeparatorText("Lighting");
				ImGui::ColorEdit3("Ambient light", go->ambient.ptr());
				ImGui::EndDisabled();
			}
			else
			{
				ImGui::BeginDisabled(scene.Playing());
				PrefabEditor::Inspector(*go);
				for (auto const& component : go->components)
				{
					std::string aux = ComponentTypeToString(component.second->type);

					if (ImGui::CollapsingHeader(aux.c_str(), ImGuiTreeNodeFlags_Leaf))
					{
						// Active checkbox
						aux.insert(0, "Active##");
						ImGui::Checkbox(aux.c_str(), &component.second->active);

						// Delete component button
						aux.erase(0, 8);
						aux.insert(0, "DELETE##");
						ImGui::SameLine(windowWidth - 60);
						bool required = component.first == RIGIDBODY && go->GetComponent(JOINTS);
						if (component.first == TRANSFORM)
						{
							required = std::ranges::any_of(go->components, [](auto& item) { return item.first != TRANSFORM && item.first != SCRIPT; });
						}
						if (component.first != SCRIPT && !required && ImGui::Button(aux.c_str(), ImVec2(0, 0)))
						{
							go->DeleteComponent(component.second->type);
							break;
						}
						ImGui::Separator();


						component.second->UpdateGUI();
						if (component.first == MESH_RENDERER) materials.Draw(static_cast<ComponentMeshRenderer&>(*component.second));
						ImGui::NewLine();
					}
				}
				go->UpdateComponentMenuGUI();
				ScriptUI::Inspector(scene, *go);
				ImGui::EndDisabled();
			}
		}
		ImGui::EndDisabled();
	}
	ImGui::End();
	materials.StoreFinishedEdit();
}
