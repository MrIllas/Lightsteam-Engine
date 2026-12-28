#include "AudioEditor.h"
#include "ModuleAudio.h"
#include "Application.h"
#include "InspectorPlay.h"
#include "CameraAsset.h"
#include "EmberPreview.h"
#include "InspectorComponents.h"
#include "ComponentColliders.h"
#include "Primitives.h"
#include "ProjectHistory.h"
#include "WindowHierarchy.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "WindowProjectSettings.h"
#include "ImGuiFileDialog/ImGuiFileDialog.h"
#include "ModuleEditor.h"
#include "Loggs.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include "Authoring.h"
#include "GameBuilder.h"
#include "PrefabTests.h"
#include "ApiProbe.h"
#include "MathProbe.h"
#include "CurveEditor.h"
#include "PrefabEditor.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "ComponentScript.h"
#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "VisualPick.h"
#include "ResourceMaterial.h"
#include "ResourceShader.h"
#include "Material.h"
#include "ShaderGlobals.h"
#include "imgui_internal.h"
#include "Gizmos/Gizmos.h"
#include "GraphicsTest.h"
#include "SceneTransform.h"
#include "SceneDisplay.h"
#include "SceneGizmos.h"
#include "SceneNavigation.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include "ResourceMesh.h"
#include "MeshRenderer.h"
#include "ResourceTexture.h"
#include "ImGuizmo/ImGuizmo.h"
#include <stdexcept>
#include "NativeWindow/NativeWindowProperties.h"

