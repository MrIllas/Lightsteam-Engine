#include "Renderer.h"
#include "LightClusters.h"
#include "Tools/MathGeoLibUtilities.h"
#include "CameraAsset.h"
#include "ModuleUI.h"
#include "RenderTrace.h"
#include "Gizmos/Gizmos.h"

#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ComponentAnimator.h"
#include "ComponentLight.h"
#include "ComponentParticleEmitter.h"
#include "GameTime.h"
#include "Material.h"
#include "ResourceMesh.h"

#include "FrameBuffer.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"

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

void Renderer::Init()
{
}

void Renderer::Start()
{
}

void Renderer::CleanUp()
{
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
		item.bounds.Enclose(MathGeoLibUtilities::AffineBounds(item.lod->mesh.localAABB, item.pose.Transposed()));
	}
	camera.lodSelections.swap(next);
}

void RenderScene::Clear()
{
	items.clear();
	emitters.clear();
	lights.clear();
	shadows.clear();
}

void RenderScene::AddMesh(ComponentMeshRenderer* mesh, const float4x4* pose)
{
	RenderItem item;
	item.component = mesh;
	if (mesh->skinIndex >= 0) mesh->PreparePose();
	if (mesh->Bounds(item.pose, item.bounds, pose)) items.push_back(item);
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
	std::vector<ComponentMeshRenderer*> skins;
	CollectNode(root, scene, exclude, skins);
	if (skins.empty()) return;
	ComponentMeshRenderer::PreparePoses(skins);
	// World matrices cache parent state, so evaluate them only after the workers finish.
	size_t count = 0;
	for (auto& item : scene.items)
	{
		if (item.component->skinIndex >= 0 && !item.component->Bounds(item.pose, item.bounds)) continue;
		if (&item != &scene.items[count]) scene.items[count] = item;
		++count;
	}
	scene.items.resize(count);
}

static float DistanceSquared(const Graphics::LightData& light, const float3& position)
{
	return float3(light.position[0], light.position[1], light.position[2]).DistanceSq(position);
}

// Protect a projected mesh around its center. Fragments must be closer than
// the front of the target bounds, so surfaces behind it are never cut out.
static void RevealTargets(Graphics::ViewData& view, const Camera& camera, const RenderScene& scene,
	const float4x4& viewProjection, float2 size)
{
	const auto& options = camera.options;
	if (options.wallFade <= 0 || camera.Profile() != RenderProfile::Polyx) return;
	const auto& f = camera.frustum;
	if (f.type == OrthographicFrustum)
	{
		float pixel = f.orthographicHeight / size.y;
		view.revealControl[2] = fmodf(roundf(f.pos.Dot(f.WorldRight()) / pixel) - floorf(size.x * .5f), 4);
		view.revealControl[3] = fmodf(roundf(f.pos.Dot(f.up) / pixel) - floorf(size.y * .5f), 4);
	}
	const auto mask = uint32_t(options.mask & options.revealMask);
	int count = 0;
	for (const auto& item : scene.items)
	{
		auto* object = item.component->owner;
		if (item.component->polyxReveal != 1 || !object || !(mask & (1u << object->layer))) continue;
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
		auto& target = view.reveal[count++];
		target[0] = x;
		target[1] = y;
		target[2] = front;
		target[3] = radius * radius;
		if (count == std::size(view.reveal)) break;
	}
	view.revealControl[0] = float(count);
	view.revealControl[1] = options.wallFade;
}

Graphics::ViewData Renderer::DescribeView(Camera& camera, float2 size, const RenderScene& scene)
{
	Graphics::ViewData view{};
	view.style[0] = float(camera.Profile());
	view.style[1] = camera.frustum.type == OrthographicFrustum ? 1.f : 0.f;
	const float4x4 viewMatrix = float4x4(camera.frustum.ViewMatrix());
	// MathGeoLib already uses Vulkan depth [0, w] for orthographic views.
	const float4x4 depthRange(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1);
	auto projection = camera.frustum.ProjectionMatrix();
	if (camera.frustum.type == PerspectiveFrustum) projection = depthRange * projection;
	// Shaders store matrices by column and MathGeoLib stores them by row.
	memcpy(view.view, viewMatrix.Transposed().ptr(), sizeof view.view);
	memcpy(view.projection, projection.Transposed().ptr(), sizeof view.projection);
	auto viewProjection = projection * viewMatrix;
	memcpy(view.viewProjection, viewProjection.Transposed().ptr(), sizeof view.viewProjection);
	RevealTargets(view, camera, scene, viewProjection, size);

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
			const bool directionalA = a.position[3] == 0, directionalB = b.position[3] == 0;
			if (directionalA || directionalB) return directionalA && !directionalB;
			return DistanceSquared(a, position) < DistanceSquared(b, position);
		});
		lights.resize(Graphics::maxLights);
	}
	std::ranges::copy(lights, view.lights);
	view.lightCount[0] = uint32_t(lights.size());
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


static bool InstanceProperties(const RenderItem& item, const Material& material, Graphics::InstanceData& data)
{
	const auto& values = item.component->properties.values;
	if (values.empty()) return true;
	if (values.size() != 1 || values.begin()->first != "color") return false;
	auto color = std::get_if<float4>(&values.begin()->second);
	if (!color || color->w < 0) return false;
	const auto& id = material.ShaderId();
	if (id != Shader::lit && id != Shader::unlit && id != Shader::pbr && id != Shader::toon &&
		id != Shader::polyx && id != Shader::flat && id != Shader::vertexLit && id != Shader::matCap) return false;
	auto linear = ShaderValues::ToLinear(*color);
	memcpy(data.tint, linear.ptr(), sizeof data.tint);
	return true;
}

