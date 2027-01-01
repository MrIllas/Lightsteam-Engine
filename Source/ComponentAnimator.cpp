#include "ComponentAnimator.h"
#include "AnimationValidation.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ModuleResources.h"
#include "ResourceModel.h"
#include "ComponentCharacterController.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
#include "Globals.h"
#include "Physics.h"
#include <algorithm>
#include <execution>
#include <chrono>

ComponentAnimator::ComponentAnimator(GameObject* owner, std::string id) : Component(owner, std::move(id))
{
	type = ANIMATOR;
	settings = {{"model", ""}, {"clip", ""}, {"loop", true}, {"speed", 1.f}, {"playOnStart", true}, {"unscaled", false},
		{"dualQuaternion", false}, {"rootMotion", "InPlace"}, {"root", "Root"}, {"states", Json::array()}, {"transitions", Json::array()},
		{"events", Json::array()}, {"layers", Json::array()}, {"constraints", Json::array()}, {"parameters", Json::object()}};
}

ComponentAnimator::Json ComponentAnimator::SaveUnique(nlohmann::JsonData data)
{
	data.data["Animator"] = settings;
	return data.data;
}

void ComponentAnimator::LoadUnique(nlohmann::JsonData data)
{
	nlohmann::ordered_json next = data.data.at("Animator");
	Animation::ValidateSettings(next, false);
	settings = std::move(next);
	Reset();
}

void ComponentAnimator::Reset()
{
	rig.reset();
	heldPoses.clear();
	loaded.clear();
	rejected.clear();
	started = playing = false;
	boundaryPending = true;
	warpRemaining = accumulated = physicsWeight = recovery = 0;
	bodyWeights.clear();
	time = fadeTime = duration = 0;
	layerTime = 0;
	current.clear();
	matrices.clear();
	local.clear();
	previous.clear();
	fadePose.clear();
	fadeMorphs.clear();
	targets.clear();
	boneMask.clear();
	reducedDetail = false;
	sampledBones = 0;
	updateInterval = evaluationMs = 0;
	parameters.clear();
	events.clear();
	morphs.clear();
	overrides.clear();
	displacement = float3::zero;
	turn = Quat::identity;
	++generation;
}

void ComponentAnimator::Init()
{
	Resolve();
}

void ComponentAnimator::Resolve()
{
	std::string model = settings.value("model", "");
	if (started && linkLookup != Resource::Changes())
	{
		linkLookup = Resource::Changes();
		if (linkStamp != LinkStamp())
			started = false;
	}
	if (started && loaded == model)
	{
		if (rig || model.empty())
			return;
		// Try a missing or unusable model again once it has a new import.
		ResourceModel* resource = ResourceProperties::Instance()->Find<ResourceModel>(model.c_str());
		if (!resource || resource->GetProjectFile() == rejected)
			return;
	}
	try
	{
		Load();
	}
	catch (const std::exception& e)
	{
		rig.reset();
		LOG(LOG_TYPE::ERRO, "Cannot load the animation of %s: %s", owner->name.c_str(), e.what());
	}
}

void ComponentAnimator::Load()
{
	std::string model = settings.value("model", "");
	Reset();
	loaded = model;
	started = true;
	linkLookup = Resource::Changes();
	linkStamp = LinkStamp();
	const std::vector<LinkedClip> clips = LinkedClips();
	if (model.empty())
	{
		if (settings.contains("skeleton"))
		{
			rig = std::make_shared<Animation::Rig>(Animation::Rig::Read(settings.at("skeleton")));
		}
		else
		{
			// Without a model or a skeleton, the first clip supplies the bones.
			if (clips.empty())
				return;
			std::shared_ptr<Animation::Rig> skeleton = std::make_shared<Animation::Rig>();
			skeleton->bones = clips.front().take->bones;
			rig = std::move(skeleton);
		}
	}
	else
	{
		ResourceModel* resource = ResourceProperties::Instance()->Find<ResourceModel>(model.c_str());
		if (!resource)
			return;
		rejected = resource->GetProjectFile();
		rig = resource->AnimationRig();
	}
	if (!rig)
		return;
	AddClips(clips);
	sampledBones = rig->bones.size();
	const Json& values = settings.at("parameters");
	for (Json::const_iterator value = values.begin(); value != values.end(); ++value)
		SetParameter(value.key(), *value);
	speed = settings.at("speed");
	current = EntryClip(settings.at("clip"));
	loop = settings.at("loop");
	playing = settings.at("playOnStart");
	Sample();
	Evaluate();
}

