#include "ComponentJoints.h"
#include "Tools/NlohmannUtilities.h"
#include "Tools/MathGeoLibUtilities.h"
#include "NumberField.h"
#include "GameObject.h"
#include "LSUUID.h"

#include "ImGui/imgui.h"

#include <algorithm>
#include <cfloat>
#include <stdexcept>

namespace
{
	void CheckShape(const std::string& shape)
	{
		if (!ComponentJoints::IsShape(shape))
			throw std::runtime_error("Invalid joint type: " + shape);
	}

	JointSettings Defaults(const std::string& shape)
	{
		CheckShape(shape);
		JointSettings joint;
		joint.shape = shape;
		if (shape == "HingeJoint")
		{
			joint.minLimit = -45;
			joint.maxLimit = 45;
			joint.motorSpeed = 90;
			joint.motorForce = 100;
		}
		if (shape == "SliderJoint")
		{
			joint.minLimit = -1;
			joint.maxLimit = 1;
			joint.motorSpeed = 1;
			joint.motorForce = 100;
		}
		if (shape == "DistanceJoint")
			joint.maxLimit = 1;
		if (shape == "BallJoint")
		{
			joint.axis = {0, 1, 0};
			joint.maxLimit = 45;
		}
		return joint;
	}

	void DrawTarget(GameObject* owner, JointSettings& joint)
	{
		GameObject* root = owner;
		while (root->parent)
		{
			root = root->parent;
		}
		GameObject* target = joint.connected.empty() ? nullptr : root->FindById(joint.connected);
		const char* label = joint.connected.empty() ? "World" : target ? target->name.c_str() : "Missing object";
		ImGui::Button(label, {ImGui::CalcItemWidth(), 0});
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("Nodes"))
			{
				std::string dropped = static_cast<const char*>(payload->Data);
				if (dropped != owner->uuid && dropped != root->uuid)
					joint.connected = dropped;
			}
			ImGui::EndDragDropTarget();
		}
		ImGui::SetItemTooltip("Drop an object from the Hierarchy to connect to it.");
		ImGui::SameLine();
		ImGui::TextUnformatted("Connected to");
		if (!joint.connected.empty() && ImGui::SmallButton("Connect to the world"))
			joint.connected.clear();
	}

	void DrawLimits(JointSettings& joint)
	{
		constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
		if (joint.shape == "DistanceJoint")
		{
			ImGui::DragNumber("Min distance", &joint.minLimit, 0.01f, 0, joint.maxLimit, " m", clamp);
			ImGui::DragNumber("Max distance", &joint.maxLimit, 0.01f, joint.minLimit, FLT_MAX, " m", clamp);
			ImGui::DragNumber("Spring frequency", &joint.springFrequency, 0.05f, 0, 1000, " Hz", clamp);
			ImGui::DragNumber("Spring damping", &joint.springDamping, 0.01f, 0, 1000, "", clamp);
			return;
		}
		ImGui::Checkbox("Use limits", &joint.useLimits);
		if (!joint.useLimits)
			return;
		if (joint.shape == "BallJoint")
			ImGui::SliderFloat("Cone angle", &joint.maxLimit, 0, 180, "%.0f deg", clamp);
		else if (joint.shape == "HingeJoint")
		{
			ImGui::SliderFloat("Min angle", &joint.minLimit, -180, 0, "%.0f deg", clamp);
			ImGui::SliderFloat("Max angle", &joint.maxLimit, 0, 180, "%.0f deg", clamp);
		}
		else
		{
			ImGui::DragNumber("Min distance", &joint.minLimit, 0.01f, -FLT_MAX, 0, " m", clamp);
			ImGui::DragNumber("Max distance", &joint.maxLimit, 0.01f, 0, FLT_MAX, " m", clamp);
		}
	}

	void DrawMotor(JointSettings& joint)
	{
		const bool hinge = joint.shape == "HingeJoint";
		ImGui::Checkbox("Use motor", &joint.useMotor);
		if (!joint.useMotor)
			return;
		if (hinge)
			ImGui::DragFloat("Motor speed", &joint.motorSpeed, 1.f, 0, 0, "%.1f deg/s");
		else
			ImGui::DragNumber("Motor speed", &joint.motorSpeed, 0.01f, 0, 0, " m/s");
		ImGui::DragFloat(hinge ? "Motor torque" : "Motor force", &joint.motorForce, 1, 0, FLT_MAX, hinge ? "%.1f N m" : "%.1f N",
			ImGuiSliderFlags_AlwaysClamp);
	}
}

