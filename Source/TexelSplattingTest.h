#pragma once

#include "Renderer.h"
#include "TexelSplatting.h"
#include "PolyxGrid.h"
#include "PolyxPipeline.h"
#include "VisualPick.h"
#include "ShaderManager.h"
#include "ShaderCompiler.h"
#include "GameTime.h"
#include "LSUUID.h"
#include "ModuleResources.h"
#include "GraphicsLimits.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ResourceMesh.h"
#include "GameObject.h"
#include <chrono>
#include <algorithm>

static Graphics::Frame RequireFrame();

static void TestMotionGrid()
{
	Camera camera;
	camera.Configure({{"profile", 5}, {"projection", 1}, {"pixelRows", 24}, {"orthographicSize", 6}});
	auto& lens = camera.frustum;
	lens.pos = float3(.25f, -.75f, 1.25f);
	auto view = camera.Mapping(96, 96);
	if (view.draw.pos.Distance(float3(0, -1, 1)) > .0001f)
		throw std::runtime_error("Orthographic camera did not snap half steps on all axes");

	lens.pos = float3::zero;
	lens.front = float3(-1, -1, -1).Normalized();
	lens.up = float3(-1, 2, -1).Normalized();
	const auto right = lens.WorldRight();
	const auto point = right * -.31f + lens.up * .74f + lens.front * 2.71f;
	const auto expected = right * -.5f + lens.up * .5f + lens.front * 2.5f;
	view = camera.Mapping(96, 96);
	view.snap = false;
	if ((point + PolyxGrid::MotionOffset(view, point)).Distance(expected) > .0001f)
		throw std::runtime_error("Object motion slipped off the rotated grid during a camera turn");

	GameObject parent("Group");
	auto* child = new GameObject("Member");
	parent.AddChildren(child);
	parent.GetComponent<ComponentTransform>(TRANSFORM)->position = point;
	auto* transform = child->GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = float3(.09f, .08f, -.03f);
	auto* renderer = static_cast<ComponentMeshRenderer*>(child->CreateComponent(MESH_RENDERER));
	renderer->polyx.snap = PolyxMeshSettings::Snap::Parent;
	auto world = transform->GetWorldMatrix().Transposed();
	const auto& pipeline = RenderPipeline::For(camera.Profile());
	auto visual = pipeline.VisualWorld(camera, view, child, world).TranslatePart();
	if (visual.Distance(expected + transform->position) > .0001f)
		throw std::runtime_error("A Polyx group lost its child offset");

	Camera unsnapped;
	unsnapped.CopyView(camera);
	unsnapped.Configure({{"pixelSnapping", false}, {"snapDuringTurns", true}});
	unsnapped.frustum.pos = point;
	const auto sample = point + right * .13f + lens.front * 2.f;
	for (int projection : {0, 1})
	{
		for (bool splat : {false, true})
		{
			unsnapped.Configure({{"projection", projection}, {"texelSplatting", splat}});
			const auto continuous = unsnapped.Mapping(96, 96);
			if (continuous.snap || continuous.snapMotion || !continuous.draw.pos.Equals(point) ||
				!continuous.lens.pos.Equals(point) || !PolyxGrid::MotionOffset(continuous, sample).Equals(float3::zero) ||
				!pipeline.VisualWorld(unsnapped, continuous, child, world).Equals(world) ||
				continuous.pixelated != (projection == 1 || !splat) || TexelSplatting::Enabled(unsnapped) != splat)
				throw std::runtime_error("Disabling pixel snapping left a correction or changed Polyx sampling");
		}
	}
	renderer->polyx.snap = PolyxMeshSettings::Snap::Off;
	if (!pipeline.VisualWorld(camera, view, child, world).Equals(world))
		throw std::runtime_error("Explicit Polyx snap opt-out moved the mesh");

	Camera standard;
	standard.CopyView(camera);
	standard.Configure({{"profile", 0}});
	const auto plain = standard.Mapping(96, 96);
	const auto& other = RenderPipeline::For(standard.Profile());
	renderer->polyx.snap = PolyxMeshSettings::Snap::Parent;
	if (!other.VisualWorld(standard, plain, child, world).Equals(world) || !other.VisualPoint(plain, point).Equals(point) ||
		pipeline.VisualPoint(view, point).Equals(point))
		throw std::runtime_error("The Standard pipeline moved an object drawn outside the mesh list");

	lens.front = -float3::unitZ;
	lens.up = float3::unitY;
	for (bool splat : {false, true})
	{
		camera.Configure({{"projection", 0}, {"texelSplatting", splat}});
		view = camera.Mapping(96, 96);
		for (float depth : {2.f, 8.f})
		{
			float step = 2 * tanf(lens.verticalFov * .5f) * depth / (splat ? 96 : 24);
			float3 position(.4f * step, -.6f * step, -depth);
			auto snapped = position + PolyxGrid::MotionOffset(view, position);
			if (snapped.Distance(float3(0, -step, -depth)) > .0001f)
				throw std::runtime_error("Polyx perspective motion failed at a different eye depth");
		}
	}
	puts("PASS Polyx three-axis ties, isometric motion during turns, hierarchy, opt-out and perspective depth");
}