void ComponentAnimator::Play(const std::string& clip, float fade, bool repeat, float start)
{
	Resolve();
	if (!rig)
		return;
	const Animation::Clip* next = rig->Find(EntryClip(clip));
	if (!next)
		throw std::invalid_argument("Unknown animation clip " + clip);
	duration = std::max(0.f, fade);
	if (duration > 0)
	{
		fadePose = local;
		fadeMorphs = morphs;
	}
	else
	{
		fadePose.clear();
		fadeMorphs.clear();
	}
	fadeTime = 0;
	heldPoses.clear();
	current = next->name;
	loop = repeat;
	playing = true;
	SetTime(start);
}

void ComponentAnimator::Seek(float seconds)
{
	if (!rig || !std::isfinite(seconds))
		return;
	heldPoses.clear();
	layerTime = seconds;
	SetTime(seconds);
}

void ComponentAnimator::SetTime(float seconds)
{
	if (!std::isfinite(seconds))
		return;
	const Animation::Clip* clip = rig->Find(current);
	time = clip ? std::clamp(seconds, 0.f, clip->length) : 0;
	boundaryPending = true;
	Sample();
	previous.clear();
	Evaluate();
}

void ComponentAnimator::SampleTrack(const Animation::Clip& clip, float seconds, float elapsed, float fade, bool repeat, float before)
{
	if (current != clip.name)
		Play(clip.name, fade, false);
	// A Director owns the track clock, including pauses, rate changes and loops.
	playing = false;
	loop = repeat;
	fadeTime = std::max(elapsed, 0.f);
	layerTime = seconds;
	SetTime(repeat ? Animation::Wrap(seconds, clip.length) : seconds);
	ApplyAttachments();
	if (before >= seconds || clip.length <= 0 || (settings.at("events").empty() && clip.events.empty()))
		return;
	if (!repeat)
	{
		Notify(before, time, false);
		return;
	}
	float from = before < 0 ? before : Animation::Wrap(before, clip.length);
	float remaining = seconds - before;
	for (int pass = 0; remaining > 0 && pass < 128; ++pass)
	{
		float to = std::min(clip.length, from + remaining);
		Notify(from, to, false);
		if (to < clip.length)
			break;
		remaining -= clip.length - from;
		Notify(-1e-6f, 0.f, false);
		from = 0;
	}
}

void ComponentAnimator::Sample()
{
	const Animation::Clip* clip = rig->Find(current);
	if (clip)
		rig->Sample(*clip, time, local, boneMask);
	else
		rig->Sample({}, 0, local);
	morphs.clear();
	if (clip)
	{
		for (const std::pair<const std::string, std::vector<Animation::Key<float>>>& nameEntry : clip->shapes)
		{
			const std::string& name = nameEntry.first;
			const std::vector<Animation::Key<float>>& keys = nameEntry.second;
			morphs[name] = Animation::SampleCurve(keys, time);
		}
	}
	Layers(local, time);
	if (fadeTime < duration && fadePose.size() == local.size())
	{
		float u = fadeTime / duration;
		u = u * u * (3 - 2 * u);
		for (size_t i = 0; i < local.size(); ++i)
			local[i].Blend(fadePose[i], 1 - u);
		for (std::pair<const std::string, float>& nameEntry : morphs)
		{
			float& weight = nameEntry.second;
			weight *= u;
		}
		for (std::pair<const std::string, float>& nameEntry : fadeMorphs)
		{
			const std::string& name = nameEntry.first;
			float& weight = nameEntry.second;
			morphs[name] += weight * (1 - u);
		}
	}
	for (std::pair<const std::string, float>& nameEntry : overrides)
	{
		const std::string& name = nameEntry.first;
		float& weight = nameEntry.second;
		morphs[name] = weight;
	}
	if (settings.at("rootMotion") == "InPlace" && settings.value("lockRoot", false))
	{
		int root = rig->Index(settings.at("root"));
		if (root < 0)
			return;
		const Animation::Pose& rest = rig->bones[root].rest;
		local[root].position.x = rest.position.x;
		local[root].position.z = rest.position.z;
		local[root].rotation = rest.rotation;
	}
	else if (settings.at("rootMotion") != "InPlace")
	{
		int root = rig->Index(settings.at("root"));
		if (root < 0)
			return;
		const Animation::Pose& rest = rig->bones[root].rest;
		local[root].position = rest.position;
		local[root].rotation = rest.rotation;
	}
}

