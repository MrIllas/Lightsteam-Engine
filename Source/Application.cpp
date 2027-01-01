#include "Application.h"
#include "BackgroundJobManager.h"
#include "RenderTrace.h"

#include "Loggs.h"

// Modules
#include "NativeWindow/ModuleNativeWindow.h"
#include "ModuleInput.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "ModuleEditor.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "ModuleAudio.h"
#include "ModuleUI.h"
#include "GameTime.h"
#include "GameConfig.h"
#include <sstream>
#include <stdexcept>

#pragma region Time
Time::Time()
{
}

Time* Time::Instance()
{
	if (gTime == nullptr)
		gTime = new Time();
	return gTime;
}

void Time::Delete()
{
	if (gTime != nullptr)
	{
		RELEASE(gTime);
	}
}

float Time::GetActiveDeltaTime()
{
	if (GameTime::IsStopped())
		return frameTime;
	else
		return GameTime::GetDeltaTime();
}

Time* Time::gTime = nullptr;
#pragma endregion Time Singleton struct

Application::Application(EditorFactory makeEditor, const GameConfig* game, ModuleFactory editorModule) : game(game)
{
	nativeWindow = new ModuleNativeWindow(this, true);
	input = new ModuleInput(this, true);
	fileSystem = new ModuleFileSystem(this, true);
	resources = new ModuleResources(this, true);
	camera = new ModuleCamera3D(this, true);
	audio = new ModuleAudio(this);
	scene = new ModuleScene(this, true);
	if (makeEditor)
	{
		BackgroundJobManager::Instance().BeginSession();
		editor = makeEditor(this);
	}
	Module* extra = editor && editorModule ? editorModule(this) : nullptr;
	renderer3D = new ModuleRenderer3D(this, true);

	// The order of calls is very important!
	// Modules will Init() Start() and Update in this order
	// They will CleanUp() in reverse order

	// Main Modules
	AddModule(nativeWindow);
	AddModule(input);
	AddModule(fileSystem);
	AddModule(resources);
	AddModule(camera);
	AddModule(audio);
	if (editor)
		AddModule(editor);
	if (extra)
	{
		AddModule(extra);
	}
	AddModule(scene);

	// UI renders after the scene.
	AddModule(renderer3D);
	ui = new ModuleUI(this);
	AddModule(ui);
}

Application::~Application()
{
	if (!cleaned)
	{
		running = false;
		CleanUp();
	}
}

bool Application::Init(bool offscreen)
{
	this->offscreen = offscreen;
	bool ret = true;

	gTime = Time::Instance();
	Loggs::Instance();

	LOG(LOG_TYPE::ENGINE, "-------------- Initializing Modules --------------");
	// Call Init() in all modules
	for (Module* module : modules)
	{
		++initialized;
		if (!module->Init())
			return false;
	}

	// Every module can add a fixed Library root. The filesystem is ready after Init.
	if (!game && !offscreen)
	{
		try
		{
			for (Module* module : modules)
			{
				const std::optional<LibraryRoot> root = module->GetLibraryRoot();
				if (root)
				{
					fileSystem->RegisterLibraryRoot(*root);
				}
			}
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Cannot register module Library root: %s", e.what());
			return false;
		}
	}

	// After all Init calls we call Start() in all modules
	LOG(LOG_TYPE::ENGINE, "-------------- Starting Modules --------------");

	for (Module* module : modules)
	{
		if (!module->Start())
			return false;
	}

	// Load Editor Configuration
	if (!game && !offscreen)
		LoadEditorConfiguration();
	if (game)
	{
		gTime->capEnabled = false;
		GameTime::Play();
	}

	running = true;
	return ret;
}

void Application::AddModule(Module* mod)
{
	modules.push_back(mod);
}

// ---------------------------------------------
void Application::FinishUpdate()
{
	RenderTrace::Scope timing{"limiter"};
	const int limit = gTime->capEnabled ? gTime->frameCap : 0;
	if (limit)
	{
		// Follow an absolute cadence. Correct small scheduler overshoots, but
		// restart after a slow frame instead of issuing a burst of catch-up frames.
		const Uint64 period = (1000000000ull + limit / 2) / limit;
		if (limit != previousLimit || frameStart > deadline + period / 4)
		{
			deadline = frameStart;
		}
		deadline += period;
		const Uint64 now = SDL_GetTicksNS();
		if (now < deadline)
			SDL_DelayPrecise(deadline - now);
		else
			deadline = now;
	}
	previousLimit = limit;

	// Include time spent waiting for both presentation and the limiter.
	gTime->frameTime = float(double(SDL_GetTicksNS() - frameStart) / 1e9);
	gTime->deltaTime = gTime->frameTime;
}

UpdateStatus Application::Update()
{
	RenderTrace::Scope timing{"update"};
	frameStart = SDL_GetTicksNS();
	GameTime::SampleFrame(gTime->frameTime);
	const UpdateStatus status = RunFrame();
	if (status == UPDATE_CONTINUE)
		FinishUpdate();
	return status;
}

UpdateStatus Application::Step(bool tick)
{
	gTime->frameTime = float(WorldTime::fixedDeltaTime);
	gTime->deltaTime = gTime->frameTime;
	const bool paused = GameTime::IsPaused();
	if (paused)
		GameTime::Unpause();
	if (tick)
		GameTime::Tick();
	else
		GameTime::SampleFrame(WorldTime::fixedDeltaTime);
	const UpdateStatus status = RunFrame();
	if (paused)
		GameTime::Pause();
	return status;
}

