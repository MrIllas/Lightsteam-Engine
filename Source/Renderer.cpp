#include "Renderer.h"
#include "ForwardPass.h"
#include "SceneLighting.h"
#include "PostProfile.h"
#include "ModuleCamera3D.h"
#include "ComponentCamera.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "DynamicIrradiance.h"
#include "RenderPipeline.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ModuleUI.h"
#include "RenderTrace.h"
#include "Gizmos/Gizmos.h"

#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ComponentLight.h"
#include "ComponentParticleEmitter.h"
#include "ComponentReflectionProbe.h"
#include "GameTime.h"
#include "Material.h"

#include <algorithm>
#include <functional>

Renderer::Renderer(float2 size, Camera* camera)
{
	owner = camera;
	Resize(size);
}

Renderer::~Renderer() = default;

Graphics::Handle Renderer::GetTexture() const
{
	return frameBuffer.GetTexture();
}

uint64_t Renderer::GetUiTexture() const
{
	return Graphics::UiTexture(GetTexture());
}

void Renderer::Resize(float2 size)
{
	frameBuffer.Resize(int(size.x), int(size.y));
	this->size = size;
}

bool RenderItem::Mirrored(const Camera& camera) const
{
	return (pose.Determinant3() < 0) != camera.frustum.positiveZ;
}

Graphics::Handle RenderItem::Geometry() const
{
	return lod ? lod->Geometry() : component->Geometry(visualPose);
}

Graphics::Handle RenderItem::Edges() const
{
	return lod ? lod->Edges() : component->Edges(visualPose);
}

AABB RenderItem::PaddedBounds(AABB local) const
{
	if (boundsPadding > 0)
	{
		const float3 padding(boundsPadding, boundsPadding, boundsPadding);
		local.minPoint -= padding;
		local.maxPoint += padding;
	}
	return local;
}

void RenderItem::IncludeDisplacement()
{
	std::shared_ptr<Material> material = component->GetSharedMaterial();
	if (!material)
		return;
	Shader* shader = material->GetShader();
	if (!shader)
		return;
	boundsPadding = shader->BoundsPadding();
	if (boundsPadding <= 0)
		return;
	// The initial (possibly skinned) bounds are already in world space.
	const AABB extent = PaddedBounds(AABB(float3::zero, float3::zero));
	const float3 padding = MathGeoLibUtilities::AffineBounds(extent, pose.Transposed()).HalfSize();
	bounds.minPoint -= padding;
	bounds.maxPoint += padding;
}

bool RenderScene::HasLods() const
{
	return std::ranges::any_of(items, [](const RenderItem& item)
	{
		return item.component && item.component->HasLods();
	});
}

namespace
{
	float ProjectedHeight(const AABB& bounds, const CameraMapping& mapping)
	{
		const CameraLens& view = mapping.draw;
		const bool perspective = view.type == PerspectiveFrustum;
		float3 corners[8];
		bounds.GetCornerPoints(corners);
		float low = FLT_MAX, high = -FLT_MAX;
		for (float3 point : corners)
		{
			const float3 offset = point - view.pos;
			float y = offset.Dot(view.up);
			if (perspective)
			{
				float depth = offset.Dot(view.front);
				if (depth <= view.nearPlaneDistance)
					return FLT_MAX;
				y /= depth;
			}
			low = (std::min)(low, y);
			high = (std::max)(high, y);
		}
		float span = perspective ? 2 * tanf(view.verticalFov * .5f) : view.orthographicHeight;
		return (high - low) * mapping.height / span;
	}
}

void RenderScene::SelectLods(Camera& camera, const CameraMapping& mapping)
{
	// Selection and hysteresis belong to each view. Collision and gameplay keep the original mesh.
	std::unordered_map<std::string, size_t> next;
	for (RenderItem& item : items)
	{
		if (!item.component || !item.component->HasLods())
			continue;
		const std::string& id = item.component->uuid;
		std::unordered_map<std::string, uint64_t>::iterator it = camera.lodSelections.find(id);
		size_t level = it == camera.lodSelections.end() ? SIZE_MAX : it->second;
		item.lod = item.component->SelectLod(ProjectedHeight(item.bounds, mapping), level);
		next.emplace(id, level);
		if (!item.lod)
			continue;
		item.bounds.Enclose(MathGeoLibUtilities::AffineBounds(item.PaddedBounds(item.lod->mesh.localAABB), item.pose.Transposed()));
	}
	camera.lodSelections.swap(next);
}

