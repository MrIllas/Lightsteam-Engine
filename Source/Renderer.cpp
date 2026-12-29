#include "Renderer.h"
#include "SceneLighting.h"
#include "ModuleCamera3D.h"
#include "ComponentCamera.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "BakedLighting.h"
#include "DynamicIrradiance.h"
#include "RayLighting.h"
#include "RenderPipeline.h"
#include "LightClusters.h"
#include "GraphicsDepth.h"
#include "Tools/MathGeoLibUtilities.h"
#include "CameraAsset.h"
#include "TextureLease.h"
#include "ModuleUI.h"
#include "RenderTrace.h"
#include "Gizmos/Gizmos.h"

#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ComponentAnimator.h"
#include "ComponentLight.h"
#include "ComponentParticleEmitter.h"
#include "ComponentReflectionProbe.h"
#include "LiveReflections.h"
#include "GameTime.h"
#include "Material.h"
#include "PassMaterials.h"
#include "ResourceMesh.h"

#include "FrameBuffer.h"

#include <algorithm>
#include <functional>

Renderer::Renderer(float2 size, Camera* camera)
{
	owner = camera;
	frameBuffer = new FrameBuffer();
	Resize(size);
}

Renderer::~Renderer()
{
	if (frameBuffer != nullptr) RELEASE(frameBuffer);
}

void Renderer::Resize(float2 size)
{
	frameBuffer->CreateBuffer(int(size.x), int(size.y));
	this->size = size;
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
	auto material = component->GetSharedMaterial();
	if (!material || material->ShaderId().starts_with("Lightsteam/")) return;
	auto* shader = material->GetShader();
	if (!shader) return;
	boundsPadding = shader->BoundsPadding();
	if (boundsPadding <= 0) return;
	// The initial (possibly skinned) bounds are already in world space.
	const AABB extent = PaddedBounds(AABB(float3::zero, float3::zero));
	const auto padding = MathGeoLibUtilities::AffineBounds(extent, pose.Transposed()).HalfSize();
	bounds.minPoint -= padding;
	bounds.maxPoint += padding;
}

bool RenderScene::HasLods() const
{
	return std::ranges::any_of(items, [](const auto& item) { return item.component && item.component->HasLods(); });
}