void ComponentAnimator::Notify(float start, float end, bool reverse)
{
	const size_t first = events.size();
	const auto passed = [&](float t)
	{
		if (reverse)
			return t < start && t >= end;
		return t > start && t <= end;
	};
	const auto fire = [&](const Json& rows)
	{
		for (const Json& event : rows)
		{
			if (event.value("clip", "") != current)
				continue;
			for (const char* field : {"time", "end"})
			{
				if (!event.contains(field) || !passed(event.at(field)))
					continue;
				Json fired = event;
				fired["phase"] = field;
				fired["time"] = event.at(field);
				if (events.size() < 256)
					events.push_back(std::move(fired));
			}
		}
	};
	// A clip brings its own events. The controller can add more for this character.
	if (const Animation::Clip* clip = rig->Find(current))
		fire(clip->events);
	fire(settings.at("events"));
	if (events.size() > first + 1)
	{
		std::stable_sort(events.begin() + first, events.end(), [reverse](const Json& a, const Json& b)
		{
			if (reverse)
				return a.at("time") > b.at("time");
			return a.at("time") < b.at("time");
		});
	}
}

void ComponentAnimator::Advance(float delta, bool deferPose)
{
	if (!rig || delta <= 0 || !playing)
		return;
	MatchMotion();
	Transition();
	const Animation::Clip* clip = rig->Find(current);
	if (!playing || !clip || clip->length <= 0 || !std::isfinite(speed))
		return;
	if (!deferPose)
	{
		previous = local;
		previousTime = time;
	}
	float remaining = delta * std::clamp(speed, -100.f, 100.f);
	layerTime += remaining;
	bool reverse = remaining < 0;
	int root = settings.at("rootMotion") == "InPlace" ? -1 : rig->Index(settings.at("root"));
	for (int pass = 0; remaining != 0 && pass < 128; ++pass)
	{
		float target = std::clamp(time + remaining, 0.f, clip->length);
		if (root >= 0)
			ExtractMotion(*clip, root, time, target);
		float from = time;
		if (boundaryPending && !reverse && time == 0)
			from = -1e-6f;
		if (boundaryPending && reverse && time == clip->length)
			from = std::nextafter(time, INFINITY);
		boundaryPending = false;
		Notify(from, target, reverse);
		remaining -= target - time;
		time = target;
		if (time != (reverse ? 0.f : clip->length))
			break;
		if (!settings.at("transitions").empty())
		{
			std::string state = current;
			Transition();
			if (current != state)
				return;
		}
		if (!loop)
		{
			playing = false;
			break;
		}
		time = reverse ? clip->length : 0;
		// Fire the new boundary on this tick even when no time remains after wrapping.
		Notify(reverse ? std::nextafter(time, INFINITY) : -1e-6f, time, reverse);
	}
	fadeTime += delta;
	if (!deferPose)
		Sample();
}

void ComponentAnimator::ExtractMotion(const Animation::Clip& clip, int root, float from, float to)
{
	std::array<Animation::Pose, 3> motion;
	const float times[] = {0, from, to};
	for (size_t i = 0; i < motion.size(); ++i)
	{
		rig->Sample(clip, times[i], scratch);
		motion[i] = scratch[root];
	}
	const Animation::Pose& first = motion[0];
	const Animation::Pose& before = motion[1];
	const Animation::Pose& after = motion[2];
	float3 step = after.position - before.position;
	Quat heading = before.rotation * first.rotation.Conjugated();
	Quat rotation = after.rotation * before.rotation.Conjugated();
	for (int parent = rig->bones[root].parent; parent >= 0; parent = rig->bones[parent].parent)
	{
		const Animation::Pose& rest = rig->bones[parent].rest;
		step = rest.Matrix().TransformDir(step);
		heading = rest.rotation * heading * rest.rotation.Conjugated();
		rotation = rest.rotation * rotation * rest.rotation.Conjugated();
	}
	if (settings.at("rootMotion") == "Hybrid" && !settings.value("applyTurn", false))
	{
		displacement += step;
		return;
	}
	// The owner already turned with the clip. Express the next step relative to that heading.
	const Quat local = heading.Conjugated();
	displacement += turn * (local * step);
	turn = (turn * local * rotation * heading).Normalized();
}

