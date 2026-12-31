#pragma once
#include "AssetPreview.h"
#include "ClipSource.h"
#include "MotionPreview.h"
#include "RenderTarget.h"
#include "ImGui/imgui.h"

#include <memory>
#include <string>
#include <vector>

class ComponentAnimator;
class ModuleCamera3D;

// The 3D view of the Animation window. It shows one clip on a character with its own light, floor and camera.
class ClipPreview
{
public:
	struct Options
	{
		int operation; // A handle of ImGuizmo.
		bool local = true;
		bool bones = true;
		bool ghosts = false;
		bool floor = true;
		// Keeps the character on the spot where the clip starts.
		bool inPlace = true;
	};

	explicit ClipPreview(ModuleCamera3D& controls);
	~ClipPreview();

	// The source is the clip without edits. Without a model, only its bones show.
	void Load(const Animation::Rig& source, std::shared_ptr<const AnimatedModel> model, bool ownClip);
	// Call it when the assets of the project changed.
	void Reload();
	void Clear();
	bool Loaded() const { return !take.bones.empty(); }
	bool HasMesh() const { return stage != nullptr; }
	// Tells that the meshes were replaced, so the character must load again.
	bool Outdated() const;

	// The edited clip, and how much of the start of the source it leaves out.
	void SetClip(const Animation::Clip& clip, float offset);
	const Animation::Clip& Clip() const { return take.clips.front(); }
	void Pose(float seconds);
	// The pose of a bone relative to its parent.
	const Animation::Pose& LocalPose(int bone) const { return local.at(bone); }

	// Draws the view. A click selects a bone. Returns true when the handles changed the pose.
	bool Draw(ImVec2 size, std::string& bone, Animation::Pose& pose, bool editable);
	void Focus(const std::string& bone);
	bool Dragging() const { return dragging; }

	Options options;

private:
	// Keeps a clip on the spot. It follows the source, so edits stay visible.
	struct Spot
	{
		Animation::Rig source;
		Animation::MotionAnchor anchor;
		float4x4 At(float time) const;
		void Set(float start, float span);
	};

	void LoadStage();
	void FindAnimators(GameObject* node);
	void PoseMesh();
	std::vector<float4x4> BonesAt(float time) const;
	void Frame();
	void Navigate(ImVec2 size, bool hovered, const std::string& bone);
	void Controls();
	void DrawSkeleton(const std::vector<float4x4>& pose, float4 tint, int selected, int pointed) const;
	int PointedBone() const;
	bool DrawHandles(int bone, Animation::Pose& pose);
	void Render(float2 size);
	float4x4 Space() const;
	float PixelSize(float3 point) const;

	ModuleCamera3D& controls;
	std::shared_ptr<const AnimatedModel> model;
	bool ownClip = false;

	// The clip on its own bones.
	Animation::Rig take;
	std::vector<Animation::Pose> local;
	std::vector<float4x4> world;
	Spot spot;
	float offset = 0, cursor = 0;

	// The clip on the bones of the model.
	std::unique_ptr<AssetPreview> stage;
	std::vector<ComponentAnimator*> animators;
	std::shared_ptr<Animation::Rig> shown;
	Spot meshSpot;

	// Draws the floor when there is no mesh.
	AssetPreview empty;
	Camera camera;
	RenderTarget target;
	Graphics::Handle quad = 0;
	PreviewFraming framing;
	float height = 1;
	float flySpeed = 6;
	bool framed = false;
	bool navigating = false, dragging = false, pressed = false;
};
