#define NOMINMAX
#include "WindowAnimation.h"
#include "NumberField.h"
#include "Tools/MathGeoLibUtilities.h"
#include "AnimationImport.h"
#include "AnimationWidgets.h"
#include "ComponentAnimator.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ResourceModel.h"
#include "GameObject.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>

using namespace AnimationWidgets;

void WindowAnimation::Clips(ComponentAnimator& animator)
{
	Assets(animator.settings, ".animation", &animator);
	if (!animator.rig || ReimportButton(animator) || ClipChoice(animator)) return;
	auto* clip = animator.rig->Find(animator.current);
	if (!clip) return;
	float t = animator.time;
	Playback(animator, *clip, t);
	Choose("Bone", bone, Bones(*animator.rig));
	animator.selectedBone = bone;
	Ruler(t, clip->length, Marks(animator, *clip));
	if (t != animator.time) animator.Seek(t);
	if (ImGui::CollapsingHeader("Dope sheet")) DopeSheet(animator, *clip);
	// Each editor returns true after it replaces the rig, so the clip is no longer valid.
	const int index = animator.rig->Index(bone);
	if (index >= 0)
	{
		if (BonePose(animator, index)) return;
		t = animator.time;
		if (ImGui::CollapsingHeader("Curve editor") && CurveEditor(animator, *clip, index, t))
		{
			animator.Seek(t);
			animator.Rebuild();
			return;
		}
	}
	if (ClipRange(animator, *clip) || Morphs(animator, *clip)) return;
	Events(animator, *clip);
}

