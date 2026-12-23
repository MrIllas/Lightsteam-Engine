#include "MaterialEditor.h"
#include "ComponentMeshRenderer.h"
#include "EditorTheme.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "ShaderManager.h"

#include "ImGui/imgui.h"

#include <algorithm>
#include <stdexcept>

namespace
{
	constexpr const char* builtinTextures[] = {"white", "black", "gray", "bump"};

	void ShowProblem(const std::string& text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	// Returns the dropped asset when it has the right type.
	template<class T> T* AcceptAsset()
	{
		T* result = nullptr;
		if (!ImGui::BeginDragDropTarget()) return result;
		if (const auto* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			result = ResourceProperties::Instance()->Find<T>(static_cast<const char*>(payload->Data));
		}
		ImGui::EndDragDropTarget();
		return result;
	}

	std::string AssetLabel(Resource& resource)
	{
		return resource.GetName() + "##" + resource.GetUUID();
	}

	// Int and Float properties accept both kinds of number.
	float ReadNumber(const ShaderValue& value)
	{
		if (auto* integer = std::get_if<int>(&value)) return float(*integer);
		return std::get<float>(value);
	}

	bool DrawRange(float& value, const char* label, const ShaderProperty& property)
	{
		return ImGui::SliderFloat(label, &value, property.minimum, property.maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp);
	}
}

void MaterialEditor::Draw(ComponentMeshRenderer& renderer)
{
	ImGui::PushID("Material");
	ImGui::SeparatorText("Material");
	DrawSelector(renderer);

	auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(renderer.MaterialId().c_str());
	auto material = renderer.GetSharedMaterial();
	if (!material)
	{
		if (asset) ShowProblem(asset->Problem());
		else if (!renderer.MaterialId().empty()) ShowProblem("Missing material: " + renderer.MaterialId());
		else ImGui::TextWrapped("Select or drop a material.");
		ImGui::PopID();
		return;
	}

	const bool locked = asset && !asset->Editable();
	if (locked) ImGui::TextWrapped("Materials in Packages are read-only. Create a material in Assets to change it.");
	ImGui::BeginDisabled(locked);
	bool changed = DrawShader(*material);
	if (const auto problem = material->Problem(); !problem.empty()) ShowProblem(problem);
	if (auto* shader = material->GetShader())
	{
		for (const auto& property : shader->Properties())
		{
			changed |= DrawProperty(*material, property);
		}
		changed |= DrawRenderState(*material);
	}
	ImGui::EndDisabled();
	if (changed && asset) edited = asset->GetUUID();
	ImGui::PopID();
}

void MaterialEditor::StoreFinishedEdit()
{
	if (edited.empty() || ImGui::IsAnyItemActive()) return;
	auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(edited.c_str());
	edited.clear();
	if (!asset) return;
	try
	{
		asset->Store();
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not save material '%s': %s", asset->GetName().c_str(), e.what());
	}
}

void MaterialEditor::DrawSelector(ComponentMeshRenderer& renderer)
{
	auto* resources = ResourceProperties::Instance();
	auto* current = resources->Find<ResourceMaterial>(renderer.MaterialId().c_str());
	const auto preview = current ? current->GetName() : renderer.MaterialId().empty() ? "None" : "Missing";
	if (ImGui::BeginCombo("Material", preview.c_str()))
	{
		if (ImGui::Selectable("None", renderer.MaterialId().empty())) renderer.AssignMaterial("");
		for (auto* asset : resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL))
		{
			if (ImGui::Selectable(AssetLabel(*asset).c_str(), asset == current)) renderer.AssignMaterial(asset->GetUUID());
		}
		ImGui::EndCombo();
	}
	if (auto* dropped = AcceptAsset<ResourceMaterial>()) renderer.AssignMaterial(dropped->GetUUID());
}

bool MaterialEditor::DrawShader(Material& material)
{
	bool changed = false;
	auto* shader = material.GetShader();
	if (ImGui::BeginCombo("Shader", shader ? shader->Name().c_str() : "Unavailable"))
	{
		for (const auto& entry : ShaderManager::List())
		{
			const auto label = entry.name + "##" + entry.id;
			if (!ImGui::Selectable(label.c_str(), entry.id == material.ShaderId())) continue;
			material.SetShader(entry.id);
			changed = true;
		}
		ImGui::EndCombo();
	}
	if (auto* dropped = AcceptAsset<ResourceShader>())
	{
		material.SetShader(dropped->GetUUID());
		changed = true;
	}
	return changed;
}

