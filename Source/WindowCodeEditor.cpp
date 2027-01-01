#include "ModuleUI.h"
#include "Application.h"
#include "WindowCodeEditor.h"
#include "ClipSource.h"
#include "ResourceAnimation.h"
#include "JsonDocument.h"
#include "ModuleEditor.h"
#include "LibraryFiles.h"
#include "ProjectCatalog.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ModuleScene.h"
#include "ShaderManager.h"
#include "ShaderAuthoring.h"
#include "RenderingPackage.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include "NumberField.h"
#include <algorithm>
#include <charconv>
#include <format>
#include <string_view>

using namespace Authoring;

namespace
{
	WindowCodeEditor& CodeEditor()
	{
		return *EditorProperties::Instance()->codeEditor;
	}

	// Resolve on use so removing a resource can never leave a dangling pointer in a tab.
	ResourceShader* ShaderResource(const std::string& id)
	{
		const std::map<std::string, Resource*>& resources = ResourceProperties::Instance()->resources;
		std::map<std::string, Resource*>::const_iterator it = resources.find(id);
		if (it == resources.end() || !it->second || it->second->GetType() != RESOURCE_TYPE::SHADER)
			return nullptr;
		return static_cast<ResourceShader*>(it->second);
	}

	Json ShaderDiagnostics(const std::string& path, const std::string& shaderId)
	{
		Json result = Json::array();
		auto append = [&](const ResourceShader& shader)
		{
			const std::string& message = shader.Problem();
			const std::string source = shader.GetAssetsFile();
			FileSystemProperties* files = FileSystemProperties::Instance();
			if (message.empty() || !files->CanUserRead(source))
				return;
			if (path != source && !ShaderManager::FailedInclude(shader, path))
				return;
			const size_t first = result.size();
			for (const ShaderAuthoring::Diagnostic& issue : ShaderAuthoring::Diagnostics(source, message))
			{
				// A user-supplied #line label cannot grant access to another file.
				if (issue.path != source && !ShaderManager::FailedInclude(shader, issue.path))
					continue;
				if (!files->CanUserRead(issue.path))
					continue;
				result.push_back({{"shader", shader.GetUUID()}, {"path", issue.path}, {"message", issue.message}, {"line", issue.line},
					{"column", issue.column}, {"severity", issue.severity}});
			}
			result.push_back({{"compiler", message}, {"source", source}, {"linked", result.size() != first}});
		};
		if (!shaderId.empty())
		{
			if (ResourceShader* shader = ShaderResource(shaderId))
				append(*shader);
		}
		else
		{
			for (const ResourceShader* shader : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
			{
				append(*shader);
			}
		}
		return result;
	}

	bool DirtyScripts()
	{
		for (const std::pair<const std::string, Document>& entry : GetProject().Buffers())
		{
			if (entry.second.Dirty())
				return true;
		}
		return false;
	}
} // namespace

namespace ScriptUI
{
	ModuleScene& Scene()
	{
		return CodeEditor().Scene();
	}
	bool Report(const Result& result)
	{
		return CodeEditor().Report(result);
	}
	bool SetControl(Control cmd)
	{
		return Report(GetProject().SetControl(Scene(), cmd));
	}
	void Open(const std::string& path, int line, int column)
	{
		CodeEditor().OpenScript(path, line, column);
	}
	void NewBehaviour(const std::string& folder)
	{
		CodeEditor().NewBehaviour(folder);
	}
	Result Create(const std::string& path)
	{
		return CodeEditor().CreateScript(path);
	}
} // namespace ScriptUI

WindowCodeEditor::WindowCodeEditor(Application& application) : PanelEditor("Code Editor"), app(application)
{
	AddPanel("Documents", [this]
	{
		DrawDocuments();
	}, ImGuiWindowFlags_NoScrollbar);
	AddPanel("Files", [this]
	{
		DrawFiles();
	});
	AddPanel("Results", [this]
	{
		DrawResults();
	});
}

void WindowCodeEditor::BuildLayout(ImGuiID root)
{
	ImGuiID documents = root;
	const ImGuiID files = ImGui::DockBuilderSplitNode(documents, ImGuiDir_Left, .21f, nullptr, &documents);
	const ImGuiID results = ImGui::DockBuilderSplitNode(documents, ImGuiDir_Down, .26f, nullptr, &documents);
	DockPanel("Files", files);
	DockPanel("Documents", documents);
	DockPanel("Results", results);
	for (const ImGuiID id : {files, documents, results})
	{
		ImGuiDockNode* node = ImGui::DockBuilderGetNode(id);
		node->SetLocalFlags(node->LocalFlags | ImGuiDockNodeFlags_HiddenTabBar);
	}
}

WindowCodeEditor::Tab::Tab(Kind kind) : kind(kind)
{
	const bool plain = kind == Kind::PlainText;
	if (IsHlsl())
		ShaderAuthoring::Configure(editor);
	else if (kind == Kind::Json)
		editor.SetLanguage(TextEditor::LookupLanguage("JSON"));
	else if (!plain)
	{
		editor.SetLanguage(TextEditor::LookupLanguage(kind == Kind::Markdown ? "Markdown" : "C#"));
	}
	editor.SetInsertSpacesOnTabs(false);
	editor.SetAutoIndentEnabled(!plain);
	editor.SetShowMatchingBrackets(true);
	editor.SetCompletePairedGlyphs(!plain);
	editor.SetShowCodeBlockLines(true);
	editor.SetLineFoldingEnabled(true);
	editor.SetShowLineNumbersEnabled(true);
	editor.SetSmoothScrollingEnabled(true);
	editor.SetTransactionCallback([this](const TextEditor::Changes&)
	{
		modified = true;
	});
}

void WindowCodeEditor::Start()
{
	Project& p = GetProject();
	if (Report(p.Refresh()) && !p.Buffers().empty() && !p.awaitingPublication && !p.Contained())
	{
		Report(p.Compile());
	}
}

ModuleScene& WindowCodeEditor::Scene() const
{
	return *app.scene;
}

bool WindowCodeEditor::Report(const Result& result)
{
	notice = result.ok ? "" : result.Message();
	if (!result.ok)
		LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
	return result.ok;
}

Result WindowCodeEditor::RefreshScripts()
{
	Project& project = GetProject();
	const uint64_t old = project.Version();
	const Result refreshed = project.Refresh();
	const bool changed = refreshed.ok && old != project.Version();
	if (changed && project.autoCompile && !project.awaitingPublication && !DirtyScripts() && !project.Contained())
	{
		Report(project.Compile());
	}
	return refreshed;
}

void WindowCodeEditor::PollProject()
{
	Project& p = GetProject();
	p.Poll();
	const double now = ImGui::GetTime();
	if (now >= scan)
	{
		scan = now + 1;
		const Result refreshed = RefreshScripts();
		if (!refreshed.ok)
			Report(refreshed);
	}
	if (observed != p.Version())
	{
		observed = p.Version();
		analyzeAt = now + .4;
	}
	status = p.Status();
	if (!p.Busy() && analyzeAt && now >= analyzeAt && status.at("requested") != observed)
	{
		analyzeAt = 0;
		Report(p.Compile(true, true));
		status = p.Status();
	}

	const std::string state = status.value("state", "");
	const std::string label = state + "    revision " + std::to_string(status.value("requested", uint64_t{}));
	if (lastBuild != label)
	{
		lastBuild = label;
		const LOG_TYPE type = state == "Failed" ? LOG_TYPE::ERRO : state == "Compiled" ? LOG_TYPE::SUCCESS : LOG_TYPE::ENGINE;
		LOG(type, "C# %s    %zu diagnostic(s)", label.c_str(), status.at("diagnostics").size());
	}

	std::erase_if(tabs, [&](const std::pair<const std::string, Tab>& item)
	{
		const std::string& path = item.first;
		const Tab& tab = item.second;
		if (tab.IsDocument())
			return false;
		return tab.IsScript() ? !p.Buffers().contains(path) : !ShaderResource(tab.shaderId);
	});
	if (!tabs.contains(focus))
		focus.clear();
}

void WindowCodeEditor::Focus(const std::string& path, Tab& tab)
{
	enabled = true;
	if (Docked() && selectTab)
		selectTab();
	RevealPanel("Documents");
	if (tab.pane < 0)
	{
		tab.pane = tabs.contains(activePath) && tabs.at(activePath).pane == 1 ? 1 : 0;
	}
	tab.background = false;
	focus = path;
	tab.editor.SetFocus();
}

// GetText adds a trailing newline to nonempty final lines. Keep document text exact.
static std::string DocumentText(const TextEditor& editor)
{
	return editor.GetSectionText({0, 0}, {editor.GetLineCount(), 0});
}

std::string WindowCodeEditor::Tab::Text() const
{
	return IsDocument() ? DocumentText(editor) : editor.GetText();
}

static void UseStylesheetLanguage(TextEditor& editor)
{
	static const TextEditor::Language language = []()
	{
		TextEditor::Language css;
		if (const TextEditor::Language* base = TextEditor::LookupLanguage("HLSL"))
			css = *base;
		css.name = "Lightsteam UI";
		css.preprocess = 0;
		css.singleLineComment.clear();
		css.keywords = {"background", "background-color", "color", "border-radius", "border-width", "border-color", "gap", "padding",
			"sound-hover", "sound-click", "sound-change", "sound-select", "sound-submit", "width", "height", "opacity", "font-size", "rotation",
			"scale", "fill", "x", "y", "transition", "var", "media", "import"};
		css.declarations = {"hover", "pressed", "disabled", "selected", "focused", "min-width", "max-width"};
		css.identifiers.clear();
		for (int i = UI_CANVAS; i <= UI_LISTVIEW; ++i)
			css.identifiers.insert(ComponentTypeToString(CO_TYPE(i)));
		return css;
	}();
	static const TextEditor::AutoCompleteConfig complete = []()
	{
		TextEditor::AutoCompleteConfig config;
		config.extraWordCodePoints = "-";
		config.callback = [](TextEditor::AutoCompleteState& state)
		{
			state.suggestions.clear();
			for (const std::unordered_set<std::string>* list : {&language.keywords, &language.declarations, &language.identifiers})
			{
				for (const std::string& term : *list)
					if (term.starts_with(state.searchTerm))
						state.suggestions.push_back(term);
			}
			std::sort(state.suggestions.begin(), state.suggestions.end());
		};
		return config;
	}();
	editor.SetLanguage(&language);
	editor.SetAutoCompleteConfig(&complete);
	editor.SetAutoIndentEnabled(true);
	editor.SetCompletePairedGlyphs(true);
}

WindowCodeEditor::Tab& WindowCodeEditor::DocumentTab(const std::string& path)
{
	if (std::map<std::string, Tab>::iterator it = tabs.find(path); it != tabs.end())
		return it->second;
	const std::string text = GameFiles::Read(Projects::FromUtf8(path));
	const std::filesystem::path extension = Projects::FromUtf8(path).extension();
	Tab::Kind kind = Tab::Kind::Markdown;
	if (!_wcsicmp(extension.c_str(), L".txt"))
		kind = Tab::Kind::PlainText;
	if (!_wcsicmp(extension.c_str(), L".shader") || !_wcsicmp(extension.c_str(), L".hlsl") || !_wcsicmp(extension.c_str(), L".hlsli"))
		kind = Tab::Kind::ShaderInclude;
	if (!_wcsicmp(extension.c_str(), L".json") ||
		(!extension.empty() && ModuleResources::GetResourceType(Projects::Utf8(extension).substr(1)) == RESOURCE_TYPE::ANIMATION_DATA))
		kind = Tab::Kind::Json;
	bool style = !_wcsicmp(extension.c_str(), L".lssui") || !_wcsicmp(extension.c_str(), L".uitheme");
	if (style)
		kind = Tab::Kind::PlainText;
	if (!_wcsicmp(extension.c_str(), L".spriteatlas") || !_wcsicmp(extension.c_str(), L".uianim"))
		kind = Tab::Kind::Json;
	Tab& tab = tabs.try_emplace(path, kind).first->second;
	if (style)
	{
		for (const std::pair<const std::string, Resource*>& entry : ResourceProperties::Instance()->resources)
			if (entry.second && entry.second->GetAssetsFile() == path)
				tab.shaderId = entry.first;
		UseStylesheetLanguage(tab.editor);
	}
	tab.editor.SetText(text);
	if (path.starts_with(RenderingPackage::root))
		tab.editor.SetReadOnlyEnabled(true);
	tab.savedText = tab.Text();
	if (kind == Tab::Kind::Json)
		tab.ValidateJson();
	return tab;
}

static bool StyleValue(const std::string& name, std::string& value)
{
	if ((value.size() == 7 || value.size() == 9) && value.front() == '#')
	{
		float rgba[4] = {1, 1, 1, 1};
		for (size_t i = 0; i < value.size() / 2; ++i)
		{
			unsigned byte = 0;
			const char* begin = value.data() + 1 + i * 2;
			if (std::from_chars(begin, begin + 2, byte, 16).ptr != begin + 2)
				return false;
			rgba[i] = byte / 255.f;
		}
		if (!ImGui::ColorEdit4(name.c_str(), rgba, ImGuiColorEditFlags_AlphaBar))
			return false;
		auto channel = [&](int i)
		{
			return int(std::clamp(rgba[i], 0.f, 1.f) * 255.f + .5f);
		};
		value = std::format("#{:02x}{:02x}{:02x}{:02x}", channel(0), channel(1), channel(2), channel(3));
		return true;
	}
	char* end = nullptr;
	float number = strtof(value.c_str(), &end);
	if (end == value.c_str() || !std::isfinite(number))
		return ImGui::InputText(name.c_str(), &value, ImGuiInputTextFlags_EnterReturnsTrue);
	std::string suffix = end;
	if (!ImGui::DragNumber(name.c_str(), &number, .05f, -100000, 100000, "", ImGuiSliderFlags_AlwaysClamp))
		return false;
	value = std::format("{}", number) + suffix;
	return true;
}

void WindowCodeEditor::InspectStyle(const std::string& path, bool writable)
{
	if (!tabs.contains(path) || tabs.at(path).background)
	{
		if (ImGui::Button("Edit style properties"))
			OpenDocument(path);
		return;
	}
	Tab& tab = tabs.at(path);
	std::string text = tab.Text();
	std::vector<UI::Declaration> declarations;
	try
	{
		UI::Parse(text, &declarations);
	}
	catch (const std::exception& e)
	{
		ImGui::TextWrapped("Correct the stylesheet in Code Editor. %s", e.what());
		return;
	}
	ImGui::SeparatorText("Style properties");
	ImGui::BeginDisabled(!writable);
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .52f);
	std::string previous;
	bool edited = false;
	for (size_t i = 0; i < declarations.size(); ++i)
	{
		const UI::Declaration& field = declarations[i];
		if (field.selector != previous)
		{
			ImGui::TextWrapped("%s", field.selector.c_str());
			previous = field.selector;
		}
		ImGui::PushID(int(i));
		std::string value = text.substr(field.offset, field.length);
		edited = StyleValue(field.property, value);
		ImGui::PopID();
		if (edited)
		{
			text.replace(field.offset, field.length, value);
			break;
		}
	}
	static const char* properties[] = {"background-color", "color", "border-color", "border-width", "border-radius", "font-size", "padding",
		"gap", "x", "y", "width", "height", "rotation", "scale", "opacity", "fill", "transition"};
	ImGui::InputText("Selector", &tab.selector);
	ImGui::Combo("Property", &tab.styleProperty, properties, IM_ARRAYSIZE(properties));
	if (ImGui::Button("Add rule") && !tab.selector.empty())
	{
		const char* value = tab.styleProperty < 3 ? "#ffffff" : "1";
		text += std::format("\n{} {{ {}: {}; }}\n", tab.selector, properties[tab.styleProperty], value);
		edited = true;
	}
	if (edited)
	{
		notice = app.ui->styles.Edit(tab.shaderId, text);
		if (notice.empty())
		{
			tab.editor.ReplacePreservingView(text);
			tab.fileDirty = tab.Text() != tab.savedText;
			tab.compilationError = false;
		}
	}
	ImGui::SameLine();
	if (ImGui::Button(tab.fileDirty ? "Save *" : "Save"))
		Save(path);
	ImGui::PopItemWidth();
	ImGui::EndDisabled();
}