static void TestPolyxStack(Graphics::Handle target, ResourceMesh* mesh)
{
	GameObject object("Snap reference");
	auto* component = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
	mesh->IncreaseRC();
	component->SetResourceMesh(mesh);
	auto material = std::make_shared<Material>("Snap surface", Shader::unlit);
	material->Set("color", float4(1, 0, 0, 1));
	component->SetMaterial(material);

	Camera base;
	base.Configure({{"profile", 5}, {"projection", 1}, {"orthographicSize", 6}, {"pixelRows", 24}, {"background", {0, 0, 0, 1}}});
	base.frustum.front = -float3::unitZ;
	auto* transform = object.GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = float3(0, 0, -5);
	auto render = [&](std::vector<Camera*> cameras)
	{
		auto before = transform->GetWorldMatrix();
		RenderScene scene;
		scene.AddMesh(component);
		auto frame = RequireFrame();
		Graphics::BeginTarget(target);
		Renderer::DrawStack(cameras, 96, 96, scene);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		if (!transform->GetWorldMatrix().Equals(before) || !scene.items.at(0).pose.Equals(before))
			throw std::runtime_error("A camera changed the simulation or shared model pose");
		int w = 0, h = 0;
		return Graphics::CaptureCamera(target, w, h);
	};

	// Standard ignores every Polyx setting on its camera and meshes.
	Camera ordinary, plain;
	ordinary.CopyView(base);
	ordinary.Configure({{"profile", 0}, {"snapDuringTurns", true}, {"poseRate", 12}, {"wallFade", 1.f}, {"dither", 1.f},
		{"texelSplatting", true}});
	plain.CopyView(base);
	plain.Configure({{"profile", 0}, {"pixelRows", 270}, {"dither", 1.f}});
	component->polyx = {PolyxMeshSettings::Snap::Self, PolyxMeshSettings::Reveal::Blocker, 45, true};
	for (int projection : {0, 1})
	{
		ordinary.Configure({{"projection", projection}});
		plain.Configure({{"projection", projection}});
		const auto pixels = render({&ordinary});
		const auto view = ordinary.Mapping(96, 96);
		if (view.pixelated || view.snap || view.width != 96 || ordinary.probe || pixels != render({&plain}))
			throw std::runtime_error("Polyx settings changed a Standard camera");
	}
	component->polyx = {};
	puts("PASS Standard cameras ignore Polyx camera and mesh settings");

	auto initial = render({&base});
	if (!TexelSplatting::Active(base) || !base.Mapping(96, 96).snap)
		throw std::runtime_error("Orthographic Polyx did not enable snapping and splatting by default");
	auto checkInk = [&](int width)
	{
		Camera outlined;
		outlined.CopyView(base);
		outlined.Configure({{"outline", 1.f}, {"outlineWidth", width}, {"inkColor", {0.f, 1.f, 0.f}}});
		const auto pixels = render({&outlined});
		int green = 0;
		for (size_t i = 0; i < pixels.size(); i += 4)
		{
			bool fill = pixels[i] > 128;
			bool line = pixels[i + 1] > 128;
			if ((fill || line) != (initial[i] > 128) || (fill && line) || pixels[i + 2] > 128)
				throw std::runtime_error("Camera ink changed the silhouette or used the wrong color");
			if (line) ++green;
		}

		// The horizontal base of the red triangle is away from its sloping
		// sides at the center column. Each logical row covers four output rows.
		int row = 95;
		while (row >= 0 && initial.at((row * 96 + 48) * 4) < 128) --row;
		int bottom = row;
		while (row >= 0 && pixels.at((row * 96 + 48) * 4 + 1) > 128) --row;
		if (bottom - row != width * 4) throw std::runtime_error("Camera ink width did not match the logical grid");
		return green;
	};
	const int thin = checkInk(1);
	const int thick = checkInk(2);
	if (thick <= thin) throw std::runtime_error("Increasing the ink width did not cover more pixels");
	puts("PASS custom green ink, four and eight output rows and unchanged Polyx silhouette");

	// Switching sampling mode preserves the center of a solid material.
	// Opt-in reduction works on both paths, with the palette taking priority.
	constexpr size_t center = (48 * 96 + 48) * 4;
	material->Set("color", float4(.25f, .8f, .2f, 1));
	for (int mode : {0, 5})
	{
		Camera graded;
		graded.CopyView(base);
		graded.Configure({{"profile", mode}});
		auto expectColor = [&](int red, int green, int blue)
		{
			const auto image = render({&graded});
			if (std::abs(image.at(center) - red) > 1 || std::abs(image.at(center + 1) - green) > 1 ||
				std::abs(image.at(center + 2) - blue) > 1)
				throw std::runtime_error("Camera color reduction changed material shading or ignored its settings");
		};
		expectColor(64, 204, 51);
		graded.Configure({{"colorLevels", 2}});
		expectColor(0, 255, 0);
		graded.Configure({{"palette", {{0.f, 0.f, 1.f}}}});
		expectColor(0, 0, 255);
		graded.Configure({{"palette", nlohmann::json::array()}, {"colorLevels", 0}});
		expectColor(64, 204, 51);
	}
	material->Set("color", float4(1, 0, 0, 1));
	puts("PASS independent material colors, optional color levels and palette precedence in both modes");

	Camera palette;
	palette.CopyView(base);
	palette.Configure({{"palette", {{0, 0, 0}, {1, 1, 1}}}, {"dither", 1.f}});
	const auto patterned = render({&palette});
	int bright = 0, dark = 0;
	for (size_t i = 0; i < patterned.size(); i += 4)
	{
		auto channel = patterned[i];
		if ((channel != 0 && channel != 255) || channel != patterned[i + 1] || channel != patterned[i + 2])
			throw std::runtime_error("Polyx output escaped the selected palette");
		if (initial[i] < 128) continue;
		if (channel) ++bright;
		else ++dark;
	}
	if (!bright || !dark) throw std::runtime_error("Polyx dither failed to mix two palette colors");
	auto pan = [&](int x, int y)
	{
		palette.frustum.pos = float3(x * .125f, y * .125f, 0);
		const auto shifted = render({&palette});
		for (int row = 5; row < 91; ++row)
		{
			for (int column = 5; column < 91; ++column)
			{
				int pixel = row * 96 + column;
				if (shifted.at(pixel * 4) != patterned.at((pixel + x - y * 96) * 4))
					throw std::runtime_error("Polyx dither drifted across a camera grid step");
			}
		}
	};
	pan(4, 0);
	pan(0, -4);
	pan(-5, 1);
	pan(1, 5);
	puts("PASS strict Polyx palette and stable dither across positive, negative and subpixel camera pans");
	base.Configure({{"samples", 4}});
	if (render({&base}) != initial || base.stats.effectiveSamples != 1)
		throw std::runtime_error("Polyx should ignore multisampling");
	base.Configure({{"fxaa", true}});
	if (!base.options.fxaa || base.options.samples != 1) throw std::runtime_error("FXAA did not disable MSAA");
	base.Configure({{"samples", 2}});
	if (base.options.fxaa || base.options.samples != 2) throw std::runtime_error("MSAA did not disable FXAA");
	base.Configure({{"samples", 1}});
	base.frustum.pos.x = .125f;
	auto moved = render({&base});
	if (moved == initial) throw std::runtime_error("Smooth Polyx camera did not move");
	for (int y = 0; y < 96; ++y)
	{
		for (int x = 0; x < 95; ++x)
		{
			int offset = (y * 96 + x) * 4;
			if (moved.at(offset) != initial.at(offset + 4))
				throw std::runtime_error("Quarter-texel pan did not shift one output pixel");
		}
	}
	base.options.polyx.smoothPan = false;
	if (render({&base}) != initial) throw std::runtime_error("Stepped pan moved before the next grid line");
	base.frustum.pos.x = 0;
	base.options.polyx.smoothPan = true;
	transform->position.x = .2f;
	if (component->polyx.snap != PolyxMeshSettings::Snap::Automatic || render({&base}) != initial)
		throw std::runtime_error("An unconfigured renderer moved within its grid cell");
	component->polyx.snap = PolyxMeshSettings::Snap::Self;
	if (render({&base}) != initial || !TexelSplatting::Active(base))
		throw std::runtime_error("A snapped model moved within its grid cell or lost its probe");

	// Both cameras see the same explicitly snapped mesh. Only one rounds its pivot.
	Camera continuous;
	continuous.CopyView(base);
	continuous.Configure({{"pixelSnapping", false}});
	auto fractional = render({&continuous});
	if (fractional == initial || !TexelSplatting::Active(continuous) || render({&base}) != initial)
		throw std::runtime_error("Camera snapping override changed another view or disabled splatting");
	continuous.Configure({{"texelSplatting", false}});
	if (render({&continuous}) != fractional || TexelSplatting::Active(continuous))
		throw std::runtime_error("Disabling splatting changed unsnapped geometry");
	continuous.Configure({{"pixelSnapping", true}});
	if (render({&continuous}) != initial || !continuous.options.polyx.smoothPan)
		throw std::runtime_error("Enabling pixel snapping did not restore the original grid");
	puts("PASS independent camera snapping, explicit groups and texel splatting toggles");

	Camera overlay;
	overlay.CopyView(base);
	overlay.options.clear = CameraOptions::Clear::Preserve;
	overlay.options.mask = 0;
	if (render({&base, &overlay}) != initial || base.standardStack || overlay.standardStack)
		throw std::runtime_error("Compatible Preserve views did not retain the Polyx layer");
	overlay.options.polyx.pixelRows = 23;
	auto fallback = render({&base, &overlay});
	if (!base.standardStack || !overlay.standardStack)
		throw std::runtime_error("Incompatible Preserve views did not share the fallback depth image");
	Camera standard;
	standard.CopyView(base);
	standard.options.profile = RenderProfile::Standard;
	auto unsnapped = render({&standard});
	if (fallback != unsnapped || unsnapped == initial) throw std::runtime_error("Preserve fallback did not match Standard");
	component->polyx.snap = PolyxMeshSettings::Snap::Off;
	if (render({&standard}) != unsnapped) throw std::runtime_error("The Standard view used Polyx group snapping");

	overlay.options.clear = CameraOptions::Clear::DepthOnly;
	auto image = render({&base});
	if (render({&base, &overlay}) != image || base.standardStack || overlay.standardStack)
		throw std::runtime_error("An empty depth-only layer changed destination color");
	puts("PASS Polyx smooth and stepped pan, group isolation, Preserve stacks and transparent overlays");

	base.Configure({{"autoExposure", true}, {"adaptationRate", 5.f}});
	render({&base});
	if (base.stats.autoExposureActive)
	{
		auto meter = base.metering.texture;
		Camera source;
		source.CopyView(base);
		if (!meter || source.metering.texture) throw std::runtime_error("CopyView shared exposure storage");
		base.CopyView(source);
		render({&base});
		if (base.metering.texture != meter || base.metering.rate != 5.f)
			throw std::runtime_error("Rebinding a camera lost exposure continuity");
		base.frustum.pos.x += 20;
		base.PrepareExposure(base.Mapping(96, 96), 96, 96);
		if (base.metering.texture) throw std::runtime_error("Teleport retained a stale meter");
		render({&base});
		base.PrepareExposure(base.Mapping(128, 96), 128, 96);
		if (base.metering.texture) throw std::runtime_error("Resizing retained a stale meter");
		render({&base});
		base.Configure({{"autoExposure", false}});
		if (base.metering.texture || base.stats.autoExposureActive)
			throw std::runtime_error("Disabling exposure retained its meter");
		puts("PASS camera exposure ownership, rebind, teleport, resize and disable");
	}
}

