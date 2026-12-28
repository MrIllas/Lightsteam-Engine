#include "Application.h"
#include "ComponentAnimator.h"
#include "ComponentTransform.h"
#include "FrameBuffer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Graphics.h"
#include "GraphicsLimits.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "Renderer.h"
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;
	using Clock = std::chrono::steady_clock;

	struct Pose
	{
		float camera, move, walk, smoke, time, travel, yaw;
	};

	struct Actor
	{
		ComponentTransform* transform;
		float3 origin;
		std::string movement;
		ComponentAnimator* animator = nullptr;
		float distance = 1;
		float timeScale = 1;
		bool relative = false;
		float phase = 0;
	};

	Json Summary(std::vector<double> samples)
	{
		if (samples.empty()) throw std::runtime_error("No frame timings");
		std::ranges::sort(samples);
		auto at = [&](size_t p)
		{
			return samples[(p * samples.size() + 99) / 100 - 1];
		};
		return {{"samples", samples.size()}, {"medianMs", at(50)}, {"p95Ms", at(95)},
			{"p99Ms", at(99)}, {"maxMs", samples.back()}, {"over16ms", std::ranges::count_if(samples,
				[](double ms) { return ms > 1000.0 / 60.0; })}};
	}

	// Also compile against the archived engine, which predates raster statistics.
	template<typename Stats>
	void RecordQuality(Json& result, const Stats& stats)
	{
		if constexpr (requires { stats.rasterWidth; stats.rasterHeight; stats.effectiveFxaa; stats.occlusionActive; })
		{
			result["raster"] = {stats.rasterWidth, stats.rasterHeight};
			result["fxaa"] = stats.effectiveFxaa;
			result["ambientOcclusion"] = stats.occlusionActive;
		}
	}

	UpdateStatus AdvanceFrame(Application& app)
	{
		// Use the same clock for shader deformation and poses, even during cold compilation.
		// Frame wall times still come from the steady clock.
		auto* time = Time::Instance();
		time->frameTime = float(WorldTime::fixedDeltaTime);
		time->deltaTime = time->frameTime;
		return app.Update();
	}

	Json Measure(Application& app, const Json& fixture, const Json& scene)
	{
		auto* views = CameraProperties::Instance();
		auto* main = views->Main();
		if (!main || Graphics::ValidationEnabled()) throw std::runtime_error("Expected a camera and validation disabled");
		if (scene.contains("quality")) main->camera.Configure(scene.at("quality"));
		auto* camera = main->owner->GetComponent<ComponentTransform>(TRANSFORM);
		std::vector<Actor> actors;
		auto* root = SceneProperties::Instance()->root;
		for (const auto& item : scene.at("items"))
		{
			if (item.at("motion") == "") continue;
			const auto objectName = item.at("name").get<std::string>();
			auto it = std::ranges::find(root->children, objectName, &GameObject::name);
			if (it == root->children.end()) throw std::runtime_error("Missing animated object");
			auto* transform = (*it)->GetComponent<ComponentTransform>(TRANSFORM);
			auto* animator = (*it)->GetComponent<ComponentAnimator>(ANIMATOR);
			if (item.at("motion") == "Walk")
			{
				if (!animator) throw std::runtime_error("Missing animated character");
				animator->Play(item.value("clip", std::string("Run")).c_str(), 0, true);
				animator->speed = 0;
			}
			actors.push_back({transform, transform->position, item.at("motion").get<std::string>(), animator,
				item.value("distance", 1.f), item.value("timeScale", 1.f), item.contains("distance"), item.value("phase", 0.f)});
		}
		std::vector<Pose> poses;
		for (const auto& value : fixture.at("poses"))
		{
			poses.push_back({value.at("camera"), value.at("move"), value.at("walk"), value.at("smoke"), value.at("time"),
				value.value("travel", 0.f), value.value("yaw", 0.f)});
		}
		if (poses.empty()) throw std::runtime_error("Expected a camera path");
		const auto startZ = camera->position.z;
		const auto startYaw = camera->rotation.y;
		const bool cuts = scene.at("name") == "Motion";
		const float cameraOrigin = scene.value("relative", false) ? camera->position.x : 0.f;
		const float panScale = scene.value("pan", 1.f);
		auto frame = [&](size_t index)
		{
			const auto& pose = poses[index % poses.size()];
			camera->position.x = cameraOrigin + pose.camera * panScale;
			camera->position.z = startZ + pose.travel;
			camera->rotation.y = startYaw + pose.yaw;
			if (cuts && index % poses.size() >= 60) camera->position.x += 1;
			for (auto& actor : actors)
			{
				if (actor.movement == "Move") actor.transform->position.x = actor.origin.x + actor.distance * pose.move;
				if (actor.movement == "Smoke") actor.transform->position.y = actor.origin.y + pose.smoke;
				if (actor.movement == "Orbit")
				{
					const float angle = actor.phase + actor.timeScale * pose.time * 3.14159265f;
					actor.transform->position.x = actor.origin.x + .7f * std::sin(angle);
					actor.transform->position.z = actor.origin.z + actor.distance * std::cos(angle);
				}
				if (actor.movement == "Walk")
				{
					actor.transform->position.z = (actor.relative ? actor.origin.z : 0.f) + actor.distance * pose.walk;
					actor.animator->Seek(pose.time * actor.timeScale);
				}
			}
			if (AdvanceFrame(app) != UPDATE_CONTINUE) throw std::runtime_error("Unexpected frame failure");
		};

		const int warmup = fixture.at("warmup");
		const int samples = fixture.at("samples");
		for (int i = 0; i < warmup; ++i) frame(i);
		Graphics::FinishFrames();
		std::vector<double> timings;
		timings.reserve(samples);
#ifdef LIGHTSTEAM_BENCHMARK_DIAGNOSTICS
		std::vector<double> cpu, waits;
		cpu.reserve(samples);
		waits.reserve(samples);
		auto previousWait = Graphics::FrameFenceWaitNs();
#endif
		auto initialFrame = Graphics::FrameCount();
		const auto start = Clock::now();
		auto previous = start;
		for (int i = 0; i < samples; ++i)
		{
			frame(i);
			const auto now = Clock::now();
			timings.push_back(std::chrono::duration<double, std::milli>(now - previous).count());
#ifdef LIGHTSTEAM_BENCHMARK_DIAGNOSTICS
			// This is main-thread elapsed time excluding explicit frame-fence stalls.
			// Driver and scheduling latency still contribute to the elapsed interval.
			const auto wait = Graphics::FrameFenceWaitNs();
			waits.push_back(double(wait - previousWait) / 1e6);
			cpu.push_back((std::max)(0., timings.back() - waits.back()));
			previousWait = wait;
#endif
			previous = now;
		}
		Graphics::FinishFrames();
		auto total = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		const auto& view = views->gameView;
		const auto& stats = view.stats;
		if (Graphics::FrameCount() != initialFrame + samples || GameTime::IsStopped() || !stats.rendered ||
			stats.width != 1920 || stats.height != 1080 || stats.visible < 1 || view.Profile() != RenderProfile::Standard)
		{
			throw std::runtime_error("Invalid Standard 3D run");
		}

		Graphics::BeginMeasurements();
		for (int i = 0; i < samples; ++i) frame(i);
		auto measured = Graphics::EndMeasurements();
		Json gpu;
		for (const auto& [name, times] : measured.milliseconds)
		{
			if (!times.empty()) gpu[name] = Summary({times.begin(), times.end()});
		}
		const auto name = scene.at("name").get<std::string>();
		const auto captures = fixture.at("captures").get<std::vector<int>>();
		for (int i = 0; i <= captures.back(); ++i)
		{
			frame(i);
			if (std::ranges::find(captures, i) == captures.end()) continue;
			Graphics::FinishFrames();
			const auto texture = view.renderer->GetFrameBufffer()->GetTexture();
			if (!Graphics::HasImageDetail(texture)) throw std::runtime_error("Empty frame");
			int width = 0, height = 0;
			const auto pixels = Graphics::CaptureCamera(texture, width, height);
			if (width != 1920 || height != 1080) throw std::runtime_error("Unexpected capture size");
			GameFiles::Write("Frames/" + name + "-" + std::to_string(i) + ".rgba",
				std::string(reinterpret_cast<const char*>(pixels.data()), pixels.size()));
		}
		Json result = {{"scene", name}, {"device", Graphics::DeviceName()}, {"offscreen", true}, {"validation", false},
			{"output", {stats.width, stats.height}}, {"visible", stats.visible}, {"samplesAA", stats.effectiveSamples},
			{"warmup", warmup}, {"frame", Summary(timings)}, {"meanMs", total / samples}, {"fps", samples * 1000 / total},
			{"gpu", gpu}, {"peakAllocatedBytes", measured.peakAllocatedBytes}, {"peakUploadBytes", measured.peakUploadBytes}};
		RecordQuality(result, stats);
#ifdef LIGHTSTEAM_BENCHMARK_DIAGNOSTICS
		result["cpuExcludingFence"] = Summary(cpu);
		result["fenceWait"] = Summary(waits);
		result["peakTextureBytes"] = measured.peakTextureBytes;
		result["peakAttachmentBytes"] = measured.peakAttachmentBytes;
		result["uniqueColorMeshes"] = {{"min", measured.minUniqueMeshes}, {"max", measured.maxUniqueMeshes}};
		result["shadowAtlas"] = {{"frames", measured.shadowFrames}, {"changes", measured.shadowChangeFrames},
			{"entries", measured.shadowEntries}, {"peakTiles", measured.peakShadowTiles},
			{"peakUnallocated", measured.peakUnallocatedShadows}};
		if (fixture.value("frameSeries", false))
		{
			result["series"] = {{"frameMs", timings}, {"cpuExcludingFenceMs", cpu}, {"fenceWaitMs", waits}};
		}
#endif
		return result;
	}
}

