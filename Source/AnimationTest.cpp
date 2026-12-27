#define NOMINMAX
#include "Animation.h"
#include "GameBuilder.h"
#include "ComponentDirector.h"
#include <algorithm>
#include <execution>
#include <windows.h>
#include "AnimationImport.h"
#include "SkinningGPU.h"
#include "ComponentAnimator.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ComponentScript.h"
#include "Application.h"
#include "ComponentColliders.h"
#include "ComponentRigidbody.h"
#include "ComponentUI.h"
#include "Physics.h"
#include "AnimationValidation.h"
#include "EmberPlayChecks.h"
#include "LSUUID.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ResourceModel.h"
#include "MeshImporter.h"
#include "ModuleEditor.h"
#include "ModuleCamera3D.h"
#include "Window.h"
#include "ScriptRuntime.h"
#include "GameTime.h"
#include "Renderer.h"
#include "RenderTarget.h"
#include "SceneFormat.h"
#include "FrameBuffer.h"
#include "ModuleScene.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "Primitives.h"
#include "Authoring.h"
#include "Tools/AssimpUtilities.h"
#include <assimp/scene.h>
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace
{
	void CheckAnimation(bool ok, const char* message)
	{
		if (!ok) throw std::runtime_error(message);
	}

	void TestAnimationAssets(ComponentAnimator& original, const std::string& model)
	{
		using Animation::Json;
		GameObject node("Standalone animation");
		auto* player = static_cast<ComponentAnimator*>(node.CreateComponent(ANIMATOR));
		auto roundTrip = [&](const char* type)
		{
			auto asset = original.ExportAsset(type);
			auto path = std::string("Assets/Shared") + type;
			GameFiles::Write(path, asset.dump());
			player->ApplyAsset(type, Json::parse(GameFiles::Read(path)));
		};
		roundTrip(".skeleton");
		CheckAnimation(player->rig && player->rig->clips.empty(), "Standalone skeleton did not load");
		roundTrip(".animation");
		CheckAnimation(player->rig->clips.size() == 1 && player->current == "Run", "Saved clip was not independent");
		player->Seek(original.time);
		int spark = player->rig->Index("Cinder");
		CheckAnimation(player->LocalPose(spark).position.Distance(original.LocalPose(spark).position) < .0001f, "Authored take changed");
		auto saved = original.settings;
		auto blank = original.ExportAsset(".animation");
		auto blankRig = Animation::Rig::Read(blank.at("take"));
		blankRig.clips.clear();
		blankRig.clips.push_back({"Cues", 1.f});
		blank["take"] = blankRig.Write();
		blank["events"] = {{{"clip", "Cues"}, {"time", .1f}, {"name", "Cue"}}};
		player->ApplyAsset(".animation", blank);
		player->Advance(.2f);
		CheckAnimation(player->events.size() == 1 && player->events.front().at("name") == "Cue", "Marker-only asset lost");
		original.settings["layers"] = {{{"clip", "Run"}, {"mask", {{"Upper", .6f}}}}};
		original.settings["sources"] = {{{"model", model}, {"prefix", "Extra_"}, {"map", {{"Cinder", "Cinder"}}}}};
		original.settings["motion"] = {{{"clip", "Run"}, {"x", 1}}};
		player->settings["layers"] = {{{"clip", "Run"}}};
		roundTrip(".bonemask");
		roundTrip(".retarget");
		roundTrip(".motion");
		CheckAnimation(player->settings.at("layers") == original.settings.at("layers") && player->rig->Find("Extra_Walk") &&
			player->settings.at("motion") == original.settings.at("motion"), "Layer or profile was lost");
		original.settings = saved;
		Animation::ValidateSettings(player->settings, false);
		auto copy = SceneFormat::Instantiate(Scripts::Snapshot(&node), true);
		auto* restored = copy->GetComponent<ComponentAnimator>(ANIMATOR);
		restored->Resolve();
		CheckAnimation(restored->rig && restored->rig->Find("Run") && restored->rig->Find("Extra_Idle"), "Asset reload failed");
		std::puts("Animation skeleton, standalone take, mask, profile and motion asset round trips passed");
	}

	void TestMachines(ComponentAnimator& animator)
	{
		using Animation::Json;
		auto saved = animator.settings;
		auto& settings = animator.settings;
		settings["types"] = {{"Move", "Boolean"}, {"Exit", "Trigger"}, {"Count", "Integer"}};
		settings["states"] = {{{"clip", "Walk"}, {"group", "Move/Slow"}}, {{"clip", "Idle"}}};
		settings["machines"] = {{"Move", {{"entry", "@Move/Slow"}, {"leave", "Idle"}}},
			{"Move/Slow", {{"entry", "Walk"}, {"leave", "@exit"}}}};
		settings["transitions"] = {{{"from", "Idle"}, {"to", "@Move"}, {"parameter", "Move"}, {"op", ">"}, {"fade", .2f}},
			{{"from", "Move/*"}, {"to", "@exit"}, {"parameter", "Exit"}, {"op", "trigger"}}};
		Animation::ValidateSettings(settings, false);
		animator.Play("Idle", 0, true);
		animator.SetParameter("Move", 2);
		animator.SetParameter("Count", 3.6f);
		animator.Advance(.05f);
		CheckAnimation(animator.current == "Walk" && animator.parameters.at("Move") == 1 &&
			animator.parameters.at("Count") == 4, "Nested entry or typed parameters failed");
		animator.SetParameter("Exit", 1);
		animator.Advance(.05f);
		CheckAnimation(animator.current == "Idle" && animator.parameters.at("Exit") == 0, "Nested exit failed");
		animator.settings = saved;
		animator.Reset();
		animator.Play("Run", 0, true);
		settings["lodBones"] = Json::array({"Upper"});
		animator.UpdateDetail(true);
		CheckAnimation(animator.sampledBones + 1 < animator.rig->bones.size(), "Bone LOD did not mask descendants");
		animator.Advance(.4f, true);
		CheckAnimation(animator.events.size() == 2, "Deferred pose skipped events");
		animator.UpdateDetail(false);
		CheckAnimation(animator.sampledBones == animator.rig->bones.size(), "Bone LOD failed to recover");
		animator.settings = saved;
		animator.Reset();
		std::puts("Animation nested entry, exit, typed parameters and bone LOD events passed");
	}

	void TestGrounding()
	{
		GameObject scene("Slope test");
		auto* floor = new GameObject("Slope");
		scene.AddChildren(floor);
		auto* ground = floor->GetComponent<ComponentTransform>(TRANSFORM);
		ground->position.y = -.5f;
		ground->rotation.z = 20;
		ComponentColliders::Add(floor, "BoxCollider").size = {8, 1, 8};
		auto* actor = new GameObject("Foot placement");
		scene.AddChildren(actor);
		auto* transform = actor->GetComponent<ComponentTransform>(TRANSFORM);
		auto* animator = static_cast<ComponentAnimator*>(actor->CreateComponent(ANIMATOR));
		auto rig = std::make_shared<Animation::Rig>();
		rig->bones = {{"Hips", -1}, {"Knee", 0}, {"Sole", 1}, {"Aim", -1}};
		rig->bones[1].rest.position = -float3::unitY;
		rig->bones[2].rest.position = -float3::unitY;
		animator->rig = rig;
		animator->settings["feet"] = {{{"bone", "Sole"}, {"pole", {0, 0, 1}}, {"offset", .04f}}};
		animator->settings["constraints"] = {{{"kind", "Aim"}, {"bone", "Aim"}, {"target", {1, 0, 0}}, {"weight", .5f}}};
		float height = .5f / cosf(20 * DEGTORAD) - .5f + .04f;
		auto normal = ground->GetRotationAsQuat() * float3::unitY;
		for (float y : {1.9f, 2.2f})
		{
			transform->position.y = y;
			animator->Seek(0);
			auto aim = animator->matrices[3].TransformDir(float3::unitZ);
			animator->Ground(&scene);
			auto& foot = animator->matrices[2];
			CheckAnimation(fabsf(y + foot.TranslatePart().y - height) < .003f, "Foot contact height or pelvis compensation failed");
			CheckAnimation(foot.TransformDir(float3::unitY).Dot(normal) > .999f, "Foot slope alignment failed");
			CheckAnimation(animator->matrices[3].TransformDir(float3::unitZ).Distance(aim) < .001f, "Ground applied aim twice");
		}
		Physics::Clear();
		std::puts("Animation ground contact, sole alignment, pelvis adjustment and weighted aim passed");
	}

	std::shared_ptr<Animation::Rig> LineRig(float seconds)
	{
		auto rig = std::make_shared<Animation::Rig>();
		rig->bones = {{"Root", -1}, {"Hand", 0}};
		Animation::Track track;
		track.positions = {{0, float3::zero}, {seconds, float3::unitX * seconds}};
		rig->clips.push_back({"Line", seconds, {track}});
		return rig;
	}

	ComponentAnimator* TestAnimator(GameObject& node, std::shared_ptr<Animation::Rig> rig)
	{
		auto* animator = static_cast<ComponentAnimator*>(node.CreateComponent(ANIMATOR));
		animator->rig = std::move(rig);
		animator->current = animator->rig->clips.empty() ? "" : animator->rig->clips.front().name;
		animator->playing = true;
		return animator;
	}

	void TestTurningMotion()
	{
		GameObject node("Turning character");
		auto rig = std::make_shared<Animation::Rig>();
		rig->bones = {{"Root", -1}};
		Animation::Track track;
		for (int i = 0; i <= 64; ++i)
		{
			float time = i / 64.f, angle = time * 90 * DEGTORAD;
			track.positions.push_back({time, float3(1 - cosf(angle), 0, sinf(angle))});
			track.rotations.push_back({time, Quat::RotateY(angle)});
		}
		rig->clips.push_back({"Arc", 1, {track}});
		auto* animator = TestAnimator(node, rig);
		animator->settings["rootMotion"] = "Apply";
		animator->loop = false;
		animator->Seek(0);
		for (int i = 0; i < 64; ++i)
		{
			animator->Advance(1 / 64.f);
			animator->ApplyMotion(&node, 1 / 64.f);
		}
		auto* transform = node.GetComponent<ComponentTransform>(TRANSFORM);
		CheckAnimation(transform->position.Distance(float3(1, 0, 1)) < .01f, "Turning root motion left the authored path");
		CheckAnimation((transform->GetRotationAsQuat() * float3::unitZ).Distance(float3::unitX) < .01f, "Turning root motion lost its heading");
		std::puts("Animation root motion follows a curved path");
	}

	void TestClocks()
	{
		GameObject node("Clocks");
		auto rig = LineRig(1);
		Animation::Track wave;
		wave.bone = 1;
		wave.positions = {{0, float3::zero}, {2, float3::unitY * 2}};
		rig->clips.push_back({"Wave", 2, {wave}});
		auto* animator = TestAnimator(node, rig);
		animator->settings["layers"] = {{{"clip", "Wave"}, {"mask", {{"Hand", 1.f}}}}};
		animator->Seek(0);
		for (int i = 0; i < 6; ++i) animator->Advance(.25f);
		CheckAnimation(fabsf(animator->LocalPose(1).position.y - 1.5f) < .001f, "Layer restarted with the base clip");
		animator->settings["layers"] = Animation::Json::array();
		animator->settings["states"] = {{{"clip", "Line"}, {"points", {{{"clip", "Line"}}}}}};
		animator->loop = false;
		animator->Seek(1);
		CheckAnimation(fabsf(animator->LocalPose(0).position.x - 1) < .001f, "Blend tree jumped to its first frame at the end");
		std::puts("Animation layer clock and final blend tree frame passed");
	}

	void TestLiftedFoot()
	{
		GameObject scene("Flat floor");
		auto* floor = new GameObject("Floor");
		scene.AddChildren(floor);
		floor->GetComponent<ComponentTransform>(TRANSFORM)->position.y = -.5f;
		ComponentColliders::Add(floor, "BoxCollider").size = {8, 1, 8};
		auto* actor = new GameObject("Walker");
		scene.AddChildren(actor);
		auto rig = std::make_shared<Animation::Rig>();
		rig->bones = {{"Hips", -1}, {"Knee", 0}, {"Sole", 1}};
		rig->bones[0].rest.position = float3::unitY;
		rig->bones[1].rest.position = float3(0, -.4f, .05f);
		rig->bones[2].rest.position = float3(0, -.4f, -.05f);
		auto* animator = TestAnimator(*actor, rig);
		animator->settings["feet"] = {{{"bone", "Sole"}, {"pole", {0, 0, 1}}}};
		animator->Seek(0);
		animator->Ground(&scene);
		CheckAnimation(fabsf(animator->matrices[2].TranslatePart().y - .2f) < .002f &&
			fabsf(animator->matrices[0].TranslatePart().y - 1) < .002f, "A lifted foot was pulled to the floor");
		actor->CreateComponent(CHARACTER_CONTROLLER);
		actor->GetComponent<ComponentTransform>(TRANSFORM)->position.y = .1f;
		animator->Seek(0);
		animator->Ground(&scene);
		CheckAnimation(fabsf(animator->matrices[0].TranslatePart().y - 1) < .002f, "A jumping character was pulled to the floor");
		Physics::Clear();
		std::puts("Animation lifted and airborne feet passed");
	}

	void TestRagdollImpact()
	{
		GameObject node("Ragdoll");
		auto* animator = TestAnimator(node, LineRig(1));
		auto* body = new GameObject("Bone Hand");
		node.AddChildren(body);
		body->CreateComponent(RIGIDBODY);
		animator->settings["bodies"] = {{"Bone Hand", "Hand"}};
		animator->Seek(0);
		animator->physicsWeight = 1;
		animator->ApplyImpact("Hand", float3::unitY, .1f);
		animator->PhysicalPose(.2f);
		CheckAnimation(animator->physicsWeight == 1, "An impact made a full ragdoll stand up");
		Physics::Clear();
		std::puts("Animation impact on a full ragdoll passed");
	}

	void TestSubtitles()
	{
		GameObject scene("Subtitles");
		auto* label = new GameObject("Label");
		scene.AddChildren(label);
		auto& content = static_cast<ComponentUI*>(label->CreateComponent(UI_TEXT))->properties["content"];
		content = "Authored";
		ComponentDirector director(&scene, "test");
		// The later line comes first in the list.
		director.settings["tracks"] = {
			{{"kind", "Subtitle"}, {"target", label->uuid}, {"text", "Second"}, {"start", 2}, {"end", 5}},
			{{"kind", "Subtitle"}, {"target", label->uuid}, {"text", "First"}, {"start", 1}, {"end", 2}}};
		director.Sample(&scene, 0, .5f, nullptr);
		CheckAnimation(content == "Authored", "Subtitle changed the text before its start");
		director.Sample(&scene, .9f, 1.1f, nullptr);
		CheckAnimation(content == "First", "First subtitle missing");
		director.Sample(&scene, 1.9f, 2.1f, nullptr);
		CheckAnimation(content == "Second", "Second subtitle missing");
		director.Sample(&scene, 4.9f, 5, nullptr);
		CheckAnimation(content == "", "Subtitle stayed after the sequence ended");
		director.Sample(&scene, 1.5f, 1.5f, nullptr);
		director.Sample(&scene, .5f, .5f, nullptr);
		CheckAnimation(content == "", "Subtitle stayed after a seek");
		std::puts("Timeline subtitle ranges passed");
	}

	void TestMissingData(ModuleAudio& audio)
	{
		GameObject scene("Missing data");
		auto* node = new GameObject("Animator");
		scene.AddChildren(node);
		auto* animator = static_cast<ComponentAnimator*>(node->CreateComponent(ANIMATOR));
		auto take = LineRig(1);
		take->bones.front().name = "Unknown";
		Animation::Rig skeleton;
		skeleton.bones = {{"Spine", -1}};
		animator->settings["skeleton"] = skeleton.Write();
		animator->settings["takes"] = {{"Line", take->Write()}};
		animator->Resolve();
		CheckAnimation(!animator->rig, "Mismatched take produced a rig");
		auto generation = animator->generation;
		animator->Resolve();
		CheckAnimation(animator->generation == generation, "A broken rig loads again every frame");
		auto* director = static_cast<ComponentDirector*>(node->CreateComponent(DIRECTOR));
		director->events.push_back({{"phase", "time"}, {"prefab", "deleted"}});
		ComponentDirector::Step(&scene, audio);
		CheckAnimation(director->events.empty(), "Event with a deleted prefab stayed queued");
		std::puts("Animation missing bones and deleted event prefab passed");
	}

	void TestAnimationFiles()
	{
		GameFiles::Write("Motion.dae", R"(<?xml version="1.0" encoding="utf-8"?>
<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit meter="1"/><up_axis>Y_UP</up_axis></asset>
<library_animations><animation id="Raise">
<source id="Times"><float_array id="TimesArray" count="2">0 1</float_array>
<technique_common><accessor source="#TimesArray" count="2" stride="1"><param name="TIME" type="float"/></accessor></technique_common></source>
<source id="Values"><float_array id="ValuesArray" count="6">0 0 0 0 1 0</float_array>
<technique_common><accessor source="#ValuesArray" count="2" stride="3"><param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<sampler id="Move"><input semantic="INPUT" source="#Times"/><input semantic="OUTPUT" source="#Values"/></sampler>
<channel source="#Move" target="Bone/location"/></animation></library_animations>
<library_visual_scenes><visual_scene id="Scene"><node id="Bone" name="Bone" type="JOINT"><translate sid="location">0 0 0</translate></node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#Scene"/></scene></COLLADA>)");
		auto file = AssimpUtilities::Import("Motion.dae");
		auto rig = Animation::ImportRig(*file);
		CheckAnimation(rig.skins.empty() && rig.clips.size() == 1, "DAE take missing");
		std::vector<Animation::Pose> pose;
		rig.Sample(rig.clips.front(), .5f, pose);
		CheckAnimation(fabsf(pose.at(rig.Index("Bone")).position.y - .5f) < .001f, "DAE pose failed");
		std::puts("Animation-only DAE passed");
		wchar_t path[1024]{};
		auto length = GetEnvironmentVariableW(L"LIGHTSTEAM_ANIMATION_FBX", path, 1024);
		if (!length || length >= 1024) return;
		file = AssimpUtilities::Import(std::filesystem::path(path).string());
		rig = Animation::ImportRig(*file);
		CheckAnimation(rig.skins.empty() && rig.clips.size() == 1 && rig.Index("Foot.L") >= 0 &&
			fabsf(rig.clips.front().length - 2.f / 3) < .001f, "FBX take missing");
		std::puts("Animation-only Blender FBX passed");
	}

	void TestGltfChannels()
	{
		float buffer[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, .5f, 0, 0, 0, 0, 0, 0, 1};
		GameFiles::Write("Channel.bin", std::string(reinterpret_cast<const char*>(buffer), sizeof buffer));
		auto data = Animation::Json::parse(R"({
			"asset":{"version":"2.0"},
			"buffers":[{"uri":"Channel.bin","byteLength":80}],
			"bufferViews":[{"buffer":0,"byteLength":80}],
			"accessors":[
				{"bufferView":0,"componentType":5126,"type":"VEC3","count":3},
				{"bufferView":0,"byteOffset":36,"componentType":5126,"type":"VEC3","count":3},
				{"bufferView":0,"byteOffset":72,"componentType":5126,"type":"SCALAR","count":2},
				{"bufferView":0,"byteOffset":36,"componentType":5126,"type":"VEC3","count":2}
			],
			"nodes":[{"mesh":0,"name":"Face"}],
			"meshes":[{"extras":{"targetNames":["Smile"]},"primitives":[{"attributes":{"POSITION":0},"targets":[{"POSITION":1}]}]}],
			"animations":[{"name":"Greeting","samplers":[{"input":2,"output":3},{"input":2,"output":2}],
				"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}},
				{"sampler":1,"target":{"node":0,"path":"weights"}}]}]
		})");
		GameFiles::Write("Channel.gltf", data.dump());
		auto model = Animation::ReadGltf("Channel.gltf");
		auto& clip = model.rig.clips.at(0);
		auto& deltas = model.rig.skins.at(0).shapes.at("Smile");
		if (clip.tracks.size() != 1 || deltas.size() != 1 || deltas.front().vertex != 1 ||
			Animation::SampleCurve(clip.shapes.at("Smile"), .5f) != .5f) throw std::runtime_error("Morph channel lost");
		data.at("nodes").at(0).erase("mesh");
		data.erase("meshes");
		data.at("animations").at(0).at("channels").erase(1);
		GameFiles::Write("Motion.gltf", data.dump());
		auto motion = Animation::ReadGltf("Motion.gltf");
		if (!motion.parts.empty() || !motion.rig.Find("Greeting")) throw std::runtime_error("Missing animation-only take");
		std::puts("Animation multi-file glTF morphs and animation-only import passed");
	}

	void TestGltfExports()
	{
		auto data = Animation::Json::parse(GameFiles::Read("Channel.gltf"));
		std::filesystem::copy_file("Channel.bin", "My Channel.bin");
		data["buffers"][0]["uri"] = "My%20Channel.bin";
		// Exporters give the face, teeth and brows a channel each for the same expression.
		data["nodes"].push_back({{"mesh", 0}, {"name", "Teeth"}});
		auto& channels = data["animations"][0]["channels"];
		channels.push_back({{"sampler", 1}, {"target", {{"node", 1}, {"path", "weights"}}}});
		channels.push_back({{"sampler", 0}, {"target", {{"path", "pointer"}}}});
		GameFiles::Write("Shared.gltf", data.dump());
		auto rig = Animation::Rig::Read(Animation::ReadGltf("Shared.gltf").rig.Write());
		CheckAnimation(rig.skins.size() == 2 && rig.clips.at(0).shapes.at("Smile").size() == 2, "Shared expression was imported twice");
		data["extensionsRequired"] = {"KHR_draco_mesh_compression"};
		GameFiles::Write("Compressed.gltf", data.dump());
		bool rejected = false;
		try
		{
			Animation::ReadGltf("Compressed.gltf");
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		CheckAnimation(rejected, "Compressed glTF imported as an empty mesh");
		std::puts("Animation glTF shared expressions, escaped paths and compression check passed");
	}

	void Benchmark(const Animation::Rig& rig)
	{
		auto& clip = *rig.Find("Run");
		struct Instance
		{
			float time = 0;
			std::vector<Animation::Pose> pose;
			std::vector<float4x4> matrices;
		};
		for (int count : {1, 10, 100, 500, 1000})
		{
			std::vector<Instance> instances(count);
			for (int i = 0; i < count; ++i) instances[i].time = clip.length * i / count;
			std::vector<double> elapsed;
			auto evaluate = [&](Instance& item)
			{
				item.time = Animation::Wrap(item.time + 1.f / 60, clip.length);
				rig.Sample(clip, item.time, item.pose);
				rig.Matrices(item.pose, item.matrices);
			};
			for (int frame = 0; frame < 135; ++frame)
			{
				auto start = std::chrono::steady_clock::now();
				if (count < 16) std::for_each(instances.begin(), instances.end(), evaluate);
				else std::for_each(std::execution::par, instances.begin(), instances.end(), evaluate);
				auto duration = std::chrono::steady_clock::now() - start;
				if (frame >= 15) elapsed.push_back(std::chrono::duration<double, std::milli>(duration).count());
			}
			std::ranges::sort(elapsed);
			std::printf("Animation benchmark %4d CPU sample + hierarchy median %.4f ms p95 %.4f ms\n", count, elapsed[60], elapsed[113]);
		}
	}
}

