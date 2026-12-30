#pragma once
#include "EmberChat.h"
#include "EmberContextPanel.h"
#include "EmberSkillUI.h"

class EmberComposer
{
public:
	enum class Action
	{
		None,
		Send,
		Stop
	};
	float Height(const std::string& draft, float width, float maxHeight) const;
	static const Ember::Worker* Recipient(const std::string& draft, const Ember::Team* team);
	static std::string MessageBody(const std::string& draft);
	Action Draw(ModuleAI& ai, Ember::Conversation& chat, float height, bool canSend, bool focus, Ember::ChatSession* chatSession = nullptr);
	bool Writing() const { return mentions.Active(); }
	bool Suggesting() const { return mentions.Suggesting(); }
	std::string error;
	EmberContextPanel context;
	std::function<void(float size)> attachButton;

private:
	Ember::MentionInput mentions;
	bool Picker(ModuleAI& ai, float width);
	bool EffortPicker(ModuleAI& ai, float width);
	bool ModelList(const ModuleAI& ai, Ember::Profile& choice);
	struct Discovery
	{
		Ember::Profile source;
		Ember::Job job;
		std::string error;
	};
	std::map<std::string, Discovery> discoveries;
	std::string filter;
};
