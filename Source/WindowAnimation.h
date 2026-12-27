#pragma once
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
	void Clips(ComponentAnimator& animator);
	void Graph(ComponentAnimator& animator);
	void DopeSheet(ComponentAnimator& animator, const Animation::Clip& clip);
	bool CurveEditor(ComponentAnimator& animator, const Animation::Clip& clip, int index, float& cursor);
	void Timeline(ComponentDirector& director);
	void PreviewTimeline(ComponentDirector& director);
	void Assets(Json& data, const char* extension, ComponentAnimator* animator = nullptr);
	void Ruler(float& time, float length, const Json& marks);
	std::string selection, bone, draft, assetName, message, source, destination, parameter, eventName;
	bool preview = false, record = false;
	float fps = 30;
	int activeTrack = 0, assetSlot = 1;
	std::string assetType = ".animator", groupPath, groupEntry, parameterKind = "Float";
	int channel = 0, axis = 0, draggedKey = -1;
	float dragValue = 0, dragRange = 1, dragTime = 0;
	RenderTarget monitor;
	Json recorded;
	std::string shape;
	float weight = 0;
};
