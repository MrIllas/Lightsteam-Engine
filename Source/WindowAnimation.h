#pragma once
#include "AddMenu.h"
#include "Window.h"
#include "RenderTarget.h"
#include "Animation.h"

class GameObject;
class ComponentAnimator;
class ComponentDirector;

class WindowAnimation final : public Window
{
public:
	explicit WindowAnimation(const char* title);
	void Update() override;

private:
	using Json = Animation::Json;
	void Draw(GameObject& object);
	void Assets(Json& data, const char* extension, ComponentAnimator* animator = nullptr);
	void Ruler(float& time, float length, const Json& marks);

	// Animation, in WindowAnimationClips.cpp. Functions that return bool report a change that replaced the rig.
	void Clips(ComponentAnimator& animator);
	bool ReimportButton(ComponentAnimator& animator);
	bool ClipChoice(ComponentAnimator& animator);
	void Playback(ComponentAnimator& animator, const Animation::Clip& clip, float& t);
	Json Marks(const ComponentAnimator& animator, const Animation::Clip& clip) const;
	void DopeSheet(ComponentAnimator& animator, const Animation::Clip& clip);
	bool BonePose(ComponentAnimator& animator, int index);
	bool CurveEditor(ComponentAnimator& animator, const Animation::Clip& clip, int index, float& cursor);
	bool ClipRange(ComponentAnimator& animator, const Animation::Clip& clip);
	bool KeyRows(ComponentAnimator& animator, const Animation::Clip& clip);
	bool Morphs(ComponentAnimator& animator, const Animation::Clip& clip);
	void Events(ComponentAnimator& animator, const Animation::Clip& clip);

	// Animator, in WindowAnimator.cpp
	void Graph(ComponentAnimator& animator);
	void Canvas(ComponentAnimator& animator);
	void StateMachine(ComponentAnimator& animator);
	void Machines(Json& data, const std::vector<std::string>& destinations);
	void Parameters(ComponentAnimator& animator);
	void LayerRows(ComponentAnimator& animator);
	void Retargeting(ComponentAnimator& animator);
	void RootMotion(ComponentAnimator& animator);
	void Constraints(ComponentAnimator& animator);
	void Evaluation(ComponentAnimator& animator);

	// Timeline, in WindowTimeline.cpp
	void Timeline(ComponentDirector& director);
	AddMenu::Entries Addable(Json& tracks, float start, float end);
	void TrackList(Json& tracks, float t, float length);
	void TrackSettings(ComponentDirector& director, Json& row);
	void TrackKeys(const ComponentDirector& director, Json& row, GameObject* target);
	void PreviewTimeline(ComponentDirector& director);

	std::string selection, bone, draft, assetName, message;
	bool preview = false, record = false;
	float fps = 30;

	std::string eventName, shape;
	float weight = 0;
	int channel = 0, axis = 0, draggedKey = -1;
	float dragValue = 0, dragRange = 1, dragTime = 0;

	std::string source, destination, parameter, groupPath, groupEntry;
	std::string assetType = ".animator", parameterKind = "Float";
	int assetSlot = 1;

	int activeTrack = 0;
	AddMenu addMenu;
	Json recorded;
	RenderTarget monitor;
};
