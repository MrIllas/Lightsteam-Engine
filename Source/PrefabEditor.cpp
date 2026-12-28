#include "PrefabEditor.h"
#include "Prefabs.h"
#include "GameObject.h"
#include "ComponentTransform.h"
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
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace PrefabEditor
{
	namespace
	{
		using Json = Prefabs::Json;
		namespace fs = std::filesystem;
		using Projects::FromUtf8;

		struct Isolation
		{
			std::string asset, path, selection, original;
			Json scene, saved;
			std::vector<Json> undo;
			size_t cursor = 0;
			int lastInput = 0; // The frame of the last possible edit.
			double checked = 0;
		} edit;
		struct SaveDialog
		{
			std::string root, folder, name;
			bool request = false;
		} dialog;

		std::function<void(ModuleScene&)> pending;
		std::string error;
		bool refreshNeeded = false;
		bool sceneReplaced = false;

		void Check(bool valid, const std::string& message)
		{
			if (!valid) throw std::runtime_error(message);
		}

		std::string GetSelection()
		{
			auto* selected = SceneProperties::Instance()->GetSelectedGO();
			return selected ? selected->uuid : "";
		}

		fs::path Writable(const std::string& path)
		{
			const auto& fs = *FileSystemProperties::Instance();
			Check(fs.IsAssetPath(path) && fs.CanUserWrite(path) && path.ends_with(".prefab") && !Ember::VaultPath(path),
				"Choose a .prefab file in a writable project asset folder outside Ember's Vault.");
			fs::path file;
			for (auto& part : FromUtf8(path))
			{
				Check(LibraryFiles::ValidName(Projects::Utf8(part)), "Invalid prefab path.");
				file /= part;
				auto attrs = GetFileAttributesW(file.c_str());
				Check(attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_REPARSE_POINT), "Choose a folder without symbolic links.");
			}
			return file;
		}

		std::string SourcePath(const std::string& id)
		{
			auto* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			Check(res && res->GetType() == RESOURCE_TYPE::PREFAB, "Missing prefab " + id);
			return res->GetAssetsFile();
		}

		void Restore(ModuleScene& scene, const Json& rows, const std::string& selected)
		{
			auto data = Json{{"GameObjects", rows}}.dump();
			if (!scene.LoadSnapshot(scene.CurrentPath(), data)) throw std::runtime_error(scene.LastError());
			sceneReplaced = true;
			if (auto* object = Scripts::Find(scene.Authored(), selected)) object->selected = true;
		}

		// Comparing the whole prefab is slow, so an idle editor only does it twice a second.
		bool ShouldRecord(bool changed)
		{
			auto isEdit = [](const ImGuiInputEvent& event)
			{
				return event.Type == ImGuiInputEventType_Key || event.Type == ImGuiInputEventType_Text ||
					event.Type == ImGuiInputEventType_MouseButton || event.Type == ImGuiInputEventType_MouseWheel;
			};
			const auto& context = *ImGui::GetCurrentContext();
			if (changed || context.ActiveIdPreviousFrame || std::ranges::any_of(context.InputEventsTrail, isEdit))
			{
				edit.lastInput = context.FrameCount;
			}
			if (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0))
			{
				return false;
			}
			// Some edits are applied in the frame after the input.
			return context.FrameCount - edit.lastInput <= 2 || context.Time - edit.checked >= .5;
		}

		void RecordUndo(ModuleScene& scene)
		{
			edit.checked = ImGui::GetTime();
			auto current = Scripts::Snapshot(scene.Authored());
			if (edit.undo.empty() || current == edit.undo.at(edit.cursor))
			{
				return;
			}
			edit.undo.resize(edit.cursor + 1);
			if (edit.undo.size() >= 101) edit.undo.erase(edit.undo.begin());
			edit.cursor = edit.undo.size();
			edit.undo.push_back(std::move(current));
		}

		void Refresh(ModuleScene& scene)
		{
			auto rows = Scripts::Snapshot(scene.Authored());
			auto updated = rows;
			Prefabs::Refresh(updated, false);
			if (rows != updated) Restore(scene, updated, GetSelection());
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
			auto file = Writable(path);
			auto contents = Json{{"GameObjects", source}}.dump(4);
			if (expected.empty())
			{
				Check(!fs::exists(file) && !fs::exists(FromUtf8(path + ".meta")), "A file with that name already exists.");
				auto temp = file;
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
			if (auto history = ProjectHistory::current) history->Imported();
		}

		void Create(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name)
		{
			Check(LibraryFiles::ValidName(name), "Choose a valid prefab name.");
			auto* folder = LibraryFiles::FindFolder(folderPath);
			Check(folder && !folder->ReadOnly(), "Choose a writable Library folder.");
			auto object = Scripts::Find(scene.Authored(), root);
			Check(object && object->parent, "Select a non-root object.");
			auto local = Scripts::Snapshot(object);
			local.at(0).erase("Prefab");
			auto source = Prefabs::SourceFor(local);
			auto path = folderPath + "/" + name + ".prefab";
			Verify("", source);
			Write(path, source, "");
			ProjectManager::FolderSystemUpdate(folder);
			auto file = folder->GetFile(path);
			Check(file != nullptr, "Cannot index " + path);
			auto* pool = ResourceProperties::Instance();
			auto asset = std::unique_ptr<Resource>(pool->CreateResource(path, RESOURCE_TYPE::PREFAB));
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

		void Transfer(const Json& from, Json& to, const std::vector<std::string>& keys)
		{
			auto* src = &from;
			auto* dst = &to;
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
			if (keys.back() == "Mesh Uuid") copy("Model Uuid");
		}

		void Apply(ModuleScene& scene, const std::string& root, const std::vector<std::string>& keys = {})
		{
			auto object = Scripts::Find(scene.Authored(), root);
			Check(object && !object->prefab.is_null(), "Missing instance.");
			auto id = object->prefab.at("Asset").get<std::string>();
			Check(id != edit.asset, "Save the current prefab with its toolbar.");
			auto path = SourcePath(id);
			auto previous = GameFiles::Read(Writable(path));
			Check(Prefabs::Resolve(id) == object->prefab.at("Base"), "The prefab changed on disk. Refresh the instance before applying.");
			auto local = Scripts::Snapshot(object);
			if (!keys.empty())
			{
				auto base = Prefabs::Properties(Prefabs::Baseline(local.at(0)));
				auto properties = Prefabs::Properties(local);
				Transfer(properties, base, keys);
				base.at(root)["Prefab"] = local.at(0).at("Prefab");
				local = Prefabs::Hierarchy(std::move(base), root);
			}
			auto source = Prefabs::SourceFor(local);
			Verify(id, source);
			Write(path, source, previous);
			if (keys.empty()) object->prefab = local.at(0).at("Prefab");
			Refresh(scene);
		}

		Json EditingRows(ModuleScene& scene)
		{
			auto root = scene.Authored();
			Check(root->children.size() == 1, "A prefab must contain exactly one root object. Parent extra objects under the prefab root.");
			auto rows = Scripts::Snapshot(root->children.front());
			rows.at(0).erase("Parent_UUID");
			for (auto& row : rows)
			{
				for (auto& c : row.at("Components"))
				{
					if (c.at("Type") == CAMERA) c["Main_camera"] = false;
				}
			}
			return rows;
		}

		void Save(ModuleScene& scene)
		{
			auto source = EditingRows(scene);
			Check(source.at(0).at("UUID") == edit.saved.at(0).at("UUID"), "Keep the original prefab root.");
			Check(edit.path == SourcePath(edit.asset), "The prefab moved while editing.");
			Verify(edit.asset, source);
			Write(edit.path, source, edit.original);
			edit.original = GameFiles::Read(Writable(edit.path));
			edit.saved = source;
		}

		void Back(ModuleScene& scene)
		{
			Prefabs::Refresh(edit.scene, false);
			Restore(scene, edit.scene, edit.selection);
			scene.editingPrefab = false;
			edit = {};
		}

		void Revert(ModuleScene& scene, const std::string& root, const std::vector<std::string>& keys)
		{
			auto rows = Scripts::Snapshot(scene.Authored());
			auto local = Prefabs::Subtree(rows, root);
			auto source = Prefabs::Baseline(local.at(0));
			if (keys.empty())
			{
				source.at(0)["Prefab"] = local.at(0).at("Prefab");
				source.at(0)["Prefab"].erase("Warning");
			}
			else if (keys.size() == 1)
			{
				auto& changed = keys.front();
				auto contains = [&](const Json& branch)
				{
					return std::ranges::any_of(branch, [&](auto& row) { return row.at("UUID") == changed; });
				};
				auto props = Prefabs::Properties(local);
				if (contains(source))
				{
					auto inherited = Prefabs::Properties(Prefabs::Subtree(source, changed));
					for (auto& [id, row] : inherited.items())
					{
						if (!props.contains(id)) props[id] = row;
					}
				}
				else
				{
					auto added = Prefabs::Subtree(local, changed);
					for (auto& row : added)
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

		bool Differences(const std::string& root, const Json& original, const Json& current,
			const std::string& label, std::vector<std::string> keys)
		{
			if (original == current) return false;
			if (original.is_object() && current.is_object() && keys.back() != "Prefab")
			{
				bool changed = false;
				auto compare = [&](const std::string& name)
				{
					auto field = name;
					auto next = keys;
					next.push_back(name);
					auto before = original.contains(name) ? original.at(name) : Json{};
					auto after = current.contains(name) ? current.at(name) : Json{};
					const auto& value = after.is_null() ? before : after;
					if (keys.back() == "Components" && value.contains("Type"))
					{
						field = ComponentTypeToString(value.at("Type").get<CO_TYPE>());
					}
					if (keys.back() == "Entries" && value.is_object()) field = value.value("className", value.value("shape", name));
					if (value.is_object() && (name == "Components" || name == "Entries" || name == "fields")) field.clear();
					changed |= Differences(root, before, after, field.empty() ? label : label + " / " + field, std::move(next));
				};
				for (auto& [name, value] : original.items())
				{
					compare(name);
				}
				for (auto& [name, value] : current.items())
				{
					if (!original.contains(name)) compare(name);
				}
				return changed;
			}
			ImGui::PushID(Json(keys).dump().c_str());
			if (ImGui::SmallButton("Revert")) pending = [root, keys](ModuleScene& scene) { Revert(scene, root, keys); };
			ImGui::SameLine();
			auto change = original.is_null() ? "+ " : current.is_null() ? "- "
																		: "* ";
			ImGui::PushTextWrapPos(0);
			ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextLink), "%s%s", change, label.c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopID();
			return true;
		}

		void Overrides(GameObject& object)
		{
			auto local = Scripts::Snapshot(&object);
			auto source = Prefabs::Properties(Prefabs::Baseline(local.at(0)));
			local.at(0).erase("Prefab");
			auto rows = Prefabs::Properties(local);
			bool changed = false;
			for (auto& [id, row] : rows.items())
			{
				auto before = source.contains(id) ? source.at(id) : Json{};
				changed |= Differences(object.uuid, before, row, row.at("Name"), {id});
			}
			for (auto& [id, row] : source.items())
			{
				if (!rows.contains(id)) changed |= Differences(object.uuid, row, Json{}, row.at("Name"), {id});
			}
			if (!changed) ImGui::TextDisabled("No local overrides");
		}
	}

	void CreateAsset(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name)
	{
		Create(scene, root, folderPath, name);
	}

	void SaveAs(GameObject& object, ProjectFolder& folder)
	{
		dialog = {object.uuid, folder.path, object.name, true};
	}

	void Open(const std::string& id)
	{
		pending = [id](ModuleScene& scene)
		{
			Check(!scene.Locked(), "Close the current prefab before opening another prefab.");
			auto path = SourcePath(id);
			auto original = GameFiles::Read(Writable(path));
			auto source = Prefabs::Resolve(id);
			const auto& root = id;
			auto rows = Json::array({{{"UUID", root}, {"Name", "Prefab"}, {"Components", Json::array()}}});
			for (auto& node : source)
			{
				rows.push_back(node);
			}
			rows.at(1)["Parent_UUID"] = root;
			Isolation previous{id, path, GetSelection(), original, Scripts::Snapshot(scene.Authored()), source};
			Restore(scene, rows, source.at(0).at("UUID"));
			scene.editingPrefab = true;
			edit = std::move(previous);
			edit.undo.push_back(Scripts::Snapshot(scene.Authored()));
		};
	}

	void Drop(const char* item, GameObject* parent, const std::string& folder)
	{
		auto* res = ResourceProperties::Instance()->Find<Resource>(item);
		if (!res || res->GetType() != RESOURCE_TYPE::PREFAB) return;
		pending = [id = res->GetUUID(), owner = parent->uuid, folder](ModuleScene& scene)
		{
			auto parent = Scripts::Find(scene.Authored(), owner);
			Check(parent, "Missing prefab parent.");
			if (scene.editingPrefab && parent == scene.Authored() && parent->children.size() == 1)
			{
				parent = parent->children.front();
			}
			auto& hierarchy = EditorProperties::Instance()->hierarchy;
			Check(folder.empty() || EditorHierarchy::Folders(parent).contains(folder), "Missing destination folder.");
			Check(!hierarchy.Inherited(parent, folder, hierarchy.locked), "The destination is locked.");
			auto source = Prefabs::Resolve(id);
			if (scene.editingPrefab)
			{
				Check(id != edit.asset, "A prefab cannot contain itself.");
				for (auto& row : source)
				{
					if (row.contains("Prefab"))
					{
						Check(row.at("Prefab").at("Asset") != edit.asset, "Circular prefab dependency.");
					}
				}
			}
			auto local = Prefabs::CreateInstance(id, source, parent->uuid);
			local.at(0).erase("Parent_UUID");
			auto object = SceneFormat::Instantiate(local, false);
			SceneProperties::Instance()->UnselectGO();
			object->selected = true;
			parent->AddChildren(object.release());
			EditorHierarchy::Assign(parent->children.back(), folder);
		};
	}

	std::vector<Inheritance> Sources(GameObject& object)
	{
		std::vector<Inheritance> result;
		for (auto* p = &object; p; p = p->parent)
		{
			if (p->prefab.is_null() || p->prefab.contains("Missing")) continue;
			try
			{
				auto base = Prefabs::Properties(Prefabs::Baseline(p->Save()));
				if (!base.contains(object.uuid)) continue;
				auto local = Prefabs::Properties(Json::array({object.Save()}));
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
		if (keys.empty()) return false;
		bool changed = false;
		for (auto& level : sources)
		{
			auto* base = &level.source;
			auto* local = &level.local;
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
			if (!base) continue;
			auto& key = keys.back();
			if (base->contains(key) == local->contains(key) && (!base->contains(key) || base->at(key) == local->at(key))) continue;
			changed = true;
			if (!menu) continue;
			ImGui::PushID(level.root.c_str());
			ImGui::SeparatorText(level.path.c_str());
			std::string inherited = "Default";
			if (base->contains(key))
			{
				const auto& field = base->at(key);
				inherited = field.contains("value") ? field.at("value").dump() : field.dump();
			}
			ImGui::TextWrapped("Inherited: %.180s", inherited.c_str());
			if (ImGui::MenuItem("Revert override"))
			{
				pending = [root = level.root, keys](ModuleScene& scene) { Revert(scene, root, keys); };
			}
			if (ImGui::MenuItem("Apply property to source"))
			{
				pending = [root = level.root, keys](ModuleScene& scene) { Apply(scene, root, keys); };
			}
			ImGui::PopID();
		}
		return changed;
	}

	void Inspector(GameObject& object)
	{
		for (auto* p = &object; p; p = p->parent)
		{
			if (p->prefab.is_null()) continue;
			ImGui::PushID(p->uuid.c_str());
			auto root = p->uuid;
			try
			{
				auto id = p->prefab.at("Asset").get<std::string>();
				auto* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
				bool missing = !res || p->prefab.contains("Missing");
				ImGui::SeparatorText(p == &object ? "Prefab" : "Containing prefab");
				if (res) ImGui::TextWrapped("%s", res->GetAssetsFile().c_str());
				if (missing || p->prefab.contains("Warning"))
				{
					ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "%s",
						missing ? "Missing or invalid prefab" : "Prefab changed");
					ImGui::TextWrapped("%s", p->prefab.value(missing ? "Missing" : "Warning", id).c_str());
				}
				ImGui::BeginDisabled(missing);
				if (ImGui::Button("Apply")) ImGui::OpenPopup("Apply instance");
				bool confirm = false;
				if (ImGui::BeginPopup("Apply instance"))
				{
					ImGui::Text("Apply all overrides to %s?", res ? res->GetAssetsFile().c_str() : "");
					confirm = ImGui::Button("Apply to source");
					if (confirm) ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
				}
				if (confirm) pending = [root](ModuleScene& scene) { Apply(scene, root); };
				ImGui::SameLine();
				if (ImGui::Button("Revert")) pending = [root](ModuleScene& scene) { Revert(scene, root, {}); };
				if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Apply   Revert   Open Prefab").x + 30)
				{
					ImGui::SameLine();
				}
				ImGui::BeginDisabled(ScriptUI::Scene().editingPrefab);
				if (ImGui::Button("Open Prefab")) Open(id);
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				if (ImGui::Button("Unpack")) p->prefab = nullptr;
				ImGui::SameLine();
				if (ImGui::Button("Refresh")) ScheduleRefresh();
				if (!p->prefab.is_null() && ImGui::TreeNode("Overrides"))
				{
					try
					{
						Overrides(*p);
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
		if (!pending) pending = Save;
	}

	void Toolbar(float reserve)
	{
		if (!ScriptUI::Scene().editingPrefab) return;
		if (ImGui::Button("Back")) ImGui::OpenPopup("Return to scene");
		ImGui::SameLine();
		if (ImGui::Button("Save")) RequestSave();
		ImGui::SetItemTooltip("Save prefab (Ctrl+S)");
		auto& io = ImGui::GetIO();
		const bool keyboard = io.KeyCtrl && !io.WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		auto travel = [&](int direction, const char* label, ImGuiKey key, bool available)
		{
			ImGui::SameLine();
			ImGui::BeginDisabled(!available);
			const bool clicked = ImGui::Button(label);
			if (available && (clicked || (keyboard && ImGui::IsKeyPressed(key, false))))
			{
				pending = [direction](ModuleScene& scene)
				{
					auto next = edit.cursor + direction;
					Restore(scene, edit.undo.at(next), GetSelection());
					edit.cursor = next;
				};
			}
			ImGui::EndDisabled();
		};
		travel(-1, "Undo", ImGuiKey_Z, edit.cursor > 0);
		travel(1, "Redo", ImGuiKey_Y, edit.cursor + 1 < edit.undo.size());
		ImGui::SameLine();
		const auto title = "Scene > " + edit.path;
		const auto pos = ImGui::GetCursorScreenPos();
		const auto width = ImMax(1.f, ImGui::GetContentRegionAvail().x - reserve);
		const auto text = ImGui::CalcTextSize(title.c_str());
		if (text.x <= width) ImGui::TextUnformatted(title.c_str());
		else
		{
			ImGui::Dummy({width, text.y});
			ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, ImGui::GetItemRectMax(), pos.x + width,
				title.data(), title.data() + title.size(), &text);
			ImGui::SetItemTooltip("%s", title.c_str());
		}
		if (ImGui::BeginPopup("Return to scene"))
		{
			ImGui::TextUnformatted("Return to the scene?");
			if (ImGui::Button("Save and return"))
			{
				pending = [](ModuleScene& scene)
				{
					Save(scene);
					Back(scene);
				};
				ImGui::CloseCurrentPopup();
			}
			if (ImGui::Button("Discard unsaved edits"))
			{
				pending = Back;
				ImGui::CloseCurrentPopup();
			}
			if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}

	void ScheduleRefresh()
	{
		refreshNeeded = true;
	}

	static void TestUndo(ModuleScene& scene)
	{
		auto* previous = ImGui::GetCurrentContext();
		auto* context = ImGui::CreateContext();
		ImGui::SetCurrentContext(context);
		auto& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = {640, 480};
		io.DeltaTime = 1.f / 60;
		io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
		auto run = [&](int frames)
		{
			for (int i = 0; i < frames; ++i)
			{
				ImGui::NewFrame();
				Finish(scene);
				ImGui::EndFrame();
			}
		};
		auto* object = scene.Authored()->children.front();
		run(5);
		const size_t start = edit.undo.size();
		object->name = "Typed";
		io.AddKeyEvent(ImGuiKey_A, true);
		run(1);
		Check(edit.undo.size() == start + 1, "Prefab undo missed an edit made with input");
		io.AddKeyEvent(ImGuiKey_A, false);
		run(5);
		object->name = "Silent";
		run(31);
		Check(edit.undo.size() == start + 2, "Prefab undo missed an edit made without input");

		for (int i = 0; i < 500; ++i)
		{
			object->AddChildren(new GameObject("Part"));
		}
		run(31);
		using Clock = std::chrono::steady_clock;
		using Milliseconds = std::chrono::duration<double, std::milli>;
		auto begin = Clock::now();
		RecordUndo(scene);
		const double full = Milliseconds(Clock::now() - begin).count();
		begin = Clock::now();
		run(120);
		const double idle = Milliseconds(Clock::now() - begin).count() / 120;
		ImGui::SetCurrentContext(previous);
		ImGui::DestroyContext(context);
		printf("Prefab undo with 500 objects: %.3f ms per check, %.3f ms per idle frame\n", full, idle);
		Check(idle < full / 4, "Prefab undo compares the whole prefab in idle frames");
		puts("PASS prefab undo records edits without checking every idle frame");
	}

	void Test(ModuleScene& scene)
	{
		auto label = "LinkTest-" + LS_UUID::Generate();
		auto* sample = new GameObject(label);
		scene.Authored()->AddChildren(sample);
		sample->AddChildren(new GameObject("Child"));
		auto original = sample->uuid;
		Create(scene, original, "Assets", label);
		auto id = sample->prefab.at("Asset").get<std::string>();
		auto loaded = Prefabs::Load(id);
		Check(loaded.size() == 2 && !loaded.at(0).contains("Prefab"), "Unexpected prefab runtime data");
		auto folder = EditorHierarchy::AddFolder(scene.Authored(), {}, "Instances");
		Drop(id.c_str(), scene.Authored(), folder);
		std::exchange(pending, {})(scene);
		auto other = GetSelection();
		Check(!other.empty() && other != original, "Prefab placement failed");
		Check(EditorHierarchy::Folder(Scripts::Find(scene.Authored(), other)) == folder, "Prefab missed folder");
		sample->children.front()->name = "Edited";
		Apply(scene, original);
		auto second = Scripts::Find(scene.Authored(), other);
		Check(second && second->children.front()->name == "Edited", "Apply did not update second instance");
		second->name = "Override";
		second->GetComponent<ComponentTransform>(TRANSFORM)->position.x = 3;
		std::vector<std::string> path{other, "Components", std::to_string(TRANSFORM), "Position"};
		Check(Property(Sources(*second), path, false), "Missing prefab property indicator");
		Apply(scene, other, path);
		second = Scripts::Find(scene.Authored(), other);
		auto* updated = Scripts::Find(scene.Authored(), original);
		Check(updated->name == label && updated->GetComponent<ComponentTransform>(TRANSFORM)->position.x == 3 &&
			second->name == "Override" && !Property(Sources(*second), path, false), "Property apply included another override");
		Revert(scene, other, {other, "Name"});
		Check(Scripts::Find(scene.Authored(), other)->name == label, "Individual override revert failed");
		auto* moved = Scripts::Find(scene.Authored(), other)->children.front();
		auto movedId = moved->uuid;
		moved->SetParent(scene.Authored());
		Revert(scene, other, {});
		Check(EditorHierarchy::Folder(Scripts::Find(scene.Authored(), other)) == folder, "Prefab revert lost its folder");
		Check(Scripts::Find(scene.Authored(), other)->children.front()->uuid != movedId &&
				Scripts::Find(scene.Authored(), movedId)->parent == scene.Authored(),
			"Revert reclaimed a detached child");
		Open(id);
		std::exchange(pending, {})(scene);
		Check(scene.editingPrefab && scene.Authored()->children.size() == 1, "Prefab mode did not isolate the hierarchy");
		TestUndo(scene);
		Restore(scene, edit.undo.front(), {});
		scene.Authored()->children.front()->name = "From asset";
		Save(scene);
		Back(scene);
		Check(!scene.editingPrefab && Scripts::Find(scene.Authored(), other)->name == "From asset" &&
				Scripts::Find(scene.Authored(), original)->name == "From asset",
			"Returning from prefab mode lost an instance");
		scene.NewScene();
		puts("PASS prefab creation, placement, apply, revert and isolated editing");
	}

	bool Finish(ModuleScene& scene)
	{
		sceneReplaced = false;
		if (dialog.request)
		{
			ImGui::OpenPopup("Save as Prefab");
			dialog.request = false;
		}
		if (ImGui::BeginPopupModal("Save as Prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("Folder: %s", dialog.folder.c_str());
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			ImGui::InputText("Name", &dialog.name);
			ImGui::BeginDisabled(!LibraryFiles::ValidName(dialog.name));
			if (ImGui::Button("Save"))
			{
				pending = [](ModuleScene& s) { Create(s, dialog.root, dialog.folder, dialog.name); };
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		try
		{
			bool changed = refreshNeeded;
			if (auto operation = std::exchange(pending, {}))
			{
				changed = true;
				Check(!scene.Playing(), "Stop Play before editing prefabs.");
				operation(scene);
			}
			if (refreshNeeded && !scene.Playing())
			{
				refreshNeeded = false;
				Refresh(scene);
			}
			if (scene.editingPrefab && ShouldRecord(changed)) RecordUndo(scene);
		}
		catch (const std::exception& e)
		{
			error = e.what();
			LOG(LOG_TYPE::ERRO, "Prefab: %s", error.c_str());
			ImGui::OpenPopup("Prefab error");
		}
		if (ImGui::BeginPopupModal("Prefab error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::PushTextWrapPos(450);
			ImGui::TextUnformatted(error.c_str());
			ImGui::PopTextWrapPos();
			if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		return sceneReplaced;
	}
}
