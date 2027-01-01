#include "ForwardPass.h"
#include "BakedLighting.h"
#include "CameraAsset.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "DynamicIrradiance.h"
#include "GameObject.h"
#include "GraphicsDepth.h"
#include "LightClusters.h"
#include "LiveReflections.h"
#include "Material.h"
#include "PassMaterials.h"
#include "RenderPipeline.h"
#include "SceneLighting.h"
#include "TextureLease.h"
#include "Tools/MathGeoLibUtilities.h"

#include <algorithm>

namespace
{
	Graphics::LightmapBinding ApplyIndirect(
		const RenderScene& scene, const RenderItem& item, Graphics::ObjectData& object, Graphics::Handle* geometry = nullptr)
	{
		return BakedSurface::Bind(scene.lightProbes, item, object, geometry);
	}

	bool InstanceProperties(const RenderItem& item, const Material& material, Graphics::InstanceData& data)
	{
		const std::map<std::string, ShaderValue>& values = item.component->properties.values;
		if (values.empty())
			return true;
		if (values.size() != 1 || !material.HasFeature(ShaderFeature::InstanceColor))
			return false;
		const ShaderProperty* tint = material.FindSemantic("color");
		if (!tint || values.begin()->first != tint->name)
			return false;
		const float4* color = std::get_if<float4>(&values.begin()->second);
		if (!color || color->w < 0)
			return false;
		float4 linear = ShaderValues::ToLinear(*color);
		memcpy(data.tint, linear.ptr(), sizeof data.tint);
		return true;
	}

	bool WritesDepth(const Material* material)
	{
		return material && !material->Transparent() && material->State().depthWrite && !material->HasFeature(ShaderFeature::Decal);
	}

	bool Scatters(const ComponentMeshRenderer& renderer, const Material& material)
	{
		if (!material.HasFeature(ShaderFeature::Subsurface) || !material.State().depthWrite)
			return false;
		return renderer.Property(&material, "subsurface", 1.f) > 0;
	}

	// A plain rough surface has no visible screen reflection to resolve.
	bool IsMatte(const ComponentMeshRenderer& renderer, const Material& material)
	{
		if (!material.HasFeature(ShaderFeature::MaterialRoughness))
			return false;
		return renderer.Property(&material, "roughness", 0.f) >= .7f &&
			renderer.Property(&material, "metallicRoughness", TextureReference{}).id == "white";
	}
}

ForwardPass::ForwardPass(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, bool depth)
	: camera(camera), size(size), scene(scene), visible(visible), depth(depth), standard(camera.Pipeline() != GraphicsPipeline::Polyx)
{
	if (standard && !camera.captureReflection && camera.drawMode == DrawMode::Shaded)
		LiveReflections::Update(camera, scene);
	view = Renderer::DescribeView(camera, size, scene);
	const bool litAir = standard && camera.showFog && camera.environment &&
		(camera.environment->volumetricFog || camera.environment->lightShafts || !camera.environment->localFog.empty());
	if ((!visible.empty() || litAir) && camera.drawMode == DrawMode::Shaded)
	{
		Graphics::GpuTimer timer("shadows");
		ShadowAtlas::Render(camera, scene, visible, view);
	}
	clusters = LightClusters::Build(camera, view, scene.lights);
}