int main(int, char**)
{
	try
	{
		std::filesystem::current_path(GameFiles::Binaries());
		auto fixture = Json::parse(GameFiles::Read("Fixtures.json"));
		auto game = nlohmann::json::parse(GameFiles::Read("Game_Data/GameConfig.json")).get<GameConfig>();
		game.Validate();
		game.width = 1920;
		game.height = 1080;
		game.mode = "Borderless";
		game.vsync = false;
		game.development = false;
		NativeWindowProperties::Instance()->flags |= SDL_WINDOW_HIDDEN;
		Graphics::SetRenderBenchmark();
		SDL_SetAppMetadata(game.product.c_str(), game.version.c_str(), nullptr);
		Application app(nullptr, &game);
		if (!app.Init()) throw std::runtime_error("Could not initialize benchmark player");
		Json reports = Json::array();
		const auto count = fixture.at("scenes").size();
		if (!count || count > game.scenes.size()) throw std::runtime_error("Invalid scene count");
		for (size_t i = 0; i < count; ++i)
		{
			const auto& scene = fixture.at("scenes").at(i);
			if (i && !app.scene->RequestBuildScene(i)) throw std::runtime_error("Could not request scene");
			if (AdvanceFrame(app) != UPDATE_CONTINUE || app.scene->CurrentPath() != game.scenes[i])
				throw std::runtime_error("Could not open " + game.scenes[i]);
			reports.push_back(Measure(app, fixture, scene));
			GameFiles::Write("Results.json", reports.dump(2));
		}
		if (!app.CleanUp() || Graphics::ValidationErrors()) return EXIT_FAILURE;
		return EXIT_SUCCESS;
	}
	catch (const std::exception& e)
	{
		GameFiles::Write("Benchmark.error", e.what());
		return EXIT_FAILURE;
	}
}
