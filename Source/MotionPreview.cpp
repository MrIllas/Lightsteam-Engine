#define NOMINMAX
#include "MotionPreview.h"
#include "AnimationPose.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

using namespace Animation;

namespace
{
	bool MotionRoot(const std::string& name)
	{
		return name == "root" || name == "rootbone" || name == "rootmotion" || name == "motionroot";
	}

	int MotionBone(const Rig& rig, const Clip& clip, const std::vector<float4x4>& world, float span)
	{
		// Exporters often key stationary armature nodes at both ends of a take.
		std::vector<bool> moving(rig.bones.size());
		for (const Track& track : clip.tracks)
		{
			if (track.positions.size() < 2)
				continue;
			const int parent = rig.bones.at(track.bone).parent;
			const float3 start = track.positions.front().value;
			for (const Key<float3>& key : track.positions)
			{
				float3 delta = key.value - start;
				if (parent >= 0)
					delta = world.at(parent).TransformDir(delta);
				if (std::max(std::abs(delta.x), std::abs(delta.z)) <= span * .00001f)
					continue;
				moving[track.bone] = true;
				break;
			}
		}

		int root = -1, hips = -1;
		for (int i = 0; i < int(rig.bones.size()); ++i)
		{
			const std::string name = Canonical(rig.bones[i].name);
			if (MotionRoot(name))
			{
				if (moving[i])
					return i;
				root = i;
			}
			if (moving[i] && (name == "hips" || name == "hip" || name == "pelvis"))
				hips = i;
		}
		if (hips >= 0)
			return hips;
		if (root >= 0)
			return root;

		// On unnamed rigs, follow a moving ancestor shared by most joints, never a single paw.
		std::vector<size_t> joints(rig.bones.size());
		for (const Skin& skin : rig.skins)
		{
			if (skin.joints.empty())
				joints.at(skin.node) = 1;
			for (const Joint& joint : skin.joints)
				joints.at(joint.bone) = 1;
		}
		if (rig.skins.empty())
			std::ranges::fill(joints, 1);
		const size_t total = std::ranges::count(joints, 1);
		for (int i = int(joints.size()) - 1; i >= 0; --i)
		{
			const int parent = rig.bones[i].parent;
			if (parent >= 0)
				joints[parent] += joints[i];
		}
		for (size_t i = 0; i < joints.size(); ++i)
		{
			if (moving[i] && joints[i] > total / 2)
				return int(i);
		}
		return -1;
	}

	float HeadingCorrection(const float4x4& start, const float4x4& current)
	{
		// Project all three axes onto the floor. FBX rigs can have a vertical local Z axis.
		float dot = 0, cross = 0;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float3 a = current.Col3(axis);
			const float3 b = start.Col3(axis);
			dot += a.x * b.x + a.z * b.z;
			cross += a.z * b.x - a.x * b.z;
		}
		return std::atan2(cross, dot);
	}
}

std::vector<size_t> Animation::Rank(const std::string& take, const std::vector<Performer>& models)
{
	using Score = std::pair<size_t, size_t>;
	std::vector<Score> scores;
	for (const Performer& model : models)
	{
		const size_t shared = std::mismatch(take.begin(), take.end(), model.path.begin(), model.path.end()).first - take.begin();
		// Between equally close models, prefer one without takes of its own.
		scores.emplace_back(shared * 2 + size_t(model.still), scores.size());
	}
	std::ranges::stable_sort(scores, std::greater<>(), &Score::first);
	std::vector<size_t> order;
	for (const Score& score : scores)
		order.push_back(score.second);
	return order;
}

std::vector<std::string> Animation::JointNames(const Rig& rig)
{
	std::set<int> indices;
	for (const Skin& skin : rig.skins)
	{
		for (const Joint& joint : skin.joints)
			indices.insert(joint.bone);
	}
	std::vector<std::string> result;
	for (int index : indices)
		result.push_back(rig.bones.at(index).name);
	return result;
}

BoneNames::BoneNames(const Rig& rig)
{
	for (const Bone& bone : rig.bones)
	{
		names.insert(bone.name);
		aliases.insert(Canonical(bone.name));
	}
}

JointMatch BoneNames::Compare(const std::vector<std::string>& joints) const
{
	size_t exact = 0, mapped = 0;
	for (const std::string& name : joints)
	{
		if (names.contains(name))
			++exact;
		if (aliases.contains(Canonical(name)))
			++mapped;
	}
	if (!joints.empty() && exact == joints.size())
		return JointMatch::Exact;
	if (mapped >= 3 && mapped * 2 >= joints.size())
		return JointMatch::Retargetable;
	return JointMatch::None;
}

void MotionAnchor::Set(const Rig& rig, const Clip& clip, const std::vector<float4x4>& start, float span)
{
	bone = MotionBone(rig, clip, start, span);
	if (bone < 0)
		return;
	origin = start.at(bone);
	lockHeading = MotionRoot(Canonical(rig.bones[bone].name));
}

void MotionAnchor::Clear()
{
	bone = -1;
}

float4x4 MotionAnchor::Correction(const std::vector<float4x4>& world) const
{
	if (bone < 0)
		return float4x4::identity;
	const float4x4 current = world.at(bone);
	float3 anchor = origin.TranslatePart();
	anchor.y = current.TranslatePart().y;
	float4x4 correction = float4x4::identity;
	if (lockHeading)
		correction = float4x4::RotateY(HeadingCorrection(origin, current));
	correction.SetTranslatePart(anchor - correction.TransformDir(current.TranslatePart()));
	return correction;
}

void MotionAnchor::Apply(std::vector<float4x4>& world) const
{
	if (bone < 0)
		return;
	const float4x4 correction = Correction(world);
	for (float4x4& matrix : world)
		matrix = correction * matrix;
}