void ForwardPass::Draw(bool includeEmitters)
{
	PrepareSky();
	const RenderPipeline& pipeline = RenderPipeline::For(camera.Pipeline());
	using Input = RenderPipeline::LightingInput;
	const RenderPipeline::LightingInput lighting = depth && !visible.empty() ? pipeline.LightingFor(camera) : Input::None;
	Graphics::Handle prepass = 0;
	if (standard && camera.drawMode == DrawMode::Shaded)
	{
		PrepareWorld();
		prepass = PrepareVisibility(lighting != Input::None, lighting == Input::Surface);
	}
	camera.stats.occlusionActive = inputs.occlusion != 0;
	pipeline.PrepareLighting(camera, scene, view, inputs, lighting == Input::None ? 0 : prepass);
	SelectProbes();
	BindView(false);
	const bool medium = HasMedium();
	if (!medium && visible.empty() && (!includeEmitters || scene.emitters.empty()))
		return;

	if (camera.drawMode != DrawMode::Wireframe)
	{
		DrawOpaque();
		if (includeEmitters)
			QueueEmitters();
		std::ranges::stable_sort(transparent, Before);
		FindSceneReads();
		// Layered receivers also participate in the screen reflection replay, which can
		// resolve both effects from a single snapshot.
		if (screenReflections > 0)
			ReflectScreen();
		else if (!scattering.empty())
			DiffuseSubsurface();
		// Project markings onto opaque receivers first. A refracting surface should
		// see them in the background, regardless of its position in the blend queue.
		// Polyx also writes the eye depth, so its final draw can project onto
		// the same receivers. Probe captures contain only eligible opaque meshes.
		if (depth && !decals.empty())
			ProjectDecals();
		if (medium)
			DrawMedium();
		if (standard)
			CaptureOpaque();
		DrawTransparent();
	}
	if (camera.drawMode == DrawMode::Wireframe || camera.drawMode == DrawMode::ShadedWireframe)
		DrawWireframe();
}

void ForwardPass::PrepareSky()
{
	if (!camera.options.skybox.empty() && camera.drawMode != DrawMode::Unlit)
	{
		CameraAsset* sky = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
		if (sky && sky->problem.empty() && !sky->GetProjectFile().empty())
		{
			environment = sky->Environment(view, camera.environment.get());
			if (!camera.captureReflection)
			{
				fallbackSky = sky;
				if (scene.reflections.empty())
					reflections = sky->Reflections(view);
			}
		}
	}
	if (camera.options.skybox.empty() && camera.options.daylight > 0 && (camera.environment || standard) && camera.drawMode != DrawMode::Unlit)
	{
		const bool fixed = SceneLighting::DescribeSun(camera) == SceneLighting::SkySun::Fixed;
		environment = TextureLease::Builtin(fixed ? "LS_Daylight" : "LS_Clouds");
		view.environment[0] = 1;
		view.environment[2] = .65f * camera.options.daylight;
		view.environment[3] = camera.options.daylight;
		if (camera.environment)
			camera.environment->Apply(view);
	}
	if (!environment.texture)
	{
		view.environment[2] = 0;
		view.environment[3] = 0;
	}
}

// Fog, atmosphere and dynamic indirect light.
void ForwardPass::PrepareWorld()
{
	if (!camera.environment)
	{
		SceneLighting::ApplySun(view, camera);
		return;
	}
	const SceneLighting& lighting = *camera.environment;
	view.fog[0] = camera.showFog ? lighting.fogDensity : 0;
	view.fog[1] = lighting.fogHeight;
	view.fog[2] = lighting.fogFalloff;
	const float4 fog = ShaderValues::ToLinear(float4(lighting.fogColor, 1));
	memcpy(view.fogColor, fog.ptr(), sizeof view.fogColor);
	camera.environment->ApplyWorld(view, camera);
	if (camera.environment->dynamicGI)
	{
		if (!scene.dynamicIrradiance)
			scene.dynamicIrradiance = std::make_shared<DynamicIrradiance>();
		scene.dynamicIrradiance->Bind(scene, *camera.environment, view, Graphics::FrameCount());
	}
}

