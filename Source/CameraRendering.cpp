#include "Renderer.h"
#include "RenderPipeline.h"
#include "VisualPick.h"
#include "GraphicsDepth.h"
#include "CameraAsset.h"
#include "Material.h"
#include "ShaderGlobals.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "ResourceMaterial.h"
#include "ComponentMeshRenderer.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include "ModuleCamera3D.h"
#include "ModuleUI.h"
#include "ComponentUI.h"
#include "RenderTrace.h"
#include <algorithm>
#include <set>

namespace
{
	void DrawSky(const Camera& camera)
	{
		auto* asset = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
		if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()) return;
		const auto& settings = asset->Settings();
		const bool cube = settings.at("type") == 1;
		if (!asset->sky) asset->sky = std::make_unique<Material>("Skybox", Shader::skybox);
		auto& material = *asset->sky;
		for (std::string key : {"panorama", "front", "back", "left", "right", "top", "bottom"})
		{
			if ((key == "panorama") == cube) continue;
			auto id = settings.at(key).get<std::string>();
			if (!ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str())) return;
			material.Set(cube ? key + "Face" : key, TextureReference{id});
		}
		if (!asset->triangle)
		{
			const Graphics::VertexData corners[] = {{{-1, -1, 0}}, {{3, -1, 0}}, {{-1, 3, 0}}};
			asset->triangle = Graphics::CreateMesh(corners, 3, nullptr, 0);
		}
		const auto& f = camera.frustum;
		float scale = f.type == OrthographicFrustum ? 0 : tanf(f.verticalFov * .5f);
		material.Set("across", float4(f.WorldRight() * (f.type == OrthographicFrustum ? 0 : tanf(f.horizontalFov * .5f)), 0));
		material.Set("vertical", float4(f.up * scale, 0));
		material.Set("forwardRay", float4(f.front, 0));
		auto tint = settings.at("tint").get<std::array<float, 3>>();
		float4 color(tint[0], tint[1], tint[2], 1);
		material.Set("skyTint", ShaderValues::ToLinear(color) * settings.at("exposure").get<float>());
		float angle = math::DegToRad(settings.at("rotation").get<float>());
		material.Set("skyParams", float4(cosf(angle), sinf(angle), float(cube), 0));
		const auto& prepared = material.Prepare();
		Graphics::DrawOptions options;
		options.depthTest = false;
		options.state.cull = Graphics::CullMode::Off;
		Graphics::Draw(asset->triangle, prepared.program, options, prepared.binding);
	}

	using Clear = CameraOptions::Clear;

	void ResolveEffects(Camera& camera)
	{
		auto& effects = camera.postEffects;
		size_t count = 0;
		auto append = [&](const std::string& id)
		{
			auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
			if (!asset) return;
			auto material = asset->Get();
			if (!material) return;
			if (count < effects.size()) effects[count] = std::move(material);
			else effects.push_back(std::move(material));
			++count;
		};
		if (!camera.options.overridePost)
		{
			if (auto* style = camera.Style())
				for (const auto& id : style->effects) append(id);
		}
		if (!camera.options.postMaterial.empty()) append(camera.options.postMaterial);
		effects.resize(count);
	}

	struct View
	{
		Camera* camera;
		const RenderPipeline* pipeline;
		CameraMapping mapping;
		bool layer = false;
		bool share = false;
		int samples = 1;
		PostSettings post;
	};

	bool Overlaps(CameraRect a, CameraRect b)
	{
		return a.x < b.x + b.width && b.x < a.x + a.width &&
			a.y < b.y + b.height && b.y < a.y + a.height;
	}

	bool Contains(CameraRect outer, CameraRect inner)
	{
		return outer.x <= inner.x && outer.y <= inner.y &&
			outer.x + outer.width >= inner.x + inner.width && outer.y + outer.height >= inner.y + inner.height;
	}

	bool Compatible(const View& a, const View& b)
	{
		auto& x = a.mapping;
		auto& y = b.mapping;
		auto& first = a.camera->options;
		auto& second = b.camera->options;
		return a.layer && b.layer && a.samples == b.samples && a.pipeline == b.pipeline &&
			a.camera->postEffects == b.camera->postEffects && first.autoExposure == second.autoExposure &&
			(!first.autoExposure || first.adaptationRate == second.adaptationRate) &&
			first.exposure == second.exposure && first.toneMap == second.toneMap && first.fxaa == second.fxaa && a.post == b.post &&
			x.width == y.width && x.height == y.height && x.crop.Equals(y.crop, 1e-6f) &&
			Contains(x.output, y.output) && Contains(y.output, x.output) &&
			Contains(x.content, y.content) && Contains(y.content, x.content);
	}

	bool NeedsDestination(const Camera& camera, const RenderScene& scene)
	{
		for (const auto& item : scene.items)
		{
			auto* object = item.component->owner;
			if (object && !(uint32_t(camera.options.mask) & (1u << object->layer))) continue;
			auto material = item.component->GetSharedMaterial();
			if (material && material->State().blend == Graphics::BlendMode::Multiply) return true;
		}
		return false;
	}

	std::vector<View> PlanStack(std::vector<Camera*>& cameras, int width, int height, const RenderScene& scene)
	{
		std::ranges::stable_sort(cameras, {}, [](Camera* c) { return c->options.depth; });
		std::vector<View> views;
		views.reserve(cameras.size());
		std::vector<std::pair<size_t, size_t>> links;
		for (auto* camera : cameras)
		{
			camera->standardStack = false;
			camera->Fit(width, height);
			camera->TrackTurn(Graphics::FrameCount() + 1);
			auto& view = views.emplace_back(camera, &RenderPipeline::For(camera->Profile()), camera->Mapping(width, height));
			const auto& options = camera->options;
			view.post = camera->EffectivePost();
			ResolveEffects(*camera);
			view.samples = view.pipeline->Samples(options);
			view.layer = view.samples > 1 || view.mapping.pixelated ||
				options.exposure != 0 || options.autoExposure || options.toneMap || options.fxaa || view.post.Enabled() || !camera->postEffects.empty();
			// A multiply blend requires the existing destination, not a transparent
			// scratch layer. Keep its ordered camera stack on the output image.
			bool overlay = options.clear == Clear::DepthOnly || options.clear == Clear::Preserve;
			if (view.layer && overlay && NeedsDestination(*camera, scene)) camera->standardStack = true;
			if (options.clear != Clear::Preserve) continue;

			// A full-coverage depth producer hides older producers. Partial viewports may
			// depend on more than one earlier camera, including a previous Preserve.
			size_t i = views.size() - 1;
			for (size_t j = i; j > 0;)
			{
				auto& prior = views[--j];
				if (!Overlaps(view.mapping.output, prior.mapping.output)) continue;
				links.emplace_back(i, j);
				if (j + 1 == i && Compatible(prior, view)) view.share = true;
				else if (view.layer || prior.layer) camera->standardStack = true;
				if (Contains(prior.mapping.output, view.mapping.output)) break;
			}
		}

		// Incompatible depth-sharing views must all use the same output-depth image.
		bool changed = true;
		while (changed)
		{
			changed = false;
			for (auto [i, j] : links)
			{
				auto& a = views[i].camera->standardStack;
				auto& b = views[j].camera->standardStack;
				if (a == b) continue;
				a = b = true;
				changed = true;
			}
		}
		auto* properties = CameraProperties::Instance();
		for (auto& view : views)
		{
			if (view.camera->standardStack)
			{
				view.pipeline = &RenderPipeline::For(view.camera->Profile());
				view.mapping = view.camera->Mapping(width, height);
				view.layer = view.share = false;
			}
			if (view.camera != &properties->gameView) continue;
			for (auto* source : properties->gameCameras)
			{
				if (source && source->token == properties->boundToken)
					source->camera.standardStack = view.camera->standardStack;
			}
		}
		return views;
	}

	const RenderScene& VisualScene(const View& view, const RenderScene& scene, RenderScene& adjusted)
	{
		const bool prepared = view.pipeline->PrepareScene(*view.camera, view.mapping, scene, adjusted);
		const bool lods = scene.HasLods();
		if (!prepared && !lods) return scene;
		if (!prepared) adjusted = scene;
		if (lods) adjusted.SelectLods(*view.camera, view.mapping);
		return adjusted;
	}

	bool DrawInk(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible)
	{
		// Two 11-bit halves reserve two bits for the style and index zero for background.
		if (visible.empty() || visible.size() >= (1u << 20) || !Graphics::BeginInk()) return false;
		try
		{
			auto view = Renderer::DescribeView(camera, size, scene);
			view.style[2] = 1;
			view.revealControl[0] = 0;
			Graphics::SetView(view);
			static Material fallback("Solid ink", Shader::selection);
			unsigned id = 0;
			for (size_t index : visible)
			{
				const auto& item = scene.items[index];
				auto material = item.component->GetSharedMaterial();
				if (material && material->Transparent()) continue;
				auto* shader = material ? material->GetShader() : nullptr;
				MaterialDraw mask;
				if (shader && shader->HasPass(ShaderPass::Capture))
					mask = material->PreparePass(ShaderPass::Capture, item.component->properties);
				else mask = fallback.Prepare();
				auto object = Renderer::DescribeObject(item);
				object.settings[3] = float((++id << 2) | item.component->ink);
				Graphics::DrawOptions options;
				options.state.cull = material ? material->State().cull : mask.state.cull;
				options.mirrored = item.pose.Determinant3() < 0;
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
			const auto& item = scene.items[index];
			auto* object = item.component->owner;
			if (!object || !object->parent || item.component->skinIndex < 0) continue;
			if (auto* animator = object->parent->GetComponent<ComponentAnimator>(ANIMATOR))
			{
				float distance = item.bounds.CenterPoint().Distance(camera.frustum.pos);
				if (!animator->visible || distance < animator->distance) animator->distance = distance;
				animator->visible = true;
			}
		}
	}

	void RasterCamera(Camera& raster, const View& view)
	{
		raster.CopyView(*view.camera);
		raster.rasterMapping = view.mapping;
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
		for (auto& canvas : ui.canvases)
		{
			auto& settings = canvas.settings;
			if (settings.value("mode", "") != "Texture") continue;
			auto id = settings.value("target", "");
			auto* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
			if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()) continue;
			bool camera = owned.contains(id);
			bool overlay = settings.value("overlayCamera", false);
			if (asset->Settings().at("generator") != "" || camera != overlay || (!camera && feeds.contains(id)))
			{
				if (conflicts.insert(id).second && !ui.textureConflicts.contains(id))
				{
					LOG(LOG_TYPE::ATTENTION, "Texture canvas skipped for %s. Use one writer or enable Overlay Camera with an active target camera.", id.c_str());
				}
				continue;
			}
			// A manual or interval camera owns its target even when it is not due.
			if (camera && !feeds.contains(id)) continue;
			auto& feed = feeds[id];
			feed.asset = asset;
			feed.ui = &ui;
			feed.canvases.push_back(&canvas);
		}
		ui.textureConflicts = std::move(conflicts);
	}

	void DrawFeed(Feed& feed, const RenderScene& scene)
	{
		auto& data = feed.asset->Settings();
		int width = data.at("width");
		int height = data.at("height");
		if (!feed.views.empty())
			Renderer::DrawStack(feed.views, width, height, scene, data.at("depthBuffer"));
		if (feed.canvases.empty()) return;
		const float empty[4]{};
		bool clear = feed.views.empty();
		Graphics::Viewport(0, 0, width, height, clear ? empty : nullptr, clear);
		Graphics::SetWriteCoverage(true);
		Camera fallback;
		auto& camera = clear ? fallback : *feed.views.front();
		for (auto* canvas : feed.canvases)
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
		for (auto* input : feed.inputs)
		{
			if (input->index < 0)
			{
				RenderGroup(*input, scene, stack, next, frame);
				feed.low = (std::min)(feed.low, input->low);
			}
			else if (input->pending) feed.low = (std::min)(feed.low, input->index);
		}
		if (feed.low != feed.index) return;
		auto start = std::find(stack.begin(), stack.end(), &feed);
		for (auto it = start; it != stack.end(); ++it)
		{
			auto& group = **it;
			auto image = group.asset->NextImage();
			if (!image) continue;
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
		for (auto it = start; it != stack.end(); ++it)
		{
			(*it)->pending = false;
			if ((*it)->asset->problem.empty()) (*it)->asset->Publish(frame);
		}
		stack.erase(start, stack.end());
	}
}

