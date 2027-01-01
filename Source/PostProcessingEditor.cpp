#include "PostProcessingEditor.h"
#include "CameraAsset.h"
#include "InspectorGrid.h"
#include "InspectorReference.h"
#include "Material.h"
#include "MaterialEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "PlayerAPI.h"
#include "PostProfile.h"
#include "RenderProfile.h"
#include "ResourceMaterial.h"

#include "ImGui/imgui.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

using Json = nlohmann::ordered_json;

// Draws the switch, the name and the buttons of an effect. Returns whether its settings are open.
static bool Header(const std::string& label, Json& entry, std::initializer_list<const char*> buttons, std::string& pressed)
{
	bool enabled = entry.at("enabled");
	if (ImGui::Checkbox("##Enabled", &enabled))
		entry["enabled"] = enabled;
	ImGui::SetItemTooltip(enabled ? "Turn off in every scene that uses this asset. The values are kept." : "Turn on");
	ImGui::SameLine();
	const bool open =
		ImGui::CollapsingHeader((label + "###Settings").c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
	const ImGuiStyle& style = ImGui::GetStyle();
	float width = style.ItemSpacing.x * (buttons.size() - 1);
	for (const char* button : buttons)
		width += ImGui::CalcTextSize(button).x + 2 * style.FramePadding.x;
	ImGui::SameLine();
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
	bool first = true;
	for (const char* button : buttons)
	{
		if (!first)
			ImGui::SameLine();
		first = false;
		if (ImGui::SmallButton(button))
			pressed = button;
	}
	return open;
}

static void EditPalette(Json& colors)
{
	const std::string label = colors.empty() ? "None" : std::to_string(colors.size()) + (colors.size() == 1 ? " color" : " colors");
	if (!ImGui::BeginCombo("##Palette", label.c_str(), ImGuiComboFlags_HeightLarge))
		return;
	int remove = -1;
	for (int i = 0; i < int(colors.size()); ++i)
	{
		ImGui::PushID(i);
		std::array<float, 3> color = colors.at(i).get<std::array<float, 3>>();
		ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
		if (ImGui::ColorEdit3("##Color", color.data(), ImGuiColorEditFlags_Float))
			colors[i] = color;
		ImGui::SameLine();
		if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0)))
			remove = i;
		ImGui::SetItemTooltip("Remove this color");
		ImGui::PopID();
	}
	if (remove >= 0)
		colors.erase(colors.begin() + remove);
	if (colors.empty())
	{
		if (ImGui::Button("Start with black and white"))
			colors = Json::array({{0.f, 0.f, 0.f}, {1.f, 1.f, 1.f}});
	}
	else
	{
		if (colors.size() < PostEffects::maximumColors && ImGui::Button("Add color"))
			colors.push_back(Json::array({.5f, .5f, .5f}));
		if (ImGui::Button("Clear palette"))
			colors.clear();
	}
	ImGui::EndCombo();
}

static void EditNumber(const PostField& field, Json& value, float drag)
{
	const bool whole = std::holds_alternative<int PostSettings::*>(field.member);
	const bool off = value == 0;
	if (!Inspector::Number({&value}, drag, field.low, field.high, field.step, field.unit, whole))
		return;
	if (value <= 0 || value >= field.least)
		return;
	// Skip the gap between off and the smallest working value.
	const float jump = off ? field.least : 0;
	if (whole)
		value = int(jump);
	else
		value = jump;
}

static void EditField(const PostField& field, Json& value, float& column)
{
	const bool texture = value.is_string();
	const bool palette = std::holds_alternative<PostField::Palette PostSettings::*>(field.member);
	Inspector::Row row(Inspector::Label(field.key), column, false, value.is_number() && !field.layerMask, texture || palette);
	if (field.layerMask)
		Inspector::LayerMask(value, &PlayerAPI::GetSettings());
	else if (value.is_boolean())
	{
		bool on = value;
		if (ImGui::Checkbox("##Value", &on))
			value = on;
	}
	else if (texture)
	{
		std::string id = value.get<std::string>();
		Inspector::FieldOptions options;
		options.filter = [](Resource& resource)
		{
			return resource.GetType() == RESOURCE_TYPE::TEXTURE;
		};
		if (Inspector::AssetField("##Texture", id, RESOURCE_TYPE::TEXTURE, false, options))
			value = id;
	}
	else if (palette)
		EditPalette(value);
	else if (field.swatch)
	{
		std::array<float, 3> color = value.get<std::array<float, 3>>();
		if (ImGui::ColorEdit3("##Value", color.data(), ImGuiColorEditFlags_Float))
			value = color;
	}
	else if (value.is_array())
		Inspector::Vector({&value}, {"R", "G", "B"}, row.drag, false, field.low, field.high, field.step);
	else
		EditNumber(field, value, row.drag);
	if (*field.tooltip)
		ImGui::SetItemTooltip("%s", field.tooltip);
}

static void EditStage(Json& entry, float& column)
{
	Inspector::Row row("Runs", column);
	int stage = entry.at("afterGrading").get<bool>();
	if (ImGui::Combo("##Stage", &stage, "Before grading\0After grading\0"))
		entry["afterGrading"] = stage == 1;
	ImGui::SetItemTooltip("Before grading: on the bright, unprocessed picture, before the effects above.\n"
						  "After grading: on the finished picture, after the effects above and anti-aliasing. The game UI stays on top.");
}

