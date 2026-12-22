#pragma once
#include "Window.h"
#include "GameConfig.h"
#include <map>
#include <set>
#include <optional>
#include <functional>

class Application;
class WindowLibrary;
class WindowCodeEditor;
class WindowProjectSettings;
namespace Ember { struct Conversation; struct Step; }

class ProjectHistory final : public Window
{
public:
    friend void HistoryTest(Application&);
    using Json = nlohmann::ordered_json;
    using Values = std::map<std::string,Json>;
    ProjectHistory(Application&, WindowLibrary&, WindowCodeEditor&, WindowProjectSettings&);
    ~ProjectHistory() override;
    static ProjectHistory* current;
    void Begin();
    void End();
    void Menu();
    void Update() override;
    void Configure(bool ember);
    void ChatButtons(const Ember::Conversation&);
    void Task(const Ember::Conversation&, const Ember::Step&, bool begin);
    void Forget(int chat);
    void RequestDelete(const std::string& path);
    std::string Review(const std::string& path);
    void Delete(const std::string& path);
    void SaveCurrent();
    void Switch(std::string path);
    bool Quit();
    void Saved(const std::string& path);
    void Protect(const std::string& path);
    void Imported() { imported = true; }
    void CheckSettings() const;
    void CheckSave(const std::string& path);
    void Request(int chat, bool redo);
    void Restore(const std::string& id);
    void Purge(const std::string& id);
    void Refresh();
    bool Dirty() const;
    bool MatchesSavedScene(uint64_t version,const Json& snapshot) const
    {
        return started && generation==version && recovery.is_null() && saved==snapshot;
    }
    std::string error;
private:
    Application& app;
    WindowLibrary& library;
    WindowCodeEditor& code;
    WindowProjectSettings& settings;
    Json state, activity = Json::array(), saved, details, recovery;
    Values disk, drafts, materials;
    Json objects;
    std::string scene, gesture, action, confirm, message, target, externalScene;
    int actor = 0, depth = 100, taskDepth = 20;
    uint64_t generation = 0;
    bool started = false, imported = false, switching = false, quitting = false, failed = false;
    bool needsSave = false, focused = true, closing = false;
    std::optional<std::string> declinedScene;
    void* watch = nullptr;
    double poll = 0;
    std::function<void()> pending;
    std::string taskId, taskLabel;
    std::string Key() const;
    Values Files(bool baseline = false);
    Values Drafts() const;
    Values Materials() const;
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
    void ResumeSwitch();
    void Perform(std::function<void()> operation);
    void StoreRecovery();
};