using namespace Authoring;
namespace
{
	void Require(bool ok, std::string reason)
	{
		if (!ok) throw std::runtime_error(reason);
	}
	Json Expect(Result r)
	{
		if (!r.ok) throw std::runtime_error(r.data.dump());
		return r.data;
	}
}
void GizmoTest(Application& app)
{
	auto& p = GetProject();
	auto& scene = *app.scene;
	while (p.Busy())
	{
		p.Poll();
		SDL_Delay(1);
	}
	p.SetAutoCompile(false);
	const std::string path = "Assets/Probe.cs";
	Expect(p.Create(path));
	Expect(p.Edit(path, p.Buffers().at(path).revision, R"(using Lightsteam;
[SceneIcon("Assets/probe.tga")]
public class Probe : Behaviour {
    public float radius = 2;
    public int updates;
    public Mesh mesh;
    public Texture icon;
    bool awake;
    public override void Awake() { awake = true; Debug.Log("awake"); }
    public override void OnDrawGizmos() {
        var p = transform.Position;
        if ((transform.LocalToWorldMatrix.TransformPoint(Vector3.Zero)-p).Length() > .001f)
            throw new System.Exception("Matrix convention");
        if (awake) throw new System.Exception("Gizmo fault");
        try { GameObject.Create("forbidden"); throw new System.Exception("Unexpected creation"); }
        catch (System.InvalidOperationException) {}
        transform.Position = new Vector3(99,99,99);
        Gizmos.Color = new Color(1,0,0);
        Gizmos.DrawText(new Vector2(8,8),"screen");
        Gizmos.DrawLabel(p,"world");
        if (Gizmos.Button(p,10,"edit")) {
            radius++;
            transform.Position = p+Vector3.Right;
        }
    }
    public override void OnDrawGizmosSelected() {
        if (Gizmos.Color.G != 1 || Gizmos.LineWidth != 1 || !Gizmos.DepthTest)
            throw new System.Exception("Style leaked");
        Gizmos.Matrix = transform.LocalToWorldMatrix;
        var o = Vector3.Zero;
        var q = Quaternion.Identity;
        var x = Vector3.Right;
        var y = Vector3.Up;
        var s = new Vector3(1,1,1);
        Gizmos.DrawLine(o,x);
        Gizmos.DrawRay(o,y);
        Gizmos.DrawWireSphere(o,radius);
        Gizmos.DrawWireCube(o,s);
        Gizmos.DrawFrustum(o,q,60,.1f,5,1.5f);
        Gizmos.DrawArc(o,y,x,90,radius);
        Gizmos.DrawBezier(o,x,y,x+y);
        if (mesh == null || icon == null) throw new System.Exception("Typed asset binding");
        Gizmos.DrawMesh(mesh,o,q,s);
        Gizmos.DrawIcon(o,icon);
        _ = Gizmos.PositionHandle(o);
        _ = Gizmos.RotationHandle(q,x);
        _ = Gizmos.ScaleHandle(s,y);
        _ = Gizmos.RadiusHandle(o,radius);
        _ = Gizmos.Slider(o,x);
        _ = Gizmos.FreeMoveHandle(x+y);
    }
    public override void Update() {
        updates++;
        Gizmos.DepthTest=false;
        Gizmos.DrawCube(transform.Position,new Vector3(1,1,1));
    }
    public override void LateUpdate() {
        if (!Gizmos.DepthTest || Gizmos.Button(Vector3.Zero)) throw new System.Exception("Play drawing state");
        Gizmos.DrawSphere(transform.Position,radius);
    }
})"));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	Require(p.Types().at("Probe").at("sceneIcon") == "Assets/probe.tga" && p.Types().at("Probe").at("gizmos") == true,
		"Script Scene icon or gizmo metadata missing");
	auto parent = new GameObject("Parent");
	auto child = new GameObject("Child");
	scene.Authored()->AddChildren(parent);
	parent->AddChildren(child);
	auto transform = parent->GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = {0, 0, 4};
	transform->rotation = {0, 0, 90};
	transform->localScale = {2, 2, 2};
	auto pose = child->GetComponent<ComponentTransform>(TRANSFORM);
	const auto original = pose->GetWorldMatrix();
	for (const float3 scale : {float3(2, 3, 4), float3(-2, 3, 4)})
	{
		pose->position = {1, 2, 3};
		pose->rotation = {17, 29, -5};
		pose->localScale = scale;
		const auto expected = pose->GetWorldMatrix();
		pose->position = pose->rotation = float3::zero;
		pose->localScale = float3::one;
		pose->SetWorldMatrix(expected);
		Require(pose->GetWorldMatrix().Equals(expected, .001f) && pose->rotation.Equals({17, 29, -5}, .01f), "World matrix round trip");
	}
	pose->SetWorldMatrix(original);
	Require(pose->GetWorldMatrix().Equals(original, .001f), "World matrix restoration");
	pose->position = pose->rotation = float3::zero;
	pose->localScale = float3::one;
	puts("PASS world matrix round trip under a rotated and scaled parent");
	auto id = Expect(p.Attach(scene, child->uuid, "Probe")).value("instanceId", "");
	Expect(p.SetField(scene, id, "radius", 5));
	Require(!p.SetField(scene, id, "mesh", "missing").ok, "Invalid mesh accepted");
	auto pool = ResourceProperties::Instance();
	auto mesh = static_cast<ResourceMesh*>(pool->CreateResource("Assets/probe.fbx", RESOURCE_TYPE::MESH));
	auto icon = static_cast<ResourceTexture*>(pool->CreateResource("Assets/probe.tga", RESOURCE_TYPE::TEXTURE));
	pool->resources[mesh->GetUUID()] = mesh;
	pool->resources[icon->GetUUID()] = icon;
	Meshe triangle{};
	triangle.vertices.resize(3);
	triangle.vertices[0].position = {-1, -1, 0};
	triangle.vertices[1].position = {1, -1, 0};
	triangle.vertices[2].position = {0, 1, 0};
	triangle.indices = {0, 1, 2};
	mesh->meshRenderer = new MeshRenderer(std::move(triangle));
	mesh->IncreaseRC();
	uint32_t pixel = 0xff1155cc;
	icon->texture = new TextureData();
	icon->texture->texture.id = Graphics::CreateTexture(1, 1, &pixel);
	icon->IncreaseRC();
	Graphics::UiTexture(icon->texture->texture.id);
	Require(!p.SetField(scene, id, "mesh", icon->GetUUID()).ok, "Texture accepted as a mesh");
	Expect(p.SetField(scene, id, "mesh", mesh->GetUUID()));
	Expect(p.SetField(scene, id, "icon", icon->GetUUID()));
	auto previous = ImGui::GetCurrentContext();
	auto restore = [previous](ImGuiContext* context)
	{
		ImGui::DestroyContext(context);
		ImGui::SetCurrentContext(previous);
	};
	std::unique_ptr<ImGuiContext, decltype(restore)> isolated(ImGui::CreateContext(), restore);
	auto* context = isolated.get();
	ImGui::SetCurrentContext(context);
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {400, 400};
	io.ConfigInputTrickleEventQueue = false;
	unsigned char* pixels;
	int width, height;
	io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
	Camera camera;
	camera.SetAspectRatio(1);
	auto begin = [&](bool down, float x, float y = 200.f, bool game = false)
	{
		io.AddMousePosEvent(x, y);
		io.AddMouseButtonEvent(0, down);
		ImGui::NewFrame();
		ImGuizmo::BeginFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("Scene", nullptr, ImGuiWindowFlags_NoDecoration);
		if (!game) Gizmos::Begin(camera, {0, 0}, {400, 400}, true);
	};
	auto end = [&]()
	{
		Gizmos::End();
		ImGui::End();
		ImGui::EndFrame();
		return Gizmos::HasGeometry();
	};
	auto frame = [&](bool selected, bool down, float x = 20.f)
	{
		begin(down, x);
		p.DrawGizmos(app, selected ? child->uuid : "");
		if (x == 200) Require(Gizmos::CapturesMouse(), "Missed script button");
		return end();
	};
	Require(!frame(false, false) && frame(true, false), "Selected callback missing or unconditionally drawn");
	begin(false, 20);
	p.DrawGizmos(app, "", {{"selected", {{child->uuid, true}}}});
	Require(end(), "Multi-selection did not reach script callbacks");
	begin(false, 20);
	p.DrawGizmos(app, child->uuid, {{"disabled", {{"Probe", true}}}});
	Require(!end(), "Hidden script gizmo was submitted");
	Require(child->GetComponent<ComponentTransform>(TRANSFORM)->position.Equals(float3::zero), "Unsolicited transform assignment");
	Expect(p.ChangeScript(scene, id, Change::Disable));
	Require(!frame(true, false), "Disabled script drew gizmos");
	Expect(p.ChangeScript(scene, id, Change::Enable));
	parent->active = false;
	Require(!frame(true, false), "Inactive hierarchy drew gizmos");
	parent->active = true;
	frame(true, true, 200);
	frame(true, false, 200);
	auto& fields = child->GetComponent<ComponentScript>(SCRIPT)->entries[0].fields;
	Require(fields.at("radius").at("value") == 6, "Button field edit");
	Require(child->GetComponent<ComponentTransform>(TRANSFORM)->position.Equals({0, -.5f, 0}), "Parent-space edit");
	Require(Scripts::messages.empty(), "Edit lifecycle or callback error: " + Scripts::messages.dump());
	Require(scene.SaveScene("Assets/Scenes/Gizmos.sc"), scene.LastError());
	auto before = p.Inspect(scene);
	Expect(p.SetControl(scene, Control::Play));
	Expect(p.SetControl(scene, Control::Pause));
	Expect(p.SetControl(scene, Control::Tick));
	Require(frame(false, false) && frame(false, false), "Paused drawing lost");
	begin(false, 20);
	p.DrawGizmos(app, "", {{"disabled", {{"Probe", true}}}});
	Require(!end() && frame(false, false), "Filtering a paused script lost or leaked its drawing");
	Expect(p.SetControl(scene, Control::Tick));
	auto live = p.Inspect(scene).at("live").at(id);
	Require(!live.at("failed").get<bool>() && live.at("values").at("updates") == 2, "Gizmo fault stopped gameplay");
	Require(Scripts::messages.size() == 2 && Scripts::messages.back().at("op") == "fault", "Gizmo fault isolation");
	Expect(p.SetControl(scene, Control::Stop));
	Require(!frame(false, false) && before == p.Inspect(scene), "Play state leaked into Edit");
	Require(mesh->GetRC() == 1 && icon->GetRC() == 1, "Gizmo asset reference leaked");
	puts("PASS typed mesh and texture bindings and resource lifetime");
	float3 center(0, 0, 4);
	for (int type = 0; type < 3; ++type)
	{
		auto drag = [&](float x, float y, bool down)
		{
			begin(down, x, y);
			Gizmos::matrix = float4x4::FromTRS(center, Quat::identity, float3(2, 2, 2));
			float3 result;
			if (type == 0) result = Gizmos::FreeMoveHandle(float3::zero);
			else if (type == 1) result = Gizmos::Slider(float3::zero, float3::unitX);
			else result = {Gizmos::RadiusHandle(float3::zero, 0), 0, 0};
			Require(Gizmos::CapturesMouse(), "Handle lost capture");
			end();
			return result;
		};
		drag(200, 200, true);
		auto moved = drag(250, 220, true);
		Require(fabsf(moved.x) > .1f && (type == 0 ? fabsf(moved.y) > .05f : moved.y == 0),
			"Wrong movement constraint for handle " + std::to_string(type));
		drag(250, 220, false);
	}
	puts("PASS free movement, slider, radius and matrix conversion");
	fflush(stdout);
	auto local = child->GetComponent<ComponentTransform>(TRANSFORM);
	auto saved = local->position;
	local->position = float3::zero;
	{
		auto* selection = SceneProperties::Instance();
		selection->Select(child, false);
		SceneSettings settings;
		settings.center = false;
		SceneTransform tools;
		auto tool = [&](int op, float x, float y, bool down)
		{
			begin(down, x, y);
			settings.operation = op;
			Gizmos::Detail::view.snaps = settings.Snapping();
			tools.Draw(settings, scene.generation);
			bool captured = Gizmos::CapturesMouse();
			end();
			return captured;
		};
		tool(ImGuizmo::TRANSLATE, 200, 200, false);
		Require(tool(ImGuizmo::TRANSLATE, 200, 200, true), "Translation capture");
		tool(ImGuizmo::TRANSLATE, 240, 200, true);
		tool(ImGuizmo::TRANSLATE, 240, 200, false);
		Require(fabsf(local->position.y) > .1f && fabsf(local->position.x) < .001f, "Translation missed parent basis");
		local->position = float3::zero;
		Require(tool(ImGuizmo::SCALE, 200, 200, true), "Scale capture");
		tool(ImGuizmo::SCALE, 240, 200, true);
		tool(ImGuizmo::SCALE, 240, 200, false);
		Require(local->localScale.x > 1 && local->localScale.IsFinite(), "Scale drag");
		local->localScale = float3::one;
		int ring = 60;
		while (ring > 10 && !tool(ImGuizmo::ROTATE, 200.f + ring, 200, false))
		{
			--ring;
		}
		Require(tool(ImGuizmo::ROTATE, 200.f + ring, 200, true), "Rotation capture");
		tool(ImGuizmo::ROTATE, 200.f + ring, 225, true);
		tool(ImGuizmo::ROTATE, 200.f + ring, 225, false);
		Require(local->rotation.IsFinite() && fabsf(local->rotation.z) > 1, "Rotation drag");
		local->rotation = float3::zero;
		local->position = saved;
		puts("PASS parented W/E/R drags");
		selection->Select(parent, false);
		selection->Select(child, true);
		Require(selection->GetSelectedGO() == child, "Active selection ignored click order");
		selection->Select(child, false);
		settings.snaps.move = true;
		local->position = float3::zero;
		auto drag = [&](float x, bool down)
		{
			tool(ImGuizmo::TRANSLATE, x, 200, down);
		};
		drag(200, false);
		drag(200, true);
		drag(241, true);
		auto world = local->GetWorldMatrix().Transposed().TranslatePart();
		Require(fabsf(world.x) > .1f && fabsf(world.x * 4 - roundf(world.x * 4)) < .001f, "Parented incremental snap");
		io.AddKeyEvent(ImGuiKey_Escape, true);
		drag(241, true);
		io.AddKeyEvent(ImGuiKey_Escape, false);
		drag(241, false);
		Require(local->position.Equals(float3::zero), "Escape left a transform change");

		settings.snaps.absolute = true;
		settings.grid.position.x = .1f;
		local->position = {0, -.15f, 0};
		drag(174, false);
		drag(174, true);
		drag(116, true);
		drag(116, false);
		world = local->GetWorldMatrix().Transposed().TranslatePart();
		Require(world.Equals({1.1f, 0, 4}, .001f), "Absolute snap ignored grid position or moved a fixed axis: " + std::to_string(world.x));
		settings.space = SceneSpace::Local;
		Require(!settings.Snapping().absolute, "Absolute snap in Local space");

		local->position = float3::zero;
		settings.snaps.scale = true;
		settings.snaps.amount = .3f;
		tool(ImGuizmo::SCALE, 200, 200, false);
		tool(ImGuizmo::SCALE, 200, 200, true);
		tool(ImGuizmo::SCALE, 240, 200, true);
		tool(ImGuizmo::SCALE, 240, 200, false);
		float steps = (local->localScale.x - 1) / settings.snaps.amount;
		Require(steps > .5f && fabsf(steps - roundf(steps)) < .001f, "Additive scale snap: " + std::to_string(steps));
		local->localScale = float3::one;
		settings.snaps.rotate = true;
		tool(ImGuizmo::ROTATE, 200.f + ring, 200, false);
		tool(ImGuizmo::ROTATE, 200.f + ring, 200, true);
		tool(ImGuizmo::ROTATE, 200.f + ring, 225, true);
		tool(ImGuizmo::ROTATE, 200.f + ring, 225, false);
		steps = local->rotation.z / settings.snaps.angle;
		Require(fabsf(steps) > .5f && fabsf(steps - roundf(steps)) < .001f, "Rotation snap in degrees: " + std::to_string(steps));
		local->rotation = float3::zero;

		auto* sibling = new GameObject("Second transform");
		parent->AddChildren(sibling);
		auto* other = sibling->GetComponent<ComponentTransform>(TRANSFORM);
		selection->Select(sibling, true);
		selection->Select(parent, true);
		selection->Select(parent, true);
		Require(selection->GetSelectedGO() == sibling, "Removing the active object lost selection order");
		local->position.y = -.25f;
		other->position.y = .25f;
		auto scaleGroup = [&](float x)
		{
			tool(ImGuizmo::SCALE, x, 200, false);
			tool(ImGuizmo::SCALE, x, 200, true);
			tool(ImGuizmo::SCALE, x + 40, 200, true);
			tool(ImGuizmo::SCALE, x + 40, 200, false);
		};
		settings.center = true;
		scaleGroup(200);
		Require(other->position.y > .26f && other->position.Equals(-local->position, .001f), "Center did not scale group offsets");
		auto offset = other->position;
		auto pivot = camera.frustum.Project(other->GetWorldMatrix().Transposed().TranslatePart());
		auto size = other->localScale.x;
		settings.center = false;
		scaleGroup(200 * (1 + pivot.x));
		Require(other->localScale.x > size && other->position.Equals(offset) && local->position.Equals(-offset, .001f),
			"Pivot scale moved an origin");
		selection->UnselectGO();
		parent->RemoveChildren(sibling);
		delete sibling;
		local->position = float3::zero;
		local->localScale = float3::one;
		SceneGizmos overlays;
		settings.RefreshScripts();
		auto& probe = settings.scripts.at("Probe");
		probe.visible = false;
		auto pickedIcon = [&]()
		{
			begin(false, 200);
			auto* picked = overlays.Draw(app, settings);
			end();
			return picked;
		};
		Require(pickedIcon() == child, "Script icon hit test");
		auto* blocker = new GameObject("Icon occluder");
		scene.Authored()->AddChildren(blocker);
		auto* pose = blocker->GetComponent<ComponentTransform>(TRANSFORM);
		pose->position.z = 2;
		auto* surface = static_cast<ComponentMeshRenderer*>(blocker->CreateComponent(MESH_RENDERER));
		mesh->IncreaseRC();
		surface->SetResourceMesh(mesh);
		Require(!pickedIcon(), "3D icon picked through a mesh");
		settings.icons3D = false;
		Require(pickedIcon() == child, "2D icon hidden behind a mesh");
		settings.icons3D = true;
		pose->position.x = 5;
		Require(pickedIcon() == child, "Moving a mesh left stale icon occlusion");
		pose->position.x = 0;
		auto& hidden = EditorProperties::Instance()->hierarchy.hidden;
		hidden.insert(blocker->uuid);
		Require(pickedIcon() == child, "Hidden mesh blocked an icon");
		hidden.erase(blocker->uuid);
		auto glass = std::make_shared<Material>();
		MaterialState transparent;
		transparent.blend = Graphics::BlendMode::Alpha;
		glass->SetOverrides(transparent);
		surface->SetMaterial(glass);
		Require(pickedIcon() == child, "Transparent mesh blocked an icon");
		scene.Authored()->RemoveChildren(blocker);
		delete blocker;
		Require(pickedIcon() == child, "Removing a mesh left stale icon occlusion");
		probe.showIcon = false;
		Require(!pickedIcon(), "Hidden script icon intercepted pointer");
		puts("PASS Scene icon occlusion, visibility and mesh edits");
		local->position = saved;
		SceneNavigation navigation;
		camera.reference = center;
		navigation.ToggleProjection(camera);
		Require(camera.frustum.type == OrthographicFrustum && camera.frustum.orthographicHeight > 4, "Ortho framing");
		AABB nearEdge({1.9f, -.1f, .2f}, {2.f, .1f, .3f});
		AABB outside({3.f, -.1f, 20.f}, {3.1f, .1f, 21.f});
		Require(camera.ContainsBBox(nearEdge) && !camera.ContainsBBox(outside), "Orthographic width changed with depth");
		Require(settings.grid.Plane(camera) == ScenePlane::XY && settings.grid.plane == ScenePlane::XZ, "Orthographic grid plane");
		begin(false, 200);
		float2 screen;
		bool visible = Gizmos::Detail::Project(center, screen);
		bool behind = Gizmos::Detail::Project(-center, screen);
		end();
		Require(visible && !behind, "Orthographic clipping failed");
		drag(200, false);
		drag(200, true);
		drag(241, true);
		drag(241, false);
		Require(local->position.Equals(saved), "Deselected handle still active");
		navigation.ToggleProjection(camera);
		Require(camera.frustum.type == PerspectiveFrustum && camera.frustum.pos.Equals(float3::zero), "Projection round trip");
		Camera aligned;
		aligned.reference = center;
		navigation.Align(aligned, float3::unitY);
		bool locked = false;
		for (int i = 0; i < 16; ++i)
		{
			begin(false, 20);
			navigation.Update(aligned, {0, 0}, {400, 400}, true, locked);
			end();
		}
		Require(aligned.frustum.front.Equals(-float3::unitY, .001f) && aligned.frustum.pos.Equals(center + float3(0, 4, 0), .001f),
			"Top view lost its focal point");
		puts("PASS Scene selection, Center and Pivot, script icons, snapping, Escape, axis views and orthographic clipping");
	}

	fflush(stdout);
	ImGui::SetCurrentContext(previous);
	camera.SetRenderer({400, 400});
	Camera gameCamera;
	gameCamera.SetRenderer({400, 400});
	for (int i = 0; i < 7; ++i)
	{
		if (i == 2)
		{
			const auto count = Graphics::FrameCount();
			for (int skip = 0; skip < 3; ++skip)
			{
				Graphics::Test::Inject(Graphics::Test::Fault::NoDrawable);
				auto skipped = Graphics::BeginFrame();
				Require(skipped.status == Graphics::FrameStatus::Skipped, "Expected skipped gizmo frame");
				ImGui::SetCurrentContext(context);
				begin(false, 20);
				Gizmos::DrawLine({-1, 0, 2}, {1, 0, 2});
				end();
				ImGui::SetCurrentContext(previous);
				Require(Gizmos::HasGeometry(), "Missing test line");
				camera.renderer->Render(false);
				Graphics::Present(skipped, nullptr);
				Require(!Gizmos::HasGeometry() && Graphics::FrameCount() == count, "Skipped gizmo retained or counted");
			}
			puts("PASS RND-001 skipped gizmo geometry discarded");
		}
		auto frame = Graphics::BeginFrame();
		Require(frame.Recording(), "Gizmo pixel test requires a drawable frame");
		ImGui::SetCurrentContext(context);
		begin(false, 20);
		Gizmos::color = float4(1, 0, 0, 1);
		Gizmos::DrawCube({0, 0, 2}, {1, 1, 1});
		Gizmos::color = float4(0, 0, 1, 1);
		Gizmos::DrawSphere(center, 1);
		Gizmos::depthTest = i % 2 == 0;
		Gizmos::color = float4(0, 1, 0, 1);
		Gizmos::lineWidth = 6;
		Gizmos::DrawLine({-1, .04f, 5}, {1, .04f, 5});
		if (i == 6)
		{
			Gizmos::color = float4(0, 0, 1, .5f);
			Gizmos::DrawLine({-1, 0, 1}, {1, 0, 1});
		}
		if (i == 4)
		{
			Gizmos::color = float4(1, 1, 0, 1);
			Gizmos::DrawMesh(mesh, {0, 0, 1}, Quat::identity, float3::one);
		}
		Gizmos::End();
		Gizmos::Begin(gameCamera, {0, 0}, {400, 400}, true, true);
		Gizmos::color = float4(1, 0, 1, 1);
		Gizmos::DrawSphere(center, 1);
		end();
		ImGui::SetCurrentContext(previous);
		auto target = camera.renderer->GetFrameBufffer()->GetTexture();
		camera.renderer->Render(false);
		gameCamera.renderer->Render(true);
		Graphics::Present(frame, nullptr);
		Require(Graphics::ReadCenter(gameCamera.renderer->GetFrameBufffer()->GetTexture()) == 0xffff00ffu,
			"Game and Scene geometry mixed");
		auto pixel = Graphics::ReadCenter(target);
		if (i == 6)
		{
			// Half-intensity red and blue in linear space encode to 188 in sRGB.
			const int red = pixel & 255;
			const int blue = (pixel >> 16) & 255;
			Require(std::abs(red - 188) <= 1 && std::abs(blue - 188) <= 1 && (pixel & 0xff00) == 0,
				"Alpha blend mismatch: " + std::to_string(pixel));
		}
		else
		{
			Require(pixel == (i == 4 ? 0xff00ffffu : i % 2 == 0 ? 0xff0000ffu
																: 0xff00ff00u),
				"Depth or line width mismatch: " + std::to_string(pixel));
		}
	}
	puts("PASS Vulkan gizmo depth, alpha, color, mesh, line width and frame reuse");
	{
		SceneSettings settings;
		SceneDisplay display(settings);
		GameObject object("Draw mode test");
		object.selected = true;
		object.GetComponent<ComponentTransform>(TRANSFORM)->position = center;
		auto* surface = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
		mesh->IncreaseRC();
		surface->SetResourceMesh(mesh);
		auto material = std::make_shared<Material>();
		MaterialState state;
		state.cull = Graphics::CullMode::Off;
		material->SetOverrides(state);
		surface->SetMaterial(material);
		RenderScene batch;
		batch.AddMesh(surface);
		settings.gridVisible = false;
		RenderTarget clean;
		clean.Resize(400, 400);
		camera.renderer->cleanSize = {400, 400};
		std::vector<uint8_t> scenePixels;
		auto render = [&](DrawMode mode)
		{
			auto token = Graphics::BeginFrame();
			Require(token.Recording(), "Missing Scene frame");
			camera.drawMode = mode;
			auto* renderer = camera.renderer;
			renderer->overlay = &display;
			renderer->cleanTarget = clean.GetTexture();
			const auto target = renderer->GetFrameBufffer()->GetTexture();
			renderer->Render(false, true, batch);
			Graphics::Present(token, nullptr);
			renderer->cleanTarget = 0;
			int w, h;
			auto pixels = Graphics::CaptureCamera(target, w, h);
			auto reference = Graphics::CaptureCamera(clean.GetTexture(), w, h);
			if (settings.gizmos || settings.gridVisible) Require(reference != pixels, "Scene overlay missing");
			else Require(reference == pixels, "Gizmo master left overlays behind");
			scenePixels = std::move(pixels);
			return reference;
		};
		auto shaded = render(DrawMode::Shaded);
		auto edges = render(DrawMode::Wireframe);
		auto unlit = render(DrawMode::Unlit);
		auto combined = render(DrawMode::ShadedWireframe);
		Require(shaded != edges && shaded != unlit && combined != shaded && combined != edges, "Indistinguishable draw modes");
		settings.gizmos = false;
		Require(shaded == render(DrawMode::Shaded), "Master toggle changed draw mode");
		settings.grid.plane = ScenePlane::XY;
		settings.grid.position.z = 5;
		settings.gridVisible = true;
		Require(shaded == render(DrawMode::Shaded), "Grid leaked into clean capture");
		const size_t middle = (200 * 400 + 200) * 4;
		auto gridCoversMesh = [&]()
		{
			return std::memcmp(scenePixels.data() + middle, shaded.data() + middle, 3) != 0;
		};
		Require(settings.grid.drawOnTop && gridCoversMesh(), "Default grid hidden behind mesh");
		settings.grid.drawOnTop = false;
		Require(shaded == render(DrawMode::Shaded) && !gridCoversMesh(), "Depth-tested grid drew through mesh");
		puts("PASS Scene draw modes, outline, grid depth toggle, master switch and clean capture");
	}
	fflush(stdout);
	Require(scene.LoadScene("Assets/Scenes/Gizmos.sc") && before == p.Inspect(scene), "Gizmo save and reload");
	puts("PASS Gizmos callbacks, selection, parented button, field persistence, Pause, Stop and fault isolation");

	Require(scene.LoadScene("Assets/Scenes/Main.sc"), scene.LastError());
	const std::string gamePath = "Assets/GameProbe.cs";
	Expect(p.Create(gamePath));
	Expect(p.Edit(gamePath, p.Buffers().at(gamePath).revision, R"(using Lightsteam;
public class GameProbe : Behaviour {
    public int frames, clicks, leaked, right, updates, sceneFrames;
    public bool fail;
    public Mesh shape;
    public Texture badge;
    public override void OnDrawGameGizmos() {
        frames++;
        if (fail && frames == 5) throw new System.Exception("Game gizmo fault");
        var p = new Vector3(0,0,4);
        if (fail && frames == 4) {
            Gizmos.DrawLine(p, p + Vector3.Right);
            Gizmos.DrawLine(p, p + Vector3.Up);
            return;
        }
        Gizmos.Color = new Color(1,0,1);
        var back = new Vector3(0,0,-4);
        var scale = new Vector3(1,1,1);
        Gizmos.DrawIcon(p,badge);
        Gizmos.DrawIcon(back,badge);
        Gizmos.DrawMesh(shape,p,Quaternion.Identity,scale);
        Gizmos.DrawMesh(shape,back,Quaternion.Identity,scale);
        Gizmos.DrawText(new Vector2(8,8),"Game");
        Gizmos.DrawLabel(p,"Control");
        if (Gizmos.Button(p,10)) {
            clicks++;
            GameObject.Find("Target").transform.Position = new Vector3(1,0,0);
        }
        _ = Gizmos.PositionHandle(new Vector3(1,0,4));
    }
    public override void OnDrawGizmos() { sceneFrames++; }
    public override void Update() {
        updates++;
        if (Input.GetMouseButton(MouseButton.Left) || Input.GetMouseButtonUp(MouseButton.Left)) leaked++;
        if (Input.GetMouseButton(MouseButton.Right)) right++;
    }
})"));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	auto target = new GameObject("Target");
	scene.Authored()->AddChildren(target);
	auto gameId = Expect(p.Attach(scene, scene.Authored()->children.front()->uuid, "GameProbe")).value("instanceId", "");
	auto cube = Json::parse(GameFiles::Read("Packages/Primitives/cube.fbx.meta")).at("Model Meshes").at(0).at("Uuid");
	auto badge = Json::parse(GameFiles::Read("Assets/GameIcon.png.meta")).at("UUID");
	Expect(p.SetField(scene, gameId, "shape", cube));
	Expect(p.SetField(scene, gameId, "badge", badge));
	const std::string level = "Assets/Scenes/GameProbe.sc";
	Require(scene.SaveScene(level), scene.LastError());
	// The isolated ImGui input context has no Vulkan texture backend.
	Expect(p.ResetField(scene, gameId, "badge"));
	Expect(p.SetField(scene, gameId, "fail", true));
	Expect(p.SetControl(scene, Control::Play));
	Require(Scripts::HasGameGizmos(), "Missing game gizmo registration");
	ImGui::SetCurrentContext(context);
	auto play = [&](int left, float x = 200.f)
	{
		Json input = {{"mouse", {{"1", left}, {"3", 2}}}};
		Scripts::syntheticInput = &input;
		begin(left == 1 || left == 2, x, 200, true);
		Scripts::DrawGameGizmos(camera, 0, 0, 400, 400, true);
		ImGui::End();
		ImGui::EndFrame();
		if (!GameTime::IsPaused()) scene.Step(.016f);
		Scripts::syntheticInput = nullptr;
		return Gizmos::HasGeometry(true);
	};
	auto values = [&]() { return p.Inspect(scene).at("live").at(gameId).at("values"); };
	Require(play(1) && play(2, 340) && play(3), "Game drawing missing");
	auto stats = values();
	Require(stats.at("leaked") == 0 && stats.at("right") == 3 && stats.at("clicks") == 1,
		"Input ownership: " + stats.dump());
	Require(Scripts::Find(SceneProperties::Instance()->root, target->uuid)->GetComponent<ComponentTransform>(TRANSFORM)->position.x == 1, "Game handle could not move another object");
	Expect(p.SetControl(scene, Control::Pause));
	Require(play(1) && play(3) && values() == stats, "Paused game callback or input ran");
	Expect(p.SetControl(scene, Control::Resume));
	Scripts::BeginGameFrame();
	Require(play(1, 20), "Batched game lines missing at callback end");
	Require(!play(3, 20) && !play(0), "Game gizmo fault did not stop callbacks");
	begin(false, 20);
	p.DrawGizmos(app, "");
	end();
	stats = values();
	Require(stats.at("frames") == 5 && stats.at("updates") == 6 && stats.at("sceneFrames") == 1 &&
			stats.at("leaked") == 2 && Scripts::messages.size() == 1 && Scripts::messages.front().at("op") == "fault",
		"Game callback isolation: " + stats.dump() + " " + Scripts::messages.dump());
	Expect(p.SetControl(scene, Control::Stop));
	Require(!Scripts::HasGameGizmos() && target->GetComponent<ComponentTransform>(TRANSFORM)->position.x == 0,
		"Game gizmos leaked into Edit");
	isolated.reset();
	puts("PASS Game gizmo input ownership, live changes, Pause, Stop and fault isolation");
	fflush(stdout);
	GameBuilder::Settings settings;
	settings.game.product = "GameProbe";
	settings.game.scenes = {level};
	auto exe = GameBuilder::Build(settings);
	SDL_setenv_unsafe("LIGHTSTEAM_VERIFY_BUILD", "1", 1);
	GameBuilder::Launch(exe);
	puts("PASS exported game rendered gizmo-only scene");
	Expect(p.SetField(scene, gameId, "badge", badge));
	Expect(p.SetField(scene, gameId, "fail", false));
	Expect(p.SetControl(scene, Control::Play));
	auto show = [&](const char* title)
	{
		ImGui::SetWindowFocus(title);
		for (int i = 0; i < 3; ++i)
		{
			Require(app.Update() == UPDATE_CONTINUE, "Editor frame failed");
		}
	};
	show("Game");
	stats = values();
	Require(stats.at("frames") > 0 && stats.at("updates") == 3, "Game tab skipped callback: " + stats.dump());
	Require(app.Update() == UPDATE_CONTINUE && values().at("frames") == stats.at("frames").get<int>() + 1,
		"Expected one callback per visible Game frame");
	Expect(p.SetControl(scene, Control::Pause));
	stats = values();
	Require(app.Update() == UPDATE_CONTINUE && values() == stats, "Game tab ran during Pause");
	Expect(p.SetControl(scene, Control::Resume));
	show("Scene");
	stats = values();
	Require(app.Update() == UPDATE_CONTINUE && values().at("frames") == stats.at("frames") &&
			values().at("updates") == stats.at("updates").get<int>() + 1,
		"Hidden Game tab ran or stalled gameplay");
	auto keyOpensMenu = [&]
	{
		show("Game");
		auto* context = ImGui::GetCurrentContext();
		context->NavId = ImGui::FindWindowByName("Game")->GetID("##Aspect");
		ImGui::SetNavCursorVisible(true);
		for (bool pressed : {true, false})
		{
			ImGui::GetIO().AddKeyEvent(ImGuiKey_Space, pressed);
			Require(app.Update() == UPDATE_CONTINUE, "Editor frame failed");
		}
		const bool opened = context->OpenPopupStack.Size > 0;
		if (opened) ImGui::ClosePopupToLevel(0, true);
		return opened;
	};
	Require(!keyOpensMenu(), "Game input opened the aspect menu during Play");
	Expect(p.SetControl(scene, Control::Stop));
	Require(keyOpensMenu(), "Keyboard navigation does not reach the aspect menu after Stop");
	Require(pool->Find<ResourceTexture>(badge.get<std::string>().c_str())->GetRC() == 0,
		"Game icon reference survived Stop");
	puts("PASS editor Game tab visibility, simulation timing and paused frame");
}

static auto TestEditorContext()
{
	auto previous = ImGui::GetCurrentContext();
	auto restore = [previous](ImGuiContext* context)
	{
		ImGui::DestroyContext(context);
		ImGui::SetCurrentContext(previous);
	};
	std::unique_ptr<ImGuiContext, decltype(restore)> isolated(ImGui::CreateContext(), restore);
	ImGui::SetCurrentContext(isolated.get());
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.ConfigInputTrickleEventQueue = false;
	unsigned char* pixels;
	int width, height;
	io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
	return isolated;
}

static void TestWorldSpeedField(ModuleScene& scene)
{
	auto context = TestEditorContext();
	auto& io = ImGui::GetIO();
	struct SettingsProbe : WindowProjectSettings
	{
		using WindowProjectSettings::WindowProjectSettings;
		using WindowSettings::categories;
	};
	SettingsProbe panel(scene);
	ImVec2 speed;
	auto draw = [&](ImVec2 mouse, bool down)
	{
		io.AddMousePosEvent(mouse.x, mouse.y);
		io.AddMouseButtonEvent(0, down);
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({540, 480});
		ImGui::Begin("Clock settings");
		for (auto& page : panel.categories)
		{
			if (strcmp(page.label, "Time") != 0) continue;
			for (auto& row : page.settings)
			{
				row.draw();
				if (strcmp(row.label, "World speed") == 0)
				{
					speed = ImGui::GetCurrentContext()->LastItemData.Rect.GetCenter();
				}
			}
		}
		ImGui::End();
		ImGui::EndFrame();
	};

	const auto settings = GameFiles::Read("BuildSettings.json");
	draw({0, 0}, false);
	draw(speed, false);
	draw(speed, true);
	draw({speed.x - 150, speed.y}, true);
	draw(speed, false);
	scene.Step(1.0 / 60);
	Require(WorldTime::Get().scale == 0 && GameTime::GetFrameCount() == 1, "Speed field did not pause the world");
	// A second click inside ImGui's double-click interval would open numeric text entry.
	io.DeltaTime = io.MouseDoubleClickTime + 0.01f;
	draw(speed, false);
	io.DeltaTime = 1.f / 60;
	draw(speed, true);
	draw({speed.x + 200, speed.y}, true);
	draw(speed, false);
	scene.Step(1.0 / 60);
	Require(WorldTime::Get().scale == 2 && WorldTime::Get().steps == 2,
		"Speed field did not resume at 2x, got " + std::to_string(WorldTime::Get().scale));
	panel.SavePending();
	Require(GameFiles::Read("BuildSettings.json") == settings, "Play speed leaked to project settings");
	puts("PASS Project Settings time diagnostics and runtime speed field");
}

void CurveEditorTest()
{
	auto isolated = TestEditorContext();
	auto& io = ImGui::GetIO();
	auto key = [](float time, float value) { return Json{{"Time", time}, {"Value", value}, {"InTangent", 1.f}, {"OutTangent", 1.f}}; };
	const Json initial = {{"Keys", Json::array({key(0, 0), key(1, 1)})}, {"PreWrapMode", "Clamp"}, {"PostWrapMode", "Clamp"}};
	const Json shape = {{"initial", initial}, {"choices", {"Clamp", "Loop", "PingPong"}}};
	Json curve = initial;
	ImVec2 origin;
	auto frame = [&](ImVec2 mouse, bool left = false, bool right = false)
	{
		io.DeltaTime = 1.f / 60;
		io.AddMousePosEvent(mouse.x, mouse.y);
		io.AddMouseButtonEvent(0, left);
		io.AddMouseButtonEvent(1, right);
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({400, 100});
		ImGui::Begin("Curve test");
		origin = ImGui::GetCursorScreenPos();
		const bool changed = CurveEditor::Field("curve", shape, curve);
		ImGui::End();
		ImGui::EndFrame();
		return changed;
	};
	frame({0, 0});
	const ImVec2 preview(origin.x + 10, origin.y + 5);
	frame(preview);
	frame(preview, true);
	frame(preview);
	for (int i = 0; i < 40; ++i)
	{
		Require(!frame({1, 1}) && curve == initial, "An idle curve editor changed the curve");
	}
	auto& popups = isolated->OpenPopupStack;
	Require(popups.Size == 1 && popups[0].Window, "The curve preview did not open its editor");
	auto at = [&](float x, float y)
	{
		const float unit = isolated->FontSize;
		const ImVec2 canvas = popups[0].Window->DC.CursorStartPos;
		return ImVec2(canvas.x + unit * (1 + 22 * x), canvas.y + unit * (1 + 11 * (1 - y)));
	};
	frame(at(.5f, .75f), true);
	frame(at(.5f, .75f));
	Require(frame(at(.5f, .75f), true) && curve.at("Keys").size() == 3, "Double-click did not add a key");
	frame(at(.5f, .75f));
	auto added = curve.at("Keys").at(1);
	Require(fabsf(added.at("Time").get<float>() - .5f) < .01f && fabsf(added.at("Value").get<float>() - .75f) < .01f, "Wrong new key " + added.dump());

	for (int i = 0; i < 40; ++i)
	{
		frame({1, 1});
	}
	frame(at(.5f, .75f), true);
	Require(frame(at(.25f, .5f), true), "Key did not follow the mouse");
	frame(at(1.2f, .5f), true);
	frame(at(1.2f, .5f));
	added = curve.at("Keys").at(1);
	Require(added.at("Time") == 1.f && fabsf(added.at("Value").get<float>() - .5f) < .01f, "Dragged key passed its neighbour " + added.dump());
	Require(frame(at(1, .5f), false, true) && curve.at("Keys") == initial.at("Keys"), "Right-click did not delete the key");

	curve = nullptr;
	frame({1, 1});
	Require(curve.is_null(), "A curve field without a value was filled in");
	puts("PASS curve editor adds, moves and deletes keys");
}
void PhysicsQueryTest();
void PhysicsTest();
void PhysicsScriptTest(Application&);
void PhysicsApiTest(Application&);
static void TestRenderProfiles()
{
	GameObject object("Profile test");
	auto* mesh = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
	Camera camera;
	for (int id = 0; id <= 5; ++id)
	{
		const auto expected = id == 5 ? RenderProfile::Polyx : RenderProfile::Standard;
		const Json project = {{"renderProfile", id}};
		auto game = project.get<GameConfig>();
		Require(game.renderProfile == expected && Json(game).at("renderProfile") == int(expected),
			"Legacy project style did not migrate to a supported profile");
		Require(nlohmann::json(project).get<GameConfig>().renderProfile == expected, "Player profile differs from editor");
		const Json fields = {{"profile", id}};
		mesh->SetRenderOptions(fields);
		Require(mesh->profile == expected && mesh->Save().at("profile") == int(expected), "Mesh kept a retired profile");
		camera.Configure(fields);
		Require(camera.Profile() == expected && camera.Settings().at("profile") == int(expected) &&
			(camera.Mapping(960, 540).pixelSlope > 0) == (expected == RenderProfile::Polyx), "Unexpected camera sampling mode");
		const auto asset = CameraAsset::Validate(RESOURCE_TYPE::RENDER_PROFILE, {{"profile", id}, {"contrast", .75f}});
		Require(asset.at("profile") == int(expected) && asset.at("contrast") == .75f, "Shared profile lost its settings");
	}
	Require(Json::object().get<GameConfig>().renderProfile == RenderProfile::Standard, "New projects must use Standard 3D");
	puts("PASS two rendering modes, old preset migration, project, player, mesh, camera and shared effects");
}

static void TestInkSettings()
{
	GameObject object("Ink test");
	auto* mesh = static_cast<ComponentMeshRenderer*>(object.CreateComponent(MESH_RENDERER));
	mesh->SetRenderOptions({{"ink", 3}, {"polyxReveal", 1}});
	auto saved = mesh->Save();
	mesh->SetRenderOptions(Json::object());
	Require(mesh->ink == 0, "A legacy mesh did not inherit camera ink");
	mesh->SetRenderOptions(saved);
	Require(mesh->ink == 3 && mesh->polyx.reveal == PolyxMeshSettings::Reveal::Target, "Mesh lost ink or reveal settings");
	Camera source, restored;
	source.Configure({{"profile", 5}, {"projection", 1}, {"crease", 45}});
	Require(!source.options.post.Enabled(), "An inactive crease requested a camera layer");
	const auto base = source.Mapping(1920, 1080);
	Require(base.width == 482 && base.height == 272 && source.options.post.outlineWidth == 1 &&
		source.options.post.colorLevels == 0 && source.options.post.paletteSize == 0 && source.options.post.dither == 0,
		"Polyx defaults changed");
	source.Configure({{"outline", .75f}, {"outlineWidth", 2}, {"inkColor", {.25f, .5f, 1.f}},
		{"colorLevels", 16}, {"palette", Json::array({{.1f, 0.f, 0.f}, {1.f, .75f, .5f}})}, {"dither", .5f}});
	restored.Configure(source.Settings());
	Require(source.options.post == restored.options.post && restored.options.post.Enabled(), "Camera lost its outline");
	const auto padded = restored.Mapping(1920, 1080);
	Require(padded.width == 486 && padded.height == 276 && padded.content.width == 1920 &&
		padded.content.height == 1080 && padded.lens.pos.Equals(base.lens.pos) &&
		padded.lens.orthographicHeight == base.lens.orthographicHeight, "Ink padding changed the displayed camera");

	bool invalidInk = false;
	try
	{
		mesh->SetRenderOptions({{"ink", 4}});
	}
	catch (const std::runtime_error&)
	{
		invalidInk = true;
	}
	Require(invalidInk && mesh->ink == 3, "Invalid mesh ink changed the previous value");
	auto reject = [&](const Json& invalid)
	{
		try
		{
			restored.Configure(invalid);
		}
		catch (const std::runtime_error&)
		{
			Require(restored.options.post == source.options.post, "Invalid ink or palette settings changed the previous value");
			return;
		}
		throw std::runtime_error("Accepted invalid camera settings " + invalid.dump());
	};
	reject({{"crease", .5f}});
	reject({{"profile", -2}});
	reject({{"profile", 6}});
	reject({{"profile", 1.5}});
	reject({{"outlineWidth", 0}});
	reject({{"outlineWidth", 5}});
	reject({{"inkColor", {-1, 0, 0}}});
	reject({{"colorLevels", -1}});
	reject({{"colorLevels", 1}});
	reject({{"colorLevels", 257}});
	reject({{"colorLevels", 2.5}});
	reject({{"dither", 1.01f}});
	reject({{"palette", Json::array({{1, 0}})}});
	auto full = Json::array();
	for (int i = 0; i < 17; ++i) full.push_back(Json::array({0, 0, 0}));
	reject({{"palette", full}});
	full.erase(16);
	restored.Configure({{"palette", full}});
	Require(restored.options.post.paletteSize == 16, "Could not assign a full palette");
	restored.Configure({{"palette", Json::array()}});
	Require(restored.options.post.paletteSize == 0 && restored.options.post.colorLevels == 16,
		"Clearing a palette lost the selected color levels");
	const auto style = CameraAsset::Validate(RESOURCE_TYPE::RENDER_PROFILE, {{"profile", 0}, {"colorLevels", 256}});
	Require(style.at("colorLevels") == 256, "The Standard rendering profile lost its color levels");
	puts("PASS mesh ink, camera crease, two-pixel guards, custom palette, legacy defaults and invalid values");
}

static void TestCameraProfile(const std::string& id)
{
	auto* profile = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_PROFILE);
	Require(profile && profile->problem.empty() && !profile->GetProjectFile().empty(), "Rendering profile import");
	const auto settings = profile->Settings();
	Require(CameraAsset::Validate(RESOURCE_TYPE::RENDER_PROFILE, settings) == settings,
		"Rendering profile did not roundtrip through validation");

	Camera camera;
	camera.Configure({{"profileAsset", id}, {"outlineWidth", 3}});
	const auto& post = camera.EffectivePost();
	Require(camera.Profile() == RenderProfile::Polyx && post.outlineWidth == 2 && post.inkColor[1] == .25f &&
		post.paletteSize == 2 && post.palette[1][2] == 1 && post.dither == .5f, "Inherited rendering profile");
	Require(camera.options.polyx.texelSplatting && !camera.Mapping(1920, 1080).pixelated, "Missing default perspective splatting");
	camera.Configure({{"texelSplatting", false}});
	Require(camera.Mapping(1920, 1080).columns == 480, "Disabling perspective splatting should restore the grid");
	camera.Configure({{"projection", 1}});
	Require(camera.Mapping(1920, 1080).width == 486, "Inherited ink width did not reach camera padding");
	camera.Configure({{"profile", 0}});
	Require(camera.Profile() == RenderProfile::Standard && camera.EffectivePost().outlineWidth == 2, "Preset override dropped the asset's effects");

	Camera restored;
	camera.Configure({{"overridePost", true}});
	restored.Configure(camera.Settings());
	Require(!restored.options.polyx.texelSplatting && restored.options.profileAsset == id && restored.options.overridePost &&
		restored.EffectivePost().outlineWidth == 3 && restored.EffectivePost().paletteSize == 0,
		"Local effect override or profile binding was lost");
	auto changed = settings;
	changed["outlineWidth"] = 4;
	profile->Store(changed);
	Require(camera.EffectivePost().outlineWidth == 3, "Updating the profile changed local effects");
	camera.Configure({{"overridePost", false}});
	Require(camera.EffectivePost().outlineWidth == 4, "A shared profile edit did not reach the camera");
	profile->Store(settings);
	Require(camera.EffectivePost().outlineWidth == 2, "The camera retained stale profile settings");

	auto invalid = settings;
	invalid["dither"] = 2;
	bool rejected = false;
	try
	{
		CameraAsset::Validate(RESOURCE_TYPE::RENDER_PROFILE, invalid);
	}
	catch (const std::runtime_error&)
	{
		rejected = true;
	}
	Require(rejected, "Rendering profile bypassed camera validation");
	puts("PASS rendering profile import, shared palette, preset and post overrides, reload and persistence");
}

