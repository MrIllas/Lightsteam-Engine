#include "ComponentColliders.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "LSUUID.h"
#include "ResourceMesh.h"

#include "ImGui/imgui.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
	constexpr float defaultFriction = 0.6f;

	void CheckShape(const std::string& shape)
	{
		if (!ComponentColliders::IsShape(shape))
			throw std::runtime_error("Invalid collider shape: " + shape);
	}
}

nlohmann::ordered_json ColliderSettings::Describe() const
{
	nlohmann::ordered_json j = *this;
	j["friction"] = friction;
	j["bounciness"] = bounciness;
	if (shape == "MeshCollider")
		j["convex"] = convex;
	return j;
}

void ColliderSettings::Update(const nlohmann::ordered_json& values)
{
	nlohmann::ordered_json next = Describe();
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : values.items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& value = nameEntry.value();
		if (!next.contains(name) || name == "shape" || name == "instanceId")
			throw std::runtime_error("Unknown " + shape + " setting '" + name + "'.");
		next[name] = value;
	}
	*this = next.get<ColliderSettings>();
}

bool ColliderSettings::operator==(const ColliderSettings& other) const
{
	auto same = [](const float3& a, const float3& b)
	{
		return a.x == b.x && a.y == b.y && a.z == b.z;
	};
	return instanceId == other.instanceId && shape == other.shape && enabled == other.enabled && trigger == other.trigger &&
		friction == other.friction && bounciness == other.bounciness && same(center, other.center) && same(size, other.size) &&
		radius == other.radius && height == other.height && direction == other.direction && convex == other.convex;
}

void to_json(nlohmann::ordered_json& j, const ColliderSettings& c)
{
	j = {{"shape", c.shape}, {"instanceId", c.instanceId}, {"enabled", c.enabled}, {"trigger", c.trigger}};
	// Older scenes do not have these settings, so only store the ones that differ.
	if (c.friction != defaultFriction)
		j["friction"] = c.friction;
	if (c.bounciness != 0)
		j["bounciness"] = c.bounciness;
	if (c.shape == "MeshCollider")
	{
		if (c.convex)
			j["convex"] = true;
		return;
	}
	j["center"] = SettingValues::FromVector(c.center);
	if (c.shape == "BoxCollider")
		j["size"] = SettingValues::FromVector(c.size);
	else
		j["radius"] = c.radius;
	if (c.shape == "CapsuleCollider")
	{
		j["height"] = c.height;
		j["direction"] = c.direction;
	}
}

void from_json(const nlohmann::ordered_json& j, ColliderSettings& c)
{
	j.at("shape").get_to(c.shape);
	CheckShape(c.shape);
	j.at("instanceId").get_to(c.instanceId);
	j.at("enabled").get_to(c.enabled);
	j.at("trigger").get_to(c.trigger);
	c.friction = defaultFriction;
	c.bounciness = 0;
	if (j.contains("friction"))
		c.friction = SettingValues::ToNumber("friction", j.at("friction"), 0, 100);
	if (j.contains("bounciness"))
		c.bounciness = SettingValues::ToNumber("bounciness", j.at("bounciness"), 0, 1);
	if (c.shape == "MeshCollider")
	{
		c.convex = j.contains("convex") && SettingValues::ToToggle("convex", j.at("convex"));
		return;
	}
	c.center = SettingValues::ToVector("center", j.at("center"));
	if (c.shape == "BoxCollider")
		c.size = SettingValues::ToVector("size", j.at("size"));
	else
		j.at("radius").get_to(c.radius);
	if (c.shape == "CapsuleCollider")
	{
		j.at("height").get_to(c.height);
		j.at("direction").get_to(c.direction);
	}
	if (!std::isfinite(c.radius) || !std::isfinite(c.height) || c.size.x <= 0 || c.size.y <= 0 || c.size.z <= 0 || c.radius <= 0 ||
		c.height <= 0 || c.direction < 0 || c.direction > 2)
	{
		throw std::runtime_error("Invalid collider dimensions or direction");
	}
}

ComponentColliders::ComponentColliders(GameObject* owner, std::string id) : Component(owner, id)
{
	type = COLLIDERS;
}

bool ComponentColliders::IsShape(const std::string& name)
{
	return std::ranges::find(shapes, name) != std::end(shapes);
}