void WindowCodeEditor::OpenDocument(const std::string& path, bool reading)
{
	try
	{
		Tab& tab = DocumentTab(path);
		if (reading)
			tab.view = Tab::View::Preview;
		Focus(path, tab);
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Cannot open document: %s", e.what());
	}
}

void WindowCodeEditor::OpenShader(const std::string& uuid)
{
	ResourceShader* shader = ShaderResource(uuid);
	if (!shader)
	{
		LOG(LOG_TYPE::ERRO, "Shader unavailable: %s", uuid.c_str());
		return;
	}
	const std::string path = shader->GetAssetsFile();
	if (!tabs.contains(path))
	{
		try
		{
			std::string text = GameFiles::Read(Projects::FromUtf8(path));
			Tab& tab = tabs.try_emplace(path, Tab::Kind::Shader).first->second;
			tab.shaderId = uuid;
			tab.editor.SetText(text);
			tab.savedText = tab.Text();
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Cannot open shader: %s", e.what());
			return;
		}
	}
	Focus(path, tabs.at(path));
}

void WindowCodeEditor::AssetMoved(const std::string& from, const std::string& to, bool background)
{
	// Extract the map node so editor state and the tab's callbacks stay together.
	const auto remap = [&](std::string& path)
	{
		if (LibraryFiles::Contains(from, path))
			path.replace(0, from.size(), to);
	};
	for (std::map<std::string, Tab>::iterator it = tabs.begin(); it != tabs.end();)
	{
		std::map<std::string, Tab>::iterator current = it++;
		if (!LibraryFiles::Contains(from, current->first))
			continue;
		std::map<std::string, Tab>::node_type tab = tabs.extract(current);
		remap(tab.key());
		tabs.insert(std::move(tab));
	}
	const bool activeMoved = LibraryFiles::Contains(from, activePath);
	remap(activePath);
	for (DocumentPane& pane : panes)
		remap(pane.path);
	remap(focus);
	remap(closing);
	if (activeMoved && !background)
		focus = activePath;
}

