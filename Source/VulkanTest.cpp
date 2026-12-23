#define NOMINMAX
#include "Application.h"
#include "WindowConfiguration.h"
#include "Shader.h"
#include "Material.h"
#include "Camera.h"
#include "MeshRenderer.h"
#include "ModuleRenderer3D.h"
#include "ModuleCamera3D.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include <fstream>
#include <filesystem>
#include "imgui.h"
#include "imgui_internal.h"
#include "ModuleScene.h"
#include "GameBuilder.h"
#include "imgui_impl_vulkan.h"
#include "imgui_impl_sdl3.h"
#include "ImGuizmo/ImGuizmo.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include "RenderTarget.h"
#include "BaseShaders.h"
#include <SDL3/SDL.h>
#include "Graphics.h"
#include "GraphicsTest.h"
#include "ShaderUniform.h"
#include "GameTime.h"
#include "MeshImporter.h"
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.hpp>
#include <spirv_reflect.h>
#include <cstdio>
#include <stdexcept>

// Simulate input only in a local ImGui context. No OS mouse events are sent.
static void TestFrameLimit()
{
	Time settings;
	settings.frameCap = 180;
	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {400, 200};
	io.ConfigInputTrickleEventQueue = false;
	unsigned char* pixels;
	int width, height;
	io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
	ImVec2 check, minimum, maximum;
	auto frame = [&](ImVec2 pos, bool down)
	{
		io.AddMousePosEvent(pos.x, pos.y);
		io.AddMouseButtonEvent(0, down);
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("Limit", nullptr, ImGuiWindowFlags_NoDecoration);
		check = ImGui::GetCursorScreenPos();
		check.x += 6;
		check.y += 6;
		WindowConfiguration::DrawFrameLimit(settings);
		minimum = ImGui::GetItemRectMin();
		maximum = ImGui::GetItemRectMax();
		ImGui::End();
		ImGui::Render();
	};
	auto click = [&](ImVec2 pos)
	{
		frame(pos, false);
		frame(pos, true);
		frame(pos, false);
	};
	frame({0, 0}, false);
	click(check);
	click({maximum.x - 2, maximum.y - 5});
	bool disabled = !settings.capEnabled && settings.frameCap == 180;
	click(check);
	click({minimum.x + 2, minimum.y + 5});
	bool atMin = settings.capEnabled && settings.frameCap == 1;
	click({maximum.x - 2, maximum.y - 5});
	bool atMax = settings.capEnabled && settings.frameCap == 240;
	click(check);
	click(check);
	ImGui::DestroyContext();
	if (!disabled || !atMin || !atMax || !settings.capEnabled || settings.frameCap != 240)
	{
		throw std::runtime_error("FPS toggle or slider failed");
	}
	puts("FPS checkbox, disabled slider and remembered 240 FPS limit OK");
}

// Run only on a disposable project. Exercise the same keyboard route as the editor.
void TestBuildWorkflow(Application& app, int frame)
{
	auto& io = ImGui::GetIO();
	if (frame == 2)
	{
		auto settings = GameBuilder::LoadSettings();
		auto path = settings.game.scenes.at(0);
		if (path != "Project/Scenes/RoundTrip.sc" || !SDL_getenv("LIGHTSTEAM_VERIFY_BUILD") ||
			std::filesystem::exists(path) || !app.scene->SaveScene(path) || !app.scene->LoadScene(path))
		{
			throw std::runtime_error("Expected a new first scene for the build round trip.");
		}
		// Keep synthetic modifiers held if a desktop focus event arrives between key events.
		io.ConfigDebugIgnoreFocusLoss = true;
		io.ConfigInputTrickleEventQueue = false;
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiMod_Shift, true);
		io.AddKeyEvent(ImGuiKey_B, true);
	}
	if (frame == 4)
	{
		auto window = ImGui::FindWindowByName("Project Settings");
		bool buildPage = false;
		if (window && window->Active)
		{
			for (auto child : window->DC.ChildWindows)
			{
				if (child->Active && strstr(child->Name, "/General_")) buildPage = true;
			}
		}
		if (!buildPage) throw std::runtime_error("Build Settings shortcut failed.");
		io.AddKeyEvent(ImGuiKey_B, false);
		io.AddKeyEvent(ImGuiMod_Shift, false);
	}
	if (frame == 6) io.AddKeyEvent(ImGuiKey_B, true);
	if (frame == 8)
	{
		io.AddKeyEvent(ImGuiKey_B, false);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
	}
}

bool ValidateCameraImages()
{
	auto cameras = CameraProperties::Instance();
	auto rendered = [](const Camera& camera)
	{
		return camera.renderer && Graphics::HasImageDetail(camera.renderer->GetFrameBufffer()->GetTexture());
	};
	bool scene = rendered(cameras->editorCamera);
	bool game = cameras->Main() && rendered(cameras->gameView);
	printf("Non-uniform GPU images for Scene=%d and Game=%d\n", scene, game);
	return scene && game;
}

static Graphics::Frame RequireFrame()
{
	for (int retry = 0; retry < 10; ++retry)
	{
		auto token = Graphics::BeginFrame();
		if (token.Recording()) return token;
		Graphics::Present(token, nullptr);
		SDL_PumpEvents();
	}
	throw std::runtime_error("No drawable frame after 10 attempts");
}

