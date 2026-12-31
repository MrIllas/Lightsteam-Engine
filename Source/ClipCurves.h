#pragma once
#include "ClipEditor.h"
#include "ImGui/imgui.h"

#include <string>

// The values of one bone or shape over time. The user drags the keys to change them.
class ClipCurves
{
public:
	using Json = Animation::Json;

	struct View
	{
		const Animation::Rig& take; // Holds only the clip.
		ClipKey::Kind kind;
		const std::string& track;
		const Json& keys;
		float fps;
		bool editable;
	};

	struct Result
	{
		bool scrubbed = false;
		bool started = false;
		// The dragged key got a new time or value.
		bool changed = false;
	};

	Result Draw(ImVec2 size, const View& view, float& time);
	// Writes the dragged key into its settings.
	void Apply(Json& row) const;
	// The dragged key as it was before the drag.
	const ClipKey& Dragged() const { return dragged; }

private:
	void Choices(const View& view);
	float Value(const Json& row) const;
	std::vector<float> Samples(const View& view) const;
	Result Input(const View& view, ImVec2 origin, ImVec2 size, float low, float high, int pointed, float& time);

	int channel = 1, axis = 0;
	bool shape = false;

	ClipKey dragged;
	bool dragging = false;
	float startValue = 0, startLow = 0, startHigh = 1;
	float earliest = 0, latest = 0;
	float newTime = 0, newValue = 0;
};
