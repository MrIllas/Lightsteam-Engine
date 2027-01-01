#define NOMINMAX
#include "ClipEditor.h"
#include "Tools/MathGeoLibUtilities.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

using Animation::Json;
using Kind = ClipKey::Kind;

namespace
{
	Json Vector(float3 value)
	{
		return {value.x, value.y, value.z};
	}

	Json PoseRow(float time, const Animation::Pose& pose)
	{
		return {{"time", time}, {"position", Vector(pose.position)}, {"rotation", Vector(MathGeoLibUtilities::ToEulerDegrees(pose.rotation))},
			{"scale", Vector(pose.scale)}};
	}

	float TimeOf(const Json& row)
	{
		return row.at("time").get<float>();
	}

	bool SameTime(float a, float b)
	{
		return std::abs(a - b) < ClipEditor::KeyGap;
	}

	void SortRows(Json& rows)
	{
		std::ranges::stable_sort(rows.get_ref<Json::array_t&>(), {}, TimeOf);
	}

	// Puts the row in place of a key at the same time.
	void PutRow(Json& rows, Json row)
	{
		const float time = TimeOf(row);
		std::erase_if(rows.get_ref<Json::array_t&>(), [time](const Json& old)
		{
			return SameTime(TimeOf(old), time);
		});
		rows.push_back(std::move(row));
		SortRows(rows);
	}

	void MoveTime(Json& row, float delta)
	{
		row["time"] = TimeOf(row) + delta;
		if (row.contains("end"))
			row["end"] = row.at("end").get<float>() + delta;
	}

	// The selected keys of one track.
	using Group = std::pair<Kind, std::string>;

	std::map<Group, std::vector<ClipKey>> ByTrack(const ClipKeys& keys)
	{
		std::map<Group, std::vector<ClipKey>> groups;
		for (const ClipKey& key : keys)
			groups[{key.kind, key.track}].push_back(key);
		return groups;
	}

	bool Matches(const std::vector<ClipKey>& keys, const Json& row, int index)
	{
		return std::ranges::any_of(keys, [&](const ClipKey& key)
		{
			return key.kind == Kind::Event ? key.event == index : SameTime(key.time, TimeOf(row));
		});
	}
}

bool ClipKey::operator<(const ClipKey& other) const
{
	return std::tie(kind, track, time, event) < std::tie(other.kind, other.track, other.time, other.event);
}

ClipEditor::ClipEditor(const Animation::Rig& source, Json& edit) : source(source), edit(edit)
{
}

#pragma region Tracks

Json& ClipEditor::Edit()
{
	if (edit.is_null())
		edit = Animation::NewEdit(Clip());
	return edit;
}

const Json* ClipEditor::EditedRows(Kind kind, const std::string& track) const
{
	if (edit.is_null())
		return nullptr;
	const char* section = "bones";
	if (kind == Kind::Event)
		section = "events";
	if (kind == Kind::Shape)
		section = "shapes";
	const Json::const_iterator found = edit.find(section);
	if (found == edit.end())
		return nullptr;
	if (kind == Kind::Event)
		return &*found;
	const Json::const_iterator rows = found->find(track);
	return rows == found->end() ? nullptr : &*rows;
}

std::vector<float> ClipEditor::SourceTimes(const Animation::Track& track) const
{
	std::vector<float> times;
	for (const Animation::Key<float3>& key : track.positions)
		times.push_back(key.time);
	for (const Animation::Key<Quat>& key : track.rotations)
		times.push_back(key.time);
	for (const Animation::Key<float3>& key : track.scales)
		times.push_back(key.time);
	std::ranges::sort(times);
	times.erase(std::unique(times.begin(), times.end(), SameTime), times.end());
	return times;
}

Json ClipEditor::SourceRows(Kind kind, const std::string& track) const
{
	const float offset = Offset();
	const Animation::Clip& clip = Clip();
	Json rows = Json::array();
	if (kind == Kind::Event)
	{
		for (Json row : clip.events)
		{
			row.erase("clip");
			MoveTime(row, -offset);
			rows.push_back(std::move(row));
		}
		return rows;
	}
	if (kind == Kind::Shape)
	{
		const std::map<std::string, std::vector<Animation::Key<float>>>::const_iterator curve = clip.shapes.find(track);
		if (curve == clip.shapes.end())
			return rows;
		for (const Animation::Key<float>& key : curve->second)
			rows.push_back({{"time", key.time - offset}, {"value", key.value}});
		return rows;
	}

	const int bone = source.Index(track);
	const std::vector<Animation::Track>::const_iterator keyed = std::ranges::find(clip.tracks, bone, &Animation::Track::bone);
	if (keyed == clip.tracks.end())
		return rows;
	std::vector<uint8_t> mask(source.bones.size());
	mask.at(bone) = 1;
	std::vector<Animation::Pose> pose;
	for (float time : SourceTimes(*keyed))
	{
		source.Sample(clip, time, pose, mask);
		Json row = PoseRow(time - offset, pose.at(bone));
		const bool steps = std::ranges::any_of(keyed->rotations, [time](const Animation::Key<Quat>& key)
		{
			return SameTime(key.time, time) && key.mode == Animation::Key<Quat>::Mode::Step;
		});
		if (steps)
			row["mode"] = "Step";
		rows.push_back(std::move(row));
	}
	return rows;
}