static void TestSkippedFrames(Graphics::Handle program, const std::vector<uint8_t>& matrices)
{
	using namespace Graphics;
	using Test::Fault;
	Handle streams[framesInFlight]{};
	RenderTarget target;
	target.Resize(31, 31);
	std::vector<VertexData> vertices = {{{-1, -1, 0}}, {{1, -1, 0}}, {{0, 1, 0}}};
	Frame last;
	for (unsigned i = 0; i < framesInFlight; ++i)
	{
		last = RequireFrame();
		StreamMesh(streams[last.slot], vertices);
		target.Begin();
		Draw(streams[last.slot], program, {}, matrices, {});
		target.End();
		Present(last, nullptr);
	}
	const auto count = FrameCount();
	Handle latest = 0;
	uint32_t pixel = 0;
	for (int i = 0; i < 34; ++i)
	{
		Test::Inject(i == 32 ? Fault::AcquireTimeout : i == 33 ? Fault::AcquireOutOfDate
															   : Fault::NoDrawable);
		auto skipped = BeginFrame();
		if (skipped.status != FrameStatus::Skipped || skipped.slot != framesInFlight || Recording())
		{
			throw std::runtime_error("RND-001 skip published a writable slot");
		}
		Handle untouched = 0;
		StreamMesh(untouched, vertices);
		target.Begin();
		Draw(streams[last.slot], program, {}, matrices, {});
		target.End();
		if (untouched) throw std::runtime_error("RND-001 allocated a skipped stream");
		Destroy(latest);
		pixel = 0xffab1200u + i;
		latest = CreateTexture(1, 1, &pixel);
		Present(skipped, nullptr);
		if (FrameCount() != count || FrameSlot() != last.slot)
		{
			throw std::runtime_error("RND-001 skip advanced frame state");
		}
	}
	auto resumed = RequireFrame();
	if (resumed.slot != (last.slot + 1) % framesInFlight) throw std::runtime_error("RND-001 skipped a slot");
	bool staleRejected = false;
	try
	{
		Present(last, nullptr);
	}
	catch (const std::logic_error&)
	{
		staleRejected = true;
	}
	if (!staleRejected) throw std::runtime_error("RND-001 reused an expired frame");
	bool wrongSlot = false;
	try
	{
		StreamMesh(streams[last.slot], vertices);
	}
	catch (const std::logic_error&)
	{
		wrongSlot = true;
	}
	if (!wrongSlot) throw std::runtime_error("RND-001 wrote another flight's stream");
	StreamMesh(streams[resumed.slot], vertices);
	target.Begin();
	Draw(streams[resumed.slot], program, {}, matrices, {latest});
	target.End();
	Present(resumed, nullptr);
	if (ReadCenter(target.GetTexture()) != pixel) throw std::runtime_error("RND-001 lost a suspended upload");
	Test::Inject(Fault::Invalidate);
	bool rejected = false;
	try
	{
		ReadCenter(latest);
	}
	catch (const std::runtime_error& e)
	{
		rejected = strstr(e.what(), "vmaInvalidateAllocation");
	}
	if (!rejected || ReadCenter(latest) != pixel) throw std::runtime_error("RND-002 invalidation failure handling");
	Destroy(latest);
	for (auto h : streams)
	{
		Destroy(h);
	}
	Test::Inject(Fault::AcquireSuboptimal);
	auto suboptimal = RequireFrame();
	Present(suboptimal, nullptr);
	auto rebuilt = RequireFrame();
	if (rebuilt.slot == suboptimal.slot) throw std::runtime_error("RND-001 lost a suboptimal acquisition");
	Present(rebuilt, nullptr);
	for (auto fault : {Fault::PresentOutOfDate, Fault::PresentSuboptimal})
	{
		auto frame = RequireFrame();
		auto count = FrameCount();
		Test::Inject(fault);
		Present(frame, nullptr);
		if (FrameCount() != count + (fault == Fault::PresentSuboptimal))
		{
			throw std::runtime_error("RND-001 present count after surface change");
		}
		Present(RequireFrame(), nullptr);
	}
	puts("PASS RND-001 skipped draws, upload retirement, timeout, out-of-date, suboptimal and restore");
}

static void TestSurfaceFailures(SDL_Window* window)
{
	using namespace Graphics;
	using Test::Fault;
	struct Case
	{
		Fault fault;
		const char* op;
	};
	for (bool rebuild : {false, true})
	{
		for (Case test : {Case{Fault::Swapchain, "vkCreateSwapchainKHR"}, Case{Fault::Pass, "vkCreateRenderPass"},
				 Case{Fault::SecondView, "vkCreateImageView"}, Case{Fault::Framebuffer, "vkCreateFramebuffer"},
				 Case{Fault::Signal, "vkCreateSemaphore"}, Case{Fault::Slot, "vkCreateCommandPool"}})
		{
			if (rebuild && test.fault == Fault::Slot) continue;
			Initialize(window, true);
			if (rebuild)
			{
				Present(RequireFrame(), nullptr);
				Resize();
			}
			Test::Inject(test.fault);
			bool rejected = false;
			try
			{
				(void)BeginFrame();
			}
			catch (const std::runtime_error& e)
			{
				rejected = strstr(e.what(), test.op);
			}
			Shutdown();
			if (!rejected || ValidationErrors()) throw std::runtime_error(std::string("RND-003 cleanup ") + test.op);
		}
	}
	Test::Inject(Fault::Baseline);
	Initialize(window, true);
	Test::Inject(Fault::Incomplete);
	for (int i = 0; i < 12; ++i)
	{
		if (i < 4) Resize();
		Present(RequireFrame(), nullptr);
	}
	Shutdown();
	if (ValidationErrors()) throw std::runtime_error("RND-003 fallback retirement");
	puts("PASS RND-003 creation, retired chain failures, incomplete retry and fallback retirement");
}

