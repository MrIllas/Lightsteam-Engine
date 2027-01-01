#include "AnimationValidation.h"
#include "Tools/NlohmannUtilities.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
	void RequireField(bool valid, const std::string& field)
	{
		if (!valid)
			throw std::invalid_argument("Invalid animation setting " + field);
	}

	void CheckFields(const Animation::Json& row)
	{
		RequireField(row.is_object(), "entry");
		for (const char* key :
			{"name", "clip", "data", "audio", "prefab", "kind", "property", "text", "model", "prefix", "root", "rootMotion", "controller",
				"sequence", "bone", "op", "parameter", "weightParameter", "from", "to", "group", "pelvis", "mode", "destination", "targetNode"})
		{
			if (row.contains(key))
				RequireField(row.at(key).is_string(), key);
		}
		for (const char* key : {"speed", "time", "start", "end", "fade", "length", "offset", "exit", "prediction", "matchFade", "groundRange",
				 "weight", "switchCost", "lodRate", "lodDistance", "turn", "drive", "left", "top", "in", "out"})
		{
			if (row.contains(key))
				RequireField(row.at(key).is_number() && std::isfinite(row.at(key).get<float>()), key);
		}
		for (const char* key : {"loop", "playOnStart", "unscaled", "dualQuaternion", "cpuSkinning", "sync", "interrupt", "mute", "additive",
				 "applyX", "applyY", "applyZ", "applyTurn", "color", "lockRoot", "humanoid"})
		{
			if (row.contains(key))
				RequireField(row.at(key).is_boolean(), key);
		}
		for (const char* key : {"points", "conditions", "events", "states", "transitions", "sources", "motion", "layers", "tracks", "keys",
				 "constraints", "feet", "lodBones"})
		{
			if (row.contains(key))
				RequireField(row.at(key).is_array(), key);
		}
		if (row.contains("burst"))
			RequireField(row.at("burst").is_number_integer(), "burst");
	}

	void CheckVector(const Animation::Json& v, size_t width)
	{
		RequireField(v.is_array() && v.size() == width, "vector size");
		for (const nlohmann::ordered_json& axis : v)
			RequireField(axis.is_number() && std::isfinite(axis.get<float>()), "vector axis");
	}

	void CheckTimeline(const Animation::Json& data)
	{
		float length = data.at("length");
		RequireField(length >= .001f && length <= 86400.f && data.contains("tracks"), "duration or tracks");
		for (const nlohmann::ordered_json& track : data.at("tracks"))
		{
			CheckFields(track);
			std::string kind = track.at("kind").get<std::string>();
			constexpr std::string_view types[]{"Animation", "Position", "Rotation", "Scale", "Active", "Morph", "Material", "FOV", "Camera",
				"Audio", "Event", "Subtitle", "Sequence"};
			RequireField(std::ranges::contains(types, kind), "track type");
			for (const char* field : {"source", "target", "destination"})
				if (track.contains(field))
					RequireField(track.at(field).is_string(), field);
			if (!track.contains("keys"))
				continue;
			float previous = -1;
			size_t width = kind == "Position" || kind == "Rotation" || kind == "Scale" ? 3 : 0;
			if (kind == "Material" && !track.at("keys").empty() && track.at("keys").front().at("value").is_array())
				width = 4;
			for (const nlohmann::ordered_json& key : track.at("keys"))
			{
				CheckFields(key);
				float time = key.at("time");
				RequireField(time >= previous && time >= 0, "key order");
				previous = time;
				if (width)
					CheckVector(key.at("value"), width);
				else
					RequireField(key.at("value").is_number(), "key value");
			}
		}
	}

	void CheckRigs(const Animation::Json& data)
	{
		for (const char* field : {"skeleton", "reference"})
		{
			if (!data.contains(field))
				continue;
			Animation::Rig source = Animation::Rig::Read(data.at(field));
			RequireField(!source.bones.empty() && source.clips.empty() && source.skins.empty(), field);
		}
	}

	void CheckMachines(const Animation::Json& machines)
	{
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : machines.items())
		{
			const std::string& name = nameEntry.key();
			const nlohmann::ordered_json& machine = nameEntry.value();
			RequireField(!name.empty() && machine.is_object() && machine.at("entry").is_string(), "nested entry");
			if (machine.contains("leave"))
				RequireField(machine.at("leave").is_string(), "nested exit");
			std::string entry = machine.at("entry").get<std::string>();
			for (size_t depth = 0; entry.starts_with('@'); ++depth)
			{
				RequireField(depth < machines.size() && machines.contains(entry.substr(1)), "cyclic or missing machine");
				entry = machines.at(entry.substr(1)).at("entry").get<std::string>();
			}
		}
	}

	void CheckBlend(const Animation::Json& row)
	{
		if (row.contains("mask"))
		{
			RequireField(row.at("mask").is_object(), "mask");
			for (const nlohmann::ordered_json& value : row.at("mask"))
				RequireField(value.is_number(), "mask weight");
		}
		if (row.contains("points"))
		{
			for (const nlohmann::ordered_json& p : row.at("points"))
			{
				CheckFields(p);
				RequireField(p.contains("clip"), "blend point");
				for (const char* field : {"x", "y"})
					if (p.contains(field))
						RequireField(p.at(field).is_number(), field);
			}
		}
		if (row.contains("conditions"))
		{
			for (const nlohmann::ordered_json& test : row.at("conditions"))
			{
				CheckFields(test);
				RequireField(test.contains("parameter"), "condition parameter");
				if (test.contains("value"))
					RequireField(test.at("value").is_number(), "threshold");
			}
		}
	}

	void CheckRow(const Animation::Json& row, std::string_view type)
	{
		if (type == "sources")
		{
			RequireField(row.contains("model"), "source model");
			if (row.contains("scale"))
				RequireField(row.at("scale").is_number(), "translation scale");
			if (row.contains("map"))
			{
				RequireField(row.at("map").is_object(), "retarget map");
				for (const nlohmann::ordered_json& name : row.at("map"))
					RequireField(name.is_string(), "mapped bone");
			}
		}
		if (type == "motion")
		{
			for (const char* field : {"x", "z"})
				if (row.contains(field))
					RequireField(row.at(field).is_number(), field);
			if (row.contains("pose"))
			{
				RequireField(row.at("pose").is_object(), "motion pose");
				for (const nlohmann::ordered_json& point : row.at("pose"))
					CheckVector(point, 3);
			}
		}
		if (type == "states" || type == "layers")
		{
			for (const char* field : {"x", "y"})
				if (row.contains(field))
					RequireField(row.at(field).is_string(), field);
		}
		if (type == "transitions")
		{
			if (row.value("op", "") == "trigger")
				RequireField(row.contains("parameter"), "trigger");
			if (row.contains("value"))
				RequireField(row.at("value").is_number(), "threshold");
		}
		if (type == "events")
			RequireField(row.contains("clip") && row.contains("name") && row.contains("time"), "event");
		if (type == "states" || type == "layers" || type == "motion")
			RequireField(row.contains("clip"), "clip");
		if (type == "constraints" || type == "feet")
			RequireField(row.contains("bone"), "bone");
		if (type == "constraints")
			CheckVector(row.at("target"), 3);
		if (row.contains("pole"))
			CheckVector(row.at("pole"), 3);
		CheckBlend(row);
	}
}

