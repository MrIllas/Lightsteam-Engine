#define NOMINMAX
#include "ClipTimeline.h"
#include "AnimationWidgets.h"
#include "Tools/ImGuiUtilities.h"

#include <algorithm>
#include <cmath>

using Kind = ClipKey::Kind;

namespace
{
	constexpr ImU32 background = IM_COL32(27, 30, 37, 255);
	constexpr ImU32 rowColor = IM_COL32(34, 37, 45, 255);
	constexpr ImU32 activeRow = IM_COL32(58, 71, 84, 255);
	constexpr ImU32 lineColor = IM_COL32(80, 85, 96, 110);
	constexpr ImU32 textColor = IM_COL32(176, 182, 198, 255);
	constexpr ImU32 pastEnd = IM_COL32(0, 0, 0, 90);
	constexpr float keySize = 5;

	float RowHeight()
	{
		return std::floor(ImGui::GetTextLineHeight() + 6);
	}

	float NamesWidth(float width)
	{
		return std::floor(std::clamp(width * .26f, 90.f, 240.f));
	}

	void DrawKey(ImDrawList& draw, float x, float y, ImU32 color)
	{
		draw.AddQuadFilled({x, y - keySize}, {x + keySize, y}, {x, y + keySize}, {x - keySize, y}, color);
	}
}

void ClipTimeline::Reset()
{
	selected.clear();
	kept.clear();
	press = Press::None;
	dragging = false;
	zoom = 1;
	scroll = time = 0;
}

float ClipTimeline::Snap(float seconds, const View& view) const
{
	return std::clamp(std::round(seconds * view.fps) / view.fps, 0.f, view.length);
}

ClipTimeline::Result ClipTimeline::Draw(ImVec2 size, const View& view)
{
	Result result;
	constexpr ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
	if (ImGui::BeginChild("##Timeline", size, 0, flags))
	{
		const float width = ImGui::GetContentRegionAvail().x;
		left = ImGui::GetCursorScreenPos().x + NamesWidth(width);
		// The last key stays clear of the scroll bar.
		right = ImGui::GetCursorScreenPos().x + width - ImGui::GetStyle().ScrollbarSize - keySize;
		left += keySize * 2;
		pixels = std::max(1.f, right - left) * zoom / std::max(view.length, .001f);
		Ruler(view, result);
		Tracks(view, result);
	}
	ImGui::EndChild();
	return result;
}

void ClipTimeline::Zoom(const View& view)
{
	const ImGuiIO& io = ImGui::GetIO();
	const float shown = std::max(view.length, .001f);
	if (io.KeyCtrl && io.MouseWheel != 0)
	{
		const float under = Time(io.MousePos.x);
		zoom = std::clamp(zoom * std::pow(1.25f, io.MouseWheel), 1.f, std::max(1.f, shown * 60));
		pixels = std::max(1.f, right - left) * zoom / shown;
		scroll = under - (io.MousePos.x - left) / pixels;
	}
	else if (io.KeyShift && io.MouseWheel != 0)
		scroll -= io.MouseWheel * shown / zoom * .1f;
	if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0))
		scroll -= io.MouseDelta.x / pixels;
	scroll = std::clamp(scroll, 0.f, shown - shown / zoom);
}

void ClipTimeline::Ruler(const View& view, Result& result)
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const float height = ImGui::GetFrameHeight() + 2;
	ImGui::SetNextItemWidth(left - corner.x - keySize * 3);
	if (ImGui::InputTextWithHint("##Filter", "Filter tracks", filter.InputBuf, IM_ARRAYSIZE(filter.InputBuf)))
		filter.Build();
	ImGui::SetCursorScreenPos({left - keySize, corner.y});
	ImGui::InvisibleButton("##Ruler", {std::max(1.f, corner.x + width - left + keySize), height});
	if (ImGui::IsItemHovered())
		Zoom(view);
	if (ImGui::IsItemActive())
	{
		time = Snap(Time(ImGui::GetMousePos().x), view);
		result.scrubbed = true;
	}

	ImDrawList& draw = *ImGui::GetWindowDrawList();
	draw.PushClipRect({left - keySize, corner.y}, {corner.x + width, corner.y + height}, true);
	draw.AddRectFilled({left - keySize, corner.y}, {corner.x + width, corner.y + height}, background);
	const float step = std::max(1.f, std::ceil(70 / (pixels / view.fps)));
	const float last = view.length * view.fps + .5f;
	for (float frame = std::floor(scroll * view.fps / step) * step; frame <= last; frame += step)
	{
		const float x = X(frame / view.fps);
		if (x > corner.x + width)
			break;
		draw.AddLine({x, corner.y}, {x, corner.y + height}, lineColor);
		draw.AddText({x + 4, corner.y + 3}, textColor, std::to_string(int(frame)).c_str());
	}
	const float x = X(time);
	draw.AddTriangleFilled({x - 5, corner.y}, {x + 5, corner.y}, {x, corner.y + 8}, AnimationWidgets::accent);
	draw.AddLine({x, corner.y}, {x, corner.y + height}, AnimationWidgets::accent, 2);
	draw.PopClipRect();
	ImGui::SetCursorScreenPos({corner.x, corner.y + height});
}

