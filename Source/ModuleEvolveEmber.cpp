#include "ModuleEvolveEmber.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "WindowAIChat.h"
#include "WindowEvolveEmber.h"
#include "EvolveEmber.h"
#include "EmberPracticeFiles.h"

ModuleEvolveEmber::ModuleEvolveEmber(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Evolve Ember";
}

ModuleEvolveEmber::~ModuleEvolveEmber()
{
}

bool ModuleEvolveEmber::Init()
{
	return true;
}

bool ModuleEvolveEmber::Start()
{
	ModuleEditor* editor = app ? app->editor : nullptr;
	if (!editor) return true;
	WindowAIChat* chat = editor->GetChat();
	if (!chat) return true;
	ModuleAI& ai = editor->GetAI();
	evolve = std::make_unique<Ember::EvolveEmber>(ai, Ember::StartPracticeEditors, Ember::PracticeFiles::Stage);
	window = std::make_unique<WindowEvolveEmber>(ai);
	window->panel.Connect(*evolve, chat->Vault(), [editor] { return editor->ScenePath(); });
	window->panel.openLog = [editor](const std::string& path) { editor->OpenDocument(path); };
	editor->RegisterWindow(*window);
	window->Start();
	return true;
}

UpdateStatus ModuleEvolveEmber::Update()
{
	if (evolve) evolve->Update();
	return UPDATE_CONTINUE;
}

bool ModuleEvolveEmber::CleanUp()
{
	if (evolve) evolve->Shutdown();
	if (window)
	{
		if (app && app->editor) app->editor->UnregisterWindow(*window);
		window.reset();
	}
	evolve.reset();
	return true;
}

std::optional<LibraryRoot> ModuleEvolveEmber::GetLibraryRoot() const
{
	return DeclaredRoot();
}

LibraryRoot ModuleEvolveEmber::DeclaredRoot()
{
	return LibraryRoot{Ember::PracticeFiles::folder, Ember::PracticeFiles::folder, FolderAccess::UserOnly};
}
