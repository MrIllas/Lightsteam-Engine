#define NOMINMAX
#include "ComponentAnimator.h"
#include "Tools/NlohmannUtilities.h"
#include "Tools/MathGeoLibUtilities.h"
#include "AnimationEdit.h"
#include "AnimationPose.h"
#include "AnimationValidation.h"
#include "GameObject.h"
#include "Globals.h"
#include "ModuleResources.h"
#include "ResourceAnimation.h"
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
		std::erase_if(name, [](unsigned char ch)
		{
			return !std::isalnum(ch);
		});
		std::ranges::transform(name, name.begin(), [](unsigned char ch)
		{
			return char(std::tolower(ch));
		});
		if (name.starts_with("mixamorig"))
			name.erase(0, 9);
		for (const std::string& side : {std::string("left"), std::string("right")})
		{
			if (name.starts_with(side))
				name = name.substr(side.size()) + side[0];
		}
		for (std::pair<const char*, const char*> fromEntry : {std::pair{"upperleg", "thigh"}, {"upleg", "thigh"}, {"lowerleg", "calf"},
				 {"shin", "calf"}, {"upperarm", "arm"}, {"lowerarm", "forearm"}, {"pelvis", "hips"}, {"clavicle", "shoulder"}})
		{
			const char*& from = fromEntry.first;
			const char*& to = fromEntry.second;
			if (name.starts_with(from))
				name.replace(0, strlen(from), to);
		}
		return name;
	}

	void Retarget(const Rig& source, Rig& destination, const Json& profile, const Rig* reference)
	{
		std::map<std::string, int> names;
		for (int i = 0; i < int(destination.bones.size()); ++i)
			names.emplace(Canonical(destination.bones[i].name), i);
		nlohmann::ordered_json map = profile.value("map", Json::object());
		for (const Animation::Clip& clip : source.clips)
		{
			if (profile.contains("clip") && profile.at("clip") != clip.name)
				continue;
			Clip output;
			output.name = profile.value("prefix", "") + clip.name;
			output.length = clip.length;
			output.framesPerSecond = clip.framesPerSecond;
			output.shapes = clip.shapes;
			SetEvents(output, clip.events);
			for (const Animation::Track& input : clip.tracks)
			{
				const Animation::Bone& bone = source.bones.at(input.bone);
				std::string target = map.value(bone.name, bone.name);
				int id = destination.Index(target);
				if (id < 0 && profile.value("humanoid", true))
				{
					std::map<std::string, int>::iterator it = names.find(Canonical(target));
					if (it != names.end())
						id = it->second;
				}
				if (id < 0)
					continue;
				int match = reference ? reference->Index(destination.bones[id].name) : -1;
				const Animation::Pose& rest = match >= 0 ? reference->bones[match].rest : destination.bones[id].rest;
				Animation::Track& track = output.tracks.emplace_back(input);
				track.bone = id;
				float ratio = bone.rest.position.Length() > .0001f ? rest.position.Length() / bone.rest.position.Length() : 1;
				float factor = profile.value("scale", ratio);
				for (Animation::Key<float3>& key : track.positions)
				{
					key.value = rest.position + (key.value - bone.rest.position) * factor;
					for (int axis = 0; axis < 3; ++axis)
					{
						key.in[axis] *= factor;
						key.out[axis] *= factor;
					}
				}
				Quat basis = rest.rotation * bone.rest.rotation.Conjugated();
				for (Animation::Key<Quat>& key : track.rotations)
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
				for (Animation::Key<float3>& key : track.scales)
				{
					for (int axis = 0; axis < 3; ++axis)
					{
						if (fabsf(bone.rest.scale[axis]) <= 1e-6f)
							continue;
						float scale = rest.scale[axis] / bone.rest.scale[axis];
						key.value[axis] *= scale;
						key.in[axis] *= scale;
						key.out[axis] *= scale;
					}
				}
			}
			// A marker-only take is valid even before its first pose is keyed.
			if (output.tracks.empty() && output.shapes.empty() && !clip.tracks.empty())
				continue;
			if (!destination.Find(output.name))
				destination.clips.push_back(std::move(output));
		}
	}
}

std::vector<ComponentAnimator::LinkedClip> ComponentAnimator::LinkedClips() const
{
	std::vector<LinkedClip> clips;
	if (!settings.contains("clips"))
		return clips;
	for (const Json& link : settings.at("clips"))
	{
		const std::string id = link;
		ResourceAnimation* asset = ResourceProperties::Instance()->Find<ResourceAnimation>(id.c_str());
		if (!asset)
			continue;
		std::shared_ptr<const Animation::Rig> take = asset->Take();
		if (take)
			clips.push_back({id, std::move(take)});
	}
	return clips;
}

std::string ComponentAnimator::CurrentClipAsset() const
{
	// Each successful link in AddClips replaces any earlier clip of the same name.
	std::string asset = settings.value("model", "");
	for (const LinkedClip& link : LinkedClips())
	{
		if (link.take->clips.front().name == current)
			asset = link.asset;
	}
	return asset;
}