void ClipTimeline::Tracks(const View& view, Result& result)
{
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	const bool visible = ImGui::BeginChild("##Tracks", {0, 0}, 0, flags);
	ImGui::PopStyleVar();
	if (visible)
	{
		std::vector<const ClipTrack*> rows;
		for (const ClipTrack& track : view.tracks)
		{
			if (track.kind == Kind::Event || filter.PassFilter(track.name.c_str()))
				rows.push_back(&track);
		}
		const float height = RowHeight();
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 room = ImGui::GetContentRegionAvail();
		// The button also covers the empty room below the tracks, so a box can start there.
		ImGui::InvisibleButton("##Keys", {std::max(1.f, room.x), std::max({1.f, room.y, rows.size() * height})},
			ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		if (ImGui::IsItemHovered())
			Zoom(view);
		if (!reveal.empty())
		{
			for (size_t i = 0; i < rows.size(); ++i)
			{
				if (rows[i]->name != reveal)
					continue;
				const float top = i * height;
				const bool above = top < ImGui::GetScrollY();
				if (above || top + height > ImGui::GetScrollY() + ImGui::GetWindowHeight())
					ImGui::SetScrollY(std::max(0.f, top - height * 2));
			}
			reveal.clear();
		}

		ImDrawList& draw = *ImGui::GetWindowDrawList();
		const ImVec2 windowPos = ImGui::GetWindowPos();
		const float bottom = windowPos.y + ImGui::GetWindowHeight();
		draw.AddRectFilled(windowPos, {windowPos.x + ImGui::GetWindowWidth(), bottom}, background);
		for (size_t i = 0; i < rows.size(); ++i)
		{
			const ImVec2 corner(origin.x, origin.y + i * height);
			if (corner.y + height < windowPos.y || corner.y > bottom)
				continue;
			DrawTrack(view, *rows[i], corner, room.x);
		}
		draw.PushClipRect({left - keySize, windowPos.y}, {origin.x + room.x, bottom}, true);
		draw.AddRectFilled({X(view.length), windowPos.y}, {origin.x + room.x, bottom}, pastEnd);
		draw.AddLine({X(time), windowPos.y}, {X(time), bottom}, AnimationWidgets::accent, 2);
		draw.PopClipRect();
		Input(view, rows, origin, result);
	}
	ImGui::EndChild();
}

void ClipTimeline::DrawTrack(const View& view, const ClipTrack& track, ImVec2 corner, float width) const
{
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	const float height = RowHeight();
	const float middle = std::floor(corner.y + height * .5f);
	const bool isActive = track.kind != Kind::Event && track.name == active;
	draw.AddRectFilled(corner, {corner.x + width, corner.y + height - 1}, isActive ? activeRow : rowColor);
	draw.PushClipRect(corner, {left - keySize * 2, corner.y + height}, true);
	const ImU32 nameColor = track.edited ? AnimationWidgets::accent : IM_COL32_WHITE;
	draw.AddText({corner.x + 6, corner.y + 3}, nameColor, track.kind == Kind::Event ? "Events" : track.name.c_str());
	draw.PopClipRect();

	draw.PushClipRect({left - keySize, corner.y}, {corner.x + width, corner.y + height}, true);
	float previous = -FLT_MAX;
	for (const ClipKey& key : track.keys)
	{
		const float x = X(key.time);
		const bool chosen = selected.contains(key);
		// Imported clips can have a key on every frame. Closer than this, they look the same.
		if (!chosen && track.kind != Kind::Event && x - previous < 2)
			continue;
		if (x > corner.x + width + keySize)
			break;
		if (track.kind == Kind::Event)
		{
			const Json& event = view.events.at(key.event);
			if (event.contains("end"))
			{
				const float end = X(event.at("end"));
				draw.AddLine({x, middle}, {end, middle}, AnimationWidgets::teal, 2);
				draw.AddLine({end, middle - keySize}, {end, middle + keySize}, AnimationWidgets::teal, 2);
			}
			draw.AddText({x + keySize + 4, corner.y + 3}, textColor, event.at("name").get_ref<const std::string&>().c_str());
		}
		if (x < left - keySize * 2)
			continue;
		DrawKey(draw, x, middle, chosen ? AnimationWidgets::accent : AnimationWidgets::teal);
		previous = x;
	}
	draw.PopClipRect();
}

const ClipKey* ClipTimeline::KeyAt(const ClipTrack& track, float x) const
{
	const ClipKey* found = nullptr;
	float nearest = keySize + 2;
	for (const ClipKey& key : track.keys)
	{
		const float distance = std::abs(X(key.time) - x);
		if (distance >= nearest)
			continue;
		nearest = distance;
		found = &key;
	}
	return found;
}

void ClipTimeline::Input(const View& view, const std::vector<const ClipTrack*>& rows, ImVec2 origin, Result& result)
{
	const ImVec2 mouse = ImGui::GetMousePos();
	const int row = int(std::floor((mouse.y - origin.y) / RowHeight()));
	const bool overRow = row >= 0 && row < int(rows.size());
	const bool overKeys = mouse.x >= left - keySize * 2;
	if (ImGui::IsItemHovered() && overRow && overKeys && press == Press::None)
	{
		if (const ClipKey* key = KeyAt(*rows[row], mouse.x))
		{
			ImGui::SetTooltip("%s   frame %d", key->kind == Kind::Event ? "Event" : key->track.c_str(), int(std::round(key->time * view.fps)));
		}
		else if (rows[row]->kind == Kind::Event && view.editable && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			time = Snap(Time(mouse.x), view);
			result.scrubbed = result.addEvent = true;
			return;
		}
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !dragging)
	{
		const ClipKey* key = overRow && overKeys ? KeyAt(*rows[row], mouse.x) : nullptr;
		if (key && !selected.contains(*key))
			selected = {*key};
		if (overRow)
			result.chosen = rows[row];
		result.menu = true;
	}
	if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		pressedAt = mouse;
		Click(rows, overRow ? row : -1, result);
	}
	if (press == Press::None)
		return;
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		if (press == Press::Key && view.editable && !selected.empty())
			MoveKeys(view, result);
		if (press == Press::Box)
			SelectBox(rows, origin);
		return;
	}
	// A click without a drag leaves only its key selected.
	if (press == Press::Key && !dragging && !ImGui::GetIO().KeyCtrl)
		selected = {grabbed};
	press = Press::None;
	dragging = false;
}

