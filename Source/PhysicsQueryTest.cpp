#include "GameObject.h"
#include "Application.h"
#include "Authoring.h"
#include "ModuleScene.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"
#include "Physics.h"
#include "PhysicsProbe.h"
#include "ResourceMesh.h"
#include "SceneFormat.h"
#include <stdexcept>

void PhysicsQueryTest()
{
	using Json = nlohmann::ordered_json;
	auto check = [](bool pass, const char* message)
	{
		if (!pass) throw std::runtime_error(std::string("Raycast: ") + message);
	};
	ResourceMesh asset("triangle");
	GameObject root("physics");
	auto cast = [&](int target = 0, int mask = -1, int triggers = 1, int count = 100, float maxDistance = 100.f)
	{
		const Scripts::RayResult* hits = nullptr;
		Physics::Invalidate();
		const int found = Physics::Cast(&root, Scripts::RayQuery{{0, 0, 0}, {0, 0, 1}, maxDistance, mask, triggers, target, count}, &hits);
		auto rows = Json::array();
		for (int i = 0; i < found; ++i)
		{
			auto& hit = hits[i];
			rows.push_back({hit.owner, hit.collider, hit.triangle, hit.distance, hit.point[0], hit.point[1], hit.point[2],
				hit.normal[0], hit.normal[1], hit.normal[2], hit.uv[0], hit.uv[1]});
		}
		return rows;
	};
	auto child = new GameObject("compound");
	root.AddChildren(child);
	child->layer = 31;
	auto pose = child->GetComponent<ComponentTransform>(TRANSFORM);
	pose->position = {0, 0, 6};
	pose->localScale = {1, 1, 2};
	auto farId = ComponentColliders::Add(child, "BoxCollider").instanceId;
	auto& closer = ComponentColliders::Add(child, "BoxCollider");
	closer.center = {0, 0, -1};
	closer.trigger = true;
	auto hits = cast();
	check(hits.size() == 2 && hits[0][1] == closer.instanceId && hits[0][3] == 3 && hits[0][9] == -1 &&
			hits[1][1] == farId && hits[1][3] == 5,
		"compound ordering, nonuniform scaling and normal");
	check(cast(0, 1).empty() && cast(0, -1, 0).size() == 1 && cast(0, -1, 1, 1).size() == 1 &&
			cast(0, -1, 1, 2, 2).empty(),
		"mask, trigger, capacity and distance");
	auto rows = Json::array({root.Save(), child->Save()});
	SceneFormat::Validate({{"GameObjects", rows}}, false);
	auto clone = SceneFormat::Instantiate(rows, true);
	auto copy = clone->children.at(0);
	auto& entries = copy->GetComponent<ComponentColliders>(COLLIDERS)->entries;
	check(copy->layer == 31 && entries.size() == 2 && entries[0].instanceId != farId &&
			entries[1].trigger && entries[1].center.z == -1,
		"collider round trip and ID remapping");
	child->active = false;
	check(cast().empty(), "inactive object");
	auto& sphere = ComponentColliders::Add(&root, "SphereCollider");
	sphere.center = {0, 0, 4};
	sphere.radius = 1;
	check(cast().at(0)[3] == 3, "sphere");
	sphere.enabled = false;
	auto& capsule = ComponentColliders::Add(&root, "CapsuleCollider");
	capsule.center = {0, 0, 6};
	capsule.height = 4;
	check(cast().at(0)[3] == 5.5, "capsule side");
	capsule.direction = 2;
	check(cast().at(0)[3] == 4, "capsule cap");
	capsule.enabled = false;

	auto renderer = static_cast<ComponentMeshRenderer*>(root.CreateComponent(MESH_RENDERER));
	asset.meshRenderer = new MeshRenderer();
	asset.IncreaseRC();
	renderer->SetResourceMesh(&asset);
	auto& mesh = asset.meshRenderer->mesh;
	mesh.vertices = {
		{{-1, -1, 5}, {0, 0, -1}, {0, 0}}, {{0, 1, 5}, {0, 0, -1}, {.5f, 1}}, {{1, -1, 5}, {0, 0, -1}, {1, 0}}};
	mesh.indices = {0, 1, 2};
	mesh.localAABB.minPoint = {-1, -1, 5};
	mesh.localAABB.maxPoint = {1, 1, 5};
	check(cast().empty() && cast(1).at(0)[3] == 5 && cast(2).at(0)[2] == 0, "explicit renderer queries");
	ComponentColliders::AddPrimitive(&root, "Quad");
	hits = cast();
	check(hits.size() == 1 && hits[0][2] == 0 && hits[0][3] == 5 && hits[0][10] == .5 && hits[0][11] == .5, "mesh UV");
	auto parent = root.GetComponent<ComponentTransform>(TRANSFORM);
	parent->position = {.9f, -.9f, 0};
	check(cast(1).size() == 1 && cast(2).empty() && cast().empty(), "fresh transform and triangle miss");
	Physics::Clear();
	puts("PASS compound colliders, trigger and layer masks, nearest hits, bounds, mesh triangles and UVs");
}

