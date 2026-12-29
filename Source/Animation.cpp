#include "Animation.h"
#include <algorithm>
#include <cmath>

namespace Animation
{
	float Wrap(float time, float length)
	{
		if (length <= 0) return 0;
		float value = fmodf(time, length);
		return value < 0 ? value + length : value;
	}

	float4x4 Pose::Matrix() const
	{
		return float4x4::FromTRS(position, rotation, scale);
	}

	void Pose::Blend(const Pose& other, float weight)
	{
		position += (other.position - position) * weight;
		rotation = rotation.Slerp(other.rotation, weight).Normalized();
		scale += (other.scale - scale) * weight;
	}

	void Influence::Add(uint32_t joint, float weight)
	{
		if (!std::isfinite(weight) || weight < 0) throw std::runtime_error("Invalid bone weight");
		for (int i = 0; i < 8 && weight > 0; ++i)
		{
			if (weight <= weights[i]) continue;
			std::swap(weights[i], weight);
			std::swap(joints[i], joint);
		}
	}

	void Influence::Normalize()
	{
		double sum = 0;
		for (auto w : weights) sum += w;
		if (sum > 0)
		{
			for (auto& w : weights) w = float(w / sum);
		}
	}

	template<class T>
	static T SampleKeys(const std::vector<Key<T>>& keys, float time, T fallback)
	{
		if (keys.empty()) return fallback;
		if (time <= keys.front().time) return keys.front().value;
		if (time >= keys.back().time) return keys.back().value;
		auto b = std::upper_bound(keys.begin(), keys.end(), time,
			[](float t, const auto& key) { return t < key.time; });
		auto a = b - 1;
		if (a->mode == Key<T>::Mode::Step) return a->value;
		float span = b->time - a->time;
		float u = (time - a->time) / span;
		if (a->mode == Key<T>::Mode::Curve)
		{
			auto mix = [&](float x, float y, int axis)
			{
				float m = a->out[axis] * span, n = b->in[axis] * span;
				return x + u * (m + u * (3 * (y - x) - 2 * m - n + u * (2 * (x - y) + m + n)));
			};
			if constexpr (std::is_same_v<T, float>) return mix(a->value, b->value, 0);
			else if constexpr (std::is_same_v<T, Quat>)
			{
				Quat q(mix(a->value.x, b->value.x, 0), mix(a->value.y, b->value.y, 1),
					mix(a->value.z, b->value.z, 2), mix(a->value.w, b->value.w, 3));
				return q.LengthSq() > 1e-10f ? q.Normalized() : a->value;
			}
			else return float3(mix(a->value.x, b->value.x, 0), mix(a->value.y, b->value.y, 1), mix(a->value.z, b->value.z, 2));
		}
		if constexpr (std::is_same_v<T, Quat>) return a->value.Slerp(b->value, u).Normalized();
		else return a->value + (b->value - a->value) * u;
	}

	float SampleCurve(const std::vector<Key<float>>& keys, float time)
	{
		return SampleKeys(keys, time, 0.f);
	}

	int Rig::Index(const std::string& name) const
	{
		for (int i = 0; i < int(bones.size()); ++i)
		{
			if (bones[i].name == name) return i;
		}
		return -1;
	}

	const Clip* Rig::Find(const std::string& name) const
	{
		for (auto& clip : clips)
		{
			if (clip.name == name) return &clip;
		}
		return nullptr;
	}

	void Rig::Sample(const Clip& clip, float time, std::vector<Pose>& pose, const std::vector<uint8_t>& mask) const
	{
		pose.resize(bones.size());
		for (size_t i = 0; i < bones.size(); ++i) pose[i] = bones[i].rest;
		for (const auto& track : clip.tracks)
		{
			if (!mask.empty() && !mask.at(track.bone)) continue;
			auto& p = pose.at(track.bone);
			p.position = SampleKeys(track.positions, time, p.position);
			p.rotation = SampleKeys(track.rotations, time, p.rotation);
			p.scale = SampleKeys(track.scales, time, p.scale);
		}
	}

	void Rig::Matrices(const std::vector<Pose>& pose, std::vector<float4x4>& world) const
	{
		world.resize(bones.size());
		for (size_t i = 0; i < bones.size(); ++i)
		{
			int parent = bones[i].parent;
			world[i] = pose[i].Matrix();
			if (parent >= 0) world[i] = world[parent] * world[i];
		}
	}