bool WindowCodeEditor::PrepareDeleteDocument(const std::string& path)
{
	std::map<std::string, Tab>::iterator it = tabs.find(path);
	if (it == tabs.end() || it->second.IsScript())
		return true;
	if (it->second.fileDirty)
	{
		Focus(path, it->second);
		notice = "Save or discard edits before deleting " + path;
		LOG(LOG_TYPE::ATTENTION, "%s", notice.c_str());
		return false;
	}
	tabs.erase(it);
	return true;
}

void WindowCodeEditor::SyncScript(const std::string& path, Tab& tab)
{
	const Document& doc = GetProject().Buffers().at(path);
	if (tab.revision == doc.revision)
		return;
	if (!tab.revision)
	{
		tab.editor.SetText(doc.text);
	}
	else if (tab.Text() != doc.text)
	{
		tab.editor.ReplacePreservingView(doc.text);
	}
	tab.revision = doc.revision;
	tab.modified = false;
}

void WindowCodeEditor::OpenScript(const std::string& path, int line, int column)
{
	if (!GetProject().Buffers().contains(path))
	{
		notice = "Source unavailable: " + path;
		LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
		return;
	}
	Tab& tab = tabs.try_emplace(path, Tab::Kind::Script).first->second;
	SyncScript(path, tab);
	if (line > 0)
		tab.editor.SetCursor({size_t(line - 1), size_t(std::max(0, column - 1))});
	Focus(path, tab);
}

bool WindowCodeEditor::Tab::Dirty(const std::string& path) const
{
	if (!IsScript())
		return fileDirty;
	std::map<std::string, Document>::const_iterator it = GetProject().Buffers().find(path);
	return it != GetProject().Buffers().end() && it->second.Dirty();
}

bool WindowCodeEditor::Dirty() const
{
	if (DirtyScripts())
		return true;
	for (const std::pair<const std::string, Tab>& entry : tabs)
	{
		if (entry.second.fileDirty)
			return true;
	}
	return false;
}

void WindowCodeEditor::Tab::ValidateJson()
{
	jsonError = JsonDocument::Validate(Text(), &editor);
	validateAt = 0;
}

// An empty path means Save All. Check every affected buffer before writing any.
std::string WindowCodeEditor::SaveWarning(const std::string& path)
{
	std::string warning;
	for (std::pair<const std::string, Tab>& entry : tabs)
	{
		const std::string& file = entry.first;
		Tab& tab = entry.second;
		if (tab.kind != Tab::Kind::Json || (path.empty() ? !tab.fileDirty : path != file))
			continue;
		if (tab.validateAt || tab.modified)
			tab.ValidateJson();
		if (!tab.jsonError.empty())
			warning += file + " - " + tab.jsonError + "\n";
	}
	return warning;
}

void WindowCodeEditor::RequestSave(const std::string& path)
{
	if (!SaveWarning(path).empty())
	{
		closing = path;
		pendingClose = CloseAction::SaveOnly;
	}
	else if (path.empty())
		SaveAll();
	else
		Save(path);
}

bool WindowCodeEditor::Save(const std::string& path)
{
	Tab& tab = tabs.at(path);
	if (!FileSystemProperties::Instance()->CanUserWrite(path))
	{
		tab.saveError = true;
		notice = "Cannot save " + path + ": the folder is read-only.";
		LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
		return false;
	}
	if (tab.IsScript())
		return Report(GetProject().Save(path, tab.revision));

	if (tab.IsDocument())
	{
		try
		{
			const std::filesystem::path file = Projects::FromUtf8(path);
			TextEditor disk;
			disk.SetText(GameFiles::Read(file));
			if (DocumentText(disk) != tab.savedText)
			{
				throw std::runtime_error("File changed on disk. Reopen it before saving.");
			}
			const std::string text = tab.Text();
			if (!tab.shaderId.empty())
			{
				const std::string error = app.ui->styles.Edit(tab.shaderId, text);
				tab.compilationError = !error.empty();
				if (tab.compilationError)
					throw std::runtime_error(error);
			}
			GameFiles::Replace(file, text);
			if (ResourceAnimation::IsClipFile(path))
			{
				ProjectFolder* folder = LibraryFiles::FindFolder(Projects::Utf8(file.parent_path()));
				const ProjectItem* item = folder ? folder->GetFile(path) : nullptr;
				if (item)
					ClipAssets::Saved(item->resUuid);
			}
			if (!_wcsicmp(file.extension().c_str(), L".uianim"))
			{
				for (const std::pair<const std::string, Resource*>& entry : ResourceProperties::Instance()->resources)
					if (entry.second && entry.second->GetAssetsFile() == path)
						app.ui->styles.Invalidate(entry.first);
			}
			if (!_wcsicmp(file.extension().c_str(), L".spriteatlas"))
				Resource::NotifyChanged();
			tab.savedText = text;
			tab.fileDirty = tab.saveError = false;
			notice.clear();
			return true;
		}
		catch (const std::exception& e)
		{
			tab.saveError = true;
			notice = "Cannot save " + path + ": " + e.what();
			LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
			return false;
		}
	}
	ResourceShader* shader = ShaderResource(tab.shaderId);
	try
	{
		TextEditor disk;
		disk.SetText(GameFiles::Read(Projects::FromUtf8(path)));
		if (disk.GetText() != tab.savedText)
			throw std::runtime_error("Shader changed on disk. Reload before saving.");
	}
	catch (const std::exception& e)
	{
		notice = e.what();
		tab.saveError = true;
		return false;
	}
	std::string text = tab.Text();
	tab.saveError = !shader || !ShaderManager::SaveSource(shader, text);
	if (tab.saveError)
	{
		notice = "Cannot save " + path + ". Check Console.";
		return false;
	}
	notice.clear();
	tab.savedText = std::move(text);
	tab.fileDirty = false;
	tab.compilationError = ShaderManager::ImportToProject(shader);
	return true;
}

