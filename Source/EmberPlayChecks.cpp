#include "EmberPlayChecks.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GameTime.h"
#include <cmath>

namespace Ember
{
	namespace
	{
		using Scripts::Json;

		std::optional<float3> WorldPosition(GameObject* object)
		{
			if (!object) return {};
			auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
			if (!transform) return {};
			auto position = transform->GetWorldMatrix().Transposed().TransformPos(float3::zero);
			if (!position.IsFinite()) return {};
			return position;
		}

		bool ActiveInHierarchy(GameObject* object)
		{
			for (auto* node = object; node; node = node->parent)
			{
				if (!node->active) return false;
			}
			return true;
		}

		Json Measure(GameObject* object, const std::string& property, const std::optional<float3>& start)
		{
			if (property == "exists") return object != nullptr;
			if (!object) return nullptr;
			if (property == "active") return ActiveInHierarchy(object);

			auto position = WorldPosition(object);
			if (!position) return nullptr;
			if (property.starts_with('d'))
			{
				if (!start) return nullptr;
				*position -= *start;
				if (!position->IsFinite()) return nullptr;
				if (property == "distance") return std::hypot(double(position->x), double(position->y), double(position->z));
			}
			if (property == "x" || property == "dx") return position->x;
			if (property == "y" || property == "dy") return position->y;
			if (property == "z" || property == "dz") return position->z;
			return nullptr;
		}

		bool Matches(const Json& check, const Json& actual)
		{
			if (check.contains("expected")) return actual == check.at("expected");
			if (check.contains("min") && actual < check.at("min")) return false;
			if (check.contains("max") && actual > check.at("max")) return false;
			return true;
		}
	}

	PlayChecks::PlayChecks(GameObject* root, const Scripts::Json& checks) :
		checks(checks), firstFrame(int(GameTime::GetFrameCount()))
	{
		for (const auto& check : checks)
		{
			auto* object = Scripts::Find(root, check.at("object").get<std::string>());
			positions.push_back(WorldPosition(object));
		}
	}

	Scripts::Json PlayChecks::Evaluate(GameObject* root) const
	{
		const auto errors = Scripts::ErrorCount();
		bool failed = errors != 0;
		bool incomplete = false;
		auto results = checks;
		for (size_t i = 0; i < results.size(); ++i)
		{
			auto& check = results[i];
			auto* object = Scripts::Find(root, check.at("object").get<std::string>());
			if (object && !object->name.empty() && object->name.size() <= 128) check["name"] = object->name;
			const auto actual = Measure(object, check.at("property").get<std::string>(), positions[i]);
			check["actual"] = actual;
			if (actual.is_null())
			{
				incomplete = true;
				check["status"] = "unverified";
				check["reason"] = object ? "Missing transform or starting position" : "Object UUID not found";
			}
			else if (Matches(check, actual)) check["status"] = "passed";
			else
			{
				failed = true;
				check["status"] = "failed";
			}
		}
		const char* status = "passed";
		if (failed) status = "failed";
		else if (incomplete) status = "unverified";
		return {{"status", status}, {"fromFrame", firstFrame}, {"frame", int(GameTime::GetFrameCount())},
			{"scriptErrors", errors}, {"checks", std::move(results)}};
	}
}
