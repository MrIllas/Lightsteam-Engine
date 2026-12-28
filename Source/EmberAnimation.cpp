#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberAnimation.h"
#include "EmberChat.h"
#include "EditorTheme.h"
#include "ImGuiUtilities.h"
#include <cctype>
#include <cmath>
#include <utility>

namespace Ember
{
	Mascot::Pose Mascot::Assignment(std::string_view assignment)
	{
		static constexpr std::pair<std::string_view, Pose> subjects[] = {
			{"review", Pose::Review}, {"research", Pose::Research}, {"check", Pose::Review},
			{"test", Pose::Play}, {"debug", Pose::Debug}, {"animat", Pose::Animate},
			{"material", Pose::Materials}, {"shader", Pose::Shaders}, {"texture", Pose::Materials},
			{"physics", Pose::Physics}, {"collider", Pose::Physics}, {"camera", Pose::Camera},
			{"audio", Pose::Audio}, {"sound", Pose::Audio}, {"light", Pose::Lighting},
			{"ui ", Pose::Interface}, {"interface", Pose::Interface}, {"canvas", Pose::Interface},
			{"import", Pose::Import}, {"image", Pose::Paint}, {"asset", Pose::Assets},
			{"script", Pose::Program}, {"program", Pose::Program}, {"code", Pose::Program},
			{"c#", Pose::Program}, {"scene", Pose::Construct}, {"level", Pose::Construct},
			{"plan", Pose::Plan}, {"build", Pose::Build}, {"document", Pose::Write}
		};
		std::string subject(assignment.substr(0, 256));
		for (auto& c : subject) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		subject += ' ';
		for (auto& [word, animation] : subjects)
		{
			if (subject.find(word) != std::string::npos) return animation;
		}
		return Pose::Think;
	}

	Mascot::Pose Mascot::Current(const Conversation& chat, std::string_view status) const
	{
		if (status == "Done") return Pose::Success;
		if (status == "Failed") return Pose::Error;
		if (paused) return Pose::Wait;
		if (chat.Waiting()) return Pose::Approval;
		if (status == "Waiting" || status == "Queued") return Pose::Wait;
		if (chat.turns.empty()) return specialty;
		const auto& turn = chat.turns.back();
		if (!turn.error.empty()) return Pose::Error;
		if (turn.image) return Pose::Paint;
		if (chat.job)
		{
			return PhaseActivity(chat.job->GetActivity().phase, specialty);
		}
		if (turn.plan.Pending())
		{
			const auto& step = turn.plan.steps[turn.plan.next];
			if (turn.queuedForEditor || !step.waitingFor.empty()) return Pose::Wait;
			return ActionActivity(step.action);
		}
		if (chat.task || status == "Running") return specialty;
		return Pose::Success;
	}

	void Mascot::Update(const Conversation& chat, std::string_view status, std::string_view assignment)
	{
		if (assignment.empty() && chat.task)
		{
			for (const auto& item : chat.task->items)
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
				if (specialty == Pose::Think) specialty = Assignment(chat.worker->role);
			}
		}
		paused = status == "Paused" || status == "Cancelled" || status == "Closed" ||
			(chat.task && chat.task->state == Checklist::Paused && status != "Failed");
		auto next = Current(chat, status);
		const auto now = std::chrono::steady_clock::now();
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
			const auto& plan = chat.turns.back().plan;
			if (plan.next > previousStep && plan.next <= plan.steps.size())
			{
				const auto& step = plan.steps[plan.next - 1];
				if (step.state == Step::Failed) next = Pose::Error;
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
			if (now - changed < std::chrono::milliseconds(750)) return;
			if (hasPending) next = pending;
		}
		hasPending = false;
		if (pose != next || reset)
		{
			pose = next;
			changed = now;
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
		const auto atlas = variants ? ImGui::GetLabelIcon("Ember.Tasks") : 0;
		const auto texture = atlas ? atlas : ImGui::GetLabelIcon("Ember.Activity");
		auto* draw = ImGui::GetWindowDrawList();
		if (!texture)
		{
			draw->AddCircleFilled(pos + ImVec2(size, size) * .5f, size * .16f, ImGui::GetColorU32(ImGuiCol_TextLink));
			return;
		}

		const bool waiting = pose == Pose::Wait || pose == Pose::Approval;
		const double now = ImGui::GetTime() + (identity % 997u) / 997.0;
		const double rate = waiting ? 5.0 : 12.0;
		unsigned frame = static_cast<unsigned>(now * rate) % 12u;
		float y = 0;
		float height = 1;
		if (atlas)
		{
			if (paused) frame = 0;
			height = 1.f / static_cast<unsigned>(Pose::Count);
			y = static_cast<unsigned>(pose) * height;
		}
		else if (paused) frame = 8;
		else if (waiting) frame = 8 + static_cast<unsigned>(now * 3) % 4;
		else frame = static_cast<unsigned>(now * 12) % 8;

		pos = ImTrunc(pos);
		const auto side = std::round(size);
		const auto tint = ImGui::GetColorU32(ImVec4(1, 1, 1, paused ? .55f : 1.f));
		auto& platform = ImGui::GetPlatformIO();
		const bool nearest = platform.DrawCallback_SetSamplerNearest && platform.DrawCallback_SetSamplerLinear;
		if (nearest) draw->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
		draw->AddImage(texture, pos, pos + ImVec2(side, side), {frame / 12.f, y}, {(frame + 1) / 12.f, y + height}, tint);
		if (nearest) draw->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);

		if (pose == Pose::Error || pose == Pose::Success || pose == Pose::Approval)
		{
			auto color = EditorTheme::Warning;
			if (pose == Pose::Error) color = EditorTheme::Error;
			if (pose == Pose::Success) color = EditorTheme::Success;
			const auto corner = pos + ImVec2(side * .86f, side * .86f);
			draw->AddCircleFilled(corner, side * .12f + 1, ImGui::GetColorU32(ImGuiCol_WindowBg));
			draw->AddCircleFilled(corner, side * .12f, ImGui::GetColorU32(color));
		}
	}
}
