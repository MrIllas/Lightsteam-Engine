#include "PlayerAPI.h"
#include "Renderer.h"
#include "Application.h"
#include "ComponentCamera.h"
#include "CameraAsset.h"
#include "ModuleResources.h"
#if LIGHTSTEAM_HAS_POLYX
#include "Pipelines/Polyx/TexelSplatting.h"
#endif
#include "VisualPick.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Gizmos/Gizmos.h"
#include "Graphics.h"
#include "ModuleInput.h"
#include "ModuleRenderer3D.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ScriptRuntime.h"
#include "imgui.h"
#include <algorithm>
#include <optional>

namespace PlayerAPI
{
	namespace
	{
		using Json = nlohmann::ordered_json;
		GameConfig config;
		std::optional<GameConfig> editorSettings;
		std::string playProfile;

		std::filesystem::path GraphicsPreferences()
		{
			if (config.gameId.empty() || config.gameId.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
				return {};
			char* directory = SDL_GetPrefPath("Lightsteam", config.gameId.c_str());
			if (!directory)
				return {};
			std::filesystem::path folder(reinterpret_cast<const char8_t*>(directory));
			SDL_free(directory);
			return folder / "Graphics.json";
		}

		void SetGraphicsProfile(const std::string& id, bool player)
		{
			if (GameTime::IsStopped())
				throw std::runtime_error("Changing graphics profiles requires Play.");
			if (!config.graphics.Select(id))
				throw std::runtime_error("Unknown graphics profile for this pipeline.");
			if (!player)
			{
				playProfile = id;
				return;
			}
			try
			{
				const std::filesystem::path path = GraphicsPreferences();
				if (!path.empty())
					GameFiles::Replace(path, Json{{"profile", id}}.dump());
			}
			catch (const std::exception& error)
			{
				SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not save graphics preference: %s", error.what());
			}
		}
		bool quitRequested = false;
		std::optional<bool> savedVsync;

		struct Viewport
		{
			bool offscreen = false;
			SDL_WindowID window = 0;
			SDL_Rect image{};
			SDL_Rect clip{};
		};
		Viewport gameView;

		struct Line
		{
			float3 from, to;
			float4 color;
			double end;
			bool depth;
			bool fresh = true;
		};
		std::vector<Line> lines;

		enum class Lock
		{
			None,
			Locked,
			Confined
		};
		struct
		{
			bool visible = true;
			Lock mode = Lock::None;
			SDL_WindowID appliedTo = 0;
			bool noCursorChange = false;
		} cursor;

		Viewport GetViewport(const Application& app)
		{
			if (app.editor && gameView.image.w > 0)
				return gameView;
			Viewport view;
			view.offscreen = app.Offscreen();
			view.image = {
				0, 0, std::clamp(config.width, app.Offscreen() ? 1 : 320, 16384), std::clamp(config.height, app.Offscreen() ? 1 : 180, 16384)};
			if (app.game)
			{
				SDL_Window* window = NativeWindowProperties::Instance()->window;
				view.window = SDL_GetWindowID(window);
				int w = 0, h = 0;
				if (SDL_GetWindowSize(window, &w, &h) && w > 0 && h > 0)
				{
					view.image.w = w;
					view.image.h = h;
				}
			}
			view.clip = view.image;
			return view;
		}

		bool Focused(SDL_Window* window)
		{
			return window && window == SDL_GetKeyboardFocus() && !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
		}

		bool OverGame(const Application& app, SDL_Window* window, const SDL_Rect& clip)
		{
			SDL_Point mouse{int(std::floor(app.input->GetMouseX())), int(std::floor(app.input->GetMouseY()))};
			return window && window == SDL_GetMouseFocus() && SDL_PointInRect(&mouse, &clip);
		}

		void ReleaseCursor()
		{
			if (!cursor.appliedTo)
				return;
			if (SDL_Window* window = SDL_GetWindowFromID(cursor.appliedTo))
			{
				SDL_SetWindowRelativeMouseMode(window, false);
				SDL_SetWindowMouseRect(window, nullptr);
			}
			if (ImGui::GetCurrentContext() && !cursor.noCursorChange)
			{
				ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
			}
			SDL_ShowCursor();
			cursor.appliedTo = 0;
		}

		void UpdateCursor(const Application& app)
		{
			if (!app.game && !app.editor)
				return;
			if (app.editor && app.input->GetKey(SDL_SCANCODE_ESCAPE) == KEY_DOWN)
			{
				cursor.visible = true;
				cursor.mode = Lock::None;
			}
			if ((cursor.visible && cursor.mode == Lock::None) || GameTime::IsPaused() || GameTime::IsStopped() ||
				(app.editor && (!Scripts::gameFocused || !ImGui::GetCurrentContext() || ImGui::GetIO().WantTextInput)))
			{
				ReleaseCursor();
				return;
			}
			PlayerAPI::Viewport view = GetViewport(app);
			SDL_Window* window = view.window ? SDL_GetWindowFromID(view.window) : nullptr;
			if (!Focused(window) || SDL_RectEmpty(&view.clip) || (cursor.mode == Lock::None && !OverGame(app, window, view.clip)))
			{
				ReleaseCursor();
				return;
			}
			if (cursor.appliedTo != view.window)
				ReleaseCursor();
			if (!cursor.appliedTo)
			{
				cursor.appliedTo = view.window;
				cursor.noCursorChange = ImGui::GetCurrentContext() && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange);
			}
			if (ImGui::GetCurrentContext())
				ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
			bool locked = cursor.mode == Lock::Locked;
			if (SDL_GetWindowRelativeMouseMode(window) != locked)
				SDL_SetWindowRelativeMouseMode(window, locked);
			const SDL_Rect* current = SDL_GetWindowMouseRect(window);
			// A locked pointer still moves unseen, so keep its clicks inside the game view.
			if (cursor.mode != Lock::None)
			{
				if (!current || !SDL_RectsEqual(current, &view.clip))
					SDL_SetWindowMouseRect(window, &view.clip);
			}
			else if (current)
				SDL_SetWindowMouseRect(window, nullptr);
			if (locked || !cursor.visible)
				SDL_HideCursor();
			else
				SDL_ShowCursor();
		}