const Meshe* ComponentColliders::MeshOf(GameObject* object)
{
	ComponentMeshRenderer* renderer = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	ResourceMesh* resource = renderer ? renderer->Resource() : nullptr;
	MeshRenderer* mesh = resource ? resource->meshRenderer : nullptr;
	return mesh && !mesh->planDelete ? &mesh->mesh : nullptr;
}

ColliderSettings& ComponentColliders::Add(GameObject* object, const std::string& shape)
{
	CheckShape(shape);
	if (!object->GetComponent(TRANSFORM))
		object->CreateComponent(TRANSFORM);
	ComponentColliders* group = object->GetComponent<ComponentColliders>(COLLIDERS);
	if (!group)
		group = static_cast<ComponentColliders*>(object->CreateComponent(COLLIDERS));
	ColliderSettings& collider = group->entries.emplace_back();
	collider.shape = shape;
	collider.instanceId = LS_UUID::Generate();
	return collider;
}

void ComponentColliders::AddPrimitive(GameObject* object, const std::string& primitive)
{
	std::string shape = "MeshCollider";
	if (primitive == "Cube")
		shape = "BoxCollider";
	else if (primitive.ends_with("Sphere"))
		shape = "SphereCollider";
	ColliderSettings& collider = Add(object, shape);
	// A cylinder is already convex, and the hull lets it roll without a warning.
	collider.convex = primitive == "Cylinder";
	const Meshe* mesh = MeshOf(object);
	if (!mesh || shape == "MeshCollider")
		return;

	collider.center = mesh->localAABB.CenterPoint();
	float3 size = mesh->localAABB.Size();
	if (size.x > 0 && size.y > 0 && size.z > 0)
		collider.size = size;
	if (shape == "SphereCollider")
	{
		float radius = 0;
		for (const Vertex& vertex : mesh->vertices)
		{
			radius = std::max(radius, (vertex.position - collider.center).Length());
		}
		if (radius > 0)
			collider.radius = radius;
	}
}

void ComponentColliders::UpdateGUI()
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	for (std::vector<ColliderSettings>::iterator it = entries.begin(); it != entries.end();)
	{
		ColliderSettings& c = *it;
		ImGui::PushID(c.instanceId.c_str());
		ImGui::SeparatorText(c.shape.c_str());
		ImGui::Checkbox("Enabled", &c.enabled);
		ImGui::SameLine();
		ImGui::Checkbox("Is Trigger", &c.trigger);
		if (c.shape == "MeshCollider")
		{
			ImGui::SameLine();
			ImGui::Checkbox("Convex", &c.convex);
			ImGui::SetItemTooltip("Collide with the convex hull. Dynamic bodies always use the hull.");
			if (!MeshOf(owner))
				ImGui::TextWrapped("Assign a mesh to this object's Mesh Renderer.");
		}
		else
		{
			ImGui::DragNumbers("Center", &c.center.x, 3, .01f);
			if (c.shape == "BoxCollider")
				ImGui::DragNumbers("Size", &c.size.x, 3, .01f, .0001f, FLT_MAX, " m", clamp);
			else
				ImGui::DragNumber("Radius", &c.radius, .01f, .0001f, FLT_MAX, " m", clamp);
			if (c.shape == "CapsuleCollider")
			{
				ImGui::DragNumber("Height", &c.height, .01f, .0001f, FLT_MAX, " m", clamp);
				ImGui::Combo("Direction", &c.direction, "X\0Y\0Z\0");
			}
		}
		if (!c.trigger)
		{
			ImGui::DragNumber("Friction", &c.friction, .01f, 0, 100, "", clamp);
			ImGui::SliderNumber("Bounciness", &c.bounciness, 0, 1, "", clamp);
		}
		bool remove = ImGui::SmallButton("Remove collider");
		ImGui::PopID();
		if (remove)
			it = entries.erase(it);
		else
			++it;
	}
}

#pragma region Save/Load
nlohmann::ordered_json ComponentColliders::SaveUnique(nlohmann::JsonData data)
{
	data.data["Entries"] = entries;
	return data.data;
}

void ComponentColliders::LoadUnique(nlohmann::JsonData data)
{
	data.data.at("Entries").get_to(entries);
}
#pragma endregion