bool WindowCodeEditor::SaveAll()
{
	if (!Report(GetProject().SaveAll()))
		return false;
	for (const std::pair<const std::string, Tab>& entry : tabs)
	{
		if (entry.second.fileDirty && !Save(entry.first))
			return false;
	}
	return true;
}

std::vector<std::string> WindowCodeEditor::UnsavedPaths() const
{
	std::vector<std::string> paths;
	for (const std::pair<const std::string, Document>& entry : GetProject().Buffers())
	{
		if (entry.second.Dirty())
			paths.push_back(entry.first);
	}
	for (const std::pair<const std::string, Tab>& entry : tabs)
	{
		if (!entry.second.IsScript() && entry.second.fileDirty)
			paths.push_back(entry.first);
	}
	return paths;
}

bool WindowCodeEditor::SaveForClose(const std::string& path, std::string& message)
{
	const std::string warning = SaveWarning(path);
	if (!warning.empty())
	{
		message = "Invalid JSON: " + warning;
		return false;
	}
	std::map<std::string, Tab>::iterator found = tabs.find(path);
	if (found != tabs.end())
	{
		if (!found->second.Dirty(path))
			return true;
		if (Save(path))
			return true;
		message = notice.empty() ? "Cannot save " + path + "." : notice;
		return false;
	}
	const std::map<std::string, Document>& buffers = GetProject().Buffers();
	std::map<std::string, Document>::const_iterator buffer = buffers.find(path);
	if (buffer == buffers.end() || !buffer->second.Dirty())
		return true;
	const Result result = GetProject().Save(path, buffer->second.revision);
	if (!result.ok)
	{
		message = result.Message();
		return false;
	}
	return true;
}

void WindowCodeEditor::DiscardForClose(const std::string& path)
{
	std::map<std::string, Tab>::iterator found = tabs.find(path);
	if (found == tabs.end())
	{
		if (GetProject().Buffers().contains(path))
			DiscardScript(path);
		return;
	}
	if (found->second.IsScript())
		DiscardScript(path);
	tabs.erase(found);
	if (focus == path)
		focus.clear();
	if (activePath == path)
		activePath.clear();
}

bool WindowCodeEditor::DiscardScript(const std::string& path)
{
	const std::map<std::string, Document>& buffers = GetProject().Buffers();
	return !buffers.contains(path) || Report(GetProject().Reload(path, buffers.at(path).revision));
}

bool WindowCodeEditor::RequestExit()
{
	if (allowQuit || !Dirty())
		return true;
	pendingClose = CloseAction::Exit;
	closing.clear();
	return false;
}

void WindowCodeEditor::EditMenu(TextEditor& editor)
{
	bool ro = editor.IsReadOnlyEnabled();

	if (ImGui::MenuItem("Undo", "Ctrl+Z", nullptr, !ro && editor.CanUndo()))
		editor.Undo();
	if (ImGui::MenuItem("Redo", "Ctrl+Y", nullptr, !ro && editor.CanRedo()))
		editor.Redo();

	ImGui::Separator();

	if (ImGui::MenuItem("Copy", "Ctrl+C", nullptr, editor.AnyCursorHasSelection()))
		editor.Copy();
	if (ImGui::MenuItem("Cut", "Ctrl+X", nullptr, !ro && editor.AnyCursorHasSelection()))
		editor.Cut();
	if (ImGui::MenuItem("Delete", "Del", nullptr, !ro && editor.AnyCursorHasSelection()))
	{
		editor.FilterSelections([](std::string_view)
		{
			return std::string{};
		});
	}
	if (ImGui::MenuItem("Paste", "Ctrl+V", nullptr, !ro && ImGui::GetClipboardText() != nullptr))
		editor.Paste();

	ImGui::Separator();

	if (ImGui::MenuItem("Select all", "Ctrl+A"))
		editor.SelectAll();

	if (ImGui::MenuItem("Find / Replace", "Ctrl+F"))
		editor.OpenFindReplaceWindow();
}

void WindowCodeEditor::ViewMenu()
{
	ImGui::MenuItem("Minimap", nullptr, &minimap);
	ImGui::MenuItem("Word wrap", nullptr, &wordWrap);
	ImGui::MenuItem("Show whitespace", nullptr, &showWhitespace);
	ImGui::Separator();
	if (ImGui::MenuItem("Dark palette"))
		palette = TextEditor::GetDarkPalette();
	if (ImGui::MenuItem("Light palette"))
		palette = TextEditor::GetLightPalette();
	if (ImGui::MenuItem("Retro blue palette"))
	{
		palette = TextEditor::GetDarkPalette();
		using Color = TextEditor::Color;
		auto set = [&](Color color, ImU32 value)
		{
			palette[static_cast<size_t>(color)] = value;
		};
		set(Color::text, 0xff00ffff);
		set(Color::keyword, 0xffffff00);
		set(Color::declaration, 0xffffffff);
		set(Color::number, 0xff00ff00);
		set(Color::string, 0xff808000);
		set(Color::punctuation, 0xffffffff);
		set(Color::preprocessor, 0xff008000);
		set(Color::identifier, 0xff00ffff);
		set(Color::comment, 0xff808080);
		set(Color::background, 0xff800000);
		set(Color::cursor, 0xff0080ff);
		set(Color::selection, 0x80ffff00);
		set(Color::lineNumber, 0xff808000);
		set(Color::currentLineHighlight, 0x40000000);
		set(Color::currentLineHighlightBorder, 0x40000000);
	}
}