	static Json Pack(float3 v) { return {v.x, v.y, v.z}; }
	static Json Pack(Quat q) { return {q.x, q.y, q.z, q.w}; }
	static Json Pack(float v) { return v; }

	template<class T>
	static Json WriteKeys(const std::vector<Key<T>>& keys)
	{
		Json result = Json::array();
		for (const auto& key : keys)
		{
			Json row = {key.time, Pack(key.value)};
			if (key.mode != Key<T>::Mode::Linear)
			{
				row.push_back(int(key.mode));
				if (key.mode == Key<T>::Mode::Curve)
				{
					row.push_back(key.in);
					row.push_back(key.out);
				}
			}
			result.push_back(std::move(row));
		}
		return result;
	}

	Json Rig::Write() const
	{
		Json result = {{"bones", Json::array()}, {"clips", Json::array()}, {"skins", Json::array()}};
		for (const auto& bone : bones)
		{
			const auto& p = bone.rest;
			result["bones"].push_back({bone.name, bone.parent, Pack(p.position), Pack(p.rotation), Pack(p.scale)});
		}
		for (auto& clip : clips)
		{
			Json tracks = Json::array(), shapes = Json::object();
			for (auto& t : clip.tracks)
			{
				tracks.push_back({t.bone, WriteKeys(t.positions), WriteKeys(t.rotations), WriteKeys(t.scales)});
			}
			for (auto& [name, keys] : clip.shapes) shapes[name] = WriteKeys(keys);
			Json row = {clip.name, clip.length, std::move(tracks), std::move(shapes)};
			if (clip.framesPerSecond > 0 && std::isfinite(clip.framesPerSecond)) row.push_back(clip.framesPerSecond);
			result["clips"].push_back(std::move(row));
		}
		for (auto& skin : skins)
		{
			Json joints = Json::array(), weights = Json::array(), shapes = Json::object();
			for (auto& joint : skin.joints)
			{
				auto p = joint.inverseBind.ptr();
				joints.push_back({joint.bone, std::vector<float>(p, p + 16)});
			}
			for (auto& inf : skin.influences)
			{
				Json row = Json::array();
				for (int i = 0; i < 8 && inf.weights[i] > 0; ++i)
				{
					row.push_back(inf.joints[i]);
					row.push_back(inf.weights[i]);
				}
				weights.push_back(std::move(row));
			}
			for (auto& [name, deltas] : skin.shapes)
			{
				for (auto& d : deltas)
				{
					Json delta = {d.vertex, Pack(d.position), Pack(d.normal)};
					if (d.tangent.LengthSq() > 0) delta.push_back(Pack(d.tangent));
					shapes[name].push_back(std::move(delta));
				}
			}
			result["skins"].push_back({skin.node, std::move(joints), std::move(weights), std::move(shapes)});
		}
		return result;
	}

	static float3 Vector(const Json& a)
	{
		float3 v(a.at(0), a.at(1), a.at(2));
		if (!v.IsFinite()) throw std::runtime_error("Invalid animation vector");
		return v;
	}

	static Quat Rotation(const Json& a)
	{
		Quat value(a.at(0), a.at(1), a.at(2), a.at(3));
		if (!value.IsFinite() || value.LengthSq() < 1e-12f) throw std::runtime_error("Invalid rotation");
		return value.Normalized();
	}

	template<class T, class ReadValue>
	static void ReadKeys(const Json& data, std::vector<Key<T>>& keys, ReadValue read)
	{
		for (auto& row : data)
		{
			float time = row.at(0);
			if (!std::isfinite(time) || (!keys.empty() && time < keys.back().time))
				throw std::runtime_error("Invalid keyframe time");
			keys.push_back({time, read(row.at(1))});
			auto& key = keys.back();
			if (row.size() > 2) key.mode = static_cast<typename Key<T>::Mode>(row.at(2).get<int>());
			if (key.mode == Key<T>::Mode::Curve)
			{
				key.in = row.at(3).get<std::array<float, 4>>();
				key.out = row.at(4).get<std::array<float, 4>>();
			}
		}
	}

