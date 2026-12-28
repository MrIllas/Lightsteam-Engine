#include "Application.h"
#include "GameConfig.h"
#include "GraphicsLimits.h"
#include "GraphicsTexture.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include "NativeWindow/NativeWindowProperties.h"
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <algorithm>
#include <chrono>

namespace
{
	void VerifyPrograms(const nlohmann::json& manifest)
	{
		if (!manifest.contains("shaderRequirements")) return;
		const auto& requirements = manifest.at("shaderRequirements");
		if (requirements.value("viewBlockBytes", sizeof(Graphics::ViewData)) != sizeof(Graphics::ViewData) ||
			requirements.value("objectBlockBytes", sizeof(Graphics::ObjectData)) != sizeof(Graphics::ObjectData))
			throw std::runtime_error("Shader layout changed. Rebuild the game with the installed player.");
		if (requirements.contains("images"))
		{
			for (const auto& [path, image] : requirements.at("images").items())
			{
				try
				{
					const auto width = image.at("width").get<uint32_t>();
					const auto height = image.at("height").get<uint32_t>();
					if (image.at("format") == "RGBA16F sampled") Graphics::ValidateRadiance(width, height);
					else if (image.at("format") == "RGBA8 storage") Graphics::ValidateTextureGenerator(width, height);
					else throw std::runtime_error("Unknown image requirement. Rebuild the game with the installed player.");
				}
				catch (const std::exception& e)
				{
					throw std::runtime_error(path + " - " + e.what());
				}
			}
		}
		for (const auto& [path, entry] : requirements.at("programs").items())
		{
			try
			{
				if (entry.value("generator", false)) Graphics::ValidateTextureGenerator(1, 1);
				Graphics::ValidateProgramLimits(entry.at("uniformBlockBytes"), entry.at("sampledImages"),
					entry.value("instancing", false));
			}
			catch (const std::exception& e)
			{
				throw std::runtime_error(path + " - " + e.what());
			}
		}
	}

	void PrepareShowcaseBenchmark(GameConfig& game)
	{
		// Isolate throughput from the editor, validation, VSync and display refresh.
		for (const char* key : {"LIGHTSTEAM_VK_VALIDATION", "LIGHTSTEAM_RENDER_TRACE"})
		{
			if (SDL_getenv(key) && SDL_unsetenv_unsafe(key) != 0)
				throw std::runtime_error("Cannot disable profiling overhead for benchmark");
		}
		game.width = 1920;
		game.height = 1080;
		game.mode = "Borderless";
		game.vsync = false;
		game.development = false;
		NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
		Graphics::SetRenderBenchmark();
	}