// Ambient occlusion and contact shadows read the depth of the opaque surfaces.
Graphics::Handle ForwardPass::PrepareVisibility(bool needDepth, bool captureSurface)
{
	const StandardQuality quality = camera.Quality();
	view.occlusion[3] = float(camera.options.debugView);
	view.detail[0] = quality.gtao ? 1.f : 0.f;
	view.detail[2] = quality.softShadows;
	if (depth && !camera.captureReflection && !camera.options.debugView)
		screenReflections = quality.screenReflections;
	if (quality.contactShadows > 0 && view.lightCount[1])
	{
		for (const Graphics::LightData& light : scene.lights)
		{
			if (uint32_t(light.spot[3]) != view.lightCount[1] || light.position[3] != 0)
				continue;
			for (int axis = 0; axis < 3; ++axis)
				view.contactRay[axis] = -light.direction[axis];
			view.detail[1] = quality.contactShadows;
			break;
		}
	}
	const bool filter = quality.ambientOcclusion > 0 || view.detail[1] > 0;
	if (!depth || visible.empty() || (!filter && !needDepth))
		return 0;
	Graphics::GpuTimer timer("visibility");
	const Graphics::Handle prepass = OcclusionDepth(captureSurface);
	if (filter)
	{
		view.occlusion[0] = quality.ambientOcclusion;
		view.occlusion[1] = quality.occlusionRadius;
		view.occlusion[2] = float(quality.occlusionSamples);
		inputs.occlusion = Graphics::FilterOcclusion(prepass, view);
	}
	return prepass;
}

void ForwardPass::SelectProbes()
{
	// Captures sample the sky without recursion.
	if (camera.captureReflection || scene.reflections.empty() || camera.drawMode == DrawMode::Unlit || visible.empty())
		return;
	probes.reserve(visible.size());
	for (uint64_t index : visible)
	{
		const AABB& bounds = scene.items[index].bounds;
		const float3 halfSize = bounds.HalfSize();
		std::array<ComponentReflectionProbe*, 2> pair =
			ReflectionSet::Select(scene, bounds.CenterPoint(), camera.planar.get(), standard, &halfSize);
		// A nearest-center swap within one pair should not split an instance batch.
		if (pair[1] && (pair[1]->priority > pair[0]->priority || (pair[1]->priority == pair[0]->priority && pair[1]->uuid < pair[0]->uuid)))
			std::swap(pair[0], pair[1]);
		probes.push_back(pair);
	}
	UseProbes(probes.front());
}

void ForwardPass::UseProbes(const ReflectionSet::Pair& selected)
{
	activeProbes = selected;
	view.lightCount[2] = selected[0] && selected[1] && selected[0]->priority == selected[1]->priority;
	reflections = ReflectionSet::Bind(selected, view, camera.planar.get(), standard);
	if (!reflections[0].texture && !reflections[1].texture && fallbackSky)
		reflections = fallbackSky->Reflections(view);
}

void ForwardPass::BindProbes(size_t index)
{
	if (probes.empty() || probes[index] == activeProbes)
		return;
	UseProbes(probes[index]);
	BindView();
}

void ForwardPass::BindView(bool resume)
{
	Graphics::SetView(view, clusters, environment, reflections, inputs, resume);
}

bool ForwardPass::HasMedium() const
{
	if (!depth)
		return false;
	const bool fog = view.worldFog[0] > 0 || view.worldFog[2] > 0 || view.localFog[0].centerDensity[3] > 0;
	const bool aerial = view.cloudLayer[3] > 0 && view.worldSky[0] > 0;
	const bool clouds = view.worldFog[3] > 0 && view.cloudLayer[1] > 0 && view.worldSky[1] > 0;
	return fog || aerial || clouds;
}

void ForwardPass::DrawSurface(const RenderItem& item, const MaterialDraw& prepared, SurfaceDraw mode)
{
	Graphics::DrawOptions options;
	options.state = prepared.state;
	options.depthTest = depth;
	Graphics::ObjectData object = Renderer::DescribeObject(item);
	Graphics::Handle geometry = item.Geometry();
	if (mode == SurfaceDraw::Projector)
	{
		options.state.cull = Graphics::CullMode::Front;
		options.state.depthWrite = false;
		options.depthTest = false;
		if (scene.lightProbes && camera.drawMode != DrawMode::Unlit)
			options.lightmap = scene.lightProbes->Bind(object);
	}
	else
	{
		if (mode == SurfaceDraw::Receiver)
		{
			std::shared_ptr<Material> receiver = item.component->GetSharedMaterial();
			options.state.cull = receiver ? receiver->State().cull : Graphics::CullMode::Back;
			options.state.depthWrite = false;
			options.depthEqual = true;
		}
		if (camera.drawMode != DrawMode::Unlit)
			options.lightmap = ApplyIndirect(scene, item, object, &geometry);
	}
	options.mirrored = item.Mirrored(camera);
	Graphics::Draw(geometry, prepared.program, options, prepared.binding, &object);
}

