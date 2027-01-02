#define NOMINMAX
#include "MotionTools.h"
#include "AnimationPose.h"
#include "ClipEditor.h"
#include "Tools/MathGeoLibUtilities.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace
{
	using namespace Animation;
	using Kind = ClipKey::Kind;

	void Check(bool valid, const char* message)
	{
		if (!valid)
			throw std::runtime_error(message);
	}

	float Number(const Json& args, const char* field, float fallback, float low, float high)
	{
		const float value = args.value(field, fallback);
		if (!std::isfinite(value) || value < low || value > high)
			throw std::runtime_error(std::string("Invalid motion parameter: ") + field);
		return value;
	}

	float3 Vector(const Json& data)
	{
		Check(data.is_array() && data.size() == 3, "Expected three coordinates.");
		const float3 value(data.at(0), data.at(1), data.at(2));
		Check(std::isfinite(value.LengthSq()) && value.LengthSq() < 1e12f, "Invalid coordinates.");
		return value;
	}

	void Retime(ClipEditor& editor, Json& edit, float length)
	{
		const float old = editor.Length();
		Check(old > 0, "Cannot stretch a zero-length clip.");
		const float ratio = length / old;
		editor.SetLength(length);
		for (const ClipTrack& track : editor.Tracks())
		{
			Json rows = editor.Keys(track.kind, track.name);
			for (Json& row : rows)
			{
				for (const char* field : {"time", "end"})
				{
					if (row.contains(field))
						row[field] = row.at(field).get<float>() * ratio;
				}
				for (const char* field : {"in", "out"})
				{
					if (row.contains(field))
						row[field] = row.at(field).get<float>() / ratio;
				}
			}
			if (track.kind == Kind::Event)
				edit["events"] = std::move(rows);
			else
				edit[track.kind == Kind::Bone ? "bones" : "shapes"][track.name] = std::move(rows);
		}
	}

	void BakeIK(const Rig& rig, ClipEditor& editor, std::vector<Pose> pose, int end, float3 target, float time, int depth)
	{
		std::vector<float4x4> world;
		Check(rig.bones[end].parent >= 0, "Select an end effector with a parent.");
		for (int pass = 0; pass < 16; ++pass)
		{
			int joint = end;
			for (int i = 0; i < depth; ++i)
			{
				joint = rig.bones[joint].parent;
				if (joint < 0)
					break;
				rig.Matrices(pose, world);
				const float3 origin = world[joint].TranslatePart();
				const float3 from = world[end].TranslatePart() - origin;
				const float3 to = target - origin;
				if (from.LengthSq() < 1e-10f || to.LengthSq() < 1e-10f)
					continue;
				Quat parent = Quat::identity;
				for (int p = rig.bones[joint].parent; p >= 0; p = rig.bones[p].parent)
					parent = pose[p].rotation * parent;
				const Quat delta = Quat::RotateFromTo(from.Normalized(), to.Normalized());
				pose[joint].rotation = (parent.Conjugated() * delta * parent * pose[joint].rotation).Normalized();
			}
		}
		int joint = rig.bones[end].parent;
		for (int i = 0; i < depth && joint >= 0; ++i)
		{
			editor.KeyPose(rig.bones[joint].name, time, pose[joint]);
			joint = rig.bones[joint].parent;
		}
	}

	void CopyPose(const Rig& rig, ClipEditor& editor, const std::vector<Pose>& pose, float time, bool mirror, int only)
	{
		std::map<std::string, int> names;
		for (int i = 0; i < int(rig.bones.size()); ++i)
			names[Canonical(rig.bones[i].name)] = i;
		for (int i = 0; i < int(rig.bones.size()); ++i)
		{
			if (only >= 0 && only != i)
				continue;
			const Bone& bone = rig.bones[i];
			Pose value = pose[i];
			if (mirror)
			{
				std::string name = Canonical(bone.name);
				if (name.ends_with('l') || name.ends_with('r'))
					name.back() = name.back() == 'l' ? 'r' : 'l';
				const int opposite = names.contains(name) ? names.at(name) : i;
				value = pose[opposite];
				const Pose& rest = rig.bones[opposite].rest;
				float3 delta = value.position - rest.position;
				delta.x = -delta.x;
				value.position = bone.rest.position + delta;
				const Quat q = rest.rotation.Conjugated() * value.rotation;
				value.rotation = bone.rest.rotation * Quat(q.x, -q.y, -q.z, q.w);
			}
			editor.KeyPose(bone.name, time, value);
		}
	}

	void Generate(const Rig& rig, ClipEditor& editor, const Json& args, const std::string& op, int only)
	{
		const bool gait = op == "walk" || op == "run";
		const float speed = Number(args, "speed", 1, .05f, 20);
		const float intensity = Number(args, "intensity", 1, 0, 5);
		const float weight = Number(args, "weight", 1, 0, 3);
		const float stiffness = Number(args, "stiffness", .5f, 0, 1);
		const float stride = Number(args, "stride", 1, 0, 5);
		const float amount = Number(args, "exaggeration", 1, 0, 3) * intensity;
		float cycleLength = editor.Length();
		if (op == "walk")
			cycleLength = 1;
		else if (op == "run")
			cycleLength = .65f;
		const float duration = Number(args, "duration", cycleLength, .001f, 3600) / speed;
		const float start = Number(args, "time", 0, 0, 3600);
		const float cycle = 2 * std::numbers::pi_v<float>;
		int count = 0;
		for (int i = 0; i < int(rig.bones.size()); ++i)
		{
			const Bone& bone = rig.bones[i];
			const std::string name = Canonical(bone.name);
			const bool thigh = name.starts_with("thigh");
			const bool calf = name.starts_with("calf") || name == "legl" || name == "legr";
			const bool arm = name.starts_with("arm");
			const bool hips = name == "hips";
			if (gait && !(thigh || calf || arm || hips))
				continue;
			if (!gait && i != only)
				continue;
			++count;
			for (int frame = 0; frame <= 16; ++frame)
			{
				const float u = frame / 16.f;
				const float phase = cycle * (u + (name.ends_with('r') ? .5f : 0.f));
				const float swing = std::sin(phase);
				Pose value = bone.rest;
				float angle = 0;
				if (gait)
				{
					const float reach = op == "run" ? 43.f : 26.f;
					if (hips)
					{
						value.position.y -= std::abs(std::cos(phase)) * weight * .035f * bone.rest.position.Length();
						if (args.value("rootMotion", false))
							value.position.z += stride * u;
					}
					else if (calf)
						angle = reach * (1.5f - stiffness) * std::max(0.f, std::cos(phase));
					else
						angle = reach * stride * swing * (arm ? .7f : -1.f);
				}
				else
				{
					std::vector<Pose> sampled;
					rig.Sample(rig.clips.front(), std::min(start + u * duration, rig.clips.front().length), sampled);
					value = sampled[i];
					if (op == "breathe")
						angle = (1 - std::cos(cycle * u)) * 1.5f;
					else if (op == "anticipate")
						angle = -20 * std::sin(cycle * u) * (1 - u) * weight;
					else
						angle = 15 * (1 - .8f * stiffness) * std::sin(cycle * u - weight);
				}
				value.rotation = value.rotation * MathGeoLibUtilities::FromEulerDegrees(float3(angle * amount, 0, 0));
				editor.KeyPose(bone.name, start + duration * u, value);
			}
		}
		Check(count > 0, "No matching bones. Use a mapped humanoid or select a bone.");
		editor.SetLength(start == 0 && gait ? duration : std::max(editor.Length(), start + duration));
	}

	ClipKey KeyOf(const Json& args, const std::string& bone, const std::string& shape, float time)
	{
		if (!bone.empty())
			return {Kind::Bone, bone, time};
		if (!shape.empty())
			return {Kind::Shape, shape, time};
		return {Kind::Event, "", time, args.value("event", -1)};
	}

	void EditKey(ClipEditor& editor, const Json& args, const std::string& op, const ClipKey& key)
	{
		Json* row = editor.Find(key);
		Check(row != nullptr, "Key not found. Supply the track and exact time or event index.");
		if (op == "delete")
			editor.Remove({key});
		else if (op == "move")
		{
			// An event is found by its index, so the key does not have to know its time.
			const float from = row->at("time");
			editor.Move({key}, Number(args, "to", -1, 0, editor.Length()) - from);
		}
		else
		{
			const std::string mode = args.value("mode", "Linear");
			Check(key.kind == Kind::Bone && (mode == "Step" || mode == "Linear" || mode == "Curve"), "Invalid bone curve.");
			(*row)["mode"] = mode;
			for (const char* field : {"in", "out"})
				(*row)[field] = Number(args, field, 0, -1000, 1000);
		}
	}

	void AddEvent(ClipEditor& editor, const Json& args, float time)
	{
		const ClipKey key = editor.AddEvent(time, args.at("name").get<std::string>());
		Json& row = *editor.Find(key);
		if (args.contains("end"))
			row["end"] = Number(args, "end", time, time, editor.Length());
		for (const char* field : {"data", "audio", "prefab", "burst"})
		{
			if (args.contains(field))
				row[field] = args.at(field);
		}
	}

	// Copies a range of another clip into this one.
	void Combine(const Rig& rig, const Rig& reference, ClipEditor& editor, const Json& args, float time, int only)
	{
		Rig mapped;
		mapped.bones = rig.bones;
		Retarget(reference, mapped, {{"map", args.value("map", Json::object())}});
		Check(!mapped.clips.empty() && !mapped.clips.front().tracks.empty(), "No compatible tracks.");
		const Clip& clip = mapped.clips.front();
		Check(clip.tracks.size() == reference.clips.front().tracks.size() || args.value("partial", false),
			"Some bones did not map. Supply map or allow partial transfer.");
		const float start = Number(args, "from", 0, 0, clip.length);
		const float end = Number(args, "end", clip.length, start, clip.length);
		const float fade = Number(args, "fade", 0, 0, end - start);
		const int frames = std::clamp(int(std::ceil((end - start) * 30)), 1, 600);
		editor.SetLength(std::max(editor.Length(), time + (end - start)));
		std::vector<Pose> sampled, base;
		for (int i = 0; i <= frames; ++i)
		{
			const float offset = (end - start) * i / frames;
			mapped.Sample(clip, start + offset, sampled);
			rig.Sample(rig.clips.front(), std::min(time + offset, rig.clips.front().length), base);
			for (const Track& track : clip.tracks)
			{
				if (only >= 0 && track.bone != only)
					continue;
				Pose value = sampled[track.bone];
				if (offset < fade)
					value.Blend(base[track.bone], 1 - offset / fade);
				editor.KeyPose(rig.bones[track.bone].name, time + offset, value);
			}
			for (const std::pair<const std::string, std::vector<Key<float>>>& curve : clip.shapes)
			{
				if (only < 0 && rig.clips.front().shapes.contains(curve.first))
					editor.KeyShape(curve.first, time + offset, SampleCurve(curve.second, start + offset));
			}
		}
	}

	// Keeps a bone on one point from the time to the end that the operation gives.
	void HoldTarget(const Rig& rig, ClipEditor& editor, const Json& args, std::vector<Pose> pose, float time, int bone)
	{
		const Clip& clip = rig.clips.front();
		std::vector<float4x4> world;
		rig.Matrices(pose, world);
		const float3 target = args.contains("target") ? Vector(args.at("target")) : world[bone].TranslatePart();
		const float end = Number(args, "end", time, time, clip.length);
		const int depth = std::clamp(args.value("depth", 2), 1, 12);
		int root = bone;
		float reach = 0;
		for (int i = 0; i < depth && rig.bones[root].parent >= 0; ++i)
		{
			const int parent = rig.bones[root].parent;
			reach += (world[root].TranslatePart() - world[parent].TranslatePart()).Length();
			root = parent;
		}
		Check((target - world[root].TranslatePart()).Length() <= reach + .001f, "IK target exceeds chain reach.");
		const int steps = std::min(300, int(std::ceil((end - time) * 30)));
		for (int i = 0; i <= steps; ++i)
		{
			const float at = time + (end - time) * i / std::max(steps, 1);
			rig.Sample(clip, at, pose);
			BakeIK(rig, editor, pose, bone, target, at, depth);
		}
	}

	void Smooth(const Rig& rig, const Json& args, float time, int bone, Pose& value)
	{
		const Clip& clip = rig.clips.front();
		const float span = Number(args, "span", .1f, .001f, clip.length);
		std::vector<Pose> before, after;
		rig.Sample(clip, std::max(0.f, time - span), before);
		rig.Sample(clip, std::min(clip.length, time + span), after);
		before[bone].Blend(after[bone], .5f);
		value.Blend(before[bone], Number(args, "weight", .5f, 0, 1));
	}

	void SetPose(const Json& args, Pose& value)
	{
		if (args.contains("position"))
			value.position = Vector(args.at("position"));
		if (args.contains("rotation"))
			value.rotation = MathGeoLibUtilities::FromEulerDegrees(Vector(args.at("rotation")));
		if (args.contains("scale"))
			value.scale = Vector(args.at("scale"));
	}
}

