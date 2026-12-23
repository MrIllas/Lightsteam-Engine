#include <stdlib.h>
#include "Globals.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "ModuleAI.h"
#include "GameBuilder.h"
#include "ProjectLauncher.h"
#include "ProjectCreation.h"
#include "ProjectCatalog.h"
#include "LSUUID.h"
#include "Shader.h"
#include "BaseShaders.h"
#include "MemLeaks.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include "Graphics.h"
#include <memory>
#include "NativeWindow/NativeWindowProperties.h"
int EmberWorkerMain();
int VulkanTest(bool windowChurn);
int LibraryTest(bool gpu);
int PanelMaximizerTest();
void TestPrimitives(Application& app);
void ScriptTest(Application& app, int frame);
void GizmoTest(Application& app);
void EmberEditorTest(Application& app,int frame);
void HistoryTest(Application&);
void HistoryKeyboardTest(Application&,int);
void ScriptUiTest(Application& app, int frame);
bool ValidateCameraImages();
void TestBuildWorkflow(Application& app, int frame);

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
        return EmberWorkerMain();
	Shader::SetCompiler(Graphics::compile);
	if (argc == 2 && !strcmp(argv[1], "--build-game")) return GameBuilder::commandLine();
	if (argc == 2 && !strcmp(argv[1], "--vulkan-test")) return VulkanTest(false);
	if (argc == 2 && !strcmp(argv[1], "--vulkan-window-test")) return VulkanTest(true);
	if (argc >= 2 && !strcmp(argv[1], "--library-test"))
		return LibraryTest(argc == 3 && !strcmp(argv[2], "--gpu"));
	if (argc == 2 && !strcmp(argv[1], "--panel-test")) return PanelMaximizerTest();
    const bool renderOnly = argc == 2 && !strcmp(argv[1], "--vulkan-benchmark-render");
    const bool benchmark = renderOnly || (argc == 2 && !strcmp(argv[1], "--vulkan-benchmark"));
    if (renderOnly) Graphics::setRenderBenchmark();
    std::vector<double> samples;
    constexpr int warmup = 90;
    const unsigned sampleCount = renderOnly ? 720 : 240;
    Uint64 previous = 0, firstFrame = 0;
    bool benchmarkOK = false;
    const bool checkScene = argc == 2 && !strcmp(argv[1], "--vulkan-scene");
    const bool buildSmoke = argc == 2 && !strcmp(argv[1], "--build-smoke");
    const bool apiTest = argc == 2 && !strcmp(argv[1], "--api-test");
    const bool scripting = apiTest || (argc == 2 && !strcmp(argv[1], "--script-test"));
    const bool scriptUi = argc == 2 && !strcmp(argv[1], "--script-ui-test");
    const bool gizmos = argc == 2 && !strcmp(argv[1], "--gizmos-test");
    const bool historyTest = argc == 2 && !strcmp(argv[1], "--history-test");
    const bool emberTest = argc == 2 && !strcmp(argv[1], "--ember-test");
    const bool primitives = argc == 2 && !strcmp(argv[1], "--primitives-test");
    std::filesystem::path fixture, previousPath;
    if (apiTest || gizmos || emberTest || primitives || historyTest) {
        NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
        previousPath = std::filesystem::current_path();
        const std::string name = apiTest ? "Scripting" : primitives ? "Primitives" : emberTest ? "Ember" : "Gizmos";
        fixture = Projects::create(std::filesystem::temp_directory_path() / ("Lightsteam-" + name + "-" + LS_UUID::Generate()), name);
        if (gizmos) std::filesystem::copy_file(previousPath / "Resources/icons/Windows/window_game.png", fixture / "Assets/GameIcon.png");
        const auto cube = previousPath / "Resources/Meshes/Primitives/cube.fbx";
        if (emberTest && std::filesystem::is_regular_file(cube)) std::filesystem::copy_file(cube, fixture / "cube.fbx");
        if (apiTest) {
            auto shader=InEngineShaders::newShaderTextFile;
            shader.insert(shader.find("uniform sampler2D"),"uniform float strength;\n");
            shader.insert(shader.find("texture(texture_albedo"),"strength + ");
            GameFiles::write(fixture/"Assets/Probe.shader",shader);
            GameFiles::write(fixture/"Assets/Probe.material","");
            GameFiles::write(fixture/"ScriptingTest.fixture","api");
            GameFiles::write(fixture/"Assets/Example.prefab",R"({"GameObjects":[{"UUID":"root","Name":"Spawned","Components":[{"Type":1,"Active":true,"UUID":"t","Position":[0,0,0],"Rotation":[0,0,0],"Scale":[1,1,1]}]}]})");
        }
        Projects::prepareEditor(fixture);
        std::filesystem::current_path(fixture);
    }
    const bool smoke = historyTest || primitives || emberTest || gizmos || scriptUi || scripting || checkScene || buildSmoke || (argc == 2 && !strcmp(argv[1], "--vulkan-smoke"));
    if (!benchmark && !smoke)
    {
        const auto project = Projects::launchEditor();
        if (project.empty())
            return EXIT_SUCCESS;

        NativeWindowProperties::Instance()->title = project + " - Lightsteam Engine";
    }

    bool imagesValid = !checkScene;
    int frames = 0;
    srand((unsigned)time(0));

	int main_return = EXIT_FAILURE;
	main_states state = MAIN_CREATION;
	std::unique_ptr<Application> owner;
    Application* App = nullptr;

	while (state != MAIN_EXIT)
	{
		switch (state)
		{
		case MAIN_CREATION:

			LOG(LOG_TYPE::ENGINE, "-------------- Application Creation --------------");
			owner = std::make_unique<Application>([](Application* app) { return new ModuleEditor(app); });
            App = owner.get();
            if (emberTest || historyTest) App->editor->ai=std::make_unique<ModuleAI>(App,fixture/"TestPreferences");
			state = MAIN_START;
			break;

		case MAIN_START:

			LOG(LOG_TYPE::ENGINE, "-------------- Application Init --------------");
			if (App->Init() == false)
			{
				LOG(LOG_TYPE::ERRO, "Application Init exits with ERROR");
				state = MAIN_EXIT;
			}
			else
			{
				state = MAIN_UPDATE;
				//LOG("-------------- Application Update --------------");
				LOG(LOG_TYPE::ENGINE, "-------------- Engine Ready --------------");
			}

			break;

		case MAIN_UPDATE:
		{
			int update_return = App->Update();
            if (benchmark && update_return == UPDATE_CONTINUE) {
                if (++frames == warmup) {
                    samples.reserve(sampleCount);
                    Graphics::finishFrames();
                    firstFrame = Graphics::frameCount();
                    previous = SDL_GetTicksNS();
                } else if (frames > warmup) {
                    if (samples.size() + 1 == sampleCount) Graphics::finishFrames();
                    auto now = SDL_GetTicksNS();
                    samples.push_back(double(now - previous) / 1e6);
                    previous = now;
                    if (samples.size() == sampleCount) {
                        auto completed = Graphics::frameCount() - firstFrame;
                        double elapsed = 0;
                        for (double ms : samples) elapsed += ms;
                        std::sort(samples.begin(), samples.end());
                        auto time = Time::Instance();
                        int width = 0, height = 0;
                        SDL_GetWindowSizeInPixels(NativeWindowProperties::Instance()->window, &width, &height);
                        printf("BENCH,%s,%d,%d,%d,%llu,%.3f,%.4f,%.4f,%.4f,%s\n",
                            renderOnly ? "render" : "present", width, height,
                            time->capEnabled ? time->frameCap : 0, (unsigned long long)completed,
                            completed * 1000.0 / elapsed, elapsed / sampleCount, samples[sampleCount/2],
                            samples[sampleCount*99/100], Graphics::deviceName().c_str());
                        benchmarkOK = completed == sampleCount;
                        App->StopEngine();
                    }
                }
            }
            if (smoke) {
                if (++frames == 5 && !scriptUi) SDL_SetWindowSize(NativeWindowProperties::Instance()->window,960,640);
                if (historyTest && frames==3) HistoryTest(*App);
                if (historyTest && frames>3) HistoryKeyboardTest(*App,frames);
                if (scripting) ScriptTest(*App, frames);
                if (gizmos && frames == 3) GizmoTest(*App);
                if (emberTest && (frames==3 || frames==6 || frames==68 || frames==86 || frames==94 ||
                    frames==110 || frames==124 || frames==128)) EmberEditorTest(*App,frames);
                if (primitives && frames == 3) TestPrimitives(*App);
                if (scriptUi) ScriptUiTest(*App, frames);
                if (buildSmoke) TestBuildWorkflow(*App, frames);
                if (checkScene && frames == 18) imagesValid = ValidateCameraImages();
                if (frames == (scriptUi?1200:emberTest?130:20)) { App->canQuit=nullptr; App->StopEngine(); }
            }

			if (update_return == UPDATE_ERROR)
			{
				LOG(LOG_TYPE::ERRO, "Application Update exits with ERROR");
				state = MAIN_EXIT;
			}

			if (update_return == UPDATE_STOP)
				state = MAIN_FINISH;
		}
		break;

		case MAIN_FINISH:

			LOG(LOG_TYPE::ENGINE, "-------------- Application CleanUp --------------");
			if (App->CleanUp() == false)
			{
				LOG(LOG_TYPE::ERRO, "Application CleanUp exits with ERROR");
			}
			else
				main_return = EXIT_SUCCESS;

			state = MAIN_EXIT;

			break;

		}
	}

	owner.reset();
	App = nullptr;

	ReportMemoryLeaks();

	LOG(LOG_TYPE::ENGINE, "\nBye :)\n");

    if (!fixture.empty()) {
        std::filesystem::current_path(previousPath);
        std::filesystem::remove_all(fixture);
    }
    if (smoke) {
        printf("Editor frames presented: %llu, validation errors: %d, layer: %s\n",
            (unsigned long long)Graphics::frameCount(), Graphics::validationErrors(),
            Graphics::validationEnabled() ? "on" : "off");
        if (!imagesValid || Graphics::frameCount() < 15 || Graphics::validationErrors()) return EXIT_FAILURE;
    }
    if (benchmark && (!benchmarkOK || Graphics::validationErrors())) return EXIT_FAILURE;
    return main_return;
}
int main(int argc, char** argv)
{
    try {
        return RunEngine(argc, argv);
    } catch (const std::exception& e) {
        fprintf(stderr, "Lightsteam: %s\n", e.what());
        if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Engine", e.what(), nullptr);
        Graphics::shutdown();
        SDL_Quit();
        return EXIT_FAILURE;
    }
}