nlohmann::ordered_json JointSettings::Save() const
{
	nlohmann::ordered_json j = {{"shape", shape}, {"instanceId", instanceId}, {"enabled", enabled}, {"connected", connected},
		{"anchor", SettingValues::FromVector(anchor)}, {"breakForce", breakForce}, {"collideConnected", collideConnected}};
	if (HasAxis())
		j["axis"] = SettingValues::FromVector(axis);
	if (HasLimits())
	{
		if (shape != "DistanceJoint")
			j["useLimits"] = useLimits;
		if (shape != "BallJoint")
			j["minLimit"] = minLimit;
		j["maxLimit"] = maxLimit;
	}
	if (HasMotor())
	{
		j["useMotor"] = useMotor;
		j["motorSpeed"] = motorSpeed;
		j["motorForce"] = motorForce;
	}
	if (shape == "DistanceJoint")
	{
		j["connectedAnchor"] = SettingValues::FromVector(connectedAnchor);
		j["springFrequency"] = springFrequency;
		j["springDamping"] = springDamping;
	}
	return j;
}

void JointSettings::Set(const std::string& name, const nlohmann::ordered_json& value)
{
	using namespace SettingValues;
	constexpr float limit = 1e9f;
	const bool distance = shape == "DistanceJoint";
	if (name == "enabled")
		enabled = ToToggle(name, value);
	else if (name == "connected")
		connected = value.get<std::string>();
	else if (name == "anchor")
		anchor = ToVector(name, value);
	else if (name == "breakForce")
		breakForce = ToNumber(name, value, 0, FLT_MAX);
	else if (name == "collideConnected")
		collideConnected = ToToggle(name, value);
	else if (name == "axis" && HasAxis())
		axis = ToVector(name, value);
	else if (name == "useLimits" && HasAxis())
		useLimits = ToToggle(name, value);
	else if (name == "minLimit" && HasLimits() && shape != "BallJoint")
		minLimit = ToNumber(name, value, -limit, limit);
	else if (name == "maxLimit" && HasLimits())
		maxLimit = ToNumber(name, value, 0, limit);
	else if (name == "useMotor" && HasMotor())
		useMotor = ToToggle(name, value);
	else if (name == "motorSpeed" && HasMotor())
		motorSpeed = ToNumber(name, value, -limit, limit);
	else if (name == "motorForce" && HasMotor())
		motorForce = ToNumber(name, value, 0, limit);
	else if (name == "connectedAnchor" && distance)
		connectedAnchor = ToVector(name, value);
	else if (name == "springFrequency" && distance)
		springFrequency = ToNumber(name, value, 0, 1000);
	else if (name == "springDamping" && distance)
		springDamping = ToNumber(name, value, 0, 1000);
	else
		throw std::runtime_error("Unknown " + shape + " setting '" + name + "'.");
}

void JointSettings::Check() const
{
	if (HasAxis() && axis.LengthSq() < 1e-12f)
		throw std::runtime_error("The axis of a " + shape + " cannot be zero.");
	if (shape == "DistanceJoint" && (minLimit < 0 || minLimit > maxLimit))
		throw std::runtime_error("DistanceJoint limits must be zero or more, with the minimum first.");
	if (HasMotor() && minLimit > 0)
		throw std::runtime_error("The minimum limit of a " + shape + " must be zero or less.");
	const bool angles = shape == "HingeJoint" || shape == "BallJoint";
	if (angles && (minLimit < -180 || maxLimit > 180))
		throw std::runtime_error(shape + " limits must be -180 to 180 degrees.");
}

void JointSettings::Update(const nlohmann::ordered_json& values)
{
	JointSettings next = *this;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : values.items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& value = nameEntry.value();
		next.Set(name, value);
	}
	next.Check();
	*this = next;
}