void WindowCodeEditor::ScriptsMenu(bool script)
{
	Project& p = GetProject();
	if (ImGui::MenuItem("Compile Scripts"))
	{
		Report(p.Compile());
		RevealPanel("Results");
	}
	if (ImGui::MenuItem("Compile on save", nullptr, p.autoCompile))
		p.SetAutoCompile(!p.autoCompile);
	if (ImGui::BeginMenu("Search project"))
	{
		bool enter = ImGui::InputTextWithHint("##search", "Search all scripts", &findText, ImGuiInputTextFlags_EnterReturnsTrue);
		if (ImGui::MenuItem("Search") || enter)
		{
			results = p.Search(findText);
			description = std::to_string(results.size()) + " location(s)";
			showLocations = true;
			RevealPanel("Results");
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndMenu();
	}
	ImGui::Separator();
	ImGui::BeginDisabled(!script);
	if (ImGui::MenuItem("Format"))
		command = Language::Format;
	if (ImGui::MenuItem("Suggest", "Ctrl+Space"))
		command = Language::Complete;
	if (ImGui::MenuItem("Signature", "Ctrl+Shift+Space"))
		command = Language::Signature;
	if (ImGui::MenuItem("Definition", "F12"))
		command = Language::Definition;
	if (ImGui::MenuItem("References", "Shift+F12"))
		command = Language::References;
	if (ImGui::BeginMenu("Rename"))
	{
		bool enter = ImGui::InputTextWithHint("##rename", "New symbol", &renameTo, ImGuiInputTextFlags_EnterReturnsTrue);
		if (ImGui::MenuItem("Rename symbol") || enter)
		{
			command = Language::Rename;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndMenu();
	}
	ImGui::EndDisabled();
}

void WindowCodeEditor::DrawFiles()
{
	ImGui::SetNextItemWidth(-1);
	if (ImGui::InputTextWithHint("##Filter", "Filter files", fileFilter.InputBuf, sizeof(fileFilter.InputBuf)))
	{
		fileFilter.Build();
	}
	const auto choose = [this](const std::string& path)
	{
		if (!fileFilter.PassFilter(path.c_str()))
			return false;
		const std::string title = Projects::Utf8(Projects::FromUtf8(path).filename()) + "###" + path;
		const bool pressed = ImGui::Selectable(title.c_str(), path == activePath);
		ImGui::SetItemTooltip("%s", path.c_str());
		return pressed;
	};
	const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen;
	if (ImGui::CollapsingHeader("Scripts", flags))
	{
		for (const std::pair<const std::string, Document>& entry : GetProject().Buffers())
		{
			if (choose(entry.first))
				OpenScript(entry.first);
		}
	}
	ResourceProperties* resources = ResourceProperties::Instance();
	FileSystemProperties* files = FileSystemProperties::Instance();
	if (ImGui::CollapsingHeader("Documents", flags))
	{
		for (const std::pair<const std::string, Resource*>& entry : resources->resources)
		{
			Resource* resource = entry.second;
			if (!resource || (!IsEditorDocument(resource->GetType()) && resource->GetType() != RESOURCE_TYPE::ANIMATION_DATA))
				continue;
			const std::string path = resource->GetAssetsFile();
			if (files->IsAssetPath(path) && files->CanUserRead(path) && choose(path))
				OpenDocument(path);
		}
	}
	if (ImGui::CollapsingHeader("Shaders", flags))
	{
		for (const std::pair<const std::string, Resource*>& entry : resources->resources)
		{
			Resource* resource = entry.second;
			if (!resource || resource->GetType() != RESOURCE_TYPE::SHADER)
				continue;
			const std::string path = resource->GetAssetsFile();
			if (files->CanUserRead(path) && choose(path))
				OpenShader(entry.first);
		}
	}
}

void WindowCodeEditor::DrawTools()
{
	Tab* tab = tabs.contains(activePath) ? &tabs.at(activePath) : nullptr;
	const bool writable = tab && !tab->editor.IsReadOnlyEnabled();
	const auto beginMenu = [this](const char* label, bool enabled = true)
	{
		if (!Docked())
			return ImGui::BeginMenu(label, enabled);
		ImGui::BeginDisabled(!enabled);
		if (ImGui::Button(label))
			ImGui::OpenPopup(label);
		ImGui::EndDisabled();
		return ImGui::BeginPopup(label);
	};
	const auto endMenu = [this]
	{
		if (Docked())
			ImGui::EndPopup();
		else
			ImGui::EndMenu();
	};
	if (beginMenu("File"))
	{
		if (ImGui::MenuItem("New behaviour..."))
			NewBehaviour("Assets");
		if (ImGui::MenuItem("Open..."))
			RevealPanel("Files");
		ImGui::Separator();
		if (ImGui::MenuItem("Save", "Ctrl+S", false, writable))
			RequestSave(activePath);
		if (ImGui::MenuItem("Save All", "Ctrl+Shift+S"))
			RequestSave({});
		endMenu();
	}
	ImGui::SameLine();
	if (beginMenu("Edit", tab != nullptr))
	{
		if (tab)
			EditMenu(tab->editor);
		endMenu();
	}
	ImGui::SameLine();
	if (beginMenu("View"))
	{
		for (const char* title : {"Files", "Documents", "Results"})
		{
			if (ImGui::MenuItem(title))
				RevealPanel(title);
		}
		ImGui::Separator();
		ViewMenu();
		endMenu();
	}
	ImGui::SameLine();
	if (beginMenu("Scripts"))
	{
		ScriptsMenu(tab && tab->IsScript());
		endMenu();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(!writable);
	if (ImGui::Button("Save"))
		RequestSave(activePath);
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Compile Scripts"))
	{
		Report(GetProject().Compile());
		RevealPanel("Results");
	}
	if (Owns(ImGui::GetCurrentContext()->NavWindow) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
	{
		if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S))
			RequestSave({});
		if (writable && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
			RequestSave(activePath);
	}
}

void WindowCodeEditor::DrawTabs(int index)
{
	DocumentPane& pane = panes[index];
	std::string selected, close;
	if (ImGui::BeginTabBar("Documents", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
	{
		for (std::pair<const std::string, Tab>& entry : tabs)
		{
			const std::string& path = entry.first;
			Tab& tab = entry.second;
			if (tab.background || tab.pane != index)
				continue;
			const bool dirty = tab.Dirty(path);
			std::string title = Projects::Utf8(Projects::FromUtf8(path).filename());
			if (dirty)
				title += " *";
			title += "###" + path;
			ImGuiTabItemFlags flags = dirty ? ImGuiTabItemFlags_NoAssumedClosure : 0;
			if (focus == path)
				flags |= ImGuiTabItemFlags_SetSelected;
			bool keep = true;
			if (ImGui::BeginTabItem(title.c_str(), &keep, flags))
			{
				selected = path;
				if (focus == path)
				{
					focus.clear();
					ImGui::SetWindowFocus();
					tab.editor.SetFocus();
				}
				ImGui::EndTabItem();
			}
			if (ImGui::GetMousePos().y > ImGui::GetItemRectMax().y || ImGui::GetDragDropPayload())
			{
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload("CodeDocument", path.c_str(), path.size() + 1);
					ImGui::TextUnformatted(path.c_str());
					ImGui::EndDragDropSource();
				}
			}
			if (!keep)
			{
				if (dirty)
				{
					closing = path;
					pendingClose = CloseAction::Tab;
				}
				else
				{
					close = path;
				}
			}
		}
		ImGui::EndTabBar();
	}
	if (!close.empty())
	{
		tabs.erase(close);
		if (selected == close)
			selected.clear();
	}
	const bool changed = pane.path != selected;
	if (changed)
	{
		pane.preview.Reset();
		pane.path = selected;
	}
	if (!selected.empty() && (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) || !tabs.contains(activePath)))
	{
		if (changed)
			tabs.at(selected).editor.SetFocus();
		if (activePath != selected)
			description.clear();
		activePath = selected;
	}
}

void WindowCodeEditor::DrawSource(Tab& tab, const std::string& path)
{
	const float height = std::max(1.0f, ImGui::GetContentRegionAvail().y);
	ImGuiColorTextEditUtilities& editor = tab.editor;
	if (editor.GetPalette() != palette)
		editor.SetPalette(palette);
	editor.SetShowMiniMapEnabled(minimap);
	editor.SetWordWrapEnabled(wordWrap);
	editor.SetShowWhitespacesEnabled(showWhitespace);
	if (tab.IsScript() || tab.IsHlsl())
	{
		const Json shaderProblems = tab.IsHlsl() ? ShaderDiagnostics(path, tab.shaderId) : Json::array();
		const Json& marks = tab.IsScript() && status.at("requested") == GetProject().Version() ? status.at("diagnostics") : shaderProblems;
		if (tab.markers != marks)
		{
			tab.markers = marks;
			editor.ClearSquiggles();
			for (const Json& item : marks)
			{
				if (tab.fileDirty || item.value("path", "") != path)
					continue;
				size_t l = item.value("line", 1) - 1, c = item.value("column", 1) - 1;
				if (l >= editor.GetLineCount())
					continue;
				const bool error = item.at("severity") == "Error" || item.at("severity") == "error" || item.at("severity") == "fatal error";
				editor.AddSquiggle({l, c}, {l, std::max(c + 1, size_t(item.value("endColumn", 1) - 1))}, 1,
					error ? IM_COL32(255, 87, 67, 255) : IM_COL32(255, 192, 60, 255), item.value("message", ""));
			}
		}
	}

	ImGui::PushID(path.c_str());
	editor.Render("TextEditor", {0, height});
	ImGui::PopID();
	if (tab.IsScript() && ImGui::IsItemVisible())
		DrawSuggestions(editor);
	if (tab.modified)
	{
		tab.modified = false;
		std::string text = tab.Text();
		if (tab.IsScript())
		{
			Project& p = GetProject();
			if (Report(p.Edit(path, tab.revision, std::move(text))))
			{
				tab.revision = p.Buffers().at(path).revision;
			}
		}
		else
		{
			tab.fileDirty = text != tab.savedText;
			if (tab.IsHlsl())
			{
				tab.markers.clear();
				editor.ClearSquiggles();
			}
			if (tab.IsDocument() && !tab.shaderId.empty())
			{
				notice = app.ui->styles.Edit(tab.shaderId, text);
				tab.compilationError = !notice.empty();
			}
			if (tab.kind == Tab::Kind::Json)
			{
				tab.validateAt = ImGui::GetTime() + .3;
				editor.ClearSquiggles();
			}
		}
		description.clear();
	}
}

void WindowCodeEditor::DrawDocuments()
{
	int count[2] = {};
	for (std::pair<const std::string, Tab>& entry : tabs)
	{
		Tab& tab = entry.second;
		if (tab.background)
			continue;
		if (tab.pane < 0)
			tab.pane = 0;
		++count[tab.pane];
	}
	if (!count[0] && count[1])
	{
		for (std::pair<const std::string, Tab>& entry : tabs)
		{
			if (!entry.second.background)
				entry.second.pane = 0;
		}
		count[0] = count[1];
		count[1] = 0;
		if (focus.empty() && tabs.contains(panes[1].path))
			focus = panes[1].path;
	}
	const bool split = count[1] > 0;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 size = ImGui::GetContentRegionAvail();
	const ImRect room(origin, {origin.x + size.x, origin.y + size.y});
	const float grip = 5;
	const float width = std::max(2.f, size.x - grip);
	float left = std::floor(width * splitRatio);
	if (split)
	{
		float right = width - left;
		const float minimum = std::min(width * .35f, 140.f);
		const ImRect bar({origin.x + left, origin.y}, {origin.x + left + grip, room.Max.y});
		if (ImGui::SplitterBehavior(
				bar, ImGui::GetID("##Split"), ImGuiAxis_X, &left, &right, minimum, minimum, 2, 0, ImGui::GetColorU32(ImGuiCol_Separator)))
		{
			splitRatio = left / width;
		}
	}
	else
	{
		panes[1].path.clear();
	}
	const int paneCount = split ? 2 : 1;
	for (int index = 0; index < paneCount; ++index)
	{
		if (index)
			ImGui::SameLine(0, grip);
		const float column = split && index == 0 ? left : 0;
		if (ImGui::BeginChild(index ? "##Right" : "##Left", {column, 0}, 0, ImGuiWindowFlags_NoScrollbar))
		{
			DrawTabs(index);
			DrawDocument(panes[index]);
		}
		ImGui::EndChild();
	}
	if (count[0] + count[1] > 1)
		DropTab(room, origin.x + (split ? left : size.x * .5f), split);
	if (!tabs.contains(activePath))
		activePath.clear();
}

void WindowCodeEditor::DropTab(const ImRect& room, float divider, bool split)
{
	if (!ImGui::BeginDragDropTargetCustom(room, ImGui::GetID("##DocumentDrop")))
		return;
	const ImGuiDragDropFlags flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CodeDocument", flags))
	{
		const std::string path = static_cast<const char*>(payload->Data);
		const int side = ImGui::GetMousePos().x < divider ? 0 : 1;
		if (tabs.contains(path) && (!split || tabs.at(path).pane != side))
		{
			ImRect target = room;
			if (side)
				target.Min.x = divider;
			else
				target.Max.x = divider;
			ImDrawList* draw = ImGui::GetForegroundDrawList(ImGui::GetWindowViewport());
			draw->AddRectFilled(target.Min, target.Max, ImGui::GetColorU32(ImGuiCol_DockingPreview, .45f));
			draw->AddRect(target.Min, target.Max, ImGui::GetColorU32(ImGuiCol_DockingPreview));
			if (payload->IsDelivery())
			{
				if (!split && !side)
				{
					for (std::pair<const std::string, Tab>& entry : tabs)
					{
						if (!entry.second.background)
							entry.second.pane = 1;
					}
				}
				Tab& tab = tabs.at(path);
				tab.pane = side;
				focus = path;
				activePath = path;
				tab.editor.SetFocus();
			}
		}
	}
	ImGui::EndDragDropTarget();
}

void WindowCodeEditor::DrawDocument(DocumentPane& pane)
{
	const std::string& path = pane.path;
	Tab* tab = tabs.contains(path) ? &tabs.at(path) : nullptr;
	if (tab && tab->IsScript())
	{
		if (!GetProject().Buffers().contains(path))
			return;
		SyncScript(path, *tab);
	}
	const bool script = tab && tab->IsScript();
	if (script)
	{
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
		{
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space))
				command = Language::Complete;
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Space))
			{
				command = Language::Signature;
			}
			if (ImGui::IsKeyChordPressed(ImGuiKey_F12))
				command = Language::Definition;
			if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F12))
				command = Language::References;
		}
		if (command && activePath == path)
		{
			Query(*command);
			command.reset();
			SyncScript(path, *tab);
		}
		if (GetProject().Buffers().at(path).conflict)
		{
			ImGui::TextColored({1, .62f, .34f, 1}, "Disk changed. Copy local edits or reload from disk.");
			if (ImGui::SmallButton("Reload and discard local edits"))
			{
				closing = path;
				pendingClose = CloseAction::Tab;
			}
		}
	}

	if (tab)
	{
		ImGuiColorTextEditUtilities& editor = tab->editor;
		if (tab->kind == Tab::Kind::Shader)
		{
			const ResourceShader* shader = ShaderResource(tab->shaderId);
			tab->compilationError = shader && !shader->Problem().empty();
		}
		if (tab->IsHlsl())
		{
			if (editor.IsReadOnlyEnabled())
				ImGui::TextDisabled("Read-only package");
			else
				ShaderAuthoring::DrawSnippets(editor);
			ImGui::SameLine();
			const bool shortcut = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyChordPressed(ImGuiKey_F12);
			if (ImGui::SmallButton("Definition (F12)") || shortcut)
			{
				const std::string word = editor.GetWord(editor.GetMainCursorPosition());
				if (const ShaderAuthoring::Definition* location = ShaderAuthoring::FindDefinition(word))
				{
					OpenDocument(location->path);
					if (std::map<std::string, Tab>::iterator target = tabs.find(location->path); target != tabs.end())
						target->second.editor.SetCursor({size_t(location->line - 1), 0});
				}
				else
					notice = "No shader library definition for " + word;
			}
			ImGui::SameLine();
		}
		const TextEditor::DocPos pos = editor.GetCurrentCursorPosition();
		ImGui::Text("%6zu/%-6zu %6zu lines  | %s | %s | %s | %s%s", pos.line + 1, pos.index + 1, editor.GetLineCount(),
			editor.IsOverwriteEnabled() ? "Ovr" : "Ins", editor.CanUndo() ? "Und" : " ",
			tab->kind == Tab::Kind::PlainText && tab->shaderId.empty() ? "Plain Text" : editor.GetLanguageName().c_str(), path.c_str(),
			script && !GameTime::IsStopped() ? "   Changes apply on next Play" : "");
		if (tab->saveError)
		{
			ImGui::TextColored({1, 0, 0, 1}, "Save failed. Check Console.");
		}
		else if (tab->compilationError)
		{
			if (tab->IsDocument())
				ImGui::TextColored({1, 0, 0, 1}, "Invalid stylesheet. Showing the last valid version.");
			else
				ImGui::TextColored({1, 0, 0, 1}, "Compilation error. See Problems for details.");
		}
	}

	if (tab && tab->kind == Tab::Kind::Json)
		DrawJson(*tab, path);
	else if (tab && tab->kind == Tab::Kind::Markdown)
		DrawMarkdown(*tab, pane);
	else if (tab)
		DrawSource(*tab, path);
	else
	{
		ImGui::TextDisabled("Open a file from Files or the Library.");
		if (ImGui::Button("New behaviour..."))
			NewBehaviour("Assets");
	}
}