	Rig Rig::Read(const Json& data)
	{
		Rig rig;
		auto index = [&](int i)
		{
			if (i < 0 || size_t(i) >= rig.bones.size()) throw std::runtime_error("Invalid bone index");
			return i;
		};
		for (auto& row : data.at("bones"))
		{
			int parent = row.at(1);
			if (parent != -1) index(parent);
			rig.bones.push_back({row.at(0), parent, {Vector(row.at(2)), Rotation(row.at(3)), Vector(row.at(4))}});
		}
		for (auto& row : data.at("clips"))
		{
			auto& clip = rig.clips.emplace_back();
			clip.name = row.at(0);
			clip.length = row.at(1);
			if (!(clip.length >= 0 && std::isfinite(clip.length))) throw std::runtime_error("Invalid clip duration");
			if (row.size() > 4 && row.at(4).is_number())
			{
				const double rate = row.at(4).get<double>();
				if (rate > 0 && std::isfinite(rate)) clip.framesPerSecond = rate;
			}
			for (auto& t : row.at(2))
			{
				auto& track = clip.tracks.emplace_back();
				track.bone = index(t.at(0));
				ReadKeys(t.at(1), track.positions, Vector);
				ReadKeys(t.at(2), track.rotations, Rotation);
				ReadKeys(t.at(3), track.scales, Vector);
			}
			for (auto& [name, keys] : row.at(3).items())
				ReadKeys(keys, clip.shapes[name], [](auto& v) { return float(v); });
		}
		for (auto& row : data.at("skins"))
		{
			auto& skin = rig.skins.emplace_back();
			skin.node = index(row.at(0));
			for (auto& j : row.at(1))
			{
				auto& joint = skin.joints.emplace_back();
				joint.bone = index(j.at(0));
				for (int i = 0; i < 16; ++i) joint.inverseBind.ptr()[i] = j.at(1).at(i);
				if (!joint.inverseBind.IsFinite()) throw std::runtime_error("Invalid bind pose");
			}
			for (auto& entries : row.at(2))
			{
				auto& inf = skin.influences.emplace_back();
				for (size_t i = 0; i < entries.size(); i += 2)
				{
					uint32_t joint = entries.at(i);
					if (joint >= skin.joints.size()) throw std::runtime_error("Invalid joint index");
					inf.Add(joint, entries.at(i + 1));
				}
				inf.Normalize();
			}
			for (auto& [name, deltas] : row.at(3).items())
			{
				for (auto& d : deltas)
				{
					uint32_t v = d.at(0);
					if (v >= skin.influences.size()) throw std::runtime_error("Invalid morph vertex");
					auto tangent = d.size() > 3 ? Vector(d.at(3)) : float3::zero;
					skin.shapes[name].push_back({v, Vector(d.at(1)), Vector(d.at(2)), tangent});
				}
			}
		}
		return rig;
	}

	namespace
	{
		template<class T>
		bool Redundant(const Key<T>& a, const Key<T>& b, const Key<T>& c)
		{
			if (a.mode != Key<T>::Mode::Linear || b.mode != Key<T>::Mode::Linear) return false;
			if (a.time >= b.time || b.time >= c.time) return false;
			float alpha = (b.time - a.time) / (c.time - a.time);
			if constexpr (std::is_same_v<T, Quat>)
			{
				auto value = a.value.Slerp(c.value, alpha).Normalized();
				return value.Equals(b.value, 1e-6f);
			}
			else if constexpr (std::is_same_v<T, float>)
				return fabsf(a.value + (c.value - a.value) * alpha - b.value) < 1e-6f;
			else return (a.value + (c.value - a.value) * alpha).Equals(b.value, 1e-6f);
		}

		template<class T>
		size_t Reduce(std::vector<Key<T>>& keys)
		{
			if (keys.size() < 3) return 0;
			size_t kept = 1;
			for (size_t i = 1; i + 1 < keys.size(); ++i)
			{
				if (!Redundant(keys[kept - 1], keys[i], keys[i + 1])) keys[kept++] = keys[i];
			}
			keys[kept++] = keys.back();
			size_t removed = keys.size() - kept;
			keys.resize(kept);
			return removed;
		}
	}

	size_t Rig::Compress()
	{
		size_t removed = 0;
		for (auto& clip : clips)
		{
			for (auto& track : clip.tracks)
			{
				removed += Reduce(track.positions);
				removed += Reduce(track.rotations);
				removed += Reduce(track.scales);
			}
			for (auto& [name, keys] : clip.shapes) removed += Reduce(keys);
		}
		return removed;
	}
}
