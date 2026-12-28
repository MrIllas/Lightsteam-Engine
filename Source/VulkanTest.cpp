#define NOMINMAX
#include "Application.h"
#include "WindowConfiguration.h"
#include "Shader.h"
#include "ShaderTest.h"
#include "Material.h"
#include "TexelSplattingTest.h"
#include "Camera.h"
#include "MeshRenderer.h"
#include "ModuleRenderer3D.h"
#include "ModuleResources.h"
#include "ProjectManager.h"
#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ComponentTransform.h"
#include "ResourceMesh.h"
#include "ResourceShader.h"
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
#include "PipelineCache.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ExposureHistory.h"
#include "VisualPick.h"
#include "ShaderCompiler.h"
#include "ShaderGlobals.h"
#include "ShaderManager.h"
#include "GameTime.h"
#include "MeshImporter.h"
#include <vulkan/vulkan.h>
#include <cstdio>
#include <functional>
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
		if (path != "Assets/Scenes/RoundTrip.sc" || !SDL_getenv("LIGHTSTEAM_VERIFY_BUILD") ||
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

// Draws clip-space positions, so these tests do not depend on the camera.
static const std::string directShader = R"(Shader "Test/Direct"
{
	Properties
	{
		offset ("Offset", Vector) = (0, 0, 0, 0)
		albedo ("Albedo", 2D) = "white"
	}
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	float4 offset;
	Texture2D albedo;
	SamplerState sampler_albedo;
	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
	};
	Varyings vert(float3 position : POSITION, float2 uv : TEXCOORD0)
	{
		Varyings output;
		output.position = float4(position + offset.xyz, 1);
		output.uv = uv;
		return output;
	}
	float4 frag(Varyings input) : SV_Target
	{
		return albedo.Sample(sampler_albedo, input.uv);
	}
	ENDHLSL
})";

static void DrawDirect(Graphics::Handle mesh, Graphics::Handle program, Graphics::TextureBinding texture, float shift = 0, bool depth = true)
{
	const float offset[4] = {shift, 0, 0, 0};
	std::vector<uint8_t> data(sizeof offset);
	memcpy(data.data(), offset, sizeof offset);
	const auto binding = Graphics::BindMaterial(program, data, {texture});
	Graphics::DrawOptions options;
	options.depthTest = depth;
	Graphics::Draw(mesh, program, options, binding);
}

static void DrawDebug(Graphics::Handle mesh, Graphics::Handle program)
{
	Graphics::ViewData view{};
	Graphics::ObjectData object{};
	for (int i = 0; i < 4; ++i)
	{
		view.viewProjection[i * 5] = object.objectToWorld[i * 5] = object.worldToObject[i * 5] = 1;
	}
	Graphics::SetView(view);
	const float red[] = {1, 0, 0, 1};
	std::vector<uint8_t> block(sizeof(red));
	std::memcpy(block.data(), red, sizeof(red));
	Graphics::Draw(mesh, program, {}, Graphics::BindMaterial(program, block, {}), &object);
}

static void TestSkippedFrames(Graphics::Handle program)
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
		DrawDirect(streams[last.slot], program, {});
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
		DrawDirect(streams[last.slot], program, {});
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
	DrawDirect(streams[resumed.slot], program, {latest});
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

static void TestReadback(Graphics::Handle program)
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
		DrawDirect(mesh, program, {source});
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

static void TestSampling(Graphics::Handle program)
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
		DrawDirect(mesh, program, {texture});
		target.End();
		Destroy(texture);
		Present(token, nullptr);
		auto pixel = ReadCenter(target.GetTexture());
		const int red = pixel & 255, green = (pixel >> 8) & 255;
		// The filter mixes linear light. A quarter of full brightness is 137 in sRGB.
		if (nearest ? pixel != texels[1] : std::abs(red - 137) > 1 || std::abs(green - 225) > 1)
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

static void Reject(const char* expected, const std::function<void()>& operation)
{
	try
	{
		operation();
	}
	catch (const std::exception& e)
	{
		if (strstr(e.what(), expected)) return;
		throw std::runtime_error(std::string("Expected '") + expected + "' but got '" + e.what() + "'");
	}
	throw std::runtime_error(std::string("RND-005 accepted invalid data: ") + expected);
}

static std::string Replaced(std::string text, const std::string& from, const std::string& to)
{
	const auto at = text.find(from);
	if (at == text.npos) throw std::runtime_error("Test source has no " + from);
	return text.replace(at, from.size(), to);
}

static void TestShaders(const CompiledShader& direct)
{
	TestShaderLibrary();
	if (direct.name != "Test/Direct" || direct.program.blockSize != 16 || direct.program.uniforms.size() != 1 ||
		direct.program.textures.size() != 1 || direct.properties.size() != 2)
	{
		throw std::runtime_error("Reflected layout mismatch");
	}
	for (auto& builtin : ShaderManager::Builtins())
	{
		if (ShaderCompiler::Compile(builtin.source, builtin.name).name != builtin.name) throw std::runtime_error("Built-in shader name mismatch");
	}
	auto reject = [&](const char* expected, const std::string& from, const std::string& to)
	{
		Reject(expected, [&] { ShaderCompiler::Compile(Replaced(directShader, from, to), "Direct.shader"); });
	};
	// Errors point at the line in the .shader file.
	reject("Direct.shader:24", "output.uv = uv;\n		return output;", "output.uv = uv;\n		return broken;");
	reject("input 'POSITION' must use float components", "float3 position : POSITION", "int3 position : POSITION");
	reject("SV_Target", "float4 frag(Varyings input) : SV_Target\n	{\n		return albedo.Sample(sampler_albedo, input.uv);",
		"int frag(Varyings input) : SV_Target\n	{\n		return 1;");
	reject("HLSLPROGRAM", "HLSLPROGRAM", "GLSLPROGRAM");

	const auto bytes = Shader::Encode(direct, directShader);
	if (!Shader::DecodeCache(bytes, directShader) || Shader::DecodeCache(bytes, directShader + " "))
	{
		throw std::runtime_error("Shader cache does not follow its source");
	}
	if (Shader::DecodeCache("LSV1truncated", directShader)) throw std::runtime_error("Accepted a damaged shader cache");
	for (int fault = 0; fault < 3; ++fault)
	{
		auto bad = direct;
		if (fault == 0) bad.program.vertex[5] = 0;
		if (fault == 1) bad.program.fragment = bad.program.vertex;
		if (fault == 2) bad.properties.front().initial = TextureReference{"white"};
		Reject("", [&] { Shader::Decode(Shader::Encode(bad)); });
	}
	puts("PASS RND-005 HLSL compilation, error lines, reflection, cache and damaged programs");
}

