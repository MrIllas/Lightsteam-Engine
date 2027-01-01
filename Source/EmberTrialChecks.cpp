#include "EmberTrialChecks.h"
#include "Component.h"
#include "EmberVault.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <stdexcept>

namespace Ember::TrialChecks
{
	namespace
	{
		using Vector = std::array<double, 3>;
		constexpr double defaultTolerance = .05;

		bool Matches(std::string_view name, std::string_view pattern)
		{
			const size_t star = pattern.find('*');
			if (star == pattern.npos)
				return name == pattern;
			const std::string_view start = pattern.substr(0, star), rest = pattern.substr(star + 1);
			if (!name.starts_with(start))
				return false;
			for (size_t i = start.size(); i <= name.size(); ++i)
			{
				if (Matches(name.substr(i), rest))
					return true;
			}
			return false;
		}

		const Json* FindComponent(const Json& object, int type)
		{
			for (const nlohmann::json& component : object.at("Components"))
			{
				if (component.at("Type") == type)
					return &component;
			}
			return nullptr;
		}

		int ComponentType(const std::string& name)
		{
			if (name == "transform")
				return TRANSFORM;
			if (name == "mesh")
				return MESH_RENDERER;
			if (name == "light")
				return LIGHT;
			if (name == "camera")
				return CAMERA;
			if (name == "script")
				return SCRIPT;
			if (name == "rigidbody")
				return RIGIDBODY;
			if (name == "collider")
				return COLLIDERS;
			throw std::runtime_error("Unknown component " + name + " in a check.");
		}

		Vector ReadVector(const Json& object, const char* key)
		{
			const nlohmann::json* transform = FindComponent(object, TRANSFORM);
			if (!transform)
				throw std::runtime_error(object.at("Name").get<std::string>() + " has no transform.");
			const nlohmann::json& value = transform->at(key);
			return {value.at(0), value.at(1), value.at(2)};
		}

		// Includes the position and scale of the parents. Practice tasks do not rotate parents.
		Vector WorldPosition(const Json& objects, const Json& object)
		{
			std::array<double, 3> position = ReadVector(object, "Position");
			std::string parent = object.value("Parent_UUID", "");
			for (int depth = 0; !parent.empty() && depth < 64; ++depth)
			{
				const nlohmann::json::const_iterator it = std::ranges::find_if(objects, [&](const Json& other)
				{
					return other.at("UUID") == parent;
				});
				if (it == objects.end() || !FindComponent(*it, TRANSFORM))
					break;
				const std::array<double, 3> offset = ReadVector(*it, "Position");
				const std::array<double, 3> scale = ReadVector(*it, "Scale");
				for (int axis = 0; axis < 3; ++axis)
				{
					position[axis] = offset[axis] + scale[axis] * position[axis];
				}
				parent = it->value("Parent_UUID", "");
			}
			return position;
		}

		std::string Text(const Vector& value)
		{
			return std::format("({:.2f}, {:.2f}, {:.2f})", value[0], value[1], value[2]);
		}

		// Compares a value with equals, min and max from the check.
		bool InRange(const Json& check, const Json& actual, double tolerance)
		{
			if (check.contains("equals"))
			{
				const nlohmann::json& expected = check.at("equals");
				if (!expected.is_number() || !actual.is_number())
					return expected == actual;
				if (std::abs(expected.get<double>() - actual.get<double>()) > tolerance)
					return false;
			}
			if ((check.contains("min") || check.contains("max")) && !actual.is_number())
				return false;
			if (check.contains("min") && actual.get<double>() < check.at("min").get<double>())
				return false;
			return !check.contains("max") || actual.get<double>() <= check.at("max").get<double>();
		}

		void Objects(const Json& check, const std::vector<Json>& found, Outcome& result)
		{
			result.passed = InRange(check, found.size(), 0);
			result.detail = std::format("{} found", found.size());
			if (!check.contains("component"))
				return;
			const std::string name = check.at("component").get<std::string>();
			const std::ptrdiff_t with = std::ranges::count_if(found, [&](const Json& object)
			{
				return FindComponent(object, ComponentType(name)) != nullptr;
			});
			result.passed = result.passed && size_t(with) == found.size();
			result.detail += std::format(", {} with {}", with, name);
		}

