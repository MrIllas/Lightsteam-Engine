#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "NumberField.h"
#include "VaultPlayback.h"
#include "AnimationWidgets.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	// Use familiar 1, 2, 5 intervals. Even long clips draw only the ticks that fit.
	int64_t TickStep(float pixels, float spacing)
	{
		int64_t step = 1;
		while (step * pixels < spacing)
		{
			if (2 * step * pixels >= spacing)
				return 2 * step;
			if (5 * step * pixels >= spacing)
				return 5 * step;
			step *= 10;
		}
		return step;
	}

	void DrawRuler(ImVec2 start, ImVec2 end, int frame, int last)
	{
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const float font = ImGui::GetFontSize();
		const float pixels = (end.x - start.x) / std::max(last, 1);
		const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const ImU32 tick = ImGui::GetColorU32(ImGuiCol_TextDisabled, .45f);
		const std::string label = std::to_string(last);
		const float spacing = ImGui::CalcTextSize(label.c_str()).x + font * .75f;
		const int64_t major = TickStep(pixels, spacing);
		int64_t minor = major;
		for (int divisions : {10, 5, 4, 2})
		{
			if (major % divisions == 0 && major * pixels / divisions >= 3.f)
			{
				minor = major / divisions;
				break;
			}
		}
		const float base = end.y - 3;
		auto xAt = [&](int64_t index)
		{
			return start.x + float(index) * pixels;
		};
		auto mark = [&](int64_t index)
		{
			const float x = xAt(index);
			const std::string number = std::to_string(index);
			const float width = ImGui::CalcTextSize(number.c_str()).x;
			draw->AddText({x - width * .5f, start.y + 3}, text, number.c_str());
			draw->AddLine({x, base - font * 1.15f}, {x, base}, text);
		};
		for (int64_t i = minor; i < last; i += minor)
		{
			if (i % major != 0 || end.x - xAt(i) < spacing)
				draw->AddLine({xAt(i), base - font * .55f}, {xAt(i), base}, tick);
		}
		mark(0);
		for (int64_t i = major; i < last; i += major)
		{
			if (end.x - xAt(i) >= spacing)
				mark(i);
		}
		if (last && end.x - start.x >= spacing)
			mark(last);

		const float x = xAt(frame);
		const float y = start.y + font + 5;
		const float half = font * .45f;
		const ImU32 orange = AnimationWidgets::accent;
		draw->AddRectFilled({x - 1, y + half}, {x + 1, end.y}, orange);
		draw->AddRectFilled({x - half, y}, {x + half, y + half}, orange);
		draw->AddTriangleFilled({x - half, y + half}, {x + half, y + half}, {x, y + 2 * half}, orange);
	}

	void DrawReadout(ImVec2 pos, float width, int frame, int last, float time, float length, double fps, bool stacked)
	{
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
		const std::string rate = std::format("{:.5g} fps", fps);
		std::string frames = std::format("Frame {} / {}", frame, last);
		std::string seconds = std::format("{:.2f} / {:.2f} s", time, length);
		if (ImGui::CalcTextSize(frames.c_str()).x > width)
			frames = std::format("Frame {}", frame);
		if (ImGui::CalcTextSize(seconds.c_str()).x > width)
			seconds = std::format("{:.2f} s", time);
		draw->AddText(pos, AnimationWidgets::accent, frames.c_str());
		if (stacked)
		{
			draw->AddText(pos + ImVec2(0, ImGui::GetTextLineHeightWithSpacing()), text, seconds.c_str());
			return;
		}
		const float right = width - ImGui::CalcTextSize(seconds.c_str()).x;
		draw->AddText(pos + ImVec2(right, 0), text, seconds.c_str());
		const float center = (width - ImGui::CalcTextSize(rate.c_str()).x) * .5f;
		if (center >= std::max(width - right, ImGui::CalcTextSize(frames.c_str()).x) + ImGui::GetStyle().ItemSpacing.x)
			draw->AddText(pos + ImVec2(center, 0), ImGui::GetColorU32(ImGuiCol_TextDisabled), rate.c_str());
	}

	bool FrameButton(const char* id, const char* tooltip, float width, int direction, bool jump, bool enabled)
	{
		ImGui::BeginDisabled(!enabled);
		const bool clicked = ImGui::Button(id, {width, ImGui::GetFrameHeight()});
		const ImVec2 center = (ImGui::GetItemRectMin() + ImGui::GetItemRectMax()) * .5f;
		const float size = std::min(width, ImGui::GetFontSize()) * .34f;
		const float dx = direction * size;
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		if (jump)
		{
			draw->AddLine(center + ImVec2(dx, -size), center + ImVec2(dx, size), color, 1.6f);
			draw->AddTriangleFilled(center + ImVec2(-dx, -size), center + ImVec2(dx * .6f, 0), center + ImVec2(-dx, size), color);
		}
		else
		{
			draw->AddLine(center + ImVec2(-dx * .5f, -size), center + ImVec2(dx * .5f, 0), color, 1.6f);
			draw->AddLine(center + ImVec2(dx * .5f, 0), center + ImVec2(-dx * .5f, size), color, 1.6f);
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", tooltip);
		return clicked;
	}

	void Transport(AssetVault::Playback& player, int last)
	{
		const int frame = player.Frame();
		const float width = ImGui::GetContentRegionAvail().x;
		const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
		const float side = std::max(1.f, std::min(ImGui::GetFrameHeight() * 1.25f, (width - 4 * gap) / 5));
		const float middle = std::min(side * 1.7f, width - 4 * (side + gap));
		if (FrameButton("##first", "Jump to start", side, -1, true, player.time > 0))
			player.SeekFrame(0);
		ImGui::SameLine(0, gap);
		if (FrameButton("##previous", "Previous frame", side, -1, false, player.time > 0))
			player.SeekFrame(frame - 1);
		ImGui::SameLine(0, gap);
		ImGui::BeginDisabled(last == 0);
		if (ImGui::Button("##playPause", {middle, ImGui::GetFrameHeight()}))
		{
			if (player.playing)
				player.SeekFrame(frame);
			else
			{
				if (frame == last)
					player.SeekFrame(0);
				player.playing = true;
			}
		}
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImVec2 center = (ImGui::GetItemRectMin() + ImGui::GetItemRectMax()) * .5f;
		const float r = ImGui::GetFontSize() * .36f;
		const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text);
		if (player.playing && last)
		{
			draw->AddRectFilled(center + ImVec2(-r * .8f, -r), center + ImVec2(-r * .25f, r), tint);
			draw->AddRectFilled(center + ImVec2(r * .25f, -r), center + ImVec2(r * .8f, r), tint);
		}
		else
			draw->AddTriangleFilled(center + ImVec2(-r * .7f, -r), center + ImVec2(r, 0), center + ImVec2(-r * .7f, r), tint);
		ImGui::SetItemTooltip("%s", player.playing ? "Pause" : "Play");
		ImGui::EndDisabled();
		ImGui::SameLine(0, gap);
		if (FrameButton("##next", "Next frame", side, 1, false, frame < last))
			player.SeekFrame(frame + 1);
		ImGui::SameLine(0, gap);
		if (FrameButton("##last", "Jump to end", side, 1, true, frame < last))
			player.SeekFrame(last);

		const float loop = ImGui::GetFrameHeight() + gap + ImGui::CalcTextSize("Loop").x;
		const float speed = ImGui::CalcTextSize("0.10x").x + 2 * ImGui::GetStyle().FramePadding.x;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		if (width >= 4 * (side + gap) + middle + loop + speed + 2 * spacing)
			ImGui::SameLine();
		ImGui::Checkbox("Loop", &player.loop);
		if (width >= loop + speed + spacing)
			ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		ImGui::SliderNumber("##speed", &player.speed, .1f, 3.f, "x", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Playback speed");
	}
}

