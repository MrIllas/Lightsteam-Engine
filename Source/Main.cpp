#include "AudioTest.h"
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
#include "ProjectCreation.h"
#include "ProjectCatalog.h"
#include "LSUUID.h"
#include "Material.h"
#include "Shader.h"
#include "ShaderCompiler.h"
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
int AnimationTest(bool benchmark);
void TestAnimatedBuild();
void TestShowcase(bool exportPlayer, bool benchmark);
void TestPolyxPan(Application& app, int frame);
void BenchmarkAnimatedScene(Application& app);
void UIValidation(Application& app);
int VulkanTest(bool windowChurn);
int LibraryTest(bool gpu);
int PanelMaximizerTest();
void TestPrimitives(Application& app);
void TestAnimatedCharacter(Application& app, int frame);
void ScriptTest(Application& app, int frame);
void GizmoTest(Application& app);
void EmberEditorTest(Application& app, int frame);
void VaultEditorTest(Application& app, int frame);
void EmberTrialTest(Application& app, int frame);
void HistoryTest(Application&);
void HistoryKeyboardTest(Application&, int);
void InspectorTest(Application& app, int frame);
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
	{
		return EmberWorkerMain();
	}
	Shader::SetCompiler(ShaderCompiler::CompileEditor);
	if (argc == 2 && !strcmp(argv[1], "--animation-test")) return AnimationTest(false);
	if (argc == 2 && !strcmp(argv[1], "--animation-benchmark")) return AnimationTest(true);
	if (argc == 2 && !strcmp(argv[1], "--audio-test")) return AudioTest(false);
	if (argc == 2 && !strcmp(argv[1], "--audio-benchmark")) return AudioTest(true);
	if (argc == 2 && !strcmp(argv[1], "--build-game")) return GameBuilder::CommandLine();
	if (argc == 2 && !strcmp(argv[1], "--vulkan-test")) return VulkanTest(false);
	if (argc == 2 && !strcmp(argv[1], "--vulkan-window-test")) return VulkanTest(true);
	if (argc >= 2 && !strcmp(argv[1], "--library-test"))
	{
		return LibraryTest(argc == 3 && !strcmp(argv[2], "--gpu"));
	}
	if (argc == 2 && !strcmp(argv[1], "--panel-test")) return PanelMaximizerTest();
	const bool renderOnly = argc == 2 && !strcmp(argv[1], "--vulkan-benchmark-render");
	const bool benchmark = renderOnly || (argc == 2 && !strcmp(argv[1], "--vulkan-benchmark"));
	if (renderOnly) Graphics::SetRenderBenchmark();
	std::vector<double> samples;
	constexpr int warmup = 90;
	const unsigned sampleCount = renderOnly ? 720 : 240;
	Uint64 previous = 0, firstFrame = 0;
	bool benchmarkOK = false;
	const bool checkScene = argc == 2 && !strcmp(argv[1], "--vulkan-scene");
	const bool buildSmoke = argc == 2 && !strcmp(argv[1], "--build-smoke");
	const bool uiTest = argc == 2 && !strcmp(argv[1], "--ui-test");
	const bool apiTest = argc == 2 && !strcmp(argv[1], "--api-test");
	const bool scripting = apiTest || (argc == 2 && !strcmp(argv[1], "--script-test"));
	const bool scriptUi = argc == 2 && !strcmp(argv[1], "--script-ui-test");
	const bool gizmos = argc == 2 && !strcmp(argv[1], "--gizmos-test");
	const bool inspectorTest = argc == 2 && !strcmp(argv[1], "--inspector-test");
	const bool historyTest = argc == 2 && !strcmp(argv[1], "--history-test");
	const bool vaultTest = argc == 2 && !strcmp(argv[1], "--vault-test");
	const bool teamTest = argc == 2 && !strcmp(argv[1], "--ember-team-test");
	const bool emberTest = teamTest || (argc == 2 && !strcmp(argv[1], "--ember-test"));
	const bool trialTest = argc == 2 && !strcmp(argv[1], "--ember-trial-test");
	const bool exportAnimation = argc == 2 && !strcmp(argv[1], "--animation-export-test");
	const bool exportShowcase = argc == 2 && !strcmp(argv[1], "--rendering-showcase-export-test");
	const bool benchmarkShowcase = argc == 2 && !strcmp(argv[1], "--rendering-showcase-benchmark");
	const bool polyxPan = argc == 2 && !strcmp(argv[1], "--polyx-pan-test");
	const bool showcase = exportShowcase || benchmarkShowcase || polyxPan || (argc == 2 && !strcmp(argv[1], "--rendering-showcase-test"));
	const bool animationBenchmark = argc == 2 && !strcmp(argv[1], "--animation-render-benchmark");
	const bool animation = exportAnimation || animationBenchmark || (argc == 2 && !strcmp(argv[1], "--animation-scene-test"));
	if (animation || showcase)
	{
		setvbuf(stdout, nullptr, _IONBF, 0);
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		_set_error_mode(_OUT_TO_STDERR);
#ifdef _DEBUG
		_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
		_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	}
	const bool primitives = argc == 2 && !strcmp(argv[1], "--primitives-test");
	std::filesystem::path fixture, previousPath;
	std::unique_ptr<Ember::TrialHost> trial; // Practice run in a hidden editor.
	if (argc == 3 && !strcmp(argv[1], "--ember-trial"))
	{
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		trial = std::make_unique<Ember::TrialHost>(Projects::FromUtf8(argv[2]));
		NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
		std::filesystem::current_path(trial->Project());
	}
	if (animation || showcase || vaultTest || uiTest || inspectorTest || apiTest || gizmos || emberTest || trialTest || primitives || historyTest)
	{
		NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
		previousPath = std::filesystem::current_path();
		std::string name = "Gizmos";
		if (animation) name = "Animation";
		else if (showcase) name = "Rendering";
		else if (vaultTest) name = "Vault";
		else if (uiTest)
			name = "GameUI";
		else if (inspectorTest)
			name = "Inspector";
		else if (apiTest) name = "Scripting";
		else if (primitives) name = "Primitives";
		else if (emberTest || trialTest) name = "Ember";
		fixture = Projects::Create(std::filesystem::temp_directory_path() / ("Lightsteam-" + name + "-" + LS_UUID::Generate()),
			name, polyxPan ? RenderProfile::Polyx : RenderProfile::Standard, showcase);
		if (showcase && !benchmarkShowcase)
		{
			// A temporary 64 x 32 RGBE panorama. The two hemispheres have red radiance 8 and 4.
			std::string sky = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 32 +X 64\n";
			for (int y = 0; y < 32; ++y)
			{
				const uint8_t row[] = {2, 2, 0, 64, 192, uint8_t(y < 16 ? 128 : 64), 192, 32, 192, 8, 192, 132};
				sky.append(reinterpret_cast<const char*>(row), sizeof(row));
			}
			GameFiles::Write(fixture / "Assets/Rendering/LinearSky.hdr", sky);
		}
		if (vaultTest || teamTest)
		{
			auto root = fixture / ".lightsteam/TestVault";
			GameFiles::Write(root / "Sounds/Bird.wav", AudioTestSignal());
			GameFiles::Write(root / "Notes.txt", "isolated test content");
			std::filesystem::copy_file(previousPath / "Resources/icons/Windows/window_game.png", root / "Sprite.png");
			std::filesystem::copy_file(previousPath / "Resources/Meshes/Primitives/cube.fbx", root / "Cube.fbx");
		}
		if (gizmos) std::filesystem::copy_file(previousPath / "Resources/icons/Windows/window_game.png", fixture / "Assets/GameIcon.png");
		const auto cube = previousPath / "Resources/Meshes/Primitives/cube.fbx";
		if (emberTest || inspectorTest || uiTest) GameFiles::Write(fixture / "Assets/Signal.wav", AudioTestSignal());
		if (emberTest && std::filesystem::is_regular_file(cube)) std::filesystem::copy_file(cube, fixture / "cube.fbx");
		if (uiTest)
		{
			GameFiles::Write(fixture / "Assets/Controls.lssui", "Button { opacity: 1; }");
			GameFiles::Write(fixture / "Assets/Screen.rendertexture", R"({"width":128,"height":64})");
			std::string white(18, 0);
			white[2] = 2;
			white[12] = white[14] = 1;
			white[16] = 24;
			GameFiles::Write(fixture / "Assets/White.tga", white + "\xff\xff\xff");
		}
		if (apiTest)
		{
			auto shader = InEngineShaders::newShaderTextFile;
			shader.insert(shader.find("albedo (\"Albedo\""), "strength (\"Strength\", Range(0, 2)) = 0\n\t\t");
			shader.insert(shader.find("float4 tint;"), "float strength;\n\tfloat4 globalTint;\n\t");
			shader.insert(shader.find("return surface;"), "surface.rgb += strength * globalTint.rgb;\n\t\t");
			GameFiles::Write(fixture / "Assets/Signal.wav", AudioTestSignal());
			GameFiles::Write(fixture / "Assets/Track.wav", AudioTestSignal());
			GameFiles::Write(fixture / "Assets/Score.playlist", R"({"tracks":[],"repeat":"Playlist","shuffle":false})");
			GameFiles::Write(fixture / "Assets/Probe.shader", shader);
			GameFiles::Write(fixture / "Assets/Probe.material", "");
			GameFiles::Write(fixture / "Assets/Feed.rendertexture", R"({"width":128,"height":64,"updateMode":2})");
			GameFiles::Write(fixture / "Assets/Backdrop.skybox", "{}");
			GameFiles::Write(fixture / "Assets/Ink.renderprofile",
				R"({"profile":5,"outline":0.75,"outlineWidth":2,"inkColor":[0.125,0.25,0.5],"palette":[[0,0,0],[1,1,1]],"dither":0.5})");
			GameFiles::Write(fixture / "Assets/Other.rendertexture", R"({"width":64,"height":64,"updateMode":2})");
			std::string panorama(18 + 8 * 4 * 3, 0);
			panorama[2] = 2;
			panorama[12] = 8;
			panorama[14] = 4;
			panorama[16] = 24;
			for (size_t i = 18; i < panorama.size(); i += 3) panorama[i] = char(255);
			GameFiles::Write(fixture / "Assets/Panorama.tga", panorama);
			for (size_t i = 18; i < panorama.size(); i += 3)
			{
				panorama[i] = 0;
				panorama[i + 2] = char(255);
			}
			GameFiles::Write(fixture / "Assets/Front.tga", panorama);
			GameFiles::Write(fixture / "ScriptingTest.fixture", "api");
			GameFiles::Write(fixture / "Assets/Example.prefab", R"({"GameObjects":[{"UUID":"root","Name":"Spawned","Components":[{"Type":1,"Active":true,"UUID":"t","Position":[0,0,0],"Rotation":[0,0,0],"Scale":[1,1,1]}]}]})");
		}
		Projects::PrepareEditor(fixture);
		std::filesystem::current_path(fixture);
	}
	int smokeFrames = vaultTest ? 40 : 20;
	if (inspectorTest) smokeFrames = 53;
	else if (scriptUi) smokeFrames = 1200;
	else if (emberTest && !teamTest) smokeFrames = 166;
	else if (historyTest) smokeFrames = 84;

	const bool smoke = animation || showcase || vaultTest || uiTest || inspectorTest || historyTest || primitives || emberTest || trialTest || gizmos || scriptUi ||
					   scripting || checkScene || buildSmoke || (argc == 2 && !strcmp(argv[1], "--vulkan-smoke"));
	if (!benchmark && !smoke && !trial)
	{
		const auto project = Projects::LaunchEditor();
		if (project.empty())
		{
			return EXIT_SUCCESS;
		}

		NativeWindowProperties::Instance()->title = project + " - Lightsteam Engine";
	}

	bool imagesValid = !checkScene && !showcase;
	int frames = 0;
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
				owner = std::make_unique<Application>([](Application* app) { return new ModuleEditor(app); },
					nullptr, [](Application* app) -> Module* { return new ModuleEvolveEmber(app); });
				app = owner.get();
				if (!fixture.empty()) app->editor->vaultDirectory = fixture / ".lightsteam" / "TestVault";
				else if (trial || smoke || benchmark) app->editor->vaultDirectory = ".";
				if (vaultTest || inspectorTest || emberTest || trialTest || historyTest) app->editor->ai = std::make_unique<ModuleAI>(app, fixture / "TestPreferences");
				if (trial) app->editor->ai = std::make_unique<ModuleAI>(app, trial->Preferences());
				if (trial || trialTest) Authoring::GetProject().Contain();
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
				if (benchmark && updateReturn == UPDATE_CONTINUE)
				{
					if (++frames == warmup)
					{
						samples.reserve(sampleCount);
						Graphics::FinishFrames();
						firstFrame = Graphics::FrameCount();
						previous = SDL_GetTicksNS();
					}
					else if (frames > warmup)
					{
						if (samples.size() + 1 == sampleCount) Graphics::FinishFrames();
						auto now = SDL_GetTicksNS();
						samples.push_back(double(now - previous) / 1e6);
						previous = now;
						if (samples.size() == sampleCount)
						{
							auto completed = Graphics::FrameCount() - firstFrame;
							double elapsed = 0;
							for (double ms : samples)
							{
								elapsed += ms;
							}
							std::sort(samples.begin(), samples.end());
							printf("Frame time p95 %.4f ms\n", samples[sampleCount * 95 / 100]);
							auto time = Time::Instance();
							int width = 0, height = 0;
							SDL_GetWindowSizeInPixels(NativeWindowProperties::Instance()->window, &width, &height);
							printf("BENCH,%s,%d,%d,%d,%llu,%.3f,%.4f,%.4f,%.4f,%s\n",
								renderOnly ? "render" : "present", width, height,
								time->capEnabled ? time->frameCap : 0, (unsigned long long)completed,
								completed * 1000.0 / elapsed, elapsed / sampleCount, samples[sampleCount / 2],
								samples[sampleCount * 99 / 100], Graphics::DeviceName().c_str());
							benchmarkOK = completed == sampleCount;
							app->StopEngine();
						}
					}
				}
				if (smoke)
				{
					if (++frames == 5 && !scriptUi)
					{
						auto* window = NativeWindowProperties::Instance()->window;
						if (polyxPan) SDL_SetWindowSize(window, 1920, 1080);
						else SDL_SetWindowSize(window, 960, 640);
					}
					if (uiTest && frames == 3)
						UIValidation(*app);
					if (vaultTest)
					{
						if (frames == 8) SDL_SetWindowSize(NativeWindowProperties::Instance()->window, 1920, 1080);
						VaultEditorTest(*app, frames);
					}
					if (inspectorTest) InspectorTest(*app, frames);
					if (historyTest && frames == 3) HistoryTest(*app);
					if (historyTest && frames > 3) HistoryKeyboardTest(*app, frames);
					if (scripting) ScriptTest(*app, frames);
					if (gizmos && frames == 3) GizmoTest(*app);
					if (teamTest && frames == 3) EmberEditorTest(*app, 0);
					if (emberTest && !teamTest && (frames == 3 || frames == 6 || frames == 68 || frames == 86 || frames == 94 || frames == 102 || frames == 110 || frames == 124 ||
						frames == 128 || frames == 136 || frames == 144 || frames == 164)) EmberEditorTest(*app, frames);
					if (trialTest && (frames == 3 || frames == 8 || frames == 18))
					{
						EmberTrialTest(*app, frames);
					}
					if (animationBenchmark && frames == 3) BenchmarkAnimatedScene(*app);
					if (animation && !animationBenchmark) TestAnimatedCharacter(*app, frames);
					if (exportAnimation && frames == 18) TestAnimatedBuild();
					if (primitives && frames == 3) TestPrimitives(*app);
					if (scriptUi) ScriptUiTest(*app, frames);
					if (buildSmoke) TestBuildWorkflow(*app, frames);
					if ((checkScene || showcase) && frames == 18) imagesValid = ValidateCameraImages();
					if (polyxPan) TestPolyxPan(*app, frames);
					else if (showcase && frames == 18) TestShowcase(exportShowcase, benchmarkShowcase);
					if (frames == smokeFrames)
					{
						app->canQuit = nullptr;
						app->StopEngine();
					}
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

	if (!fixture.empty())
	{
		std::filesystem::current_path(previousPath);
		std::filesystem::remove_all(fixture);
	}
	if (smoke)
	{
		printf("Editor frames presented: %llu, validation errors: %d, layer: %s\n",
			(unsigned long long)Graphics::FrameCount(), Graphics::ValidationErrors(),
			Graphics::ValidationEnabled() ? "on" : "off");
		if (!imagesValid || Graphics::FrameCount() < 15 || Graphics::ValidationErrors()) return EXIT_FAILURE;
	}
	if (benchmark && (!benchmarkOK || Graphics::ValidationErrors())) return EXIT_FAILURE;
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
		if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Engine", e.what(), nullptr);
		Graphics::Shutdown();
		SDL_Quit();
		return EXIT_FAILURE;
	}
}
