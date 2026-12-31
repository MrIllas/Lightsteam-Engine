#include "ComponentAnimator.h"
#include "NumberField.h"
#include "ImGui/imgui.h"
#include <algorithm>
#include <cmath>

using Animation::Json;

namespace
{
	float Parameter(const std::map<std::string, float>& parameters, const std::string& key)
	{
		auto found = parameters.find(key);
		return found == parameters.end() ? 0.f : found->second;
	}

	bool Meets(const Json& condition, const std::map<std::string, float>& values)
	{
		float a = Parameter(values, condition.value("parameter", ""));
		float b = condition.value("value", 0.f);
		auto op = condition.value("op", ">");
		if (op == ">") return a > b;
		if (op == "<") return a < b;
		if (op == "==") return a == b;
		if (op == "!=") return a != b;
		if (op == ">=") return a >= b;
		if (op == "<=") return a <= b;
		return op == "trigger" && a != 0;
	}

	float Weight(const Json& layer, const std::map<std::string, float>& parameters)
	{
		if (!layer.value("weightParameter", "").empty()) return std::clamp(Parameter(parameters, layer.at("weightParameter")), 0.f, 1.f);
		return std::clamp(layer.value("weight", 1.f), 0.f, 1.f);
	}

	// Phase is the normalized time of the base clip. Synchronized samples share it.
	struct TreeClock
	{
		float phase, seconds;
		bool repeat;
	};

	void BlendTree(const Animation::Rig& rig, const Json& tree, const std::map<std::string, float>& values,
		const TreeClock& clock, std::vector<Animation::Pose>& output, const std::vector<uint8_t>& mask)
	{
		const bool sync = tree.value("sync", true);
		float x = Parameter(values, tree.value("x", ""));
		float y = Parameter(values, tree.value("y", ""));
		auto& points = tree.at("points");
		std::vector<Animation::Pose> sample;
		float total = 0;
		for (auto& point : points)
		{
			auto* clip = rig.Find(point.at("clip"));
			if (!clip) continue;
			float px = point.value("x", 0.f), py = point.value("y", 0.f);
			float weight = 1;
			for (auto& other : points)
			{
				float dx = other.value("x", 0.f) - px, dy = other.value("y", 0.f) - py;
				float distance = dx * dx + dy * dy;
				if (distance < 1e-8f) continue;
				float influence = 1 - ((x - px) * dx + (y - py) * dy) / distance;
				weight = std::min(weight, influence);
			}
			if (weight <= 0) continue;
			float time = clock.seconds;
			if (sync) time = clock.phase * clip->length;
			else if (clock.repeat) time = Animation::Wrap(time, clip->length);
			rig.Sample(*clip, time, sample, mask);
			total += weight;
			for (size_t i = 0; i < output.size(); ++i) output[i].Blend(sample[i], weight / total);
		}
	}
}

std::string ComponentAnimator::StateGroup(const std::string& clip) const
{
	for (auto& state : settings.at("states"))
	{
		if (state.at("clip") == clip) return state.value("group", "");
	}
	return {};
}

std::string ComponentAnimator::EntryClip(std::string destination) const
{
	if (!destination.starts_with('@') || !settings.contains("machines")) return destination;
	auto& machines = settings.at("machines");
	auto path = StateGroup(current);
	for (size_t step = 0; step <= machines.size() * 2 && destination.starts_with('@'); ++step)
	{
		if (destination == "@exit")
		{
			if (path.empty()) return {};
			destination = machines.contains(path) ? machines.at(path).value("leave", "@exit") : "@exit";
			auto slash = path.rfind('/');
			path = slash == std::string::npos ? "" : path.substr(0, slash);
		}
		else
		{
			auto machine = destination.substr(1);
			if (!machines.contains(machine)) return {};
			destination = machines.at(machine).value("entry", "");
		}
	}
	return destination.starts_with('@') ? "" : destination;
}

void ComponentAnimator::SetParameter(const std::string& name, float value)
{
	if (!std::isfinite(value)) throw std::invalid_argument("Invalid animation parameter");
	if (settings.contains("types"))
	{
		auto type = settings.at("types").value(name, "Float");
		if (type == "Boolean" || type == "Trigger") value = value != 0 ? 1.f : 0.f;
		if (type == "Integer") value = std::round(value);
	}
	parameters[name] = value;
}

