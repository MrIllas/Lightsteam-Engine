#include <stdlib.h>
#include "Globals.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "GameBuilder.h"
#include "ProjectLauncher.h"
#include "Shader.h"
#include "MemLeaks.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include "Graphics.h"
#include "NativeWindow/NativeWindowProperties.h"
int VulkanTest();
int LibraryTest(bool gpu);
void ScriptTest(Application& app, int frame);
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
	Shader::SetCompiler(Graphics::compile);
	if (argc == 2 && !strcmp(argv[1], "--build-game")) return GameBuilder::commandLine();
	if (argc == 2 && !strcmp(argv[1], "--vulkan-test")) return VulkanTest();
	if (argc >= 2 && !strcmp(argv[1], "--library-test"))
		return LibraryTest(argc == 3 && !strcmp(argv[2], "--gpu"));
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
    const bool scripting = argc == 2 && !strcmp(argv[1], "--script-test");
    const bool scriptUi = argc == 2 && !strcmp(argv[1], "--script-ui-test");
    const bool smoke = scriptUi || scripting || checkScene || buildSmoke || (argc == 2 && !strcmp(argv[1], "--vulkan-smoke"));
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
	Application* App = nullptr;

	while (state != MAIN_EXIT)
	{
		switch (state)
		{
		case MAIN_CREATION:

			LOG(LOG_TYPE::ENGINE, "-------------- Application Creation --------------");
			App = new Application([](Application* app) { return new ModuleEditor(app); });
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
                if (scripting) ScriptTest(*App, frames);
                if (scriptUi) ScriptUiTest(*App, frames);
                if (buildSmoke) TestBuildWorkflow(*App, frames);
                if (checkScene && frames == 18) imagesValid = ValidateCameraImages();
                if (frames == (scriptUi?1200:20)) App->StopEngine();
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

	delete App;
	App = nullptr;

	ReportMemoryLeaks();

	LOG(LOG_TYPE::ENGINE, "\nBye :)\n");

    if (smoke) {
        printf("Editor frames presented: %llu, validation errors: %d\n",
            (unsigned long long)Graphics::frameCount(), Graphics::validationErrors());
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