// Shade a visible opaque surface again. Depth equality preserves visibility and MSAA.
void ForwardPass::ReplayReceiver(size_t index)
{
	const RenderItem& item = scene.items[visible[index]];
	std::shared_ptr<Material> material = item.component->GetSharedMaterial();
	BindProbes(index);
	DrawSurface(item, material->PreparePass(ShaderPass::Forward, item.component->properties), SurfaceDraw::Receiver);
}

void ForwardPass::DrawOpaque()
{
	// Shown when an object has no usable material.
	static Material missing("Missing", Shader::error);
	for (size_t i = 0; i < visible.size(); ++i)
	{
		const RenderItem& item = scene.items[visible[i]];
		std::shared_ptr<Material> material = item.component->GetSharedMaterial();
		const bool projector = material && material->HasFeature(ShaderFeature::Decal);
		if (material && material->GetShader() && (projector || material->Transparent()))
		{
			QueueSurface(i, std::move(material), projector);
			continue;
		}
		BindProbes(i);
		const size_t count = material ? DrawInstances(i, *material) : 0;
		const size_t drawn = (std::max)(count, size_t(1));
		if (standard && depth && !camera.captureReflection && material && Scatters(*item.component, *material))
		{
			for (size_t j = 0; j < drawn; ++j)
				scattering.push_back(i + j);
		}
		if (!count)
		{
			Material& surface = material ? *material : missing;
			DrawSurface(item, surface.PreparePass(ShaderPass::Forward, item.component->properties));
		}
		i += drawn - 1;
	}
}

void ForwardPass::QueueSurface(size_t index, std::shared_ptr<Material> material, bool projector)
{
	const RenderItem& item = scene.items[visible[index]];
	std::vector<ForwardPass::Call>& queue = projector ? decals : transparent;
	queue.push_back({&item, std::move(material), nullptr, item.component->sortingLayer, item.component->sortingOrder,
		projector ? 0.f : SightDistance(item.bounds.CenterPoint()), index});
}

void ForwardPass::QueueEmitters()
{
	for (ComponentParticleEmitter* emitter : scene.emitters)
	{
		if (!(uint32_t(camera.options.mask) & (1u << emitter->owner->layer)))
			continue;
		if (emitter->mode == ComponentParticleEmitter::Mode::Solid)
		{
			emitter->Draw(camera, depth);
			continue;
		}
		std::shared_ptr<Material> material = emitter->GetSharedMaterial();
		for (size_t i = 0; i < emitter->ParticleCount(); ++i)
		{
			transparent.push_back(
				{nullptr, material, emitter, emitter->sortingLayer, emitter->sortingOrder, SightDistance(emitter->ParticlePosition(i)), i});
		}
	}
}

void ForwardPass::FindSceneReads()
{
	for (const ForwardPass::Call& call : transparent)
	{
		if (call.emitter)
			readDepth |= call.emitter->softDistance > 0;
		if (!call.material || !call.material->GetShader())
			continue;
		// A replay-only shader does not sample the scene when drawn as transparent.
		if (call.material->HasFeature(ShaderFeature::ReflectionReplay))
			continue;
		const Graphics::Program& program = call.material->GetShader()->Program();
		readColor |= program.readsOpaqueColor;
		readDepth |= program.readsOpaqueDepth;
	}
}

void ForwardPass::DiffuseSubsurface()
{
	Graphics::GpuTimer timer("diffusion");
	const Graphics::SceneInputs snapshot = Graphics::CopyOpaque(true, true);
	if (!snapshot.color && !snapshot.depth)
		return;
	inputs.color = snapshot.color;
	inputs.depth = snapshot.depth;
	if (inputs.color && inputs.depth)
	{
		view.sceneInputs[3] = 1;
		BindView();
		for (uint64_t index : scattering)
			ReplayReceiver(index);
	}
	view.sceneInputs[3] = 0;
	inputs.color = 0;
	BindView();
}

