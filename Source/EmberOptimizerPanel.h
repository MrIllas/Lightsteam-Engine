#pragma once
#include "EmberTranscript.h"
#include "EmberOptimizer.h"
#include "EmberPracticeTasks.h"
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

// The contents of the Ember Optimization window: chooses the practice requests, follows the run and applies its result.
class EmberOptimizerPanel
{
public:
	void Connect(Ember::Optimizer& optimizer, const Ember::Vault& vault, std::function<std::string()> scenePath);
	void Draw(ModuleAI& ai);

	std::function<void(const std::string& path)> openLog;

private:
	struct TypedRequest
	{
		std::string text;
		bool chosen = true;
	};

	void Load(const ModuleAI& ai);
	void DrawActive(ModuleAI& ai);
	void DrawSetup(ModuleAI& ai);
	// The scoring model has no automatic effort, because that depends on editor requests.
	bool DrawProfile(const ModuleAI& ai, const char* label, std::string& id, std::optional<std::string>& effort, bool automatic);
	void DrawChats();
	void DrawTyped();
	void DrawBundled();
	void DrawLimits(const ModuleAI& ai);
	void DrawStart(ModuleAI& ai);
	std::string PrivacyWarning(const ModuleAI& ai) const;
	Ember::OptimizerOptions BuildOptions(const ModuleAI& ai) const; // Tasks hold only their count until Start.
	std::vector<Ember::TrialTask> BuildTasks(const ModuleAI& ai) const;
	size_t Chosen() const;
	void Start(ModuleAI& ai);

	void DrawProgress();
	void DrawResults();
	void DrawHarnesses();
	void DrawChanges(size_t candidate);
	void DrawScores(size_t candidate);
	void DrawRun(size_t candidate, size_t task, size_t run);
	void DrawPatch(const std::string& text);
	int manualScore = 0;
	EmberTranscript preview;
	void DrawApply(size_t candidate);

	Ember::Optimizer* optimizer = nullptr;
	const Ember::Vault* vault = nullptr;
	std::function<std::string()> scenePath;

	std::string profile, judge;
	std::optional<std::string> effort, judgeEffort; // Missing until the user chooses one.
	std::vector<Ember::ChatMessage> chats;
	std::set<size_t> chosenChats;
	std::vector<TypedRequest> typed;
	std::string draft;
	std::vector<Ember::TrialTask> bundled;
	std::set<size_t> chosenBundled;
	int suggestions = 3;
	int repeats = 2;
	float millionTokens = 4;
	float costLimit = 5;
	bool loaded = false;
	size_t selected = 0; // Harness shown in the results.
	std::string error, notice;
};