static void TestCameraFeeds()
{
	TestInkSettings();
	auto id = [](std::string file)
	{
		return Json::parse(GameFiles::Read("Assets/" + file + ".meta")).at("UUID").get<std::string>();
	};
	TestRenderProfiles();
	TestCameraProfile(id("Ink.renderprofile"));
	auto* first = CameraAsset::Find(id("Feed.rendertexture"), RESOURCE_TYPE::RENDER_TEXTURE);
	auto* second = CameraAsset::Find(id("Other.rendertexture"), RESOURCE_TYPE::RENDER_TEXTURE);
	auto* sky = CameraAsset::Find(id("Backdrop.skybox"), RESOURCE_TYPE::SKYBOX);
	Require(first && second && sky, "Camera asset import");
	auto panorama = id("Panorama.tga");
	sky->Store({{"panorama", panorama}});
	Camera a, b;
	a.Configure({{"renderMode", 2}, {"targetTexture", first->GetUUID()}, {"background", {1, 0, 0, 1}}, {"cullingMask", 0}});
	b.Configure({{"renderMode", 2}, {"targetTexture", second->GetUUID()}, {"background", {0, 1, 0, 1}}, {"cullingMask", 0}});
	GameObject root("Monitor test");
	auto monitor = [&](int layer, CameraAsset* feed)
	{
		auto* cube = Primitives::Place(Primitives::shapes[0], &root);
		Require(cube != nullptr, "Monitor cube");
		cube->layer = layer;
		cube->GetComponent<ComponentTransform>(TRANSFORM)->position.z = 3;
		auto surface = std::make_shared<Material>("Display", Shader::unlit);
		surface->Set("albedo", TextureReference{feed->GetUUID()});
		cube->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->SetMaterial(surface);
		return cube->uuid;
	};
	auto firstMonitor = monitor(1, second);
	monitor(2, first);
	RenderScene scene;
	Renderer::Collect(&root, scene);
	auto render = [&](bool refresh)
	{
		a.requested = b.requested = refresh;
		auto frame = Graphics::BeginFrame();
		Require(frame.Recording(), "Camera feed frame");
		Renderer::RenderFeeds({&a, &b}, scene);
		Graphics::Present(frame, nullptr);
	};
	render(true);
	Require(Graphics::ReadCenter(first->image) == 0xff0000ff && Graphics::ReadCenter(second->image) == 0xff00ff00, "Feed clear colors");
	auto held = first->image;
	auto heldSecond = second->image;
	auto updated = first->lastUpdate;
	{
		Ember::SimulationPreview preview;
		preview.Seed(*first);
		preview.Seed(*second);
		{
			Ember::PreviewScope scope(preview);
			Require(first->image && first->image != held && second->image && second->image != heldSecond,
				"Isolated Play lost or borrowed live camera outputs");
			Require(Graphics::ReadCenter(first->image) == 0xff0000ff && Graphics::ReadCenter(second->image) == 0xff00ff00,
				"Isolated Play did not inherit the published images");
			a.options.mask = 2;
			b.options.mask = 4;
			render(true);
		}
		Require(first->image == held && second->image == heldSecond && first->lastUpdate == updated,
			"Isolated Play replaced the live camera history");
		{
			Ember::PreviewScope scope(preview);
			render(false);
			Require(Graphics::ReadCenter(first->image) == 0xff00ff00 && Graphics::ReadCenter(second->image) == 0xff0000ff,
				"Isolated feedback did not persist across previews");
			render(true);
		}
		Require(Graphics::ReadCenter(held) == 0xff0000ff && Graphics::ReadCenter(heldSecond) == 0xff00ff00,
			"Private feedback overwrote live pixels");
		puts("PASS Isolated camera feedback inherits live pixels and persists independently");
	}
	a.options.mask = 2;
	b.options.mask = 4;
	a.picking = std::make_shared<VisualPick>();
	auto mapping = a.Mapping(first->Settings().at("width"), first->Settings().at("height"));
	auto area = mapping.content;
	Require(a.picking->RequestScreen(mapping, float2(area.x + area.width * .5f, area.y + area.height * .5f)),
		"Feed rejected its center");
	std::string picked;
	render(false);
	Require(first->image == held && !a.picking->Poll(picked), "A visual pick refreshed a manual texture");
	render(true);
	Graphics::FinishFrames();
	Require(a.picking->Poll(picked) && picked == firstMonitor, "Visual pick read a different texture camera");
	a.picking.reset();
	puts("PASS manual texture visual pick scheduling, target pixels and camera isolation");
	Require(a.stats.visible == 1 && b.stats.visible == 1 && a.stats.calls == 1, "Camera layer masks and statistics");
	Require(Graphics::ReadCenter(first->image) == 0xff00ff00 && Graphics::ReadCenter(second->image) == 0xff0000ff, "Circular feeds did not exchange previous images");
	a.options.mask = 0;
	a.options.clear = CameraOptions::Clear::Skybox;
	a.options.skybox = sky->GetUUID();
	render(true);
	Require(Graphics::ReadCenter(first->image) == 0xffff0000 && Graphics::ReadCenter(second->image) == 0xffff0000,
		"Sky panorama or same-frame camera dependency");
	sky->Store({{"type", 1}, {"front", id("Front.tga")}, {"back", panorama}, {"left", panorama}, {"right", panorama},
		{"top", panorama}, {"bottom", panorama}});
	render(true);
	Require(Graphics::ReadCenter(first->image) == 0xffff0000, "Six-face skybox back");
	a.frustum.front = -float3::unitZ;
	render(true);
	Require(Graphics::ReadCenter(first->image) == 0xff0000ff, "Six-face skybox front at identity");

	second->Store({{"width", 64}, {"height", 64}, {"updateMode", 1}, {"interval", 2}, {"depthBuffer", false}});
	b.options.mask = 0;
	render(false);
	Require(Graphics::ReadCenter(second->image) == 0xff00ff00, "Initial interval update");
	b.options.background = float4(1, 0, 0, 1);
	render(false);
	Require(Graphics::ReadCenter(second->image) == 0xff00ff00, "Interval feed refreshed too early");
	render(false);
	Require(Graphics::ReadCenter(second->image) == 0xff0000ff, "Interval feed did not refresh");
	puts("PASS Camera feeds, layer masks, circular sampling, manual updates, skybox and dependencies");
}