void Renderer::RenderFeeds(const std::vector<Camera*>& cameras, const RenderScene& scene, uint64_t frame, ModuleUI* ui)
{
	std::map<std::string, Feed> feeds;
	std::set<std::string> owned;
	for (auto* camera : cameras)
	{
		auto& id = camera->options.target;
		auto* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()) continue;
		auto& data = asset->Settings();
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
		if (ui) owned.insert(id);
		int mode = data.at("updateMode");
		bool due = mode == 0 || !asset->lastUpdate || frame >= asset->lastUpdate + data.at("interval").get<unsigned>();
		if (!camera->requested && (mode == 2 || !due)) continue;
		feeds[id].asset = asset;
	}
	if (ui) ScheduleCanvases(*ui, owned, feeds);
	if (feeds.empty()) return;
	std::vector<size_t> visible;
	for (auto* camera : cameras)
	{
		auto found = feeds.find(camera->options.target);
		if (found == feeds.end()) continue;
		auto& feed = found->second;
		feed.views.push_back(camera);
		camera->requested = false;
	}
	for (auto& [id, feed] : feeds)
	{
		auto& data = feed.asset->Settings();
		for (auto* canvas : feed.canvases)
		{
			for (const auto& element : canvas->items)
			{
				if (!element.node) continue;
				auto* image = UI::Part(element.node, UI_IMAGE);
				if (!image) continue;
				auto input = feeds.find(image->properties.value("texture", ""));
				if (input != feeds.end()) feed.inputs.insert(&input->second);
			}
		}
		for (auto& view : PlanStack(feed.views, data.at("width"), data.at("height"), scene))
		{
			for (const auto& effect : view.camera->postEffects)
			{
				if (!effect->GetShader()) continue;
				for (const auto& field : effect->GetShader()->Program().textures)
				{
					if (field.name == "source" || field.name == "sceneDepth") continue;
					auto value = effect->Get(field.name);
					if (!value) value = ShaderGlobals::Get(field.name);
					if (!value) continue;
					auto* ref = std::get_if<TextureReference>(&*value);
					if (ref && feeds.contains(ref->id)) feed.inputs.insert(&feeds.at(ref->id));
				}
			}
			Camera raster;
			RasterCamera(raster, view);
			RenderScene adjusted;
			const auto& visual = VisualScene(view, scene, adjusted);
			Cull(raster, visual.items, visible);
			view.pipeline->AddSources(raster, visual, visible);
			for (auto index : visible)
			{
				auto material = visual.items[index].component->GetSharedMaterial();
				if (!material) continue;
				auto* shader = material->GetShader();
				if (!shader) continue;
				for (const auto& field : shader->Program().textures)
				{
					const auto& overrides = visual.items[index].component->properties.values;
					auto it = overrides.find(field.name);
					auto value = it != overrides.end() ? std::optional<ShaderValue>(it->second) : material->Get(field.name);
					if (!value) value = ShaderGlobals::Get(field.name);
					if (!value) continue;
					auto* ref = std::get_if<TextureReference>(&*value);
					if (ref && feeds.contains(ref->id)) feed.inputs.insert(&feeds.at(ref->id));
				}
			}
		}
	}
	std::vector<Feed*> stack;
	int next = 0;
	for (auto& [id, feed] : feeds)
		if (feed.index < 0) RenderGroup(feed, scene, stack, next, frame);
}

