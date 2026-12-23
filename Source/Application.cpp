#include "Application.h"
#include "RenderTrace.h"

#include "Loggs.h"

//Modules
#include "NativeWindow/ModuleNativeWindow.h"
#include "ModuleInput.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "ModuleEditor.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "GameTime.h"
#include "GameConfig.h"
#include <sstream>


#pragma region Time
Time::Time()
{
}

Time* Time::Instance()
{
	if (G_Time == nullptr) G_Time = new Time();
	return G_Time;
}

void Time::Delete()
{
	if (G_Time != nullptr)
	{
		RELEASE(G_Time);
	}
}

float Time::GetActiveDeltaTime()
{
	if (GameTime::IsStopped()) return frameTime;
	else return GameTime::GetDeltaTime();
}

Time* Time::G_Time = nullptr;
#pragma endregion Time Singleton struct

Application::Application(EditorFactory makeEditor, const GameConfig* game) : game(game)
{
	nativeWindow = new ModuleNativeWindow(this, true);
	input = new ModuleInput(this, true);
	fileSystem = new ModuleFileSystem(this, true);
	resources = new ModuleResources(this, true);
	camera = new ModuleCamera3D(this, true);
	scene = new ModuleScene(this, true);
	if (makeEditor) editor = makeEditor(this);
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
	if (editor) AddModule(editor);
	AddModule(scene);
	
	// Renderer last!
	AddModule(renderer3D);
}

Application::~Application()
{
	if (!cleaned) { running=false; CleanUp(); }
}

bool Application::Init()
{
	bool ret = true;

	G_Time = Time::Instance();
	Loggs::Instance();

	LOG(LOG_TYPE::ENGINE, "-------------- Initializing Modules --------------");
	// Call Init() in all modules
	for (int i = 0, count = list_modules.count() ; i <count ; i++)
	{
		initialized=i+1;
		if (!list_modules[i]->Init()) return false;
	}

	// After all Init calls we call Start() in all modules
	LOG(LOG_TYPE::ENGINE, "-------------- Starting Modules --------------");

	for (int i = 0, count = list_modules.count(); i < count; i++)
	{
		if (!list_modules[i]->Start()) return false;
	}

	//Load Editor Configuration
	if (!game) LoadEditorConfiguration();
	else {
		G_Time->capEnabled = false;
		GameTime::Play();
	}

	running=true;
	return ret;
}

void Application::AddModule(Module* mod)
{
	list_modules.add(mod);
}

// ---------------------------------------------
void Application::PrepareUpdate()
{
	GameTime::Update(G_Time->frameTime);
}

// ---------------------------------------------
void Application::FinishUpdate()
{
    RenderTrace::Scope timing{"limiter"};
	const int limit = G_Time->capEnabled ? G_Time->frameCap : 0;
	if (limit)
	{
		// Follow an absolute cadence. Correct small scheduler overshoots, but
		// restart after a slow frame instead of issuing a burst of catch-up frames.
		const Uint64 period = (1000000000ull + limit / 2) / limit;
		if (limit != previousLimit || frameStart > deadline + period / 4)
			deadline = frameStart;
		deadline += period;
		const Uint64 now = SDL_GetTicksNS();
		if (now < deadline) SDL_DelayPrecise(deadline - now);
		else deadline = now;
	}
	previousLimit = limit;

	// Include time spent waiting for both presentation and the limiter.
	G_Time->frameTime = float(double(SDL_GetTicksNS() - frameStart) / 1e9);
	G_Time->deltaTime = G_Time->frameTime;
}

// Call PreUpdate, Update and PostUpdate on all modules
UpdateStatus Application::Update()
{
    RenderTrace::Scope timing{"update"};
	UpdateStatus ret = UPDATE_CONTINUE;
	if (isStopping) ret = UPDATE_STOP;
	frameStart = SDL_GetTicksNS();
	PrepareUpdate();

	for (int i = 0, count = list_modules.count(); i < count && ret == UPDATE_CONTINUE; i++)
	{
		ret = list_modules[i]->PreUpdate();
	}

	for (int i = 0, count = list_modules.count(); i < count && ret == UPDATE_CONTINUE; i++)
	{
		ret = list_modules[i]->Update();
	}

	for (int i = 0, count = list_modules.count(); i < count && ret == UPDATE_CONTINUE; i++)
	{
		ret = list_modules[i]->PostUpdate();
	}

	if (ret == UPDATE_CONTINUE) FinishUpdate();
	return ret;
}