void ComponentAnimator::ApplyMotion(GameObject* root, float delta)
{
	if (settings.at("rootMotion") == "InPlace" || delta <= 0)
		return;
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform)
		return;
	if (settings.at("rootMotion") == "Hybrid")
	{
		if (!settings.value("applyX", true))
			displacement.x = 0;
		if (!settings.value("applyY", false))
			displacement.y = 0;
		if (!settings.value("applyZ", true))
			displacement.z = 0;
	}
	float4x4 world = transform->GetWorldMatrix().Transposed();
	float3 movement = world.TransformDir(displacement);
	if (warpRemaining > 0 && delta > 0)
	{
		float3 position = world.TranslatePart();
		float u = std::min(1.f, delta / warpRemaining);
		movement = (warpTarget - position) * u;
		warpRemaining = std::max(0.f, warpRemaining - delta);
	}
	ComponentCharacterController* controller = owner->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
	if (controller && controller->active && delta > 0)
		Physics::MoveCharacter(root, *controller, movement, delta);
	else if (movement.LengthSq() > 0)
	{
		ComponentTransform* parent = owner->parent ? owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		if (parent)
		{
			float4x4 inverse = parent->GetWorldMatrix().Transposed();
			if (inverse.Inverse())
				transform->position += inverse.TransformDir(movement);
		}
		else
			transform->position += movement;
	}
	displacement = float3::zero;
	// Keep the authored Euler angles until the clip turns.
	if (turn.Equals(Quat::identity, 1e-5f))
		return;
	transform->rotation = MathGeoLibUtilities::ToEulerDegrees(transform->GetRotationAsQuat() * turn);
	turn = Quat::identity;
}

const ComponentAnimator::VisualPose& ComponentAnimator::HeldPose(int rate)
{
	const WorldTime& clock = WorldTime::Get();
	const double sample = std::floor(clock.elapsed * rate + 1e-7);
	ComponentAnimator::VisualPose& pose = heldPoses[rate];
	if (pose.matrices.empty() || pose.sample != sample || pose.clip != current)
	{
		pose.matrices = matrices;
		pose.morphs = morphs;
		pose.generation = generation;
		pose.sample = sample;
		pose.clip = current;
	}
	pose.frame = clock.frameCount;
	return pose;
}

namespace
{
	template<class T> bool StepChannel(const std::vector<Animation::Key<T>>& keys, float previousTime, float time)
	{
		if (keys.size() < 2)
			return false;
		typename std::vector<Animation::Key<T>>::const_iterator interval =
			std::upper_bound(keys.begin(), keys.end(), std::min(previousTime, time), [](float t, const Animation::Key<T>& key)
		{
			return t < key.time;
		});
		if (interval != keys.begin())
			--interval;
		for (; interval != keys.end() && interval->time <= std::max(previousTime, time); ++interval)
		{
			if (interval->mode == Animation::Key<T>::Mode::Step)
				return true;
		}
		return false;
	}
}

void ComponentAnimator::Evaluate(float interpolation)
{
	if (!rig)
		return;
	scratch = local;
	if (interpolation < 1 && previous.size() == scratch.size())
	{
		for (size_t i = 0; i < scratch.size(); ++i)
			scratch[i].Blend(previous[i], 1 - interpolation);
		// Adjacent simulation ticks may straddle a hard key. Only smooth continuous channels.
		if (const Animation::Clip* clip = rig->Find(current))
		{
			for (const Animation::Track& track : clip->tracks)
			{
				Animation::Pose& result = scratch[track.bone];
				const Animation::Pose& pose = local[track.bone];
				if (StepChannel(track.positions, previousTime, time))
					result.position = pose.position;
				if (StepChannel(track.rotations, previousTime, time))
					result.rotation = pose.rotation;
				if (StepChannel(track.scales, previousTime, time))
					result.scale = pose.scale;
			}
		}
	}
	rig->Matrices(scratch, matrices);
	Constraints(settings.at("constraints"));
	++generation;
}

void ComponentAnimator::ApplyAttachments()
{
	if (!rig || !settings.contains("attachments"))
		return;
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform)
		return;
	for (GameObject* child : owner->children)
	{
		const nlohmann::ordered_json& bindings = settings.at("attachments");
		if (!bindings.contains(child->name))
			continue;
		int bone = rig->Index(bindings.at(child->name));
		ComponentTransform* target = child->GetComponent<ComponentTransform>(TRANSFORM);
		if (target && bone >= 0)
			target->SetWorldMatrix(matrices[bone].Transposed() * transform->GetWorldMatrix());
	}
}

