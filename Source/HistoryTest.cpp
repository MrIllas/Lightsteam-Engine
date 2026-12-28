#include "Application.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentMeshRenderer.h"
#include "Material.h"
#include "ResourceMaterial.h"
#include "ModuleResources.h"
#include "Authoring.h"
#include "EmberChat.h"
#include "ProjectHistory.h"
#include "ProjectCreation.h"
#include "ProjectFolder.h"
#include "ModuleFileSystem.h"
#include "LibraryFiles.h"
#include "WindowLibrary.h"
#include "WindowProjectSettings.h"
#include "GameBuilder.h"
#include "ModuleEditor.h"
#include "ComponentTransform.h"
#include "SceneFormat.h"
#include "Prefabs.h"
#include "PrefabEditor.h"
#include "ProjectManager.h"
#include "ImGui/imgui_internal.h"
#include <fstream>

void HistoryTest(Application& app)
{
	namespace fs = std::filesystem;
	auto& h = *ProjectHistory::current;
	auto check = [&](bool ok, const std::string& reason)
	{
		if (!ok || !h.error.empty()) throw std::runtime_error(reason + " " + h.error);
	};
	check(h.started, "History did not initialize");
	const std::string mainScene = "Assets/Scenes/Main.sc";
	const std::string movedScene = "Assets/Level.sc";
	check(app.scene->CurrentPath() == mainScene && !h.Dirty(), "Initial scene was not saved");
	{
		auto& tree = EditorProperties::Instance()->hierarchy;
		auto* parent = app.scene->Authored();
		auto original = Scripts::Snapshot(parent);
		auto* oak = new GameObject("Oak_01");
		auto* grove = new GameObject("Grove");
		parent->AddChildren(oak);
		parent->AddChildren(grove);
		auto groveId = grove->uuid;
		check(EditorHierarchy::UniqueName(parent, oak->name) == "Oak_02" &&
			EditorHierarchy::UniqueName(parent, grove->name) == "Grove (1)", "Duplicate names");
		auto* transform = grove->GetComponent<ComponentTransform>(TRANSFORM);
		transform->position = float3(7, 1, -3);
		transform->rotation = float3(15, 30, 0);
		transform->localScale = float3(2, 2, 2);
		auto* leaf = oak->GetComponent<ComponentTransform>(TRANSFORM);
		leaf->position = float3(3, 5, 2);
		const auto world = leaf->GetWorldMatrix();
		check(EditorHierarchy::Move({oak}, grove, {}, nullptr) && world.Equals(leaf->GetWorldMatrix()), "World-space reparent");
		check(!EditorHierarchy::Move({grove}, oak, {}, nullptr), "Allowed a parent cycle");
		constexpr int custom = 0x167F68;
		tree.savedColors.push_back(custom);
		tree.SaveColors();
		tree.Sync(grove);
		tree.Sync(parent);
		check(tree.savedColors == std::vector<int>{custom}, "Saved project colors did not reload");
		auto group = EditorHierarchy::AddFolder(grove, {}, "Environment");
		auto nested = EditorHierarchy::AddFolder(grove, group, "Trees");
		EditorHierarchy::Assign(oak, nested);
		check(oak->parent == grove && world.Equals(leaf->GetWorldMatrix()), "Folder changed the transform");
		for (size_t i = 2; i < std::size(EditorHierarchy::palette) + 1; ++i)
		{
			EditorHierarchy::AddFolder(grove, {}, "Palette " + std::to_string(i));
		}
		std::set<int> colors;
		for (auto& folder : EditorHierarchy::Folders(grove))
		{
			colors.insert(folder.at("color").get<int>());
		}
		check(colors.size() == std::size(EditorHierarchy::palette) + 1 && colors.contains(custom), "Repeated an available folder color");
		auto overflow = EditorHierarchy::AddFolder(grove, {}, "Reuse");
		check(colors.contains(EditorHierarchy::Folders(grove).at(overflow).at("color").get<int>()), "Unexpected fallback color");
		tree.savedColors.clear();
		tree.SaveColors();
		auto key = EditorHierarchy::Key(grove, group);
		tree.locked.insert(key);
		tree.hidden.insert(key);
		check(tree.Protected(grove) && tree.Locked(oak) && tree.Hidden(oak) && !tree.Hidden(grove) &&
			!EditorHierarchy::Move({oak}, parent, {}, nullptr), "Folder flags did not propagate");
		tree.locked.erase(key);
		tree.hidden.erase(key);
		grove->selected = oak->selected = true;
		check(EditorHierarchy::Selection(true).size() == 1 && EditorHierarchy::Selection().size() == 2, "Nested selection");
		SceneProperties::Instance()->UnselectGO();
		auto rows = Scripts::Snapshot(grove);
		rows[0].erase("Parent_UUID");
		auto instance = SceneFormat::Instantiate(rows, true);
		check(instance->uuid != groveId && EditorHierarchy::Folder(instance->children.front()) == nested, "Instance folder identity");
		Prefabs::StripLinks(rows);
		check(!rows[0].contains("Editor") && !rows[1].contains("Editor"), "Export included editor folders");
		h.Capture(true);
		auto grouped = Scripts::Snapshot(parent);
		EditorHierarchy::Dissolve(grove, nested);
		check(EditorHierarchy::Folder(oak) == group, "Dissolve lost contents");
		check(EditorHierarchy::Move({grove}, parent, {}, parent->children.front()), "Reorder failed");
		h.Capture(true);
		auto reordered = Scripts::Snapshot(parent);
		h.Request(0, false);
		check(Scripts::Snapshot(app.scene->Authored()) == grouped, "Folder and sibling order undo");
		h.Request(0, true);
		check(Scripts::Snapshot(app.scene->Authored()) == reordered, "Folder and sibling order redo");
		h.Request(0, false);
		h.Request(0, false);
		check(Scripts::Snapshot(app.scene->Authored()) == original && !h.Dirty(), "Hierarchy cleanup");
		puts("PASS hierarchy folders, palette, multi-selection, locks, world pose, order, export and history");
	}
	{
		Camera view;
		view.Move(float3(-4, 3, 10));
		view.LookAt(float3(7, 1, -3));
		auto* rig = new GameObject("Camera rig", false);
		auto* node = new GameObject("Child camera");
		app.scene->Authored()->AddChildren(rig);
		rig->AddChildren(node);
		auto* transform = node->GetComponent<ComponentTransform>(TRANSFORM);
		auto* camera = static_cast<ComponentCamera*>(node->CreateComponent(CAMERA));
		const float3 scale(2, 1, 3);
		transform->localScale = scale;
		auto matchesView = [&]
		{
			camera->SyncTransform();
			const auto& actual = camera->camera.frustum;
			return actual.pos.Equals(view.frustum.pos) && actual.front.Equals(view.frustum.front) &&
				actual.up.Equals(view.frustum.up) && transform->localScale.Equals(scale);
		};
		check(ModuleCamera3D::AlignToView(*transform, view.frustum) && matchesView(), "G failed without a parent transform");
		auto* parent = static_cast<ComponentTransform*>(rig->CreateComponent(TRANSFORM));
		parent->position = float3(10, -5, 6);
		parent->rotation = float3(15, 60, -20);
		parent->localScale = float3(2, 0, 3);
		auto previous = transform->Save();
		check(!ModuleCamera3D::AlignToView(*transform, view.frustum) && transform->Save() == previous, "G changed a child under zero scale");
		parent->localScale.y = -.5f;
		h.Capture(true);
		auto before = Scripts::Snapshot(app.scene->Authored());
		check(ModuleCamera3D::AlignToView(*transform, view.frustum) && matchesView(), "G missed the Scene view under a transformed parent");
		h.Capture(true);
		h.Request(0, false);
		check(Scripts::Snapshot(app.scene->Authored()) == before, "G did not undo as one edit");
		h.Request(0, false);
		check(!h.Dirty(), "Camera alignment cleanup");
		puts("PASS Scene camera alignment, scaled parent, preserved local scale and undo");
	}
	auto* root = FileSystemProperties::Instance()->rootFolder;
	{
		const std::string path = "Evolve Ember/History Probe.txt";
		auto* practice = FileSystemProperties::Instance()->RootOf(path);
		check(practice != nullptr, "Missing practice root");
		h.library.NavigateTo(*practice);
		GameFiles::Write(path, "probe");
		h.Refresh();
		check(practice->GetFile(path) && !practice->GetFile(path)->resUuid.empty(), "Module asset did not load");
		check(h.library.currentFolder == practice, "Refresh changed the active Library root");
		fs::remove(path);
		fs::remove(path + ".meta");
		h.Refresh();
		check(!practice->GetFile(path) && h.library.currentFolder == practice, "Removed module asset stayed in the Library");
		h.library.NavigateTo(*root);
		puts("PASS history refresh and selection in module roots");
	}
	auto folder = std::ranges::find(root->children, "Assets/Scenes", &ProjectFolder::path);
	check(folder != root->children.end(), "Missing scene folder");
	auto* item = (*folder)->GetFile(mainScene);
	check(item && !item->resUuid.empty(), "Missing scene in Library");
	auto sceneId = item->resUuid;
	WindowLibrary::Entry entry{WindowLibrary::GetFileType(*item), **folder, item};
	check(entry.options.canOpen, "Scene does not support Library open");
	auto* marker = new GameObject("Unsaved");
	app.scene->Authored()->AddChildren(marker);
	auto markerId = marker->uuid;
	h.Capture(true);
	h.library.OpenEntry(entry);
	check(h.Switching() && h.Dirty() && Scripts::Find(app.scene->Authored(), markerId), "Library bypassed the unsaved scene prompt");
	h.sceneRequest = ProjectHistory::SceneRequest::None;
	auto error = h.library.ApplyMoves({{*folder, mainScene, root, "Level.sc"}});
	check(error.empty() && app.scene->CurrentPath() == movedScene && h.scene == movedScene && h.Dirty(), "Move open scene " + error);
	check(root->GetFile(movedScene)->resUuid == sceneId && GameBuilder::LoadSettings().game.scenes.at(0) == movedScene &&
			GameFiles::Read(Projects::lastSceneFile) == movedScene, "Moved scene references");
	h.Request(0, false);
	check(h.scene == mainScene && app.scene->CurrentPath() == mainScene && GameBuilder::LoadSettings().game.scenes.at(0) == mainScene &&
			Scripts::Find(app.scene->Authored(), markerId), "Undo scene move");
	h.Request(0, true);
	check(h.scene == movedScene && fs::exists(movedScene), "Redo scene move");
	h.Request(0, false);
	h.Request(0, false);
	check(!Scripts::Find(app.scene->Authored(), markerId) && !h.Dirty(), "Lost scene history after move");
	h.Switch("");
	check(app.scene->CurrentPath().empty(), "New Scene was saved automatically");
	auto* restored = (*folder)->GetFile(mainScene);
	check(restored != nullptr, "Library lost restored scene");
	h.library.OpenEntry({WindowLibrary::GetFileType(*restored), **folder, restored});
	check(h.scene == mainScene, "Reopen initial scene from Library");
	puts("PASS saved initial scene, Library move, undo and redo with unsaved edits");

	auto* player = new GameObject("Player");
	app.scene->Authored()->AddChildren(player);
	auto id = player->uuid;
	auto find = [&] { return Scripts::Find(app.scene->Authored(), id); };
	h.Capture(true);
	h.Request(0, false);
	check(!find(), "Manual undo");
	h.Request(0, true);
	check(find() && find()->name == "Player", "Manual redo");
	Ember::Conversation chat;
	chat.id = 77;
	chat.title = "Test";
	chat.turns.emplace_back();
	Ember::Step step{"rename_node"};
	h.Task(chat, step, true);
	find()->name = "Hero";
	h.Task(chat, step, false);
	h.Task(chat, step, true);
	find()->name = "Actor";
	h.Task(chat, step, false);
	check(h.state.at("stacks").at("77").size() == 1, "Task split");
	find()->active = false;
	h.Capture(true);
	h.Request(77, false);
	check(find()->name == "Player" && !find()->active, "Interleaved edit lost");
	h.Request(0, false);
	check(find()->name == "Player" && find()->active, "Manual history crossed into Ember");
	h.Request(77, true);
	check(find()->name == "Actor", "Task redo");
	find()->name = "Conflict";
	h.Capture(true);
	h.Request(77, false);
	if (h.error.empty() || find()->name != "Conflict") throw std::runtime_error("Conflict lost user work");
	h.error.clear();
	h.Request(0, false);
	h.Request(77, false);
	check(find()->name == "Player", "Conflict resolution");
	h.Forget(77);
	check(!h.Next(77, true) && !h.activity.empty(), "Chat removal");
	puts("PASS manual and Ember isolation, task grouping, conflicts and chat deletion");

	auto& project = Authoring::GetProject();
	const std::string file = "Assets/HistoryFixture.cs";
	auto create = project.Create(file);
	check(create.ok, create.Message());
	auto uuid = project.Buffers().at(file).id;
	auto* scripts = static_cast<ComponentScript*>(find()->CreateComponent(SCRIPT));
	scripts->entries.push_back({"fixture", uuid, "HistoryFixture", false, {{"speed", {{"value", 3}}}}});
	h.Capture(true);
	check(app.scene->SaveScene("Assets/Scenes/History.sc"), "Scene save");
	check(h.Review(file).contains("Player / Script"), "Reference scan");
	auto before = Scripts::Snapshot(app.scene->Authored());
	h.Delete(file);
	check(!fs::exists(file) && !fs::exists(file + ".meta") && h.state.at("pending").size() == 1, "Staging");
	check(before == Scripts::Snapshot(app.scene->Authored()), "Removed serialized data");
	h.Request(0, false);
	check(fs::exists(file) && project.Buffers().at(file).id == uuid && h.state.at("pending").empty(), "Restore identity");
	h.Request(0, true);
	check(!fs::exists(file), "Redo deletion");
	auto trash = h.state.at("pending").begin().key();
	h.Restore(trash);
	check(project.Buffers().at(file).id == uuid, "Explicit restore");
	h.Request(0, false);
	check(!fs::exists(file), "Undo restore");
	h.Purge(trash);
	check(h.state.at("pending").empty() && !fs::exists(fs::path(".lightsteam/Trash") / trash), "Purge");
	puts("PASS pending deletions, script IDs, serialized overrides, restore and purge");

	const std::string surface = "Assets/TestSurface.material";
	GameFiles::Write(surface, "");
	h.Refresh();
	auto materialId = ProjectHistory::Json::parse(GameFiles::Read(surface + ".meta")).at("UUID").get<std::string>();
	auto* material = ResourceProperties::Instance()->Find<ResourceMaterial>(materialId.c_str());
	check(material != nullptr, "Missing material resource");
	auto slot = [&] { return find()->GetComponent<ComponentMeshRenderer>(MESH_RENDERER); };
	static_cast<ComponentMeshRenderer*>(find()->CreateComponent(MESH_RENDERER))->AssignMaterial(materialId);
	h.Capture(true);
	h.Delete(surface);
	check(!slot()->GetSharedMaterial() && slot()->MaterialId() == materialId, "Missing material identity");
	h.Request(0, false);
	check(slot()->GetSharedMaterial() && slot()->GetSharedMaterial()->uuid == materialId, "Material restoration");
	puts("PASS live material reference preservation and restoration");
	auto edit = [&](auto change)
	{
		auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(materialId.c_str());
		change(*asset->Get());
		asset->Store();
		h.Capture(true);
	};
	auto loaded = slot()->GetSharedMaterial();
	edit([](Material& values) { values.Set("smoothness", 0.25f); });
	edit([](Material& values) { values.SetShader("missing-history-shader"); });
	h.Request(0, false);
	check(loaded == slot()->GetSharedMaterial() && loaded->ShaderId() == Shader::lit && loaded->Values().contains("smoothness"),
		"Undo did not restore the shader");
	h.Request(0, false);
	check(!loaded->Values().contains("smoothness") && !GameFiles::Read(surface).contains("smoothness"), "Undo did not restore the value");
	h.Request(0, true);
	h.Request(0, true);
	check(loaded->ShaderId() == "missing-history-shader" && loaded->Values().contains("smoothness"), "Redo lost material values");
	edit([](Material& values) { values.SetShader(Shader::lit); });
	puts("PASS material edits save, undo and redo without replacing the material");

	const std::string generated = "Assets/Task.cs";
	chat.turns.emplace_back();
	auto task = [&](const std::string& action, auto mutation)
	{
		Ember::Step op{action, {{"path", generated}}};
		h.Task(chat, op, true);
		mutation();
		h.Task(chat, op, false);
	};
	task("create_script", [&] { check(project.Create(generated).ok, "Task creation"); });
	task("edit_code", [&] { check(project.Edit(generated, project.Buffers().at(generated).revision, "// task").ok, "Task edit"); });
	task("save_code", [&] { check(project.Save(generated, project.Buffers().at(generated).revision, false).ok, "Task save"); });
	h.Request(77, false);
	check(!fs::exists(generated) && !project.Buffers().contains(generated), "Task undo left a document");
	h.Request(77, true);
	check(GameFiles::Read(generated) == "// task" && !project.Buffers().at(generated).Dirty(), "Task replay");
	chat.turns.emplace_back();
	puts("PASS combined script creation, buffer edit and save in one task");

	const std::string doc = "Assets/History.txt";
	GameFiles::Write(doc, "initial");
	h.Refresh();
	auto side = GameFiles::Read(doc + ".meta");
	h.Task(chat, {"delete_asset", {{"path", doc}, {"reason", "Remove temporary test data"}}}, true);
	h.Delete(doc);
	h.Task(chat, step, false);
	check(h.activity.back().at("actor") == "Ember" && !fs::exists(doc), "Ember deletion attribution");
	h.Request(77, false);
	check(GameFiles::Read(doc) == "initial" && GameFiles::Read(doc + ".meta") == side, "Ember undo deletion");
	h.Request(77, true);
	check(!fs::exists(doc), "Ember redo deletion");
	h.Forget(77);
	auto pending = h.state.at("pending").begin().key();
	h.state["pending"].erase(pending);
	h.Save();
	h.activity.clear();
	h.disk.clear();
	h.state = nullptr;
	h.started = false;
	h.Load();
	check(h.state.at("pending").contains(pending), "Interrupted deletion missing from review");
	if (!h.recovery.is_null()) h.Recover();
	check(fs::exists(fs::path(".lightsteam/Trash") / pending / "files" / "History.txt"), "Lost pending file on chat deletion");
	h.Restore(pending);
	check(fs::is_empty(".lightsteam/Trash"), "Stale staged copy");
	GameFiles::Replace(doc, "edited");
	h.Capture(true);
	h.Request(0, false);
	check(GameFiles::Read(doc) == "initial", "File undo");
	h.Request(0, true);
	check(GameFiles::Read(doc) == "edited", "File redo");
	auto renamed = "Assets/Renamed.txt";
	fs::rename(doc, renamed);
	fs::rename(doc + ".meta", "Assets/Renamed.txt.meta");
	h.Capture(true);
	h.Request(0, false);
	check(fs::exists(doc) && !fs::exists(renamed), "Rename undo");
	puts("PASS Ember deletion attribution, chat deletion, text save and rename");

	auto child = new GameObject("Child");
	find()->AddChildren(child);
	auto childId = child->uuid;
	child->AddChildren(new GameObject("Grandchild"));
	h.Capture(true);
	h.Request(0, false);
	check(!Scripts::Find(app.scene->Authored(), childId), "Subtree undo");
	h.Request(0, true);
	check(Scripts::Find(app.scene->Authored(), childId)->children.size() == 1, "Subtree redo");
	auto original = h.scene;
	check(app.scene->SaveScene(original), "Save original scene");
	h.Switch("Assets/Scenes/Main.sc");
	h.Request(0, false);
	check(bool(h.pending), "Cross-scene review missing");
	h.confirm.clear();
	std::exchange(h.pending, {})();
	check(h.scene == original && !Scripts::Find(app.scene->Authored(), childId), "Cross-scene undo");
	puts("PASS subtree and cross-scene undo");

	{
		const std::string pack = "Assets/Pack", level = pack + "/Level.sc", note = pack + "/Deep/Note.txt", script = pack + "/Deep/PackCode.cs";
		const std::string loose = "Assets/Loose.txt";
		const std::vector<std::string> both{pack, loose};
		fs::create_directories(pack + "/Empty");
		fs::create_directories(pack + "/Deep");
		GameFiles::Write(note, "saved");
		GameFiles::Write(loose, "loose");
		GameFiles::Write(level, GameFiles::Read(h.scene));
		h.Refresh();
		check(app.scene->SaveScene(h.scene), "Save before opening the folder scene");
		h.Switch(level);
		check(h.scene == level, "Open scene inside the folder");
		check(project.Create(script).ok, "Create script inside the folder");
		h.Capture(true);
		const auto noteMeta = GameFiles::Read(note + ".meta");
		const auto scriptId = project.Buffers().at(script).id;
		const auto pendingCount = h.state.at("pending").size();
		auto open = [&](const std::string& path)
		{
			auto* current = root;
			while (current->path != path)
			{
				auto next = std::ranges::find_if(current->children, [&](auto* sub) { return LibraryFiles::Contains(sub->path, path); });
				check(next != current->children.end(), "Missing folder " + path);
				current = *next;
				if (!current->scanned) ProjectManager::FolderSystemUpdate(current);
			}
			h.library.NavigateTo(*current);
		};
		auto refuses = [&](const std::vector<std::string>& paths)
		{
			try
			{
				h.Delete(paths);
			}
			catch (const std::exception&)
			{
				return true;
			}
			return false;
		};

		// One locked file cancels the whole selection, including the item already staged.
		{
			std::ifstream locked(note);
			check(refuses({loose, pack}) && fs::exists(loose) && fs::exists(loose + ".meta") && fs::exists(note) && fs::exists(level) &&
				h.scene == level && h.state.at("pending").size() == pendingCount, "Partial deletion was not rolled back");
		}

		h.SetDraft(note, "draft");
		h.SetDraft(script, "// draft");
		h.Capture(true);
		open(pack + "/Deep");
		const auto review = h.Review(both);
		check(review.contains("2 items") && review.contains(pack + " (folder, 3 files)") && review.contains("unsaved changes") &&
			review.contains(level + " is open"), "Folder review: " + review);
		h.RequestDelete(both);
		check(h.confirm == "Delete asset" && h.pending, "Missing delete confirmation");
		h.confirm.clear();
		std::exchange(h.pending, {})();
		auto deleted = [&]
		{
			return !fs::exists(pack) && !fs::exists(loose) && !project.Buffers().contains(script) && h.Drafts().empty() &&
				h.state.at("pending").size() == pendingCount + 2 && h.scene.starts_with("untitled-") &&
				app.scene->CurrentPath().empty() && h.Dirty();
		};
		check(deleted(), "Folder deletion");
		check(h.library.currentFolder == root, "Library stayed in a deleted folder");
		h.Refresh();
		check(h.confirm.empty(), "Deleted scene was reported as an external change");
		h.Request(0, false);
		check(fs::is_directory(pack + "/Empty") && GameFiles::Read(note) == "saved" && GameFiles::Read(note + ".meta") == noteMeta &&
			fs::exists(loose) && project.Buffers().at(script).id == scriptId && h.state.at("pending").size() == pendingCount,
			"Undo folder deletion");
		check(h.Drafts().at(note) == "draft" && h.Drafts().at(script) == "// draft", "Undo lost unsaved changes");
		check(h.scene == level && app.scene->CurrentPath() == level && !h.Dirty(), "Undo did not reconnect the open scene");
		h.Refresh();
		check(h.confirm.empty(), "Restored scene was reported as an external change");
		h.Request(0, true);
		check(deleted(), "Redo folder deletion");
		h.Switch(original);
		check(h.Switching(), "Deleted scene closed without a prompt");
		h.Discard();
		h.ResumeSwitch();
		check(h.scene == original, "Leave deleted scene");
		puts("PASS folder and multi-item deletion, rollback, open scene, unsaved changes, undo and redo");

		auto pendingIds = [&](const std::string& path)
		{
			std::vector<std::string> ids;
			for (auto& [key, row] : h.state.at("pending").items())
			{
				if (row.at("path") == path) ids.push_back(key);
			}
			check(!ids.empty(), "Missing pending deletion " + path);
			return ids;
		};
		const auto packId = pendingIds(pack).front(), looseId = pendingIds(loose).front();
		h.state["pending"].erase(packId);
		h.Save();
		h.activity.clear();
		h.disk.clear();
		h.state = nullptr;
		h.started = false;
		h.Load();
		check(h.state.at("pending").contains(packId), "Interrupted folder deletion missing from review");
		h.Restore(packId);
		check(fs::is_directory(pack + "/Empty") && GameFiles::Read(note) == "saved" && GameFiles::Read(note + ".meta") == noteMeta &&
			project.Buffers().at(script).id == scriptId && !fs::exists(fs::path(".lightsteam/Trash") / packId), "Restore folder");

		// Entries written before folder deletion keep one file and its metadata.
		auto& legacy = h.state["pending"][looseId];
		legacy["file"] = legacy.at("files").at(loose);
		legacy["meta"] = legacy.at("files").at(loose + ".meta");
		legacy.erase("files");
		h.Restore(looseId);
		check(GameFiles::Read(loose) == "loose" && fs::exists(loose + ".meta"), "Restore older entry");

		// A restored file recreates its missing parent folders.
		h.Delete(note);
		const auto noteId = pendingIds(note).front();
		h.Delete(std::vector<std::string>{pack});
		h.Restore(noteId);
		check(GameFiles::Read(note) == "saved" && !fs::exists(level), "Restore into a deleted folder");
		h.Delete(std::vector<std::string>{pack});
		const auto purge = pendingIds(pack);
		check(purge.size() == 2, "Folder entries");
		for (auto& key : purge)
		{
			h.Purge(key);
			check(!h.state.at("pending").contains(key) && !fs::exists(fs::path(".lightsteam/Trash") / key), "Purge folder");
		}

		// Never follow a link out of the project.
		fs::create_directories("Outside");
		GameFiles::Write("Outside/Keep.txt", "keep");
		fs::create_directories(pack);
		check(!std::system("mklink /J Assets\\Pack\\Link Outside >nul"), "Create junction");
		check(!project.Create("Assets/Pack/Link/Outside.cs").ok && !fs::exists("Outside/Outside.cs"),
			"Created a script outside the Library through a junction");
		h.Capture(true);
		check(refuses({pack}) && fs::exists(pack) && fs::exists("Outside/Keep.txt"), "Deleted a linked folder");
		RemoveDirectoryW(L"Assets\\Pack\\Link");
		fs::remove(pack);
		h.Capture(true);

		// Deleting elsewhere keeps the current view.
		fs::create_directories("Assets/View");
		h.Refresh();
		open("Assets/View");
		h.Delete(std::vector<std::string>{loose});
		check(h.library.currentFolder->path == "Assets/View", "Deletion moved the Library view");
		h.library.NavigateTo(*root);
		check(h.scene == original && find(), "Scene after folder deletion");
		puts("PASS folder recovery, restore, older entries, purge, links and Library view");
	}

	{
		const std::string source = "Assets/Source", copy = "Assets/Source 1", view = "Assets/View";
		const std::string look = "/Look.material", cube = "/Deep/Cube.fbx", script = "/CopyCode.cs", text = "/Note 1.txt";
		const std::string panorama = "/Room.tga", sky = "/Room.skybox";
		fs::create_directories(source + "/Deep");
		std::string pixels(18, '\0');
		pixels[2] = 2;
		pixels[12] = 2;
		pixels[14] = 1;
		pixels[16] = 24;
		GameFiles::Write(source + panorama, pixels + std::string(6, 'x'));
		GameFiles::Write(source + look, "");
		GameFiles::Write(source + text, "note");
		fs::copy_file(GameFiles::Binaries() / "Resources/Meshes/Primitives/cube.fbx", source + cube);
		h.Refresh();
		check(project.Create(source + script).ok, "Create script to copy");
		h.library.NavigateTo(*LibraryFiles::FindFolder(source + "/Deep"));
		h.library.NavigateTo(*root);
		h.Capture(true);
		h.library.resInstance->requestFullFolderFileCheck = true;
		h.Capture(true);
		auto meta = [](const std::string& path) { return ProjectHistory::Json::parse(GameFiles::Read(path + ".meta")); };
		const std::string profile = "/Grade.renderprofile";
		const auto effect = meta(source + look).at("UUID");
		const auto room = meta(source + panorama).at("UUID");
		GameFiles::Write(source + sky, ProjectHistory::Json{{"panorama", room}, {"primaryProbe", room}}.dump());
		GameFiles::Write(source + profile, ProjectHistory::Json{{"effects", ProjectHistory::Json::array({effect})}}.dump());
		h.Refresh();
		h.library.resInstance->requestFullFolderFileCheck = true;
		h.Capture(true);
		auto paste = [&](const std::string& path, bool cut, const std::string& folder)
		{
			h.library.StoreClipboard({path}, cut);
			h.library.Paste(*LibraryFiles::FindFolder(folder));
			h.Capture(true);
		};
		const auto sourceCount = std::distance(fs::recursive_directory_iterator(source), fs::recursive_directory_iterator());

		paste(source, false, "Assets");
		check(h.library.moveError.empty(), "Copy folder: " + h.library.moveError);
		check(std::distance(fs::recursive_directory_iterator(copy), fs::recursive_directory_iterator()) == sourceCount, "Copied folder contents");
		std::set<std::string> ids;
		for (const auto& name : {look, cube, script, text})
		{
			auto a = meta(source + name), b = meta(copy + name);
			check(b.at("Asset Filepath") == copy + name && ids.insert(a.at("UUID")).second && ids.insert(b.at("UUID")).second,
				"Copy shares an ID: " + name);
		}
		check(GameFiles::Read(source + script) == GameFiles::Read(copy + script) && project.Buffers().contains(copy + script), "Copied script");
		auto meshes = meta(copy + cube).at("Model Meshes");
		check(!meshes.empty() && meshes.at(0).at("Uuid") != meta(source + cube).at("Model Meshes").at(0).at("Uuid"), "Copied mesh IDs");
		const std::string surface = "/Deep/Cube_Material_0.material";
		const auto sourceMaterial = meta(source + surface).at("UUID");
		const auto copyMaterial = meta(copy + surface).at("UUID");
		auto checkSurfaces = [&]()
		{
			for (const auto& folder : {source, copy})
			{
				const auto grade = ProjectHistory::Json::parse(GameFiles::Read(folder + profile));
				check(grade.at("effects").at(0) == meta(folder + look).at("UUID"), "Copied profile effect: " + folder);
				const auto backdrop = ProjectHistory::Json::parse(GameFiles::Read(folder + sky));
				check(backdrop.at("primaryProbe") == meta(folder + panorama).at("UUID") &&
					backdrop.at("panorama") == backdrop.at("primaryProbe"), "Copied reflection volume: " + folder);
				auto model = meta(folder + cube);
				const auto& imported = model.at("Imported Materials").at("assimp:0");
				auto material = ProjectHistory::Json::parse(GameFiles::Read(folder + surface));
				check(imported.at("SourceModel") == model.at("UUID") && imported.at("UUID") == material.at("UUID") &&
					material.at("UUID") == (folder == source ? sourceMaterial : copyMaterial), "Model material owner: " + folder);
			}
		};
		check(sourceMaterial != copyMaterial, "Copied model shares a generated material");
		checkSurfaces();
		check(meta(copy + look).at("Project Filepath") != meta(source + look).at("Project Filepath"), "Copied material shares its cache");
		check(h.library.selected == std::set<std::string>{copy}, "Copy was not selected");
		h.Request(0, false);
		check(!fs::exists(copy) && fs::exists(source + cube) && !project.Buffers().contains(copy + script), "Undo folder copy");
		h.Request(0, true);
		check(fs::exists(copy + cube) && project.Buffers().contains(copy + script), "Redo folder copy");
		checkSurfaces();
		h.Request(0, false);

		paste(source + text, false, source);
		check(fs::exists(source + "/Note 2.txt") && !fs::exists(source + "/Note 1 1.txt"), "Increase an existing number");
		h.Request(0, false);
		check(!fs::exists(source + "/Note 2.txt"), "Undo file copy");
		paste(source, false, source + "/Deep");
		check(h.library.moveError.contains("itself") && !fs::exists(source + "/Deep/Source"), "Copied a folder into itself");

		// The drag label explains why a folder cannot take the items.
		h.library.dragged = {{root, source, nullptr, "Source"}};
		check(h.library.DropProblem(*LibraryFiles::FindFolder(source + "/Deep")).contains("into itself") &&
			h.library.DropProblem(*root).contains("Already in"), "Explain a refused drop");
		h.library.dragged.clear();

		// Cutting keeps IDs and unsaved script edits. A name in use receives a number.
		fs::create_directories(view + "/Source");
		h.Refresh();
		const auto id = meta(source + script).at("UUID");
		h.SetDraft(source + script, "// unsaved");
		paste(source, true, view);
		const std::string moved = view + "/Source 1";
		check(h.library.moveError.empty() && !fs::exists(source) && meta(moved + script).at("UUID") == id, "Cut folder: " + h.library.moveError);
		check(h.Drafts().at(moved + script) == "// unsaved" && h.library.clipboard.paths.empty(), "Cut lost unsaved edits");
		h.SetDraft(moved + script, nullptr);
		h.Capture(true);
		h.Request(0, false);
		check(fs::exists(source + script) && !fs::exists(moved) && meta(source + script).at("UUID") == id, "Undo cut and paste");
		h.library.StoreClipboard({source}, true);
		h.library.Paste(*root);
		check(h.library.moveError.empty() && fs::exists(source) && !fs::exists(copy), "Paste a cut item in place");
		h.Delete(std::vector<std::string>{source});
		puts("PASS copied folders, new IDs, meshes, scripts, numbered names, cut with unsaved edits, undo and redo");
	}

	GameFiles::Write("Assets/External.txt", "first");
	h.Capture(true);
	GameFiles::Write("Assets/External.txt", "second");
	h.Refresh();
	check(GameFiles::Read("Assets/External.txt") == "second" && h.activity.back().at("actor") == "External", "External change");
	find()->name = "Saved";
	h.Capture(true);
	check(app.scene->SaveScene(h.scene), "Save for restart");
	h.Request(0, false);
	check(find()->name == "Player", "Undo after saving");
	check(app.scene->SaveScene(h.scene), "Save after undo");
	find()->name = "Discard this";
	h.Capture(true);
	h.Discard();
	check(find()->name == "Player" && !h.Dirty(), "Discard");
	find()->name = "Saved";
	h.Capture(true);
	h.Request(0, false);
	GameFiles::Write("Assets/Scenes/Offline.sc", GameFiles::Read(h.scene));
	h.Refresh();
	check(h.activity.back().at("actor") == "External" && h.activity.back().at("target") == "Assets/Scenes/Offline.sc",
		"Unopened scene event");
	auto count = h.activity.size();
	h.activity.clear();
	h.disk.clear();
	h.state = nullptr;
	h.started = false;
	h.Load();
	check(h.activity.size() >= count && h.Next(0, true), "Restart cursor");
	h.Request(0, true);
	check(find()->name == "Saved", "Redo after restart");
	check(fs::exists(".lightsteam/Undo/recovery.json"), "Missing recovery");
	h.recovery = ProjectHistory::Json::parse(GameFiles::Read(".lightsteam/Undo/recovery.json"));
	h.Recover();
	check(find()->name == "Saved", "Recovery lost edits");
	h.depth = 1;
	h.Trim();
	check(h.state.at("stacks").at("0").size() == 1, "Limit");
	h.enabled = true;
	ImGui::SetWindowFocus("Scene");
	ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
	ImGui::GetIO().AddKeyEvent(ImGuiKey_Z, true);
	puts("PASS external refresh, history persistence, cursor, depth and crash recovery");
}