void RenderScene::Clear()
{
	lighting = nullptr;
	effects = nullptr;
	sunId = 0;
	sunDirection = sunColor = float3::zero;
	lightProbes = nullptr;
	dynamicIrradiance.reset();
	items.clear();
	emitters.clear();
	reflections.clear();
	lights.clear();
	lightOwners.clear();
	shadows.clear();
}

void RenderScene::AddMesh(ComponentMeshRenderer* mesh, const float4x4* pose)
{
	RenderItem item;
	item.component = mesh;
	if (mesh->skinIndex >= 0)
		mesh->PreparePose();
	if (!mesh->Bounds(item.pose, item.bounds, pose))
		return;
	item.IncludeDisplacement();
	items.push_back(item);
}

void RenderScene::AddLight(const ComponentLight& light, const float4x4* pose)
{
	Graphics::LightData data;
	if (!light.Describe(data, pose))
		return;
	data.spot[2] = float(light.settings.type);
	data.spot[3] = float((std::hash<std::string>{}(light.uuid) & 0x7fffff) + 1);
	if (light.settings.shadows && light.settings.shadow.strength > 0)
	{
		shadows.push_back({uint32_t(data.spot[3]), light.settings.shadow});
	}
	else
	{
		// Skip the per-fragment tile search. Zero keeps manually supplied lights compatible.
		data.direction[3] = -1.f;
	}
	lightOwners.resize(lights.size(), nullptr);
	lightOwners.push_back(light.owner);
	lights.push_back(data);
}

static void CollectNode(
	GameObject* node, RenderScene& scene, const std::function<bool(GameObject*)>& exclude, std::vector<ComponentMeshRenderer*>& skins)
{
	if (!node->active || (exclude && exclude(node)))
		return;
	if (ComponentMeshRenderer* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER))
	{
		if (mesh->skinIndex < 0)
			scene.AddMesh(mesh);
		else
		{
			// Reserve the draw in hierarchy order. Its bounds depend on this frame's bones.
			scene.items.emplace_back().component = mesh;
			skins.push_back(mesh);
		}
	}
	if (ComponentParticleEmitter* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER); emitter && emitter->active)
		scene.emitters.push_back(emitter);
	if (ComponentReflectionProbe* probe = node->GetComponent<ComponentReflectionProbe>(REFLECTION_PROBE); probe && probe->active &&
		probe->intensity > 0 && node->GetComponent(TRANSFORM) &&
		(probe->capture != ComponentReflectionProbe::Capture::Baked ||
			ResourceProperties::Instance()->Find<ResourceTexture>(probe->texture.c_str())))
	{
		probe->Prepare();
		scene.reflections.push_back(probe);
	}
	if (ComponentLight* light = node->GetComponent<ComponentLight>(LIGHT))
		scene.AddLight(*light);
	for (GameObject* child : node->children)
	{
		CollectNode(child, scene, exclude, skins);
	}
}

void Renderer::Collect(GameObject* root, RenderScene& scene, const std::function<bool(GameObject*)>& exclude)
{
	scene.Clear();
	if (!root)
		return;
	scene.ambient = root->ambient;
	scene.lightProbes = root->lightProbes.get();
	std::vector<ComponentMeshRenderer*> skins;
	CollectNode(root, scene, exclude, skins);
	SceneLighting::Collect(*root, scene);
	PostProfile::Collect(*root, scene);
	if (scene.lighting && scene.lighting->dynamicGI)
	{
		if (!root->dynamicIrradiance)
			root->dynamicIrradiance = std::make_shared<DynamicIrradiance>();
		scene.dynamicIrradiance = root->dynamicIrradiance;
	}
	else
		root->dynamicIrradiance.reset();
	if (skins.empty())
		return;
	ComponentMeshRenderer::PreparePoses(skins);
	// World matrices cache parent state, so evaluate them only after the workers finish.
	size_t count = 0;
	for (RenderItem& item : scene.items)
	{
		if (item.component->skinIndex >= 0)
		{
			if (!item.component->Bounds(item.pose, item.bounds))
				continue;
			item.IncludeDisplacement();
		}
		if (&item != &scene.items[count])
			scene.items[count] = item;
		++count;
	}
	scene.items.resize(count);
}