		Json Pointer(const Application& app, bool input, bool motion)
		{
			PlayerAPI::Viewport view = GetViewport(app);
			SDL_Window* window = view.window ? SDL_GetWindowFromID(view.window) : nullptr;
			input = input && Focused(window) && (SDL_GetWindowRelativeMouseMode(window) || OverGame(app, window, view.clip));
			if (motion)
			{
				return {{"X", input ? app.input->GetMouseXMotion() : 0.f}, {"Y", input ? app.input->GetMouseYMotion() : 0.f}};
			}
			if (!input)
				return {{"X", -1}, {"Y", -1}};
			if (SDL_GetWindowRelativeMouseMode(window))
				return {{"X", view.image.w * .5f}, {"Y", view.image.h * .5f}};
			return {{"X", app.input->GetMouseX() - view.image.x}, {"Y", app.input->GetMouseY() - view.image.y}};
		}

		Json Xyz(float3 p)
		{
			return {{"X", p.x}, {"Y", p.y}, {"Z", p.z}};
		}
		float3 Vec(const Json& a, int i = 0)
		{
			return {a.at(i), a.at(i + 1), a.at(i + 2)};
		}
		Json Matrix(const float4x4& m)
		{
			Json result = Json::array();
			for (const float (&row)[4] : m.v)
			{
				for (float value : row)
				{
					result.push_back(value);
				}
			}
			return result;
		}

		struct ScreenRect
		{
			float x, y, width, height;
		};

		ScreenRect ScreenArea(CameraRect area, float2 scale)
		{
			return {area.x * scale.x, area.y * scale.y, area.width * scale.x, area.height * scale.y};
		}