void ClipTimeline::Click(const std::vector<const ClipTrack*>& rows, int row, Result& result)
{
	const bool add = ImGui::GetIO().KeyCtrl;
	const float x = pressedAt.x;
	if (row >= 0)
		result.chosen = rows[row];
	if (x < left - keySize * 2)
	{
		press = Press::Name;
		return;
	}
	const ClipKey* key = row >= 0 ? KeyAt(*rows[row], x) : nullptr;
	if (!key)
	{
		press = Press::Box;
		kept = add ? selected : ClipKeys();
		selected = kept;
		return;
	}
	press = Press::Key;
	grabbed = *key;
	dragging = false;
	if (add && selected.contains(*key))
	{
		selected.erase(*key);
		press = Press::Name;
		return;
	}
	if (!add && !selected.contains(*key))
		selected.clear();
	selected.insert(*key);
	if (!add)
	{
		time = std::max(0.f, key->time);
		result.scrubbed = true;
	}
}

void ClipTimeline::MoveKeys(const View& view, Result& result)
{
	if (!dragging)
	{
		if (!ImGui::IsMouseDragging(ImGuiMouseButton_Left))
			return;
		dragging = true;
		firstTime = std::ranges::min_element(selected, {}, &ClipKey::time)->time;
		lastTime = std::ranges::max_element(selected, {}, &ClipKey::time)->time;
		result.drag = Drag::Started;
	}
	else
		result.drag = Drag::Moved;
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		result.drag = Drag::Cancelled;
		press = Press::Name;
		dragging = false;
		return;
	}
	// The grabbed key lands on a frame. The other keys keep their distance to it.
	const float moved = grabbed.time + (ImGui::GetMousePos().x - pressedAt.x) / pixels;
	const float delta = std::round(moved * view.fps) / view.fps - grabbed.time;
	const float low = std::min(0.f, -firstTime), high = std::max(0.f, view.length - lastTime);
	result.delta = std::clamp(delta, low, high);
	time = std::clamp(grabbed.time + result.delta, 0.f, view.length);
	result.scrubbed = true;
}

void ClipTimeline::SelectBox(const std::vector<const ClipTrack*>& rows, ImVec2 origin)
{
	if (!ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		return;
	const ImVec2 mouse = ImGui::GetMousePos();
	const ImVec2 low(std::min(mouse.x, pressedAt.x), std::min(mouse.y, pressedAt.y));
	const ImVec2 high(std::max(mouse.x, pressedAt.x), std::max(mouse.y, pressedAt.y));
	const float height = RowHeight();
	selected = kept;
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const float middle = origin.y + (i + .5f) * height;
		if (middle < low.y || middle > high.y)
			continue;
		for (const ClipKey& key : rows[i]->keys)
		{
			const float x = X(key.time);
			if (x >= low.x && x <= high.x)
				selected.insert(key);
		}
	}
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	draw.AddRectFilled(low, high, ImGui::GetColorU32(ImGuiCol_DragDropTarget, .15f));
	draw.AddRect(low, high, ImGui::GetColorU32(ImGuiCol_DragDropTarget));
}

void ClipTimeline::Reveal(const std::string& track)
{
	reveal = track;
}

float ClipTimeline::X(float seconds) const
{
	return left + (seconds - scroll) * pixels;
}

float ClipTimeline::Time(float x) const
{
	return scroll + (x - left) / pixels;
}
