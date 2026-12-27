#define NOMINMAX
#include "ComponentAnimator.h"
#include "ComponentTransform.h"
#include "ComponentRigidbody.h"
#include "ComponentColliders.h"
#include "ComponentCharacterController.h"
#include "ComponentJoints.h"
#include "GameObject.h"
#include "Physics.h"
#include "ScriptRuntime.h"
#include <algorithm>
#include <set>

void ComponentAnimator::ConfigureBodies(bool addJoints)
{
	Resolve();
	if (!rig || !owner->GetComponent(TRANSFORM)) return;
	std::map<int, GameObject*> bodies;
	std::set<int> used;
	for (auto& skin : rig->skins)
	{
		for (auto& joint : skin.joints) used.insert(joint.bone);
	}
	for (int index : used)
	{
		const auto& bone = rig->bones[index];
		std::string name = "Bone " + bone.name;
		if (std::ranges::any_of(owner->children, [&](auto* child) { return child->name == name; })) continue;
		auto* node = new GameObject(name);
		owner->AddChildren(node);
		auto* t = node->GetComponent<ComponentTransform>(TRANSFORM);
		auto* root = owner->GetComponent<ComponentTransform>(TRANSFORM);
		t->SetWorldMatrix(matrices[index].Transposed() * root->GetWorldMatrix());
		auto* body = static_cast<ComponentRigidbody*>(node->CreateComponent(RIGIDBODY));
		body->settings.isKinematic = true;
		float distance = std::clamp(bone.rest.position.Length(), .07f, .8f);
		auto& shape = ComponentColliders::Add(node, "SphereCollider");
		shape.radius = distance * .35f;
		bodies[index] = node;
		int parent = bone.parent;
		while (parent >= 0 && !bodies.contains(parent)) parent = rig->bones[parent].parent;
		if (addJoints && parent >= 0)
		{
			auto& joint = ComponentJoints::Add(node, "BallJoint");
			joint.connected = bodies.at(parent)->uuid;
			joint.useLimits = true;
			joint.maxLimit = 65;
		}
		settings["bodies"][name] = bone.name;
	}
	Physics::Invalidate();
}

void ComponentAnimator::ApplyImpact(const std::string& bone, float3 impulse, float seconds)
{
	if (!impulse.IsFinite() || !std::isfinite(seconds)) throw std::invalid_argument("Invalid impact");
	if (settings.contains("bodies"))
	{
		auto& bindings = settings.at("bodies");
		for (auto* object : owner->children)
		{
			if (!bindings.contains(object->name) || bindings.at(object->name) != bone) continue;
			auto* body = object->GetComponent<ComponentRigidbody>(RIGIDBODY);
			if (!body) break;
			// A full ragdoll stays limp. Only an animated body returns to its pose.
			if (physicsWeight <= 0)
			{
				bodyWeights[bone] = 1;
				recovery = std::max(.001f, seconds);
			}
			body->settings.isKinematic = false;
			body->motion.impulse += impulse;
			body->motion.sleeping = false;
			body->motion.sleepChanged = true;
			Physics::Invalidate();
			return;
		}
	}
	throw std::invalid_argument("Build a ragdoll with a body for " + bone);
}

void ComponentAnimator::PhysicalPose(float dt)
{
	if (!rig || !settings.contains("bodies")) return;
	auto* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform) return;
	auto world = transform->GetWorldMatrix().Transposed();
	auto inverse = world;
	if (!inverse.Inverse()) return;
	if (recovery > 0 && dt > 0)
	{
		float factor = std::max(0.f, 1 - dt / recovery);
		physicsWeight *= factor;
		for (auto& [bone, weight] : bodyWeights) weight *= factor;
		recovery = std::max(0.f, recovery - dt);
		if (recovery == 0) bodyWeights.clear();
	}
	auto& bindings = settings.at("bodies");
	for (auto* object : owner->children)
	{
		if (!bindings.contains(object->name)) continue;
		std::string name = bindings.at(object->name);
		auto i = rig->Index(name);
		auto* body = object->GetComponent<ComponentRigidbody>(RIGIDBODY);
		auto* t = object->GetComponent<ComponentTransform>(TRANSFORM);
		if (i < 0 || !body || !t) continue;
		float weight = bodyWeights.contains(name) ? bodyWeights.at(name) : physicsWeight;
		bool kinematic = weight <= 0;
		if (kinematic != body->settings.isKinematic)
		{
			body->settings.isKinematic = kinematic;
			Physics::Invalidate();
		}
		auto target = world * matrices[i];
		if (kinematic)
		{
			t->SetWorldMatrix(target.Transposed());
			continue;
		}
		auto sim = t->GetWorldMatrix().Transposed();
		Animation::Pose desired, physical;
		target.Decompose(desired.position, desired.rotation, desired.scale);
		sim.Decompose(physical.position, physical.rotation, physical.scale);
		float drive = settings.value("drive", 0.f);
		if (drive > 0 && dt > 0)
		{
			float damping = 2 * sqrtf(drive);
			auto& motion = body->motion;
			Quat error = desired.rotation * physical.rotation.Conjugated();
			float3 correction(error.x, error.y, error.z);
			if (error.w < 0) correction = -correction;
			motion.angularAcceleration += correction * (drive * 2) - motion.angularVelocity * damping;
			motion.force += ((desired.position - physical.position) * drive - motion.velocity * damping) * body->settings.mass;
		}
		desired.Blend(physical, weight);
		auto original = matrices[i];
		matrices[i] = inverse * desired.Matrix();
		if (!original.Inverse()) continue;
		auto change = matrices[i] * original;
		for (size_t j = i + 1; j < matrices.size(); ++j)
		{
			for (int parent = rig->bones[j].parent; parent >= 0; parent = rig->bones[parent].parent)
			{
				if (parent != i) continue;
				matrices[j] = change * matrices[j];
				break;
			}
		}
	}
}