		CameraMapping ViewMapping(const Camera& camera, const Viewport& display, float2& scale)
		{
			const SDL_Rect& view = display.image;
			scale = float2(1, 1);
			if (camera.options.mode == CameraOptions::Mode::Texture)
			{
				CameraAsset* target = CameraAsset::Find(camera.options.target, RESOURCE_TYPE::RENDER_TEXTURE);
				if (target)
				{
					const nlohmann::ordered_json& data = target->Settings();
					return camera.Mapping(data.at("width"), data.at("height"));
				}
			}
			// A high-DPI player or scaled Game panel can present a different number
			// of logical pixels, even in Update before the camera binds for drawing.
			CameraProperties* cameras = CameraProperties::Instance();
			Renderer* renderer = cameras->gameView.renderer;
			if ((display.offscreen || ((cameras->boundToken || display.window) && !Scripts::syntheticInput)) && renderer &&
				renderer->size.x > 0 && renderer->size.y > 0 && view.w > 0 && view.h > 0)
			{
				scale = float2(view.w / renderer->size.x, view.h / renderer->size.y);
				return camera.Mapping(int(renderer->size.x), int(renderer->size.y));
			}
			return camera.Mapping(view.w, view.h);
		}

		bool WorldToScreen(const CameraLens& f, const ScreenRect& view, float3& point)
		{
			float3 relative = point - f.pos;
			float depth = f.front.Dot(relative);
			bool ortho = f.type == OrthographicFrustum;
			if (!ortho && fabsf(depth) < 1e-7f)
				return false;
			float halfWidth = ortho ? f.orthographicWidth * .5f : depth * tanf(f.horizontalFov * .5f);
			float halfHeight = ortho ? f.orthographicHeight * .5f : depth * tanf(f.verticalFov * .5f);
			float x = f.WorldRight().Dot(relative) / halfWidth;
			float y = f.up.Dot(relative) / halfHeight;
			point = {view.x + (x + 1) * .5f * view.width, view.y + (1 - y) * .5f * view.height, depth};
			return true;
		}

		bool Pickable(const ComponentCamera& component, const CameraProperties& views)
		{
			if (!component.ActiveInScene())
				return false;
			const CameraOptions& options = component.camera.options;
			if (options.mode == CameraOptions::Mode::MainOnly)
			{
				if (views.boundToken)
					return views.boundToken == component.token;
				return &component == views.Visible();
			}
			if (options.mode == CameraOptions::Mode::Texture)
			{
				CameraAsset* target = CameraAsset::Find(options.target, RESOURCE_TYPE::RENDER_TEXTURE);
				return target && target->problem.empty() && !target->GetProjectFile().empty() && target->Settings().at("generator") == "";
			}
			return true;
		}

