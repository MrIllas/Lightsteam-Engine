#define NOMINMAX
#include "AnimationEditor.h"
#include "AnimationWidgets.h"
#include "InspectorReference.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "NumberField.h"
#include "ResourceModel.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ImGuizmo/ImGuizmo.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cmath>

using Kind = ClipKey::Kind;
using namespace AnimationWidgets;

namespace
{
	bool Contains(const std::string& text, const std::string& part)
	{
		return part.empty() || ImStristr(text.c_str(), nullptr, part.c_str(), nullptr);
	}

	// Starts a new line when the next button would not fit.
	void NextButton(const char* label)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float width = ImGui::CalcTextSize(label, nullptr, true).x + 2 * style.FramePadding.x;
		const float room = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= room)
			ImGui::SameLine();
	}

	void Switch(const char* label, const char* tooltip, bool& value)
	{
		if (ImGui::ToggleButton(label, value))
			value = !value;
		ImGui::SetItemTooltip("%s", tooltip);
	}
}

bool AnimationEditor::DrawMessage() const
{
	if (!message.empty())
		ImGui::TextWrapped("%s", message.c_str());
	if (HasClip())
		return true;
	if (message.empty() && model)
		ImGui::TextWrapped("This character has no clips yet. Create one in the Clips panel.");
	else if (message.empty())
		ImGui::TextDisabled("Open a model or animation in the 3D view.");
	return false;
}

