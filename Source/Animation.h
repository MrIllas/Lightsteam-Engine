#pragma once

#include "Tools/NlohmannUtilities.h"
#include "MathGeoLib/include/Math/Quat.h"
#include <array>
#include <map>
#include <vector>

namespace Animation
{
	using Json = nlohmann::ordered_json;

	struct Pose
	{
		float3 position = float3::zero;
		Quat rotation = Quat::identity;
		float3 scale = float3::one;
		float4x4 Matrix() const;
		void Blend(const Pose& other, float weight);
	};

	struct Bone
	{
		std::string name;
		int parent = -1;
		Pose rest;
	};

	template<class T> struct Key
	{
		float time;
		T value;
		enum class Mode : uint8_t
		{
			Linear,
			Step,
			Curve
		};
		Mode mode = Mode::Linear;
		std::array<float, 4> in{}, out{};
	};

	struct Track
	{
		int bone = 0;
		std::vector<Key<float3>> positions;
		std::vector<Key<Quat>> rotations;
		std::vector<Key<float3>> scales;
	};

	struct Clip
	{
		std::string name;
		float length = 0;
		std::vector<Track> tracks;
		std::map<std::string, std::vector<Key<float>>> shapes;
		double framesPerSecond = 0;
		// Events are kept beside the clip data, so Rig::Write leaves them out.
		Json events = Json::array();
	};

	struct Influence
	{
		uint32_t joints[8]{};
		float weights[8]{};
		void Add(uint32_t joint, float weight);
		void Normalize();
	};

	struct Joint
	{
		int bone = 0;
		float4x4 inverseBind = float4x4::identity;
	};

	struct Delta
	{
		uint32_t vertex;
		float3 position;
		float3 normal;
		float3 tangent = float3::zero;
	};

	struct Skin
	{
		int node = 0;
		std::vector<Joint> joints;
		std::vector<Influence> influences;
		std::map<std::string, std::vector<Delta>> shapes;
	};

	struct Rig
	{
		std::vector<Bone> bones;
		std::vector<Clip> clips;
		std::vector<Skin> skins;
		int Index(const std::string& name) const;
		const Clip* Find(const std::string& name) const;
		void Sample(const Clip& clip, float time, std::vector<Pose>& pose, const std::vector<uint8_t>& mask = {}) const;
		void Matrices(const std::vector<Pose>& pose, std::vector<float4x4>& world) const;
		size_t Compress();
		Json Write() const;
		static Rig Read(const Json& data);
	};

	float Wrap(float time, float length);
	float SampleCurve(const std::vector<Key<float>>& keys, float time);
}
