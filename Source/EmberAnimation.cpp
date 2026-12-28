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
	Mascot::Pose Mascot::Action(std::string_view action)
	{
		static constexpr std::pair<std::string_view, Pose> actions[] = {
			{"screenshot", Pose::Camera}, {"show_screenshot", Pose::Camera}, {"window", Pose::Interface},
			{"deliver_file", Pose::Save}, {"read_attachment", Pose::Research}, {"load_skill", Pose::Research},
			{"skill_file", Pose::Research}, {"investigate", Pose::Research}, {"search_docs", Pose::Research},
			{"spawn_agent", Pose::Delegate}, {"team", Pose::Delegate}, {"control_agent", Pose::Delegate},
			{"handoff", Pose::Delegate}, {"message_agent", Pose::Communicate}, {"share", Pose::Communicate},
			{"wait_team", Pose::Wait}, {"task_checklist", Pose::Plan}, {"generate_image", Pose::Paint},
			{"scene_camera", Pose::Camera}, {"new_scene", Pose::Construct}, {"open_scene", Pose::Assets},
			{"save_scene", Pose::Save}, {"game_state", Pose::Play}, {"play", Pose::Play}, {"pause", Pose::Play},
			{"stop", Pose::Play}, {"resume", Pose::Play}, {"tick", Pose::Play}, {"hierarchy", Pose::Search},
			{"organize_node", Pose::Place}, {"procedure", Pose::Construct}, {"create_ui_prefab", Pose::Interface},
			{"place_ember", Pose::Place}, {"animation", Pose::Animate}, {"audio", Pose::Audio},
			{"create_playlist", Pose::Audio}, {"ui", Pose::Interface}, {"create_node", Pose::Construct},
			{"select_node", Pose::Place}, {"rename_node", Pose::Place}, {"duplicate_node", Pose::Place},
			{"reparent_node", Pose::Place}, {"delete_node", Pose::Construct}, {"transform", Pose::Place},
			{"inspect", Pose::Search}, {"set_active", Pose::Configure}, {"add_component", Pose::Construct},
			{"physics", Pose::Physics}, {"remove_component", Pose::Construct}, {"camera", Pose::Camera},
			{"light", Pose::Lighting}, {"scene_lighting", Pose::Lighting}, {"bind_asset", Pose::Assets},
			{"shaders", Pose::Shaders}, {"material", Pose::Materials}, {"attach_script", Pose::Program},
			{"script_field", Pose::Program}, {"script_enabled", Pose::Program}, {"remove_script", Pose::Program},
			{"vault_search", Pose::Search}, {"vault_inspect", Pose::Search}, {"vault_import", Pose::Import},
			{"import_from_vault", Pose::Import}, {"assets", Pose::Assets}, {"create_folder", Pose::Assets},
			{"create_skybox", Pose::Lighting}, {"create_render_texture", Pose::Materials},
			{"create_render_profile", Pose::Configure}, {"camera_asset", Pose::Camera},
			{"create_material", Pose::Materials}, {"texture", Pose::Materials}, {"import_asset", Pose::Import},
			{"place_model", Pose::Place}, {"move_asset", Pose::Assets}, {"delete_asset", Pose::Assets},
			{"code_list", Pose::ReadCode}, {"code_api", Pose::Research}, {"read_code", Pose::ReadCode},
			{"create_script", Pose::Program}, {"create_json", Pose::Program}, {"create_text", Pose::Write},
			{"create_markdown", Pose::Write}, {"create_shader", Pose::Shaders}, {"edit_code", Pose::Program},
			{"save_code", Pose::Save}, {"publish_scripts", Pose::Compile}, {"compile", Pose::Compile},
			{"diagnostics", Pose::Debug}, {"logs", Pose::Debug}, {"log_filter", Pose::Debug},
			{"clear_logs", Pose::Debug}, {"search_archives", Pose::Search}, {"read_archive", Pose::Research},
			{"configuration", Pose::Configure}, {"project_settings", Pose::Configure},
			{"build", Pose::Build}, {"about", Pose::Research}
		};
		for (auto& [name, animation] : actions)
		{
			if (action == name) return animation;
		}
		return Pose::Think;
	}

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
			switch (chat.job->GetActivity().phase)
			{
				case RequestPhase::CheckingPlan:
				case RequestPhase::PreparingAction: return Pose::Plan;
				case RequestPhase::Writing: return Pose::Write;
				case RequestPhase::Thinking: return Pose::Think;
				case RequestPhase::WaitingForImage:
				case RequestPhase::ReceivingImage: return Pose::Paint;
				default: return specialty;
			}
		}
		if (turn.plan.Pending())
		{
			const auto& step = turn.plan.steps[turn.plan.next];
			if (turn.queuedForEditor || !step.waitingFor.empty()) return Pose::Wait;
			return Action(step.action);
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
					pending = Action(step.action);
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