// The first click is handled by the script, so only the second one changes the toggle.
static void HandledEventTest(ModuleScene& scene)
{
	auto& p = GetProject();
	scene.NewScene();
	auto* host = new GameObject("Events");
	scene.Authored()->AddChildren(host);
	const std::string path = "Assets/EventProbe.cs";
	Expect(p.Create(path));
	Expect(p.Edit(path, p.Buffers().at(path).revision, eventProbe));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	Expect(p.Attach(scene, host->uuid, "EventProbe"));
	Require(scene.SaveScene("Assets/Scenes/Events.sc"), scene.LastError());
	Expect(p.SetControl(scene, Control::Play));
	scene.Step(1.f / 60);
	std::vector<std::string> seen;
	for (int state : {int(KEY_DOWN), int(KEY_IDLE), int(KEY_DOWN), int(KEY_IDLE)})
	{
		Json input = {{"key", {{std::to_string(SDL_SCANCODE_SPACE), state}}}};
		const size_t start = Scripts::messages.size();
		Scripts::syntheticInput = &input;
		scene.Step(1.f / 60);
		Scripts::syntheticInput = nullptr;
		std::string line;
		for (size_t i = start; i < Scripts::messages.size(); ++i)
		{
			line += Scripts::messages.at(i).at("value").get<std::string>() + ";";
		}
		seen.push_back(line);
	}
	Expect(p.SetControl(scene, Control::Stop));
	Require(seen == std::vector<std::string>{"Click False;", "", "Click False;Changed True;", ""}, Json(seen).dump());
	puts("PASS a script stops the action of a control");
}

void ScriptTest(Application& app, int frame)
{
	if (frame != 3) return;
	Require(std::filesystem::exists("ScriptingTest.fixture"), "Run Validate-Scripting.ps1 in a disposable project");
	auto& p = GetProject();
	auto& scene = *app.scene;
	const bool apiTest = GameFiles::Read("ScriptingTest.fixture") == "api";
	if (apiTest)
	{
		scene.NewScene();
		TestCameraFeeds();
	}
	PhysicsQueryTest();
	PhysicsTest();
	PrefabTest();
	if (apiTest) PrefabEditor::Test(scene);
	auto camera = new GameObject("Probe");
	scene.Authored()->AddChildren(camera);
	camera->CreateComponent(CAMERA);
	auto resources = ResourceProperties::Instance();
	auto shader = resources->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
	auto material = resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL).at(0);
	for (auto asset : resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL))
	{
		if (asset->GetAssetsFile() == "Assets/Probe.material") material = asset;
	}
	auto before = p.Inspect(scene);
	auto id = before.at("objects").back().at("UUID").get<std::string>();
	Expect(p.SetControl(scene, Control::Play));
	if (apiTest) TestWorldSpeedField(scene);
	Expect(p.SetControl(scene, Control::Pause));
	Expect(p.SetControl(scene, Control::Tick));
	Expect(p.SetControl(scene, Control::Stop));
	Require(before == p.Inspect(scene), "Script-free Play regression");
	if (apiTest)
	{
		Expect(p.SetControl(scene, Control::Play));
		auto* live = Scripts::Find(SceneProperties::Instance()->root, id);
		auto* keep = InspectorPlay::Current(scene);
		Require(keep && !keep->Any(), "Play must start without retention");
		keep->Set(*live, NONE, "", true);
		keep->Set(*live, CAMERA, "", false);
		live->GetComponent(CAMERA)->active = false;
		live->GetComponent<ComponentTransform>(TRANSFORM)->position.x = 23;
		live->name = "Kept";
		Expect(p.SetControl(scene, Control::Stop));
		Require(!scene.inspection && camera->name == "Kept" && camera->GetComponent(CAMERA)->active &&
			camera->GetComponent<ComponentTransform>(TRANSFORM)->position.x == 23, "Node keep with component exclusion");
		Expect(p.SetControl(scene, Control::Play));
		Require(!InspectorPlay::Current(scene)->Any(), "Retention leaked into another Play");
		live = Scripts::Find(SceneProperties::Instance()->root, id);
		live->name = "Ignored";
		auto* lens = live->GetComponent<ComponentCamera>(CAMERA);
		lens->ApplySettings({{"fov", 70}, {"projection", 1}, {"orthographicSize", 7}, {"samples", 4},
			{"autoExposure", true}, {"adaptationRate", 6.f}});
		lens->MakeMain();
		InspectorPlay::Current(scene)->Set(*live, CAMERA, "", true);
		Expect(p.SetControl(scene, Control::Stop));
		Require(camera->name == "Kept", "Unmarked changes escaped Play");
		auto* keptLens = camera->GetComponent<ComponentCamera>(CAMERA);
		Require(!keptLens->isMainCamera && keptLens->camera.frustum.orthographicHeight == 14 &&
			keptLens->camera.options.fov == 70 && keptLens->camera.options.samples == 4 &&
			keptLens->camera.options.autoExposure && keptLens->camera.options.adaptationRate == 6.f, "Camera retention or main designation");
		keptLens->ApplySettings(Camera{}.Settings());
		camera->name = "Probe";
		camera->GetComponent<ComponentTransform>(TRANSFORM)->position.x = 0;
	}
	auto api = p.GetApi();
	Require(api.at("types").contains("Lightsteam.GameTime") && api.at("types").contains("Lightsteam.WorldTime") &&
			!api.at("types").contains("Lightsteam.Time"), "Clock API discovery");
	Require(api.at("types").at("Lightsteam.Transform").at("members").dump().find("Translate(Lightsteam.Vector3)") != std::string::npos, "Missing Translate signature");
	std::string forward;
	for (auto& [name, key] : api.at("types").at("Lightsteam.Key").at("values").items())
	{
		if (key == SDL_SCANCODE_W) forward = name;
	}
	Require(forward == "W", "Input mismatch");
	std::string path = "Assets/Tests/Motion.cs";
	Expect(p.Create(path));
	p.SetAutoCompile(false);
	auto revision = p.Buffers().at(path).revision;
	std::string code = R"(using Lightsteam;
