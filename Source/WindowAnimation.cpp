#define NOMINMAX
#include "WindowAnimation.h"
#include "AnimationValidation.h"
#include "AnimationImport.h"
#include "ModuleCamera3D.h"
#include "SceneFormat.h"
#include "Renderer.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ComponentTransform.h"
#include "ModuleResources.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleFileSystem.h"
#include "ResourceModel.h"
#include "GameObject.h"
#include "GameConfig.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <filesystem>
#include <cmath>

namespace
{
	using Animation::Json;
	constexpr ImU32 accent = IM_COL32(241, 161, 82, 255);
	constexpr ImU32 teal = IM_COL32(88, 207, 183, 255);

	std::string Drop(const char* kind)
	{
		std::string id;
		if (ImGui::BeginDragDropTarget())
		{
			if (auto* p = ImGui::AcceptDragDropPayload(kind)) id = static_cast<const char*>(p->Data);
			ImGui::EndDragDropTarget();
		}
		return id;
	}

	bool Number(Json& row, const char* key, const char* label, float low, float high, float initial = 0)
	{
		float value = row.value(key, initial);
		if (!ImGui::DragFloat(label, &value, .01f, low, high, "%.3f", ImGuiSliderFlags_AlwaysClamp)) return false;
		row[key] = value;
		return true;
	}

	void Text(Json& row, const char* key, const char* label)
	{
		auto field = row.value(key, "");
		if (ImGui::InputText(label, &field)) row[key] = field;
	}

	void Toggle(Json& row, const char* key, const char* label)
	{
		bool field = row.value(key, false);
		if (ImGui::Checkbox(label, &field)) row[key] = field;
	}

	void Choose(const char* label, std::string& value, const std::vector<std::string>& choices)
	{
		if (!ImGui::BeginCombo(label, value.empty() ? "Select..." : value.c_str())) return;
		for (auto& choice : choices)
		{
			if (ImGui::Selectable(choice.c_str(), choice == value)) value = choice;
		}
		ImGui::EndCombo();
	}

	std::vector<std::string> Names(const Animation::Rig& rig)
	{
		std::vector<std::string> names;
		for (auto& c : rig.clips) names.push_back(c.name);
		return names;
	}

	void Keyframe(Json& keys, Json value)
	{
		float time = value.at("time");
		auto& frames = keys.get_ref<Json::array_t&>();
		std::erase_if(frames, [time](const Json& key) { return fabsf(key.at("time").get<float>() - time) < 1e-4f; });
		frames.push_back(std::move(value));
		std::ranges::sort(frames, [](const Json& a, const Json& b) { return a.at("time") < b.at("time"); });
	}

	Json Vector(float3 value)
	{
		return {value.x, value.y, value.z};
	}

	void Binding(Json& row, const char* field, const char* label, const char* type)
	{
		auto id = row.value(field, "");
		auto title = std::string(label) + "  " + (id.empty() ? "Drop here" : id.substr(0, 8));
		ImGui::Button(title.c_str());
		auto next = Drop(type);
		if (!next.empty())
		{
			if (std::string_view(type) == "ContentBrowserItem")
			{
				auto* asset = ResourceProperties::Instance()->Find<Resource>(next.c_str());
				auto expected = std::string_view(field) == "audio" ? RESOURCE_TYPE::AUDIO_CLIP : RESOURCE_TYPE::PREFAB;
				if (asset && asset->GetType() == expected) row[field] = next;
			}
			else row[field] = next;
		}
		if (!id.empty())
		{
			ImGui::SameLine();
			ImGui::PushID(field);
			if (ImGui::SmallButton("Clear")) row.erase(field);
			ImGui::PopID();
		}
	}
}

WindowAnimation::WindowAnimation(const char* title) : Window(false)
{
	name = title;
}

void WindowAnimation::Update()
{
	ImGui::DockBesideScene(name.c_str());
	if (BeginWindow())
	{
		auto* scene = SceneProperties::Instance();
		auto* object = scene->GetSelectedGO();
		if (object && name != "Timeline")
		{
			auto* ancestor = object;
			while (ancestor->parent && ancestor->parent != scene->root && !ancestor->GetComponent(ANIMATOR)) ancestor = ancestor->parent;
			if (ancestor->GetComponent(ANIMATOR)) object = ancestor;
		}
		if (!object || object == scene->root) ImGui::TextDisabled("Select a scene node to begin.");
		else if (EditorProperties::Instance()->hierarchy.Protected(object))
		{
			preview = record = false;
			ImGui::TextDisabled("Unlock the node to edit its animation.");
		}
		else
		{
			if (selection != object->uuid)
			{
				selection = object->uuid;
				source.clear();
				destination.clear();
				bone.clear();
				message.clear();
				preview = record = false;
				activeTrack = 0;
				recorded.clear();
				shape.clear();
			}
			Draw(*object);
			if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
		}
	}
	ImGui::End();
}

void WindowAnimation::Draw(GameObject& object)
{
	ImGui::TextUnformatted(object.name.c_str());
	ImGui::Separator();
	if (name == "Timeline")
	{
		auto* director = object.GetComponent<ComponentDirector>(DIRECTOR);
		if (director) Timeline(*director);
		else if (ImGui::Button("Add Director")) object.CreateComponent(DIRECTOR);
		return;
	}
	auto* animator = object.GetComponent<ComponentAnimator>(ANIMATOR);
	if (!animator)
	{
		if (object.GetComponent(TRANSFORM) && ImGui::Button("Add Animator")) object.CreateComponent(ANIMATOR);
		return;
	}
	animator->Resolve();
	if (!animator->rig)
	{
		ImGui::TextDisabled("Load a skeleton or a standalone animation");
		ImGui::TextUnformatted("Skeleton (.skeleton)");
		Assets(animator->settings, ".skeleton", animator);
		ImGui::TextUnformatted("Clip (.animation)");
		Assets(animator->settings, ".animation", animator);
		ImGui::Button("Drop an animated model");
		auto id = Drop("ContentBrowserItem");
		if (ResourceProperties::Instance()->Find<ResourceModel>(id.c_str()))
		{
			animator->settings["model"] = id;
			animator->Reset();
		}
		return;
	}
	if (name == "Animator") Graph(*animator);
	else Clips(*animator);
}

