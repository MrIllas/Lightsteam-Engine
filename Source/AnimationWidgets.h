#pragma once
#include "Animation.h"
#include "imgui.h"
#include <string>
#include <vector>

// Controls shared by the Animation, Animator and Timeline windows.
namespace AnimationWidgets
{
	using Animation::Json;
	constexpr ImU32 accent = IM_COL32(241, 161, 82, 255);
	constexpr ImU32 teal = IM_COL32(88, 207, 183, 255);

	std::string Drop(const char* kind);
	bool Number(Json& row, const char* key, const char* label, float low, float high, float initial = 0);
	void Text(Json& row, const char* key, const char* label);
	void Toggle(Json& row, const char* key, const char* label);
	void Choose(const char* label, std::string& value, const std::vector<std::string>& choices);
	std::vector<std::string> Names(const Animation::Rig& rig);
	void Keyframe(Json& keys, Json value);
	Json Vector(float3 value);
	void Binding(Json& row, const char* field, const char* label, const char* type);
	void Option(Json& row, const char* field, const char* label, const std::vector<std::string>& choices);
	bool Values(Json& row, const char* field, const char* label);
	std::vector<std::string> Bones(const Animation::Rig& rig);
	bool KeyTime(Json& keys, size_t index, const char* label, float limit);

	template<class F> void Rows(Json& data, const char* key, const char* title, F edit)
	{
		if (!data.contains(key))
			return;
		Json& rows = data.at(key);
		ImGui::PushID(key);
		for (size_t i = 0; i < rows.size(); ++i)
		{
			Json& row = rows.at(i);
			ImGui::PushID(int(i));
			bool remove = false;
			std::string label = row.value("clip", row.value("bone", row.value("to", row.value("kind", ""))));
			if (ImGui::TreeNode("##row", "%s %zu   %s", title, i + 1, label.c_str()))
			{
				edit(row);
				remove = ImGui::SmallButton("Remove");
				ImGui::SameLine();
				if (ImGui::SmallButton("Up") && i > 0)
					std::swap(rows[i], rows[i - 1]);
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
}
