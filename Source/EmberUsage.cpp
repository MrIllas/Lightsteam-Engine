#include "EmberUsage.h"
#include "Tools/NlohmannUtilities.h"
#include "GameConfig.h"
#include <ctime>
#include <format>
#include <sstream>

using Json = nlohmann::json;

namespace
{
	Ember::Day ReadDay(const std::string& text)
	{
		std::istringstream stream(text);
		Ember::Day day;
		if (!(stream >> std::chrono::parse("%F", day)))
		{
			throw std::runtime_error("Invalid usage date.");
		}
		return day;
	}
}

namespace Ember
{
	Json SaveUsage(const Usage& usage)
	{
		Json data = {{"input", usage.input}, {"output", usage.output}, {"cached", usage.cached}, {"reasoning", usage.reasoning},
			{"total", usage.total}, {"requests", usage.requests}, {"unreported", usage.unreported}, {"unpriced", usage.unpriced}};
		if (usage.cost)
		{
			data["cost"] = *usage.cost;
		}
		return data;
	}

	Usage ReadUsage(const Json& data)
	{
		Usage usage;
		data.at("input").get_to(usage.input);
		data.at("output").get_to(usage.output);
		data.at("cached").get_to(usage.cached);
		data.at("reasoning").get_to(usage.reasoning);
		data.at("total").get_to(usage.total);
		data.at("requests").get_to(usage.requests);
		data.at("unreported").get_to(usage.unreported);
		data.at("unpriced").get_to(usage.unpriced);
		if (data.contains("cost"))
		{
			usage.cost = data.at("cost").get<double>();
		}
		return usage;
	}

	void Usage::Add(const Usage& other)
	{
		input += other.input;
		output += other.output;
		cached += other.cached;
		reasoning += other.reasoning;
		total += other.total;
		requests += other.requests;
		unreported += other.unreported;
		unpriced += other.unpriced;
		if (other.cost)
		{
			cost = cost.value_or(0) + *other.cost;
		}
	}

	Usage MeasureRequest(const Result& result, bool paid)
	{
		const ResponseUsage& reported = result.usage;
		Usage usage;
		usage.input = reported.input.value_or(0);
		usage.output = reported.output.value_or(0);
		usage.cached = reported.cached.value_or(0);
		usage.reasoning = reported.reasoning.value_or(0);
		usage.total = reported.Total().value_or(usage.input + usage.output);
		usage.requests = 1;
		usage.unreported = reported.Total() ? 0 : 1;
		if (paid)
		{
			usage.cost = result.cost;
			usage.unpriced = result.cost ? 0 : 1;
		}
		return usage;
	}

	Day Today()
	{
		const std::time_t now = std::time(nullptr);
		std::tm local{};
		localtime_s(&local, &now);
		return std::chrono::year(local.tm_year + 1900) / (local.tm_mon + 1) / local.tm_mday;
	}

	void UsageLog::Open(const std::filesystem::path& path)
	{
		file = path;
		days.clear();
		Load();
	}

	void UsageLog::Record(Day day, const UsageKey& key, const Usage& usage)
	{
		Load();
		days[day][key].Add(usage);
		Save();
	}

	void UsageLog::Load()
	{
		if (!std::filesystem::exists(file))
		{
			return;
		}
		const Json data = Json::parse(GameFiles::Read(file));
		if (data.at("format") != 1)
		{
			throw std::runtime_error("Unknown usage format.");
		}
		std::map<Day, ModelUsage> loaded;
		for (const NlohmannUtilities::Item<const nlohmann::json>& dateEntry : data.at("days").items())
		{
			const std::string& date = dateEntry.key();
			const nlohmann::json& providers = dateEntry.value();
			ModelUsage& models = loaded[ReadDay(date)];
			for (const NlohmannUtilities::Item<const nlohmann::json>& providerEntry : providers.items())
			{
				const std::string& provider = providerEntry.key();
				const nlohmann::json& entries = providerEntry.value();
				for (const NlohmannUtilities::Item<const nlohmann::json>& modelEntry : entries.items())
				{
					const std::string& model = modelEntry.key();
					const nlohmann::json& usage = modelEntry.value();
					models[{provider, model}] = ReadUsage(usage);
				}
			}
		}
		days = std::move(loaded);
	}

	void UsageLog::Save() const
	{
		Json saved = Json::object();
		for (const std::pair<const Ember::Day, Ember::ModelUsage>& dayEntry : days)
		{
			const Ember::Day& day = dayEntry.first;
			const Ember::ModelUsage& models = dayEntry.second;
			Json& providers = saved[std::format("{:%F}", day)];
			for (const std::pair<const Ember::UsageKey, Ember::Usage>& keyEntry : models)
			{
				const Ember::UsageKey& key = keyEntry.first;
				const Ember::Usage& usage = keyEntry.second;
				providers[key.provider][key.model] = SaveUsage(usage);
			}
		}
		GameFiles::Replace(file, Json{{"format", 1}, {"days", std::move(saved)}}.dump(2));
	}
}

namespace Ember
{
	bool UsageLog::IsOpen() const
	{
		return !file.empty();
	}

	const std::map<Day, ModelUsage>& UsageLog::Days() const
	{
		return days;
	}
}
