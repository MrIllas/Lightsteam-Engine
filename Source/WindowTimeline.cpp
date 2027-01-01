#define NOMINMAX
#include "WindowAnimation.h"
#include "NumberField.h"
#include "ObjectPicker.h"
#include "AnimationWidgets.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ComponentTransform.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "Renderer.h"
#include "SceneFormat.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

using namespace AnimationWidgets;

AddMenu::Entries WindowAnimation::Addable(Json& tracks, float start, float end)
{
	static constexpr std::pair<const char*, const char*> kinds[] = {{"Animation", "Scene.vector-triangle"}, {"Position", "Scene.arrows-move"},
		{"Rotation", "Scene.rotate"}, {"Scale", "Scene.resize"}, {"Active", "Hierarchy.eye"}, {"Morph", "Scene.sphere"},
		{"Material", "Library.Material"}, {"FOV", "Scene.angle"}, {"Camera", "Hierarchy.camera"}, {"Audio", "Vault.Music"},
		{"Event", "Hierarchy.point"}, {"Subtitle", "Vault.Font"}, {"Sequence", "Vault.Movie"}};
	AddMenu::Entries entries;
	for (const std::pair<const char*, const char*>& track : kinds)
	{
		const char* kind = track.first;
		AddMenu::Entry entry{kind, kind, "", track.second};
		entry.add = [this, &tracks, kind, start, end]
		{
			Inspector::ObjectPicker::Instance().Accept();
			tracks.push_back({{"kind", kind}, {"start", start}, {"end", end}, {"keys", Json::array()}});
			activeTrack = int(tracks.size()) - 1;
		};
		entries.push_back(entry);
	}
	return entries;
}