static void TestWallFade(Graphics::Handle target, ResourceMesh& mesh)
{
	std::vector<std::unique_ptr<GameObject>> objects;
	auto surface = [&](float z, float size, float3 color, int role)
	{
		auto& object = objects.emplace_back(std::make_unique<GameObject>("Reveal surface"));
		auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		transform->position = float3(0, 0, z);
		transform->localScale = float3(size, size, 1);
		auto* component = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
		mesh.IncreaseRC();
		component->SetResourceMesh(&mesh);
		component->polyx.reveal = PolyxMeshSettings::Reveal(role);
		auto material = std::make_shared<Material>("Reveal test", Shader::unlit);
		material->Set("color", float4(color, 1));
		component->SetMaterial(material);
		return component;
	};
	auto* first = surface(-2, 4, float3::unitX, 2);
	auto* second = surface(-3, 4, float3::unitX, 2);
	auto* actor = surface(-4, .75f, float3::unitY, 1);
	auto* rear = surface(-5, 4, float3::unitZ, 2);
	Camera camera;
	camera.Configure({{"profile", 5}, {"projection", 1}, {"orthographicSize", 3}, {"pixelRows", 48},
		{"wallFade", .5f}, {"background", {0, 0, 0, 1}}});
	camera.frustum.front = -float3::unitZ;
	auto image = [&](bool both)
	{
		RenderScene scene;
		scene.AddMesh(first);
		if (both) scene.AddMesh(second);
		scene.AddMesh(actor);
		scene.AddMesh(rear);
		auto frame = RequireFrame();
		Graphics::BeginTarget(target);
		Renderer::DrawStack({&camera}, 96, 96, scene);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		int width, height;
		return Graphics::CaptureCamera(target, width, height);
	};
	auto single = image(false);
	if (image(true) != single) throw std::runtime_error("Stacked walls used different reveal thresholds");
	int green = 0, blue = 0;
	for (size_t i = 0; i < single.size(); i += 4)
	{
		if (single[i + 1] > 128) ++green;
		if (single[i + 2] > 128) ++blue;
		if (single[i] + single[i + 1] + single[i + 2] < 128)
			throw std::runtime_error("A wall behind the target was cut out");
	}
	if (green != 288 || !blue) throw std::runtime_error("Wall fade did not expose half of the 24 x 24 target");
	camera.options.post.outline = 1;
	camera.options.post.crease = 45;
	first->ink = 3;
	if (image(true) != single) throw std::runtime_error("Dithered wall holes generated ink");
	camera.options.post = {};
	first->ink = 0;
	camera.frustum.pos.x = .125f;
	auto panned = image(true);
	for (int y = 0; y < 96; ++y)
	{
		for (int x = 0; x < 94; ++x)
		{
			int offset = (y * 96 + x) * 4;
			if (panned.at(offset) != single.at(offset + 8)) throw std::runtime_error("Wall cutouts drifted with the camera");
		}
	}
	// Resolve at a half-logical-texel offset. The visible checker and the
	// selection pass must use the exact same crop and wall threshold.
	camera.frustum.pos.x = .0625f;
	auto shifted = image(true);
	camera.picking = std::make_shared<VisualPick>();
	Camera preview;
	preview.CopyView(camera);
	if (preview.picking) throw std::runtime_error("Preview consumed the live camera pick");
	auto select = [&](int channel, const std::string& expected, float2 scale)
	{
		std::string id;
		for (int y = 39; y < 54; ++y)
		{
			for (int x = 39; x < 54; ++x)
			{
				if (shifted.at((y * 96 + x) * 4 + channel) < 128) continue;
				float2 point(x * scale.x, y * scale.y);
				if (!camera.picking->RequestScreen(camera.Mapping(96, 96), point, scale))
					throw std::runtime_error("Rejected a scaled visual pick inside the camera");
				if (image(true) != shifted) throw std::runtime_error("Picking changed the camera image");
				Graphics::FinishFrames();
				if (!camera.picking->Poll(id) || id != expected || camera.picking->Poll(id))
					throw std::runtime_error("Polyx selection disagreed with the displayed pixel");
				return;
			}
		}
		throw std::runtime_error("Missing visual pick test color");
	};
	select(0, first->owner->uuid, float2(1, 1));
	select(1, actor->owner->uuid, float2(.5f, .5f));
	select(0, first->owner->uuid, float2(1.5f, 1.25f));
	camera.options.mask = 0;
	camera.picking->RequestScreen(camera.Mapping(96, 96), float2(45, 50));
	image(true);
	std::string miss;
	if (!camera.picking->Poll(miss) || !miss.empty()) throw std::runtime_error("Visual pick ignored camera mask");
	camera.options.mask = -1;
	camera.picking.reset();
	puts("PASS visual picking through display scaling, Polyx crop, wall cutouts, masks and preview isolation");
	camera.frustum.pos.x = 0;
	actor->owner->GetComponent<ComponentTransform>(TRANSFORM)->position.x = 1.5f;
	auto moved = image(true);
	if (moved == single || moved.at((48 * 96 + 48) * 4) < 128)
		throw std::runtime_error("Wall reveal failed to follow the character");
	camera.options.polyx.wallMask = 0;
	auto solid = image(true);
	if (solid == moved) throw std::runtime_error("Disabling the wall layers had no effect");
	camera.options.polyx.wallMask = -1;
	camera.options.polyx.revealMask = 0;
	if (image(true) != solid) throw std::runtime_error("Ignored targets still cut out walls");
	camera.options.polyx.revealMask = -1;
	camera.options.profile = RenderProfile::Standard;
	if (image(true) != solid) throw std::runtime_error("Wall fade leaked into a Standard portrait");
	puts("PASS two Polyx blockers, rear wall depth, moving reveal, camera pan, layer masks and Standard portrait");

	camera.options.profile = RenderProfile::Polyx;
	camera.options.polyx.wallFade = 0;
	first->owner->GetComponent<ComponentTransform>(TRANSFORM)->localScale = float3(1, 1, 1);
	camera.options.post.outline = 1;
	first->ink = 1;
	auto disabled = image(true);
	if (disabled != solid) throw std::runtime_error("Uninked surface acquired an outline");
	first->ink = 3;
	auto white = image(true);
	first->ink = 2;
	auto black = image(true);
	unsigned stroke = 0;
	for (size_t i = 0; i < disabled.size(); i += 4)
	{
		if (white[i + 1] < 128) continue;
		++stroke;
		if (white[i] < 250 || white[i + 2] < 250 || black[i] > 4 || black[i + 1] > 4 || black[i + 2] > 4)
			throw std::runtime_error("Ink style did not follow its owning surface");
	}
	if (stroke != (16 * 16 - 14 * 14) * 4) throw std::runtime_error("Incorrect logical pixel outline width");
	puts("PASS intact wall edges, one-logical-pixel outlines and renderer-specific white, black and disabled ink");
}

