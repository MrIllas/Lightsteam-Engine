#include "SceneDisplay.h"
#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ResourceMesh.h"
#include "Material.h"
#include "ShaderManager.h"
#include <algorithm>

SceneDisplay::SceneDisplay(const SceneSettings& settings) : settings(settings)
{
}

SceneDisplay::~SceneDisplay()
{
	Graphics::Destroy(quad);
}

Graphics::Handle SceneDisplay::CreateQuad()
{
	const Graphics::VertexData points[] = {{{-1, -1, 0}}, {{1, -1, 0}}, {{1, 1, 0}}, {{-1, 1, 0}}};
	const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
	return Graphics::CreateMesh(points, 4, indices, 6);
}

void SceneDisplay::Prepare(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible)
{
	picking.Render(camera, size, scene, visible);
	hasMask = false;
	if (!quad && (settings.gridVisible || (settings.gizmos && settings.outline)))
		quad = CreateQuad();
	if (!settings.gizmos || !settings.outline)
		return;
	Graphics::DrawOptions options;
	options.state.cull = Graphics::CullMode::Off;
	options.writeAlpha = true;
	static Material selection("Selection", Shader::selection);
	for (uint64_t index : visible)
	{
		const RenderItem& item = scene.items[index];
		GameObject* owner = item.component->owner;
		const SceneHighlight highlight = settings.Highlight(owner);
		if (highlight == SceneHighlight::None)
			continue;
		if (!hasMask)
		{
			mask.Resize(int(size.x), int(size.y));
			mask.Begin();
			Graphics::SetView(Renderer::DescribeView(camera, size, scene));
			hasMask = true;
		}
		Graphics::ObjectData object = Renderer::DescribeObject(item);
		// LS_SelectionMask encodes red minus green as +1 (selected), -1 (child) or +0.5 (Find).
		object.settings[3] = owner->selected ? 1.f : 0.f;
		if (highlight == SceneHighlight::Preview)
			object.settings[3] = .75f;
		std::shared_ptr<Material> material = item.component->GetSharedMaterial();
		Shader* shader = material ? material->GetShader() : nullptr;
		MaterialDraw pass;
		if (shader && shader->HasPass(ShaderPass::Selection))
		{
			pass = material->PreparePass(ShaderPass::Selection, item.component->properties);
			options.state.cull = pass.state.cull;
		}
		else
		{
			selection.Set("primary", object.settings[3]);
			pass = selection.Prepare();
			options.state.cull = Graphics::CullMode::Off;
		}
		options.mirrored = item.Mirrored(camera);
		Graphics::Draw(item.Geometry(), pass.program, options, pass.binding, &object);
	}
	if (hasMask)
		mask.End();
}

void SceneDisplay::DrawGrid(const Camera& camera, const SceneGrid& grid, Graphics::Handle quad)
{
	const ScenePlane plane = grid.Plane(camera);
	const Quat orientation = grid.Rotation();
	const int horizontal = plane == ScenePlane::YZ ? 1 : 0;
	const int vertical = plane == ScenePlane::XY ? 1 : 2;
	const float3 axes[] = {float3::unitX, float3::unitY, float3::unitZ};
	const float4 colors[] = {{.85f, .08f, .05f, 1}, {.08f, .6f, .12f, 1}, {.03f, .26f, .95f, 1}};
	const float3 u = orientation.Transform(axes[horizontal]);
	const float3 v = orientation.Transform(axes[vertical]);
	const float3 offset = camera.frustum.pos - grid.position;
	float reach = camera.frustum.farPlaneDistance * 2;
	if (camera.frustum.type == OrthographicFrustum)
	{
		reach = (std::max)({reach, camera.frustum.orthographicHeight, camera.frustum.orthographicWidth});
	}
	static Material lines("Grid", Shader::grid);
	lines.Set("gridOrigin", float4(grid.position, reach));
	lines.Set("gridU", float4(u, offset.Dot(u)));
	lines.Set("gridV", float4(v, offset.Dot(v)));
	lines.Set("gridStyle", float4(grid.size, grid.opacity, reach, 0));
	lines.Set("colorU", colors[horizontal]);
	lines.Set("colorV", colors[vertical]);
	const MaterialDraw& pass = lines.Prepare();
	Graphics::DrawOptions options;
	options.state = {Graphics::BlendMode::Alpha, Graphics::CullMode::Off, false};
	options.depthTest = !grid.drawOnTop;
	options.surfaceOverlay = options.depthTest;
	Graphics::Draw(quad, pass.program, options, pass.binding);
}

void SceneDisplay::DrawOutline()
{
	Shader* shader = ShaderManager::Find(Shader::outline);
	if (!shader)
		return;
	Graphics::Handle program = shader->Handle();
	Graphics::DrawOptions options;
	options.state = {Graphics::BlendMode::Alpha, Graphics::CullMode::Off, false};
	const Graphics::Program& layout = shader->Program();
	std::vector<uint8_t> block(layout.blockSize);
	for (float alpha : {.35f, 1.f})
	{
		std::memcpy(block.data() + layout.uniforms.at(0).offset, &alpha, sizeof(alpha));
		Graphics::MaterialBinding binding = Graphics::BindMaterial(program, block, {{mask.GetTexture()}});
		options.depthTest = alpha == 1.f;
		Graphics::Draw(quad, program, options, binding);
	}
}

void SceneDisplay::DrawLines(const RenderItem& item)
{
	ComponentMeshRenderer* component = item.component;
	GameObject* owner = component->owner;
	const Debug_Normals type = component->Normals();
	const bool vertex = settings.vertexNormals && (type == VERTEX || type == BOTH);
	const bool face = settings.faceNormals && (type == FACE || type == BOTH);
	const bool bounds = settings.layers.at("MeshRenderer").Visible(owner->selected);
	const bool wire = settings.selectionWire && owner->selected;
	if (!vertex && !face && !bounds && !wire)
		return;
	static Material lines("Scene lines", Shader::debug);
	const Graphics::ObjectData object = Renderer::DescribeObject(item);
	Graphics::DrawOptions options;
	options.lines = true;
	options.surfaceOverlay = true;
	options.state = {Graphics::BlendMode::Opaque, Graphics::CullMode::Off, false};
	MeshRenderer* mesh = item.lod ? item.lod : component->Resource()->meshRenderer;
	if (wire)
	{
		lines.Set("lineColor", float4(1, .32f, .025f, 1));
		const MaterialDraw& pass = lines.Prepare();
		Graphics::Draw(item.Edges(), pass.program, options, pass.binding, &object);
	}
	if (!vertex && !face && !bounds)
		return;
	Debug_Normals normals = OFF;
	if (vertex)
		normals = VERTEX;
	if (face)
		normals = vertex ? BOTH : FACE;
	lines.Set("lineColor", float4(1, 0, 0, 1));
	const MaterialDraw& pass = lines.Prepare();
	for (unsigned int geometry : mesh->DebugGeometry(normals, bounds))
	{
		Graphics::Draw(geometry, pass.program, options, pass.binding, &object);
	}
}

void SceneDisplay::Draw(Camera& camera, const RenderScene& scene, const std::vector<size_t>& visible)
{
	if (settings.gridVisible)
		DrawGrid(camera, settings.grid, quad);
	if (!settings.gizmos)
		return;
	for (uint64_t index : visible)
		DrawLines(scene.items[index]);
	if (hasMask)
		DrawOutline();
}