// Exercise the same Shader, Material and Renderer paths as an editor camera.
static void TestCameraStack(Graphics::Handle target)
{
	Camera base, inset, overlay;
	base.Configure({{"background", {1, 0, 0, 1}}, {"depth", -1}});
	inset.Configure({{"background", {0, 1, 0, 1}}, {"viewport", {.5, 0, .5, .5}}, {"projection", 1}});
	overlay.Configure({{"depth", 1}, {"clearFlags", 2}});
	auto token = RequireFrame();
	Graphics::BeginTarget(target);
	Renderer::DrawStack({&overlay, &inset, &base}, 96, 96, {});
	Graphics::EndTarget();
	Graphics::Present(token, nullptr);
	int w = 0, h = 0;
	auto pixels = Graphics::CaptureCamera(target, w, h);
	auto check = [&](int x, int y, bool green)
	{
		auto i = (y * w + x) * 4;
		if (pixels.at(i) != (green ? 0 : 255) || pixels.at(i + 1) != (green ? 255 : 0))
			throw std::runtime_error("Camera order, scissor or depth-only clear failed");
	};
	check(24, 24, false);
	check(72, 24, true);
	check(72, 72, false);

	token = RequireFrame();
	auto snapshot = Graphics::CloneTarget(target);
	Graphics::BeginTarget(target);
	Renderer::DrawStack({&base}, 96, 96, {});
	Graphics::EndTarget();
	Graphics::Present(token, nullptr);
	if (Graphics::CaptureCamera(snapshot, w, h) != pixels || Graphics::CaptureCamera(target, w, h) == pixels)
		throw std::runtime_error("Camera snapshot changed when the live target was reused");
	Graphics::Destroy(snapshot);
	puts("PASS Camera feedback snapshot during an active Vulkan frame");

	auto settings = inset.Settings();
	Camera copy;
	copy.Configure(nlohmann::ordered_json::parse(settings.dump()));
	if (copy.Settings() != settings || copy.frustum.orthographicHeight != 10)
		throw std::runtime_error("Camera settings round trip");
	copy.Configure({{"aspectMode", 5}});
	auto area = copy.Fit(200, 100);
	if (area.x != 125 || area.width != 50 || area.height != 50) throw std::runtime_error("Camera letterboxing");
	Reject("Viewport", [&] { copy.Configure({{"viewport", {.8, 0, .5, 1}}}); });
	Reject("Camera", [&] { copy.Configure({{"near", 1000}}); });
	puts("PASS Camera stacking, viewport, projection, clear flags and serialization");
}

static void TestCacheHeader()
{
	VkPhysicalDeviceProperties fake{};
	fake.vendorID = 33;
	fake.deviceID = 42;
	VkPipelineCacheHeaderVersionOne header{};
	header.headerSize = sizeof(header);
	header.headerVersion = VK_PIPELINE_CACHE_HEADER_VERSION_ONE;
	header.vendorID = fake.vendorID;
	header.deviceID = fake.deviceID;
	std::string_view blob(reinterpret_cast<const char*>(&header), sizeof(header));
	if (!Graphics::PipelineCache::Compatible(blob, fake) ||
		Graphics::PipelineCache::Compatible(blob.substr(1), fake)) throw std::runtime_error("Cache length check failed");
	++header.deviceID;
	if (Graphics::PipelineCache::Compatible(blob, fake)) throw std::runtime_error("Accepted cache from another GPU");
	--header.deviceID;
	++header.pipelineCacheUUID[0];
	if (Graphics::PipelineCache::Compatible(blob, fake)) throw std::runtime_error("Accepted incompatible driver cache");
	puts("PASS Vulkan pipeline cache rejects truncated and incompatible headers");
}

static void TestExposure(Graphics::Handle target)
{
	ExposureHistory eye, portrait;
	auto draw = [&](ExposureHistory& history, float value, float compensation)
	{
		auto frame = RequireFrame();
		Graphics::BeginTarget(target);
		Graphics::BeginLayer(96, 96);
		const float color[] = {value, value, value, 1};
		const float crop[] = {0, 0, 1, 1};
		Graphics::Viewport(0, 0, 96, 96, color, true);
		Graphics::EndLayer(0, 0, 96, 96, crop, true, compensation, false, false, {}, {}, nullptr, &history);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		return Graphics::ReadCenter(target) & 255;
	};
	auto grey = [](uint32_t color) { return color >= 110 && color <= 125; };
	const auto dim = draw(eye, .01f, 0);
	if (!eye.active)
	{
		if (dim > 31) throw std::runtime_error("Expected manual exposure on device without metering");
		puts("PASS auto exposure unavailable, manual fallback");
		return;
	}
	if (!grey(dim) || !grey(draw(portrait, 4.f, 0)) || draw(eye, 4.f, 0) < 250)
		throw std::runtime_error("Exposure history was shared across cameras or advanced during pause");
	eye.delta = .5f;
	const auto adapting = draw(eye, 4.f, 0);
	if (adapting <= 125 || adapting >= 250) throw std::runtime_error("Exposure did not adapt over time");
	eye.Reset();
	if (!grey(draw(eye, 4.f, 0)) || draw(eye, 4.f, 1) < 150)
		throw std::runtime_error("Exposure reset or compensation failed");
	puts("PASS GPU histogram metering, independent views, pause, adaptation, cuts and exposure compensation");
}