void WindowCodeEditor::DrawJson(Tab& tab, const std::string& path)
{
	if (tab.validateAt && ImGui::GetTime() >= tab.validateAt)
		tab.ValidateJson();
	ImGui::BeginDisabled(tab.validateAt || !tab.jsonError.empty());
	const bool format = ImGui::Button("Format JSON");
	ImGui::SameLine();
	const bool minify = ImGui::Button("Minify JSON");
	ImGui::EndDisabled();
	if (format || minify)
		JsonDocument::Format(tab.editor, minify);
	if (tab.validateAt)
		ImGui::TextDisabled("Checking JSON...");
	else
		JsonDocument::Status(tab.jsonError);
	DrawSource(tab, path);
}

void WindowCodeEditor::DrawMarkdown(Tab& tab, DocumentPane& pane)
{
	const std::string& path = pane.path;
	EmberTranscript& preview = pane.preview;
	using View = Tab::View;
	if (ImGui::RadioButton("Source", tab.view == View::Source))
		tab.view = View::Source;
	ImGui::SameLine();
	if (ImGui::RadioButton("Split", tab.view == View::Split))
		tab.view = View::Split;
	ImGui::SameLine();
	if (ImGui::RadioButton("Preview", tab.view == View::Preview))
		tab.view = View::Preview;

	if (tab.view != View::Preview)
	{
		const float width = tab.view == View::Split ? ImGui::GetContentRegionAvail().x * .5f : 0;
		if (ImGui::BeginChild("##MarkdownSource", {width, 0}))
		{
			DrawSource(tab, path);
		}
		ImGui::EndChild();
		if (tab.view == View::Split)
			ImGui::SameLine();
	}
	if (tab.view != View::Source)
	{
		if (ImGui::BeginChild("##MarkdownPreview", {}, ImGuiChildFlags_Borders))
		{
			preview.Begin();
			preview.Message(0, false, tab.Text(), nullptr, path);
			preview.End(false);
		}
		ImGui::EndChild();
	}
}

