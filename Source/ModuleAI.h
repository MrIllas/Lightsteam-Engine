#pragma once
#include "BackgroundJobManager.h"
#include "Module.h"
#include "Ember.h"
#include "EmberActivity.h"
#include "EmberSkills.h"
#include "EmberCapacity.h"
#include "EmberWindows.h"
#include "EmberApprovals.h"
#include "EmberPricing.h"
#include "EmberUsage.h"
#include "EmberHarness.h"
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <stop_token>

class ModuleAI;

namespace Ember
{
	inline constexpr auto cancelled = "Request cancelled.";
	// Called on the editor thread with sanitized diagnostics only.
	void ReportFailure(const char* action, const std::string& reason, const char* provider = nullptr,
		std::string_view model = {}, LOG_TYPE level = LOG_TYPE::ERRO);

	struct RequestActivity
	{
		using Clock = std::chrono::steady_clock;
		RequestPhase phase = RequestPhase::Preparing;
		Clock::time_point started = Clock::now();
		Clock::time_point lastUpdate = started;
		bool retry = false;

		bool Quiet(Clock::time_point now) const;
		std::string Label(Clock::time_point now) const;
	};

	// Hold a Job while interested in the result. Dropping it never blocks the editor.
	class Operation
	{
	public:
		void Cancel() { stop.request_stop(); }
		Request TakeRequest() { return std::move(original); } // Editor thread, after done().
		bool Done() const { return complete.load(); }
		std::string TakeText();
		RequestActivity GetActivity() const;
		ActivityTimes Times() const;
		const Result& GetResult() const; // Read after done().
		bool Charged() const { return remote; } // Sent to a paid provider, so it can cost money.

	private:
		friend class ::ModuleAI;
		std::stop_source stop;
		std::atomic_bool complete = false;
		bool remote = false; // Set before the worker starts.
		void SetPhase(RequestPhase phase);
		mutable std::mutex mutex;
		RequestActivity activity;
		ActivityClock timer;
		std::string pending;
		Result response;
		Request original;
	};

	using Job = std::shared_ptr<Operation>;
}

// Editor thread only. Workers receive snapshots, never scene or UI pointers.
class ModuleAI final : public Module
{
public:
	explicit ModuleAI(Application* app, std::filesystem::path preferences = {});
	~ModuleAI() override;
	bool Init() override;
	UpdateStatus Update() override;
	bool CleanUp() override;

	Ember::Skills skills;
	Ember::WorkerCapacity workerCapacity;
	std::shared_ptr<void> TryWorkerSlot();
	Ember::Profile WorkerProfile(std::string_view role) const;
	bool IsEnabled() const { return settings.enabled; }
	Ember::Permissions GetPermissions() const { return settings.permissions; }
	std::string SetPermissions(Ember::Permissions value);
	const Ember::Approvals& GetApprovals() const { return settings.approvals; }
	std::string SetApprovals(Ember::Approvals value);
	Ember::Verbosity GetVerbosity() const { return settings.verbosity; }
	std::string SetVerbosity(Ember::Verbosity value);
	bool AutomaticCompilation() const { return settings.automaticCompilation; }
	std::string SetAutomaticCompilation(bool value);
	bool AutoTesting() const { return settings.autoTesting; }
	std::string SetAutoTesting(bool value);
	int CorrectionLimit() const { return settings.correctionLimit; }
	std::string SetCorrectionLimit(int value);
	int WebLimit() const { return settings.webLimit; }
	std::string SetWebLimit(int value);
	int RequestLimit() const { return settings.requestLimit; } // 0 is unlimited
	bool RequestsLeft(int used) const { return !settings.requestLimit || used < settings.requestLimit; }
	std::string SetRequestLimit(int value);
	const Ember::ImageOptions& GetImages() const { return settings.images; }
	std::string SetImages(Ember::ImageOptions options);
	const std::vector<Ember::Profile>& Profiles() const { return settings.profiles; }
	const Ember::Profile* Active() const;
	const std::string& Warning() const { return status; }
	// The tuning of the active model, or the defaults.
	const Ember::Harness& GetHarness() const;
	const Ember::Harness* FindHarness(const Ember::Profile& profile) const;
	// Applies to every profile with the same provider and model. Null removes the tuning.
	std::string SetHarness(const Ember::Profile& profile, const Ember::Harness* harness);
	const std::filesystem::path& Preferences() const { return directory; }
	std::string Enable(bool value);
	std::string Select(const std::string& id);
	std::string Save(Ember::Profile& draft, const std::string& newKey, bool clearKey, bool activate = false);
	void RejectEffort(const Ember::Request& request);
	void RememberModels(const Ember::Profile& source, std::shared_ptr<const Ember::Models> models);
	std::string Remove(const std::string& id);
	// Records the usage of later requests in this file.
	void OpenUsage(const std::filesystem::path& file);
	const Ember::UsageLog& GetUsage() const { return usage; }
	void AddUsage(const Ember::ModelUsage& amounts); // Spent by another process for this project.
	const std::string& UsageError() const { return usageError; }
	std::shared_ptr<const Ember::PriceList> Prices(Ember::Provider provider) const { return catalog.Find(provider); }

	void CancelChatGPT(const std::string& account);
	Ember::Job SignInClaude(const Ember::Profile& draft);
	Ember::Job Test(const Ember::Profile& draft, const std::string& newKey = {}, bool clearKey = false);
	Ember::Job Discover(const Ember::Profile& profile);
	Ember::Job FetchPlanUsage(const Ember::Profile& profile);
	Ember::Job Generate(Ember::Request request);
	Ember::Job Generate(Ember::Request request, const Ember::Profile& profile);

private:
	enum class Task
	{
		Generation,
		ConnectionTest,
		ClaudeLogin,
		PlanUsage,
		Discovery
	};
	struct Settings
	{
		bool enabled = false;
		std::string active;
		std::vector<Ember::Profile> profiles;
		Ember::Permissions permissions = Ember::Access::defaults;
		Ember::ImageOptions images;
		bool automaticCompilation = false;
		bool autoTesting = false;
		int requestLimit = 100, correctionLimit = 3, webLimit = 10;
		Ember::Approvals approvals;
		Ember::Verbosity verbosity = Ember::Verbosity::Compact;
	} settings;
	enum class Pool
	{
		Leader,
		Subagents,
		Services
	};
	struct Worker
	{
		const char* action;
		Ember::Provider provider;
		std::string model;
		Ember::Job job;
		BackgroundJob<void> work;
		std::string chatGPTAccount;
		Pool pool;
	};
	Ember::PriceCatalog catalog; // Outlives the workers that read it.
	std::vector<Worker> workers;
	std::filesystem::path directory;
	std::string status, revision;
	Ember::UsageLog usage;
	std::string usageError;
	std::map<std::string, Ember::Harness> harnesses;
	void LoadHarnesses();
	const Ember::Profile* Find(const std::string& id) const;
	std::string Commit(Settings next, const Ember::Profile* changed = nullptr,
		const std::string& newKey = {}, bool clearKey = false);
	void RecordUsage(const Worker& worker);
	void Finish(const Worker& worker);
	bool Available(Pool pool) const;
	Ember::Job Start(Task task, const Ember::Profile* profile, const std::string& newKey,
		bool clearKey, std::optional<Ember::Request> request);
};