// Copy the opaque scene and build the depth ranges that the reflection rays march through.
bool ForwardPass::PrepareScreenReflections()
{
	const Graphics::SceneInputs snapshot = Graphics::CopyOpaque(true, true);
	if (!snapshot.depth || !snapshot.color)
	{
		if (snapshot.depth || snapshot.color)
			BindView();
		return false;
	}
	inputs.color = snapshot.color;
	inputs.depth = snapshot.depth;
	inputs.hierarchy = Graphics::BuildDepthRange(inputs.depth, view);
	view.detail[3] = inputs.hierarchy ? screenReflections : 0.f;
	view.sceneInputs[3] = scattering.empty() ? 0.f : 1.f;
	BindView();
	return inputs.hierarchy != 0;
}

// Re-evaluate only opaque reflection receivers using their own roughness, displacement and normals.
void ForwardPass::ReflectScreen()
{
	Graphics::GpuTimer timer("ssr");
	for (size_t i = 0; i < visible.size(); ++i)
	{
		ComponentMeshRenderer& renderer = *scene.items[visible[i]].component;
		std::shared_ptr<Material> material = renderer.GetSharedMaterial();
		if (!WritesDepth(material.get()))
			continue;
		Shader* shader = material->GetShader();
		if (!shader)
			continue;
		const bool reflects = shader->Program().readsHierarchy && !IsMatte(renderer, *material);
		if (!reflects && !Scatters(renderer, *material))
			continue;
		if (!inputs.color)
		{
			if (!PrepareScreenReflections() && (!inputs.color || scattering.empty()))
				break;
			readDepth = false;
		}
		if (!inputs.hierarchy && !Scatters(renderer, *material))
			continue;
		ReplayReceiver(i);
	}
	if (!inputs.color)
		return;
	view.detail[3] = 0;
	view.sceneInputs[3] = 0;
	inputs.color = inputs.hierarchy = 0;
	BindView();
}

void ForwardPass::ProjectDecals()
{
	std::ranges::stable_sort(decals, Before);
	for (const ForwardPass::Call& decal : decals)
		ProjectDecal(decal);
}

// Replay only intersecting opaque receivers, using their depth, normals,
// baked UVs and shadow flags. A projector never writes depth.
void ForwardPass::ProjectDecal(const Call& decal)
{
	const float4x4 pose = decal.item->pose.Transposed();
	float4x4 projector = pose;
	if (!projector.Inverse())
		return;
	const float3 half(.5f, .5f, .5f);
	const AABB bounds = MathGeoLibUtilities::AffineBounds(AABB(-half, half), pose);
	std::vector<size_t> receivers;
	bool displaced = false;
	for (size_t i = 0; i < visible.size(); ++i)
	{
		const RenderItem& receiver = scene.items[visible[i]];
		if (receiver.boundsPadding >= 0 && !bounds.Intersects(receiver.bounds))
			continue;
		std::shared_ptr<Material> surface = receiver.component->GetSharedMaterial();
		if (surface && !WritesDepth(surface.get()))
			continue;
		displaced |= receiver.boundsPadding != 0;
		receivers.push_back(i);
	}
	if (receivers.empty())
		return;
	// Material vertex displacement changes the depth written by the mesh.
	// Reconstruct that surface from the completed depth once for the volume.
	if (displaced && !inputs.depth)
	{
		inputs.depth = Graphics::CopyOpaque(false, true).depth;
		if (inputs.depth)
			BindView();
		readDepth = false;
	}
	const bool reconstruct = displaced && inputs.depth;
	MaterialProperties properties = decal.item->component->properties;
	properties.Set("projector", projector);
	properties.Set("projectFromDepth", reconstruct ? 1.f : 0.f);
	const MaterialDraw mark = decal.material->PreparePass(ShaderPass::Forward, properties);
	if (reconstruct)
	{
		BindProbes(decal.index);
		DrawSurface(*decal.item, mark, SurfaceDraw::Projector);
		return;
	}
	for (size_t i : receivers)
	{
		BindProbes(i);
		DrawSurface(scene.items[visible[i]], mark, SurfaceDraw::Receiver);
	}
}