public class Motion : Behaviour {
    [Header("Movement"), Range(0,20), Tooltip("Units per update")] public float speed=1;
    public Resource[] shaders;
    public override void Awake() {
        if (shaders[0]==null) throw new System.Exception("Missing script dependency");
        var renderer=gameObject.GetComponent<MeshRenderer>();
        if (renderer==null) return;
        var oldInk=renderer.Ink;
        var oldProfile=renderer.Profile;
        var oldLayer=renderer.SortingLayer;
        var oldOrder=renderer.SortingOrder;
        renderer.SortingLayer=-7;
        renderer.SortingOrder=8;
        renderer.Ink=InkMode.White;
        renderer.Profile=RenderProfile.Polyx;
        Check(renderer.Profile==RenderProfile.Polyx,"Polyx surface override");
        bool rejected=false;
        try { renderer.Profile=(RenderProfile)2; } catch (System.ArgumentOutOfRangeException) { rejected=true; }
        Check(rejected && renderer.Profile==RenderProfile.Polyx,"Retired profile changed a renderer");
        Check(renderer.SortingLayer==-7 && renderer.SortingOrder==8,"Transparent sorting settings");
        renderer.SortingLayer=oldLayer;
        renderer.SortingOrder=oldOrder;
        Check(renderer.Ink==InkMode.White,"Renderer settings preserve ink");
        renderer.Profile=oldProfile;
        renderer.Ink=oldInk;
        // The asset changes for everyone until Stop. The copy changes only this object.
        renderer.SharedMaterial.SetFloat("strength",0.5f);
        renderer.Material.SetFloat("strength",0.75f);
        Shader.SetGlobalColor("globalTint",Color.Green);
    }
    public override void Update() {
        transform.Translate(Vector3.Right * speed);
        _ = Input.GetKey(Key.INPUT_KEY);
        if (Scene.Current=="Test") Scene.Load("Second");
    }
    public override void Start() => CheckMathAndCamera();
    static void Check(bool ok,string message) {
        if (!ok) throw new System.Exception(message);
    }
    static void Near(Vector3 a,Vector3 b) {
        Check(Vector3.Distance(a,b)<.001f,$"Expected {a} near {b}");
    }
    void CheckMathAndCamera() {
        Check(new Vector2(3,4).Length()==5 && Vector2.Zero.Normalized()==Vector2.Zero,"Vector2");
        Check(Mathf.Clamp01(2)==1 && Mathf.SmoothStep(0,1,.5f)==.5f && Mathf.Repeat(-1,4)==3 &&
            Mathf.PingPong(5,4)==3 && Mathf.MoveTowards(1,2,4)==2,"Mathf");
        Check(Color.Lerp(Color.Red,Color.Blue,.5f)==new Color(.5f,0,.5f),"Color");
        Check(Mathf.Approximately(Lightsteam.Random.OnUnitSphere.Length(),1) &&
            Lightsteam.Random.InsideUnitSphere.Length()<=1.00001f,"Sphere sample");
        Near(Vector3.Reflect(Vector3.Down,Vector3.Up),Vector3.Up);
        Near(Vector3.MoveTowards(Vector3.Zero,Vector3.One,2),Vector3.One);
        Check(Mathf.Approximately(Vector3.Angle(Vector3.Right,Vector3.Up),90),"Angle");
        var q = Quaternion.Euler(0,90,0);
        Near(q*Vector3.Forward,Vector3.Right);
        Near(Quaternion.Inverse(q)*Vector3.Right,Vector3.Forward);
        Near(Quaternion.Slerp(Quaternion.Identity,q,.5f)*Vector3.Forward,(Vector3.Forward+Vector3.Right).Normalized());
        Near(Quaternion.LookRotation(Vector3.Up)*Vector3.Forward,Vector3.Up);
        var t = transform;
        var originalPosition=t.LocalPosition;
        var originalEuler=t.EulerAngles;
        var originalScale=t.LocalScale;
        t.LocalPosition=new Vector3(3,5,7);
        t.LocalScale=new Vector3(2,3,4);
        t.EulerAngles=new Vector3(17,29,-5);
        var matrix=Matrix4x4.TRS(t.LocalPosition,Quaternion.Euler(t.EulerAngles),t.LocalScale);
        Near(t.TransformPoint(Vector3.One),matrix.TransformPoint(Vector3.One));
        Near(t.InverseTransformPoint(t.TransformPoint(Vector3.Right)),Vector3.Right);
        Near(matrix.Transpose.Transpose.TransformDirection(Vector3.Up),3*t.Up);
        Near(t.TransformDirection(Vector3.Forward),t.Forward);
        t.LookAt(t.Position+Vector3.Forward);
        t.RotateAround(t.Position-Vector3.Forward,Vector3.Up,45);
        Near(t.Forward,(Vector3.Forward+Vector3.Right).Normalized());
        var camera=gameObject.GetComponent<Camera>();
        var center=new Vector2(Screen.Width*.5f,Screen.Height*.5f);
        Check(center.X>0 && center.Y>0 && Mathf.Approximately(camera.Aspect,center.X/center.Y),"Game viewport");
        Near(camera.Forward,-t.Forward);
        var ray=camera.ScreenPointToRay(center);
        Near(ray.Direction,camera.Forward);
        Near(ray.Origin,t.Position+camera.Forward*camera.NearClipPlane);
        var world=t.Position+camera.Forward*5;
        Near(camera.ViewMatrix.TransformPoint(world),5*Vector3.Back);
        var point=new Vector3(center.X*.5f,center.Y*.25f,4);
        var fromPixel=camera.ScreenToWorldPoint(point);
        Check(Vector3.Distance(camera.WorldToScreenPoint(fromPixel),point)<.02f,"Camera projection round trip");
        Check(camera.IsVisible(new Bounds(world,Vector3.One)),"Visible bounds");
        float oldNear=camera.NearClipPlane;
        camera.NearClipPlane=.25f;
        Check(camera.NearClipPlane==.25f && camera.FarClipPlane>oldNear,"Clip planes");
        camera.NearClipPlane=oldNear;
        var profile=camera.Profile;
        camera.Profile=RenderProfile.Polyx;
        camera.PixelRows=48;
        Check(camera.PixelSnapping && camera.TexelSplatting && !camera.GridSnapped && camera.LogicalHeight==Screen.Height,"Perspective splatting default");
        camera.Orthographic=true;
        Check(camera.TexelSplatting && camera.GridSnapped && camera.LogicalHeight==48,"Orthographic splatting and snapping");
        float pitch=camera.WorldUnitsPerPixel;
        camera.PixelSnapping=false;
        Check(!camera.GridSnapped && camera.SmoothPan && camera.TexelSplatting && camera.WorldUnitsPerPixel==pitch,
            "Disabling snapping changed the orthographic grid, smoothing preference or splatting");
        camera.PixelSnapping=true;
        Check(camera.GridSnapped,"Re-enabling snapping did not restore the grid");
        camera.Orthographic=false;
        camera.TexelSplatting=false;
        Check(!camera.TexelSplatting && !camera.GridSnapped && camera.LogicalHeight==48,"Perspective grid");
        Near(camera.WorldToViewportPoint(camera.ViewportToWorldPoint(new Vector3(.3f,.6f,4))),new Vector3(.3f,.6f,4));
        camera.PixelRows=270;
        camera.TexelSplatting=true;
        camera.Profile=profile;
        camera.Samples=4;
        camera.Fxaa=true;
        Check(camera.Fxaa && camera.Samples==1,"FXAA clears MSAA");
        camera.Samples=2;
        Check(camera.Samples==2 && !camera.Fxaa && camera.EffectiveSamples>=1,"MSAA clears FXAA");
        camera.Samples=1;
        camera.AutoExposure=true;
        camera.AdaptationRate=4.5f;
        camera.Exposure=.25f;
        camera.ResetExposure();
        Check(camera.AutoExposure && !camera.AutoExposureActive && camera.AdaptationRate==4.5f &&
            camera.Exposure==.25f,"Automatic exposure controls");
        camera.AutoExposure=false;
        camera.AdaptationRate=3;
        camera.Exposure=0;
        if (shaders.Length>1) {
            var style=shaders[1] as RenderingProfile;
            Check(style!=null,"Rendering profile reference");
            camera.Profile=RenderProfile.Inherit;
            camera.ProfileAsset=style;
            Check(camera.ProfileAsset==style && camera.EffectiveProfile==RenderProfile.Polyx,"Shared camera profile");
            camera.Profile=RenderProfile.Standard;
            camera.OverridePost=true;
            Check(camera.EffectiveProfile==RenderProfile.Standard && camera.OverridePost,"Local camera overrides");
            camera.OverridePost=false;
            camera.ProfileAsset=null;
            camera.Profile=profile;
        }
        camera.Outline=.75f;
        camera.Crease=45;
        camera.OutlineWidth=2;
        camera.InkColor=new Color(.25f,.5f,.75f);
        camera.Palette=new[] { camera.InkColor, Color.White };
        camera.Dither=.5f;
        var colors=camera.Palette;
        Check(camera.Outline==.75f && camera.Crease==45 && camera.OutlineWidth==2 &&
            camera.InkColor==new Color(.25f,.5f,.75f),"Camera ink controls");
        Check(colors.Length==2 && colors[0]==camera.InkColor && colors[1]==Color.White &&
            camera.Dither==.5f,"Camera palette controls");
        camera.Palette=System.Array.Empty<Color>();
        Check(camera.Palette.Length==0 && camera.ColorLevels==0,"Full color default");
        camera.ColorLevels=16;
        Check(camera.ColorLevels==16,"Camera color levels");
        camera.ColorLevels=0;
        camera.Dither=0;
        camera.InkColor=Color.Black;
        camera.OutlineWidth=1;
        camera.Outline=0;
        camera.Crease=0;
        camera.Orthographic=true;
        camera.OrthographicSize=6;
        camera.ViewportRect=new Rect(.5f,0,.5f,1);
        camera.CullingMask=5;
        camera.BackgroundColor=new Color(.2f,.4f,.8f,1);
        Check(camera.Orthographic && camera.OrthographicSize==6 && camera.CullingMask==5,"Camera settings");
        Check(camera.BackgroundColor.B==.8f && !camera.ContainsScreenPoint(Vector2.Zero),"Camera color and viewport");
        var orthoCenter=camera.ViewportToScreenPoint(new Vector2(.5f,.5f));
        Check(camera.ContainsScreenPoint(orthoCenter),"Viewport hit test");
        var oldMode=camera.RenderMode;
        camera.RenderMode=CameraRenderMode.Always;
        Check(camera.RequestVisualPick(orthoCenter) && !camera.TryGetVisualPick(out _),"Visual pick waits for rendering");
        Check(!camera.RequestVisualPick(Vector2.Zero) && !camera.TryGetVisualPick(out _),"Cancel visual pick outside the camera");
        camera.RenderMode=oldMode;
        Near(camera.ScreenPointToRay(orthoCenter).Direction,camera.ScreenPointToRay(orthoCenter+Vector2.One).Direction);
        var corner=new Vector3(.25f,.75f,4);
        Near(camera.WorldToViewportPoint(camera.ViewportToWorldPoint(corner)),corner);
        camera.Orthographic=false;
        camera.ViewportRect=new Rect(0,0,1,1);
        camera.CullingMask=-1;
        camera.BackgroundColor=new Color(.5f,.5f,.5f,1);
        t.LocalPosition=originalPosition;
        t.EulerAngles=originalEuler;
        t.LocalScale=originalScale;
        Check(Application.IsPlaying && Application.ProductName=="ScriptGame" && Application.Version.Length>0,"Player settings");
        Check(GameTime.FrameCount>=0 && Graphics.DeviceName.Length>0 && Graphics.ApiVersion.Length>0,"Player state");
        Debug.DrawRay(ray.Origin,ray.Direction,Color.Green,.1f);
    }
})";
	code.replace(code.find("INPUT_KEY"), 9, forward);
	Expect(p.Edit(path, revision, code));
	auto conflict = p.Edit(path, revision, "bad");
	Require(!conflict.ok && conflict.data.at("code") == "LS409", "Stale edit accepted");
	Expect(p.Edit(path, p.Buffers().at(path).revision, code + "\n"));
	auto pos = code.find("transform.Translate");
	auto line = std::count(code.begin(), code.begin() + pos, '\n');
	auto suggestions = Expect(p.QueryLanguage(Language::Complete, path, line, 18));
	Require(suggestions.dump().find("Translate") != std::string::npos, "Missing completion " + suggestions.dump());
	auto definition = Expect(p.QueryLanguage(Language::Definition, path, line, 46));
	Require(!definition.empty(), "Missing definition");
	auto references = Expect(p.QueryLanguage(Language::References, path, line, 46));
	Require(!references.empty(), "Missing references");
	auto signature = Expect(p.QueryLanguage(Language::Signature, path, line, 44));
	Require(signature.dump().find("Translate") != std::string::npos, "Missing signature " + signature.dump());
	Expect(p.QueryLanguage(Language::Rename, path, line, 46, "velocity"));
	Require(p.Buffers().at(path).text.find("Right * velocity") != std::string::npos, "Symbol rename failed");
	Expect(p.QueryLanguage(Language::Format, path, 0, 0));
	Expect(p.Edit(path, p.Buffers().at(path).revision, code));
	puts("PASS Roslyn completion, navigation, signature, rename and format in unsaved source");
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	auto key = Expect(p.Attach(scene, id, "Motion")).at("instanceId").get<std::string>();
	auto invalid = p.SetField(scene, key, "speed", 25);
	Require(!invalid.ok && invalid.data.at("expected").at("max") == 20, "Bad range accepted");
	Expect(p.SetField(scene, key, "speed", 3));
	auto dependencies = Json::array({shader->GetUUID()});
	if (apiTest) dependencies.push_back(Json::parse(GameFiles::Read("Assets/Ink.renderprofile.meta")).at("UUID"));
	Expect(p.SetField(scene, key, "shaders", dependencies));
	Expect(p.SceneFile(scene, "Assets/Scenes/Second.sc", true));
	Require(scene.SaveScene("Assets/Scenes/Test.sc"), scene.LastError());
	GameBuilder::Settings settings;
	settings.game.product = "ScriptGame";
	settings.game.scenes = {"Assets/Scenes/Test.sc", "Assets/Scenes/Second.sc"};
	GameBuilder::SaveSettings(settings);
	auto original = p.Inspect(scene);
	Expect(p.SetControl(scene, Control::Play));
	Expect(p.SetControl(scene, Control::Pause));
	Expect(p.SetControl(scene, Control::Tick));
	Require(p.Inspect(scene).at("live").at(key).at("values").at("speed") == 3, "Live field query failed");
	auto moved = p.Inspect(scene).at("objects").back().at("Components")[0].at("Position")[0];
	Require(moved == 3, "Expected native X=3, messages " + Scripts::messages.dump());
	Expect(p.SetControl(scene, Control::Stop));
	Require(original == p.Inspect(scene), "Authored data changed");
	Require(Scripts::messages.empty(), "Unexpected messages " + Scripts::messages.dump());
	puts("PASS math, transforms, Game camera projection and player settings");
	puts("PASS editor Play native X=3, Stop restored X=0");
	if (apiTest)
	{
		Expect(p.SetControl(scene, Control::Play));
		Expect(p.SetControl(scene, Control::Pause));
		auto* running = Scripts::Find(SceneProperties::Instance()->root, id);
		auto* session = InspectorPlay::Current(scene);
		session->Set(*running, SCRIPT, key, true);
		Scripts::Invoke({{"op", "editInspector"}, {"id", key}, {"field", "speed"}, {"type", "System.Single"}, {"value", 7}});
		Require(p.Inspect(scene).at("live").at(key).at("values").at("speed") == 7, "Inspector live write");
		Expect(p.SetControl(scene, Control::Tick));
		Expect(p.SetControl(scene, Control::Stop));
		auto* stored = Scripts::Find(scene.Authored(), id);
		auto& entry = stored->GetComponent<ComponentScript>(SCRIPT)->entries.front();
		Require(entry.fields.at("speed").at("value") == 7 && stored->GetComponent<ComponentTransform>(TRANSFORM)->position.x == 0,
				"Keep script fields without keeping simulated Transform");
		Expect(p.SetField(scene, key, "speed", 3));
		Require(original == p.Inspect(scene), "Keep touched unrelated script fields");
		puts("PASS Inspector live field edits and selective Keep on Stop");
	}
	auto saveCode = [&](std::string text)
	{
		Expect(p.Edit(path, p.Buffers().at(path).revision, text));
		Expect(p.SaveAll());
	};
	auto good = p.Assembly();
	for (auto bad : {"public class Bad {", "public class Bad { int x = \"bad\"; }"})
	{
		saveCode(bad);
		Require(!p.Compile(false).ok && good == p.Assembly(), "Bad assembly published");
		auto diag = p.Status().at("diagnostics")[0];
		Require(diag.at("path") == path && diag.at("column") > 0 && diag.at("severity") == "Error", "Missing error span");
		Require(!p.SetControl(scene, Control::Play).ok && !scene.Playing(), "Stale Play");
		Require(!p.Build(settings).ok, "Stale export");
		printf("PASS blocked Play and export %s\n", diag.dump().c_str());
	}
	saveCode(code);
	Expect(p.Compile(true));
	Expect(p.Edit(path, p.Buffers().at(path).revision, code + "// new revision"));
	while (p.Busy())
	{
		p.Poll();
		SDL_Delay(1);
	}
	Require(!p.Status().at("current").get<bool>() && p.Assembly() == good, "Stale task published");
	GameFiles::Replace(path, code + "// disk revision");
	Expect(p.Refresh());
	Require(!p.Save(path, p.Buffers().at(path).revision).ok && p.Buffers().at(path).text.ends_with("new revision"), "External edit overwritten");
	Expect(p.Reload(path, p.Buffers().at(path).revision));
	saveCode(code);
	Expect(p.Compile(false));
	puts("PASS superseded compile, external edit conflict and recovery");
	auto x = [&]() { return Scripts::Find(SceneProperties::Instance()->root, id)->GetComponent<ComponentTransform>(TRANSFORM)->position.x; };
	Expect(p.SetControl(scene, Control::Play));
	Expect(p.SetControl(scene, Control::Pause));
	auto changed = code;
	changed.replace(changed.find("Right * speed"), 13, "Right * speed * 2");
	saveCode(changed);
	Expect(p.Compile(false));
	Expect(p.SetControl(scene, Control::Tick));
	Require(x() == 3 && GameTime::IsPaused(), "Paused hot reload");
	Expect(p.SetControl(scene, Control::Resume));
	scene.Step(1.f / 60);
	Require(x() == 6, "Resume switched code");
	Expect(p.SetControl(scene, Control::Stop));
	Expect(p.SetControl(scene, Control::Play));
	scene.Step(1.f / 60);
	Require(x() == 6, "New assembly not loaded");
	Expect(p.SetControl(scene, Control::Stop));
	Require(Scripts::messages.empty(), "Lingering handles");
	puts("PASS no hot reload, next Play uses new code");

	std::string extra = "Assets/Tests/Support.cs";
	Expect(p.Create(extra));
	auto asset = p.Buffers().at(extra).id;
	Expect(p.Relocate(extra, p.Buffers().at(extra).revision, "Assets/Support.cs"));
	extra = "Assets/Support.cs";
	Require(p.Buffers().at(extra).id == asset, "Move lost script UUID");
	std::string support = R"(using Lightsteam;
using System.Collections.Generic;
namespace Tests;
public enum Mode { Walk, Run }
public class Record : Behaviour {
    [SerializeField] private Camera lens;
    [HideInInspector] public bool hidden;
    public List<Mode> modes = new();
    public GameObject[] objects;
    public Record peer;
    public bool child;
    public static int counter;
    public override void Awake() {
        if (!child && (lens==null || !hidden || modes[0]!=Mode.Run || peer==null || objects[0].Id!=gameObject.Id))
            throw new System.Exception("Binding before Awake failed");
        Debug.Log("Awake"+(++counter));
    }
    public override void OnEnable() => Debug.Log("Enable");
    public override void Start() => Debug.Log("Start");
    public override void FixedUpdate() => Debug.Log("Fixed");
    public override void Update() {
        Debug.Log("Update");
        if (!child) peer.enabled=!peer.enabled;
    }
    public override void LateUpdate() => Debug.Log("Late");
    public override void OnDisable() => Debug.Log("Disable");
    public override void OnDestroy() => Debug.Log("Destroy");
    public override void OnApplicationQuit() => Debug.Log("Quit");
}
public sealed class ClockProbe : Behaviour
{
	GameObject door;
	int fixedSteps;
	string order = "";

