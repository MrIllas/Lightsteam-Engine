#pragma once
#include "EmberTranscript.h"
#include "EvolveEmber.h"
#include "EmberPracticeTasks.h"
#include "Window.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

class Application;

// Only the user can open this window, so it has no Ember permission.
class WindowEvolveEmber : public Window
{
public:
	static constexpr const char* Title = "Evolve Ember";

	WindowEvolveEmber(Application& app, Ember::EvolveEmber& evolveEmber);
	void Update() override;
	const char* SettingsKey() const override;
	void OpenLog(const std::string& path);

private:
	struct TypedRequest
	{
		std::string text;
		bool chosen = true;
	};

	static void SetInitialLayout();
	void Draw();
	void Load();
	void DrawActive();
	void DrawSetup();
	// The scoring model has no automatic effort, because that depends on editor requests.
	bool DrawProfile(const char* label, std::string& id, std::optional<std::string>& selectedEffort, bool automatic);
	void DrawChats();
	void DrawTyped();
	void DrawBundled();
	void DrawLimits();
	void DrawStart();
	std::string PrivacyWarning() const;
	Ember::EvolveEmberOptions BuildOptions() const; // Tasks hold only their count until StartPractice.
	std::vector<Ember::TrialTask> BuildTasks() const;
	size_t Chosen() const;
	void StartPractice();

	void DrawProgress();
	void DrawResults();
	void DrawHarnesses();
	void DrawChanges(size_t candidate);
	void DrawScores(size_t candidate);
	void DrawRun(size_t candidate, size_t task, size_t run);
	void DrawPatch(const std::string& text);
	void DrawApply(size_t candidate);

	Application& app;
	ModuleAI& ai;
	Ember::EvolveEmber& evolveEmber;
	const Ember::Vault& vault;
	EmberTranscript preview;
	int manualScore = 0;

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
	bool delegation = true;
	bool loaded = false;
	size_t selected = 0; // Harness shown in the results.
	std::string error, notice;
};