// Reference for the single-probe experiment without the production eye
// depth check. Only dynamic meshes get an ordinary draw in this version.
static void DrawRawDoorway(Camera& camera, const RenderScene& scene)
{
	const float2 size(96, 96);
	const float black[4] = {0, 0, 0, 1};
	camera.Fit(96, 96);
	Graphics::Viewport(0, 0, 96, 96, black, true);
	std::vector<size_t> visible;
	Renderer::Cull(camera, scene.items, visible);
	auto projection = TexelSplatting::Prepare(camera, camera, scene, scene, true);
	auto* shader = ShaderManager::Find(Shader::splat);
	if (!projection.atlas || !shader) throw std::runtime_error("Doorway probe unavailable");
	TexelSplatting::Reproject(projection, *shader, Renderer::DescribeView(camera, size, scene));
	std::erase_if(visible, [&](size_t index) { return TexelSplatting::Eligible(scene.items[index]); });
	Renderer::Draw(camera, size, scene, visible);
}

// A red doorway, blue rail and green wall expose newly visible surfaces. The
// extra eye raster is a test-only comparison. Its dimmer primaries identify the
// samples that win depth testing without changing the coverage geometry.
static void TestSplatDoorway(Graphics::Handle target)
{
	Meshe quad;
	quad.vertices = {
		{float3(-1, -1, 0), float3::unitZ, float2(0, 0)},
		{float3(1, -1, 0), float3::unitZ, float2(1, 0)},
		{float3(1, 1, 0), float3::unitZ, float2(1, 1)},
		{float3(-1, 1, 0), float3::unitZ, float2(0, 1)}};
	quad.indices = {0, 1, 2, 0, 2, 3};
	ResourceMesh mesh("test-doorway");
	mesh.meshRenderer = new MeshRenderer(std::move(quad));
	std::vector<std::unique_ptr<GameObject>> objects;
	RenderScene original, repaired;
	auto surface = [&](float3 position, float3 scale, float3 color)
	{
		for (bool eye : {false, true})
		{
			auto& object = objects.emplace_back(std::make_unique<GameObject>("Door surface"));
			auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
			transform->position = position;
			transform->localScale = scale;
			auto* component = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
			mesh.IncreaseRC();
			component->SetResourceMesh(&mesh);
			component->polyx.isStatic = !eye;
			auto material = std::make_shared<Material>("Door test", Shader::unlit);
			material->Set("color", float4(color * (eye ? .65f : 1.f), 1));
			component->SetMaterial(material);
			if (!eye) original.AddMesh(component);
			repaired.AddMesh(component);
		}
	};
	surface({0, 0, -6}, {3, 2.5f, 1}, float3::unitY);
	surface({.2f, 0, -3.4f}, {.035f, 2, 1}, float3::unitZ);
	surface({-2, 0, -2.2f}, {1.4f, 2, 1}, float3::unitX);
	surface({2, 0, -2.2f}, {1.4f, 2, 1}, float3::unitX);

	Camera grid, direct;
	grid.Configure({{"profile", 5}, {"projection", 0}, {"background", {0, 0, 0, 1}}});
	if (!TexelSplatting::Enabled(grid) || grid.Settings().at("texelSplatting") != true)
		throw std::runtime_error("Perspective Polyx did not default to texel splatting");
	struct Counts
	{
		int holes = 0, excess = 0, blocked = 0, leaked = 0, fallback = 0;
		std::vector<double> elapsed, gpu;
		int captures = 0;
	};
	Counts reference, low, raw, eye, biased, checked, measured;
	// For the instrumentation pass a dimmer duplicate precedes each original.
	// Equal-depth LESS rejects both where a valid projected sample already won.
	auto marked = repaired;
	for (size_t i = 0; i < marked.items.size(); i += 2)
		std::swap(marked.items[i], marked.items[i + 1]);
	auto draw = [&](Camera& camera, const RenderScene& scene, Counts& counts)
	{
		Graphics::BeginMeasurements();
		auto start = std::chrono::steady_clock::now();
		auto frame = RequireFrame();
		Graphics::BeginTarget(target);
		if (&counts == &raw || &counts == &eye || &counts == &biased) DrawRawDoorway(camera, scene);
		else Renderer::DrawStack({&camera}, 96, 96, scene);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		int width, height;
		auto pixels = Graphics::CaptureCamera(target, width, height);
		counts.elapsed.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		auto measurements = Graphics::EndMeasurements();
		const auto& gpu = measurements.milliseconds["graphics"];
		if (gpu.size() == 1) counts.gpu.push_back(gpu.front());
		if (TexelSplatting::State(camera) == TexelSplatting::Status::Captured) ++counts.captures;
		if (width != 96 || height != 96 || pixels.size() != 96 * 96 * 4)
			throw std::runtime_error("Doorway image missing");
		return pixels;
	};
	int covered = 0;
	for (int step = 0; step < 12; ++step)
	{
		float t = step / 11.f;
		grid.frustum.pos = float3(.39f * sinf(t * 5), 0, .125f - 2.6f * t);
		grid.LookAt(float3(-.25f * sinf(t * 6), 0, -5));
		direct.CopyView(grid);
		direct.options.polyx.texelSplatting = false;
		direct.options.polyx.pixelRows = 96;
		auto expected = draw(direct, original, reference);
		auto actual = draw(grid, original, raw);
		auto verified = draw(grid, original, checked);
		if (!TexelSplatting::Active(grid)) throw std::runtime_error("Doorway probe was not enabled");
		auto filled = draw(grid, repaired, eye);
		// Move comparison geometry along the original eye rays to let valid
		// splats win ties without changing the eye-raster coverage.
		auto offset = repaired;
		auto bias = float4x4::UniformScale(1.001f, grid.frustum.pos);
		for (auto& item : offset.items)
		{
			if (item.component->polyx.isStatic) continue;
			item.pose = (bias * item.pose.Transposed()).Transposed();
			item.bounds.TransformAsAABB(bias);
		}
		auto patched = draw(grid, offset, biased);
		auto instrumented = draw(grid, marked, measured);
		direct.options.polyx.pixelRows = 48;
		auto logical = direct.Mapping(96, 96);
		if (!logical.pixelated || logical.snap || logical.width != 48 || logical.height != 48 || logical.content.width != 96)
			throw std::runtime_error("Conventional perspective Polyx did not use an unsnapped 48-row grid");
		auto lowResolution = draw(direct, original, low);
		for (size_t i = 0; i < expected.size(); i += 4)
		{
			auto label = [&](const auto& pixels)
			{
				if (pixels[i] > 128) return 3;
				if (pixels[i + 2] > 128) return 2;
				if (pixels[i + 1] > 128) return 1;
				return 0;
			};
			int wanted = label(expected);
			if (wanted) ++covered;
			auto compare = [&](const auto& pixels, Counts& counts)
			{
				int found = label(pixels);
				if (!found && wanted) ++counts.holes;
				if (found && !wanted) ++counts.excess;
				if (wanted && found > wanted) ++counts.blocked;
				if (found && found < wanted) ++counts.leaked;
				if (found && pixels[i] < 225 && pixels[i + 1] < 225 && pixels[i + 2] < 225) ++counts.fallback;
			};
			compare(lowResolution, low);
			compare(actual, raw);
			compare(filled, eye);
			compare(patched, biased);
			compare(verified, checked);
			compare(instrumented, measured);
		}
	}
	auto median = [](std::vector<double>& values)
	{
		if (values.size() != 12) return -1.;
		std::ranges::sort(values);
		return .5 * (values[5] + values[6]);
	};
	printf("Polyx 12-view doorway, %d reference pixels, direct %.3f ms median including readback, %.3f ms GPU\n",
		covered, median(reference.elapsed), median(reference.gpu));
	auto report = [&](const char* mode, Counts& counts)
	{
		printf("  %s: %d uncovered, %d excess, %d false blockers, %d leaks, %d eye samples, "
			"%.3f ms median including readback, %.3f ms GPU, %d captures\n",
			mode, counts.holes, counts.excess, counts.blocked, counts.leaked, counts.fallback,
			median(counts.elapsed), median(counts.gpu), counts.captures);
	};
	report("48-row raster at the same output", low);
	report("Probe", raw);
	report("Probe plus eye", eye);
	report("Probe plus depth-biased eye", biased);
	checked.fallback = measured.fallback;
	report("Production probe with eye depth and raster repair", checked);
	if (checked.captures > raw.captures) throw std::runtime_error("Camera motion invalidated a static probe");
	if (checked.holes || checked.excess || checked.blocked || checked.leaked ||
		measured.holes || measured.excess || measured.blocked || measured.leaked)
		throw std::runtime_error("Production eye depth left a doorway coverage error");
	if (!measured.fallback || measured.fallback >= covered)
		throw std::runtime_error("Production doorway did not combine splats and raster repair");
	if (covered < 1000 || raw.holes >= covered || eye.holes > raw.holes)
		throw std::runtime_error("Invalid doorway coverage");
	TestWallFade(target, mesh);
}

