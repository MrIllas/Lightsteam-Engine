#pragma once
#include "ModuleAI.h"
#include "EmberContext.h"
#include "EmberVault.h"
#include <chrono>
#include <ctime>
#include <list>

namespace Docs
{
	class Manual;
}
namespace Ember
{
	struct Screenshot
	{
		Attachment image;
		Permissions source = 0;
		bool save = false;
		std::string window, file;
		uint64_t captureId = 0;
	};

	struct Objective
	{
		std::string label, status, evidence;
		size_t result = 0, lastAction = 0;
	};

	struct Checklist
	{
		enum State
		{
			Running,
			Waiting,
			Paused,
			Complete,
			Cancelled
		} state = Running;
		std::string title, notes, reason, scenePath;
		uint64_t generation = 0;
		bool sceneBound = false, redirect = false;
		std::vector<Objective> items;
		size_t first = 0;
		Permissions required = 0;
		int runRequests = 0, requests = 0;
		uint64_t tokens = 0, elapsedMs = 0;
		bool partial = false, collapsed = false;
		std::chrono::steady_clock::time_point started;
		std::string queued, queuedSelection;
		FileIds queuedFiles;

		size_t Done() const;
		uint64_t Duration() const;
		std::string GetTotals() const;
		void SetState(State value, std::string message = {});
	};

	struct Research
	{
		size_t step = 0;
		std::string assignment, status = "Queued", findings;
		int elapsedMs = 0;
		uint64_t tokens = 0;
		Job job;
		std::chrono::steady_clock::time_point started;
	};

	using Mentions = std::map<std::string, std::pair<std::string, std::string>>;

	struct ActivityBreak
	{
		size_t firstStep;
		size_t progressEnd;
	};

	struct Team;
	struct Worker;

	struct WebRecord
	{
		std::string query, author, findings;
		std::vector<WebSource> sources;
		int elapsedMs = 0;
		bool pending = false;
	};

	struct Turn
	{
		Exchange messages;
		std::string error;
		std::string modelName, effort, effortWarning;
		std::time_t sent = 0;
		std::chrono::steady_clock::time_point started;
		int elapsedMs = -1;
		std::optional<int> firstTextMs;
		ResponseUsage usage;
		std::optional<double> cost; // Estimated USD for the requests that could be priced.
		bool unpriced = false; // At least one paid request could not be priced.
		Plan plan;
		FileIds attached, generated, requested;
		std::map<std::string, std::string> pendingVault;
		std::optional<ImageOptions> image;
		bool interrupted = false;
		std::vector<Screenshot> screenshots;
		bool repeatedCapturesOnly = false;
		bool localCapture = false;
		int requests = 0;
		uint64_t editorUs = 0;
		size_t proceduralActions = 0;
		bool partial = false, continuation = false;
		bool answered = false;
		bool queuedForEditor = false;
		std::string progress;
		std::vector<ActivityBreak> activityBreaks;
		std::optional<Checklist> archived;
		std::vector<std::string> docs;
		std::vector<WebRecord> web; // Shared on the first turn of a task.
		std::optional<size_t> pendingWeb;
		std::vector<std::string> unavailableWeb;
		bool webLimitReached = false;
		std::string discoveryObjective;
		SkillPins skills;
		ToolGroups toolGroups;
		std::set<std::string> excluded;
		std::vector<Research> research;
		std::shared_ptr<Team> team; // Owned by the first turn of a delegated task.
		std::string skillWarning;
		std::string selectedObject, scenePath;
		std::string startScene; // Vault copy of the scene before this message.
		bool reviewed = false; // The tuned self-check already ran.
		std::string providerError; // Original reason when the provider or network failed, not the model's reply.
		void StopResearch();
		void AddCost(const Operation& job);
		void KeepProgress();

		std::string Summary() const;
	};

	std::string TokenCount(uint64_t value);
	std::string FormatDuration(uint64_t seconds);

	// Estimated USD. The total leaves out whatever could not be priced.
	struct ChatCost
	{
		std::optional<double> total;
		size_t unpriced = 0; // Turns
	};

	// Never serialized or copied to another conversation.
	struct TaskAccess
	{
		std::set<std::string> grants, denied, generated;
		std::set<std::string> vaultRecipients;
		std::map<std::string, std::string> drafts;
		std::set<std::string> objects, components, scripts;
		std::string scene;
		bool ownsSceneChanges = false;
	};

