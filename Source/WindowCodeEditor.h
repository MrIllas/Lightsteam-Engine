#pragma once

// Some windows include Windows.h before the editor.
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "Authoring.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include "Window.h"
#pragma pop_macro("max")
#pragma pop_macro("min")

class Application;
class GameObject;

class WindowCodeEditor : public Window
{
public:
    explicit WindowCodeEditor(Application& application);
    const char* SettingsKey() const override { return "CodeEditor"; }
    bool showWhitespace = true;
    void Start() override;
    void Update() override;

    // These run even when the window is hidden.
    void PollProject();
    void Dialogs();

    void OpenShader(const std::string& uuid);
    void AssetMoved(const std::string& from, const std::string& to);
    bool PrepareDeleteShader(const std::string& path);
    void OpenScript(const std::string& path, int line = 0, int column = 0);
    void NewBehaviour(const std::string& folder);
    void DeleteScript(const std::string& path);
    bool Report(const Authoring::Result& result);
    ModuleScene& Scene() const;

private:
    struct Tab
    {
        explicit Tab(bool script);
        TextEditor editor;
        bool modified = false;

        // Scripts are backed by Authoring::Project. Shaders use their resource UUID.
        uint64_t revision = 0;
        Authoring::Json markers;
        std::string shaderId, savedText;
        bool shaderDirty = false, saveError = false, compilationError = false;
        bool IsScript() const { return shaderId.empty(); }
        bool Dirty(const std::string& path) const;
    };
    enum class Close {
        None,
        Tab,
        Window,
        Exit
    };

    bool Dirty() const;
    bool RequestExit();
    bool Save(const std::string& path);
    bool SaveAll();
    bool DiscardScript(const std::string& path);
    void Focus(const std::string& path, Tab& tab);
    void SyncScript(const std::string& path, Tab& tab);
    void DrawTabs();
    void MenuBar(Tab* tab);
    void EditMenu(TextEditor& editor);
    void ViewMenu();
    void ScriptsMenu(bool script);
    void DrawPanes(Tab* tab);
    void DrawSource(Tab& tab, float height);
    void DrawResults();
    void DrawApi();
    void DrawRow(const Authoring::Json& item);
    void Navigate(const Authoring::Json& item);
    void Query(Authoring::Language action);
    void DrawSuggestions(TextEditor& editor);
    void AssetDialog();
    void CloseDialog();

    Application& app;
    std::map<std::string, Tab> tabs;
    std::string focus, activePath, closing;
    Close pendingClose = Close::None;
    bool wasEnabled = false, allowQuit = false;

    bool minimap = true, wordWrap = true;
    TextEditor::Palette palette = TextEditor::GetDefaultPalette();
    float resultsHeight = 160.0f;
    float dragStartHeight = 0.0f;

    std::string notice, description, findText, renameTo;
    std::string destination, origin, request;
    uint64_t deleteRevision = 0;
    double scan = 0, analyzeAt = 0;
    uint64_t observed = 0;
    Authoring::Json status, results = Authoring::Json::array(), choices = Authoring::Json::array();
    Authoring::Json api;
    std::string apiFilter, lastBuild;
    std::optional<Authoring::Language> command;
    bool showLocations = false;
};

// Entry points shared with the Inspector, Project and editor input tests.
namespace ScriptUI {
void open(const std::string& path, int line = 0, int column = 0);
void newBehaviour(const std::string& folder);
void deleteScript(const std::string& path);
void inspector(ModuleScene&, GameObject&);
ModuleScene& scene();
bool report(const Authoring::Result& result);
bool control(Authoring::Control);
void mark(const char* item);
void testInput();
} // namespace ScriptUI
