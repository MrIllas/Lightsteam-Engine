#include "EmberPlayChecks.h"
#include "ComponentTransform.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "GameObject.h"
#include "ComponentUI.h"
#include "GameTime.h"
#include <cmath>

namespace Ember
{
	namespace
	{
		using Scripts::Json;

		std::optional<float3> WorldPosition(GameObject* object)
		{
			if (!object)
				return {};
			ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
			if (!transform)
				return {};
			float3 position = transform->GetWorldMatrix().Transposed().TransformPos(float3::zero);
			if (!position.IsFinite())
				return {};
			return position;
		}

		bool ActiveInHierarchy(GameObject* object)
		{
			for (GameObject* node = object; node; node = node->parent)
			{
				if (!node->active)
					return false;
			}
			return true;
		}

		Json Measure(GameObject* object, const std::string& property, const std::optional<float3>& start, const Json& audio)
		{
			if (property == "exists")
				return object != nullptr;
			if (!object)
				return nullptr;
			if (property == "active")
				return ActiveInHierarchy(object);
			if (property.starts_with("animation"))
			{
				ComponentAnimator* animator = object->GetComponent<ComponentAnimator>(ANIMATOR);
				if (!animator || !animator->rig)
					return nullptr;
				if (property == "animationClip")
					return animator->current;
				if (property == "animationPlaying")
					return animator->playing && animator->active && ActiveInHierarchy(object);
				if (property == "animationTime")
					return animator->time;
				return nullptr;
			}
			if (property.starts_with("timeline"))
			{
				ComponentDirector* director = object->GetComponent<ComponentDirector>(DIRECTOR);
				if (!director)
					return nullptr;
				if (property == "timelinePlaying")
					return director->playing && director->active && ActiveInHierarchy(object);
				if (property == "timelineTime")
					return director->time;
				return nullptr;
			}
			if (property.starts_with("audio") || property == "musicPlaying")
			{
				if (!audio.contains("playing"))
					return nullptr;
				if (property == "audioPlayCount")
					return audio.at("ownerCounts").value(object->uuid, 0);
				for (const nlohmann::ordered_json& voice : audio.at("playing"))
				{
					if (property == "musicPlaying")
					{
						if (voice.at("id") == "Music" && !voice.at("paused").get<bool>())
							return true;
						continue;
					}
					if (voice.at("owner") != object->uuid)
						continue;
					if (property == "audioTime")
						return voice.at("time");
					if (property == "audioVolume")
						return voice.at("volume");
					if (!voice.at("paused").get<bool>())
						return true;
				}
				if (property == "audioPlaying" || property == "musicPlaying")
					return false;
				return nullptr;
			}
			if (property == "visible")
			{
				if (!ActiveInHierarchy(object))
					return false;
				for (GameObject* node = object; node; node = node->parent)
				{
					ComponentUI* rect = UI::Part(node, UI_RECTTRANSFORM, true);
					if (rect && (!rect->active || !rect->properties.value("visible", true)))
						return false;
					if (ComponentUI* group = UI::Part(node, UI_CANVASGROUP); group && group->properties.value("opacity", 1.f) <= 0)
						return false;
				}
				return UI::CanvasOf(object) != nullptr;
			}
			if (property == "checked" || property == "index" || property == "value")
			{
				for (CO_TYPE type : {UI_SLIDER, UI_PROGRESSBAR, UI_SCROLLBAR, UI_DROPDOWN, UI_TOGGLE})
				{
					ComponentUI* part = UI::Part(object, type, true);
					if (part && part->properties.contains(property))
						return part->properties.at(property);
				}
				return nullptr;
			}

			std::optional<float3> position = WorldPosition(object);
			if (!position)
				return nullptr;
			if (property.starts_with('d'))
			{
				if (!start)
					return nullptr;
				*position -= *start;
				if (!position->IsFinite())
					return nullptr;
				if (property == "distance")
					return std::hypot(double(position->x), double(position->y), double(position->z));
			}
			if (property == "x" || property == "dx")
				return position->x;
			if (property == "y" || property == "dy")
				return position->y;
			if (property == "z" || property == "dz")
				return position->z;
			return nullptr;
		}

		bool Matches(const Json& check, const Json& actual)
		{
			if (check.contains("expected"))
				return actual == check.at("expected");
			if (check.contains("min") && actual < check.at("min"))
				return false;
			if (check.contains("max") && actual > check.at("max"))
				return false;
			return true;
		}
	}

	PlayChecks::PlayChecks(GameObject* root, const Scripts::Json& checks) : checks(checks), firstFrame(int(GameTime::GetFrameCount()))
	{
		for (const nlohmann::ordered_json& check : checks)
		{
			GameObject* object = Scripts::Find(root, check.at("node").get<std::string>());
			positions.push_back(WorldPosition(object));
		}
	}

	Scripts::Json PlayChecks::Evaluate(GameObject* root, const Scripts::Json& audio) const
	{
		const size_t errors = Scripts::ErrorCount();
		bool failed = errors != 0;
		bool incomplete = false;
		nlohmann::ordered_json results = checks;
		for (size_t i = 0; i < results.size(); ++i)
		{
			nlohmann::ordered_json& check = results[i];
			GameObject* object = Scripts::Find(root, check.at("node").get<std::string>());
			if (object && !object->name.empty() && object->name.size() <= 128)
				check["name"] = object->name;
			const nlohmann::ordered_json actual = Measure(object, check.at("property").get<std::string>(), positions[i], audio);
			check["actual"] = actual;
			if (actual.is_null())
			{
				incomplete = true;
				check["status"] = "unverified";
				check["reason"] = object ? "Missing component, rig or starting position" : "Node UUID not found";
			}
			else if (Matches(check, actual))
				check["status"] = "passed";
			else
			{
				failed = true;
				check["status"] = "failed";
			}
		}
		const char* status = "passed";
		if (failed)
			status = "failed";
		else if (incomplete)
			status = "unverified";
		return {{"status", status}, {"fromFrame", firstFrame}, {"frame", int(GameTime::GetFrameCount())}, {"scriptErrors", errors},
			{"checks", std::move(results)}};
	}
}
