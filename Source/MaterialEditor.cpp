#include "InspectorGrid.h"
#include "AssetVault.h"
#include "LibraryFiles.h"
#include "ProjectFolder.h"
#include "ProjectHistory.h"
#include "ModuleScene.h"
#include "WindowCodeEditor.h"
#include "LSUUID.h"
#include "MaterialEditor.h"
#include "ComponentMeshRenderer.h"
#include "EditorTheme.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "CameraAsset.h"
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
	template <class T> T* AcceptAsset()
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
} // namespace

void MaterialEditor::ApplySnapshot(MaterialSlot& renderer, nlohmann::ordered_json saved)
{
	if (auto current = renderer.GetSharedMaterial())
	{
		saved["Name"] = current->name;
		saved["UUID"] = current->uuid;
		if (saved == current->Save()) return;
	}
	Material copy;
	copy.Load(saved);
	MakeUnique(renderer, copy);
}

ResourceMaterial& MaterialEditor::MakeUnique(MaterialSlot& renderer, const Material& source, unsigned requiredAccess)
{
	auto* pool = ResourceProperties::Instance();
	auto* asset = pool->Find<ResourceMaterial>(renderer.MaterialId().c_str());
	const auto path = asset && asset->Editable() ? asset->GetAssetsFile() : "Assets/Default.material";
	auto folderPath = path.substr(0, path.find_last_of('/'));
	auto* folder = LibraryFiles::FindFolder(folderPath);
	if (!folder || !folder->CanUserWrite()) throw std::runtime_error("Choose a writable project folder.");
	if ((folder->access & requiredAccess) != requiredAccess) throw std::runtime_error("No permission to copy a material into this folder.");
	auto name = asset ? asset->GetName() : source.name;
	if (!LibraryFiles::ValidName(name)) name = "Material";
	auto file = LibraryFiles::UniqueName(folderPath, name + ".material", false, {});
	auto target = folderPath + "/" + file;
	auto id = LS_UUID::Generate();
	auto data = source.Save();
	data["UUID"] = id;
	data["Name"] = ProjectManager::GetFilename(file);
	const auto destination = AssetVault::CheckedPath(".", target);
	AssetVault::CheckedPath(".", target + ".meta");
	GameFiles::Write(destination, data.dump(4));
	try
	{
		std::unique_ptr<ResourceMaterial> copy(
			static_cast<ResourceMaterial*>(pool->CreateResource(target, RESOURCE_TYPE::MATERIAL, id)));
		copy->SetVersion("1");
		copy->ImportToProject();
		if (!copy->Problem().empty()) throw std::runtime_error(copy->Problem());
		copy->Save();
		if (!ProjectManager::Exists(target + ".meta")) throw std::runtime_error("Cannot save material metadata.");
		ProjectManager::FolderSystemUpdate(folder);
		auto* item = folder->GetFile(target);
		if (!item) throw std::runtime_error("Cannot index " + target);
		item->resUuid = id;
		item->hasMeta = true;
		if (!pool->resources.emplace(id, copy.get()).second) throw std::runtime_error("Material ID already in use.");
		auto* created = copy.release();
		Resource::NotifyChanged();
		pool->requestFullFolderFileCheck = true;
		renderer.AssignMaterial(id);
		if (ProjectHistory::current) ProjectHistory::current->Imported();
		return *created;
	}
	catch (...)
	{
		ProjectManager::RemoveFile(target);
		ProjectManager::RemoveFile(target + ".meta");
		throw;
	}
}

void MaterialEditor::DrawOverrides(ComponentMeshRenderer& renderer, float& column)
{
	auto shared = renderer.GetSharedMaterial();
	auto* shader = shared ? shared->GetShader() : nullptr;
	if (!shader || !ImGui::CollapsingHeader("Renderer overrides")) return;

	auto& overrides = renderer.properties;
	ImGui::PushID("Renderer overrides");
	ImGui::TextWrapped("Enable a value to change only this renderer. Uncheck it to follow the material again.");
	if (!overrides.values.empty() && ImGui::SmallButton("Clear all overrides")) overrides = {};
	Material preview(*shared);
	for (const auto& property : shader->Properties())
	{
		const auto& name = property.name;
		auto it = overrides.values.find(name);
		bool enabled = it != overrides.values.end();
		Inspector::Row row(property.label, column, enabled);
		if (ImGui::Checkbox("##Override", &enabled))
		{
			if (enabled) overrides.Set(name, shared->Get(name).value_or(property.initial), property.semantic);
			else overrides.Clear(name);
		}
		if (!enabled) continue;
		ImGui::SameLine();
		const auto& value = overrides.values.at(name);
		if (!ShaderValues::Accepts(property.type, value))
		{
			ShowProblem("Incompatible type. Uncheck to clear.");
			continue;
		}
		preview.Set(name, value);
		ImGui::SetNextItemWidth(-1);
		if (DrawProperty(preview, property))
			overrides.Set(name, preview.Get(name).value_or(property.initial), property.semantic);
	}
	ImGui::PopID();
}