void Animation::ValidateSettings(const Json& data, bool timeline)
{
	CheckFields(data);
	for (const char* key : {"loop", "unscaled", "playOnStart"})
		RequireField(data.contains(key), key);
	if (timeline)
		return CheckTimeline(data);
	for (const char* field : {"model", "clip", "rootMotion", "root", "speed", "dualQuaternion", "parameters", "events", "states", "transitions",
			 "layers", "constraints"})
		RequireField(data.contains(field), field);
	RequireField(data.at("rootMotion") == "InPlace" || data.at("rootMotion") == "Apply" || data.at("rootMotion") == "Hybrid", "root motion");
	for (const char* field : {"parameters", "attachments", "bodies", "types", "machines"})
	{
		if (data.contains(field))
			RequireField(data.at(field).is_object(), field);
	}
	if (data.contains("clips"))
	{
		RequireField(data.at("clips").is_array(), "clips");
		for (const Json& id : data.at("clips"))
			RequireField(id.is_string(), "linked clip");
	}
	CheckRigs(data);
	if (data.contains("lodBones"))
	{
		for (const nlohmann::ordered_json& bone : data.at("lodBones"))
			RequireField(bone.is_string(), "LOD branch");
	}
	if (data.contains("machines"))
		CheckMachines(data.at("machines"));
	if (data.contains("types"))
	{
		for (const nlohmann::ordered_json& type : data.at("types"))
			RequireField(type == "Float" || type == "Integer" || type == "Boolean" || type == "Trigger", "parameter type");
	}
	for (const nlohmann::ordered_json& value : data.at("parameters"))
		RequireField(value.is_number() && std::isfinite(value.get<float>()), "parameter");
	for (const char* field : {"attachments", "bodies"})
	{
		if (!data.contains(field))
			continue;
		for (const nlohmann::ordered_json& name : data.at(field))
			RequireField(name.is_string(), field);
	}
	for (const char* group : {"states", "events", "layers", "transitions", "constraints", "sources", "motion", "feet"})
	{
		if (!data.contains(group))
			continue;
		for (const nlohmann::ordered_json& row : data.at(group))
		{
			CheckFields(row);
			CheckRow(row, group);
		}
	}
}

void Animation::ValidateEdit(const Json& edit)
{
	CheckFields(edit);
	RequireField(edit.contains("name") && edit.contains("bones") && edit.at("bones").is_object(), "edited clip");
	for (const Json& keys : edit.at("bones"))
	{
		RequireField(keys.is_array(), "pose keys");
		for (const Json& key : keys)
		{
			CheckFields(key);
			RequireField(key.contains("time"), "pose time");
			for (const char* field : {"position", "rotation", "scale"})
				CheckVector(key.at(field), 3);
		}
	}
	if (edit.contains("shapes"))
	{
		RequireField(edit.at("shapes").is_object(), "shape channels");
		for (const Json& keys : edit.at("shapes"))
		{
			RequireField(keys.is_array(), "shape keys");
			for (const Json& key : keys)
			{
				CheckFields(key);
				RequireField(key.contains("time") && key.at("value").is_number(), "shape key");
			}
		}
	}
	if (!edit.contains("events"))
		return;
	for (const Json& event : edit.at("events"))
	{
		CheckFields(event);
		RequireField(event.contains("name") && event.contains("time"), "event");
	}
}
