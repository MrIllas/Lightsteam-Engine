#include "WindowShaderText.h"

#include "ModuleResources.h"
#include "ShaderManager.h"


WindowShaderText::WindowShaderText(bool enabled) : Window(enabled)
{
	name = "GLSL Editor";
}

WindowShaderText::~WindowShaderText()
{

}

void WindowShaderText::Start()
{
	resInstance = ResourceProperties::Instance();

	editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
	editor.SetInsertSpacesOnTabs(false);
	editor.SetAutoIndentEnabled(true);
	editor.SetShowMatchingBrackets(true);
	editor.SetCompletePairedGlyphs(true);
	editor.SetShowCodeBlockLines(true);
	editor.SetLineFoldingEnabled(true);
	editor.SetSmoothScrollingEnabled(true);
	editor.SetShowMiniMapEnabled(true);
	editor.SetWordWrapEnabled(true);
	editor.SetChangeCallback([this]() {
		editorData.edited = editor.GetText() != editorData.lastSave;
	});
}

void WindowShaderText::Update()
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_MenuBar;

	if (editorData.edited)
	{
		flags |= ImGuiWindowFlags_UnsavedDocument;
	}

	if (ImGui::Begin(name.c_str(), &enabled, flags))
	{
		MenuBar();
		if (!editor.IsReadOnlyEnabled() && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S)) SaveAction();

		//Editor Render
		auto cpos = editor.GetCurrentCursorPosition();
		ImGui::Text("%6zu/%-6zu %6zu lines  | %s | %s | %s | %s", cpos.line + 1, cpos.index + 1, editor.GetLineCount(),
			editor.IsOverwriteEnabled() ? "Ovr" : "Ins",
			editor.CanUndo() ? "Und" : " ",
			editor.GetLanguageName().c_str(), currentResource->GetAssetsFile().c_str());

		//Compilation error feedback
		if (editorData.saveError)
			ImGui::TextColored(ImVec4(1, 0, 0, 1), "Save failed. Check console.");
		else if (editorData.compilationError)
		{
			ImGui::TextColored(ImVec4(1, 0, 0, 1), "Compilation error: Check console!");
		}

		editor.Render("TextEditor");
	}
	ImGui::End();
}

void WindowShaderText::MenuBar()
{
	if (ImGui::BeginMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Save", "Ctrl-S"))
			{
				SaveAction();
			}

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Edit"))
		{
			bool ro = editor.IsReadOnlyEnabled();

			if (ImGui::MenuItem("Undo", "Ctrl-Z", nullptr, !ro && editor.CanUndo()))
				editor.Undo();
			if (ImGui::MenuItem("Redo", "Ctrl-Y", nullptr, !ro && editor.CanRedo()))
				editor.Redo();

			ImGui::Separator();

			if (ImGui::MenuItem("Copy", "Ctrl-C", nullptr, editor.AnyCursorHasSelection()))
				editor.Copy();
			if (ImGui::MenuItem("Cut", "Ctrl-X", nullptr, !ro && editor.AnyCursorHasSelection()))
				editor.Cut();
			if (ImGui::MenuItem("Delete", "Del", nullptr, !ro && editor.AnyCursorHasSelection()))
				editor.FilterSelections([](std::string_view) { return std::string{}; });
			if (ImGui::MenuItem("Paste", "Ctrl-V", nullptr, !ro && ImGui::GetClipboardText() != nullptr))
				editor.Paste();

			ImGui::Separator();

			if (ImGui::MenuItem("Select all", nullptr, nullptr))
				editor.SelectAll();

			if (ImGui::MenuItem("Find / Replace", "Ctrl+F"))
				editor.OpenFindReplaceWindow();

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("View"))
		{
			if (ImGui::MenuItem("Minimap", nullptr, editor.IsShowMiniMapEnabled()))
				editor.SetShowMiniMapEnabled(!editor.IsShowMiniMapEnabled());
			if (ImGui::MenuItem("Word wrap", nullptr, editor.IsWordWrapEnabled()))
				editor.SetWordWrapEnabled(!editor.IsWordWrapEnabled());
			ImGui::Separator();

			if (ImGui::MenuItem("Dark palette"))
				editor.SetPalette(TextEditor::GetDarkPalette());
			if (ImGui::MenuItem("Light palette"))
				editor.SetPalette(TextEditor::GetLightPalette());
			if (ImGui::MenuItem("Retro blue palette"))
			{
				auto palette = TextEditor::GetDarkPalette();
				using Color = TextEditor::Color;
				auto set = [&](Color color, ImU32 value) { palette[static_cast<size_t>(color)] = value; };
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
				editor.SetPalette(palette);
			}
			ImGui::EndMenu();
		}

		ImGui::EndMenuBar();
	}
}

void WindowShaderText::SaveAction()
{
	auto text = editor.GetText();
	editorData.saveError = !ShaderManager::SaveSource(currentResource, text);
	if (editorData.saveError) return;
	editorData.lastSave = std::move(text);
	editorData.edited = false;
	editorData.compilationError = ShaderManager::ImportToLibrary(currentResource);//Compile
}

void WindowShaderText::SetResource(std::string resourceUuid)
{
	//Clean previous data
	if (this->currentResource != nullptr)
	{
		this->currentResource->isOpenOnEditor = false;
	}

	this->currentResource = (ResourceShader*) ResourceProperties::Instance()->resources.at(resourceUuid);
	this->currentResource->isOpenOnEditor = true;

	//Sets text on editor
	char* text = nullptr;
	LibraryManager::Load(currentResource->GetAssetsFile(), &text);

	editorData = {};
	editor.SetText(text ? text : "");
	editorData.lastSave = editor.GetText();

	RELEASE_ARRAY(text);
}
