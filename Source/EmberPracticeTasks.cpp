#include "EmberPracticeTasks.h"
#include "GameConfig.h"
#include <algorithm>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		Json ReadConversation(const Vault& vault, const std::string& archive)
		{
			if (!archive.empty())
				return vault.ReadArchive(archive);
			const std::filesystem::path file = vault.root / "session.json";
			if (!fs::exists(file))
				return {{"turns", Json::array()}};
			const nlohmann::json data = Json::parse(GameFiles::Read(file));
			return data.contains("conversation") ? data.at("conversation") : Json{{"turns", Json::array()}};
		}

		bool Repeatable(const Json& turn)
		{
			const std::string text = turn.at("user").get<std::string>();
			return text.find_first_not_of(" \t\r\n") != text.npos && !turn.value("continuation", false) && !turn.at("image").get<bool>() &&
				turn.at("attached").empty() && turn.value("requests", 0) > 0 && !WantsImage(text) && !SensitiveText(text);
		}

		// Practice projects have no Vault files, so earlier turns lose their references to them.
		Json PrepareHistory(const Json& turns, size_t count)
		{
			Json history = Json::array();
			for (size_t i = 0; i < count; ++i)
			{
				nlohmann::json turn = turns.at(i);
				if (turn.at("image").get<bool>() || SensitiveText(turn.dump()))
					continue;
				for (const char* key : {"startScene", "skills", "research", "checklist", "team"})
				{
					turn.erase(key);
				}
				turn["attached"] = turn["generated"] = Json::array();
				turn["interrupted"] = false;
				history.push_back(std::move(turn));
			}
			return history;
		}

		void AddMessages(const Vault& vault, const std::string& archive, std::vector<ChatMessage>& messages)
		{
			const nlohmann::json turns = ReadConversation(vault, archive).at("turns");
			for (size_t i = 0; i < turns.size(); ++i)
			{
				const nlohmann::json& turn = turns[i];
				if (!Repeatable(turn))
					continue;
				ChatMessage message{archive, i, turn.at("user"), turn.at("modelName"), turn.at("sent")};
				message.tokens = turn.value("total", turn.value("input", uint64_t{}) + turn.value("output", uint64_t{}));
				if (turn.contains("cost"))
					message.cost = turn.at("cost").get<double>();
				messages.push_back(std::move(message));
			}
		}
	}

	std::vector<ChatMessage> FindChatMessages(const Vault& vault)
	{
		std::vector<ChatMessage> messages;
		if (!vault.Enabled())
			return messages;
		std::vector<std::string> names = vault.Archives();
		names.push_back({});
		for (const std::string& name : names)
		{
			try
			{
				AddMessages(vault, name, messages);
			}
			catch (const std::exception&)
			{
				// A damaged archive must not hide the others.
			}
		}
		std::ranges::stable_sort(messages, std::ranges::greater{}, &ChatMessage::sent);
		return messages;
	}

	TrialTask LoadChatTask(const Vault& vault, const ChatMessage& message)
	{
		const nlohmann::json turns = ReadConversation(vault, message.archive).at("turns");
		if (message.turn >= turns.size() || turns.at(message.turn).at("user") != message.request)
		{
			throw std::runtime_error("A chosen chat changed. Refresh the list.");
		}
		const nlohmann::json& turn = turns.at(message.turn);
		TrialTask task;
		task.id = message.archive + "/" + std::to_string(message.turn);
		task.title = task.request = message.request;
		task.source = TrialSource::Chat;
		task.model = message.model;
		task.autoTesting = turn.value("autoTesting", false);
		task.scenePath = turn.at("scene");
		task.selectedObject = turn.at("selectedObject");
		task.history = PrepareHistory(turns, message.turn);
		if (const std::string scene = turn.value("startScene", ""); !scene.empty())
			task.scene = vault.ReadScene(scene);
		return task;
	}
}
