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
	void Connect(Ember::Executor editor) { chats.editor = std::move(editor); chats.openVault(std::filesystem::current_path()); }
	Ember::Vault& Vault() { return chats.vault; }
	bool Drop(const char* path,float x,float y) { return enabled && browser.drop(path,x,y); }
	void Shutdown() { if (chats.editor.cancelWork) chats.editor.cancelWork(0); chats.saveVault(); browser.clear(); }
	Ember::Json Manage(const Ember::Step& step) { return chats.manage(step); }
	void DrawOptions() override;

	void Update() override
	{
		if (!ImGui::FindWindowByName(Title) && !ImGui::FindWindowSettingsByID(ImHashStr(Title)))
		{
			// Keep the previous tab's position when opening Ember for the first time.
			if (auto* previous = ImGui::FindWindowSettingsByID(ImHashStr("AI Chat")))
			{
				auto layout = *previous;
				layout.ID = ImHashStr(Title);
				ImGui::ClearWindowSettings("AI Chat");
				*ImGui::CreateNewWindowSettings(Title) = layout;
			}
			else
				SetInitialLayout();
		}
		if (BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse, {0, 0})) {
			if (chatFont) ImGui::PushFont(chatFont, 16.f);
			DrawChat();
			if (chatFont) ImGui::PopFont();
		}
		ImGui::End();
	}

private:
	friend void EmberEditorTest(Application&,int);
    friend struct EmberCapture;
    friend class ModuleEditor;
	ModuleAI& ai;
	Ember::Chats chats;
	std::function<void(const std::string&)> openDocs;
	Ember::Browser browser{chats,ai};
	std::function<void()> configure;
	EmberTranscript transcript;
	ImFont* chatFont = nullptr;
	EmberComposer composer;
	std::string search, rename;
	int shown = 0, editing = 0;
	bool sidebar = true, focus = false, scroll = false;
	enum class Dialog { None, Rename, Delete };
	Dialog pending = Dialog::None;

	void DrawChat();
	void DrawHeader(bool compact);
	void DrawSidebar(bool popup);
	void DrawConversation();
	void DrawApproval(float height);
	void DrawDialogs();
	void ChatMenu(int id);
	void NewChat();

	static void SetInitialLayout()
	{
		for (const char* title : { "Inspector", "Code Editor" })
		{
			if (auto* window = ImGui::FindWindowByName(title); window && window->DockId)
			{
				ImGui::SetNextWindowDockID(window->DockId);
				return;
			}
		}
		ImGui::SetNextWindowSize({ 400, 500 });
	}
};
