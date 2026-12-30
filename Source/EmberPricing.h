#pragma once
#include "BackgroundJobManager.h"
#include "Ember.h"
#include <ctime>
#include <filesystem>
#include <mutex>
#include <stop_token>

namespace Ember
{
	// USD per million tokens.
	struct Rates
	{
		double input = 0;
		double output = 0;
		double cacheRead = 0;
		double cacheWrite = 0;
	};

	struct ModelPrice
	{
		Rates base;
		// Some models charge more for the whole request above this many input tokens.
		std::map<uint64_t, Rates> above;
	};
	using PriceList = std::map<std::string, ModelPrice>; // By model ID.

	// Throws when the catalog is malformed. Models without a price are left out.
	PriceList ReadPrices(const nlohmann::json& models);
	nlohmann::json SavePrices(const PriceList& prices);

	// Empty when the provider did not report enough to price the request.
	std::optional<double> RequestCost(const ModelPrice& price, const ResponseUsage& usage);

	std::string FormatCost(double cost);
	std::string FormatRate(double rate);
	std::string PriceDetails(const ModelPrice& price);

	// Prices from pi.dev, downloaded in the background and kept for offline use. Safe to read from request workers.
	class PriceCatalog
	{
	public:
		~PriceCatalog();
		void Open(const std::filesystem::path& path);
		// Downloads the provider's prices unless they are recent. Only sends the provider's name.
		void Refresh(Provider provider);
		void Stop();
		// Null until prices for the provider are known.
		std::shared_ptr<const PriceList> Find(Provider provider) const;

	private:
		struct Source
		{
			std::shared_ptr<const PriceList> prices;
			std::time_t fetched = 0;
			std::time_t attempted = 0;
			BackgroundJob<void> download;
		};

		void Download(Provider provider, const std::string& id, std::stop_token stop);
		void Store(Provider provider, std::shared_ptr<const PriceList> prices);
		void Save() const;

		mutable std::mutex mutex;
		std::filesystem::path file;
		std::map<Provider, Source> sources;
	};
}