static float DistanceSquared(const Graphics::LightData& light, const float3& position)
{
	return float3(light.position[0], light.position[1], light.position[2]).DistanceSq(position);
}

Graphics::ViewData Renderer::DescribeView(Camera& camera, float2 size, const RenderScene& scene)
{
	Graphics::ViewData view{};
	view.style[0] = float(camera.Pipeline());
	view.style[1] = camera.frustum.type == OrthographicFrustum ? 1.f : 0.f;
	view.style[3] = camera.preExposure;
	const float4x4 viewMatrix = float4x4(camera.frustum.ViewMatrix());
	// MathGeoLib already uses Vulkan depth [0, w] for orthographic views.
	const float4x4 depthRange(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1);
	float4x4 projection = camera.frustum.ProjectionMatrix();
	if (camera.frustum.type == PerspectiveFrustum)
		projection = depthRange * projection;
	if (camera.jitter.x != 0 || camera.jitter.y != 0)
	{
		for (int i = 0; i < 4; ++i)
		{
			projection[0][i] += camera.jitter.x * 2 * projection[3][i];
			projection[1][i] += camera.jitter.y * 2 * projection[3][i];
		}
	}
	// Shaders store matrices by column and MathGeoLib stores them by row.
	memcpy(view.view, viewMatrix.Transposed().ptr(), sizeof view.view);
	memcpy(view.projection, projection.Transposed().ptr(), sizeof view.projection);
	float4x4 viewProjection = projection * viewMatrix;
	if (camera.captureReflection && camera.capturePlane.xyz().LengthSq() > .5f)
	{
		// In Vulkan clip space the near boundary is z=0. Preserve w and scale
		// the mirror plane so the farthest visible frustum corner still maps to z=w.
		float4x4 inverse = viewProjection;
		if (inverse.Inverse())
		{
			const float4 plane = inverse.Transposed().Mul(camera.capturePlane);
			const float scale = std::abs(plane.x) + std::abs(plane.y) + plane.z + plane.w;
			if (scale > .00001f)
			{
				// Depth reconstruction must use the same oblique near plane as rasterization.
				float4x4 cameraToWorld = viewMatrix;
				if (cameraToWorld.Inverse())
				{
					viewProjection.SetRow(2, camera.capturePlane / scale);
					projection.SetRow(2, cameraToWorld.Transposed().Mul(camera.capturePlane / scale));
					memcpy(view.projection, projection.Transposed().ptr(), sizeof view.projection);
				}
			}
		}
	}
	memcpy(view.viewProjection, viewProjection.Transposed().ptr(), sizeof view.viewProjection);
	RenderPipeline::For(camera.Pipeline()).DescribeView(view, camera, scene, viewProjection, size);

	const float time = GameTime::RenderTime();
	const float times[4] = {time / 20, time, time * 2, time * 3};
	memcpy(view.time, times, sizeof times);
	const float3 position = camera.frustum.pos;
	const float positions[4] = {position.x, position.y, position.z, 1};
	memcpy(view.cameraPosition, positions, sizeof positions);
	const float screen[4] = {size.x, size.y, 1 + 1 / size.x, 1 + 1 / size.y};
	memcpy(view.screen, screen, sizeof screen);
	const float4 ambient = ShaderValues::ToLinear(float4(scene.ambient, 1));
	memcpy(view.ambient, ambient.ptr(), sizeof view.ambient);

	if (camera.drawMode == DrawMode::Unlit)
	{
		std::fill_n(view.ambient, 4, 1.f);
		return view;
	}
	std::vector<Graphics::LightData> lights = scene.lights;
	if (lights.size() > Graphics::maxLights)
	{
		std::ranges::stable_sort(lights, [&](const Graphics::LightData& a, const Graphics::LightData& b)
		{
			if (scene.sunId && a.spot[3] != b.spot[3])
			{
				if (uint32_t(a.spot[3]) == scene.sunId)
					return true;
				if (uint32_t(b.spot[3]) == scene.sunId)
					return false;
			}
			const bool directionalA = a.position[3] == 0, directionalB = b.position[3] == 0;
			if (directionalA || directionalB)
				return directionalA && !directionalB;
			return DistanceSquared(a, position) < DistanceSquared(b, position);
		});
		lights.resize(Graphics::maxLights);
	}
	std::ranges::copy(lights, view.lights);
	view.lightCount[0] = uint32_t(lights.size());
	// The cluster buffer may contain area lights outside the short uniform list.
	view.lightCount[3] = std::ranges::any_of(scene.lights, [](const Graphics::LightData& light)
	{
		return light.spot[2] == float(LightType::Area);
	});
	if (scene.sunId)
	{
		view.lightCount[1] = scene.sunId;
		return view;
	}
	for (const Graphics::LightData& light : scene.lights)
	{
		if (light.position[3] != 0)
			continue;
		uint32_t id = uint32_t(light.spot[3]);
		if (!view.lightCount[1] || id < view.lightCount[1])
			view.lightCount[1] = id;
	}
	return view;
}

