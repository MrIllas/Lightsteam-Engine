#include "Renderer.h"
#include "SceneLighting.h"
#include "RenderPipeline.h"
#include "VisualPick.h"
#include "GraphicsDepth.h"
#include "CameraAsset.h"
#include "PostProfile.h"
#include "Material.h"
#include "PassMaterials.h"
#include "ShaderGlobals.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "ResourceMaterial.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include "ModuleCamera3D.h"
#include "ModuleUI.h"
#include "ComponentUI.h"
#include "RenderTrace.h"
#include "GameTime.h"
#include "TextureLease.h"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <set>

void CameraOptions::ApplyPhysicalLens(PostSettings& settings, const Frustum& lens, int height, float frameSeconds) const
{
	if (!physicalCamera)
		return;
	// Velocity spans one rendered frame. Scale it by how long the shutter
	// stays open. The resolve shader still limits travel to 32 pixels.
	if (frameSeconds > 0)
		settings.motionBlur *= shutterSeconds / frameSeconds;
	else
		settings.motionBlur = 0;
	if (settings.depthOfField <= 0 || lens.type == OrthographicFrustum)
		return;

	// A 24 mm vertical sensor and metre-based world units. The resolve pass
	// multiplies this radius by abs(depth - focus) / depth and caps it at 16 px.
	constexpr float sensorHeight = .024f;
	const float focalLength = sensorHeight / (2 * tanf(lens.verticalFov * .5f));
	const float focus = (std::max)(settings.focusDistance, focalLength + .0001f);
	const float diameter = focalLength * focalLength / (aperture * (focus - focalLength));
	settings.focusDistance = focus;
	settings.depthOfField *= diameter * height / (2 * sensorHeight * 16);
}

struct MotionHistory
{
	struct Object
	{
		float4x4 pose = float4x4::identity;
		Graphics::MotionStream stream;
		MotionInputs inputs;
		uint64_t frame = 0, revision = 0;
		const ResourceMesh* mesh = nullptr;
		const Shader* shader = nullptr;
		std::string id;

		~Object()
		{
			Graphics::Destroy(stream.previous);
		}
	};

	std::unordered_map<const ComponentMeshRenderer*, Object> objects;
	float4x4 projection = float4x4::identity;
	Graphics::CameraFinish finish;
	CameraLens lens;
	std::string skybox;
	float2 skyScale = float2::zero;
	uint64_t frame = 0;
	int width = 0, height = 0;
	float time = 0;
	bool stopped = true;

	~MotionHistory()
	{
		Graphics::Destroy(finish.previous);
		Graphics::Destroy(finish.output);
	}
};

namespace
{
	float2 SkyScale(const Camera& camera)
	{
		const CameraLens& lens = camera.frustum;
		if (lens.type != OrthographicFrustum)
			return float2(tanf(lens.horizontalFov * .5f), tanf(lens.verticalFov * .5f));
		const float height = camera.environment ? .57735027f : 0;
		return float2(height * lens.orthographicWidth / lens.orthographicHeight, height);
	}