	nlohmann::ordered_json BenchmarkShowcase(Application& app, RenderProfile profile)
	{
		using Clock = std::chrono::steady_clock;
		constexpr int warmup = 120;
		constexpr int samples = 600;
		auto* views = CameraProperties::Instance();
		auto* main = views->Main();
		if (!main || Graphics::ValidationEnabled())
			throw std::runtime_error("Showcase benchmark needs the main camera and validation disabled");
		// Hold framing, scene content and the second camera constant across profiles.
		const int poseRate = profile == RenderProfile::Polyx ? 12 : 0;
		main->ApplySettings({{"profile", profile}, {"projection", 1}, {"orthographicSize", 2.5f},
			{"pixelRows", 270}, {"poseRate", poseRate}});
		for (auto* camera : views->gameCameras)
		{
			if (camera->camera.options.mode == CameraOptions::Mode::Always)
				camera->ApplySettings({{"profile", RenderProfile::Standard}, {"poseRate", 0}});
		}
		auto frame = [&]()
		{
			if (app.Update() != UPDATE_CONTINUE) throw std::runtime_error("Player stopped during showcase benchmark");
		};
		for (int i = 0; i < warmup; ++i) frame();
		Graphics::FinishFrames();
		std::vector<double> elapsed;
		elapsed.reserve(samples);
		auto firstFrame = Graphics::FrameCount();
		auto start = Clock::now();
		auto previous = start;
		for (int i = 0; i < samples; ++i)
		{
			frame();
			const auto now = Clock::now();
			elapsed.push_back(std::chrono::duration<double, std::milli>(now - previous).count());
			previous = now;
		}
		Graphics::FinishFrames();
		auto total = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		const auto& view = views->gameView;
		const auto& stats = view.stats;
		bool portrait = false;
		for (const auto* camera : views->gameCameras)
		{
			const auto& lens = camera->camera;
			if (lens.options.mode == CameraOptions::Mode::Always && lens.Profile() == RenderProfile::Standard && !lens.options.polyx.poseRate &&
				lens.stats.rendered && lens.stats.visible > 0) portrait = true;
		}
		if (Graphics::FrameCount() != firstFrame + samples || GameTime::IsStopped() || !portrait ||
			!stats.rendered || stats.width != 1920 || stats.height != 1080 || stats.visible < 1 ||
			view.Profile() != profile || view.options.polyx.poseRate != poseRate ||
			!Graphics::HasImageDetail(view.renderer->GetFrameBufffer()->GetTexture()))
			throw std::runtime_error("Expected 1080p rendering with visible geometry and a live Standard portrait");
		std::ranges::sort(elapsed);
		auto percentile = [&](int p) { return elapsed[(p * samples + 99) / 100 - 1]; };
		// Record GPU timestamps separately so query collection cannot affect the throughput run.
		Graphics::BeginMeasurements();
		for (int i = 0; i < samples; ++i) frame();
		auto measured = Graphics::EndMeasurements();
		if (const auto* capture = SDL_getenv("LIGHTSTEAM_SHOWCASE_CAPTURE"); capture && *capture)
		{
			// Capture outside both timing windows. The editor uses the unmodified path for its own view.
			auto path = std::filesystem::path(reinterpret_cast<const char8_t*>(capture));
			path.replace_extension(profile == RenderProfile::Standard ? ".standard.rgba" : ".polyx.rgba");
			int width = 0, height = 0;
			const auto pixels = Graphics::CaptureCamera(view.renderer->GetFrameBufffer()->GetTexture(), width, height);
			if (width != 1920 || height != 1080) throw std::runtime_error("Showcase camera capture size changed");
			GameFiles::Write(path, std::string(reinterpret_cast<const char*>(pixels.data()), pixels.size()));
		}
		nlohmann::ordered_json gpu;
		for (auto& [name, times] : measured.milliseconds)
		{
			std::ranges::sort(times);
			auto at = [&](size_t p) { return times[(p * times.size() + 99) / 100 - 1]; };
			gpu[name] = {{"samples", times.size()}, {"medianMs", at(50)}, {"p95Ms", at(95)}, {"p99Ms", at(99)}};
		}
		return {{"profile", profile == RenderProfile::Standard ? "Standard" : "Polyx"}, {"projection", "Orthographic"},
			{"gpu", gpu}, {"peakAllocatedBytes", measured.peakAllocatedBytes}, {"peakUploadBytes", measured.peakUploadBytes},
			{"output", {stats.width, stats.height}}, {"portrait", "Standard"}, {"visible", stats.visible}, {"poseRate", poseRate},
			{"warmup", warmup}, {"samples", samples}, {"meanMs", total / samples}, {"fps", samples * 1000 / total},
			{"medianMs", percentile(50)}, {"p95Ms", percentile(95)}, {"p99Ms", percentile(99)}};
	}
}