void ForwardPass::DrawMedium()
{
	Graphics::GpuTimer timer("fog");
	if (!inputs.depth)
	{
		inputs.depth = Graphics::CopyOpaque(false, true).depth;
		if (!inputs.depth)
			return;
		BindView();
	}
	static Material medium("Atmosphere", Shader::volume);
	const MaterialDraw& prepared = medium.Prepare();
	Graphics::DrawOptions options;
	options.depthTest = false;
	options.state.depthWrite = false;
	options.state.cull = Graphics::CullMode::Off;
	options.state.blend = Graphics::BlendMode::Premultiplied;
	Graphics::Draw(Graphics::ScreenTriangle(), prepared.program, options, prepared.binding);
	readDepth = false;
}

void ForwardPass::CaptureOpaque()
{
	const bool copyDepth = depth && readDepth;
	if (!readColor && !copyDepth)
		return;
	const Graphics::SceneInputs completed = Graphics::CopyOpaque(readColor, copyDepth);
	if (!completed.color && !completed.depth)
		return;
	inputs.color = completed.color;
	if (completed.depth)
		inputs.depth = completed.depth;
	BindView();
}

void ForwardPass::DrawTransparent()
{
	// Keep instances together until a different emitter or a transparent
	// surface intervenes. Particles on either side of glass must draw separately.
	std::vector<size_t> particles;
	for (size_t i = 0; i < transparent.size();)
	{
		const ForwardPass::Call& call = transparent[i++];
		// Refractive draws can read earlier layers, never the active attachment.
		if (i > 1 && standard && inputs.color && call.material && call.material->HasFeature(ShaderFeature::Refraction))
		{
			const Graphics::SceneInputs background = Graphics::CopyOpaque(true, false);
			if (background.color)
			{
				inputs.color = background.color;
				BindView();
			}
		}
		if (!call.emitter)
		{
			BindProbes(call.index);
			DrawSurface(*call.item, call.material->PreparePass(ShaderPass::Forward, call.item->component->properties));
			continue;
		}
		particles.clear();
		particles.push_back(call.index);
		while (i < transparent.size() && transparent[i].emitter == call.emitter)
			particles.push_back(transparent[i++].index);
		call.emitter->Draw(camera, depth, particles);
	}
}

void ForwardPass::DrawWireframe()
{
	static Material lines("Wireframe", Shader::debug);
	Graphics::DrawOptions options;
	options.lines = true;
	options.state.cull = Graphics::CullMode::Off;
	options.state.depthWrite = false;
	options.depthTest = camera.drawMode == DrawMode::ShadedWireframe;
	options.surfaceOverlay = options.depthTest;
	lines.Set("lineColor", float4(.025f, .033f, .045f, 1));
	const MaterialDraw& prepared = lines.Prepare();
	for (uint64_t index : visible)
	{
		const RenderItem& item = scene.items[index];
		const Graphics::ObjectData object = Renderer::DescribeObject(item);
		Graphics::Draw(item.Edges(), prepared.program, options, prepared.binding, &object);
	}
}

