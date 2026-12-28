#include "PolyxPipeline.h"
#include "PolyxGrid.h"
#include "TexelSplatting.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ComponentAnimator.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GameTime.h"

#include <algorithm>
#include <unordered_map>

namespace
{
	using Reveal = PolyxMeshSettings::Reveal;

	// A held bone can have a rigid accessory and an arbitrary subtree below it.
	// Use a render-only transform for that subtree, without writing the attachment.
	float4x4 AttachmentDelta(GameObject* object, int rate)
	{
		for (auto* child = object; child && child->parent; child = child->parent)
		{
			auto* animator = child->parent->GetComponent<ComponentAnimator>(ANIMATOR);
			if (!animator || !animator->active || !animator->rig || !animator->settings.contains("attachments")) continue;
			const auto& bindings = animator->settings.at("attachments");
			if (!bindings.contains(child->name)) continue;
			int bone = animator->rig->Index(bindings.at(child->name));
			auto* transform = child->parent->GetComponent<ComponentTransform>(TRANSFORM);
			if (!transform || size_t(bone) >= animator->matrices.size()) continue;
			const auto& pose = animator->HeldPose(rate);
			if (size_t(bone) >= pose.matrices.size()) continue;
			auto root = transform->GetWorldMatrix().Transposed();
			auto inverse = root * animator->matrices[bone];
			if (inverse.Inverse(1e-9f)) return root * pose.matrices[bone] * inverse;
		}
		return float4x4::identity;
	}

	using Groups = std::unordered_map<GameObject*, float4x4>;

	Groups SnapGroups(const RenderScene& scene, const CameraMapping& view)
	{
		using Snap = PolyxMeshSettings::Snap;
		Groups groups;
		if (!view.snap) return groups;
		for (const auto& item : scene.items)
		{
			auto* renderer = item.component;
			const auto& settings = renderer->polyx;
			auto* pivot = renderer->owner;
			if (!pivot || settings.snap == Snap::Off) continue;
			// A skinned mesh belongs to its whole rig, including rigid accessories.
			if ((settings.snap == Snap::Parent || renderer->skinIndex >= 0) && pivot->parent) pivot = pivot->parent;
			if (settings.snap == Snap::Root)
			{
				while (pivot->parent && pivot->parent->parent) pivot = pivot->parent;
			}
			if (groups.contains(pivot)) continue;
			auto* transform = pivot->GetComponent<ComponentTransform>(TRANSFORM);
			if (!transform) continue;
			auto world = transform->GetWorldMatrix().Transposed();
			if (pivot == renderer->owner) world = item.pose.Transposed();
			else if (auto* object = renderer->owner->GetComponent<ComponentTransform>(TRANSFORM))
			{
				// An isolated capture can supply a simulated model pose. Carry its
				// rigid displacement to the pivot without editing authored transforms.
				auto actual = object->GetWorldMatrix();
				if (!actual.Equals(item.pose, 1e-6f))
				{
					auto inverse = actual.Transposed();
					if (inverse.Inverse(1e-9f)) world = item.pose.Transposed() * inverse * world;
				}
			}
			auto point = world.TranslatePart();
			auto delta = float4x4::identity;
			if (settings.yaw > 0)
			{
				auto direction = world.TransformDir(float3::unitZ);
				float yaw = atan2f(direction.x, direction.z);
				float step = math::DegToRad(settings.yaw);
				delta = float4x4::RotateY(floorf(yaw / step + .5f) * step - yaw, point);
			}
			delta.SetTranslatePart(delta.TranslatePart() + PolyxGrid::SnapOffset(view, point));
			groups.emplace(pivot, delta);
		}
		return groups;
	}

	void Pose(RenderScene& scene, const Groups& groups, int rate)
	{
		for (auto& item : scene.items)
		{
			auto* object = item.component->owner;
			auto delta = rate ? AttachmentDelta(object, rate) : float4x4::identity;
			for (auto* node = object; node; node = node->parent)
			{
				auto group = groups.find(node);
				if (group == groups.end()) continue;
				delta = group->second * delta;
				break;
			}
			auto world = delta * item.pose.Transposed();
			item.pose = world.Transposed();
			if (rate) item.visualPose = item.component->HeldPose(rate, item.bounds);
			item.bounds = MathGeoLibUtilities::AffineBounds(item.bounds, item.visualPose ? world : delta);
		}
	}

	void MarkBlockers(RenderScene& scene, int walls)
	{
		for (auto& item : scene.items)
		{
			auto* object = item.component->owner;
			if (item.component->polyx.reveal != Reveal::Blocker || !object) continue;
			item.revealBlocker = (uint32_t(walls) & (1u << object->layer)) != 0;
		}
	}
}

