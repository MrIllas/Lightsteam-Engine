#include "ModuleEvolveEmber.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "WindowEvolveEmber.h"
#include "EvolveEmber.h"
#include "EmberPracticeFiles.h"

ModuleEvolveEmber::ModuleEvolveEmber(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Evolve Ember";
}

ModuleEvolveEmber::~ModuleEvolveEmber() = default;

bool ModuleEvolveEmber::Start()
{
	ModuleEditor* editor = app->editor;
	ModuleAI& ai = *editor->ai;
	evolve = std::make_unique<Ember::EvolveEmber>(ai, Ember::StartPracticeEditors, Ember::PracticeFiles::Stage);
	window = std::make_unique<WindowEvolveEmber>(*app, *evolve);
	editor->RegisterWindow(*window);
	window->Start();
	return true;
}

UpdateStatus ModuleEvolveEmber::Update()
{
	evolve->Update();
	return UPDATE_CONTINUE;
}

bool ModuleEvolveEmber::CleanUp()
{
	if (window)
	{
		app->editor->UnregisterWindow(*window);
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
