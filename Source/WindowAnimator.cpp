#define NOMINMAX
#include "WindowAnimation.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"
#include "InspectorReference.h"
#include "AnimationValidation.h"
#include "AnimationWidgets.h"
#include "ComponentAnimator.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ResourceModel.h"
#include "GameObject.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

using namespace AnimationWidgets;

namespace
{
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
			if (!state.contains("sync"))
				state["sync"] = true;
		}
		if (!state.contains("points"))
			return;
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
	Choose("Asset type", assetType, {".animator", ".skeleton", ".bonemask", ".retarget", ".motion"});
	if (assetType == ".bonemask" || assetType == ".retarget")
	{
		ImGui::InputInt(assetType == ".bonemask" ? "Layer number" : "Source number", &assetSlot);
		assetSlot = std::max(1, assetSlot);
	}
	Assets(animator.settings, assetType.c_str(), &animator);
	if (!animator.rig)
		return;
	ImGui::Text("Playing %s   %.3fs   %.2fx   Pose %llu", animator.current.c_str(), animator.time, animator.speed,
		static_cast<unsigned long long>(animator.generation));
	Canvas(animator);
	StateMachine(animator);
	if (ImGui::CollapsingHeader("Parameters and layers"))
	{
		Parameters(animator);
		LayerRows(animator);
	}
	Retargeting(animator);
	if (!animator.rig)
		return;
	RootMotion(animator);
	Constraints(animator);
	Evaluation(animator);
	if (GameTime::IsStopped() && preview)
	{
		if (ImGui::Button("Stop graph preview"))
			preview = false;
		animator.Advance(ImGui::GetIO().DeltaTime);
		animator.Evaluate();
		animator.events.clear();
	}
	else if (GameTime::IsStopped() && ImGui::IsAnyItemActive())
	{
		animator.TrackTargets(SceneProperties::Instance()->root);
		animator.Seek(animator.time);
	}
}