void WindowCodeEditor::Navigate(const Json& item)
{
	if (!item.contains("path"))
		return;
	if (item.contains("shader"))
	{
		const ResourceShader* resource = ShaderResource(item.at("shader"));
		const std::string path = item.value("path", "");
		if (!resource || !FileSystemProperties::Instance()->CanUserRead(path))
			return;
		if (path == resource->GetAssetsFile())
			OpenShader(resource->GetUUID());
		else if (ShaderManager::FailedInclude(*resource, path))
			OpenDocument(path);
		else
			return;
		std::map<std::string, Tab>::iterator tab = tabs.find(path);
		if (tab != tabs.end())
		{
			tab->second.editor.SetCursor({size_t(item.value("line", 1) - 1), size_t(item.value("column", 1) - 1)});
		}
		return;
	}
	OpenScript(item.at("path"), item.value("line", 1), item.value("column", 1));
}

void WindowCodeEditor::DrawRow(const Json& item)
{
	if (item.contains("signature"))
	{
		ImGui::TextWrapped("%s", item.at("signature").get<std::string>().c_str());
		return;
	}
	const std::string path = item.value("path", "");
	std::string text = path + " (" + std::to_string(item.value("line", 1)) + ", " + std::to_string(item.value("column", 1)) + ")  " +
		item.value("severity", "") + " " + item.value("code", "") + " " + item.value("message", "");
	if (ImGui::Selectable(text.c_str()))
		Navigate(item);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", text.c_str());
}