		Json Projection(GameObject* owner, const std::string& key, const Json& value, const Viewport& view)
		{
			ComponentCamera* c = owner ? owner->GetComponent<ComponentCamera>(CAMERA) : nullptr;
			if (!c)
				throw std::runtime_error("Camera required");
			c->SyncTransform();
			CameraProperties* views = CameraProperties::Instance();
			const bool frozen = c->token == views->boundToken && key != "near" && key != "far";
			Camera& camera = frozen ? views->gameView : c->camera;
			const bool polyx = key.starts_with("polyx.");
			if (polyx || key.starts_with("setting."))
			{
				std::string name = key.substr(polyx ? 6 : 8);
				if (!value.is_null() && GameTime::IsStopped())
					throw std::runtime_error("Camera changes require Play");
#if LIGHTSTEAM_HAS_POLYX
				if (polyx != PolyxViewSettings::IsField(name))
					throw std::runtime_error("Invalid camera setting " + key);
#endif
				if (polyx && c->camera.Pipeline() != GraphicsPipeline::Polyx)
				{
					if (name == "pixelZoom")
						return 1.f;
					if (name == "wallFade")
						return 0.f;
					if (name == "poseRate" || name == "revealMask" || name == "wallMask")
						return 0;
					return false;
				}
				if (!value.is_null())
				{
					if ((name == "skybox" || name == "targetTexture") && value != "")
					{
						const RESOURCE_TYPE type = name == "skybox" ? RESOURCE_TYPE::SKYBOX : RESOURCE_TYPE::RENDER_TEXTURE;
						if (!CameraAsset::Find(value.get<std::string>(), type))
							throw std::runtime_error("Wrong camera asset type");
					}
					c->ApplySettings({{name, value}});
				}
				return c->camera.Settings().at(name);
			}
			if (key == "probeStatus" || key == "probeOrigin")
			{
#if LIGHTSTEAM_HAS_POLYX
				if (c->camera.Pipeline() == GraphicsPipeline::Polyx && c->camera.options.polyx.texelSplatting)
				{
					const Camera& last = views->OwnsGameView(*c) ? views->gameView : c->camera;
					if (key == "probeStatus")
						return int(TexelSplatting::State(last));
					return Xyz(TexelSplatting::Origin(last));
				}
#endif
				if (key == "probeStatus")
					return 0;
				return Xyz(float3::zero);
			}
			if (key == "render")
			{
				if (GameTime::IsStopped() || c->camera.options.mode != CameraOptions::Mode::Texture || !c->ActiveInScene() ||
					!CameraAsset::Find(c->camera.options.target, RESOURCE_TYPE::RENDER_TEXTURE))
					throw std::runtime_error("Render requires an active Render Texture camera in Play");
				c->camera.requested = true;
				return true;
			}
			float2 scale;
			CameraMapping mapping = ViewMapping(camera, view, scale);
			const PlayerAPI::ScreenRect area = ScreenArea(mapping.content, scale);
			const CameraLens& f = mapping.lens;
			if (key == "requestVisualPick" || key == "pollVisualPick")
			{
				if (GameTime::IsStopped())
					throw std::runtime_error("Visual picking requires Play");
				std::shared_ptr<VisualPick>& pick = c->camera.picking;
				const bool available = Pickable(*c, *views);
				if (!available && pick)
					pick->Cancel();
				if (key == "pollVisualPick")
				{
					std::string id;
					if (!pick || !pick->Poll(id))
						return nullptr;
					return id;
				}
				if (!available)
					return false;
				float2 point(value.at(0).get<float>(), value.at(1).get<float>());
				if (!pick)
					pick = std::make_shared<VisualPick>();
				if (frozen)
					camera.picking = pick;
				return pick->RequestScreen(mapping, point, scale);
			}
			if (key == "pixelRect" || key == "contentRect")
			{
				PlayerAPI::ScreenRect r = key == "pixelRect" ? ScreenArea(mapping.output, scale) : area;
				return Json::array({r.x, r.y, r.width, r.height});
			}
			if (key == "logicalWidth")
				return mapping.columns;
			if (key == "logicalHeight")
				return mapping.rows;
			if (key == "rasterWidth" || key == "rasterHeight")
			{
				// A Preserve stack can promote the entire shared Standard depth grid to native resolution.
				const CameraStats& stats = camera.stats;
				const bool rendered = stats.rendered && !mapping.pixelated && stats.rasterWidth > 0 && stats.rasterHeight > 0 &&
					stats.width == mapping.output.width && stats.height == mapping.output.height;
				if (key == "rasterWidth")
					return rendered ? stats.rasterWidth : mapping.width;
				return rendered ? stats.rasterHeight : mapping.height;
			}
			if (key == "effectiveSamples")
				return camera.stats.effectiveSamples;
			if (key == "effectiveFxaa")
				return camera.stats.effectiveFxaa;
			if (key == "occlusionActive")
				return camera.stats.occlusionActive;
			if (key == "autoExposureActive")
				return camera.stats.autoExposureActive;
			if (key == "temporalActive")
				return camera.stats.temporalActive;
			if (key == "motionActive")
				return camera.stats.motionActive;
			if (key == "lutActive")
				return camera.stats.lutActive;
			if (key == "depthOfFieldActive")
				return camera.stats.depthOfFieldActive;
			if (key == "dynamicActive")
				return camera.stats.dynamicActive;
			if (key == "resetMotion")
			{
				if (GameTime::IsStopped())
					throw std::runtime_error("Resetting motion history requires Play");
				c->camera.ResetMotion();
				if (views->OwnsGameView(*c))
					views->gameView.ResetMotion();
				return true;
			}
			if (key == "resetExposure")
			{
				if (GameTime::IsStopped())
					throw std::runtime_error("Resetting camera exposure requires Play");
				c->camera.ResetExposure();
				if (views->OwnsGameView(*c))
					views->gameView.ResetExposure();
				return true;
			}
			if (key == "standardStack")
				return camera.standardStack;
			if (key == "gridSnapped")
				return mapping.snap;
			if (key == "pixelSize")
				return mapping.pixelSize;
			if (key == "pixelScale")
				return float(mapping.content.height) / (mapping.crop.w * mapping.height);
			if (key == "crop")
				return Json::array({mapping.crop.x, mapping.crop.y, mapping.crop.z, mapping.crop.w});
			if (key == "reducedResolution")
				return mapping.reduced;
			if (key == "near" || key == "far")
			{
				CameraLens& plane = camera.frustum;
				if (!value.is_null())
				{
					if (GameTime::IsStopped())
						throw std::runtime_error("Clip planes can only change in Play");
					float d = value.get<float>();
					if (!std::isfinite(d) || (key == "near" ? !(d > 0 && d < f.farPlaneDistance) : !(d > f.nearPlaneDistance)))
					{
						throw std::runtime_error("Camera requires 0 < NearClipPlane < FarClipPlane");
					}
					(key == "near" ? plane.nearPlaneDistance : plane.farPlaneDistance) = d;
				}
				return key == "near" ? plane.nearPlaneDistance : plane.farPlaneDistance;
			}
			if (key == "aspect")
				return float(mapping.content.width) / mapping.content.height;
			if (key == "forward")
				return Xyz(f.front);
			if (key == "view")
				return Matrix(f.ViewMatrix());
			if (key == "projection")
				return Matrix(f.ProjectionMatrix());
			if (key == "visible")
			{
				float3 lo = Vec(value), hi = Vec(value, 3);
				if (lo.x > hi.x || lo.y > hi.y || lo.z > hi.z)
					throw std::runtime_error("Negative bounds size");
				AABB box(lo, hi);
				Camera displayed;
				displayed.frustum = f;
				return displayed.ContainsBBox(box);
			}
			if (key == "worldToScreen")
			{
				float3 p = Vec(value);
				if (!WorldToScreen(f, area, p))
					throw std::runtime_error("Point lies on the camera plane");
				return Xyz(p);
			}
			float2 ndc(2 * (value.at(0).get<float>() - area.x) / area.width - 1, 1 - 2 * (value.at(1).get<float>() - area.y) / area.height);
			if (f.type == OrthographicFrustum)
			{
				float3 origin = f.pos + f.WorldRight() * (ndc.x * f.orthographicWidth * .5f) + f.up * (ndc.y * f.orthographicHeight * .5f);
				if (key == "ray")
					return Json::array({Xyz(origin + f.front * f.nearPlaneDistance), Xyz(f.front)});
				if (key == "screenToWorld")
					return Xyz(origin + f.front * value.at(2).get<float>());
			}
			float halfWidth = tanf(f.horizontalFov * .5f), halfHeight = tanf(f.verticalFov * .5f);
			float3 offset = f.front + f.WorldRight() * (ndc.x * halfWidth) + f.up * (ndc.y * halfHeight);
			if (key == "ray")
				return Json::array({Xyz(f.pos + offset * f.nearPlaneDistance), Xyz(offset.Normalized())});
			if (key == "screenToWorld")
				return Xyz(f.pos + offset * value.at(2).get<float>());
			throw std::runtime_error("Unknown camera operation");
		}