	void DrawSkyMaterial(const Camera& camera)
	{
		CameraAsset* asset = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
		const bool daylight = camera.options.skybox.empty() && camera.options.daylight > 0 &&
			(camera.environment || camera.Pipeline() != GraphicsPipeline::Polyx);
		if (!daylight && (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()))
			return;
		static Material neutral("Daylight", Shader::skybox);
		if (asset && !asset->sky)
			asset->sky = std::make_unique<Material>("Skybox", Shader::skybox);
		Material& material = daylight ? neutral : *asset->sky;
		const nlohmann::ordered_json* settings = daylight ? nullptr : &asset->Settings();
		const bool cube = settings && settings->at("type") == 1;
		const bool standard = camera.Pipeline() != GraphicsPipeline::Polyx;
		const SceneLighting::SkySun sun = SceneLighting::DescribeSun(camera);
		for (std::string key : {"panorama", "front", "back", "left", "right", "top", "bottom"})
		{
			if ((key == "panorama") == cube)
				continue;
			if (daylight)
			{
				material.Set("panorama", TextureReference{sun == SceneLighting::SkySun::Fixed ? "LS_Daylight" : "LS_Clouds"});
				break;
			}
			std::string id = settings->at(key).get<std::string>();
			if (!ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str()))
				return;
			material.Set(cube ? key + "Face" : key, TextureReference{id});
		}
		if (asset && !asset->triangle)
		{
			const Graphics::VertexData corners[] = {{{-1, -1, 0}}, {{3, -1, 0}}, {{-1, 3, 0}}};
			asset->triangle = Graphics::CreateMesh(corners, 3, nullptr, 0);
		}
		const CameraLens& f = camera.frustum;
		const float2 scale = SkyScale(camera);
		material.Set("across", float4(f.WorldRight() * scale.x, 0));
		material.Set("vertical", float4(f.up * scale.y, 0));
		const float3 shift = f.WorldRight() * (2 * scale.x * camera.jitter.x) + f.up * (2 * scale.y * camera.jitter.y);
		material.Set("forwardRay", float4(f.front - shift, 0));
		float angle = 0;
		float4 color(1, 1, 1, 1);
		float intensity = camera.options.daylight;
		if (settings)
		{
			std::array<float, 3> tint = settings->at("tint").get<std::array<float, 3>>();
			color = ShaderValues::ToLinear(float4(tint[0], tint[1], tint[2], 1));
			intensity = settings->at("exposure").get<float>();
			angle = math::DegToRad(settings->at("rotation").get<float>());
		}
		if (camera.environment)
		{
			angle += math::DegToRad(camera.environment->rotation);
			intensity *= camera.environment->exposure;
			color = color.Mul(ShaderValues::ToLinear(float4(camera.environment->tint, 1)));
		}
		material.Set("sunRay", float4(camera.sunDirection, float(sun)));
		material.Set("sunColor", float4(camera.sunColor, 0));
		material.Set("skyOrigin", float4(f.pos, 1));
		material.Set("cloudLayer", standard && camera.environment ? camera.environment->CloudLayer() : float4(0, 0, 0, 0));
		material.Set("atmosphereParams",
			standard && camera.environment ? camera.environment->SkyParameters(GameTime::RenderTime()) : float4(0, 0, 0, 0));
		material.Set("skyTint", color * (intensity * camera.preExposure));
		material.Set("skyParams", float4(cosf(angle), sinf(angle), float(cube), 0));
		const MaterialDraw& prepared = material.Prepare();
		Graphics::DrawOptions options;
		options.depthTest = false;
		options.state.cull = Graphics::CullMode::Off;
		Graphics::Draw(daylight ? Graphics::ScreenTriangle() : asset->triangle, prepared.program, options, prepared.binding);
	}

	using Clear = CameraOptions::Clear;

	struct View
	{
		Camera* camera;
		const RenderPipeline* pipeline;
		CameraMapping mapping;
		bool layer = false;
		bool share = false;
		bool opaqueBase = false;
		bool multiply = false;
		// This camera asks for the scene's effects.
		bool effects = false;
		// The first camera that draws over a finished picture. The effects below it already ran.
		bool clean = false;
		bool fxaa = false;
		bool temporal = false, dynamic = false;
		float preExposure = 1;
		float frameSeconds = 0;
		int samples = 1;
		PostSettings post;
		// The full-screen materials before and after the built-in effects.
		std::vector<std::shared_ptr<Material>> materials, finalMaterials;
	};

	std::vector<std::shared_ptr<Material>> LoadEffects(const std::vector<std::string>& ids)
	{
		std::vector<std::shared_ptr<Material>> result;
		for (const std::string& id : ids)
		{
			ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
			std::shared_ptr<Material> material = asset ? asset->Get() : nullptr;
			if (material)
				result.push_back(std::move(material));
		}
		return result;
	}

	// A camera without effects still applies the exposure of its physical lens settings.
	void PlanEffects(View& view, bool effects)
	{
		view.post = {};
		view.materials.clear();
		view.finalMaterials.clear();
		view.preExposure = 1;
		if (effects)
		{
			const PostProfile& profile = *view.camera->effects;
			view.post = profile.settings;
			view.materials = LoadEffects(profile.materials);
			view.finalMaterials = LoadEffects(profile.finalMaterials);
		}
		view.pipeline->PlanPost(*view.camera, view.post, view.preExposure);
	}

	bool Overlaps(CameraRect a, CameraRect b)
	{
		return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
	}

	bool Contains(CameraRect outer, CameraRect inner)
	{
		return outer.x <= inner.x && outer.y <= inner.y && outer.x + outer.width >= inner.x + inner.width &&
			outer.y + outer.height >= inner.y + inner.height;
	}

	bool CanShare(const View& a, const View& b)
	{
		const CameraMapping& x = a.mapping;
		const CameraMapping& y = b.mapping;
		if (a.pipeline != b.pipeline || !Contains(x.output, y.output) || !Contains(y.output, x.output) || !Contains(x.content, y.content) ||
			!Contains(y.content, x.content))
			return false;
		// Different Polyx crops can address different locations in the shared depth image.
		return a.pipeline->SharesGrid() || (x.width == y.width && x.height == y.height && x.crop.Equals(y.crop, 1e-6f));
	}

	// Puts a Preserve overlay into the layer of the view below it. A view that would draw straight
	// to the output moves into a layer first, so that the effects of the overlay reach it too.
	bool JoinLayer(std::vector<View>& views, size_t index)
	{
		View& view = views[index];
		View& prior = views[index - 1];
		// A multiply blend needs its actual destination in this layer.
		if ((view.multiply && !prior.opaqueBase) || !CanShare(prior, view))
			return false;
		if (!prior.layer)
		{
			if (prior.camera->options.clear == Clear::Preserve && index > 1 && !JoinLayer(views, index - 1))
				return false;
			prior.layer = true;
		}
		if (view.pipeline->SharesGrid())
		{
			// Keep the overlay's transform and lens, but use one sample grid.
			view.mapping.width = view.mapping.columns = prior.mapping.width;
			view.mapping.height = view.mapping.rows = prior.mapping.height;
		}
		view.layer = view.share = true;
		view.opaqueBase = prior.opaqueBase;
		view.samples = prior.samples;
		view.fxaa = prior.fxaa;
		return true;
	}

	// The effects run once, right after the last camera that asks for them. Cameras above it stay clean.
	void PlaceEffects(std::span<View> stack)
	{
		View& base = stack.front();
		size_t finished = stack.size();
		while (finished && !stack[finished - 1].effects)
			--finished;
		// The lens and exposure of a shared picture come from its first camera.
		if (finished && !base.effects)
			PlanEffects(base, true);
		for (size_t i = 1; i < stack.size(); ++i)
		{
			View& view = stack[i];
			if (!finished || i < finished)
			{
				view.preExposure = base.preExposure;
				continue;
			}
			// The picture below is ready for display. Expose this camera while it draws.
			view.clean = i == finished;
			// A final material has already sampled the filtered picture. Do not filter it twice.
			if (!base.finalMaterials.empty())
				view.fxaa = false;
			view.preExposure = std::exp2(view.post.exposure);
			view.post = {};
		}
	}

	const RenderScene& VisualScene(const View& view, const RenderScene& scene, RenderScene& adjusted)
	{
		const bool prepared = view.pipeline->PrepareScene(*view.camera, view.mapping, scene, adjusted);
		const bool lods = scene.HasLods();
		if (!prepared && !lods)
			return scene;
		if (!prepared)
			adjusted = scene;
		if (lods)
			adjusted.SelectLods(*view.camera, view.mapping);
		return adjusted;
	}

	enum class OverlayContent
	{
		Empty,
		Independent,
		Multiply
	};

	OverlayContent InspectOverlay(const View& view, const RenderScene& scene)
	{
		Camera raster;
		raster.CopyView(*view.camera);
		raster.rasterMapping = view.mapping;
		raster.frustum = view.mapping.draw;
		std::vector<size_t> visible;
		RenderScene adjusted;
		const RenderScene& visual = VisualScene(view, scene, adjusted);
		Renderer::Cull(raster, visual.items, visible);
		for (uint64_t index : visible)
		{
			std::shared_ptr<Material> material = visual.items[index].component->GetSharedMaterial();
			if (material && material->State().blend == Graphics::BlendMode::Multiply)
				return OverlayContent::Multiply;
		}
		if (!visible.empty() || view.camera->picking)
			return OverlayContent::Independent;
		for (ComponentParticleEmitter* emitter : scene.emitters)
		{
			if (uint32_t(raster.options.mask) & (1u << emitter->owner->layer))
				return OverlayContent::Independent;
		}
		return OverlayContent::Empty;
	}

	std::vector<View> PlanStack(std::vector<Camera*>& cameras, int width, int height, const RenderScene& scene)
	{
		std::ranges::stable_sort(cameras, {}, [](Camera* c)
		{
			return c->options.depth;
		});
		std::vector<View> views;
		views.reserve(cameras.size());
		std::vector<std::pair<size_t, size_t>> links;
		for (Camera* camera : cameras)
		{
			camera->standardStack = false;
			camera->SyncGraphicsProfile();
			const StandardQuality quality = camera->Quality();
			const float milliseconds = quality.dynamicResolution ? Graphics::GpuMilliseconds("frame") : 0;
			camera->AdaptResolution(milliseconds, Graphics::FrameCount() + 1);
			camera->Fit(width, height);
			camera->TrackTurn(Graphics::FrameCount() + 1);
			// The Scene view brings its own selection of the effects.
			if (!camera->sceneView)
				camera->effects = scene.effects;
			views.push_back({camera, &RenderPipeline::For(camera->Pipeline()), camera->Mapping(width, height)});
			View& view = views.back();
			const CameraOptions& options = camera->options;
			view.effects = options.postProcessing && camera->effects && camera->effects->Active();
			view.dynamic = milliseconds > 0;
			PlanEffects(view, view.effects);
			camera->postEffects = view.materials;
			camera->postEffects.insert(camera->postEffects.end(), view.finalMaterials.begin(), view.finalMaterials.end());
			view.fxaa = quality.antiAliasing == 1;
			view.samples = (std::max)(1, quality.antiAliasing);
			view.temporal = quality.temporalUpscaling && !options.debugView;
			const bool scaled = view.mapping.width != view.mapping.content.width || view.mapping.height != view.mapping.content.height;
			view.layer = view.temporal || view.samples > 1 || view.mapping.pixelated || scaled || view.fxaa || view.post.Enabled() ||
				!view.materials.empty() || !view.finalMaterials.empty();
			// A multiply blend requires the existing destination, not a transparent
			// scratch layer. Keep its ordered camera stack on the output image.
			view.opaqueBase = options.clear == Clear::SolidColor || options.clear == Clear::Skybox;
			if (!view.opaqueBase)
			{
				OverlayContent content = InspectOverlay(view, scene);
				// An empty camera can still ask for effects on the picture below it.
				const View* prior = views.size() > 1 ? &views[views.size() - 2] : nullptr;
				const bool finishes = view.effects && prior && !prior->effects && CanShare(*prior, view);
				if (content == OverlayContent::Empty && options.clear == Clear::Preserve && !finishes)
				{
					// No color or depth writes. This camera cannot force an earlier
					// camera out of its HDR layer, regardless of its settings.
					camera->stats = {};
					camera->ResetExposure();
					camera->motion.reset();
					camera->gradingLut.reset();
					views.pop_back();
					continue;
				}
				view.multiply = content == OverlayContent::Multiply;
				if (view.layer && view.multiply)
					camera->standardStack = true;
			}
			if (options.clear != Clear::Preserve)
				continue;

			// A full-coverage depth producer hides older producers. Partial viewports may
			// depend on more than one earlier camera, including a previous Preserve.
			size_t i = views.size() - 1;
			for (size_t j = i; j > 0;)
			{
				View& prior = views[--j];
				if (!Overlaps(view.mapping.output, prior.mapping.output))
					continue;
				links.emplace_back(i, j);
				if (view.layer || prior.layer)
					camera->standardStack = j + 1 != i || !JoinLayer(views, i);
				if (Contains(prior.mapping.output, view.mapping.output))
					break;
			}
		}

		// Incompatible depth-sharing views must all use the same output-depth image.
		bool changed = true;
		while (changed)
		{
			changed = false;
			for (std::pair<uint64_t, uint64_t> iEntry : links)
			{
				uint64_t& i = iEntry.first;
				uint64_t& j = iEntry.second;
				bool& a = views[i].camera->standardStack;
				bool& b = views[j].camera->standardStack;
				if (a == b)
					continue;
				a = b = true;
				changed = true;
			}
		}
		CameraProperties* properties = CameraProperties::Instance();
		for (View& view : views)
		{
			if (view.camera->standardStack)
			{
				view.mapping = view.camera->Mapping(width, height);
				view.layer = view.share = false;
			}
			if (view.camera != &properties->gameView)
				continue;
			for (ComponentCamera* source : properties->gameCameras)
			{
				if (source && source->token == properties->boundToken)
				{
					source->camera.standardStack = view.camera->standardStack;
					source->camera.effects = view.camera->effects;
				}
			}
		}
		// Preserve overlays read the base depth in place. Keep the entire linked
		// group on one native grid so no reduced camera also resamples the overlay.
		for (size_t first = 0; first < views.size();)
		{
			size_t end = first + 1;
			while (end < views.size() && views[end].share)
				++end;
			const View& base = views[first];
			if (end > first + 1 && (base.temporal || base.camera->Quality().dynamicResolution))
			{
				for (size_t i = first; i < end; ++i)
				{
					CameraMapping& mapping = views[i].mapping;
					mapping.width = mapping.columns = mapping.content.width;
					mapping.height = mapping.rows = mapping.content.height;
					views[i].dynamic = false;
					views[i].temporal = false;
				}
			}
			if (base.layer)
				PlaceEffects({views.begin() + first, views.begin() + end});
			first = end;
		}
		return views;
	}

	bool Continuous(const MotionHistory& history, const CameraMapping& mapping, uint64_t frame)
	{
		const CameraLens& lens = mapping.draw;
		const CameraLens& old = history.lens;
		if (!history.frame || history.frame + 1 != frame || history.stopped != GameTime::IsStopped() ||
			history.width != mapping.content.width || history.height != mapping.content.height || old.positiveZ != lens.positiveZ ||
			old.type != lens.type || old.nearPlaneDistance != lens.nearPlaneDistance || old.farPlaneDistance != lens.farPlaneDistance)
			return false;
		const bool ortho = lens.type == OrthographicFrustum;
		const float span = ortho ? lens.orthographicHeight : lens.verticalFov;
		const float previous = ortho ? old.orthographicHeight : old.verticalFov;
		const float limit = ortho ? span : 5.f;
		return span < previous * 1.3f && previous < span * 1.3f && lens.front.Dot(old.front) > .85f && lens.up.Dot(old.up) > .85f &&
			lens.pos.DistanceSq(old.pos) < limit * limit;
	}

	void ReprojectSky(const Camera& raster, MotionHistory& history, Graphics::CameraFinish& finish)
	{
		const CameraOptions& options = raster.options;
		const bool sky = options.clear == Clear::Skybox && (!options.skybox.empty() || options.daylight > 0);
		const float2 scale = sky ? SkyScale(raster) : float2::zero;
		const float2 old = history.skyScale;
		if (finish.historyValid && options.skybox == history.skybox && scale.x > 0 && scale.y > 0 && old.x > 0 && old.y > 0)
		{
			// Project the unjittered sky ray into the old lens. Translation has no
			// effect at infinity, even when the scene uses an orthographic camera.
			const CameraLens& lens = raster.frustum;
			const CameraLens& last = history.lens;
			const float3 axes[] = {last.WorldRight() / old.x, last.up / old.y, last.front};
			for (int i = 0; i < 3; ++i)
			{
				float (&row)[4] = finish.skyReprojection[i];
				row[0] = axes[i].Dot(lens.WorldRight()) * scale.x;
				row[1] = axes[i].Dot(lens.up) * scale.y;
				row[2] = axes[i].Dot(lens.front);
			}
		}
		history.skyScale = scale;
		history.skybox = options.skybox;
	}

	void DrawMotion(
		View& view, Camera& raster, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, Graphics::CameraFinish& finish)
	{
		const CameraMapping& mapping = view.mapping;
		Graphics::GpuTimer timer("vectors");
		finish.vectors = Graphics::BeginMotion(mapping.content.width, mapping.content.height);
		if (!finish.vectors)
		{
			view.camera->motion.reset();
			return;
		}
		std::vector<Graphics::MotionStream*> streams;
		try
		{
			Camera& owner = *view.camera;
			if (!owner.motion)
				owner.motion = std::make_shared<MotionHistory>();
			MotionHistory& history = *owner.motion;
			const uint64_t frame = Graphics::FrameCount() + 1;
			const bool continuous = Continuous(history, mapping, frame);
			if (continuous)
			{
				view.frameSeconds = GameTime::IsStopped() ? GameTime::RenderTime() - history.time : GameTime::GetDeltaTime();
			}
			finish.temporal = view.temporal;
			finish.previousScale = history.finish.preExposure;
			finish.historyValid = continuous && history.finish.temporal;
			if (view.temporal)
			{
				ReprojectSky(raster, history, finish);
				finish.previous = history.finish.output;
				finish.output = history.finish.previous;
				// A centered eight-sample Halton sequence, in source pixel units.
				constexpr float offsets[][2] = {{0, -.16667f}, {-.25f, .16667f}, {.25f, -.38889f}, {-.375f, -.05556f}, {.125f, .27778f},
					{-.125f, -.27778f}, {.375f, .05556f}, {-.4375f, .38889f}};
				const float (&j)[2] = offsets[frame % std::size(offsets)];
				if (finish.historyValid)
				{
					finish.jitterX = (j[0] + .0546875f) / size.x;
					finish.jitterY = j[1] / size.y;
					raster.jitter = float2(finish.jitterX, finish.jitterY);
				}
			}
			else
			{
				Graphics::Destroy(history.finish.previous);
				Graphics::Destroy(history.finish.output);
				history.finish = {};
			}
			// Both projections use this frame's jitter. A stationary surface has zero velocity.
			Graphics::ViewData current = Renderer::DescribeView(raster, size, scene);
			Graphics::SetView(current);
			PassMaterials motion(ShaderPass::Motion);
			float4x4 previous = history.projection;
			for (int i = 0; i < 4; ++i)
			{
				previous[i][0] += 2 * raster.jitter.x * previous[i][3];
				previous[i][1] += 2 * raster.jitter.y * previous[i][3];
			}
			for (uint64_t index : visible)
			{
				const RenderItem& item = scene.items[index];
				std::shared_ptr<Material> material = item.component->GetSharedMaterial();
				// A projected marking follows receiver motion, not the projector volume.
				if (material && material->HasFeature(ShaderFeature::Decal))
					continue;
				Shader* shader = material ? material->GetShader() : nullptr;
				const Graphics::Handle geometry = item.Geometry();
				const bool skinned = item.component->skinIndex >= 0;
				Graphics::ObjectData object = Renderer::DescribeObject(item);
				Graphics::DrawOptions options;
				options.writeAlpha = true;
				options.mirrored = item.Mirrored(raster);
				if (!shader || !shader->HasPass(ShaderPass::Motion))
				{
					// Even a transparent shader without a motion pass can hide the surface
					// behind it. Mark the mesh footprint invalid instead of inheriting its motion.
					static Material invalid("Invalid motion", Shader::debug);
					invalid.Set("lineColor", float4(0, 0, 0, 0));
					const MaterialDraw& mask = invalid.Prepare();
					options.state.cull = Graphics::CullMode::Off;
					Graphics::Draw(geometry, mask.program, options, mask.binding, &object);
					continue;
				}
				MotionHistory::Object& last = history.objects[item.component];
				const MaterialDraw pass = motion.Prepare(*material, item.component->properties, &last.inputs);
				options.state.cull = pass.state.cull;
				// The nearest blended layer has motion of its own. Its history
				// contains the background too, so mark it for reactive filtering.
				if (material->Transparent())
					object.settings[3] = -1;
				if (continuous && last.inputs.same && last.frame + 1 == frame && last.mesh == item.component->Resource() &&
					last.shader == shader && last.revision == shader->Revision() && last.id == item.component->uuid &&
					(skinned ? last.stream.previous != 0 : last.stream.current == geometry))
				{
					const float4x4 mvp = last.pose * previous;
					memcpy(object.previousMVP, mvp.ptr(), sizeof object.previousMVP);
					object.settings[2] = history.time;
					if (skinned)
						options.previousGeometry = last.stream.previous;
				}
				Graphics::Draw(geometry, pass.program, options, pass.binding, &object);
				if (skinned && last.frame != frame)
					streams.push_back(&last.stream);
				last.stream.current = geometry;
				last.pose = item.pose;
				last.frame = frame;
				last.id = item.component->uuid;
				last.mesh = item.component->Resource();
				last.shader = shader;
				last.revision = shader->Revision();
			}
			for (ComponentParticleEmitter* emitter : scene.emitters)
				emitter->Draw(raster, true, {}, true);
			std::erase_if(history.objects, [frame](const std::pair<const ComponentMeshRenderer* const, MotionHistory::Object>& pair)
			{
				return pair.second.frame != frame;
			});
			memcpy(history.projection.ptr(), current.viewProjection, sizeof current.viewProjection);
			for (int i = 0; i < 4; ++i)
			{
				history.projection[i][0] -= 2 * raster.jitter.x * history.projection[i][3];
				history.projection[i][1] -= 2 * raster.jitter.y * history.projection[i][3];
			}
			history.lens = mapping.draw;
			history.width = mapping.content.width;
			history.height = mapping.content.height;
			history.frame = frame;
			history.time = current.time[1];
			history.stopped = GameTime::IsStopped();
		}
		catch (...)
		{
			Graphics::EndMotion({});
			throw;
		}
		Graphics::EndMotion(streams);
	}

	bool DrawInk(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, int layerMask, unsigned& id)
	{
		// Two 11-bit halves reserve two bits for the style and index zero for background.
		if (visible.empty() || visible.size() >= (1u << 20) - id || !Graphics::BeginInk())
			return false;
		try
		{
			Graphics::ViewData view = Renderer::DescribeView(camera, size, scene);
			view.style[2] = 1;
			view.revealControl[0] = 0;
			Graphics::SetView(view);
			static Material fallback("Solid ink", Shader::selection);
			for (size_t index : visible)
			{
				const RenderItem& item = scene.items[index];
				std::shared_ptr<Material> material = item.component->GetSharedMaterial();
				if (material && (material->Transparent() || material->HasFeature(ShaderFeature::Decal)))
					continue;
				Shader* shader = material ? material->GetShader() : nullptr;
				MaterialDraw mask;
				if (shader && shader->HasPass(ShaderPass::Capture))
					mask = material->PreparePass(ShaderPass::Capture, item.component->properties);
				else
					mask = fallback.Prepare();
				Graphics::ObjectData object = Renderer::DescribeObject(item);
				// Excluded surfaces still write depth so they occlude the selected layers.
				const GameObject* owner = item.component->owner;
				const int layer = owner ? owner->layer : 0;
				const bool selected = (uint32_t(layerMask) & (1u << layer)) != 0;
				const int ink = selected ? item.component->ink : 1;
				object.settings[3] = float((++id << 2) | ink);
				Graphics::DrawOptions options;
				options.state.cull = material ? material->State().cull : mask.state.cull;
				options.mirrored = item.Mirrored(camera);
				Graphics::Draw(item.Geometry(), mask.program, options, mask.binding, &object);
			}
		}
		catch (...)
		{
			Graphics::EndInk();
			throw;
		}
		Graphics::EndInk();
		return true;
	}

	void GameplayVisibility(const Camera& camera, const RenderScene& scene, const std::vector<size_t>& visible)
	{
		for (size_t index : visible)
		{
			const RenderItem& item = scene.items[index];
			GameObject* object = item.component->owner;
			if (!object || !object->parent || item.component->skinIndex < 0)
				continue;
			if (ComponentAnimator* animator = object->parent->GetComponent<ComponentAnimator>(ANIMATOR))
			{
				float distance = item.bounds.CenterPoint().Distance(camera.frustum.pos);
				if (!animator->visible || distance < animator->distance)
					animator->distance = distance;
				animator->visible = true;
			}
		}
	}

	void RasterCamera(Camera& raster, const View& view)
	{
		raster.CopyView(*view.camera);
		raster.rasterMapping = view.mapping;
		raster.shadowHistory = view.camera->shadowHistory;
		raster.planar = view.camera->planar;
		raster.frustum = view.mapping.draw;
		raster.position = raster.frustum.pos;
	}

	struct Feed
	{
		CameraAsset* asset = nullptr;
		std::vector<Camera*> views;
		ModuleUI* ui = nullptr;
		std::vector<UI::Canvas*> canvases;
		std::set<Feed*> inputs;
		int index = -1, low = -1;
		bool pending = false;
	};

	void ScheduleCanvases(ModuleUI& ui, const std::set<std::string>& owned, std::map<std::string, Feed>& feeds)
	{
		std::set<std::string> conflicts;
		for (UI::Canvas& canvas : ui.canvases)
		{
			nlohmann::ordered_json& settings = canvas.settings;
			if (settings.value("mode", "") != "Texture")
				continue;
			std::string id = settings.value("target", "");
			CameraAsset* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
			if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty())
				continue;
			bool camera = owned.contains(id);
			bool overlay = settings.value("overlayCamera", false);
			if (asset->Settings().at("generator") != "" || camera != overlay || (!camera && feeds.contains(id)))
			{
				if (conflicts.insert(id).second && !ui.textureConflicts.contains(id))
				{
					LOG(LOG_TYPE::ATTENTION,
						"Texture canvas skipped for %s. Use one writer or enable Overlay Camera with an active target camera.", id.c_str());
				}
				continue;
			}
			// A manual or interval camera owns its target even when it is not due.
			if (camera && !feeds.contains(id))
				continue;
			Feed& feed = feeds[id];
			feed.asset = asset;
			feed.ui = &ui;
			feed.canvases.push_back(&canvas);
		}
		ui.textureConflicts = std::move(conflicts);
	}

	void DrawFeed(Feed& feed, const RenderScene& scene)
	{
		const nlohmann::ordered_json& data = feed.asset->Settings();
		int width = data.at("width");
		int height = data.at("height");
		if (!feed.views.empty())
			Renderer::DrawStack(feed.views, width, height, scene, data.at("depthBuffer"));
		if (feed.canvases.empty())
			return;
		const float empty[4]{};
		bool clear = feed.views.empty();
		Graphics::Viewport(0, 0, width, height, clear ? empty : nullptr, clear);
		Graphics::SetWriteCoverage(true);
		Camera fallback;
		Camera& camera = clear ? fallback : *feed.views.front();
		for (UI::Canvas* canvas : feed.canvases)
			feed.ui->renderer.Draw(*canvas, width, height, camera);
		Graphics::SetWriteCoverage(false);
	}

	// Publish a strongly connected group only after every member has drawn.
	// Within the group all samples therefore come from the previous images.
	void RenderGroup(Feed& feed, const RenderScene& scene, std::vector<Feed*>& stack, int& next, uint64_t frame)
	{
		feed.index = feed.low = next++;
		stack.push_back(&feed);
		feed.pending = true;
		for (Feed* input : feed.inputs)
		{
			if (input->index < 0)
			{
				RenderGroup(*input, scene, stack, next, frame);
				feed.low = (std::min)(feed.low, input->low);
			}
			else if (input->pending)
				feed.low = (std::min)(feed.low, input->index);
		}
		if (feed.low != feed.index)
			return;
		std::vector<Feed*>::iterator start = std::find(stack.begin(), stack.end(), &feed);
		for (std::vector<Feed*>::iterator it = start; it != stack.end(); ++it)
		{
			Feed& group = **it;
			Graphics::Handle image = group.asset->NextImage();
			if (!image)
				continue;
			Graphics::BeginTarget(image);
			try
			{
				DrawFeed(group, scene);
			}
			catch (...)
			{
				Graphics::SetWriteCoverage(false);
				Graphics::EndTarget();
				throw;
			}
			Graphics::EndTarget();
		}
		for (std::vector<Feed*>::iterator it = start; it != stack.end(); ++it)
		{
			(*it)->pending = false;
			if ((*it)->asset->problem.empty())
				(*it)->asset->Publish(frame);
		}
		stack.erase(start, stack.end());
	}
}

