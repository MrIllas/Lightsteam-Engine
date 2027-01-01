#include "PrefabEditor.h"
#include "Tools/NlohmannUtilities.h"
#include "Prefabs.h"
#include "GameObject.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "ProjectHistory.h"
#include "ProjectCatalog.h"
#include "EmberPaths.h"
#include "LibraryFiles.h"
#include "ScriptRuntime.h"
#include "WindowCodeEditor.h"
#include "SceneFormat.h"
#include "LSUUID.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include "ImGui/imgui_internal.h"
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace PrefabEditor
{
	namespace
	{
		using Json = Prefabs::Json;
		using PropertyPath = std::vector<std::string>;
		namespace fs = std::filesystem;
		using Projects::FromUtf8;

		Session& CurrentSession()
		{
			return EditorProperties::Instance()->prefabs;
		}

		void Check(bool valid, const std::string& message)
		{
			if (!valid)
				throw std::runtime_error(message);
		}

		std::string GetSelection()
		{
			GameObject* selected = SceneProperties::Instance()->GetSelectedGO();
			return selected ? selected->uuid : "";
		}

		fs::path Writable(const std::string& path)
		{
			const FileSystemProperties& fs = *FileSystemProperties::Instance();
			Check(fs.IsAssetPath(path) && fs.CanUserWrite(path) && path.ends_with(".prefab") && !Ember::VaultPath(path),
				"Choose a .prefab file in a writable project asset folder outside Ember's Vault.");
			fs::path file;
			for (const std::filesystem::path& part : FromUtf8(path))
			{
				Check(LibraryFiles::ValidName(Projects::Utf8(part)), "Invalid prefab path.");
				file /= part;
				DWORD attrs = GetFileAttributesW(file.c_str());
				Check(attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_REPARSE_POINT), "Choose a folder without symbolic links.");
			}
			return file;
		}

		std::string SourcePath(const std::string& id)
		{
			Resource* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			Check(res && res->GetType() == RESOURCE_TYPE::PREFAB, "Missing prefab " + id);
			return res->GetAssetsFile();
		}

		void Restore(ModuleScene& scene, const Json& rows, const std::string& selected)
		{
			std::string data = Json{{"GameObjects", rows}}.dump();
			if (!scene.LoadSnapshot(scene.CurrentPath(), data))
				throw std::runtime_error(scene.LastError());
			CurrentSession().sceneReplaced = true;
			if (GameObject* object = Scripts::Find(scene.Authored(), selected))
				object->selected = true;
		}

		// Comparing the whole prefab is slow, so an idle editor only does it twice a second.
		bool ShouldRecord(bool changed)
		{
			Session& session = CurrentSession();

			auto isEdit = [](const ImGuiInputEvent& event)
			{
				return event.Type == ImGuiInputEventType_Key || event.Type == ImGuiInputEventType_Text ||
					event.Type == ImGuiInputEventType_MouseButton || event.Type == ImGuiInputEventType_MouseWheel;
			};
			const ImGuiContext& context = *ImGui::GetCurrentContext();
			if (changed || context.ActiveIdPreviousFrame || std::ranges::any_of(context.InputEventsTrail, isEdit))
			{
				session.edit.lastInput = context.FrameCount;
			}
			if (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0))
			{
				return false;
			}
			// Some edits are applied in the frame after the input.
			return context.FrameCount - session.edit.lastInput <= 2 || context.Time - session.edit.checked >= .5;
		}

		void RecordUndo(ModuleScene& scene)
		{
			Session& session = CurrentSession();

			session.edit.checked = ImGui::GetTime();
			nlohmann::ordered_json current = Scripts::Snapshot(scene.Authored());
			if (session.edit.undo.empty() || current == session.edit.undo.at(session.edit.cursor))
			{
				return;
			}
			session.edit.undo.resize(session.edit.cursor + 1);
			if (session.edit.undo.size() >= 101)
				session.edit.undo.erase(session.edit.undo.begin());
			session.edit.cursor = session.edit.undo.size();
			session.edit.undo.push_back(std::move(current));
			session.edit.dirty = Unsaved(scene);
		}

		void Travel(ModuleScene& scene, int direction)
		{
			Session& session = CurrentSession();

			// The choice that was just accepted is not a step yet.
			RecordUndo(scene);
			const size_t next = session.edit.cursor + direction;
			if (next >= session.edit.undo.size())
				return;
			Restore(scene, session.edit.undo.at(next), GetSelection());
			session.edit.cursor = next;
			session.edit.dirty = Unsaved(scene);
		}

		void Refresh(ModuleScene& scene)
		{
			nlohmann::ordered_json rows = Scripts::Snapshot(scene.Authored());
			nlohmann::ordered_json updated = rows;
			Prefabs::Refresh(updated, false);
			if (rows != updated)
				Restore(scene, updated, GetSelection());
		}

		void Verify(const std::string& asset, const Json& source)
		{
			Prefabs::Resolve(asset, [&](const std::string& id)
			{
				return id == asset ? source : Prefabs::Read(id);
			});
		}

		void Write(const std::string& path, const Json& source, const std::string& expected)
		{
			std::filesystem::path file = Writable(path);
			std::string contents = Json{{"GameObjects", source}}.dump(4);
			if (expected.empty())
			{
				Check(!fs::exists(file) && !fs::exists(FromUtf8(path + ".meta")), "A file with that name already exists.");
				std::filesystem::path temp = file;
				temp += "." + LS_UUID::Generate() + ".tmp";
				GameFiles::Write(temp, contents);
				if (!MoveFileW(temp.c_str(), file.c_str()))
				{
					fs::remove(temp);
					throw std::runtime_error("Cannot create " + path);
				}
			}
			else
			{
				Check(GameFiles::Read(file) == expected, "The prefab changed on disk. Reopen it before saving.");
				GameFiles::Replace(file, contents);
			}
			if (ProjectHistory* history = ProjectHistory::current)
				history->Imported();
		}

		void Create(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name)
		{
			Check(LibraryFiles::ValidName(name), "Choose a valid prefab name.");
			ProjectFolder* folder = LibraryFiles::FindFolder(folderPath);
			Check(folder && !folder->ReadOnly(), "Choose a writable Library folder.");
			GameObject* object = Scripts::Find(scene.Authored(), root);
			Check(object && object->parent, "Select a non-root object.");
			nlohmann::ordered_json local = Scripts::Snapshot(object);
			local.at(0).erase("Prefab");
			nlohmann::ordered_json source = Prefabs::SourceFor(local);
			std::string path = folderPath + "/" + name + ".prefab";
			Verify("", source);
			Write(path, source, "");
			ProjectManager::FolderSystemUpdate(folder);
			ProjectItem* file = folder->GetFile(path);
			Check(file != nullptr, "Cannot index " + path);
			ResourceProperties* pool = ResourceProperties::Instance();
			std::unique_ptr<Resource> asset = std::unique_ptr<Resource>(pool->CreateResource(path, RESOURCE_TYPE::PREFAB));
			asset->SetName(name);
			asset->SetVersion("1");
			asset->Save();
			Check(fs::is_regular_file(FromUtf8(path + ".meta")), "Cannot save metadata for " + path);
			file->hasMeta = true;
			file->resUuid = asset->GetUUID();
			pool->resources.emplace(file->resUuid, asset.release());
			object->prefab = local.at(0).at("Prefab");
			object->prefab["Asset"] = file->resUuid;
		}

		void Transfer(const Json& from, Json& to, const PropertyPath& keys)
		{
			const nlohmann::ordered_json* src = &from;
			nlohmann::ordered_json* dst = &to;
			for (size_t i = 0; i + 1 < keys.size(); ++i)
			{
				src = &src->at(keys[i]);
				dst = &dst->at(keys[i]);
			}
			auto copy = [&](const std::string& key)
			{
				if (src->contains(key))
					(*dst)[key] = src->at(key);
				else
					dst->erase(key);
			};
			copy(keys.back());
			// Mesh and model IDs identify one asset together in both Apply and Revert.
			if (keys.back() == "Mesh Uuid")
				copy("Model Uuid");
		}

		void Apply(ModuleScene& scene, const std::string& root, const std::vector<PropertyPath>& selected = {})
		{
			GameObject* object = Scripts::Find(scene.Authored(), root);
			Check(object && !object->prefab.is_null(), "Missing instance.");
			std::string id = object->prefab.at("Asset").get<std::string>();
			Check(id != CurrentSession().edit.asset, "Save the current prefab with its toolbar.");
			std::string path = SourcePath(id);
			std::string previous = GameFiles::Read(Writable(path));
			Check(Prefabs::Resolve(id) == object->prefab.at("Base"), "The prefab changed on disk. Refresh the instance before applying.");
			nlohmann::ordered_json local = Scripts::Snapshot(object);
			if (!selected.empty())
			{
				nlohmann::ordered_json base = Prefabs::Properties(Prefabs::Baseline(local.at(0)));
				nlohmann::ordered_json properties = Prefabs::Properties(local);
				for (const std::vector<std::string>& keys : selected)
				{
					Transfer(properties, base, keys);
				}
				base.at(root)["Prefab"] = local.at(0).at("Prefab");
				local = Prefabs::Hierarchy(std::move(base), root);
			}
			nlohmann::ordered_json source = Prefabs::SourceFor(local);
			Verify(id, source);
			Write(path, source, previous);
			// Keep the instance IDs of newly applied children and components during refresh.
			object->prefab = local.at(0).at("Prefab");
			Refresh(scene);
		}

		void ApplySelected(GameObject& object, const std::string& path, std::vector<PropertyPath> selected)
		{
			if (selected.empty())
				return;
			CurrentSession().pending = [root = object.uuid, path, reviewed = Scripts::Snapshot(&object), selected = std::move(selected)](
										   ModuleScene& scene)
			{
				GameObject* instance = Scripts::Find(scene.Authored(), root);
				Check(instance && Scripts::Snapshot(instance) == reviewed && SourcePath(instance->prefab.at("Asset")) == path,
					"The instance or its source changed. Review the overrides again.");
				Apply(scene, root, selected);
			};
		}

		Json SourceRows(GameObject* object)
		{
			nlohmann::ordered_json rows = Scripts::Snapshot(object);
			rows.at(0).erase("Parent_UUID");
			for (nlohmann::ordered_json& row : rows)
			{
				for (nlohmann::ordered_json& c : row.at("Components"))
				{
					if (c.at("Type") == CAMERA)
						c["Main_camera"] = false;
				}
			}
			return rows;
		}

		Json EditingRows(ModuleScene& scene)
		{
			GameObject* root = scene.Authored();
			Check(root->children.size() == 1, "A prefab must contain exactly one root object. Parent extra objects under the prefab root.");
			return SourceRows(root->children.front());
		}

		void Save(ModuleScene& scene)
		{
			Session& session = CurrentSession();

			nlohmann::ordered_json source = EditingRows(scene);
			Check(source.at(0).at("UUID") == session.edit.saved.at(0).at("UUID"), "Keep the original prefab root.");
			Check(session.edit.path == SourcePath(session.edit.asset), "The prefab moved while editing.");
			Verify(session.edit.asset, source);
			Write(session.edit.path, source, session.edit.original);
			session.edit.original = GameFiles::Read(Writable(session.edit.path));
			session.edit.saved = source;
			session.edit.dirty = false;
		}

		void Back(ModuleScene& scene)
		{
			Session& session = CurrentSession();

			Prefabs::Refresh(session.edit.scene, false);
			Restore(scene, session.edit.scene, session.edit.selection);
			scene.editingPrefab = false;
			session.edit = {};
		}

		void Revert(ModuleScene& scene, const std::string& root, const std::vector<std::string>& keys)
		{
			nlohmann::ordered_json rows = Scripts::Snapshot(scene.Authored());
			nlohmann::ordered_json local = Prefabs::Subtree(rows, root);
			nlohmann::ordered_json source = Prefabs::Baseline(local.at(0));
			if (keys.empty())
			{
				source.at(0)["Prefab"] = local.at(0).at("Prefab");
				source.at(0)["Prefab"].erase("Warning");
			}
			else if (keys.size() == 1)
			{
				const std::string& changed = keys.front();
				auto contains = [&](const Json& branch)
				{
					return std::ranges::any_of(branch, [&](const Json& row)
					{
						return row.at("UUID") == changed;
					});
				};
				nlohmann::ordered_json props = Prefabs::Properties(local);
				if (contains(source))
				{
					nlohmann::ordered_json inherited = Prefabs::Properties(Prefabs::Subtree(source, changed));
					for (const NlohmannUtilities::Item<nlohmann::ordered_json>& idEntry : inherited.items())
					{
						const std::string& id = idEntry.key();
						nlohmann::ordered_json& row = idEntry.value();
						if (!props.contains(id))
							props[id] = row;
					}
				}
				else
				{
					nlohmann::ordered_json added = Prefabs::Subtree(local, changed);
					for (nlohmann::ordered_json& row : added)
					{
						props.erase(row.at("UUID").get<std::string>());
					}
				}
				source = Prefabs::Hierarchy(std::move(props), root);
			}
			else
			{
				Json overrides = Prefabs::Properties(local);
				Json base = Prefabs::Properties(source);
				Transfer(base, overrides, keys);
				source = Prefabs::Hierarchy(std::move(overrides), root);
			}
			Prefabs::Replace(rows, root, source);
			Restore(scene, rows, root);
		}

		struct Override
		{
			PropertyPath keys;
			std::string label;
			Json original, current;
		};

		void Differences(std::vector<Override>& changes, const Json& original, const Json& current, const std::string& label, PropertyPath keys)
		{
			if (original == current)
				return;
			if (original.is_object() && current.is_object() && keys.back() != "Prefab")
			{
				auto compare = [&](const std::string& name)
				{
					if (name == "Model Uuid")
						return;
					std::string field = name;
					std::vector<std::string> next = keys;
					next.push_back(name);
					nlohmann::ordered_json before = original.contains(name) ? original.at(name) : Json{};
					nlohmann::ordered_json after = current.contains(name) ? current.at(name) : Json{};
					if (name == "Mesh Uuid")
					{
						field = "Mesh and model";
						if (!before.is_null())
							before = Json::array({before, original.value("Model Uuid", "")});
						if (!after.is_null())
							after = Json::array({after, current.value("Model Uuid", "")});
					}
					const nlohmann::ordered_json& value = after.is_null() ? before : after;
					if (keys.back() == "Components" && value.contains("Type"))
					{
						field = ComponentTypeToString(value.at("Type").get<CO_TYPE>());
					}
					if (keys.back() == "Entries" && value.is_object())
						field = value.value("className", value.value("shape", name));
					if (value.is_object() && (name == "Components" || name == "Entries" || name == "fields"))
						field.clear();
					if (keys.size() >= 2 && keys[keys.size() - 2] == "fields" && name == "value")
						field.clear();
					if (name == "Light" && keys.back() == std::to_string(LIGHT))
						field.clear();
					Differences(changes, before, after, field.empty() ? label : label + " / " + field, std::move(next));
				};
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : original.items())
				{
					const std::string& name = nameEntry.key();
					compare(name);
				}
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : current.items())
				{
					const std::string& name = nameEntry.key();
					if (!original.contains(name))
						compare(name);
				}
				return;
			}
			changes.push_back({std::move(keys), label, original, current});
		}

		std::vector<Override> Changes(GameObject& object)
		{
			nlohmann::ordered_json local = Scripts::Snapshot(&object);
			nlohmann::ordered_json source = Prefabs::Properties(Prefabs::Baseline(local.at(0)));
			local.at(0).erase("Prefab");
			nlohmann::ordered_json rows = Prefabs::Properties(local);
			std::vector<Override> changes;
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& idEntry : rows.items())
			{
				const std::string& id = idEntry.key();
				nlohmann::ordered_json& row = idEntry.value();
				nlohmann::ordered_json before = source.contains(id) ? source.at(id) : Json{};
				Differences(changes, before, row, row.at("Name"), {id});
			}
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& idEntry : source.items())
			{
				const std::string& id = idEntry.key();
				nlohmann::ordered_json& row = idEntry.value();
				if (!rows.contains(id))
					Differences(changes, row, Json{}, row.at("Name"), {id});
			}
			return changes;
		}

		void Values(const Override& change)
		{
			const std::string before = change.original.is_null() ? "(absent)" : change.original.dump();
			const std::string after = change.current.is_null() ? "(removed)" : change.current.dump();
			const bool large = before.size() + after.size() > 160;
			if (large && !ImGui::TreeNode("Compare values"))
				return;
			ImGui::TextWrapped("Source    %s", before.c_str());
			ImGui::TextWrapped("Instance  %s", after.c_str());
			if (large)
				ImGui::TreePop();
		}

		void Overrides(GameObject& object, const std::string& path)
		{
			const std::vector<PrefabEditor::Override> changes = Changes(object);
			if (changes.empty())
			{
				ImGui::TextDisabled("No local overrides");
				return;
			}
			const std::string& root = object.uuid;
			ImGuiStorage* storage = ImGui::GetStateStorage();
			std::vector<std::pair<ImGuiID, const Override*>> selected;
			for (const PrefabEditor::Override& change : changes)
			{
				ImGui::PushID(Json(change.keys).dump().c_str());
				const ImGuiID id = ImGui::GetID("##Apply");
				bool include = storage->GetBool(id);
				const bool sceneCamera = change.keys.size() == 4 && change.keys[1] == "Components" && change.keys.back() == "Main_camera";
				ImGui::BeginDisabled(path.empty() || sceneCamera);
				if (ImGui::Checkbox("##Apply", &include))
					storage->SetBool(id, include);
				ImGui::EndDisabled();
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_ForTooltip))
				{
					ImGui::SetTooltip("%s", sceneCamera ? "The main camera is chosen per scene." : "Include in the selection to apply.");
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Revert"))
				{
					storage->SetBool(id, false);
					CurrentSession().pending = [root, keys = change.keys](ModuleScene& scene)
					{
						Revert(scene, root, keys);
					};
				}
				ImGui::SameLine();
				ImGui::PushTextWrapPos(0);
				const char* marker = change.original.is_null() ? "+ " : change.current.is_null() ? "- " : "* ";
				ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextLink), "%s%s", marker, change.label.c_str());
				ImGui::PopTextWrapPos();
				ImGui::Indent();
				Values(change);
				ImGui::Unindent();
				if (include && !sceneCamera)
					selected.emplace_back(id, &change);
				ImGui::PopID();
			}
			if (path.empty())
			{
				ImGui::TextWrapped("A writable source prefab is required to apply overrides.");
				return;
			}
			ImGui::BeginDisabled(selected.empty());
			if (ImGui::Button("Apply selected..."))
				ImGui::OpenPopup("Apply selected overrides");
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::TextDisabled("%zu of %zu", selected.size(), changes.size());
			ImGui::SetNextWindowSizeConstraints({0, 0}, {ImGui::GetFontSize() * 32, ImGui::GetMainViewport()->Size.y * .7f});
			if (ImGui::BeginPopup("Apply selected overrides"))
			{
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26);
				ImGui::Text("Apply %zu selected overrides to %s?", selected.size(), path.c_str());
				for (const std::pair<unsigned int, const PrefabEditor::Override*>& idEntry : selected)
				{
					const PrefabEditor::Override* const& change = idEntry.second;
					ImGui::BulletText("%s", change->label.c_str());
				}
				ImGui::TextUnformatted("Unchecked overrides will stay on this instance.");
				ImGui::PopTextWrapPos();
				if (!selected.empty() && ImGui::Button("Apply to source"))
				{
					std::vector<PropertyPath> paths;
					for (const std::pair<unsigned int, const PrefabEditor::Override*>& idEntry : selected)
					{
						const unsigned int& id = idEntry.first;
						const PrefabEditor::Override* const& change = idEntry.second;
						paths.push_back(change->keys);
						storage->SetBool(id, false);
					}
					ApplySelected(object, path, std::move(paths));
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button("Cancel"))
					ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
		}
	}

	void CreateAsset(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name)
	{
		Create(scene, root, folderPath, name);
	}

	void SaveAs(GameObject& object, ProjectFolder& folder)
	{
		CurrentSession().dialog = {object.uuid, folder.path, object.name, true};
	}

	std::string CurrentPath()
	{
		return CurrentSession().edit.path;
	}

	bool Unsaved(ModuleScene& scene)
	{
		Session& session = CurrentSession();
		if (!scene.editingPrefab || session.edit.path.empty())
			return false;
		try
		{
			return nlohmann::json(EditingRows(scene)) != nlohmann::json(session.edit.saved);
		}
		catch (const std::exception&)
		{
			return true;
		}
	}

	bool SaveForClose(ModuleScene& scene, std::string& message)
	{
		try
		{
			Save(scene);
			Back(scene);
			return true;
		}
		catch (const std::exception& e)
		{
			message = e.what();
			return false;
		}
	}

	void DiscardForClose(ModuleScene& scene)
	{
		if (scene.editingPrefab)
			Back(scene);
	}

	void Open(const std::string& id)
	{
		CurrentSession().pending = [id](ModuleScene& scene)
		{
			Session& session = CurrentSession();

			Check(!scene.Locked(), "Close the current prefab before opening another prefab.");
			std::string path = SourcePath(id);
			std::string original = GameFiles::Read(Writable(path));
			nlohmann::ordered_json source = Prefabs::Resolve(id);
			const std::string& root = id;
			nlohmann::ordered_json rows = Json::array({{{"UUID", root}, {"Name", "Prefab"}, {"Components", Json::array()}}});
			for (nlohmann::ordered_json& node : source)
			{
				rows.push_back(node);
			}
			rows.at(1)["Parent_UUID"] = root;
			Session::Isolation previous{id, path, GetSelection(), original, Scripts::Snapshot(scene.Authored()), source};
			Restore(scene, rows, source.at(0).at("UUID"));
			scene.editingPrefab = true;
			session.edit = std::move(previous);
			session.edit.undo.push_back(Scripts::Snapshot(scene.Authored()));
		};
	}

	void ApplyAsset(ModuleScene& scene, const std::string& root)
	{
		Apply(scene, root);
	}

	nlohmann::ordered_json ReadAsset(ModuleScene& scene, const std::string& id)
	{
		if (!scene.editingPrefab)
			return Prefabs::Resolve(id);
		Check(CurrentSession().edit.asset == id, "Finish editing the open prefab before switching assets.");
		return EditingRows(scene);
	}

	std::string SourceRevision(const std::string& id, const nlohmann::ordered_json& source)
	{
		const std::string mode = CurrentSession().edit.asset == id ? "open-" : "disk-";
		return mode + std::to_string(std::hash<std::string>{}(id + source.dump()));
	}

	void EditAsset(ModuleScene& scene, const std::string& id, const std::string& revision,
		const std::function<void(GameObject&)>& edit)
	{
		Check(!scene.Playing(), "Finish Play first.");
		const std::string path = SourcePath(id);
		const std::string original = scene.editingPrefab ? std::string{} : GameFiles::Read(Writable(path));
		const Json source = ReadAsset(scene, id);
		Check(SourceRevision(id, source) == revision, "Prefab changed. Inspect it again before editing.");
		Json updated;
		{
			// A parentless object serializes scene lighting. Match the prefab editor's temporary parent.
			GameObject container("Prefab", false);
			std::unique_ptr<GameObject> root = SceneFormat::Instantiate(source, false);
			container.AddChildren(root.get());
			GameObject* object = root.release();
			edit(*object);
			Check(container.children.size() == 1, "Keep all new objects under the prefab root.");
			updated = SourceRows(object);
		}
		Check(updated.at(0).at("UUID") == source.at(0).at("UUID"), "Keep the original prefab root.");
		Verify(id, updated);
		if (scene.editingPrefab)
		{
			Check(!CurrentSession().pending && !Inspector::ObjectPicker::Instance().Trying(), "Finish the pending prefab edit first.");
			Json rows = Json::array({scene.Authored()->Save()});
			updated.at(0)["Parent_UUID"] = scene.Authored()->uuid;
			for (const Json& row : updated)
				rows.push_back(row);
			Restore(scene, rows, GetSelection());
			return;
		}
		Write(path, updated, original);
		Refresh(scene);
	}

	std::unique_ptr<GameObject> Instantiate(ModuleScene& scene, const std::string& id, const std::string& parent)
	{
		nlohmann::ordered_json source = Prefabs::Resolve(id);
		if (scene.editingPrefab)
		{
			const Session& session = CurrentSession();
			Check(id != session.edit.asset, "A prefab cannot contain itself.");
			for (nlohmann::ordered_json& row : source)
			{
				if (row.contains("Prefab"))
				{
					Check(row.at("Prefab").at("Asset") != session.edit.asset, "Circular prefab dependency.");
				}
			}
		}
		nlohmann::ordered_json local = Prefabs::CreateInstance(id, source, parent);
		local.at(0).erase("Parent_UUID");
		return SceneFormat::Instantiate(local, false);
	}

	void Drop(const char* item, GameObject* parent, const std::string& folder, std::function<void(GameObject&)> place)
	{
		Resource* res = ResourceProperties::Instance()->Find<Resource>(item);
		if (!res || res->GetType() != RESOURCE_TYPE::PREFAB)
			return;
		CurrentSession().pending = [id = res->GetUUID(), owner = parent->uuid, folder, place = std::move(place)](ModuleScene& scene)
		{
			GameObject* parent = Scripts::Find(scene.Authored(), owner);
			Check(parent, "Missing prefab parent.");
			if (scene.editingPrefab && parent == scene.Authored() && parent->children.size() == 1)
			{
				parent = parent->children.front();
			}
			EditorHierarchy& hierarchy = EditorProperties::Instance()->hierarchy;
			Check(folder.empty() || EditorHierarchy::Folders(parent).contains(folder), "Missing destination folder.");
			Check(!hierarchy.Inherited(parent, folder, hierarchy.locked), "The destination is locked.");
			std::unique_ptr<GameObject> object = Instantiate(scene, id, parent->uuid);
			SceneProperties::Instance()->UnselectGO();
			object->selected = true;
			parent->AddChildren(object.release());
			EditorHierarchy::Assign(parent->children.back(), folder);
			if (place)
				place(*parent->children.back());
		};
	}

	std::vector<Inheritance> Sources(GameObject& object)
	{
		std::vector<Inheritance> result;
		for (GameObject* p = &object; p; p = p->parent)
		{
			if (p->prefab.is_null() || p->prefab.contains("Missing"))
				continue;
			try
			{
				nlohmann::ordered_json base = Prefabs::Properties(Prefabs::Baseline(p->Save()));
				if (!base.contains(object.uuid))
					continue;
				nlohmann::ordered_json local = Prefabs::Properties(Json::array({object.Save()}));
				result.push_back({p->uuid, SourcePath(p->prefab.at("Asset")), std::move(base), std::move(local)});
			}
			catch (const std::exception&)
			{
				// The prefab section reports broken links.
			}
		}
		return result;
	}

	bool Property(const std::vector<Inheritance>& sources, const std::vector<std::string>& keys, bool menu)
	{
		Session& session = CurrentSession();

		if (keys.empty())
			return false;
		bool changed = false;
		for (const PrefabEditor::Inheritance& level : sources)
		{
			const nlohmann::ordered_json* base = &level.source;
			const nlohmann::ordered_json* local = &level.local;
			for (size_t i = 0; i + 1 < keys.size(); ++i)
			{
				if (!base->contains(keys[i]) || !local->contains(keys[i]))
				{
					base = nullptr;
					break;
				}
				base = &base->at(keys[i]);
				local = &local->at(keys[i]);
			}
			if (!base)
				continue;
			const std::string& key = keys.back();
			if (base->contains(key) == local->contains(key) && (!base->contains(key) || base->at(key) == local->at(key)))
				continue;
			changed = true;
			if (!menu)
				continue;
			ImGui::PushID(level.root.c_str());
			ImGui::SeparatorText(level.path.c_str());
			std::string inherited = "Default";
			if (base->contains(key))
			{
				const nlohmann::ordered_json& field = base->at(key);
				inherited = field.contains("value") ? field.at("value").dump() : field.dump();
			}
			ImGui::TextWrapped("Inherited: %.180s", inherited.c_str());
			if (ImGui::MenuItem("Revert override"))
			{
				session.pending = [root = level.root, keys](ModuleScene& scene)
				{
					Revert(scene, root, keys);
				};
			}
			if (ImGui::MenuItem("Apply property to source"))
			{
				session.pending = [root = level.root, keys](ModuleScene& scene)
				{
					Apply(scene, root, {keys});
				};
			}
			ImGui::PopID();
		}
		return changed;
	}

	void Inspector(GameObject& object)
	{
		Session& session = CurrentSession();

		for (GameObject* p = &object; p; p = p->parent)
		{
			if (p->prefab.is_null())
				continue;
			ImGui::PushID(p->uuid.c_str());
			std::string root = p->uuid;
			try
			{
				std::string id = p->prefab.at("Asset").get<std::string>();
				Resource* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
				bool missing = !res || p->prefab.contains("Missing");
				ImGui::SeparatorText(p == &object ? "Prefab" : "Containing prefab");
				if (res)
					ImGui::TextWrapped("%s", res->GetAssetsFile().c_str());
				if (missing || p->prefab.contains("Warning"))
				{
					ImGui::TextColored(
						ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "%s", missing ? "Missing or invalid prefab" : "Prefab changed");
					ImGui::TextWrapped("%s", p->prefab.value(missing ? "Missing" : "Warning", id).c_str());
				}
				ImGui::BeginDisabled(missing);
				if (ImGui::Button("Apply"))
					ImGui::OpenPopup("Apply instance");
				bool confirm = false;
				if (ImGui::BeginPopup("Apply instance"))
				{
					ImGui::Text("Apply all overrides to %s?", res ? res->GetAssetsFile().c_str() : "");
					confirm = ImGui::Button("Apply to source");
					if (confirm)
						ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
				}
				if (confirm)
					session.pending = [root](ModuleScene& scene)
					{
						Apply(scene, root);
					};
				ImGui::SameLine();
				if (ImGui::Button("Revert"))
					session.pending = [root](ModuleScene& scene)
					{
						Revert(scene, root, {});
					};
				if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Apply   Revert   Open Prefab").x + 30)
				{
					ImGui::SameLine();
				}
				ImGui::BeginDisabled(ScriptUI::Scene().editingPrefab);
				if (ImGui::Button("Open Prefab"))
					Open(id);
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				if (ImGui::Button("Unpack"))
					p->prefab = nullptr;
				ImGui::SameLine();
				if (ImGui::Button("Refresh"))
					ScheduleRefresh();
				if (!p->prefab.is_null() && ImGui::TreeNode("Overrides"))
				{
					try
					{
						const bool writable =
							!missing && id != session.edit.asset && FileSystemProperties::Instance()->CanUserWrite(res->GetAssetsFile());
						Overrides(*p, writable ? res->GetAssetsFile() : "");
					}
					catch (const std::exception& e)
					{
						ImGui::TextWrapped("%s", e.what());
					}
					ImGui::TreePop();
				}
			}
			catch (const std::exception& e)
			{
				ImGui::TextWrapped("%s", e.what());
			}
			ImGui::PopID();
		}
	}

	void RequestSave()
	{
		Session& session = CurrentSession();

		if (!session.pending)
			session.pending = Save;
	}

	void Toolbar(float reserve)
	{
		Session& session = CurrentSession();

		if (!ScriptUI::Scene().editingPrefab)
			return;
		if (ImGui::Button("Back"))
			ImGui::OpenPopup("Return to scene");
		ImGui::SameLine();
		if (ImGui::Button("Save"))
			RequestSave();
		ImGui::SetItemTooltip("Save prefab (Ctrl+S)");
		ImGuiIO& io = ImGui::GetIO();
		// The empty search box of the object picker has no use for these keys.
		const Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
		const bool typing = picker.HasFocus() ? picker.IsSearching() : io.WantTextInput || ImGui::IsAnyItemActive();
		const bool keyboard = io.KeyCtrl && !typing && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		auto travel = [&](int direction, const char* label, ImGuiKey key, bool available)
		{
			ImGui::SameLine();
			ImGui::BeginDisabled(!available);
			const bool clicked = ImGui::Button(label);
			if (available && (clicked || (keyboard && ImGui::IsKeyPressed(key, false))))
			{
				Inspector::ObjectPicker::Instance().Finish([direction]
				{
					CurrentSession().pending = [direction](ModuleScene& scene)
					{
						Travel(scene, direction);
					};
				});
			}
			ImGui::EndDisabled();
		};
		travel(-1, "Undo", ImGuiKey_Z, session.edit.cursor > 0 || picker.Trying());
		travel(1, "Redo", ImGuiKey_Y, session.edit.cursor + 1 < session.edit.undo.size());
		ImGui::SameLine();
		const std::string title = "Scene > " + session.edit.path;
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x - reserve);
		const ImVec2 text = ImGui::CalcTextSize(title.c_str());
		if (text.x <= width)
			ImGui::TextUnformatted(title.c_str());
		else
		{
			ImGui::Dummy({width, text.y});
			ImGui::RenderTextEllipsis(
				ImGui::GetWindowDrawList(), pos, ImGui::GetItemRectMax(), pos.x + width, title.data(), title.data() + title.size(), &text);
			ImGui::SetItemTooltip("%s", title.c_str());
		}
		if (ImGui::BeginPopup("Return to scene"))
		{
			ImGui::TextUnformatted("Return to the scene?");
			if (ImGui::Button("Save and return"))
			{
				session.pending = [](ModuleScene& scene)
				{
					Save(scene);
					Back(scene);
				};
				ImGui::CloseCurrentPopup();
			}
			if (ImGui::Button("Discard unsaved edits"))
			{
				session.pending = Back;
				ImGui::CloseCurrentPopup();
			}
			if (ImGui::Button("Cancel"))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}

	void ScheduleRefresh()
	{
		CurrentSession().refreshNeeded = true;
	}

	bool Finish(ModuleScene& scene)
	{
		Session& session = CurrentSession();

		session.sceneReplaced = false;
		if (session.dialog.request)
		{
			ImGui::OpenPopup("Save as Prefab");
			session.dialog.request = false;
		}
		if (ImGui::BeginPopupModal("Save as Prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("Folder: %s", session.dialog.folder.c_str());
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::InputText("Name", &session.dialog.name);
			ImGui::BeginDisabled(!LibraryFiles::ValidName(session.dialog.name));
			if (ImGui::Button("Save"))
			{
				session.pending = [](ModuleScene& s)
				{
					Session& session = CurrentSession();
					Create(s, session.dialog.root, session.dialog.folder, session.dialog.name);
				};
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		try
		{
			bool changed = session.refreshNeeded;
			if (std::function<void(ModuleScene&)> operation = std::exchange(session.pending, {}))
			{
				changed = true;
				Check(!scene.Playing(), "Stop Play before editing prefabs.");
				operation(scene);
			}
			if (session.refreshNeeded && !scene.Playing())
			{
				session.refreshNeeded = false;
				Refresh(scene);
			}
			const bool trying = Inspector::ObjectPicker::Instance().Trying();
			if (scene.editingPrefab && ShouldRecord(changed) && !trying)
				RecordUndo(scene);
		}
		catch (const std::exception& e)
		{
			session.error = e.what();
			LOG(LOG_TYPE::ERRO, "Prefab: %s", session.error.c_str());
			ImGui::OpenPopup("Prefab error");
		}
		if (ImGui::BeginPopupModal("Prefab error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::PushTextWrapPos(450);
			ImGui::TextUnformatted(session.error.c_str());
			ImGui::PopTextWrapPos();
			if (ImGui::Button("OK"))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		return session.sceneReplaced;
	}
}
