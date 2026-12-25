#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"
#include "ComponentTransform.h"
#include "GameConfig.h"
#include "GameTime.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "Physics.h"
#include "Primitives.h"
#include "SceneFormat.h"
#include "ScriptAPI.h"

#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	using Json = nlohmann::ordered_json;

	void Check(bool pass, const std::string& message)
	{
		if (!pass) throw std::runtime_error("Physics: " + message);
	}

	void CheckNear(float value, float expected, float tolerance, const std::string& message)
	{
		Check(std::abs(value - expected) <= tolerance, message + ": " + std::to_string(value) + " instead of " + std::to_string(expected));
	}

	struct Event
	{
		std::string first, second;
		int phase = 0;
		bool trigger = false;
		std::vector<Scripts::ContactPoint> points;
		float3 impulse = {0, 0, 0}, relativeVelocity = {0, 0, 0};
	};

	// A scene of its own that steps without scripts.
	class TestScene
	{
	public:
		TestScene() : root(std::make_unique<GameObject>("Physics test"))
		{
			Physics::Clear();
			Physics::Configure(GameConfig{});
			GameTime::Play();
		}

		~TestScene()
		{
			GameTime::Stop();
			Physics::Clear();
			Physics::Configure(GameConfig{});
		}

		GameObject* Add(const std::string& name, const float3& position, GameObject* parent = nullptr)
		{
			auto* object = new GameObject(name);
			(parent ? parent : root.get())->AddChildren(object);
			Transform(object).position = position;
			return object;
		}

		GameObject* AddBox(const std::string& name, const float3& position, const float3& size, bool dynamic, GameObject* parent = nullptr)
		{
			auto* object = Add(name, position, parent);
			ComponentColliders::Add(object, "BoxCollider").size = size;
			if (dynamic) object->CreateComponent(RIGIDBODY);
			return object;
		}

		void Step(int count = 1)
		{
			for (int i = 0; i < count; ++i)
			{
				Physics::Invalidate();
				GameTime::Tick();
				Check(Physics::BeginFrame(root.get()) == 1, "a tick is one step");
				Keep(Physics::Simulate(root.get(), true));
				Physics::Interpolate(root.get());
			}
		}

		int Count(const std::string& first, const std::string& second, int phase, bool trigger) const
		{
			int count = 0;
			for (auto& event : events)
			{
				const bool same = (event.first == first && event.second == second) || (event.first == second && event.second == first);
				if (same && event.phase == phase && event.trigger == trigger) ++count;
			}
			return count;
		}

		static ComponentTransform& Transform(GameObject* object) { return *object->GetComponent<ComponentTransform>(TRANSFORM); }
		static float3 Position(GameObject* object) { return Transform(object).GetWorldMatrix().Transposed().TranslatePart(); }
		static RigidbodySettings& Settings(GameObject* object) { return object->GetComponent<ComponentRigidbody>(RIGIDBODY)->settings; }
		static RigidbodyMotion& Motion(GameObject* object) { return object->GetComponent<ComponentRigidbody>(RIGIDBODY)->motion; }

		static void Push(GameObject* object, const float3& velocity)
		{
			Motion(object).velocity = velocity;
			Motion(object).velocityChanged = true;
		}

		std::unique_ptr<GameObject> root;
		std::vector<Event> events;

	private:
		void Keep(const Scripts::StepResult& result)
		{
			for (int i = 0; i < result.eventCount; ++i)
			{
				auto& source = result.events[i];
				auto& event = events.emplace_back();
				event.first = source.object[0];
				event.second = source.object[1];
				event.phase = source.phase;
				event.trigger = source.trigger != 0;
				event.points.assign(result.points + source.firstPoint, result.points + source.firstPoint + source.pointCount);
				event.impulse = float3(source.impulse);
				event.relativeVelocity = float3(source.relativeVelocity);
			}
		}
	};

	void TestFalling()
	{
		TestScene scene;
		auto* ball = scene.Add("Ball", {0, 0, 0});
		ComponentColliders::Add(ball, "SphereCollider");
		ball->CreateComponent(RIGIDBODY);
		auto* floating = scene.AddBox("Floating", {5, 0, 0}, {1, 1, 1}, true);
		TestScene::Settings(floating).useGravity = false;
		auto* locked = scene.AddBox("Locked", {10, 0, 0}, {1, 1, 1}, true);
		TestScene::Settings(locked).constraints = RigidbodyLocks::PositionY;
		auto* empty = scene.Add("No collider", {15, 0, 0});
		empty->CreateComponent(RIGIDBODY);
		scene.Step(60);
		CheckNear(TestScene::Position(ball).y, -4.98f, 0.05f, "one second of free fall");
		CheckNear(TestScene::Motion(ball).velocity.y, -9.81f, 0.01f, "speed after one second");
		CheckNear(TestScene::Position(floating).y, 0, 1e-5f, "body without gravity");
		CheckNear(TestScene::Position(locked).y, 0, 1e-4f, "locked axis");
		CheckNear(TestScene::Position(empty).y, -4.98f, 0.05f, "body without colliders");
	}

	void TestStack()
	{
		TestScene scene;
		scene.AddBox("Ground", {0, -0.5f, 0}, {20, 1, 20}, false);
		std::vector<GameObject*> boxes;
		for (int i = 0; i < 8; ++i)
		{
			boxes.push_back(scene.AddBox("Box", {0, 0.5f + i * 1.05f, 0}, {1, 1, 1}, true));
		}
		scene.Step(300);
		for (int i = 0; i < 8; ++i)
		{
			const auto position = TestScene::Position(boxes[i]);
			CheckNear(position.y, 0.5f + i, 0.01f * (i + 1), "stacked box height");
			CheckNear(position.x, 0, 0.02f, "stacked box drift");
			Check(TestScene::Motion(boxes[i]).sleeping, "a settled stack sleeps");
		}
		// Moving a static collider wakes what rests on it, and so does removing it.
		TestScene::Transform(scene.root->children.front()).position.y = -1.5f;
		scene.Step(60);
		CheckNear(TestScene::Position(boxes[0]).y, -0.5f, 0.02f, "bodies follow a moved support");
		scene.Step(240);
		scene.root->children.front()->DeleteGameObject();
		scene.Step(30);
		Check(TestScene::Position(boxes[0]).y < -1.5f, "bodies wake when their support disappears");
	}

	void TestContinuous()
	{
		TestScene scene;
		scene.AddBox("Wall", {10, 0, 0}, {0.02f, 20, 20}, false);
		std::vector<GameObject*> bullets;
		for (bool continuous : {false, true})
		{
			auto* bullet = scene.Add("Bullet", {0, 0, continuous ? 5.f : -5.f});
			ComponentColliders::Add(bullet, "SphereCollider").radius = 0.05f;
			bullet->CreateComponent(RIGIDBODY);
			TestScene::Settings(bullet).useGravity = false;
			TestScene::Settings(bullet).continuous = continuous;
			TestScene::Push(bullet, {250, 0, 0});
			bullets.push_back(bullet);
		}
		scene.Step(20);
		Check(TestScene::Position(bullets[0]).x > 11, "a fast discrete body passes a thin wall");
		Check(TestScene::Position(bullets[1]).x < 10, "continuous collision stops at the wall");
	}

	void TestMaterials()
	{
		TestScene scene;
		scene.AddBox("Ground", {0, -0.5f, 0}, {100, 1, 100}, false);
		auto& ground = scene.root->children.front()->GetComponent<ComponentColliders>(COLLIDERS)->entries.front();
		ground.friction = 1;
		auto* ice = scene.AddBox("Ice", {0, 0.5f, 0}, {1, 1, 1}, true);
		ice->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().friction = 0;
		auto* rubber = scene.AddBox("Rubber", {0, 0.5f, 10}, {1, 1, 1}, true);
		auto* ball = scene.Add("Ball", {0, 3.5f, -10});
		auto& bouncy = ComponentColliders::Add(ball, "SphereCollider");
		bouncy.bounciness = 1;
		ball->CreateComponent(RIGIDBODY);
		scene.Step(5);
		TestScene::Push(ice, {5, 0, 0});
		TestScene::Push(rubber, {5, 0, 0});
		float highest = 0;
		for (int i = 0; i < 120; ++i)
		{
			scene.Step();
			if (i > 60) highest = std::max(highest, TestScene::Position(ball).y);
		}
		CheckNear(TestScene::Position(ice).x, 10, 0.2f, "frictionless slide");
		Check(TestScene::Position(rubber).x < 3, "friction stops a sliding box");
		Check(highest > 2.8f, "a bouncy ball returns: " + std::to_string(highest));
	}

	void TestContacts()
	{
		TestScene scene;
		auto* ground = scene.AddBox("Ground", {0, -0.5f, 0}, {20, 1, 20}, false);
		auto* box = scene.AddBox("Box", {0, 1.5f, 0}, {1, 1, 1}, true);
		auto* zone = scene.AddBox("Zone", {0, 1, 0}, {4, 0.5f, 4}, false);
		zone->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().trigger = true;
		scene.Step(90);
		const auto groundId = ground->uuid, boxId = box->uuid, zoneId = zone->uuid;
		Check(scene.Count(groundId, boxId, Scripts::ContactEnter, false) == 1, "one collision enter");
		Check(scene.Count(groundId, boxId, Scripts::ContactStay, false) > 10, "collision stay");
		Check(scene.Count(groundId, boxId, Scripts::ContactExit, false) == 0, "no exit while resting");
		Check(scene.Count(zoneId, boxId, Scripts::ContactEnter, true) == 1 && scene.Count(zoneId, boxId, Scripts::ContactExit, true) == 0, "one trigger enter");
		Check(scene.Count(zoneId, groundId, Scripts::ContactEnter, true) == 0, "two static colliders never report");
		for (auto& event : scene.events)
		{
			if (event.trigger || event.phase != Scripts::ContactEnter) continue;
			const float side = event.first == groundId ? 1.f : -1.f;
			Check(!event.points.empty() && event.points[0].normal[1] * side > 0.99f, "contact normal");
			Check(event.relativeVelocity.y * side < -3, "relative velocity");
			Check(event.impulse.y * side > 3, "impulse: " + std::to_string(event.impulse.y));
		}

		// A sleeping body keeps its contacts, and a teleport away ends them once.
		scene.Step(120);
		Check(TestScene::Motion(box).sleeping, "resting box sleeps");
		Check(scene.Count(groundId, boxId, Scripts::ContactExit, false) == 0 && scene.Count(zoneId, boxId, Scripts::ContactExit, true) == 0, "sleep keeps contacts");
		TestScene::Transform(box).position = {0, 10, 0};
		scene.Step(10);
		Check(scene.Count(groundId, boxId, Scripts::ContactExit, false) == 1 && scene.Count(zoneId, boxId, Scripts::ContactExit, true) == 1, "one exit after a teleport");

		// Destroying and disabling the other object end the contact too.
		TestScene::Transform(box).position = {0, 0.5f, 0};
		scene.events.clear();
		scene.Step(5);
		Check(scene.Count(groundId, boxId, Scripts::ContactEnter, false) == 1 && scene.Count(zoneId, boxId, Scripts::ContactEnter, true) == 1, "touching again");
		zone->active = false;
		scene.Step(3);
		Check(scene.Count(zoneId, boxId, Scripts::ContactExit, true) == 1, "one exit after disabling");
		ground->DeleteGameObject();
		scene.Step(3);
		Check(scene.Count(groundId, boxId, Scripts::ContactExit, false) == 1, "one exit after destroying");
	}

	void TestLayers()
	{
		TestScene scene;
		scene.AddBox("Ground", {0, -0.5f, 0}, {20, 1, 20}, false)->layer = 8;
		auto* ghost = scene.AddBox("Ghost", {0, 0.5f, 0}, {1, 1, 1}, true);
		ghost->layer = 9;
		auto* solid = scene.AddBox("Solid", {5, 0.5f, 0}, {1, 1, 1}, true);
		Physics::IgnoreLayers(8, 9, true);
		scene.Step(60);
		Check(TestScene::Position(ghost).y < -3, "ignored layers pass through each other");
		CheckNear(TestScene::Position(solid).y, 0.5f, 0.02f, "other layers still collide");
		GameConfig config;
		config.ignoredCollisions = {{0, 8}};
		Physics::Configure(config);
		Check((Physics::GetSettings().ignored[8] & 1) && !(Physics::GetSettings().ignored[9] & (1 << 8)), "project settings replace script changes");
		scene.Step(30);
		Check(TestScene::Position(solid).y < 0, "sleeping bodies notice a settings change");
	}

	void TestHierarchy()
	{
		TestScene scene;
		auto* parent = scene.AddBox("Parent", {0, 5, 0}, {1, 1, 1}, true);
		auto* arm = scene.AddBox("Arm", {2, 0, 0}, {1, 1, 1}, false, parent);
		auto* own = scene.AddBox("Own body", {0, 0, 5}, {1, 1, 1}, true, parent);
		TestScene::Settings(own).useGravity = false;
		scene.Step(30);
		const float fallen = TestScene::Position(parent).y;
		Check(fallen < 4, "a parent falls");
		CheckNear(TestScene::Position(arm).y, fallen, 1e-3f, "a child collider belongs to the parent's body");
		CheckNear(TestScene::Position(own).y, 5, 0.01f, "a child body moves on its own");
		CheckNear(TestScene::Motion(parent).centerOfMass.x, 1, 0.01f, "the centre of mass covers all colliders");

		// Moving a parent carries its children, bodies included.
		const auto before = TestScene::Position(own);
		TestScene::Transform(parent).position.x += 10;
		scene.Step();
		CheckNear(TestScene::Position(own).x, before.x + 10, 0.01f, "a teleported parent carries its child body");

		auto* platform = scene.AddBox("Platform", {-20, 0, 0}, {1, 1, 1}, true);
		TestScene::Settings(platform).isKinematic = true;
		auto* rider = scene.AddBox("Rider", {0, 2, 0}, {1, 1, 1}, true, platform);
		TestScene::Settings(rider).isKinematic = true;
		scene.Step();
		TestScene::Motion(platform).targetPosition = {-15, 0, 0};
		TestScene::Motion(platform).moves = true;
		scene.Step(2);
		CheckNear(TestScene::Position(platform).x, -15, 1e-3f, "MovePosition reaches its target");
		CheckNear(TestScene::Position(rider).x, -15, 1e-3f, "a kinematic child follows its parent");
	}

	void TestScale()
	{
		TestScene scene;
		scene.AddBox("Ground", {0, -0.5f, 0}, {100, 1, 100}, false);
		auto* box = scene.AddBox("Box", {0, 3, 0}, {1, 1, 1}, true);
		TestScene::Transform(box).localScale = {1, 2, 3};
		auto* ball = scene.Add("Ball", {10, 5, 0});
		ComponentColliders::Add(ball, "SphereCollider");
		ball->CreateComponent(RIGIDBODY);
		TestScene::Transform(ball).localScale = {1, 4, 2};
		TestScene::Settings(ball).constraints = RigidbodyLocks::RotationX | RigidbodyLocks::RotationY | RigidbodyLocks::RotationZ;
		auto* mirrored = scene.AddBox("Mirrored", {20, 3, 0}, {1, 1, 1}, true);
		TestScene::Transform(mirrored).localScale = {-1, 1, 1};
		scene.Step(180);
		CheckNear(TestScene::Position(box).y, 1, 0.02f, "scaled box height");
		CheckNear(TestScene::Position(ball).y, 2, 0.01f, "a sphere uses its largest scale");
		CheckNear(TestScene::Position(mirrored).y, 0.5f, 0.02f, "mirrored box height");
		Check(TestScene::Transform(mirrored).localScale.x == -1 && TestScene::Transform(box).localScale.z == 3, "physics never changes the scale");
	}

	void TestWorldTime()
	{
		for (int fps : {30, 60, 144})
		{
			for (float scale : {1.f, 10.f})
			{
				TestScene scene;
				auto* body = scene.AddBox("Clock", {0, 0, 0}, {1, 1, 1}, true);
				TestScene::Settings(body).useGravity = false;
				TestScene::Settings(body).interpolate = false;
				TestScene::Push(body, {1, 0, 0});
				WorldTime::SetScale(scale);
				int completed = 0;
				auto advance = [&](double seconds)
				{
					GameTime::Update(seconds);
					const auto& world = WorldTime::Get();
					Physics::Invalidate();
					const int steps = Physics::BeginFrame(scene.root.get());
					Check(steps <= 8, "eight-step budget");
					for (int i = 0; i < steps; ++i)
					{
						Physics::Simulate(scene.root.get(), false);
						++completed;
					}
					Physics::Interpolate(scene.root.get());
					const double gap = world.elapsed - completed / 60.0;
					Check(world.fixedStepCount == completed && gap >= -1e-10 && gap < 1.0 / 60, "fractional step drift");
					CheckNear(TestScene::Position(body).x, float(completed / 60.0), 0.001f, "travel at one metre per second");
					Check(std::abs(world.elapsed + world.droppedTime - GameTime::GetElapsed() * scale) < 1e-8, "lost time");
				};
				for (int frame = 0; frame < fps; ++frame) advance(1.0 / fps);
				Check(completed == std::min(int(scale * 60), fps * 8), "one second of accelerated simulation");
				advance(0.5);
				Check(completed == std::min(int(scale * 60), fps * 8) + (scale == 1 ? 6 : 8), "stall budget");
				printf("Timing %d FPS %.0fx with stall: game %.3f world %.3f discarded %.3f steps %d travel %.3f m\n",
					fps, scale, GameTime::GetElapsed(), WorldTime::Get().elapsed, WorldTime::Get().droppedTime, completed, TestScene::Position(body).x);
			}
		}
		TestScene scene;
		GameTime::Update(1.0 / 120);
		WorldTime::SetScale(10);
		GameTime::Update(1.0 / 30);
		CheckNear(float(WorldTime::Get().interpolation), .5f, 1e-6f, "fast-forward keeps the partial step");
		WorldTime::SetScale(0);
		GameTime::Update(1);
		Check(WorldTime::Get().steps == 0 && WorldTime::Get().frameCount == 2 && GameTime::GetFrameCount() == 3, "world pause");
		GameTime::Pause();
		const double elapsed = GameTime::GetElapsed();
		GameTime::Update(1);
		Check(GameTime::GetElapsed() == elapsed && GameTime::GetDeltaTime() == 0, "editor pause");
		GameTime::Tick();
		Check(WorldTime::Get().steps == 1 && WorldTime::Get().scale == 0 && GameTime::IsPaused(), "paused tick");
		GameTime::Unpause();
		WorldTime::Resume();
		GameTime::Update(1.0 / 1200);
		Check(WorldTime::Get().steps == 1 && WorldTime::Get().scale == 10, "resume speed and remainder");
	}

	void TestInterpolation()
	{
		TestScene scene;
		auto* smooth = scene.AddBox("Smooth", {0, 0, 0}, {1, 1, 1}, true);
		auto* direct = scene.AddBox("Direct", {5, 0, 0}, {1, 1, 1}, true);
		for (auto* object : {smooth, direct})
		{
			TestScene::Settings(object).useGravity = false;
			TestScene::Push(object, {6, 0, 0});
		}
		TestScene::Settings(direct).interpolate = false;
		auto* driven = scene.AddBox("Driven", {0, 0, 5}, {1, 1, 1}, true);
		TestScene::Settings(driven).isKinematic = true;
		scene.Step(1);
		TestScene::Motion(driven).targetPosition = {1, 0, 5};
		TestScene::Motion(driven).moves = true;
		// Half a step later the smooth body is shown halfway between its last two poses.
		Physics::Invalidate();
		GameTime::Update(1.5 / 60);
		Check(Physics::BeginFrame(scene.root.get()) == 1, "one and a half frames are one step");
		CheckNear(TestScene::Position(smooth).x, 0.1f, 1e-4f, "fixed updates see the exact pose");
		Physics::Simulate(scene.root.get(), false);
		Physics::Interpolate(scene.root.get());
		CheckNear(TestScene::Position(smooth).x, 0.15f, 1e-3f, "interpolated pose");
		CheckNear(TestScene::Position(direct).x, 5.2f, 1e-3f, "pose without interpolation");
		CheckNear(TestScene::Position(driven).x, 0.5f, 1e-3f, "interpolated kinematic body");
		Physics::Invalidate();
		GameTime::Update(0.25 / 60);
		Check(Physics::BeginFrame(scene.root.get()) == 0, "no step yet");
		Physics::Interpolate(scene.root.get());
		CheckNear(TestScene::Position(smooth).x, 0.175f, 1e-3f, "interpolation follows the frame rate");
		// A script write teleports the body instead of being overwritten.
		TestScene::Transform(smooth).position = {0, 50, 0};
		Physics::Invalidate();
		GameTime::Update(1.0 / 60);
		Check(Physics::BeginFrame(scene.root.get()) == 1, "next step");
		Physics::Simulate(scene.root.get(), false);
		Physics::Interpolate(scene.root.get());
		CheckNear(TestScene::Position(smooth).y, 50, 1e-3f, "a script write teleports");
		Check(TestScene::Position(smooth).x < 0.2f, "teleport position");
	}

	void TestMeshes()
	{
		TestScene scene;
		auto* ground = scene.AddBox("Ground", {0, -0.5f, 0}, {100, 1, 100}, false);
		auto* cylinder = Primitives::Place(Primitives::shapes[1], scene.root.get());
		Check(cylinder && ComponentColliders::MeshOf(cylinder), "the primitive has a mesh");
		TestScene::Transform(cylinder).position = {0, 3, 0};
		cylinder->CreateComponent(RIGIDBODY);
		auto* plane = Primitives::Place(Primitives::shapes[3], scene.root.get());
		TestScene::Transform(plane).position = {20, 5, 0};
		TestScene::Transform(plane).localScale = {10, 1, 10};
		auto* ball = scene.Add("Ball", {20, 8, 0});
		ComponentColliders::Add(ball, "SphereCollider");
		ball->CreateComponent(RIGIDBODY);
		scene.Step(180);
		CheckNear(TestScene::Position(cylinder).y, 0.5f, 0.03f, "a dynamic mesh uses its convex hull");
		CheckNear(TestScene::Position(ball).y, 5.5f, 0.03f, "a static mesh keeps its triangles");
		Check(ground->GetComponent(COLLIDERS), "ground survives");
	}

	GameObject* AddJoint(TestScene& scene, const std::string& shape, const float3& position, GameObject* connected, JointSettings*& joint)
	{
		auto* object = scene.AddBox(shape, position, {0.5f, 0.5f, 0.5f}, true);
		joint = &ComponentJoints::Add(object, shape);
		if (connected) joint->connected = connected->uuid;
		return object;
	}

	void TestJoints()
	{
		TestScene scene;
		JointSettings* joint = nullptr;
		auto* base = scene.AddBox("Base", {0, 10, 0}, {1, 1, 1}, false);
		auto* fixed = AddJoint(scene, "FixedJoint", {2, 10, 0}, base, joint);

		auto* door = AddJoint(scene, "HingeJoint", {10, 10, 0}, nullptr, joint);
		joint->anchor = {-1, 0, 0};
		joint->axis = {0, 0, 1};

		auto* limited = AddJoint(scene, "HingeJoint", {10, 10, 10}, nullptr, joint);
		joint->anchor = {-1, 0, 0};
		joint->axis = {0, 0, 1};
		joint->useLimits = true;
		joint->minLimit = -30;
		joint->maxLimit = 0;

		auto* drawer = AddJoint(scene, "SliderJoint", {20, 10, 0}, nullptr, joint);
		joint->axis = {0, 1, 0};
		joint->useLimits = true;
		joint->minLimit = -2;
		joint->maxLimit = 0;

		auto* rope = AddJoint(scene, "DistanceJoint", {33, 10, 0}, nullptr, joint);
		joint->connectedAnchor = {30, 10, 0};
		joint->maxLimit = 3;

		auto* chain = AddJoint(scene, "BallJoint", {40, 8, 0}, nullptr, joint);
		joint->anchor = {0, 2, 0};
		TestScene::Push(chain, {3, 0, 2});

		auto* wheel = AddJoint(scene, "HingeJoint", {50, 10, 0}, nullptr, joint);
		joint->axis = {0, 0, 1};
		joint->useMotor = true;
		joint->motorSpeed = 180;
		joint->motorForce = 1000;

		auto* weak = AddJoint(scene, "FixedJoint", {60, 10, 0}, nullptr, joint);
		joint->breakForce = 5;
		auto* strong = AddJoint(scene, "FixedJoint", {70, 10, 0}, nullptr, joint);
		joint->breakForce = 100;

		float farthest = 0, lowest = 10;
		for (int i = 0; i < 180; ++i)
		{
			scene.Step();
			const float3 fromHinge = TestScene::Position(door) - float3(9, 10, 0);
			CheckNear(fromHinge.Length(), 1, 0.02f, "hinge distance");
			CheckNear(fromHinge.z, 0, 0.01f, "hinge plane");
			lowest = std::min(lowest, TestScene::Position(door).y);
			farthest = std::max(farthest, (TestScene::Position(rope) - float3(30, 10, 0)).Length());
			CheckNear((TestScene::Position(chain) - float3(40, 10, 0)).Length(), 2, 0.02f, "ball joint distance");
		}
		CheckNear(TestScene::Position(fixed).y, 10, 0.01f, "fixed joint");
		Check(lowest < 9.05f, "a hinge swings");
		CheckNear(TestScene::Position(limited).y, 9.5f, 0.05f, "hinge limit");
		CheckNear(TestScene::Position(drawer).y, 8, 0.02f, "slider limit");
		CheckNear(TestScene::Position(drawer).x, 20, 0.01f, "slider axis");
		CheckNear(farthest, 3, 0.05f, "rope length");
		CheckNear(TestScene::Motion(wheel).angularVelocity.z, 180 * DEGTORAD, 0.05f, "hinge motor");
		Check(TestScene::Position(weak).y < 0, "a weak joint breaks");
		Check(!weak->GetComponent<ComponentJoints>(JOINTS)->entries.front().enabled, "a broken joint is disabled");
		CheckNear(TestScene::Position(strong).y, 10, 0.01f, "a strong joint holds");

		// Resizing a body rebuilds it, which must not move its joints.
		fixed->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().size = {0.4f, 0.4f, 0.4f};
		scene.Step(30);
		CheckNear(TestScene::Position(fixed).x, 2, 0.01f, "a joint survives a collider change");
		fixed->GetComponent<ComponentJoints>(JOINTS)->entries.front().enabled = false;
		scene.Step(30);
		Check(TestScene::Position(fixed).y < 9, "a disabled joint lets go");
	}

	void TestCharacter()
	{
		TestScene scene;
		scene.AddBox("Ground", {0, -0.5f, 0}, {200, 1, 200}, false);
		scene.AddBox("Step", {5, 0.125f, 0}, {4, 0.25f, 4}, false);
		scene.AddBox("Wall", {0, 2, 6}, {40, 4, 1}, false);
		auto* crate = scene.AddBox("Crate", {-5, 0.5f, 0}, {1, 1, 1}, true);
		auto* zone = scene.AddBox("Zone", {5, 1, 0}, {1, 2, 4}, false);
		zone->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().trigger = true;
		auto* object = scene.Add("Character", {0, 1.2f, 0});
		auto* controller = static_cast<ComponentCharacterController*>(object->CreateComponent(CHARACTER_CONTROLLER));
		float fall = 0;
		auto walk = [&](const float3& speed, int steps)
		{
			for (int i = 0; i < steps; ++i)
			{
				Physics::Invalidate();
				fall = controller->grounded ? -0.5f : fall - 9.81f / 60;
				Physics::MoveCharacter(scene.root.get(), *controller, float3(speed.x, fall, speed.z) / 60, 1.f / 60);
				scene.Step();
			}
		};
		walk(float3::zero, 60);
		Check(controller->grounded, "the character lands");
		CheckNear(TestScene::Position(object).y, 1, 0.01f, "a standing character touches the ground");
		walk({3, 0, 0}, 90);
		CheckNear(TestScene::Position(object).x, 4.5f, 0.15f, "walking distance over a step");
		CheckNear(TestScene::Position(object).y, 1.25f, 0.02f, "the character climbs a step");
		Check(scene.Count(zone->uuid, object->uuid, Scripts::ContactEnter, true) == 1, "the character enters a trigger");
		walk({-3, 0, 3}, 200);
		CheckNear(TestScene::Position(object).z, 5, 0.03f, "the character stops at a wall");
		CheckNear(TestScene::Position(object).x, -5.5f, 0.3f, "the character slides along a wall");
		CheckNear(TestScene::Position(object).y, 1, 0.02f, "the character walks down a step");
		Check(scene.Count(zone->uuid, object->uuid, Scripts::ContactExit, true) == 1, "the character leaves a trigger");

		const float start = TestScene::Position(crate).x;
		TestScene::Transform(object).position = {-3, 1, 0};
		walk({-3, 0, 0}, 90);
		Check(TestScene::Position(crate).x < start - 0.5f, "the character pushes a crate");
		Check(scene.Count(crate->uuid, object->uuid, Scripts::ContactEnter, false) >= 1, "the character reports collisions");

		// Steep slopes block, gentle ones do not.
		for (float angle : {30.f, 60.f})
		{
			auto* slope = scene.AddBox("Slope", {30, 0, angle}, {10, 1, 10}, false);
			TestScene::Transform(slope).rotation = {0, 0, angle};
			TestScene::Transform(object).position = {22, 1, angle};
			walk({3, 0, 0}, 200);
			const float height = TestScene::Position(object).y;
			Check(angle < 45 ? height > 2 : height < 1.5f, "slope of " + std::to_string(angle) + " degrees: " + std::to_string(height));
		}
	}

	void TestQueries()
	{
		TestScene scene;
		auto* box = scene.AddBox("Box", {0, 0, 5}, {2, 2, 2}, false);
		auto* trigger = scene.AddBox("Trigger", {0, 0, 10}, {2, 2, 2}, false);
		trigger->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().trigger = true;
		trigger->layer = 5;
		auto run = [&](Scripts::ShapeQuery query)
		{
			Physics::Invalidate();
			const Scripts::RayResult* results = nullptr;
			const int count = Physics::Cast(scene.root.get(), query, &results);
			return std::vector<Scripts::RayResult>(results, results + std::max(count, 0));
		};
		Scripts::ShapeQuery query{};
		query.shape = Scripts::ShapeQuery::Sphere;
		query.radius = 0.5f;
		query.mask = -1;
		query.triggers = 1;
		query.capacity = 100;
		query.rotation[3] = 1;
		query.start[2] = 3.6f;
		Check(run(query).size() == 1, "sphere overlap");
		query.start[2] = 3.4f;
		Check(run(query).empty(), "sphere miss");
		query.start[2] = 0;
		query.moves = 1;
		query.direction[2] = 1;
		query.distance = 100;
		auto hits = run(query);
		Check(hits.size() == 2 && box->uuid == hits[0].owner && trigger->uuid == hits[1].owner, "sphere cast order");
		CheckNear(hits[0].distance, 3.5f, 1e-3f, "sphere cast distance");
		CheckNear(hits[0].normal[2], -1, 1e-3f, "sphere cast normal");
		CheckNear(hits[0].point[2], 4, 1e-3f, "sphere cast point");
		query.triggers = 0;
		Check(run(query).size() == 1, "sphere cast without triggers");
		query.triggers = 1;
		query.mask = 1 << 5;
		Check(run(query).size() == 1, "sphere cast mask");
		query.mask = -1;
		query.distance = 3;
		Check(run(query).empty(), "sphere cast limit");
		query.shape = Scripts::ShapeQuery::Box;
		query.halfExtents[0] = query.halfExtents[1] = query.halfExtents[2] = 0.5f;
		query.distance = FLT_MAX;
		hits = run(query);
		Check(hits.size() == 2, "endless box cast");
		CheckNear(hits[0].distance, 3.5f, 1e-3f, "box cast distance");
		query.shape = Scripts::ShapeQuery::Capsule;
		query.start[1] = -1;
		query.end[1] = 1;
		CheckNear(run(query).at(0).distance, 3.5f, 1e-3f, "capsule cast distance");
	}

	void TestSerialization()
	{
		TestScene scene;
		auto* body = scene.AddBox("Body", {0, 0, 0}, {1, 1, 1}, true);
		auto& settings = TestScene::Settings(body);
		settings.mass = 12;
		settings.continuous = true;
		settings.constraints = RigidbodyLocks::RotationX | RigidbodyLocks::PositionZ;
		auto& collider = body->GetComponent<ComponentColliders>(COLLIDERS)->entries.front();
		collider.friction = 0.25f;
		auto* other = scene.Add("Other", {3, 0, 0});
		auto& joint = ComponentJoints::Add(other, "HingeJoint");
		joint.connected = body->uuid;
		joint.useLimits = true;
		joint.breakForce = 50;
		auto* character = static_cast<ComponentCharacterController*>(scene.Add("Character", {0, 0, 5})->CreateComponent(CHARACTER_CONTROLLER));
		character->settings.stepOffset = 0.1f;

		auto rows = Json::array({scene.root->Save()});
		for (auto* child : scene.root->children)
		{
			rows.push_back(child->Save());
		}
		SceneFormat::Validate({{"GameObjects", rows}}, false);
		const auto copy = SceneFormat::Instantiate(rows, false);
		auto& copied = copy->children;
		Check(copied.at(0)->GetComponent<ComponentRigidbody>(RIGIDBODY)->settings == settings, "rigidbody round trip");
		Check(copied.at(0)->GetComponent<ComponentColliders>(COLLIDERS)->entries.front().friction == 0.25f, "friction round trip");
		Check(copied.at(1)->GetComponent<ComponentJoints>(JOINTS)->entries.front() == joint, "joint round trip");
		Check(copied.at(2)->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER)->settings == character->settings, "character round trip");
		const auto clone = SceneFormat::Instantiate(rows, true);
		auto& remapped = clone->children.at(1)->GetComponent<ComponentJoints>(JOINTS)->entries.front();
		Check(remapped.instanceId != joint.instanceId && remapped.connected == clone->children.at(0)->uuid, "a clone connects to the cloned object");

		// Scenes from before this feature have none of the new collider settings.
		auto old = rows;
		for (auto& component : old.at(1).at("Components"))
		{
			if (component.at("Type") != COLLIDERS) continue;
			Check(component.at("Entries").at(0).contains("friction"), "changed settings are saved");
			component.at("Entries").at(0).erase("friction");
		}
		const auto loaded = SceneFormat::Instantiate(old, false);
		auto& restored = loaded->children.at(0)->GetComponent<ComponentColliders>(COLLIDERS)->entries.front();
		Check(restored.friction == 0.6f && restored.bounciness == 0 && !restored.convex, "defaults of older scenes");
		Check(!loaded->children.at(0)->Save().dump().contains("friction"), "older scenes are saved unchanged");
		for (const char* broken : {"mass", "constraints"})
		{
			auto bad = rows;
			for (auto& component : bad.at(1).at("Components"))
			{
				if (component.at("Type") == RIGIDBODY) component.at("Rigidbody")[broken] = -1;
			}
			bool rejected = false;
			try
			{
				SceneFormat::Validate({{"GameObjects", bad}}, false);
			}
			catch (const std::exception&)
			{
				rejected = true;
			}
			Check(rejected, std::string("invalid ") + broken + " is rejected");
		}
	}

	// The same scene must always produce the same motion on one machine.
	void TestRepeatability()
	{
		auto simulate = []
		{
			TestScene scene;
			scene.AddBox("Ground", {0, -0.5f, 0}, {50, 1, 50}, false);
			std::vector<GameObject*> boxes;
			for (int i = 0; i < 60; ++i)
			{
				boxes.push_back(scene.AddBox("Box", {(i % 5) * 0.7f, 1.f + i * 0.6f, (i % 3) * 0.6f}, {1, 1, 1}, true));
			}
			scene.Step(120);
			std::vector<float3> result;
			for (auto* box : boxes)
			{
				result.push_back(TestScene::Position(box));
			}
			return result;
		};
		const auto first = simulate(), second = simulate();
		for (size_t i = 0; i < first.size(); ++i)
		{
			Check(first[i].x == second[i].x && first[i].y == second[i].y && first[i].z == second[i].z, "two runs match");
		}
	}
}

void PhysicsTest()
{
	const std::pair<const char*, void (*)()> tests[] = {
		{"free fall, gravity and locked axes", TestFalling},
		{"stacks settle, sleep and wake", TestStack},
		{"continuous collision", TestContinuous},
		{"friction and bounciness", TestMaterials},
		{"collision and trigger events", TestContacts},
		{"layer collisions", TestLayers},
		{"compound, child and kinematic bodies", TestHierarchy},
		{"scaled colliders", TestScale},
		{"world time, fast-forward, stalls and pause", TestWorldTime},
		{"interpolation and teleports", TestInterpolation},
		{"mesh colliders", TestMeshes},
		{"joints, motors, limits and breaking", TestJoints},
		{"character controller", TestCharacter},
		{"shape queries", TestQueries},
		{"physics components in scenes", TestSerialization},
		{"repeatable simulation", TestRepeatability}};
	std::string failures;
	for (auto& [name, test] : tests)
	{
		try
		{
			test();
			printf("PASS %s\n", name);
		}
		catch (const std::exception& error)
		{
			printf("FAIL %s: %s\n", name, error.what());
			failures += std::string(name) + ". ";
		}
	}
	if (!failures.empty()) throw std::runtime_error("Physics tests failed: " + failures);
}
