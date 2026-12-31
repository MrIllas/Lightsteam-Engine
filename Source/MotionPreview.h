#pragma once

#include "Animation.h"
#include <set>
#include <string>
#include <vector>

// Shared by the Vault and the Library to show a take on a model.
namespace Animation
{
	enum class JointMatch
	{
		None,
		Retargetable,
		Exact
	};

	// A model that may show a take without a mesh.
	struct Performer
	{
		std::string path;
		bool still = false; // It has no takes of its own.
	};

	// Orders the models by how close they are to the take in the folders. Returns their positions, best first.
	std::vector<size_t> Rank(const std::string& take, const std::vector<Performer>& models);

	// The names of the joints that deform the meshes of a rig.
	std::vector<std::string> JointNames(const Rig& rig);

	// Compares the bones of a take with the joints of a model.
	class BoneNames
	{
	public:
		BoneNames() = default;
		explicit BoneNames(const Rig& rig);
		JointMatch Compare(const std::vector<std::string>& joints) const;

	private:
		std::set<std::string> names, aliases;
	};

	// Keeps a take on the spot where it starts, so it never walks out of its picture.
	class MotionAnchor
	{
	public:
		// The span is the largest side of the model. It separates real motion from stationary keys.
		void Set(const Rig& rig, const Clip& clip, const std::vector<float4x4>& start, float span);
		void Clear();
		// What moves this pose back to the spot.
		float4x4 Correction(const std::vector<float4x4>& world) const;
		void Apply(std::vector<float4x4>& world) const;

	private:
		int bone = -1;
		float4x4 origin = float4x4::identity;
		bool lockHeading = false;
	};
}
