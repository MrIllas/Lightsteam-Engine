#include "AudioEditor.h"
#include "ModuleAudio.h"
#include "Application.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ComponentTransform.h"
#include "PlayerAPI.h"
#include "WindowCodeEditor.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

using Audio::Json;

ModuleAudio& AudioEditor::Engine()
{
	return *ScriptUI::Scene().app->audio;
}

void AudioEditor::Number(Json& data, const char* key, const char* label, float min, float max, float speed)
{
	float value = data.value(key, 0.f);
	if (ImGui::DragFloat(label, &value, speed, min, max, "%.3f", ImGuiSliderFlags_AlwaysClamp)) data[key] = value;
}

void AudioEditor::Toggle(Json& data, const char* key, const char* label)
{
	bool value = data.value(key, false);
	if (ImGui::Checkbox(label, &value)) data[key] = value;
}

void AudioEditor::Choice(Json& data, const char* key, const char* label, std::initializer_list<const char*> choices)
{
	auto value = data.value(key, "");
	if (ImGui::BeginCombo(label, value.c_str()))
	{
		for (auto* choice : choices)
			if (ImGui::Selectable(choice, value == choice)) data[key] = choice;
		ImGui::EndCombo();
	}
}

bool AudioEditor::Pick(const char* label, Json& value, RESOURCE_TYPE type)
{
	auto* pool = ResourceProperties::Instance();
	std::string id = value.is_string() ? value.get<std::string>() : "";
	auto* current = pool->Find<Resource>(id.c_str());
	auto title = current ? current->GetName() : id.empty() ? "None" : "Missing asset";
	bool changed = false;
	if (ImGui::BeginCombo(label, title.c_str()))
	{
		if (ImGui::Selectable("None", id.empty()))
		{
			value = "";
			changed = true;
		}
		for (const auto& [key, resource] : pool->resources)
		{
			if (!resource || resource->GetType() != type) continue;
			if (ImGui::Selectable((resource->GetAssetsFile() + "##" + key).c_str(), key == id))
			{
				value = key;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	if (ImGui::BeginDragDropTarget())
	{
		if (auto p = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			auto key = static_cast<const char*>(p->Data);
			auto* asset = pool->Find<Resource>(key);
			if (asset && asset->GetType() == type)
			{
				value = key;
				changed = true;
			}
		}
		ImGui::EndDragDropTarget();
	}
	if (current) ImGui::SetItemTooltip("%s", current->GetAssetsFile().c_str());
	return changed;
}

void AudioEditor::Effects(Json& effects)
{
	ImGui::BeginDisabled(effects.size() >= 32);
	if (ImGui::Button("Add effect")) ImGui::OpenPopup("Audio effects");
	ImGui::EndDisabled();
	if (ImGui::BeginPopup("Audio effects"))
	{
		for (auto kind : {"Low Pass", "High Pass", "Reverb", "Echo", "Distortion", "Compressor"})
			if (ImGui::MenuItem(kind)) effects.push_back(Audio::Effect(kind));
		ImGui::EndPopup();
	}
	for (size_t i = 0; i < effects.size(); ++i)
	{
		auto& fx = effects[i];
		auto kind = fx.value("type", "");
		ImGui::PushID(int(i));
		bool open = ImGui::TreeNodeEx(kind.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
		if (open)
		{
			Toggle(fx, "bypass", "Bypass");
			Number(fx, "mix", "Wet", 0, 1);
			if (kind == "Low Pass" || kind == "High Pass") Number(fx, "frequency", "Cutoff (Hz)", 10, 22000, 5);
			if (kind == "Echo" || kind == "Reverb")
			{
				Number(fx, "delay", "Delay (s)", .005f, 1, .001f);
				Number(fx, "feedback", "Feedback", 0, .96f);
			}
			if (kind == "Distortion") Number(fx, "drive", "Drive", 1, 50);
			if (kind == "Compressor")
			{
				Number(fx, "threshold", "Threshold", .001f, 1);
				Number(fx, "ratio", "Ratio", 1, 32);
			}
			if (ImGui::SmallButton("Up") && i) std::swap(effects[i], effects[i - 1]);
			ImGui::SameLine();
			if (ImGui::SmallButton("Down") && i + 1 < effects.size()) std::swap(effects[i], effects[i + 1]);
			ImGui::SameLine();
			if (ImGui::SmallButton("Remove")) effects.erase(i);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
}

namespace
{
	void Curve(Json& points)
	{
		auto p = ImGui::GetCursorScreenPos();
		ImVec2 size{std::max(32.f, ImGui::GetContentRegionAvail().x), 108};
		ImGui::InvisibleButton("Attenuation curve", size);
		auto* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(p, {p.x + size.x, p.y + size.y}, ImGui::GetColorU32(ImGuiCol_FrameBg), 4);
		auto at = [&](const Json& value)
		{
			return ImVec2(p.x + size.x * value.at(0).get<float>(), p.y + size.y * (1 - value.at(1).get<float>()));
		};
		auto m = ImGui::GetMousePos();
		float x = std::clamp((m.x - p.x) / size.x, 0.f, 1.f);
		float y = std::clamp(1 - (m.y - p.y) / size.y, 0.f, 1.f);
		int hit = -1;
		for (size_t i = 0; i < points.size(); ++i)
		{
			auto pos = at(points[i]);
			if (i) list->AddLine(at(points[i - 1]), pos, ImGui::GetColorU32(ImGuiCol_PlotLines), 2);
			list->AddCircleFilled(pos, 4, ImGui::GetColorU32(ImGuiCol_Text));
			if (std::hypot(m.x - pos.x, m.y - pos.y) < 9) hit = int(i);
		}
		auto* storage = ImGui::GetStateStorage();
		auto key = ImGui::GetID("moving point");
		if (ImGui::IsItemActivated()) storage->SetInt(key, hit);
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && hit < 0 && x > 0 && x < 1)
		{
			auto it = std::find_if(points.begin(), points.end(), [&](const Json& point) { return point[0] > x; });
			points.insert(it, Json::array({x, y}));
		}
		if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(1) && hit > 0 && hit + 1 < int(points.size()))
			points.erase(size_t(hit));
		int index = storage->GetInt(key, -1);
		if (ImGui::IsItemActive() && index > 0 && index + 1 < int(points.size()))
		{
			float low = points[index - 1][0].get<float>() + .0001f;
			float high = points[index + 1][0].get<float>() - .0001f;
			if (low <= high) points[index][0] = std::clamp(x, low, high);
			points[index][1] = y;
		}
		ImGui::SetItemTooltip("Double-click to add a point. Drag to move. Right-click to remove.");
	}

	void Bindings(Json& events, bool music)
	{
		if (!ImGui::TreeNode("Events")) return;
		for (auto name : {"OnPlay", "OnPause", "OnResume", "OnStop", "OnFinished", "OnLoop", "OnTrackChanged", "OnPlaylistFinished"})
		{
			if (!music && (std::string_view(name) == "OnTrackChanged" || std::string_view(name) == "OnPlaylistFinished")) continue;
			auto entry = events.value(name, Json::object());
			std::string method = entry.value("method", "");
			if (ImGui::InputText(name, &method))
			{
				if (method.empty()) events.erase(name);
				else events[name] = {{"target", ""}, {"method", method}};
			}
			ImGui::SetItemTooltip("Public method with no arguments on this GameObject");
		}
		ImGui::TreePop();
	}
}

void AudioEditor::Fields(CO_TYPE type, Json& item, GameObject* owner)
{
	if (type == AUDIO_LISTENER)
	{
		Toggle(item, "overrideCamera", "Override camera listener");
		return;
	}
	bool music = type == MUSIC_PLAYER;
	if (Pick("Clip", item["clip"]) && music) item["playlist"] = "";
	if (music && Pick("Playlist", item["playlist"], RESOURCE_TYPE::AUDIO_PLAYLIST)) item["clip"] = "";
	Toggle(item, "playOnAwake", "Play On Awake");
	Toggle(item, "loop", "Loop");
	Number(item, "volume", "Volume", 0, 1);
	if (music)
	{
		Toggle(item, "persistent", "Persist across scenes");
		Number(item, "fade", "Fade (s)", -1, 60);
		ImGui::SetItemTooltip("-1 uses the project crossfade");
	}
	else
	{
		auto mixer = Audio::DefaultMixer();
		if (!GameTime::IsStopped()) mixer = Engine().Mixer();
		else mixer.update(PlayerAPI::GetSettings().audio);
		auto output = item.value("output", "SFX");
		std::string name = output;
		for (auto& group : mixer.at("groups"))
			if (group.at("id") == output) name = group.at("name");
		if (ImGui::BeginCombo("Output", name.c_str()))
		{
			for (auto& group : mixer.at("groups"))
				if (ImGui::Selectable(group.value("name", "").c_str(), group.at("id") == output)) item["output"] = group.at("id");
			ImGui::EndCombo();
		}
		Choice(item, "timeMode", "Time mode", {"Default", "World", "Game", "PauseOnly"});
		Toggle(item, "mute", "Mute");
		Number(item, "pitch", "Pitch", .01f, 4);
		Number(item, "pan", "Stereo pan", -1, 1);
		int priority = item.value("priority", 128);
		if (ImGui::SliderInt("Priority", &priority, 0, 255)) item["priority"] = priority;
		ImGui::SetItemTooltip("0 is the highest priority");
		Number(item, "spatialBlend", "Spatial blend", 0, 1);
		if (item.value("spatialBlend", 0.f) > 0 && ImGui::TreeNodeEx("3D sound", ImGuiTreeNodeFlags_DefaultOpen))
		{
			Number(item, "doppler", "Doppler", 0, 5);
			Number(item, "spread", "Spread", 0, 360, 1);
			Number(item, "minDistance", "Minimum (m)", .01f, item.value("maxDistance", 100.f));
			Number(item, "maxDistance", "Maximum (m)", item.value("minDistance", 1.f), 100000.f, .25f);
			Choice(item, "rolloff", "Rolloff", {"Linear", "Logarithmic", "Custom"});
			if (item.at("rolloff") == "Custom") Curve(item.at("curve"));
			Number(item, "innerAngle", "Inner cone", 0, item.value("outerAngle", 360.f), 1);
			Number(item, "outerAngle", "Outer cone", item.value("innerAngle", 360.f), 360, 1);
			Number(item, "outerGain", "Outer volume", 0, 1);
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Effects"))
		{
			Effects(item["effects"]);
			ImGui::TreePop();
		}
	}
	Bindings(item["events"], music);
	if (!GameTime::IsStopped() && owner)
	{
		Json args = {{"id", music ? "Music" : item.value("instanceId", "")}};
		if (ImGui::SmallButton("Play")) Engine().Command(owner, music ? "playPlayer" : "play", args);
		ImGui::SameLine();
		if (ImGui::SmallButton("Stop")) Engine().Command(owner, "stop", args);
	}
}

void AudioEditor::Drop(GameObject* target, const char* id, const float* position)
{
	auto* clip = ResourceProperties::Instance()->Find<ResourceAudioClip>(id);
	if (!clip || !target || !GameTime::IsStopped()) return;
	if (position || !target->parent)
	{
		auto* child = new GameObject(clip->GetName());
		target->AddChildren(child);
		target = child;
		if (position) child->GetComponent<ComponentTransform>(TRANSFORM)->position = {position[0], position[1], position[2]};
		SceneProperties::Instance()->Select(child, false);
	}
	if (!target->GetComponent(TRANSFORM)) target->CreateComponent(TRANSFORM);
	auto* part = target->GetComponent<ComponentAudio>(AUDIO_SOURCE);
	if (!part) part = static_cast<ComponentAudio*>(target->CreateComponent(AUDIO_SOURCE));
	else part->settings.push_back(Audio::Source());
	part->settings.back()["clip"] = id;
	if (position) part->settings.back()["spatialBlend"] = 1.f;
}

void AudioEditor::Toolbar()
{
	auto& audio = Engine();
	bool on = audio.scenePreview;
	ImGui::BeginDisabled(!GameTime::IsStopped());
	if (ImGui::Checkbox("Audio", &on))
	{
		if (on) audio.Preview(PlayerAPI::GetSettings(), true);
		else audio.Stop();
	}
	ImGui::SetItemTooltip("Preview Play On Awake sources from the Scene camera");
	ImGui::EndDisabled();
}
