#include "AudioEditor.h"
#include "NumberField.h"
#include "ModuleAudio.h"
#include "WindowProjectSettings.h"
#include "GameTime.h"
#include "LSUUID.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>

using namespace AudioEditor;

bool AudioEditor::Settings(GameConfig& game)
{
	nlohmann::ordered_json data = Audio::DefaultMixer();
	data.update(game.audio);
	nlohmann::ordered_json original = data;
	auto integer = [&](const char* key, const char* label, int low, int high)
	{
		int value = data.at(key).get<int>();
		if (ImGui::InputInt(label, &value))
			data[key] = std::clamp(value, low, high);
	};
	ImGui::TextDisabled("Stereo output");
	integer("rate", "Sample rate (Hz)", 8000, 192000);
	integer("buffer", "Buffer (frames)", 64, 4096);
	integer("voices", "Active voices", 1, 1024);
	integer("virtualVoices", "Virtual voices", 0, 8192);
	Number(data, "doppler", "Doppler factor", 0, 5);
	Number(data, "speedOfSound", "Sound speed (m/s)", 1, 10000, 1);
	Number(data, "crossfade", "Crossfade (s)", 0, 60);
	Toggle(data, "muteOnFocusLoss", "Mute on focus loss");
	for (nlohmann::ordered_json& group : data["groups"])
		if (group.at("id") == "Master")
			Number(group, "volume", "Master volume", 0, 1);
	if (original == data)
		return false;
	game.audio = std::move(data);
	return true;
}

void AudioEditor::Diagnostics()
{
	nlohmann::ordered_json stats = Engine().Stats();
	ImGui::TextWrapped("Output  %s", stats.value("device", "").c_str());
	ImGui::Text("%d Hz   %d frames", stats.value("rate", 0), stats.value("buffer", 0));
	ImGui::Text("Mix  %.3f ms   %.1f%% of callback budget", stats.value("ms", 0.f), stats.value("cpu", 0.f));
	ImGui::Text("Missed buffer deadlines  %u", stats.value("overruns", 0u));
	ImGui::Text("Voices  %d active   %d virtual", stats.value("active", 0), stats.value("virtual", 0));
	ImGui::Text("Streams  %d   Cached clips  %d", stats.value("streams", 0), stats.value("clips", 0));
	ImGui::Text("Estimated decoded memory  %.2f MB", stats.value("memory", 0.) / 1048576.);
	ImGui::TextWrapped("Music  %s", stats.value("music", "").c_str());
}

WindowAudioMixer::WindowAudioMixer(WindowProjectSettings& settings) : Window(false), project(settings)
{
	name = "Audio Mixer";
}

const char* WindowAudioMixer::SettingsKey() const
{
	return "AudioMixer";
}

void WindowAudioMixer::Sync()
{
	if (GameTime::IsStopped() && keep)
	{
		keep = false;
		if (kept.is_object() && project.loaded)
		{
			project.settings.game.audio = std::move(kept);
			project.dirty = true;
		}
	}
}

namespace
{
	void Level(float gain, float height)
	{
		ImVec2 p = ImGui::GetCursorScreenPos();
		float db = 20 * std::log10(std::max(.0001f, gain));
		float y = std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(p, {p.x + 7, p.y + height}, IM_COL32(23, 26, 31, 255));
		ImU32 tint = IM_COL32(71, 204, 148, 255);
		if (gain >= 1)
			tint = IM_COL32(255, 75, 58, 255);
		else if (gain > .7f)
			tint = IM_COL32(255, 197, 78, 255);
		list->AddRectFilled({p.x, p.y + height * (1 - y)}, {p.x + 7, p.y + height}, tint);
		ImGui::Dummy({7, height});
	}

	void Route(Json& group, const Json& groups)
	{
		if (group.at("id") == "Master")
			return;
		std::string parent = group.at("parent");
		for (const nlohmann::ordered_json& item : groups)
			if (item.at("id") == group.at("parent"))
				parent = item.at("name");
		if (ImGui::BeginCombo("Output", parent.c_str()))
		{
			for (const nlohmann::ordered_json& item : groups)
			{
				if (item.at("id") == group.at("id"))
					continue;
				if (ImGui::Selectable(item.value("name", "").c_str(), group.at("parent") == item.at("id")))
					group["parent"] = item.at("id");
			}
			ImGui::EndCombo();
		}
	}

