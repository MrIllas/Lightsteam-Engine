#include "ComponentReflectionProbe.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "Renderer.h"
#include <algorithm>
#include <cmath>

ComponentReflectionProbe::ComponentReflectionProbe(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	type = REFLECTION_PROBE;
}

nlohmann::ordered_json ComponentReflectionProbe::SaveUnique(nlohmann::JsonData data)
{
	data.data["ReflectionProbe"] = {{"texture", texture}, {"extents", {extents.x, extents.y, extents.z}},
		{"fade", fade}, {"intensity", intensity}, {"priority", priority}};
	return data.data;
}

void ComponentReflectionProbe::Validate(const nlohmann::ordered_json& data)
{
	const auto& box = data.at("extents");
	if (!box.is_array() || box.size() != 3 || !data.at("texture").is_string() ||
		!data.at("priority").is_number_integer() || data.at("priority") < -100 || data.at("priority") > 100)
		throw std::runtime_error("Invalid reflection probe.");
	for (const auto& value : box)
	{
		if (!value.is_number() || !(value >= .001f && value <= 1e6f))
			throw std::runtime_error("Invalid reflection probe extents.");
	}
	for (auto key : {"intensity", "fade"})
	{
		const auto& value = data.at(key);
		if (!value.is_number() || !(value >= 0 && value <= 1e6f))
			throw std::runtime_error("Invalid reflection probe intensity or blend distance.");
	}
}

void ComponentReflectionProbe::LoadUnique(nlohmann::JsonData data)
{
	const auto& values = data.data.at("ReflectionProbe");
	Validate(values);
	texture = values.at("texture").get<std::string>();
	const auto& box = values.at("extents");
	extents = float3(box.at(0), box.at(1), box.at(2));
	fade = values.at("fade");
	intensity = values.at("intensity");
	priority = values.at("priority");
	image.reset();
}

void ComponentReflectionProbe::Prepare()
{
	center = owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix().Transposed().TranslatePart();
}

Graphics::TextureBinding ComponentReflectionProbe::Binding()
{
	if (!image || image->Id() != texture) image = std::make_unique<TextureLease>(texture);
	return image->Binding();
}

ReflectionSet::Pair ReflectionSet::Select(const RenderScene& scene, const float3& position)
{
	Pair best{};
	float scores[2] = {};
	for (auto* probe : scene.reflections)
	{
		const auto offset = (position - probe->center).Abs();
		const auto& box = probe->extents;
		const float distance = (std::max)({offset.x / box.x, offset.y / box.y, offset.z / box.z});
		// Prefer a volume containing the receiver. Nearby volumes still cover
		// triangles crossing the boundary. The shader tests the actual fragment.
		const float score = distance <= 1 ? 1000.f + probe->priority * 2.f - distance : -distance;
		for (int slot = 0; slot < 2; ++slot)
		{
			if (best[slot] && scores[slot] >= score) continue;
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

Graphics::ReflectionMaps ReflectionSet::Bind(const Pair& probes, Graphics::ViewData& view)
{
	Graphics::ReflectionMaps maps{};
	for (int i = 0; i < 2; ++i)
	{
		std::fill_n(view.probeCenter[i], 4, 0.f);
		std::fill_n(view.probeExtents[i], 4, 0.f);
		auto* probe = probes[i];
		if (!probe) continue;
		maps[i] = probe->Binding();
		if (!maps[i].texture) continue;
		memcpy(view.probeCenter[i], probe->center.ptr(), sizeof(float) * 3);
		memcpy(view.probeExtents[i], probe->extents.ptr(), sizeof(float) * 3);
		view.probeCenter[i][3] = probe->intensity;
		view.probeExtents[i][3] = probe->fade;
	}
	return maps;
}