static void TestMultisampling(Graphics::Handle target)
{
	Graphics::VertexData corners[3] = {{{-1, -1, .5f}}, {{1, -1, .5f}}, {{0, 1, .5f}}};
	const auto mesh = Graphics::CreateMesh(corners, 3, nullptr, 0);
	const auto program = Graphics::CreateProgram(ShaderCompiler::Compile(directShader, "MSAA.shader").program);
	const float black[] = {0, 0, 0, 1};
	const float crop[] = {0, 0, 1, 1};
	for (int request : {4, 2, 1})
	{
		const auto frame = RequireFrame();
		Graphics::BeginTarget(target);
		if (request == 2) Graphics::Test::Inject(Graphics::Test::Fault::NoMultisampling);
		const int actual = Graphics::BeginLayer(96, 96, request);
		Graphics::Viewport(0, 0, 96, 96, black, true);
		DrawDirect(mesh, program, {});
		if (Graphics::BeginShadow(64)) Graphics::EndShadow();
		Graphics::EndLayer(0, 0, 96, 96, crop);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		auto pixels = Graphics::Test::Rgba(target);
		const auto mixed = std::ranges::count_if(pixels, [](uint32_t color)
		{
			auto red = color & 255;
			return red > 8 && red < 247;
		});
		if (actual > request || (request == 2 && actual != 1) || (actual > 1) != (mixed > 0) ||
			(pixels.at(48 * 96 + 48) & 255) != 255 || (pixels.back() & 255) != 0)
			throw std::runtime_error("MSAA coverage, shadow suspension or fallback mismatch");
		printf("PASS MSAA %dx requested, %dx effective, %zu resolved edge pixels\n", request, actual, size_t(mixed));
	}
	Graphics::Destroy(program);
	Graphics::Destroy(mesh);
}

static void TestVisualPicks(Graphics::Handle target, ResourceMesh* mesh)
{
	Camera camera;
	camera.frustum.pos = float3::zero;
	camera.frustum.front = -float3::unitZ;
	camera.frustum.type = OrthographicFrustum;
	camera.frustum.orthographicWidth = camera.frustum.orthographicHeight = 10;
	auto add = [&](RenderScene& scene, GameObject& object, float z)
	{
		auto* component = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
		object.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, z);
		mesh->IncreaseRC();
		component->SetResourceMesh(mesh);
		component->SetMaterial(std::make_shared<Material>("Masked", Shader::pbr));
		scene.AddMesh(component);
		return component;
	};
	RenderScene scene;
	GameObject nearObject("Front"), farObject("Back");
	auto* front = add(scene, nearObject, -4.f);
	add(scene, farObject, -6.f);
	const std::vector<size_t> visible{1, 0};
	std::string id;
	VisualPick pick;
	auto check = [&](int x, int y, const std::string& expected, bool nested)
	{
		pick.Request(x, y);
		auto frame = RequireFrame();
		if (nested) Graphics::BeginTarget(target);
		pick.Render(camera, float2(96, 96), scene, visible);
		if (pick.Poll(id)) throw std::runtime_error("Visual pick returned before submission");
		if (nested) Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		Graphics::FinishFrames();
		if (!pick.Poll(id) || id != expected || pick.Poll(id))
			throw std::runtime_error("Visual pick returned the wrong surface or consumed a result twice");
	};
	check(48, 48, nearObject.uuid, false);
	front->properties.Set("color", float4(1, 1, 1, 0));
	front->properties.Set("cutoff", .5f);
	check(48, 48, farObject.uuid, true);
	check(18, 79, "", false);
	check(18, 16, farObject.uuid, true);
	puts("PASS asynchronous single-pixel selection, order, coverage, cutouts, off-center misses and camera resume");
}

static void TestAffineBounds()
{
	const AABB local(float3(-3, -1, 0), float3(1, 2, 4));
	const float4x4 world(-2, .5f, 0, 3, 0, 1, 2, -4, 1, 0, .25f, 1, 0, 0, 0, 1);
	AABB expected;
	expected.SetNegativeInfinity();
	for (int i = 0; i < 8; ++i) expected.Enclose(world.TransformPos(local.CornerPoint(i)));
	const auto bounds = MathGeoLibUtilities::AffineBounds(local, world);
	if (!bounds.minPoint.Equals(expected.minPoint) || !bounds.maxPoint.Equals(expected.maxPoint))
		throw std::runtime_error("Affine bounds changed the projected limits of a sheared mesh");
	puts("PASS mirrored, nonuniform and sheared mesh bounds against all eight corners");
}