void Renderer::DrawSky(const Camera& camera)
{
	Graphics::GpuTimer timer("sky");
	DrawSkyMaterial(camera);
}

void Renderer::RenderFeeds(const std::vector<Camera*>& cameras, const RenderScene& scene, uint64_t frame, ModuleUI* ui)
{
	std::map<std::string, Feed> feeds;
	std::set<std::string> owned;
	for (Camera* camera : cameras)
	{
		std::string& id = camera->options.target;
		CameraAsset* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty())
			continue;
		const nlohmann::ordered_json& data = asset->Settings();
		if (data.at("generator") != "")
		{
			if (camera->requested)
			{
				asset->lastUpdate = 0;
				asset->Generate(frame);
				camera->requested = false;
			}
			continue;
		}
		if (ui)
			owned.insert(id);
		int mode = data.at("updateMode");
		bool due = mode == 0 || !asset->lastUpdate || frame >= asset->lastUpdate + data.at("interval").get<unsigned>();
		if (!camera->requested && (mode == 2 || !due))
			continue;
		feeds[id].asset = asset;
	}
	if (ui)
		ScheduleCanvases(*ui, owned, feeds);
	if (feeds.empty())
		return;
	std::vector<size_t> visible;
	for (Camera* camera : cameras)
	{
		std::map<std::string, Feed>::iterator found = feeds.find(camera->options.target);
		if (found == feeds.end())
			continue;
		Feed& feed = found->second;
		feed.views.push_back(camera);
		camera->requested = false;
	}
	for (std::pair<const std::string, Feed>& idEntry : feeds)
	{
		const std::string& id = idEntry.first;
		Feed& feed = idEntry.second;
		const nlohmann::ordered_json& data = feed.asset->Settings();
		for (UI::Canvas* canvas : feed.canvases)
		{
			for (const UI::Element& element : canvas->items)
			{
				if (!element.node)
					continue;
				ComponentUI* image = UI::Part(element.node, UI_IMAGE);
				if (!image)
					continue;
				std::map<std::string, Feed>::iterator input = feeds.find(image->properties.value("texture", ""));
				if (input != feeds.end())
					feed.inputs.insert(&input->second);
			}
		}
		for (View& view : PlanStack(feed.views, data.at("width"), data.at("height"), scene))
		{
			std::vector<std::shared_ptr<Material>> effects = view.materials;
			effects.insert(effects.end(), view.finalMaterials.begin(), view.finalMaterials.end());
			for (const std::shared_ptr<Material>& effect : effects)
			{
				if (!effect->GetShader())
					continue;
				for (const Graphics::TextureField& field : effect->GetShader()->Program().textures)
				{
					if (field.name == "source" || field.name == "sceneDepth")
						continue;
					std::optional<ShaderValue> value = effect->Get(field.name);
					if (!value)
						value = ShaderGlobals::Get(field.name);
					if (!value)
						continue;
					TextureReference* ref = std::get_if<TextureReference>(&*value);
					if (ref && feeds.contains(ref->id))
						feed.inputs.insert(&feeds.at(ref->id));
				}
			}
			Camera raster;
			RasterCamera(raster, view);
			RenderScene adjusted;
			const RenderScene& visual = VisualScene(view, scene, adjusted);
			SceneLighting::Resolve(raster, visual);
			Cull(raster, visual.items, visible);
			view.pipeline->AddSources(raster, visual, visible);
			for (uint64_t index : visible)
			{
				std::shared_ptr<Material> material = visual.items[index].component->GetSharedMaterial();
				if (!material)
					continue;
				Shader* shader = material->GetShader();
				if (!shader)
					continue;
				for (const Graphics::TextureField& field : shader->Program().textures)
				{
					const std::map<std::string, ShaderValue>& overrides = visual.items[index].component->properties.values;
					std::map<std::string, ShaderValue>::const_iterator it = overrides.find(field.name);
					std::optional<ShaderValue> value =
						it != overrides.end() ? std::optional<ShaderValue>(it->second) : material->Get(field.name);
					if (!value)
						value = ShaderGlobals::Get(field.name);
					if (!value)
						continue;
					TextureReference* ref = std::get_if<TextureReference>(&*value);
					if (ref && feeds.contains(ref->id))
						feed.inputs.insert(&feeds.at(ref->id));
				}
			}
		}
	}
	std::vector<Feed*> stack;
	int next = 0;
	for (std::pair<const std::string, Feed>& idEntry : feeds)
	{
		Feed& feed = idEntry.second;
		if (feed.index < 0)
			RenderGroup(feed, scene, stack, next, frame);
	}
}