void ComponentAnimator::Transition()
{
	const auto* clip = rig->Find(current);
	for (const auto& edge : settings.at("transitions"))
	{
		auto from = edge.value("from", "*");
		auto to = EntryClip(edge.value("to", ""));
		if (from != "*" && from != current)
		{
			if (!from.ends_with("/*")) continue;
			auto path = StateGroup(current) + "/";
			if (!path.starts_with(from.substr(0, from.size() - 1))) continue;
		}
		if (to == current || !rig->Find(to)) continue;
		if (edge.contains("exit") && clip && time < clip->length * edge.at("exit").get<float>()) continue;
		if (!edge.value("interrupt", true) && fadeTime < duration) continue;
		if (edge.contains("parameter") && !Meets(edge, parameters)) continue;
		if (edge.contains("conditions"))
		{
			bool valid = true;
			for (auto& test : edge.at("conditions")) valid &= Meets(test, parameters);
			if (!valid) continue;
			for (auto& test : edge.at("conditions"))
			{
				if (test.value("op", "") == "trigger") parameters[test.at("parameter")] = 0;
			}
		}
		if (edge.value("op", "") == "trigger") parameters[edge.at("parameter")] = 0;
		float start = 0;
		if (edge.value("sync", false) && clip && clip->length > 0) start = time / clip->length * rig->Find(to)->length;
		Play(to, edge.value("fade", .15f), edge.value("loop", true), start);
		break;
	}
}

void ComponentAnimator::Layers(std::vector<Animation::Pose>& pose, float seconds)
{
	const auto* base = rig->Find(current);
	float phase = base && base->length > 0 ? seconds / base->length : 0;
	for (auto& state : settings.at("states"))
	{
		if (state.value("clip", "") == current && state.contains("points"))
			BlendTree(*rig, state, parameters, {phase, seconds, loop}, pose, boneMask);
	}
	for (auto& layer : settings.at("layers"))
	{
		float weight = Weight(layer, parameters);
		auto* clip = rig->Find(layer.value("clip", ""));
		if (!clip || weight == 0) continue;
		float localTime = phase * clip->length;
		if (!layer.value("sync", false)) localTime = float(std::fmod(layerTime, double(std::max(clip->length, .001f))));
		if (localTime < 0) localTime += clip->length;
		rig->Sample(*clip, localTime, scratch, boneMask);
		if (layer.contains("points")) BlendTree(*rig, layer, parameters, {phase, float(layerTime), true}, scratch, boneMask);
		bool additive = layer.value("additive", false);
		for (size_t i = 0; i < pose.size(); ++i)
		{
			auto& b = rig->bones[i];
			float amount = weight;
			if (layer.contains("mask")) amount *= layer.at("mask").value(b.name, 0.f);
			if (amount <= 0) continue;
			auto& target = scratch[i];
			if (additive)
			{
				target.position += pose[i].position - b.rest.position;
				target.rotation = pose[i].rotation * b.rest.rotation.Conjugated() * target.rotation;
				target.scale += pose[i].scale - b.rest.scale;
			}
			pose[i].Blend(target, std::min(1.f, amount));
		}
	}
}

namespace
{
	void SolveTwoBone(std::vector<float3>& positions, const std::vector<float>& lengths, float3 target, float3 pole)
	{
		const float3 anchor = positions[0];
		const float a = lengths[0], b = lengths[1];
		float3 axis = target - anchor;
		float distance = axis.Length();
		axis = distance > 1e-6f ? axis / distance : float3::unitY;
		distance = std::clamp(distance, std::max(1e-6f, fabsf(a - b)), a + b);
		float3 bend = pole - anchor;
		bend -= axis * axis.Dot(bend);
		if (bend.LengthSq() < 1e-10f)
			bend = axis.Cross(fabsf(axis.x) < .85f ? float3::unitX : float3::unitZ);
		float along = (a * a + distance * distance - b * b) / (2 * distance);
		float height = sqrtf(std::max(0.f, a * a - along * along));
		positions[1] = anchor + axis * along + bend.Normalized() * height;
		positions[2] = anchor + axis * distance;
	}

