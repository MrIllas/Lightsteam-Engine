#pragma once
#include "EmberHarness.h"
#include "EmberTrialChecks.h"
#include "EmberUsage.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A practice run repeats one request in a disposable project copy. A hidden editor process does the work.
namespace Ember
{
	namespace fs = std::filesystem;

	enum class TrialSource
	{
		Chat,
		Typed,
		Bundled
	};

	struct TrialTask
	{
		std::string id, title, request;
		TrialSource source = TrialSource::Typed;
		std::string model; // Model that answered the original chat message.
		Json history = Json::array(); // Earlier turns of the same chat, in Vault format.
		std::string scene; // Scene at the time of the message. Empty uses the project's scene.
		std::string scenePath, selectedObject;
		bool autoTesting = false;
		// Bundled tasks start from an empty project with these files and editor commands.
		Json files = Json::object(), setup = Json::array(), checks = Json::array();
	};

	struct TrialRequest
	{
		TrialTask task;
		Harness harness;
		bool trustInstructions = false; // The user trusted AGENTS.md in the original project.
		uint64_t tokenLimit = 0; // 0 is unlimited.
		int minutes = 20;
		std::string workerSession;
	};

	struct TrialResult
	{
		enum Status
		{
			Finished,
			Unusable, // The request no longer fits the project.
			Stopped, // By the user or the token limit.
			ProviderFailed, // Network, account or server problem. Says nothing about the harness.
			Failed // The practice editor itself failed.
		} status = Failed;
		std::string error, answer;
		Json steps = Json::array(); // Raw actions with their arguments and results.
		std::string sceneChanges, fileChanges;
		std::string scenePath; // The final scene in the practice project. Empty when nothing changed.
		std::vector<std::string> failures; // Measured problems left at the end.
		std::vector<TrialChecks::Outcome> checks;
		ModelUsage usage;
		int requests = 0, elapsedMs = 0;
		// Added by the runner and not part of the result file.
		fs::path files; // Assets kept for the user until the whole practice ends.
		std::string filesError; // Why they could not be kept. The score is still valid.

		Usage Total() const;
	};

	Json SaveTrialRequest(const TrialRequest& request);
	TrialRequest ReadTrialRequest(const Json& data);
	Json SaveTrialResult(const TrialResult& result);
	TrialResult ReadTrialResult(const Json& data);
	std::vector<TrialTask> ReadBundledTasks(const Json& data);
	// Changes the reasoning effort of a saved profile. Empty selects Automatic.
	void SetSavedEffort(Json& profile, const std::string& effort);

	namespace TrialFiles
	{
		inline constexpr const char* request = "trial.json";
		inline constexpr const char* result = "result.json";
		inline constexpr const char* stop = "stop";
		inline constexpr const char* project = "project";
		inline constexpr const char* preferences = "preferences";
		inline constexpr const char* defaultScene = "Assets/Scenes/Practice.sc"; // For a scene that was never saved.
	}
}
