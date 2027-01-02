#include "EmberActivity.h"
#include "Ember.h"
#include <utility>

namespace Ember
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		uint64_t Elapsed(Clock::time_point start, Clock::time_point end)
		{
			return std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
		}
	}

	Activity ActionActivity(std::string_view action)
	{
		static constexpr std::pair<std::string_view, Activity> actions[] = {{"screenshot", Activity::Camera},
			{"show_screenshot", Activity::Camera}, {"window", Activity::Interface}, {"deliver_file", Activity::Save},
			{"read_attachment", Activity::Research}, {"load_skill", Activity::Research}, {"search_web", Activity::Web},
			{"skill_file", Activity::Research}, {"investigate", Activity::Research}, {"search_docs", Activity::Research},
			{"spawn_agent", Activity::Delegate}, {"team", Activity::Delegate}, {"control_agent", Activity::Delegate},
			{"handoff", Activity::Delegate}, {"message_agent", Activity::Communicate}, {"share", Activity::Communicate},
			{"wait_team", Activity::Wait}, {"task_checklist", Activity::Plan}, {"generate_image", Activity::Paint},
			{"scene_camera", Activity::Camera}, {"new_scene", Activity::Construct}, {"open_scene", Activity::Assets},
			{"save_scene", Activity::Save}, {"game_state", Activity::Play}, {"play", Activity::Play}, {"pause", Activity::Play},
			{"stop", Activity::Play}, {"resume", Activity::Play}, {"tick", Activity::Play}, {"hierarchy", Activity::Search},
			{"organize_node", Activity::Place}, {"procedure", Activity::Construct}, {"create_prefab", Activity::Construct},
			{"place_prefab", Activity::Place}, {"apply_prefab", Activity::Save},
			{"inspect_prefab", Activity::Assets}, {"edit_prefab", Activity::Construct},
			{"place_ember", Activity::Place}, {"animation_editor", Activity::Animate}, {"animation", Activity::Animate}, {"audio", Activity::Audio},
			{"create_playlist", Activity::Audio}, {"ui", Activity::Interface}, {"create_node", Activity::Construct},
			{"select_node", Activity::Place}, {"rename_node", Activity::Place}, {"duplicate_node", Activity::Place},
			{"reparent_node", Activity::Place}, {"delete_node", Activity::Construct}, {"transform", Activity::Place},
			{"inspect", Activity::Search}, {"set_active", Activity::Configure}, {"add_component", Activity::Construct},
			{"physics", Activity::Physics}, {"remove_component", Activity::Construct}, {"camera", Activity::Camera},
			{"light", Activity::Lighting}, {"scene_lighting", Activity::Lighting}, {"scene_post_processing", Activity::Camera},
			{"bind_asset", Activity::Assets}, {"shaders", Activity::Shaders}, {"material", Activity::Materials},
			{"attach_script", Activity::Program}, {"script_field", Activity::Program}, {"script_enabled", Activity::Program},
			{"script_fields", Activity::Research},
			{"remove_script", Activity::Program}, {"vault_search", Activity::Search}, {"vault_inspect", Activity::Search},
			{"vault_import", Activity::Import}, {"import_from_vault", Activity::Import}, {"assets", Activity::Assets},
			{"create_folder", Activity::Assets}, {"create_skybox", Activity::Lighting}, {"create_render_texture", Activity::Materials},
			{"create_render_profile", Activity::Configure}, {"camera_asset", Activity::Camera}, {"create_material", Activity::Materials},
			{"texture", Activity::Materials}, {"import_asset", Activity::Import}, {"place_model", Activity::Place},
			{"move_asset", Activity::Assets}, {"delete_asset", Activity::Assets}, {"code_list", Activity::ReadCode},
			{"code_api", Activity::Research}, {"read_code", Activity::ReadCode}, {"create_script", Activity::Program},
			{"create_json", Activity::Program}, {"create_text", Activity::Write}, {"create_markdown", Activity::Write},
			{"create_shader", Activity::Shaders}, {"edit_code", Activity::Program}, {"save_code", Activity::Save},
			{"publish_scripts", Activity::Compile}, {"compile", Activity::Compile}, {"diagnostics", Activity::Debug}, {"logs", Activity::Debug},
			{"log_filter", Activity::Debug}, {"clear_logs", Activity::Debug}, {"search_archives", Activity::Search},
			{"read_archive", Activity::Research}, {"configuration", Activity::Configure}, {"project_settings", Activity::Configure},
			{"build", Activity::Build}, {"about", Activity::Research}};
		for (const std::pair<std::string_view, Ember::Activity>& nameEntry : actions)
		{
			const std::string_view& name = nameEntry.first;
			const Ember::Activity& animation = nameEntry.second;
			if (action == name)
				return animation;
		}
		return Activity::Think;
	}

	Activity PhaseActivity(RequestPhase phase, Activity fallback)
	{
		switch (phase)
		{
			case RequestPhase::WebResearch:
				return Activity::Web;
			case RequestPhase::CheckingPlan:
			case RequestPhase::PreparingAction:
				return Activity::Plan;
			case RequestPhase::Writing:
				return Activity::Write;
			case RequestPhase::Thinking:
				return Activity::Think;
			case RequestPhase::WaitingForImage:
			case RequestPhase::ReceivingImage:
				return Activity::Paint;
			default:
				return fallback;
		}
	}

	const char* ActivityName(Activity activity)
	{
		static constexpr const char* names[] = {"Thinking", "Planning tool calls", "Writing", "Programming", "Reading code", "Debugging",
			"Compiling", "Research", "Searching", "Scene edits", "Placement", "Physics", "Animation", "Materials", "Shaders", "Lighting",
			"Camera", "Audio", "UI design", "Image generation", "Assets", "Importing", "Saving", "Playtesting", "Review", "Settings",
			"Building", "Delegation", "Messaging", "Waiting", "Approval", "Error", "Success", "Web Research"};
		static_assert(std::size(names) == static_cast<size_t>(Activity::Count));
		return names[static_cast<size_t>(activity)];
	}

	void AddTimes(ActivityTimes& totals, const ActivityTimes& times)
	{
		for (size_t i = 0; i < times.size(); ++i)
		{
			totals[i] += times[i];
		}
	}

	void ActivityClock::Start(Activity next)
	{
		if (current == next)
			return;
		const std::chrono::steady_clock::time_point now = Clock::now();
		if (current != Activity::Count)
			totals[static_cast<size_t>(current)] += Elapsed(started, now);
		started = now;
		current = next;
	}

	void ActivityClock::Stop()
	{
		Start(Activity::Count);
	}

	ActivityTimes ActivityClock::Read() const
	{
		std::array<uint64_t, 34> result = totals;
		if (current != Activity::Count)
			result[static_cast<size_t>(current)] += Elapsed(started, Clock::now());
		return result;
	}

	void ActivityClock::Add(const ActivityTimes& times)
	{
		AddTimes(totals, times);
	}
}