int AnimationTest(bool benchmark)
{
	using namespace Animation;
	try
	{
		auto require = [](bool condition)
		{
			if (!condition) throw std::runtime_error("Animation sample mismatch");
		};
		Rig rig;
		rig.bones.push_back({"Root", -1});
		rig.bones.push_back({"Tip", 0});
		rig.bones.back().rest.position = float3::unitY;
		Clip clip;
		clip.name = "Move";
		clip.length = 1;
		Track track;
		track.bone = 0;
		track.positions = {{0, float3::zero}, {1, float3::unitX}};
		track.scales = {{0, float3::one}, {1, float3(1, 3, 1)}};
		clip.tracks.push_back(track);
		rig.clips.push_back(clip);
		auto copy = Rig::Read(rig.Write());
		std::vector<Pose> sampled;
		std::vector<float4x4> world;
		copy.Sample(copy.clips.front(), .5f, sampled);
		copy.Matrices(sampled, world);
		require(world[1].TranslatePart().Distance(float3(.5f, 2, 0)) < .0001f);
		require(copy.bones[0].rest.position.LengthSq() == 0);
		require(fabsf(Wrap(-.2f, 1) - .8f) < .0001f);
		require(Wrap(1, 1) == 0);
		auto& keys = rig.clips.front().tracks.front().positions;
		auto compressed = rig;
		auto& samples = compressed.clips.front().tracks.front().positions;
		samples.insert(samples.begin() + 1, Key<float3>{.5f, float3::unitX * .5f});
		require(compressed.Compress() == 1 && samples.size() == 2);
		keys.front().mode = Key<float3>::Mode::Step;
		copy = Rig::Read(rig.Write());
		copy.Sample(copy.clips.front(), .75f, sampled);
		require(sampled[0].position.Equals(float3::zero));
		keys.front().mode = Key<float3>::Mode::Curve;
		copy = Rig::Read(rig.Write());
		copy.Sample(copy.clips.front(), .25f, sampled);
		require(fabsf(sampled[0].position.x - .15625f) < .00001f);
		auto source = GameFiles::Binaries() / "Resources/Ember";
		auto gltf = ReadGltf((source / "Ember.glb").string());
		require(gltf.parts.size() == 6 && gltf.rig.clips.size() == 12 && gltf.images.size() == 1);
		auto fbx = AssimpUtilities::Import((source / "Ember.fbx").string());
		auto imported = Rig::Read(ImportRig(*fbx).Write());
		require(imported.clips.size() == 12);
		for (auto& take : imported.clips)
		{
			auto other = gltf.rig.Find(take.name);
			std::printf("%s %.4f seconds (GLB %.4f)\n", take.name.c_str(), take.length, other ? other->length : -1.f);
			require(other && fabsf(take.length - other->length) < .001f);
			for (float t : {0.f, .25f, .5f, 1.f})
			{
				imported.Sample(take, take.length * t, sampled);
				imported.Matrices(sampled, world);
				for (auto& m : world) require(m.IsFinite());
			}
		}
		if (benchmark) Benchmark(imported);
		std::puts("Animation tests passed");
		return 0;
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "%s\n", error.what());
		return 1;
	}
}