Graphics::ObjectData Renderer::DescribeObject(const RenderItem& item)
{
	Graphics::ObjectData object;
	if (item.component)
	{
		object.settings[1] = float((std::hash<std::string>{}(item.component->uuid) & 0x7fffff) + 1);
		if (item.revealBlocker)
			object.settings[1] *= -1;
		object.settings[3] = item.component->receiveShadows ? 0.f : 1.f;
	}
	float4x4 inverse = item.pose;
	if (!inverse.Inverse())
		inverse = float4x4::identity;
	memcpy(object.objectToWorld, item.pose.ptr(), sizeof object.objectToWorld);
	memcpy(object.worldToObject, inverse.ptr(), sizeof object.worldToObject);
	return object;
}

void Renderer::Draw(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, bool depth, bool includeEmitters)
{
	ForwardPass(camera, size, scene, visible, depth).Draw(includeEmitters);
}

void Renderer::Cull(Camera& camera, const std::vector<RenderItem>& items, std::vector<size_t>& indices)
{
	Plane planes[6];
	camera.CullingPlanes(planes);
	indices.clear();
	for (size_t i = 0; i < items.size(); ++i)
	{
		GameObject* object = items[i].component->owner;
		if (object && !(uint32_t(camera.options.mask) & (1u << object->layer)))
			continue;
		if (!camera.options.culling || items[i].boundsPadding < 0)
		{
			indices.push_back(i);
			continue;
		}
		const AABB& b = items[i].bounds;
		bool visible = true;
		for (const Plane& plane : planes)
		{
			float3 n = plane.normal;
			float3 nearest(
				n.x >= 0 ? b.minPoint.x : b.maxPoint.x, n.y >= 0 ? b.minPoint.y : b.maxPoint.y, n.z >= 0 ? b.minPoint.z : b.maxPoint.z);
			if (plane.IsOnPositiveSide(nearest))
			{
				visible = false;
				break;
			}
		}
		if (RenderTrace::enabled)
		{
			AABB reference = b;
			if (visible != camera.ContainsBBox(reference))
				throw std::runtime_error("View culling mismatch");
		}
		if (visible)
			indices.push_back(i);
	}
}

