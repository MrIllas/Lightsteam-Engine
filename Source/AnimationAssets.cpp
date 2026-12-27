#define NOMINMAX
#include "ComponentAnimator.h"
#include "AnimationValidation.h"
#include "Globals.h"
#include "ModuleResources.h"
#include "ResourceModel.h"
#include "GameConfig.h"
#include <algorithm>
#include <optional>
#include <cctype>
#include <cmath>

namespace
{
	using namespace Animation;

	std::string Canonical(std::string name)
	{
		name.erase(0, name.rfind(':') + 1);
		std::erase_if(name, [](unsigned char ch) { return !std::isalnum(ch); });
		std::ranges::transform(name, name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
		if (name.starts_with("mixamorig")) name.erase(0, 9);
		for (auto& side : {std::string("left"), std::string("right")})
		{
			if (name.starts_with(side)) name = name.substr(side.size()) + side[0];
		}
		for (auto [from, to] : {std::pair{"upperleg", "thigh"}, {"upleg", "thigh"}, {"lowerleg", "calf"},
			{"shin", "calf"}, {"lowerarm", "forearm"}, {"pelvis", "hips"}, {"clavicle", "shoulder"}})
		{
			if (name.starts_with(from)) name.replace(0, strlen(from), to);
		}
		return name;
	}

	void Retarget(const Rig& source, Rig& destination, const Json& profile, const Rig* reference = nullptr)
	{
		std::map<std::string, int> names;
		for (int i = 0; i < int(destination.bones.size()); ++i)
			names.emplace(Canonical(destination.bones[i].name), i);
		auto map = profile.value("map", Json::object());
		for (auto& clip : source.clips)
		{
			if (profile.contains("clip") && profile.at("clip") != clip.name) continue;
			Clip output;
			output.name = profile.value("prefix", "") + clip.name;
			output.length = clip.length;
			output.shapes = clip.shapes;
			for (auto& input : clip.tracks)
			{
				auto& bone = source.bones.at(input.bone);
				auto target = map.value(bone.name, bone.name);
				int id = destination.Index(target);
				if (id < 0 && profile.value("humanoid", true))
				{
					auto it = names.find(Canonical(target));
					if (it != names.end()) id = it->second;
				}
				if (id < 0) continue;
				int match = reference ? reference->Index(destination.bones[id].name) : -1;
				auto& rest = match >= 0 ? reference->bones[match].rest : destination.bones[id].rest;
				auto& track = output.tracks.emplace_back(input);
				track.bone = id;
				float ratio = bone.rest.position.Length() > .0001f ? rest.position.Length() / bone.rest.position.Length() : 1;
				float factor = profile.value("scale", ratio);
				for (auto& key : track.positions)
				{
					key.value = rest.position + (key.value - bone.rest.position) * factor;
					for (int axis = 0; axis < 3; ++axis)
					{
						key.in[axis] *= factor;
						key.out[axis] *= factor;
					}
				}
				Quat basis = rest.rotation * bone.rest.rotation.Conjugated();
				for (auto& key : track.rotations)
				{
					key.value = (basis * key.value).Normalized();
					auto transform = [&](std::array<float, 4>& values)
					{
						Quat tangent = basis * Quat(values[0], values[1], values[2], values[3]);
						values = {tangent.x, tangent.y, tangent.z, tangent.w};
					};
					transform(key.in);
					transform(key.out);
				}
				for (auto& key : track.scales)
				{
					for (int axis = 0; axis < 3; ++axis)
					{
						if (fabsf(bone.rest.scale[axis]) <= 1e-6f) continue;
						float scale = rest.scale[axis] / bone.rest.scale[axis];
						key.value[axis] *= scale;
						key.in[axis] *= scale;
						key.out[axis] *= scale;
					}
				}
			}
			// A marker-only take is valid even before its first pose is keyed.
			if (output.tracks.empty() && output.shapes.empty() && !clip.tracks.empty()) continue;
			if (!destination.Find(output.name)) destination.clips.push_back(std::move(output));
		}
	}

	void Edit(Rig& rig, const Json& edit)
	{
		std::string name = edit.at("name");
		Clip clip;
		if (auto* original = rig.Find(edit.value("source", name))) clip = *original;
		clip.name = name;
		clip.length = std::clamp(edit.value("length", clip.length), .001f, 86400.f);
		float offset = edit.value("offset", 0.f);
		for (auto& track : clip.tracks)
		{
			for (auto& key : track.positions) key.time -= offset;
			for (auto& key : track.rotations) key.time -= offset;
			for (auto& key : track.scales) key.time -= offset;
		}
		for (auto& [shape, curve] : clip.shapes)
		{
			for (auto& key : curve) key.time -= offset;
		}
		if (edit.contains("shapes"))
		{
			for (auto& [shape, keys] : edit.at("shapes").items())
			{
				auto& curve = clip.shapes[shape];
				curve.clear();
				for (auto& key : keys) curve.push_back({key.at("time"), key.at("value")});
				std::ranges::sort(curve, {}, &Key<float>::time);
			}
		}
		for (auto& [bone, keys] : edit.at("bones").items())
		{
			int id = rig.Index(bone);
			if (id < 0 || keys.empty()) continue;
			std::erase_if(clip.tracks, [id](auto& t) { return t.bone == id; });
			auto& track = clip.tracks.emplace_back();
			track.bone = id;
			for (auto& key : keys)
			{
				float t = key.at("time");
				auto read = [&](const char* field)
				{
					auto& v = key.at(field);
					return float3(v.at(0), v.at(1), v.at(2));
				};
				auto angles = read("rotation") * DEGTORAD;
				track.positions.push_back({t, read("position")});
				track.rotations.push_back({t, Quat::FromEulerXYZ(angles.x, angles.y, angles.z)});
				track.scales.push_back({t, read("scale")});
				auto mode = key.value("mode", "Linear");
				auto curve = [&]<class T>(Key<T>& k)
				{
					if (mode == "Step") k.mode = Key<T>::Mode::Step;
					if (mode == "Curve")
					{
						k.mode = Key<T>::Mode::Curve;
						if constexpr (!std::is_same_v<T, Quat>)
						{
							k.in.fill(key.value("in", 0.f));
							k.out.fill(key.value("out", 0.f));
						}
					}
				};
				curve(track.positions.back());
				curve(track.rotations.back());
				curve(track.scales.back());
				if (track.rotations.size() > 1 && track.rotations[track.rotations.size() - 2].value.Dot(track.rotations.back().value) < 0)
				{
					auto& q = track.rotations.back().value;
					q = Quat(-q.x, -q.y, -q.z, -q.w);
				}
			}
			std::ranges::stable_sort(track.positions, {}, &Key<float3>::time);
			std::ranges::stable_sort(track.rotations, {}, &Key<Quat>::time);
			std::ranges::stable_sort(track.scales, {}, &Key<float3>::time);
		}
		auto existing = std::ranges::find(rig.clips, name, &Clip::name);
		if (existing != rig.clips.end()) *existing = std::move(clip);
		else rig.clips.push_back(std::move(clip));
	}
}

void ComponentAnimator::RebuildClips()
{
	if (!rig || (!settings.contains("sources") && !settings.contains("edits") && !settings.contains("takes"))) return;
	auto edited = std::make_shared<Animation::Rig>(*rig);
	std::optional<Animation::Rig> reference;
	if (settings.contains("reference")) reference = Animation::Rig::Read(settings.at("reference"));
	if (settings.contains("takes"))
	{
		for (auto& [name, data] : settings.at("takes").items())
		{
			auto source = Animation::Rig::Read(data);
			std::erase_if(edited->clips, [&](auto& clip) { return clip.name == name; });
			Retarget(source, *edited, Json::object(), reference ? &*reference : nullptr);
			if (!edited->Find(name)) throw std::invalid_argument("No matching bones for " + name);
		}
	}
	if (settings.contains("sources"))
	{
		for (auto& profile : settings.at("sources"))
		{
			auto id = profile.value("model", "");
			auto* model = ResourceProperties::Instance()->Find<ResourceModel>(id.c_str());
			if (!model) continue;
			if (auto source = model->AnimationRig()) Retarget(*source, *edited, profile, reference ? &*reference : nullptr);
		}
	}
	if (settings.contains("edits"))
	{
		for (auto& edit : settings.at("edits")) Edit(*edited, edit);
	}
	rig = std::move(edited);
}

std::vector<Animation::Pose> ComponentAnimator::PoseAt(float seconds) const
{
	std::vector<Animation::Pose> pose;
	if (!rig) return pose;
	auto* clip = rig->Find(current);
	if (clip) rig->Sample(*clip, loop ? Animation::Wrap(seconds, clip->length) : seconds, pose);
	else rig->Sample({}, 0.f, pose);
	return pose;
}

void ComponentAnimator::MatchMotion()
{
	if (!settings.contains("motion") || !playing || fadeTime < duration) return;
	auto& database = settings.at("motion");
	if (database.empty()) return;
	auto get = [&](const char* key)
	{
		auto found = parameters.find(key);
		return found == parameters.end() ? 0.f : found->second;
	};
	const float horizon = settings.value("prediction", .35f);
	float3 request(get("VelocityX") + get("AccelerationX") * horizon, 0,
		get("VelocityZ") + get("AccelerationZ") * horizon);
	const Json* best = nullptr;
	float cost = std::numeric_limits<float>::max();
	for (auto& row : database)
	{
		auto* clip = rig->Find(row.value("clip", ""));
		if (!clip) continue;
		float3 velocity(row.value("x", 0.f), 0, row.value("z", 0.f));
		float difference = request.DistanceSq(velocity);
		difference += .01f * powf(get("Turn") - row.value("turn", 0.f), 2.f);
		if (row.contains("pose"))
		{
			for (auto& [name, point] : row.at("pose").items())
			{
				int bone = rig->Index(name);
				if (bone >= 0 && size_t(bone) < matrices.size())
					difference += matrices[bone].TranslatePart().DistanceSq(float3(point.at(0), point.at(1), point.at(2)));
			}
		}
		if (clip->name != current) difference += settings.value("switchCost", .03f);
		if (difference >= cost) continue;
		cost = difference;
		best = &row;
	}
	if (!best) return;
	if (best->at("clip") != current) Play(best->at("clip"), settings.value("matchFade", .14f), true, best->value("time", 0.f));
	float stride = hypotf(best->value("x", 0.f), best->value("z", 0.f));
	speed = stride > .001f ? std::clamp(request.Length() / stride, .5f, 1.75f) : 1;
}

Animation::Pose ComponentAnimator::LocalPose(int index) const
{
	return local.at(index);
}

void ComponentAnimator::Preview(const std::string& bone, const Animation::Pose& pose)
{
	int index = rig ? rig->Index(bone) : -1;
	if (index < 0) return;
	local.at(index) = pose;
	Evaluate();
}

void ComponentAnimator::KeyPose(const std::string& bone, const Animation::Pose& pose)
{
	using namespace Animation;
	if (!rig || !rig->Find(current)) return;
	int index = rig->Index(bone);
	if (index < 0) return;
	float t = time;
	auto* clip = rig->Find(current);
	auto& edit = settings["edits"][current];
	edit["name"] = current;
	edit["length"] = clip->length;
	auto& keys = edit["bones"][bone];
	auto append = [&](float seconds, const Pose& value)
	{
		auto angles = value.rotation.ToEulerXYZ() * RADTODEG;
		auto vector = [](float3 v) { return Json::array({v.x, v.y, v.z}); };
		keys.push_back({{"time", seconds}, {"position", vector(value.position)}, {"rotation", vector(angles)},
			{"scale", vector(value.scale)}, {"mode", "Linear"}});
	};
	if (!keys.is_array())
	{
		keys = Json::array();
		std::vector<float> times;
		for (auto& track : clip->tracks)
		{
			if (track.bone != index) continue;
			for (auto& k : track.positions) times.push_back(k.time);
			for (auto& k : track.scales) times.push_back(k.time);
			for (auto& k : track.rotations) times.push_back(k.time);
		}
		std::ranges::sort(times);
		times.erase(std::unique(times.begin(), times.end()), times.end());
		std::vector<Pose> values;
		for (float seconds : times)
		{
			rig->Sample(*clip, seconds, values);
			append(seconds, values[index]);
		}
	}
	auto& frames = keys.get_ref<Json::array_t&>();
	std::erase_if(frames, [t](auto& key) { return fabsf(float(key.at("time")) - t) < .0001f; });
	append(t, pose);
	std::ranges::sort(frames, [](const Json& a, const Json& b) { return a.at("time") < b.at("time"); });
	auto editedClip = current;
	Reset();
	Resolve();
	Play(editedClip, 0, loop, t);
}

namespace
{
	void RequireField(bool valid, const std::string& field)
	{
		if (!valid) throw std::invalid_argument("Invalid animation setting " + field);
	}

