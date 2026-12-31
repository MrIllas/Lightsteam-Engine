#pragma once

#include "AssetPreview.h"
#include "MotionPreview.h"
#include "PreviewInputs.h"
#include "VaultModel.h"
#include <filesystem>

class ComponentAnimator;

// Joint names of the models that were read so far, by project file. A static model has none.
using ModelJoints = std::map<std::string, std::vector<std::string>>;

// What a background job has to read before a Library picture can be drawn.
struct ModelRequest
{
	enum class Kind
	{
		Model,
		Take,
		Skeleton,
		Prefab
	};

	struct File
	{
		std::string id, path;
		std::filesystem::path disk;
		nlohmann::ordered_json clipEdits; // Only models have them.
	};

	static bool Supports(const Resource& resource);
	// Looks up the assets on the main thread. Inputs stay valid when this throws.
	void Prepare(Resource& resource);

	Kind kind = Kind::Model;
	File source;
	nlohmann::ordered_json rows; // Only prefabs resolve their objects up front.
	std::vector<File> rigs;		 // Animated models that a prefab uses.
	std::vector<File> candidates; // Models that could show a take without a mesh, nearest first.
	ModelJoints joints;
	PreviewInputs inputs;

private:
	void FindCandidates(const Resource& resource);
};

struct ModelData
{
	using Rig = std::shared_ptr<const Animation::Rig>;

	// Safe on any thread.
	static ModelData Read(const ModelRequest& request);

	nlohmann::ordered_json rows; // Empty when only bones can be shown.
	Rig rig;
	std::string clip; // The take that a new copy in the Scene starts with.
	std::vector<std::string> clips;
	std::map<std::string, Rig> rigs;
	std::string match; // The model that shows a take without a mesh.
	bool unmatched = false;
	ModelJoints joints;
};

// A model, prefab or take that is loaded for drawing in Library tiles.
class ModelStage
{
public:
	struct Image
	{
		Graphics::Handle handle = 0;
		int width = 0, height = 0;
		bool flipY = false;
	};

	explicit ModelStage(ModelData data);
	~ModelStage();

	// Mesh pointers are only safe until the next asset change.
	bool Current() const;
	// An empty clip is the one that the asset starts with.
	float Length(const std::string& clip) const;
	// The caller owns the image. A mesh ID draws only that mesh.
	Image Draw(const std::string& clip, const std::string& mesh, float seconds, int size);
	void AddInputs(PreviewInputs& inputs) const;

private:
	struct Actor
	{
		ComponentAnimator* animator = nullptr;
		std::string entry;
		Animation::MotionAnchor anchor;
	};

	void FindActors(GameObject* node);
	static const Animation::Clip* Take(const Actor& actor, const std::string& clip);
	const Animation::Clip* BoneTake(const std::string& clip) const;
	void Pose(const std::string& clip, float seconds);
	void PoseBones(const Animation::Clip* take, float seconds);
	void Frame(const std::string& clip);

	std::unique_ptr<AssetPreview> preview;
	std::vector<Actor> actors;
	std::string match;
	bool unmatched = false;

	// Bones alone are drawn by the Vault's own renderer.
	AssetVault::VaultModel bones;
	std::string boneClip;
	std::vector<float4x4> world;
	Animation::MotionAnchor boneAnchor;

	PreviewFraming framing;
	std::string framedClip;
};
