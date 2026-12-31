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
	void LoadClip(ComponentAnimator& animator);
	void Ruler(float& time, float length, const Json& marks);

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

	std::string selection, bone, assetName, message;
	bool preview = false, record = false;
	float fps = 30;

	std::string source, destination, parameter, groupPath, groupEntry;
	std::string assetType = ".animator", parameterKind = "Float";
	int assetSlot = 1;

	int activeTrack = 0;
	AddMenu addMenu;
	Json recorded;
	RenderTarget monitor;
};