		void Spacing(const Json& check, const std::vector<Vector>& positions, Outcome& result)
		{
			const int axis = check.at("axis").get<std::string>()[0] - 'x';
			const double step = check.at("step"), tolerance = check.value("tolerance", defaultTolerance);
			std::vector<double> values;
			for (const std::array<double, 3>& position : positions)
			{
				values.push_back(position.at(axis));
			}
			std::ranges::sort(values);
			result.passed = values.size() > 1;
			for (size_t i = 1; i < values.size(); ++i)
			{
				const double gap = values[i] - values[i - 1];
				if (std::abs(gap - step) <= tolerance)
					continue;
				result.passed = false;
				result.detail = std::format("gap of {:.2f}", gap);
				return;
			}
			result.detail = std::format("{} evenly spaced", values.size());
		}

		void Placement(const Json& check, const Json& objects, const std::vector<Json>& found, Outcome& result)
		{
			const std::string type = check.at("type").get<std::string>();
			const double tolerance = check.value("tolerance", defaultTolerance);
			result.passed = !found.empty();
			result.detail = std::format("{} checked", found.size());
			for (const nlohmann::json& object : found)
			{
				const std::array<double, 3> value = type == "scale" ? ReadVector(object, "Scale") : WorldPosition(objects, object);
				bool valid = true;
				if (type == "radius")
				{
					valid = std::abs(std::hypot(value[0], value[2]) - check.at("equals").get<double>()) <= tolerance;
				}
				else
				{
					// A null coordinate is not checked.
					const nlohmann::json& expected = check.at("equals");
					for (int axis = 0; axis < 3; ++axis)
					{
						if (!expected.at(axis).is_null())
							valid = valid && std::abs(expected.at(axis).get<double>() - value[axis]) <= tolerance;
					}
				}
				if (valid)
					continue;
				result.passed = false;
				result.detail = object.at("Name").get<std::string>() + " is " + Text(value);
				return;
			}
		}

		void Field(const Json& check, const std::vector<Json>& found, Outcome& result)
		{
			const std::string name = check.at("component").get<std::string>();
			const Json::json_pointer field(check.at("field").get<std::string>());
			result.passed = !found.empty();
			result.detail = std::format("{} checked", found.size());
			for (const nlohmann::json& object : found)
			{
				const nlohmann::json* component = FindComponent(object, ComponentType(name));
				if (component && component->contains(field) && InRange(check, component->at(field), check.value("tolerance", defaultTolerance)))
					continue;
				result.passed = false;
				result.detail = object.at("Name").get<std::string>() +
					(!component							  ? " has no " + name
							: !component->contains(field) ? " has no such setting"
														  : " has " + component->at(field).dump());
				return;
			}
		}

		void Script(const Json& check, const std::vector<Json>& found, Outcome& result)
		{
			result.passed = !found.empty();
			for (const nlohmann::json& object : found)
			{
				const nlohmann::json* component = FindComponent(object, SCRIPT);
				const bool attached = component && !component->at("Entries").empty();
				result.passed = result.passed && attached;
				result.detail = attached ? component->at("Entries").front().value("className", "")
										 : object.at("Name").get<std::string>() + " has no script";
			}
			if (found.empty())
				result.detail = "No matching node";
		}

		void Unchanged(const std::string& pattern, const Evidence& evidence, Outcome& result)
		{
			const std::vector<nlohmann::json> before = Find(evidence.before, pattern);
			result.passed = !before.empty();
			result.detail = std::format("{} compared", before.size());
			for (const nlohmann::json& object : before)
			{
				const nlohmann::json::const_iterator it = std::ranges::find_if(evidence.after, [&](const Json& other)
				{
					return other.at("UUID") == object.at("UUID");
				});
				if (it != evidence.after.end() && *it == object)
					continue;
				result.passed = false;
				result.detail = object.at("Name").get<std::string>() + (it == evidence.after.end() ? " was removed" : " was changed");
				return;
			}
		}

		void Contains(const Json& check, const std::string& text, Outcome& result)
		{
			const std::string lower = LowerCase(text);
			result.passed = true;
			result.detail = "Checked";
			for (const nlohmann::json& expected : check.value("contains", Json::array()))
			{
				if (lower.contains(LowerCase(expected.get<std::string>())))
					continue;
				result.passed = false;
				result.detail = "Missing " + expected.dump();
			}
			for (const nlohmann::json& excluded : check.value("excludes", Json::array()))
			{
				if (!lower.contains(LowerCase(excluded.get<std::string>())))
					continue;
				result.passed = false;
				result.detail = "Unexpected " + excluded.dump();
			}
		}

		void File(const Json& check, const Evidence& evidence, Outcome& result)
		{
			const std::string text = evidence.read(check.at("path").get<std::string>());
			Contains(check, text, result);
			if (!check.contains("field"))
				return;
			const nlohmann::json data = Json::parse(text);
			const Json::json_pointer field(check.at("field").get<std::string>());
			if (!data.contains(field))
			{
				result.passed = false;
				result.detail = "Missing " + field.to_string();
				return;
			}
			const nlohmann::json& value = data.at(field);
			const Json actual = check.value("count", false) ? Json(value.size()) : value;
			result.passed = result.passed && InRange(check, actual, check.value("tolerance", defaultTolerance));
			result.detail = field.to_string() + " is " + actual.dump().substr(0, 80);
		}

