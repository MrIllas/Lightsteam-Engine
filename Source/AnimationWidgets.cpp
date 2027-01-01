#include "AnimationWidgets.h"
#include "NumberField.h"
#include "InspectorReference.h"
#include "ModuleResources.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>

namespace AnimationWidgets
{
	std::string Drop(const char* kind)
	{
		std::string id;
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kind))
				id = static_cast<const char*>(p->Data);
			ImGui::EndDragDropTarget();
		}
		return id;
	}

	bool Number(Json& row, const char* key, const char* label, float low, float high, float initial)
	{
		float value = row.value(key, initial);
		if (!ImGui::DragNumber(label, &value, .01f, low, high, "", ImGuiSliderFlags_AlwaysClamp))
			return false;
		row[key] = value;
		return true;
	}

	void Text(Json& row, const char* key, const char* label)
	{
		std::string field = row.value(key, "");
		if (ImGui::InputText(label, &field))
			row[key] = field;
	}

	void Toggle(Json& row, const char* key, const char* label)
	{
		bool field = row.value(key, false);
		if (ImGui::Checkbox(label, &field))
			row[key] = field;
	}

	void Choose(const char* label, std::string& value, const std::vector<std::string>& choices)
	{
		if (!ImGui::BeginCombo(label, value.empty() ? "Select..." : value.c_str()))
			return;
		for (const std::string& choice : choices)
		{
			if (ImGui::Selectable(choice.c_str(), choice == value))
				value = choice;
		}
		ImGui::EndCombo();
	}

	std::vector<std::string> Names(const Animation::Rig& rig)
	{
		std::vector<std::string> names;
		for (const Animation::Clip& c : rig.clips)
			names.push_back(c.name);
		return names;
	}

	void Keyframe(Json& keys, Json value)
	{
		float time = value.at("time");
		std::vector<nlohmann::ordered_json>& frames = keys.get_ref<Json::array_t&>();
		std::erase_if(frames, [time](const Json& key)
		{
			return fabsf(key.at("time").get<float>() - time) < 1e-4f;
		});
		frames.push_back(std::move(value));
		std::ranges::sort(frames, [](const Json& a, const Json& b)
		{
			return a.at("time") < b.at("time");
		});
	}

	Json Vector(float3 value)
	{
		return {value.x, value.y, value.z};
	}

	void Binding(Json& row, const char* field, const char* label, const char* type)
	{
		std::string id = row.value(field, "");
		bool changed = false;
		if (std::string_view(type) == "Nodes")
			changed = Inspector::SceneField(label, id, {}, "object", "");
		else
		{
			const bool audio = std::string_view(field) == "audio";
			changed = Inspector::AssetField(label, id, audio ? RESOURCE_TYPE::AUDIO_CLIP : RESOURCE_TYPE::PREFAB);
		}
		if (!changed)
			return;
		if (id.empty())
			row.erase(field);
		else
			row[field] = id;
	}

	std::vector<std::string> Bones(const Animation::Rig& rig)
	{
		std::vector<std::string> names;
		for (const Animation::Bone& bone : rig.bones)
			names.push_back(bone.name);
		return names;
	}

	void Option(Json& row, const char* field, const char* label, const std::vector<std::string>& choices)
	{
		std::string old = row.value(field, "");
		std::string value = old;
		Choose(label, value, choices);
		if (old != value)
			row[field] = value;
	}

	bool Values(Json& row, const char* field, const char* label)
	{
		nlohmann::ordered_json& values = row.at(field);
		if (values.is_number())
			return Number(row, field, label, -100000, 100000);
		if (!values.is_array() || values.empty() || values.size() > 4)
			return false;
		float data[4]{};
		for (size_t i = 0; i < values.size(); ++i)
			data[i] = values.at(i);
		if (!ImGui::DragNumbers(label, data, int(values.size()), .01f))
			return false;
		for (size_t i = 0; i < values.size(); ++i)
			values[i] = data[i];
		return true;
	}

	bool KeyTime(Json& keys, size_t index, const char* label, float limit)
	{
		// Rows follow their times. Crossing a neighbor would move the drag to another key.
		constexpr float gap = .0001f;
		float low = 0, high = limit;
		if (index > 0)
			low = keys.at(index - 1).at("time").get<float>() + gap;
		if (index + 1 < keys.size())
			high = std::min(high, keys.at(index + 1).at("time").get<float>() - gap);
		if (low < high)
			return Number(keys.at(index), "time", label, low, high);
		ImGui::Text("%s s", ImGui::NumberText(keys.at(index).at("time").get<float>()).c_str());
		return false;
	}
}