static void TestDeviceProfiles(SDL_Window* window)
{
	using namespace Graphics;
	using Test::Fault;
	struct Profile
	{
		Fault fault;
		const char* message;
	};
	const Profile profiles[] = {
		{Fault::Instance, "vkCreateInstance"}, {Fault::Messenger, "vkCreateDebugUtilsMessengerEXT"},
		{Fault::Surface, "SDL_Vulkan_CreateSurface"}, {Fault::Device, "vkCreateDevice"},
		{Fault::Allocator, "vmaCreateAllocator"}, {Fault::NearestSampler, "vkCreateSampler(nearest)"},
		{Fault::OldApi, "Vulkan 1.3 required"}, {Fault::NoDynamic, "dynamic rendering unavailable"},
		{Fault::NoPresent, "no graphics queue"}, {Fault::NoAlpha, "surface composite alpha"},
		{Fault::NoUsage, "surface image usage"}, {Fault::OneImage, "fewer than two images"},
		{Fault::NoFilter, "RGBA8 sampling"},
		{Fault::NoDepth, "D32_SFLOAT"}, {Fault::LowSamplers, "sampler capacity"},
		{Fault::NoFormats, "empty surface format list"}, {Fault::NoBlit, "player blit"},
		{Fault::SmallViewport, "viewport limits"}, {Fault::LinearSampler, "vkCreateSampler(linear)"}};
	for (auto profile : profiles)
	{
		Test::Inject(profile.fault);
		bool rejected = false;
		try
		{
			Initialize(window, true, profile.fault == Fault::NoBlit);
		}
		catch (const std::runtime_error& error)
		{
			rejected = strstr(error.what(), profile.message);
		}
		Shutdown();
		if (!rejected || ValidationErrors()) throw std::runtime_error(std::string("RND-004 profile: ") + profile.message);
	}
	puts("PASS RND-017 startup through allocator and samplers, RND-004 API, rendering, queue, alpha, usage, count and filter");
	puts("PASS RND-004 unsupported D32, sampler budget, formats, player blit and viewport. RND-017 sampler cleanup");
}

static void TestSubmissionFailures(SDL_Window* window)
{
	using namespace Graphics;
	using Test::Fault;
	for (auto failure : {Fault::Submit, Fault::Tail, Fault::Readback, Fault::AcquireLost, Fault::DeviceLost, Fault::PresentLost})
	{
		Initialize(window, true);
		const char* operation = failure == Fault::AcquireLost ? "vkAcquireNextImageKHR" : failure == Fault::PresentLost ? "vkQueuePresentKHR"
			: failure == Fault::Tail																					? "vkQueueSubmit(tail)"
			: failure == Fault::Readback																				? "vkQueueSubmit(transfer)"
																														: "vkQueueSubmit";
		const auto result = failure == Fault::AcquireLost || failure == Fault::PresentLost ? VK_ERROR_SURFACE_LOST_KHR : failure == Fault::DeviceLost ? VK_ERROR_DEVICE_LOST
																																					  : VK_ERROR_OUT_OF_HOST_MEMORY;
		const auto expected = std::string(operation) + " failed with VkResult " + std::to_string(result) + " ";
		bool rejected = false;
		try
		{
			uint32_t color = 0xff332211;
			auto texture = CreateTexture(1, 1, &color);
			if (failure == Fault::AcquireLost)
			{
				Test::Inject(failure);
				(void)BeginFrame();
			}
			else if (failure == Fault::Readback)
			{
				Test::Inject(failure);
				ReadCenter(texture);
			}
			else
			{
				auto token = RequireFrame();
				Test::Inject(failure);
				Present(token, nullptr);
			}
		}
		catch (const std::runtime_error& e)
		{
			rejected = strstr(e.what(), expected.c_str());
		}
		if (!rejected) throw std::runtime_error("RND-017 missed " + expected);
		bool terminal = false;
		try
		{
			(void)BeginFrame();
		}
		catch (const std::logic_error&)
		{
			terminal = true;
		}
		if (!terminal) throw std::runtime_error("RND-017 reused failed submission");
		Shutdown();
		if (ValidationErrors()) throw std::runtime_error("RND-017 invalid shutdown after failure");
	}
	puts("PASS RND-017 main, simulated detached tail and readback submit failures, surface and device loss");
}

static void TestReadback(Graphics::Handle program, const std::vector<uint8_t>& matrices)
{
	using namespace Graphics;
	const VertexData triangle[] = {
		{{-1, -1, 0}, {}, {0, 0}}, {{3, -1, 0}, {}, {2, 0}}, {{-1, 3, 0}, {}, {0, 2}}};
	auto mesh = CreateMesh(triangle, 3, nullptr, 0);
	RenderTarget camera;
	for (int i = 0; i < 12; ++i)
	{
		const int w = 17 + 2 * (i / 4), h = 9 + i / 4;
		std::vector<uint32_t> expected(w * h);
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				expected[y * w + x] = x + (y << 8) + ((i * 17 + (y % 2) * 37) << 16) + (uint32_t(x + y * 5 + i) << 24);
			}
		}
		auto source = CreateTexture(w, h, expected.data(), true);
		if (Test::Rgba(source) != expected) throw std::runtime_error("RND-002 raw RGBA mismatch");
		if (ReadCenter(source) != expected[(h / 2) * w + w / 2]) throw std::runtime_error("RND-002 center mismatch");
		camera.Resize(w, h);
		const auto token = RequireFrame();
		camera.Begin();
		Draw(mesh, program, {}, matrices, {source});
		camera.End();
		Destroy(source);
		Present(token, nullptr);
		int width, height;
		auto targetPixels = Test::Rgba(camera.GetTexture());
		for (size_t j = 0; j < expected.size(); ++j)
		{
			if (targetPixels[j] != (expected[j] | 0xff000000u)) throw std::runtime_error("RND-012 camera composite mismatch");
		}
		auto captured = CaptureCamera(camera.GetTexture(), width, height);
		if (width != w || height != h) throw std::runtime_error("RND-002 capture extent mismatch");
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				uint32_t pixel = expected[(h - 1 - y) * w + x] | 0xff000000u;
				if (memcmp(&pixel, captured.data() + 4 * (y * w + x), 4))
				{
					throw std::runtime_error("RND-002 flipped camera row mismatch");
				}
			}
		}
	}
	Destroy(mesh);
	puts("PASS RND-002 odd-width raw RGBA, center, camera flip, alpha and slot reuse");
}