	void ApplySnapshot(Json& groups, const Json& snapshot)
	{
		for (nlohmann::ordered_json& group : groups)
		{
			for (const nlohmann::ordered_json& saved : snapshot.at("groups"))
			{
				if (group.at("id") != saved.at("id"))
					continue;
				for (const char* key : {"volume", "mute", "solo", "effects"})
					group[key] = saved.at(key);
			}
		}
	}
}

void WindowAudioMixer::AddGroup(Json& groups)
{
	std::string id = LS_UUID::Generate();
	std::string title = "Group " + std::to_string(groups.size() - 5);
	while (std::ranges::any_of(groups, [&](nlohmann::ordered_json& g)
	{
		return g.at("name") == title;
	}))
		title += " Copy";
	nlohmann::ordered_json group = Audio::DefaultMixer().at("groups").at(1);
	group["id"] = id;
	group["name"] = title;
	group["parent"] = selected;
	groups.push_back(group);
	selected = id;
}

void WindowAudioMixer::Strip(Json& groups, Json& group, const Json& meters, float height)
{
	std::string id = group.at("id");
	ImGui::PushID(id.c_str());
	ImGui::BeginGroup();
	if (ImGui::Selectable(group.value("name", "").c_str(), id == selected, 0, {92, ImGui::GetFrameHeight()}))
		selected = id;
	if (id != "Master" && ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload("MixerGroup", id.c_str(), id.size() + 1);
		ImGui::TextUnformatted(group.value("name", "").c_str());
		ImGui::EndDragDropSource();
	}
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("MixerGroup"))
		{
			for (nlohmann::ordered_json& other : groups)
				if (other.at("id") == static_cast<const char*>(p->Data))
					other["parent"] = id;
		}
		ImGui::EndDragDropTarget();
	}
	Toggle(group, "mute", "M");
	ImGui::SetItemTooltip("Mute");
	ImGui::SameLine();
	Toggle(group, "solo", "S");
	ImGui::SetItemTooltip("Solo");
	float db = 20.f * std::log10(std::max(.0001f, group.value("volume", 1.f)));
	if (ImGui::VSliderFloat("##fader", {44, height}, &db, -80.f, 12.f, "%.1f"))
		group["volume"] = db <= -80 ? 0.f : std::pow(10.f, db / 20.f);
	nlohmann::ordered_json level = meters.value(id, Json::array({0.f, 0.f}));
	ImGui::SameLine(0, 5);
	Level(level[0], height);
	ImGui::SameLine(0, 2);
	Level(level[1], height);
	ImGui::Text("%.1f dB", db);
	if (level[0] >= 1 || level[1] >= 1)
		ImGui::TextColored({1, .34f, .22f, 1}, "CLIP");
	ImGui::EndGroup();
	ImGui::PopID();
}

void WindowAudioMixer::Inspector(Json& groups)
{
	for (size_t i = 0; i < groups.size(); ++i)
	{
		nlohmann::ordered_json& group = groups.at(i);
		if (group.at("id") != selected)
			continue;
		ImGui::SeparatorText("Group");
		std::string label = group.value("name", "");
		if (ImGui::InputText("Name", &label, ImGuiInputTextFlags_EnterReturnsTrue))
			group["name"] = label;
		Route(group, groups);
		Effects(group["effects"]);
		if (i > 0)
		{
			if (ImGui::SmallButton("Move left") && i > 1)
				std::swap(groups[i], groups[i - 1]);
			ImGui::SameLine();
			if (ImGui::SmallButton("Move right") && i + 1 < groups.size())
				std::swap(groups[i], groups[i + 1]);
		}
		if (selected != "Master" && selected != "Music" && selected != "UI" && selected != "SFX" && selected != "Ambience" &&
			selected != "Voice" && ImGui::Button("Remove group"))
		{
			for (nlohmann::ordered_json& g : groups)
				if (g.at("parent") == selected)
					g["parent"] = "Master";
			groups.erase(i);
			selected = "Master";
		}
		break;
	}
}

