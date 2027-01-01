#define NOMINMAX
#include "ComponentDirector.h"
#include "NumberField.h"
#include "AnimationValidation.h"
#include "ComponentAnimator.h"
#include "ComponentCamera.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ComponentTransform.h"
#include "ComponentUI.h"
#include "ModuleAudio.h"
#include "ModuleScene.h"
#include "ScriptRuntime.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Globals.h"
#include "Material.h"
#include "imgui.h"
#include <algorithm>

using Animation::Json;

namespace
{
	float3 Vector(const Json& value)
	{
		return {value.at(0), value.at(1), value.at(2)};
	}

	Json Curve(const Json& keys, float time)
	{
		if (keys.size() == 1 || time <= keys.front().at("time"))
			return keys.front().at("value");
		for (size_t i = 1; i < keys.size(); ++i)
		{
			const nlohmann::ordered_json& b = keys.at(i);
			if (time >= b.at("time"))
				continue;
			const nlohmann::ordered_json& a = keys.at(i - 1);
			const nlohmann::ordered_json& start = a.at("value");
			const nlohmann::ordered_json& end = b.at("value");
			if (a.value("mode", "") == "Step")
				return start;
			float duration = b.at("time").get<float>() - a.at("time").get<float>();
			if (duration <= 0)
				return end;
			float u = (time - a.at("time").get<float>()) / duration;
			auto mix = [&](float x, float y)
			{
				if (a.value("mode", "Linear") != "Curve")
					return x + u * (y - x);
				float m = a.value("out", 0.f) * duration, n = b.value("in", 0.f) * duration;
				return x + u * (m + u * (3 * (y - x) - 2 * m - n + u * (2 * (x - y) + m + n)));
			};
			if (start.is_number())
				return mix(start, end);
			nlohmann::ordered_json value = start;
			for (size_t k = 0; k < start.size(); ++k)
				value[k] = mix(start.at(k), end.at(k));
			return value;
		}
		return keys.back().at("value");
	}

	void Effect(GameObject* target, const Json& event, ModuleAudio& audio)
	{
		if (event.contains("audio"))
			audio.Cue(event.at("audio"), event.value("group", "Master"));
		if (event.value("burst", 0) > 0)
		{
			if (ComponentParticleEmitter* emitter = target->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER))
				emitter->Burst(event.at("burst"));
		}
	}
}

ComponentDirector::ComponentDirector(GameObject* owner, std::string id) : Component(owner, std::move(id))
{
	type = DIRECTOR;
	settings = {{"length", 5.f}, {"playOnStart", true}, {"loop", false}, {"unscaled", false}, {"tracks", Json::array()}};
}

void ComponentDirector::Init()
{
	time = 0;
	playing = settings.at("playOnStart");
}

Json ComponentDirector::SaveUnique(nlohmann::JsonData data)
{
	data.data["Timeline"] = settings;
	return data.data;
}

void ComponentDirector::LoadUnique(nlohmann::JsonData data)
{
	nlohmann::ordered_json next = data.data.at("Timeline");
	Animation::ValidateSettings(next, true);
	settings = std::move(next);
	Init();
}

void ComponentDirector::UpdateGUI()
{
	ImGui::Text("%zu tracks", settings.at("tracks").size());
	float length = settings.at("length");
	if (ImGui::DragNumber("Duration", &length, .1f, .01f, 86400.f))
		settings["length"] = std::max(.01f, length);
	ImGui::Checkbox("Play on start", &settings["playOnStart"].get_ref<bool&>());
	ImGui::Checkbox("Loop", &settings["loop"].get_ref<bool&>());
	ImGui::Checkbox("Unscaled time", &settings["unscaled"].get_ref<bool&>());
}

Json ComponentDirector::Command(const std::string& key, const Json& value)
{
	if (key == "time")
		return time;
	if (key == "playing")
		return playing;
	if (key == "seek")
	{
		time = std::clamp(value.get<float>(), 0.f, settings.at("length").get<float>());
		Sample(SceneProperties::Instance()->root, time, time, nullptr);
	}
	else if (key == "play")
		playing = value;
	else
		throw std::invalid_argument("Unknown Director command");
	return true;
}

