#include "EmberPricing.h"
#include "EmberHttp.h"
#include "GameConfig.h"
#include <cmath>
#include <format>

namespace Ember
{
	using Json = nlohmann::json;

	namespace
	{
		constexpr std::time_t refreshInterval = 24 * 60 * 60;
		constexpr std::time_t retryInterval = 60 * 60;
		constexpr Provider pricedProviders[] = {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode};

		// Empty for local servers, which have no price.
		std::string CatalogId(Provider provider)
		{
			switch (provider)
			{
				case Provider::OpenAI:
					return "openai";
				case Provider::Anthropic:
					return "anthropic";
				case Provider::DeepSeek:
					return "deepseek";
				case Provider::OpenCode:
					return "opencode";
				default:
					return {};
			}
		}

		double ReadRate(const Json& cost, const char* key)
		{
			const double rate = cost.at(key).get<double>();
			if (!std::isfinite(rate) || rate < 0 || rate > 1000000)
			{
				throw std::runtime_error("Invalid model price.");
			}
			return rate;
		}

		Rates ReadRates(const Json& cost)
		{
			return {ReadRate(cost, "input"), ReadRate(cost, "output"), ReadRate(cost, "cacheRead"), ReadRate(cost, "cacheWrite")};
		}

		Json SaveRates(const Rates& rates)
		{
			return {{"input", rates.input}, {"output", rates.output}, {"cacheRead", rates.cacheRead}, {"cacheWrite", rates.cacheWrite}};
		}

		bool Within(std::time_t time, std::time_t interval)
		{
			const std::time_t age = std::time(nullptr) - time;
			return age >= 0 && age < interval;
		}
	}

	PriceList ReadPrices(const Json& models)
	{
		if (!models.is_array())
		{
			throw std::runtime_error("Expected a list of model prices.");
		}
		PriceList prices;
		for (const Json& model : models)
		{
			const nlohmann::json::const_iterator cost = model.find("cost");
			if (cost == model.end() || cost->is_null())
			{
				continue;
			}
			ModelPrice price{ReadRates(*cost)};
			if (cost->contains("tiers"))
			{
				for (const Json& tier : cost->at("tiers"))
				{
					price.above[tier.at("inputTokensAbove").get<uint64_t>()] = ReadRates(tier);
				}
			}
			prices[model.at("id").get<std::string>()] = std::move(price);
		}
		return prices;
	}

	Json SavePrices(const PriceList& prices)
	{
		Json models = Json::array();
		for (const std::pair<const std::string, Ember::ModelPrice>& idEntry : prices)
		{
			const std::string& id = idEntry.first;
			const Ember::ModelPrice& price = idEntry.second;
			Json cost = SaveRates(price.base);
			for (const std::pair<const uint64_t, Ember::Rates>& tokensEntry : price.above)
			{
				const uint64_t& tokens = tokensEntry.first;
				const Ember::Rates& rates = tokensEntry.second;
				Json tier = SaveRates(rates);
				tier["inputTokensAbove"] = tokens;
				cost["tiers"].push_back(std::move(tier));
			}
			models.push_back({{"id", id}, {"cost", std::move(cost)}});
		}
		return models;
	}

	std::optional<double> RequestCost(const ModelPrice& price, const ResponseUsage& usage)
	{
		const uint64_t cached = usage.cached.value_or(0);
		const uint64_t written = usage.cacheWrite.value_or(0);
		if (!usage.input || !usage.output || cached > *usage.input || written > *usage.input - cached)
		{
			return std::nullopt;
		}

		Rates rates = price.base;
		for (const std::pair<const uint64_t, Ember::Rates>& tokensEntry : price.above)
		{
			const uint64_t& tokens = tokensEntry.first;
			const Ember::Rates& tier = tokensEntry.second;
			if (*usage.input > tokens)
			{
				rates = tier;
			}
		}
		const uint64_t uncached = *usage.input - cached - written;
		return (uncached * rates.input + cached * rates.cacheRead + written * rates.cacheWrite + *usage.output * rates.output) / 1000000;
	}

	std::string FormatCost(double cost)
	{
		return cost >= 1 ? std::format("${:.2f}", cost) : std::format("${:.4f}", cost);
	}

	std::string FormatRate(double rate)
	{
		std::string text = std::format("${:.3f}", rate);
		if (text.ends_with('0'))
		{
			text.pop_back();
		}
		return text;
	}