Json ClipEditor::Keys(Kind kind, const std::string& track) const
{
	const Json* rows = EditedRows(kind, track);
	return rows ? *rows : SourceRows(kind, track);
}

Json& ClipEditor::Rows(Kind kind, const std::string& track)
{
	if (!EditedRows(kind, track))
	{
		Json rows = SourceRows(kind, track);
		if (kind == Kind::Event)
			Edit()["events"] = std::move(rows);
		else
			Edit()[kind == Kind::Bone ? "bones" : "shapes"][track] = std::move(rows);
	}
	if (kind == Kind::Event)
		return edit.at("events");
	return edit.at(kind == Kind::Bone ? "bones" : "shapes").at(track);
}

std::vector<ClipTrack> ClipEditor::Tracks() const
{
	const float offset = Offset();
	const Animation::Clip& clip = Clip();
	std::vector<ClipTrack> tracks;
	const auto addRows = [&](Kind kind, const std::string& name, const Json& rows, bool edited)
	{
		ClipTrack track{kind, name, {}, edited};
		for (int i = 0; i < int(rows.size()); ++i)
		{
			track.keys.push_back({kind, name, TimeOf(rows.at(i)), kind == Kind::Event ? i : -1});
		}
		tracks.push_back(std::move(track));
	};
	addRows(Kind::Event, "", Keys(Kind::Event, ""), EditedRows(Kind::Event, "") != nullptr);
	for (int i = 0; i < int(source.bones.size()); ++i)
	{
		const std::string& name = source.bones[i].name;
		if (const Json* rows = EditedRows(Kind::Bone, name))
		{
			if (!rows->empty())
				addRows(Kind::Bone, name, *rows, true);
			continue;
		}
		const std::vector<Animation::Track>::const_iterator keyed = std::ranges::find(clip.tracks, i, &Animation::Track::bone);
		if (keyed == clip.tracks.end())
			continue;
		ClipTrack track{Kind::Bone, name};
		for (float time : SourceTimes(*keyed))
			track.keys.push_back({Kind::Bone, name, time - offset});
		if (!track.keys.empty())
			tracks.push_back(std::move(track));
	}
	std::set<std::string> shapes;
	for (const std::pair<const std::string, std::vector<Animation::Key<float>>>& shape : clip.shapes)
		shapes.insert(shape.first);
	if (!edit.is_null() && edit.contains("shapes"))
	{
		const Json& changed = edit.at("shapes");
		for (Json::const_iterator shape = changed.begin(); shape != changed.end(); ++shape)
			shapes.insert(shape.key());
	}
	for (const std::string& name : shapes)
	{
		const Json rows = Keys(Kind::Shape, name);
		if (!rows.empty())
			addRows(Kind::Shape, name, rows, EditedRows(Kind::Shape, name) != nullptr);
	}
	return tracks;
}

#pragma endregion

#pragma region Keys

void ClipEditor::KeyPose(const std::string& bone, float time, const Animation::Pose& pose)
{
	PutRow(Rows(Kind::Bone, bone), PoseRow(time, pose));
}

void ClipEditor::KeyShape(const std::string& shape, float time, float value)
{
	PutRow(Rows(Kind::Shape, shape), {{"time", time}, {"value", value}});
}

ClipKey ClipEditor::AddEvent(float time, const std::string& name)
{
	Json& rows = Rows(Kind::Event, "");
	rows.push_back({{"time", time}, {"name", name}});
	return {Kind::Event, "", time, int(rows.size()) - 1};
}

Json ClipEditor::Read(const ClipKey& key) const
{
	const Json rows = Keys(key.kind, key.track);
	for (int i = 0; i < int(rows.size()); ++i)
	{
		if (Matches({key}, rows.at(i), i))
			return rows.at(i);
	}
	return nullptr;
}

void ClipEditor::RestoreSourceEvents(bool wasUnedited)
{
	if (!edit.contains("events") || edit.at("events") != SourceRows(Kind::Event, ""))
		return;
	edit.erase("events");
	if (wasUnedited && edit == Animation::NewEdit(Clip()))
		edit = nullptr;
}

