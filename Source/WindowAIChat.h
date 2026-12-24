#pragma once
#include "EmberChat.h"
#include "EmberBrowser.h"
#include "EmberComposer.h"
#include "EmberTranscript.h"
#include "Window.h"
#include <functional>

class WindowAIChat : public Window
{
public:
	static constexpr const char* Title = "Ember";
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
	Ember::Vault& Vault() { return chats.vault; }
	bool Drop(const char* path, float x, float y) { return enabled && browser.Drop(path, x, y); }
	void Shutdown();
	Ember::Json Manage(const Ember::Step& step) { return chats.Manage(step); }
	void DrawOptions() override;

	void Update() override;

private:
	friend void EmberEditorTest(Application&, int);
	friend struct EmberCapture;
	friend class ModuleEditor;
	ModuleAI& ai;
	Ember::Chats chats;
	std::function<void(const std::string&)> openDocs;
	Ember::Browser browser{chats, ai};
	std::function<void()> configure;
	EmberTranscript transcript;
	ImFont* chatFont = nullptr;
	EmberComposer composer;
	std::string search, rename;
	int shown = 0, editing = 0;
	bool sidebar = true, focus = false, scroll = false;
	enum class Dialog
	{
		None,
		Rename,
		Delete
	};
	Dialog pending = Dialog::None;

	void DrawChat();
	void DrawHeader(bool compact);
	void DrawSidebar(bool popup);
	void DrawConversation();
	void DrawDocs(const Ember::Turn& turn, bool& toggled);
	void DrawApproval(float height);
	void DrawDialogs();
	void ChatMenu(int id);
	void NewChat();

	static void SetInitialLayout();
};
