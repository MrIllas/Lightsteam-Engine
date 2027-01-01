#include "EmberTrial.h"
#include <stdexcept>

namespace Ember
{
	namespace
	{
		constexpr int format = 1;

		Json SaveTask(const TrialTask& task)
		{
			return {{"id", task.id}, {"title", task.title}, {"request", task.request}, {"source", int(task.source)}, {"model", task.model},
				{"history", task.history}, {"scene", task.scene}, {"scenePath", task.scenePath}, {"selectedObject", task.selectedObject},
				{"autoTesting", task.autoTesting}, {"files", task.files}, {"setup", task.setup}, {"checks", task.checks}};
		}

		TrialTask ReadTask(const Json& data)
		{
			TrialTask task;
			data.at("id").get_to(task.id);
			data.at("request").get_to(task.request);
			task.title = data.value("title", task.request);
			task.source = TrialSource(data.value("source", int(TrialSource::Bundled)));
			task.model = data.value("model", "");
			task.history = data.value("history", Json::array());
			task.scene = data.value("scene", "");
			task.scenePath = data.value("scenePath", "");
			task.selectedObject = data.value("selectedObject", "");
			task.autoTesting = data.value("autoTesting", false);
			task.files = data.value("files", Json::object());
			task.setup = data.value("setup", Json::array());
			task.checks = data.value("checks", Json::array());
			return task;
		}

		void RequireFormat(const Json& data)
		{
			if (data.at("format") != format)
				throw std::runtime_error("Unknown practice run format.");
		}
	}

	Usage TrialResult::Total() const
	{
		Usage total;
		for (const std::pair<const Ember::UsageKey, Ember::Usage>& modelEntry : usage)
		{
			const Ember::Usage& amount = modelEntry.second;
			total.Add(amount);
		}
		return total;
	}

	Json SaveTrialRequest(const TrialRequest& request)
	{
		return {{"format", format}, {"task", SaveTask(request.task)}, {"harness", SaveHarness(request.harness)},
			{"trustInstructions", request.trustInstructions}, {"tokenLimit", request.tokenLimit}, {"minutes", request.minutes},
			{"workerSession", request.workerSession}};
	}

	TrialRequest ReadTrialRequest(const Json& data)
	{
		RequireFormat(data);
		TrialRequest request;
		request.task = ReadTask(data.at("task"));
		request.harness = ReadHarness(data.at("harness"));
		data.at("trustInstructions").get_to(request.trustInstructions);
		data.at("tokenLimit").get_to(request.tokenLimit);
		data.at("minutes").get_to(request.minutes);
		request.workerSession = data.value("workerSession", "");
		return request;
	}

	Json SaveTrialResult(const TrialResult& result)
	{
		Json checks = Json::array();
		for (const Ember::TrialChecks::Outcome& check : result.checks)
		{
			checks.push_back({{"name", check.name}, {"detail", check.detail}, {"passed", check.passed}});
		}
		Json usage = Json::array();
		for (const std::pair<const Ember::UsageKey, Ember::Usage>& keyEntry : result.usage)
		{
			const Ember::UsageKey& key = keyEntry.first;
			const Ember::Usage& amount = keyEntry.second;
			usage.push_back({{"provider", key.provider}, {"model", key.model}, {"usage", SaveUsage(amount)}});
		}
		return {{"format", format}, {"status", int(result.status)}, {"error", result.error}, {"answer", result.answer}, {"steps", result.steps},
			{"sceneChanges", result.sceneChanges}, {"fileChanges", result.fileChanges}, {"scenePath", result.scenePath},
			{"failures", result.failures}, {"checks", checks}, {"usage", usage}, {"requests", result.requests},
			{"elapsedMs", result.elapsedMs}};
	}

	TrialResult ReadTrialResult(const Json& data)
	{
		RequireFormat(data);
		TrialResult result;
		const int status = data.at("status");
		if (status < TrialResult::Finished || status > TrialResult::Failed)
			throw std::runtime_error("Unknown practice run status.");
		result.status = TrialResult::Status(status);
		data.at("error").get_to(result.error);
		data.at("answer").get_to(result.answer);
		result.steps = data.at("steps");
		data.at("sceneChanges").get_to(result.sceneChanges);
		data.at("fileChanges").get_to(result.fileChanges);
		data.at("scenePath").get_to(result.scenePath);
		data.at("failures").get_to(result.failures);
		for (const nlohmann::json& check : data.at("checks"))
		{
			result.checks.push_back({check.at("name"), check.at("detail"), check.at("passed")});
		}
		for (const nlohmann::json& entry : data.at("usage"))
		{
			result.usage[{entry.at("provider"), entry.at("model")}] = ReadUsage(entry.at("usage"));
		}
		data.at("requests").get_to(result.requests);
		data.at("elapsedMs").get_to(result.elapsedMs);
		return result;
	}

	void SetSavedEffort(Json& profile, const std::string& effort)
	{
		const std::string model = profile.at("model").get<std::string>();
		profile["reasoning"] = effort;
		if (!profile.contains("modelEfforts"))
			profile["modelEfforts"] = Json::object();
		if (effort.empty())
			profile["modelEfforts"].erase(model);
		else
			profile["modelEfforts"][model] = effort;
	}

	std::vector<TrialTask> ReadBundledTasks(const Json& data)
	{
		RequireFormat(data);
		std::vector<TrialTask> tasks;
		for (const nlohmann::json& entry : data.at("tasks"))
		{
			Ember::TrialTask task = ReadTask(entry);
			task.source = TrialSource::Bundled;
			if (task.checks.empty())
				throw std::runtime_error("The bundled task " + task.id + " has no checks.");
			tasks.push_back(std::move(task));
		}
		return tasks;
	}
}
