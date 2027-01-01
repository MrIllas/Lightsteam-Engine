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
	void UpdateGUI() override;
	Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	static void Step(GameObject* root);

	void Resolve();
	void Reset();
	// Loads the animation again in every object that uses the model or clip.
	static void Refresh(GameObject* root, const std::string& asset);
	// Clips stay in their own file. Characters only keep the ID, so all of them follow its changes.
	void LinkClip(const std::string& id);
	void UnlinkClip(const std::string& id);
	struct LinkedClip
	{
		std::string asset;
		std::shared_ptr<const Animation::Rig> take;
	};
	std::vector<LinkedClip> LinkedClips() const;
	std::string CurrentClipAsset() const;
	Json ExportAsset(const std::string& extension, size_t slot = 0) const;
	void ApplyAsset(const std::string& extension, const Json& asset, size_t slot = 0);

	void Play(const std::string& clip, float fade, bool loop, float start = 0);
	void Seek(float seconds);
	void Advance(float delta, bool deferPose = false);
	void Evaluate(float interpolation = 1);
	void SampleTrack(const Animation::Clip& clip, float seconds, float elapsed, float fade, bool repeat, float before);
	Json Command(const std::string& key, const Json& value);
	void SetParameter(const std::string& name, float value);
	std::string EntryClip(std::string destination) const;
	std::string StateGroup(const std::string& clip) const;
	void MatchMotion();
	void UpdateDetail(bool reduced);

	Animation::Pose LocalPose(int index) const;
	std::vector<Animation::Pose> PoseAt(float seconds) const;
	void Preview(const std::string& bone, const Animation::Pose& pose);

	void ApplyMotion(GameObject* root, float delta);
	void ApplyAttachments();
	void TrackTargets(GameObject* root);
	void Ground(GameObject* root);
	void PhysicalPose(float dt);
	void ApplyImpact(const std::string& bone, float3 impulse, float seconds);
	void ConfigureBodies(bool addJoints);

	Json settings;
	std::shared_ptr<const Animation::Rig> rig;
	std::string current;
	float time = 0, speed = 1;
	bool loop = true, playing = false;
	std::map<std::string, float> parameters;
	std::vector<Json> events;

	struct VisualPose
	{
		std::vector<float4x4> matrices;
		std::map<std::string, float> morphs;
		uint64_t generation = 0;
		double sample = 0;
		int frame = 0;
		std::string clip;
	};
	const VisualPose& HeldPose(int rate);
	std::vector<float4x4> matrices;
	std::map<std::string, float> morphs, overrides;
	uint64_t generation = 0;
	std::map<std::string, float3> targets;

	std::map<std::string, float> bodyWeights;
	float physicsWeight = 0, recovery = 0;

	// Level of detail
	bool visible = true;
	float distance = 0;
	float updateInterval = 0, accumulated = 0;
	size_t sampledBones = 0;
	std::vector<uint8_t> boneMask;
	float evaluationMs = 0;

private:
	std::map<int, VisualPose> heldPoses;
	float previousTime = 0;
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
	// Project file whose animation data could not be used.
	std::string rejected;
	// Tells when a linked clip appeared, was replaced or was deleted.
	uint64_t linkStamp = 0, linkLookup = 0;
	// Layers keep their own clock while the base clip loops or changes.
	double layerTime = 0;
	void Load();
	void AddClips(const std::vector<LinkedClip>& clips);
	uint64_t LinkStamp() const;
	void SetTime(float seconds);
	void Sample();
	void Transition();
	void Layers(std::vector<Animation::Pose>& pose, float seconds);
	void ExtractMotion(const Animation::Clip& clip, int root, float from, float to);
	bool CanThrottle() const;
	void Update(float unscaled);
	void Constraints(const Json& tasks);
	void AimBone(int bone, float3 from, float3 to, float weight);
	void SolveChain(const Json& task, int end, float3 target, float weight);
	void Notify(float start, float end, bool reverse);
};
