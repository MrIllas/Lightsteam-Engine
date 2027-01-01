#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberAnimation.h"
#include "EmberChat.h"
#include "EditorTheme.h"
#include "Tools/ImGuiUtilities.h"
#include <cctype>
#include <cmath>
#include <utility>

namespace Ember
{
	Mascot::Pose Mascot::Assignment(std::string_view assignment)
	{
		static constexpr std::pair<std::string_view, Pose> subjects[] = {{"review", Pose::Review}, {"research", Pose::Research},
			{"check", Pose::Review}, {"test", Pose::Play}, {"debug", Pose::Debug}, {"animat", Pose::Animate}, {"material", Pose::Materials},
			{"shader", Pose::Shaders}, {"texture", Pose::Materials}, {"physics", Pose::Physics}, {"collider", Pose::Physics},
			{"camera", Pose::Camera}, {"audio", Pose::Audio}, {"sound", Pose::Audio}, {"light", Pose::Lighting}, {"ui ", Pose::Interface},
			{"interface", Pose::Interface}, {"canvas", Pose::Interface}, {"import", Pose::Import}, {"image", Pose::Paint},
			{"asset", Pose::Assets}, {"script", Pose::Program}, {"program", Pose::Program}, {"code", Pose::Program}, {"c#", Pose::Program},
			{"scene", Pose::Construct}, {"level", Pose::Construct}, {"plan", Pose::Plan}, {"build", Pose::Build}, {"document", Pose::Write}};
		std::string subject(assignment.substr(0, 256));
		for (char& c : subject)
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		subject += ' ';
		for (const std::pair<std::string_view, Ember::Activity>& wordEntry : subjects)
		{
			const std::string_view& word = wordEntry.first;
			const Ember::Activity& animation = wordEntry.second;
			if (subject.find(word) != std::string::npos)
				return animation;
		}
		return Pose::Think;
	}

	Mascot::Pose Mascot::Current(const Conversation& chat, std::string_view status) const
	{
		if (status == "Done")
			return Pose::Success;
		if (status == "Failed")
			return Pose::Error;
		if (paused)
			return Pose::Wait;
		if (chat.Waiting())
			return Pose::Approval;
		if (status == "Waiting" || status == "Queued")
			return Pose::Wait;
		if (chat.turns.empty())
			return specialty;
		const Ember::Turn& turn = chat.turns.back();
		if (!turn.error.empty())
			return Pose::Error;
		if (turn.image)
			return Pose::Paint;
		if (chat.job)
		{
			return PhaseActivity(chat.job->GetActivity().phase, specialty);
		}
		if (turn.plan.Pending())
		{
			const Ember::Step& step = turn.plan.steps[turn.plan.next];
			if (turn.queuedForEditor || !step.waitingFor.empty())
				return Pose::Wait;
			return ActionActivity(step.action);
		}
		if (chat.task || status == "Running")
			return specialty;
		return Pose::Success;
	}

	void Mascot::Update(const Conversation& chat, std::string_view status, std::string_view assignment)
	{
		if (assignment.empty() && chat.task)
		{
			for (const Ember::Objective& item : chat.task->items)
			{
				if (item.status == "working")
				{
					assignment = item.label;
					break;
				}
			}
		}
		if (assignment != lastAssignment)
		{
			lastAssignment = assignment;
			specialty = Assignment(assignment);
			if (chat.worker && specialty == Pose::Think)
			{
				specialty = Assignment(chat.worker->specialty);
				if (specialty == Pose::Think)
					specialty = Assignment(chat.worker->role);
			}
		}
		paused = status == "Paused" || status == "Cancelled" || status == "Closed" ||
			(chat.task && chat.task->state == Checklist::Paused && status != "Failed");
		Ember::Activity next = Current(chat, status);
		const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
		const bool reset = chat.turns.size() != previousTurn;
		if (reset)
		{
			previousTurn = chat.turns.size();
			previousStep = 0;
			hasPending = false;
		}
		// A synchronous edit can start and finish between two draws. Keep just the
		// latest such edit, never a backlog that lags behind a fast editor plan.
		if (!chat.turns.empty())
		{
			const Ember::Plan& plan = chat.turns.back().plan;
			if (plan.next > previousStep && plan.next <= plan.steps.size())
			{
				const Ember::Step& step = plan.steps[plan.next - 1];
				if (step.state == Step::Failed)
					next = Pose::Error;
				if (step.state == Step::Done)
				{
					pending = ActionActivity(step.action);
					hasPending = pending != pose;
				}
			}
			previousStep = plan.next;
		}
		const bool urgent = paused || next == Pose::Approval || next == Pose::Error || next == Pose::Success;
		if (!urgent && !reset)
		{
			if (now - changed < std::chrono::milliseconds(750))
				return;
			if (hasPending)
				next = pending;
		}
		hasPending = false;
		if (pose != next || reset)
		{
			pose = next;
			changed = now;
		}
	}