	struct Conversation
	{
		int id = 1;
		Worker* worker = nullptr; // Non-owning, only for a private worker transcript.
		std::string title, draft;
		Mentions mentions;
		bool addSkill = false;
		uint64_t archiveNumber = 0;
		std::string sessionId;
		std::string queuedScene, queuedMessage, queuedObject;
		uint64_t queuedGeneration = 0;
		FileIds queuedAttachments;
		std::vector<Turn> turns;
		Job job;
		uint64_t elapsedMs = 0;
		std::optional<uint64_t> tokens, lastContext;
		std::optional<ContextUsage> context;
		bool partialUsage = false;
		FileIds attached;
		std::optional<ImageOptions> image;
		std::vector<Screenshot> recentCaptures;
		std::optional<Checklist> task;
		TaskAccess access;
		ActivityClock timer;
		ActivityTimes OwnTimes() const;
		ActivityTimes TeamTimes() const;
		ChatCost Cost() const;
		bool Waiting() const;
		bool References(const std::string& id) const;
		bool CanRead(const std::string& id, Permissions allowed) const;

		bool Busy() const { return job || (!turns.empty() && turns.back().plan.Pending() && turns.back().error.empty()); }
		const char* Label() const { return title.empty() ? "Ember" : title.c_str(); }
	};

	struct TeamEvent
	{
		std::string name, text;
		size_t turn = 0, step = 0, progressEnd = 0;
		std::time_t time = 0;
		bool change = false;
	};

	struct Worker
	{
		static constexpr auto reserved = "Remaining request reserved for Ember.";
		Conversation chat;
		std::string name, role, specialty, assignment, criteria;
		std::string status = "Queued", report, model, waitingFor;
		std::vector<std::string> changes, depends, messages;
		int requests = 0;
		std::chrono::steady_clock::time_point finished;
		std::shared_ptr<void> slot;
		std::optional<Profile> profile;
		std::string connection, pending;
		FileIds files;
		Json reads;
		bool image = false;
		size_t seen = 0;
		bool pausedByTeam = false, userStopped = false;
		std::optional<bool> approval;
		bool forTask = false, persist = false;
		bool Active() const;
		bool Unfinished() const;
	};

	struct Team
	{
		std::vector<std::unique_ptr<Worker>> workers;
		std::vector<TeamEvent> events;
		std::map<std::string, std::string> owners;
		std::string board;
		bool closed = false, implicit = false;
		Permissions required = 0;
		size_t cursor = 0, reviewed = 0;
		Worker* Find(std::string_view name) const;
		// Work that can still advance without another command from Ember.
		bool Pending() const;
		bool Pending(const Worker& worker) const;
	};

	class ReferenceCache
	{
	public:
		void Append(Request& request, Conversation& chat, const Docs::Manual* manual, const Executor& editor,
			Permissions allowed, size_t budget);

	private:
		struct Entry
		{
			std::string query, excerpts;
			std::vector<std::string> sources;
		};
		std::list<Entry> entries;
		std::map<std::string, std::vector<std::string>> symbols;
		const Docs::Manual* lastManual = nullptr;
		size_t manualVersion = 0;
		const Json* catalogue = nullptr;
		uint64_t projectVersion = 0;
	};

	class ChatSession
	{
	public:
		explicit ChatSession(ModuleAI& module);
		Conversation& Current() { return session; }
		const Conversation& Current() const { return session; }
		void Sync();
		Team* ActiveTeam() const;
		bool ControlWorker(const std::string& name, const std::string& action, const std::string& message = {});
		void WorkerApproval(const std::string& name, bool allow, bool forTask = false, bool persist = false);
		bool ArchiveConversation();
		std::string workingScene;
		void RunQueued();
		bool resumeRequested = false;
		bool dispatchRequested = false;
		void InvalidateScene();
		Vault vault;
		void OpenVault(const fs::path& project);
		bool SaveVault();
		void Transfer(const std::string& id, const std::string& target);
		void Attach(const fs::path& source);
		File& Deliver(Conversation& chat, Turn& turn, const std::string& name, const std::string& bytes);
		void Quote(const std::string& text);
		bool Send(bool retry = false);
		bool CanCaptureLocally() const;
		Executor editor;
		const Docs::Manual* manual = nullptr;
		void Grant(bool persist);
		void Dismiss();
		void Approve(bool allow, bool forTask = false);
		void Stop();
		void Resume();
		void CancelTask();
		const char* Unavailable() const;