bool ComponentAnimator::CanThrottle() const
{
	if (settings.at("rootMotion") != "InPlace" || !settings.at("transitions").empty() || !targets.empty())
		return false;
	for (const char* field : {"bodies", "feet", "attachments", "motion"})
	{
		if (settings.contains(field))
			return false;
	}
	return true;
}

void ComponentAnimator::Update(float unscaled)
{
	using Clock = std::chrono::steady_clock;
	const std::chrono::steady_clock::time_point begin = Clock::now();
	const WorldTime& world = WorldTime::Get();
	std::erase_if(heldPoses, [&](const std::pair<const int, ComponentAnimator::VisualPose>& entry)
	{
		return entry.second.frame < world.frameCount - 2;
	});
	const bool unscaledTime = settings.at("unscaled");
	const float delta = unscaledTime ? unscaled : float(world.steps * WorldTime::fixedDeltaTime);
	const float limit = settings.value("lodDistance", 35.f);
	const bool reduced = limit > 0 && (!visible || distance > limit) && CanThrottle();
	const bool changed = reduced != reducedDetail;
	updateInterval = reduced ? 1.f / std::clamp(settings.value("lodRate", 15.f), 1.f, 60.f) : 0;
	visible = false;
	UpdateDetail(reduced);
	if (reduced || changed)
	{
		accumulated += delta;
		// Event times follow simulation ticks even on frames without a new visual pose.
		Advance(delta, true);
		if (changed || accumulated + 1e-6f >= updateInterval)
		{
			accumulated = 0;
			Sample();
			previous.clear();
			Evaluate();
		}
	}
	else if (unscaledTime)
	{
		Advance(unscaled);
		Evaluate();
	}
	else
	{
		for (int i = 0; i < world.steps; ++i)
			Advance(float(WorldTime::fixedDeltaTime));
		Evaluate(float(world.interpolation));
	}
	evaluationMs = std::chrono::duration<float, std::milli>(Clock::now() - begin).count();
}

void ComponentAnimator::Step(GameObject* root)
{
	std::vector<ComponentAnimator*> animators;
	auto collect = [&](auto& recurse, GameObject* node) -> void
	{
		if (!node || !node->active)
			return;
		ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR);
		if (animator && animator->active)
		{
			animator->Resolve();
			if (animator->rig)
			{
				animator->TrackTargets(root);
				animators.push_back(animator);
			}
		}
		for (GameObject* child : node->children)
			recurse(recurse, child);
	};
	collect(collect, root);
	const float unscaled = GameTime::GetDeltaTime();
	std::vector<std::exception_ptr> errors(animators.size());
	auto animate = [&](ComponentAnimator*& animator)
	{
		try
		{
			animator->Update(unscaled);
		}
		catch (...)
		{
			errors[&animator - animators.data()] = std::current_exception();
		}
	};
	if (animators.size() >= 16)
		std::for_each(std::execution::par, animators.begin(), animators.end(), animate);
	else
		std::for_each(animators.begin(), animators.end(), animate);
	for (std::exception_ptr& error : errors)
	{
		if (error)
			std::rethrow_exception(error);
	}
	const float simulated = float(WorldTime::Get().steps * WorldTime::fixedDeltaTime);
	for (ComponentAnimator* animator : animators)
	{
		animator->ApplyMotion(root, animator->settings.at("unscaled") ? unscaled : simulated);
		animator->Ground(root);
		animator->PhysicalPose(simulated);
		animator->ApplyAttachments();
	}
}

void ComponentAnimator::UpdateDetail(bool reduced)
{
	if (!rig || reducedDetail == reduced)
		return;
	reducedDetail = reduced;
	boneMask.clear();
	sampledBones = rig->bones.size();
	if (!reduced || !settings.contains("lodBones"))
		return;
	boneMask.resize(rig->bones.size(), 1);
	for (nlohmann::ordered_json& name : settings.at("lodBones"))
	{
		int index = rig->Index(name);
		if (index >= 0)
			boneMask[index] = 0;
	}
	for (size_t i = 0; i < boneMask.size(); ++i)
	{
		int parent = rig->bones[i].parent;
		if (parent >= 0 && !boneMask[parent])
			boneMask[i] = 0;
		if (!boneMask[i])
			--sampledBones;
	}
}