void ComponentDirector::Sample(GameObject* root, float previous, float now, ModuleAudio* audio, int depth)
{
	if (depth >= 12)
		return;
	Subtitles(root, now);
	for (nlohmann::ordered_json& track : settings.at("tracks"))
	{
		if (track.value("mute", false))
			continue;
		std::string id = track.value("target", "");
		GameObject* node = id.empty() ? owner : Scripts::Find(root, id);
		if (!node)
			continue;
		float start = track.value("start", 0.f);
		float end = track.value("end", settings.value("length", 5.f));
		std::string kind = track.value("kind", "Position");
		bool enter = previous < start && start <= now;
		if (enter && audio)
		{
			Effect(node, track, *audio);
			if (kind == "Event" && events.size() < 256)
				events.push_back({{"name", track.value("name", "")}, {"time", start}, {"clip", "Timeline"}, {"data", track.value("data", "")},
					{"phase", "time"}, {"prefab", track.value("prefab", "")}, {"target", node->uuid}});
		}
		if (now < start || (now > end && previous >= end))
			continue;
		float elapsed = std::min(now, end) - start;
		float rate = track.value("speed", 1.f);
		float offset = track.value("offset", 0.f);
		float t = elapsed * rate + offset;
		float before = enter ? offset - 1e-6f : (previous - start) * rate + offset;
		ComponentTransform* transform = node->GetComponent<ComponentTransform>(TRANSFORM);
		if (kind == "Animation")
		{
			ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR);
			if (!animator)
				continue;
			animator->Resolve();
			if (!animator->rig)
				continue;
			const Animation::Clip* clip = animator->rig->Find(track.value("clip", ""));
			if (!clip)
				continue;
			animator->SampleTrack(*clip, t, elapsed, track.value("fade", 0.f), track.value("loop", false), audio ? before : t);
		}
		else if (kind == "Sequence")
		{
			ComponentDirector* director = node->GetComponent<ComponentDirector>(DIRECTOR);
			if (director && director != this)
			{
				director->playing = false;
				director->time = std::clamp(t, 0.f, director->settings.at("length").get<float>());
				director->Sample(root, before, director->time, audio, depth + 1);
			}
		}
		else if (kind == "Camera")
		{
			ComponentCamera* camera = node->GetComponent<ComponentCamera>(CAMERA);
			if (!camera || !transform || !camera->Eligible())
				continue;
			if (!camera->isMainCamera)
				camera->MakeMain();
			GameObject* source = Scripts::Find(root, track.value("source", ""));
			ComponentTransform* from = source ? source->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			if (from && track.contains("destination"))
			{
				GameObject* target = Scripts::Find(root, track.at("destination"));
				ComponentTransform* to = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
				if (!to)
					continue;
				Animation::Pose a, b;
				from->GetWorldMatrix().Transposed().Decompose(a.position, a.rotation, a.scale);
				to->GetWorldMatrix().Transposed().Decompose(b.position, b.rotation, b.scale);
				a.Blend(b, std::clamp(t / std::max(.0001f, end - start), 0.f, 1.f));
				transform->SetWorldMatrix(a.Matrix().Transposed());
			}
		}
		else if (track.contains("keys") && !track.at("keys").empty())
		{
			Json value = Curve(track.at("keys"), t);
			if (kind == "Material")
			{
				ComponentMeshRenderer* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				if (!mesh)
					continue;
				if (std::shared_ptr<Material> material = mesh->GetMaterial())
				{
					std::string field = track.value("property", "");
					if (field.empty())
					{
						const ShaderProperty* color = material->FindSemantic("color");
						if (!color)
							continue;
						field = color->name;
					}
					if (value.is_number())
						material->Set(field, value.get<float>());
					else
						material->Set(field, float4(value.at(0), value.at(1), value.at(2), value.at(3)));
				}
			}
			else if (kind == "Morph")
			{
				if (ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR))
				{
					animator->overrides[track.value("property", "")] = value;
					animator->Seek(animator->time);
				}
			}
			else if (kind == "FOV")
			{
				if (ComponentCamera* camera = node->GetComponent<ComponentCamera>(CAMERA))
					camera->camera.options.fov = value;
			}
			else if (kind == "Active")
				node->active = value.get<float>() > .5f;
			else if (transform && kind == "Position")
				transform->position = Vector(value);
			else if (transform && kind == "Rotation")
				transform->rotation = Vector(value);
			else if (transform && kind == "Scale")
				transform->localScale = Vector(value);
		}
	}
}