	static void Check(bool condition, string message)
	{
		if (!condition) throw new System.Exception(message);
	}

	public override void FixedUpdate()
	{
		++fixedSteps;
		Check(WorldTime.FixedStepCount == fixedSteps && WorldTime.DeltaTime == WorldTime.FixedDeltaTime, "Fixed interval");
		Check(System.Math.Abs(WorldTime.Elapsed - fixedSteps / 60.0) < 1e-9, "Fixed elapsed");
		order += "F";
	}

	public override void Update()
	{
		order += "U";
		switch (GameTime.FrameCount)
		{
			case 1:
				door = GameObject.Create();
				door.Destroy(0.2f);
				WorldTime.Scale = 10;
				Check(WorldTime.Scale == 1, "Speed changed mid-frame");
				break;
			case 2:
				Check(WorldTime.Scale == 10 && fixedSteps == 9, "Fast-forward step budget");
				Check(System.Math.Abs(WorldTime.DroppedTime - 0.2) < 1e-9, "Dropped world seconds");
				Check(System.Math.Abs(WorldTime.DeltaTime - 8.0 / 60) < 1e-6, "World delta");
				WorldTime.Pause();
				break;
			case 3:
				Check(WorldTime.IsPaused && !GameTime.IsPaused && WorldTime.FrameCount == 2, "World pause");
				Check(GameTime.DeltaTime == 0.5f && WorldTime.DeltaTime == 0 && door.IsValid, "Paused door timer");
				Check(System.Math.Abs(GameTime.Elapsed - 0.55) < 1e-9, "Unscaled elapsed");
				WorldTime.Resume();
				break;
			case 4:
				Check(WorldTime.Scale == 10 && door.IsValid && fixedSteps == 17, "Resume");
				WorldTime.Scale = 0;
				break;
			case 5:
				Check(!door.IsValid && WorldTime.IsPaused && GameTime.IsPaused && fixedSteps == 18, "Tick while paused");
				Check(GameTime.DeltaTime == WorldTime.FixedDeltaTime && WorldTime.DeltaTime == GameTime.DeltaTime, "Tick duration");
				break;
		}
	}

	public override void WorldUpdate() => order += "W";
	public override void WorldLateUpdate() => order += "L";
	public override void LateUpdate()
	{
		order += "G";
		if (GameTime.FrameCount == 5) Debug.Log(order);
	}
}
public class Fault : Behaviour {
    public override void Update() => throw new System.Exception("deliberate");
}
public class Reaper : Behaviour {
    public override void Update() => gameObject.Destroy();
    public override void OnDisable() => Debug.Log("reaper-disabled");
    public override void OnDestroy() => Debug.Log("reaper-destroyed");
    public override void OnApplicationQuit() => Debug.Log("reaper-quit");
}
public class BadConstructor : Behaviour {
    public BadConstructor() {
        if (System.IO.File.Exists("fail.fixture")) throw new System.Exception("Startup probe");
    }
}
public class Stale : Behaviour {
    GameObject temp;
    public override void Start() { temp=GameObject.Create(); temp.Destroy(); }
    public override void Update() => temp.Name="test";
})";
	Expect(p.Edit(extra, p.Buffers().at(extra).revision, support));
	Expect(p.SaveAll());
	saveCode(code);
	Expect(p.Compile(false));
	auto& fields = p.Types().at("Tests.Record").at("fields");
	Require(fields.at("lens").at("private") && fields.at("hidden").at("hidden"), "SerializeField and HideInInspector");
	auto& speed = p.Types().at("Motion").at("fields").at("speed");
	Require(speed.at("header") == "Movement" && speed.at("tooltip") == "Units per update" && speed.at("range"), "Inspector attributes");
	auto badCtor = Expect(p.Attach(scene, id, "Tests.BadConstructor")).value("instanceId", "");
	auto safe = p.Inspect(scene);
	auto active = CameraProperties::Instance()->gameCameras.at(0);
	GameFiles::Write("fail.fixture", "test");
	auto failed = p.SetControl(scene, Control::Play);
	std::filesystem::remove("fail.fixture");
	Require(!failed.ok && failed.Message().find("Startup probe") != std::string::npos && p.Inspect(scene) == safe &&
			CameraProperties::Instance()->gameCameras.at(0) == active && GameTime::IsStopped(),
		"Partial startup leaked");
	Expect(p.ChangeScript(scene, badCtor, Change::Remove));
	puts("PASS failed startup rollback and camera restoration");
	Expect(p.ChangeScript(scene, key, Change::Disable));
	auto clockProbe = Expect(p.Attach(scene, id, "Tests.ClockProbe")).value("instanceId", "");
	Expect(p.SetControl(scene, Control::Play));
	scene.Step(1.0 / 60);
	scene.Step(1.0 / 30);
	scene.Step(0.5);
	scene.Step(1.0 / 30);
	Expect(p.SetControl(scene, Control::Pause));
	Expect(p.SetControl(scene, Control::Tick));
	Require(Scripts::messages.size() == 1 && Scripts::messages[0].at("value") == "FUWLGFFFFFFFFUWLGUGFFFFFFFFUWLGFUWLG",
		"Clock callbacks: " + Scripts::messages.dump());
	Expect(p.SetControl(scene, Control::Stop));
	Expect(p.ChangeScript(scene, clockProbe, Change::Remove));
	Require(GameTime::GetElapsed() == 0 && WorldTime::Get().elapsed == 0 && WorldTime::Get().scale == 1 &&
			WorldTime::Get().droppedTime == 0, "Session clocks leaked");
	puts("PASS managed clocks, fixed elapsed, callback order, delayed destruction and paused tick");
	auto a = Expect(p.Attach(scene, id, "Tests.Record")).value("instanceId", "");
	auto b = Expect(p.Attach(scene, id, "Tests.Record")).value("instanceId", "");
	Expect(p.SetField(scene, a, "lens", id));
	Expect(p.SetField(scene, a, "hidden", true));
	Expect(p.SetField(scene, a, "modes", Json::array({"Run", "Walk"})));
	Expect(p.SetField(scene, a, "objects", Json::array({id})));
	Expect(p.SetField(scene, a, "peer", b));
	Expect(p.SetField(scene, b, "child", true));
	Expect(p.Attach(scene, id, "Tests.Fault"));
	Expect(p.Attach(scene, id, "Tests.Stale"));
	Require(scene.SaveScene("Assets/Scenes/Checks.sc"), scene.LastError());
	auto saved = p.Inspect(scene);
	Expect(p.Edit(extra, p.Buffers().at(extra).revision, "namespace Tests;"));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	Require(scene.LoadScene("Assets/Scenes/Checks.sc") && !p.Validate(saved.at("objects")).ok, "Missing script undetected");
	Require(scene.SaveScene("Assets/Scenes/Checks.sc") && saved == p.Inspect(scene), "Missing script data lost");
	Expect(p.Edit(extra, p.Buffers().at(extra).revision, support));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	Require(scene.LoadScene("Assets/Scenes/Checks.sc") && saved == p.Inspect(scene), "Round trip changed fields");
	auto copy = Expect(p.Duplicate(scene, id)).value("id", "");
	auto& entries = Scripts::Find(scene.Authored(), copy)->GetComponent<ComponentScript>(SCRIPT)->entries;
	Require(entries[1].fields.at("peer").at("value") == entries[2].instanceId &&
			entries[1].fields.at("objects").at("value")[0] == copy && entries[1].fields.at("lens").at("value") == copy,
		"Reference remap failed");
	puts("PASS missing script, hierarchy duplication, forward references, private, hidden, enum list, arrays");
	Require(scene.LoadScene("Assets/Scenes/Checks.sc"), scene.LastError());
	Scripts::Find(scene.Authored(), id)->selected = true;
	Scripts::Find(scene.Authored(), id)->name = "Unsaved";
	auto child = new GameObject("Disposable child");
	Scripts::Find(scene.Authored(), id)->AddChildren(child);
	Expect(p.Attach(scene, child->uuid, "Tests.Reaper"));
	auto authored = p.Inspect(scene);
	for (int repeat = 0; repeat < 2; ++repeat)
	{
		Expect(p.SetControl(scene, Control::Play));
		Expect(p.SetControl(scene, Control::Pause));
		Expect(p.SetControl(scene, Control::Tick));
		Expect(p.SetControl(scene, Control::Tick));
		Expect(p.SetControl(scene, Control::Resume));
		scene.Step(1.f / 30);
		scene.Step(1.f / 120);
		scene.Step(1.f / 120);
		Expect(p.SetControl(scene, Control::Stop));
		std::map<std::string, int> counts;
		std::string order;
		for (auto& m : Scripts::messages)
		{
			if (m.at("op") == "fault")
			{
				Require(!m.at("value").at("frames").empty() && m.at("value").at("phase") == "Update", "Missing stack location");
				counts["fault"]++;
			}
			else if (m.at("op") == "log")
			{
				auto text = m.at("value").get<std::string>();
				counts[text]++;
				order += text + " ";
			}
			else throw std::runtime_error(m.dump());
		}
		printf("Lifecycle %s\n", order.c_str());
		Require(counts["reaper-disabled"] == 1 && counts["reaper-destroyed"] == 1 && counts["reaper-quit"] == 0, "Runtime destruction");
		Require(order.starts_with("Awake1 Awake2 Enable Enable Start Start Fixed Fixed Update Update Disable Late ") &&
				counts["Start"] == 2 && counts["Update"] == 8 && counts["Fixed"] == 9 && counts["Quit"] == 2 &&
				counts["Enable"] == 4 && counts["Disable"] == 4 && counts["Destroy"] == 2 && counts["fault"] == 2,
			"Unexpected callbacks " + Scripts::messages.dump());
		Require(p.Inspect(scene) == authored && SceneProperties::Instance()->GetSelectedGO()->uuid == id, "Play state leaked");
	}
	puts("PASS stale references and exception isolation, static reset, fixed steps, enable, destruction and shutdown");
	Require(scene.LoadScene("Assets/Scenes/Test.sc"), scene.LastError());
	// The static event survives scene replacement within a single session.
	// A missed unsubscribe produces an extra notification in the next scene.
	auto traced = code;
	traced.insert(traced.rfind('}'), R"(
    static event System.Action Pulse;
    void Respond() => Debug.Log("Pulse-" + Scene.Current);
    public override void OnEnable() { Pulse += Respond; Pulse(); }
    public override void OnDisable() { Pulse -= Respond; Debug.Log("Disable-" + Scene.Current); }
    public override void OnDestroy() => Debug.Log("Destroy-" + Scene.Current);
    public override void OnApplicationQuit() => Debug.Log("Quit-" + Scene.Current);
)");
	saveCode(traced);
	Expect(p.Compile(false));
	for (int repeat = 0; repeat < 2; ++repeat)
	{
		Expect(p.SetControl(scene, Control::Play));
		WorldTime::SetScale(2.5f);
		scene.Step(1.0 / 60);
		scene.PreUpdate();
		Require(WorldTime::Get().scale == 2.5f && WorldTime::Get().fixedStepCount == 2 &&
				std::abs(WorldTime::Get().elapsed - 2.5 / 60) < 1e-9, "Scene switch changed world time");
		WorldTime::SetScale(0);
		scene.Step(1.0 / 60);
		Require(scene.CurrentPath() == "Assets/Scenes/Second.sc", "Editor scene switch failed");
		Require(scene.RequestBuildScene(size_t(0)), "Scene index resolution failed");
		scene.PreUpdate();
		Require(scene.CurrentPath() == "Assets/Scenes/Test.sc", "Index switch failed");
		Require(WorldTime::Get().scale == 0 && WorldTime::Get().frameCount == 1 && GameTime::GetFrameCount() == 2,
			"Scene switch lost world pause or game time");
		Expect(p.SetControl(scene, Control::Stop));
		Require(p.Inspect(scene) == original, "Switch did not restore original scene");
		std::string sequence;
		for (auto& m : Scripts::messages)
		{
			Require(m.at("op") == "log", "Scene lifecycle fault or retained context: " + m.dump());
			sequence += m.at("value").get<std::string>() + " ";
		}
		printf("Scene lifecycle %s\n", sequence.c_str());
		Require(sequence == "Pulse-Test Disable-Test Destroy-Test Pulse-Second Disable-Second Destroy-Second "
							"Pulse-Test Quit-Test Disable-Test Destroy-Test ",
			"Unexpected scene callbacks or duplicate subscriptions");
	}
	saveCode(code);
	Expect(p.Compile(false));
	auto file = GameFiles::Read("Assets/Scenes/Test.sc");
	auto source = GameFiles::Read("Assets/Probe.material");
	auto edited = Scripts::Find(scene.Authored(), id);
	auto component = static_cast<ComponentMeshRenderer*>(edited->CreateComponent(MESH_RENDERER));
	component->AssignMaterial(material->GetUUID());
	auto surface = material->Get();
	Require(bool(surface), "Probe material did not load: " + material->Problem());
	surface->SetShader(shader->GetUUID());
	material->Store();
	source = GameFiles::Read("Assets/Probe.material");
	auto strength = [](Material& values) { return std::get<float>(values.Get("strength").value()); };
	Expect(p.SetControl(scene, Control::Play));
	auto simulated = Scripts::Find(SceneProperties::Instance()->root, id)->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	Require(simulated->GetSharedMaterial() != surface && strength(*simulated->GetSharedMaterial()) == .75f && strength(*surface) == .5f,
		"Script material changes reached the wrong material");
	Require(ShaderGlobals::Get("globalTint").has_value(), "Script did not set a global shader value");
	Expect(p.SetControl(scene, Control::Stop));
	Require(strength(*surface) == 0 && !ShaderGlobals::Get("globalTint") && GameFiles::Read("Assets/Scenes/Test.sc") == file &&
			GameFiles::Read("Assets/Probe.material") == source,
		"Stop did not restore materials, global values or authored files");
	{
		// A missing shader keeps the values, and the material works again when the shader returns.
		surface->Set("strength", 0.625f);
		auto unavailable = resources->resources.extract(shader->GetUUID());
		Resource::NotifyChanged();
		const bool lost = !surface->GetShader() && !surface->Problem().empty() && surface->Save().at("Properties").at("strength") == 0.625f;
		resources->resources.insert(std::move(unavailable));
		Resource::NotifyChanged();
		Require(lost && surface->GetShader() && strength(*surface) == .625f, "Missing shader lost material values");
		material->Reload();
		Require(strength(*surface) == 0, "Material reload kept an unsaved value");
	}
	puts("PASS missing shader and retained values");
	puts("PASS isolated material parameter and unchanged authored files");
	puts("PASS scripted editor scene switch and restoration");
	if (!apiTest) return;
	PhysicsScriptTest(app);
	PhysicsApiTest(app);
	HandledEventTest(scene);
	scene.NewScene();
	auto host = new GameObject("Host");
	scene.Authored()->AddChildren(host);
	host->CreateComponent(CAMERA);
	std::string probe = "Assets/ApiProbe.cs";
	Expect(p.Create(probe));
	Expect(p.Edit(probe, p.Buffers().at(probe).revision, apiProbe));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	auto dependency = new GameObject("Required", false);
	host->AddChildren(dependency);
	Expect(p.Attach(scene, dependency->uuid, "Counter"));
	Require(dependency->GetComponent(TRANSFORM) && dependency->GetComponent(MESH_RENDERER) && !p.Attach(scene, dependency->uuid, "Counter").ok,
		"Inspector did not enforce component attributes");
	host->RemoveChildren(dependency);
	delete dependency;
	auto instance = Expect(p.Attach(scene, host->uuid, "ApiProbe")).value("instanceId", "");
	std::string mathPath = "Assets/MathProbe.cs";
	Expect(p.Create(mathPath));
	Expect(p.Edit(mathPath, p.Buffers().at(mathPath).revision, mathProbe));
	Expect(p.SaveAll());
	Expect(p.Compile(false));
	auto maths = new GameObject("Maths");
	scene.Authored()->AddChildren(maths);
	auto math = Expect(p.Attach(scene, maths->uuid, "MathProbe")).value("instanceId", "");
	const auto& mathFields = p.Types().at("MathProbe").at("fields");
	Require(mathFields.at("area").at("default") == Json({{"X", 1.f}, {"Y", 2.f}, {"Width", 3.f}, {"Height", 4.f}}) &&
			mathFields.at("zone").at("default").size() == 2 && mathFields.at("curve").at("default").at("Keys").size() == 2 &&
			mathFields.at("unset").at("default").is_null(),
		"Wrong default maths fields " + mathFields.dump());
	auto point = [](float x, float y, float z) { return Json{{"X", x}, {"Y", y}, {"Z", z}}; };
	auto curveKey = [](float time, float value) { return Json{{"Time", time}, {"Value", value}, {"InTangent", 0}, {"OutTangent", 0}}; };
	Json curve = {{"Keys", Json::array({curveKey(0, 0), curveKey(1, 5), curveKey(2, 0)})}, {"PreWrapMode", "Clamp"}, {"PostWrapMode", "Loop"}};
	Expect(p.SetField(scene, math, "cell", {{"X", 7}, {"Y", -8}}));
	Expect(p.SetField(scene, math, "voxel", {{"X", 1}, {"Y", 2}, {"Z", 3}}));
	Expect(p.SetField(scene, math, "area", {{"X", 5}, {"Y", 6}, {"Width", 7}, {"Height", 8}}));
	Expect(p.SetField(scene, math, "zone", {{"Center", point(1, 2, 3)}, {"Size", point(4, 5, 6)}}));
	Expect(p.SetField(scene, math, "cells", Json::array({{{"X", 1}, {"Y", 2}}, {{"X", 3}, {"Y", 4}}})));
	Expect(p.SetField(scene, math, "curve", curve));
	Require(!p.SetField(scene, math, "cell", {{"X", 1.5}, {"Y", 0}}).ok && !p.SetField(scene, math, "cell", {{"X", 3000000000}, {"Y", 0}}).ok,
		"Invalid integer vector accepted");
	Require(!p.SetField(scene, math, "zone", {{"Center", 1}, {"Size", point(1, 1, 1)}}).ok, "Invalid bounds accepted");
	curve["PostWrapMode"] = "Never";
	Require(!p.SetField(scene, math, "curve", curve).ok, "Invalid wrap mode accepted");
	curve["PostWrapMode"] = "Loop";
	curve["Keys"][0]["Time"] = "soon";
	Require(!p.SetField(scene, math, "curve", curve).ok && !p.SetField(scene, math, "curve", Json::object()).ok, "Invalid curve accepted");
	puts("PASS maths field defaults and validation");
	CurveEditorTest();
	auto prefab = Json::parse(GameFiles::Read("Assets/Example.prefab.meta")).at("UUID");
	Expect(p.SetField(scene, instance, "template", prefab));
	Expect(p.SetField(scene, instance, "surface", material->GetUUID()));
	Expect(p.SetField(scene, instance, "feed", Json::parse(GameFiles::Read("Assets/Feed.rendertexture.meta")).at("UUID")));
	Expect(p.SetField(scene, instance, "signal", Json::parse(GameFiles::Read("Assets/Signal.wav.meta")).at("UUID")));
	auto trackId = Json::parse(GameFiles::Read("Assets/Track.wav.meta")).at("UUID");
	auto tracks = Json::array({{{"clip", trackId}, {"volume", .7}, {"fade", 0}}, {{"clip", trackId}, {"fade", .25}}});
	GameFiles::Replace("Assets/Score.playlist", Json{{"tracks", tracks}, {"repeat", "Playlist"}, {"shuffle", false}}.dump());
	Expect(p.SetField(scene, instance, "score", Json::parse(GameFiles::Read("Assets/Score.playlist.meta")).at("UUID")));
	Expect(p.SetField(scene, instance, "sky", Json::parse(GameFiles::Read("Assets/Backdrop.skybox.meta")).at("UUID")));
	Expect(p.Attach(scene, host->uuid, "PhysicsState"));
	settings.game.scenes = {"Assets/Scenes/Api.sc"};
	GameBuilder::SaveSettings(settings);
	Require(scene.SaveScene(settings.game.scenes[0]), scene.LastError());
	Expect(p.SetControl(scene, Control::Play));
	for (int i = 0; i < 10; ++i)
	{
		scene.Step(1.f / 60);
	}
	bool passed = false, mathPassed = false;
	std::string physicsState;
	int removed = 0;
	for (auto& m : Scripts::messages)
	{
		Require(m.at("op") != "fault", m.dump());
		if (m.at("value") == "API verified") passed = true;
		if (m.at("value") == "Maths verified") mathPassed = true;
		if (m.at("value") == "Counter removed") ++removed;
		if (m.at("value").get<std::string>().starts_with("State ")) physicsState = m.at("value").get<std::string>().substr(6);
	}
	Require(passed && mathPassed && removed == 2, Scripts::messages.dump());
	Expect(p.SetControl(scene, Control::Stop));
	puts("PASS component lifecycle, primitives, asset binding, prefab spawn, clone and discovery");
	fflush(stdout);
	for (bool packed : {true, false})
	{
		settings.game.compressed = packed;
		auto exe = GameBuilder::Build(settings);
		SDL_setenv_unsafe("LIGHTSTEAM_VERIFY_BUILD", "1", 1);
		GameBuilder::Launch(exe);
		Require(GameFiles::Read(exe.parent_path() / "api-pass.txt") == "passed", "Exported script probe did not finish");
		Require(!physicsState.empty() && GameFiles::Read(exe.parent_path() / "physics-state.txt") == physicsState, "The exported game simulated a different result");
		puts("PASS exported API probe with identical physics");
	}
}