// Keep scene order for equal-depth fragments. Only adjacent draws with the same
// asset, geometry, winding and shader can share the instance buffer.
static size_t DrawInstances(const RenderScene& scene, const std::vector<size_t>& visible, size_t first,
	Material& material, bool depth, std::vector<Graphics::InstanceData>& instances)
{
	const auto& item = scene.items[visible[first]];
	if (item.component->skinIndex >= 0 || item.visualPose || first + 1 == visible.size()) return 0;
	if (scene.items[visible[first + 1]].component->GetSharedMaterial().get() != &material) return 0;
	auto* shader = material.GetShader();
	if (!shader || !shader->HasPass(ShaderPass::Instanced)) return 0;
	const bool mirrored = item.pose.Determinant3() < 0;
	const auto geometry = item.Geometry();
	instances.clear();
	for (size_t i = first; i < visible.size() && instances.size() < Graphics::maxInstances; ++i)
	{
		const auto& next = scene.items[visible[i]];
		if (next.component->skinIndex >= 0 || next.visualPose || next.component->GetSharedMaterial().get() != &material ||
			next.Geometry() != geometry || (next.pose.Determinant3() < 0) != mirrored) break;
		Graphics::InstanceData data;
		if (!InstanceProperties(next, material, data)) break;
		data.object = Renderer::DescribeObject(next);
		instances.push_back(data);
	}
	if (instances.size() < 2) return 0;
	const auto prepared = material.PreparePass(ShaderPass::Instanced, {});
	Graphics::DrawOptions options;
	options.state = prepared.state;
	options.depthTest = depth;
	options.mirrored = mirrored;
	options.instances = uint32_t(instances.size());
	Graphics::Draw(geometry, prepared.program, options, prepared.binding, nullptr, instances.data());
	return instances.size();
}

void Renderer::Draw(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible,
	bool depth, bool includeEmitters)
{
	auto view = DescribeView(camera, size, scene);
	if (!visible.empty() && camera.drawMode == DrawMode::Shaded) ShadowAtlas::Render(camera, scene, view);
	const auto clusters = LightClusters::Build(camera, view, scene.lights);
	Graphics::TextureBinding environment;
	Graphics::ReflectionMaps reflections{};
	if (!camera.options.skybox.empty() && camera.drawMode != DrawMode::Unlit)
	{
		auto* sky = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
		if (sky && sky->problem.empty() && !sky->GetProjectFile().empty())
		{
			environment = sky->Environment(view);
			reflections = sky->Reflections(view);
		}
	}
	Graphics::SetView(view, clusters, environment, reflections);
	if (visible.empty() && (!includeEmitters || scene.emitters.empty())) return;
	// Shown when an object has no usable material.
	static Material missing("Missing", Shader::error);

	struct Call
	{
		const RenderItem* item;
		std::shared_ptr<Material> material;
		ComponentParticleEmitter* emitter;
		int layer, order;
		float distance;
	};
	auto draw = [&](const RenderItem& item, Material& material)
	{
		const auto prepared = material.PreparePass(ShaderPass::Forward, item.component->properties);
		Graphics::DrawOptions options;
		options.state = prepared.state;
		options.depthTest = depth;
		const auto object = DescribeObject(item);
		options.mirrored = item.pose.Determinant3() < 0;
		Graphics::Draw(item.Geometry(), prepared.program, options, prepared.binding, &object);
	};

	if (camera.drawMode != DrawMode::Wireframe)
	{
		std::vector<Call> transparent;
		auto distance = [&](const float3& center)
		{
			const auto offset = center - camera.frustum.pos;
			if (camera.frustum.type == OrthographicFrustum) return offset.Dot(camera.frustum.front);
			return offset.LengthSq();
		};
		std::vector<Graphics::InstanceData> instances;
		for (size_t i = 0; i < visible.size(); ++i)
		{
			const auto& item = scene.items[visible[i]];
			auto material = item.component->GetSharedMaterial();
			if (material && material->GetShader() && material->Transparent())
			{
				transparent.push_back({&item, material, nullptr, item.component->sortingLayer,
					item.component->sortingOrder, distance(item.bounds.CenterPoint())});
			}
			else
			{
				const auto count = material ? DrawInstances(scene, visible, i, *material, depth, instances) : 0;
				if (count) i += count - 1;
				else draw(item, material ? *material : missing);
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
				float3 center;
				if (emitter->TransparentCenter(center))
					transparent.push_back({nullptr, {}, emitter, emitter->sortingLayer, emitter->sortingOrder, distance(center)});
			}
		}
		std::ranges::stable_sort(transparent, [](const Call& a, const Call& b)
		{
			if (a.layer != b.layer) return a.layer < b.layer;
			if (a.order != b.order) return a.order < b.order;
			return a.distance > b.distance;
		});
		for (auto& call : transparent)
		{
			if (call.emitter) call.emitter->Draw(camera, depth);
			else draw(*call.item, *call.material);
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
		if (!camera.options.culling)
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

void Renderer::Render(bool game, bool valid, const RenderScene& source, ModuleUI* ui)
{
	RenderTrace::Scope timing{game ? "game" : "scene"};
	meshes.clear();
	cleanMeshes.clear();
	numOfMeshes = 0;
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
	numOfMeshes = int(meshes.size());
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
		Draw(lens, cleanSize, clean, cleanMeshes);
		Graphics::EndTarget();
	}
	auto* pass = std::exchange(overlay, nullptr);
	if (pass && valid) pass->Prepare(*owner, size, scene, meshes);
	frameBuffer->Begin(!pass && (!ui || ui->canvases.empty()) && meshes.empty() && !Gizmos::HasGeometry(game));
	Draw(*owner, size, scene, meshes);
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