void WindowAnimation::Canvas(ComponentAnimator& animator)
{
	nlohmann::ordered_json& states = animator.settings.at("states");
	nlohmann::ordered_json& edges = animator.settings.at("transitions");
	if (!ImGui::BeginChild("##graph", {0, 230}, true, ImGuiWindowFlags_HorizontalScrollbar))
	{
		ImGui::EndChild();
		return;
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	ImVec2 origin = ImGui::GetCursorScreenPos();
	std::map<std::string, ImVec2> positions;
	for (size_t i = 0; i < states.size(); ++i)
	{
		nlohmann::ordered_json& row = states.at(i);
		positions[row.at("clip").get<std::string>()] = {
			origin.x + row.value("left", 14.f + float(i % 4) * 156), origin.y + row.value("top", 12.f + float(i / 4) * 74)};
	}
	for (nlohmann::ordered_json& edge : edges)
	{
		std::map<std::string, ImVec2>::iterator from = positions.find(edge.value("from", "*"));
		std::map<std::string, ImVec2>::iterator to = positions.find(animator.EntryClip(edge.value("to", "")));
		if (from == positions.end() || to == positions.end())
			continue;
		ImVec2 a(from->second.x + 121, from->second.y + 21);
		ImVec2 b(to->second.x, to->second.y + 21);
		draw->AddBezierCubic(a, {a.x + 45, a.y}, {b.x - 45, b.y}, b, teal, 2);
		draw->AddTriangleFilled(b, {b.x - 8, b.y - 5}, {b.x - 8, b.y + 5}, teal);
	}
	for (size_t i = 0; i < states.size(); ++i)
	{
		nlohmann::ordered_json& row = states.at(i);
		std::string clip = row.at("clip").get<std::string>();
		ImVec2 p = positions.at(clip);
		ImGui::SetCursorScreenPos(p);
		ImGui::PushID(int(i));
		ImGui::InvisibleButton("state", {121, 42});
		if (ImGui::IsItemClicked())
		{
			if (ImGui::GetIO().KeyShift)
				destination = clip;
			else
				source = clip;
		}
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && animator.rig->Find(clip))
		{
			animator.Play(clip, .15f, true);
			preview = GameTime::IsStopped();
		}
		if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
		{
			ImVec2 delta = ImGui::GetIO().MouseDelta;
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
	ImGui::EndChild();
}

void WindowAnimation::StateMachine(ComponentAnimator& animator)
{
	if (!ImGui::CollapsingHeader("State machine", ImGuiTreeNodeFlags_DefaultOpen))
		return;
	nlohmann::ordered_json& data = animator.settings;
	nlohmann::ordered_json& states = data.at("states");
	nlohmann::ordered_json& edges = data.at("transitions");
	const std::vector<std::string> names = Names(*animator.rig);
	std::vector<std::string> destinations = names;
	std::vector<std::string> from = names;
	from.insert(from.begin(), "*");
	auto addSource = [&](std::string value)
	{
		if (!std::ranges::contains(from, value))
			from.push_back(value);
	};
	if (data.contains("machines"))
	{
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& pathEntry : data.at("machines").items())
		{
			const std::string& path = pathEntry.key();
			destinations.push_back("@" + path);
			addSource(path + "/*");
		}
	}
	if (ImGui::TreeNode("Nested state machines"))
	{
		Machines(data, destinations);
		ImGui::TreePop();
	}
	destinations.push_back("@exit");
	for (nlohmann::ordered_json& state : states)
	{
		std::string group = state.value("group", "");
		if (!group.empty())
			addSource(group + "/*");
	}
	Choose("From", source, from);
	Choose("To", destination, destinations);
	if (ImGui::Button("Add state") && animator.rig->Find(destination) &&
		std::ranges::none_of(states, [&](nlohmann::ordered_json& row)
	{
		return row.at("clip") == destination;
	}))
		states.push_back({{"clip", destination}});
	ImGui::SameLine();
	if (ImGui::Button("Connect") && !source.empty() && !destination.empty())
		edges.push_back({{"from", source}, {"to", destination}, {"fade", .15f}, {"loop", true}, {"interrupt", true}});
	ImGui::SameLine();
	if (ImGui::Button("Set entry") && destination != "@exit" && animator.rig->Find(animator.EntryClip(destination)))
		data["clip"] = destination;
	Rows(data, "states", "State", [&](Json& row)
	{
		Tree(row, names);
	});
	Rows(data, "transitions", "To", [&](Json& row)
	{
		Option(row, "from", "From", from);
		Option(row, "to", "To", destinations);
		Number(row, "fade", "Crossfade", 0, 60, .15f);
		Number(row, "exit", "Exit phase", 0, 1);
		Toggle(row, "sync", "Match phase");
		Toggle(row, "loop", "Loop");
		Toggle(row, "interrupt", "Allow interruption");
		if (row.contains("parameter"))
			Condition(row);
		if (ImGui::SmallButton("+ Condition"))
			row["conditions"].push_back({{"parameter", parameter}, {"op", ">"}, {"value", 0}});
		Rows(row, "conditions", "Condition", Condition);
	});
}

void WindowAnimation::Machines(Json& data, const std::vector<std::string>& destinations)
{
	const Json before = data.value("machines", Json::object());
	ImGui::InputTextWithHint("Group", "Locomotion/Ground", &groupPath);
	Choose("Entry", groupEntry, destinations);
	if (ImGui::SmallButton("Add machine") && !groupPath.empty() && !groupEntry.empty())
		data["machines"][groupPath] = {{"entry", groupEntry}, {"leave", "@exit"}};
	if (!data.contains("machines"))
		return;
	std::vector<std::string> exits = destinations;
	exits.push_back("@exit");
	nlohmann::ordered_json& machines = data.at("machines");
	std::string remove;
	for (const NlohmannUtilities::Item<nlohmann::ordered_json>& pathEntry : machines.items())
	{
		const std::string& path = pathEntry.key();
		nlohmann::ordered_json& machine = pathEntry.value();
		ImGui::PushID(path.c_str());
		ImGui::TextUnformatted(path.c_str());
		Option(machine, "entry", "Enter", destinations);
		Option(machine, "leave", "Exit to", exits);
		if (ImGui::SmallButton("Remove machine"))
			remove = path;
		ImGui::PopID();
	}
	if (!remove.empty())
		machines.erase(remove);
	if (machines == before)
		return;
	try
	{
		Animation::ValidateSettings(data, false);
	}
	catch (const std::exception& e)
	{
		// A scene with a broken entry would not load again.
		machines = before;
		message = e.what();
	}
}

void WindowAnimation::Parameters(ComponentAnimator& animator)
{
	nlohmann::ordered_json& data = animator.settings;
	ImGui::InputText("Parameter", &parameter);
	Choose("Parameter type", parameterKind, {"Boolean", "Integer", "Float", "Trigger"});
	if (ImGui::Button("Add parameter") && !parameter.empty())
	{
		data["parameters"][parameter] = 0.f;
		data["types"][parameter] = parameterKind;
		animator.parameters[parameter] = 0.f;
	}
	for (std::pair<const std::string, float>& keyEntry : animator.parameters)
	{
		const std::string& key = keyEntry.first;
		float& value = keyEntry.second;
		std::string type = data.contains("types") ? data.at("types").value(key, "Float") : "Float";
		bool changed = false;
		if (type == "Trigger")
		{
			if (ImGui::Button(key.c_str()))
				animator.SetParameter(key, 1);
			continue;
		}
		if (type == "Boolean")
		{
			bool enabled = value != 0;
			changed = ImGui::Checkbox(key.c_str(), &enabled);
			if (changed)
				animator.SetParameter(key, enabled ? 1.f : 0.f);
		}
		else
		{
			if (type == "Integer")
				changed = ImGui::DragFloat(key.c_str(), &value, 1.f, 0, 0, "%.0f");
			else
				changed = ImGui::DragNumber(key.c_str(), &value, .01f);
			if (changed)
				animator.SetParameter(key, value);
		}
		if (changed && GameTime::IsStopped())
			data["parameters"][key] = value;
	}
}

void WindowAnimation::LayerRows(ComponentAnimator& animator)
{
	nlohmann::ordered_json& data = animator.settings;
	const std::vector<std::string> names = Names(*animator.rig);
	const std::vector<std::string> bones = Bones(*animator.rig);
	if (ImGui::Button("Add layer") && !names.empty())
		data["layers"].push_back({{"clip", animator.current}, {"weight", 1}});
	Rows(data, "layers", "Layer", [&](Json& row)
	{
		Option(row, "clip", "Motion", names);
		Number(row, "weight", "Weight", 0, 1, 1);
		Text(row, "weightParameter", "Weight parameter");
		Toggle(row, "additive", "Additive");
		Tree(row, names);
		if (ImGui::TreeNode("Bone mask"))
		{
			if (ImGui::SmallButton("All bones"))
				row.erase("mask");
			for (const std::string& b : bones)
			{
				float weight = row.contains("mask") ? row.at("mask").value(b, 0.f) : 1.f;
				if (ImGui::SliderNumber(b.c_str(), &weight, 0, 1))
				{
					if (!row.contains("mask"))
					{
						for (const std::string& name : bones)
							row["mask"][name] = 1.f;
					}
					row["mask"][b] = weight;
				}
			}
			ImGui::TreePop();
		}
	});
}

void WindowAnimation::Retargeting(ComponentAnimator& animator)
{
	if (!ImGui::CollapsingHeader("Retargeting"))
		return;
	nlohmann::ordered_json& data = animator.settings;
	const std::vector<std::string> bones = Bones(*animator.rig);
	if (ImGui::Button("Use current reference pose"))
	{
		Animation::Rig reference;
		reference.bones = animator.rig->bones;
		for (int i = 0; i < int(reference.bones.size()); ++i)
			reference.bones[i].rest = animator.LocalPose(i);
		data["reference"] = reference.Write();
	}
	if (data.contains("reference"))
	{
		ImGui::SameLine();
		if (ImGui::Button("Use bind pose"))
			data.erase("reference");
	}
	const std::string id = Inspector::AssetButton("Add source model", RESOURCE_TYPE::MODEL);
	if (!id.empty() && ResourceProperties::Instance()->Find<ResourceModel>(id.c_str()))
		data["sources"].push_back({{"model", id}, {"prefix", "Imported_"}, {"humanoid", true}});
	Rows(data, "sources", "Source", [&](Json& row)
	{
		Text(row, "prefix", "Prefix");
		Toggle(row, "humanoid", "Match humanoid aliases");
		Number(row, "scale", "Translation scale", .001f, 10000, 1);
		ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(row.at("model").get_ref<const std::string&>().c_str());
		if (!model)
			return;
		if (std::shared_ptr<const Animation::Rig> other = model->AnimationRig())
		{
			if (ImGui::SmallButton("Auto map"))
				row.erase("map");
			for (const Animation::Bone& b : other->bones)
			{
				std::string target = row.contains("map") ? row.at("map").value(b.name, b.name) : b.name;
				std::string old = target;
				Choose(b.name.c_str(), target, bones);
				if (old != target)
					row["map"][b.name] = target;
			}
		}
	});
	if (ImGui::Button("Rebuild clips"))
		animator.Reset();
}

void WindowAnimation::RootMotion(ComponentAnimator& animator)
{
	if (!ImGui::CollapsingHeader("Root motion and matching"))
		return;
	nlohmann::ordered_json& data = animator.settings;
	const std::vector<std::string> bones = Bones(*animator.rig);
	Option(data, "rootMotion", "Mode", {"InPlace", "Apply", "Hybrid"});
	Option(data, "root", "Motion bone", bones);
	if (data.at("rootMotion") == "InPlace")
		Toggle(data, "lockRoot", "Remove horizontal travel and turn");
	if (data.at("rootMotion") == "Hybrid")
	{
		for (const char* axis : {"applyX", "applyY", "applyZ", "applyTurn"})
		{
			if (!data.contains(axis))
				data[axis] = std::string(axis) == "applyX" || std::string(axis) == "applyZ";
			Toggle(data, axis, axis);
		}
	}
	Number(data, "prediction", "Prediction horizon", 0, 3, .35f);
	Number(data, "switchCost", "Switch penalty", 0, 100, .03f);
	Number(data, "matchFade", "Match fade", 0, 10, .14f);
	if (ImGui::Button("Capture motion sample") && !animator.current.empty())
	{
		Json row = {{"clip", animator.current}, {"time", animator.time}, {"pose", Json::object()}};
		for (size_t i = 0; i < bones.size(); ++i)
			row["pose"][bones[i]] = Vector(animator.matrices[i].TranslatePart());
		data["motion"].push_back(row);
	}
	Rows(data, "motion", "Sample", [&](Json& row)
	{
		Number(row, "x", "Velocity X", -100, 100);
		Number(row, "z", "Velocity Z", -100, 100);
		Number(row, "turn", "Turn", -360, 360);
	});
}

void WindowAnimation::Constraints(ComponentAnimator& animator)
{
	if (!ImGui::CollapsingHeader("IK and physics"))
		return;
	nlohmann::ordered_json& data = animator.settings;
	const std::vector<std::string> bones = Bones(*animator.rig);
	Choose("Bone", bone, bones);
	if (ImGui::Button("Add constraint") && !bone.empty())
		data["constraints"].push_back({{"bone", bone}, {"kind", "TwoBone"}, {"target", {0, 1, 0}}, {"weight", 1.f}});
	ImGui::SameLine();
	if (ImGui::Button("Ground foot") && !bone.empty())
		data["feet"].push_back({{"bone", bone}, {"offset", .04f}});
	Rows(data, "constraints", "Constraint", [&](Json& row)
	{
		Option(row, "kind", "Solver", {"TwoBone", "FABRIK", "Aim", "LookAt"});
		Values(row, "target", "Target");
		Binding(row, "targetNode", "Track scene node", "Nodes");
		int length = row.value("length", 2);
		if (ImGui::SliderInt("Links", &length, 1, 64))
			row["length"] = length;
		if (ImGui::SmallButton("Add pole"))
			row["pole"] = {0, 0, 1};
		if (row.contains("pole"))
			Values(row, "pole", "Pole");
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
	if (ImGui::Button("Build ragdoll") && !data.contains("bodies"))
		animator.ConfigureBodies(true);
	Number(data, "drive", "Active drive", 0, 1000);
	ImGui::SliderNumber("Ragdoll weight", &animator.physicsWeight, 0, 1);
}

void WindowAnimation::Evaluation(ComponentAnimator& animator)
{
	if (!ImGui::CollapsingHeader("Evaluation"))
		return;
	nlohmann::ordered_json& data = animator.settings;
	const std::vector<std::string> bones = Bones(*animator.rig);
	Toggle(data, "cpuSkinning", "CPU skinning");
	Number(data, "lodDistance", "LOD distance", 0, 10000, 35);
	Number(data, "lodRate", "Distant updates per second", 1, 60, 15);
	if (ImGui::TreeNode("Distant bone branches"))
	{
		ImGui::TextWrapped("Choose branches to hold in the bind pose at a distance.");
		for (const std::string& name : bones)
		{
			bool disabled = data.contains("lodBones") && std::ranges::contains(data.at("lodBones").get_ref<Json::array_t&>(), Json(name));
			if (!ImGui::Checkbox(name.c_str(), &disabled))
				continue;
			if (disabled)
				data["lodBones"].push_back(name);
			else
				std::erase(data.at("lodBones").get_ref<Json::array_t&>(), Json(name));
			animator.UpdateDetail(false);
		}
		ImGui::TreePop();
	}
	ImGui::Text("Distance %.2f m   Interval %.2f ms", animator.distance, animator.updateInterval * 1000);
	ImGui::Text("Pose %.3f ms   Sampled bones %zu / %zu", animator.evaluationMs, animator.sampledBones, animator.rig->bones.size());
}