void AnimationEditor::DrawTools()
{
	if (draft.active)
	{
		ImGui::TextUnformatted(draft.paused ? "Ember paused" : "Ember preview");
		ImGui::SetItemTooltip("%s", draft.output.empty() ? "Apply to the shared original" : draft.output.c_str());
		if (draft.paused)
		{
			ImGui::SameLine();
			if (ImGui::Button("Resume Ember"))
				draft.paused = false;
		}
		ImGui::SameLine();
		if (ImGui::Button("Apply"))
		{
			try
			{
				ApplyDraft();
			}
			catch (const std::exception& error)
			{
				message = error.what();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Discard"))
			CancelDraft();
		return;
	}
	AssetEditor::DrawTools();
	const Resource* character = model ? ResourceProperties::Instance()->Find<Resource>(model->id.c_str()) : nullptr;
	const Resource* shown = HasClip() ? ResourceProperties::Instance()->Find<Resource>(open.asset.c_str()) : character;
	const bool viewOnly = HasClip() && !writable;
	const float space = ImGui::GetCurrentWindow()->ClipRect.Max.x - ImGui::GetCursorScreenPos().x;
	const bool compact = !Docked() && space < ImGui::GetFontSize() * (viewOnly ? 43 : 34);
	if (!compact || ImGui::BeginMenu("Asset"))
	{
		ImGui::BeginDisabled(!shown);
		const bool show = compact ? ImGui::MenuItem("Show in Library") : ImGui::Button("Show in Library");
		if (show && revealAsset)
			revealAsset(shown->GetAssetsFile());
		ImGui::EndDisabled();
		if (!compact)
			ImGui::SameLine();
		ImGui::BeginDisabled(!character || !FileSystemProperties::Instance()->IsAssetPath(character->GetAssetsFile()));
		if (compact ? ImGui::MenuItem("Reimport clips") : ImGui::Button("Reimport clips"))
			Reimport();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Read the clips of the model file again. Your edits stay on top.");
		if (compact)
			ImGui::EndMenu();
	}
	ImGui::SameLine(0, ImGui::GetStyle().ItemSpacing.x * 3);
	if (viewOnly)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("View only");
		ImGui::SetItemTooltip("This clip is in a read-only package.");
		ImGui::SameLine();
		if (ImGui::Button("Duplicate to Assets"))
			Duplicate();
		return;
	}
	ImGui::BeginDisabled(!CanEdit() || (bone.empty() && shape.empty() && !Holding()));
	if (ImGui::Button("+ Key"))
		Key();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Key the pose at the current time (K)");
	ImGui::SameLine();
	ImGui::BeginDisabled(!CanEdit());
	if (ImGui::ToggleButton("Record", record))
		record = !record;
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Key every change right away");
}

#pragma region Left panels

void AnimationEditor::DrawClipDetails()
{
	if (!DrawMessage())
		return;
	ImGui::TextUnformatted(open.name.c_str());
	ImGui::PushTextWrapPos();
	ImGui::TextDisabled("%s", open.Path().c_str());
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	DrawPreviewModel();
	DrawMotionTools();
	ImGui::Separator();

	Json edit = Edit();
	const ClipEditor editor(source, edit);
	float offset = editor.Offset(), length = editor.Length();
	ImGui::BeginDisabled(!CanEdit());
	if (ImGui::DragNumber("Source in", &offset, .01f, 0, 86400, " s", ImGuiSliderFlags_AlwaysClamp))
	{
		Change([&](ClipEditor& changed)
		{
			changed.SetOffset(offset);
		});
		timeline.selected.clear();
	}
	ImGui::SetItemTooltip("Leaves out the start of the clip");
	if (ImGui::DragNumber("Length", &length, .01f, .001f, 86400, " s", ImGuiSliderFlags_AlwaysClamp))
	{
		Change([&](ClipEditor& changed)
		{
			changed.SetLength(length);
		});
	}
	ImGui::EndDisabled();
	ImGui::DragFloat("FPS", &fps, 1, 1, 240, "%.0f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("The frames that the timeline shows and snaps to");
	ImGui::Text("Frames: %d   Tracks: %zu", int(std::round(length * fps)), tracks.size() - 1);
	ImGui::Spacing();
	ImGui::BeginDisabled(!CanEdit() || !editor.Edited());
	if (ImGui::Button("Revert clip edits"))
	{
		Change([](ClipEditor& changed)
		{
			changed.Revert();
		});
		timeline.selected.clear();
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip(open.file ? "Return to the clip as it was created" : "Return to the clip as it was imported");
}

void AnimationEditor::DrawPreviewModel()
{
	std::string id = model ? model->id : "";
	// A model shows its own clips.
	ImGui::BeginDisabled(!open.file || draft.active);
	Inspector::FieldOptions options;
	options.empty = "Bones only";
	options.title = "Preview model";
	options.deferred = true;
	if (Inspector::AssetField("Preview model", id, RESOURCE_TYPE::MODEL, false, options))
		SetModel(id);
	ImGui::EndDisabled();
	if (search.Valid())
		ImGui::TextDisabled("Looking for a matching model...");
}

void AnimationEditor::DrawBones()
{
	if (!DrawMessage())
		return;
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SearchField("##BoneFilter", &boneFilter);
	if (ImGui::BeginChild("##BoneTree"))
	{
		if (boneFilter.empty())
		{
			std::vector<std::vector<int>> children(take.bones.size() + 1);
			for (int i = 0; i < int(take.bones.size()); ++i)
				children[take.bones[i].parent + 1].push_back(i);
			for (int root : children.front())
				DrawBone(root, children);
		}
		else
		{
			for (const Animation::Bone& candidate : take.bones)
			{
				if (Contains(candidate.name, boneFilter) && ImGui::Selectable(candidate.name.c_str(), candidate.name == bone))
					ChooseBone(candidate.name);
			}
		}
		DrawShapes();
	}
	ImGui::EndChild();
}

void AnimationEditor::DrawBone(int index, const std::vector<std::vector<int>>& children)
{
	const std::string& label = take.bones[index].name;
	const std::vector<int>& below = children[index + 1];
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
	if (below.empty())
		flags |= ImGuiTreeNodeFlags_Leaf;
	if (label == bone)
		flags |= ImGuiTreeNodeFlags_Selected;
	const bool isOpen = ImGui::TreeNodeEx((void*)(intptr_t)index, flags, "%s", label.c_str());
	if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		ChooseBone(label);
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		preview.Focus(label);
	if (!isOpen)
		return;
	for (int child : below)
		DrawBone(child, children);
	ImGui::TreePop();
}

void AnimationEditor::DrawShapes()
{
	if (shapes.empty())
		return;
	ImGui::SeparatorText("Morph targets");
	for (const std::string& candidate : shapes)
	{
		if (Contains(candidate, boneFilter) && ImGui::Selectable(candidate.c_str(), candidate == shape))
			ChooseShape(candidate);
	}
}

#pragma endregion

#pragma region View

void AnimationEditor::DrawAssetSelection()
{
	std::string asset;
	if (!model && !HasClip())
	{
		const char* hint = "Drop a model or animation here";
		const ImGuiStyle& style = ImGui::GetStyle();
		const ImVec2 room = ImGui::GetContentRegionAvail();
		const ImVec2 start = ImGui::GetCursorPos();
		const float width = ImGui::CalcTextSize("Open Model").x + ImGui::CalcTextSize("Open Animation").x
			+ 4 * style.FramePadding.x + style.ItemSpacing.x;
		const float height = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeight();
		ImGui::SetCursorPos({start.x + std::max(0.f, (room.x - ImGui::CalcTextSize(hint).x) * .5f),
			start.y + std::max(0.f, (room.y - height) * .5f)});
		ImGui::TextUnformatted(hint);
		ImGui::SetCursorPosX(start.x + std::max(0.f, (room.x - width) * .5f));
		asset = Inspector::AssetButton("Open Model", RESOURCE_TYPE::MODEL);
		NextButton("Open Animation");
		const std::string clip = Inspector::ClipButton("Open Animation");
		if (!clip.empty())
			asset = clip;
	}

	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (ImGui::BeginDragDropTargetCustom(window->InnerRect, window->GetID("##AnimationDrop")))
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
			asset = static_cast<const char*>(payload->Data);
		ImGui::EndDragDropTarget();
	}
	RequestAsset(asset);
}

void AnimationEditor::DrawView()
{
	DrawAssetSelection();
	if (!model && !HasClip())
	{
		if (!message.empty())
			ImGui::TextWrapped("%s", message.c_str());
		return;
	}
	if (!DrawMessage())
		return;
	DrawViewTools();
	const ImVec2 size = ImGui::GetContentRegionAvail();
	if (size.x < 8 || size.y < 8)
		return;
	std::string chosen = bone;
	Animation::Pose pose;
	bool changed = false;
	// A drag in the view must not move the window.
	constexpr ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
	if (ImGui::BeginChild("##View", size, 0, flags))
		changed = preview.Draw(size, chosen, pose, CanEdit());
	ImGui::EndChild();
	if (changed)
		Hold(bone, pose);
	else if (chosen != bone)
		ChooseBone(chosen);
	if (!Holding())
		return;
	const ImVec2 corner = ImGui::GetItemRectMin();
	const char* hint = "The pose has no key yet. Press K to keep it.";
	const ImVec2 text(corner.x + 10, corner.y + 8);
	const ImVec2 extent = ImGui::CalcTextSize(hint);
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	draw.AddRectFilled({text.x - 6, text.y - 4}, {text.x + extent.x + 6, text.y + extent.y + 4}, IM_COL32(0, 0, 0, 150), 4);
	draw.AddText(text, accent, hint);
}

void AnimationEditor::DrawViewTools()
{
	ClipPreview::Options& options = preview.options;
	struct Handle
	{
		const char* label;
		const char* icon;
		const char* tooltip;
		int operation;
	};
	constexpr Handle handles[] = {{"##Move", "Scene.arrows-move", "Move the bone (W)", ImGuizmo::TRANSLATE},
		{"##Rotate", "Scene.rotate", "Rotate the bone (E)", ImGuizmo::ROTATE},
		{"##Scale", "Scene.resize", "Scale the bone (R)", ImGuizmo::SCALE}};
	for (const Handle& handle : handles)
	{
		if (ImGui::ToggleButton(handle.label, options.operation == handle.operation, ImGui::GetLabelIcon(handle.icon)))
			options.operation = handle.operation;
		ImGui::SetItemTooltip("%s", handle.tooltip);
		ImGui::SameLine();
	}
	if (ImGui::Button(options.local ? "Local###Space" : "Global###Space"))
		options.local = !options.local;
	ImGui::SetItemTooltip("The axes of the handles (X)");
	NextButton("Skeleton");
	Switch("Skeleton", "Show the bones. Click one to select it.", options.bones);
	NextButton("Onion skin");
	Switch("Onion skin", "Show the pose shortly before and after", options.ghosts);
	NextButton("Floor");
	Switch("Floor", "Show the floor grid", options.floor);
	NextButton("In place");
	const bool inPlace = options.inPlace;
	Switch("In place", "Keep the character on the spot. Turn it off to let it move.", options.inPlace);
	if (inPlace != options.inPlace)
		poseChanged = true;
	NextButton("Focus");
	if (ImGui::Button("Focus"))
		preview.Focus(bone);
	ImGui::SetItemTooltip("Center the selected bone or the character (F)");
}

#pragma endregion

#pragma region Timeline

void AnimationEditor::DrawTimeline()
{
	if (!DrawMessage())
		return;
	const ImVec2 room = ImGui::GetContentRegionAvail();
	const float footer = ImGui::GetFrameHeightWithSpacing();
	const ClipTimeline::View view{tracks, events, take.clips.front().length, fps, CanEdit()};
	const ClipTimeline::Result result = timeline.Draw({room.x, std::max(1.f, room.y - footer)}, view);
	if (const ClipTrack* chosen = result.chosen)
	{
		Inspector::ObjectPicker::Instance().Accept();
		// The names stay valid only until the tracks are read again.
		const std::string track = chosen->name;
		if (chosen->kind == Kind::Bone)
			ChooseBone(track);
		if (chosen->kind == Kind::Shape)
			ChooseShape(track);
	}
	if (result.scrubbed)
	{
		playing = false;
		SetTime(timeline.time);
	}
	if (result.drag == ClipTimeline::Drag::Started)
	{
		dragEdit = Edit();
		dragKeys = timeline.selected;
	}
	if (result.drag != ClipTimeline::Drag::None)
	{
		// Every step starts from the first keys, so passing over another key does not remove it.
		Json edit = dragEdit;
		if (result.drag == ClipTimeline::Drag::Cancelled)
			timeline.selected = dragKeys;
		else
			timeline.selected = ClipEditor(source, edit).Move(dragKeys, result.delta);
		Store(std::move(edit));
	}
	if (result.addEvent)
		AddEvent();
	if (result.menu)
		ImGui::OpenPopup("##KeyMenu");
	DrawTimelineMenu();
	DrawPlayback();
}

void AnimationEditor::DrawTimelineMenu()
{
	if (!ImGui::BeginPopup("##KeyMenu"))
		return;
	const bool chosen = !timeline.selected.empty();
	if (ImGui::MenuItem("Add Event", nullptr, false, CanEdit()))
		AddEvent();
	if (ImGui::MenuItem("Key Pose", "K", false, CanEdit() && (!bone.empty() || !shape.empty())))
		Key();
	ImGui::Separator();
	if (ImGui::MenuItem("Copy", "Ctrl+C", false, chosen))
		CopyKeys();
	if (ImGui::MenuItem("Paste", "Ctrl+V", false, CanEdit() && !copied.is_null()))
		PasteKeys();
	if (ImGui::MenuItem("Delete", "Del", false, CanEdit() && chosen))
		DeleteKeys();
	ImGui::Separator();
	if (ImGui::MenuItem("Select All", "Ctrl+A"))
		SelectAll();
	ImGui::EndPopup();
}

void AnimationEditor::DrawPlayback()
{
	if (ImGui::Button("|<"))
		Step(-int(std::round(timeline.time * fps)));
	ImGui::SetItemTooltip("Go to the start");
	ImGui::SameLine();
	if (ImGui::Button("<"))
		Step(-1);
	ImGui::SetItemTooltip("Previous frame (Left)");
	ImGui::SameLine();
	const char* label = playing ? "Pause###Play" : "Play###Play";
	const float width = ImGui::CalcTextSize("Pause").x + 2 * ImGui::GetStyle().FramePadding.x;
	if (ImGui::Button(label, {width, 0}))
		TogglePlay();
	ImGui::SetItemTooltip("Space");
	ImGui::SameLine();
	if (ImGui::Button(">"))
		Step(1);
	ImGui::SetItemTooltip("Next frame (Right)");
	ImGui::SameLine();
	Switch("Loop", "Start again at the end", loop);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(64);
	ImGui::DragNumber("##Rate", &rate, .01f, -10, 10, "x", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("Playback speed of this preview");
	ImGui::SameLine();
	const int frame = int(std::round(timeline.time * fps)), last = int(std::round(take.clips.front().length * fps));
	ImGui::AlignTextToFramePadding();
	ImGui::Text("Frame %d / %d    %.3f s", frame, last, timeline.time);
}

void AnimationEditor::DrawCurves()
{
	if (!DrawMessage())
		return;
	const Kind kind = shape.empty() ? Kind::Bone : Kind::Shape;
	const std::string track = shape.empty() ? bone : shape;
	if (track.empty())
	{
		ImGui::TextDisabled("Select a bone or a morph target.");
		return;
	}
	if (take.clips.front().length <= 0)
		return;
	Json edit = Edit();
	const Json keys = ClipEditor(source, edit).Keys(kind, track);
	float time = timeline.time;
	const ClipCurves::Result result = curves.Draw(ImGui::GetContentRegionAvail(), {take, kind, track, keys, fps, CanEdit()}, time);
	if (result.started)
		dragEdit = Edit();
	if (result.scrubbed)
	{
		playing = false;
		SetTime(time);
	}
	if (!result.changed)
		return;
	Json changed = dragEdit;
	if (Json* row = ClipEditor(source, changed).Find(curves.Dragged()))
		curves.Apply(*row);
	Store(std::move(changed));
}

#pragma endregion

#pragma region Details

void AnimationEditor::DrawDetails()
{
	if (!DrawMessage())
		return;
	const ClipKeys& selected = timeline.selected;
	const bool single = selected.size() == 1;
	if (single && selected.begin()->kind == Kind::Event)
	{
		DrawEvent(ClipKey(*selected.begin()));
		return;
	}
	const int index = take.Index(bone);
	if (index >= 0)
		DrawPose(index);
	else if (!shape.empty())
		DrawShape();
	else
		ImGui::TextWrapped("Click a bone in the 3D view, or a key on the timeline.");
	if (!selected.empty())
		DrawKeySettings();
}

void AnimationEditor::DrawPose(int index)
{
	ImGui::SeparatorText(bone.c_str());
	ImGui::BeginDisabled(!CanEdit());
	Animation::Pose pose = preview.LocalPose(index);
	float3 angles = MathGeoLibUtilities::ToEulerDegrees(pose.rotation);
	bool changed = ImGui::DragNumbers("Position", &pose.position.x, 3, .002f);
	if (ImGui::DragNumbers("Rotation", &angles.x, 3, .2f))
	{
		pose.rotation = MathGeoLibUtilities::FromEulerDegrees(angles);
		changed = true;
	}
	changed |= ImGui::DragNumbers("Scale", &pose.scale.x, 3, .005f);
	if (changed)
		Hold(bone, pose);
	if (ImGui::Button("Key pose"))
		Key();
	ImGui::SameLine();
	ImGui::BeginDisabled(!Holding());
	if (ImGui::Button("Undo pose"))
		Release();
	ImGui::EndDisabled();
	ImGui::EndDisabled();
}

void AnimationEditor::DrawShape()
{
	ImGui::SeparatorText(shape.c_str());
	const std::map<std::string, std::vector<Animation::Key<float>>>& keyed = take.clips.front().shapes;
	const std::map<std::string, std::vector<Animation::Key<float>>>::const_iterator curve = keyed.find(shape);
	float weight = curve == keyed.end() ? 0.f : Animation::SampleCurve(curve->second, timeline.time);
	ImGui::BeginDisabled(!CanEdit());
	if (ImGui::SliderNumber("Weight", &weight, -1, 2))
		HoldShape(shape, weight);
	if (ImGui::Button("Key morph"))
		Key();
	ImGui::SameLine();
	ImGui::BeginDisabled(!Holding());
	if (ImGui::Button("Release morph"))
		Release();
	ImGui::EndDisabled();
	ImGui::EndDisabled();
}

void AnimationEditor::DrawKeySettings()
{
	const ClipKeys selected = timeline.selected;
	const std::string title = selected.size() == 1 ? "Key" : std::to_string(selected.size()) + " keys";
	ImGui::SeparatorText(title.c_str());
	Json edit = Edit();
	const ClipEditor editor(source, edit);
	ImGui::BeginDisabled(!CanEdit());
	if (selected.size() == 1)
	{
		const ClipKey key = *selected.begin();
		const std::vector<ClipTrack>::const_iterator track = std::ranges::find_if(tracks, [&](const ClipTrack& candidate)
		{
			return candidate.kind == key.kind && candidate.name == key.track;
		});
		// A key never passes its neighbors here.
		float low = 0, high = take.clips.front().length, time = key.time;
		if (track != tracks.end())
		{
			for (const ClipKey& other : track->keys)
			{
				if (other.time < key.time - ClipEditor::KeyGap)
					low = std::max(low, other.time + 2 * ClipEditor::KeyGap);
				if (other.time > key.time + ClipEditor::KeyGap)
					high = std::min(high, other.time - 2 * ClipEditor::KeyGap);
			}
		}
		if (low < high && ImGui::DragNumber("Time", &time, .01f, low, high, " s", ImGuiSliderFlags_AlwaysClamp))
		{
			Change([&](ClipEditor& changed)
			{
				timeline.selected = changed.Move({key}, time - key.time);
			});
			SetTime(time);
		}
	}

	std::vector<ClipKey> poses;
	std::ranges::copy_if(selected, std::back_inserter(poses), [](const ClipKey& key)
	{
		return key.kind == Kind::Bone;
	});
	// Reading a key of a long track is slow, so many keys share the settings of the first one.
	const Json row = poses.empty() ? Json() : editor.Read(poses.front());
	if (!row.is_null())
	{
		std::string mode = row.value("mode", "Linear");
		const std::string before = mode;
		Choose("Curve", mode, {"Linear", "Step", "Curve"});
		Json tangents = row;
		bool changed = mode != before;
		if (mode == "Curve")
		{
			changed |= Number(tangents, "in", "In tangent", -1000, 1000);
			changed |= Number(tangents, "out", "Out tangent", -1000, 1000);
		}
		if (changed)
		{
			Change([&](ClipEditor& changedClip)
			{
				for (const ClipKey& key : poses)
				{
					Json* target = changedClip.Find(key);
					if (!target)
						continue;
					(*target)["mode"] = mode;
					if (mode != "Curve")
						continue;
					(*target)["in"] = tangents.value("in", 0.f);
					(*target)["out"] = tangents.value("out", 0.f);
				}
			});
		}
	}
	if (ImGui::Button("Delete"))
		DeleteKeys();
	ImGui::EndDisabled();
}

void AnimationEditor::DrawEvent(const ClipKey& key)
{
	ImGui::SeparatorText("Event");
	if (key.event < 0 || key.event >= int(events.size()))
		return;
	const Inspector::ObjectPicker::Subject subject(open.Key());
	ImGui::PushID(character.c_str());
	ImGui::PushID(key.event);
	const Json before = events.at(key.event);
	Json event = before;
	const float length = take.clips.front().length;
	ImGui::BeginDisabled(!CanEdit());
	Text(event, "name", "Name");
	Number(event, "time", "Time", 0, length);
	const float time = event.at("time");
	float end = event.value("end", time);
	const bool ended = ImGui::DragNumber("End", &end, .01f, time, length, " s", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SetItemTooltip("A second callback. Return it to the start to have only one.");
	if (end <= time)
		event.erase("end");
	else if (ended)
		event["end"] = end;
	Text(event, "data", "Payload");
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	picker.Watch();
	Binding(event, "audio", "Audio", "ContentBrowserItem");
	Binding(event, "prefab", "Spawn prefab", "ContentBrowserItem");
	// A first preview of an imported event creates an override, even if Escape restores its value.
	Json sourceEvent;
	if (picker.Opened())
	{
		const Json edit = Edit();
		if (!edit.contains("events"))
			sourceEvent = edit.is_null();
	}
	const bool restoreSource = picker.Restore(sourceEvent);
	int burst = event.value("burst", 0);
	if (ImGui::DragInt("Particles", &burst, 1, 0, 4096, "%d", ImGuiSliderFlags_AlwaysClamp))
		event["burst"] = burst;
	if (event != before)
	{
		Change([&](ClipEditor& editor)
		{
			if (Json* row = editor.Find(key))
				*row = event;
			if (restoreSource)
				editor.RestoreSourceEvents(sourceEvent.get<bool>());
		});
		timeline.selected = {{Kind::Event, "", event.at("time"), key.event}};
	}
	if (ImGui::Button("Remove event"))
		DeleteKeys();
	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::PopID();
}

#pragma endregion

#pragma region Clips

void AnimationEditor::DrawClips()
{
	if (!message.empty() && !HasClip())
		ImGui::TextWrapped("%s", message.c_str());
	const Animation::Rig* skeleton = HasClip() ? &source : nullptr;
	if (!skeleton && model)
		skeleton = &model->rig;
	if (skeleton && skeleton->bones.empty())
		skeleton = nullptr;
	ImGui::BeginDisabled(!skeleton || draft.active);
	if (ImGui::Button("New clip"))
		ImGui::OpenPopup("##NewClip");
	ImGui::EndDisabled();
	DrawNewClip(skeleton);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SearchField("##ClipFilter", &clipFilter);
	if (ImGui::BeginChild("##ClipList"))
	{
		const std::string current = HasClip() ? open.Key() : std::string();
		std::string chosen;
		for (const ClipSource& clip : clips)
		{
			if (!Contains(clip.name, clipFilter))
				continue;
			const std::string key = clip.Key();
			ImGui::PushID(key.c_str());
			const std::string label = clip.name + (document.contains(key) && Unsaved() ? " *" : "");
			if (ImGui::Selectable(label.c_str(), key == current, ImGuiSelectableFlags_AllowOverlap))
				chosen = key;
			if (clip.file)
			{
				ImGui::SetItemTooltip("%s", clip.Path().c_str());
				const char* extension = ".lsanim";
				ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(extension).x);
				ImGui::TextDisabled("%s", extension);
			}
			ImGui::PopID();
		}
		const std::vector<ClipSource>::const_iterator found = std::ranges::find(clips, chosen, &ClipSource::Key);
		if (!draft.active && !chosen.empty() && found != clips.end())
		{
			Inspector::ObjectPicker::Instance().Accept();
			Select(ClipSource(*found));
		}
	}
	ImGui::EndChild();
}

void AnimationEditor::DrawNewClip(const Animation::Rig* skeleton)
{
	if (!ImGui::BeginPopup("##NewClip"))
		return;
	if (!skeleton)
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	const bool entered = ImGui::InputTextWithHint("##Name", "Clip name", &newName, ImGuiInputTextFlags_EnterReturnsTrue);
	std::string folder = Folder();
	if (!FileSystemProperties::Instance()->CanUserWrite(folder + "/clip.lsanim"))
		folder = "Assets";
	ImGui::TextDisabled("Creates an .lsanim file in %s", folder.c_str());
	ImGui::BeginDisabled(newName.empty());
	if (ImGui::Button("Create") || (entered && !newName.empty()))
	{
		Animation::Rig clip;
		clip.bones = skeleton->bones;
		clip.clips.push_back({newName, 1.f});
		clip.clips.front().framesPerSecond = fps;
		Create(folder, newName, std::move(clip));
		newName.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::EndPopup();
}

#pragma endregion