	void SolveFabrik(std::vector<float3>& positions, const std::vector<float>& lengths, float3 target)
	{
		auto reach = [](float3 from, float3 to, float distance)
		{
			float3 direction = to - from;
			if (direction.LengthSq() < 1e-10f) direction = float3::unitY;
			return from + direction.Normalized() * distance;
		};
		const float3 anchor = positions.front();
		for (int iteration = 0; iteration < 16; ++iteration)
		{
			positions.back() = target;
			for (size_t i = lengths.size(); i > 0; --i) positions[i - 1] = reach(positions[i], positions[i - 1], lengths[i - 1]);
			positions.front() = anchor;
			for (size_t i = 0; i < lengths.size(); ++i) positions[i + 1] = reach(positions[i], positions[i + 1], lengths[i]);
			if (positions.back().DistanceSq(target) < 1e-8f) break;
		}
	}
}

void ComponentAnimator::Constraints(const Json& tasks)
{
	for (const auto& task : tasks)
	{
		int end = rig->Index(task.value("bone", ""));
		float weight = Weight(task, parameters);
		if (end < 0 || weight <= 0) continue;
		auto& p = task.at("target");
		float3 target(p.at(0), p.at(1), p.at(2));
		if (task.contains("targetNode"))
		{
			auto it = targets.find(task.at("targetNode"));
			if (it == targets.end()) continue;
			target = it->second;
		}
		auto kind = task.value("kind", "IK");
		if (kind == "Aim" || kind == "LookAt")
			AimBone(end, matrices[end].TransformDir(float3::unitZ), target - matrices[end].TranslatePart(), weight);
		else SolveChain(task, end, target, weight);
	}
}

void ComponentAnimator::AimBone(int bone, float3 from, float3 to, float weight)
{
	if (from.LengthSq() < 1e-10f || to.LengthSq() < 1e-10f) return;
	Quat delta = Quat::RotateFromTo(from.Normalized(), to.Normalized());
	Quat basis = Quat::identity;
	for (int i = rig->bones[bone].parent; i >= 0; i = rig->bones[i].parent) basis = scratch[i].rotation * basis;
	auto& rotation = scratch[bone].rotation;
	rotation = rotation.Slerp(basis.Conjugated() * delta * basis * rotation, weight).Normalized();
	rig->Matrices(scratch, matrices);
}

void ComponentAnimator::SolveChain(const Json& task, int end, float3 target, float weight)
{
	const bool twoBone = task.value("kind", "IK") == "TwoBone";
	const int count = twoBone ? 2 : std::clamp(task.value("length", 2), 1, 64);
	std::vector<int> chain;
	for (int i = end; i >= 0 && int(chain.size()) <= count; i = rig->bones[i].parent) chain.push_back(i);
	if (chain.size() < 2) return;
	std::ranges::reverse(chain);
	std::vector<float3> positions;
	std::vector<float> lengths;
	for (int bone : chain)
	{
		auto position = matrices[bone].TranslatePart();
		if (!positions.empty()) lengths.push_back(position.Distance(positions.back()));
		positions.push_back(position);
	}
	if (positions.size() == 3 && (twoBone || task.contains("pole")))
	{
		if (lengths[0] < 1e-6f || lengths[1] < 1e-6f) return;
		float3 pole = positions[1];
		if (task.contains("pole"))
		{
			auto& point = task.at("pole");
			pole = float3(point.at(0), point.at(1), point.at(2));
		}
		SolveTwoBone(positions, lengths, target, pole);
	}
	else SolveFabrik(positions, lengths, target);
	for (size_t i = 0; i < lengths.size(); ++i)
	{
		auto start = matrices[chain[i]].TranslatePart();
		AimBone(chain[i], matrices[chain[i + 1]].TranslatePart() - start, positions[i + 1] - start, weight);
	}
}

