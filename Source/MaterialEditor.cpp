#include "InspectorGrid.h"
#include "NumberField.h"
#include "InspectorComponents.h"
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
	void ShowProblem(const std::string& text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	// Int and Float properties accept both kinds of number.
	float ReadNumber(const ShaderValue& value)
	{
		if (const int* integer = std::get_if<int>(&value))
			return float(*integer);
		return std::get<float>(value);
	}

	bool DrawRange(float& value, const char* label, const ShaderProperty& property)
	{
		return ImGui::SliderNumber(label, &value, property.minimum, property.maximum, "", ImGuiSliderFlags_AlwaysClamp);
	}

	bool Matches(const ShaderProperty& property, const std::string& filter)
	{
		const char* const prefix = property.type == PropertyType::Texture ? "Material Textures " : "Material ";
		return filter.empty() || Inspector::Match(prefix + property.label + " " + property.name, filter);
	}

	bool EditNumbers(const std::vector<std::shared_ptr<Material>>& targets, const ShaderProperty& property, const Inspector::Row& row)
	{
		std::vector<Inspector::Json> values;
		for (const std::shared_ptr<Material>& target : targets)
		{
			values.push_back(ShaderValues::Write(target->Get(property.name).value_or(property.initial)));
		}
		std::vector<Inspector::Json*> cells;
		for (nlohmann::ordered_json& value : values)
			cells.push_back(&value);
		bool edited = false;
		switch (property.type)
		{
			case PropertyType::Int:
				edited = Inspector::Number(cells, row.drag, INT32_MIN, INT32_MAX, 1, {}, true);
				break;
			case PropertyType::Range:
				edited = Inspector::Number(cells, row.drag, property.minimum, property.maximum, .01, {}, false, true);
				break;
			case PropertyType::Float:
				edited = Inspector::Number(cells, row.drag, -FLT_MAX, FLT_MAX, .01);
				break;
			case PropertyType::Vector:
				edited = Inspector::Vector(cells, {"X", "Y", "Z", "W"}, row.drag, false, -FLT_MAX, FLT_MAX, .01);
				break;
			default:
				return false;
		}
		if (row.context)
			ImGui::OpenPopup("PropertyMenu");
		if (ImGui::BeginPopupContextItem("PropertyMenu"))
		{
			ImGui::TextDisabled("%s", property.name.c_str());
			const bool reset = ImGui::MenuItem("Reset to shader default");
			ImGui::EndPopup();
			if (reset)
			{
				for (const std::shared_ptr<Material>& target : targets)
					target->Reset(property.name);
				return true;
			}
		}
		if (!edited)
			return false;
		std::vector<ShaderValue> prepared;
		for (size_t i = 0; i < targets.size(); ++i)
		{
			prepared.push_back(ShaderValues::Read(values[i]));
			targets[i]->ValidateValue(property.name, prepared.back());
		}
		for (size_t i = 0; i < targets.size(); ++i)
			targets[i]->Set(property.name, prepared[i]);
		return true;
	}
} // namespace

void MaterialEditor::ApplySnapshot(MaterialSlot& renderer, nlohmann::ordered_json saved)
{
	if (std::shared_ptr<Material> current = renderer.GetSharedMaterial())
	{
		saved["Name"] = current->name;
		saved["UUID"] = current->uuid;
		if (saved == current->Save())
			return;
	}
	Material copy;
	copy.Load(saved);
	MakeUnique(renderer, copy);
}

ResourceMaterial& MaterialEditor::MakeUnique(MaterialSlot& renderer, const Material& source, unsigned requiredAccess)
{
	ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(renderer.MaterialId().c_str());
	ResourceMaterial& copy = Duplicate(asset, source, requiredAccess);
	renderer.AssignMaterial(copy.GetUUID());
	return copy;
}