void ComponentDirector::Subtitles(GameObject* root, float now)
{
	auto visit = [&]<class Apply>(bool visible, const Apply& apply)
	{
		for (nlohmann::ordered_json& track : settings.at("tracks"))
		{
			if (track.value("kind", "") != "Subtitle" || track.value("mute", false))
				continue;
			const bool inside = now >= track.value("start", 0.f) && now < track.value("end", settings.value("length", 5.f));
			if (inside != visible)
				continue;
			std::string id = track.value("target", "");
			GameObject* node = id.empty() ? owner : Scripts::Find(root, id);
			ComponentUI* label = node ? UI::Part(node, UI_TEXT) : nullptr;
			if (label)
				apply(label->properties["content"], track.value("text", ""));
		}
	};
	// Clear finished lines first. The next one may use the same label.
	visit(false, [](Json& content, const std::string& text)
	{
		if (content == text)
			content = "";
	});
	visit(true, [](Json& content, const std::string& text)
	{
		content = text;
	});
}

void ComponentDirector::Advance(GameObject* root, ModuleAudio& audio)
{
	float dt = settings.at("unscaled") ? GameTime::GetDeltaTime() : float(WorldTime::Get().delta);
	if (!playing || dt <= 0)
		return;
	float length = std::max(.001f, settings.value("length", 5.f));
	time = std::clamp(time, 0.f, length);
	do
	{
		float previous = time;
		time = std::min(time + dt, length);
		Sample(root, previous == 0 ? -1e-5f : previous, time, &audio);
		if (time < length)
			break;
		if (!settings.at("loop").get<bool>())
		{
			playing = false;
			break;
		}
		dt -= length - previous;
		time = 0;
	} while (dt > 0);
}

void ComponentDirector::Step(GameObject* root, ModuleAudio& audio)
{
	// Complete all tracks before dispatching effects, regardless of hierarchy order.
	auto advance = [&](auto& recurse, GameObject* node) -> void
	{
		if (!node || !node->active)
			return;
		ComponentDirector* director = node->GetComponent<ComponentDirector>(DIRECTOR);
		if (director && director->active)
			director->Advance(root, audio);
		for (GameObject* child : node->children)
			recurse(recurse, child);
	};
	advance(advance, root);
	// A track claims its target's clock before the first simulation tick of the clip.
	ComponentAnimator::Step(root);
	std::vector<std::pair<std::string, float4x4>> spawns;
	auto spawn = [&](GameObject* node, const Json& event)
	{
		std::string prefab = event.value("prefab", "");
		if (prefab.empty() || event.value("phase", "") != "time")
			return;
		if (event.contains("target"))
			node = Scripts::Find(root, event.at("target"));
		if (!node)
			return;
		ComponentTransform* t = node->GetComponent<ComponentTransform>(TRANSFORM);
		if (t)
			spawns.emplace_back(prefab, t->GetWorldMatrix());
	};
	auto visit = [&](auto& recurse, GameObject* node) -> void
	{
		if (!node || !node->active)
			return;
		if (ComponentParticleEmitter* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER); emitter && emitter->active)
			emitter->Simulate(float(WorldTime::Get().delta));
		if (ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR); animator && animator->active)
		{
			for (nlohmann::ordered_json& event : animator->events)
			{
				if (event.value("phase", "") == "time")
					Effect(node, event, audio);
				spawn(node, event);
			}
			if (!Scripts::Running())
				animator->events.clear();
		}
		if (ComponentDirector* director = node->GetComponent<ComponentDirector>(DIRECTOR); director && director->active)
		{
			for (nlohmann::ordered_json& event : director->events)
				spawn(node, event);
			if (!Scripts::Running())
				director->events.clear();
		}
		for (GameObject* child : node->children)
			recurse(recurse, child);
	};
	visit(visit, root);
	for (std::pair<std::string, float4x4>& idEntry : spawns)
	{
		std::string& id = idEntry.first;
		float4x4& world = idEntry.second;
		try
		{
			Scripts::SpawnEffect(id, world);
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Cannot spawn the prefab of an animation event: %s", e.what());
		}
	}
}