Json* ClipEditor::Find(const ClipKey& key)
{
	Json& rows = Rows(key.kind, key.track);
	for (int i = 0; i < int(rows.size()); ++i)
	{
		if (Matches({key}, rows.at(i), i))
			return &rows.at(i);
	}
	return nullptr;
}

ClipKeys ClipEditor::Move(const ClipKeys& keys, float delta)
{
	ClipKeys moved;
	for (const std::pair<const Group, std::vector<ClipKey>>& group : ByTrack(keys))
	{
		const Kind kind = group.first.first;
		const std::string& track = group.first.second;
		Json& rows = Rows(kind, track);
		if (kind == Kind::Event)
		{
			for (const ClipKey& key : group.second)
			{
				if (key.event < 0 || key.event >= int(rows.size()))
					continue;
				MoveTime(rows.at(key.event), delta);
				moved.insert({kind, track, TimeOf(rows.at(key.event)), key.event});
			}
			continue;
		}
		std::vector<Json> selected;
		Json::array_t& list = rows.get_ref<Json::array_t&>();
		std::erase_if(list, [&](const Json& row)
		{
			if (!Matches(group.second, row, -1))
				return false;
			selected.push_back(row);
			return true;
		});
		for (Json& row : selected)
		{
			MoveTime(row, delta);
			moved.insert({kind, track, TimeOf(row)});
			PutRow(rows, std::move(row));
		}
	}
	return moved;
}

void ClipEditor::Remove(const ClipKeys& keys)
{
	for (const std::pair<const Group, std::vector<ClipKey>>& group : ByTrack(keys))
	{
		Json& rows = Rows(group.first.first, group.first.second);
		for (int i = int(rows.size()) - 1; i >= 0; --i)
		{
			if (Matches(group.second, rows.at(i), i))
				rows.erase(i);
		}
	}
}

Json ClipEditor::Copy(const ClipKeys& keys) const
{
	if (keys.empty())
		return nullptr;
	const float start = std::ranges::min_element(keys, {}, &ClipKey::time)->time;
	Json tracks = Json::array();
	for (const std::pair<const Group, std::vector<ClipKey>>& group : ByTrack(keys))
	{
		const Json rows = Keys(group.first.first, group.first.second);
		Json copied = Json::array();
		for (int i = 0; i < int(rows.size()); ++i)
		{
			if (!Matches(group.second, rows.at(i), i))
				continue;
			copied.push_back(rows.at(i));
			MoveTime(copied.back(), -start);
		}
		if (!copied.empty())
			tracks.push_back({{"kind", int(group.first.first)}, {"track", group.first.second}, {"rows", std::move(copied)}});
	}
	return tracks;
}

ClipKeys ClipEditor::Paste(const Json& copied, float time)
{
	ClipKeys pasted;
	for (const Json& group : copied)
	{
		const Kind kind = Kind(group.at("kind").get<int>());
		const std::string track = group.at("track");
		// The keys can come from another character.
		if (kind == Kind::Bone && source.Index(track) < 0)
			continue;
		Json& rows = Rows(kind, track);
		for (Json row : group.at("rows"))
		{
			MoveTime(row, time);
			const float at = TimeOf(row);
			if (kind == Kind::Event)
			{
				rows.push_back(std::move(row));
				pasted.insert({kind, track, at, int(rows.size()) - 1});
				continue;
			}
			PutRow(rows, std::move(row));
			pasted.insert({kind, track, at});
		}
	}
	return pasted;
}

#pragma endregion

#pragma region Range

float ClipEditor::Offset() const
{
	return edit.is_null() ? 0.f : edit.value("offset", 0.f);
}

float ClipEditor::Length() const
{
	return edit.is_null() ? Clip().length : edit.value("length", Clip().length);
}

void ClipEditor::SetOffset(float offset)
{
	const float delta = offset - Offset();
	Json& changed = Edit();
	changed["offset"] = offset;
	// Keys that were already edited do not follow the source clip on their own.
	for (const char* section : {"bones", "shapes"})
	{
		if (!changed.contains(section))
			continue;
		for (Json& rows : changed.at(section))
		{
			for (Json& row : rows)
				MoveTime(row, -delta);
		}
	}
	if (!changed.contains("events"))
		return;
	for (Json& row : changed.at("events"))
		MoveTime(row, -delta);
}

void ClipEditor::SetLength(float length)
{
	Edit()["length"] = std::max(length, .001f);
}

void ClipEditor::Revert()
{
	edit = nullptr;
}

#pragma endregion

bool ClipEditor::Edited() const
{
	return !edit.is_null();
}

const Animation::Clip& ClipEditor::Clip() const
{
	return source.clips.front();
}