		std::string Describe(const Json& object)
		{
			std::string text = object.at("Name").get<std::string>();
			if (FindComponent(object, TRANSFORM))
				text += " (Transform) local position " + Text(ReadVector(object, "Position"));
			else
				text += " (no Transform)";
			for (const nlohmann::json& component : object.at("Components"))
			{
				const int type = component.at("Type");
				if (type != TRANSFORM)
					text += std::string(", ") + ComponentTypeToString(CO_TYPE(type));
			}
			return text;
		}
	}

	bool NeedsEditor(const Json& check)
	{
		return check.at("type") == "compiles" || check.at("type") == "play";
	}

	std::string Name(const Json& check)
	{
		return check.value("name", check.at("type").get<std::string>());
	}

	std::vector<Json> Find(const Json& objects, const std::string& pattern)
	{
		std::vector<Json> result;
		for (const nlohmann::json& object : objects)
		{
			// The scene root has no parent and is never a match.
			if (object.contains("Parent_UUID") && Matches(object.at("Name").get<std::string>(), pattern))
				result.push_back(object);
		}
		return result;
	}

	Outcome Evaluate(const Json& check, const Evidence& evidence)
	{
		Outcome result;
		result.name = Name(check);
		try
		{
			const std::string type = check.at("type").get<std::string>();
			const std::vector<nlohmann::json> found =
				check.contains("match") ? Find(evidence.after, check.at("match").get<std::string>()) : std::vector<Json>{};
			if (type == "nodes" || type == "objects")
				Objects(check, found, result);
			else if (type == "spacing")
			{
				std::vector<Vector> positions;
				for (const nlohmann::json& object : found)
				{
					positions.push_back(WorldPosition(evidence.after, object));
				}
				Spacing(check, positions, result);
			}
			else if (type == "position" || type == "scale" || type == "radius")
				Placement(check, evidence.after, found, result);
			else if (type == "field")
				Field(check, found, result);
			else if (type == "script")
				Script(check, found, result);
			else if (type == "unchanged")
				Unchanged(check.at("match").get<std::string>(), evidence, result);
			else if (type == "answer")
				Contains(check, evidence.answer, result);
			else if (type == "file")
				File(check, evidence, result);
			else
				throw std::runtime_error("Unknown check " + type + ".");
		}
		catch (const std::exception& e)
		{
			result.passed = false;
			result.detail = e.what();
		}
		return result;
	}

	std::string DescribeChanges(const Json& before, const Json& after, size_t limit)
	{
		std::map<std::string, const Json*> old;
		for (const nlohmann::json& object : before)
		{
			old[object.at("UUID").get<std::string>()] = &object;
		}
		std::string text;
		size_t hidden = 0;
		auto add = [&](const std::string& line)
		{
			if (text.size() + line.size() > limit)
				++hidden;
			else
				text += line + "\n";
		};
		for (const nlohmann::json& object : after)
		{
			const std::map<std::string, const nlohmann::json*>::iterator it = old.find(object.at("UUID").get<std::string>());
			if (it == old.end())
				add("Created " + Describe(object));
			else
			{
				if (*it->second != object)
					add("Changed " + Describe(*it->second) + " -> " + Describe(object));
				old.erase(it);
			}
		}
		for (const std::pair<const std::string, const nlohmann::json*>& idEntry : old)
		{
			const nlohmann::json* const& object = idEntry.second;
			add("Removed " + Describe(*object));
		}
		if (hidden)
			text += std::format("{} more changes\n", hidden);
		return text.empty() ? "No scene changes\n" : text;
	}

	std::vector<std::string> RemainingFailures(const std::vector<Step>& steps)
	{
		bool compilation = false, play = false;
		for (const Ember::Step& step : steps)
		{
			const bool compiles = step.action == "compile" || step.action == "publish_scripts" || step.action == "save_code";
			if (step.compilationFailed)
				compilation = true;
			else if (compiles && step.state == Step::Done && step.action != "save_code")
				compilation = false;
			if (!step.ChecksGameplay())
				continue;
			if (step.checkFailed)
				play = true;
			else if (step.state == Step::Done)
				play = false;
		}
		std::vector<std::string> result;
		if (compilation)
			result.push_back("The scripts did not compile.");
		if (play)
			result.push_back("The last Play check failed.");
		return result;
	}
}