bool MaterialEditor::DrawProperty(Material& material, const ShaderProperty& property)
{
	ImGui::PushID(property.name.c_str());
	const auto stored = material.Get(property.name).value_or(property.initial);
	const char* label = property.label.c_str();
	bool changed = false;
	switch (property.type)
	{
		case PropertyType::Texture:
			changed = DrawTexture(material, property);
			break;
		case PropertyType::Int:
		case PropertyType::Toggle:
		{
			int value = int(ReadNumber(stored));
			bool enabled = value != 0;
			if (property.type == PropertyType::Int) changed = ImGui::DragInt(label, &value);
			else if (ImGui::Checkbox(label, &enabled))
			{
				value = enabled;
				changed = true;
			}
			if (changed) material.Set(property.name, value);
			break;
		}
		case PropertyType::Color:
		case PropertyType::Vector:
		{
			auto value = std::get<float4>(stored);
			if (property.type == PropertyType::Color)
			{
				changed = ImGui::ColorEdit4(label, value.ptr(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaPreviewHalf);
			}
			else changed = ImGui::DragFloat4(label, value.ptr(), 0.01f);
			if (changed) material.Set(property.name, value);
			break;
		}
		default:
		{
			float value = ReadNumber(stored);
			changed = property.type == PropertyType::Range ? DrawRange(value, label, property) : ImGui::DragFloat(label, &value, 0.01f);
			if (changed) material.Set(property.name, value);
			break;
		}
	}
	if (ImGui::BeginPopupContextItem("PropertyMenu"))
	{
		ImGui::TextDisabled("%s", property.name.c_str());
		if (ImGui::MenuItem("Reset to shader default", nullptr, false, material.Values().contains(property.name)))
		{
			material.Reset(property.name);
			changed = true;
		}
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return changed;
}

bool MaterialEditor::DrawTexture(Material& material, const ShaderProperty& property)
{
	auto* resources = ResourceProperties::Instance();
	const auto id = std::get<TextureReference>(material.Get(property.name).value_or(property.initial)).id;
	auto* current = resources->Find<ResourceTexture>(id.c_str());
	const bool builtin = std::ranges::find(builtinTextures, id) != std::end(builtinTextures);
	const auto preview = current ? current->GetName() : builtin ? id : "Missing: " + id;

	std::string selected;
	if (ImGui::BeginCombo(property.label.c_str(), preview.c_str()))
	{
		for (const char* name : builtinTextures)
		{
			if (ImGui::Selectable(name, id == name)) selected = name;
		}
		ImGui::Separator();
		for (auto* texture : resources->GetResourcePool<ResourceTexture>(RESOURCE_TYPE::TEXTURE))
		{
			if (ImGui::Selectable(AssetLabel(*texture).c_str(), texture == current)) selected = texture->GetUUID();
		}
		ImGui::EndCombo();
	}
	if (auto* dropped = AcceptAsset<ResourceTexture>()) selected = dropped->GetUUID();
	if (selected.empty() || selected == id) return false;
	material.Set(property.name, TextureReference{selected});
	return true;
}

bool MaterialEditor::DrawRenderState(Material& material)
{
	ImGui::PushID("State");
	const auto state = material.State();
	auto overrides = material.Overrides();
	bool changed = false;
	if (ImGui::BeginCombo("Blend", MaterialFormat::BlendName(state.blend)))
	{
		for (int i = 0; i <= int(Graphics::BlendMode::Multiply); ++i)
		{
			const auto mode = Graphics::BlendMode(i);
			if (!ImGui::Selectable(MaterialFormat::BlendName(mode), mode == state.blend)) continue;
			overrides.blend = mode;
			changed = true;
		}
		ImGui::EndCombo();
	}
	if (ImGui::BeginCombo("Cull", MaterialFormat::CullName(state.cull)))
	{
		for (int i = 0; i <= int(Graphics::CullMode::Back); ++i)
		{
			const auto mode = Graphics::CullMode(i);
			if (!ImGui::Selectable(MaterialFormat::CullName(mode), mode == state.cull)) continue;
			overrides.cull = mode;
			changed = true;
		}
		ImGui::EndCombo();
	}
	bool depthWrite = state.depthWrite;
	if (ImGui::Checkbox("Depth write", &depthWrite))
	{
		overrides.depthWrite = depthWrite;
		changed = true;
	}
	if (overrides.blend || overrides.cull || overrides.depthWrite)
	{
		if (ImGui::SmallButton("Use shader render state"))
		{
			overrides = {};
			changed = true;
		}
	}
	if (changed) material.SetOverrides(overrides);
	ImGui::PopID();
	return changed;
}