void WindowAudioMixer::Snapshots(Json& snapshots, Json& groups, bool playing)
{
	ImGui::SeparatorText("Snapshots");
	ImGui::InputText("Name", &snapshot);
	ImGui::BeginDisabled(snapshot.empty());
	if (ImGui::Button("Save snapshot"))
	{
		std::vector<nlohmann::ordered_json>& list = snapshots.get_ref<Json::array_t&>();
		std::erase_if(list, [&](nlohmann::ordered_json& item)
		{
			return item.at("name") == snapshot;
		});
		snapshots.push_back({{"name", snapshot}, {"groups", groups}});
	}
	ImGui::EndDisabled();
	ImGui::DragNumber("Seconds", &duration, .01f, 0, 60, "", ImGuiSliderFlags_AlwaysClamp);
	static const char* curves[] = {"Linear", "Smooth", "EaseIn", "EaseOut"};
	ImGui::Combo("Easing", &easing, curves, 4);
	for (size_t i = 0; i < snapshots.size(); ++i)
	{
		nlohmann::ordered_json& item = snapshots.at(i);
		ImGui::PushID(int(i));
		if (ImGui::Button(playing ? "Transition" : "Apply"))
		{
			if (playing)
				Engine().Command(nullptr, "snapshot", {{"name", item.at("name")}, {"seconds", duration}, {"curve", curves[easing]}});
			else
				ApplySnapshot(groups, item);
		}
		ImGui::SameLine();
		ImGui::TextUnformatted(item.value("name", "").c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton("Delete"))
			snapshots.erase(i);
		ImGui::PopID();
	}
}

void WindowAudioMixer::Draw(Json& data, bool playing)
{
	nlohmann::ordered_json& groups = data.at("groups");
	const nlohmann::ordered_json meters = Engine().Stats().at("meters");
	if (ImGui::Button("+ Group"))
		AddGroup(groups);
	if (playing)
	{
		ImGui::SameLine();
		ImGui::Checkbox("Keep on Stop", &keep);
	}
	ImGui::SameLine();
	ImGui::TextDisabled("Drag a strip name onto its output group");
	float height = std::clamp(ImGui::GetContentRegionAvail().y * .36f, 90.f, 280.f);
	ImGui::BeginChild("Channels", {0, height + 140}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
	for (nlohmann::ordered_json& group : groups)
	{
		if (&group != &groups.front())
			ImGui::SameLine(0, 10);
		Strip(groups, group, meters, height);
	}
	ImGui::EndChild();
	ImGui::BeginChild("Inspector", {std::max(160.f, ImGui::GetContentRegionAvail().x * .5f), 0}, ImGuiChildFlags_Borders);
	Inspector(groups);
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild("Snapshots", {0, 0}, ImGuiChildFlags_Borders);
	Snapshots(data.at("snapshots"), groups, playing);
	ImGui::EndChild();
}

void WindowAudioMixer::Update()
{
	if (BeginWindow() && project.loaded)
	{
		if (!message.empty())
			ImGui::TextWrapped("%s", message.c_str());
		const bool playing = !GameTime::IsStopped();
		nlohmann::ordered_json config = Audio::DefaultMixer();
		if (playing)
			config = Engine().Mixer();
		else
			config.update(project.settings.game.audio);
		nlohmann::ordered_json old = config;
		Draw(config, playing);
		try
		{
			if (old != config)
			{
				Audio::ValidateMixer(config);
				if (playing || Engine().preview)
					Engine().SetMixer(config);
				if (!playing)
				{
					project.settings.game.audio = config;
					project.dirty = true;
				}
				message.clear();
			}
			if (keep && playing)
				kept = config;
		}
		catch (const std::exception& e)
		{
			message = e.what();
			selected = "Master";
		}
	}
	ImGui::End();
}
