#include "Renderer.h"
#include "CameraAsset.h"
#include "Material.h"
#include "ShaderGlobals.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "ComponentMeshRenderer.h"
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

	struct Feed
	{
		CameraAsset* asset = nullptr;
		std::vector<Camera*> views;
		std::set<Feed*> inputs;
		int index = -1, low = -1;
		bool pending = false;
	};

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
			auto& data = group.asset->Settings();
			auto image = group.asset->NextImage();
			if (!image) continue;
			Graphics::BeginTarget(image);
			try
			{
				Renderer::DrawStack(group.views, data.at("width"), data.at("height"), scene, data.at("depthBuffer"));
			}
			catch (...)
			{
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

void Renderer::RenderFeeds(const std::vector<Camera*>& cameras, const RenderScene& scene, uint64_t frame)
{
	std::map<std::string, Feed> feeds;
	for (auto* camera : cameras)
	{
		auto& id = camera->options.target;
		auto* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()) continue;
		auto& data = asset->Settings();
		int mode = data.at("updateMode");
		bool due = mode == 0 || !asset->lastUpdate || frame >= asset->lastUpdate + data.at("interval").get<unsigned>();
		if (!camera->requested && (mode == 2 || !due)) continue;
		feeds[id].asset = asset;
	}
	if (feeds.empty()) return;
	std::vector<size_t> visible;
	for (auto* camera : cameras)
	{
		auto found = feeds.find(camera->options.target);
		if (found == feeds.end()) continue;
		auto& feed = found->second;
		feed.views.push_back(camera);
		camera->requested = false;
		auto& data = feed.asset->Settings();
		camera->Fit(data.at("width"), data.at("height"));
		Cull(*camera, scene.items, visible);
		for (auto index : visible)
		{
			auto material = scene.items[index].component->GetSharedMaterial();
			if (!material) continue;
			auto* shader = material->GetShader();
			if (!shader) continue;
			for (const auto& field : shader->Program().textures)
			{
				auto value = material->Get(field.name);
				if (!value) value = ShaderGlobals::Get(field.name);
				if (!value) continue;
				auto* ref = std::get_if<TextureReference>(&*value);
				if (ref && feeds.contains(ref->id)) feed.inputs.insert(&feeds.at(ref->id));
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
	using Clear = CameraOptions::Clear;
	std::ranges::stable_sort(cameras, {}, [](Camera* c) { return c->options.depth; });
	const float black[] = {0, 0, 0, 1};
	Graphics::Viewport(0, 0, width, height, black, true);
	std::vector<size_t> visible;
	for (auto* view : cameras)
	{
		auto area = view->Fit(width, height);
		auto clear = view->options.clear;
		auto background = ShaderValues::ToLinear(view->options.background);
		bool color = clear == Clear::SolidColor || clear == Clear::Skybox;
		Graphics::Viewport(area.x, area.y, area.width, area.height, color ? background.ptr() : nullptr, clear != Clear::Preserve);
		auto before = Graphics::Counts();
		if (clear == Clear::Skybox) DrawSky(*view);
		Cull(*view, scene.items, visible);
		if (RenderTrace::enabled)
		{
			RenderTrace::counts.candidates += unsigned(scene.items.size());
			RenderTrace::counts.visible += unsigned(visible.size());
		}
		Draw(*view, {float(area.width), float(area.height)}, scene, visible, depth);
		auto after = Graphics::Counts();
		view->stats = {area.width, area.height, int(visible.size()), int(scene.items.size() - visible.size()),
			after.calls - before.calls, after.triangles - before.triangles, true};
	}
}
