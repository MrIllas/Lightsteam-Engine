#include "EmberHarness.h"
#include "Tools/NlohmannUtilities.h"
#include "EmberGuidance.h"
#include <algorithm>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		constexpr size_t guideLimit = 12000, ruleLimit = 4000, reviewLimit = 1000;
		constexpr size_t adviceCount = 12, matchLimit = 120, adviceLimit = 400;
		constexpr int smallestResult = 2048, largestResult = 32768, largestShare = 80;

		std::string ReadText(const Json& value, const std::string& name, size_t limit)
		{
			if (!value.is_string())
				throw std::runtime_error(name + " must be text.");
			std::string text = value.get<std::string>();
			if (text.size() > limit)
				throw std::runtime_error(name + " is longer than " + std::to_string(limit) + " bytes.");
			if (SensitiveText(text))
				throw std::runtime_error(name + " may contain a secret.");
			return text;
		}

		int ReadNumber(const Json& value, const std::string& name, int smallest, int largest)
		{
			if (!value.is_number_integer() || value < smallest || value > largest)
			{
				throw std::runtime_error(
					name + " must be a whole number from " + std::to_string(smallest) + " to " + std::to_string(largest) + ".");
			}
			return value.get<int>();
		}

		std::vector<ErrorAdvice> ReadAdvice(const Json& value)
		{
			if (!value.is_array() || value.size() > adviceCount)
			{
				throw std::runtime_error("advice must be a list of up to " + std::to_string(adviceCount) + " entries.");
			}
			std::vector<ErrorAdvice> result;
			for (const nlohmann::json& entry : value)
			{
				if (!entry.is_object() || entry.size() != 2 || !entry.contains("match") || !entry.contains("advice"))
				{
					throw std::runtime_error("Each advice entry needs match and advice.");
				}
				ErrorAdvice item{ReadText(entry.at("match"), "match", matchLimit), ReadText(entry.at("advice"), "advice", adviceLimit)};
				if (item.match.size() < 4 || item.advice.empty())
					throw std::runtime_error("Advice needs a match of at least 4 bytes and some text.");
				result.push_back(std::move(item));
			}
			return result;
		}

		Json SaveAdvice(const std::vector<ErrorAdvice>& advice)
		{
			Json result = Json::array();
			for (const Ember::ErrorAdvice& item : advice)
			{
				result.push_back({{"match", item.match}, {"advice", item.advice}});
			}
			return result;
		}

		std::string Describe(const std::vector<ErrorAdvice>& advice)
		{
			std::string text;
			for (const Ember::ErrorAdvice& item : advice)
			{
				text += "\"" + item.match + "\": " + item.advice + "\n";
			}
			return text;
		}

		std::string Describe(const ToolGroups& groups)
		{
			std::string text;
			for (const std::string& group : groups)
			{
				if (!text.empty())
					text += ", ";
				text += group;
			}
			return text;
		}
	}

	std::string Harness::Advise(std::string_view error) const
	{
		std::string text;
		for (const Ember::ErrorAdvice& item : advice)
		{
			if (error.contains(item.match))
				text += "\n" + item.advice;
		}
		return text;
	}

	std::vector<HarnessChange> CompareHarness(const Harness& before, const Harness& after)
	{
		std::vector<HarnessChange> result;
		auto compare = [&](const char* part, std::string old, std::string next)
		{
			if (old != next)
				result.push_back({part, std::move(old), std::move(next)});
		};
		compare("Engine guide", EngineGuide(before), EngineGuide(after));
		compare("Project guide", ProjectGuide(before), ProjectGuide(after));
		compare("Work guide", before.workGuide.empty() ? DefaultWorkGuide() : before.workGuide,
			after.workGuide.empty() ? DefaultWorkGuide() : after.workGuide);
		compare("Extra rules", before.rules, after.rules);
		compare("Tools loaded first", Describe(before.toolGroups), Describe(after.toolGroups));
		compare("Project overview", before.overview ? "On" : "Off", after.overview ? "On" : "Off");
		compare("Error advice", Describe(before.advice), Describe(after.advice));
		compare("Final self-check", before.review, after.review);
		compare("Longest editor result (bytes)", std::to_string(before.resultBytes), std::to_string(after.resultBytes));
		compare("Documentation share (%)", std::to_string(before.referenceShare), std::to_string(after.referenceShare));
		return result;
	}

	Json SaveHarness(const Harness& harness)
	{
		const Harness normal;
		Json data = Json::object();
		if (!harness.engineGuide.empty())
			data["engineGuide"] = harness.engineGuide;
		if (!harness.projectGuide.empty())
			data["projectGuide"] = harness.projectGuide;
		if (!harness.workGuide.empty())
			data["workGuide"] = harness.workGuide;
		if (!harness.rules.empty())
			data["rules"] = harness.rules;
		if (!harness.toolGroups.empty())
			data["toolGroups"] = harness.toolGroups;
		if (harness.overview)
			data["overview"] = true;
		if (!harness.advice.empty())
			data["advice"] = SaveAdvice(harness.advice);
		if (!harness.review.empty())
			data["review"] = harness.review;
		if (harness.resultBytes != normal.resultBytes)
			data["resultBytes"] = harness.resultBytes;
		if (harness.referenceShare != normal.referenceShare)
			data["referenceShare"] = harness.referenceShare;
		return data;
	}

	Harness ReadHarness(const Json& data)
	{
		if (!data.is_object())
			throw std::runtime_error("A harness must be an object.");
		Harness result;
		for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : data.items())
		{
			const std::string& name = nameEntry.key();
			const nlohmann::json& value = nameEntry.value();
			if (name == "engineGuide")
				result.engineGuide = ReadText(value, name, guideLimit);
			else if (name == "projectGuide")
				result.projectGuide = ReadText(value, name, guideLimit);
			else if (name == "workGuide")
				result.workGuide = ReadText(value, name, guideLimit);
			else if (name == "rules")
				result.rules = ReadText(value, name, ruleLimit);
			else if (name == "review")
				result.review = ReadText(value, name, reviewLimit);
			else if (name == "advice")
				result.advice = ReadAdvice(value);
			else if (name == "resultBytes")
				result.resultBytes = ReadNumber(value, name, smallestResult, largestResult);
			else if (name == "referenceShare")
				result.referenceShare = ReadNumber(value, name, 0, largestShare);
			else if (name == "toolGroups")
			{
				if (!value.is_array())
					throw std::runtime_error("toolGroups must be a list.");
				// Saved groups drop unknown names, so a shorter result means one was invalid.
				result.toolGroups = SavedToolGroups(value);
				if (result.toolGroups.size() != value.size())
					throw std::runtime_error("toolGroups contains an unknown or repeated group.");
			}
			else if (name == "overview")
			{
				if (!value.is_boolean())
					throw std::runtime_error("overview must be true or false.");
				result.overview = value.get<bool>();
			}
			else
				throw std::runtime_error("Unknown harness setting " + name.substr(0, 40) + ".");
		}
		return result;
	}

	Json HarnessSchema()
	{
		auto text = [](const char* description, size_t limit)
		{
			return Json{{"type", "string"}, {"maxLength", limit}, {"description", description}};
		};
		Json groups = DiscoveryTool({}, true).parameters.at("properties").at("groups").at("items");
		Json properties = {{"engineGuide", text("Replaces the C# and engine guide.", guideLimit)},
			{"projectGuide", text("Replaces the guide on project conventions.", guideLimit)},
			{"workGuide", text("Replaces the guide on planning, tools and reporting. Safety rules are always added after it.", guideLimit)},
			{"rules", text("Extra rules added after the guides.", ruleLimit)},
			{"toolGroups",
				{{"type", "array"}, {"items", groups},
					{"description", "Tools selected before the first request, so the model need not discover them."}}},
			{"overview", {{"type", "boolean"}, {"description", "Describes the scene and assets in the first request."}}},
			{"advice",
				{{"type", "array"}, {"maxItems", adviceCount},
					{"description", "Advice added to editor errors containing the exact match text."},
					{"items",
						{{"type", "object"}, {"properties", {{"match", text("", matchLimit)}, {"advice", text("", adviceLimit)}}},
							{"required", {"match", "advice"}}, {"additionalProperties", false}}}}},
			{"review", text("Instruction for one self-check before finishing editor work.", reviewLimit)},
			{"resultBytes",
				{{"type", "integer"}, {"minimum", smallestResult}, {"maximum", largestResult}, {"description", "Longest editor result."}}},
			{"referenceShare",
				{{"type", "integer"}, {"minimum", 0}, {"maximum", largestShare},
					{"description", "Percentage of free context offered to documentation."}}}};
		return {{"type", "object"}, {"properties", properties}, {"additionalProperties", false}};
	}
}
