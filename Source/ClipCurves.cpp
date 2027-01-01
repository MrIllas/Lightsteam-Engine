#define NOMINMAX
#include "ClipCurves.h"
#include "AnimationWidgets.h"
#include "NumberField.h"
#include "Tools/MathGeoLibUtilities.h"

#include <algorithm>
#include <cmath>

using Kind = ClipKey::Kind;

namespace
{
	constexpr const char* fields[] = {"position", "rotation", "scale"};
	constexpr ImU32 axisColors[] = {IM_COL32(250, 118, 102, 255), AnimationWidgets::teal, IM_COL32(114, 173, 250, 255)};
	constexpr size_t sampleCount = 241;
	constexpr float border = 6;
}

void ClipCurves::Choices(const View& view)
{
	shape = view.kind == Kind::Shape;
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(view.track.c_str());
	if (shape)
		return;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(125);
	ImGui::Combo("##Channel", &channel, "Position\0Rotation\0Scale\0");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(60);
	ImGui::Combo("##Axis", &axis, "X\0Y\0Z\0");
}

float ClipCurves::Value(const Json& row) const
{
	return shape ? row.at("value") : row.at(fields[channel]).at(axis);
}

void ClipCurves::Apply(Json& row) const
{
	row["time"] = newTime;
	if (shape)
		row["value"] = newValue;
	else
		row.at(fields[channel])[axis] = newValue;
}

std::vector<float> ClipCurves::Samples(const View& view) const
{
	const Animation::Clip& clip = view.take.clips.front();
	std::vector<float> values(sampleCount);
	std::vector<Animation::Pose> poses;
	const int bone = shape ? -1 : view.take.Index(view.track);
	for (size_t i = 0; i < sampleCount; ++i)
	{
		const float seconds = clip.length * i / (sampleCount - 1);
		if (shape)
		{
			const std::map<std::string, std::vector<Animation::Key<float>>>::const_iterator curve = clip.shapes.find(view.track);
			if (curve != clip.shapes.end())
				values[i] = Animation::SampleCurve(curve->second, seconds);
			continue;
		}
		view.take.Sample(clip, seconds, poses);
		const Animation::Pose& pose = poses.at(bone);
		if (channel == 0)
			values[i] = pose.position[axis];
		else if (channel == 1)
			values[i] = MathGeoLibUtilities::ToEulerDegrees(pose.rotation)[axis];
		else
			values[i] = pose.scale[axis];
	}
	return values;
}

ClipCurves::Result ClipCurves::Draw(ImVec2 size, const View& view, float& time)
{
	Choices(view);
	size.y -= ImGui::GetFrameHeightWithSpacing();
	if (size.x < 20 || size.y < 20)
		return {};
	const float length = view.take.clips.front().length;
	const std::vector<float> values = Samples(view);
	const std::ranges::minmax_result<std::vector<float>::const_iterator> range = std::ranges::minmax_element(values);
	float low = *range.min, high = *range.max;
	const float margin = std::max(!shape && channel == 1 ? 1.f : .01f, (high - low) * .16f);
	low -= margin;
	high += margin;
	if (dragging)
	{
		// A scale that follows the key would move it away from the mouse.
		low = startLow;
		high = startHigh;
	}

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 end(origin.x + size.x, origin.y + size.y);
	const auto point = [&](float seconds, float value)
	{
		return ImVec2(origin.x + border + seconds * (size.x - 2 * border) / length, origin.y + (high - value) * size.y / (high - low));
	};
	ImGui::InvisibleButton("##Plot", size);
	const bool over = ImGui::IsItemHovered() || ImGui::IsItemActive();
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	draw.PushClipRect(origin, end, true);
	draw.AddRectFilled(origin, end, IM_COL32(27, 30, 37, 255));
	for (int i = 1; i < 4; ++i)
	{
		const float y = origin.y + size.y * i / 4;
		draw.AddLine({origin.x, y}, {end.x, y}, IM_COL32(64, 69, 82, 255));
		draw.AddText({origin.x + 4, y + 1}, IM_COL32(130, 136, 150, 255), ImGui::NumberText(high - (high - low) * i / 4).c_str());
	}
	draw.AddLine(point(time, low), point(time, high), AnimationWidgets::accent);
	const ImU32 color = shape ? AnimationWidgets::teal : axisColors[axis];
	for (size_t i = 1; i < values.size(); ++i)
	{
		const float step = length / (values.size() - 1);
		draw.AddLine(point((i - 1) * step, values[i - 1]), point(i * step, values[i]), color, 2);
	}
	const ImVec2 mouse = ImGui::GetMousePos();
	int pointed = -1;
	float nearest = 8;
	for (int i = 0; i < int(view.keys.size()) && over && !dragging; ++i)
	{
		const ImVec2 position = point(view.keys.at(i).at("time"), Value(view.keys.at(i)));
		const float distance = std::hypot(mouse.x - position.x, mouse.y - position.y);
		if (distance >= nearest)
			continue;
		nearest = distance;
		pointed = i;
	}
	for (int i = 0; i < int(view.keys.size()); ++i)
	{
		const float seconds = view.keys.at(i).at("time"), value = Value(view.keys.at(i));
		draw.AddCircleFilled(point(seconds, value), i == pointed ? 5.f : 3.5f, i == pointed ? AnimationWidgets::accent : IM_COL32_WHITE);
		if (i == pointed)
			ImGui::SetTooltip("%.3f s    %.4f", seconds, value);
	}
	draw.PopClipRect();
	return Input(view, origin, size, low, high, pointed, time);
}

ClipCurves::Result ClipCurves::Input(const View& view, ImVec2 origin, ImVec2 size, float low, float high, int pointed, float& time)
{
	Result result;
	const float length = view.take.clips.front().length;
	const float seconds = length / (size.x - 2 * border);
	if (ImGui::IsItemActivated() && pointed >= 0 && view.editable)
	{
		const Json& row = view.keys.at(pointed);
		dragged = {view.kind, view.track, row.at("time")};
		startValue = newValue = Value(row);
		startLow = low;
		startHigh = high;
		// A key never passes its neighbors.
		earliest = pointed > 0 ? view.keys.at(pointed - 1).at("time").get<float>() + 2 * ClipEditor::KeyGap : 0;
		latest = pointed + 1 < int(view.keys.size()) ? view.keys.at(pointed + 1).at("time").get<float>() - 2 * ClipEditor::KeyGap : length;
		dragging = result.started = true;
	}
	if (!ImGui::IsItemActive())
	{
		dragging = false;
		return result;
	}
	result.scrubbed = true;
	if (!dragging)
	{
		const float under = (ImGui::GetMousePos().x - origin.x - border) * seconds;
		time = std::clamp(std::round(under * view.fps) / view.fps, 0.f, length);
		return result;
	}
	const ImVec2 delta = ImGui::GetMouseDragDelta();
	newTime = dragged.time;
	if (delta.x != 0 && earliest < latest)
	{
		newTime = std::clamp(std::round((dragged.time + delta.x * seconds) * view.fps) / view.fps, earliest, latest);
	}
	newValue = startValue - delta.y * (high - low) / size.y;
	time = std::clamp(newTime, 0.f, length);
	result.changed = delta.x != 0 || delta.y != 0;
	return result;
}

const ClipKey& ClipCurves::Dragged() const
{
	return dragged;
}
