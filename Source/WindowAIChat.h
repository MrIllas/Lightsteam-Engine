#pragma once
#include "EmberChat.h"
#include "EmberBrowser.h"
#include "EmberComposer.h"
#include "EmberTranscript.h"
#include "Window.h"
#include <functional>

namespace Ember
{
	class TrialHost;
}

class WindowAIChat : public Window
{
public:
	static constexpr const char* Title = "Ember Chat";
	WindowAIChat(ModuleAI& module, std::function<void()> openConfiguration);
	void Start() override;
	void Poll();
	void Toolbar(float side);
	std::function<void(const Ember::Conversation&)> drawHistory;
	std::function<bool()> sceneDirty;
	std::function<void()> saveScene;
	int Working() const;
	double noticeUntil = 0;
	std::string notice;
	void Connect(Ember::Executor editor);
	Ember::Vault& Vault() { return chatSession.vault; }
	bool Drop(const char* path, float x, float y) { return enabled && browser.Drop(path, x, y); }
	void Shutdown();
	void DrawOptions() override;

	void Update() override;
	const char* SettingsKey() const override { return "Ember"; }

private:
	friend void EmberEditorTest(Application&, int);
	friend void EmberTrialTest(Application&, int);
	friend class Ember::TrialHost;
	friend struct EmberCapture;
	friend class ModuleEditor;
	friend class ProjectHistory;
	ModuleAI& ai;
	Ember::ChatSession chatSession;
	std::function<void(const std::string&)> openDocs;
	Ember::Browser browser{chatSession, ai};
	std::function<void()> configure;
	EmberTranscript transcript;
	ImFont* chatFont = nullptr;
	EmberComposer composer;
	bool focus = false, scroll = false;

	void DrawChat();
	void DrawHeader();
	void DrawConversation();
	void DrawReply(size_t turnIndex, int& messageIndex, bool& toggled);
	void DrawDocs(const Ember::Turn& turn, bool& toggled);
	void DrawApproval(float height);

	static void SetInitialLayout();
};
