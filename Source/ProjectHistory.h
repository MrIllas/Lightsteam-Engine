#pragma once
#include "Window.h"
#include "GameConfig.h"
#include <map>
#include <memory>
#include <set>
#include <vector>
#include <optional>
#include <functional>

class Application;
class ModuleScene;
class WindowLibrary;
class WindowAIChat;
class AssetEditor;
class WindowCodeEditor;
class WindowProjectSettings;
namespace Ember
{
	struct Conversation;
	struct Step;
}

class ProjectHistory final : public Window
{
public:
	friend class CommandPalette;
	bool CanEdit() const;
	using Json = nlohmann::ordered_json;
	using Values = std::map<std::string, Json>;
	ProjectHistory(Application&, WindowLibrary&, WindowCodeEditor&, WindowProjectSettings&);
	~ProjectHistory() override;
	static ProjectHistory* current;
	void Begin();
	void End();
	void PlayBoundary(ModuleScene&);
	// Records everything that changed so far as a step of its own.
	void CaptureEdit();
	void Shortcuts();
	// Undo and Redo go to the asset editor in front, if any.
	void Menu(AssetEditor* editor = nullptr);
	void Update() override;
	void Configure(bool ember);
	void DrawChatHistoryMenu(const Ember::Conversation& chat);
	void Task(const Ember::Conversation&, const Ember::Step&, bool begin);
	void RollbackProcedure();
	void Forget(int chat);
	void RequestDelete(const std::vector<std::string>& paths);
	struct Usage
	{
		std::string path;
		std::string object;
		std::string label;
		bool current = false;
	};
	struct UsageResults
	{
		std::vector<Usage> matches;
		std::vector<std::string> unreadable;
	};
	UsageResults FindUsages(const std::string& path) const;
	// A single path rejects unsaved edits. A Library selection may include them, and folders.
	std::string Review(const std::string& path);
	std::string Review(const std::vector<std::string>& paths);
	void Delete(const std::string& path);
	void Delete(const std::vector<std::string>& paths);
	void SaveCurrent();
	bool ReadyToBuild(bool run);
	void Switch(std::string path, std::function<void()> opened = {});
	void ConnectEmber(WindowAIChat& window);
	void PollEmber();
	void WithEmberScene(const std::function<void()>& operation);
	bool Detached() const;
	bool Switching() const;
	bool Quit();
	void ScenesMoved(const std::map<std::string, std::string>& paths);
	void Saved(const std::string& path);
	void Protect(const std::string& path);
	void ReplaceAsset(const std::string& path, const std::string& data);
	void Imported() { imported = true; }
	void CheckSettings(bool movingScenes = false) const;
	void CheckSave(const std::string& path);
	void Request(int chat, bool redo);
	void Restore(const std::string& id);
	void Purge(const std::string& id);
	void Refresh();
	bool Dirty() const;
	bool MatchesSavedScene(uint64_t version, const Json& snapshot) const
	{
		return started && !sceneDeleted && generation == version && recovery.is_null() && saved == snapshot;
	}
	std::string error;

private:
	struct BackgroundScene;
	std::unique_ptr<BackgroundScene> background;
	WindowAIChat* ember = nullptr;
	bool runningBackground = false;
	void ExchangeScene();
	void ReleaseBackground();
	void OpenTarget(const std::string& path);
	Application& app;
	WindowLibrary& library;
	WindowCodeEditor& code;
	WindowProjectSettings& settings;
	Json state, activity = Json::array(), saved, details, recovery;
	Values disk, drafts;
	Json objects, sceneMoves = Json::array();
	void RelocateScene(const std::string& from, const std::string& to);
	std::string scene, gesture, action, confirm, message, target, externalScene;
	int actor = 0, depth = 100, taskDepth = 20;
	uint64_t generation = 0;
	enum class SceneRequest
	{
		None,
		Open,
		Quit,
		Build,
		BuildAndRun
	};
	SceneRequest sceneRequest = SceneRequest::None;
	std::function<void()> onSceneOpened;
	bool started = false, imported = false, failed = false;
	bool needsSave = false, focused = true, closing = false;
	bool sceneDeleted = false; // The open scene lost its file and must be saved again.
	std::optional<std::string> declinedScene;
	std::vector<void*> watches;
	bool DiskChanged() const;
	void CloseWatches();
	void ResetWatches();
	double poll = 0;
	std::function<void()> pending;
	std::string taskId, taskLabel;
	std::string Key() const;
	void TrackFile(Values& result, const std::filesystem::path& path, bool baseline);
	Values Files(bool baseline = false);
	Values Drafts() const;
	Values Contents(const std::vector<std::string>& paths) const;
	UsageResults References(const Values& files, bool deleting) const;
	std::string Review(const std::string& title, const Values& files);
	void Load();
	void Save();
	void Collect();
	void Trim();
	void Log(std::string event, std::string path = {}, std::string who = {});
	void Record(Json changes, std::string label);
	void Invalidate(const std::set<std::string>& paths);
	void Capture(bool force);
	void ResetScene();
	void Recover();
	void Discard();
	void RevertCursor(const std::string& path);
	void RememberCursor();
	void ReplaceScene(const std::string& path, const Json& rows);
	void SetDraft(const std::string& path, const Json& value);
	void Reload(const std::set<std::string>& paths);
	void Write(const Values& values);
	void Replay(int chat, bool redo);
	const Json* Next(int chat, bool redo) const;
	void Ask(std::string title, std::string body, std::function<void()> yes);
	void Dialogs();
	void Fail(const std::string& reason);
	void CheckDisk();
	void SaveForRequest();
	void ResumeSwitch();
	void Perform(std::function<void()> operation);
	void StoreRecovery();
};