	void CheckFields(const Animation::Json& row)
	{
		RequireField(row.is_object(), "entry");
		for (auto key : {"name", "clip", "data", "audio", "prefab", "kind", "property", "text", "model", "prefix",
			"root", "rootMotion", "controller", "sequence", "bone", "op", "parameter", "weightParameter", "from",
			"to", "group", "pelvis", "mode", "destination", "targetNode"})
		{
			if (row.contains(key)) RequireField(row.at(key).is_string(), key);
		}
		for (auto key : {"speed", "time", "start", "end", "fade", "length", "offset", "exit", "prediction", "matchFade",
			"groundRange", "weight", "switchCost", "lodRate", "lodDistance", "turn", "drive", "left", "top", "in", "out"})
		{
			if (row.contains(key))
				RequireField(row.at(key).is_number() && std::isfinite(row.at(key).get<float>()), key);
		}
		for (auto key : {"loop", "playOnStart", "unscaled", "dualQuaternion", "cpuSkinning", "sync", "interrupt", "mute", "additive",
			"applyX", "applyY", "applyZ", "applyTurn", "color", "lockRoot", "humanoid"})
		{
			if (row.contains(key)) RequireField(row.at(key).is_boolean(), key);
		}
		for (auto key : {"points", "conditions", "events", "states", "transitions", "sources", "motion", "layers",
			"tracks", "keys", "constraints", "feet", "lodBones"})
		{
			if (row.contains(key)) RequireField(row.at(key).is_array(), key);
		}
		if (row.contains("burst")) RequireField(row.at("burst").is_number_integer(), "burst");
	}