static void TestPanelReadback()
{
	for (int frame = 0; frame < 4; ++frame)
	{
		const int w = 21 + 2 * frame, h = 13;
		const float scale = frame < 2 ? 1.f : frame == 2 ? 1.25f
														 : 2.f;
		ImDrawList list(ImGui::GetDrawListSharedData());
		list._ResetForNewFrame();
		list.PushTexture(ImGui::GetIO().Fonts->TexRef);
		list.PushClipRect({0, 0}, {100, 100});
		list.AddRectFilled({0, 0}, {100, 100}, IM_COL32(255, 0, 255, 255));
		std::vector<uint32_t> expected(w * h);
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const auto color = IM_COL32(x * 7, y * 11, frame * 41, 255);
				expected[y * w + x] = color;
				// Emit exact pixel rectangles without the style's anti-aliased fringe.
				list.PrimReserve(6, 4);
				list.PrimRect({3 + x / scale, 2 + y / scale}, {3 + (x + 1) / scale, 2 + (y + 1) / scale}, color);
			}
		}
		list.PopClipRect();
		list.PopTexture();
		ImDrawData data;
		data.Valid = true;
		data.OwnerViewport = ImGui::GetMainViewport();
		data.DisplayPos = {3, 2};
		data.DisplaySize = {w / scale, h / scale};
		data.FramebufferScale = {scale, scale};
		data.AddDrawList(&list);
		auto pixels = Graphics::CapturePanel(data, w, h);
		if (pixels.size() != expected.size() * 4) throw std::runtime_error("RND-002 panel size mismatch");
		for (size_t i = 0; i < expected.size(); ++i)
		{
			if (memcmp(&pixels[i * 4], &expected[i], 4))
			{
				fprintf(stderr, "Panel pixel %zu expected %08x, got %u,%u,%u,%u\n", i, expected[i],
					pixels[i * 4], pixels[i * 4 + 1], pixels[i * 4 + 2], pixels[i * 4 + 3]);
				throw std::runtime_error("RND-002 panel crop mismatch");
			}
		}
	}
	puts("PASS RND-002 odd panel crops, corners and excluded border");
}

static void TestSampling(Graphics::Handle program, const std::vector<uint8_t>& matrices)
{
	using namespace Graphics;
	const VertexData triangle[] = {
		{{-1, -1, 0}, {}, {0.625f, 0.5f}}, {{3, -1, 0}, {}, {0.625f, 0.5f}}, {{-1, 3, 0}, {}, {0.625f, 0.5f}}};
	auto mesh = CreateMesh(triangle, 3, nullptr, 0);
	uint32_t texels[] = {0xff0000ffu, 0xff00ff00u};
	RenderTarget target;
	target.Resize(17, 9);
	for (int iteration = 0; iteration < 8; ++iteration)
	{
		auto token = RequireFrame();
		bool nearest = iteration % 2 == 0;
		auto texture = CreateTexture(2, 1, texels, nearest);
		for (int i = 0; i < 128; ++i)
		{
			Destroy(CreateTexture(2, 1, texels, i % 2 == 0));
		}
		target.Begin();
		Draw(mesh, program, {}, matrices, {texture});
		target.End();
		Destroy(texture);
		Present(token, nullptr);
		auto pixel = ReadCenter(target.GetTexture());
		if (nearest ? pixel != texels[1] : (pixel & 255) != 64 || ((pixel >> 8) & 255) != 191)
		{
			throw std::runtime_error("RND-018 sampler filter mismatch");
		}
	}
	Destroy(mesh);
	puts("PASS RND-018 nearest and linear sampling across 1024 retired textures");
}

static void TestResourceFailures(const Graphics::Program& program)
{
	using namespace Graphics;
	using Test::Fault;
	auto expect = [](Fault fault, const char* message, auto operation)
	{
		Test::Inject(fault);
		try
		{
			operation();
		}
		catch (const std::runtime_error& e)
		{
			if (strstr(e.what(), message) && !ValidationErrors()) return;
			throw;
		}
		throw std::runtime_error(std::string("RND-017 accepted failure at ") + message);
	};
	expect(Fault::DepthView, "vkCreateImageView(depth)", [] { CreateTarget(8, 8); });
	expect(Fault::UploadBuffer, "vmaCreateBuffer(upload)", []
	{
		uint32_t pixel = 0;
		CreateTexture(1, 1, &pixel);
	});
	expect(Fault::FragmentModule, "vkCreateShaderModule(fragment)", [&] { CreateProgram(program); });
	expect(Fault::Pipeline, "vkCreateGraphicsPipelines", [&] { CreateProgram(program); });
	puts("PASS RND-017 partial target, upload, shader module and graphics pipeline cleanup");
}