static void TestParticleMotion(Graphics::Handle target)
{
	Camera grid, standard;
	grid.Configure({{"profile", 5}, {"projection", 1}, {"orthographicSize", 3}, {"pixelRows", 24},
		{"viewport", {0.f, 0.f, .5f, 1.f}}, {"background", {0, 0, 0, 1}}});
	grid.frustum.front = -float3::unitZ;
	standard.CopyView(grid);
	standard.Configure({{"profile", 0}, {"viewport", {.5f, 0.f, .5f, 1.f}}});
	using Mode = ComponentParticleEmitter::Mode;
	for (auto mode : {Mode::Solid, Mode::AlphaBillboard, Mode::AdditiveBillboard})
	{
		GameObject sparks("Moving particle");
		sparks.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -4);
		auto* emitter = static_cast<ComponentParticleEmitter*>(sparks.CreateComponent(PARTICLE_EMITTER));
		emitter->mode = mode;
		emitter->size = 1.15f;
		emitter->velocity = float3::unitX;
		emitter->gravity = 0;
		emitter->spread = 0;
		emitter->Burst(1);
		RenderScene scene;
		scene.emitters.push_back(emitter);
		auto render = [&]()
		{
			auto frame = RequireFrame();
			Graphics::BeginTarget(target);
			Renderer::DrawStack({&grid, &standard}, 96, 96, scene);
			Graphics::EndTarget();
			Graphics::Present(frame, nullptr);
			int width = 0, height = 0;
			auto pixels = Graphics::CaptureCamera(target, width, height);
			if (width != 96 || height != 96) throw std::runtime_error("Missing particle motion capture");
			return pixels;
		};
		// 0.25 world units per logical pixel. Render both views in the same
		// submission to catch shared particle positions leaking between views.
		const auto start = render();
		emitter->Simulate(.1f);
		const auto before = render();
		emitter->Simulate(.05f);
		const auto after = render();
		bool visible = false, moved = false;
		for (int y = 0; y < 96; ++y)
		{
			for (int x = 0; x < 48; ++x)
			{
				const auto left = (y * 96 + x) * 4;
				const auto right = left + 48 * 4;
				if (start.at(left) > 128) visible = true;
				if (start.at(right) != before.at(right)) moved = true;
				if (start.at(left) != before.at(left))
					throw std::runtime_error("Polyx particle moved before crossing the half-pixel threshold");
				if (x < 44 && start.at(left) != after.at(left + 4 * 4))
					throw std::runtime_error("Polyx particle failed to move by one logical pixel");
			}
		}
		if (!visible || !moved) throw std::runtime_error("Particle missing or snapped in the Standard view");
	}
	puts("PASS solid, alpha and additive particle motion on simultaneous Polyx and Standard cameras");
}