static void TestPolyxMaterials(Graphics::Handle target, ResourceMesh* mesh)
{
	struct FixtureShader : ResourceShader
	{
		explicit FixtureShader(const char* source) : ResourceShader(LS_UUID::Generate())
		{
			auto compiled = ShaderCompiler::Compile(source, "PolyxMaterial.shader");
			SetShader(std::make_unique<Shader>(std::move(compiled), GetUUID()));
			ResourceProperties::Instance()->resources.emplace(GetUUID(), this);
		}
		~FixtureShader() override
		{
			ResourceProperties::Instance()->resources.erase(GetUUID());
		}
	};
	FixtureShader surface(R"(Shader "Test/ClippedSurface"
{
	Properties { color ("Tint", Color) = (1, 1, 1, 1) }
	HLSLPROGRAM
	#pragma surface Paint
	#include "Lightsteam.hlsl"
	float4 color;
	float4 Paint(SurfaceInput input, LightingContext context)
	{
		clip(input.positionWS.x);
		// The eye is at x = 0.25, but the snapped probe is at x = 0.
		if (_WorldSpaceCameraPos.x < 0.125) return float4(1, 0, 1, 1);
		return color;
	}
	ENDHLSL
}
)");
	// Deliberately omit a depth pragma. The eye pass must respect fragment coverage.
	FixtureShader animated(R"(Shader "Test/TimedExplicit"
{
	Properties { color ("Tint", Color) = (1, 1, 1, 1) }
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"
	float4 color;
	float4 vert(float3 position : POSITION, out float side : TEXCOORD0) : SV_Position
	{
		side = position.x;
		return ObjectToClipPos(position);
	}
	float4 frag(float side : TEXCOORD0, float4 pixel : SV_Position) : SV_Target
	{
		clip(side);
		if (_Time.y > 1.5) return float4((pixel.xy - LS_Raster.xy) / _ScreenParams.xy, 2, 1);
		return _Time.y > 0.5 ? color.bgra : color;
	}
	ENDHLSL
}
)");

	auto check = [&](const std::string& id)
	{
		GameObject original("Authored"), marker("Raster repair");
		auto attach = [&](GameObject& object, bool capture, float4 tint)
		{
			object.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -5);
			auto* renderer = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
			mesh->IncreaseRC();
			renderer->SetResourceMesh(mesh);
			renderer->polyx.isStatic = capture;
			renderer->SetMaterial(std::make_shared<Material>("Polyx test", id));
			renderer->properties.Set("color", tint);
			return renderer;
		};
		auto* authored = attach(original, true, float4(67 / 255.f, 133 / 255.f, 203 / 255.f, 1));
		auto* repair = attach(marker, false, float4(0, 1, 0, 1));
		Camera camera;
		camera.Configure({{"profile", 5}, {"background", {0, 0, 0, 1}}, {"pixelRows", 48},
			{"probeResolution", 128}, {"probeSpacing", 1.f}});
		camera.frustum.pos = float3(.25f, 0, 0);
		camera.frustum.front = -float3::unitZ;
		auto* shader = authored->GetSharedMaterial()->GetShader();
		if (!shader) throw std::runtime_error("Missing Polyx test shader " + id);
		const auto name = shader->Name();
		auto render = [&](bool splat, float time)
		{
			GameTime::PreviewTime preview(time);
			camera.options.polyx.texelSplatting = splat;
			RenderScene scene;
			scene.ambient = float3(1, 1, 1);
			// A green duplicate draws first at equal depth. Only a valid splat
			// can retain the original tint against the ordinary LESS repair draw.
			if (splat) scene.AddMesh(repair);
			scene.AddMesh(authored);
			auto frame = RequireFrame();
			Graphics::BeginTarget(target);
			Renderer::DrawStack({&camera}, 96, 96, scene);
			Graphics::EndTarget();
			Graphics::Present(frame, nullptr);
			if (TexelSplatting::Active(camera) != splat || (splat && TexelSplatting::Origin(camera).x != 0))
				throw std::runtime_error(name + " used the wrong Polyx path or probe origin");
			int width, height;
			const auto pixels = Graphics::CaptureCamera(target, width, height);
			if (width != 96 || height != 96) throw std::runtime_error("Missing Polyx material capture");
			auto expect = [&](int x, int r, int g, int b)
			{
				const auto i = (48 * 96 + x) * 4;
				if (std::abs(pixels.at(i) - r) > 1 || std::abs(pixels.at(i + 1) - g) > 1 || std::abs(pixels.at(i + 2) - b) > 1)
					throw std::runtime_error(name + (splat ? " splat" : " grid") + " changed the tint or cutout");
			};
			if (id != Shader::flat) expect(36, 0, 0, 0);
			if (time > 1.5f)
			{
				// A 16-texel face spans about eight view pixels per patch here.
				// A direct screen gradient or a sample taken per fragment changes
				// inside the patch. HDR blue stays bright after halving exposure.
				const auto first = (48 * 96 + 55) * 4;
				if (pixels.at(first) < 140 || pixels.at(first + 2) < 254)
					throw std::runtime_error("Texel splatting clipped HDR or sampled the wrong viewport");
				for (int x = 56; x <= 58; ++x)
				{
					if (pixels.at((48 * 96 + x) * 4) != pixels.at(first))
						throw std::runtime_error("Screen-space shader did not shade a single texel patch");
				}
				if (pixels.at((48 * 96 + 63) * 4) <= pixels.at(first))
					throw std::runtime_error("Neighboring splats lost the screen-space gradient");
			}
			else if (time > .5f) expect(60, 203, 133, 67);
			else expect(60, 67, 133, 203);
			return pixels;
		};
		render(false, 0);
		render(true, 0);

		// 0.125 world units per grid cell. The depth correction exceeds the
		// splat tolerance, so capturing the unsnapped mesh would show green.
		camera.Configure({{"projection", 1}, {"orthographicSize", 3}});
		for (auto* object : {&original, &marker})
			object->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(.04f, 0, -5.02f);
		authored->polyx.snap = PolyxMeshSettings::Snap::Self;
		const auto snapped = render(true, 0);
		camera.frustum.pos.x += .0625f;
		const auto smooth = render(true, 0);
		for (int x = 1; x < 95; ++x)
		{
			const int i = (48 * 96 + x) * 4;
			if (!std::equal(smooth.begin() + i, smooth.begin() + i + 4, snapped.begin() + i + 4))
				throw std::runtime_error(name + " failed a one-pixel pan with orthographic splats");
		}
		camera.options.polyx.smoothPan = false;
		if (render(true, 0) != snapped) throw std::runtime_error(name + " moved within a snapped camera cell");
		render(false, 0);
		camera.Configure({{"projection", 0}, {"smoothPan", true}});
		camera.frustum.pos.x = .25f;
		authored->polyx.snap = PolyxMeshSettings::Snap::Automatic;
		for (auto* object : {&original, &marker})
			object->GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -5);
		if (id == animated.GetUUID())
		{
			// Touch every atlas slot before changing only the shader's time.
			for (unsigned i = 1; i < Graphics::framesInFlight; ++i) render(true, 0);
			render(true, 1);
			if (TexelSplatting::State(camera) != TexelSplatting::Status::Captured)
				throw std::runtime_error("Time change reused an obsolete texel probe");
			camera.Configure({{"viewport", {.125f, .125f, .75f, .75f}}, {"probeResolution", 16}});
			render(true, 2);
			camera.Configure({{"exposure", -1}});
			render(true, 2);
		}
	};
	check(surface.GetUUID());
	check(animated.GetUUID());
	check(Shader::flat);
	puts("PASS snapped orthographic and perspective splats, smooth and stepped pan, eye-space tint, surface and explicit cutouts, time, HDR patches, viewport and Flat material");
}