Json ComponentAnimator::Command(const std::string& key, const Json& value)
{
	Resolve();
	if (key == "clip") return current;
	if (key == "group") return StateGroup(current);
	if (key == "evaluationMs") return evaluationMs;
	if (key == "sampledBones") return sampledBones;
	if (key == "time") return time;
	if (key == "speed" && value.is_null()) return speed;
	if (key == "playing") return playing;
	if (key == "length")
	{
		auto* clip = rig ? rig->Find(current) : nullptr;
		return clip ? clip->length : 0;
	}
	if (key == "events")
	{
		Json result = events;
		events.clear();
		return result;
	}
	if (key == "clips")
	{
		Json names = Json::array();
		if (rig) for (auto& clip : rig->clips) names.push_back(clip.name);
		return names;
	}
	if (key == "bone")
	{
		int i = rig ? rig->Index(value) : -1;
		if (i < 0) throw std::invalid_argument("Unknown bone");
		auto p = matrices[i].TranslatePart();
		return {{"X", p.x}, {"Y", p.y}, {"Z", p.z}};
	}
	if (key == "parameter") return Parameter(parameters, value);
	if (key == "morph") return Parameter(morphs, value);
	if (key == "play") Play(value.at("clip"), value.value("fade", 0.f), value.value("loop", true), value.value("time", 0.f));
	else if (key == "speed") speed = value;
	else if (key == "seek") Seek(value);
	else if (key == "pause") playing = !value.get<bool>();
	else if (key == "set") SetParameter(value.at("name"), value.at("value"));
	else if (key == "shape")
	{
		std::string name = value.at("name");
		overrides[name] = morphs[name] = value.at("value");
		++generation;
	}
	else if (key == "warp")
	{
		if (settings.at("rootMotion") == "InPlace") throw std::invalid_argument("Enable root motion before warping.");
		auto& point = value.at("target");
		warpTarget = float3(point.at(0), point.at(1), point.at(2));
		warpRemaining = std::clamp(value.at("seconds").get<float>(), 0.f, 3600.f);
	}
	else if (key == "ragdoll")
	{
		float weight = std::clamp(value.value("weight", 1.f), 0.f, 1.f);
		auto bone = value.value("bone", "");
		if (bone.empty())
		{
			bodyWeights.clear();
			physicsWeight = weight;
			recovery = 0;
		}
		else
		{
			bodyWeights[bone] = weight;
			recovery = 0;
		}
		settings["drive"] = std::clamp(value.value("drive", 0.f), 0.f, 1000.f);
	}
	else if (key == "impact")
	{
		auto& v = value.at("impulse");
		ApplyImpact(value.at("bone"), float3(v.at(0), v.at(1), v.at(2)), value.at("seconds"));
	}
	else if (key == "recover")
	{
		recovery = std::max(value.get<float>(), .001f);
	}
	else if (key == "ik")
	{
		auto& tasks = settings["constraints"];
		std::erase_if(tasks.get_ref<Json::array_t&>(), [&](auto& t) { return t.at("bone") == value.at("bone"); });
		tasks.push_back(value);
	}
	else throw std::invalid_argument("Unknown animation command");
	return true;
}

void ComponentAnimator::UpdateGUI()
{
	Resolve();
	if (!rig)
	{
		ImGui::TextDisabled("Assign an animated model");
		return;
	}
	ImGui::Text("%zu bones   %zu clips", rig->bones.size(), rig->clips.size());
	if (ImGui::BeginCombo("Clip", current.c_str()))
	{
		for (auto& clip : rig->clips)
		{
			if (ImGui::Selectable(clip.name.c_str(), current == clip.name))
			{
				settings["clip"] = clip.name;
				Play(clip.name, 0, loop);
			}
		}
		ImGui::EndCombo();
	}
	if (ImGui::Checkbox("Loop", &loop)) settings["loop"] = loop;
	if (ImGui::DragNumber("Speed", &speed, .01f, -10, 10)) settings["speed"] = speed;
	ImGui::Checkbox("Play on start", &settings["playOnStart"].get_ref<bool&>());
	ImGui::Checkbox("Unscaled time", &settings["unscaled"].get_ref<bool&>());
	ImGui::Checkbox("Dual quaternion", &settings["dualQuaternion"].get_ref<bool&>());
	if (auto clip = rig->Find(current))
	{
		float next = time;
		if (ImGui::SliderNumber("Seconds", &next, 0, clip->length)) Seek(next);
	}
}