void TestAnimatedCharacter(Application& app, int frame)
{
	auto* root = SceneProperties::Instance()->root;
	auto& scripts = Authoring::GetProject();
	if (frame == 3)
	{
		TestGrounding();
		TestAnimationFiles();
		TestGltfChannels();
		TestGltfExports();
		TestTurningMotion();
		TestClocks();
		TestLiftedFoot();
		TestRagdollImpact();
		TestSubtitles();
		TestMissingData(*app.audio);
		GameFiles::Write("Assets/AnimationProbe.cs", R"(using Lightsteam;
public sealed class AnimationProbe : Behaviour
{
	public override void OnAnimationEvent(AnimationEvent marker)
	{
		if (marker.Name != "Footstep" || marker.Phase != "time") return;
		var animator = gameObject.GetComponent<Animator>();
		animator.SetInteger("Steps", animator.GetInteger("Steps") + 1);
	}
})");
		auto source = GameFiles::Binaries() / "Resources/Ember/Ember.glb";
		std::filesystem::copy_file(source, "Assets/Test.glb");
		app.resources->RefreshPackage(FileSystemProperties::Instance()->rootFolder);
		ResourceModel* imported = nullptr;
		for (auto& [id, resource] : ResourceProperties::Instance()->resources)
		{
			if (resource->GetAssetsFile() == "Assets/Test.glb" && resource->GetType() == RESOURCE_TYPE::MODEL)
				imported = static_cast<ResourceModel*>(resource);
		}
		if (!imported || !std::filesystem::exists("Assets/Test_Albedo_0.png")) throw std::runtime_error("GLB material import failed");
		Animation::ReimportClips(*imported);
		auto copy = std::unique_ptr<GameObject>(MeshImporter::ImportFromProject(imported));
		auto* glb = copy ? copy->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
		if (!glb) throw std::runtime_error("GLB character missing");
		glb->Play("Run", 0, true, .12f);
		if (!glb->rig || glb->rig->clips.size() != 12) throw std::runtime_error("GLB reimport lost clips");
		for (auto* mesh : copy->GetComponentsInChildrens<ComponentMeshRenderer>(MESH_RENDERER))
		{
			if (!mesh->VisualMesh() || !mesh->GetSharedMaterial()) throw std::runtime_error("GLB material or skin missing");
		}
		glb->ConfigureBodies(true);
		auto bodies = copy->GetComponentsInChildrens<ComponentRigidbody>(RIGIDBODY);
		if (bodies.empty()) throw std::runtime_error("No ragdoll bodies generated");
		glb->Command("ragdoll", {{"weight", .75f}, {"drive", 10}});
		glb->PhysicalPose(1.f / 60);
		for (auto* body : bodies) if (body->settings.isKinematic) throw std::runtime_error("Body did not release");
		Physics::Simulate(copy.get(), false);
		Physics::Clear();
		glb->Command("recover", .2f);
		glb->PhysicalPose(.21f);
		for (auto* body : bodies) if (!body->settings.isKinematic) throw std::runtime_error("Body did not recover");
		glb->ApplyImpact("Cinder", float3::unitX, .2f);
		glb->PhysicalPose(.1f);
		CheckAnimation(fabsf(glb->bodyWeights.at("Cinder") - .5f) < .001f, "Impact did not fade");
		Physics::Simulate(copy.get(), false);
		Physics::Clear();
		glb->PhysicalPose(.11f);
		CheckAnimation(glb->bodyWeights.empty(), "Impact did not recover");
		std::puts("Animation GLB import, material, clip reimport, Jolt ragdoll and impact passed");
		auto* platform = new GameObject("Controller test surface");
		root->AddChildren(platform);
		platform->GetComponent<ComponentTransform>(TRANSFORM)->position = {0, -1, -3};
		ComponentColliders::Add(platform, "BoxCollider").size = {20, 1, 20};
		auto count = root->children.size();
		auto* first = Primitives::PlaceEmber(*app.resources, root);
		auto* second = Primitives::PlaceEmber(*app.resources, root);
		if (!first || !second || root->children.size() != count + 2)
			throw std::runtime_error("Character placement failed");
		auto* a = first->GetComponent<ComponentAnimator>(ANIMATOR);
		auto* b = second->GetComponent<ComponentAnimator>(ANIMATOR);
		if (!a || !b || !first->GetComponent(CHARACTER_CONTROLLER) || !first->GetComponent(SCRIPT))
			throw std::runtime_error("Incomplete character");
		auto* probe = second->GetComponent<ComponentScript>(SCRIPT);
		probe->entries.push_back({LS_UUID::Generate(), scripts.Buffers().at("Assets/AnimationProbe.cs").id, "AnimationProbe"});
		a->Play("Run", 0, true, .12f);
		a->Advance(.28f);
		if (a->events.size() != 1 || a->events.front().at("name") != "Footstep")
			throw std::runtime_error("Run event failed");
		a->Seek(.12f);
		b->Play("Idle", 0, true, .6f);
		if (!a->rig || a->rig != b->rig || a->rig->clips.size() != 12 || a->current == b->current)
			throw std::runtime_error("Shared rig or independent pose failed");
		AABB bounds;
		bounds.SetNegativeInfinity();
		for (auto* mesh : first->GetComponentsInChildrens<ComponentMeshRenderer>(MESH_RENDERER))
		{
			auto visible = mesh->VisualMesh();
			if (!visible || !mesh->GetSharedMaterial()) throw std::runtime_error("Missing Ember geometry or material");
			bounds.Enclose(visible->localAABB);
		}
		auto size = bounds.Size();
		auto original = a->rig;
		for (size_t i = 0; i < original->bones.size(); ++i)
		{
			if (original->Index(original->bones[i].name) != int(i)) throw std::runtime_error("Ambiguous rig node");
		}
		auto bone = std::string("Cinder");
		int spark = original->Index(bone);
		if (spark < 0 || original->bones[spark].parent != original->Index("Upper")) throw std::runtime_error("Spark bound to mesh node");
		auto position = a->LocalPose(spark);
		position.position.x += .05f;
		auto baseline = a->settings;
		a->KeyPose(bone, position);
		if (a->LocalPose(spark).position.Distance(position.position) > .0001f)
			throw std::runtime_error("Keyframe edit failed");
		if (a->settings.at("clip") != baseline.at("clip")) throw std::runtime_error("Keying changed the entry clip");
		Animation::ValidateSettings(a->settings, false);
		TestAnimationAssets(*a, imported->GetUUID());
		auto malformed = a->settings;
		malformed["edits"]["Run"]["bones"][bone][0]["position"] = {1, 2};
		bool rejected = false;
		try
		{
			Animation::ValidateSettings(malformed, false);
		}
		catch (const std::invalid_argument&)
		{
			rejected = true;
		}
		if (!rejected) throw std::runtime_error("Incomplete bone key accepted");
		a->settings = baseline;
		a->Reset();
		TestMachines(*a);
		a->settings["sources"] = {{{"model", imported->GetUUID()}, {"prefix", "GLB_"}}};
		a->Resolve();
		if (!a->rig->Find("GLB_Run")) throw std::runtime_error("Retargeting failed");
		a->settings = baseline;
		a->Reset();
		a->Play("Run", 0, true, .12f);
		auto saved = a->settings;
		auto test = std::make_shared<Animation::Rig>();
		test->bones.push_back({"Root", -1});
		test->bones.push_back({"Knee", 0});
		test->bones.back().rest.position = float3::unitY;
		test->bones.push_back({"Tip", 1});
		test->bones.back().rest.position = float3::unitY;
		Animation::Track motion;
		motion.positions = {{0, float3::zero}, {1, float3::unitX}};
		test->clips.push_back({"Stride", 1, {motion}});
		a->rig = test;
		a->settings["rootMotion"] = "Apply";
		a->settings["constraints"] = {{{"kind", "TwoBone"}, {"bone", "Tip"}, {"target", {1, 1, 0}}, {"pole", {0, 1, 0}}}};
		a->Play("Stride", 0, true, .75f);
		if (a->matrices.back().TranslatePart().Distance(float3(1, 1, 0)) > .002f)
			throw std::runtime_error("Two bone IK failed");
		auto* tr = first->GetComponent<ComponentTransform>(TRANSFORM);
		auto* motor = first->GetComponent(CHARACTER_CONTROLLER);
		motor->active = false;
		a->Advance(.5f);
		a->ApplyMotion(root, .5f);
		if (fabsf(tr->position.x - .5f) > .001f || fabsf(a->time - .25f) > .001f)
			throw std::runtime_error("Looped root motion failed");
		a->settings["constraints"][0]["targetNode"] = second->uuid;
		auto* target = second->GetComponent<ComponentTransform>(TRANSFORM);
		for (float x : {1.f, -1.f})
		{
			target->position = tr->position + float3(x, 1, 0);
			a->TrackTargets(root);
			a->Evaluate();
			CheckAnimation(a->matrices.back().TranslatePart().Distance(float3(x, 1, 0)) < .002f, "IK did not follow its target");
		}
		a->settings["constraints"] = Animation::Json::array();
		test->bones.push_back({"Finger", 2});
		test->bones.back().rest.position = float3::unitY;
		a->settings["constraints"] = {{{"kind", "FABRIK"}, {"length", 3}, {"bone", "Finger"}, {"target", {1, 2, 0}}}};
		a->Seek(.25f);
		CheckAnimation(a->matrices.back().TranslatePart().Distance(float3(1, 2, 0)) < .002f, "Three-link FABRIK failed");
		a->settings["constraints"] = Animation::Json::array();
		test->bones.pop_back();
		test->clips.front().tracks.front().bone = 1;
		test->bones[0].rest.scale = {2, 2, 2};
		a->settings["root"] = "Knee";
		a->Play("Stride", 0, true);
		a->Advance(.25f);
		a->ApplyMotion(root, .25f);
		CheckAnimation(fabsf(tr->position.x - 1.f) < .001f, "Root motion lost parent units");
		test->bones[0].rest.scale = float3::one;
		test->clips.front().tracks.front().bone = 0;
		a->settings["root"] = "Root";
		a->settings["rootMotion"] = "Hybrid";
		a->settings["applyX"] = false;
		a->Advance(.25f);
		a->ApplyMotion(root, .25f);
		CheckAnimation(fabsf(tr->position.x - 1.f) < .001f, "Hybrid motion ignored its axis mask");
		a->Command("warp", {{"target", {2, 0, 0}}, {"seconds", .25f}});
		a->ApplyMotion(root, .25f);
		CheckAnimation(fabsf(tr->position.x - 2.f) < .001f, "Warp failed to reach target");
		a->settings["rootMotion"] = "InPlace";
		a->settings["lockRoot"] = true;
		a->Seek(.5f);
		CheckAnimation(a->LocalPose(0).position.LengthSq() < 1e-6f, "In-place root drifted");
		a->settings["lockRoot"] = false;
		a->settings["events"] = {{{"clip", "Stride"}, {"time", 0}, {"name", "Step"}}};
		a->events.clear();
		a->Seek(.75f);
		a->Advance(.25f);
		CheckAnimation(a->events.size() == 1, "Missing event on exact loop boundary");
		a->Advance(.01f);
		CheckAnimation(a->events.size() == 1, "Duplicate loop event");
		a->events.clear();
		std::puts("Animation live IK, scaled root, hybrid axes, warp, in-place and exact loop passed");
		auto side = test->clips.front();
		side.name = "Side";
		side.tracks.front().positions.back().value = float3::unitZ;
		test->clips.push_back(side);
		a->settings["states"] = {{{"clip", "Stride"}, {"x", "Axis"}, {"points", {
			{{"clip", "Stride"}, {"x", 0}}, {{"clip", "Side"}, {"x", 1}}}}}};
		a->parameters["Axis"] = .5f;
		a->Seek(.5f);
		if (a->LocalPose(0).position.Distance(float3(.25f, 0, .25f)) > .001f)
			throw std::runtime_error("Blend tree midpoint failed");
		auto& tree = a->settings["states"][0];
		tree["y"] = "Height";
		tree["points"].push_back({{"clip", "Side"}, {"x", 0}, {"y", 1}});
		a->parameters["Axis"] = 0.f;
		a->parameters["Height"] = 1.f;
		a->Seek(.5f);
		CheckAnimation(a->LocalPose(0).position.Distance(float3(0, 0, .5f)) < .001f, "2D tree sample failed");
		tree["points"].erase(2);
		tree.erase("y");
		a->parameters["Axis"] = .5f;
		a->settings["layers"] = {{{"clip", "Side"}, {"additive", true}, {"mask", {{"Root", .5f}}}}};
		a->Seek(.5f);
		if (a->LocalPose(0).position.Distance(float3(.25f, 0, .5f)) > .001f)
			throw std::runtime_error("Masked additive layer failed");
		a->settings["layers"] = Animation::Json::array();
		a->settings["states"] = Animation::Json::array();
		a->settings["motion"] = {{{"clip", "Stride"}, {"x", 1}}, {{"clip", "Side"}, {"z", 1}}};
		a->parameters["VelocityZ"] = 1;
		a->Advance(.1f);
		if (a->current != "Side") throw std::runtime_error("Motion selection failed");
		a->Command("pause", true);
		a->Command("shape", {{"name", "Smile"}, {"value", .5f}});
		if (a->Command("morph", "Smile") != .5f) throw std::runtime_error("Paused morph failed");
		std::puts("Animation blend trees, additive masks, motion selection and paused morphs passed");
		motor->active = true;
		a->settings = saved;
		a->Reset();
		a->Play("Run", 0, true, .12f);
		a->settings["transitions"] = {{{"from", "Run"}, {"to", "Walk"}, {"parameter", "Slow"},
			{"op", "trigger"}, {"sync", true}, {"fade", .2f}}};
		a->parameters["Slow"] = 1;
		a->Advance(.02f);
		if (a->current != "Walk" || a->parameters.at("Slow") != 0 || fabsf(a->time - .2f) > .005f)
			throw std::runtime_error("Synchronized transition failed");
		a->settings = saved;
		a->Reset();
		a->Play("Run", 0, true, .12f);
		ComponentDirector timeline(first, "test");
		timeline.settings["tracks"] = {{{"kind", "Position"}, {"keys", {
			{{"time", 0}, {"value", {0, 0, 0}}, {"mode", "Curve"}}, {{"time", 1}, {"value", {2, 0, 0}}}}}}};
		timeline.Sample(root, 0, .25f, nullptr);
		if (fabsf(tr->position.x - .3125f) > .001f) throw std::runtime_error("Timeline curve failed");
		timeline.settings["tracks"][0]["keys"][0]["mode"] = "Step";
		timeline.Sample(root, .9f, 1, nullptr);
		if (fabsf(tr->position.x - 2) > .001f) throw std::runtime_error("Timeline step boundary failed");
		timeline.settings["tracks"] = {{{"kind", "Animation"}, {"clip", "Walk"}, {"fade", .2f}}};
		timeline.Sample(root, 0, .35f, nullptr);
		auto expected = a->PoseAt(.35f);
		for (size_t i = 0; i < expected.size(); ++i)
		{
			if (a->LocalPose(int(i)).position.Distance(expected[i].position) > .0001f)
				throw std::runtime_error("Timeline fade did not finish during scrub");
		}
		a->events.clear();
		a->settings["events"] = {{{"clip", "Walk"}, {"time", .3f}, {"name", "Later"}},
			{{"clip", "Walk"}, {"time", .1f}, {"end", .2f}, {"name", "Window"}}};
		timeline.settings["tracks"][0]["speed"] = 2;
		timeline.Sample(root, -.001f, .18f, app.audio);
		CheckAnimation(a->events.size() == 3 && a->events[0].at("name") == "Window" && a->events[1].at("phase") == "end" &&
			fabsf(a->events[1].at("time").get<float>() - .2f) < .001f && a->events[2].at("name") == "Later", "Timeline marker order failed");
		a->Advance(.1f);
		CheckAnimation(fabsf(a->time - .36f) < .001f, "Director and Animator advanced the same clip twice");
		a->settings = saved;
		a->events.clear();
		a->Play("Run", 0, true, .12f);
		std::puts("Animation events, two bone IK, root motion and timeline curves passed");
		std::printf("Ember bounds %.4f %.4f %.4f\n", size.x, size.y, size.z);
		if (!bounds.IsFinite() || size.y < .6f || size.y > 1.5f) throw std::runtime_error("Incorrect skinning units");
		first->GetComponent<ComponentTransform>(TRANSFORM)->position = {-.45f, -.5f, -3};
		second->GetComponent<ComponentTransform>(TRANSFORM)->position = {.45f, -.5f, -3};
		auto* sequence = static_cast<ComponentDirector*>(second->CreateComponent(DIRECTOR));
		sequence->settings["playOnStart"] = false;
		sequence->settings["tracks"] = {{{"kind", "Animation"}, {"clip", "Walk"}, {"loop", true}, {"keys", Animation::Json::array()}}};
		sequence->time = .3f;
		timeline.settings["tracks"] = {{{"kind", "Sequence"}, {"target", second->uuid}, {"start", .1f}, {"speed", 2.f}}};
		timeline.Sample(root, .3f, .3f, nullptr);
		CheckAnimation(fabsf(sequence->time - .4f) < .001f && fabsf(b->time - .4f) < .001f && b->events.empty(),
			"Nested seek lost its local clock or fired a marker");
		b->Play("Idle", 0, true, .6f);
		sequence->time = .3f;
		if (!app.scene->SaveScene("Assets/Scenes/Animated.sc")) throw std::runtime_error(app.scene->LastError());
		app.editor->PanelByTitle("Animation")->enabled = true;
	}
	if (frame == 4) app.editor->PanelByTitle("Animator")->enabled = true;
	if (frame == 5) app.editor->PanelByTitle("Timeline")->enabled = true;
	if (frame == 7)
	{
		auto* selected = root->children.back();
		auto* animator = selected->GetComponent<ComponentAnimator>(ANIMATOR);
		if (animator->current != "Idle" || CameraProperties::Instance()->gameCameras.size() != 1)
			throw std::runtime_error("Timeline preview leaked into the authored scene");
		wchar_t capture[1024]{};
		auto n = GetEnvironmentVariableW(L"LIGHTSTEAM_ANIMATION_CAPTURE", capture, 1024);
		if (n > 0 && n < 1024)
		{
			auto* renderer = CameraProperties::Instance()->gameView.renderer;
			int width, height;
			auto pixels = Graphics::CaptureCamera(renderer->GetFrameBufffer()->GetTexture(), width, height);
			std::printf("Animation capture %d %d\n", width, height);
			GameFiles::Write(capture, std::string(reinterpret_cast<const char*>(pixels.data()), pixels.size()));
		}
	}
	if (frame == 8)
	{
		auto result = scripts.Verify();
		if (!result.ok || !scripts.Types().contains("Lightsteam.Characters.EmberController"))
			throw std::runtime_error("Controller compile failed " + result.data.dump() + scripts.Status().dump());
		if (!app.scene->LoadScene("Assets/Scenes/Animated.sc")) throw std::runtime_error(app.scene->LastError());
		app.scene->Play({"Assets/Scenes/Animated.sc"}, scripts.Assembly());
	}
	if (frame == 13)
	{
		auto* character = root->children.back();
		auto* animator = character->GetComponent<ComponentAnimator>(ANIMATOR);
		auto* transform = character->GetComponent<ComponentTransform>(TRANSFORM);
		auto keys = [&](int frames, bool run, bool jump, int direction = 26)
		{
			auto input = Scripts::Json::object();
			if (direction) input["key"][std::to_string(direction)] = 2;
			if (run) input["key"]["225"] = 2;
			if (jump) input["key"]["44"] = 1;
			Scripts::syntheticInput = &input;
			for (int i = 0; i < frames; ++i) app.scene->Step(WorldTime::fixedDeltaTime);
			Scripts::syntheticInput = nullptr;
		};
		keys(45, false, false);
		if (animator->current != "Walk") throw std::runtime_error("Expected Walk, got " + animator->current);
		keys(35, true, false);
		if (animator->current != "Run" || transform->position.z > -3.4f) throw std::runtime_error("Expected Run, got " + animator->current);
		Scripts::Json checks = {{{"node", character->uuid}, {"property", "animationClip"}, {"expected", "Run"}},
			{{"node", character->uuid}, {"property", "animationPlaying"}, {"expected", true}},
			{{"node", character->uuid}, {"property", "animationTime"}, {"min", .01f}},
			{{"node", character->uuid}, {"property", "timelinePlaying"}, {"expected", false}}};
		auto result = Ember::PlayChecks(root, checks).Evaluate(root, Scripts::Json::object());
		if (result.at("status") != "passed") throw std::runtime_error("Ember Play checks failed " + result.dump());
		std::puts("Ember Play checks for Run, its clock and paused timeline passed");
		keys(1, true, true);
		if (animator->current != "Jump_Start") throw std::runtime_error("Expected jump, got " + animator->current);
		keys(16, true, false);
		if (transform->position.y < -.15f || animator->current != "Jump_Air") throw std::runtime_error("Air pose failed " + animator->current);
		keys(18, true, false);
		if (animator->current != "Fall") throw std::runtime_error("Fall failed " + animator->current);
		keys(14, true, false);
		if (animator->current != "Jump_Land") throw std::runtime_error("Landing failed " + animator->current);
		if (animator->parameters["Steps"] < 2) throw std::runtime_error("C# event delivery failed");
		keys(20, false, false, 0);
		CheckAnimation(animator->current == "Idle", "Deceleration did not reach idle");
		keys(1, false, false, 79);
		if (animator->current != "Turn_Right") throw std::runtime_error("Right arrow turn failed " + animator->current);
		keys(25, false, false, 79);
		keys(1, false, false, 82);
		if (animator->current != "Turn_Left") throw std::runtime_error("Up arrow turn failed " + animator->current);
		keys(25, false, false, 82);
		transform->position.y += 3.f;
		keys(50, false, false, 0);
		if (animator->current != "Hard_Landing") throw std::runtime_error("Hard landing failed " + animator->current);
		keys(337, false, false, 0);
		if (animator->current != "Idle_Look") throw std::runtime_error("Idle variation failed " + animator->current);
		std::puts("Controller deceleration, arrow turns, hard landing and idle variation passed");
		if (Scripts::ErrorCount()) throw std::runtime_error("Controller errors " + Scripts::messages.dump());
		std::puts("Animation event delivery to C# passed");
		std::puts("Controller walk, run, jump, air, fall and landing passed");
	}
	if (frame == 17)
	{
		auto* animator = root->children.back()->GetComponent<ComponentAnimator>(ANIMATOR);
		if (!animator || animator->time <= 0 || !animator->rig) throw std::runtime_error("Animator did not advance");
		std::printf("GPU skinning dispatches %llu\n", (unsigned long long)Graphics::SkinDispatches());
		app.scene->Stop();
		auto* restored = SceneProperties::Instance()->root->children.back();
		auto* authored = restored->GetComponent<ComponentAnimator>(ANIMATOR);
		authored->Resolve();
		CheckAnimation(authored->current == "Idle" && authored->time == 0 &&
			restored->GetComponent<ComponentTransform>(TRANSFORM)->position.Distance(float3(.45f, -.5f, -3)) < .001f,
			"Stop retained runtime animation changes");
		std::puts("Ember placement, save, reload and Play passed");
	}
}