namespace
{
	std::string click;
	bool down = false, capture = false;
	std::map<std::string, ImVec2> controls;

	GameObject* ScriptedObject()
	{
		const auto& children = SceneProperties::Instance()->root->children;
		const auto found = std::ranges::find(children, "Probe", &GameObject::name);
		Require(found != children.end(), "The UI test needs the Probe object from Test.sc");
		return *found;
	}
}
void ScriptUI::Mark(const char* item)
{
	if (!capture) return;
	auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
	controls[item] = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
	if (!strcmp(item, "CancelClose")) ImGui::SetWindowFocus();
	if (!strcmp(item, "speed") && ImGui::IsItemVisible()) controls["visibleSpeed"] = controls[item];
}
void ScriptUI::TestInput()
{
	if (!capture || click.empty()) return;
	auto& io = ImGui::GetIO();
	auto pos = controls.at(click);

	io.AddMousePosEvent(pos.x, pos.y);
	io.AddMouseButtonEvent(0, down);
	if (!down) click.clear();
	down = !down;
}

namespace
{
	void CheckMaterialTile(Graphics::Handle image, bool list)
	{
		const auto icon = ImGui::GetLabelIcon("Library.Material");
		Require(icon, "Missing material icon");
		const auto thumbnail = Graphics::UiTexture(image);
		bool usedIcon = false;
		bool usedThumbnail = false;
		for (auto* window : ImGui::GetCurrentContext()->Windows)
		{
			if (!window->Active || !std::string_view(window->Name).contains("Library##BoxView")) continue;
			for (const auto& command : window->DrawList->CmdBuffer)
			{
				usedIcon |= command.GetTexID() == icon;
				usedThumbnail |= command.GetTexID() == thumbnail;
			}
		}
		Require(usedIcon == list && usedThumbnail == !list, "Unexpected material preview for Library zoom");
	}
}

void InspectorTest(Application& app, int frame)
{
	static Json before, after;
	static std::string cubeId;
	static Graphics::Handle previewImage, unchangedImage;
	static uint32_t originalColor;
	auto& scene = *app.scene;
	auto& history = *ProjectHistory::current;
	auto& library = history.library;
	auto& project = GetProject();
	auto& io = ImGui::GetIO();
	auto selectAsset = [&](std::string path)
	{
		library.selected = {std::move(path)};
		library.SelectionChanged();
	};
	if (frame == 3)
	{
		capture = true;
		auto panel = [](const char* title)
		{
			auto* window = ImGui::FindWindowByName(title);
			Require(window && window->Active && window->DockNode, std::string("Missing default panel: ") + title);
			return window;
		};
		auto* hierarchy = panel("Hierarchy");
		auto* inspector = panel("Inspector");
		auto* viewport = panel("Scene");
		auto* chat = panel("Ember Chat");
		auto* libraryPanel = panel("Library");
		auto* console = panel("Console");
		Require(hierarchy->Pos.x < inspector->Pos.x && inspector->Pos.x < viewport->Pos.x && viewport->Pos.x < chat->Pos.x &&
					viewport->DockNode == panel("Game")->DockNode && viewport->DockTabIsVisible && chat->DockTabIsVisible &&
					libraryPanel->Pos.y > hierarchy->Pos.y && libraryPanel->Pos.y == console->Pos.y && libraryPanel->Pos.x < console->Pos.x,
				"Unexpected new project docking layout");
		puts("PASS new project panel positions and visible tabs");
		auto* cube = Primitives::Place(Primitives::shapes[0], scene.Authored());
		Require(cube, "Missing Inspector primitive");
		cubeId = cube->uuid;
		cube->CreateComponent(RIGIDBODY);
		auto clip = Json::parse(GameFiles::Read("Assets/Signal.wav.meta")).at("UUID").get<std::string>();
		AudioEditor::Drop(cube, clip.c_str());
		AudioEditor::Drop(cube, clip.c_str());
		auto& sounds = cube->GetComponent<ComponentAudio>(AUDIO_SOURCE)->settings;
		Require(sounds.size() == 2 && sounds[0].at("instanceId") != sounds[1].at("instanceId"), "Repeated dropped clip");
		sounds[1]["playOnAwake"] = true;
		sounds[1]["volume"] = 0;
		sounds[1]["loop"] = true;
		ComponentColliders::Add(cube, "BoxCollider");
		{
			GameObject other("Target");
			ComponentColliders::Add(&other, "SphereCollider");
			ComponentColliders::Add(&other, "BoxCollider");
			auto destination = ComponentColliders::Add(&other, "BoxCollider").instanceId;
			auto source = cube->GetComponent<ComponentColliders>(COLLIDERS)->entries.back().instanceId;
			Inspector::Section part{SCRIPT, "Example", "Example", {Json{{"instanceId", "old"}}}};
			Inspector::Clip clip(part, *cube, {});
			Json values = Json::array({cube->uuid, "old", source, "external"});
			clip.Remap(values, other, "new");
			Require(values == Json::array({other.uuid, "new", destination, "external"}),
					"Pasted self and repeated collider references");
			puts("PASS Inspector clipboard preserves external references and remaps self and repeated colliders");
		}
		auto* child = new GameObject("Child");
		cube->AddChildren(child);
		child->CreateComponent(LIGHT);
		child->GetComponent<ComponentTransform>(TRANSFORM)->position.x = 2;
		ImGui::SetWindowFocus("Inspector");
	}
	auto* hierarchy = static_cast<WindowHierarchy*>(app.editor->PanelByTitle("Hierarchy"));
	auto selectAll = [&](bool pressed)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, pressed);
		io.AddKeyEvent(ImGuiKey_A, pressed);
	};
	if (frame == 4)
	{
		hierarchy->search = "child";
		ImGui::SetWindowFocus("Hierarchy");
		selectAll(true);
	}
	if (frame == 6)
	{
		selectAll(false);
		auto selected = EditorHierarchy::Selection();
		Require(selected.size() == 1 && selected.front()->name == "Child", "Hierarchy search selected a context parent");
		auto parent = std::ranges::find(hierarchy->rows, cubeId, &WindowHierarchy::Row::key);
		Require(parent != hierarchy->rows.end() && parent->visible, "Hierarchy search hid the matching child's parent");
		hierarchy->search.clear();
	}
	if (frame == 7)
	{
		before = Scripts::Snapshot(scene.Authored());
		Expect(project.SetControl(scene, Control::Play));
		Expect(project.SetControl(scene, Control::Pause));
		hierarchy->filter = LIGHT;
		ImGui::SetWindowFocus("Hierarchy");
		selectAll(true);
	}
	if (frame == 8)
	{
		selectAll(false);
		auto selected = EditorHierarchy::Selection();
		Require(selected.size() == 2, "Hierarchy component filter should select the default light and the child light");
		for (auto* object : selected)
		{
			Require(object->GetComponent(LIGHT), "Paused Ctrl+A included a non-light parent");
		}
		hierarchy->filter = NONE;
		puts("PASS Hierarchy Ctrl+A selects direct name and component matches while keeping parents visible");
	}
	if (frame == 9) selectAll(true);
	if (frame == 11)
	{
		selectAll(false);
		auto selected = EditorHierarchy::Selection();
		Require(selected.size() == before.size() - 1, "Play Ctrl+A missed collapsed objects");
		for (auto* object : selected)
			object->GetComponent<ComponentTransform>(TRANSFORM)->position.y = 5;
		Require(controls.contains("KeepNode"), "Missing Keep on Stop");
		click = "KeepNode";
		down = true;
	}
	if (frame == 16)
	{
		auto* play = InspectorPlay::Current(scene);
		for (auto* object : EditorHierarchy::Selection())
		{
			Require(play->Get(*object, NONE) == InspectorPlay::State::On, "Keep on Stop did not include every component");
			object->name += " saved";
		}
		Expect(project.SetControl(scene, Control::Stop));
		after = Scripts::Snapshot(scene.Authored());
		for (auto& row : after)
			if (row.contains("Parent_UUID"))
				Require(row.at("Name").get<std::string>().ends_with(" saved") && row.at("Components").front().at("Position")[1] == 5,
						"Missed kept node or transform");
	}
	if (frame == 19)
	{
		history.Request(0, false);
		auto restored = Scripts::Snapshot(scene.Authored());
		Require(restored == before,
				"Keep must undo in one step. " + history.error + Json::diff(before, restored).dump().substr(0, 800));
		history.Request(0, true);
		Require(Scripts::Snapshot(scene.Authored()) == after, "Keep redo failed. " + history.error);
		puts("PASS Inspector Ctrl+A in paused Play, Keep on Stop, one undo and redo");
	}
	if (frame == 21)
	{
		SDL_SetWindowSize(NativeWindowProperties::Instance()->window, 1600, 900);
		auto* folder = LibraryFiles::FindFolder("Assets");
		Require(folder, "Missing Assets folder");
		// More tiles than a single frame's upload budget.
		GameFiles::Write("Assets/Amber.material", "");
		Material jade("Jade");
		jade.Set("color", float4(.16f, .72f, .62f, 1));
		jade.Set("smoothness", .86f);
		jade.Set("specular", .7f);
		GameFiles::Write("Assets/Jade.material", jade.Save().dump());
		GameFiles::Write("Assets/Pearl.material", "");
		library.NavigateTo(*folder);
		library.search = ".material";
		library.view.SetZoom(.6f);
		selectAsset("Packages/Primitives/cube.fbx");
	}
	if (frame == 25 || frame == 27 || frame == 28)
	{
		Require(library.grid.size() == 3, "Expected three material tiles");
		auto getMaterial = [&](size_t index) -> ResourceMaterial&
		{
			auto* item = library.grid[index].item;
			auto* asset = item ? dynamic_cast<ResourceMaterial*>(library.FindResource(*item)) : nullptr;
			Require(asset && asset->Editable(), "Missing editable material");
			return *asset;
		};
		auto& asset = getMaterial(0);
		const auto image = library.thumbnails.Get(asset, library.view.preview).handle;
		const auto other = library.thumbnails.Get(getMaterial(1), library.view.preview).handle;
		Require(image && other && library.thumbnails.Get(getMaterial(2), library.view.preview).handle,
			"Missing rendered material thumbnails");
		if (frame == 25)
		{
			Require(controls.erase("Preview3D"), "Model preview did not draw");
			selectAsset("Assets/Amber.material");
			previewImage = image;
			unchangedImage = other;
			originalColor = Graphics::ReadCenter(image);
			Require(originalColor != Graphics::ReadCenter(other), "Different materials share the same color");
		}
		if (frame == 27)
		{
			Require(image == previewImage, "Unchanged material thumbnail was rebuilt");
			auto surface = asset.Get();
			Require(surface != nullptr, "Cannot load material");
			surface->Set("color", float4(.94f, .52f, .19f, 1));
			asset.Store();
		}
		if (frame == 28)
		{
			const auto meta = Json::parse(GameFiles::Read(std::string(Primitives::materialPreview) + ".meta"));
			const auto meshId = meta.at("Model Meshes").at(0).at("Uuid").get<std::string>();
			auto* mesh = ResourceProperties::Instance()->Find<ResourceMesh>(meshId.c_str());
			Require(mesh && mesh->GetRC() == 2, "Inspector and Library must each hold one preview mesh reference");
			Require(other == unchangedImage, "Material edit invalidated another tile");
			Require(Graphics::HasImageDetail(image) && Graphics::ReadCenter(image) != originalColor,
				"Material thumbnail did not reflect the new color");
			previewImage = image;
			CheckMaterialTile(previewImage, false);
			library.view.SetZoom(0);
		}
	}
	if (frame == 29)
	{
		CheckMaterialTile(previewImage, true);
		Require(controls.erase("Preview3D"), "Material inspection mesh did not draw");
		puts("PASS Material thumbnail reuse, color edits, Library grid preview and list icon");
		library.selected = {"Assets/Scenes", "Assets/Scenes/Main.sc"};
		library.SelectionChanged();
	}
	if (frame == 33)
	{
		Require(controls.erase("PreviewHierarchy"), "A selected folder hid the scene preview");
		capture = false;
		puts("PASS Inspector model, material and scene preview frames");
		Expect(project.SetControl(scene, Control::Play));
		auto* cube = Scripts::Find(SceneProperties::Instance()->root, cubeId);
		auto* play = InspectorPlay::Current(scene);
		Require(!play->Any(), "Inspector options survived Stop");
		Expect(project.SetControl(scene, Control::Pause));
		Expect(project.SetControl(scene, Control::Tick));
		auto soundState = app.audio->Stats();
		Require(soundState.at("playing").size() == 1 && soundState.at("device") == "Silent" &&
			std::abs(soundState.at("playing").front().value("time", 0.) - 1. / 60) < .00001, "Paused audio tick");
		app.audio->Frame(GameTime::GetDeltaTime());
		Require(app.audio->Stats().at("playing") == soundState.at("playing"), "Audio advanced during editor Pause");
		auto& colliders = cube->GetComponent<ComponentColliders>(COLLIDERS)->entries;
		play->Set(*cube, COLLIDERS, colliders[1].instanceId, true);
		auto& sounds = cube->GetComponent<ComponentAudio>(AUDIO_SOURCE)->settings;
		play->Set(*cube, AUDIO_SOURCE, sounds[1].at("instanceId"), true);
		sounds[0]["pitch"] = sounds[1]["pitch"] = .5f;
		colliders[0].trigger = colliders[1].trigger = true;
		play->Set(*cube, MESH_RENDERER, "", true);
		auto material = cube->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->GetMaterial();
		auto state = material->Overrides();
		state.depthWrite = false;
		material->SetOverrides(state);
		Expect(project.SetControl(scene, Control::Stop));
		cube = Scripts::Find(scene.Authored(), cubeId);
		auto& saved = cube->GetComponent<ComponentColliders>(COLLIDERS)->entries;
		Require(!saved[0].trigger && saved[1].trigger, "Wrong repeated collider kept");
		auto& keptSounds = cube->GetComponent<ComponentAudio>(AUDIO_SOURCE)->settings;
		Require(keptSounds[0].at("pitch") == 1 && keptSounds[1].at("pitch") == .5f, "Wrong repeated audio source kept");
		auto* renderer = cube->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		Require(renderer->MaterialId() != Primitives::DefaultMaterial() && renderer->GetSharedMaterial() &&
					renderer->GetSharedMaterial()->Overrides().depthWrite == false,
				"Renderer did not keep a private material");
		puts("PASS Inspector repeated components and private material on Stop");
		auto* main = CameraProperties::Instance()->Main();
		Require(main != nullptr, "Inspector lost main camera");
		SDL_SetWindowSize(NativeWindowProperties::Instance()->window, 1600, 900);
		ImGui::SetWindowFocus("Scene");
		SceneProperties::Instance()->Select(main->owner, false);
		main->ApplySettings({{"projection", 1}, {"orthographicSize", 3}});
		main->active = false;
	}
	if (frame == 36)
	{
		bool preview = false;
		for (auto* window : ImGui::GetCurrentContext()->Windows)
			if (window->Active && std::string_view(window->Name).contains("CameraPreview")) preview = true;
		Require(preview, "No selected camera preview");
		puts("PASS Disabled orthographic camera preview");
		capture = true;
		selectAsset("Assets/Signal.wav");
		app.editor->OpenPanel(*app.editor->audioMixer);
	}
	if (frame == 43)
	{
		auto* mixer = ImGui::FindWindowByName("Audio Mixer");
		Require(mixer && mixer->Active && mixer->DockNode, "Audio Mixer did not dock");
		Require(controls.erase("AudioWaveform"), "Audio waveform did not draw");
		capture = false;
		puts("PASS Audio Mixer docking, waveform preview, repeated clip drops and Keep on Stop");
		selectAsset("Assets/Scenes");
	}
	if (frame == 45 || frame == 47)
	{
		auto* inspector = ImGui::FindWindowByName("Inspector");
		Require(inspector && inspector->Active && inspector->DC.ChildWindows.empty(),
			"Selecting or opening a Library folder populated the Inspector");
		if (frame == 45)
		{
			Require(library.selected.contains("Assets/Scenes"), "Inspector changed the Library selection");
			auto* folder = LibraryFiles::FindFolder("Assets/Scenes");
			Require(folder, "Missing Scenes folder");
			library.NavigateTo(*folder);
		}
		else
		{
			puts("PASS Inspector ignores selected and opened folders and previews files in mixed selections");
			scene.NewScene();
		}
	}
	if (frame == 47 || frame == 50)
	{
		Require(scene.CurrentPath().empty() && !ImGuiFileDialog::Instance()->IsOpened(),
			"An untitled scene opened a file dialog before saving from the Inspector");
		ImGui::SetWindowFocus(frame == 47 ? "Game" : "Inspector");
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiKey_S, true);
		io.AddKeyEvent(ImGuiKey_S, false);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
	}
	if (frame == 53)
	{
		Require(scene.CurrentPath().empty() && ImGuiFileDialog::Instance()->IsOpened("Save Scene As"),
			"Ctrl+S did not request a filename for the untitled scene");
		puts("PASS Ctrl+S leaves Game input alone and asks for a filename from Inspector");
	}
}

