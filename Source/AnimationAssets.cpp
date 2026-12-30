#define NOMINMAX
#include "ComponentAnimator.h"
#include "Tools/MathGeoLibUtilities.h"
#include "AnimationPose.h"
#include "AnimationValidation.h"
#include "Globals.h"
#include "ModuleResources.h"
#include "ResourceModel.h"
#include "GameConfig.h"
#include <algorithm>
#include <optional>
#include <cctype>
#include <cmath>

namespace Animation
{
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
			{"shin", "calf"}, {"upperarm", "arm"}, {"lowerarm", "forearm"}, {"pelvis", "hips"}, {"clavicle", "shoulder"}})
		{
			if (name.starts_with(from)) name.replace(0, strlen(from), to);
		}
		return name;
	}

	void Retarget(const Rig& source, Rig& destination, const Json& profile, const Rig* reference)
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
			output.framesPerSecond = clip.framesPerSecond;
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
}

namespace
{
	using namespace Animation;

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
				track.positions.push_back({t, read("position")});
				track.rotations.push_back({t, MathGeoLibUtilities::FromEulerDegrees(read("rotation"))});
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
		auto angles = MathGeoLibUtilities::ToEulerDegrees(value.rotation);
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
	Rebuild();
}

void ComponentAnimator::Rebuild()
{
	const auto clip = current;
	const float seconds = time;
	const bool repeat = loop;
	Reset();
	Resolve();
	if (!rig || !rig->Find(clip)) return;
	Play(clip, 0, repeat);
	Seek(seconds);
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
		Load();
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

