#pragma once
#include "AssetEditor.h"
#include "BackgroundJobManager.h"
#include "ClipCurves.h"
#include "ClipPreview.h"
#include "ClipSource.h"
#include "ClipTimeline.h"
#include "ModelStage.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class ComponentAnimator;
class ModuleCamera3D;
class ModuleResources;

// The Animation window. It edits the clips of one character. Edits are saved with the clip, on top of the
// imported keys, so every character that uses the clip gets them.
class AnimationEditor final : public AssetEditor
{
public:
	AnimationEditor(ModuleCamera3D& controls, ModuleResources& resources);

	// Opens the character that owns the clip. Without a clip name, it starts with the first one.
	// The character is the ID of the scene object that the clip was opened from, or empty.
	bool Open(const std::string& asset, const std::string& clip, const std::string& character);
	// Switches to another clip of the open character. Returns false when it does not have the clip.
	bool Show(const std::string& asset, const std::string& clip, const std::string& character);
	Json Author(const std::string& asset, const Json& args, int actor);
	Graphics::Handle CaptureTexture() const;
	bool AuthorBusy() const;
	// Shows a file in the Library.
	std::function<void(const std::string& path)> revealAsset;

	std::string AssetName() const override;
	bool Reopen() override;
	void LoadSettings(const pugi::xml_node& settings) override;
	void SaveSettings(pugi::xml_node settings) const override;

private:
	void BuildLayout(ImGuiID root) override;
	void DrawTools() override;
	void BeginFrame() override;
	void Keys() override;
	void Write() override;
	void DocumentChanged() override;
	bool Changing() const override;

	// Assets, in AnimationEditor.cpp. The document holds the edits by clip key. Clips that are not in it
	// still have the edits that they were opened with.
	bool HasClip() const;
	bool CanEdit() const;
	void Select(const ClipSource& clip);
	void LoadClip(const ClipSource& clip);
	void SetModel(const std::string& id);
	void FindModel();
	void ListClips();
	void CheckAssets();
	const ComponentAnimator* Character(const std::string& id) const;
	void RequestAsset(const std::string& asset);
	std::string Folder() const;
	Json Edit() const;
	void Store(Json edit);
	void Change(const std::function<void(ClipEditor& editor)>& change);
	void Refresh();
	void Create(const std::string& folder, const std::string& name, Animation::Rig source);
	void Duplicate();
	void Reimport();

	void SetTime(float seconds);
	void Advance();
	void Step(int frames);
	void TogglePlay();
	// Moves a bone or a shape without a key. It goes back when the time changes.
	void Hold(const std::string& target, const Animation::Pose& pose);
	void HoldShape(const std::string& target, float weight);
	void Release();
	bool Holding() const;
	void Key();
	void AddEvent();
	void DeleteKeys();
	void CopyKeys();
	void PasteKeys();
	void SelectAll();
	void ChooseBone(const std::string& name);
	void ChooseShape(const std::string& name);

	// Panels, in AnimationPanels.cpp.
	void DrawClipDetails();
	void DrawPreviewModel();
	void DrawBones();
	void DrawBone(int index, const std::vector<std::vector<int>>& children);
	void DrawShapes();
	void DrawView();
	void DrawAssetSelection();
	void DrawViewTools();
	void DrawTimeline();
	void DrawTimelineMenu();
	void DrawPlayback();
	void DrawCurves();
	void DrawDetails();
	void DrawPose(int index);
	void DrawShape();
	void DrawKeySettings();
	void DrawEvent(const ClipKey& key);
	void DrawClips();
	void DrawNewClip(const Animation::Rig* skeleton);
	bool DrawMessage() const;

	// Motion tools and Ember's drafts, in AnimationAuthoring.cpp. A draft shows in the editor until the
	// author applies or discards it.
	struct MotionDraft
	{
		int actor = 0;
		bool active = false;
		std::string output;
		Json edit;
		uint64_t stamp = 0;
		bool blank = false;
		bool paused = false;
	};
	// The values of the Motion tools panel.
	struct MotionSettings
	{
		float length = 1, from = 0, speed = 1, stride = 1;
		float weight = 1, intensity = 1, stiffness = .5f, exaggeration = 1;
		float3 target = float3::zero;
		bool travel = false;
		std::string reference;
	};
	void DrawMotionTools();
	void DrawMotionSettings();
	void ApplyMotion(const std::string& op);
	Animation::Rig Reference(const ClipSource& clip) const;
	Animation::Rig StepReference(const Json& step) const;
	void OpenAuthored(const std::string& asset, const Json& args);
	void StartNewClip();
	void DraftSteps(const Json& args, int actor);
	void ShowStep(const Json& step);
	void ApplyView(const Json& args);
	Json Describe() const;
	void CancelDraft();
	Json ApplyDraft();

	ModuleResources& resources;
	std::shared_ptr<const AnimatedModel> model;
	std::string character;
	std::vector<ClipSource> clips;
	// Every clip that was opened with this character, also when it left the list.
	std::map<std::string, ClipSource> known;
	std::map<std::string, Json> opened;
	std::set<std::string> written;
	Json shownDocument;
	uint64_t assetChanges = 0, openStamp = 0;
	std::string message;

	ClipSource open;
	bool writable = false;
	Animation::Rig source; // The clip without edits.
	Animation::Rig take; // The clip that shows, with the edits and the poses that are not keyed yet.
	std::vector<ClipTrack> tracks;
	Json events = Json::array();
	bool editChanged = false, poseChanged = false;

	float rate = 1, fps = 30;
	bool playing = false, loop = true, record = false;
	std::map<std::string, Animation::Pose> heldPoses;
	std::map<std::string, float> heldShapes;

	std::string bone, shape;
	std::vector<std::string> shapes;
	std::string boneFilter, clipFilter, newName;
	Json copied;
	Json dragEdit;
	ClipKeys dragKeys;

	ClipPreview preview;
	ClipTimeline timeline;
	ClipCurves curves;
	BackgroundJob<ModelData> search;
	ModelJoints joints;

	MotionDraft draft;
	MotionSettings motion;
	uint64_t revision = 1;

	std::string lastAsset, lastClip, lastModel;
	std::string pendingAsset;
};