void ComponentAnimator::TrackTargets(GameObject* root)
{
	targets.clear();
	if (settings.at("constraints").empty()) return;
	auto* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform) return;
	auto inverse = transform->GetWorldMatrix().Transposed();
	if (!inverse.Inverse()) return;
	for (auto& task : settings.at("constraints"))
	{
		auto id = task.value("targetNode", "");
		if (id.empty() || targets.contains(id)) continue;
		auto* node = Scripts::Find(root, id);
		auto* target = node ? node->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		if (target) targets[id] = inverse.TransformPos(target->GetWorldMatrix().Transposed().TranslatePart());
	}
}

void ComponentAnimator::Ground(GameObject* root)
{
	if (!rig || !settings.contains("feet") || settings.at("feet").empty()) return;
	auto* t = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!t) return;
	auto* controller = owner->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
	if (controller && controller->active && !controller->grounded) return;
	auto world = t->GetWorldMatrix().Transposed();
	auto inverse = world;
	if (!inverse.Inverse()) return;
	float lift = std::clamp(settings.value("groundRange", .35f), .02f, 5.f);
	float correction = 0;
	Json tasks = Json::array();
	std::vector<std::pair<int, Quat>> feet;
	auto orientation = [&](int bone)
	{
		auto result = Quat::identity;
		for (int i = bone; i >= 0; i = rig->bones[i].parent) result = scratch[i].rotation * result;
		return result.Normalized();
	};
	for (auto& leg : settings.at("feet"))
	{
		int end = rig->Index(leg.at("bone"));
		float weight = std::clamp(leg.value("weight", 1.f), 0.f, 1.f);
		if (end < 0 || weight <= 0) continue;
		auto p = world.TransformPos(matrices[end].TranslatePart());
		Scripts::RayQuery ray{{p.x, p.y + lift, p.z}, {0, -1, 0}, 2 * lift, settings.value("groundMask", -1), 0, 0, 16};
		const Scripts::RayResult* hits = nullptr;
		int count = Physics::Cast(root, ray, &hits);
		for (int i = 0; i < count; ++i)
		{
			if (!hits[i].owner || owner->uuid == hits[i].owner || hits[i].normal[1] < .3f) continue;
			auto* hit = Scripts::Find(root, hits[i].owner);
			while (hit && hit != owner) hit = hit->parent;
			if (hit == owner) continue;
			// A lifted foot keeps its height above the ground. A planted one rests on its sole.
			const float raised = p.y - world.TranslatePart().y;
			auto contact = float3(hits[i].point) + float3::unitY * std::max(leg.value("offset", .04f), raised);
			auto goal = inverse.TransformPos(contact);
			correction = std::min(correction, weight * (contact.y - p.y));
			auto task = leg;
			task["kind"] = "TwoBone";
			task["target"] = {goal.x, goal.y, goal.z};
			tasks.push_back(task);
			auto normal = world.Transposed().TransformDir(float3(hits[i].normal));
			if (normal.LengthSq() > .001f)
			{
				auto rotation = Quat::RotateFromTo(float3::unitY, normal.Normalized());
				feet.emplace_back(end, Quat::identity.Slerp(rotation, weight) * orientation(end));
			}
			break;
		}
	}
	if (tasks.empty()) return;
	int pelvis = rig->Index(settings.value("pelvis", "Hips"));
	if (pelvis >= 0 && correction < 0)
	{
		int parent = rig->bones[pelvis].parent;
		auto basis = parent < 0 ? world : world * matrices[parent];
		if (basis.Inverse())
		{
			scratch[pelvis].position += basis.TransformDir(float3::unitY * std::max(-lift, correction));
			rig->Matrices(scratch, matrices);
		}
	}
	Constraints(tasks);
	// The leg solve rotates each ankle's parent. Preserve the intended sole angle in model space.
	for (auto& [bone, desired] : feet)
	{
		auto parent = orientation(rig->bones[bone].parent);
		scratch[bone].rotation = (parent.Conjugated() * desired).Normalized();
	}
	rig->Matrices(scratch, matrices);
}
