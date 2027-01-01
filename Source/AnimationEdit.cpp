#define NOMINMAX
#include "AnimationEdit.h"
#include "AnimationValidation.h"
#include "Tools/MathGeoLibUtilities.h"
#include <algorithm>
#include <stdexcept>
#include <type_traits>

namespace
{
	using namespace Animation;

	float3 ReadVector(const Json& key, const char* field)
	{
		const Json& value = key.at(field);
		return float3(value.at(0), value.at(1), value.at(2));
	}

	template<class T> void SetCurve(Key<T>& key, const Json& row)
	{
		const std::string mode = row.value("mode", "Linear");
		if (mode == "Step")
			key.mode = Key<T>::Mode::Step;
		if (mode != "Curve")
			return;
		key.mode = Key<T>::Mode::Curve;
		if constexpr (!std::is_same_v<T, Quat>)
		{
			key.in.fill(row.value("in", 0.f));
			key.out.fill(row.value("out", 0.f));
		}
	}

	Track ReadTrack(int bone, const Json& keys)
	{
		Track track;
		track.bone = bone;
		for (const Json& row : keys)
		{
			const float time = row.at("time");
			Quat rotation = MathGeoLibUtilities::FromEulerDegrees(ReadVector(row, "rotation"));
			if (!track.rotations.empty() && track.rotations.back().value.Dot(rotation) < 0)
			{
				rotation = Quat(-rotation.x, -rotation.y, -rotation.z, -rotation.w);
			}
			track.positions.push_back({time, ReadVector(row, "position")});
			track.rotations.push_back({time, rotation});
			track.scales.push_back({time, ReadVector(row, "scale")});
			SetCurve(track.positions.back(), row);
			SetCurve(track.rotations.back(), row);
			SetCurve(track.scales.back(), row);
		}
		std::ranges::stable_sort(track.positions, {}, &Key<float3>::time);
		std::ranges::stable_sort(track.rotations, {}, &Key<Quat>::time);
		std::ranges::stable_sort(track.scales, {}, &Key<float3>::time);
		return track;
	}

	void MoveStart(Clip& clip, float offset)
	{
		if (offset == 0)
			return;
		for (Track& track : clip.tracks)
		{
			for (Key<float3>& key : track.positions)
				key.time -= offset;
			for (Key<Quat>& key : track.rotations)
				key.time -= offset;
			for (Key<float3>& key : track.scales)
				key.time -= offset;
		}
		for (std::pair<const std::string, std::vector<Key<float>>>& shape : clip.shapes)
		{
			for (Key<float>& key : shape.second)
				key.time -= offset;
		}
		for (Json& event : clip.events)
		{
			event["time"] = event.at("time").get<float>() - offset;
			if (event.contains("end"))
				event["end"] = event.at("end").get<float>() - offset;
		}
	}
}

Animation::Json Animation::NewEdit(const Clip& clip)
{
	return {{"name", clip.name}, {"bones", Json::object()}};
}

void Animation::SetEvents(Clip& clip, const Json& events)
{
	clip.events = events;
	for (Json& event : clip.events)
		event["clip"] = clip.name;
}

void Animation::ApplyEdit(Rig& rig, const Json& edit)
{
	ValidateEdit(edit);
	const std::string name = edit.at("name");
	Clip clip;
	if (const Clip* original = rig.Find(name))
		clip = *original;
	clip.name = name;
	clip.length = std::clamp(edit.value("length", clip.length), .001f, 86400.f);
	MoveStart(clip, edit.value("offset", 0.f));
	if (edit.contains("shapes"))
	{
		const Json& shapes = edit.at("shapes");
		for (Json::const_iterator shape = shapes.begin(); shape != shapes.end(); ++shape)
		{
			std::vector<Key<float>>& curve = clip.shapes[shape.key()];
			curve.clear();
			for (const Json& key : shape.value())
				curve.push_back({key.at("time"), key.at("value")});
			std::ranges::sort(curve, {}, &Key<float>::time);
		}
	}
	const Json& bones = edit.at("bones");
	for (Json::const_iterator bone = bones.begin(); bone != bones.end(); ++bone)
	{
		const int index = rig.Index(bone.key());
		if (index < 0)
			continue;
		std::erase_if(clip.tracks, [index](const Track& track)
		{
			return track.bone == index;
		});
		if (!bone.value().empty())
			clip.tracks.push_back(ReadTrack(index, bone.value()));
	}
	if (edit.contains("events"))
		SetEvents(clip, edit.at("events"));

	std::vector<Clip>::iterator existing = std::ranges::find(rig.clips, name, &Clip::name);
	if (existing != rig.clips.end())
		*existing = std::move(clip);
	else
		rig.clips.push_back(std::move(clip));
}

void Animation::ApplyEdits(Rig& rig, const Json& edits)
{
	for (const Json& edit : edits)
	{
		if (rig.Find(edit.at("name")))
			ApplyEdit(rig, edit);
	}
}

Animation::Json Animation::WriteTake(const std::vector<Bone>& bones, const Clip& clip)
{
	Rig rig;
	rig.bones = bones;
	rig.clips.push_back(clip);
	return {{"take", rig.Write()}, {"events", clip.events}};
}

Animation::Rig Animation::ReadTake(const Json& asset, bool edited)
{
	Rig rig = Rig::Read(asset.at("take"));
	if (rig.bones.empty() || !rig.skins.empty() || rig.clips.size() != 1)
		throw std::invalid_argument("Expected a single clip.");
	Clip& clip = rig.clips.front();
	if (clip.name.empty())
		throw std::invalid_argument("The clip has no name.");
	if (asset.contains("events"))
		SetEvents(clip, asset.at("events"));
	if (!edited || !asset.contains("edit"))
		return rig;
	const Json& edit = asset.at("edit");
	if (edit.at("name") != clip.name)
		throw std::invalid_argument("The edit belongs to a different clip.");
	ApplyEdit(rig, edit);
	return rig;
}
