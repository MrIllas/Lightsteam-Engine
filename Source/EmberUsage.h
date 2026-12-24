#pragma once
#include "Ember.h"
#include <chrono>
#include <filesystem>

namespace Ember
{
	// Tokens and estimated cost of one or more finished requests.
	struct Usage
	{
		uint64_t input = 0;
		uint64_t output = 0;
		uint64_t cached = 0; // Part of input.
		uint64_t reasoning = 0; // Part of output.
		uint64_t total = 0;
		uint64_t requests = 0;
		uint64_t unreported = 0; // Requests without complete token counts.
		uint64_t unpriced = 0; // Paid requests without a cost.
		std::optional<double> cost; // Estimated USD. Missing for local models.

		void Add(const Usage& other);
	};

	Usage MeasureRequest(const Result& result, bool paid);
	nlohmann::json SaveUsage(const Usage& usage);
	Usage ReadUsage(const nlohmann::json& data);

	using Day = std::chrono::sys_days; // A calendar day in local time.
	Day Today();

	struct UsageKey
	{
		std::string provider;
		std::string model;
		auto operator<=>(const UsageKey&) const = default;
	};
	using ModelUsage = std::map<UsageKey, Usage>;

	// Daily usage of one project, stored in its Vault.
	class UsageLog
	{
	public:
		// Throws when the file is malformed. The file is then never overwritten.
		void Open(const std::filesystem::path& path);
		bool IsOpen() const { return !file.empty(); }
		// Rereads the file first, because another editor can have the same project open.
		void Record(Day day, const UsageKey& key, const Usage& usage);
		const std::map<Day, ModelUsage>& Days() const { return days; }

	private:
		void Load();
		void Save() const;

		std::filesystem::path file;
		std::map<Day, ModelUsage> days;
	};
}