ResourceMaterial& MaterialEditor::Duplicate(ResourceMaterial* asset, const Material& source, unsigned requiredAccess)
{
	ResourceProperties* pool = ResourceProperties::Instance();
	const std::string path = asset && asset->Editable() ? asset->GetAssetsFile() : "Assets/Default.material";
	const std::string folderPath = path.substr(0, path.find_last_of('/'));
	ProjectFolder* folder = LibraryFiles::FindFolder(folderPath);
	if (!folder || !folder->CanUserWrite())
		throw std::runtime_error("Choose a writable project folder.");
	if ((folder->access & requiredAccess) != requiredAccess)
		throw std::runtime_error("No permission to copy a material into this folder.");
	std::string name = asset ? asset->GetName() : source.name;
	if (!LibraryFiles::ValidName(name))
		name = "Material";
	const std::string file = LibraryFiles::UniqueName(folderPath, name + ".material", false, {});
	const std::string target = folderPath + "/" + file;
	const std::string id = LS_UUID::Generate();
	nlohmann::ordered_json data = source.Save();
	data["UUID"] = id;
	data["Name"] = ProjectManager::GetFilename(file);
	const std::filesystem::path destination = AssetVault::CheckedPath(".", target);
	AssetVault::CheckedPath(".", target + ".meta");
	GameFiles::Write(destination, data.dump(4));
	try
	{
		std::unique_ptr<ResourceMaterial> copy(static_cast<ResourceMaterial*>(pool->CreateResource(target, RESOURCE_TYPE::MATERIAL, id)));
		copy->SetVersion("1");
		copy->ImportToProject();
		if (!copy->Problem().empty())
			throw std::runtime_error(copy->Problem());
		copy->Save();
		if (!ProjectManager::Exists(target + ".meta"))
			throw std::runtime_error("Cannot save material metadata.");
		ProjectManager::FolderSystemUpdate(folder);
		ProjectItem* item = folder->GetFile(target);
		if (!item)
			throw std::runtime_error("Cannot index " + target);
		item->resUuid = id;
		item->hasMeta = true;
		if (!pool->resources.emplace(id, copy.get()).second)
			throw std::runtime_error("Material ID already in use.");
		ResourceMaterial* created = copy.release();
		Resource::NotifyChanged();
		pool->requestFullFolderFileCheck = true;
		if (ProjectHistory::current)
			ProjectHistory::current->Imported();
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
	std::shared_ptr<Material> shared = renderer.GetSharedMaterial();
	Shader* shader = shared ? shared->GetShader() : nullptr;
	if (!shader || !ImGui::CollapsingHeader("Renderer overrides"))
		return;

	MaterialProperties& overrides = renderer.properties;
	ImGui::PushID("Renderer overrides");
	ImGui::TextWrapped("Enable a value to change only this renderer. Uncheck it to follow the material again.");
	if (!overrides.values.empty() && ImGui::SmallButton("Clear all overrides"))
		overrides = {};
	Material preview(*shared);
	for (const ShaderProperty& property : shader->Properties())
	{
		const std::string& name = property.name;
		std::map<std::string, ShaderValue>::iterator it = overrides.values.find(name);
		bool enabled = it != overrides.values.end();
		Inspector::Row row(property.label, column, enabled);
		if (ImGui::Checkbox("##Override", &enabled))
		{
			if (enabled)
				overrides.Set(name, shared->Get(name).value_or(property.initial), property.semantic);
			else
				overrides.Clear(name);
		}
		if (!enabled)
			continue;
		ImGui::SameLine();
		const ShaderValue& value = overrides.values.at(name);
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

void MaterialEditor::Draw(const std::vector<ComponentMeshRenderer*>& renderers, bool playing, const std::string& filter, float& column,
	Inspector::Objects* view, const Inspector::Section* part)
{
	std::vector<MaterialSlot*> slots;
	for (ComponentMeshRenderer* mesh : renderers)
		slots.push_back(&mesh->Slot());
	DrawSlots(slots, playing, filter, column, renderers.size() == 1 ? renderers.front() : nullptr, view, part);
}

void MaterialEditor::DrawSlots(const std::vector<MaterialSlot*>& renderers, bool playing, const std::string& filter, float& column,
	ComponentMeshRenderer* mesh, Inspector::Objects* view, const Inspector::Section* part)
{
	std::vector<ResourceMaterial*> assets;
	std::vector<std::shared_ptr<Material>> local;
	for (MaterialSlot* renderer : renderers)
	{
		if (playing)
		{
			if (std::shared_ptr<Material> m = renderer->GetSharedMaterial())
				local.push_back(std::make_shared<Material>(*m));
		}
		else if (ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(renderer->MaterialId().c_str()))
		{
			if (std::ranges::find(assets, asset) == assets.end())
				assets.push_back(asset);
		}
		else
			return;
	}
	if (renderers.empty())
		return;
	if (mesh && Inspector::Match("Renderer overrides", filter))
		DrawOverrides(*mesh, column);
	const bool jump = view && view->panel.jumpPending && view->panel.jumpField.starts_with("Material/");
	if (filter.empty())
	{
		if (jump)
			ImGui::SetNextItemOpen(true);
		if (!ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen))
			return;
	}
	else if (!Inspector::Match("Material Shader Blend Cull Depth write Render state", filter))
	{
		std::shared_ptr<Material> material = renderers.front()->GetSharedMaterial();
		Shader* shader = material ? material->GetShader() : nullptr;
		if (!shader ||
			std::ranges::none_of(shader->Properties(), [&](const ShaderProperty& property)
		{
			return Matches(property, filter);
		}))
			return;
	}
	if (!playing)
	{
		ImGui::TextDisabled("Shared material");
		ImGui::SameLine();
		if (ImGui::SmallButton("Make Unique"))
		{
			for (MaterialSlot* r : renderers)
				if (std::shared_ptr<Material> original = r->GetSharedMaterial())
					MakeUnique(*r, *original);
			return;
		}
		Assets(assets, filter, column, view, part);
		return;
	}
	if (local.size() != renderers.size())
		return;
	ImGui::TextDisabled("Local material during Play");
	// Reading a value must not create an instance or write a shared asset.
	if (!Properties(local, filter, column, view, part))
		return;
	for (size_t i = 0; i < local.size(); ++i)
	{
		std::shared_ptr<Material>& editedCopy = local[i];
		if (editedCopy->Save() == renderers[i]->GetSharedMaterial()->Save())
			continue;
		std::shared_ptr<Material> instance = renderers[i]->GetMaterial();
		std::string id = instance->uuid, name = instance->name;
		*instance = *editedCopy;
		instance->uuid = id;
		instance->name = name;
	}
}

void MaterialEditor::Assets(const std::vector<ResourceMaterial*>& assets, const std::string& filter, float& column, Inspector::Objects* view,
	const Inspector::Section* part)
{
	std::vector<std::shared_ptr<Material>> targets;
	bool locked = ScriptUI::Scene().Playing();
	for (ResourceMaterial* asset : assets)
	{
		std::shared_ptr<Material> material = asset->Get();
		if (!material)
		{
			ShowProblem(asset->Problem());
			return;
		}
		locked |= !asset->Editable();
		targets.push_back(material);
	}
	if (locked)
		ImGui::TextDisabled("Read-only material");
	ImGui::BeginDisabled(locked);
	if (Properties(targets, filter, column, view, part))
	{
		for (ResourceMaterial* asset : assets)
			asset->NotifyEdited();
		for (const std::shared_ptr<Material>& material : targets)
		{
			edited[material->uuid] = material;
		}
	}
	ImGui::EndDisabled();
}

bool MaterialEditor::Properties(const std::vector<std::shared_ptr<Material>>& targets, const std::string& filter, float& column,
	Inspector::Objects* view, const Inspector::Section* part)
{
	if (targets.empty())
		return false;
	ImGui::PushID("Material values");
	Material& first = *targets.front();
	bool changed = false;
	if (Inspector::Match("Material Shader", filter))
	{
		Inspector::Row row("Shader", column, false, false, false, !filter.empty());
		if (view && part)
			row.Navigate(*view, *part, "Material/Shader");
		Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
		// Another shader can drop values, so cancelling brings back the whole material.
		picker.Watch();
		const bool edited = DrawShader(first);
		Inspector::Json before;
		if (picker.Opened())
		{
			for (const std::shared_ptr<Material>& material : targets)
				before.push_back(material->Save());
		}
		if (edited)
		{
			changed = true;
			for (const std::shared_ptr<Material>& material : targets)
			{
				if (material.get() != &first)
					material->SetShader(first.ShaderId());
			}
		}
		if (picker.Restore(before))
		{
			for (size_t i = 0; i < targets.size(); ++i)
				targets[i]->Load(before.at(i));
		}
	}
	if (const std::string problem = first.Problem(); !problem.empty())
		ShowProblem(problem);
	if (Shader* shader = first.GetShader())
	{
		const bool same = std::ranges::all_of(targets, [&](const std::shared_ptr<Material>& m)
		{
			return m->ShaderId() == first.ShaderId();
		});
		if (same)
		{
			auto drawProperty = [&](const ShaderProperty& property)
			{
				if (!Matches(property, filter))
					return;
				const ShaderValue before = first.Get(property.name).value_or(property.initial);
				const Inspector::Json value = ShaderValues::Write(before);
				bool mixed = std::ranges::any_of(targets, [&](const std::shared_ptr<Material>& m)
				{
					return ShaderValues::Write(m->Get(property.name).value_or(property.initial)) != value;
				});
				const bool texture = property.type == PropertyType::Texture;
				const bool numbers = view && targets.size() > 1 &&
					(property.type == PropertyType::Float || property.type == PropertyType::Int || property.type == PropertyType::Range ||
						property.type == PropertyType::Vector);
				const bool wide =
					view && (texture || property.type == PropertyType::Vector) && ImGui::GetContentRegionAvail().x < ImGui::GetFontSize() * 26;
				Inspector::Row row(property.label + (mixed && !numbers ? " (-)" : ""), column, false, numbers, wide, !filter.empty());
				if (view && part)
				{
					const char* prefix = texture ? "Material/Textures/" : "Material/Values/";
					row.Navigate(*view, *part, prefix + property.name);
				}
				if (numbers)
				{
					changed |= EditNumbers(targets, property, row);
					return;
				}
				Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
				picker.Watch();
				const bool edited = DrawProperty(first, property, mixed);
				Inspector::Json saved;
				if (picker.Opened())
				{
					for (const std::shared_ptr<Material>& material : targets)
					{
						const bool stored = material->Values().contains(property.name);
						saved.push_back(stored ? ShaderValues::Write(*material->Get(property.name)) : Inspector::Json());
					}
				}
				if (picker.Restore(saved))
				{
					changed = true;
					for (size_t i = 0; i < targets.size(); ++i)
					{
						if (saved.at(i).is_null())
							targets[i]->Reset(property.name);
						else
							targets[i]->Set(property.name, ShaderValues::Read(saved.at(i)));
					}
					return;
				}
				if (!edited)
					return;
				changed = true;
				for (const std::shared_ptr<Material>& m : targets)
				{
					if (m.get() == &first)
						continue;
					if (!first.Values().contains(property.name))
						m->Reset(property.name);
					else
					{
						Inspector::Json target = ShaderValues::Write(m->Get(property.name).value_or(property.initial));
						Inspector::Merge(target, value, ShaderValues::Write(*first.Get(property.name)));
						m->Set(property.name, ShaderValues::Read(target));
					}
				}
			};
			const bool grouped = view && filter.empty();
			bool textures = false;
			for (const ShaderProperty& property : shader->Properties())
			{
				if (grouped && property.type == PropertyType::Texture)
					textures = true;
				else
					drawProperty(property);
			}
			if (textures)
			{
				if (view->panel.jumpPending && view->panel.jumpField.starts_with("Material/Textures/"))
					ImGui::SetNextItemOpen(true);
				if (ImGui::CollapsingHeader("Textures"))
				{
					for (const ShaderProperty& property : shader->Properties())
					{
						if (property.type == PropertyType::Texture)
							drawProperty(property);
					}
				}
			}
		}
		else
		{
			ImGui::TextDisabled("Mixed shaders");
		}
		bool renderState = Inspector::Match("Material Blend Cull Depth write Render state", filter);
		if (view && filter.empty())
		{
			if (view->panel.jumpPending && view->panel.jumpField.starts_with("Material/State/"))
				ImGui::SetNextItemOpen(true);
			renderState = ImGui::CollapsingHeader("Render state");
		}
		if (renderState)
		{
			MaterialState old = first.Overrides();
			if (DrawRenderState(first, column, filter, view, part))
			{
				changed = true;
				const MaterialState next = first.Overrides();
				for (const std::shared_ptr<Material>& m : targets)
				{
					if (m.get() == &first)
						continue;
					MaterialState state = m->Overrides();
					if (old.blend != next.blend)
						state.blend = next.blend;
					if (old.cull != next.cull)
						state.cull = next.cull;
					if (old.depthWrite != next.depthWrite)
						state.depthWrite = next.depthWrite;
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
	if (edited.empty())
		return;
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	if (picker.Trying())
		picker.WhenDone("Materials", [this]
		{
			Store();
		});
	else if (!ImGui::IsAnyItemActive())
		Store();
}

void MaterialEditor::Store()
{
	for (std::pair<const std::string, std::shared_ptr<Material>>& idEntry : edited)
	{
		const std::string& id = idEntry.first;
		std::shared_ptr<Material>& material = idEntry.second;
		ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		if (!asset || asset->Loaded() != material)
			continue;
		try
		{
			// A cancelled choice leaves the file as it was.
			if (asset->Stored())
				continue;
			asset->Store();
			if (ProjectHistory::current)
				ProjectHistory::current->Imported();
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
	Inspector::FieldOptions options;
	options.optional = false;
	options.filter = [](Resource& resource)
	{
		const ResourceShader* shader = dynamic_cast<ResourceShader*>(&resource);
		return shader && !ShaderManager::IsGenerator(*shader);
	};
	options.items = []
	{
		std::vector<Inspector::PickerItem> items;
		for (const ShaderManager::Entry& entry : ShaderManager::List())
		{
			ResourceShader* asset = ResourceProperties::Instance()->Find<ResourceShader>(entry.id.c_str());
			if (asset && ShaderManager::IsGenerator(*asset))
				continue;
			items.push_back({entry.id, entry.name, asset ? asset->GetAssetsFile() : ""});
		}
		return items;
	};
	std::string id = material.ShaderId();
	if (!Inspector::AssetField("##Shader", id, RESOURCE_TYPE::SHADER, false, options) || id == material.ShaderId())
		return false;
	material.SetShader(id);
	return true;
}

bool MaterialEditor::DrawProperty(Material& material, const ShaderProperty& property, bool mixed)
{
	ImGui::PushID(property.name.c_str());
	const ShaderValue stored = material.Get(property.name).value_or(property.initial);
	const char* label = "##Property";
	bool changed = false;
	switch (property.type)
	{
		case PropertyType::Texture:
			changed = DrawTexture(material, property, mixed);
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
			if (changed)
				material.Set(property.name, value);
			break;
		}
		case PropertyType::Color:
		case PropertyType::Vector:
		{
			float4 value = std::get<float4>(stored);
			if (property.type == PropertyType::Color)
			{
				changed = ImGui::ColorEdit4(label, value.ptr(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaPreviewHalf);
			}
			else
				changed = ImGui::DragNumbers(label, value.ptr(), 4, 0.01f);
			if (changed)
				material.Set(property.name, value);
			break;
		}
		default:
		{
			float value = ReadNumber(stored);
			changed = property.type == PropertyType::Range ? DrawRange(value, label, property) : ImGui::DragNumber(label, &value, 0.01f);
			if (changed)
				material.Set(property.name, value);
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

bool MaterialEditor::DrawTexture(Material& material, const ShaderProperty& property, bool mixed)
{
	const std::string current = std::get<TextureReference>(material.Get(property.name).value_or(property.initial)).id;
	Inspector::FieldOptions options;
	options.optional = false;
	options.builtin = {{.id = "white", .name = "White", .color = IM_COL32(255, 255, 255, 255), .special = true},
		{.id = "black", .name = "Black", .color = IM_COL32(0, 0, 0, 255), .special = true},
		{.id = "gray", .name = "Gray", .color = IM_COL32(128, 128, 128, 255), .special = true},
		{.id = "bump", .name = "Flat normal", .color = IM_COL32(128, 128, 255, 255), .special = true}};
	std::string id = current;
	if (!Inspector::AssetField("##Texture", id, RESOURCE_TYPE::TEXTURE, mixed, options) || (!mixed && id == current))
		return false;
	material.Set(property.name, TextureReference{id});
	return true;
}

bool MaterialEditor::DrawRenderState(
	Material& material, float& column, const std::string& filter, Inspector::Objects* view, const Inspector::Section* part)
{
	ImGui::PushID("State");
	const Graphics::RenderState state = material.State();
	MaterialState overrides = material.Overrides();
	bool changed = false;
	if (Inspector::Match("Material Render state Blend", filter))
	{
		Inspector::Row row("Blend", column, false, false, false, !filter.empty());
		if (view && part)
			row.Navigate(*view, *part, "Material/State/Blend");
		if (ImGui::BeginCombo("##Blend", MaterialFormat::BlendName(state.blend)))
		{
			for (int i = 0; i <= int(Graphics::BlendMode::Multiply); ++i)
			{
				const Graphics::BlendMode mode = Graphics::BlendMode(i);
				if (!ImGui::Selectable(MaterialFormat::BlendName(mode), mode == state.blend))
					continue;
				overrides.blend = mode;
				changed = true;
			}
			ImGui::EndCombo();
		}
	}
	if (Inspector::Match("Material Render state Cull", filter))
	{
		Inspector::Row row("Cull", column, false, false, false, !filter.empty());
		if (view && part)
			row.Navigate(*view, *part, "Material/State/Cull");
		if (ImGui::BeginCombo("##Cull", MaterialFormat::CullName(state.cull)))
		{
			for (int i = 0; i <= int(Graphics::CullMode::Back); ++i)
			{
				const Graphics::CullMode mode = Graphics::CullMode(i);
				if (!ImGui::Selectable(MaterialFormat::CullName(mode), mode == state.cull))
					continue;
				overrides.cull = mode;
				changed = true;
			}
			ImGui::EndCombo();
		}
	}
	if (Inspector::Match("Material Render state Depth write", filter))
	{
		Inspector::Row row("Depth write", column, false, false, false, !filter.empty());
		if (view && part)
			row.Navigate(*view, *part, "Material/State/Depth");
		bool depthWrite = state.depthWrite;
		if (ImGui::Checkbox("##Depth write", &depthWrite))
		{
			overrides.depthWrite = depthWrite;
			changed = true;
		}
	}
	if (overrides.blend || overrides.cull || overrides.depthWrite)
	{
		if (ImGui::SmallButton("Use shader render state"))
		{
			overrides = {};
			changed = true;
		}
	}
	if (changed)
		material.SetOverrides(overrides);
	ImGui::PopID();
	return changed;
}