void WindowCodeEditor::DrawResults()
{
	if (ImGui::BeginChild("Results", {0, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
	{
		if (!notice.empty())
			ImGui::TextColored({1, .55f, .34f, 1}, "%s", notice.c_str());
		if (!description.empty())
			ImGui::TextWrapped("%s", description.c_str());
		if (ImGui::BeginTabBar("Diagnostics"))
		{
			std::map<std::string, Tab>::iterator active = tabs.find(activePath);
			if (ImGui::BeginTabItem("Problems"))
			{
				int i = 0;
				if (active != tabs.end() && active->second.IsHlsl())
				{
					if (active->second.fileDirty)
						ImGui::TextDisabled("Showing diagnostics from the last save.");
					for (const Json& issue : active->second.markers)
					{
						ImGui::PushID(++i);
						if (issue.contains("compiler"))
						{
							const std::string title = "Compiler output for " + issue.value("source", "");
							if (!issue.value("linked", false) || ImGui::CollapsingHeader(title.c_str()))
							{
								ImGui::TextWrapped("%s", issue.value("compiler", "").c_str());
							}
						}
						else
							DrawRow(issue);
						ImGui::PopID();
					}
				}
				for (const Json& d : status.at("diagnostics"))
				{
					ImGui::PushID(++i);
					DrawRow(d);
					ImGui::PopID();
				}
				for (const Json& m : Scripts::messages)
				{
					if (m.at("op") == "fault")
					{
						ImGui::PushID(++i);
						const Json& info = m.at("value");
						ImGui::TextWrapped("%s / %s / %s / %s", m.value("id", "").c_str(), m.value("key", "").c_str(),
							info.value("phase", "").c_str(), info.value("message", "").c_str());
						for (const Json& f : info.at("frames"))
						{
							DrawRow(f);
						}
						ImGui::PopID();
					}
				}
				ImGui::EndTabItem();
			}
			const ImGuiTabItemFlags select = showLocations ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
			showLocations = false;
			if (ImGui::BeginTabItem("Locations", nullptr, select))
			{
				int i = 0;
				for (const Json& item : results)
				{
					ImGui::PushID(++i);
					DrawRow(item);
					ImGui::PopID();
				}
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("API"))
			{
				DrawApi();
				ImGui::EndTabItem();
			}
			if (active != tabs.end() && active->second.kind == Tab::Kind::Shader)
			{
				if (ImGui::BeginTabItem("Passes"))
				{
					if (ResourceShader* shader = ShaderResource(active->second.shaderId))
					{
						ShaderAuthoring::DrawPasses(*shader, active->second.fileDirty);
					}
					ImGui::EndTabItem();
				}
			}
			ImGui::EndTabBar();
		}
	}
	ImGui::EndChild();
}

void WindowCodeEditor::DrawApi()
{
	std::map<std::string, Tab>::iterator tab = tabs.find(activePath);
	if (tab != tabs.end() && tab->second.IsHlsl())
	{
		ShaderAuthoring::DrawApi(shaderFilter);
		return;
	}
	if (api.empty())
	{
		try
		{
			api = GetProject().GetApi().at("types");
		}
		catch (const std::exception& e)
		{
			notice = e.what();
			return;
		}
	}
	ImGui::InputTextWithHint("##api", "Type or member", &apiFilter);
	for (Json::const_iterator it = api.cbegin(); it != api.cend(); ++it)
	{
		const std::string& type = it.key();
		const Json& info = it.value();
		if (!apiFilter.empty() && type.find(apiFilter) == std::string::npos && info.dump().find(apiFilter) == std::string::npos)
		{
			continue;
		}
		if (!ImGui::TreeNode(type.c_str()))
			continue;
		if (info.at("usage").is_string())
			ImGui::TextWrapped("%s", info.at("usage").get<std::string>().c_str());
		if (info.at("values").is_object())
		{
			ImGui::TextWrapped("%s", info.at("values").dump().c_str());
		}
		else
		{
			for (const Json& member : info.at("members"))
			{
				ImGui::TextUnformatted(member.value("signature", "").c_str());
				if (member.at("usage").is_string())
				{
					ImGui::TextDisabled("%s", member.at("usage").get<std::string>().c_str());
				}
			}
		}
		ImGui::TreePop();
	}
}

void WindowCodeEditor::Query(Language action)
{
	const std::string& path = activePath;
	ImGuiColorTextEditUtilities& editor = tabs.at(path).editor;
	const TextEditor::DocPos pos = editor.GetMainCursorPosition();
	const Result r = GetProject().QueryLanguage(action, path, pos.line, pos.index, renameTo);
	if (!r.ok)
	{
		Report(r);
		return;
	}
	notice.clear();
	switch (action)
	{
		case Language::Complete:
			choices = r.data;
			if (choices.empty())
			{
				description = "No suggestions";
			}
			else
			{
				ImGui::OpenPopup("Members");
			}
			break;
		case Language::Signature:
			description = r.data.get<std::string>();
			break;
		case Language::Definition:
		case Language::References:
			results = r.data;
			if (results.empty())
			{
				description = "No locations found";
			}
			else if (results[0].contains("signature"))
			{
				description = results[0].at("signature").get<std::string>();
			}
			else
			{
				description = std::to_string(results.size()) + " match(es) in Locations";
				showLocations = action == Language::References;
				if (showLocations)
					RevealPanel("Results");
				Navigate(results[0]);
			}
			break;
		case Language::Rename:
			for (Json::const_iterator it = r.data.cbegin(); it != r.data.cend(); ++it)
			{
				OpenScript(it.key());
			}
			break;
		default:
			break;
	}
}

void WindowCodeEditor::DrawSuggestions(TextEditor& e)
{
	if (!ImGui::IsPopupOpen("Members"))
		return;
	// Keyboard completion should stay next to the caret even if the mouse is on another monitor.
	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	const ImVec2 size(470, 215);
	ImVec2 caret = e.DocPos2ScreenPos(e.GetMainCursorPosition());
	const ImVec2 pad = ImGui::GetStyle().WindowPadding;
	caret.x = std::max(viewport->WorkPos.x, std::min(caret.x, viewport->WorkPos.x + viewport->WorkSize.x - size.x - 2 * pad.x));
	caret.y += ImGui::GetTextLineHeight();
	if (caret.y + size.y + 2 * pad.y > viewport->WorkPos.y + viewport->WorkSize.y)
	{
		caret.y = std::max(viewport->WorkPos.y, caret.y - size.y - 2 * pad.y - ImGui::GetTextLineHeight());
	}
	ImGui::SetNextWindowPos(caret, ImGuiCond_Appearing);
	if (ImGui::BeginPopup("Members"))
	{
		ImGui::BeginChild("Suggestions", size);
		int i = 0;
		for (const Json& choice : choices)
		{
			ImGui::PushID(i++);
			if (ImGui::Selectable(choice.value("signature", "").c_str()))
			{
				const TextEditor::DocPos pos = e.GetMainCursorPosition();
				const size_t count = choice.value("replace", size_t(0));
				if (pos.index >= count)
				{
					e.ReplaceSectionText({pos.line, pos.index - count}, pos, choice.value("name", ""));
				}
				ImGui::CloseCurrentPopup();
				e.SetFocus();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}
}

void WindowCodeEditor::NewBehaviour(const std::string& folder)
{
	notice.clear();
	destination = folder + "/NewBehaviour.cs";
	request = "Create";
}

Result WindowCodeEditor::CreateScript(const std::string& path)
{
	Project& project = GetProject();
	const Result created = project.Create(path);
	// Scripts that wait for a review of Ember's edits only compile when the user asks.
	if (created.ok && !project.awaitingPublication && !project.Contained())
		Report(project.Compile());
	return created;
}

void WindowCodeEditor::AssetDialog()
{
	ImGui::OpenPopup("Script asset");
	if (ImGui::BeginPopupModal("Script asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		{
			ImGui::TextUnformatted("Project path including .cs");
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(390);
			// Start typing over NewBehaviour without losing the folder or .cs.
			ImGui::InputText("##path", &destination, ImGuiInputTextFlags_CallbackAlways, [](ImGuiInputTextCallbackData* data)
			{
				const std::string_view path(data->Buf, data->BufTextLen);
				if (data->EventActivated && path.ends_with("/NewBehaviour.cs"))
				{
					data->SelectionStart = static_cast<int>(path.find_last_of('/') + 1);
					data->SelectionEnd = data->CursorPos = data->BufTextLen - 3;
				}
				return 0;
			});
		}
		if (!notice.empty())
			ImGui::TextWrapped("%s", notice.c_str());
		bool close = ImGui::Button("Cancel");
		ImGui::SameLine();
		if (ImGui::Button(request.c_str()))
		{
			const Result r = CreateScript(destination);
			if (Report(r))
			{
				OpenScript(destination);
				close = true;
			}
		}
		if (close)
		{
			request.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void WindowCodeEditor::CloseDialog()
{
	const bool saveOnly = pendingClose == CloseAction::SaveOnly;
	const bool single = pendingClose == CloseAction::Tab || (saveOnly && !closing.empty());
	if (single && !tabs.contains(closing))
	{
		pendingClose = CloseAction::None;
		return;
	}
	const std::string warning = SaveWarning(single ? closing : "");
	const char* title = saveOnly ? "Invalid JSON" : "Unsaved code changes";
	ImGui::OpenPopup(title);
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;
	ImGui::Text("Save changes to %s?", single ? closing.c_str() : "all edited files");
	if (!warning.empty())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 36);
		ImGui::TextColored({1, .4f, .3f, 1}, "Invalid JSON\n%s", warning.c_str());
		ImGui::PopTextWrapPos();
	}
	if (!notice.empty())
		ImGui::TextWrapped("%s", notice.c_str());
	const bool cancel = ImGui::Button("Cancel");
	ImGui::SameLine();
	const bool save = ImGui::Button(warning.empty() ? "Save" : "Save Anyway");
	if (saveOnly)
	{
		if (cancel || (save && (single ? Save(closing) : SaveAll())))
		{
			closing.clear();
			pendingClose = CloseAction::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
		return;
	}
	ImGui::SameLine();
	const bool discard = ImGui::Button("Discard");

	bool close = save || discard;
	if (close && single)
	{
		Tab& tab = tabs.at(closing);
		if (save)
		{
			close = Save(closing);
		}
		else if (tab.IsScript())
		{
			close = DiscardScript(closing);
		}
		if (close)
		{
			Tab& closingTab = tabs.at(closing);
			if (closingTab.IsDocument() && !closingTab.shaderId.empty())
				app.ui->styles.Invalidate(closingTab.shaderId);
			tabs.erase(closing);
		}
	}
	else if (close)
	{
		if (save)
			close = SaveAll();
		if (close && pendingClose == CloseAction::Exit)
		{
			allowQuit = true;
			app.StopEngine();
		}
		else if (close)
		{
			if (discard)
			{
				// Reload can erase a script that was deleted on disk.
				std::vector<std::string> paths;
				for (const std::pair<const std::string, Document>& entry : GetProject().Buffers())
				{
					if (entry.second.Dirty())
						paths.push_back(entry.first);
				}
				for (const std::string& path : paths)
				{
					if (!DiscardScript(path))
					{
						close = false;
						break;
					}
				}
			}
			if (close)
			{
				tabs.clear();
				enabled = false;
			}
		}
	}
	if (cancel || close)
	{
		closing.clear();
		pendingClose = CloseAction::None;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void WindowCodeEditor::Close()
{
	if (pendingClose != CloseAction::None)
		return;
	if (Dirty())
		pendingClose = CloseAction::Window;
	else
		PanelEditor::Close();
}

void WindowCodeEditor::Dialogs()
{
	if (!request.empty())
	{
		AssetDialog();
	}
	else if (pendingClose != CloseAction::None)
	{
		CloseDialog();
	}
}

const char* WindowCodeEditor::SettingsKey() const
{
	return "CodeEditor";
}

bool WindowCodeEditor::Unsaved() const
{
	return Dirty();
}

bool WindowCodeEditor::Tab::IsDocument() const
{
	return kind == Kind::Markdown || kind == Kind::PlainText || kind == Kind::Json || kind == Kind::ShaderInclude;
}

bool WindowCodeEditor::Tab::IsHlsl() const
{
	return kind == Kind::Shader || kind == Kind::ShaderInclude;
}

bool WindowCodeEditor::Tab::IsScript() const
{
	return kind == Kind::Script;
}