void ScriptUiTest(Application& app, int frame)
{
	auto& p = GetProject();
	static int stage = -16;
	static int translateLine = 0;
	auto& io = ImGui::GetIO();
	if (frame == 2)
	{
		Require(std::filesystem::exists("ScriptingTest.fixture"), "Run Validate-Scripting.ps1");
		capture = true;
		io.ConfigInputTrickleEventQueue = false;
		auto viewport = ImGui::GetMainViewport();
		ImGui::SetWindowPos("Inspector", {viewport->Pos.x + 785, viewport->Pos.y + 60});
		ImGui::SetWindowSize("Inspector", {390, viewport->Size.y - 80});
		ScriptedObject()->selected = true;
		const auto motion = GameFiles::Read("Assets/Tests/Motion.cs");
		const auto translate = motion.find("transform.Translate");
		Require(translate != std::string::npos, "Missing Translate call in Motion.cs");
		translateLine = 1 + int(std::count(motion.begin(), motion.begin() + translate, '\n'));
		ScriptUI::Open("Assets/Tests/Motion.cs", translateLine, 19);
	}
	if (!capture || frame < 5) return;
	if (frame >= 1150) throw std::runtime_error("UI test timed out at stage " + std::to_string(stage));
	if (stage == -16 && p.Busy()) return;
	++stage;
	auto press = [](const char* name)
	{
		if (!controls.contains(name)) throw std::runtime_error(std::string("Control missing: ") + name);
		click = name;
		down = true;
	};
	if (stage == -15)
	{
		auto vp = ImGui::GetMainViewport();
		ImGui::SetWindowPos("Code Editor", {vp->Pos.x + 8, vp->Pos.y + 60});
		ImGui::SetWindowSize("Code Editor", {756, 674});
	}
	auto ctrl = [&](ImGuiKey key, bool pressed)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, pressed);
		io.AddKeyEvent(key, pressed);
	};
	if (stage == -13)
	{
		const auto* focus = ImGui::GetCurrentContext()->NavWindow;
		Require(focus && focus->RootWindow == ImGui::FindWindowByName("Code Editor"),
			std::string("Expected Code Editor focus, found ") + (focus ? focus->Name : "none"));
	}
	if (stage == -13 || stage == -12) ctrl(ImGuiKey_Space, stage == -13);
	if (stage == -9)
	{
		Require(controls.contains("ActiveScript"), "Motion.cs did not open in the Code Editor");
		Require(controls.contains("Line/" + std::to_string(translateLine)), "Caret did not reach transform.Translate");
		Require(controls.contains("Choice/Translate"), "No Translate in completion popup");
		io.AddKeyEvent(ImGuiKey_Escape, true);
	}
	if (stage == -8) io.AddKeyEvent(ImGuiKey_Escape, false);
	if (stage == -7) ScriptUI::Open("Assets/Tests/Motion.cs", translateLine, 47);
	if (stage == -4 || stage == -3) io.AddKeyEvent(ImGuiKey_F12, stage == -4);
	if (stage == 1)
	{
		Require(controls.contains("Line/3"), "Definition did not move to speed");
		puts("PASS ImGui semantic suggestions and Go to Definition");
		press("FileMenu");
	}
	if (stage == 4) press("New");
	if (stage == 8 && !controls.contains("ConfirmAsset"))
	{
		static int attempts = 0;
		Require(++attempts < 3, "Could not focus New script");
		ImGui::SetWindowFocus("Code Editor");
		stage = 0;
		return;
	}
	if (stage == 8) press("ConfirmAsset");
	if (stage == 13)
	{
		Require(p.Buffers().contains("Assets/NewBehaviour.cs"), "Create dialog did not create");
		io.AddInputCharactersUTF8("// ui test\n");
	}
	if (stage == 16)
	{
		Require(p.Buffers().at("Assets/NewBehaviour.cs").Dirty(), "Text editor did not accept typing");
		ctrl(ImGuiKey_S, true);
	}
	if (stage == 17) ctrl(ImGuiKey_S, false);
	if (stage == 18)
	{
		Require(!p.Buffers().at("Assets/NewBehaviour.cs").Dirty(), "Ctrl+S did not persist");
		press("ScriptsMenu");
	}
	if (stage == 21) press("Compile");
	if (stage == 24 && p.Busy())
	{
		--stage;
		return;
	}
	if (stage == 25) ImGui::SetWindowFocus("Inspector");
	if (stage == 26)
	{
		Require(p.Types().contains("NewBehaviour"), "Compile menu failed " + p.Status().dump());
		press("Attach");
	}
	// The full component list extends past the popup. Search before clicking.
	if (stage == 30) io.AddInputCharactersUTF8("Motion");
	if (stage == 32) press("Motion");
	auto probe = ScriptedObject()->GetComponent<ComponentScript>(SCRIPT);
	if (stage == 34)
	{
		Require(probe && probe->entries.size() == 2, "Inspector attachment failed");
		ImGui::SetWindowFocus("Inspector");
		press("FilterProperties");
	}
	if (stage == 36) io.AddInputCharactersUTF8("speed");
	if (stage == 38) press("visibleSpeed");
	static std::string source;
	const std::string path = "Assets/NewBehaviour.cs";
	if (stage == 41)
	{
		Require((probe->entries[1].fields.contains("speed") || probe->entries[0].fields.at("speed").at("value") != 3),
			"Slider did not apply reflected value " + Json(probe->entries).dump());
		Require(app.scene->SaveScene("Assets/Scenes/UI.sc") && app.scene->LoadScene("Assets/Scenes/UI.sc"), "UI scene round trip");
		puts("PASS ImGui create, type, save, compile, attach twice, change reflected slider, save/reopen");
		for (auto& [file, d] : p.Buffers())
		{
			Require(!d.Dirty(), "Unexpected unsaved edits to " + file);
		}
		source = p.Buffers().at(path).text;
		// Put both issues outside the line numbers visited by previous interactions.
		ScriptUI::Open(path);
		Expect(p.Edit(path, p.Buffers().at(path).revision, std::string(21, '\n') + "class Syntax {"));
		Require(!p.Compile(false).ok, "Expected syntax error");
	}
	if (stage == 44)
	{
		controls.erase("Line/22");
		press("CS1513");
	}
	if (stage == 50)
	{
		Require(controls.contains("Line/22"), "Clicking syntax error did not navigate");
		Expect(p.Edit(path, p.Buffers().at(path).revision, std::string(25, '\n') + "class Bad { int x = \"X\"; }"));
		Require(!p.Compile(false).ok, "Expected type error");
	}
	if (stage == 55)
	{
		controls.erase("Line/26");
		press("CS0029");
	}
	if (stage == 61)
	{
		Require(controls.contains("Line/26"), "Clicking type error did not navigate");
		Expect(p.Edit(path, p.Buffers().at(path).revision, source));
		Expect(p.Compile(false));
		puts("PASS ImGui syntax and type error navigation and recovery");
		ImGui::SetWindowCollapsed("Code Editor", true);
		auto shader = ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
		EditorProperties::Instance()->codeEditor->OpenShader(shader->GetUUID());
	}
	if (stage == 66)
	{
		Require(controls.contains("ActiveShader"), "Shader did not activate");
		Require(controls.contains("ShaderSnippets") && controls.contains("ShaderPasses"),
			"Shader editor did not expose snippets and compiled passes");
		io.AddInputCharactersUTF8("// test shader edit\n");
	}
	if (stage == 69)
	{
		controls.erase("ActiveScript");
		ScriptUI::Open(path);
	}
	if (stage == 73)
	{
		Require(controls.contains("ActiveScript"), "C# tab did not activate");
		auto shader = ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
		controls.erase("ActiveShader");
		EditorProperties::Instance()->codeEditor->OpenShader(shader->GetUUID());
	}
	if (stage == 77)
	{
		Require(controls.contains("ActiveShader"), "Shader tab did not reactivate");
		EditorProperties::Instance()->codeEditor->enabled = false;
	}
	if (stage == 80) press("CancelClose");
	if (stage == 84)
	{
		Require(EditorProperties::Instance()->codeEditor->enabled && ImGui::GetCurrentContext()->OpenPopupStack.empty(),
			"Cancel did not return to the editor");
		ImGui::SetWindowFocus("Code Editor");
	}
	if (stage == 86 || stage == 87) ctrl(ImGuiKey_S, stage == 86);
	static ImVec2 grip;
	if (stage == 90)
	{
		Require(GameFiles::Read("Assets/Probe.shader").starts_with("// test shader edit"), "Lost shader edit across tabs");
		puts("PASS mixed HLSL and C# tabs, cancel close and shader save");
		grip = controls.at("ResultsGrip");
		press("ResultsGrip");
	}
	if (stage == 91 || stage == 96)
	{
		controls["DragTarget"] = {grip.x, grip.y + (stage == 91 ? 200.f : 50.f)};
		press("DragTarget");
		controls.erase("Results");
	}
	if (stage == 93) controls.erase("Results");
	if (stage == 95)
	{
		Require(!controls.contains("Results") && controls.at("ResultsGrip").y > grip.y + 100,
			"Dragging down did not hide the results panel");
		press("ResultsGrip");
	}
	if (stage == 100)
	{
		Require(controls.contains("Results") && std::abs(controls.at("ResultsGrip").y - grip.y - 50) < 3,
			"Dragging up did not restore and resize the results panel");
		auto logs = Loggs::Instance();
		bool found = false;
		for (uint i = 0; i < logs->Size(); ++i)
		{
			std::string_view message = logs->GetString(i);
			if (message.starts_with("C# Compiled") && message.contains("revision") && message.contains("diagnostic(s)")) found = true;
		}
		Require(found, "C# build output missing from Console");
		puts("PASS resize, hide, restore Problems panel and C# build output in Console");
		Expect(p.Edit(path, p.Buffers().at(path).revision, source + "\n// discard me"));
		ScriptUI::Open(path);
	}
	auto& editor = *EditorProperties::Instance()->codeEditor;
	if (stage == 104) editor.enabled = false;
	if (stage == 107) press("DiscardClose");
	if (stage == 111)
	{
		Require(!editor.enabled && p.Buffers().at(path).text == source, "Discard did not restore the script");
		controls.erase("Source");
		controls.erase("ResultsGrip");
		editor.enabled = true;
	}
	if (stage == 115)
	{
		Require(controls.contains("ResultsGrip") && !controls.contains("Source"), "Cannot open an empty editor");
		p.SetAutoCompile(true);
		Expect(p.Edit(path, p.Buffers().at(path).revision, source + "\n// saved on close"));
		ScriptUI::Open(path);
	}
	if (stage == 119) editor.enabled = false;
	if (stage == 122) press("SaveClose");
	if (stage == 126 && p.Busy())
	{
		--stage;
		return;
	}
	if (stage == 127)
	{
		Require(!editor.enabled && GameFiles::Read(path).ends_with("// saved on close"), "Save on close failed");
		Require(p.Status().at("published") == p.Version(), "Compilation did not finish while Code Editor was hidden");
		puts("PASS empty editor, discard and save on window close, compile while hidden");
		app.StopEngine();
	}
}