	std::string PriceDetails(const ModelPrice& price)
	{
		std::string text = "\nUSD per million tokens\n  Input  " + FormatRate(price.base.input) + "\n  Cached input  " +
			FormatRate(price.base.cacheRead) + "\n  Output  " + FormatRate(price.base.output);
		for (const std::pair<const uint64_t, Ember::Rates>& tokensEntry : price.above)
		{
			const uint64_t& tokens = tokensEntry.first;
			const Ember::Rates& rates = tokensEntry.second;
			text += std::format("\nAbove {} input tokens  {}/{}", tokens, FormatRate(rates.input), FormatRate(rates.output));
		}
		return text;
	}

	PriceCatalog::~PriceCatalog()
	{
		Stop();
		// Downloads use the members, so they must end before any member is destroyed.
		for (std::pair<const Ember::Provider, Ember::PriceCatalog::Source>& providerEntry : sources)
		{
			Ember::PriceCatalog::Source& source = providerEntry.second;
			source.download.Reset();
		}
	}

	void PriceCatalog::Open(const std::filesystem::path& path)
	{
		std::lock_guard lock(mutex);
		file = path;
		if (!std::filesystem::exists(file))
		{
			return;
		}
		try
		{
			const Json saved = Json::parse(GameFiles::Read(file));
			for (const Provider provider : pricedProviders)
			{
				const nlohmann::json::const_iterator entry = saved.find(CatalogId(provider));
				if (entry == saved.end())
				{
					continue;
				}
				std::shared_ptr<Ember::PriceList> prices = std::make_shared<PriceList>(ReadPrices(entry->at("models")));
				Source& source = sources[provider];
				source.fetched = entry->at("fetched").get<std::time_t>();
				source.prices = std::move(prices);
			}
		}
		catch (const std::exception&)
		{
			// The file only holds a copy. The next refresh replaces it.
		}
	}

	void PriceCatalog::Refresh(Provider provider)
	{
		const std::string id = CatalogId(provider);
		if (id.empty())
		{
			return;
		}
		std::lock_guard lock(mutex);
		Source& source = sources[provider];
		if ((source.download.Valid() && !source.download.Ready()) || Within(source.fetched, refreshInterval) ||
			Within(source.attempted, retryInterval))
		{
			return;
		}
		source.attempted = std::time(nullptr);
		try
		{
			source.download = BackgroundJobManager::Instance().Start("Updating model prices", [this, provider, id](std::stop_token stop)
			{
				Download(provider, id, stop);
			});
		}
		catch (const BackgroundJobCancelled&)
		{
			source.attempted = 0;
		}
		catch (const std::system_error&)
		{
			// Prices are optional. Requests must continue without them.
		}
	}

	void PriceCatalog::Stop()
	{
		std::lock_guard lock(mutex);
		for (std::pair<const Ember::Provider, Ember::PriceCatalog::Source>& providerEntry : sources)
		{
			Ember::PriceCatalog::Source& source = providerEntry.second;
			source.download.Cancel();
		}
	}

	std::shared_ptr<const PriceList> PriceCatalog::Find(Provider provider) const
	{
		std::lock_guard lock(mutex);
		const std::map<Ember::Provider, Ember::PriceCatalog::Source>::const_iterator source = sources.find(provider);
		return source == sources.end() ? nullptr : source->second.prices;
	}

	void PriceCatalog::Download(Provider provider, const std::string& id, std::stop_token stop)
	{
		std::shared_ptr<const PriceList> prices;
		try
		{
			const std::string body = HttpDownload("pi.dev", "/api/models/providers/" + id + "?types=chat", stop);
			prices = std::make_shared<PriceList>(ReadPrices(Json::parse(body)));
		}
		catch (const std::exception&)
		{
			// Keep the last known prices. Refresh tries again after the retry interval.
		}

		std::lock_guard lock(mutex);
		if (stop.stop_requested())
		{
			sources.at(provider).attempted = 0;
			return;
		}
		if (!prices || prices->empty())
		{
			BackgroundJobManager::ReportFailure();
			return;
		}
		Store(provider, std::move(prices));
	}

	void PriceCatalog::Store(Provider provider, std::shared_ptr<const PriceList> prices)
	{
		Source& source = sources.at(provider);
		source.prices = std::move(prices);
		source.fetched = std::time(nullptr);
		try
		{
			Save();
		}
		catch (const std::exception&)
		{
			// The prices still apply to this session.
		}
	}

	void PriceCatalog::Save() const
	{
		Json data = Json::object();
		for (const std::pair<const Ember::Provider, Ember::PriceCatalog::Source>& providerEntry : sources)
		{
			const Ember::Provider& provider = providerEntry.first;
			const Ember::PriceCatalog::Source& source = providerEntry.second;
			if (source.prices)
			{
				data[CatalogId(provider)] = {{"fetched", source.fetched}, {"models", SavePrices(*source.prices)}};
			}
		}
		GameFiles::Replace(file, data.dump());
	}
}