static void TestMaterials(Graphics::Handle target)
{
	ShaderManager::Init(false);
	Meshe shape{};
	shape.vertices = {{float3(-4, -4, 0), float3::unitZ, float2(0, 0)}, {float3(4, -4, 0), float3::unitZ, float2(0, 0)},
		{float3(0, 4, 0), float3::unitZ, float2(0, 0)}};
	shape.indices = {0, 1, 2};
	MeshRenderer renderer(shape);
	auto invalid = renderer.mesh;
	invalid.indices.back() = uint(invalid.vertices.size());
	Reject("", [&] { MeshImporter::Validate(invalid); });
	invalid = renderer.mesh;
	invalid.vertices.front().normal.x = NAN;
	Reject("", [&] { MeshImporter::Validate(invalid); });
	Reject("", [] { MeshImporter::DecodeMesh(std::string(8, char(255))); });

	auto* mesh = new ResourceMesh("test-mesh");
	mesh->meshRenderer = new MeshRenderer(shape);
	mesh->IncreaseRC();
	TestTexelSplatting(target, mesh);
	TestVisualPicks(target, mesh);
	bool mirrored = false, overrideColor = false, ortho = false;
	auto cameraProfile = RenderProfile::Standard;
	auto meshProfile = RenderProfile::Inherit;
	int nearLayer = 0, nearOrder = 0;
	ComponentParticleEmitter* burst = nullptr;
	bool blocker = false, receives = true;
	uint32_t shadowLight = 0;
	float3 ambient = float3::zero;
	auto draw = [&](const std::vector<const Material*>& materials, const std::vector<Graphics::LightData>& lights = {})
	{
		// Look at the front of the triangle, whose winding gives a +Z normal.
		Camera camera;
		camera.options.profile = cameraProfile;
		camera.frustum.pos = float3::zero;
		camera.frustum.front = -float3::unitZ;
		if (ortho)
		{
			camera.frustum.type = OrthographicFrustum;
			camera.frustum.orthographicWidth = camera.frustum.orthographicHeight = 8;
		}
		RenderScene scene;
		scene.lights = lights;
		if (burst) scene.emitters.push_back(burst);
		scene.ambient = ambient;
		if (shadowLight) scene.shadows.push_back({shadowLight, {}});
		std::vector<std::unique_ptr<GameObject>> objects;
		std::vector<size_t> visible;
		for (auto* material : materials)
		{
			auto& object = objects.emplace_back(std::make_unique<GameObject>("Probe"));
			auto* component = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
			const float distance = 5.f + float(visible.size());
			object->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -distance);
			if (mirrored) object->GetComponent<ComponentTransform>(TRANSFORM)->localScale.x = -1;
			if (overrideColor) component->properties.Set("color", float4(1, 0, 0, 1));
			component->receiveShadows = receives;
			component->profile = meshProfile;
			if (visible.empty())
			{
				component->sortingLayer = nearLayer;
				component->sortingOrder = nearOrder;
			}
			mesh->IncreaseRC();
			component->SetResourceMesh(mesh);
			component->SetMaterial(std::make_shared<Material>(*material));
			visible.push_back(visible.size());
			scene.AddMesh(component);
		}
		if (scene.items.size() != materials.size()) throw std::runtime_error("Test mesh has no bounds");
		// Hide the nearer triangle from the eye while leaving it in the light's view.
		if (blocker) visible.erase(visible.begin());
		auto token = RequireFrame();
		Graphics::BeginTarget(target);
		Renderer::Draw(camera, float2(96, 96), scene, visible);
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		return Graphics::ReadCenter(target);
	};
	auto expect = [](uint32_t actual, uint32_t expected, const char* what)
	{
		for (int shift = 0; shift < 32; shift += 8)
		{
			if (std::abs(int(actual >> shift & 255) - int(expected >> shift & 255)) <= 1) continue;
			char text[160];
			snprintf(text, sizeof text, "%s: expected %08x, got %08x", what, expected, actual);
			throw std::runtime_error(text);
		}
	};

	Material flat("Flat", Shader::unlit);
	flat.Set("color", float4(0.25f, 0.5f, 0.75f, 1));
	expect(draw({&flat}), 0xffbf8040, "Colors must survive the linear round trip");
	mirrored = true;
	expect(draw({&flat}), 0xffbf8040, "Mirrored mesh lost its front face");
	mirrored = false;
	overrideColor = true;
	expect(draw({&flat}), 0xff0000ff, "Renderer color override");
	overrideColor = false;
	expect(draw({&flat}), 0xffbf8040, "Renderer override leaked into a different object");
	Material copy(flat);
	copy.Set("color", float4(1, 0, 0, 1));
	expect(draw({&flat}), 0xffbf8040, "A copy changed its source");
	Reject("type Color", [&] { flat.Set("color", 1.f); });
	const auto saved = flat.Save();
	Material loaded;
	loaded.Load(saved);
	if (loaded.Save() != saved) throw std::runtime_error("Material did not survive saving");
	auto old = saved;
	old["Format"] = 1;
	Reject("unsupported format", [&] { loaded.Load(old); });
	if (loaded.Save() != saved) throw std::runtime_error("Failed load changed the material");

	Material missing("Missing", "no-such-shader");
	missing.Set("future", 0.5f);
	expect(draw({&missing}), 0xffff00ff, "Missing shader");
	if (missing.Problem().empty() || missing.Save().at("Properties").at("future") != 0.5f) throw std::runtime_error("Missing shader lost values");
	missing.SetShader(Shader::unlit);
	expect(draw({&missing}), 0xffffffff, "Repaired shader");
	puts("PASS material color space, copies, saving, missing shader and repair");

	{
		Material pbr("Paint", Shader::pbr);
		pbr.Set("color", float4(1, 0, 0, 1));
		pbr.Set("emission", float4(0, .5f, 0, 1));
		expect(draw({&pbr}), 0xff008000, "PBR emission without lights");
		ambient = float3(1, 1, 1);
		expect(draw({&pbr}), 0xff0080ff, "PBR diffuse and emission");
		pbr.Set("occlusionMap", TextureReference{"black"});
		expect(draw({&pbr}), 0xff008000, "PBR occlusion must preserve emission");
		pbr.Set("occlusionStrength", 0.f);
		expect(draw({&pbr}), 0xff0080ff, "PBR occlusion strength");
		pbr.Set("metallic", 1.f);
		expect(draw({&pbr}), 0xff008000, "Metal has no indirect diffuse");
		// The linear bump swatch doubles as packed data with G = 128/255 and B = 1.
		pbr.Set("metallicRoughness", TextureReference{"bump"});
		expect(draw({&pbr}), 0xff008000, "Metallic uses the blue channel");
		pbr.Set("metallicRoughness", TextureReference{"black"});
		expect(draw({&pbr}), 0xff0080ff, "Packed metallic factor");
		pbr.Set("color", float4(1, 0, 0, .25f));
		pbr.Set("cutoff", .5f);
		expect(draw({&pbr, &flat}), 0xffbf8040, "Cutout must reveal the opaque surface behind it");
		ambient = float3::zero;

		Material capture("Clay", Shader::matCap);
		capture.Set("color", float4(0, 0, 1, 1));
		capture.Set("matcap", TextureReference{"gray"});
		expect(draw({&capture}), 0xff800000, "MatCap lighting without scene lights");
		puts("PASS PBR metal, ambient occlusion, emission, alpha cutoff and MatCap lighting");
	}

	auto glass = [](float4 color, Graphics::BlendMode blend)
	{
		Material material("Glass", Shader::unlit);
		material.Set("color", color);
		MaterialState state;
		state.blend = blend;
		state.depthWrite = false;
		material.SetOverrides(state);
		return material;
	};
	Material black("Black", Shader::unlit);
	black.Set("color", float4(0, 0, 0, 1));
	auto alpha = glass(float4(1, 1, 1, 0.5f), Graphics::BlendMode::Alpha);
	auto additive = glass(float4(1, 0, 0, 1), Graphics::BlendMode::Additive);
	// Transparent items draw after opaque ones, whatever their order in the scene.
	expect(draw({&alpha, &black}), 0xffbcbcbc, "Alpha blending");
	expect(draw({&additive, &black}), 0xff0000ff, "Additive blending");
	auto red = glass(float4(1, 0, 0, 0.5f), Graphics::BlendMode::Alpha);
	auto blue = glass(float4(0, 0, 1, 0.5f), Graphics::BlendMode::Alpha);
	expect(draw({&red, &blue, &black}), 0xff8900bc, "Back-to-front transparent surfaces");
	nearOrder = -1;
	expect(draw({&red, &blue, &black}), 0xffbc0089, "Sorting order precedes distance");
	nearLayer = 1;
	expect(draw({&red, &blue, &black}), 0xff8900bc, "Sorting layer precedes order");
	nearLayer = nearOrder = 0;
	{
		GameObject sparks("Billboard");
		sparks.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -4);
		burst = static_cast<ComponentParticleEmitter*>(sparks.CreateComponent(PARTICLE_EMITTER));
		burst->size = 1;
		burst->color = float4(0, 0, 1, .5f);
		burst->mode = ComponentParticleEmitter::Mode::AlphaBillboard;
		burst->Burst(1);
		expect(draw({&red, &black}), 0xffbc0089, "Alpha billboard in front of red glass");
		burst->sortingOrder = -1;
		expect(draw({&red, &black}), 0xff8900bc, "Billboard behind glass by sorting order");
		burst->mode = ComponentParticleEmitter::Mode::AdditiveBillboard;
		burst->sortingLayer = 1;
		expect(draw({&red, &black}), 0xffbc00bc, "Additive billboard over glass");
		burst->Burst(64);
		expect(draw({&black}), 0xffff0000, "Billboard batches cross the per-draw instance limit");
		burst = nullptr;
	}
	puts("PASS transparent layers, order, instanced alpha and additive billboards");
	TestParticleMotion(target);
	auto hidden = flat;
	MaterialState cull;
	cull.cull = Graphics::CullMode::Front;
	hidden.SetOverrides(cull);
	const auto front = draw({&hidden});
	cull.cull = Graphics::CullMode::Back;
	hidden.SetOverrides(cull);
	const auto back = draw({&hidden});
	if (front == back) throw std::runtime_error("Culling had no effect");
	puts("PASS blending, draw order and culling");

	Material lit("Lit");
	lit.Set("specular", 0.f);
	expect(draw({&lit}), 0xff000000, "Unlit scene");
	Graphics::LightData sun{};
	sun.direction[2] = -1;
	sun.color[0] = sun.color[1] = sun.color[2] = 1;
	expect(draw({&lit}, {sun}), 0xffffffff, "Directional light");
	{
		// A black dielectric has only the GGX highlight, 0.04 / (4 pi roughness^4) on axis.
		Material pbr("Highlight", Shader::pbr);
		pbr.Set("color", float4(0, 0, 0, 1));
		pbr.Set("roughness", 1.f);
		pbr.Set("normalScale", 0.f);
		expect(draw({&pbr}, {sun}), 0xff0a0a0a, "Rough dielectric highlight");
		pbr.Set("metallicRoughness", TextureReference{"bump"});
		expect(draw({&pbr}, {sun}), 0xff3f3f3f, "Roughness uses the green channel");

		auto angled = sun;
		angled.direction[0] = -.8f;
		angled.direction[2] = -.6f;
		Material face("Face", Shader::flat);
		Material vertex("Vertex", Shader::vertexLit);
		expect(draw({&face}, {angled}), 0xffcbcbcb, "Flat face lighting");
		expect(draw({&vertex}, {angled}), 0xffcbcbcb, "Interpolated vertex lighting");
		Material toon("Bands", Shader::toon);
		toon.Set("bands", 3.f);
		toon.Set("highlight", 0.f);
		toon.Set("rim", 0.f);
		expect(draw({&toon}, {angled}), 0xffbcbcbc, "Toon middle band");
		Material pixel("Pixels", Shader::polyx);
		expect(draw({&pixel}, {angled}), 0xffbcbcbc, "Polyx middle band");
		pixel.Set("ramp", TextureReference{"black"});
		pixel.Set("useRamp", 1.f);
		expect(draw({&pixel}, {angled}), 0xff000000, "Polyx custom ramp");
		puts("PASS GGX roughness, flat and vertex lighting, Toon bands and Polyx custom ramps");

		// Compare material responses before any optional post effects.
		const auto litResponse = draw({&lit}, {angled});
		pbr.Set("color", float4(1, 1, 1, 1));
		pbr.Set("metallicRoughness", TextureReference{"white"});
		toon.Set("bands", 2.f);
		const auto portrait = draw({&pbr}, {angled});
		expect(portrait, 0xff777777, "Standard rough white dielectric");
		cameraProfile = RenderProfile::Polyx;
		expect(draw({&lit}, {angled}), litResponse, "Polyx preserves Lit");
		expect(draw({&pbr}, {angled}), portrait, "Polyx preserves PBR");
		expect(draw({&toon}, {angled}), 0xffffffff, "Toon keeps its authored band count");
		expect(draw({&face}, {angled}), 0xffcbcbcb, "Flat keeps face lighting in Polyx");
		meshProfile = RenderProfile::Standard;
		expect(draw({&pbr}, {angled}), portrait, "Standard mesh override preserves PBR");
		cameraProfile = RenderProfile::Standard;
		meshProfile = RenderProfile::Polyx;
		expect(draw({&pbr}, {angled}), portrait, "Polyx mesh override preserves PBR");
		meshProfile = RenderProfile::Inherit;
		expect(draw({&pbr}, {angled}), portrait, "Returning to Standard preserves PBR");
		puts("PASS Standard and Polyx camera inheritance, mesh overrides and independent shader families");
	}
	sun.direction[2] = 1;
	expect(draw({&lit}, {sun}), 0xff000000, "Light from behind");
	Graphics::LightData lamp{};
	lamp.position[2] = -3;
	lamp.position[3] = 1;
	lamp.color[1] = 4;
	lamp.color[3] = 100;
	lamp.spot[1] = 1;
	expect(draw({&lit}, {lamp}), 0xff00ff00, "Point light");
	lamp.color[3] = 1;
	expect(draw({&lit}, {lamp}), 0xff000000, "Point light range");
	lamp.color[3] = 100;
	lamp.spot[0] = 4;
	lamp.spot[1] = -2;
	lamp.direction[2] = -1;
	expect(draw({&lit}, {lamp}), 0xff00ff00, "Inside spot cone");
	lamp.direction[2] = 1;
	expect(draw({&lit}, {lamp}), 0xff000000, "Outside spot cone");
	std::vector<Graphics::LightData> lights(Graphics::maxLights, lamp);
	sun.direction[2] = -1;
	lights.push_back(sun);
	expect(draw({&lit}, lights), 0xffffffff, "Directional light priority");
	puts("PASS directional, point and spot lights and view limit");
	std::vector<Graphics::LightData> dense(32, sun);
	for (auto& inactive : dense) inactive.color[0] = inactive.color[1] = inactive.color[2] = 0;
	sun.spot[3] = 57;
	dense.push_back(sun);
	expect(draw({&lit}, dense), 0xffffffff, "Cluster dropped the 33rd directional light");
	Graphics::Test::Inject(Graphics::Test::Fault::SmallLightList);
	expect(draw({&lit}, dense), 0xffffffff, "Cluster overflow lost a contribution");
	Graphics::Test::Inject(Graphics::Test::Fault::NoClusterCompute);
	expect(draw({&lit}, dense), 0xffffffff, "All-light fallback lost a contribution");
	ortho = true;
	shadowLight = 57;
	expect(draw({&lit}, dense), 0xffffffff, "Orthographic cluster or directional self-shadow");
	blocker = true;
	expect(draw({&flat, &lit}, dense), 0xff000000, "Off-camera blocker missing in directional shadow");
	receives = false;
	expect(draw({&flat, &lit}, dense), 0xffffffff, "Shadow receiver override");
	receives = true;
	lamp.direction[2] = -1;
	lamp.spot[3] = 57;
	lamp.color[1] = 10;
	for (int type : {1, 2})
	{
		lamp.spot[2] = float(type);
		shadowLight = 0;
		expect(draw({&flat, &lit}, {lamp}), 0xff00ff00, "Local light without shadow");
		shadowLight = 57;
		expect(draw({&flat, &lit}, {lamp}), 0xff000000, "Missing local light shadow");
	}
	blocker = false;
	shadowLight = 0;
	ortho = false;
	puts("PASS clustered lights in both projections, directional, spot and point occlusion and receiver override");
	{
		auto shared = std::make_shared<Material>(flat);
		std::vector<std::unique_ptr<GameObject>> props;
		RenderScene repeated;
		std::vector<size_t> visible;
		Camera eye;
		eye.frustum.front = -float3::unitZ;
		eye.frustum.pos = float3::zero;
		constexpr int instanceCount = 10000;
		for (int i = 0; i < instanceCount; ++i)
		{
			auto& object = props.emplace_back(std::make_unique<GameObject>("Instance"));
			auto* component = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
			object->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -5 - float(i));
			mesh->IncreaseRC();
			component->SetResourceMesh(mesh);
			component->SetMaterial(shared);
			component->properties.Set("color", float4(i == 0 ? 1.f : 0.f, 0, 0, 1));
			visible.push_back(visible.size());
			repeated.AddMesh(component);
		}
		auto token = RequireFrame();
		Graphics::BeginTarget(target);
		const auto before = Graphics::Counts();
		Renderer::Draw(eye, float2(96, 96), repeated, visible);
		const auto after = Graphics::Counts();
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		expect(Graphics::ReadCenter(target), 0xff0000ff, "First instance tint");
		if (after.calls - before.calls != 157 || after.triangles - before.triangles != instanceCount)
			throw std::runtime_error("Expected 157 draws for 10,000 repeated objects");
		puts("PASS 10,000 repeated objects in 157 draws with independent renderer colors");
		auto* first = props.front()->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		first->properties.Set("transform", float4x4::identity);
		MaterialProperties copy;
		copy.Load(first->Save().at("MaterialOverrides"));
		if (copy.values.size() != 2 || !ShaderValues::Equal(copy.values.at("transform"), float4x4::identity) ||
			!ShaderValues::Equal(copy.values.at("color"), float4(1, 0, 0, 1)))
			throw std::runtime_error("Renderer property type or value was lost");
		puts("PASS renderer overrides preserve typed colors and matrices");
	}

	{
		auto token = RequireFrame();
		Graphics::BeginTarget(target);
		const float redClear[] = {1, 0, 0, 1};
		const float greenClear[] = {0, 1, 0, 1};
		const float crop[] = {0, 0, 1, 1};
		Graphics::Viewport(0, 0, 96, 96, redClear, true);
		Graphics::BeginLayer(16, 16);
		Graphics::Viewport(0, 0, 16, 16, greenClear, true);
		Graphics::EndLayer(24, 24, 48, 48, crop);
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		auto pixels = Graphics::Test::Rgba(target);
		expect(pixels.at(48 * 96 + 48), 0xff00ff00, "Layer center");
		expect(pixels.at(23 * 96 + 48), 0xff0000ff, "Layer border");
		puts("PASS camera composition preserves color outside the destination");
	}
	{
		auto token = RequireFrame();
		Graphics::BeginTarget(target);
		const float redClear[] = {1, 0, 0, 1};
		const float crop[] = {0, 0, 1, 1};
		Graphics::BeginLayer(16, 16);
		Graphics::Viewport(0, 0, 16, 16, redClear, true);
		PostSettings post;
		post.saturation = 0;
		post.outline = 1;
		Graphics::EndLayer(0, 0, 96, 96, crop, true, 0, false, false, post);
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		expect(Graphics::ReadCenter(target), 0xff7f7f7f, "Linear luminance grading and uniform depth");
		puts("PASS camera post grading and depth texture binding");
	}
	{
		auto token = RequireFrame();
		Graphics::BeginTarget(target);
		const float middle[] = {.5f, .5f, .5f, 1};
		const float crop[] = {0, 0, 1, 1};
		Graphics::BeginLayer(16, 16);
		Graphics::Viewport(0, 0, 16, 16, middle, true);
		PostSettings post;
		post.paletteSize = 2;
		post.palette[0] = {1, 0, 0};
		post.palette[1] = {0, 0, 1};
		post.dither = 1;
		Graphics::EndLayer(0, 0, 96, 96, crop, true, 0, false, false, post);
		Graphics::EndTarget();
		Graphics::Present(token, nullptr);
		auto pixels = Graphics::Test::Rgba(target);
		int red = 0;
		for (int y = 0; y < 96; ++y)
		{
			for (int x = 0; x < 96; ++x)
			{
				auto color = pixels.at(y * 96 + x);
				if (color == 0xff0000ff) ++red;
				else if (color != 0xffff0000) throw std::runtime_error("Color outside the active Polyx palette");
				if (color != pixels.at((y / 6) * 576 + (x / 6) * 6)) throw std::runtime_error("Dither split a logical pixel");
			}
		}
		if (red != 96 * 48) throw std::runtime_error("Invalid Polyx palette distribution");
		puts("PASS two-color ordered dither with uniform 6x6 logical pixels");
	}
	TestFullscreenEffect(target);
	TestMultisampling(target);
	TestExposure(target);

	const std::string source = Replaced(Replaced(directShader, "float4 offset;", "float4 offset;\n	float4 globalTint;"),
		"return albedo.Sample(sampler_albedo, input.uv);", "return float4(globalTint.rgb, 1);");
	auto* resource = new ResourceShader("0a1b2c3d");
	const auto file = (std::filesystem::temp_directory_path() / ("lightsteam-" + std::to_string(GetCurrentProcessId()) + ".shader")).string();
	const auto folder = std::filesystem::path(PROJECT_SHADERS);
	const bool existed = std::filesystem::exists("Project");
	std::filesystem::create_directories(folder);
	auto save = [&](const std::string& text)
	{
		std::ofstream(file, std::ios::binary) << text;
		return !ShaderManager::ImportToProject(resource);
	};
	resource->SetAssetsFile(file);
	ResourceProperties::Instance()->resources[resource->GetUUID()] = resource;
	Resource::NotifyChanged();
	if (!save(source)) throw std::runtime_error("Test shader import failed: " + resource->Problem());
	Material tinted("Tinted", resource->GetUUID());
	Material still("Still", resource->GetUUID());
	for (auto* material : {&tinted, &still})
	{
		material->Set("offset", float4(0, 0, 0.5f, 0));
	}
	ShaderGlobals::Set("globalTint", float4(0, 1, 0, 1));
	expect(draw({&tinted}), 0xff00ff00, "Global value");
	tinted.Set("globalTint", float4(0, 0, 1, 1));
	expect(draw({&tinted}), 0xffff0000, "Material value over a global value");
	expect(draw({&still}), 0xff00ff00, "Another material kept the global value");
	if (save("bad shader") || resource->Problem().empty()) throw std::runtime_error("Accepted a broken shader");
	expect(draw({&still}), 0xff00ff00, "A broken shader must keep the last working version");
	if (!save(Replaced(source, "globalTint.rgb", "globalTint.ggg")) || !resource->Problem().empty()) throw std::runtime_error("Shader fix failed");
	expect(draw({&still}), 0xffffffff, "Reloaded shader");
	puts("PASS global values, broken shader fallback and reload");

	const auto timed = Replaced(Replaced(source, "float4 offset;", "#include \"Lightsteam.hlsl\"\n	float4 offset;"), "globalTint.rgb", "_Time.yyy");
	if (!save(timed)) throw std::runtime_error("Time shader failed: " + resource->Problem());
	GameTime::Play();
	GameTime::Pause();
	for (int step = 0; step < 15; ++step) GameTime::Tick();
	GameTime::SampleRenderTime();
	const uint32_t quarter = 0xff898989, threeQuarters = 0xffe1e1e1;
	expect(draw({&still, &still, &still}), quarter, "RND-010 paused tick");
	GameTime::Update(.1f);
	GameTime::SampleRenderTime();
	expect(draw({&still}), quarter, "RND-010 paused time moved");
	{
		GameTime::PreviewTime preview(.75f);
		expect(draw({&still}), threeQuarters, "RND-010 simulation override");
	}
	expect(draw({&still}), quarter, "RND-010 restored time");
	GameTime::Stop();
	GameTime::SampleRenderTime();
	puts("PASS RND-010 paused tick, repeated draws, simulation override");

	// This surface disappears in Polyx, so its shadow must disappear as well.
	if (!save(Replaced(InEngineShaders::surfaceTemplate, "clip(base.a - cutoff);", "clip(GetSurfaceStyle() == 5 ? -1 : 1);")))
	{
		throw std::runtime_error("Profile shader failed: " + resource->Problem());
	}
	Material profiled("Profiled", resource->GetUUID());
	ortho = blocker = true;
	shadowLight = 57;
	expect(draw({&profiled, &lit}, dense), 0xff000000, "Missing shadow of a Standard surface");
	cameraProfile = RenderProfile::Polyx;
	expect(draw({&profiled, &lit}, dense), 0xffffffff, "The shadow view ignored the camera profile");
	cameraProfile = RenderProfile::Standard;
	ortho = blocker = false;
	shadowLight = 0;
	puts("PASS surface profile in shadow views");

	mesh->DecreaseRC();
	delete mesh;
	const auto cache = resource->GetProjectFile();
	ResourceProperties::Instance()->resources.erase(resource->GetUUID());
	delete resource;
	Resource::NotifyChanged();
	std::filesystem::remove(file);
	std::filesystem::remove(cache);
	if (!existed) std::filesystem::remove_all("Project");
	ShaderGlobals::Clear();
	ShaderManager::Shutdown();
	RenderProperties::Delete();
}

