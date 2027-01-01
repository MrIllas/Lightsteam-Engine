#include <stdlib.h>
#include "Globals.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "ModuleAI.h"
#include "ModuleEvolveEmber.h"
#include "Authoring.h"
#include "EmberTrialHost.h"
#include "GameBuilder.h"
#include "ProjectLauncher.h"
#include "ProjectCatalog.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "MemLeaks.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstring>
#include "Graphics.h"
#include <memory>
#include "NativeWindow/NativeWindowProperties.h"

int EmberWorkerMain();

enum main_states
{
	MAIN_CREATION,
	MAIN_START,
	MAIN_UPDATE,
	MAIN_FINISH,
	MAIN_EXIT
};

static int RunEngine(int argc, char** argv)
{
	if (argc == 2 && !strcmp(argv[1], "--ember-worker"))
	{
		return EmberWorkerMain();
	}
	Shader::SetCompiler(ShaderCompiler::CompileEditor);
	if (argc == 2 && !strcmp(argv[1], "--build-game"))
	{
		return GameBuilder::CommandLine();
	}

	std::unique_ptr<Ember::TrialHost> trial; // Practice run in a hidden editor.
	if (argc == 3 && !strcmp(argv[1], "--ember-trial"))
	{
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		trial = std::make_unique<Ember::TrialHost>(Projects::FromUtf8(argv[2]));
		NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
		std::filesystem::current_path(trial->Project());
	}
	else
	{
		const std::string project = Projects::LaunchEditor();
		if (project.empty())
		{
			return EXIT_SUCCESS;
		}

		NativeWindowProperties::Instance()->title = project + " - Lightsteam Engine";
	}

	srand((unsigned)time(0));

	int mainReturn = EXIT_FAILURE;
	main_states state = MAIN_CREATION;
	std::unique_ptr<Application> owner;
	Application* app = nullptr;

	while (state != MAIN_EXIT)
	{
		switch (state)
		{
			case MAIN_CREATION:

				LOG(LOG_TYPE::ENGINE, "-------------- Application Creation --------------");
				owner = std::make_unique<Application>(
					[](Application* app)
				{
					return new ModuleEditor(app);
				}, nullptr, [](Application* app) -> Module*
				{
					return new ModuleEvolveEmber(app);
				});
				app = owner.get();
				if (trial)
				{
					app->editor->vaultDirectory = ".";
					app->editor->ai = std::make_unique<ModuleAI>(app, trial->Preferences());
					Authoring::GetProject().Contain();
				}
				state = MAIN_START;
				break;

			case MAIN_START:

				LOG(LOG_TYPE::ENGINE, "-------------- Application Init --------------");
				if (app->Init() == false)
				{
					LOG(LOG_TYPE::ERRO, "Application Init exits with ERROR");
					state = MAIN_EXIT;
				}
				else
				{
					state = MAIN_UPDATE;
					// LOG("-------------- Application Update --------------");
					LOG(LOG_TYPE::ENGINE, "-------------- Engine Ready --------------");
				}

				break;

			case MAIN_UPDATE:
			{
				int updateReturn = app->Update();
				if (trial && !trial->Update(*app))
				{
					app->canQuit = nullptr;
					app->StopEngine();
				}

				if (updateReturn == UPDATE_ERROR)
				{
					LOG(LOG_TYPE::ERRO, "Application Update exits with ERROR");
					state = MAIN_EXIT;
				}

				if (updateReturn == UPDATE_STOP)
				{
					state = MAIN_FINISH;
				}
			}
			break;

			case MAIN_FINISH:

				LOG(LOG_TYPE::ENGINE, "-------------- Application CleanUp --------------");
				if (app->CleanUp() == false)
				{
					LOG(LOG_TYPE::ERRO, "Application CleanUp exits with ERROR");
				}
				else
				{
					mainReturn = EXIT_SUCCESS;
				}

				state = MAIN_EXIT;

				break;
		}
	}

	owner.reset();
	app = nullptr;

	ReportMemoryLeaks();

	LOG(LOG_TYPE::ENGINE, "\nBye :)\n");

	return mainReturn;
}

int main(int argc, char** argv)
{
	try
	{
		return RunEngine(argc, argv);
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "Lightsteam: %s\n", e.what());
		if (argc == 1)
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Engine", e.what(), nullptr);
		Graphics::Shutdown();
		SDL_Quit();
		return EXIT_FAILURE;
	}
}