void MotionTools::Apply(const Animation::Rig& source, Json& edit, const Json& args, const Animation::Rig* reference)
{
	using namespace Animation;
	const std::string op = args.at("op");
	ClipEditor editor(source, edit);
	if (op == "revert")
	{
		editor.Revert();
		return;
	}
	if (op == "retime")
	{
		Retime(editor, edit, Number(args, "length", 0, .001f, 3600));
		return;
	}
	if (op == "trim")
	{
		editor.SetOffset(Number(args, "offset", editor.Offset(), 0, source.clips.front().length));
		editor.SetLength(Number(args, "length", editor.Length(), .001f, 3600));
		return;
	}

	const float time = Number(args, "time", 0, 0, editor.Length());
	const std::string bone = args.value("bone", "");
	const std::string shape = args.value("shape", "");
	const int index = source.Index(bone);
	Check(bone.empty() || index >= 0, "Unknown bone.");
	if (op == "delete" || op == "move" || op == "curve")
	{
		EditKey(editor, args, op, KeyOf(args, bone, shape, time));
		return;
	}
	if (op == "event")
	{
		AddEvent(editor, args, time);
		return;
	}
	if (op == "morph")
	{
		Check(!shape.empty(), "Select a morph.");
		editor.KeyShape(shape, time, Number(args, "value", 0, 0, 1));
		return;
	}

	// The editor changes the edit, so the poses come from a copy of the clip as it was before this operation.
	Rig rig = source;
	if (!edit.is_null())
		ApplyEdit(rig, edit);
	if (op == "walk" || op == "run" || op == "breathe" || op == "anticipate" || op == "overlap")
	{
		Generate(rig, editor, args, op, index);
		return;
	}
	if (op == "combine")
	{
		Check(reference != nullptr, "Choose a reference clip.");
		Combine(rig, *reference, editor, args, time, index);
		return;
	}
	const Clip& clip = rig.clips.front();
	std::vector<Pose> pose;
	rig.Sample(clip, Number(args, "from", time, 0, clip.length), pose);
	if (op == "copy" || op == "mirror")
	{
		CopyPose(rig, editor, pose, time, op == "mirror", index);
		return;
	}

	Check(index >= 0, "Choose a bone.");
	if (op == "ik" || op == "plant")
	{
		HoldTarget(rig, editor, args, pose, time, index);
		return;
	}
	if (op == "smooth")
		Smooth(rig, args, time, index, pose[index]);
	else
	{
		Check(op == "pose", "Unknown motion operation.");
		SetPose(args, pose[index]);
	}
	editor.KeyPose(bone, time, pose[index]);
}

