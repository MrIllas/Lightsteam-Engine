#pragma once
#include "ClipEditor.h"
#include "ImGui/imgui.h"

#include <string>
#include <vector>

// The keys of a clip over time. It draws the tracks and turns the mouse into a selection, moves and a cursor.
class ClipTimeline
{
public:
	using Json = Animation::Json;

	struct View
	{
		const std::vector<ClipTrack>& tracks;
		const Json& events;
		float length;
		float fps;
		bool editable;
	};

	enum class Drag
	{
		None,
		Started,
		Moved,
		Cancelled
	};

	struct Result
	{
		bool scrubbed = false;
		// The user clicked this track.
		const ClipTrack* chosen = nullptr;
		Drag drag = Drag::None;
		// How far the selected keys are from where the drag started.
		float delta = 0;
		// A double-click on the events track.
		bool addEvent = false;
		bool menu = false;
	};

	Result Draw(ImVec2 size, const View& view);
	// Scrolls to the track on the next frame.
	void Reveal(const std::string& track) { reveal = track; }
	void Reset();

	float time = 0;
	ClipKeys selected;
	// The bone or shape that the other panels show.
	std::string active;

private:
	enum class Press
	{
		None,
		Name,
		Key,
		Box
	};

	void Ruler(const View& view, Result& result);
	void Tracks(const View& view, Result& result);
	void DrawTrack(const View& view, const ClipTrack& track, ImVec2 corner, float width) const;
	void Input(const View& view, const std::vector<const ClipTrack*>& rows, ImVec2 origin, Result& result);
	void Click(const std::vector<const ClipTrack*>& rows, int row, Result& result);
	void MoveKeys(const View& view, Result& result);
	void SelectBox(const std::vector<const ClipTrack*>& rows, ImVec2 origin);
	void Zoom(const View& view);
	const ClipKey* KeyAt(const ClipTrack& track, float x) const;
	float X(float seconds) const { return left + (seconds - scroll) * pixels; }
	float Time(float x) const { return scroll + (x - left) / pixels; }
	float Snap(float seconds, const View& view) const;

	ImGuiTextFilter filter;
	std::string reveal;

	// Screen positions of this frame.
	float left = 0, right = 0, pixels = 1;
	float zoom = 1, scroll = 0;

	Press press = Press::None;
	ClipKey grabbed;
	ClipKeys kept; // What a box adds to.
	ImVec2 pressedAt;
	bool dragging = false;
	float firstTime = 0, lastTime = 0;
};