bool JointSettings::operator==(const JointSettings& other) const
{
	return instanceId == other.instanceId && shape == other.shape && enabled == other.enabled && connected == other.connected &&
		MathGeoLibUtilities::EqualExact(anchor, other.anchor) && MathGeoLibUtilities::EqualExact(connectedAnchor, other.connectedAnchor) &&
		MathGeoLibUtilities::EqualExact(axis, other.axis) && breakForce == other.breakForce && collideConnected == other.collideConnected &&
		useLimits == other.useLimits && minLimit == other.minLimit && maxLimit == other.maxLimit && useMotor == other.useMotor &&
		motorSpeed == other.motorSpeed && motorForce == other.motorForce && springFrequency == other.springFrequency &&
		springDamping == other.springDamping;
}

void to_json(nlohmann::ordered_json& j, const JointSettings& joint)
{
	j = joint.Save();
}

void from_json(const nlohmann::ordered_json& j, JointSettings& joint)
{
	JointSettings next = Defaults(j.at("shape").get<std::string>());
	j.at("instanceId").get_to(next.instanceId);
	nlohmann::ordered_json values = j;
	values.erase("shape");
	values.erase("instanceId");
	next.Update(values);
	joint = next;
}

ComponentJoints::ComponentJoints(GameObject* owner, std::string id) : Component(owner, id)
{
	type = JOINTS;
}

bool ComponentJoints::IsShape(const std::string& name)
{
	return std::ranges::find(shapes, name) != std::end(shapes);
}

JointSettings ComponentJoints::Initial(const std::string& shape)
{
	return Defaults(shape);
}

JointSettings& ComponentJoints::Add(GameObject* object, const std::string& shape)
{
	JointSettings joint = Defaults(shape);
	joint.instanceId = LS_UUID::Generate();
	if (!object->GetComponent(TRANSFORM))
		object->CreateComponent(TRANSFORM);
	if (!object->GetComponent(RIGIDBODY))
		object->CreateComponent(RIGIDBODY);
	ComponentJoints* group = object->GetComponent<ComponentJoints>(JOINTS);
	if (!group)
		group = static_cast<ComponentJoints*>(object->CreateComponent(JOINTS));
	return group->entries.emplace_back(joint);
}

void ComponentJoints::UpdateGUI()
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	if (!owner->GetComponent(RIGIDBODY))
		ImGui::TextWrapped("Add a Rigidbody. Joints only work between bodies.");
	for (std::vector<JointSettings>::iterator it = entries.begin(); it != entries.end();)
	{
		JointSettings& joint = *it;
		ImGui::PushID(joint.instanceId.c_str());
		ImGui::SeparatorText(joint.shape.c_str());
		ImGui::Checkbox("Enabled", &joint.enabled);
		ImGui::SameLine();
		ImGui::Checkbox("Collide with connected", &joint.collideConnected);
		DrawTarget(owner, joint);
		ImGui::DragNumbers("Anchor", &joint.anchor.x, 3, 0.01f);
		if (joint.shape == "DistanceJoint")
			ImGui::DragNumbers("Connected anchor", &joint.connectedAnchor.x, 3, 0.01f);
		if (joint.HasAxis())
		{
			const float3 previous = joint.axis;
			ImGui::DragNumbers("Axis", &joint.axis.x, 3, 0.01f);
			if (joint.axis.LengthSq() < 1e-6f)
				joint.axis = previous;
		}
		if (joint.HasLimits())
			DrawLimits(joint);
		if (joint.HasMotor())
			DrawMotor(joint);
		ImGui::DragFloat("Break force", &joint.breakForce, 1, 0, FLT_MAX, joint.breakForce > 0 ? "%.0f N" : "Never breaks", clamp);
		bool remove = ImGui::SmallButton("Remove joint");
		ImGui::PopID();
		if (remove)
			it = entries.erase(it);
		else
			++it;
	}
}

#pragma region Save/Load
nlohmann::ordered_json ComponentJoints::SaveUnique(nlohmann::JsonData data)
{
	data.data["Entries"] = entries;
	return data.data;
}

void ComponentJoints::LoadUnique(nlohmann::JsonData data)
{
	data.data.at("Entries").get_to(entries);
}
#pragma endregion

bool JointSettings::HasAxis() const
{
	return shape == "HingeJoint" || shape == "SliderJoint" || shape == "BallJoint";
}

bool JointSettings::HasLimits() const
{
	return HasAxis() || shape == "DistanceJoint";
}

bool JointSettings::HasMotor() const
{
	return shape == "HingeJoint" || shape == "SliderJoint";
}
