#define NOMINMAX
#include "LiveReflections.h"
#include "ComponentReflectionProbe.h"
#include "GraphicsDepth.h"
#include "Renderer.h"
#include "SceneLighting.h"
#include <algorithm>
#include <cmath>

ProbeCycle::~ProbeCycle()
{
	Graphics::Destroy(ready);
	Graphics::Destroy(staging);
}

PlanarCapture::~PlanarCapture()
{
	Graphics::Destroy(image);
}

namespace
{
	using Probe = ComponentReflectionProbe;

	// Cameras and components own their captures. Weak references let the frame
	// boundary release allocations even if an entire parent hierarchy was disabled.
	std::vector<std::weak_ptr<ProbeCycle>> cubes;
	std::vector<std::weak_ptr<PlanarCapture>> planes;

	bool Allocate(Graphics::Handle& target, int width, int height)
	{
		if (target) return true;
		// Lack of a filterable HDR attachment leaves the authored probe available.
		try
		{
			target = Graphics::CreateRadianceTarget(width, height);
		}
		catch (const std::runtime_error&)
		{
			return false;
		}
		return target != 0;
	}

	void Capture(Camera& camera, const RenderScene& scene, Graphics::Handle target, int size, int face)
	{
		camera.position = camera.frustum.pos;
		camera.options.profile = RenderProfile::Standard;
		camera.options.overrideQuality = true;
		camera.options.debugView = 0;
		camera.options.standardQuality = {};
		camera.options.standardQuality.shadowResolution = 256;
		camera.captureReflection = true;
		camera.preExposure = Camera::captureScale;
		std::vector<size_t> visible;
		Renderer::Cull(camera, scene.items, visible);
		Graphics::BeginReflection(target, face > 0);
		try
		{
			const float clear[] = {0, 0, 0, 1};
			int x = face < 0 ? 0 : (face % 3) * size;
			int y = face < 0 ? 0 : (1 - face / 3) * size;
			Graphics::Viewport(x, y, size, size, clear, true);
			Renderer::DrawSky(camera);
			Renderer::Draw(camera, float2(float(size), float(size)), scene, visible, true, false);
		}
		catch (...)
		{
			Graphics::EndReflection();
			throw;
		}
		Graphics::EndReflection();
	}

	void UpdateFace(const RenderScene& scene, Probe& probe, uint64_t frame)
	{
		Graphics::GpuTimer timer("probe");
		auto& state = *probe.cycle;
		state.last = frame;
		if (state.face == 0) state.center = probe.center;
		if (!Allocate(state.staging, state.size * 3, state.size * 2)) return;
		Camera camera;
		// A shared cube must never inherit an editor diagnostic or a portrait mask.
		SceneLighting::Resolve(camera, scene);
		auto& lens = camera.frustum;
		lens.type = PerspectiveFrustum;
		lens.pos = state.center;
		const float3 axes[] = {float3::unitX, -float3::unitX, float3::unitY,
			-float3::unitY, float3::unitZ, -float3::unitZ};
		lens.front = axes[state.face];
		lens.up = std::abs(lens.front.y) > .5f ? float3::unitZ : float3::unitY;
		lens.horizontalFov = lens.verticalFov = 1.570796327f;
		lens.nearPlaneDistance = .03f;
		lens.farPlaneDistance = std::max(500.f, probe.extents.Length());
		Capture(camera, scene, state.staging, state.size, state.face);
		if (++state.face == 6)
		{
			std::swap(state.ready, state.staging);
			state.readyCenter = state.center;
			state.face = 0;
		}
	}

	void UpdatePlane(Camera& eye, const RenderScene& scene, const Probe& probe)
	{
		Graphics::GpuTimer timer("planar");
		if (!eye.planar || eye.planar->size != probe.captureSize)
		{
			eye.planar = std::make_shared<PlanarCapture>();
			planes.push_back(eye.planar);
			eye.planar->size = probe.captureSize;
		}
		auto& state = *eye.planar;
		state.probe = nullptr;
		state.used = Graphics::FrameCount() + 1;
		if (!Allocate(state.image, state.size, state.size)) return;
		Camera camera;
		camera.CopyView(eye);
		auto& lens = camera.frustum;
		auto n = probe.normal;
		if ((lens.pos - probe.center).Dot(n) < 0) n = -n;
		lens.pos -= n * (2 * (lens.pos - probe.center).Dot(n));
		lens.front -= n * (2 * lens.front.Dot(n));
		lens.up -= n * (2 * lens.up.Dot(n));
		camera.capturePlane = float4(n, -n.Dot(probe.center) - .002f);
		Capture(camera, scene, state.image, state.size, -1);
		auto view = Renderer::DescribeView(camera, float2(float(state.size), float(state.size)), {});
		memcpy(state.projection, view.viewProjection, sizeof state.projection);
		state.probe = &probe;
	}
}

void LiveReflections::Update(Camera& camera, const RenderScene& scene)
{
	// A panorama is shared by all eyes. Render at most one face across the scene
	// each frame and swap only complete sets. The nearest priority mirror is view dependent.
	const auto frame = Graphics::FrameCount() + 1;
	Probe* candidate = nullptr;
	Probe* mirror = nullptr;
	bool updated = false;
	for (auto* probe : scene.reflections)
	{
		if (probe->capture == Probe::Capture::Baked) continue;
		if (probe->capture == Probe::Capture::Realtime)
		{
			auto& cycle = probe->cycle;
			if (cycle && cycle->last == frame) updated = true;
			if (!cycle || cycle->size != probe->captureSize)
			{
				cycle = std::make_shared<ProbeCycle>();
				cycle->size = probe->captureSize;
				cubes.push_back(cycle);
			}
			cycle->used = frame;
			if (cycle->last && frame < cycle->last + probe->refreshFrames) continue;
			if (!candidate || cycle->last < candidate->cycle->last) candidate = probe;
			continue;
		}
		AABB volume(probe->center - probe->extents, probe->center + probe->extents);
		if (!camera.ContainsBBox(volume)) continue;
		if (!mirror || probe->priority > mirror->priority || (probe->priority == mirror->priority &&
			probe->center.DistanceSq(camera.frustum.pos) < mirror->center.DistanceSq(camera.frustum.pos)))
			mirror = probe;
	}
	if (!updated && candidate) UpdateFace(scene, *candidate, frame);
	if (mirror) UpdatePlane(camera, scene, *mirror);
	else camera.planar.reset();
}

void LiveReflections::RetireInactive()
{
	const auto frame = Graphics::FrameCount() + 1;
	auto inactive = [frame](auto& reference)
	{
		auto state = reference.lock();
		if (!state) return true;
		if (state->used + Graphics::framesInFlight >= frame) return false;
		if constexpr (requires { state->ready; })
		{
			Graphics::Destroy(std::exchange(state->ready, 0));
			Graphics::Destroy(std::exchange(state->staging, 0));
		}
		else Graphics::Destroy(std::exchange(state->image, 0));
		state->size = 0;
		return true;
	};
	std::erase_if(cubes, inactive);
	std::erase_if(planes, inactive);
}
