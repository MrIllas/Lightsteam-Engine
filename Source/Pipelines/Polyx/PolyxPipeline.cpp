#include "PolyxPipeline.h"
#include "PolyxGrid.h"
#include "TexelSplatting.h"
#include "../../Tools/MathGeoLibUtilities.h"
#include "../../ComponentAnimator.h"
#include "../../ComponentMeshRenderer.h"
#include "../../ComponentTransform.h"
#include "../../GameObject.h"
#include "../../GameTime.h"
#include "../../PostEffects.h"

#include <algorithm>
#include <unordered_map>

namespace
{
	using Reveal = PolyxMeshSettings::Reveal;

	// A held bone can have a rigid accessory and an arbitrary subtree below it.
	// Use a render-only transform for that subtree, without writing the attachment.
	float4x4 AttachmentDelta(GameObject* object, int rate)
	{
		for (GameObject* child = object; child && child->parent; child = child->parent)
		{
			ComponentAnimator* animator = child->parent->GetComponent<ComponentAnimator>(ANIMATOR);
			if (!animator || !animator->active || !animator->rig || !animator->settings.contains("attachments"))
				continue;
			const nlohmann::ordered_json& bindings = animator->settings.at("attachments");
			if (!bindings.contains(child->name))
				continue;
			int bone = animator->rig->Index(bindings.at(child->name));
			ComponentTransform* transform = child->parent->GetComponent<ComponentTransform>(TRANSFORM);
			if (!transform || size_t(bone) >= animator->matrices.size())
				continue;
			const ComponentAnimator::VisualPose& pose = animator->HeldPose(rate);
			if (size_t(bone) >= pose.matrices.size())
				continue;
			float4x4 root = transform->GetWorldMatrix().Transposed();
			float4x4 inverse = root * animator->matrices[bone];
			if (inverse.Inverse(1e-9f))
				return root * pose.matrices[bone] * inverse;
		}
		return float4x4::identity;
	}

	// Animation keeps its live pose while the game is stopped.
	int HeldRate(const Camera& camera)
	{
		if (GameTime::IsStopped())
			return 0;
		return camera.options.polyx.poseRate;
	}

	using Snap = PolyxMeshSettings::Snap;
	using Groups = std::unordered_map<GameObject*, float4x4>;

	// Automatic snapping without yaw steps finds its pivot for each object instead.
	bool HasSnapGroup(const PolyxMeshSettings& settings)
	{
		return settings.snap != Snap::Automatic || settings.yaw != 0;
	}

	GameObject* Pivot(GameObject* object, Snap mode, bool skin)
	{
		if (!object || mode == Snap::Off)
			return nullptr;
		if (mode == Snap::Root)
		{
			while (object->parent && object->parent->parent)
				object = object->parent;
			return object;
		}
		if ((mode == Snap::Parent || skin) && object->parent)
			return object->parent;
		if (mode == Snap::Automatic)
		{
			// A scripted child may move independently of a physics body. A rig
			// still owns its attachments, even if an accessory has a script.
			for (GameObject* node = object; node; node = node->parent)
			{
				if (node->GetComponent(ANIMATOR))
					return node;
				if (node->GetComponent(RIGIDBODY) || node->GetComponent(CHARACTER_CONTROLLER))
					return object->GetComponent(SCRIPT) ? object : node;
			}
		}
		return object;
	}

	float4x4 PivotWorld(GameObject* pivot, GameObject* owner, const float4x4& world)
	{
		if (pivot == owner)
			return world;
		ComponentTransform* transform = pivot->GetComponent<ComponentTransform>(TRANSFORM);
		ComponentTransform* source = owner->GetComponent<ComponentTransform>(TRANSFORM);
		if (!transform || !source)
			return world;
		float4x4 parent = transform->GetWorldMatrix().Transposed();
		// Isolated captures can supply a simulated model pose.
		float4x4 actual = source->GetWorldMatrix().Transposed();
		if (!actual.Equals(world, 1e-6f) && actual.Inverse(1e-9f))
			parent = world * actual * parent;
		return parent;
	}

	float4x4 GroupDelta(const CameraMapping& view, GameObject* pivot, const float4x4& world, float yawStep, int rate)
	{
		float4x4 delta = float4x4::identity;
		if (yawStep > 0)
		{
			float3 direction = world.TransformDir(float3::unitZ);
			float yaw = atan2f(direction.x, direction.z);
			float step = math::DegToRad(yawStep);
			delta = float4x4::RotateY(floorf(yaw / step + .5f) * step - yaw, world.TranslatePart());
		}

		// In-place clips can move a whole character in the skeleton while the
		// GameObject stands still. Move the entire visual rig by one correction.
		float3 point = world.TranslatePart();
		ComponentAnimator* animator = pivot->GetComponent<ComponentAnimator>(ANIMATOR);
		if (animator && animator->active && animator->rig && animator->settings.at("rootMotion") == "InPlace")
		{
			int root = animator->rig->Index(animator->settings.at("root"));
			const std::vector<float4x4>& matrices = rate ? animator->HeldPose(rate).matrices : animator->matrices;
			if (size_t(root) < matrices.size())
				point = delta.TransformPos(world.TransformPos(matrices[root].TranslatePart()));
		}
		delta.SetTranslatePart(delta.TranslatePart() + PolyxGrid::MotionOffset(view, point));
		return delta;
	}