bool WindowAnimation::ReimportButton(ComponentAnimator& animator)
{
	auto modelId = animator.settings.value("model", "");
	auto* model = ResourceProperties::Instance()->Find<ResourceModel>(modelId.c_str());
	if (!model || !GameTime::IsStopped() || !FileSystemProperties::Instance()->IsAssetPath(model->GetAssetsFile())) return false;
	if (!ImGui::Button("Reimport clips")) return false;
	try
	{
		Animation::ReimportClips(*model);
		message = "Reimported source clips. Local edits are preserved.";
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
	return true;
}

bool WindowAnimation::ClipChoice(ComponentAnimator& animator)
{
	auto names = Names(*animator.rig);
	auto current = animator.current;
	Choose("Clip", current, names);
	if (current != animator.current)
	{
		animator.Play(current, 0, animator.loop);
	}
	ImGui::InputTextWithHint("##new", "Clip name", &draft);
	ImGui::SameLine();
	if (ImGui::Button("New clip") && !draft.empty() && !animator.rig->Find(draft))
	{
		animator.settings["edits"][draft] = {{"name", draft}, {"length", 1.f}, {"bones", Json::object()}};
		if (animator.settings.at("clip") == "") animator.settings["clip"] = draft;
		animator.Reset();
		animator.Resolve();
		animator.Play(draft, 0, animator.loop);
		draft.clear();
		return true;
	}
	return false;
}

void WindowAnimation::Playback(ComponentAnimator& animator, const Animation::Clip& clip, float& t)
{
	if (ImGui::Button(preview ? "Pause" : "Preview")) preview = !preview;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(74);
	ImGui::DragNumber("Rate", &animator.speed, .01f, -10, 10, "x", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	ImGui::Checkbox("Loop preview", &animator.loop);
	if (ImGui::Button("<")) t -= 1 / fps;
	ImGui::SameLine();
	if (ImGui::Button(">")) t += 1 / fps;
	ImGui::SameLine();
	ImGui::Checkbox("Record", &record);
	ImGui::SameLine();
	ImGui::Checkbox("Skeleton", &animator.drawBones);
	ImGui::SameLine();
	ImGui::Checkbox("Onion skin", &animator.onion);
	if (preview && GameTime::IsStopped())
	{
		t += ImGui::GetIO().DeltaTime * animator.speed;
		if (animator.loop) t = Animation::Wrap(t, clip.length);
		else if ((t >= clip.length && animator.speed >= 0) || (t <= 0 && animator.speed < 0))
		{
			t = std::clamp(t, 0.f, clip.length);
			preview = false;
		}
	}
	ImGui::SetNextItemWidth(100);
	ImGui::DragFloat("FPS", &fps, 1, 1, 240, "%.0f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	ImGui::Text("Frame %d / %d    %.3f s", int(t * fps), int(clip.length * fps), t);
}

WindowAnimation::Json WindowAnimation::Marks(const ComponentAnimator& animator, const Animation::Clip& clip) const
{
	Json marks = Json::array();
	const int index = animator.rig->Index(bone);
	for (auto& track : clip.tracks)
	{
		if (track.bone != index) continue;
		for (auto& key : track.positions) marks.push_back({{"time", key.time}});
		for (auto& key : track.scales) marks.push_back({{"time", key.time}});
		for (auto& key : track.rotations) marks.push_back({{"time", key.time}});
	}
	for (auto& event : animator.settings.at("events"))
	{
		if (event.at("clip") == clip.name) marks.push_back(event);
	}
	return marks;
}

bool WindowAnimation::BonePose(ComponentAnimator& animator, int index)
{
	auto pose = animator.LocalPose(index);
	float3 angles = MathGeoLibUtilities::ToEulerDegrees(pose.rotation);
	bool changed = ImGui::DragNumbers("Position", &pose.position.x, 3, .002f);
	changed |= ImGui::DragNumbers("Rotation", &angles.x, 3, .2f);
	changed |= ImGui::DragNumbers("Scale", &pose.scale.x, 3, .005f);
	pose.rotation = MathGeoLibUtilities::FromEulerDegrees(angles);
	if (changed) animator.Preview(bone, pose);
	if (ImGui::Button("Key pose") || (record && changed))
	{
		animator.KeyPose(bone, pose);
		return true;
	}
	ImGui::SameLine();
	ImGui::Checkbox("Key with scene gizmo", &animator.editBone);
	ImGui::SameLine();
	if (ImGui::Button("Expose bone"))
	{
		auto label = "Socket " + bone;
		if (!animator.settings.contains("attachments") || !animator.settings.at("attachments").contains(label))
		{
			animator.owner->AddChildren(new GameObject(label));
			animator.settings["attachments"][label] = bone;
			animator.ApplyAttachments();
		}
	}
	return false;
}

bool WindowAnimation::ClipRange(ComponentAnimator& animator, const Animation::Clip& clip)
{
	if (!ImGui::CollapsingHeader("Clip range and keys")) return false;
	float length = clip.length;
	float offset = 0;
	auto& data = animator.settings;
	if (data.contains("edits") && data.at("edits").contains(clip.name))
		offset = data.at("edits").at(clip.name).value("offset", 0.f);
	bool edited = ImGui::DragNumber("Source in", &offset, .01f, 0, 86400);
	edited |= ImGui::DragNumber("Length", &length, .01f, .001f, 86400);
	if (edited)
	{
		auto& edit = data["edits"][clip.name];
		edit["name"] = clip.name;
		edit["length"] = length;
		edit["offset"] = offset;
		if (!edit.contains("bones")) edit["bones"] = Json::object();
		animator.Rebuild();
		return true;
	}
	if (!data.contains("edits") || !data.at("edits").contains(clip.name)) return false;
	if (KeyRows(animator, clip))
	{
		animator.Rebuild();
		return true;
	}
	if (ImGui::Button("Revert clip edits"))
	{
		data.at("edits").erase(clip.name);
		if (data.at("edits").empty()) data.erase("edits");
		animator.Rebuild();
		return true;
	}
	return false;
}

bool WindowAnimation::KeyRows(ComponentAnimator& animator, const Animation::Clip& clip)
{
	auto& tracks = animator.settings.at("edits").at(clip.name).at("bones");
	if (!tracks.contains(bone)) return false;
	auto& keys = tracks.at(bone);
	bool dirty = false;
	for (size_t i = 0; i < keys.size(); ++i)
	{
		auto& key = keys.at(i);
		ImGui::PushID(int(i));
		if (ImGui::SmallButton("Go")) animator.Seek(key.at("time"));
		ImGui::SameLine();
		ImGui::SetNextItemWidth(110);
		dirty |= KeyTime(keys, i, "##time", clip.length);
		ImGui::SameLine();
		auto mode = key.value("mode", "Linear");
		auto old = mode;
		ImGui::SetNextItemWidth(100);
		Choose("##curve", mode, {"Linear", "Step", "Curve"});
		if (old != mode)
		{
			key["mode"] = mode;
			dirty = true;
		}
		ImGui::SameLine();
		bool remove = ImGui::SmallButton("Delete");
		if (mode == "Curve")
		{
			dirty |= Number(key, "in", "In tangent", -1000, 1000);
			dirty |= Number(key, "out", "Out tangent", -1000, 1000);
		}
		ImGui::PopID();
		if (remove)
		{
			keys.erase(i);
			dirty = true;
			break;
		}
	}
	return dirty;
}

bool WindowAnimation::Morphs(ComponentAnimator& animator, const Animation::Clip& clip)
{
	std::vector<std::string> shapes;
	for (auto& skin : animator.rig->skins)
	{
		for (auto& [key, deltas] : skin.shapes)
		{
			if (!std::ranges::contains(shapes, key)) shapes.push_back(key);
		}
	}
	if (shapes.empty()) return false;
	Choose("Morph target", shape, shapes);
	if (shape.empty()) return false;
	if (ImGui::SliderNumber("Weight", &weight, -1, 2))
	{
		animator.overrides[shape] = weight;
		animator.Seek(animator.time);
	}
	if (ImGui::SmallButton("Key morph"))
	{
		auto& edit = animator.settings["edits"][clip.name];
		edit["name"] = clip.name;
		edit["length"] = clip.length;
		if (!edit.contains("bones")) edit["bones"] = Json::object();
		auto& keys = edit["shapes"][shape];
		if (!keys.is_array()) keys = Json::array();
		Keyframe(keys, {{"time", animator.time}, {"value", weight}});
		animator.Rebuild();
		return true;
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Release morph"))
	{
		animator.overrides.erase(shape);
		animator.Seek(animator.time);
	}
	return false;
}

void WindowAnimation::Events(ComponentAnimator& animator, const Animation::Clip& clip)
{
	ImGui::InputTextWithHint("##event", "Event name", &eventName);
	ImGui::SameLine();
	if (ImGui::Button("Add event") && !eventName.empty())
		animator.settings["events"].push_back({{"clip", clip.name}, {"time", animator.time}, {"name", eventName}});
	auto& events = animator.settings.at("events");
	for (size_t i = 0; i < events.size(); ++i)
	{
		auto& e = events.at(i);
		if (e.at("clip") != clip.name) continue;
		ImGui::PushID(int(i));
		bool remove = false;
		if (ImGui::TreeNode(e.at("name").get_ref<const std::string&>().c_str()))
		{
			Number(e, "time", "Time", 0, clip.length);
			Number(e, "end", "End", 0, clip.length);
			Text(e, "data", "Payload");
			Binding(e, "audio", "Audio", "ContentBrowserItem");
			Binding(e, "prefab", "Spawn prefab", "ContentBrowserItem");
			int burst = e.value("burst", 0);
			if (ImGui::DragInt("Particles", &burst, 1, 0, 4096)) e["burst"] = burst;
			remove = ImGui::Button("Remove event");
			ImGui::TreePop();
		}
		ImGui::PopID();
		if (remove)
		{
			events.erase(i);
			break;
		}
	}
}

void WindowAnimation::DopeSheet(ComponentAnimator& animator, const Animation::Clip& clip)
{
	if (clip.length <= 0) return;
	if (ImGui::BeginChild("##takes", {0, 172}, ImGuiChildFlags_Borders))
	{
		auto* draw = ImGui::GetWindowDrawList();
		float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
		float names = std::min(width * .36f, 160.f);
		float pixels = (width - names - 8) / clip.length;
		for (auto& track : clip.tracks)
		{
			auto& label = animator.rig->bones.at(track.bone).name;
			auto pos = ImGui::GetCursorScreenPos();
			ImGui::PushID(track.bone);
			ImGui::InvisibleButton("##keys", {width, 20});
			ImGui::PopID();
			if (!ImGui::IsItemVisible()) continue;
			draw->AddRectFilled(pos, {pos.x + width, pos.y + 20}, label == bone ?
				IM_COL32(58, 71, 84, 255) : IM_COL32(34, 37, 45, 255));
			draw->PushClipRect(pos, {pos.x + names - 3, pos.y + 20}, true);
			draw->AddText({pos.x + 3, pos.y + 1}, IM_COL32_WHITE, label.c_str());
			draw->PopClipRect();
			float left = pos.x + names + 4;
			float closest = 8;
			float cursor = (ImGui::GetMousePos().x - left) / pixels;
			float selected = std::round(cursor * fps) / fps;
			auto keys = [&](const auto& points)
			{
				for (auto& key : points)
				{
					if (key.time < 0 || key.time > clip.length) continue;
					float x = left + key.time * pixels;
					float y = pos.y + 10;
					draw->AddQuadFilled({x, y - 4}, {x + 4, y}, {x, y + 4}, {x - 4, y}, teal);
					float distance = fabsf(cursor - key.time) * pixels;
					if (distance < closest)
					{
						selected = key.time;
						closest = distance;
					}
				}
			};
			keys(track.positions);
			keys(track.rotations);
			keys(track.scales);
			float playhead = left + animator.time * pixels;
			draw->AddLine({playhead, pos.y}, {playhead, pos.y + 20}, accent, 2);
			if (ImGui::IsItemActive())
			{
				bone = animator.selectedBone = label;
				preview = false;
				if (cursor >= 0) animator.Seek(selected);
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s   %.3f s", label.c_str(), std::clamp(selected, 0.f, clip.length));
		}
	}
	ImGui::EndChild();
}

bool WindowAnimation::CurveEditor(ComponentAnimator& animator, const Animation::Clip& clip, int index, float& cursor)
{
	if (clip.length <= 0) return false;
	ImGui::SetNextItemWidth(125);
	ImGui::Combo("##channel", &channel, "Position\0Rotation\0Scale\0");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(60);
	ImGui::Combo("##axis", &axis, "X\0Y\0Z\0");
	const char* fields[]{"position", "rotation", "scale"};
	const ImU32 colors[]{IM_COL32(250, 118, 102, 255), teal, IM_COL32(114, 173, 250, 255)};
	auto& data = animator.settings;
	Json* editable = nullptr;
	if (data.contains("edits") && data.at("edits").contains(clip.name))
	{
		auto& tracks = data.at("edits").at(clip.name).at("bones");
		if (tracks.contains(bone)) editable = &tracks.at(bone);
	}
	if (!editable) ImGui::TextDisabled("Key a pose to edit this curve.");
	std::vector<Animation::Pose> poses;
	std::array<float, 161> values;
	for (size_t i = 0; i < values.size(); ++i)
	{
		animator.rig->Sample(clip, clip.length * i / (values.size() - 1), poses);
		auto& pose = poses[index];
		if (channel == 0) values[i] = pose.position[axis];
		else if (channel == 1) values[i] = MathGeoLibUtilities::ToEulerDegrees(pose.rotation)[axis];
		else values[i] = pose.scale[axis];
	}
	auto [low, high] = std::ranges::minmax(values);
	float margin = std::max(channel == 1 ? 1.f : .01f, (high - low) * .16f);
	low -= margin;
	high += margin;
	float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
	constexpr float height = 152;
	auto origin = ImGui::GetCursorScreenPos();
	auto point = [&](float t, float v)
	{
		return ImVec2(origin.x + 5 + t * (width - 10) / clip.length, origin.y + (high - v) * height / (high - low));
	};
	ImGui::InvisibleButton("##plot", {width, height});
	bool active = ImGui::IsItemActive();
	auto* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(origin, {origin.x + width, origin.y + height}, true);
	draw->AddRectFilled(origin, {origin.x + width, origin.y + height}, IM_COL32(27, 30, 37, 255));
	for (int i = 1; i < 4; ++i)
	{
		float y = origin.y + height * i / 4;
		draw->AddLine({origin.x, y}, {origin.x + width, y}, IM_COL32(64, 69, 82, 255));
	}
	draw->AddLine(point(cursor, low), point(cursor, high), accent);
	for (size_t i = 1; i < values.size(); ++i)
	{
		float dt = clip.length / (values.size() - 1);
		draw->AddLine(point((i - 1) * dt, values[i - 1]), point(i * dt, values[i]), colors[axis], 2);
	}
	if (ImGui::IsItemActivated()) draggedKey = -1;
	auto mouse = ImGui::GetMousePos();
	float nearest = 64;
	if (editable)
	{
		for (int i = 0; i < int(editable->size()); ++i)
		{
			auto& key = editable->at(i);
			float t = key.at("time"), v = key.at(fields[channel]).at(axis);
			auto p = point(t, v);
			float x = mouse.x - p.x, y = mouse.y - p.y;
			float distance = x * x + y * y;
			bool hover = distance < nearest && (ImGui::IsItemHovered() || active);
			draw->AddCircleFilled(p, hover ? 5.f : 3.5f, hover ? accent : IM_COL32_WHITE);
			if (!hover) continue;
			nearest = distance;
			ImGui::SetTooltip("%.3f s    %.4f", t, v);
			if (ImGui::IsItemActivated())
			{
				draggedKey = i;
				dragRange = high - low;
				dragValue = v;
				dragTime = t;
			}
		}
	}
	draw->PopClipRect();
	if (!active) return false;
	preview = false;
	if (draggedKey < 0 || !editable || draggedKey >= int(editable->size()))
	{
		float t = (mouse.x - origin.x - 5) * clip.length / (width - 10);
		animator.Seek(std::round(t * fps) / fps);
		cursor = animator.time;
		return false;
	}
	auto delta = ImGui::GetMouseDragDelta();
	if (delta.x == 0 && delta.y == 0)
	{
		animator.Seek(dragTime);
		cursor = animator.time;
		return false;
	}
	float before = 0, after = clip.length;
	if (draggedKey > 0) before = editable->at(draggedKey - 1).at("time").get<float>() + .0001f;
	if (draggedKey + 1 < int(editable->size())) after = editable->at(draggedKey + 1).at("time").get<float>() - .0001f;
	float t = dragTime + delta.x * clip.length / (width - 10);
	cursor = before < after ? std::clamp(std::round(t * fps) / fps, before, after) : dragTime;
	auto& key = editable->at(draggedKey);
	key["time"] = cursor;
	key.at(fields[channel])[axis] = dragValue - delta.y * dragRange / height;
	return true;
}
