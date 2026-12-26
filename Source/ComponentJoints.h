#pragma once
#include "Component.h"
#include <vector>

// One joint between the object's body and another body or the world.
// Distances are in metres and angles in degrees. Hinges use the limits as angles, sliders and distances as lengths.
struct JointSettings
{
	std::string instanceId, shape = "FixedJoint";
	bool enabled = true;
	// The UUID of the connected object. Empty connects to the world.
	std::string connected;
	float3 anchor = {0, 0, 0};
	// Distance joints only. A point on the connected object, or in the world.
	float3 connectedAnchor = {0, 0, 0};
	float3 axis = {1, 0, 0};
	// Newtons. Zero never breaks.
	float breakForce = 0;
	bool collideConnected = false;

	bool useLimits = false;
	float minLimit = 0, maxLimit = 0;
	bool useMotor = false;
	// Degrees per second and newton metres for hinges, metres per second and newtons for sliders.
	float motorSpeed = 0, motorForce = 0;
	// Distance joints only. Zero frequency keeps the limits rigid.
	float springFrequency = 0, springDamping = 0.5f;

	nlohmann::ordered_json Save() const;
	// Checks every setting, including combinations, before changing anything.
	void Update(const nlohmann::ordered_json& values);
	bool operator==(const JointSettings& other) const;

	bool HasAxis() const { return shape == "HingeJoint" || shape == "SliderJoint" || shape == "BallJoint"; }
	bool HasLimits() const { return HasAxis() || shape == "DistanceJoint"; }
	bool HasMotor() const { return shape == "HingeJoint" || shape == "SliderJoint"; }

private:
	void Set(const std::string& name, const nlohmann::ordered_json& value);
	void Check() const;
};

void to_json(nlohmann::ordered_json&, const JointSettings&);
void from_json(const nlohmann::ordered_json&, JointSettings&);

class ComponentJoints final : public Component
{
public:
	ComponentJoints(GameObject* owner, std::string id);

	void UpdateGUI() override;

	static constexpr const char* shapes[] = {"FixedJoint", "HingeJoint", "SliderJoint", "DistanceJoint", "BallJoint"};
	static bool IsShape(const std::string& name);
	static JointSettings Initial(const std::string& shape);
	// Adds the Transform, the Rigidbody and the joint group when they are missing.
	static JointSettings& Add(GameObject* object, const std::string& shape);

	std::vector<JointSettings> entries;

private:
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
};