uint64_t ComponentAnimator::LinkStamp() const
{
	uint64_t stamp = 0;
	const std::string modelId = settings.value("model", "");
	if (!modelId.empty())
	{
		const ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(modelId.c_str());
		if (model)
			stamp = model->serial * 31 + model->ClipRevision();
	}
	if (!settings.contains("clips"))
		return stamp;
	for (const Json& link : settings.at("clips"))
	{
		const std::string id = link;
		const Resource* asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		stamp = stamp * 31 + (asset ? asset->serial : 0);
	}
	return stamp;
}

void ComponentAnimator::AddClips(const std::vector<LinkedClip>& clips)
{
	if (clips.empty() && !settings.contains("sources"))
		return;
	std::shared_ptr<Animation::Rig> extended = std::make_shared<Animation::Rig>(*rig);
	std::optional<Animation::Rig> reference;
	if (settings.contains("reference"))
		reference = Animation::Rig::Read(settings.at("reference"));
	for (const LinkedClip& link : clips)
	{
		// A linked clip replaces the imported clip with the same name.
		const std::string& name = link.take->clips.front().name;
		std::erase_if(extended->clips, [&](const Animation::Clip& clip)
		{
			return clip.name == name;
		});
		Retarget(*link.take, *extended, Json::object(), reference ? &*reference : nullptr);
		if (extended->Find(name))
			continue;
		LOG(LOG_TYPE::ATTENTION, "The clip %s has no bones in common with %s.", name.c_str(), owner->name.c_str());
	}
	if (settings.contains("sources"))
	{
		for (const Json& profile : settings.at("sources"))
		{
			const std::string id = profile.value("model", "");
			ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(id.c_str());
			if (!model)
				continue;
			const std::shared_ptr<const Animation::Rig> source = model->AnimationRig();
			if (source)
				Retarget(*source, *extended, profile, reference ? &*reference : nullptr);
		}
	}
	rig = std::move(extended);
}

void ComponentAnimator::LinkClip(const std::string& id)
{
	ResourceAnimation* asset = ResourceProperties::Instance()->Find<ResourceAnimation>(id.c_str());
	const std::shared_ptr<const Animation::Rig> take = asset ? asset->Take() : nullptr;
	if (!take)
		throw std::invalid_argument("Choose a clip.");
	const std::string name = take->clips.front().name;
	const Json original = settings;
	Json& clips = settings["clips"];
	if (!clips.is_array())
		clips = Json::array();
	if (std::find(clips.begin(), clips.end(), id) == clips.end())
		clips.push_back(id);
	if (settings.at("clip") == "")
		settings["clip"] = name;
	try
	{
		Load();
		if (!rig || !rig->Find(name))
			throw std::invalid_argument("The clip " + name + " has no bones in common with this character.");
	}
	catch (...)
	{
		settings = original;
		Reset();
		Resolve();
		throw;
	}
	Play(name, 0, loop);
}

void ComponentAnimator::UnlinkClip(const std::string& id)
{
	if (!settings.contains("clips"))
		return;
	std::erase(settings.at("clips").get_ref<Json::array_t&>(), id);
	if (settings.at("clips").empty())
		settings.erase("clips");
	Reset();
	Resolve();
}

void ComponentAnimator::Refresh(GameObject* root, const std::string& asset)
{
	if (ComponentAnimator* animator = root->GetComponent<ComponentAnimator>(ANIMATOR))
	{
		const Json& settings = animator->settings;
		bool used = settings.value("model", "") == asset;
		if (settings.contains("clips"))
		{
			const Json& clips = settings.at("clips");
			used |= std::find(clips.begin(), clips.end(), asset) != clips.end();
		}
		if (settings.contains("sources"))
		{
			for (const Json& source : settings.at("sources"))
				used |= source.value("model", "") == asset;
		}
		if (used)
			animator->Reset();
	}
	for (GameObject* child : root->children)
		Refresh(child, asset);
}

std::vector<Animation::Pose> ComponentAnimator::PoseAt(float seconds) const
{
	std::vector<Animation::Pose> pose;
	if (!rig)
		return pose;
	const Animation::Clip* clip = rig->Find(current);
	if (clip)
		rig->Sample(*clip, loop ? Animation::Wrap(seconds, clip->length) : seconds, pose);
	else
		rig->Sample({}, 0.f, pose);
	return pose;
}

