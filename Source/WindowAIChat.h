#pragma once
#include "EmberChat.h"
#include "EmberAnimation.h"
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
	// Width of the mascots that show Ember's work. Zero while there is nothing to show.
	float ToolbarReserve(float side) const;
	// Adds the status, the last notice and the mascots to the current row. Returns true when the user opens the chat.
	bool Toolbar(float side, const std::string& status = {});
	std::function<void(const Ember::Conversation&)> drawHistory;
	std::function<bool()> sceneDirty;
	std::function<void()> saveScene;
	int Working() const;
	const Ember::Conversation* PendingRequest() const;
	void OpenNotification();
	double noticeUntil = 0;
	std::string notice;
	void Connect(Ember::Executor editor);
	Ember::Vault& Vault() { return chatSession.vault; }
	bool Drop(const char* path, float x, float y) { return enabled && browser.Drop(path, x, y); }
	void Shutdown();
	void DrawOptions() override;

	void Update() override;
	// Escape goes back one level.
	void StepBack();
	bool Focused() const;
	const char* SettingsKey() const override { return "Ember"; }

private:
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
	std::string findQuery;
	int findOwner = 0;
	bool findOpen = false, focusFind = false;
	ImFont* chatFont = nullptr;
	EmberComposer composer;
	bool focus = false, scroll = false;
	bool archiveRequested = false;
	Ember::Mascot leadMascot;
	std::map<int, Ember::Mascot> workerMascots;
	int firstWorker = 0;
	size_t inspectedTurn = std::string::npos;
	std::string inspectedWorker, approvalName;
	bool teamCollapsed = false, showChanges = false, inspectingHistory = false;
	double celebrationUntil = 0;

	static void SetInitialLayout();
	void CloseFind();
	void DrawChat();
	void DrawArchiveConfirmation();
	void DrawFind(int owner);
	void DrawConversation();
	void DrawReply(const Ember::Conversation& chat, size_t turnIndex, int& messageIndex, bool& toggled, const Ember::Team* team = nullptr);
	void DrawDocs(const Ember::Turn& turn, bool& toggled);
	static bool NeedsApproval(const Ember::Conversation& requester);
	void DrawApproval(float height, const std::vector<const Ember::Worker*>& pending);
	void UpdateMascots();
	std::string LeadActivity() const;
	void ShowLead();
	void InspectWorker(const Ember::Team& team, const Ember::Worker& worker, bool changes = false);
	void WorkerControls(const Ember::Team& team, const Ember::Worker& worker, bool menu);
	void WorkerIcon(const Ember::Team& team, const Ember::Worker& worker, ImVec2 pos, float size);
	void DrawTeam(const Ember::Team& team, const std::vector<const Ember::Worker*>& members, float height);
	void DrawTeamEvent(const Ember::Team& team, const Ember::TeamEvent& event, bool& toggled);
	void DrawWorker(const Ember::Team& team, const Ember::Worker& worker, float height);
	void OpenTeamMember(const Ember::Team& team, const Ember::Worker& worker);
	// Shows who needs an answer, or the last result. Returns true when the user opens it.
	bool ToolbarNotice(ImVec2 pos, float width);
	bool SendDraft();
};