	void CheckVector(const Animation::Json& v, size_t width)
	{
		RequireField(v.is_array() && v.size() == width, "vector size");
		for (auto& axis : v) RequireField(axis.is_number() && std::isfinite(axis.get<float>()), "vector axis");
	}
}

void Animation::ValidateSettings(const Json& data, bool timeline)
{
	CheckFields(data);
	for (auto key : {"loop", "unscaled", "playOnStart"}) RequireField(data.contains(key), key);
	if (timeline)
	{
		float length = data.at("length");
		RequireField(length >= .001f && length <= 86400.f && data.contains("tracks"), "duration or tracks");
		for (auto& track : data.at("tracks"))
		{
			CheckFields(track);
			auto kind = track.at("kind").get<std::string>();
			constexpr std::string_view types[]{"Animation", "Position", "Rotation", "Scale", "Active", "Morph", "Material",
				"FOV", "Camera", "Audio", "Event", "Subtitle", "Sequence"};
			RequireField(std::ranges::contains(types, kind), "track type");
			for (auto field : {"source", "target", "destination"})
				if (track.contains(field)) RequireField(track.at(field).is_string(), field);
			if (!track.contains("keys")) continue;
			float previous = -1;
			size_t width = kind == "Position" || kind == "Rotation" || kind == "Scale" ? 3 : 0;
			if (kind == "Material" && !track.at("keys").empty() && track.at("keys").front().at("value").is_array()) width = 4;
			for (auto& key : track.at("keys"))
			{
				CheckFields(key);
				float time = key.at("time");
				RequireField(time >= previous && time >= 0, "key order");
				previous = time;
				if (width) CheckVector(key.at("value"), width);
				else RequireField(key.at("value").is_number(), "key value");
			}
		}
		return;
	}
	for (auto field : {"model", "clip", "rootMotion", "root", "speed", "dualQuaternion", "parameters",
		"events", "states", "transitions", "layers", "constraints"})
		RequireField(data.contains(field), field);
	RequireField(data.at("rootMotion") == "InPlace" || data.at("rootMotion") == "Apply" || data.at("rootMotion") == "Hybrid", "root motion");
	for (auto field : {"parameters", "attachments", "bodies", "edits", "takes", "types", "machines"})
		if (data.contains(field)) RequireField(data.at(field).is_object(), field);
	for (auto field : {"skeleton", "reference"})
	{
		if (!data.contains(field)) continue;
		auto source = Rig::Read(data.at(field));
		RequireField(!source.bones.empty() && source.clips.empty() && source.skins.empty(), field);
	}
	if (data.contains("takes"))
	{
		for (auto& [name, value] : data.at("takes").items())
		{
			auto source = Rig::Read(value);
			RequireField(source.clips.size() == 1 && source.clips.front().name == name && source.skins.empty(), "take");
		}
	}
	if (data.contains("lodBones"))
		for (auto& bone : data.at("lodBones")) RequireField(bone.is_string(), "LOD branch");
	if (data.contains("machines"))
	{
		auto& machines = data.at("machines");
		for (auto& [name, machine] : machines.items())
		{
			RequireField(!name.empty() && machine.is_object() && machine.at("entry").is_string(), "nested entry");
			if (machine.contains("leave")) RequireField(machine.at("leave").is_string(), "nested exit");
			auto entry = machine.at("entry").get<std::string>();
			for (size_t depth = 0; entry.starts_with('@'); ++depth)
			{
				RequireField(depth < machines.size() && machines.contains(entry.substr(1)), "cyclic or missing machine");
				entry = machines.at(entry.substr(1)).at("entry").get<std::string>();
			}
		}
	}
	if (data.contains("types"))
	{
		for (auto& type : data.at("types"))
			RequireField(type == "Float" || type == "Integer" || type == "Boolean" || type == "Trigger", "parameter type");
	}
	for (auto& value : data.at("parameters")) RequireField(value.is_number() && std::isfinite(value.get<float>()), "parameter");
	for (auto field : {"attachments", "bodies"})
	{
		if (!data.contains(field)) continue;
		for (auto& name : data.at(field)) RequireField(name.is_string(), field);
	}
	if (data.contains("edits"))
	{
		for (auto& edit : data.at("edits"))
		{
			CheckFields(edit);
			RequireField(edit.contains("name") && edit.at("bones").is_object(), "edited clip");
			for (auto& keys : edit.at("bones"))
			{
				RequireField(keys.is_array(), "pose keys");
				for (auto& key : keys)
				{
					CheckFields(key);
					RequireField(key.contains("time"), "pose time");
					for (auto field : {"position", "rotation", "scale"}) CheckVector(key.at(field), 3);
				}
			}
			if (!edit.contains("shapes")) continue;
			RequireField(edit.at("shapes").is_object(), "shape channels");
			for (auto& keys : edit.at("shapes"))
			{
				RequireField(keys.is_array(), "shape keys");
				for (auto& key : keys)
				{
					CheckFields(key);
					RequireField(key.contains("time") && key.at("value").is_number(), "shape key");
				}
			}
		}
	}
	for (auto group : {"states", "events", "layers", "transitions", "constraints", "sources", "motion", "feet"})
	{
		if (!data.contains(group)) continue;
		for (auto& row : data.at(group))
		{
			CheckFields(row);
			std::string_view type(group);
			if (type == "sources")
			{
				RequireField(row.contains("model"), "source model");
				if (row.contains("scale")) RequireField(row.at("scale").is_number(), "translation scale");
				if (row.contains("map"))
				{
					RequireField(row.at("map").is_object(), "retarget map");
					for (auto& name : row.at("map")) RequireField(name.is_string(), "mapped bone");
				}
			}
			if (type == "motion")
			{
				for (auto field : {"x", "z"}) if (row.contains(field)) RequireField(row.at(field).is_number(), field);
				if (row.contains("pose"))
				{
					RequireField(row.at("pose").is_object(), "motion pose");
					for (auto& point : row.at("pose")) CheckVector(point, 3);
				}
			}
			if (type == "states" || type == "layers")
			{
				for (auto field : {"x", "y"}) if (row.contains(field)) RequireField(row.at(field).is_string(), field);
			}
			if (type == "transitions")
			{
				if (row.value("op", "") == "trigger") RequireField(row.contains("parameter"), "trigger");
				if (row.contains("value")) RequireField(row.at("value").is_number(), "threshold");
			}
			if (type == "events")
				RequireField(row.contains("clip") && row.contains("name") && row.contains("time"), "event");
			if (type == "states" || type == "layers" || type == "motion") RequireField(row.contains("clip"), "clip");
			if (type == "constraints" || type == "feet") RequireField(row.contains("bone"), "bone");
			if (type == "constraints") CheckVector(row.at("target"), 3);
			if (row.contains("pole")) CheckVector(row.at("pole"), 3);
			if (row.contains("mask"))
			{
				RequireField(row.at("mask").is_object(), "mask");
				for (auto& value : row.at("mask")) RequireField(value.is_number(), "mask weight");
			}
			if (row.contains("points"))
			{
				for (auto& p : row.at("points"))
				{
					CheckFields(p);
					RequireField(p.contains("clip"), "blend point");
					for (auto field : {"x", "y"}) if (p.contains(field)) RequireField(p.at(field).is_number(), field);
				}
			}
			if (row.contains("conditions"))
			{
				for (auto& test : row.at("conditions"))
				{
					CheckFields(test);
					RequireField(test.contains("parameter"), "condition parameter");
					if (test.contains("value")) RequireField(test.at("value").is_number(), "threshold");
				}
			}
		}
	}
}

Animation::Json ComponentAnimator::ExportAsset(const std::string& extension, size_t slot) const
{
	if (!rig) throw std::invalid_argument("Choose a rig first.");
	if (extension == ".skeleton" || extension == ".animation")
	{
		Animation::Rig source;
		source.bones = rig->bones;
		if (extension == ".skeleton") return {{"skeleton", source.Write()}};
		auto* clip = rig->Find(current);
		if (!clip) throw std::invalid_argument("Choose a clip first.");
		source.clips.push_back(*clip);
		Json markers = Json::array();
		for (auto& marker : settings.at("events"))
		{
			if (marker.at("clip") == current) markers.push_back(marker);
		}
		return {{"take", source.Write()}, {"events", std::move(markers)}};
	}
	if (extension == ".bonemask")
	{
		auto& layer = settings.at("layers").at(slot);
		if (layer.contains("mask")) return {{"mask", layer.at("mask")}};
		Json weights = Json::object();
		for (auto& bone : rig->bones) weights[bone.name] = 1.f;
		return {{"mask", std::move(weights)}};
	}
	if (extension == ".retarget")
	{
		Json profile = {{"source", settings.at("sources").at(slot)}};
		if (settings.contains("reference")) profile["reference"] = settings.at("reference");
		return profile;
	}
	if (extension == ".motion") return {{"motion", settings.at("motion")}};
	if (extension != ".animator") throw std::invalid_argument("Unknown animator asset.");
	auto saved = settings;
	for (auto field : {"controller", "model", "bodies", "attachments", "skeleton"}) saved.erase(field);
	for (auto& constraint : saved.at("constraints")) constraint.erase("targetNode");
	return saved;
}

void ComponentAnimator::ApplyAsset(const std::string& extension, const Json& asset, size_t slot)
{
	if (!asset.is_object()) throw std::invalid_argument("Invalid animation asset.");
	auto next = settings;
	std::string preview;
	if (extension == ".animation" || extension == ".skeleton")
	{
		bool take = extension == ".animation";
		auto source = Animation::Rig::Read(asset.at(take ? "take" : "skeleton"));
		if (source.bones.empty() || !source.skins.empty() || source.clips.size() != (take ? 1 : 0))
			throw std::invalid_argument("Expected a skeleton or a single clip.");
		if (take)
		{
			preview = source.clips.front().name;
			if (preview.empty()) throw std::invalid_argument("Name the clip before saving.");
			next["takes"][preview] = source.Write();
			if (next.contains("edits")) next.at("edits").erase(preview);
			if (next.at("clip") == "") next["clip"] = preview;
			auto& events = next.at("events").get_ref<Json::array_t&>();
			std::erase_if(events, [&](const Json& marker) { return marker.at("clip") == preview; });
			for (auto& marker : asset.at("events"))
			{
				if (marker.at("clip") != preview) throw std::invalid_argument("Marker belongs to a different take.");
				events.push_back(marker);
			}
			source.clips.clear();
		}
		if (next.at("model") == "" && (!take || !next.contains("skeleton"))) next["skeleton"] = source.Write();
		else if (!take) next["reference"] = source.Write();
	}
	else if (extension == ".bonemask")
	{
		if (slot >= next.at("layers").size()) throw std::invalid_argument("Choose an existing layer.");
		next.at("layers").at(slot)["mask"] = asset.at("mask");
	}
	else if (extension == ".retarget")
	{
		if (!next.contains("sources")) next["sources"] = Json::array();
		auto& sources = next.at("sources");
		if (slot > sources.size()) throw std::invalid_argument("Choose an existing source or the next slot.");
		sources[slot] = asset.at("source");
		if (asset.contains("reference")) next["reference"] = asset.at("reference");
	}
	else if (extension == ".motion") next["motion"] = asset.at("motion");
	else if (extension == ".animator")
	{
		if (!asset.contains("states")) throw std::invalid_argument("Expected an Animator Controller.");
		for (auto& [key, value] : asset.items())
		{
			if (key != "model" && key != "controller" && key != "skeleton" && key != "bodies" && key != "attachments")
				next[key] = value;
		}
	}
	else throw std::invalid_argument("Unknown Animator asset.");
	Animation::ValidateSettings(next, false);
	auto original = std::move(settings);
	try
	{
		settings = std::move(next);
		Reset();
		Resolve();
		if (!rig) throw std::invalid_argument("Choose a compatible rig.");
		if (!preview.empty()) Play(preview, 0, loop);
	}
	catch (...)
	{
		settings = std::move(original);
		Reset();
		Resolve();
		throw;
	}
}