	Groups SnapGroups(const RenderScene& scene, const CameraMapping& view, int rate)
	{
		Groups groups;
		for (const RenderItem& item : scene.items)
		{
			ComponentMeshRenderer* renderer = item.component;
			const PolyxMeshSettings& settings = renderer->polyx;
			if (!HasSnapGroup(settings))
				continue;
			GameObject* pivot = Pivot(renderer->owner, settings.snap, renderer->skinIndex >= 0);
			if (!pivot || groups.contains(pivot))
				continue;
			float4x4 world = PivotWorld(pivot, renderer->owner, item.pose.Transposed());
			groups.emplace(pivot, GroupDelta(view, pivot, world, settings.yaw, rate));
		}
		return groups;
	}

	float4x4 MotionDelta(const CameraMapping& view, const Groups& groups, GameObject* object, const float4x4& world, int rate)
	{
		float4x4 delta = rate ? AttachmentDelta(object, rate) : float4x4::identity;
		if (!view.snapMotion)
			return delta;
		if (!object)
			return float4x4::Translate(PolyxGrid::MotionOffset(view, world.TranslatePart()));
		ComponentMeshRenderer* renderer = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (renderer && renderer->polyx.snap == Snap::Off)
			return delta;
		if (!groups.empty())
		{
			for (GameObject* node = object; node; node = node->parent)
			{
				std::unordered_map<GameObject*, float4x4>::const_iterator group = groups.find(node);
				if (group != groups.end())
					return group->second * delta;
			}
		}
		GameObject* pivot = Pivot(object, Snap::Automatic, renderer && renderer->skinIndex >= 0);
		float4x4 basis = PivotWorld(pivot, object, world);
		return GroupDelta(view, pivot, basis, 0, rate) * delta;
	}

	void Pose(RenderScene& scene, const CameraMapping& view, const Groups& groups, int rate)
	{
		for (RenderItem& item : scene.items)
		{
			float4x4 world = item.pose.Transposed();
			const float4x4 delta = MotionDelta(view, groups, item.component->owner, world, rate);
			world = delta * world;
			item.pose = world.Transposed();
			if (rate)
				item.visualPose = item.component->HeldPose(rate, item.bounds);
			if (item.visualPose)
				item.bounds = item.PaddedBounds(item.bounds);
			item.bounds = MathGeoLibUtilities::AffineBounds(item.bounds, item.visualPose ? world : delta);
		}
		for (size_t i = 0; i < scene.lights.size(); ++i)
		{
			Graphics::LightData& light = scene.lights[i];
			if (light.position[3] == 0)
				continue;
			GameObject* object = i < scene.lightOwners.size() ? scene.lightOwners[i] : nullptr;
			float3 point(light.position[0], light.position[1], light.position[2]);
			float4x4 world = float4x4::Translate(point);
			if (object)
			{
				ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
				world = transform->GetWorldMatrix().Transposed();
				world.SetTranslatePart(point);
			}
			const float4x4 delta = MotionDelta(view, groups, object, world, rate);
			float3 position = delta.TransformPos(point);
			float3 direction = delta.TransformDir(float3(light.direction[0], light.direction[1], light.direction[2]));
			if (direction.LengthSq() > 0)
				direction.Normalize();
			std::copy_n(position.ptr(), 3, light.position);
			std::copy_n(direction.ptr(), 3, light.direction);
		}
	}

	void MarkBlockers(RenderScene& scene, int walls)
	{
		for (RenderItem& item : scene.items)
		{
			GameObject* object = item.component->owner;
			if (item.component->polyx.reveal != Reveal::Blocker || !object)
				continue;
			item.revealBlocker = (uint32_t(walls) & (1u << object->layer)) != 0;
		}
	}
}

void PolyxPipeline::MapView(const Camera& camera, CameraMapping& view) const
{
	PolyxGrid::Fit(camera, view);
}

bool PolyxPipeline::PrepareScene(const Camera& camera, const CameraMapping& view, const RenderScene& scene, RenderScene& adjusted) const
{
	const int rate = HeldRate(camera);
	const bool reveal = CutsHoles(camera.options);
	if (scene.items.empty() && scene.lights.empty())
		return false;
	if (!view.snapMotion && !rate && !reveal)
		return false;
	adjusted = scene;
	if (view.snapMotion || rate)
	{
		const std::unordered_map<GameObject*, float4x4> groups = view.snapMotion ? SnapGroups(scene, view, rate) : Groups{};
		Pose(adjusted, view, groups, rate);
	}
	if (reveal)
		MarkBlockers(adjusted, camera.options.polyx.wallMask);
	return true;
}