int VulkanTest(bool windowChurn)
{
	try
	{
		TestFrameLimit();
		TestCacheHeader();
		uint32_t version = 0;
		if (vkEnumerateInstanceVersion(&version) != VK_SUCCESS || version < VK_API_VERSION_1_3)
		{
			throw std::runtime_error("Vulkan 1.3 loader required");
		}
		puts("Vulkan loader OK");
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
		const auto direct = ShaderCompiler::Compile(directShader, "Direct.shader");
		TestShaders(direct);
		TestAffineBounds();
		TestResourceFailures(direct.program);
		auto program = Graphics::CreateProgram(direct.program);
		auto lines = Graphics::CreateProgram(ShaderCompiler::Compile(InEngineShaders::debug, Shader::debug).program);
		if (!program || !lines) throw std::runtime_error("Pipeline creation failed");
		puts("Material and debug pipelines OK");
		for (auto& vertex : vertices)
		{
			vertex.uv[0] = vertex.uv[1] = 0.75f;
		}
		mesh = Graphics::CreateMesh(vertices, 3, indices, 3);
		auto target = Graphics::CreateTarget(96, 96);
		TestReadback(program);
		TestSkippedFrames(program);
		TestSampling(program);
		if (windowChurn) TestMinimize(window);
		token = RequireFrame();
		Graphics::BeginTarget(target);
		// Same sampler, different constants. Reusing the first draw's offset
		// would leave the center empty even after drawing the visible triangle.
		DrawDirect(mesh, program, {texture}, 10);
		DrawDirect(mesh, program, {texture});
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
				DrawDebug(mesh, lines);
				scene.End();
				game.Begin();
				DrawDirect(mesh, program, {texture});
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
					DrawDirect(mesh, program, {color}, 0, false);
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
		editor.SetLanguage(TextEditor::LookupLanguage("HLSL"));
		editor.SetText("float4 frag() : SV_Target { return 1; }");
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
			editor.Render("HLSL");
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
		TestCameraStack(target);
		TestMaterials(target);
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
		ShaderGlobals::Clear();
		ShaderManager::Shutdown();
		Graphics::Shutdown();
		SDL_Quit();
		return 1;
	}
}