	private:
		void Report(const Conversation& chat, const char* action, const std::string& detail, LOG_TYPE level = LOG_TYPE::ERRO) const;
		void LabelModel(Conversation& chat) const;
		bool CheckAccess(Conversation& chat);
		void SendRequest(Conversation& chat, Request* discovery = nullptr);
		void SetEditorTools(Conversation& chat, Request& request, const Turn& turn);
		bool CanSearchWeb(const Conversation& chat) const;
		bool SearchWeb(Conversation& chat, Step& step);
		void FinishWeb(Conversation& chat, const Result* result);
		std::vector<WebRecord>& WebHistory();
		std::string PlanImage(Turn& turn);
		bool PrepareRequest(Conversation& chat, Request& request);
		void AddKnowledge(Conversation& chat, Request& request);
		void AddOverview(const Turn& turn, Request& request);
		void SaveStartScene(Turn& turn);
		bool Review(Conversation& chat, Request& request);
		Job Dispatch(Conversation& chat, Request request, bool omitEffort = false);
		Job RetryEffort(Conversation& chat, Request& source);
		Job Correct(Conversation& chat, Request& request, const std::string& reason, unsigned status);
		void Recovered(const Conversation& chat, const Request& request);
		void FollowScene();
		void Advance(Conversation& chat);
		bool AwaitingApproval(const Step& step) const;
		void UpdateVaultAccess(std::string_view prompt);
		Policy ActionPolicy(const Step& step) const;
		bool Authorize(Conversation& chat, Step& step);
		void Reject(Conversation& chat, Step& step);
		void InstructionsFor(Request& request, Turn& turn, bool child);
		void SkillAction(Conversation& chat, Step& step);
		const Profile* ProfileFor(const Conversation& chat) const;
		int UsedRequests() const;
		bool DelegationEnabled() const;
		void ApproveAction(Conversation& chat, bool allow, bool forTask);
		void GrantAccess(Conversation& chat, bool persist);
		void TeamContext(Conversation& chat, Request& request);
		bool TeamAction(Conversation& chat, Step& step);
		void ValidateTeamPlan(const Conversation& chat, size_t first) const;
		void TeamEventFor(const std::string& name, const std::string& text);
		void StartWorker(Worker& worker);
		void PollWorkers();
		void PauseTeam(bool close);
		void FinishWorker(Worker& worker, const std::string& status, const std::string& report);
		bool WaitForTeam(Conversation& chat);
		bool TeamReady(Conversation& chat, Step& step);
		void ClaimResources(Conversation& chat, const Step& step);
		void TrackChange(Conversation& chat, const Step& step);
		void AccountWorker(Conversation& chat, const Operation& job);
		bool editorUsed = false;
		int nextWorkerId = 100;
		int backgroundActor = 0;
		void AddReferences(Request& request, Conversation& chat);
		void TaskTurn(Conversation& chat, bool resume);
		bool CheckTaskScene(Checklist& task);
		void Archive(Conversation& chat, Checklist::State state);
		void UpdateTask(Conversation& chat, const Json& update, bool hasActions);
		void RecordAction(Conversation& chat, const Step& step);
		void FollowUp(Conversation& chat);
		void PollResponse(Conversation& chat);
		std::string SelectionFor(const std::string& message) const;
		bool Capture(Conversation& chat, Step& step);
		bool PlanCapture(const Conversation& chat, std::string_view prompt, Plan& plan) const;
		void FinishCaptures(Conversation& chat);
		void Cancel(Conversation& chat, const std::string& reason);
		ModuleAI& ai;
		ReferenceCache references;
		Conversation session;
		bool sendingQueued = false;
		uint64_t nextCapture = 1;
		std::chrono::steady_clock::time_point nextSave;
		void ValidateFiles(Conversation& chat, size_t first);
		Json FileAction(Conversation& chat, const Step& step);
	};

	Tool ChecklistTool();
	std::string ResearchRecord(const Conversation& chat, size_t firstTurn, size_t count);
	size_t RequestBytes(const Request& request);
	void PrepareContext(Request& request, const Conversation& chat, const Profile& profile);
	void CompactHistory(Request& request, const Conversation& chat, const Profile& profile);
	Json SaveChecklist(const Checklist& task);
	Checklist ReadChecklist(const Json& data);
}