void Renderer::DrawStack(std::vector<Camera*> cameras, int width, int height, const RenderScene& scene, bool depth)
{
	auto views = PlanStack(cameras, width, height, scene);
	bool texture = !cameras.empty() && cameras.front()->options.mode == CameraOptions::Mode::Texture;
	const float black[] = {0, 0, 0, texture ? 0.f : 1.f};
	const float transparent[4] = {};
	Graphics::Viewport(0, 0, width, height, black, true);
	std::vector<size_t> visible;
	bool opaque = false;
	bool active = false;
	bool suppressOutline = false;
	int effectiveSamples = 1;
	Graphics::SetWriteCoverage(texture);
	try
	{
		for (size_t i = 0; i < views.size(); ++i)
		{
			auto& view = views[i];
			const auto& mapping = view.mapping;
			auto area = mapping.output;
			const auto& options = view.camera->options;
			auto clear = options.clear;
			auto background = ShaderValues::ToLinear(options.background);
			if (texture)
			{
				background.x *= background.w;
				background.y *= background.w;
				background.z *= background.w;
			}
			bool color = clear == Clear::SolidColor || clear == Clear::Skybox;
			Camera raster;
			RasterCamera(raster, view);
			RenderScene adjusted;
			const auto& visual = VisualScene(view, scene, adjusted);
			Cull(raster, visual.items, visible);
			float2 size(float(mapping.width), float(mapping.height));
			if (auto& pick = view.camera->picking)
			{
				pick->MapScreen(mapping);
				pick->Render(raster, size, visual, visible);
			}
			if (view.camera == &CameraProperties::Instance()->gameView) GameplayVisibility(raster, visual, visible);
			if (RenderTrace::enabled)
			{
				RenderTrace::counts.candidates += unsigned(visual.items.size());
				RenderTrace::counts.visible += unsigned(visible.size());
			}

			if (!view.layer)
				Graphics::Viewport(area.x, area.y, area.width, area.height, color ? background.ptr() : nullptr, clear != Clear::Preserve);
			else if (!view.share)
			{
				opaque = color;
				if (color && !Contains(mapping.content, area))
					Graphics::Viewport(area.x, area.y, area.width, area.height, black, true);
				effectiveSamples = Graphics::BeginLayer(mapping.width, mapping.height, view.samples);
				active = true;
				Graphics::Viewport(0, 0, mapping.width, mapping.height, color ? background.ptr() : transparent, true);
			}

			if (!view.share) suppressOutline = false;
			if (view.pipeline->CutsHoles(options)) suppressOutline = true;
			auto before = Graphics::Counts();
			const bool resolve = view.layer && (i + 1 == views.size() || !views[i + 1].share);
			if (resolve && !view.share && depth && view.post.outline > 0)
			{
				bool mask = suppressOutline || view.post.crease > 0 || std::ranges::any_of(visible, [&](size_t index)
				{
					return visual.items[index].component->ink != 0;
				});
				if (mask && DrawInk(raster, size, visual, visible)) suppressOutline = false;
			}
			if (clear == Clear::Skybox) DrawSky(raster);
			const auto count = visible.size();
			view.pipeline->Draw(*view.camera, raster, size, scene, visual, visible, depth);
			auto& history = view.camera->metering;
			if ((!resolve || !options.autoExposure) && (history.texture || history.active))
				view.camera->ResetExposure();
			bool metered = false;
			if (resolve)
			{
				const auto& rect = mapping.content;
				auto post = view.post;
				view.pipeline->PreparePost(mapping, post);
				// A color-only outline sees every cutout as an edge. Keep holes free of ink.
				if (suppressOutline) post.outline = 0;
				const auto& effects = view.camera->postEffects;
				Graphics::ViewData inputs{};
				if (!effects.empty()) inputs = DescribeView(raster, size, visual);
				if (options.autoExposure) view.camera->PrepareExposure(mapping, width, height);
				Graphics::EndLayer(rect.x, rect.y, rect.width, rect.height, mapping.crop.ptr(), opaque,
					options.exposure, options.toneMap, options.fxaa, post, effects, &inputs,
					options.autoExposure ? &history : nullptr);
				metered = options.autoExposure && history.active;
				for (size_t j = i; views[j].share && j > 0; --j)
					views[j - 1].camera->stats.autoExposureActive = metered;
				active = false;
			}
			auto after = Graphics::Counts();
			view.camera->stats = {area.width, area.height, int(count), int(visual.items.size() - count),
				after.calls - before.calls, after.triangles - before.triangles, true, view.layer ? effectiveSamples : 1, metered};
		}
	}
	catch (...)
	{
		if (active) Graphics::AbortLayer();
		Graphics::SetWriteCoverage(false);
		throw;
	}
	Graphics::SetWriteCoverage(false);
}