void WindowAnimation::Assets(Json& data, const char* extension, ComponentAnimator* animator)
{
	ImGui::PushID(extension);
	ImGui::SetNextItemWidth(155);
	ImGui::InputTextWithHint("##asset", "New asset name", &assetName);
	ImGui::SameLine();
	try
	{
		if (ImGui::Button("Save as asset"))
		{
			if (assetName.empty() || !std::ranges::all_of(assetName, [](unsigned char ch)
				{ return std::isalnum(ch) || ch == '_' || ch == '-' || ch == ' '; }))
				throw std::runtime_error("Choose a filename with letters, digits, spaces, underscores or dashes.");
			std::string path = "Assets/" + assetName + extension;
			if (std::filesystem::exists(path) || std::filesystem::exists(path + ".meta")) throw std::runtime_error("An asset already has that name.");
			auto saved = animator ? animator->ExportAsset(extension, assetSlot - 1) : data;
			saved.erase("sequence");
			GameFiles::Write(path, saved.dump(2));
			ProjectManager::FolderSystemUpdate(FileSystemProperties::Instance()->rootFolder);
			ResourceProperties::Instance()->requestFullFolderFileCheck = true;
			message = "Saved " + path;
		}
		ImGui::SameLine();
		ImGui::Button("Drop asset");
		auto id = Drop("ContentBrowserItem");
		if (!id.empty())
		{
			auto asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			if (!asset || asset->GetType() != RESOURCE_TYPE::ANIMATION_DATA || !asset->GetAssetsFile().ends_with(extension) ||
				!FileSystemProperties::Instance()->CanUserRead(asset->GetAssetsFile()))
				throw std::runtime_error(std::string("Expected ") + extension);
			auto saved = Json::parse(GameFiles::Read(asset->GetAssetsFile()));
			if (!saved.is_object()) throw std::runtime_error("Invalid animation asset");
			auto original = data;
			try
			{
				if (animator)
				{
					animator->ApplyAsset(extension, saved, assetSlot - 1);
					if (std::string_view(extension) == ".animator") data["controller"] = id;
				}
				else
				{
					Animation::ValidateSettings(saved, true);
					data = saved;
					data["sequence"] = id;
				}
			}
			catch (...)
			{
				data = original;
				if (animator) animator->Reset();
				throw;
			}
			message = "Loaded " + asset->GetName();
		}
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
	ImGui::PopID();
}

void WindowAnimation::Ruler(float& time, float length, const Json& marks)
{
	length = std::max(.001f, length);
	float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
	auto top = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##ruler", {width, 52});
	if (ImGui::IsItemActive())
	{
		float x = (ImGui::GetMousePos().x - top.x) / width;
		time = std::clamp(std::round(x * length * fps) / fps, 0.f, length);
	}
	auto* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(top, {top.x + width, top.y + 52}, IM_COL32(27, 30, 37, 255), 3);
	float step = std::max(1.f, std::ceil(length * fps * 70 / width));
	for (float frame = 0; frame <= length * fps; frame += step)
	{
		float x = top.x + width * frame / (fps * length);
		draw->AddLine({x, top.y}, {x, top.y + 52}, IM_COL32(80, 85, 96, 165));
		draw->AddText({x + 4, top.y + 3}, IM_COL32(176, 182, 198, 255), std::to_string(int(frame)).c_str());
	}
	for (auto& marker : marks)
	{
		float x = top.x + width * marker.value("time", marker.value("start", 0.f)) / length;
		if (marker.contains("end"))
		{
			float end = top.x + width * marker.at("end").get<float>() / length;
			draw->AddLine({x, top.y + 33}, {end, top.y + 33}, teal, 2);
			draw->AddLine({end, top.y + 28}, {end, top.y + 38}, teal, 2);
		}
		draw->AddQuadFilled({x, top.y + 27}, {x + 5, top.y + 33}, {x, top.y + 39}, {x - 5, top.y + 33}, teal);
	}
	float x = top.x + width * std::clamp(time / length, 0.f, 1.f);
	draw->AddLine({x, top.y}, {x, top.y + 52}, accent, 2);
}

void WindowAnimation::Clips(ComponentAnimator& animator)
{
	Assets(animator.settings, ".animation", &animator);
	if (!animator.rig) return;
	auto modelId = animator.settings.value("model", "");
	auto* model = ResourceProperties::Instance()->Find<ResourceModel>(modelId.c_str());
	if (model && GameTime::IsStopped() && FileSystemProperties::Instance()->IsAssetPath(model->GetAssetsFile()))
	{
		if (ImGui::Button("Reimport clips"))
		{
			try
			{
				Animation::ReimportClips(*model);
				message = "Reimported source clips. Local edits are preserved.";
			}
			catch (const std::exception& e)
			{
				message = e.what();
			}
			return;
		}
	}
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
		return;
	}
	auto* clip = animator.rig->Find(current);
	if (!clip) return;
	float t = animator.time;
	if (ImGui::Button(preview ? "Pause" : "Preview")) preview = !preview;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(74);
	ImGui::DragFloat("Rate", &animator.speed, .01f, -10, 10, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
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
		if (animator.loop) t = Animation::Wrap(t, clip->length);
		else if ((t >= clip->length && animator.speed >= 0) || (t <= 0 && animator.speed < 0))
		{
			t = std::clamp(t, 0.f, clip->length);
			preview = false;
		}
	}
	ImGui::SetNextItemWidth(100);
	ImGui::DragFloat("FPS", &fps, 1, 1, 240, "%.0f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	ImGui::Text("Frame %d / %d    %.3f s", int(t * fps), int(clip->length * fps), t);
	std::vector<std::string> bones;
	for (auto& b : animator.rig->bones) bones.push_back(b.name);
	Choose("Bone", bone, bones);
	animator.selectedBone = bone;
	Json marks = Json::array();
	int index = animator.rig->Index(bone);
	for (auto& track : clip->tracks)
	{
		if (track.bone != index) continue;
		for (auto& key : track.positions) marks.push_back({{"time", key.time}});
		for (auto& key : track.scales) marks.push_back({{"time", key.time}});
		for (auto& key : track.rotations) marks.push_back({{"time", key.time}});
	}
	for (auto& e : animator.settings.at("events"))
		if (e.at("clip") == current) marks.push_back(e);
	Ruler(t, clip->length, marks);
	if (t != animator.time) animator.Seek(t);
	if (ImGui::CollapsingHeader("Dope sheet")) DopeSheet(animator, *clip);
	t = animator.time;
	index = animator.rig->Index(bone);
	if (index >= 0)
	{
		auto pose = animator.LocalPose(index);
		float3 angles = pose.rotation.ToEulerXYZ() * RADTODEG;
		bool changed = ImGui::DragFloat3("Position", &pose.position.x, .002f);
		changed |= ImGui::DragFloat3("Rotation", &angles.x, .2f);
		changed |= ImGui::DragFloat3("Scale", &pose.scale.x, .005f);
		pose.rotation = Quat::FromEulerXYZ(angles.x * DEGTORAD, angles.y * DEGTORAD, angles.z * DEGTORAD);
		if (changed) animator.Preview(bone, pose);
		if (ImGui::Button("Key pose") || (record && changed))
		{
			animator.KeyPose(bone, pose);
			return;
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
	}
	auto rebuild = [&]
	{
		animator.Reset();
		animator.Resolve();
		if (animator.rig && animator.rig->Find(current)) animator.Play(current, 0, animator.loop, t);
	};
	if (index >= 0 && ImGui::CollapsingHeader("Curve editor") && CurveEditor(animator, *clip, index, t))
	{
		rebuild();
		return;
	}
	if (ImGui::CollapsingHeader("Clip range and keys"))
	{
		float length = clip->length;
		float offset = 0;
		auto& data = animator.settings;
		if (data.contains("edits") && data.at("edits").contains(current))
			offset = data.at("edits").at(current).value("offset", 0.f);
		bool edited = ImGui::DragFloat("Source in", &offset, .01f, 0, 86400);
		edited |= ImGui::DragFloat("Length", &length, .01f, .001f, 86400);
		if (edited)
		{
			auto& edit = data["edits"][current];
			edit["name"] = current;
			edit["length"] = length;
			edit["offset"] = offset;
			if (!edit.contains("bones")) edit["bones"] = Json::object();
			rebuild();
			return;
		}
		if (data.contains("edits") && data.at("edits").contains(current))
		{
			auto& tracks = data.at("edits").at(current).at("bones");
			if (tracks.contains(bone))
			{
				auto& keys = tracks.at(bone);
				bool dirty = false;
				for (size_t i = 0; i < keys.size(); ++i)
				{
					auto& key = keys.at(i);
					ImGui::PushID(int(i));
					if (ImGui::SmallButton("Go")) animator.Seek(key.at("time"));
					ImGui::SameLine();
					ImGui::SetNextItemWidth(110);
					dirty |= Number(key, "time", "##time", 0, length);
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
				if (dirty)
				{
					std::ranges::stable_sort(keys.get_ref<Json::array_t&>(), [](auto& a, auto& b) { return a.at("time") < b.at("time"); });
					rebuild();
					return;
				}
			}
			if (ImGui::Button("Revert clip edits"))
			{
				data.at("edits").erase(current);
				if (data.at("edits").empty()) data.erase("edits");
				rebuild();
				return;
			}
		}
	}
	std::vector<std::string> shapes;
	for (auto& skin : animator.rig->skins)
	{
		for (auto& [key, deltas] : skin.shapes) if (!std::ranges::contains(shapes, key)) shapes.push_back(key);
	}
	if (!shapes.empty())
	{
		Choose("Morph target", shape, shapes);
		if (!shape.empty())
		{
			if (ImGui::SliderFloat("Weight", &weight, -1, 2))
			{
				animator.overrides[shape] = weight;
				animator.Seek(animator.time);
			}
			if (ImGui::SmallButton("Key morph"))
			{
				auto& edit = animator.settings["edits"][current];
				edit["name"] = current;
				edit["length"] = clip->length;
				if (!edit.contains("bones")) edit["bones"] = Json::object();
				auto& keys = edit["shapes"][shape];
				if (!keys.is_array()) keys = Json::array();
				Keyframe(keys, {{"time", animator.time}, {"value", weight}});
				rebuild();
				return;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("Release morph"))
			{
				animator.overrides.erase(shape);
				animator.Seek(animator.time);
			}
		}
	}
	ImGui::InputTextWithHint("##event", "Event name", &eventName);
	ImGui::SameLine();
	if (ImGui::Button("Add event") && !eventName.empty())
		animator.settings["events"].push_back({{"clip", current}, {"time", animator.time}, {"name", eventName}});
	auto& events = animator.settings.at("events");
	for (size_t i = 0; i < events.size(); ++i)
	{
		auto& e = events.at(i);
		if (e.at("clip") != current) continue;
		ImGui::PushID(int(i));
		bool remove = false;
		if (ImGui::TreeNode(e.at("name").get_ref<const std::string&>().c_str()))
		{
			Number(e, "time", "Time", 0, clip->length);
			Number(e, "end", "End", 0, clip->length);
			Text(e, "data", "Payload");
			Binding(e, "audio", "Audio", "ContentBrowserItem");
			Binding(e, "prefab", "Spawn prefab", "ContentBrowserItem");
			int burst = e.value("burst", 0);
			if (ImGui::DragInt("Particles", &burst, 1, 0, 4096)) e["burst"] = burst;
			remove = ImGui::Button("Remove event");
			ImGui::TreePop();
		}
		ImGui::PopID();
		if (remove) { events.erase(i); break; }
	}
}

namespace
{
	void Option(Json& row, const char* field, const char* label, const std::vector<std::string>& choices)
	{
		auto old = row.value(field, "");
		auto value = old;
		Choose(label, value, choices);
		if (old != value) row[field] = value;
	}

	bool Values(Json& row, const char* field, const char* label)
	{
		auto& values = row.at(field);
		if (values.is_number()) return Number(row, field, label, -100000, 100000);
		if (!values.is_array() || values.empty() || values.size() > 4) return false;
		float data[4]{};
		for (size_t i = 0; i < values.size(); ++i) data[i] = values.at(i);
		if (!ImGui::DragScalarN(label, ImGuiDataType_Float, data, int(values.size()), .01f)) return false;
		for (size_t i = 0; i < values.size(); ++i) values[i] = data[i];
		return true;
	}

	template<class F>
	void Rows(Json& data, const char* key, const char* title, F edit)
	{
		if (!data.contains(key)) return;
		auto& rows = data.at(key);
		ImGui::PushID(key);
		for (size_t i = 0; i < rows.size(); ++i)
		{
			auto& row = rows.at(i);
			ImGui::PushID(int(i));
			bool remove = false;
			auto label = row.value("clip", row.value("bone", row.value("to", row.value("kind", ""))));
			if (ImGui::TreeNode("##row", "%s %zu   %s", title, i + 1, label.c_str()))
			{
				edit(row);
				remove = ImGui::SmallButton("Remove");
				ImGui::SameLine();
				if (ImGui::SmallButton("Up") && i > 0) std::swap(rows[i], rows[i - 1]);
				ImGui::TreePop();
			}
			ImGui::PopID();
			if (remove)
			{
				rows.erase(i);
				break;
			}
		}
		ImGui::PopID();
	}

	void Condition(Json& row)
	{
		Text(row, "parameter", "Parameter");
		Option(row, "op", "Operator", {">", ">=", "<", "<=", "==", "!=", "trigger"});
		Number(row, "value", "Threshold", -100000, 100000);
	}

	void Tree(Json& state, const std::vector<std::string>& clips)
	{
		Text(state, "group", "Group path");
		if (ImGui::SmallButton("Add blend sample"))
		{
			state["points"].push_back({{"clip", state.at("clip")}, {"x", 0}, {"y", 0}});
			if (!state.contains("sync")) state["sync"] = true;
		}
		if (!state.contains("points")) return;
		Text(state, "x", "X parameter");
		Text(state, "y", "Y parameter");
		Toggle(state, "sync", "Synchronize");
		Rows(state, "points", "Sample", [&](Json& point)
		{
			Option(point, "clip", "Motion", clips);
			Number(point, "x", "X", -10000, 10000);
			Number(point, "y", "Y", -10000, 10000);
		});
	}
}

void WindowAnimation::Graph(ComponentAnimator& animator)
{
	auto& data = animator.settings;
	Choose("Asset type", assetType, {".animator", ".skeleton", ".bonemask", ".retarget", ".motion"});
	if (assetType == ".bonemask" || assetType == ".retarget")
	{
		ImGui::InputInt(assetType == ".bonemask" ? "Layer number" : "Source number", &assetSlot);
		assetSlot = std::max(1, assetSlot);
	}
	Assets(data, assetType.c_str(), &animator);
	if (!animator.rig) return;
	auto names = Names(*animator.rig);
	std::vector<std::string> bones;
	for (auto& b : animator.rig->bones) bones.push_back(b.name);
	auto& states = data.at("states");
	auto& edges = data.at("transitions");
	ImGui::Text("Playing %s   %.3fs   %.2fx   Pose %llu", animator.current.c_str(), animator.time, animator.speed,
		static_cast<unsigned long long>(animator.generation));
	if (ImGui::BeginChild("##graph", {0, 230}, true, ImGuiWindowFlags_HorizontalScrollbar))
	{
		auto* draw = ImGui::GetWindowDrawList();
		auto origin = ImGui::GetCursorScreenPos();
		std::map<std::string, ImVec2> positions;
		for (size_t i = 0; i < states.size(); ++i)
		{
			auto& row = states.at(i);
			positions[row.at("clip").get<std::string>()] = {
				origin.x + row.value("left", 14.f + float(i % 4) * 156),
				origin.y + row.value("top", 12.f + float(i / 4) * 74)};
		}
		for (auto& edge : edges)
		{
			auto from = positions.find(edge.value("from", "*"));
			auto to = positions.find(animator.EntryClip(edge.value("to", "")));
			if (from == positions.end() || to == positions.end()) continue;
			ImVec2 a(from->second.x + 121, from->second.y + 21);
			ImVec2 b(to->second.x, to->second.y + 21);
			draw->AddBezierCubic(a, {a.x + 45, a.y}, {b.x - 45, b.y}, b, teal, 2);
			draw->AddTriangleFilled(b, {b.x - 8, b.y - 5}, {b.x - 8, b.y + 5}, teal);
		}
		for (size_t i = 0; i < states.size(); ++i)
		{
			auto& row = states.at(i);
			auto clip = row.at("clip").get<std::string>();
			auto p = positions.at(clip);
			ImGui::SetCursorScreenPos(p);
			ImGui::PushID(int(i));
			ImGui::InvisibleButton("state", {121, 42});
			if (ImGui::IsItemClicked())
			{
				if (ImGui::GetIO().KeyShift) destination = clip;
				else source = clip;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && animator.rig->Find(clip))
			{
				animator.Play(clip, .15f, true);
				preview = GameTime::IsStopped();
			}
			if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
			{
				auto delta = ImGui::GetIO().MouseDelta;
				row["left"] = std::max(0.f, p.x - origin.x + delta.x);
				row["top"] = std::max(0.f, p.y - origin.y + delta.y);
			}
			ImVec2 end(p.x + 121, p.y + 42);
			draw->AddRectFilled(p, end, IM_COL32(44, 49, 61, 255), 5);
			draw->AddRect(p, end, clip == animator.current ? accent : (clip == source ? teal : IM_COL32(86, 95, 110, 255)), 5);
			draw->PushClipRect(p, end, true);
			draw->AddText({p.x + 7, p.y + 3}, IM_COL32_WHITE, clip.c_str());
			draw->AddText({p.x + 7, p.y + 21}, teal, row.value("group", row.contains("points") ? "Blend tree" : "Motion").c_str());
			draw->PopClipRect();
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	if (ImGui::CollapsingHeader("State machine", ImGuiTreeNodeFlags_DefaultOpen))
	{
		auto from = names;
		auto destinations = names;
		from.insert(from.begin(), "*");
		auto addSource = [&](std::string value)
		{
			if (!std::ranges::contains(from, value)) from.push_back(value);
		};
		if (data.contains("machines"))
		{
			for (auto& [path, machine] : data.at("machines").items())
			{
				destinations.push_back("@" + path);
				addSource(path + "/*");
			}
		}
		if (ImGui::TreeNode("Nested state machines"))
		{
			ImGui::InputTextWithHint("Group", "Locomotion/Ground", &groupPath);
			Choose("Entry", groupEntry, destinations);
			if (ImGui::SmallButton("Add machine") && !groupPath.empty() && !groupEntry.empty())
				data["machines"][groupPath] = {{"entry", groupEntry}, {"leave", "@exit"}};
			if (data.contains("machines"))
			{
				auto exits = destinations;
				exits.push_back("@exit");
				auto& machines = data.at("machines");
				std::string remove;
				for (auto& [path, machine] : machines.items())
				{
					ImGui::PushID(path.c_str());
					ImGui::TextUnformatted(path.c_str());
					Option(machine, "entry", "Enter", destinations);
					Option(machine, "leave", "Exit to", exits);
					if (ImGui::SmallButton("Remove machine")) remove = path;
					ImGui::PopID();
				}
				if (!remove.empty()) machines.erase(remove);
			}
			ImGui::TreePop();
		}
		destinations.push_back("@exit");
		for (auto& state : states)
		{
			auto group = state.value("group", "");
			if (!group.empty()) addSource(group + "/*");
		}
		Choose("From", source, from);
		Choose("To", destination, destinations);
		if (ImGui::Button("Add state") && animator.rig->Find(destination) &&
			std::ranges::none_of(states, [&](auto& row) { return row.at("clip") == destination; }))
			states.push_back({{"clip", destination}});
		ImGui::SameLine();
		if (ImGui::Button("Connect") && !source.empty() && !destination.empty())
			edges.push_back({{"from", source}, {"to", destination}, {"fade", .15f}, {"loop", true}, {"interrupt", true}});
		ImGui::SameLine();
		if (ImGui::Button("Set entry") && destination != "@exit" && animator.rig->Find(animator.EntryClip(destination))) data["clip"] = destination;
		Rows(data, "states", "State", [&](Json& row) { Tree(row, names); });
		Rows(data, "transitions", "To", [&](Json& row)
		{
			Option(row, "from", "From", from);
			Option(row, "to", "To", destinations);
			Number(row, "fade", "Crossfade", 0, 60, .15f);
			Number(row, "exit", "Exit phase", 0, 1);
			Toggle(row, "sync", "Match phase");
			Toggle(row, "loop", "Loop");
			Toggle(row, "interrupt", "Allow interruption");
			if (row.contains("parameter")) Condition(row);
			if (ImGui::SmallButton("+ Condition")) row["conditions"].push_back({{"parameter", parameter}, {"op", ">"}, {"value", 0}});
			Rows(row, "conditions", "Condition", Condition);
		});
	}
	if (ImGui::CollapsingHeader("Parameters and layers"))
	{
		ImGui::InputText("Parameter", &parameter);
		Choose("Parameter type", parameterKind, {"Boolean", "Integer", "Float", "Trigger"});
		if (ImGui::Button("Add parameter") && !parameter.empty())
		{
			data["parameters"][parameter] = 0.f;
			data["types"][parameter] = parameterKind;
			animator.parameters[parameter] = 0.f;
		}
		for (auto& [key, value] : animator.parameters)
		{
			auto type = data.contains("types") ? data.at("types").value(key, "Float") : "Float";
			bool changed = false;
			if (type == "Trigger")
			{
				if (ImGui::Button(key.c_str())) animator.SetParameter(key, 1);
				continue;
			}
			if (type == "Boolean")
			{
				bool enabled = value != 0;
				changed = ImGui::Checkbox(key.c_str(), &enabled);
				if (changed) animator.SetParameter(key, enabled ? 1.f : 0.f);
			}
			else
			{
				changed = ImGui::DragFloat(key.c_str(), &value, type == "Integer" ? 1.f : .01f, 0, 0, type == "Integer" ? "%.0f" : "%.3f");
				if (changed) animator.SetParameter(key, value);
			}
			if (changed && GameTime::IsStopped()) data["parameters"][key] = value;
		}
		if (ImGui::Button("Add layer") && !names.empty()) data["layers"].push_back({{"clip", animator.current}, {"weight", 1}});
		Rows(data, "layers", "Layer", [&](Json& row)
		{
			Option(row, "clip", "Motion", names);
			Number(row, "weight", "Weight", 0, 1, 1);
			Text(row, "weightParameter", "Weight parameter");
			Toggle(row, "additive", "Additive");
			Tree(row, names);
			if (ImGui::TreeNode("Bone mask"))
			{
				if (ImGui::SmallButton("All bones")) row.erase("mask");
				for (auto& b : bones)
				{
					float weight = row.contains("mask") ? row.at("mask").value(b, 0.f) : 1.f;
					if (ImGui::SliderFloat(b.c_str(), &weight, 0, 1))
					{
						if (!row.contains("mask")) for (auto& name : bones) row["mask"][name] = 1.f;
						row["mask"][b] = weight;
					}
				}
				ImGui::TreePop();
			}
		});
	}
	if (ImGui::CollapsingHeader("Retargeting"))
	{
		if (ImGui::Button("Use current reference pose"))
		{
			Animation::Rig reference;
			reference.bones = animator.rig->bones;
			for (int i = 0; i < int(reference.bones.size()); ++i) reference.bones[i].rest = animator.LocalPose(i);
			data["reference"] = reference.Write();
		}
		if (data.contains("reference"))
		{
			ImGui::SameLine();
			if (ImGui::Button("Use bind pose")) data.erase("reference");
		}
		ImGui::Button("Drop source model");
		auto id = Drop("ContentBrowserItem");
		if (!id.empty() && ResourceProperties::Instance()->Find<ResourceModel>(id.c_str()))
			data["sources"].push_back({{"model", id}, {"prefix", "Imported_"}, {"humanoid", true}});
		Rows(data, "sources", "Source", [&](Json& row)
		{
			Text(row, "prefix", "Prefix");
			Toggle(row, "humanoid", "Match humanoid aliases");
			Number(row, "scale", "Translation scale", .001f, 10000, 1);
			auto* model = ResourceProperties::Instance()->Find<ResourceModel>(row.at("model").get_ref<const std::string&>().c_str());
			if (!model) return;
			if (auto other = model->AnimationRig())
			{
				if (ImGui::SmallButton("Auto map")) row.erase("map");
				for (auto& b : other->bones)
				{
					auto target = row.contains("map") ? row.at("map").value(b.name, b.name) : b.name;
					auto old = target;
					Choose(b.name.c_str(), target, bones);
					if (old != target) row["map"][b.name] = target;
				}
			}
		});
		if (ImGui::Button("Rebuild clips"))
		{
			animator.Reset();
			return;
		}
	}
	if (ImGui::CollapsingHeader("Root motion and matching"))
	{
		Option(data, "rootMotion", "Mode", {"InPlace", "Apply", "Hybrid"});
		Option(data, "root", "Motion bone", bones);
		if (data.at("rootMotion") == "InPlace") Toggle(data, "lockRoot", "Remove horizontal travel and turn");
		if (data.at("rootMotion") == "Hybrid")
		{
			for (auto axis : {"applyX", "applyY", "applyZ", "applyTurn"})
			{
				if (!data.contains(axis)) data[axis] = std::string(axis) == "applyX" || std::string(axis) == "applyZ";
				Toggle(data, axis, axis);
			}
		}
		Number(data, "prediction", "Prediction horizon", 0, 3, .35f);
		Number(data, "switchCost", "Switch penalty", 0, 100, .03f);
		Number(data, "matchFade", "Match fade", 0, 10, .14f);
		if (ImGui::Button("Capture motion sample") && !animator.current.empty())
		{
			Json row = {{"clip", animator.current}, {"time", animator.time}, {"pose", Json::object()}};
			for (size_t i = 0; i < bones.size(); ++i) row["pose"][bones[i]] = Vector(animator.matrices[i].TranslatePart());
			data["motion"].push_back(row);
		}
		Rows(data, "motion", "Sample", [&](Json& row)
		{
			Number(row, "x", "Velocity X", -100, 100);
			Number(row, "z", "Velocity Z", -100, 100);
			Number(row, "turn", "Turn", -360, 360);
		});
	}
	if (ImGui::CollapsingHeader("IK and physics"))
	{
		Choose("Bone", bone, bones);
		if (ImGui::Button("Add constraint") && !bone.empty())
			data["constraints"].push_back({{"bone", bone}, {"kind", "TwoBone"}, {"target", {0, 1, 0}}, {"weight", 1.f}});
		ImGui::SameLine();
		if (ImGui::Button("Ground foot") && !bone.empty()) data["feet"].push_back({{"bone", bone}, {"offset", .04f}});
		Rows(data, "constraints", "Constraint", [&](Json& row)
		{
			Option(row, "kind", "Solver", {"TwoBone", "FABRIK", "Aim", "LookAt"});
			Values(row, "target", "Target");
			Binding(row, "targetNode", "Track scene node", "Nodes");
			int length = row.value("length", 2);
			if (ImGui::SliderInt("Links", &length, 1, 64)) row["length"] = length;
			if (ImGui::SmallButton("Add pole")) row["pole"] = {0, 0, 1};
			if (row.contains("pole")) Values(row, "pole", "Pole");
			Number(row, "weight", "Weight", 0, 1, 1);
		});
		Option(data, "pelvis", "Pelvis", bones);
		Number(data, "groundRange", "Ground probe", .02f, 5, .35f);
		Rows(data, "feet", "Foot", [&](Json& row)
		{
			Option(row, "bone", "Bone", bones);
			Number(row, "offset", "Sole height", 0, 5, .04f);
			Number(row, "weight", "Weight", 0, 1, 1);
		});
		if (ImGui::Button("Build ragdoll") && !data.contains("bodies")) animator.ConfigureBodies(true);
		Number(data, "drive", "Active drive", 0, 1000);
		ImGui::SliderFloat("Ragdoll weight", &animator.physicsWeight, 0, 1);
	}
	if (ImGui::CollapsingHeader("Evaluation"))
	{
		Toggle(data, "cpuSkinning", "CPU skinning");
		Number(data, "lodDistance", "LOD distance", 0, 10000, 35);
		Number(data, "lodRate", "Distant updates per second", 1, 60, 15);
		if (ImGui::TreeNode("Distant bone branches"))
		{
			ImGui::TextWrapped("Choose branches to hold in the bind pose at a distance.");
			for (auto& name : bones)
			{
				bool disabled = data.contains("lodBones") && std::ranges::contains(data.at("lodBones").get_ref<Json::array_t&>(), Json(name));
				if (!ImGui::Checkbox(name.c_str(), &disabled)) continue;
				if (disabled) data["lodBones"].push_back(name);
				else std::erase(data.at("lodBones").get_ref<Json::array_t&>(), Json(name));
				animator.UpdateDetail(false);
			}
			ImGui::TreePop();
		}
		ImGui::Text("Distance %.2f m   Interval %.2f ms", animator.distance, animator.updateInterval * 1000);
		ImGui::Text("Pose %.3f ms   Sampled bones %zu / %zu", animator.evaluationMs, animator.sampledBones, animator.rig->bones.size());
	}
	if (GameTime::IsStopped() && preview)
	{
		if (ImGui::Button("Stop graph preview")) preview = false;
		animator.Advance(ImGui::GetIO().DeltaTime);
		animator.Evaluate();
		animator.events.clear();
	}
	else if (GameTime::IsStopped() && ImGui::IsAnyItemActive() && !animator.editBone)
	{
		animator.TrackTargets(SceneProperties::Instance()->root);
		animator.Seek(animator.time);
	}
}

void WindowAnimation::Timeline(ComponentDirector& director)
{
	auto& data = director.settings;
	Assets(data, ".timeline");
	Number(data, "length", "Duration", .01f, 86400, 5);
	float length = data.at("length");
	auto& tracks = data.at("tracks");
	if (draft.empty()) draft = "Animation";
	Choose("Track type", draft, {"Animation", "Position", "Rotation", "Scale", "Active", "Morph", "Material",
		"FOV", "Camera", "Audio", "Event", "Subtitle", "Sequence"});
	float t = director.time;
	if (ImGui::Button("Add track"))
	{
		tracks.push_back({{"kind", draft}, {"start", t}, {"end", length}, {"keys", Json::array()}});
		activeTrack = int(tracks.size()) - 1;
	}
	ImGui::SameLine();
	if (ImGui::Button(preview ? "Pause" : "Preview")) preview = !preview;
	ImGui::SameLine();
	if (ImGui::Button("Rewind")) t = 0;
	ImGui::SameLine();
	ImGui::Checkbox("Record", &record);
	if (preview && GameTime::IsStopped())
	{
		t += ImGui::GetIO().DeltaTime;
		if (t >= length)
		{
			if (data.at("loop")) t = Animation::Wrap(t, length);
			else preview = false;
		}
	}
	ImGui::SliderFloat("Seconds", &t, 0, length);
	Ruler(t, length, tracks);
	if (t != director.time)
	{
		director.time = std::clamp(t, 0.f, length);
		if (!GameTime::IsStopped()) director.Command("seek", director.time);
	}
	for (size_t i = 0; i < tracks.size(); ++i)
	{
		auto& track = tracks.at(i);
		auto label = track.at("kind").get<std::string>() + "   " + track.value("clip", track.value("name", ""));
		ImGui::PushID(int(i));
		auto p = ImGui::GetCursorScreenPos();
		float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
		if (ImGui::Selectable(label.c_str(), activeTrack == int(i), 0, {width, 25})) activeTrack = int(i);
		auto id = Drop("Nodes");
		if (!id.empty()) track["target"] = id;
		auto* draw = ImGui::GetWindowDrawList();
		float x = p.x + width * track.value("start", 0.f) / length;
		float y = p.x + width * track.value("end", length) / length;
		draw->AddLine({x, p.y + 21}, {y, p.y + 21}, track.value("mute", false) ? IM_COL32(110,110,110,255) : teal, 3);
		if (track.contains("keys"))
		{
			for (auto& key : track.at("keys"))
			{
				float u = (key.at("time").get<float>() - track.value("offset", 0.f)) / std::max(.01f, track.value("speed", 1.f));
				draw->AddCircleFilled({x + width * u / length, p.y + 21}, 4, accent);
			}
		}
		draw->AddLine({p.x + width * t / length, p.y}, {p.x + width * t / length, p.y + 25}, accent);
		ImGui::PopID();
	}
	if (tracks.empty()) return;
	if (GameTime::IsStopped() && ImGui::CollapsingHeader("Camera preview", ImGuiTreeNodeFlags_DefaultOpen))
		PreviewTimeline(director);
	activeTrack = std::clamp(activeTrack, 0, int(tracks.size()) - 1);
	auto& row = tracks.at(activeTrack);
	auto kind = row.value("kind", "");
	ImGui::Separator();
	if (ImGui::SmallButton("Delete track"))
	{
		tracks.erase(size_t(activeTrack));
		return;
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Move up") && activeTrack > 0)
	{
		std::swap(row, tracks[activeTrack - 1]);
		--activeTrack;
		return;
	}
	ImGui::SameLine();
	Toggle(row, "mute", "Mute");
	Binding(row, "target", "Target", "Nodes");
	auto* root = SceneProperties::Instance()->root;
	auto* target = row.contains("target") ? Scripts::Find(root, row.at("target")) : director.owner;
	ImGui::SameLine();
	ImGui::TextDisabled("%s", target ? target->name.c_str() : "Missing node");
	Number(row, "start", "Start", 0, length);
	float start = row.value("start", 0.f);
	Number(row, "end", "End", start, length, length);
	Number(row, "speed", "Time scale", .01f, 100, 1);
	Number(row, "offset", "Source in", 0, 86400);
	if (kind == "Animation")
	{
		auto* animator = target ? target->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
		if (animator) animator->Resolve();
		if (animator && animator->rig) Option(row, "clip", "Motion", Names(*animator->rig));
		else Text(row, "clip", "Motion");
		Number(row, "fade", "Blend in", 0, 10);
		Toggle(row, "loop", "Repeat");
	}
	else if (kind == "Camera")
	{
		Binding(row, "source", "From camera", "Nodes");
		Binding(row, "destination", "To camera", "Nodes");
	}
	else if (kind == "Subtitle") Text(row, "text", "Subtitle");
	else if (kind == "Audio") Binding(row, "audio", "Audio", "ContentBrowserItem");
	else if (kind == "Event")
	{
		Text(row, "name", "Name");
		Text(row, "data", "Payload");
		int count = row.value("burst", 0);
		if (ImGui::DragInt("Particles", &count, 1, 0, 4096)) row["burst"] = count;
		Binding(row, "prefab", "Spawn prefab", "ContentBrowserItem");
	}
	else if (kind != "Sequence")
	{
		if (kind == "Material" || kind == "Morph") Text(row, "property", "Property");
		Json value = kind == "FOV" ? 60.f : 0.f;
		auto* tr = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		if (kind == "Position") value = Vector(tr ? tr->position : float3::zero);
		if (kind == "Rotation") value = Vector(tr ? tr->rotation : float3::zero);
		if (kind == "Scale") value = Vector(tr ? tr->localScale : float3::one);
		if (kind == "Active") value = target && target->active ? 1.f : 0.f;
		if (kind == "Material")
		{
			if (!row.contains("keys") || row.at("keys").empty()) Toggle(row, "color", "RGBA");
			if (row.value("color", false)) value = {1, 1, 1, 1};
		}
		float local = std::max(0.f, (t - start) * row.value("speed", 1.f) + row.value("offset", 0.f));
		if (!row.contains("keys")) row["keys"] = Json::array();
		bool capture = ImGui::Button("Key current value");
		if (record && tr && GameTime::IsStopped())
		{
			auto key = std::to_string(activeTrack) + target->uuid + kind;
			if (recorded.contains(key) && recorded.at(key) != value) capture = true;
			recorded[key] = value;
		}
		if (capture) Keyframe(row.at("keys"), {{"time", local}, {"value", value}, {"mode", "Linear"}});
		Rows(row, "keys", "Key", [](Json& key)
		{
			Number(key, "time", "Local time", 0, 86400);
			Values(key, "value", "Value");
			Option(key, "mode", "Interpolation", {"Step", "Linear", "Curve"});
			Number(key, "in", "In tangent", -10000, 10000);
			Number(key, "out", "Out tangent", -10000, 10000);
		});
		auto& keys = row.at("keys").get_ref<Json::array_t&>();
		std::ranges::stable_sort(keys, [](auto& a, auto& b) { return a.at("time") < b.at("time"); });
	}
}

void WindowAnimation::PreviewTimeline(ComponentDirector& director)
{
	if (!Graphics::Recording()) return;
	auto* cameras = CameraProperties::Instance();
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
	auto* authored = SceneProperties::Instance()->root;
	auto snapshot = Scripts::Snapshot(authored);
	CameraScope restore{cameras, {}, cameras->mainCameraId};
	restore.list.swap(cameras->gameCameras);
	cameras->mainCameraId = -1;
	try
	{
		auto copy = SceneFormat::Instantiate(snapshot, false);
		auto* node = Scripts::Find(copy.get(), director.owner->uuid);
		auto* sequence = node ? node->GetComponent<ComponentDirector>(DIRECTOR) : nullptr;
		if (!sequence) return;
		sequence->Sample(copy.get(), director.time, director.time, nullptr);
		Camera view;
		if (auto* selected = cameras->Main())
		{
			selected->SyncTransform();
			view.CopyView(selected->camera);
		}
		else view.CopyView(cameras->editorCamera);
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
		else if (channel == 1) values[i] = pose.rotation.ToEulerXYZ()[axis] * RADTODEG;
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