void MaterialEditor::Draw(const std::vector<ComponentMeshRenderer*>& renderers, bool playing, const std::string& filter, float& column)
{
	std::vector<MaterialSlot*> slots;
	for (auto* mesh : renderers) slots.push_back(&mesh->Slot());
	DrawSlots(slots, playing, filter, column, renderers.size() == 1 ? renderers.front() : nullptr);
}

void MaterialEditor::DrawSlots(const std::vector<MaterialSlot*>& renderers, bool playing, const std::string& filter, float& column,
	ComponentMeshRenderer* mesh)
{
	std::vector<ResourceMaterial*> assets;
	std::vector<std::shared_ptr<Material>> local;
	for (auto* renderer : renderers)
	{
		if (playing)
		{
			if (auto m = renderer->GetSharedMaterial()) local.push_back(std::make_shared<Material>(*m));
		}
		else if (auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(renderer->MaterialId().c_str()))
		{
			if (std::ranges::find(assets, asset) == assets.end()) assets.push_back(asset);
		}
		else
			return;
	}
	if (mesh && filter.empty()) DrawOverrides(*mesh, column);
	if (!playing)
	{
		if (filter.empty())
		{
			ImGui::TextDisabled("Shared material");
			ImGui::SameLine();
			if (ImGui::SmallButton("Make Unique"))
			{
				for (auto* r : renderers)
					if (auto original = r->GetSharedMaterial()) MakeUnique(*r, *original);
				return;
			}
		}
		Assets(assets, filter, column);
		return;
	}
	if (local.size() != renderers.size()) return;
	// Reading a value must not create an instance or write a shared asset.
	if (!Properties(local, filter, column)) return;
	for (size_t i = 0; i < local.size(); ++i)
	{
		auto& editedCopy = local[i];
		if (editedCopy->Save() == renderers[i]->GetSharedMaterial()->Save()) continue;
		auto instance = renderers[i]->GetMaterial();
		auto id = instance->uuid, name = instance->name;
		*instance = *editedCopy;
		instance->uuid = id;
		instance->name = name;
	}
}

void MaterialEditor::Assets(const std::vector<ResourceMaterial*>& assets, const std::string& filter, float& column)
{
	std::vector<std::shared_ptr<Material>> targets;
	bool locked = ScriptUI::Scene().Playing();
	for (auto* asset : assets)
	{
		auto material = asset->Get();
		if (!material)
		{
			ShowProblem(asset->Problem());
			return;
		}
		locked |= !asset->Editable();
		targets.push_back(material);
	}
	if (locked) ImGui::TextDisabled("Read-only material");
	ImGui::BeginDisabled(locked);
	if (Properties(targets, filter, column))
	{
		for (auto* asset : assets) asset->NotifyEdited();
		for (const auto& material : targets)
		{
			edited[material->uuid] = material;
		}
	}
	ImGui::EndDisabled();
}

bool MaterialEditor::Properties(const std::vector<std::shared_ptr<Material>>& targets, const std::string& filter, float& column)
{
	if (targets.empty()) return false;
	ImGui::PushID("Material values");
	auto& first = *targets.front();
	bool changed = false;
	if (Inspector::Match("Shader", filter))
	{
		Inspector::Row row("Shader", column);
		if (DrawShader(first))
		{
			changed = true;
			for (auto& material : targets)
			{
				if (material.get() != &first) material->SetShader(first.ShaderId());
			}
		}
	}
	if (const auto problem = first.Problem(); !problem.empty()) ShowProblem(problem);
	if (auto* shader = first.GetShader())
	{
		bool same = std::ranges::all_of(targets, [&](auto& m) { return m->ShaderId() == first.ShaderId(); });
		if (same)
		{
			for (const auto& property : shader->Properties())
			{
				if (!Inspector::Match(property.label, filter) && !Inspector::Match(property.name, filter)) continue;
				auto before = first.Get(property.name).value_or(property.initial);
				auto value = ShaderValues::Write(before);
				bool mixed = std::ranges::any_of(
					targets, [&](auto& m) { return ShaderValues::Write(m->Get(property.name).value_or(property.initial)) != value; });
				Inspector::Row row(property.label + (mixed ? " (-)" : ""), column);
				if (!DrawProperty(first, property)) continue;
				changed = true;
				for (auto& m : targets)
				{
					if (m.get() == &first) continue;
					if (!first.Values().contains(property.name))
						m->Reset(property.name);
					else
					{
						auto target = ShaderValues::Write(m->Get(property.name).value_or(property.initial));
						Inspector::Merge(target, value, ShaderValues::Write(*first.Get(property.name)));
						m->Set(property.name, ShaderValues::Read(target));
					}
				}
			}
		}
		else
		{
			ImGui::TextDisabled("Mixed shaders");
		}
		if (Inspector::Match("Blend Cull Depth write Render state", filter))
		{
			auto old = first.Overrides();
			if (DrawRenderState(first, column))
			{
				changed = true;
				const auto next = first.Overrides();
				for (auto& m : targets)
				{
					if (m.get() == &first) continue;
					auto state = m->Overrides();
					if (old.blend != next.blend) state.blend = next.blend;
					if (old.cull != next.cull) state.cull = next.cull;
					if (old.depthWrite != next.depthWrite) state.depthWrite = next.depthWrite;
					m->SetOverrides(state);
				}
			}
		}
	}
	ImGui::PopID();
	return changed;
}