int main(int argc, char** argv)
{
	try
	{
		std::filesystem::current_path(GameFiles::Binaries());
		auto manifest = nlohmann::json::parse(GameFiles::Read("Game_Data/GameConfig.json"));
		if (manifest.at("format") != 1) throw std::runtime_error("Unsupported game package version.");
		auto game = manifest.get<GameConfig>();
		game.Validate();
		const bool scriptTest = argc == 2 && std::string(argv[1]) == "--script-test";
		const bool verify = argc == 2 && std::string(argv[1]) == "--verify-scene";
		const bool benchmark = argc == 2 && std::string(argv[1]) == "--rendering-showcase-benchmark";
		if (benchmark) PrepareShowcaseBenchmark(game);
		const bool smoke = verify || (argc == 2 && std::string(argv[1]) == "--smoke");
		const auto startup = argc == 3 && std::string(argv[1]) == "--scene" ? std::stoul(argv[2]) : 0UL;
		SDL_SetAppMetadata(game.product.c_str(), game.version.c_str(), nullptr);
		Application app(nullptr, &game);
		if (!app.Init()) throw std::runtime_error("Could not initialize the game. Check Game_Data and Vulkan support.");
		VerifyPrograms(manifest);
		if (startup && !app.scene->RequestBuildScene(startup)) throw std::runtime_error("Invalid startup scene");
		if (benchmark)
		{
			if (app.Update() != UPDATE_CONTINUE) throw std::runtime_error("Cannot load the showcase");
			nlohmann::ordered_json report = {{"device", Graphics::DeviceName()}, {"offscreen", true}, {"validation", false}};
			for (auto profile : {RenderProfile::Standard, RenderProfile::Polyx})
				report["runs"].push_back(BenchmarkShowcase(app, profile));
			if (!app.CleanUp() || Graphics::ValidationErrors()) return EXIT_FAILURE;
			GameFiles::Write("RenderingBenchmark.json", report.dump(2));
			puts(report.dump().c_str());
			return EXIT_SUCCESS;
		}
		size_t sceneIndex = 0;
		int frames = 0;
		bool passed = !smoke;
		auto window = NativeWindowProperties::Instance()->window;
		for (;;)
		{
			auto result = app.Update();
			if (result == UPDATE_ERROR) throw std::runtime_error("Game update failed.");
			if (result == UPDATE_STOP) break;
			++frames;
			if (game.development && frames % 30 == 1)
			{
				auto title = game.product + " [Development]  " + app.scene->CurrentPath() + "  " +
					std::to_string(int(GameTime::GetDeltaTime() * 1000)) + " ms";
				SDL_SetWindowTitle(window, title.c_str());
			}
			if (scriptTest && (frames == 1 || frames == 4))
			{
				auto cameras = CameraProperties::Instance();
				auto& view = cameras->gameView;
				Scripts::Json trace = {{"frame", frames}, {"scene", app.scene->CurrentPath()},
					{"cameraX", view.position.x}, {"messages", Scripts::messages}};
				puts(trace.dump().c_str());
				if (frames == 4) break;
			}
			if (!smoke) continue;
			if (frames == 5 && game.mode == "Windowed") SDL_SetWindowSize(window, 800, 450);
			if (frames == 20)
			{
				Graphics::FinishFrames();
				auto cameras = CameraProperties::Instance();
				auto renderer = cameras->gameView.renderer;
				if (verify && !Graphics::HasImageDetail(renderer->GetFrameBufffer()->GetTexture()))
				{
					throw std::runtime_error("No image detail in " + app.scene->CurrentPath());
				}
				if (app.scene->CurrentPath() != game.scenes.at(sceneIndex) || GameTime::IsStopped())
				{
					throw std::runtime_error("Scene did not start.");
				}
				if (++sceneIndex == game.scenes.size())
				{
					passed = Graphics::FrameCount() >= 15 * sceneIndex;
					break;
				}
				app.scene->RequestBuildScene(sceneIndex);
				frames = 0;
			}
		}
		if (!app.CleanUp() || !passed || Graphics::ValidationErrors()) return EXIT_FAILURE;
		if (smoke)
		{
			printf("Player: %zu scenes, %llu frames, %s\n", sceneIndex,
				static_cast<unsigned long long>(Graphics::FrameCount()),
				Graphics::ValidationEnabled() ? "validation enabled, zero errors" : "validation disabled");
		}
		return EXIT_SUCCESS;
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "Lightsteam Player: %s\n", e.what());
		Graphics::Shutdown();
		SDL_Quit();
		if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Player", e.what(), nullptr);
		return EXIT_FAILURE;
	}
}
