#pragma once
#include "Ember.h"
#include "EmberWindows.h"
#include <functional>
#include <set>

namespace Ember
{
	using Json = nlohmann::json;
	struct Picture;
	struct SimulationPreview;
	struct Conversation;

	// Editor-authored diagnostics only. Never include argument values or exception text.
	struct EditorIssue : std::runtime_error
	{
		using std::runtime_error::runtime_error;
	};

	struct CompilerIssue : EditorIssue
	{
		using EditorIssue::EditorIssue;
	};

	struct Step
	{
		std::string action;
		Json args;
		Permissions needs = 0;
		std::string approval;
		std::string playFailure;
		std::string result;
		enum State
		{
			Pending,
			Waiting,
			Approved,
			Done,
			Failed,
			Skipped
		} state = Pending;
		std::optional<size_t> observed;
		std::string waitingFor;
		bool started = false;
		int actor = 0;
		std::string workerName;
		std::string importStage;
		std::string rule, protection, destination, reviewDetails, decision;
		bool allowTask = false, remember = false, invalidJson = false;
		uint64_t captureId = 0;
		std::optional<size_t> inputRevision;
		bool compilationFailed = false;
		std::string objective;
		std::vector<Step> operations;
		bool checkFailed = false;
		bool userWindow = false;
		bool vaultAsset = false;
		std::chrono::steady_clock::time_point activeSince;
		size_t resultBudget = 0; // Model-facing reads only. Editor callers can request the complete hierarchy.
		bool IsObservation() const;
		bool ChecksGameplay() const;
		const char* PlayVerdict() const;
	};

	struct ApiSnapshot
	{
		const Json& types;
		uint64_t projectVersion;
	};

	// Bound only by the editor. Providers supply arguments, never callbacks or permission bits.
	struct Executor
	{
		std::function<Json(const Step&)> execute;
		std::function<std::string(const Step&)> review;
		std::function<bool(const Step&)> ready;
		std::function<bool(int, Step&, Permissions, Picture&)> capture;
		std::function<void(int)> cancelCapture;
		std::function<bool()> playing;
		std::function<void(int)> snapshot;
		std::function<std::vector<std::string>(const Step&)> resources;
		std::function<bool(int, Step&)> prepare;
		std::function<bool(int, Step&, Json&)> background;
		std::function<void(int)> cancelWork;
		std::function<void()> beginTask;
		std::function<SimulationPreview*(int)> simulation;
		std::function<std::pair<uint64_t, std::string>()> scene;
		std::function<void(const Conversation&, const Step&, bool)> record;
		std::function<std::string()> selection;
		std::function<std::string()> authoredScene; // The edited scene as JSON.
		std::function<void(Conversation&, Step&, const Json*)> ownership;
		std::function<std::optional<size_t>(const Step&)> revision;
		std::function<ApiSnapshot()> codeApi;
		std::function<void(Request&, const Profile&, const std::string&, const std::string&)> inspectVault;
	};

	struct Plan
	{
		Permissions required = 0, once = 0, blocked = 0;
		std::vector<Step> steps;
		size_t next = 0;
		bool followUp = false;
		bool dismissed = false;
		bool autoTesting = false;
		int failures = 0;
		std::string lastFailure;
		std::vector<Json> windowRequests;
		bool Pending() const;
	};

	bool TeamCommand(std::string_view action);
	std::optional<bool> VaultAssetRequest(std::string_view prompt);
	bool RoutineSceneEdit(std::string_view prompt);
	std::string_view EffortTarget(std::string_view prompt, bool task, bool retry, bool research, bool references);
	Permissions Preflight(std::string_view prompt, bool autoTesting = false);
	bool WindowPrompt(std::string_view prompt, Plan& plan, bool local = true);
	bool ScreenshotPrompt(std::string_view prompt, Plan& plan, bool playing = false);
	bool RequestsScreenshot(std::string_view prompt);
	bool RequiresVision(std::string_view prompt);
	bool SensitiveText(std::string_view text);
	std::string AccessSummary(Permissions required, Permissions allowed);
	const Json& RequireField(const Json& object, const char* key, std::string_view type, const std::string& path);
	using ToolGroups = std::set<std::string>;
	std::string CommandInventory(Permissions allowed, bool autoTesting);
	Tool DiscoveryTool(const ToolGroups& selected, bool autoTesting = false);
	Tool PlanTool(const ToolGroups& selected, bool autoTesting = false, bool windowRequested = false, bool web = false);
	std::string DiscoverTools(ToolGroups& selected, const Json& arguments);
	ToolGroups SavedToolGroups(const Json& groups);
	Json SearchCodeApi(const Json& types, std::string_view search);
	std::string ApiSignature(const Json& type, const Json& member);
	// Accept older plans before checking command permissions and arguments.
	std::string NodeAction(std::string action);
	void NormalizeNodeArgument(Json& args);
	void AppendPlan(Plan& plan, const std::vector<ToolCall>& calls, const ToolGroups* selected = nullptr);
}