// Keep scene order for equal-depth fragments. Only adjacent draws with the same
// asset, geometry, winding and shader can share the instance buffer.
size_t ForwardPass::DrawInstances(size_t first, Material& material)
{
	const RenderItem& item = scene.items[visible[first]];
	if (item.component->skinIndex >= 0 || item.visualPose || first + 1 == visible.size())
		return 0;
	if (scene.items[visible[first + 1]].component->GetSharedMaterial().get() != &material)
		return 0;
	Shader* shader = material.GetShader();
	if (!shader || !shader->HasPass(ShaderPass::Instanced))
		return 0;
	const bool mirrored = item.Mirrored(camera);
	const Graphics::Handle geometry = item.Geometry();
	Graphics::LightmapBinding lightmap;
	instances.clear();
	for (size_t i = first; i < visible.size() && instances.size() < Graphics::maxInstances; ++i)
	{
		if (!probes.empty() && probes[i] != probes[first])
			break;
		const RenderItem& next = scene.items[visible[i]];
		if (next.component->skinIndex >= 0 || next.visualPose || next.component->GetSharedMaterial().get() != &material ||
			next.Geometry() != geometry || next.Mirrored(camera) != mirrored)
			break;
		Graphics::InstanceData data;
		if (!InstanceProperties(next, material, data))
			break;
		data.object = Renderer::DescribeObject(next);
		if (camera.drawMode != DrawMode::Unlit)
		{
			if (next.component->lightmap && next.component->lightmap->SplitVertices())
				break;
			Graphics::LightmapBinding binding = ApplyIndirect(scene, next, data.object);
			if (!instances.empty() && binding != lightmap)
				break;
			lightmap = binding;
		}
		instances.push_back(data);
	}
	if (instances.size() < 2)
		return 0;
	const MaterialDraw prepared = material.PreparePass(ShaderPass::Instanced, {});
	Graphics::DrawOptions options;
	options.state = prepared.state;
	options.depthTest = depth;
	options.mirrored = mirrored;
	options.instances = uint32_t(instances.size());
	options.lightmap = lightmap;
	Graphics::Draw(geometry, prepared.program, options, prepared.binding, nullptr, instances.data());
	return instances.size();
}

Graphics::Handle ForwardPass::OcclusionDepth(bool captureSurface)
{
	Graphics::Handle target = 0;
	// Write depth-only receivers first, leaving the cleared normal behind.
	// A nearer captured surface replaces both depth and normal. A farther one
	// fails the depth test, so its roughness cannot leak through the foreground.
	auto draw = [&](bool surface)
	{
		PassMaterials materials(surface ? ShaderPass::Capture : ShaderPass::Depth);
		for (uint64_t index : visible)
		{
			const RenderItem& item = scene.items[index];
			std::shared_ptr<Material> material = item.component->GetSharedMaterial();
			if (!WritesDepth(material.get()))
				continue;
			Shader* shader = material->GetShader();
			if (!shader)
				continue;
			if (captureSurface && shader->HasPass(ShaderPass::Capture) != surface)
				continue;
			if (!surface && !shader->HasPass(ShaderPass::Depth))
				continue;
			if (!target)
			{
				target = Graphics::BeginOcclusionDepth(int(size.x), int(size.y), captureSurface);
				if (!target)
					return false;
				Graphics::SetView(view);
			}
			MaterialDraw pass = materials.Prepare(*material, item.component->properties);
			Graphics::DrawOptions options;
			options.writeAlpha = surface;
			options.maskColor = captureSurface && !surface;
			options.state.cull = material->State().cull;
			options.mirrored = item.Mirrored(camera);
			Graphics::ObjectData object = Renderer::DescribeObject(item);
			Graphics::Draw(item.Geometry(), pass.program, options, pass.binding, &object);
		}
		return true;
	};
	try
	{
		if (draw(false) && captureSurface)
			draw(true);
	}
	catch (...)
	{
		if (target)
			Graphics::EndOcclusionDepth();
		throw;
	}
	if (target)
		Graphics::EndOcclusionDepth();
	return target;
}

// Sort along the sight line. Lateral movement alone must not reorder overlapping panes.
float ForwardPass::SightDistance(const float3& center) const
{
	return (center - camera.frustum.pos).Dot(camera.frustum.front);
}

bool ForwardPass::Before(const Call& a, const Call& b)
{
	if (a.layer != b.layer)
		return a.layer < b.layer;
	if (a.order != b.order)
		return a.order < b.order;
	return a.distance > b.distance;
}