void PostProcessingEditor::Draw(CameraAsset& asset, MaterialEditor& materials, float& column)
{
	if (!asset.problem.empty())
	{
		ImGui::TextWrapped("%s", asset.problem.c_str());
		return;
	}
	const Inspector::ObjectPicker::Subject subject(asset.GetUUID());
	Json data = asset.Settings();
	const bool readOnly = !FileSystemProperties::Instance()->CanUserWrite(asset.GetAssetsFile());
	if (readOnly)
		ImGui::TextDisabled("This asset is read-only. Duplicate it to change the effects.");
	ImGui::PushID("Effects");
	ImGui::BeginDisabled(readOnly);
	if (addMenu.Button("Add effect"))
	{
		available.clear();
		for (ResourceMaterial* material : ResourceProperties::Instance()->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL))
			if (CameraAsset::IsEffect(material->GetShader()))
				available.emplace_back(material->GetUUID(), material->GetName());
	}
	addMenu.Draw([this, &data]
	{
		return Addable(data);
	});
	if (data.at("effects").empty() && data.at("materials").empty())
		ImGui::TextWrapped("No effects yet. Choose Add effect to start.");
	BuiltIn(data.at("effects"), column);
	Materials(data.at("materials"), materials, column);
	ImGui::EndDisabled();
	ImGui::PopID();
	if (!duplicate.empty())
	{
		const std::string source = std::exchange(duplicate, {});
		ResourceMaterial* original = ResourceProperties::Instance()->Find<ResourceMaterial>(source.c_str());
		const std::string copy = MaterialEditor::Duplicate(original, *original->Get()).GetUUID();
		for (Json& entry : data.at("materials"))
			if (entry.at("material") == source)
				entry["material"] = copy;
	}
	if (data != asset.Settings())
		Inspector::StoreSettings(asset, data);
}

AddMenu::Entries PostProcessingEditor::Addable(Json& data) const
{
	AddMenu::Entries entries;
	const bool polyx = ProjectGraphicsPipeline() == GraphicsPipeline::Polyx;
	Json& effects = data.at("effects");
	for (const PostEffect& effect : PostEffects::All())
	{
		if (polyx && !effect.Polyx())
			continue;
		AddMenu::Entry entry{effect.name, effect.label, effect.group, "Scene.sparkles", effect.tooltip};
		if (effects.contains(effect.name))
			entry.unavailable = "This asset already has it.";
		entry.add = [&effects, &effect]
		{
			effects[effect.name] = PostProfile::Start(effect);
		};
		entries.push_back(entry);
	}

	constexpr const char* category = "Your effects";
	Json& materials = data.at("materials");
	const bool full = materials.size() >= PostProfile::maximumMaterials;
	for (const std::pair<std::string, std::string>& material : available)
	{
		const std::string& id = material.first;
		AddMenu::Entry entry{id, material.second, category, "Library.Material"};
		if (std::ranges::any_of(materials, [&id](const Json& used)
		{
			return used.at("material") == id;
		}))
			entry.unavailable = "This asset already has it.";
		else if (full)
			entry.unavailable = "This asset has all " + std::to_string(PostProfile::maximumMaterials) + " effects that it can hold.";
		entry.add = [&materials, id]
		{
			materials.push_back({{"material", id}, {"enabled", true}, {"afterGrading", false}});
		};
		entries.push_back(entry);
	}
	if (available.empty())
	{
		entries.push_back({"None", "No effects yet", category, "Library.Material", "", "Materials with a full-screen shader appear here."});
	}
	return entries;
}

void PostProcessingEditor::BuiltIn(Json& effects, float& column)
{
	const bool polyx = ProjectGraphicsPipeline() == GraphicsPipeline::Polyx;
	std::string removed;
	for (const PostEffect& effect : PostEffects::All())
	{
		if (!effects.contains(effect.name))
			continue;
		ImGui::PushID(effect.name);
		Json& values = effects.at(effect.name);
		const bool unused = polyx && !effect.Polyx();
		std::string command;
		const bool open = Header(effect.label + std::string(unused ? " (unused in Polyx)" : ""), values, {"Remove"}, command);
		if (!command.empty())
			removed = effect.name;
		if (open)
		{
			if (effect.fields.empty())
				ImGui::TextWrapped("%s", effect.tooltip);
			for (const PostField& field : effect.fields)
			{
				if (polyx && !unused && !field.polyx)
					continue;
				if (std::string_view(field.key) == "adaptationRate" && values.at("automatic") == false)
					continue;
				EditField(field, values.at(field.key), column);
			}
		}
		ImGui::PopID();
	}
	if (!removed.empty())
		effects.erase(removed);
}

void PostProcessingEditor::Materials(Json& entries, MaterialEditor& materials, float& column)
{
	if (entries.empty())
		return;
	ImGui::SeparatorText("Your effects");
	ImGui::TextWrapped("They run in this order. Their values belong to the material.");
	int remove = -1, raise = -1;
	for (int i = 0; i < int(entries.size()); ++i)
	{
		Json& entry = entries.at(i);
		const std::string id = entry.at("material").get<std::string>();
		ImGui::PushID(id.c_str());
		ResourceMaterial* material = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		std::string command;
		const bool open = Header(material ? material->GetName() : "Missing material", entry, {"Up", "Down", "Duplicate", "Remove"}, command);
		if (command == "Remove")
			remove = i;
		else if (command == "Up")
			raise = i;
		else if (command == "Down")
			raise = i + 1;
		else if (command == "Duplicate" && material && material->Get())
			duplicate = id;
		if (open)
		{
			if (!material)
				ImGui::TextWrapped("The material was deleted or moved out of the project. Remove this effect.");
			else
			{
				EditStage(entry, column);
				materials.Assets({material}, "", column);
			}
		}
		ImGui::PopID();
	}
	if (remove >= 0)
		entries.erase(entries.begin() + remove);
	else if (raise > 0 && raise < int(entries.size()))
		std::swap(entries[raise - 1], entries[raise]);
}