void ComponentAnimator::MatchMotion()
{
	if (!settings.contains("motion") || !playing || fadeTime < duration)
		return;
	nlohmann::ordered_json& database = settings.at("motion");
	if (database.empty())
		return;
	auto get = [&](const char* key)
	{
		std::map<std::string, float>::iterator found = parameters.find(key);
		return found == parameters.end() ? 0.f : found->second;
	};
	const float horizon = settings.value("prediction", .35f);
	float3 request(get("VelocityX") + get("AccelerationX") * horizon, 0, get("VelocityZ") + get("AccelerationZ") * horizon);
	const Json* best = nullptr;
	float cost = std::numeric_limits<float>::max();
	for (nlohmann::ordered_json& row : database)
	{
		const Animation::Clip* clip = rig->Find(row.value("clip", ""));
		if (!clip)
			continue;
		float3 velocity(row.value("x", 0.f), 0, row.value("z", 0.f));
		float difference = request.DistanceSq(velocity);
		difference += .01f * powf(get("Turn") - row.value("turn", 0.f), 2.f);
		if (row.contains("pose"))
		{
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& nameEntry : row.at("pose").items())
			{
				const std::string& name = nameEntry.key();
				nlohmann::ordered_json& point = nameEntry.value();
				int bone = rig->Index(name);
				if (bone >= 0 && size_t(bone) < matrices.size())
					difference += matrices[bone].TranslatePart().DistanceSq(float3(point.at(0), point.at(1), point.at(2)));
			}
		}
		if (clip->name != current)
			difference += settings.value("switchCost", .03f);
		if (difference >= cost)
			continue;
		cost = difference;
		best = &row;
	}
	if (!best)
		return;
	if (best->at("clip") != current)
		Play(best->at("clip"), settings.value("matchFade", .14f), true, best->value("time", 0.f));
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
	if (index < 0)
		return;
	local.at(index) = pose;
	Evaluate();
}

Animation::Json ComponentAnimator::ExportAsset(const std::string& extension, size_t slot) const
{
	if (!rig)
		throw std::invalid_argument("Choose a rig first.");
	if (extension == ".skeleton")
	{
		Animation::Rig source;
		source.bones = rig->bones;
		return {{"skeleton", source.Write()}};
	}
	if (extension == ".bonemask")
	{
		const nlohmann::ordered_json& layer = settings.at("layers").at(slot);
		if (layer.contains("mask"))
			return {{"mask", layer.at("mask")}};
		Json weights = Json::object();
		for (const Animation::Bone& bone : rig->bones)
			weights[bone.name] = 1.f;
		return {{"mask", std::move(weights)}};
	}
	if (extension == ".retarget")
	{
		Json profile = {{"source", settings.at("sources").at(slot)}};
		if (settings.contains("reference"))
			profile["reference"] = settings.at("reference");
		return profile;
	}
	if (extension == ".motion")
		return {{"motion", settings.at("motion")}};
	if (extension != ".animator")
		throw std::invalid_argument("Unknown animator asset.");
	nlohmann::ordered_json saved = settings;
	for (const char* field : {"controller", "model", "bodies", "attachments", "skeleton"})
		saved.erase(field);
	for (nlohmann::ordered_json& constraint : saved.at("constraints"))
		constraint.erase("targetNode");
	return saved;
}

void ComponentAnimator::ApplyAsset(const std::string& extension, const Json& asset, size_t slot)
{
	if (!asset.is_object())
		throw std::invalid_argument("Invalid animation asset.");
	Json next = settings;
	if (extension == ".skeleton")
	{
		const Animation::Rig source = Animation::Rig::Read(asset.at("skeleton"));
		if (source.bones.empty() || !source.skins.empty() || !source.clips.empty())
			throw std::invalid_argument("Expected a skeleton.");
		next[next.at("model") == "" ? "skeleton" : "reference"] = source.Write();
	}
	else if (extension == ".bonemask")
	{
		if (slot >= next.at("layers").size())
			throw std::invalid_argument("Choose an existing layer.");
		next.at("layers").at(slot)["mask"] = asset.at("mask");
	}
	else if (extension == ".retarget")
	{
		if (!next.contains("sources"))
			next["sources"] = Json::array();
		nlohmann::ordered_json& sources = next.at("sources");
		if (slot > sources.size())
			throw std::invalid_argument("Choose an existing source or the next slot.");
		sources[slot] = asset.at("source");
		if (asset.contains("reference"))
			next["reference"] = asset.at("reference");
	}
	else if (extension == ".motion")
		next["motion"] = asset.at("motion");
	else if (extension == ".animator")
	{
		if (!asset.contains("states"))
			throw std::invalid_argument("Expected an Animator Controller.");
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : asset.items())
		{
			const std::string& key = keyEntry.key();
			const nlohmann::ordered_json& value = keyEntry.value();
			if (key != "model" && key != "controller" && key != "skeleton" && key != "bodies" && key != "attachments")
				next[key] = value;
		}
	}
	else
		throw std::invalid_argument("Unknown Animator asset.");
	Animation::ValidateSettings(next, false);
	nlohmann::ordered_json original = std::move(settings);
	try
	{
		settings = std::move(next);
		Load();
		if (!rig)
			throw std::invalid_argument("Choose a compatible rig.");
	}
	catch (...)
	{
		settings = std::move(original);
		Reset();
		Resolve();
		throw;
	}
}
