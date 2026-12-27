#include "Renderer.h"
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

void RenderScene::Clear()
{
	items.clear();
	emitters.clear();
	lights.clear();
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
	if (light.Describe(data, pose)) lights.push_back(data);
}

static void CollectNode(GameObject* node, RenderScene& scene, const std::function<bool(GameObject*)>& exclude)
{
	if (!node->active || (exclude && exclude(node))) return;
	if (auto* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)) scene.AddMesh(mesh);
	if (auto* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER); emitter && emitter->active)
		scene.emitters.push_back(emitter);
	if (auto* light = node->GetComponent<ComponentLight>(LIGHT)) scene.AddLight(*light);
	for (auto* child : node->children)
	{
		CollectNode(child, scene, exclude);
	}
}

void Renderer::Collect(GameObject* root, RenderScene& scene, const std::function<bool(GameObject*)>& exclude)
{
	scene.Clear();
	if (!root) return;
	scene.ambient = root->ambient;
	CollectNode(root, scene, exclude);
}

static float DistanceSquared(const Graphics::LightData& light, const float3& position)
{
	return float3(light.position[0], light.position[1], light.position[2]).DistanceSq(position);
}

Graphics::ViewData Renderer::DescribeView(Camera& camera, float2 size, const RenderScene& scene)
{
	Graphics::ViewData view{};
	const float4x4 viewMatrix = float4x4(camera.frustum.ViewMatrix());
	// MathGeoLib already uses Vulkan depth [0, w] for orthographic views.
	const float4x4 depthRange(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1);
	auto projection = camera.frustum.ProjectionMatrix();
	if (camera.frustum.type == PerspectiveFrustum) projection = depthRange * projection;
	// Shaders store matrices by column and MathGeoLib stores them by row.
	memcpy(view.view, viewMatrix.Transposed().ptr(), sizeof view.view);
	memcpy(view.projection, projection.Transposed().ptr(), sizeof view.projection);
	memcpy(view.viewProjection, (projection * viewMatrix).Transposed().ptr(), sizeof view.viewProjection);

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
	return view;
}

Graphics::ObjectData Renderer::DescribeObject(const RenderItem& item)
{
	Graphics::ObjectData object;
	float4x4 inverse = item.pose;
	if (!inverse.Inverse()) inverse = float4x4::identity;
	memcpy(object.objectToWorld, item.pose.ptr(), sizeof object.objectToWorld);
	memcpy(object.worldToObject, inverse.ptr(), sizeof object.worldToObject);
	return object;
}

void Renderer::Draw(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, bool depth)
{
	Graphics::SetView(DescribeView(camera, size, scene));
	if (visible.empty() && scene.emitters.empty()) return;
	// Shown when an object has no usable material.
	static Material missing("Missing", Shader::error);

	struct Call
	{
		const RenderItem* item;
		std::shared_ptr<Material> material;
		float distance;
	};
	auto draw = [&](const RenderItem& item, Material& material)
	{
		const auto& prepared = material.Prepare();
		Graphics::DrawOptions options;
		options.state = prepared.state;
		options.depthTest = depth;
		const auto object = DescribeObject(item);
		Graphics::Draw(item.component->Geometry(), prepared.program, options, prepared.binding, &object);
	};

	if (camera.drawMode != DrawMode::Wireframe)
	{
		std::vector<Call> transparent;
		for (auto index : visible)
		{
			auto& item = scene.items[index];
			auto material = item.component->GetSharedMaterial();
			if (material && material->GetShader() && material->Transparent())
			{
				transparent.push_back({&item, material, item.bounds.CenterPoint().DistanceSq(camera.frustum.pos)});
			}
			else draw(item, material ? *material : missing);
		}
		// Blending needs the farthest object first.
		std::ranges::stable_sort(transparent, std::greater{}, &Call::distance);
		for (auto* emitter : scene.emitters) emitter->Draw(camera, depth);
		for (auto& call : transparent)
		{
			draw(*call.item, *call.material);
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
			auto edges = item.component->Edges();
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
		auto include = [&]
		{
			indices.push_back(i);
			if (!object || !object->parent || items[i].component->skinIndex < 0) return;
			if (auto* animator = object->parent->GetComponent<ComponentAnimator>(ANIMATOR))
			{
				float distance = items[i].bounds.CenterPoint().Distance(camera.frustum.pos);
				if (!animator->visible || distance < animator->distance) animator->distance = distance;
				animator->visible = true;
			}
		};
		if (!camera.options.culling)
		{
			include();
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
		if (visible) include();
	}
}

void Renderer::Render(bool game, bool valid, const RenderScene& scene, ModuleUI* ui)
{
	const auto& items = scene.items;
	RenderTrace::Scope timing{game ? "game" : "scene"};
	meshes.clear();
	cleanMeshes.clear();
	numOfMeshes = 0;
	if (!Graphics::Recording())
	{
		Gizmos::Detail::ClearGeometry(game);
		return;
	}
	if (valid) Cull(*owner, items, meshes);
	numOfMeshes = int(meshes.size());
	if (RenderTrace::enabled && valid)
	{
		RenderTrace::counts.candidates += items.size();
		RenderTrace::counts.visible += meshes.size();
	}
	if (!game && cleanTarget)
	{
		if (cleanCamera) Cull(*cleanCamera, items, cleanMeshes);
		Graphics::BeginTarget(cleanTarget);
		Draw(cleanCamera ? *cleanCamera : *owner, cleanSize, scene, cleanCamera ? cleanMeshes : meshes);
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