void HistoryKeyboardTest(Application& app, int frame)
{
	auto& io = ImGui::GetIO();
	auto rows = Scripts::Snapshot(app.scene->Authored());
	auto has = [&](const std::string& name)
	{
		return std::ranges::any_of(rows, [&](auto& row) { return row.value("Name", "") == name; });
	};
	if (frame == 5)
	{
		io.AddKeyEvent(ImGuiKey_Z, false);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		if (!has("Player")) throw std::runtime_error("Ctrl+Z did not undo");
	}
	if (frame == 7)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiKey_Y, true);
	}
	if (frame == 9)
	{
		io.AddKeyEvent(ImGuiKey_Y, false);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		if (!has("Saved")) throw std::runtime_error("Ctrl+Y did not redo");
		puts("PASS keyboard Ctrl+Z and Ctrl+Y");
	}
	if (frame == 10)
	{
		ImGui::SetWindowFocus("Hierarchy");
		auto* root = app.scene->Authored();
		SceneProperties::Instance()->UnselectGO();
		for (auto name : {"UI_01", "UI_02"})
		{
			auto* object = new GameObject(name);
			root->AddChildren(object);
			object->selected = true;
		}
	}
	if (frame == 11)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiKey_G, true);
	}
	if (frame == 13)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		io.AddKeyEvent(ImGuiKey_G, false);
		auto selection = EditorHierarchy::Selection();
		if (selection.size() != 2 || EditorHierarchy::Folder(selection[0]).empty() ||
			EditorHierarchy::Folder(selection[0]) != EditorHierarchy::Folder(selection[1]))
		{
			throw std::runtime_error("Ctrl+G did not group the selection");
		}
		io.AddKeyEvent(ImGuiKey_Escape, true);
	}
	if (frame == 14) io.AddKeyEvent(ImGuiKey_Escape, false);
	if (frame == 16)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiMod_Shift, true);
		io.AddKeyEvent(ImGuiKey_G, true);
	}
	if (frame == 18)
	{
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		io.AddKeyEvent(ImGuiMod_Shift, false);
		io.AddKeyEvent(ImGuiKey_G, false);
		auto objects = EditorHierarchy::Selection();
		if (objects.size() != 2 || !EditorHierarchy::Folder(objects.front()).empty()) throw std::runtime_error("Ctrl+Shift+G did not dissolve");
		puts("PASS keyboard grouping and dissolving in Hierarchy");
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		io.AddKeyEvent(ImGuiKey_D, true);
	}
	if (frame == 20)
	{
		auto objects = EditorHierarchy::Selection();
		if (objects.size() != 2 || objects[0]->name != "UI_03" || objects[1]->name != "UI_04")
		{
			throw std::runtime_error("Ctrl+D did not duplicate the selection");
		}
		puts("PASS keyboard multi-object duplication");
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
		io.AddKeyEvent(ImGuiKey_D, false);
	}

	// Delete a folder and a file from the grid, then the current folder from the tree.
	auto& h = *ProjectHistory::current;
	const std::string file = "Assets/KeyFile.txt", folder = "Assets/KeyFolder";
	auto require = [&](bool ok, const std::string& reason)
	{
		if (!ok || !h.error.empty()) throw std::runtime_error(reason + " " + h.error);
	};
	auto press = [&](const char* child, ImGuiKey key)
	{
		for (auto* window : ImGui::GetCurrentContext()->Windows)
		{
			if (child && std::strstr(window->Name, child))
			{
				ImGui::FocusWindow(window);
				break;
			}
		}
		io.AddKeyEvent(key, true);
		io.AddKeyEvent(key, false);
	};
	if (frame == 21)
	{
		std::filesystem::create_directory(folder);
		GameFiles::Write(folder + "/Inside.txt", "inside");
		GameFiles::Write(file, "file");
		h.Refresh();
		ImGui::SetWindowFocus("Library");
	}
	if (frame == 24 || frame == 30)
	{
		h.library.selected = {file, folder};
		press("Library##BoxView", ImGuiKey_Delete);
	}
	if (frame == 27)
	{
		require(h.confirm == "Delete asset" && std::filesystem::exists(file), "Del did not ask before deleting");
		press(nullptr, ImGuiKey_Escape);
	}
	if (frame == 29) require(h.confirm.empty() && !h.pending && std::filesystem::exists(file), "Escape did not cancel deletion");
	if (frame == 34 || frame == 41) press(nullptr, ImGuiKey_Enter);
	if (frame == 37)
	{
		require(h.confirm.empty() && !std::filesystem::exists(file) && !std::filesystem::exists(folder), "Enter did not confirm deletion");
		h.Request(0, false);
		require(std::filesystem::exists(folder + "/Inside.txt"), "Undo keyboard deletion");
		auto& children = FileSystemProperties::Instance()->rootFolder->children;
		h.library.NavigateTo(**std::ranges::find(children, folder, &ProjectFolder::path));
	}
	if (frame == 38) press("Library##Hierarchy", ImGuiKey_Delete);
	if (frame == 44)
	{
		require(!std::filesystem::exists(folder) && std::filesystem::exists(file) && h.library.currentFolder->path == "Assets",
			"Del did not delete the current tree folder");
		puts("PASS Library Del, Enter and Escape in the grid and folder tree");
		GameFiles::Write("KeyFile.txt", "incoming");
		app.fileSystem->DragAndDrop("KeyFile.txt");
	}
	if (frame == 47 || frame == 50)
	{
		auto* dialog = ImGui::FindWindowByName("Asset already exists###LibraryImport");
		require(dialog && dialog->Active == (frame == 47) && GameFiles::Read(file) == "file",
			"Explorer conflict did not protect the existing file or close on Escape");
		if (frame == 47) press(nullptr, ImGuiKey_Escape);
		else puts("PASS Explorer conflict dialog and Escape to skip");
	}

	auto save = [&](const char* panel, bool shift = false)
	{
		ImGui::SetWindowFocus(panel);
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		if (shift) io.AddKeyEvent(ImGuiMod_Shift, true);
		press(nullptr, ImGuiKey_S);
		if (shift) io.AddKeyEvent(ImGuiMod_Shift, false);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
	};
	if (frame == 50)
	{
		require(h.Dirty(), "Expected an unsaved change after duplication");
		save("Library");
	}
	if (frame == 53)
	{
		require(h.Dirty(), "Ctrl+S in Library saved the scene");
		save("Scene", true);
	}
	if (frame == 56)
	{
		require(h.Dirty(), "Ctrl+Shift+S saved the scene");
		save("Scene");
	}
	if (frame == 59)
	{
		require(!h.Dirty() && GameFiles::Read(h.scene).contains("UI_04"), "Ctrl+S in Scene did not save");
		app.scene->Authored()->AddChildren(new GameObject("HierarchySave"));
		save("Hierarchy");
	}
	if (frame == 62)
	{
		require(!h.Dirty() && GameFiles::Read(h.scene).contains("HierarchySave"), "Ctrl+S in Hierarchy did not save");
		auto* object = new GameObject("InspectorSave");
		app.scene->Authored()->AddChildren(object);
		SceneProperties::Instance()->Select(object, false);
		save("Inspector");
	}
	if (frame == 65)
	{
		require(!h.Dirty() && GameFiles::Read(h.scene).contains("InspectorSave"), "Ctrl+S in Inspector did not save");
		// The history fixture deliberately contains broken references. Export the project's working scene.
		h.Switch("Assets/Scenes/Main.sc");
		// Even a regression in the shortcut must not launch a player from this test.
		h.settings.settings.output.clear();
		require(h.ReadyToBuild(false), "A saved scene blocked Build");
		auto* object = new GameObject("BuildChange");
		app.scene->Authored()->AddChildren(object);
		SceneProperties::Instance()->Select(object, false);
		h.settings.settings.disabledScenes.push_back(h.scene);
		require(h.ReadyToBuild(false), "An excluded scene blocked Build");
		h.settings.settings.disabledScenes.pop_back();
		ImGui::SetWindowFocus("Scene");
		io.AddKeyEvent(ImGuiMod_Ctrl, true);
		press(nullptr, ImGuiKey_B);
		io.AddKeyEvent(ImGuiMod_Ctrl, false);
	}
	if (frame == 68)
	{
		auto* dialog = ImGui::FindWindowByName("Unsaved scene");
		require(dialog && dialog->Active && h.sceneRequest == ProjectHistory::SceneRequest::BuildAndRun &&
			!GameFiles::Read(h.scene).contains("BuildChange"), "Ctrl+B skipped the save scene popup");
		press(nullptr, ImGuiKey_Escape);
	}
	if (frame == 71)
	{
		require(!h.Switching() && h.Dirty() && !GameFiles::Read(h.scene).contains("BuildChange") &&
			h.settings.lastBuild.empty(), "Cancelling a build saved or discarded edits or launched the game");
		h.settings.settings.output = "BuildProof";
		// Simulate a disk change between opening the popup and accepting Save.
		h.settings.Build(false);
		auto baseline = std::exchange(h.externalScene, "different contents");
		h.SaveForRequest();
		h.externalScene = std::move(baseline);
		if (!h.error.contains("changed outside") || h.Switching() || !h.Dirty() ||
			GameFiles::Read(h.scene).contains("BuildChange") || GameBuilder::LoadSettings().output == "BuildProof")
			throw std::runtime_error("A failed scene save did not stop the build");
		h.error.clear();
		h.settings.Build(false);
	}
	if (frame == 74)
	{
		require(h.sceneRequest == ProjectHistory::SceneRequest::Build, "Build did not wait for Save");
		press(nullptr, ImGuiKey_Enter);
	}
	if (frame == 77)
	{
		require(!h.Switching() && !h.Dirty() && GameFiles::Read(h.scene).contains("BuildChange") &&
			GameBuilder::LoadSettings().output == "BuildProof" && std::filesystem::is_regular_file(h.settings.lastBuild) &&
			h.settings.status.starts_with("Built "),
			"Save did not resume Build: " + h.settings.status);
		puts("PASS Build save popup, Ctrl+B, cancel, failed save, successful export, clean and excluded scenes");
		auto* object = SceneProperties::Instance()->GetSelectedGO();
		require(object && object->name == "BuildChange", "Lost the selected object");
		PrefabEditor::CreateAsset(*app.scene, object->uuid, "Assets", "Shortcut");
		PrefabEditor::Open(object->prefab.at("Asset").get<std::string>());
	}
	if (frame == 80)
	{
		require(app.scene->editingPrefab, "Expected prefab editing mode");
		app.scene->Authored()->children.front()->name = "PrefabSave";
		save("Hierarchy");
	}
	if (frame == 83)
	{
		require(app.scene->editingPrefab && GameFiles::Read("Assets/Shortcut.prefab").contains("PrefabSave") &&
			!GameFiles::Read(h.scene).contains("PrefabSave"), "Ctrl+S did not save just the prefab");
		puts("PASS Ctrl+S in Scene, Hierarchy, Inspector and prefab editing");
	}
}