	// The existing Search frames supply the flame, eyes and hand. Center the globe on
	// the moving lens and scroll a pixel map across its curved surface in 12 steps.
	static void DrawWebGlobe(ImDrawList& draw, ImVec2 pos, float side, unsigned frame, unsigned sprite)
	{
		static constexpr int centers[][2] = {{19, 19}, {21, 19}, {22, 18}, {23, 17}, {22, 16}, {21, 15}, {19, 15}};
		static constexpr std::string_view land[] = {".....###..........###...", ".######..##..#########..", "########....###########.",
			"..#####.....##.######...", "...##......#####..#.#...", "....###....#####....#...", ".....####....###.....##.",
			".....###.....##....####.", ".....##.......#....##...", ".....#..................", "...###....#######...##.."};
		const int (&center)[2] = centers[sprite];
		const auto pixel = [&](int x, int y, ImU32 color)
		{
			const ImVec2 a = pos + ImVec2(float(center[0] + x), float(center[1] + y)) * (side / 32);
			const ImVec2 b = a + ImVec2(side / 32, side / 32);
			draw.AddRectFilled(ImTrunc(a + ImVec2(.5f, .5f)), ImTrunc(b + ImVec2(.5f, .5f)), color);
		};
		for (int y = -6; y <= 6; ++y)
		{
			for (int x = -6; x <= 6; ++x)
			{
				const int r = x * x + y * y;
				if (r > 43)
					continue;
				const int longitude = int(std::round(3.8f * std::atan2(float(x), std::sqrt(float(44 - r)))));
				const bool ground = land[(y + 6) * 10 / 12][(longitude + 24 + frame * 2) % 24] == '#';
				const bool shadow = x + y > 3 || r > 35;
				ImU32 color = shadow ? IM_COL32(19, 79, 159, 255) : IM_COL32(33, 161, 244, 255);
				if (ground)
					color = shadow ? IM_COL32(29, 154, 102, 255) : IM_COL32(130, 227, 102, 255);
				if (x + y < -6)
					color = IM_COL32(170, 241, 255, 255);
				pixel(x, y, color);
			}
		}
		if (side < 23)
			return;
		const int cx = 3 + int(frame / 4);
		for (int y = -3; y <= 3; ++y)
		{
			for (int x = -3; x <= 3; ++x)
			{
				const int r = x * x + y * y;
				if (r >= 7 && r <= 12)
					pixel(cx + x, y + 3, IM_COL32(252, 240, 197, 255));
				if (r < 7)
					pixel(cx + x, y + 3, IM_COL32(203, 250, 255, 115));
			}
		}
		pixel(cx - 1, 2, IM_COL32_WHITE);
		for (int i = 3; i <= 5 && center[0] + cx + i < 32; ++i)
		{
			pixel(cx + i, 3 + i, IM_COL32(255, 178, 85, 255));
			pixel(cx + i - 1, 3 + i, IM_COL32(96, 51, 37, 255));
		}
	}

	void Mascot::DrawActivity(Activity activity, ImVec2 pos, float size)
	{
		Mascot icon;
		icon.pose = activity;
		icon.Draw(pos, size, true);
	}

	void Mascot::Draw(ImVec2 pos, float size, bool variants, unsigned identity) const
	{
		const ImTextureID atlas = variants ? ImGui::GetLabelIcon("Ember.Tasks") : 0;
		const ImTextureID texture = atlas ? atlas : ImGui::GetLabelIcon("Ember.Activity");
		ImDrawList* draw = ImGui::GetWindowDrawList();
		if (!texture)
		{
			draw->AddCircleFilled(pos + ImVec2(size, size) * .5f, size * .16f, ImGui::GetColorU32(ImGuiCol_TextLink));
			return;
		}

		const bool waiting = pose == Pose::Wait || pose == Pose::Approval;
		const double now = ImGui::GetTime() + (identity % 997u) / 997.0;
		const double rate = waiting ? 5.0 : 12.0;
		unsigned frame = static_cast<unsigned>(now * rate) % 12u;
		const unsigned webFrame = frame;
		float y = 0;
		float height = 1;
		if (atlas)
		{
			if (paused)
				frame = 0;
			constexpr unsigned int rows = static_cast<unsigned>(Pose::Success) + 1;
			height = 1.f / rows;
			if (pose == Pose::Web && frame > 6)
				frame = 12 - frame;
			y = static_cast<unsigned>(pose == Pose::Web ? Pose::Search : pose) * height;
		}
		else if (paused)
			frame = 8;
		else if (waiting)
			frame = 8 + static_cast<unsigned>(now * 3) % 4;
		else
			frame = static_cast<unsigned>(now * 12) % 8;

		pos = ImTrunc(pos);
		const float side = std::round(size);
		const ImU32 tint = ImGui::GetColorU32(ImVec4(1, 1, 1, paused ? .55f : 1.f));
		ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
		const bool nearest = platform.DrawCallback_SetSamplerNearest && platform.DrawCallback_SetSamplerLinear;
		if (nearest)
			draw->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
		draw->AddImage(texture, pos, pos + ImVec2(side, side), {frame / 12.f, y}, {(frame + 1) / 12.f, y + height}, tint);
		if (nearest)
			draw->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
		if (atlas && pose == Pose::Web)
			DrawWebGlobe(*draw, pos, side, webFrame, frame);

		if (pose == Pose::Error || pose == Pose::Success || pose == Pose::Approval)
		{
			ImVec4 color = EditorTheme::Warning;
			if (pose == Pose::Error)
				color = EditorTheme::Error;
			if (pose == Pose::Success)
				color = EditorTheme::Success;
			const ImVec2 corner = pos + ImVec2(side * .86f, side * .86f);
			draw->AddCircleFilled(corner, side * .12f + 1, ImGui::GetColorU32(ImGuiCol_WindowBg));
			draw->AddCircleFilled(corner, side * .12f, ImGui::GetColorU32(color));
		}
	}
}