// Compare against the same opaque triangle drawn at the same output resolution.
static void TestTexelSplatting(Graphics::Handle target, ResourceMesh* mesh)
{
	TestMotionGrid();
	TestPolyxStack(target, mesh);
	TestPolyxMaterials(target, mesh);
	GameObject object("Probe coverage");
	auto* component = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
	object.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, -5);
	mesh->IncreaseRC();
	component->SetResourceMesh(mesh);
	auto material = std::make_shared<Material>("Probe surface", Shader::unlit);
	material->Set("color", float4(1, 0, 0, 1));
	component->SetMaterial(material);
	RenderScene scene;
	scene.AddMesh(component);

	auto& item = scene.items.front();
	auto excluded = [&](const char* reason)
	{
		if (TexelSplatting::Eligible(item)) throw std::runtime_error(reason);
	};
	item.revealBlocker = true;
	excluded("A reveal blocker entered the static probe");
	item.revealBlocker = false;
	for (auto mode : {PolyxMeshSettings::Snap::Self, PolyxMeshSettings::Snap::Parent, PolyxMeshSettings::Snap::Root})
	{
		component->polyx.snap = mode;
		if (!TexelSplatting::Eligible(item)) throw std::runtime_error("A snap group excluded a static surface");
	}
	component->polyx.snap = PolyxMeshSettings::Snap::Off;
	component->profile = RenderProfile::Standard;
	if (!TexelSplatting::Eligible(item)) throw std::runtime_error("A shader profile override excluded an opaque model");
	component->profile = RenderProfile::Inherit;
	MaterialState blend;
	blend.blend = Graphics::BlendMode::Alpha;
	material->SetOverrides(blend);
	excluded("A blended surface entered the static probe");
	MaterialState noDepth;
	noDepth.depthWrite = false;
	material->SetOverrides(noDepth);
	excluded("A surface without depth writes entered the static probe");
	material->SetOverrides({});
	if (!TexelSplatting::Eligible(item)) throw std::runtime_error("Eligible static surface was excluded");

	Camera camera;
	camera.Configure({{"profile", 5}, {"background", {0, 0, 0, 1}}, {"texelSplatting", true}, {"probeResolution", 128}, {"probeSpacing", 1.f}});
	Camera direct;
	auto render = [&](bool splat)
	{
		auto frame = RequireFrame();
		direct.CopyView(camera);
		direct.options.polyx.texelSplatting = false;
		direct.options.polyx.pixelRows = 96;
		auto* selected = splat ? &camera : &direct;
		Graphics::BeginTarget(target);
		Renderer::DrawStack({selected}, 96, 96, scene);
		Graphics::EndTarget();
		Graphics::Present(frame, nullptr);
		if (TexelSplatting::Active(*selected) != (splat && component->polyx.isStatic))
			throw std::runtime_error("Texel splatting eligibility or probe depth sampling failed");
		int w = 0, h = 0;
		auto pixels = Graphics::CaptureCamera(target, w, h);
		if (w != 96 || h != 96 || pixels.size() != 96 * 96 * 4)
			throw std::runtime_error("Missing splat capture");
		return pixels;
	};

	int surfaces = 0, holes = 0, excess = 0;
	for (float x : {0.f, .2f, .499f, .501f, .6f})
	{
		camera.frustum.pos = float3(x, 0, 0);
		camera.LookAt(float3(x * .5f, 0, -5));
		auto reference = render(false);
		auto splatted = render(true);
		if (TexelSplatting::Origin(camera).x != (x < .55f ? 0.f : 1.f))
			throw std::runtime_error("Texel probe moved prematurely at a cell boundary");
		if (reference[(48 * 96 + 48) * 4] < 250 || splatted[(48 * 96 + 48) * 4] < 250)
			throw std::runtime_error("Missing center of the probe surface");
		for (size_t i = 0; i < reference.size(); i += 4)
		{
			bool expected = reference[i] > 128;
			bool found = splatted[i] > 128;
			if (expected) ++surfaces;
			if (expected && !found) ++holes;
			if (!expected && found) ++excess;
		}
	}
	if (!surfaces || holes || excess)
		throw std::runtime_error("Depth-repaired texel splat coverage differs from reference");

	for (unsigned frame = 0; frame <= Graphics::framesInFlight; ++frame) render(true);
	if (TexelSplatting::State(camera) != TexelSplatting::Status::Reused)
		throw std::runtime_error("Unchanged texel probe was not reused");

	material->Set("color", float4(0, 1, 0, 1));
	auto changed = render(true);
	if (TexelSplatting::State(camera) != TexelSplatting::Status::Captured || changed[(48 * 96 + 48) * 4 + 1] < 250)
		throw std::runtime_error("A changed material retained stale probe color");

	GameObject actor("Forward actor");
	auto* dynamic = static_cast<ComponentMeshRenderer*>(actor.CreateComponent(MESH_RENDERER));
	mesh->IncreaseRC();
	dynamic->SetResourceMesh(mesh);
	dynamic->polyx.isStatic = false;
	auto blue = std::make_shared<Material>("Moving surface", Shader::unlit);
	blue->Set("color", float4(0, 0, 1, 1));
	dynamic->SetMaterial(blue);
	for (float z : {-4.f, -6.f})
	{
		actor.GetComponent<ComponentTransform>(TRANSFORM)->position = float3(0, 0, z);
		scene.items.resize(1);
		scene.AddMesh(dynamic);
		auto image = render(true);
		if (image[(48 * 96 + 48) * 4 + (z > -5 ? 2 : 1)] < 250)
			throw std::runtime_error("Forward actor and splats disagree on depth");
	}

	scene.items.resize(1);
	component->polyx.isStatic = false;
	if (render(true) != render(false))
		throw std::runtime_error("Dynamic object changed under static texel splatting");
	component->polyx.isStatic = true;
	render(true);
	camera.Configure({{"profile", 0}});
	if (!camera.probe || TexelSplatting::State(camera) != TexelSplatting::Status::Disabled)
		throw std::runtime_error("A Standard camera reported a texel probe");
	component->polyx.isStatic = false;
	render(true);
	if (camera.probe) throw std::runtime_error("A Standard camera kept its texel probe");
	printf("PASS Polyx perspective splats, %d reference pixels, %d missing, %d excess, dynamic fallback\n",
		surfaces, holes, excess);
	TestSplatDoorway(target);
}
