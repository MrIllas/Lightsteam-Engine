#include "ComponentReflectionProbe.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "Renderer.h"
#include "LiveReflections.h"
#include <algorithm>
#include <cmath>

ComponentReflectionProbe::ComponentReflectionProbe(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	type = REFLECTION_PROBE;
}

nlohmann::ordered_json ComponentReflectionProbe::SaveUnique(nlohmann::JsonData data)
{
	data.data["ReflectionProbe"] = {{"texture", texture}, {"extents", {extents.x, extents.y, extents.z}}, {"fade", fade},
		{"intensity", intensity}, {"priority", priority}, {"captureMode", int(capture)}, {"captureSize", captureSize},
		{"refreshFrames", refreshFrames}, {"planeTolerance", planeTolerance}};
	return data.data;
}

void ComponentReflectionProbe::Validate(const nlohmann::ordered_json& data)
{
	for (const char* key : {"captureMode", "captureSize", "refreshFrames"})
		if (data.contains(key) && (!data[key].is_number_integer() || data[key] < 0 || data[key] > 1024))
			throw std::runtime_error("Invalid reflection capture setting.");
	const int size = data.value("captureSize", 128);
	const float tolerance = data.value("planeTolerance", .08f);
	if (data.value("captureMode", 0) > 2 || data.value("refreshFrames", 1) < 1 || size < 64 || size > 1024 || (size & (size - 1)) ||
		!(tolerance >= .001f && tolerance <= 10))
		throw std::runtime_error("Invalid reflection capture mode, size, interval or plane tolerance.");
	const nlohmann::ordered_json& box = data.at("extents");
	if (!box.is_array() || box.size() != 3 || !data.at("texture").is_string() || !data.at("priority").is_number_integer() ||
		data.at("priority") < -100 || data.at("priority") > 100)
		throw std::runtime_error("Invalid reflection probe.");
	for (const nlohmann::ordered_json& value : box)
	{
		if (!value.is_number() || !(value >= .001f && value <= 1e6f))
			throw std::runtime_error("Invalid reflection probe extents.");
	}
	for (const char* key : {"intensity", "fade"})
	{
		const nlohmann::ordered_json& value = data.at(key);
		if (!value.is_number() || !(value >= 0 && value <= 1e6f))
			throw std::runtime_error("Invalid reflection probe intensity or blend distance.");
	}
}

void ComponentReflectionProbe::LoadUnique(nlohmann::JsonData data)
{
	const nlohmann::ordered_json& values = data.data.at("ReflectionProbe");
	Validate(values);
	texture = values.at("texture").get<std::string>();
	const nlohmann::ordered_json& box = values.at("extents");
	extents = float3(box.at(0), box.at(1), box.at(2));
	fade = values.at("fade");
	intensity = values.at("intensity");
	priority = values.at("priority");
	capture = Capture(values.value("captureMode", 0));
	captureSize = values.value("captureSize", 128);
	refreshFrames = values.value("refreshFrames", 1);
	planeTolerance = values.value("planeTolerance", .08f);
	cycle.reset();
	image.reset();
}

void ComponentReflectionProbe::Prepare()
{
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	center = transform->GetWorldMatrix().Transposed().TranslatePart();
	if (capture == Capture::Planar)
		normal = transform->GetWorldRotation().Transform(float3::unitY);
	if (capture != Capture::Realtime)
		cycle.reset();
}

Graphics::TextureBinding ComponentReflectionProbe::Binding()
{
	if (!image || image->Id() != texture)
		image = std::make_unique<TextureLease>(texture);
	return image->Binding();
}

ReflectionSet::Pair ReflectionSet::Select(
	const RenderScene& scene, const float3& position, const PlanarCapture* planar, bool live, const float3* halfSize)
{
	Pair best{};
	float scores[2] = {};
	for (ComponentReflectionProbe* probe : scene.reflections)
	{
		const bool mirror = live && planar && planar->probe == probe && planar->image;
		const bool captured = live && probe->cycle && probe->cycle->ready;
		if (!mirror && !captured && probe->texture.empty())
			continue;
		const float3 offset = (position - probe->center).Abs();
		const float3& box = probe->extents;
		const float distance = (std::max)({offset.x / box.x, offset.y / box.y, offset.z / box.z});
		// Prefer a volume containing the receiver. Nearby volumes still cover
		// triangles crossing the boundary. The shader tests the actual fragment.
		float score = distance <= 1 ? 1000.f + probe->priority * 2.f - distance : -distance;
		if (halfSize)
		{
			const float3 penetration = box + *halfSize - offset;
			if (penetration.MinElement() < 0)
				continue;
			const float3& normal = probe->normal;
			const float separation = fabsf((position - probe->center).Dot(normal));
			const bool onPlane = separation <= normal.Abs().Dot(*halfSize) + probe->planeTolerance;
			if (mirror && onPlane)
				score = 1e9f;
			else if (mirror && !captured && probe->texture.empty())
				continue;
			else
			{
				// Rank the covered fraction even when the mesh center is outside the volume.
				float coverage = 1;
				for (int axis = 0; axis < 3; ++axis)
				{
					const float span = (*halfSize)[axis] * 2;
					if (span > .001f)
						coverage *= (std::min)({span, 2 * box[axis], penetration[axis]}) / span;
				}
				score = 1000.f + probe->priority * 2.f + coverage - (std::min)(distance, 10.f) * .01f;
			}
		}
		for (int slot = 0; slot < 2; ++slot)
		{
			if (best[slot] && scores[slot] >= score)
				continue;
			if (slot == 0)
			{
				best[1] = best[0];
				scores[1] = scores[0];
			}
			best[slot] = probe;
			scores[slot] = score;
			break;
		}
	}
	return best;
}

Graphics::ReflectionMaps ReflectionSet::Bind(const Pair& probes, Graphics::ViewData& view, const PlanarCapture* planar, bool live)
{
	Graphics::ReflectionMaps maps{};
	for (int i = 0; i < 2; ++i)
	{
		std::fill_n(view.probeCenter[i], 4, 0.f);
		std::fill_n(view.probeExtents[i], 4, 0.f);
		std::fill_n(view.probePlane[i], 4, 0.f);
		ComponentReflectionProbe* probe = probes[i];
		if (!probe)
			continue;
		float scale = 1;
		if (live && planar && planar->probe == probe && planar->image)
		{
			scale = Camera::captureScale;
			maps[i] = {planar->image, true};
			memcpy(view.probeProjection[i], planar->projection, sizeof planar->projection);
			memcpy(view.probePlane[i], probe->normal.ptr(), sizeof(float) * 3);
			view.probePlane[i][3] = probe->planeTolerance;
		}
		else if (live && probe->cycle && probe->cycle->ready)
		{
			scale = Camera::captureScale;
			maps[i] = {probe->cycle->ready, true};
			view.probePlane[i][3] = -1;
		}
		else if (!probe->texture.empty())
			maps[i] = probe->Binding();
		if (!maps[i].texture)
			continue;
		const float3& origin = view.probePlane[i][3] < 0 ? probe->cycle->readyCenter : probe->center;
		memcpy(view.probeCenter[i], origin.ptr(), sizeof(float) * 3);
		memcpy(view.probeExtents[i], probe->extents.ptr(), sizeof(float) * 3);
		view.probeCenter[i][3] = probe->intensity / scale;
		view.probeExtents[i][3] = probe->fade;
	}
	return maps;
}