int PolyxPipeline::Samples(const CameraOptions&) const
{
	return 1;
}

void PolyxPipeline::MapView(const Camera& camera, CameraMapping& view) const
{
	PolyxGrid::Fit(camera, view);
}

bool PolyxPipeline::PrepareScene(const Camera& camera, const CameraMapping& view, const RenderScene& scene, RenderScene& adjusted) const
{
	const auto& settings = camera.options.polyx;
	const int rate = GameTime::IsStopped() ? 0 : settings.poseRate;
	const bool reveal = CutsHoles(camera.options);
	const auto groups = SnapGroups(scene, view);
	if (groups.empty() && !rate && !reveal) return false;
	adjusted = scene;
	if (!groups.empty() || rate) Pose(adjusted, groups, rate);
	if (reveal) MarkBlockers(adjusted, settings.wallMask);
	return true;
}

// The six probe faces see static meshes outside the lens.
void PolyxPipeline::AddSources(const Camera& raster, const RenderScene& scene, std::vector<size_t>& visible) const
{
	if (!TexelSplatting::Enabled(raster)) return;
	std::vector<bool> included(scene.items.size());
	for (auto index : visible)
	{
		included[index] = true;
	}
	for (size_t i = 0; i < scene.items.size(); ++i)
	{
		const auto& item = scene.items[i];
		auto* object = item.component->owner;
		if (object && !(uint32_t(raster.options.mask) & (1u << object->layer))) continue;
		if (!included[i] && TexelSplatting::Eligible(item)) visible.push_back(i);
	}
}

// Protect each projected target around its center. Fragments must be closer than
// the front of the target bounds, so surfaces behind it are never cut out.
void PolyxPipeline::DescribeView(Graphics::ViewData& data, const Camera& camera, const RenderScene& scene,
	const float4x4& viewProjection, float2 size) const
{
	if (!CutsHoles(camera.options)) return;
	const auto& settings = camera.options.polyx;
	const auto& f = camera.frustum;
	if (f.type == OrthographicFrustum)
	{
		float pixel = f.orthographicHeight / size.y;
		data.revealControl[2] = fmodf(roundf(f.pos.Dot(f.WorldRight()) / pixel) - floorf(size.x * .5f), 4);
		data.revealControl[3] = fmodf(roundf(f.pos.Dot(f.up) / pixel) - floorf(size.y * .5f), 4);
	}
	const auto mask = uint32_t(camera.options.mask & settings.revealMask);
	int count = 0;
	for (const auto& item : scene.items)
	{
		auto* object = item.component->owner;
		if (item.component->polyx.reveal != Reveal::Target || !object || !(mask & (1u << object->layer))) continue;
		auto center = viewProjection.Transform(float4(item.bounds.CenterPoint(), 1));
		if (center.w <= 0 || center.z <= 0 || center.z > center.w) continue;
		float x = (.5f + .5f * center.x / center.w) * size.x;
		float y = (.5f + .5f * center.y / center.w) * size.y;
		float front = center.z / center.w;
		float radius = 1;
		for (int i = 0; i < 8; ++i)
		{
			auto corner = viewProjection.Transform(float4(item.bounds.CornerPoint(i), 1));
			if (corner.w <= 0 || corner.z <= 0)
			{
				front = 0;
				break;
			}
			front = (std::min)(front, corner.z / corner.w);
			float dx = (.5f + .5f * corner.x / corner.w) * size.x - x;
			float dy = (.5f + .5f * corner.y / corner.w) * size.y - y;
			radius = (std::max)(radius, sqrtf(dx * dx + dy * dy));
		}
		if (front <= 0 || x + radius < 0 || y + radius < 0 || x - radius >= size.x || y - radius >= size.y) continue;
		auto& target = data.reveal[count++];
		target[0] = x;
		target[1] = y;
		target[2] = front;
		target[3] = radius * radius;
		if (count == std::size(data.reveal)) break;
	}
	data.revealControl[0] = float(count);
	data.revealControl[1] = settings.wallFade;
}

void PolyxPipeline::Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& scene,
	const std::vector<size_t>& visible, bool depth) const
{
	TexelSplatting::Draw(owner, raster, size, scene, visible, depth);
	Renderer::Draw(raster, size, scene, visible, depth);
}

bool PolyxPipeline::CutsHoles(const CameraOptions& options) const
{
	return options.polyx.wallFade > 0;
}

void PolyxPipeline::PreparePost(const CameraMapping& view, PostSettings& post) const
{
	if (post.dither > 0) post.ditherOffset = PolyxGrid::DitherOffset(view);
}