void WindowVault::PlaybackTimeline()
{
	AssetVault::Playback& player = *mesh;
	const int last = player.LastFrame();
	const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
	const float font = ImGui::GetFontSize();
	const float inset = std::min(width * .25f, std::max(font, ImGui::CalcTextSize(std::to_string(last).c_str()).x * .5f + 4));
	const float length = player.Current()->length;
	const ImVec2 header = ImGui::GetCursorScreenPos();
	// Reserve the widest readout so the ruler stays still as the frame number grows.
	const std::string sample = std::format("Frame {} / {}  {:.2f} / {:.2f} s", last, last, length, length);
	const bool stacked = ImGui::CalcTextSize(sample.c_str()).x > width;
	ImGui::Dummy({width, font + (stacked ? ImGui::GetTextLineHeightWithSpacing() : 0.f)});
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 box(width, std::ceil(font * 3.65f));
	const ImVec2 start = origin + ImVec2(inset, 0);
	const ImVec2 end = origin + box - ImVec2(inset, 0);
	ImGui::InvisibleButton("##seek", box);
	if (last && (ImGui::IsItemHovered() || ImGui::IsItemActive()))
	{
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		const float fraction = std::clamp((ImGui::GetMousePos().x - start.x) / (end.x - start.x), 0.f, 1.f);
		const int frame = int(std::round(double(fraction) * last));
		if (ImGui::IsItemActive())
			player.SeekFrame(frame);
		else
			ImGui::SetTooltip("Frame %d", frame);
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(origin, origin + box, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
	Transport(player, last);
	const int frame = player.Frame();
	DrawReadout(header, width, frame, last, player.time, length, player.FrameRate(), stacked);
	DrawRuler(start, end, frame, last);
}