// Runs the physics scripts in a scene of their own.
void PhysicsApiTest(Application& app)
{
	using namespace Authoring;
	auto& project = GetProject();
	auto& scene = *app.scene;
	auto check = [](Result result)
	{
		if (!result.ok) throw std::runtime_error(result.data.dump());
		return result.data;
	};
	const std::string file = "Assets/PhysicsProbe.cs";
	check(project.Create(file));
	check(project.Edit(file, project.Buffers().at(file).revision, physicsProbe));
	check(project.SaveAll());
	check(project.Compile(false));
	scene.NewScene();
	auto* probe = new GameObject("Physics probe");
	scene.Authored()->AddChildren(probe);
	probe->GetComponent<ComponentTransform>(TRANSFORM)->position = {0, -50, 0};
	probe->CreateComponent(CAMERA);
	static_cast<ComponentRigidbody*>(probe->CreateComponent(RIGIDBODY))->settings.isKinematic = true;
	const auto joint = ComponentJoints::Add(probe, "HingeJoint").instanceId;
	auto* character = new GameObject("Saved character");
	scene.Authored()->AddChildren(character);
	character->GetComponent<ComponentTransform>(TRANSFORM)->position = {0, -60, 0};
	character->CreateComponent(CHARACTER_CONTROLLER);
	const auto instance = check(project.Attach(scene, probe->uuid, "PhysicsApiProbe")).at("instanceId").get<std::string>();
	check(project.SetField(scene, instance, "savedBody", probe->uuid));
	check(project.SetField(scene, instance, "savedJoint", joint));
	check(project.SetField(scene, instance, "savedCharacter", character->GetComponent(CHARACTER_CONTROLLER)->uuid));

	const auto before = Scripts::Snapshot(scene.Authored()).dump();
	check(project.SetControl(scene, Control::Play));
	for (int i = 0; i < 70; ++i)
	{
		scene.Step(1.f / 60, true);
	}
	check(project.SetControl(scene, Control::Stop));
	int faults = 0;
	bool passed = false;
	for (auto& message : Scripts::messages)
	{
		auto& value = message.at("value");
		if (message.at("op") != "fault")
		{
			if (value == "Physics API verified") passed = true;
			continue;
		}
		const auto text = value.at("message").get<std::string>();
		if (!text.contains("Expected contact fault") || value.at("phase") != "OnCollisionEnter") throw std::runtime_error(text);
		++faults;
	}
	if (!passed || faults != 1) throw std::runtime_error("Physics API failure: " + Scripts::messages.dump());
	if (Scripts::Snapshot(scene.Authored()).dump() != before) throw std::runtime_error("Stop did not restore the physics scene");
	if (Physics::GetSettings().ignored[8] != 0) throw std::runtime_error("Stop did not restore the physics settings");

	// A scene without any script assembly still simulates, and Stop leaves no trace of it.
	scene.NewScene();
	auto* falling = new GameObject("Falling");
	scene.Authored()->AddChildren(falling);
	falling->GetComponent<ComponentTransform>(TRANSFORM)->position = {0, 40, 0};
	falling->CreateComponent(RIGIDBODY);
	ComponentColliders::Add(falling, "BoxCollider");
	const auto name = falling->uuid;
	scene.Play({}, "");
	for (int i = 0; i < 30; ++i)
	{
		scene.Step(1.f / 60, true);
	}
	const float height = Scripts::Find(SceneProperties::Instance()->root, name)->GetComponent<ComponentTransform>(TRANSFORM)->position.y;
	scene.Stop();
	if (!(height < 39.f && height > 38.5f)) throw std::runtime_error("A scene without scripts did not simulate");
	if (falling->GetComponent<ComponentTransform>(TRANSFORM)->position.y != 40) throw std::runtime_error("Stop kept the simulated position");
	puts("PASS rigidbody, joint and character scripts, contact callbacks, shape queries and restored scene");
}