void WindowAnimation::Timeline(ComponentDirector& director)
{
	Json& data = director.settings;
	Assets(data, ".timeline");
	Number(data, "length", "Duration", .01f, 86400, 5);
	float length = data.at("length");
	Json& tracks = data.at("tracks");
	float t = director.time;
	addMenu.Button("Add track");
	addMenu.Draw([this, &tracks, t, length]
	{
		return Addable(tracks, t, length);
	});
	ImGui::SameLine();
	if (ImGui::Button(preview ? "Pause" : "Preview"))
		preview = !preview;
	ImGui::SameLine();
	if (ImGui::Button("Rewind"))
		t = 0;
	ImGui::SameLine();
	ImGui::Checkbox("Record", &record);
	if (preview && GameTime::IsStopped())
	{
		t += ImGui::GetIO().DeltaTime;
		if (t >= length)
		{
			if (data.at("loop"))
				t = Animation::Wrap(t, length);
			else
				preview = false;
		}
	}
	ImGui::SliderNumber("Seconds", &t, 0, length);
	Ruler(t, length, tracks);
	if (t != director.time)
	{
		director.time = std::clamp(t, 0.f, length);
		if (!GameTime::IsStopped())
			director.Command("seek", director.time);
	}
	TrackList(tracks, director.time, length);
	if (tracks.empty())
		return;
	if (GameTime::IsStopped() && ImGui::CollapsingHeader("Camera preview", ImGuiTreeNodeFlags_DefaultOpen))
		PreviewTimeline(director);
	activeTrack = std::clamp(activeTrack, 0, int(tracks.size()) - 1);
	Json& row = tracks.at(activeTrack);
	ImGui::Separator();
	if (ImGui::SmallButton("Delete track"))
	{
		Inspector::ObjectPicker::Instance().Accept();
		tracks.erase(size_t(activeTrack));
		return;
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Move up") && activeTrack > 0)
	{
		Inspector::ObjectPicker::Instance().Accept();
		std::swap(row, tracks[activeTrack - 1]);
		--activeTrack;
		return;
	}
	ImGui::SameLine();
	// The JSON object's storage follows its track through moves and array resizing.
	ImGui::PushID(&row.get_ref<const Json::object_t&>());
	Toggle(row, "mute", "Mute");
	TrackSettings(director, row);
	ImGui::PopID();
}

void WindowAnimation::TrackList(Json& tracks, float t, float length)
{
	for (size_t i = 0; i < tracks.size(); ++i)
	{
		Json& track = tracks.at(i);
		const std::string label = track.at("kind").get<std::string>() + "   " + track.value("clip", track.value("name", ""));
		ImGui::PushID(int(i));
		const ImVec2 p = ImGui::GetCursorScreenPos();
		float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
		if (ImGui::Selectable(label.c_str(), activeTrack == int(i), 0, {width, 25}) && activeTrack != int(i))
		{
			Inspector::ObjectPicker::Instance().Accept();
			activeTrack = int(i);
		}
		const std::string id = Drop("Nodes");
		if (!id.empty())
		{
			Inspector::ObjectPicker::Instance().Accept();
			track["target"] = id;
		}
		ImDrawList* draw = ImGui::GetWindowDrawList();
		float x = p.x + width * track.value("start", 0.f) / length;
		float y = p.x + width * track.value("end", length) / length;
		draw->AddLine({x, p.y + 21}, {y, p.y + 21}, track.value("mute", false) ? IM_COL32(110, 110, 110, 255) : teal, 3);
		if (track.contains("keys"))
		{
			for (const Json& key : track.at("keys"))
			{
				float u = (key.at("time").get<float>() - track.value("offset", 0.f)) / std::max(.01f, track.value("speed", 1.f));
				draw->AddCircleFilled({x + width * u / length, p.y + 21}, 4, accent);
			}
		}
		draw->AddLine({p.x + width * t / length, p.y}, {p.x + width * t / length, p.y + 25}, accent);
		ImGui::PopID();
	}
}

void WindowAnimation::TrackSettings(ComponentDirector& director, Json& row)
{
	const float length = director.settings.at("length");
	const std::string kind = row.value("kind", "");
	Binding(row, "target", "Target", "Nodes");
	GameObject* root = SceneProperties::Instance()->root;
	GameObject* target = row.contains("target") ? Scripts::Find(root, row.at("target")) : director.owner;
	ImGui::SameLine();
	ImGui::TextDisabled("%s", target ? target->name.c_str() : "Missing node");
	Number(row, "start", "Start", 0, length);
	Number(row, "end", "End", row.value("start", 0.f), length, length);
	Number(row, "speed", "Time scale", .01f, 100, 1);
	Number(row, "offset", "Source in", 0, 86400);
	if (kind == "Animation")
	{
		ComponentAnimator* animator = target ? target->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
		if (animator)
			animator->Resolve();
		if (animator && animator->rig)
			Option(row, "clip", "Motion", Names(*animator->rig));
		else
			Text(row, "clip", "Motion");
		Number(row, "fade", "Blend in", 0, 10);
		Toggle(row, "loop", "Repeat");
	}
	else if (kind == "Camera")
	{
		Binding(row, "source", "From camera", "Nodes");
		Binding(row, "destination", "To camera", "Nodes");
	}
	else if (kind == "Subtitle")
		Text(row, "text", "Subtitle");
	else if (kind == "Audio")
		Binding(row, "audio", "Audio", "ContentBrowserItem");
	else if (kind == "Event")
	{
		Text(row, "name", "Name");
		Text(row, "data", "Payload");
		int count = row.value("burst", 0);
		if (ImGui::DragInt("Particles", &count, 1, 0, 4096))
			row["burst"] = count;
		Binding(row, "prefab", "Spawn prefab", "ContentBrowserItem");
	}
	else if (kind != "Sequence")
		TrackKeys(director, row, target);
}

void WindowAnimation::TrackKeys(const ComponentDirector& director, Json& row, GameObject* target)
{
	const std::string kind = row.value("kind", "");
	if (kind == "Material" || kind == "Morph")
		Text(row, "property", "Property");
	Json value = kind == "FOV" ? 60.f : 0.f;
	ComponentTransform* tr = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	if (kind == "Position")
		value = Vector(tr ? tr->position : float3::zero);
	if (kind == "Rotation")
		value = Vector(tr ? tr->rotation : float3::zero);
	if (kind == "Scale")
		value = Vector(tr ? tr->localScale : float3::one);
	if (kind == "Active")
		value = target && target->active ? 1.f : 0.f;
	if (kind == "Material")
	{
		if (!row.contains("keys") || row.at("keys").empty())
			Toggle(row, "color", "RGBA");
		if (row.value("color", false))
			value = {1, 1, 1, 1};
	}
	float local = std::max(0.f, (director.time - row.value("start", 0.f)) * row.value("speed", 1.f) + row.value("offset", 0.f));
	if (!row.contains("keys"))
		row["keys"] = Json::array();
	bool capture = ImGui::Button("Key current value");
	if (record && tr && GameTime::IsStopped())
	{
		const std::string key = std::to_string(activeTrack) + target->uuid + kind;
		if (recorded.contains(key) && recorded.at(key) != value)
			capture = true;
		recorded[key] = value;
	}
	if (capture)
		Keyframe(row.at("keys"), {{"time", local}, {"value", value}, {"mode", "Linear"}});
	Json::array_t& keys = row.at("keys").get_ref<Json::array_t&>();
	Rows(row, "keys", "Key", [&](Json& key)
	{
		KeyTime(row.at("keys"), &key - keys.data(), "Local time", 86400);
		Values(key, "value", "Value");
		Option(key, "mode", "Interpolation", {"Step", "Linear", "Curve"});
		Number(key, "in", "In tangent", -10000, 10000);
		Number(key, "out", "Out tangent", -10000, 10000);
	});
	std::ranges::stable_sort(keys, [](const Json& a, const Json& b)
	{
		return a.at("time") < b.at("time");
	});
}

void WindowAnimation::PreviewTimeline(ComponentDirector& director)
{
	if (!Graphics::Recording())
		return;
	CameraProperties* cameras = CameraProperties::Instance();
	struct CameraScope
	{
		CameraProperties* properties;
		std::vector<ComponentCamera*> list;
		int main;
		~CameraScope()
		{
			properties->gameCameras.swap(list);
			properties->mainCameraId = main;
		}
	};
	GameObject* authored = SceneProperties::Instance()->root;
	const Json snapshot = Scripts::Snapshot(authored);
	CameraScope restore{cameras, {}, cameras->mainCameraId};
	restore.list.swap(cameras->gameCameras);
	cameras->mainCameraId = -1;
	try
	{
		std::unique_ptr<GameObject> copy = SceneFormat::Instantiate(snapshot, false);
		GameObject* node = Scripts::Find(copy.get(), director.owner->uuid);
		ComponentDirector* sequence = node ? node->GetComponent<ComponentDirector>(DIRECTOR) : nullptr;
		if (!sequence)
			return;
		sequence->Sample(copy.get(), director.time, director.time, nullptr);
		Camera view;
		if (ComponentCamera* selected = cameras->Main())
		{
			selected->SyncTransform();
			view.CopyView(selected->camera);
		}
		else
			view.CopyView(cameras->editorCamera);
		view.options.rect = float4(0, 0, 1, 1);
		view.options.aspect = 0;
		int w = std::clamp(int(ImGui::GetContentRegionAvail().x), 96, 720);
		int h = w * 9 / 16;
		monitor.Resize(w, h);
		RenderScene scene;
		Renderer::Collect(copy.get(), scene);
		GameTime::PreviewTime time(director.time);
		monitor.Begin();
		try
		{
			Renderer::DrawStack({&view}, w, h, scene);
		}
		catch (...)
		{
			monitor.End();
			throw;
		}
		monitor.End();
		ImGui::Image(Graphics::UiTexture(monitor.GetTexture()), {float(w), float(h)}, {0, 1}, {1, 0});
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}
