#pragma once

// Some windows include Windows.h before the editor.
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "Authoring.h"
#include "ImGuiColorTextEditUtilities.h"
#include "PanelEditor.h"
#include "EmberTranscript.h"
#pragma pop_macro("max")
#pragma pop_macro("min")

class Application;
class GameObject;

class WindowCodeEditor : public PanelEditor
{
	friend class ProjectHistory;
	friend class CommandPalette;
	friend struct EmberEditor;
	friend struct EmberCapture;

public:
	explicit WindowCodeEditor(Application& application);
	const char* SettingsKey() const override { return "CodeEditor"; }
	bool showWhitespace = true;
	void Start() override;
	void Close() override;
	bool Unsaved() const override { return Dirty(); }

	// These run even when the window is hidden.
	void PollProject();
	bool Dirty() const;
	void Dialogs();

	void InspectStyle(const std::string& path, bool writable);
	void OpenDocument(const std::string& path, bool reading = false); // Reading shows only the Markdown preview.
	void OpenShader(const std::string& uuid);
	void AssetMoved(const std::string& from, const std::string& to, bool background = false);
	bool PrepareDeleteDocument(const std::string& path);
	void OpenScript(const std::string& path, int line = 0, int column = 0);
	void NewBehaviour(const std::string& folder);
	Authoring::Result CreateScript(const std::string& path);
	// Reads scripts that changed on disk and compiles them when automatic compiling is on.
	Authoring::Result RefreshScripts();
	bool Report(const Authoring::Result& result);
	ModuleScene& Scene() const;

private:
	struct Tab
	{
		enum class Kind
		{
			Script,
			Shader,
			ShaderInclude,
			Markdown,
			PlainText,
			Json
		};
		enum class View
		{
			Source,
			Split,
			Preview
		};
		explicit Tab(Kind kind);
		Kind kind;
		View view = View::Split;
		int pane = -1;
		ImGuiColorTextEditUtilities editor;
		bool modified = false, background = false;
		std::string jsonError;
		std::string selector = ".primary";
		int styleProperty = 0;
		double validateAt = 0;
		void ValidateJson();

		// Scripts are backed by Authoring::Project. Shaders use their resource UUID.
		uint64_t revision = 0;
		Authoring::Json markers;
		std::string shaderId, savedText;
		bool fileDirty = false, saveError = false, compilationError = false;
		std::string Text() const;
		bool IsDocument() const { return kind == Kind::Markdown || kind == Kind::PlainText || kind == Kind::Json || kind == Kind::ShaderInclude; }
		bool IsHlsl() const { return kind == Kind::Shader || kind == Kind::ShaderInclude; }
		bool IsScript() const { return kind == Kind::Script; }
		bool Dirty(const std::string& path) const;
	};
	Tab& DocumentTab(const std::string& path);
	struct DocumentPane
	{
		std::string path;
		EmberTranscript preview;
	};
	DocumentPane panes[2];
	float splitRatio = .5f;
	void DrawMarkdown(Tab& tab, DocumentPane& pane);
	void DrawJson(Tab& tab, const std::string& path);
	enum class CloseAction
	{
		None,
		SaveOnly,
		Tab,
		Window,
		Exit
	};

	bool RequestExit();
	std::string SaveWarning(const std::string& path);
	void RequestSave(const std::string& path);
	bool Save(const std::string& path);
	bool SaveAll();
	bool DiscardScript(const std::string& path);
	void Focus(const std::string& path, Tab& tab);
	void SyncScript(const std::string& path, Tab& tab);
	void DrawTabs(int index);
	void DrawDocument(DocumentPane& pane);
	void DropTab(const ImRect& room, float divider, bool split);
	void BuildLayout(ImGuiID root) override;
	void DrawTools() override;
	void DrawFiles();
	void DrawDocuments();
	void EditMenu(TextEditor& editor);
	void ViewMenu();
	void ScriptsMenu(bool script);
	void DrawSource(Tab& tab, const std::string& path);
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
	CloseAction pendingClose = CloseAction::None;
	bool allowQuit = false;

	bool minimap = true, wordWrap = true;
	TextEditor::Palette palette = TextEditor::GetDefaultPalette();
	ImGuiTextFilter fileFilter;

	std::string notice, description, findText, renameTo;
	std::string destination, request;
	double scan = 0, analyzeAt = 0;
	uint64_t observed = 0;
	Authoring::Json status, results = Authoring::Json::array(), choices = Authoring::Json::array();
	Authoring::Json api;
	std::string apiFilter, lastBuild;
	std::string shaderFilter;
	std::optional<Authoring::Language> command;
	bool showLocations = false;
};

namespace Inspector
{
}

// Entry points shared with the Inspector and Project.
namespace ScriptUI
{
	void Open(const std::string& path, int line = 0, int column = 0);
	void NewBehaviour(const std::string& folder);
	// Creates a script file and compiles the project in the background.
	Authoring::Result Create(const std::string& path);
	bool Property(const Authoring::Json& shape, Authoring::Json& value, const Authoring::Json& objects);
	ModuleScene& Scene();
	bool Report(const Authoring::Result& result);
	bool SetControl(Authoring::Control);
} // namespace ScriptUI