bool Application::CleanUp()
{
    if (cleaned) return true;
    cleaned=true;
    persist=running && !game;
    bool ok=true;
    for (int i=initialized-1;i>=0;--i) {
        auto module=list_modules[i];
        if (module==renderer3D) {
            try { scene->Stop(); } catch (...) { ok=false; persist=false; }
        }
        try {
            if (!module->CleanUp()) ok=false;
        } catch (const std::exception& e) {
            fprintf(stderr,"Cleanup %s failed: %s\n",module->name.c_str(),e.what());
            ok=false;
        } catch (...) { ok=false; }
        if (!ok) persist=false;
    }
    for (int i=list_modules.count()-1;i>=0;--i) RELEASE(list_modules[i]);
    if (G_Time) Time::Delete();
    return ok;
}

// Keep existing projects' settings when windows are renamed.
static void UpgradeWindowSettings(pugi::xml_node root)
{
	if (!root.child("NativeWindow"))
		root.child("Window").set_name("NativeWindow");

	auto editor = root.child("Editor");
	if (!editor.child("Library"))
		editor.child("Project").set_name("Library");
	if (!editor.child("Ember"))
		editor.child("AIChat").set_name("Ember");
}

static bool ReadEditorConfiguration(pugi::xml_document& config)
{
	const auto result = config.load_file(CONFIG_FILENAME);
	auto root = config.child("config");
	if (!result || !root)
	{
		LOG(LOG_TYPE::ERRO, "Cannot read %s: %s", CONFIG_FILENAME,
			result ? "missing config root" : result.description());
		return false;
	}
	UpgradeWindowSettings(root);
	if (!root.child("NativeWindow")) root.append_child("NativeWindow");
	return true;
}

void Application::LoadEditorConfiguration()
{

	pugi::xml_document config;

	if (!ReadEditorConfiguration(config)) return;

	for (int i = 0, count = list_modules.count(); i < count; i++)
	{
		pugi::xml_node data = config.child("config").child(list_modules[i]->name.c_str());
		list_modules[i]->LoadSettingsData(data);
		
	}

	//Load fps cap
	auto limit = config.child("config").child("Application").child("FpsCap");
	G_Time->capEnabled = limit.attribute("enabled").as_bool(true);
	G_Time->frameCap = SDL_clamp(limit.attribute("value").as_int(60), 1, Time::maxFrameCap);
	
}

void Application::SaveEditorConfiguration()
{
	pugi::xml_document config;

	if (!ReadEditorConfiguration(config)) return;

	for (int i = 0, count = list_modules.count(); i < count; i++)
	{
		pugi::xml_node data = config.child("config").child(list_modules[i]->name.c_str());
		list_modules[i]->SaveSettingsData(data);

	}

	//Save fps cap
	auto application = config.child("config").child("Application");
	if (!application) application = config.child("config").append_child("Application");
	auto limit = application.child("FpsCap");
	if (!limit) limit = application.append_child("FpsCap");
	if (!limit.attribute("value")) limit.append_attribute("value");
	if (!limit.attribute("enabled")) limit.append_attribute("enabled");
	limit.attribute("value") = G_Time->frameCap;
	limit.attribute("enabled") = G_Time->capEnabled;

	try
	{
		std::ostringstream xml;
		config.save(xml);
		GameFiles::replace(CONFIG_FILENAME, xml.str());
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Cannot save %s: %s", CONFIG_FILENAME, error.what());
	}

}

void Application::StopEngine()
{
	if (canQuit && !canQuit()) return;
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

	if (!game) SaveEditorConfiguration();
}