void PhysicsScriptTest(Application& app)
{
	using namespace Authoring;
	auto& p = GetProject();
	auto& scene = *app.scene;
	auto check = [](Result result)
	{
		if (!result.ok) throw std::runtime_error(result.data.dump());
		return result.data;
	};
	auto saved = Json{{"GameObjects", Scripts::Snapshot(scene.Authored())}}.dump();
	auto path = scene.CurrentPath();
	std::string file = "Assets/Tests/QueryProbe.cs";
	check(p.Create(file));
	check(p.Edit(file, p.Buffers().at(file).revision, R"(using Lightsteam;
public class QueryProbe : Behaviour {
    public BoxCollider saved;
    BoxCollider trigger;
    int step;
    static void Check(bool passed,string reason) {
        if (!passed) throw new System.Exception(reason);
    }
    public override void Start() {
        Check(saved!=null && saved.InstanceId==GetComponent<BoxCollider>().InstanceId,"saved collider reference");
        trigger=gameObject.AddComponent<BoxCollider>();
        trigger.IsTrigger=true;
        trigger.Center=Vector3.Forward*2;
        trigger.Size=new Vector3(2,2,2);
        var ray=new Ray(Vector3.Zero,Vector3.Forward*2);
        Check(trigger.Bounds.IntersectRay(ray,out float d) && d==1 && trigger.Bounds.Contains(ray.GetPoint(2)),"bounds");
        var all=Physics.RaycastAll(ray);
        Check(all.Length==2 && all[0].Distance==1 && all[1].Distance==4.5f,"ordered distances");
        var pose=transform;
        var home=pose.Position;
        pose.Position=home+Vector3.Right*30;
        Check(!Physics.Raycast(ray),"moved collider still in index");
        pose.Position=home;
        Check(Physics.Raycast(ray,out var moved) && moved.Distance==1,"same-frame transform invalidation");
        trigger.enabled=false;
        Check(Physics.Raycast(ray,out var disabled) && disabled.Distance==4.5f,"same-frame collider invalidation");
        trigger.enabled=true;
        Check(all[0].GameObject.Id==gameObject.Id && all[0].Collider.InstanceId==trigger.InstanceId,"owner and collider");
        var hits=new RaycastHit[1];
        Check(Physics.RaycastNonAlloc(ray,hits)==1 && hits[0].Normal==Vector3.Back,"reused buffer");
        Check(Physics.Linecast(ray.Origin,ray.GetPoint(1.1f)) && !Physics.Raycast(ray,.9f),"segment and limit");
        Physics.QueriesHitTriggers=false;
        Check(Physics.Raycast(ray,out var hit) && hit.Collider.InstanceId==saved.InstanceId,"global triggers");
        Check(Physics.Raycast(ray,out hit,queryTriggerInteraction:QueryTriggerInteraction.Collide) && hit.Distance==1,"override");
        gameObject.Layer=LayerMask.NameToLayer("Ignore Raycast");
        Check(gameObject.Layer==2 && !Physics.Raycast(ray) && Physics.Raycast(ray,20,LayerMask.GetMask("Ignore Raycast")),"mask");
        Destroy(trigger);
    }
    public override void Update() {
        if (++step!=2) return;
        Check(!trigger.IsValid && saved.IsValid && GetComponents<Collider>().Length==1,"compound removal");
        Debug.Log("QueryProbe passed");
    }
})"));
	check(p.SaveAll());
	check(p.Compile(false));
	scene.NewScene();
	auto probe = new GameObject("Query probe");
	scene.Authored()->AddChildren(probe);
	probe->CreateComponent(CAMERA);
	auto& box = ComponentColliders::Add(probe, "BoxCollider");
	box.center = {0, 0, 5};
	auto instance = check(p.Attach(scene, probe->uuid, "QueryProbe")).at("instanceId").get<std::string>();
	check(p.SetField(scene, instance, "saved", box.instanceId));
	check(p.SetControl(scene, Control::Play));
	scene.Step(1.f / 60);
	scene.Step(1.f / 60);
	check(p.SetControl(scene, Control::Stop));
	if (!scene.LoadSnapshot(path, saved)) throw std::runtime_error(scene.LastError());
	if (Scripts::messages.size() != 1 || Scripts::messages[0].at("value") != "QueryProbe passed")
	{
		throw std::runtime_error("Physics script failure: " + Scripts::messages.dump());
	}
	puts("PASS managed raycasts, trigger overrides, layers, serialized collider references and individual removal");
}