UpdateStatus Application::RunFrame()
{
	UpdateStatus ret = isStopping ? UPDATE_STOP : UPDATE_CONTINUE;

	for (Module* module : modules)
	{
		if (ret != UPDATE_CONTINUE)
			break;
		ret = module->PreUpdate();
	}

	for (Module* module : modules)
	{
		if (ret != UPDATE_CONTINUE)
			break;
		ret = module->Update();
	}

	for (Module* module : modules)
	{
		if (ret != UPDATE_CONTINUE)
			break;
		ret = module->PostUpdate();
	}

	return ret;
}

bool Application::CleanUp()
{
	if (cleaned)
		return true;
	cleaned = true;
	// Stop all cancellable work together, before releasing resources borrowed by workers.
	if (editor)
		BackgroundJobManager::Instance().Shutdown();
	persist = running && !game && !offscreen;
	bool ok = true;
	for (int i = initialized - 1; i >= 0; --i)
	{
		Module* module = modules[i];
		if (module == renderer3D)
		{
			try
			{
				scene->Stop();
			}
			catch (...)
			{
				ok = false;
				persist = false;
			}
		}
		try
		{
			if (!module->CleanUp())
				ok = false;
		}
		catch (const std::exception& e)
		{
			fprintf(stderr, "Cleanup %s failed: %s\n", module->name.c_str(), e.what());
			ok = false;
		}
		catch (...)
		{
			ok = false;
		}
		if (!ok)
			persist = false;
	}
	while (!modules.empty())
	{
		delete modules.back();
		modules.pop_back();
	}
	if (gTime)
		Time::Delete();
	return ok;
}

// Keep existing projects' settings when windows are renamed.
static void UpgradeWindowSettings(pugi::xml_node root)
{
	if (!root.child("NativeWindow"))
	{
		root.child("Window").set_name("NativeWindow");
	}

	pugi::xml_node editor = root.child("Editor");
	if (!editor.child("Library"))
	{
		editor.child("Project").set_name("Library");
	}
	if (!editor.child("Ember"))
	{
		editor.child("AIChat").set_name("Ember");
	}
}

static bool ReadEditorConfiguration(pugi::xml_document& config)
{
	const pugi::xml_parse_result result = config.load_file(CONFIG_FILENAME);
	pugi::xml_node root = config.child("config");
	if (!result || !root)
	{
		LOG(LOG_TYPE::ERRO, "Cannot read %s: %s", CONFIG_FILENAME, result ? "missing config root" : result.description());
		return false;
	}
	UpgradeWindowSettings(root);
	if (!root.child("NativeWindow"))
		root.append_child("NativeWindow");
	return true;
}

void Application::LoadEditorConfiguration()
{

	pugi::xml_document config;

	if (!ReadEditorConfiguration(config))
		return;

	for (Module* module : modules)
	{
		pugi::xml_node data = config.child("config").child(module->name.c_str());
		module->LoadSettingsData(data);
	}

	// Load fps cap
	pugi::xml_node limit = config.child("config").child("Application").child("FpsCap");
	gTime->capEnabled = limit.attribute("enabled").as_bool(true);
	gTime->frameCap = SDL_clamp(limit.attribute("value").as_int(60), 1, Time::maxFrameCap);
}

void Application::SaveEditorConfiguration()
{
	pugi::xml_document config;

	if (!ReadEditorConfiguration(config))
		return;

	for (Module* module : modules)
	{
		pugi::xml_node data = config.child("config").child(module->name.c_str());
		module->SaveSettingsData(data);
	}

	// Save fps cap
	pugi::xml_node application = config.child("config").child("Application");
	if (!application)
		application = config.child("config").append_child("Application");
	pugi::xml_node limit = application.child("FpsCap");
	if (!limit)
		limit = application.append_child("FpsCap");
	if (!limit.attribute("value"))
		limit.append_attribute("value");
	if (!limit.attribute("enabled"))
		limit.append_attribute("enabled");
	limit.attribute("value") = gTime->frameCap;
	limit.attribute("enabled") = gTime->capEnabled;

	try
	{
		std::ostringstream xml;
		config.save(xml);
		GameFiles::Replace(CONFIG_FILENAME, xml.str());
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Cannot save %s: %s", CONFIG_FILENAME, error.what());
	}
}

void Application::StopEngine()
{
	if (canQuit && !canQuit())
		return;
	isStopping = true;

	LOG(LOG_TYPE::NONE, "                                        ,;######;,   ## ");
	LOG(LOG_TYPE::NONE, "                                    ,;###########'   '' ");
	LOG(LOG_TYPE::NONE, "                                   ;#######'            ");
	LOG(LOG_TYPE::NONE, "                                   '########;,          ");
	LOG(LOG_TYPE::NONE, "                                 ,;############;,       ");
	LOG(LOG_TYPE::NONE, "'||'''|,                       ,######'    '######,     ");
	LOG(LOG_TYPE::NONE, " ||   ||                      ,####'          '####,    ");
	LOG(LOG_TYPE::NONE, " ||;;;;   '||  ||` .|''|,     ####    ||   ||   ####    ");
	LOG(LOG_TYPE::NONE, " ||   ||   `|..||  ||..||     ####    ||   ||   ####    ");
	LOG(LOG_TYPE::NONE, ".||...|'       ||  `|...      '####,          ,####'    ");
	LOG(LOG_TYPE::NONE, "            ,  |'              '######;,,,,;######'     ");
	LOG(LOG_TYPE::NONE, "             ''                  '##############'       ");
	LOG(LOG_TYPE::NONE, "                                 ####       ####        ");
	LOG(LOG_TYPE::NONE, "                                 #####      #####       ");

	if (!game && !offscreen)
		SaveEditorConfiguration();
}

bool Application::Offscreen() const
{
	return offscreen;
}

bool Application::SaveOnExit() const
{
	return persist;
}
