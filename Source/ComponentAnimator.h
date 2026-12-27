#pragma once
#include "Animation.h"
#include "Component.h"
#include <memory>

class ComponentAnimator final : public Component
{
public:
	using Json = Animation::Json;
	ComponentAnimator(GameObject* owner, std::string id);
	void Init() override;
	Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	void UpdateGUI() override;
	void Play(const std::string& clip, float fade, bool loop, float start = 0);
	void Advance(float delta, bool deferPose = false);
	void Evaluate(float interpolation = 1);
	void Seek(float seconds);
	void SampleTrack(const Animation::Clip& clip, float seconds, float elapsed, float fade, bool repeat, float before);
	void Reset();
	void ApplyMotion(GameObject* root, float delta);
	void ApplyAttachments();
	void RebuildClips();
	Json ExportAsset(const std::string& extension, size_t slot = 0) const;
	void ApplyAsset(const std::string& extension, const Json& asset, size_t slot = 0);
	std::string EntryClip(std::string destination) const;
	std::string StateGroup(const std::string& clip) const;
	void SetParameter(const std::string& name, float value);
	void UpdateDetail(bool reduced);
	void TrackTargets(GameObject* root);
	void KeyPose(const std::string& bone, const Animation::Pose& pose);
	void Preview(const std::string& bone, const Animation::Pose& pose);
	Animation::Pose LocalPose(int index) const;
	void Ground(GameObject* root);
	void PhysicalPose(float dt);
	void ApplyImpact(const std::string& bone, float3 impulse, float seconds);
	void ConfigureBodies(bool addJoints);
	void MatchMotion();
	std::vector<Animation::Pose> PoseAt(float seconds) const;
	bool drawBones = false, onion = false;
	std::string selectedBone;
	std::map<std::string, float> bodyWeights;
	float physicsWeight = 0, recovery = 0;
	float updateInterval = 0, accumulated = 0;
	bool visible = true, editBone = false;
	float evaluationMs = 0;
	size_t sampledBones = 0;
	std::vector<uint8_t> boneMask;
	std::map<std::string, float3> targets;
	float distance = 0;
	void Resolve();
	void Transition();
	void Layers(std::vector<Animation::Pose>& pose, float seconds);
	Json Command(const std::string& key, const Json& value);
	static void Step(GameObject* root);

	Json settings;
	std::shared_ptr<const Animation::Rig> rig;
	std::vector<float4x4> matrices;
	std::map<std::string, float> parameters;
	std::map<std::string, float> morphs, overrides;
	std::vector<Json> events;
	std::string current;
	float time = 0;
	float speed = 1;
	bool loop = true, playing = false;
	uint64_t generation = 0;
private:
	std::string loaded;
	std::vector<Animation::Pose> local, previous, fadePose, scratch;
	std::map<std::string, float> fadeMorphs;
	bool reducedDetail = false;
	float fadeTime = 0, duration = 0;
	float3 displacement = float3::zero;
	Quat turn = Quat::identity;
	bool started = false;
	bool boundaryPending = true;
	float warpRemaining = 0;
	float3 warpTarget = float3::zero;
	void Sample();
	void Constraints(const Json& tasks);
	void Notify(float start, float end, bool reverse);
};