void TestAnimatedBuild()
{
	GameBuilder::Settings settings;
	settings.game.product = "Animated";
	settings.game.scenes.push_back("Assets/Scenes/Animated.sc");
	auto player = GameBuilder::Build(settings);
	std::wstring command = L"\"" + player.wstring() + L"\" --verify-scene";
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(player.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
		player.parent_path().c_str(), &startup, &process)) throw std::runtime_error("Cannot start animated player");
	CloseHandle(process.hThread);
	DWORD result = 1;
	if (WaitForSingleObject(process.hProcess, 90000) == WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess, &result);
	CloseHandle(process.hProcess);
	if (result) throw std::runtime_error("Animated player verification failed " + std::to_string(result));
	std::puts("Animated player export and image detail passed");
}

void BenchmarkAnimatedScene(Application& app)
{
	using Clock = std::chrono::steady_clock;
	auto root = std::make_unique<GameObject>("Animation benchmark");
	auto source = GameFiles::Binaries() / "Resources/Ember/Ember.glb";
	std::filesystem::copy_file(source, "Assets/Benchmark.glb");
	app.resources->RefreshPackage(FileSystemProperties::Instance()->rootFolder);
	ResourceModel* model = nullptr;
	for (auto& [id, resource] : ResourceProperties::Instance()->resources)
	{
		if (resource->GetAssetsFile() == "Assets/Benchmark.glb" && resource->GetType() == RESOURCE_TYPE::MODEL)
			model = static_cast<ResourceModel*>(resource);
	}
	if (!model) throw std::runtime_error("Missing benchmark model");
	auto sample = std::unique_ptr<GameObject>(MeshImporter::ImportFromProject(model));
	if (!sample) throw std::runtime_error("Missing benchmark sample");
	auto objects = Scripts::Snapshot(sample.get());
	std::vector<ComponentAnimator*> animators;
	Camera view;
	view.CopyView(CameraProperties::Instance()->gameView);
	view.options.culling = false;
	RenderTarget target;
	RenderScene scene;
	auto draw = [&]
	{
		auto frame = Graphics::BeginFrame();
		if (!frame.Recording()) throw std::runtime_error("Missing animation frame");
		target.Resize(1280, 720);
		Renderer::Collect(root.get(), scene);
		target.Begin();
		Renderer::DrawStack({&view}, 1280, 720, scene);
		target.End();
		auto texture = target.GetTexture();
		Graphics::Present(frame, nullptr);
		return texture;
	};
	for (int count : {1, 10, 100, 500, 1000})
	{
		while (int(animators.size()) < count)
		{
			auto copy = SceneFormat::Instantiate(objects, true);
			auto* animator = copy->GetComponent<ComponentAnimator>(ANIMATOR);
			animator->Play("Run", 0, true, .5f * float(animators.size()) / count);
			animators.push_back(animator);
			root->AddChildren(copy.release());
		}
		int columns = int(std::ceil(std::sqrt(count * 16.f / 9)));
		if (count == 1) columns = 1;
		int rows = (count + columns - 1) / columns;
		for (int i = 0; i < count; ++i)
		{
			auto* t = animators[i]->owner->GetComponent<ComponentTransform>(TRANSFORM);
			t->position = {float(i % columns) - .5f * (columns - 1), 1.15f * (i / columns - .5f * rows), -1.6f * rows};
		}
		if (count == 1)
		{
			int w, h;
			auto* character = animators.front();
			for (float time : {0.f, .12f, .34f})
			{
				character->Seek(time);
				for (int i = 0; i < Graphics::framesInFlight; ++i) draw();
				auto gpu = Graphics::CaptureCamera(draw(), w, h);
				character->settings["cpuSkinning"] = true;
				auto cpu = Graphics::CaptureCamera(draw(), w, h);
				character->settings["cpuSkinning"] = false;
				if (gpu.size() != 1280 * 720 * 4 || gpu.size() != cpu.size())
					throw std::runtime_error("Missing animation comparison frame");
				size_t different = 0;
				for (size_t i = 0; i < cpu.size(); ++i)
				{
					if (std::abs(int(gpu[i]) - int(cpu[i])) > 3) ++different;
				}
				if (different > gpu.size() / 1000) throw std::runtime_error("GPU and CPU animation disagree");
				std::printf("Animation CPU/GPU comparison at %.2f s, %zu differing channels of %zu\n", time, different, gpu.size());
			}
		}
		std::vector<double> elapsed;
		uint64_t previous = Graphics::SkinDispatches();
		for (int frame = 0; frame < 24; ++frame)
		{
			Graphics::FinishFrames();
			auto start = Clock::now();
			auto evaluate = [](ComponentAnimator* animator)
			{
				animator->Advance(1.f / 60);
				animator->Evaluate();
			};
			if (count < 16) std::for_each(animators.begin(), animators.end(), evaluate);
			else std::for_each(std::execution::par, animators.begin(), animators.end(), evaluate);
			draw();
			Graphics::FinishFrames();
			if (frame >= 4) elapsed.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
		}
		std::ranges::sort(elapsed);
		auto calls = Graphics::SkinDispatches() - previous;
		std::printf("Animation benchmark %4d characters, %zu meshes, 720p median %.3f ms p95 %.3f ms, %llu dispatches\n",
			count, scene.items.size(), elapsed[10], elapsed[18], static_cast<unsigned long long>(calls));
		if (scene.items.size() != size_t(6 * count)) throw std::runtime_error("Character mesh count mismatch");
	}
}
