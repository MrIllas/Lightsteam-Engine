#pragma once
#include "EmberTrial.h"
#include <chrono>
#include <deque>
#include <map>

class Application;
class WindowAIChat;

namespace Ember
{
	class ChatSession;

	// Runs inside the hidden editor of a practice run. It sends the request as the user would,
	// waits for Ember to finish, measures the project and writes the result.
	class TrialHost
	{
	public:
		explicit TrialHost(const fs::path& folder);
		fs::path Preferences() const { return folder / TrialFiles::preferences; }
		fs::path Project() const { return folder / TrialFiles::project; }
		// Once per frame after the editor updated. Returns false when the run is over.
		bool Update(Application& app);

	private:
		enum class Stage
		{
			Loading,
			Setup,
			Working,
			Checking,
			Finished
		} stage = Stage::Loading;

		void Begin(Application& app);
		void SetUp();
		void Send();
		void Work();
		void Measure();
		void CheckNext(Application& app);
		void SaveScene(std::string path); // Ember often leaves its scene unsaved.
		void Finish(TrialResult::Status status, const std::string& error = {});
		// Returns false while the step is still running. Throws when it fails.
		bool RunStep(Step& step, Json& output);
		void CollectConversation();
		TrialChecks::Outcome CheckPlay(const Json& check, const Json& measured) const;
		Step CheckStep(const Json& check) const;
		std::string CheckLimits();
		uint64_t UsedTokens() const;

		fs::path folder;
		TrialRequest request;
		TrialResult result;
		WindowAIChat* window = nullptr;
		ChatSession* chat = nullptr;
		std::deque<Step> setup;
		std::deque<Json> checks; // Checks that still need the editor.
		std::optional<Step> checking;
		TrialChecks::Evidence evidence;
		std::map<std::string, std::string> filesBefore;
		size_t firstTurn = 0;
		int frames = 0;
		std::string interruption;
		bool cancelled = false; // Stopped from outside, so the result says nothing about the harness.
		std::chrono::steady_clock::time_point started;
	};
}