static void TestTexturePool()
{
	using namespace Graphics;
	for (auto fault : {Test::Fault::UiPool, Test::Fault::UiBackend})
	{
		Test::Inject(fault);
		bool failed = false;
		try
		{
			InitUI();
		}
		catch (const std::runtime_error& e)
		{
			failed = strstr(e.what(), fault == Test::Fault::UiPool ? "vkCreateDescriptorPool(UI)" : "Vulkan UI backend");
		}
		if (!failed || ImGui::GetIO().BackendRendererUserData || ImGui::GetIO().BackendPlatformUserData || ValidationErrors())
		{
			throw std::runtime_error("RND-017 UI rollback failed");
		}
	}
	Test::Inject(Test::Fault::SmallUiPool);
	InitUI();
	uint32_t pixel = 0xff334455;
	std::vector<Handle> images;
	for (int i = 0; i <= IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE; ++i)
	{
		images.push_back(CreateTexture(1, 1, &pixel));
	}
	for (size_t i = 0; i + 1 < images.size(); ++i)
	{
		if (!UiTexture(images[i])) throw std::runtime_error("Missing test registration");
	}
	bool rejected = false;
	try
	{
		UiTexture(images.back());
	}
	catch (const std::runtime_error& error)
	{
		rejected = std::string(error.what()).find(std::to_string(VK_ERROR_OUT_OF_POOL_MEMORY)) != std::string::npos;
	}
	if (!rejected) throw std::runtime_error("RND-018 descriptor limit ignored");
	Destroy(images.front());
	Present(RequireFrame(), nullptr);
	FinishFrames();
	if (!UiTexture(images.back())) throw std::runtime_error("RND-018 descriptor slot was not recycled");
	ShutdownUI();
	InitUI();
	for (auto h : images)
	{
		if (IsTexture(h) && !UiTexture(h)) throw std::runtime_error("Missing new UI registration");
		Destroy(h);
	}
	puts("PASS RND-018 UI capacity, retirement and pool replacement");
}

static void TestMinimize(SDL_Window* window)
{
	using namespace Graphics;
	SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
	if (!SDL_ShowWindow(window)) throw std::runtime_error(SDL_GetError());
	int count = 0, x = 0, y = 0;
	SDL_GetWindowPosition(window, &x, &y);
	std::unique_ptr<SDL_DisplayID, decltype(&SDL_free)> displays(SDL_GetDisplays(&count), SDL_free);
	if (!displays || !count) throw std::runtime_error(SDL_GetError());
	for (int i = 0; i < count; ++i)
	{
		auto id = displays.get()[i];
		SDL_Rect bounds{};
		int w = 0, h = 0;
		if (!SDL_GetDisplayUsableBounds(id, &bounds) || !SDL_GetWindowSize(window, &w, &h) ||
			!SDL_SetWindowPosition(window, bounds.x + (bounds.w - w) / 2, bounds.y + (bounds.h - h) / 2) ||
			!SDL_SyncWindow(window)) throw std::runtime_error(SDL_GetError());
		SDL_PumpEvents();
		if (SDL_GetDisplayForWindow(window) != id || !SDL_GetWindowSizeInPixels(window, &w, &h) ||
			w <= 0 || h <= 0 || SDL_GetWindowDisplayScale(window) <= 0) throw std::runtime_error("Display move failed");
		Resize();
		Present(RequireFrame(), nullptr);
		printf("PASS RND-001 display %u pixels %dx%d scale %.3f\n", id, w, h, SDL_GetWindowDisplayScale(window));
	}
	if (!SDL_SetWindowPosition(window, x, y) || !SDL_SyncWindow(window)) throw std::runtime_error(SDL_GetError());
	for (int i = 0; i < 3; ++i)
	{
		SDL_PumpEvents();
		Present(RequireFrame(), nullptr);
		if (!SDL_MinimizeWindow(window) || !SDL_SyncWindow(window) ||
			!(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED))
		{
			throw std::runtime_error("Window manager did not minimize the probe");
		}
		const auto count = FrameCount();
		auto token = BeginFrame();
		if (token.status != FrameStatus::Skipped) throw std::runtime_error("Minimized frame acquired an image");
		uint32_t pixel = 0xff001122u + i;
		auto texture = CreateTexture(1, 1, &pixel);
		Present(token, nullptr);
		if (FrameCount() != count) throw std::runtime_error("Minimized frame counted");
		if (!SDL_RestoreWindow(window) || !SDL_SyncWindow(window)) throw std::runtime_error(SDL_GetError());
		SDL_PumpEvents();
		Resize();
		Present(RequireFrame(), nullptr);
		if (ReadCenter(texture) != pixel) throw std::runtime_error("Minimized upload was lost");
		Destroy(texture);
	}
	puts("PASS RND-001 real minimize, suspended upload and restore");
}