namespace
{
	float ProjectedHeight(const AABB& bounds, const CameraMapping& mapping)
	{
		const auto& view = mapping.draw;
		const bool perspective = view.type == PerspectiveFrustum;
		float3 corners[8];
		bounds.GetCornerPoints(corners);
		float low = FLT_MAX, high = -FLT_MAX;
		for (auto point : corners)
		{
			const auto offset = point - view.pos;
			float y = offset.Dot(view.up);
			if (perspective)
			{
				float depth = offset.Dot(view.front);
				if (depth <= view.nearPlaneDistance) return FLT_MAX;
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
	for (auto& item : items)
	{
		if (!item.component || !item.component->HasLods()) continue;
		const auto& id = item.component->uuid;
		auto it = camera.lodSelections.find(id);
		size_t level = it == camera.lodSelections.end() ? SIZE_MAX : it->second;
		item.lod = item.component->SelectLod(ProjectedHeight(item.bounds, mapping), level);
		next.emplace(id, level);
		if (!item.lod) continue;
		item.bounds.Enclose(MathGeoLibUtilities::AffineBounds(item.PaddedBounds(item.lod->mesh.localAABB), item.pose.Transposed()));
	}
	camera.lodSelections.swap(next);
}

void RenderScene::Clear()
{
	lighting = nullptr;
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
	if (mesh->skinIndex >= 0) mesh->PreparePose();
	if (!mesh->Bounds(item.pose, item.bounds, pose)) return;
	item.IncludeDisplacement();
	items.push_back(item);
}

void RenderScene::AddLight(const ComponentLight& light, const float4x4* pose)
{
	Graphics::LightData data;
	if (!light.Describe(data, pose)) return;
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

static void CollectNode(GameObject* node, RenderScene& scene, const std::function<bool(GameObject*)>& exclude,
	std::vector<ComponentMeshRenderer*>& skins)
{
	if (!node->active || (exclude && exclude(node))) return;
	if (auto* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER))
	{
		if (mesh->skinIndex < 0) scene.AddMesh(mesh);
		else
		{
			// Reserve the draw in hierarchy order. Its bounds depend on this frame's bones.
			scene.items.emplace_back().component = mesh;
			skins.push_back(mesh);
		}
	}
	if (auto* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER); emitter && emitter->active)
		scene.emitters.push_back(emitter);
	if (auto* probe = node->GetComponent<ComponentReflectionProbe>(REFLECTION_PROBE);
		probe && probe->active && probe->intensity > 0 && node->GetComponent(TRANSFORM) &&
		(probe->capture != ComponentReflectionProbe::Capture::Baked ||
			ResourceProperties::Instance()->Find<ResourceTexture>(probe->texture.c_str())))
	{
		probe->Prepare();
		scene.reflections.push_back(probe);
	}
	if (auto* light = node->GetComponent<ComponentLight>(LIGHT)) scene.AddLight(*light);
	for (auto* child : node->children)
	{
		CollectNode(child, scene, exclude, skins);
	}
}

void Renderer::Collect(GameObject* root, RenderScene& scene, const std::function<bool(GameObject*)>& exclude)
{
	scene.Clear();
	if (!root) return;
	scene.ambient = root->ambient;
	scene.lightProbes = root->lightProbes.get();
	std::vector<ComponentMeshRenderer*> skins;
	CollectNode(root, scene, exclude, skins);
	SceneLighting::Collect(*root, scene);
	if (scene.lighting && scene.lighting->dynamicGI)
	{
		if (!root->dynamicIrradiance) root->dynamicIrradiance = std::make_shared<DynamicIrradiance>();
		scene.dynamicIrradiance = root->dynamicIrradiance;
	}
	else root->dynamicIrradiance.reset();
	if (skins.empty()) return;
	ComponentMeshRenderer::PreparePoses(skins);
	// World matrices cache parent state, so evaluate them only after the workers finish.
	size_t count = 0;
	for (auto& item : scene.items)
	{
		if (item.component->skinIndex >= 0)
		{
			if (!item.component->Bounds(item.pose, item.bounds)) continue;
			item.IncludeDisplacement();
		}
		if (&item != &scene.items[count]) scene.items[count] = item;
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
	view.style[0] = float(camera.Profile());
	view.style[1] = camera.frustum.type == OrthographicFrustum ? 1.f : 0.f;
	view.style[3] = camera.preExposure;
	const float4x4 viewMatrix = float4x4(camera.frustum.ViewMatrix());
	// MathGeoLib already uses Vulkan depth [0, w] for orthographic views.
	const float4x4 depthRange(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1);
	auto projection = camera.frustum.ProjectionMatrix();
	if (camera.frustum.type == PerspectiveFrustum) projection = depthRange * projection;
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
	auto viewProjection = projection * viewMatrix;
	if (camera.captureReflection && camera.capturePlane.xyz().LengthSq() > .5f)
	{
		// In Vulkan clip space the near boundary is z=0. Preserve w and scale
		// the mirror plane so the farthest visible frustum corner still maps to z=w.
		auto inverse = viewProjection;
		if (inverse.Inverse())
		{
			const auto plane = inverse.Transposed().Mul(camera.capturePlane);
			const float scale = std::abs(plane.x) + std::abs(plane.y) + plane.z + plane.w;
			if (scale > .00001f)
			{
				// Depth reconstruction must use the same oblique near plane as rasterization.
				auto cameraToWorld = viewMatrix;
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
	RenderPipeline::For(camera.Profile()).DescribeView(view, camera, scene, viewProjection, size);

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
	auto lights = scene.lights;
	if (lights.size() > Graphics::maxLights)
	{
		std::ranges::stable_sort(lights, [&](auto& a, auto& b)
		{
			if (scene.sunId && a.spot[3] != b.spot[3])
			{
				if (uint32_t(a.spot[3]) == scene.sunId) return true;
				if (uint32_t(b.spot[3]) == scene.sunId) return false;
			}
			const bool directionalA = a.position[3] == 0, directionalB = b.position[3] == 0;
			if (directionalA || directionalB) return directionalA && !directionalB;
			return DistanceSquared(a, position) < DistanceSquared(b, position);
		});
		lights.resize(Graphics::maxLights);
	}
	std::ranges::copy(lights, view.lights);
	view.lightCount[0] = uint32_t(lights.size());
	// The cluster buffer may contain area lights outside the short uniform list.
	view.lightCount[3] = std::ranges::any_of(scene.lights, [](const auto& light)
	{
		return light.spot[2] == float(LightType::Area);
	});
	if (scene.sunId)
	{
		view.lightCount[1] = scene.sunId;
		return view;
	}
	for (const auto& light : scene.lights)
	{
		if (light.position[3] != 0) continue;
		uint32_t id = uint32_t(light.spot[3]);
		if (!view.lightCount[1] || id < view.lightCount[1]) view.lightCount[1] = id;
	}
	return view;
}

Graphics::ObjectData Renderer::DescribeObject(const RenderItem& item)
{
	Graphics::ObjectData object;
	if (item.component)
	{
		object.settings[0] = float(int(item.component->profile) + 1);
		object.settings[1] = float((std::hash<std::string>{}(item.component->uuid) & 0x7fffff) + 1);
		if (item.revealBlocker) object.settings[1] *= -1;
		object.settings[3] = item.component->receiveShadows ? 0.f : 1.f;
	}
	float4x4 inverse = item.pose;
	if (!inverse.Inverse()) inverse = float4x4::identity;
	memcpy(object.objectToWorld, item.pose.ptr(), sizeof object.objectToWorld);
	memcpy(object.worldToObject, inverse.ptr(), sizeof object.worldToObject);
	return object;
}


static Graphics::LightmapBinding ApplyIndirect(const RenderScene& scene, const RenderItem& item,
	Graphics::ObjectData& object, Graphics::Handle* geometry = nullptr)
{
	return BakedSurface::Bind(scene.lightProbes, item, object, geometry);
}

static bool InstanceProperties(const RenderItem& item, const Material& material, Graphics::InstanceData& data)
{
	const auto& values = item.component->properties.values;
	if (values.empty()) return true;
	if (values.size() != 1 || values.begin()->first != "color") return false;
	auto color = std::get_if<float4>(&values.begin()->second);
	if (!color || color->w < 0) return false;
	const auto& id = material.ShaderId();
	if (id != Shader::lit && id != Shader::unlit && id != Shader::pbr && id != Shader::layeredPbr &&
		id != Shader::glass && id != Shader::cel &&
		id != Shader::flat && id != Shader::vertexLit && id != Shader::matCap) return false;
	auto linear = ShaderValues::ToLinear(*color);
	memcpy(data.tint, linear.ptr(), sizeof data.tint);
	return true;
}

// Keep scene order for equal-depth fragments. Only adjacent draws with the same
// asset, geometry, winding and shader can share the instance buffer.
static size_t DrawInstances(const RenderScene& scene, const std::vector<size_t>& visible, size_t first,
	Material& material, bool depth, bool lighting, std::vector<Graphics::InstanceData>& instances,
	std::span<const ReflectionSet::Pair> probes)
{
	const auto& item = scene.items[visible[first]];
	if (item.component->skinIndex >= 0 || item.visualPose || first + 1 == visible.size()) return 0;
	if (scene.items[visible[first + 1]].component->GetSharedMaterial().get() != &material) return 0;
	auto* shader = material.GetShader();
	if (!shader || !shader->HasPass(ShaderPass::Instanced)) return 0;
	const bool mirrored = item.pose.Determinant3() < 0;
	const auto geometry = item.Geometry();
	Graphics::LightmapBinding lightmap;
	instances.clear();
	for (size_t i = first; i < visible.size() && instances.size() < Graphics::maxInstances; ++i)
	{
		if (!probes.empty() && probes[i] != probes[first]) break;
		const auto& next = scene.items[visible[i]];
		if (next.component->skinIndex >= 0 || next.visualPose || next.component->GetSharedMaterial().get() != &material ||
			next.Geometry() != geometry || (next.pose.Determinant3() < 0) != mirrored) break;
		Graphics::InstanceData data;
		if (!InstanceProperties(next, material, data)) break;
		data.object = Renderer::DescribeObject(next);
		if (lighting)
		{
			if (next.component->lightmap && next.component->lightmap->SplitVertices()) break;
			auto binding = ApplyIndirect(scene, next, data.object);
			if (!instances.empty() && binding != lightmap) break;
			lightmap = binding;
		}
		instances.push_back(data);
	}
	if (instances.size() < 2) return 0;
	const auto prepared = material.PreparePass(ShaderPass::Instanced, {});
	Graphics::DrawOptions options;
	options.state = prepared.state;
	options.depthTest = depth;
	options.mirrored = mirrored;
	options.instances = uint32_t(instances.size());
	options.lightmap = lightmap;
	Graphics::Draw(geometry, prepared.program, options, prepared.binding, nullptr, instances.data());
	return instances.size();
}

static Graphics::Handle OcclusionDepth(float2 size, const RenderScene& scene, const std::vector<size_t>& visible,
	const Graphics::ViewData& view, bool captureSurface)
{
	Graphics::Handle target = 0;
	// A handwritten depth-only program cannot initialize a color attachment.
	// Keep its exact coverage and reconstruct geometric normals for that view.
	if (captureSurface)
	{
		for (auto index : visible)
		{
			auto material = scene.items[index].component->GetSharedMaterial();
			if (!material || material->Transparent() || !material->State().depthWrite) continue;
			auto* shader = material->GetShader();
			if (shader && shader->HasPass(ShaderPass::Depth) && !shader->HasPass(ShaderPass::Capture))
			{
				captureSurface = false;
				break;
			}
		}
	}
	PassMaterials depth(captureSurface ? ShaderPass::Capture : ShaderPass::Depth);
	try
	{
		for (auto index : visible)
		{
			const auto& item = scene.items[index];
			auto material = item.component->GetSharedMaterial();
			if (!material || material->Transparent() || !material->State().depthWrite) continue;
			auto* shader = material->GetShader();
			// Handwritten shaders without matching coverage must not create phantom occluders.
			if (!shader || !shader->HasPass(ShaderPass::Depth)) continue;
			if (!target)
			{
				target = Graphics::BeginOcclusionDepth(int(size.x), int(size.y), captureSurface);
				if (!target) return 0;
				Graphics::SetView(view);
			}
			auto pass = depth.Prepare(*material, item.component->properties);
			Graphics::DrawOptions options;
			options.writeAlpha = captureSurface;
			options.state.cull = material->State().cull;
			options.mirrored = item.pose.Determinant3() < 0;
			auto object = Renderer::DescribeObject(item);
			Graphics::Draw(item.Geometry(), pass.program, options, pass.binding, &object);
		}
	}
	catch (...)
	{
		if (target) Graphics::EndOcclusionDepth();
		throw;
	}
	if (target) Graphics::EndOcclusionDepth();
	return target;
}

void Renderer::Draw(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible,
	bool depth, bool includeEmitters)
{
	const bool standard = camera.Profile() == RenderProfile::Standard;
	if (standard && !camera.captureReflection && camera.drawMode == DrawMode::Shaded)
		LiveReflections::Update(camera, scene);
	auto view = DescribeView(camera, size, scene);
	const bool litAir = standard && camera.showFog && camera.environment &&
		(camera.environment->volumetricFog || camera.environment->lightShafts || !camera.environment->localFog.empty());
	if ((!visible.empty() || litAir) && camera.drawMode == DrawMode::Shaded)
	{
		Graphics::GpuTimer timer("shadows");
		ShadowAtlas::Render(camera, scene, visible, view);
	}
	const auto clusters = LightClusters::Build(camera, view, scene.lights);
	Graphics::TextureBinding environment;
	Graphics::ReflectionMaps reflections{};
	CameraAsset* fallbackSky = nullptr;
	if (!camera.options.skybox.empty() && camera.drawMode != DrawMode::Unlit)
	{
		auto* sky = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
		if (sky && sky->problem.empty() && !sky->GetProjectFile().empty())
		{
			environment = sky->Environment(view, camera.environment.get());
			if (!camera.captureReflection)
			{
				fallbackSky = sky;
				if (scene.reflections.empty()) reflections = sky->Reflections(view);
			}
		}
	}
	if (camera.options.skybox.empty() && camera.options.daylight > 0 &&
		(camera.environment || camera.Profile() == RenderProfile::Standard) && camera.drawMode != DrawMode::Unlit)
	{
		environment = TextureLease::Builtin(camera.environment && (camera.environment->followSun || camera.environment->atmosphere) ? "LS_Clouds" : "LS_Daylight");
		view.environment[0] = 1;
		view.environment[2] = .65f * camera.options.daylight;
		view.environment[3] = camera.options.daylight;
		if (camera.environment) camera.environment->Apply(view);
	}
	if (!environment.texture)
	{
		view.environment[2] = 0;
		view.environment[3] = 0;
	}
	Graphics::SceneInputs inputs;
	const bool trace = depth && !visible.empty() && RayLighting::Requested(camera);
	const bool captureSurface = trace && camera.environment->rayReflections;
	camera.stats.rayShadowsActive = false;
	camera.stats.rayGIActive = false;
	camera.stats.rayReflectionsActive = false;
	if (!trace) camera.rayHistory.reset();
	Graphics::Handle prepass = 0;
	float screenReflections = 0;
	if (standard && camera.drawMode == DrawMode::Shaded)
	{
		const auto quality = camera.Quality();
		const auto& post = camera.environment ? camera.environment->fog : camera.EffectivePost();
		view.fog[0] = camera.showFog ? post.fogDensity : 0;
		view.fog[1] = post.fogHeight;
		view.fog[2] = post.fogFalloff;
		const auto& rgb = post.fogColor;
		const auto fog = ShaderValues::ToLinear(float4(rgb[0], rgb[1], rgb[2], 1));
		memcpy(view.fogColor, fog.ptr(), sizeof view.fogColor);
		if (camera.environment) camera.environment->ApplyWorld(view, camera);
		if (camera.environment && camera.environment->dynamicGI)
		{
			if (!scene.dynamicIrradiance) scene.dynamicIrradiance = std::make_shared<DynamicIrradiance>();
			scene.dynamicIrradiance->Bind(scene, *camera.environment, view, Graphics::FrameCount());
		}
		view.occlusion[3] = float(camera.options.debugView);
		view.detail[0] = quality.gtao ? 1.f : 0.f;
		view.detail[2] = quality.softShadows;
		if (depth && !camera.captureReflection && !camera.options.debugView)
			screenReflections = quality.screenReflections;
		if (quality.contactShadows > 0 && view.lightCount[1])
		{
			for (const auto& light : scene.lights)
			{
				if (uint32_t(light.spot[3]) != view.lightCount[1] || light.position[3] != 0) continue;
				for (int axis = 0; axis < 3; ++axis) view.contactRay[axis] = -light.direction[axis];
				view.detail[1] = quality.contactShadows;
				break;
			}
		}
		if (depth && (quality.ambientOcclusion > 0 || view.detail[1] > 0) && !visible.empty())
		{
			Graphics::GpuTimer timer("visibility");
			prepass = OcclusionDepth(size, scene, visible, view, captureSurface);
			view.occlusion[0] = quality.ambientOcclusion;
			view.occlusion[1] = quality.occlusionRadius;
			view.occlusion[2] = float(quality.occlusionSamples);
			inputs.occlusion = Graphics::FilterOcclusion(prepass, view);
		}
	}
	if (trace)
	{
		Graphics::GpuTimer timer("rayQueries");
		if (!prepass) prepass = OcclusionDepth(size, scene, visible, view, captureSurface);
		inputs.rays = RayLighting::Render(camera, scene, view, prepass);
		if (!inputs.rays) camera.rayHistory.reset();
		else
		{
			camera.stats.rayShadowsActive = view.rayLights[0] != 0;
			camera.stats.rayGIActive = view.raySettings[2] > 0;
			camera.stats.rayReflectionsActive = view.raySettings[3] > 0;
		}
	}
	camera.stats.occlusionActive = inputs.occlusion != 0;
	// Select once per visible receiver. All passes for that receiver, including
	// decals, use the same pair. Captures sample the sky without recursion.
	std::vector<ReflectionSet::Pair> probes;
	ReflectionSet::Pair activeProbes{};
	auto selectProbes = [&](const ReflectionSet::Pair& selected)
	{
		activeProbes = selected;
		view.lightCount[2] = selected[0] && selected[1] && selected[0]->priority == selected[1]->priority;
		reflections = ReflectionSet::Bind(selected, view, camera.planar.get(), standard);
		if (!reflections[0].texture && !reflections[1].texture && fallbackSky)
			reflections = fallbackSky->Reflections(view);
	};
	if (!camera.captureReflection && !scene.reflections.empty() && camera.drawMode != DrawMode::Unlit && !visible.empty())
	{
		probes.reserve(visible.size());
		for (auto index : visible)
		{
			const auto& bounds = scene.items[index].bounds;
			const auto halfSize = bounds.HalfSize();
			auto pair = ReflectionSet::Select(scene, bounds.CenterPoint(), camera.planar.get(), standard, &halfSize);
			// A nearest-center swap within one pair should not split an instance batch.
			if (pair[1] && (pair[1]->priority > pair[0]->priority ||
				(pair[1]->priority == pair[0]->priority && pair[1]->uuid < pair[0]->uuid)))
				std::swap(pair[0], pair[1]);
			probes.push_back(pair);
		}
		selectProbes(probes.front());
	}
	Graphics::SetView(view, clusters, environment, reflections, inputs);
	auto bindProbes = [&](size_t index)
	{
		if (probes.empty() || probes[index] == activeProbes) return;
		selectProbes(probes[index]);
		Graphics::SetView(view, clusters, environment, reflections, inputs, true);
	};
	const bool volume = depth && (view.worldFog[0] > 0 || view.worldFog[2] > 0 ||
		view.localFog[0].centerDensity[3] > 0 || (view.cloudLayer[3] > 0 && view.worldSky[0] > 0) ||
		(view.worldFog[3] > 0 && view.cloudLayer[1] > 0 && view.worldSky[1] > 0));
	if (!volume && visible.empty() && (!includeEmitters || scene.emitters.empty())) return;
	// Shown when an object has no usable material.
	static Material missing("Missing", Shader::error);

	struct Call
	{
		const RenderItem* item;
		std::shared_ptr<Material> material;
		ComponentParticleEmitter* emitter;
		int layer, order;
		float distance;
		size_t index; // Visible item or particle in this emitter.
	};
	enum class SurfaceDraw { Material, Receiver, Projector };
	auto draw = [&](const RenderItem& item, const MaterialDraw& prepared, SurfaceDraw mode = SurfaceDraw::Material)
	{
		Graphics::DrawOptions options;
		options.state = prepared.state;
		options.depthTest = depth;
		auto object = DescribeObject(item);
		auto geometry = item.Geometry();
		if (mode == SurfaceDraw::Projector)
		{
			options.state.cull = Graphics::CullMode::Front;
			options.state.depthWrite = false;
			options.depthTest = false;
			if (scene.lightProbes && camera.drawMode != DrawMode::Unlit) options.lightmap = scene.lightProbes->Bind(object);
		}
		else
		{
			if (mode == SurfaceDraw::Receiver)
			{
				auto receiver = item.component->GetSharedMaterial();
				options.state.cull = receiver ? receiver->State().cull : Graphics::CullMode::Back;
				options.state.depthWrite = false;
				options.depthEqual = true;
			}
			if (camera.drawMode != DrawMode::Unlit) options.lightmap = ApplyIndirect(scene, item, object, &geometry);
		}
		options.mirrored = item.pose.Determinant3() < 0;
		Graphics::Draw(geometry, prepared.program, options, prepared.binding, &object);
	};

	if (camera.drawMode != DrawMode::Wireframe)
	{
		std::vector<Call> decals, transparent;
		std::vector<size_t> scattering;
		auto distance = [&](const float3& center)
		{
			// Sort along the sight line. Lateral movement alone must not reorder overlapping panes.
			return (center - camera.frustum.pos).Dot(camera.frustum.front);
		};
		std::vector<Graphics::InstanceData> instances;
		for (size_t i = 0; i < visible.size(); ++i)
		{
			const auto& item = scene.items[visible[i]];
			auto material = item.component->GetSharedMaterial();
			const bool projector = material && material->ShaderId() == Shader::decal;
			if (material && material->GetShader() && (projector || material->Transparent()))
			{
				auto& queue = projector ? decals : transparent;
				queue.push_back({&item, material, nullptr, item.component->sortingLayer,
					item.component->sortingOrder, projector ? 0.f : distance(item.bounds.CenterPoint()), i});
			}
			else
			{
				bindProbes(i);
				if (standard && depth && !camera.captureReflection && material && material->State().depthWrite &&
					material->ShaderId() == Shader::layeredPbr)
				{
					const auto& values = item.component->properties.values;
					auto field = values.find("subsurface");
					auto amount = field == values.end() ? material->Get("subsurface") : std::optional<ShaderValue>(field->second);
					if (amount && std::holds_alternative<float>(*amount) && std::get<float>(*amount) > 0)
						scattering.push_back(i);
				}
				const auto count = material ? DrawInstances(scene, visible, i, *material, depth,
					camera.drawMode != DrawMode::Unlit, instances, probes) : 0;
				if (count)
				{
					if (!scattering.empty() && scattering.back() == i)
					{
						for (size_t j = 1; j < count; ++j) scattering.push_back(i + j);
					}
					i += count - 1;
				}
				else
				{
					auto& surface = material ? *material : missing;
					draw(item, surface.PreparePass(ShaderPass::Forward, item.component->properties));
				}
			}
		}
		if (includeEmitters)
		{
			for (auto* emitter : scene.emitters)
			{
				if (!(uint32_t(camera.options.mask) & (1u << emitter->owner->layer))) continue;
				if (emitter->mode == ComponentParticleEmitter::Mode::Solid)
				{
					emitter->Draw(camera, depth);
					continue;
				}
				for (size_t i = 0; i < emitter->ParticleCount(); ++i)
				{
					transparent.push_back({nullptr, {}, emitter, emitter->sortingLayer, emitter->sortingOrder,
						distance(emitter->ParticlePosition(i)), i});
				}
			}
		}
		auto order = [](const Call& a, const Call& b)
		{
			if (a.layer != b.layer) return a.layer < b.layer;
			if (a.order != b.order) return a.order < b.order;
			return a.distance > b.distance;
		};
		std::ranges::stable_sort(transparent, order);
		bool readColor = false, readDepth = false;
		for (const auto& call : transparent)
		{
			if (call.emitter)
			{
				readDepth |= call.emitter->softDistance > 0;
				continue;
			}
			// Alpha overrides skip the opaque SSR replay, the only copy consumer in these two builtins.
			if (call.material->ShaderId() == Shader::pbr || call.material->ShaderId() == Shader::layeredPbr) continue;
			const auto& program = call.material->GetShader()->Program();
			readColor |= program.readsOpaqueColor;
			readDepth |= program.readsOpaqueDepth;
		}
		// Layered receivers also participate in the SSR replay, which can resolve
		// both effects from a single snapshot.
		if (!scattering.empty() && screenReflections <= 0)
		{
			Graphics::GpuTimer timer("diffusion");
			auto snapshot = Graphics::CopyOpaque(true, true);
			if (snapshot.color || snapshot.depth)
			{
				inputs.color = snapshot.color;
				inputs.depth = snapshot.depth;
				if (inputs.color && inputs.depth)
				{
					view.sceneInputs[3] = 1;
					Graphics::SetView(view, clusters, environment, reflections, inputs, true);
					for (auto i : scattering)
					{
						const auto& item = scene.items[visible[i]];
						auto material = item.component->GetSharedMaterial();
						bindProbes(i);
						draw(item, material->PreparePass(ShaderPass::Forward, item.component->properties), SurfaceDraw::Receiver);
					}
				}
				view.sceneInputs[3] = 0;
				inputs.color = 0;
				Graphics::SetView(view, clusters, environment, reflections, inputs, true);
			}
		}
		// Re-evaluate only opaque reflection receivers using their own roughness,
		// displacement and normals. Depth equality preserves visibility and MSAA.
		if (screenReflections > 0)
		{
			Graphics::GpuTimer timer("ssr");
			for (size_t i = 0; i < visible.size(); ++i)
			{
				const auto& item = scene.items[visible[i]];
				auto material = item.component->GetSharedMaterial();
				if (!material || material->Transparent() || !material->State().depthWrite) continue;
				auto* shader = material->GetShader();
				if (!shader || !shader->Program().readsHierarchy) continue;
				if (material->ShaderId() == Shader::pbr && item.component->properties.values.empty())
				{
					auto roughness = material->Get("roughness");
					auto texture = material->Get("metallicRoughness");
					if (roughness && std::holds_alternative<float>(*roughness) && std::get<float>(*roughness) >= .7f &&
						texture && std::holds_alternative<TextureReference>(*texture) && std::get<TextureReference>(*texture).id == "white") continue;
				}
				if (!inputs.hierarchy)
				{
					auto snapshot = Graphics::CopyOpaque(true, true);
					if (!snapshot.depth || !snapshot.color)
					{
						if (snapshot.depth || snapshot.color) Graphics::SetView(view, clusters, environment, reflections, inputs, true);
						break;
					}
					inputs.color = snapshot.color;
					inputs.depth = snapshot.depth;
					inputs.hierarchy = Graphics::BuildDepthRange(inputs.depth, view);
					view.detail[3] = screenReflections;
					view.sceneInputs[3] = scattering.empty() ? 0.f : 1.f;
					Graphics::SetView(view, clusters, environment, reflections, inputs, true);
					if (!inputs.hierarchy) break;
					readDepth = false;
				}
				bindProbes(i);
				draw(item, material->PreparePass(ShaderPass::Forward, item.component->properties), SurfaceDraw::Receiver);
			}
			if (inputs.color)
			{
				view.detail[3] = 0;
				view.sceneInputs[3] = 0;
				inputs.color = inputs.hierarchy = 0;
				Graphics::SetView(view, clusters, environment, reflections, inputs, true);
			}
		}
		// Project markings onto opaque receivers first. A refracting surface should
		// see them in the background, regardless of its position in the blend queue.
		if (standard && depth && !decals.empty())
		{
			// Replay only intersecting opaque receivers, using their depth, normals,
			// baked UVs and shadow flags. A projector never writes depth.
			std::vector<size_t> receivers;
			std::ranges::stable_sort(decals, order);
			for (const auto& decal : decals)
			{
				const auto pose = decal.item->pose.Transposed();
				auto projector = pose;
				if (!projector.Inverse()) continue;
				const float3 half(.5f, .5f, .5f);
				const auto bounds = MathGeoLibUtilities::AffineBounds(AABB(-half, half), pose);
				receivers.clear();
				bool displaced = false;
				for (size_t i = 0; i < visible.size(); ++i)
				{
					const auto& receiver = scene.items[visible[i]];
					if (receiver.boundsPadding >= 0 && !bounds.Intersects(receiver.bounds)) continue;
					auto surface = receiver.component->GetSharedMaterial();
					if (surface && (surface->ShaderId() == Shader::decal || surface->Transparent() ||
						!surface->State().depthWrite)) continue;
					displaced |= receiver.boundsPadding != 0;
					receivers.push_back(i);
				}
				if (receivers.empty()) continue;
				// Material vertex displacement changes the depth written by the mesh.
				// Reconstruct that surface from the completed depth once for the volume.
				if (displaced && !inputs.depth)
				{
					inputs.depth = Graphics::CopyOpaque(false, true).depth;
					if (inputs.depth) Graphics::SetView(view, clusters, environment, reflections, inputs);
					readDepth = false;
				}
				auto properties = decal.item->component->properties;
				properties.Set("projector", projector);
				properties.Set("projectFromDepth", displaced && inputs.depth ? 1.f : 0.f);
				const auto mark = decal.material->PreparePass(ShaderPass::Forward, properties);
				if (displaced && inputs.depth)
				{
					bindProbes(decal.index);
					draw(*decal.item, mark, SurfaceDraw::Projector);
					continue;
				}
				for (size_t i : receivers)
				{
					bindProbes(i);
					draw(scene.items[visible[i]], mark, SurfaceDraw::Receiver);
				}
			}
		}
		if (volume)
		{
			Graphics::GpuTimer timer("fog");
			if (!inputs.depth)
			{
				inputs.depth = Graphics::CopyOpaque(false, true).depth;
				if (inputs.depth) Graphics::SetView(view, clusters, environment, reflections, inputs, true);
			}
			if (inputs.depth)
			{
				static Material medium("Atmosphere", Shader::volume);
				const auto& prepared = medium.Prepare();
				Graphics::DrawOptions options;
				options.depthTest = false;
				options.state.depthWrite = false;
				options.state.cull = Graphics::CullMode::Off;
				options.state.blend = Graphics::BlendMode::Premultiplied;
				Graphics::Draw(Graphics::ScreenTriangle(), prepared.program, options, prepared.binding);
				readDepth = false;
			}
		}
		if (standard && (readColor || (depth && readDepth)))
		{
			auto completed = Graphics::CopyOpaque(readColor, depth && readDepth);
			if (completed.color || completed.depth)
			{
				inputs.color = completed.color;
				if (completed.depth) inputs.depth = completed.depth;
				Graphics::SetView(view, clusters, environment, reflections, inputs);
			}
		}
		// Keep instances together until a different emitter or a transparent
		// surface intervenes. Particles on either side of glass must draw separately.
		std::vector<size_t> particles;
		for (size_t i = 0; i < transparent.size();)
		{
			const auto& call = transparent[i++];
			if (!call.emitter)
			{
				// Glass transmits the completed layers behind it. Never read an active attachment.
				if (i > 1 && standard && inputs.color && call.material->ShaderId() == Shader::glass)
				{
					auto background = Graphics::CopyOpaque(true, false);
					if (background.color)
					{
						inputs.color = background.color;
						Graphics::SetView(view, clusters, environment, reflections, inputs, true);
					}
				}
				bindProbes(call.index);
				draw(*call.item, call.material->PreparePass(ShaderPass::Forward, call.item->component->properties));
				continue;
			}
			particles.clear();
			particles.push_back(call.index);
			while (i < transparent.size() && transparent[i].emitter == call.emitter)
				particles.push_back(transparent[i++].index);
			call.emitter->Draw(camera, depth, particles);
		}
	}
	if (camera.drawMode == DrawMode::Wireframe || camera.drawMode == DrawMode::ShadedWireframe)
	{
		static Material lines("Wireframe", Shader::debug);
		Graphics::DrawOptions options;
		options.lines = true;
		options.state.cull = Graphics::CullMode::Off;
		options.state.depthWrite = false;
		options.depthTest = camera.drawMode == DrawMode::ShadedWireframe;
		options.surfaceOverlay = options.depthTest;
		lines.Set("lineColor", float4(.025f, .033f, .045f, 1));
		const auto& prepared = lines.Prepare();
		for (auto index : visible)
		{
			const auto& item = scene.items[index];
			const auto object = DescribeObject(item);
			auto edges = item.Edges();
			Graphics::Draw(edges, prepared.program, options, prepared.binding, &object);
		}
	}
}

void Renderer::Cull(Camera& camera, const std::vector<RenderItem>& items, std::vector<size_t>& indices)
{
	Plane planes[6];
	camera.CullingPlanes(planes);
	indices.clear();
	for (size_t i = 0; i < items.size(); ++i)
	{
		auto* object = items[i].component->owner;
		if (object && !(uint32_t(camera.options.mask) & (1u << object->layer))) continue;
		if (!camera.options.culling || items[i].boundsPadding < 0)
		{
			indices.push_back(i);
			continue;
		}
		auto& b = items[i].bounds;
		bool visible = true;
		for (const auto& plane : planes)
		{
			auto n = plane.normal;
			float3 nearest(n.x >= 0 ? b.minPoint.x : b.maxPoint.x, n.y >= 0 ? b.minPoint.y : b.maxPoint.y, n.z >= 0 ? b.minPoint.z : b.maxPoint.z);
			if (plane.IsOnPositiveSide(nearest))
			{
				visible = false;
				break;
			}
		}
		if (RenderTrace::enabled)
		{
			auto reference = b;
			if (visible != camera.ContainsBBox(reference)) throw std::runtime_error("View culling mismatch");
		}
		if (visible) indices.push_back(i);
	}
}

void Renderer::DrawEditor(Camera& lens, float2 dimensions, const RenderScene& scene,
	const std::vector<size_t>& indices, bool clean)
{
	// Scene navigation and picking always use the editor lens. Borrow only the
	// presentation from the main camera, never its transform, viewport or mask.
	auto* main = CameraProperties::Instance()->Main();
	if (!scene.lighting && !main && sceneLighting)
	{
		Draw(lens, dimensions, scene, indices);
		return;
	}
	if (!preview) preview = std::make_unique<Camera>();
	Camera capture;
	auto& view = clean ? capture : *preview;
	view.CopyView(lens);
	auto& settings = view.options;
	settings.profile = RenderProfile::Standard;
	settings.overrideEnvironment = false;
	settings.clear = sceneSky ? CameraOptions::Clear::Skybox : CameraOptions::Clear::SolidColor;
	view.showFog = sceneFog;
	if (!sceneLighting && view.drawMode == DrawMode::Shaded) view.drawMode = DrawMode::Unlit;
	if (main)
	{
		const auto& options = main->camera.options;
		settings.skybox = options.skybox;
		settings.daylight = options.daylight;
		settings.background = options.background;
		settings.overrideQuality = true;
		settings.standardQuality = main->camera.Quality();
		const auto& post = main->camera.EffectivePost();
		settings.post.fogColor = post.fogColor;
		settings.post.fogDensity = post.fogDensity;
		settings.post.fogHeight = post.fogHeight;
		settings.post.fogFalloff = post.fogFalloff;
		if (scenePost && view.drawMode == DrawMode::Shaded)
		{
			settings.post = post;
			settings.profileAsset = options.profileAsset;
			settings.overridePost = options.overridePost;
			settings.postMaterial = options.postMaterial;
			settings.exposure = options.exposure;
			settings.physicalCamera = options.physicalCamera;
			settings.aperture = options.aperture;
			settings.shutterSeconds = options.shutterSeconds;
			settings.iso = options.iso;
			settings.toneMap = options.toneMap;
			settings.autoExposure = options.autoExposure;
			settings.adaptationRate = options.adaptationRate;
			settings.fxaa = options.fxaa;
			settings.samples = options.samples;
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
	const auto& scene = hasLods ? adjusted : source;
	const auto& items = scene.items;
	if (valid) Cull(*owner, items, meshes);
	if (RenderTrace::enabled && valid)
	{
		RenderTrace::counts.candidates += unsigned(items.size());
		RenderTrace::counts.visible += unsigned(meshes.size());
	}
	if (!game && cleanTarget)
	{
		// Captures can have different lenses and dimensions. Never advance the Scene view's LOD history here.
		Camera capture;
		if (!cleanCamera) capture.CopyView(*owner);
		auto& lens = cleanCamera ? *cleanCamera : capture;
		RenderScene selected;
		if (hasLods)
		{
			selected = source;
			selected.SelectLods(lens, lens.Mapping(int(cleanSize.x), int(cleanSize.y)));
		}
		const auto& clean = hasLods ? selected : source;
		if (cleanCamera || valid) Cull(lens, clean.items, cleanMeshes);
		Graphics::BeginTarget(cleanTarget);
		DrawEditor(lens, cleanSize, clean, cleanMeshes, true);
		Graphics::EndTarget();
	}
	auto* pass = std::exchange(overlay, nullptr);
	if (pass && valid) pass->Prepare(*owner, size, scene, meshes);
	frameBuffer->Begin(game && !pass && (!ui || ui->canvases.empty()) && meshes.empty() && !Gizmos::HasGeometry(game));
	if (!game && valid) DrawEditor(*owner, size, source, meshes, false);
	else Draw(*owner, size, scene, meshes);
	if (pass && valid) pass->Draw(*owner, scene, meshes);
	if (ui)
	{
		for (auto& canvas : ui->canvases)
		{
			if (canvas.settings.value("mode", "") == "World")
				ui->renderer.Draw(canvas, int(size.x), int(size.y), *owner);
		}
	}
	Gizmos::Render(game);
	frameBuffer->End();
}