MotionTools::Json MotionTools::Analyze(const Animation::Rig& rig)
{
	using namespace Animation;
	const Clip& clip = rig.clips.front();
	const int frames = std::clamp(int(std::ceil(clip.length * 30)), 2, 600);
	const float dt = std::max(clip.length / frames, .0001f);
	std::vector<Pose> pose, previous, first;
	std::vector<float4x4> world;
	std::vector<float3> last(rig.bones.size()), velocity(rig.bones.size());
	std::vector<float> floor(rig.bones.size(), INFINITY);
	Json issues = Json::array();
	for (int frame = 0; frame <= frames; ++frame)
	{
		rig.Sample(clip, clip.length * frame / frames, pose);
		rig.Matrices(pose, world);
		if (!frame)
			first = pose;
		for (size_t i = 0; i < pose.size(); ++i)
		{
			const float3 point = world[i].TranslatePart();
			const float3 speed = (point - last[i]) / dt;
			const std::string& name = rig.bones[i].name;
			floor[i] = std::min(floor[i], point.y);
			const auto flag = [&](const char* reason)
			{
				if (issues.size() < 64)
					issues.push_back({{"bone", name}, {"time", frame * dt}, {"issue", reason}});
			};
			if (frame == frames && (std::abs(pose[i].rotation.Dot(first[i].rotation)) < .999f ||
				(pose[i].position - first[i].position).Length() > .01f))
				flag("loop seam");
			if (frame && std::abs(previous[i].rotation.Dot(pose[i].rotation)) < .866f)
				flag("rotation jump");
			if (frame > 1 && (speed - velocity[i]).Length() / dt > 100)
				flag("high acceleration");
			if (frame && Canonical(name).contains("foot") && point.y < floor[i] + .02f &&
				std::abs(speed.y) < .1f && speed.x * speed.x + speed.z * speed.z > .04f)
				flag("possible foot slide");
			last[i] = point;
			velocity[i] = speed;
		}
		previous = pose;
	}
	return {{"samples", frames + 1}, {"warnings", issues}};
}