int VulkanTest(bool windowChurn)
{
	try
	{
		TestFrameLimit();
		uint32_t version = 0;
		if (vkEnumerateInstanceVersion(&version) != VK_SUCCESS || version < VK_API_VERSION_1_3)
		{
			throw std::runtime_error("Vulkan 1.3 loader required");
		}
		shaderc::Compiler compiler;
		auto spv = compiler.CompileGlslToSpv("#version 450\nvoid main(){gl_Position=vec4(0);}",
			shaderc_vertex_shader, "probe.vert");
		SpvReflectShaderModule module{};
		if (spv.GetCompilationStatus() != shaderc_compilation_status_success ||
			spvReflectCreateShaderModule((spv.cend() - spv.cbegin()) * 4, spv.cbegin(), &module) != SPV_REFLECT_RESULT_SUCCESS)
		{
			throw std::runtime_error("Compiler/reflection probe failed");
		}
		spvReflectDestroyShaderModule(&module);
		puts("Vulkan loader, GLSL and SPIR-V reflection OK");
		ShaderUniform uniform;
		uniform.type = Graphics::Vec4;
		uniform.VariableSetting();
		if (uniform.strType != "vec4" || uniform.type != 0x8B52)
		{
			throw std::runtime_error("Material ABI mismatch");
		}
		puts("Material type compatibility OK");
		if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		auto window = SDL_CreateWindow("Vulkan test", 320, 240, SDL_WINDOW_HIDDEN | SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
		if (!window) throw std::runtime_error(SDL_GetError());
		Graphics::Initialize(window, true);
		Graphics::Frame token;
		bool oversized = false;
		try
		{
			Graphics::CreateTarget(INT_MAX, 1);
		}
		catch (const std::runtime_error& e)
		{
			oversized = strstr(e.what(), "extent");
		}
		if (!oversized) throw std::runtime_error("RND-004 oversized target accepted");
		printf("%s Vulkan %s\n", Graphics::DeviceName().c_str(), Graphics::ApiVersion().c_str());
		for (int i = 0; i < 6; ++i)
		{
			if (i == 2)
			{
				SDL_SetWindowSize(window, 480, 300);
				SDL_SyncWindow(window);
				Graphics::Resize();
			}
			if (i == 4) Graphics::SetVsync(false);
			SDL_PumpEvents();
			token = RequireFrame();
			Graphics::Present(token, nullptr);
		}
		if (Graphics::FrameCount() < 4) throw std::runtime_error("Presentation failed");
		puts("Swapchain, resize and VSync OK");
		Graphics::VertexData vertices[3] = {{{-1, -1, 0}}, {{1, -1, 0}}, {{0, 1, 0}}};
		uint32_t indices[] = {0, 1, 2};
		auto mesh = Graphics::CreateMesh(vertices, 3, indices, 3);
		if (!mesh) throw std::runtime_error("No mesh");
		Graphics::Destroy(mesh);
		token = RequireFrame();
		Graphics::Present(token, nullptr);
		puts("Indexed mesh upload and retirement OK");
		uint32_t pixels[] = {1, 2, 3, 0xff1166ee};
		auto texture = Graphics::CreateTexture(2, 2, pixels, true);
		if (Graphics::ReadCenter(texture) != pixels[3]) throw std::runtime_error("RGBA mismatch");
		puts("RGBA upload/readback OK");
		auto base = Graphics::Compile(InEngineShaders::baseVertex, InEngineShaders::baseFragment);
		auto reject = [](auto operation)
		{
			try
			{
				operation();
			}
			catch (const std::exception&)
			{
				return;
			}
			throw std::runtime_error("RND-005 accepted unsupported shader");
		};
		reject([] { Graphics::Compile("layout(location=0) in ivec3 p; void main(){gl_Position=vec4(p,1);}",
						"layout(location=0) out vec4 c; void main(){c=vec4(1);}"); });
		reject([] { Graphics::Compile("void main(){gl_Position=vec4(1);}",
						"layout(location=0) out int c; void main(){c=1;}"); });
		reject([] { Graphics::Compile("uniform int LssTime;\nvoid main(){gl_Position=vec4(LssTime);}",
						"layout(location=0) out vec4 c; void main(){c=vec4(1);}"); });
		for (int fault = 0; fault < 4; ++fault)
		{
			auto bad = base;
			if (!fault) bad.attributes ^= 1;
			if (fault == 1) bad.uniforms.front().offset++;
			if (fault == 2) bad.vertex[5] = 0;
			if (fault == 3) bad.fragment = bad.vertex;
			reject([&] { Shader::DecodeProgram(Shader::PackProgram(bad)); });
		}
		auto packed = Shader::PackProgram(base);
		auto legacy = nlohmann::json::from_cbor(packed.begin() + 4, packed.end());
		legacy.erase("contract");
		auto bytes = nlohmann::json::to_cbor(legacy);
		Shader::DecodeProgram("LSV1" + std::string(bytes.begin(), bytes.end()));
		legacy["contract"] = 3;
		bytes = nlohmann::json::to_cbor(legacy);
		reject([&] { Shader::DecodeProgram("LSV1" + std::string(bytes.begin(), bytes.end())); });
		auto debug = Graphics::Compile(InEngineShaders::debugVertex, InEngineShaders::debugFragment);
		if (base.blockSize != 192 || base.uniforms.size() != 4 || debug.blockSize != 192)
		{
			throw std::runtime_error("Reflected layout mismatch");
		}
		bool rejected = false;
		try
		{
			Graphics::Compile("void main(){broken}", InEngineShaders::debugFragment);
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		if (!rejected) throw std::runtime_error("Invalid shader accepted");
		puts("Built-in shaders, material reflection and invalid source rejection OK");
		auto fp64 = Graphics::Compile("void main(){gl_Position=vec4(0);}",
			"layout(location=0) out vec4 c; void main(){double d=double(gl_FragCoord.x); c=vec4(float(d*d));}");
		if (!Graphics::ValidateProgram(fp64).shaderFloat64 || Graphics::ValidateProgram(base).shaderFloat64)
		{
			throw std::runtime_error("RND-005 wrong shader requirements");
		}
		bool named = false;
		try
		{
			Graphics::ValidateProgram(fp64, false);
		}
		catch (const std::runtime_error& e)
		{
			named = strstr(e.what(), "Fragment shader") && strstr(e.what(), "shaderFloat64");
		}
		if (!named) throw std::runtime_error("RND-005 missing shader feature diagnostic");
		TestResourceFailures(base);
		auto program = Graphics::CreateProgram(base);
		auto lines = Graphics::CreateProgram(debug);
		if (!program || !lines) throw std::runtime_error("Pipeline creation failed");
		puts("Material and debug pipelines OK");
		for (auto& vertex : vertices)
		{
			vertex.uv[0] = vertex.uv[1] = 0.75f;
		}
		mesh = Graphics::CreateMesh(vertices, 3, indices, 3);
		auto target = Graphics::CreateTarget(96, 96);
		std::vector<uint8_t> matrices(192);
		float identity[16]{};
		identity[0] = identity[5] = identity[10] = identity[15] = 1;
		for (int i = 0; i < 3; ++i)
		{
			memcpy(matrices.data() + i * 64, identity, 64);
		}
		TestReadback(program, matrices);
		TestSkippedFrames(program, matrices);
		TestSampling(program, matrices);
		if (windowChurn) TestMinimize(window);
		token = RequireFrame();
		Graphics::BeginTarget(target);
		// Same sampler, different constants. Reusing the first draw's offset
		// would leave the center empty even after drawing the visible triangle.
		auto offscreen = matrices;
		float shift = 10.f;
		memcpy(offscreen.data() + 12 * sizeof(float), &shift, sizeof(float));
		Graphics::Draw(mesh, program, {false, false, true, true}, offscreen, {texture});
		Graphics::Draw(mesh, program, {false, false, true, true}, matrices, {texture});
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		if (Graphics::ReadCenter(target) != pixels[3]) throw std::runtime_error("Textured triangle mismatch");
		puts("Indexed triangle with depth, culling and material sampler OK");
		{
			RenderTarget scene, game;
			scene.Resize(144, 96);
			game.Resize(160, 90);
			auto first = scene.GetTexture();
			for (int i = 0; i < 3; ++i)
			{
				token = RequireFrame();
				scene.Resize(i == 0 ? 0 : 192, 96);
				scene.Begin();
				Graphics::Draw(mesh, lines, {false, false, true, false}, matrices, {});
				scene.End();
				game.Begin();
				Graphics::Draw(mesh, program, {false, false, true, false}, matrices, {texture});
				game.End();
				Graphics::Present(token, nullptr);
			}
			if (Graphics::IsTexture(first) || Graphics::ReadCenter(scene.GetTexture()) != 0xff0000ff ||
				Graphics::ReadCenter(game.GetTexture()) != pixels[3]) throw std::runtime_error("Camera isolation failed");
			puts("Separate Scene/Game targets and resize OK");
		}
		{
			// Every slot needs an independent target, descriptor pool and staging lifetime.
			RenderTarget camera;
			camera.Resize(32, 32);
			Graphics::Handle images[Graphics::framesInFlight]{};
			uint32_t expected[Graphics::framesInFlight]{};
			for (unsigned i = 0; i < 12; ++i)
			{
				if (i == 6) Graphics::SetVsync(true);
				if (i == 9) Graphics::SetVsync(false);
				token = RequireFrame();
				auto slot = Graphics::FrameSlot();
				if (slot >= Graphics::framesInFlight) throw std::runtime_error("Invalid frame slot");
				images[slot] = camera.GetTexture();
				expected[slot] = 0xff000055 + i * 0x1900;
				auto color = Graphics::CreateTexture(1, 1, &expected[slot]);
				camera.Begin();
				for (int draw = 0; draw < 280; ++draw)
				{
					Graphics::Draw(mesh, program, {false, false, false, false}, matrices, {color});
				}
				camera.End();
				Graphics::Destroy(color);
				Graphics::Present(token, nullptr);
			}
			Graphics::FinishFrames();
			if (!images[0] || !images[1] || images[0] == images[1])
			{
				throw std::runtime_error("Missing or shared in-flight target");
			}
			for (unsigned i = 0; i < Graphics::framesInFlight; ++i)
			{
				if (Graphics::ReadCenter(images[i]) != expected[i])
				{
					throw std::runtime_error("In-flight frame contents changed");
				}
			}
			// Empty cameras should clear stale geometry once for each in-flight image.
			for (unsigned i = 0; i < 2 * Graphics::framesInFlight; ++i)
			{
				token = RequireFrame();
				camera.Begin(true);
				camera.End();
				Graphics::Present(token, nullptr);
			}
			for (auto image : images)
			{
				const auto pixel = Graphics::ReadCenter(image);
				const auto detail = Graphics::HasImageDetail(image);
				// The exact halfway value may round to either adjacent UNORM value.
				if (detail || (pixel != 0xff808080 && pixel != 0xff7f7f7f))
				{
					throw std::runtime_error("Stale camera content after scene cleared");
				}
			}
			puts("Frame rotation, upload lifetime, descriptor rollover and empty cameras OK");
		}
		ImGui::CreateContext();
		ImGui::GetIO().IniFilename = nullptr;
		ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
		TestTexturePool();
		TextEditor editor;
		bool detached = false;
		editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
		editor.SetText("void main(){}");
		for (int i = 0; i < 6; ++i)
		{
			SDL_Event e;
			while (SDL_PollEvent(&e))
			{
				ImGui_ImplSDL3_ProcessEvent(&e);
			}
			if (i == 3) Graphics::SetVsync(true);
			token = RequireFrame();
			ImGui_ImplVulkan_NewFrame();
			ImGui_ImplSDL3_NewFrame();
			ImGui::NewFrame();
			ImGuizmo::BeginFrame();
			ImGui::DockSpaceOverViewport();
			ImGui::SetNextWindowSize({300, 200});
			ImGui::Begin("Scene");
			ImGui::Image(Graphics::UiTexture(target), {64, 64});
			editor.Render("GLSL");
			ImGui::End();
			if (windowChurn && i < 4)
			{
				ImGuiWindowClass separate;
				separate.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge | ImGuiViewportFlags_NoFocusOnAppearing;
				ImGui::SetNextWindowClass(&separate);
				ImGui::SetNextWindowSize({i < 2 ? 176.f : 208.f, 112});
				ImGui::Begin("Detached probe", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
				ImGui::Image(Graphics::UiTexture(target), {64, 64});
				ImGui::End();
			}
			ImGui::Render();
			Graphics::Present(token, ImGui::GetDrawData());
			detached |= ImGui::GetPlatformIO().Viewports.Size > 1;
		}
		if (windowChurn && !detached) throw std::runtime_error("No secondary viewport was exercised");
		if (!ImGui::GetDrawData()->TotalVtxCount) throw std::runtime_error("Empty UI");
		TestPanelReadback();
		Graphics::ShutdownUI();
		ImGui::DestroyContext();
		puts("SDL3, Vulkan ImGui, Scene image and shader editor OK");
		{
			// Exercise the same Shader, Material and MeshRenderer paths as an editor camera.
			auto path = std::filesystem::path(SDL_GetBasePath()) / ("lightsteam-" + std::to_string(GetCurrentProcessId()) + ".shader");
			auto file = path.string();
			auto cache = file + ".lssbin";
			if (std::filesystem::exists(path) || std::filesystem::exists(cache)) throw std::runtime_error("Shader test file exists");
			auto save = [&](const std::string& text)
			{
				std::ofstream source(file, std::ios::binary);
				source << text;
				if (!source) throw std::runtime_error("Shader test file write failed");
			};
			save(InEngineShaders::newShaderTextFile);
			Shader live(file.c_str(), "test");
			std::ofstream(cache, std::ios::binary) << live.GetBinary();
			Shader cached(file.c_str(), "cached", cache);
			if (!cached.LoadedCache() || live.GetBinary() != cached.GetBinary()) throw std::runtime_error("Cache mismatch");
			std::ofstream(cache, std::ios::binary) << "LSV1truncated";
			Shader recovered(file.c_str(), "recovered", cache);
			if (recovered.LoadedCache() || live.GetBinary() != recovered.GetBinary()) throw std::runtime_error("Shader cache recovery failed");
			Material material;
			material.SetShader(&live);
			auto first = live.id;
			save("bad shader");
			try
			{
				live.Recompile(file.c_str(), "invalid");
			}
			catch (const std::runtime_error&)
			{
			}
			if (live.id != first) throw std::runtime_error("Invalid reload replaced the pipeline");
			auto source = InEngineShaders::newShaderTextFile;
			auto at = source.find("FragColor = texture");
			source.replace(at, source.find(';', at) - at, "FragColor = vec4(tint,1.0)");
			source.insert(source.find("out vec4 FragColor"), "uniform vec3 tint;\n");
			save(source);
			live.Recompile(file.c_str(), "reloaded");
			material.GetShader();
			for (auto u : material.uniforms)
			{
				if (u->name == "tint") *static_cast<float3*>(u->value) = float3(0, 1, 0);
			}
			Camera camera;
			camera.frustum.front = float3(0, 0, -1);
			Meshe shape{};
			for (auto& vertex : vertices)
			{
				shape.vertices.emplace_back(float3(vertex.position[0], vertex.position[1], -2), float3(0, 0, 1), float2(0, 0));
			}
			shape.indices = {0, 1, 2};
			MeshRenderer renderer(shape);
			auto invalid = renderer.mesh;
			invalid.indices.back() = uint(invalid.vertices.size());
			reject([&] { MeshImporter::Validate(invalid); });
			invalid = renderer.mesh;
			invalid.vertices.front().normal.x = NAN;
			reject([&] { MeshImporter::Validate(invalid); });
			reject([] { MeshImporter::DecodeMesh(std::string(8, char(255))); });
			token = RequireFrame();
			Graphics::BeginTarget(target);
			renderer.LiteDraw(&material, float4x4::identity, camera.GetMatrices());
			Graphics::EndTarget();
			Graphics::Present(token, nullptr);
			if (Graphics::ReadCenter(target) != 0xff00ff00) throw std::runtime_error("Hot reload draw mismatch");
			auto timed = source;
			timed.replace(timed.find("vec4(tint,1.0)"), 14, "vec4(LssTime,0,0,0.25)");
			timed.insert(timed.find("out vec4 FragColor"), "uniform float LssTime;\n");
			save(timed);
			live.Recompile(file.c_str(), "clock");
			GameTime::Play();
			GameTime::Pause();
			GameTime::Tick(.25f);
			GameTime::SampleRenderTime();
			auto checkClock = [&](uint32_t expected)
			{
				token = RequireFrame();
				Graphics::BeginTarget(target);
				for (int i = 0; i < 5; ++i)
				{
					renderer.LiteDraw(&material, float4x4::identity, camera.GetMatrices());
				}
				Graphics::EndTarget();
				Graphics::Present(token, nullptr);
				if (Graphics::ReadCenter(target) != expected) throw std::runtime_error("RND-010 incorrect time or alpha");
			};
			checkClock(0xff000040u);
			GameTime::Update(.1f);
			GameTime::SampleRenderTime();
			checkClock(0xff000040u);
			{
				GameTime::PreviewTime preview(.75f);
				checkClock(0xff0000bfu);
			}
			checkClock(0xff000040u);
			GameTime::Stop();
			GameTime::SampleRenderTime();
			puts("PASS RND-010 paused tick, repeated draws, simulation override, opaque alpha");
			std::filesystem::remove(path);
			std::filesystem::remove(cache);
			delete RenderProperties::Instance()->worldLight;
			RenderProperties::Delete();
			puts("Shader cache, failed/valid hot reload, material, camera and mesh OK");
		}
		Graphics::Shutdown();
		if (Graphics::ValidationErrors()) throw std::runtime_error("Vulkan validation errors");
		TestSubmissionFailures(window);
		TestDeviceProfiles(window);
		TestSurfaceFailures(window);
		SDL_DestroyWindow(window);
		SDL_Quit();
		if (windowChurn)
		{
			Application app(nullptr);
			Graphics::Test::Inject(Graphics::Test::Fault::Window);
			if (app.Init() || !strstr(SDL_GetError(), "Injected SDL_CreateWindow") ||
				!app.CleanUp() || app.SaveOnExit() || SDL_WasInit(SDL_INIT_VIDEO) || !app.CleanUp())
			{
				throw std::runtime_error("RND-017 partial window startup cleanup");
			}
			puts("PASS RND-017 window creation failure, no persistence, repeat cleanup");
		}
		return Graphics::ValidationErrors() != 0;
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "%s\n", e.what());
		Graphics::Shutdown();
		SDL_Quit();
		return 1;
	}
}