		void SetResolution(SDL_Window* window, const Json& value)
		{
			int w = value.at(0), h = value.at(1);
			if (w < 320 || w > 16384 || h < 180 || h > 16384)
			{
				throw std::runtime_error("Resolution must be between 320 x 180 and 16384 x 16384.");
			}
			if (value.at(2).get<bool>())
			{
				SDL_DisplayMode mode{};
				if (!SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), w, h, 0, true, &mode) ||
					!SDL_SetWindowFullscreenMode(window, &mode) || !SDL_SetWindowFullscreen(window, true))
				{
					throw std::runtime_error(SDL_GetError());
				}
			}
			else if (!SDL_SetWindowFullscreen(window, false) || !SDL_SetWindowSize(window, w, h))
			{
				throw std::runtime_error(SDL_GetError());
			}
		}
	}

	int Project(const Application& app, GameObject* owner, const char* token, int length, float* point)
	{
		ComponentCamera* camera = owner ? owner->GetComponent<ComponentCamera>(CAMERA) : nullptr;
		if (!camera || camera->uuid != std::string_view(token, length))
			return 0;
		camera->SyncTransform();
		PlayerAPI::Viewport view = GetViewport(app);
		float3 p(point[0], point[1], point[2]);
		CameraProperties* views = CameraProperties::Instance();
		Camera& lens = camera->token == views->boundToken ? views->gameView : camera->camera;
		float2 scale;
		CameraMapping mapping = ViewMapping(lens, view, scale);
		if (!WorldToScreen(mapping.lens, ScreenArea(mapping.content, scale), p))
			return -1;
		point[0] = p.x;
		point[1] = p.y;
		point[2] = p.z;
		return 1;
	}

	void ScreenSize(const Application& app, int& width, int& height)
	{
		SDL_Rect image = GetViewport(app).image;
		width = image.w;
		height = image.h;
	}

	void Configure(const GameConfig& game)
	{
		config = game;
	}

	void ApplySettings(const GameConfig& game)
	{
		const GraphicsPipeline running = config.graphics.pipeline;
		config = game;
		if (config.graphics.pipeline != running)
			config.graphics.SetPipeline(running);
	}

	void StartPlayer(const GameConfig& game)
	{
		Configure(game);
		try
		{
			const std::filesystem::path path = GraphicsPreferences();
			if (!path.empty() && std::filesystem::exists(path))
			{
				const nlohmann::ordered_json saved = Json::parse(GameFiles::Read(path));
				config.graphics.Select(saved.at("profile").get<std::string>());
			}
		}
		catch (const std::exception& error)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Ignoring invalid graphics preference: %s", error.what());
		}
		if (config.graphics.pipeline == GraphicsPipeline::RayTracing && !Graphics::RayQueriesSupported())
			SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Ray queries unavailable. Continuing with Forward+ lighting.");
	}

	GameConfig PlaySettings(GameConfig game)
	{
		const GraphicsPipeline running = config.graphics.pipeline;
		if (game.graphics.pipeline != running)
			game.graphics.SetPipeline(running);
		game.graphics.Select(playProfile);
		return game;
	}

	void BeginPlay(const GameConfig& game)
	{
		editorSettings = config;
		config = PlaySettings(game);
	}

	void EndPlay()
	{
		if (!editorSettings)
			return;
		config = std::move(*editorSettings);
		editorSettings.reset();
	}

	const GameConfig& GetSettings()
	{
		return config;
	}

	void UIPointer(const Application& app, float& x, float& y)
	{
		if (Scripts::syntheticInput)
		{
			std::vector<float> point = Scripts::syntheticInput->value("pointer", std::vector<float>{-1, -1});
			x = point.at(0);
			y = point.at(1);
			return;
		}
		nlohmann::ordered_json pos = Pointer(app, app.game || Scripts::gameFocused, false);
		x = pos.at("X");
		y = pos.at("Y");
	}

	void SetGameViewport(float x, float y, float width, float height)
	{
		ImGuiViewport* platform = ImGui::GetWindowViewport();
		gameView.window = SDL_WindowID(reinterpret_cast<uintptr_t>(platform->PlatformHandle));
		gameView.image = {int(x - platform->Pos.x), int(y - platform->Pos.y), int(width), int(height)};
		ImDrawList* draw = ImGui::GetWindowDrawList();
		ImVec2 lo = draw->GetClipRectMin(), hi = draw->GetClipRectMax();
		SDL_Rect clip{int(lo.x - platform->Pos.x), int(lo.y - platform->Pos.y), int(hi.x - lo.x), int(hi.y - lo.y)};
		SDL_GetRectIntersection(&gameView.image, &clip, &gameView.clip);
	}

	void PreUpdate(Application& app)
	{
		CameraProperties* views = CameraProperties::Instance();
		for (ComponentCamera* component : views->gameCameras)
		{
			std::shared_ptr<VisualPick>& pick = component->camera.picking;
			if (pick && !Pickable(*component, *views))
				pick.reset();
		}
		if (quitRequested && app.editor && app.scene->Playing())
			app.scene->Stop();
		UpdateCursor(app);
	}

	void BeginFrame()
	{
		double elapsed = WorldTime::Get().elapsed;
		std::erase_if(lines, [&](const Line& line)
		{
			return !line.fresh && line.end <= elapsed;
		});
		for (PlayerAPI::Line& line : lines)
		{
			line.fresh = false;
		}
	}

	void DrawDebugLines()
	{
		if (lines.empty())
			return;
		for (PlayerAPI::Line& line : lines)
		{
			Gizmos::color = line.color;
			Gizmos::depthTest = line.depth;
			Gizmos::DrawLine(line.from, line.to);
			line.fresh = false;
		}
		Gizmos::Reset();
	}

	void SceneChanged()
	{
		CameraProperties* views = CameraProperties::Instance();
		views->gameView.picking.reset();
		for (ComponentCamera* component : views->gameCameras)
			component->camera.picking.reset();
		lines.clear();
	}
	void Reset()
	{
		quitRequested = false;
		ReleaseCursor();
		cursor = {};
		if (savedVsync)
		{
			RenderProperties::Instance()->vsync = *savedVsync;
			Graphics::SetVsync(*savedVsync);
			savedVsync.reset();
		}
	}

	bool Process(const Json& r, Json& result, Application& app, GameObject* owner, bool input)
	{
		const nlohmann::ordered_json& op = r.at("op");
		const std::string& key = r.at("key").get_ref<const std::string&>();
		const nlohmann::ordered_json& value = r.at("value");
		bool set = !value.is_null();
		if (op == "pointer" || op == "motion")
			result = Pointer(app, input, op == "motion");
		else if (op == "projection")
			result = Projection(owner, key, value, GetViewport(app));
		else if (op != "player")
			return false;
		else if (key == "frame")
			result = int(GameTime::GetFrameCount());
		else if (key == "paused")
			result = GameTime::IsPaused();
		else if (key == "editor")
			result = !app.game;
		else if (key == "playing")
			result = !GameTime::IsStopped();
		else if (key == "product")
			result = config.product;
		else if (key == "version")
			result = config.version;
		else if (key == "width")
			result = GetViewport(app).image.w;
		else if (key == "height")
			result = GetViewport(app).image.h;
		else if (key == "pipeline")
			result = int(config.graphics.pipeline);
		else if (key == "graphicsProfiles")
		{
			result = Json::array();
			for (const GraphicsProfile& profile : config.graphics.profiles)
			{
				if (profile.pipeline == config.graphics.pipeline)
					result.push_back({{"Id", profile.id}, {"Name", profile.name}});
			}
		}
		else if (key == "graphicsProfile")
		{
			if (set)
				SetGraphicsProfile(value.get<std::string>(), app.game != nullptr);
			result = config.graphics.Active().id;
		}
		else if (key == "device")
			result = Graphics::DeviceName();
		else if (key == "api")
			result = Graphics::ApiVersion();
		else if (key == "quit")
		{
			if (app.game)
				app.StopEngine();
			else if (app.editor && app.scene->Playing())
				quitRequested = true;
			result = true;
		}
		else if (key == "fullscreen" || key == "resolution")
		{
			result = false;
			if (!app.game)
				return true;
			SDL_Window* window = NativeWindowProperties::Instance()->window;
			if (key == "resolution")
				SetResolution(window, value);
			else if (set && !SDL_SetWindowFullscreen(window, value.get<bool>()))
				throw std::runtime_error(SDL_GetError());
			result = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
		}
		else if (key == "vsync")
		{
			if (!app.editor && !app.game)
			{
				result = false;
				return true;
			}
			RenderProperties* props = RenderProperties::Instance();
			if (set)
			{
				if (app.editor && !savedVsync)
					savedVsync = props->vsync;
				props->vsync = value.get<bool>();
				props->ToggleVsync();
			}
			result = props->vsync;
		}
		else if (key == "cursor" || key == "lock")
		{
			if (set)
			{
				if (key == "cursor")
					cursor.visible = value.get<bool>();
				else
				{
					int mode = value.get<int>();
					if (mode < 0 || mode > int(Lock::Confined))
						throw std::runtime_error("Invalid cursor lock mode");
					cursor.mode = Lock(mode);
				}
				UpdateCursor(app);
			}
			if (key == "cursor")
				result = cursor.visible;
			else
				result = int(cursor.mode);
		}
		else if (key == "line")
		{
			if (app.editor)
			{
				double end = WorldTime::Get().elapsed + (std::max)(0.f, value.at(10).get<float>());
				lines.push_back({Vec(value), Vec(value, 3), float4(Vec(value, 6), value.at(9).get<float>()), end, value.at(11).get<bool>()});
			}
			result = true;
		}
		else
			return false;
		return true;
	}
}