void MaterialEditor::StoreFinishedEdit()
{
	if (edited.empty() || ImGui::IsAnyItemActive()) return;
	for (auto& [id, material] : edited)
	{
		auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		if (!asset || asset->Loaded() != material) continue;
		try
		{
			asset->Store();
			if (ProjectHistory::current) ProjectHistory::current->Imported();
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Could not save material: %s", e.what());
		}
	}
	edited.clear();
}

bool MaterialEditor::DrawShader(Material& material)
{
	bool changed = false;
	auto* shader = material.GetShader();
	if (ImGui::BeginCombo("##Shader", shader ? shader->Name().c_str() : "Unavailable"))
	{
		for (const auto& entry : ShaderManager::List())
		{
			auto* asset = ResourceProperties::Instance()->Find<ResourceShader>(entry.id.c_str());
			if (asset && ShaderManager::IsGenerator(*asset)) continue;
			const auto label = entry.name + "##" + entry.id;
			if (!ImGui::Selectable(label.c_str(), entry.id == material.ShaderId())) continue;
			material.SetShader(entry.id);
			changed = true;
		}
		ImGui::EndCombo();
	}
	if (auto* dropped = AcceptAsset<ResourceShader>())
	{
		if (ShaderManager::IsGenerator(*dropped)) return changed;
		material.SetShader(dropped->GetUUID());
		changed = true;
	}
	return changed;
}

bool MaterialEditor::DrawProperty(Material& material, const ShaderProperty& property)
{
	ImGui::PushID(property.name.c_str());
	const auto stored = material.Get(property.name).value_or(property.initial);
	const char* label = "##Property";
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
			if (property.type == PropertyType::Int)
				changed = ImGui::DragInt(label, &value);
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
			else
				changed = ImGui::DragFloat4(label, value.ptr(), 0.01f);
			if (changed) material.Set(property.name, value);
			break;
		}
		default:
		{
			float value = ReadNumber(stored);
			changed =
				property.type == PropertyType::Range ? DrawRange(value, label, property) : ImGui::DragFloat(label, &value, 0.01f);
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
	auto* current = resources->Find<Resource>(id.c_str());
	const bool builtin = std::ranges::find(builtinTextures, id) != std::end(builtinTextures);
	const auto preview = current ? current->GetName() : builtin ? id : "Missing: " + id;

	std::string selected;
	if (ImGui::BeginCombo("##Texture", preview.c_str()))
	{
		for (const char* name : builtinTextures)
		{
			if (ImGui::Selectable(name, id == name)) selected = name;
		}
		ImGui::Separator();
		for (auto& [uuid, texture] : resources->resources)
		{
			if (!texture || (texture->GetType() != RESOURCE_TYPE::TEXTURE && texture->GetType() != RESOURCE_TYPE::RENDER_TEXTURE)) continue;
			if (ImGui::Selectable(AssetLabel(*texture).c_str(), texture == current)) selected = texture->GetUUID();
		}
		ImGui::EndCombo();
	}
	if (auto* dropped = AcceptAsset<Resource>(); dropped && (dropped->GetType() == RESOURCE_TYPE::TEXTURE || dropped->GetType() == RESOURCE_TYPE::RENDER_TEXTURE))
		selected = dropped->GetUUID();
	if (selected.empty() || selected == id) return false;
	material.Set(property.name, TextureReference{selected});
	return true;
}

bool MaterialEditor::DrawRenderState(Material& material, float& column)
{
	ImGui::PushID("State");
	const auto state = material.State();
	auto overrides = material.Overrides();
	bool changed = false;
	if (Inspector::Row row("Blend", column); ImGui::BeginCombo("##Blend", MaterialFormat::BlendName(state.blend)))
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
	if (Inspector::Row row("Cull", column); ImGui::BeginCombo("##Cull", MaterialFormat::CullName(state.cull)))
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
	if (Inspector::Row row("Depth write", column); ImGui::Checkbox("##Depth write", &depthWrite))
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