// The six probe faces see static meshes outside the lens.
void PolyxPipeline::AddSources(const Camera& raster, const RenderScene& scene, std::vector<size_t>& visible) const
{
	if (!TexelSplatting::Enabled(raster))
		return;
	std::vector<bool> included(scene.items.size());
	for (uint64_t index : visible)
	{
		included[index] = true;
	}
	for (size_t i = 0; i < scene.items.size(); ++i)
	{
		const RenderItem& item = scene.items[i];
		GameObject* object = item.component->owner;
		if (object && !(uint32_t(raster.options.mask) & (1u << object->layer)))
			continue;
		if (!included[i] && TexelSplatting::Eligible(item))
			visible.push_back(i);
	}
}

// Protect each projected target around its center. Fragments must be closer than
// the front of the target bounds, so surfaces behind it are never cut out.
void PolyxPipeline::DescribeView(
	Graphics::ViewData& data, const Camera& camera, const RenderScene& scene, const float4x4& viewProjection, float2 size) const
{
	if (!CutsHoles(camera.options))
		return;
	const PolyxViewSettings& settings = camera.options.polyx;
	const CameraLens& f = camera.frustum;
	if (f.type == OrthographicFrustum)
	{
		float pixel = f.orthographicHeight / size.y;
		data.revealControl[2] = fmodf(roundf(f.pos.Dot(f.WorldRight()) / pixel) - floorf(size.x * .5f), 4);
		data.revealControl[3] = fmodf(roundf(f.pos.Dot(f.up) / pixel) - floorf(size.y * .5f), 4);
	}
	const uint32_t mask = uint32_t(camera.options.mask & settings.revealMask);
	int count = 0;
	for (const RenderItem& item : scene.items)
	{
		GameObject* object = item.component->owner;
		if (item.component->polyx.reveal != Reveal::Target || !object || !(mask & (1u << object->layer)))
			continue;
		float4 center = viewProjection.Transform(float4(item.bounds.CenterPoint(), 1));
		if (center.w <= 0 || center.z <= 0 || center.z > center.w)
			continue;
		float x = (.5f + .5f * center.x / center.w) * size.x;
		float y = (.5f + .5f * center.y / center.w) * size.y;
		float front = center.z / center.w;
		float radius = 1;
		for (int i = 0; i < 8; ++i)
		{
			float4 corner = viewProjection.Transform(float4(item.bounds.CornerPoint(i), 1));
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
		if (front <= 0 || x + radius < 0 || y + radius < 0 || x - radius >= size.x || y - radius >= size.y)
			continue;
		float (&target)[4] = data.reveal[count++];
		target[0] = x;
		target[1] = y;
		target[2] = front;
		target[3] = radius * radius;
		if (count == std::size(data.reveal))
			break;
	}
	data.revealControl[0] = float(count);
	data.revealControl[1] = settings.wallFade;
}

void PolyxPipeline::Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
	const std::vector<size_t>& visible, bool depth, Graphics::Handle) const
{
	TexelSplatting::Draw(owner, raster, size, source, scene, visible, depth);
	Renderer::Draw(raster, size, scene, visible, depth);
}

bool PolyxPipeline::CutsHoles(const CameraOptions& options) const
{
	return options.polyx.wallFade > 0;
}

// Photographic grading and lens effects work on a full-resolution image, not on the pixel grid.
void PolyxPipeline::PlanPost(const Camera&, PostSettings& post, float&) const
{
	PostEffects::KeepPolyx(post);
}

void PolyxPipeline::PreparePost(const Camera&, const CameraMapping& view, float, bool, PostSettings& post, Graphics::CameraFinish&) const
{
	if (post.dither > 0)
		post.ditherOffset = PolyxGrid::DitherOffset(view);
}

float4x4 PolyxPipeline::VisualWorld(const Camera& camera, const CameraMapping& view, GameObject* object, const float4x4& world) const
{
	const int rate = HeldRate(camera);
	Groups groups;
	if (view.snapMotion)
	{
		// The nearest mesh with its own snap settings decides the group of everything below it.
		for (GameObject* node = object; node; node = node->parent)
		{
			ComponentMeshRenderer* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			if (!mesh || !HasSnapGroup(mesh->polyx))
				continue;
			GameObject* pivot = Pivot(node, mesh->polyx.snap, mesh->skinIndex >= 0);
			if (!pivot)
				continue;
			groups.emplace(pivot, GroupDelta(view, pivot, PivotWorld(pivot, object, world), mesh->polyx.yaw, rate));
			break;
		}
	}
	return MotionDelta(view, groups, object, world, rate) * world;
}

float3 PolyxPipeline::VisualPoint(const CameraMapping& view, float3 point) const
{
	return point + PolyxGrid::MotionOffset(view, point);
}

bool PolyxPipeline::SharesGrid() const
{
	return false;
}