void Renderer::DrawEditor(Camera& lens, float2 dimensions, const RenderScene& scene, const std::vector<size_t>& indices, bool clean)
{
	// Scene navigation and picking always use the editor lens. Borrow only the
	// presentation from the main camera, never its transform, viewport or mask.
	ComponentCamera* main = CameraProperties::Instance()->Main();
	if (!scene.lighting && !scene.effects && !main && sceneLighting)
	{
		Draw(lens, dimensions, scene, indices);
		return;
	}
	if (!preview)
		preview = std::make_unique<Camera>();
	Camera capture;
	Camera& view = clean ? capture : *preview;
	view.CopyView(lens);
	CameraOptions& settings = view.options;
	view.sceneView = true;
	settings.overrideEnvironment = false;
	// The Scene toolbar decides which effects show here, not the checkbox of a camera.
	settings.postProcessing = true;
	settings.clear = sceneSky ? CameraOptions::Clear::Skybox : CameraOptions::Clear::SolidColor;
	view.showFog = sceneFog;
	if (!sceneLighting && view.drawMode == DrawMode::Shaded)
		view.drawMode = DrawMode::Unlit;
	const bool shaded = view.drawMode == DrawMode::Shaded;
	view.effects = scenePost && shaded ? scene.effects : nullptr;
	const bool polyx = ProjectGraphicsPipeline() == GraphicsPipeline::Polyx;
	if (view.effects && (!hiddenEffects.empty() || polyx))
	{
		PostProfile shown = hiddenEffects.empty() ? *scene.effects : scene.effects->Without(hiddenEffects);
		// The Scene view of a Polyx project draws with Rasterized. Show what the game will show.
		if (polyx)
			PostEffects::KeepPolyx(shown.settings);
		view.effects = std::make_shared<PostProfile>(std::move(shown));
	}
	if (main)
	{
		const CameraOptions& options = main->camera.options;
		settings.skybox = options.skybox;
		settings.daylight = options.daylight;
		settings.background = options.background;
		if (shaded)
		{
			settings.physicalCamera = options.physicalCamera;
			settings.aperture = options.aperture;
			settings.shutterSeconds = options.shutterSeconds;
			settings.iso = options.iso;
		}
	}
	const int width = int(dimensions.x), height = int(dimensions.y);
	DrawStack({&view}, width, height, scene);
	if (!clean)
	{
		Graphics::Viewport(0, 0, width, height, nullptr, false);
		Graphics::SetView(DescribeView(lens, dimensions, scene));
	}
}

void Renderer::Render(bool game, bool valid, const RenderScene& source, ModuleUI* ui)
{
	RenderTrace::Scope timing{game ? "game" : "scene"};
	meshes.clear();
	cleanMeshes.clear();
	if (!Graphics::Recording())
	{
		Gizmos::Detail::ClearGeometry(game);
		return;
	}
	const bool hasLods = source.HasLods();
	RenderScene adjusted;
	if (hasLods)
	{
		adjusted = source;
		adjusted.SelectLods(*owner, owner->Mapping(int(size.x), int(size.y)));
	}
	const RenderScene& scene = hasLods ? adjusted : source;
	const std::vector<RenderItem>& items = scene.items;
	if (valid)
		Cull(*owner, items, meshes);
	if (RenderTrace::enabled && valid)
	{
		RenderTrace::counts.candidates += unsigned(items.size());
		RenderTrace::counts.visible += unsigned(meshes.size());
	}
	if (!game && cleanTarget)
	{
		// Captures can have different lenses and dimensions. Never advance the Scene view's LOD history here.
		Camera capture;
		if (!cleanCamera)
			capture.CopyView(*owner);
		Camera& lens = cleanCamera ? *cleanCamera : capture;
		RenderScene selected;
		if (hasLods)
		{
			selected = source;
			selected.SelectLods(lens, lens.Mapping(int(cleanSize.x), int(cleanSize.y)));
		}
		const RenderScene& clean = hasLods ? selected : source;
		if (cleanCamera || valid)
			Cull(lens, clean.items, cleanMeshes);
		Graphics::BeginTarget(cleanTarget);
		DrawEditor(lens, cleanSize, clean, cleanMeshes, true);
		Graphics::EndTarget();
	}
	RenderOverlay* pass = std::exchange(overlay, nullptr);
	if (pass && valid)
		pass->Prepare(*owner, size, scene, meshes);
	frameBuffer.Begin(game && !pass && (!ui || ui->canvases.empty()) && meshes.empty() && !Gizmos::HasGeometry(game));
	if (!game && valid)
		DrawEditor(*owner, size, source, meshes, false);
	else
		Draw(*owner, size, scene, meshes);
	if (pass && valid)
		pass->Draw(*owner, scene, meshes);
	if (ui)
	{
		for (UI::Canvas& canvas : ui->canvases)
		{
			if (canvas.settings.value("mode", "") == "World")
				ui->renderer.Draw(canvas, int(size.x), int(size.y), *owner);
		}
	}
	Gizmos::Render(game);
	frameBuffer.End();
}
