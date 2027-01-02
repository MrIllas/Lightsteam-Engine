#pragma once
#include "EmberChat.h"
#include "EmberAnimation.h"
#include "EmberBrowser.h"
#include "EmberComposer.h"
#include "EmberTranscript.h"
#include "EditorDrawer.h"
#include "Window.h"
#include <functional>

namespace pugi
{
	class xml_node;
}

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
	float ToolbarWidth(float available) const;
	// Fills the current window. Returns true when the user opens the chat.
	bool Toolbar();
	std::function<void(const Ember::Conversation&)> drawHistory;
	std::function<bool()> sceneDirty;
	std::function<void()> saveScene;
	int Working() const;
	const Ember::Conversation* PendingRequest() const;
	void OpenNotification();
	double noticeUntil = 0;
	std::string notice;
	void Connect(Ember::Executor editor);
	Ember::Vault& Vault();
	bool Drop(const char* path, float x, float y);
	void Shutdown();
	void DrawOptions() override;

	void Update() override;
	// Advance the slide before drawing the view beside it, so both share one edge.
	void SlideDrawer();
	void DrawDrawer();
	// Escape goes back one level and closes the chat after the last one.
	void StepBack();
	void ResetSlide();
	float VisibleWidth() const;
	// The width once the slide ends, for tools that make room at once.
	float ReservedWidth() const;
	bool Focused() const;
	// While the user writes, Space only belongs to the Scene after the mouse has moved.
	bool YieldsSpace() const;
	void LoadSettings(const pugi::xml_node& settings);
	void SaveSettings(pugi::xml_node settings) const;
	const char* SettingsKey() const override;

private:
	friend class Ember::TrialHost;
	friend struct EmberCapture;
	friend class ModuleEditor;
	friend class ProjectHistory;
	friend class WindowEmberGameplay;
	std::function<bool(int)> hasGameplay;
	std::function<void(int)> watchGameplay;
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
	EditorDrawer drawer;
	float drawerWidth = 0; // Share of the editor. Zero until the user drags the edge.
	ImVec2 typedAt;

	float DrawerWidth() const;
	void DrawHeader();
	void TrackTyping();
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
	bool SendDraft();
};