void Renderer::DrawStack(std::vector<Camera*> cameras, int width, int height, const RenderScene& scene, bool depth)
{
	std::vector<View> views = PlanStack(cameras, width, height, scene);
	bool texture = !cameras.empty() && cameras.front()->options.mode == CameraOptions::Mode::Texture;
	const float black[] = {0, 0, 0, texture ? 0.f : 1.f};
	const float transparent[4] = {};
	Graphics::Viewport(0, 0, width, height, black, true);
	std::vector<size_t> visible;
	bool opaque = false;
	bool active = false;
	bool suppressOutline = false;
	unsigned inkId = 0;
	int effectiveSamples = 1;
	size_t layerBase = 0;
	Graphics::ViewData inputs{}, shown{};
	Graphics::SetWriteCoverage(texture);
	try
	{
		for (size_t i = 0; i < views.size(); ++i)
		{
			View& view = views[i];
			const CameraMapping& mapping = view.mapping;
			CameraRect area = mapping.output;
			const CameraOptions& options = view.camera->options;
			CameraOptions::Clear clear = options.clear;
			float4 background = ShaderValues::ToLinear(options.background);
			if (texture)
			{
				background.x *= background.w;
				background.y *= background.w;
				background.z *= background.w;
			}
			bool color = clear == Clear::SolidColor || clear == Clear::Skybox;
			Camera raster;
			RasterCamera(raster, view);
			if (view.layer && view.preExposure != 1 && Graphics::SupportsHdrLayer(mapping.width, mapping.height))
			{
				raster.preExposure = view.preExposure;
				background.x *= raster.preExposure;
				background.y *= raster.preExposure;
				background.z *= raster.preExposure;
			}
			RenderScene adjusted;
			const RenderScene& visual = VisualScene(view, scene, adjusted);
			SceneLighting::Resolve(raster, visual);
			Cull(raster, visual.items, visible);
			float2 size(float(mapping.width), float(mapping.height));
			if (std::shared_ptr<VisualPick>& pick = view.camera->picking)
			{
				pick->MapScreen(mapping);
				pick->Render(raster, size, visual, visible);
			}
			if (view.camera == &CameraProperties::Instance()->gameView)
				GameplayVisibility(raster, visual, visible);
			if (RenderTrace::enabled)
			{
				RenderTrace::counts.candidates += unsigned(visual.items.size());
				RenderTrace::counts.visible += unsigned(visible.size());
			}

			const bool reopen = i + 1 < views.size() && views[i + 1].clean;
			const bool resolve = view.layer && (i + 1 == views.size() || !views[i + 1].share || reopen);
			const bool independent = resolve && !view.share && color && !options.debugView;
			if (independent && depth && view.temporal)
			{
				view.samples = 1;
				view.fxaa = false;
			}
			if (!view.layer)
				Graphics::Viewport(area.x, area.y, area.width, area.height, color ? background.ptr() : nullptr, clear != Clear::Preserve);
			else if (!view.share)
			{
				layerBase = i;
				opaque = color;
				if (color && !Contains(mapping.content, area))
					Graphics::Viewport(area.x, area.y, area.width, area.height, black, true);
				effectiveSamples = Graphics::BeginLayer(mapping.width, mapping.height, view.samples);
				active = true;
				Graphics::Viewport(0, 0, mapping.width, mapping.height, color ? background.ptr() : transparent, true);
			}
			else if (view.clean)
				layerBase = i;

			if (!view.share)
			{
				suppressOutline = false;
				inkId = 0;
			}
			const PostSettings& layerPost = views[layerBase].post;
			const bool filteredInk = view.layer && depth && layerPost.outline > 0 && layerPost.outlineMask != -1;
			if (!filteredInk && view.pipeline->CutsHoles(options))
				suppressOutline = true;
			Graphics::DrawCounts before = Graphics::Counts();
			Graphics::CameraFinish finish;
			finish.preExposure = views[layerBase].clean ? 1 : raster.preExposure;
			if (independent && depth && (view.temporal || view.post.motionBlur > 0))
			{
				DrawMotion(view, raster, size, visual, visible, finish);
				if (view.temporal && !finish.vectors)
					view.fxaa = true;
			}
			else
				view.camera->motion.reset();
			if (!view.layer || view.share || view.post.gradingLut.empty() || !view.post.lutStrength)
				view.camera->gradingLut.reset();
			if (filteredInk)
			{
				// Preserve cameras contribute to one mask, just as they share the scene depth.
				if (!suppressOutline && layerPost.outlineMask != 0 && !visible.empty())
					suppressOutline = !DrawInk(raster, size, visual, visible, layerPost.outlineMask, inkId);
			}
			else if (resolve && !view.share && depth && view.post.outline > 0)
			{
				bool mask = suppressOutline || view.post.crease > 0 ||
					std::ranges::any_of(visible, [&](size_t index)
				{
					return visual.items[index].component->ink != 0;
				});
				if (mask && DrawInk(raster, size, visual, visible, view.post.outlineMask, inkId))
					suppressOutline = false;
			}
			if (clear == Clear::Skybox)
				DrawSky(raster);
			const size_t count = visible.size();
			view.pipeline->Draw(*view.camera, raster, size, scene, visual, visible, depth, finish.vectors);
			view.camera->shadowHistory = std::move(raster.shadowHistory);
			view.camera->planar = std::move(raster.planar);
			if (view.layer && !view.share && !view.materials.empty())
			{
				if (finish.temporal)
				{
					raster.jitter = float2::zero;
					size = float2(float(mapping.content.width), float(mapping.content.height));
				}
				inputs = DescribeView(raster, size, visual);
			}
			const ExposureHistory& history = view.camera->metering;
			if ((!view.layer || view.share || !view.post.autoExposure) && (history.texture || history.active))
				view.camera->ResetExposure();
			bool metered = false;
			if (resolve)
			{
				const View& base = views[layerBase];
				Camera& owner = *base.camera;
				const CameraMapping& grid = base.mapping;
				const CameraRect& rect = grid.content;
				PostSettings post = base.post;
				base.pipeline->PreparePost(owner, grid, base.frameSeconds, independent, post, finish);
				post.smoothScale = !reopen && !grid.pixelated && (grid.width != rect.width || grid.height != rect.height);
				// A color-only outline sees every cutout as an edge. Keep holes free of ink.
				if (suppressOutline)
					post.outline = 0;
				if (post.autoExposure)
					owner.PrepareExposure(grid, width, height, post.adaptationRate);
				finish.nearClip = grid.draw.nearPlaneDistance;
				finish.farClip = grid.draw.farPlaneDistance;
				finish.orthographic = grid.draw.type == OrthographicFrustum;
				if (!post.gradingLut.empty() && post.lutStrength > 0 &&
					ResourceProperties::Instance()->Find<ResourceTexture>(post.gradingLut.c_str()))
				{
					if (!owner.gradingLut || owner.gradingLut->Id() != post.gradingLut)
						owner.gradingLut = std::make_shared<TextureLease>(post.gradingLut);
					finish.lut = owner.gradingLut->Binding();
				}
				else
					owner.gradingLut.reset();
				if (!depth)
					post.depthOfField = 0;
				if (!independent)
				{
					// Never blur or warp a composited overlay from another camera.
					post.depthOfField = post.motionBlur = post.lensDistortion = post.chromaticAberration = post.grain = 0;
				}
				finish.reopen = reopen;
				Graphics::FinalEffects finalEffects{base.finalMaterials, &shown};
				if (!base.finalMaterials.empty())
				{
					// These effects see the picture as it is shown, without jitter or the border around the grid.
					Camera presented;
					presented.CopyView(owner);
					presented.frustum = reopen ? grid.draw : grid.lens;
					presented.position = presented.frustum.pos;
					SceneLighting::Resolve(presented, visual);
					const float2 resolution =
						reopen ? float2(float(grid.width), float(grid.height)) : float2(float(rect.width), float(rect.height));
					shown = DescribeView(presented, resolution, visual);
				}
				const bool fxaa = base.fxaa && (!reopen || !base.finalMaterials.empty());
				Graphics::EndLayer(rect.x, rect.y, rect.width, rect.height, grid.crop.ptr(), opaque, fxaa, post, base.materials, &inputs,
					post.autoExposure ? &owner.metering : nullptr, &finish, finalEffects);
				if (owner.motion)
					owner.motion->finish = finish;
				metered = post.autoExposure && owner.metering.active;
				for (size_t j = layerBase; j < i; ++j)
					views[j].camera->stats.autoExposureActive = metered;
				active = reopen;
			}
			Graphics::DrawCounts after = Graphics::Counts();
			view.camera->stats = {area.width, area.height, int(count), int(visual.items.size() - count), after.calls - before.calls,
				after.triangles - before.triangles, true, view.layer ? effectiveSamples : 1, metered, view.layer && view.fxaa, mapping.width,
				mapping.height, raster.stats.occlusionActive};
			CameraStats& stats = view.camera->stats;
			stats.rayShadowsActive = raster.stats.rayShadowsActive;
			stats.rayGIActive = raster.stats.rayGIActive;
			stats.rayReflectionsActive = raster.stats.rayReflectionsActive;
			stats.temporalActive = finish.temporal && finish.output;
			stats.motionActive = finish.vectors != 0;
			stats.lutActive = finish.lutActive;
			stats.depthOfFieldActive = finish.focusActive;
			stats.dynamicActive = view.dynamic && !view.camera->standardStack && !view.share;
		}
	}
	catch (...)
	{
		if (active)
			Graphics::AbortLayer();
		Graphics::SetWriteCoverage(false);
		throw;
	}
	Graphics::SetWriteCoverage(false);
}
