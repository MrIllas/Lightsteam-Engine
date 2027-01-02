#define NOMINMAX
#include "ProjectHistory.h"
#include "Tools/NlohmannUtilities.h"
#include "AssetEditor.h"
#include "InspectorPlay.h"
#include "PrefabEditor.h"
#include "Application.h"
#include "GameObject.h"
#include "EditorHierarchy.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "WindowProjectSettings.h"
#include "EmberChat.h"
#include "WindowAIChat.h"
#include "ModuleEditor.h"
#include "ModuleCamera3D.h"
#include "ProjectCatalog.h"
#include "ProjectCreation.h"
#include "ProjectFolder.h"
#include "LibraryThumbnails.h"
#include "ScriptRuntime.h"
#include "SceneFormat.h"
#include "ResourceMaterial.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "MeshImporter.h"
#include "Shader.h"
#include "LSUUID.h"
#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <Windows.h>
#include <fstream>
#include <algorithm>
#include <ctime>
#include <regex>

namespace fs = std::filesystem;
namespace
{
	using Json = ProjectHistory::Json;
	using Values = ProjectHistory::Values;
	using Projects::FromUtf8;
	using Projects::Utf8;
	const fs::path indexFile = ".lightsteam/Undo/index.json";
	const fs::path activityFile = ".lightsteam/History/activity.jsonl";
	const fs::path recoveryFile = ".lightsteam/Undo/recovery.json";

	void Check(bool valid, const std::string& reason)
	{
		if (!valid)
			throw std::runtime_error(reason);
	}

	fs::path CheckedPath(const std::string& path)
	{
		fs::path result;
		for (const std::filesystem::path& part : FromUtf8(path))
		{
			Check(LibraryFiles::ValidName(Utf8(part)), "Invalid history path: " + path);
			result /= part;
			DWORD attr = GetFileAttributesW(result.c_str());
			Check(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT), "Linked path: " + path);
		}
		return result;
	}

	fs::path Local(const std::string& path)
	{
		Check(FileSystemProperties::Instance()->IsAssetPath(path) || path == "BuildSettings.json", "Invalid history path: " + path);
		return CheckedPath(path);
	}

	fs::path Blob(const Json& value)
	{
		std::string id = value.at("id").get<std::string>();
		Check(id.size() == 36 && id.find_first_not_of("0123456789abcdef-") == id.npos, "Invalid backup ID.");
		return fs::path(".lightsteam/Undo/objects") / id;
	}

	std::string Date()
	{
		int64_t now = std::time(nullptr);
		std::tm time{};
		localtime_s(&time, &now);
		char text[32]{};
		std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &time);
		return text;
	}

	Json Get(const Values& values, const std::string& path)
	{
		std::map<std::string, nlohmann::ordered_json>::const_iterator it = values.find(path);
		return it == values.end() ? Json(nullptr) : it->second;
	}

	void Diff(Json& changes, const std::string& kind, const Values& before, const Values& after)
	{
		auto add = [&](const std::string& path, Json a, Json b)
		{
			if (a != b)
				changes.push_back({{"kind", kind}, {"path", path}, {"before", a}, {"after", b}});
		};
		for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : before)
		{
			const std::string& path = pathEntry.first;
			const nlohmann::ordered_json& v = pathEntry.second;
			add(path, v, Get(after, path));
		}
		for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : after)
		{
			const std::string& path = pathEntry.first;
			const nlohmann::ordered_json& v = pathEntry.second;
			if (!before.contains(path))
				add(path, nullptr, v);
		}
	}

	// Scripts, colliders and joints are all stored as entries.
	std::string EntriesName(const Json& component)
	{
		switch (component.at("Type").get<int>())
		{
			case COLLIDERS:
				return "colliders";
			case JOINTS:
				return "joints";
			default:
				return "scripts";
		}
	}

	std::string ManualLabel(const Json& change)
	{
		std::string path = change.at("path").get<std::string>();
		const nlohmann::ordered_json& a = change.at("before");
		const nlohmann::ordered_json& b = change.at("after");
		if (change.at("kind") == "scene")
		{
			path = (b.is_null() ? a : b).value("Name", path);
			if (!a.is_null() && !b.is_null())
			{
				if (change.contains("beforeOrder"))
					return "Reorder " + path;
				if (a.value("Editor", Json{}) != b.value("Editor", Json{}))
					return "Organize " + path;
				if (a.at("Name") != b.at("Name"))
					return "Rename " + a.value("Name", "") + " to " + path;
				if (a.value("Parent_UUID", "") != b.value("Parent_UUID", ""))
					return "Reparent " + path;
				if (a.value("Active", true) != b.value("Active", true))
				{
					return (b.value("Active", true) ? "Enable " : "Disable ") + path;
				}
				const nlohmann::ordered_json& components = a.at("Components");
				const nlohmann::ordered_json& next = b.at("Components");
				if (components.size() != next.size())
				{
					return (components.size() < next.size() ? "Add component to " : "Remove component from ") + path;
				}
				for (size_t i = 0; i < components.size(); ++i)
				{
					if (components[i] != next[i])
					{
						for (const char* key : {"Position", "Rotation", "Scale", "Mesh Uuid", "Material Uuid", "Light", "Rigidbody",
								 "Character", "Entries", "Main_camera", "Camera"})
						{
							if (next[i].contains(key) && (!components[i].contains(key) || components[i].at(key) != next[i].at(key)))
							{
								std::string field = key;
								if (field == "Entries")
									field = EntriesName(next[i]);
								if (field == "Rigidbody")
									field = "rigidbody";
								if (field == "Character")
									field = "character controller";
								if (field == "Mesh Uuid")
									field = "mesh";
								if (field == "Material Uuid")
									field = "material";
								if (field == "Light")
									field = "light";
								return "Edit " + field + " on " + path;
							}
						}
					}
				}
			}
		}
		return (a.is_null() ? "Create " : b.is_null() ? "Delete " : "Edit ") + path;
	}

	bool SameId(const std::string& path, const std::string& id)
	{
		const std::filesystem::path meta = Local(path + ".meta");
		if (!fs::is_regular_file(meta))
			return false;
		return Json::parse(GameFiles::Read(meta)).value("UUID", "") == id;
	}

	std::string OperationLabel(const Json& changes)
	{
		const nlohmann::ordered_json& first = changes.front();
		if (first.at("kind") == "file" && first.at("after").is_null())
		{
			std::string source = first.at("path").get<std::string>();
			for (const nlohmann::ordered_json& c : changes)
			{
				if (c.at("kind") == "file" && c.at("before").is_null())
				{
					std::string dest = c.at("path").get<std::string>();
					if (!dest.ends_with(".meta"))
					{
						std::filesystem::path from = FromUtf8(source), to = FromUtf8(dest);
						return std::string(from.parent_path() == to.parent_path() ? "Rename " : "Move ") + source + " to " + dest;
					}
				}
			}
		}
		return ManualLabel(first);
	}

	void RememberScene(const std::string& path)
	{
		if (!SceneFormat::IsAssetPath(path))
			return;
		if (fs::exists(Projects::lastSceneFile) && GameFiles::Read(Projects::lastSceneFile) == path)
			return;
		GameFiles::Replace(Projects::lastSceneFile, path);
	}

	Values ById(const Json& rows)
	{
		Values result;
		for (const nlohmann::ordered_json& row : rows)
		{
			result.emplace(row.at("UUID").get<std::string>(), row);
		}
		return result;
	}

	void SceneChanges(Json& changes, const std::string& path, const Json& before, const Json& after)
	{
		if (before == after)
			return;
		std::map<std::string, nlohmann::ordered_json> old = ById(before), now = ById(after);
		std::map<std::string, std::vector<std::string>> oldOrder, newOrder;
		for (const nlohmann::ordered_json& row : before)
		{
			std::string id = row.at("UUID").get<std::string>();
			std::string parent = row.value("Parent_UUID", "");
			if (now.contains(id) && now.at(id).value("Parent_UUID", "") == parent)
				oldOrder[parent].push_back(id);
		}
		for (const nlohmann::ordered_json& row : after)
		{
			std::string id = row.at("UUID").get<std::string>();
			std::string parent = row.value("Parent_UUID", "");
			if (old.contains(id) && old.at(id).value("Parent_UUID", "") == parent)
				newOrder[parent].push_back(id);
		}
		std::map<std::string, size_t> indices;
		for (size_t i = before.size(); i > 0; --i)
		{
			std::string id = before[i - 1].at("UUID").get<std::string>();
			indices[id] = i - 1;
			if (!now.contains(id))
			{
				changes.push_back(
					{{"kind", "scene"}, {"path", path}, {"uuid", id}, {"before", before[i - 1]}, {"beforeIndex", i - 1}, {"after", nullptr}});
			}
		}
		for (size_t i = 0; i < after.size(); ++i)
		{
			std::string id = after[i].at("UUID").get<std::string>();
			const bool reordered = oldOrder[id] != newOrder[id];
			if (!reordered && old.contains(id) && old.at(id) == after[i])
				continue;
			changes.push_back({{"kind", "scene"}, {"path", path}, {"uuid", id}, {"before", Get(old, id)}, {"beforeIndex", indices[id]},
				{"afterIndex", i}, {"after", after[i]}});
			if (reordered)
			{
				changes.back()["beforeOrder"] = oldOrder[id];
				changes.back()["afterOrder"] = newOrder[id];
			}
		}
	}

	// Merge only properties changed by this operation. Arrays with stable identities
	// (components and script entries) can contain independent edits by other actors.
	Json Merge(const Json& live, const Json& from, const Json& to, const std::string& path)
	{
		if (from == to)
			return live;
		if (live == from)
			return to;
		if (from.is_object() && to.is_object() && live.is_object())
		{
			nlohmann::ordered_json result = live;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& kEntry : from.items())
			{
				const std::string& k = kEntry.key();
				const nlohmann::ordered_json& v = kEntry.value();
				if (to.contains(k) && v == to.at(k))
					continue;
				Check(live.contains(k), "Conflict at " + path + "/" + k);
				if (!to.contains(k))
				{
					Check(live.at(k) == v, "Conflict at " + path + "/" + k);
					result.erase(k);
				}
				else
					result[k] = Merge(live.at(k), v, to.at(k), path + "/" + k);
			}
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& kEntry : to.items())
			{
				const std::string& k = kEntry.key();
				const nlohmann::ordered_json& v = kEntry.value();
				if (!from.contains(k))
				{
					Check(!live.contains(k), "Conflict at " + path + "/" + k);
					result[k] = v;
				}
			}
			return result;
		}
		if (live.is_array() && from.is_array() && to.is_array() && from.size() == to.size() && live.size() == from.size())
		{
			nlohmann::ordered_json result = live;
			for (size_t i = 0; i < from.size(); ++i)
			{
				for (const char* id : {"UUID", "instanceId"})
				{
					if (from[i].contains(id))
					{
						Check(live[i].contains(id) && live[i].at(id) == from[i].at(id), "Conflict at " + path);
					}
				}
				result[i] = Merge(live[i], from[i], to[i], path + "/" + std::to_string(i));
			}
			return result;
		}
		throw std::runtime_error("Conflict at " + path + ". A later edit would be lost. Resolve it first.");
	}

	std::string Normalized(const fs::path& file)
	{
		std::u8string bytes = file.generic_u8string();
		return {bytes.begin(), bytes.end()};
	}

	bool ValidId(const std::string& id)
	{
		return id.size() == 36 && id.find_first_not_of("0123456789abcdef-") == id.npos;
	}

	bool Linked(const fs::path& path)
	{
		DWORD flags = GetFileAttributesW(path.c_str());
		return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT);
	}

	// Everything held by a pending deletion, keyed by its original path. Folders are listed before their contents.
	Values PendingFiles(const Json& row)
	{
		if (row.contains("files"))
			return row.at("files").get<Values>();
		// Entries stored before folder deletion hold one asset and its metadata.
		const std::string path = row.at("path").get<std::string>();
		return {{path, row.at("file")}, {path + ".meta", row.at("meta")}};
	}

	fs::path TrashFolder(const Json& row)
	{
		const std::string id = row.at("id").get<std::string>();
		const std::filesystem::path folder = fs::path(".lightsteam/Trash") / id;
		Check(ValidId(id) && !Linked(folder) && !Linked(folder / "files") && !Linked(folder / "manifest"), "Invalid trash directory.");
		return folder;
	}

	fs::path Staged(const Json& row, const std::string& path)
	{
		const std::filesystem::path root = Local(row.at("path").get<std::string>()).parent_path();
		return TrashFolder(row) / "files" / Local(path).lexically_relative(root);
	}

	void RemoveStaged(const Json& row)
	{
		const std::filesystem::path folder = TrashFolder(row);
		const std::map<std::string, nlohmann::ordered_json> files = PendingFiles(row);
		for (std::reverse_iterator<std::map<std::string, nlohmann::ordered_json>::const_iterator> it = files.rbegin(); it != files.rend(); ++it)
		{
			fs::remove(Staged(row, it->first));
		}
		fs::remove(folder / "manifest" / "entry.json");
		fs::remove(folder / "files");
		fs::remove(folder / "manifest");
		if (fs::exists(folder) && fs::is_empty(folder))
			fs::remove(folder);
	}

	std::string Describe(const std::string& path, const Values& files)
	{
		const std::map<std::string, nlohmann::ordered_json>::const_iterator root = files.find(path);
		if (root == files.end() || root->second != "folder")
			return path;
		const std::ptrdiff_t count = std::ranges::count_if(files, [&](const std::pair<const std::string, nlohmann::ordered_json>& file)
		{
			return LibraryFiles::Contains(path, file.first) && file.second.is_object() && !file.first.ends_with(".meta");
		});
		return path + " (folder, " + std::to_string(count) + (count == 1 ? " file)" : " files)");
	}

	void SyncTrash(const Json& before, const Json& after)
	{
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : after.items())
		{
			const std::string& id = idEntry.key();
			const nlohmann::ordered_json& row = idEntry.value();
			if (!before.contains(id))
			{
				std::filesystem::path folder = TrashFolder(row);
				fs::create_directories(folder);
				GameFiles::Replace(folder / "manifest" / "entry.json", row.dump(2));
				for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : PendingFiles(row))
				{
					const std::string& path = pathEntry.first;
					nlohmann::ordered_json& value = pathEntry.second;
					std::filesystem::path file = Staged(row, path);
					fs::create_directories(value == "folder" ? file : file.parent_path());
					if (value.is_object() && !fs::exists(file))
						fs::copy_file(Blob(value), file);
				}
			}
		}
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : before.items())
		{
			const std::string& id = idEntry.key();
			const nlohmann::ordered_json& row = idEntry.value();
			if (!after.contains(id))
				RemoveStaged(row);
		}
	}
}

struct ProjectHistory::BackgroundScene
{
	SceneDocument document;
	EditorHierarchy hierarchy;
	Json objects, saved;
	std::string path, external;
	uint64_t generation = 0;
	bool deleted = false;
	std::optional<std::string> declined;
};

ProjectHistory* ProjectHistory::current = nullptr;

ProjectHistory::ProjectHistory(Application& application, WindowLibrary& lib, WindowCodeEditor& editor, WindowProjectSettings& project)
	: app(application), library(lib), code(editor), settings(project)
{
	name = "History";
	current = this;
}

ProjectHistory::~ProjectHistory()
{
	ReleaseBackground();
	CloseWatches();
	if (current == this)
		current = nullptr;
}

void ProjectHistory::CloseWatches()
{
	for (void* handle : watches)
	{
		FindCloseChangeNotification(handle);
	}
	watches.clear();
}

bool ProjectHistory::DiskChanged() const
{
	return std::ranges::any_of(watches, [](void* handle)
	{
		return WaitForSingleObject(handle, 0) == WAIT_OBJECT_0;
	});
}

void ProjectHistory::ResetWatches()
{
	for (void* handle : watches)
	{
		if (WaitForSingleObject(handle, 0) == WAIT_OBJECT_0)
		{
			FindNextChangeNotification(handle);
		}
	}
}

std::string ProjectHistory::Key() const
{
	return std::to_string(actor);
}

void ProjectHistory::Load()
{
	for (const char* folder : {".lightsteam", ".lightsteam/Undo", ".lightsteam/Undo/objects", ".lightsteam/History", ".lightsteam/Trash"})
	{
		Check(!Linked(folder), "History folders cannot be links.");
		fs::create_directories(folder);
	}
	if (!fs::exists(".lightsteam/.gitignore"))
	{
		GameFiles::Write(".lightsteam/.gitignore", "/History/\n/Undo/\n/Trash/\n");
	}
	state = {{"version", 1}, {"stacks", Json::object()}, {"pending", Json::object()}};
	if (fs::exists(indexFile))
	{
		state = Json::parse(GameFiles::Read(indexFile));
		Check(state.at("version") == 1 && state.at("stacks").is_object() && state.at("pending").is_object(), "Invalid history index.");
		depth = std::clamp(state.value("depth", 100), 1, 1000);
		taskDepth = std::clamp(state.value("tasks", 20), 1, 100);
		disk = state.at("files").get<Values>();
	}
	std::ifstream input(activityFile);
	for (std::string line; std::getline(input, line);)
	{
		nlohmann::ordered_json item = Json::parse(line, nullptr, false);
		if (item.is_object())
			activity.push_back(std::move(item));
	}
	// A shutdown between the two renames and the index commit must leave a reviewable item.
	bool recovered = false;
	for (const std::filesystem::directory_entry& dir : fs::directory_iterator(".lightsteam/Trash"))
	{
		std::filesystem::path folder = dir.path();
		std::string id = Utf8(folder.filename());
		std::filesystem::path manifest = folder / "manifest" / "entry.json";
		if (!ValidId(id) || !dir.is_directory() || Linked(folder) || Linked(folder / "manifest") || Linked(folder / "files") ||
			!fs::is_regular_file(manifest) || Linked(manifest))
			continue;
		nlohmann::ordered_json row = Json::parse(GameFiles::Read(manifest));
		std::string path = row.at("path").get<std::string>();
		if (row.at("id") != id || !FileSystemProperties::Instance()->IsAssetPath(path))
		{
			continue;
		}
		std::filesystem::path source = Local(path);
		std::map<std::string, nlohmann::ordered_json> files = PendingFiles(row);
		std::filesystem::path staged = Staged(row, path);
		if (!fs::exists(staged) || Linked(staged))
			continue;
		std::string meta = path + ".meta";
		if (files.contains(meta))
		{
			std::filesystem::path side = Staged(row, meta);
			if (!fs::exists(side) && !fs::exists(source) && fs::is_regular_file(Local(meta)) && fs::is_regular_file(Blob(files.at(meta))) &&
				GameFiles::Read(Local(meta)) == GameFiles::Read(Blob(files.at(meta))))
			{
				fs::copy_file(Local(meta), side);
			}
		}
		const bool complete = std::ranges::all_of(files, [&](const std::pair<const std::string, nlohmann::ordered_json>& entry)
		{
			fs::path file = Staged(row, entry.first);
			return !Linked(file) && (entry.second == "folder" ? fs::is_directory(file) : fs::is_regular_file(file));
		});
		if (!complete)
			continue;
		for (std::pair<const std::string, nlohmann::ordered_json>& fileEntry : files)
		{
			const std::string& file = fileEntry.first;
			nlohmann::ordered_json& value = fileEntry.second;
			if (value.is_object() && !fs::exists(Blob(value)))
				fs::copy_file(Staged(row, file), Blob(value));
		}
		if (!state.at("pending").contains(id) && !fs::exists(source))
		{
			state["pending"][id] = row;
			Log("Recovered pending deletion", path, row.value("actor", "External"));
			recovered = true;
		}
	}
	if (fs::exists(recoveryFile))
		recovery = Json::parse(GameFiles::Read(recoveryFile));
	CloseWatches();
	for (ProjectFolder* root : FileSystemProperties::Instance()->AssetRoots())
	{
		const std::filesystem::path folder = FromUtf8(root->path);
		if (!fs::is_directory(folder) || Linked(folder))
		{
			continue;
		}
		void* handle = FindFirstChangeNotificationW(folder.c_str(), TRUE,
			FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
		if (handle && handle != INVALID_HANDLE_VALUE)
		{
			watches.push_back(handle);
		}
	}
	ResetScene();
	drafts = Drafts();
	if (!fs::exists(indexFile))
	{
		disk = Files(true);
		Save();
	}
	else
		Refresh();
	if (recovered)
		Save();
	started = true;
}

void ProjectHistory::Save()
{
	state["depth"] = depth;
	state["tasks"] = taskDepth;
	state["files"] = disk;
	GameFiles::Replace(indexFile, state.dump());
}

void ProjectHistory::Collect()
{
	std::set<fs::path> keep;
	auto add = [&](const Json& value)
	{
		if (value.is_object() && value.contains("id") && value.at("id") != "")
			keep.insert(Blob(value));
	};
	for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : disk)
	{
		nlohmann::ordered_json& v = pathEntry.second;
		add(v);
	}
	auto addPending = [&](const Json& row)
	{
		for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : PendingFiles(row))
		{
			nlohmann::ordered_json& value = pathEntry.second;
			add(value);
		}
	};
	for (nlohmann::ordered_json& row : state.at("pending"))
	{
		addPending(row);
	}
	for (nlohmann::ordered_json& stack : state.at("stacks"))
	{
		for (nlohmann::ordered_json& group : stack)
		{
			for (nlohmann::ordered_json& c : group.at("changes"))
			{
				for (const char* k : {"before", "after"})
				{
					if (c.at("kind") == "file")
						add(c.at(k));
					if (c.at("kind") == "pending" && !c.at(k).is_null())
						addPending(c.at(k));
				}
			}
		}
	}
	for (const std::filesystem::directory_entry& f : fs::directory_iterator(".lightsteam/Undo/objects"))
	{
		std::string id = Utf8(f.path().filename());
		if (id.size() == 36 && id.find_first_not_of("0123456789abcdef-") == id.npos && f.is_regular_file() && !keep.contains(f.path()))
			fs::remove(f.path());
	}
}

void ProjectHistory::Trim()
{
	for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : state.at("stacks").items())
	{
		const std::string& key = keyEntry.key();
		nlohmann::ordered_json& stack = keyEntry.value();
		size_t limit = static_cast<size_t>(key == "0" ? depth : taskDepth);
		while (stack.size() > limit)
		{
			if (stack.front().at("applied").get<bool>())
				stack.erase(stack.begin());
			else
				stack.erase(stack.end() - 1);
		}
	}
}

void ProjectHistory::Log(std::string event, std::string path, std::string who)
{
	Json item = {{"time", Date()}, {"actor", who.empty() ? (actor ? "Ember" : "User") : who}, {"action", event}, {"target", path}};
	if (actor)
	{
		item["conversation"] = actor;
		item["task"] = taskLabel;
		item["details"] = details;
	}
	std::ofstream out(activityFile, std::ios::app);
	Check(bool(out << item.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl), "Cannot write project activity.");
	activity.push_back(std::move(item));
}

void ProjectHistory::Record(Json changes, std::string label)
{
	if (changes.empty())
		return;
	nlohmann::ordered_json& stack = state["stacks"][Key()];
	if (stack.is_null())
		stack = Json::array();
	std::string id = actor ? taskId : gesture;
	if (id.empty())
		id = LS_UUID::Generate();
	std::vector<nlohmann::ordered_json>& list = stack.get_ref<Json::array_t&>();
	std::erase_if(list, [](const Json& group)
	{
		return group.at("applied") == false;
	});
	if (stack.empty() || stack.back().at("id") != id)
	{
		stack.push_back({{"label", actor ? taskLabel : label}, {"id", id}, {"applied", true}, {"changes", Json::array()}});
	}
	nlohmann::ordered_json& group = stack.back();
	if (actor && taskLabel != action)
		group["label"] = taskLabel;
	std::set<std::string> paths;
	for (nlohmann::ordered_json& change : changes)
	{
		std::string path = change.at("path").get<std::string>();
		if (change.at("kind") == "scene")
			path += " / " + ManualLabel(change);
		if (!path.ends_with(".meta"))
			paths.insert(path);
		group["changes"].push_back(std::move(change));
	}
	std::string targets;
	for (const std::string& path : paths)
	{
		targets += (targets.empty() ? "" : ", ") + path;
	}
	Trim();
	Save();
	Log(action.empty() ? label : action, targets);
	Collect();
}

void ProjectHistory::Invalidate(const std::set<std::string>& paths)
{
	for (nlohmann::ordered_json& stack : state.at("stacks"))
	{
		std::vector<nlohmann::ordered_json>& list = stack.get_ref<Json::array_t&>();
		std::erase_if(list, [&](const Json& group)
		{
			for (const nlohmann::ordered_json& change : group.at("changes"))
			{
				if (paths.contains(change.at("path").get<std::string>()))
					return true;
			}
			return false;
		});
	}
}

void ProjectHistory::Forget(int chat)
{
	if (!started || chat <= 0)
		return;
	Perform([&]
	{
		state["stacks"].erase(std::to_string(chat));
		Save();
		Collect();
	});
}

void ProjectHistory::Protect(const std::string& path)
{
	Check(started, "History is not ready.");
	for (std::pair<const std::string, nlohmann::ordered_json>& fileEntry : disk)
	{
		const std::string& file = fileEntry.first;
		nlohmann::ordered_json& v = fileEntry.second;
		if (LibraryFiles::Contains(path, file) && v.is_object() && v.at("id") == "")
		{
			std::filesystem::path source = Local(file);
			Check(fs::file_size(source) == v.at("size") && fs::last_write_time(source).time_since_epoch().count() == v.at("stamp"),
				"The asset changed outside the editor. Refresh before continuing.");
			nlohmann::ordered_json copy = v;
			copy["id"] = LS_UUID::Generate();
			fs::copy_file(source, Blob(copy));
			v = copy;
		}
	}
}

void ProjectHistory::ReplaceAsset(const std::string& path, const std::string& data)
{
	Check(started && !failed && recovery.is_null() && confirm.empty() && !actor, "Project history is unavailable.");
	Check(!app.scene->Playing() && !app.scene->Locked(), "Stop Play and finish prefab editing before replacing assets.");
	Check(FileSystemProperties::Instance()->CanUserWrite(path), "Choose a writable Library folder.");
	Check(!Drafts().contains(path), "Save or discard edits before replacing " + path);
	const std::filesystem::path file = Local(path);
	// Finish any preceding import, including script metadata, in its own history entry.
	if (imported)
		CheckDisk();
	else
		Capture(true);
	Protect(path);
	// A model also updates the textures that it imported, so undo needs their current pictures.
	const std::string generated = Utf8(FromUtf8(path).replace_extension()) + "_";
	std::vector<std::string> pictures;
	for (const std::pair<const std::string, nlohmann::ordered_json>& entry : disk)
	{
		if (Ember::ModelFile(path) && entry.first.starts_with(generated) && entry.first.ends_with(".png"))
			pictures.push_back(entry.first);
	}
	for (const std::string& picture : pictures)
		Protect(picture);
	const std::string original = GameFiles::Read(file);
	Check(disk.contains(path) && original == GameFiles::Read(Blob(disk.at(path))), "The asset changed. Refresh before replacing it.");
	if (data == original)
		return;

	// Reload only this asset. A full external refresh would discard its undo history.
	GameFiles::Replace(file, data);
	try
	{
		Reload({path});
	}
	catch (...)
	{
		GameFiles::Replace(file, original);
		Reload({path});
		throw;
	}
	Capture(true);
}

void ProjectHistory::TrackFile(Values& result, const fs::path& path, bool baseline)
{
	std::string key = Normalized(path);
	if (fs::is_directory(path))
	{
		result[key] = "folder";
		return;
	}
	if (!fs::is_regular_file(path) || path.extension() == L".tmp")
		return;
	int64_t stamp = fs::last_write_time(path).time_since_epoch().count();
	uint64_t size = fs::file_size(path);
	nlohmann::ordered_json old = Get(disk, key);
	if (old.is_object() && old.at("size") == size)
	{
		if (old.at("stamp") == stamp || (old.at("id") != "" && fs::exists(Blob(old)) && GameFiles::Read(path) == GameFiles::Read(Blob(old))))
		{
			result[key] = old;
			return;
		}
	}
	std::string ext = Utf8(path.extension());
	RESOURCE_TYPE type = ModuleResources::GetResourceType(ext.empty() ? ext : ext.substr(1));
	// Existing imported binaries need a copy only when moved or deleted.
	bool lazy = baseline &&
		(type == RESOURCE_TYPE::MODEL || type == RESOURCE_TYPE::TEXTURE || type == RESOURCE_TYPE::MESH ||
			(type == RESOURCE_TYPE::UNKNOWN && ext != ".meta"));
	Json file = {{"id", lazy ? "" : LS_UUID::Generate()}, {"stamp", stamp}, {"size", size}};
	if (!lazy)
		fs::copy_file(path, Blob(file));
	result[key] = file;
}

ProjectHistory::Values ProjectHistory::Files(bool baseline)
{
	Values result;
	for (ProjectFolder* root : FileSystemProperties::Instance()->AssetRoots())
	{
		const std::filesystem::path folder = FromUtf8(root->path);
		if (!fs::is_directory(folder) || Linked(folder))
		{
			continue;
		}
		for (std::filesystem::recursive_directory_iterator it = fs::recursive_directory_iterator(folder);
			it != fs::recursive_directory_iterator(); ++it)
		{
			if (Linked(it->path()))
			{
				it.disable_recursion_pending();
				continue;
			}
			TrackFile(result, it->path(), baseline);
		}
	}
	if (fs::exists("BuildSettings.json") && !Linked("BuildSettings.json"))
		TrackFile(result, "BuildSettings.json", baseline);
	return result;
}

ProjectHistory::Values ProjectHistory::Drafts() const
{
	Values result;
	for (const std::pair<const std::string, Authoring::Document>& pathEntry : Authoring::GetProject().Buffers())
	{
		const std::string& path = pathEntry.first;
		const Authoring::Document& d = pathEntry.second;
		if (d.Dirty())
			result[path] = d.text;
	}
	for (std::pair<const std::string, WindowCodeEditor::Tab>& pathEntry : code.tabs)
	{
		const std::string& path = pathEntry.first;
		WindowCodeEditor::Tab& tab = pathEntry.second;
		if (!tab.IsScript() && tab.fileDirty)
			result[path] = tab.Text();
	}
	return result;
}

void ProjectHistory::ResetScene()
{
	generation = app.scene->generation;
	scene = app.scene->Path(true);
	saved = objects = Scripts::Snapshot(app.scene->Authored());
	if (scene.empty())
		scene = "untitled-" + objects.at(0).at("UUID").get<std::string>();
	externalScene = fs::is_regular_file(scene) ? GameFiles::Read(scene) : "";
	declinedScene.reset();
	sceneDeleted = false;
	if (recovery.is_null())
	{
		RememberCursor();
		RememberScene(scene);
	}
}

bool ProjectHistory::Dirty() const
{
	return started && (sceneDeleted || objects != saved);
}

void ProjectHistory::CheckSettings(bool movingScenes) const
{
	if (!started)
		return;
	if (movingScenes)
		Check(!settings.dirty && !settings.saveFailed, "Finish editing project settings first.");
	nlohmann::ordered_json last = Get(disk, "BuildSettings.json");
	Check(last.is_null() ? !fs::exists("BuildSettings.json")
						 : fs::exists("BuildSettings.json") && GameFiles::Read("BuildSettings.json") == GameFiles::Read(Blob(last)),
		"BuildSettings.json has changed on disk. Reload it before saving.");
}

void ProjectHistory::CheckSave(const std::string& path)
{
	if (!started)
		return;
	if (path != scene)
		return;
	std::string data = fs::exists(Local(path)) ? GameFiles::Read(Local(path)) : "";
	Check(data == externalScene, "Scene changed outside Lightsteam. Refresh before saving " + path);
}

void ProjectHistory::RelocateScene(const std::string& from, const std::string& to)
{
	// An unsaved scene has no path outside history.
	const bool detach = to.starts_with("untitled-"), attach = from.starts_with("untitled-");
	if (scene == from || (!detach && !attach))
		app.scene->RelocateScene(attach ? "" : from, detach ? "" : to);
	if (scene == from)
	{
		scene = to;
		if (detach || attach)
		{
			sceneDeleted = detach;
			externalScene = attach && fs::is_regular_file(Local(to)) ? GameFiles::Read(Local(to)) : "";
			declinedScene.reset();
		}
	}
	if (target == from)
		target = to;
	for (nlohmann::ordered_json& stack : state["stacks"])
	{
		for (nlohmann::ordered_json& group : stack)
		{
			for (nlohmann::ordered_json& change : group["changes"])
			{
				if (change.at("kind") == "scene" && change.at("path") == from)
					change["path"] = to;
			}
		}
	}
	if (fs::exists(Projects::lastSceneFile) && GameFiles::Read(Projects::lastSceneFile) == from)
	{
		RememberScene(to);
	}
}

void ProjectHistory::ScenesMoved(const std::map<std::string, std::string>& paths)
{
	Perform([&]
	{
		for (const std::pair<const std::string, std::string>& fromEntry : paths)
		{
			const std::string& from = fromEntry.first;
			const std::string& to = fromEntry.second;
			RelocateScene(from, to);
			sceneMoves.push_back({{"kind", "sceneMove"}, {"path", to}, {"before", from}, {"after", to}});
		}
		settings.Load();
		Capture(true);
	});
}

void ProjectHistory::Saved(const std::string& path)
{
	if (!started || !SceneFormat::IsAssetPath(path))
		return;
	if (ember && (!background || runningBackground) && scene != path)
	{
		Ember::Conversation& chat = ember->chatSession.Current();
		if (ember->Working() && !chat.turns.empty())
			chat.turns.back().scenePath = path;
		if (chat.task && chat.task->generation == app.scene->generation)
			chat.task->scenePath = path;
	}
	if (scene != path)
	{
		if (scene.starts_with("untitled-"))
		{
			for (nlohmann::ordered_json& stack : state["stacks"])
			{
				for (nlohmann::ordered_json& group : stack)
				{
					for (nlohmann::ordered_json& c : group["changes"])
					{
						if (c.at("path") == scene)
							c["path"] = path;
					}
				}
			}
		}
		scene = path;
	}
	saved = Scripts::Snapshot(app.scene->Authored());
	externalScene = GameFiles::Read(Local(path));
	declinedScene.reset();
	sceneDeleted = false;
	RememberCursor();
	if (!runningBackground)
		RememberScene(path);
	if (!disk.contains(path))
		Reload({path});
	TrackFile(disk, Local(path), false);
	TrackFile(disk, Local(path + ".meta"), false);
	Log("Save scene", path);
	Save();
	StoreRecovery();
}

void ProjectHistory::StoreRecovery()
{
	if (runningBackground)
		return;
	if (!recovery.is_null() || closing)
		return;
	if (!Dirty() && drafts.empty())
	{
		fs::remove(recoveryFile);
		return;
	}
	Json snapshot = {{"path", scene}, {"drafts", drafts}};
	if (Dirty())
	{
		snapshot["objects"] = objects;
		snapshot["base"] = externalScene;
	}
	GameFiles::Replace(recoveryFile, snapshot.dump());
}

void ProjectHistory::Capture(bool force)
{
	if (!started || app.scene->Playing() || app.scene->editingPrefab || !recovery.is_null())
		return;
	// The whole visit to the object picker is one step.
	if (!force && !actor && Inspector::ObjectPicker::Instance().Trying())
		return;
	Json changes = Json::array();
	if (generation != app.scene->generation)
	{
		if (Dirty())
		{
			RevertCursor(scene);
			Save();
		}
		ResetScene();
		Log(app.scene->CurrentPath().empty() ? "New scene" : "Open scene", scene);
		StoreRecovery();
	}
	bool files = imported || force || watches.empty() || DiskChanged();
	if (!files)
	{
		nlohmann::ordered_json settingsValue = Get(disk, "BuildSettings.json");
		files = fs::exists("BuildSettings.json") != !settingsValue.is_null() ||
			(!settingsValue.is_null() && settingsValue.at("stamp") != fs::last_write_time("BuildSettings.json").time_since_epoch().count());
	}
	if (files)
	{
		ResetWatches();
		ResourceProperties& pool = *ResourceProperties::Instance();
		if (pool.requestFullFolderFileCheck || pool.requestFolderFileCheck)
		{
			for (const std::unique_ptr<ProjectFolder>& root : FileSystemProperties::Instance()->Roots())
			{
				app.resources->FolderFileCheck(root.get(), true);
			}
		}
		std::map<std::string, nlohmann::ordered_json> now = Files();
		Diff(changes, "file", disk, now);
		disk = std::move(now);
		imported = false;
	}
	for (nlohmann::ordered_json& move : sceneMoves)
	{
		changes.push_back(std::move(move));
	}
	sceneMoves.clear();
	std::map<std::string, nlohmann::ordered_json> buffers = Drafts();
	bool draftChanged = drafts != buffers;
	if (actor)
		Diff(changes, "draft", drafts, buffers);
	drafts = std::move(buffers);
	if (!force && !actor && (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0)) && changes.empty())
	{
		if (draftChanged)
			StoreRecovery();
		return;
	}
	ImGuiContext* ctx = ImGui::GetCurrentContext();
	if (!force && !actor && changes.empty() && !draftChanged && gesture.empty() && !ctx->ActiveIdPreviousFrame && !ctx->IO.MouseReleased[0] &&
		!ctx->IO.MouseReleased[1] && ctx->InputEventsTrail.empty() && !ctx->LastItemData.StatusFlags)
		return;
	nlohmann::ordered_json rows = Scripts::Snapshot(app.scene->Authored());
	SceneChanges(changes, scene, objects, rows);
	objects = std::move(rows);
	if (!changes.empty())
	{
		std::string label = OperationLabel(changes);
		if (!actor && ImGui::IsMouseDown(0) && gesture.empty())
			gesture = LS_UUID::Generate();
		Record(std::move(changes), label);
		StoreRecovery();
	}
	else if (draftChanged)
		StoreRecovery();
	if (!ImGui::IsMouseDown(0))
		gesture.clear();
}

void ProjectHistory::Task(const Ember::Conversation& chat, const Ember::Step& step, bool begin)
{
	if (begin && step.action == "procedure" && (!started || !recovery.is_null() || app.scene->editingPrefab || failed))
	{
		throw Ember::EditorIssue("Finish recovery or prefab editing and restore history before running a procedure.");
	}
	if (!started)
		return;
	if (!begin)
	{
		Perform([&]
		{
			Capture(!step.started || step.action == "import_asset");
		});
		actor = 0;
		action.clear();
		taskId.clear();
		taskLabel.clear();
		details = nullptr;
		return;
	}
	if (chat.turns.empty())
		return;
	size_t first = chat.task ? chat.task->first : chat.turns.size() - 1;
	if (step.action == "procedure" || ImGui::IsAnyItemActive())
		Capture(true);
	actor = chat.id;
	action = step.action;
	taskId = std::to_string(chat.archiveNumber) + "/" + std::to_string(first);
	taskLabel = chat.task ? chat.task->title : step.action;
	if (!chat.task && step.args.contains("path") && step.args.at("path").is_string())
	{
		taskLabel += " " + step.args.at("path").get<std::string>();
	}
	if (Ember::SensitiveText(taskLabel))
		taskLabel = action;
	std::string reason = chat.task
		? chat.task->title
		: (step.args.contains("reason") && step.args.at("reason").is_string() ? step.args.at("reason").get<std::string>() : std::string{});
	if (reason.empty())
		reason = taskLabel;
	if (Ember::SensitiveText(reason))
		reason = action;
	details = {{"chat", Ember::SensitiveText(chat.Label()) ? "Private" : chat.Label()}, {"model", chat.turns.back().modelName},
		{"reason", reason}, {"taskId", taskId}};
	if (!step.workerName.empty() && chat.task)
	{
		details["worker"] = step.workerName;
		const std::shared_ptr<Ember::Team>& team = chat.turns[chat.task->first].team;
		if (team)
		{
			if (Ember::Worker* worker = team->Find(step.workerName))
				details["model"] = worker->model;
		}
	}
}

void ProjectHistory::RollbackProcedure()
{
	if (!actor || action != "procedure" || generation != app.scene->generation)
	{
		throw Ember::EditorIssue("Procedure lost its history checkpoint. Inspect the scene before continuing.");
	}
	if (Scripts::Snapshot(app.scene->Authored()) != objects)
		ReplaceScene(scene, objects);
}

void ProjectHistory::CheckDisk()
{
	if (!started || app.scene->Playing() || app.scene->editingPrefab || !confirm.empty() || !recovery.is_null())
		return;
	ImGuiIO& io = ImGui::GetIO();
	bool gained = focused == false && !io.AppFocusLost;
	focused = !io.AppFocusLost;
	if (imported)
	{
		code.RefreshScripts();
		Capture(true);
		return;
	}
	if (gained || ImGui::GetTime() >= poll || DiskChanged())
	{
		poll = ImGui::GetTime() + 2;
		Refresh();
	}
}

void ProjectHistory::Refresh()
{
	if (app.scene->Playing())
		return;
	ResetWatches();
	std::map<std::string, nlohmann::ordered_json> now = Files(true);
	Json changes = Json::array();
	Diff(changes, "file", disk, now);
	std::set<std::string> paths;
	for (nlohmann::ordered_json& c : changes)
	{
		std::string path = c.at("path").get<std::string>();
		paths.insert(path);
		if (path.ends_with(".meta"))
			paths.insert(path.substr(0, path.size() - 5));
		else
		{
			Log(c.at("before").is_null() ? "Added" : c.at("after").is_null() ? "Removed" : "Modified", path, "External");
		}
	}
	if (!paths.empty())
	{
		Reload(paths);
		for (const std::string& path : paths)
		{
			if (path.ends_with(".prefab"))
				PrefabEditor::ScheduleRefresh();
		}
		paths.erase(scene);
		Invalidate(paths);
		disk = std::move(now);
		disk = Files();
		Save();
		Collect();
	}
	if (!SceneFormat::IsAssetPath(scene))
		return;
	std::string content = fs::exists(Local(scene)) ? GameFiles::Read(Local(scene)) : "";
	if (content == externalScene)
	{
		declinedScene.reset();
		return;
	}
	if (content == declinedScene || !confirm.empty())
		return;
	declinedScene = content;
	Log(content.empty() ? "Scene removed" : "Scene changed", scene, "External");
	Ask("Scene changed on disk",
		scene + " changed outside Lightsteam. Reload it and discard local edits? Cancel keeps the open scene. Use Save As to preserve it.",
		[this]
	{
		if (!app.scene->LoadScene(scene))
			throw std::runtime_error(app.scene->LastError());
		Invalidate({scene});
		ResetScene();
		Save();
		StoreRecovery();
	});
}

void ProjectHistory::Fail(const std::string& reason)
{
	error = reason;
	LOG(LOG_TYPE::ERRO, "History: %s", reason.c_str());
}

void ProjectHistory::Perform(std::function<void()> operation)
{
	try
	{
		operation();
	}
	catch (const std::exception& e)
	{
		Fail(e.what());
	}
}

void ProjectHistory::Begin()
{
	Perform([&]
	{
		if (failed)
			return;
		if (!started)
		{
			try
			{
				Load();
			}
			catch (...)
			{
				failed = true;
				throw;
			}
		}
		CheckDisk();
	});
}

void ProjectHistory::End()
{
	if (PrefabEditor::Finish(*app.scene))
		generation = app.scene->generation;
	Perform([&]
	{
		Capture(false);
	});
	Dialogs();
}

void ProjectHistory::PlayBoundary(ModuleScene& scene)
{
	// A scripted stop can happen without any mouse or keyboard event. The
	// previous gesture and the batch brought back from Play must undo separately.
	if (&scene != app.scene || !started || runningBackground)
		return;
	CaptureEdit();
}

void ProjectHistory::CaptureEdit()
{
	Perform([&]
	{
		Capture(true);
	});
	gesture.clear();
}

void ProjectHistory::ReplaceScene(const std::string& path, const Json& rows)
{
	std::string content = Json{{"GameObjects", rows}}.dump();
	std::set<std::string> selection;
	for (GameObject* object : EditorHierarchy::Selection())
	{
		selection.insert(object->uuid);
	}
	std::string file = path.starts_with("untitled-") ? "" : path;
	if (!file.empty())
		Local(file);
	if (!app.scene->LoadSnapshot(file, content))
		throw std::runtime_error(app.scene->LastError());
	generation = app.scene->generation;
	for (const std::string& id : selection)
	{
		if (GameObject* item = Scripts::Find(app.scene->Authored(), id))
			item->selected = true;
	}
	scene = path;
	objects = Scripts::Snapshot(app.scene->Authored());
}

std::set<std::string> ProjectHistory::ModelsUsing(const std::string& path) const
{
	std::set<std::string> models;
	const std::string name = Utf8(FromUtf8(path).filename());
	const std::string encoded = std::regex_replace(name, std::regex(" "), "%20");
	// The buffers and images of a .gltf lie beside it or in folders below it.
	for (ProjectFolder* folder = LibraryFiles::FindFolder(Utf8(FromUtf8(path).parent_path())); folder; folder = folder->parent)
	{
		for (const ProjectItem* item : folder->projectItem)
		{
			if (_stricmp(item->extension.c_str(), "gltf") != 0 || !fs::is_regular_file(Local(item->path)))
				continue;
			const std::string source = GameFiles::Read(Local(item->path));
			if (source.contains(name) || source.contains(encoded))
				models.insert(item->path);
		}
	}
	return models;
}

void ProjectHistory::ReimportModel(const std::string& path)
{
	ProjectFolder* folder = LibraryFiles::FindFolder(Utf8(FromUtf8(path).parent_path()));
	const ProjectItem* item = folder ? folder->GetFile(path) : nullptr;
	ResourceModel* model = item ? dynamic_cast<ResourceModel*>(library.FindResource(*item)) : nullptr;
	if (!model)
		return;
	try
	{
		MeshImporter::ReimportModel(*model);
		LOG(LOG_TYPE::SUCCESS, "Updated %s from its changed file.", path.c_str());
	}
	catch (const std::exception& e)
	{
		// A file that another program is still writing arrives again with its next change.
		LOG(LOG_TYPE::ERRO, "Cannot update %s. The last version stays in use. %s", path.c_str(), e.what());
	}
	// The import can add textures and materials beside the model.
	ProjectManager::FolderSystemUpdate(folder);
	app.resources->FolderFileCheck(folder);
}

void ProjectHistory::Reload(const std::set<std::string>& changes)
{
	if (changes.empty())
		return;
	std::set<std::string> paths = changes;
	for (const std::string& path : changes)
		paths.merge(ModelsUsing(path));
	ResourceProperties& pool = *ResourceProperties::Instance();
	FileSystemProperties& files = *FileSystemProperties::Instance();
	std::set<std::string> assets;
	std::vector<std::string> models; // Imported before, so they have to read their file again.
	bool scripts = false, render = false;
	for (std::string path : paths)
	{
		if (path == "BuildSettings.json")
		{
			if (!settings.dirty)
			{
				settings.loaded = false;
				settings.Load();
			}
			else
			{
				settings.dirty = false;
				settings.loaded = false;
				settings.Report("BuildSettings.json changed externally. Reload to discard local changes.", true);
				Fail("BuildSettings.json changed while you were editing settings. Use Retry loading to reload from disk.");
			}
			continue;
		}
		if (!files.IsAssetPath(path))
		{
			continue;
		}
		if (path.ends_with(".meta"))
			path.resize(path.size() - 5);
		assets.insert(path);
		std::string ext = Utf8(Local(path).extension());
		RESOURCE_TYPE type = ModuleResources::GetResourceType(ext.empty() ? ext : ext.substr(1));
		scripts |= type == RESOURCE_TYPE::SCRIPT;
		render |= type == RESOURCE_TYPE::MODEL || type == RESOURCE_TYPE::TEXTURE;
		// Renderers look up materials by ID, so new values can load without rebuilding the scene.
		if (type == RESOURCE_TYPE::MATERIAL && fs::is_regular_file(Local(path)))
		{
			std::vector<ResourceMaterial*> loaded = pool.GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL);
			std::vector<ResourceMaterial*>::iterator it = std::ranges::find_if(loaded, [&](ResourceMaterial* material)
			{
				return material->GetAssetsFile() == path;
			});
			if (it != loaded.end() && SameId(path, (*it)->GetUUID()))
			{
				(*it)->ImportToProject();
				(*it)->Reload();
				assets.erase(path);
			}
		}
		if (std::map<std::string, WindowCodeEditor::Tab>::iterator tab = code.tabs.find(path);
			tab != code.tabs.end() && !tab->second.IsScript())
		{
			WindowCodeEditor::Tab& doc = tab->second;
			if (doc.fileDirty)
				Fail("External change to " + path + ". Your unsaved buffer was kept. Resolve it before saving.");
			else if (!fs::is_regular_file(Local(path)))
				code.tabs.erase(tab);
			else
			{
				doc.editor.SetText(GameFiles::Read(Local(path)));
				doc.savedText = doc.Text();
				doc.modified = false;
				if (doc.kind == WindowCodeEditor::Tab::Kind::Json)
					doc.ValidateJson();
			}
		}
	}
	if (assets.empty())
		return;
	std::string view = library.currentFolder->path;
	library.dragged.clear();
	library.dropFolder = library.nextFolder = library.pasteFolder = nullptr;
	library.rename = {};
	library.newFileData = {};
	library.box.Reset();
	library.grid.clear();
	library.gridDirty = true;
	if (actor)
	{
		std::erase_if(library.selected, [](const std::string& path)
		{
			return !fs::exists(Local(path));
		});
	}
	else
		library.ClearSelection(false); // Keep the Inspector on the selected nodes.
	nlohmann::ordered_json rows = render ? Scripts::Snapshot(app.scene->Authored()) : Json{};
	if (render)
	{
		nlohmann::ordered_json blank = Json::array({{{"UUID", LS_UUID::Generate()}, {"Name", "Root"}, {"Components", Json::array()}}});
		ReplaceScene(scene, blank);
	}
	try
	{
		auto release = [&](Resource* res)
		{
			pool.resources.erase(res->GetUUID());
			library.thumbnails.Remove(res->GetUUID());
			res->CleanInstance();
			delete res;
		};
		auto refresh = [&](auto& self, ProjectFolder& folder) -> void
		{
			std::erase_if(folder.projectItem, [&](ProjectItem* item)
			{
				if (!assets.contains(item->path))
					return false;
				if (Resource* res = library.FindResource(*item))
				{
					if (ResourceModel* model = dynamic_cast<ResourceModel*>(res))
					{
						// A change to the .meta alone leaves the imported geometry valid.
						if (paths.contains(item->path) && fs::exists(Local(item->path)))
							models.push_back(item->path);
						for (ResourceMesh* mesh : model->meshes)
						{
							release(mesh);
						}
					}
					std::string cache = res->GetProjectFile();
					if (fs::exists(Local(item->path)) && !cache.empty() && cache.starts_with("Project/") && !cache.contains("..") &&
						!cache.contains(':') && !cache.contains('\\') && res->GetType() != RESOURCE_TYPE::MODEL &&
						!IsEditorDocument(res->GetType()) && cache.contains(res->GetUUID()))
					{
						if (res->GetType() == RESOURCE_TYPE::MATERIAL || res->GetType() == RESOURCE_TYPE::SHADER ||
							res->GetType() == RESOURCE_TYPE::SKYBOX || res->GetType() == RESOURCE_TYPE::RENDER_TEXTURE ||
							res->GetType() == RESOURCE_TYPE::RENDER_PROFILE || res->GetType() == RESOURCE_TYPE::LIGHTING ||
							res->GetType() == RESOURCE_TYPE::TEXTURE)
							app.resources->ImportFile(res);
					}
					release(res);
				}
				delete item;
				return true;
			});
			std::erase_if(folder.children, [&](ProjectFolder* child)
			{
				if (!assets.contains(child->path) || fs::exists(Local(child->path)))
					return false;
				// Release the resources inside before their folder disappears.
				self(self, *child);
				delete child;
				return true;
			});
			ProjectManager::FolderSystemUpdate(&folder);
			for (ProjectFolder* child : folder.children)
			{
				if (std::ranges::any_of(assets, [&](const std::string& path)
				{
					return LibraryFiles::Contains(child->path, path);
				}))
				{
					self(self, *child);
				}
			}
		};
		ProjectFolder* viewRoot = files.RootOf(view);
		library.currentFolder = files.currentFolder = viewRoot;
		std::set<ProjectFolder*> changedRoots;
		for (const std::string& path : assets)
		{
			changedRoots.insert(files.RootOf(path));
		}
		for (ProjectFolder* root : changedRoots)
		{
			refresh(refresh, *root);
		}
		// Stay in the same folder, or in its closest remaining parent.
		for (ProjectFolder* folder = viewRoot; folder;)
		{
			library.currentFolder = folder;
			std::vector<ProjectFolder*>::iterator next = std::ranges::find_if(folder->children, [&](ProjectFolder* child)
			{
				return LibraryFiles::Contains(child->path, view);
			});
			folder = next == folder->children.end() ? nullptr : *next;
		}
		if (library.currentFolder->path != view)
		{
			library.search.clear();
			library.scrollToTop = library.revealCurrent = true;
		}
		files.currentFolder = library.currentFolder;
		for (ProjectFolder* root : changedRoots)
		{
			app.resources->FolderFileCheck(root, true);
		}
		for (const std::string& path : models)
		{
			ReimportModel(path);
		}
		if (scripts)
		{
			const Authoring::Result result = code.RefreshScripts();
			Check(result.ok, result.Message());
		}
	}
	catch (...)
	{
		if (render)
			ReplaceScene(scene, rows);
		throw;
	}
	if (render)
	{
		ReplaceScene(scene, rows);
	}
}

void ProjectHistory::SetDraft(const std::string& path, const Json& value)
{
	const fs::path file = Local(path);
	Authoring::Project& project = Authoring::GetProject();
	if (project.Buffers().contains(path))
	{
		const Authoring::Document& doc = project.Buffers().at(path);
		const Authoring::Result result = project.Edit(path, doc.revision, value.is_null() ? doc.disk : value.get<std::string>());
		Check(result.ok, result.Message());
		return;
	}
	if (value.is_null())
	{
		code.tabs.erase(path);
		return;
	}
	if (!code.tabs.contains(path))
	{
		const std::string extension = Utf8(file.extension());
		const RESOURCE_TYPE type = ModuleResources::GetResourceType(extension.empty() ? extension : extension.substr(1));
		if (type == RESOURCE_TYPE::SHADER)
		{
			const Json meta = Json::parse(GameFiles::Read(Local(path + ".meta")));
			code.OpenShader(meta.at("UUID"));
			Check(code.tabs.contains(path), "Cannot reopen the shader draft for " + path);
		}
		else
			code.DocumentTab(path);
	}
	WindowCodeEditor::Tab& tab = code.tabs.at(path);
	tab.editor.SetText(value.get<std::string>());
	tab.fileDirty = true;
}

void ProjectHistory::Write(const Values& values)
{
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : values)
	{
		const std::string& path = pathEntry.first;
		const nlohmann::ordered_json& value = pathEntry.second;
		std::filesystem::path file = Local(path);
		if (value.is_object())
		{
			Check(
				fs::is_regular_file(Blob(value)) && fs::file_size(Blob(value)) == value.at("size"), "Recovery data is unavailable for " + path);
		}
	}
	for (std::reverse_iterator<std::map<std::string, nlohmann::ordered_json>::const_iterator> it = values.rbegin(); it != values.rend(); ++it)
	{
		if (it->second.is_null())
		{
			std::filesystem::path file = Local(it->first);
			if (fs::exists(file))
				fs::remove(file);
		}
	}
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : values)
	{
		const std::string& path = pathEntry.first;
		const nlohmann::ordered_json& value = pathEntry.second;
		std::filesystem::path file = Local(path);
		if (value == "folder")
			fs::create_directories(file);
		else if (!value.is_null())
		{
			GameFiles::Replace(file, GameFiles::Read(Blob(value)));
			fs::last_write_time(file, fs::file_time_type(fs::file_time_type::duration(value.at("stamp").get<int64_t>())));
		}
	}
}

ProjectHistory::Values ProjectHistory::Contents(const std::vector<std::string>& paths) const
{
	Values result;
	auto add = [&](const fs::path& file)
	{
		const std::string path = Normalized(file);
		Check(!Linked(file), "Linked files and folders cannot be deleted from the Library: " + path);
		const nlohmann::ordered_json value = Get(disk, path);
		Check(!value.is_null(), "History does not track " + path + ". Remove it in Explorer first.");
		result[path] = value;
	};
	for (const std::string& path : paths)
	{
		Check(FileSystemProperties::Instance()->IsAssetPath(path) && !path.ends_with(".meta"), "Select a project asset.");
		const std::filesystem::path source = Local(path);
		Check(fs::exists(source), "Missing asset: " + path);
		add(source);
		if (!fs::is_directory(source))
		{
			if (fs::exists(Local(path + ".meta")))
				add(Local(path + ".meta"));
			continue;
		}
		for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(source))
		{
			add(entry.path());
		}
	}
	return result;
}

std::string ProjectHistory::Review(const std::string& path)
{
	Check(FileSystemProperties::Instance()->IsAssetPath(path) && !path.ends_with(".meta") && fs::is_regular_file(Local(path)),
		"Select a project asset.");
	Check(!Drafts().contains(path), "Save or discard edits before deleting " + path);
	return Review(path, {{path, "file"}, {path + ".meta", "file"}});
}

std::string ProjectHistory::Review(const std::vector<std::string>& paths)
{
	const std::map<std::string, nlohmann::ordered_json> files = Contents(paths);
	std::string title = Describe(paths.front(), files);
	if (paths.size() > 1)
	{
		title = std::to_string(paths.size()) + " items";
	}
	std::string result = Review(title, files);
	if (paths.size() > 1)
	{
		result += "\n\nSelected items:";
		for (const std::string& path : paths)
		{
			result += "\n  " + Describe(path, files);
		}
	}
	std::string unsaved;
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : Drafts())
	{
		const std::string& path = pathEntry.first;
		if (files.contains(path))
			unsaved += "\n  " + path;
	}
	if (!unsaved.empty())
		result += "\n\nThese files have unsaved changes. Only Undo can bring those changes back:" + unsaved;
	if (files.contains(scene))
		result += "\n\n" + scene + " is open. It will stay open as an unsaved scene.";
	return result;
}

ProjectHistory::UsageResults ProjectHistory::FindUsages(const std::string& path) const
{
	Check(FileSystemProperties::Instance()->CanUserRead(path) && !path.ends_with(".meta") && fs::is_regular_file(CheckedPath(path)),
		"Choose a readable Library asset.");
	Values files = {{path, "file"}};
	const std::string meta = path + ".meta";
	if (fs::is_regular_file(CheckedPath(meta)))
		files[meta] = "file";
	return References(files, false);
}

ProjectHistory::UsageResults ProjectHistory::References(const Values& files, bool deleting) const
{
	FileSystemProperties* folders = FileSystemProperties::Instance();
	std::set<std::string> ids;
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : files)
	{
		const std::string& path = pathEntry.first;
		const nlohmann::ordered_json& value = pathEntry.second;
		if (SceneFormat::IsAssetPath(path))
			ids.insert(path);
		if (!path.ends_with(".meta"))
			continue;
		const nlohmann::ordered_json meta = Json::parse(GameFiles::Read(deleting ? Local(path) : CheckedPath(path)), nullptr, false);
		if (!meta.is_object())
			continue;
		if (const std::string id = meta.value("UUID", ""); !id.empty())
			ids.insert(id);
		if (!meta.contains("Model Meshes"))
			continue;
		for (const nlohmann::ordered_json& mesh : meta.at("Model Meshes"))
		{
			if (const std::string id = mesh.at("Uuid").get<std::string>(); !id.empty())
				ids.insert(id);
		}
	}
	Check(deleting || !ids.empty(), "This asset has no stored ID. Refresh Assets and try again.");
	auto refers = [&](auto& self, const Json& data) -> bool
	{
		if (data.is_string())
			return ids.contains(data.get_ref<const std::string&>());
		if (data.is_structured())
		{
			for (const nlohmann::ordered_json& v : data)
			{
				if (self(self, v))
					return true;
			}
		}
		return false;
	};
	UsageResults results;
	auto inspect = [&](const std::string& path, const Json& rows, bool current)
	{
		std::map<std::string, std::string> objectPaths;
		for (const nlohmann::ordered_json& row : rows)
		{
			const std::string object = row.value("UUID", "");
			std::string name = row.value("Name", "");
			if (!deleting && row.contains("Parent_UUID"))
			{
				const std::map<std::string, std::string>::iterator parent = objectPaths.find(row.at("Parent_UUID").get<std::string>());
				if (parent != objectPaths.end())
					name = parent->second + " / " + name;
				objectPaths[object] = name;
			}
			auto add = [&](const std::string& component)
			{
				results.matches.push_back({path, object, name + " / " + component, current});
			};
			if (row.contains("Prefab") && ids.contains(row.at("Prefab").at("Asset").get<std::string>()))
			{
				add("Prefab");
			}
			if (row.contains("Lighting") && ids.contains(row.at("Lighting").get<std::string>()))
			{
				add("Lighting");
			}
			if (row.contains("PostProcessing") && ids.contains(row.at("PostProcessing").get<std::string>()))
			{
				add("Post-Processing");
			}
			for (const nlohmann::ordered_json& component : row.at("Components"))
			{
				if (!refers(refers, component))
					continue;
				add(ComponentTypeToString(component.at("Type").get<CO_TYPE>()));
			}
		}
	};
	GameObject* authored = app.scene->Authored();
	std::string active = deleting ? scene : app.scene->Path(true);
	if (!deleting && app.scene->editingPrefab)
	{
		Resource* prefab = ResourceProperties::Instance()->Find<Resource>(authored->uuid.c_str());
		active = prefab ? prefab->GetAssetsFile() : "";
	}
	if (!files.contains(active) && (deleting || active.empty() || folders->CanUserRead(active)))
	{
		inspect(active, Scripts::Snapshot(authored), true);
	}

	auto read = [&](const fs::path& path, const std::string& file, bool hierarchy)
	{
		const size_t start = results.matches.size();
		try
		{
			const nlohmann::ordered_json data = Json::parse(GameFiles::Read(path));
			if (hierarchy)
				inspect(file, data.at("GameObjects"), false);
			else if (refers(refers, data))
				results.matches.push_back({file});
		}
		catch (const std::exception&)
		{
			if (deleting)
				throw;
			results.matches.resize(start);
			results.unreadable.push_back(file);
		}
	};
	for (ProjectFolder* root : folders->AssetRoots())
	{
		const std::filesystem::path folder = FromUtf8(root->path);
		if (!fs::is_directory(folder) || Linked(folder) || (!deleting && !root->CanUserRead()))
		{
			continue;
		}
		for (std::filesystem::recursive_directory_iterator it = fs::recursive_directory_iterator(folder);
			it != fs::recursive_directory_iterator(); ++it)
		{
			const std::string file = Normalized(it->path());
			if (Linked(it->path()) || (!deleting && !folders->CanUserRead(file)))
			{
				it.disable_recursion_pending();
				continue;
			}
			if (files.contains(file) || (!deleting && file == active) || !it->is_regular_file())
				continue;
			const std::string ext = Utf8(it->path().extension());
			if (ext.empty())
				continue;
			const RESOURCE_TYPE type = ModuleResources::GetResourceType(ext.substr(1));
			if (type == RESOURCE_TYPE::SCENE || type == RESOURCE_TYPE::PREFAB)
			{
				read(it->path(), file, true);
			}
			else if (type == RESOURCE_TYPE::MATERIAL || type == RESOURCE_TYPE::AUDIO_PLAYLIST || type == RESOURCE_TYPE::SKYBOX ||
				type == RESOURCE_TYPE::RENDER_PROFILE || type == RESOURCE_TYPE::LIGHTING)
			{
				read(it->path(), file, false);
			}
			else if (!deleting &&
				(type == RESOURCE_TYPE::RENDER_TEXTURE || type == RESOURCE_TYPE::UI_ATLAS || type == RESOURCE_TYPE::UI_ANIMATION ||
					type == RESOURCE_TYPE::ANIMATION_DATA))
			{
				read(it->path(), file, false);
			}
		}
	}
	if (fs::exists("BuildSettings.json") && (deleting || !Linked("BuildSettings.json")))
	{
		read(Local("BuildSettings.json"), "BuildSettings.json", false);
	}
	return results;
}

std::string ProjectHistory::Review(const std::string& title, const Values& files)
{
	std::set<std::string> hits;
	for (const ProjectHistory::Usage& usage : References(files, true).matches)
	{
		std::string label = usage.path == "BuildSettings.json" ? "Build Settings" : usage.path;
		if (usage.current)
			label += " (open)";
		if (!usage.label.empty())
			label += " / " + usage.label;
		hits.insert(std::move(label));
	}
	std::string result = "Move " + title + " to Pending Deletions?";
	if (!hits.empty())
	{
		result += "\n\nReferences will appear as missing until restored or reassigned:";
		for (const std::string& hit : hits)
		{
			result += "\n  " + hit;
		}
	}
	else
		result += "\nNo serialized references found.";
	return result + "\nRuntime lookups in code may still depend on this asset.";
}

void ProjectHistory::RequestDelete(const std::vector<std::string>& paths)
{
	Perform([&]
	{
		Check(!app.scene->editingPrefab, "Return to the scene before deleting project assets.");
		Check(started, "Project history is unavailable.");
		Check(!paths.empty(), "Select a project asset.");
		Capture(true);
		std::string review = Review(paths);
		std::map<std::string, nlohmann::ordered_json> original = Contents(paths);
		Ask("Delete asset", review, [this, paths, review, original]
		{
			Capture(true);
			Check(Contents(paths) == original && Review(paths) == review, "Asset or references changed. Review deletion again.");
			Delete(paths);
		});
	});
}

void ProjectHistory::Delete(const std::string& path)
{
	Check(started, "Project history is unavailable.");
	Check(!app.scene->Playing(), "Stop Play before deleting assets.");
	Review(path);
	Delete(std::vector<std::string>{path});
}

void ProjectHistory::Delete(const std::vector<std::string>& paths)
{
	Check(started, "Project history is unavailable.");
	Check(!app.scene->Playing(), "Stop Play before deleting assets.");
	Capture(true);
	for (const std::string& path : paths)
	{
		Protect(path);
		Protect(path + ".meta");
	}
	const std::map<std::string, nlohmann::ordered_json> files = Contents(paths);
	std::set<std::string> changed;
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : files)
	{
		const std::string& path = pathEntry.first;
		const nlohmann::ordered_json& value = pathEntry.second;
		Check(!value.is_object() || GameFiles::Read(Local(path)) == GameFiles::Read(Blob(value)), "File changed. Refresh first.");
		changed.insert(path);
	}
	Values unsaved;
	for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : Drafts())
	{
		const std::string& path = pathEntry.first;
		const nlohmann::ordered_json& text = pathEntry.second;
		if (files.contains(path))
			unsaved[path] = text;
	}

	std::vector<Json> rows;
	std::vector<std::pair<fs::path, fs::path>> moved;
	try
	{
		for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : unsaved)
		{
			const std::string& path = pathEntry.first;
			SetDraft(path, nullptr);
		}
		for (const std::string& path : paths)
		{
			Values contents;
			for (const std::pair<const std::string, nlohmann::ordered_json>& fileEntry : files)
			{
				const std::string& file = fileEntry.first;
				const nlohmann::ordered_json& value = fileEntry.second;
				if (LibraryFiles::Contains(path, file) || file == path + ".meta")
					contents[file] = value;
			}
			Json row = {
				{"id", LS_UUID::Generate()}, {"path", path}, {"time", Date()}, {"actor", actor ? "Ember" : "User"}, {"files", contents}};
			const std::filesystem::path folder = TrashFolder(row);
			Check(fs::create_directory(folder), "Cannot reserve a trash folder.");
			rows.push_back(row);
			GameFiles::Write(folder / "manifest" / "entry.json", row.dump(2));
			fs::create_directory(folder / "files");
			// Renaming a folder moves its whole tree at once.
			for (const std::string& source : {path, path + ".meta"})
			{
				if (!contents.contains(source))
					continue;
				const std::filesystem::path staged = Staged(row, source);
				fs::rename(Local(source), staged);
				moved.emplace_back(Local(source), staged);
			}
		}
		Reload(changed);
	}
	catch (...)
	{
		for (std::reverse_iterator<std::vector<std::pair<std::filesystem::path, std::filesystem::path>>::iterator> it = moved.rbegin();
			it != moved.rend(); ++it)
		{
			fs::rename(it->second, it->first);
		}
		for (const nlohmann::ordered_json& row : rows)
		{
			RemoveStaged(row);
		}
		Reload(changed);
		for (const std::pair<const std::string, nlohmann::ordered_json>& pathEntry : unsaved)
		{
			const std::string& path = pathEntry.first;
			const nlohmann::ordered_json& text = pathEntry.second;
			SetDraft(path, text);
		}
		throw;
	}

	Json changes = Json::array();
	Diff(changes, "draft", unsaved, {});
	Diff(changes, "file", files, {});
	for (const nlohmann::ordered_json& row : rows)
	{
		state["pending"][row.at("id").get<std::string>()] = row;
		Diff(changes, "pending", {}, {{row.at("path").get<std::string>(), row}});
	}
	if (files.contains(scene))
	{
		const std::string from = scene;
		const std::string to = "untitled-" + objects.at(0).at("UUID").get<std::string>();
		RelocateScene(from, to);
		changes.push_back({{"kind", "sceneMove"}, {"path", from}, {"before", from}, {"after", to}});
	}
	for (const std::string& path : changed)
	{
		disk.erase(path);
	}
	drafts = Drafts();
	Record(std::move(changes), "Delete " + (paths.size() == 1 ? paths.front() : std::to_string(paths.size()) + " items"));
	StoreRecovery();
}

void ProjectHistory::Restore(const std::string& id)
{
	nlohmann::ordered_json row = state.at("pending").at(id);
	std::string path = row.at("path").get<std::string>();
	std::filesystem::path side = Local(path + ".meta");
	std::map<std::string, nlohmann::ordered_json> values = PendingFiles(row);
	std::map<std::string, nlohmann::ordered_json>::iterator meta = values.find(path + ".meta");
	const bool sameMeta = meta != values.end() && fs::exists(side) && GameFiles::Read(side) == GameFiles::Read(Blob(meta->second));
	Check(!fs::exists(Local(path)) && (!fs::exists(side) || sameMeta), "Restore blocked. A file already uses " + path);
	if (sameMeta)
		values.erase(meta);
	for (std::filesystem::path parent = Local(path).parent_path(); !fs::exists(parent); parent = parent.parent_path())
	{
		values[Normalized(parent)] = "folder";
	}
	std::set<std::string> changed;
	for (std::pair<const std::string, nlohmann::ordered_json>& fileEntry : values)
	{
		const std::string& file = fileEntry.first;
		changed.insert(file);
	}
	try
	{
		Write(values);
		Reload(changed);
	}
	catch (...)
	{
		Values rollback;
		for (std::pair<const std::string, nlohmann::ordered_json>& fileEntry : values)
		{
			const std::string& file = fileEntry.first;
			rollback[file] = nullptr;
		}
		Write(rollback);
		throw;
	}
	disk.insert(values.begin(), values.end());
	state["pending"].erase(id);
	Json changes = Json::array();
	Diff(changes, "file", {}, values);
	Diff(changes, "pending", {{path, row}}, {});
	Record(std::move(changes), "Restore " + path);
	SyncTrash(Json{{id, row}}, Json::object());
}

void ProjectHistory::Purge(const std::string& id)
{
	nlohmann::ordered_json row = state.at("pending").at(id);
	std::string path = row.at("path").get<std::string>();
	std::vector<Json> metadata;
	std::set<std::string> uuids, affected;
	for (std::pair<const std::string, nlohmann::ordered_json>& fileEntry : PendingFiles(row))
	{
		const std::string& file = fileEntry.first;
		nlohmann::ordered_json& value = fileEntry.second;
		affected.insert(file);
		if (!file.ends_with(".meta"))
			continue;
		nlohmann::ordered_json meta = Json::parse(GameFiles::Read(Blob(value)), nullptr, false);
		if (!meta.is_object())
			continue;
		if (std::string uuid = meta.value("UUID", ""); !uuid.empty())
			uuids.insert(uuid);
		metadata.push_back(std::move(meta));
	}
	for (nlohmann::ordered_json& stack : state.at("stacks"))
	{
		for (nlohmann::ordered_json& group : stack)
		{
			for (nlohmann::ordered_json& c : group.at("changes"))
			{
				std::string file = c.at("path").get<std::string>();
				if (c.at("kind") != "file" || !file.ends_with(".meta"))
					continue;
				for (const char* key : {"before", "after"})
				{
					if (c.at(key).is_object())
					{
						nlohmann::ordered_json side = Json::parse(GameFiles::Read(Blob(c.at(key))), nullptr, false);
						if (side.is_object() && uuids.contains(side.value("UUID", "")))
						{
							affected.insert(file);
							affected.insert(file.substr(0, file.size() - 5));
						}
					}
				}
			}
		}
	}
	Invalidate(affected);
	state["pending"].erase(id);
	Save();
	SyncTrash(Json{{id, row}}, Json::object());
	auto cleanCache = [](const std::string& name)
	{
		std::filesystem::path file = FromUtf8(name);
		std::string parent = Normalized(file.parent_path());
		if (parent != PROJECT_MODELS && parent != PROJECT_MESHES && parent != PROJECT_MATERIALS && parent != PROJECT_SHADERS &&
			parent != PROJECT_TEXTURES)
			return;
		if (!ValidId(Utf8(file.stem())) || Linked("Project") || Linked(file.parent_path()) || Linked(file))
			return;
		for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
		{
			Resource*& res = idEntry.second;
			if (res && res->GetProjectFile() == name)
				return;
		}
		if (fs::is_regular_file(file))
			fs::remove(file);
	};
	for (nlohmann::ordered_json& meta : metadata)
	{
		cleanCache(meta.value("Project Filepath", ""));
		if (!meta.contains("Model Meshes"))
			continue;
		for (nlohmann::ordered_json& mesh : meta.at("Model Meshes"))
		{
			cleanCache(mesh.value("Project Path", ""));
		}
	}
	Collect();
	Log("Permanently deleted", path);
}

const ProjectHistory::Json* ProjectHistory::Next(int chat, bool redo) const
{
	std::string key = std::to_string(chat);
	if (!started || !state.at("stacks").contains(key))
		return nullptr;
	const nlohmann::ordered_json& stack = state.at("stacks").at(key);
	if (redo)
	{
		for (const nlohmann::ordered_json& item : stack)
		{
			if (!item.at("applied").get<bool>())
				return &item;
		}
	}
	else
	{
		for (nlohmann::ordered_json::const_reverse_iterator it = stack.rbegin(); it != stack.rend(); ++it)
		{
			if (it->at("applied").get<bool>())
				return &*it;
		}
	}
	return nullptr;
}

void ProjectHistory::Request(int chat, bool redo)
{
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	if (picker.IsOpen())
	{
		picker.Finish([this, chat, redo]
		{
			Request(chat, redo);
		});
		return;
	}
	Perform([&]
	{
		Check(!app.scene->Playing() && !app.scene->Locked(), "Stop Play and finish prefab editing before using history.");
		const nlohmann::ordered_json* group = Next(chat, redo);
		if (!group)
			return;
		for (const nlohmann::ordered_json& c : group->at("changes"))
		{
			if (c.at("kind") == "scene" && c.at("path") != scene)
			{
				std::string path = c.at("path").get<std::string>();
				Check(!path.starts_with("untitled-"), "The unsaved scene is no longer available.");
				nlohmann::ordered_json id = group->at("id");
				Ask("Open affected scene", "Open " + path + " to " + (redo ? "redo " : "undo ") + group->value("label", "") + "?", [=, this]
				{
					Check(!Dirty(), "Save the current scene before switching.");
					Check(Next(chat, redo) && Next(chat, redo)->at("id") == id, "History changed. Try again.");
					Local(path);
					OpenTarget(path);
					Replay(chat, redo);
				});
				return;
			}
		}
		Replay(chat, redo);
	});
}

void ProjectHistory::Replay(int chat, bool redo)
{
	const nlohmann::ordered_json* group = Next(chat, redo);
	Check(group && !app.scene->Playing() && !app.scene->Locked(), "History is unavailable.");
	nlohmann::ordered_json currentRows = Scripts::Snapshot(app.scene->Authored());
	nlohmann::ordered_json rows = currentRows;
	nlohmann::ordered_json bins = state.at("pending");
	std::map<std::string, nlohmann::ordered_json> buffers = Drafts();
	std::map<std::string, nlohmann::ordered_json> oldBuffers = buffers;
	Values writes, rollback;
	std::set<std::string> paths, changedDrafts;
	const nlohmann::ordered_json& list = group->at("changes");
	const char* src = redo ? "before" : "after";
	const char* dest = redo ? "after" : "before";
	std::vector<std::pair<std::string, std::string>> moves;
	std::map<std::string, Json> otherScenes;
	std::map<std::string, std::string> originals;
	for (size_t i = 0; i < list.size(); ++i)
	{
		const nlohmann::ordered_json& c = list.at(redo ? i : list.size() - 1 - i);
		std::string path = c.at("path").get<std::string>();
		const nlohmann::ordered_json& a = c.at(src);
		const nlohmann::ordered_json& b = c.at(dest);
		std::string conflict = "Conflict at " + path + ". A later edit would be lost. Resolve it first.";
		if (c.at("kind") == "scene")
		{
			if (path != scene && !otherScenes.contains(path))
			{
				Check(SceneFormat::IsAssetPath(path), conflict);
				originals[path] = GameFiles::Read(Local(path));
				otherScenes[path] = Json::parse(originals[path]).at("GameObjects");
			}
			nlohmann::ordered_json& data = path == scene ? rows : otherScenes[path];
			nlohmann::ordered_json::iterator it = std::ranges::find_if(data, [&](nlohmann::ordered_json& row)
			{
				return row.at("UUID") == c.at("uuid");
			});
			if (c.contains("beforeOrder"))
			{
				const nlohmann::ordered_json& from = c.at(std::string(src) + "Order");
				const nlohmann::ordered_json& to = c.at(std::string(dest) + "Order");
				std::set<std::string> ids = from.get<std::set<std::string>>();
				std::vector<size_t> positions;
				Values siblings;
				for (size_t j = 0; j < data.size(); ++j)
				{
					std::string id = data[j].at("UUID").get<std::string>();
					if (!ids.contains(id))
						continue;
					Check(from.at(positions.size()) == id && data[j].at("Parent_UUID") == c.at("uuid"), conflict);
					positions.push_back(j);
					siblings[id] = data[j];
				}
				Check(positions.size() == from.size(), conflict);
				for (size_t j = 0; j < positions.size(); ++j)
				{
					data[positions[j]] = siblings.at(to.at(j).get<std::string>());
				}
			}
			if (a.is_null())
			{
				Check(it == data.end(), conflict);
				uint64_t pos = (std::min)(data.size(), c.at(std::string(dest) + "Index").get<size_t>());
				data.insert(data.begin() + pos, b);
			}
			else
			{
				Check(it != data.end(), conflict);
				if (b.is_null())
				{
					Check(*it == a, conflict);
					data.erase(it);
				}
				else
				{
					nlohmann::ordered_json updated = Merge(*it, a, b, path + "/" + a.value("Name", ""));
					if (a.value("Parent_UUID", "") != b.value("Parent_UUID", ""))
					{
						data.erase(it);
						data.insert(data.begin() + (std::min)(data.size(), c.at(std::string(dest) + "Index").get<size_t>()), updated);
					}
					else
						*it = std::move(updated);
				}
			}
		}
		else if (c.at("kind") == "sceneMove")
		{
			moves.emplace_back(a.get<std::string>(), b.get<std::string>());
		}
		else if (c.at("kind") == "pending")
		{
			std::string id = (a.is_null() ? b : a).at("id").get<std::string>();
			Check(a.is_null() ? !bins.contains(id) : bins.contains(id) && bins.at(id) == a, conflict);
			if (b.is_null())
				bins.erase(id);
			else
				bins[id] = b;
		}
		else if (c.at("kind") == "draft")
		{
			Check(Get(buffers, path) == a, conflict);
			changedDrafts.insert(path);
			if (b.is_null())
				buffers.erase(path);
			else
				buffers[path] = b;
		}
		else
		{
			Check(c.at("kind") == "file", "Unknown operation.");
			std::filesystem::path file = Local(path);
			if (!writes.contains(path))
			{
				Check(Get(disk, path) == a, conflict);
				if (a.is_null())
					Check(!fs::exists(file), conflict);
				else if (a == "folder")
					Check(fs::is_directory(file), conflict);
				else
					Check(fs::is_regular_file(file) && GameFiles::Read(file) == GameFiles::Read(Blob(a)), conflict);
				rollback[path] = a;
			}
			else
				Check(writes.at(path) == a, conflict);
			paths.insert(path);
			writes[path] = b;
		}
	}
	for (const std::string& path : paths)
	{
		Check(!oldBuffers.contains(path) || changedDrafts.contains(path), "Unsaved changes in " + path);
		Check(path != "BuildSettings.json" || !settings.dirty, "Finish editing project settings first.");
	}
	auto validate = [](Json& data)
	{
		// Keep children with their parent even after a reparent moved a whole subtree.
		std::map<std::string, std::vector<size_t>> children;
		for (size_t i = 1; i < data.size(); ++i)
		{
			children[data.at(i).value("Parent_UUID", "")].push_back(i);
		}
		Json ordered = Json::array();
		std::set<std::string> visited;
		auto visit = [&](auto& self, size_t index) -> void
		{
			const nlohmann::ordered_json& row = data.at(index);
			std::string id = row.at("UUID").get<std::string>();
			Check(visited.insert(id).second, "Invalid parent cycle.");
			ordered.push_back(row);
			for (uint64_t child : children[id])
			{
				self(self, child);
			}
		};
		visit(visit, 0);
		Check(data.size() == ordered.size(), "Conflict: a later edit depends on an object this operation removes.");
		SceneFormat::Validate({{"GameObjects", ordered}}, false);
		data = std::move(ordered);
	};
	validate(rows);
	for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : otherScenes)
	{
		nlohmann::ordered_json& data = pathEntry.second;
		validate(data);
	}
	std::map<std::string, nlohmann::ordered_json> previous = disk;
	nlohmann::ordered_json pendingBefore = state.at("pending");
	nlohmann::ordered_json id = group->at("id");
	std::string label = group->value("label", "");
	if (chat &&
		std::ranges::any_of(paths, [](const std::string& p)
	{
		return p.ends_with(".cs");
	}))
	{
		Authoring::GetProject().DeferPublication();
	}
	try
	{
		for (const std::string& path : changedDrafts)
		{
			if (oldBuffers.contains(path))
				SetDraft(path, nullptr);
		}
		Write(writes);
		Reload(paths);
		if (rows != currentRows)
			ReplaceScene(scene, rows);
		for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : otherScenes)
		{
			const std::string& path = pathEntry.first;
			nlohmann::ordered_json& data = pathEntry.second;
			GameFiles::Replace(Local(path), Json{{"GameObjects", data}}.dump(4));
		}
		for (const std::string& path : changedDrafts)
		{
			if (buffers.contains(path))
				SetDraft(path, buffers.at(path));
		}
		for (std::pair<const std::string, nlohmann::ordered_json>& pathEntry : writes)
		{
			const std::string& path = pathEntry.first;
			nlohmann::ordered_json& v = pathEntry.second;
			if (v.is_null())
				disk.erase(path);
			else
				disk[path] = v;
		}
		if (!paths.empty() || !otherScenes.empty())
			disk = Files();
		drafts = Drafts();
		state["pending"] = bins;
		for (const std::pair<std::string, std::string>& fromEntry : moves)
		{
			const std::string& from = fromEntry.first;
			const std::string& to = fromEntry.second;
			RelocateScene(from, to);
		}
		for (nlohmann::ordered_json& item : state["stacks"][std::to_string(chat)])
		{
			if (item.at("id") == id)
				item["applied"] = redo;
		}
		StoreRecovery();
		Save();
	}
	catch (...)
	{
		disk = previous;
		state["pending"] = pendingBefore;
		for (std::reverse_iterator<std::vector<std::pair<std::string, std::string>>::iterator> it = moves.rbegin(); it != moves.rend(); ++it)
		{
			RelocateScene(it->second, it->first);
		}
		for (nlohmann::ordered_json& item : state["stacks"][std::to_string(chat)])
		{
			if (item.at("id") == id)
				item["applied"] = !redo;
		}
		Write(rollback);
		Reload(paths);
		if (rows != currentRows)
			ReplaceScene(scene, currentRows);
		for (std::pair<const std::string, std::string>& pathEntry : originals)
		{
			const std::string& path = pathEntry.first;
			std::string& text = pathEntry.second;
			GameFiles::Replace(Local(path), text);
		}
		for (const std::string& path : changedDrafts)
		{
			SetDraft(path, Get(oldBuffers, path));
		}
		throw;
	}
	SyncTrash(pendingBefore, bins);
	Log(std::string(redo ? "Redo " : "Undo ") + (chat ? "Ember task" : "operation"), label);
}

void ProjectHistory::Ask(std::string title, std::string body, std::function<void()> yes)
{
	Check(confirm.empty(), "Finish the current review first.");
	confirm = std::move(title);
	message = std::move(body);
	pending = std::move(yes);
}

void ProjectHistory::RememberCursor()
{
	for (nlohmann::ordered_json& stack : state.at("stacks"))
	{
		for (nlohmann::ordered_json& group : stack)
		{
			for (nlohmann::ordered_json& change : group.at("changes"))
			{
				if (change.at("kind") == "scene" && change.at("path") == scene)
				{
					change["saved"] = group.at("applied");
				}
			}
		}
	}
}

void ProjectHistory::RevertCursor(const std::string& path)
{
	for (nlohmann::ordered_json& stack : state.at("stacks"))
	{
		for (nlohmann::ordered_json& group : stack)
		{
			std::vector<nlohmann::ordered_json>& changes = group.at("changes").get_ref<Json::array_t&>();
			bool onlyScene = std::ranges::all_of(changes, [&](const Json& c)
			{
				return c.at("path") == path && c.at("kind") == "scene";
			});
			std::erase_if(changes, [&](const Json& change)
			{
				if (change.at("kind") != "scene" || change.at("path") != path)
					return false;
				if (!change.contains("saved"))
					return true;
				if (change.at("saved") != group.at("applied"))
				{
					if (onlyScene)
						group["applied"] = change.at("saved");
					else
						return true;
				}
				return false;
			});
		}
		std::erase_if(stack.get_ref<Json::array_t&>(), [](nlohmann::ordered_json& group)
		{
			return group.at("changes").empty();
		});
	}
}

void ProjectHistory::Discard()
{
	if (ember && !background && (ember->Working() || ember->chatSession.Current().task))
	{
		ember->chatSession.InvalidateScene();
	}
	if (Dirty())
	{
		RevertCursor(scene);
		ReplaceScene(scene, saved);
		sceneDeleted = false;
		Save();
	}
	StoreRecovery();
}

void ProjectHistory::SaveCurrent()
{
	if (app.scene->editingPrefab)
	{
		Fail("Save the prefab from the top toolbar.");
		return;
	}
	if (app.scene->CurrentPath().empty())
		settings.Choose("Save Scene As");
	else if (!app.scene->SaveScene(scene))
		Fail(app.scene->LastError());
}

void ProjectHistory::ConnectEmber(WindowAIChat& window)
{
	ember = &window;
}

bool ProjectHistory::Detached() const
{
	return runningBackground;
}

bool ProjectHistory::Switching() const
{
	return sceneRequest != SceneRequest::None;
}

void ProjectHistory::ExchangeScene()
{
	ProjectHistory::BackgroundScene& other = *background;
	app.scene->Exchange(other.document);
	std::swap(EditorProperties::Instance()->hierarchy, other.hierarchy);
	std::swap(generation, other.generation);
	std::swap(scene, other.path);
	std::swap(objects, other.objects);
	std::swap(saved, other.saved);
	std::swap(externalScene, other.external);
	std::swap(sceneDeleted, other.deleted);
	std::swap(declinedScene, other.declined);
}

void ProjectHistory::ReleaseBackground()
{
	if (!background)
		return;
	CameraProperties* cameras = CameraProperties::Instance();
	std::swap(cameras->gameCameras, background->document.cameras);
	std::swap(cameras->mainCameraId, background->document.mainCamera);
	delete background->document.root;
	std::swap(cameras->gameCameras, background->document.cameras);
	std::swap(cameras->mainCameraId, background->document.mainCamera);
	background.reset();
}

void ProjectHistory::WithEmberScene(const std::function<void()>& operation)
{
	if (!background || runningBackground)
	{
		operation();
		return;
	}
	if (app.scene->Playing() || app.scene->editingPrefab || Switching())
		return;
	runningBackground = true;
	ExchangeScene();
	try
	{
		operation();
	}
	catch (...)
	{
		ExchangeScene();
		runningBackground = false;
		throw;
	}
	ExchangeScene();
	runningBackground = false;
}

void ProjectHistory::PollEmber()
{
	if (!ember || Switching() || (background && app.scene->editingPrefab))
		return;
	Ember::ChatSession& session = ember->chatSession;
	Ember::Conversation& chat = session.Current();
	if (!background)
	{
		session.workingScene.clear();
		session.RunQueued();
		ember->Poll();
		return;
	}
	if (app.scene->Playing())
		return;
	session.workingScene = background->path;
	if (chat.Busy() || session.resumeRequested || session.dispatchRequested)
	{
		WithEmberScene([this]
		{
			ember->Poll();
		});
	}
	if (!chat.queuedMessage.empty() && chat.queuedScene == background->path)
	{
		WithEmberScene([&]
		{
			session.RunQueued();
		});
	}
	if (chat.Busy() || chat.task || chat.Waiting())
		return;
	if (background->objects != background->saved)
	{
		if (!chat.turns.empty())
		{
			Ember::Turn& turn = chat.turns.back();
			Ember::Plan& plan = turn.plan;
			if (turn.error.empty() && (plan.steps.empty() || plan.steps.back().action != "save_scene"))
			{
				plan.steps.push_back({"save_scene", Ember::Json::object(), Ember::Access::Scene});
				plan.required |= Ember::Access::Scene;
				plan.followUp = false;
			}
		}
		return;
	}
	ReleaseBackground();
	session.workingScene.clear();
}

void ProjectHistory::OpenTarget(const std::string& path)
{
	if (background && background->path == path)
	{
		const uint64_t next = app.scene->generation + 1;
		ExchangeScene();
		app.scene->generation = generation = next;
		ReleaseBackground();
		ember->chatSession.workingScene.clear();
		RememberScene(path);
		return;
	}
	const bool active = ember && !background && (ember->Working() || ember->chatSession.Current().task);
	if (active && path == scene)
		return;
	const bool retain = active && !app.scene->CurrentPath().empty();
	if (retain)
	{
		background = std::make_unique<BackgroundScene>();
		background->document.generation = app.scene->generation;
		ExchangeScene();
	}
	try
	{
		if (path.empty())
			app.scene->NewScene();
		else if (!app.scene->LoadScene(path))
			throw std::runtime_error(app.scene->LastError());
	}
	catch (...)
	{
		if (retain)
		{
			ExchangeScene();
			ReleaseBackground();
		}
		throw;
	}
	if (retain)
		ember->chatSession.workingScene = background->path;
	else if (active)
		ember->chatSession.InvalidateScene();
	ResetScene();
}

bool ProjectHistory::ReadyToBuild(bool run)
{
	if (Switching() || !confirm.empty() || !recovery.is_null() || !error.empty())
		return false;
	const std::string& path = app.scene->Path(true);
	const GameBuilder::Settings& build = settings.settings;
	if (!std::ranges::contains(build.game.scenes, path) || std::ranges::contains(build.disabledScenes, path))
		return true;

	// A shortcut can arrive before the current edit has reached the end-of-frame snapshot.
	Perform([this]
	{
		Capture(true);
	});
	if (!error.empty())
		return false;
	if (!Dirty())
		return true;
	if (app.scene->Playing() || app.scene->Locked())
	{
		Fail("Stop Play and finish prefab editing to save the scene before building.");
		return false;
	}
	sceneRequest = run ? SceneRequest::BuildAndRun : SceneRequest::Build;
	return false;
}

void ProjectHistory::Switch(std::string path, std::function<void()> opened)
{
	if (Switching() || app.scene->Playing() || app.scene->Locked())
		return;
	Perform([this]
	{
		Capture(true);
	});
	if (!error.empty())
		return;
	target = std::move(path);
	onSceneOpened = std::move(opened);
	sceneRequest = SceneRequest::Open;
	if (!Dirty())
		Perform([this]
		{
			ResumeSwitch();
		});
}

void ProjectHistory::SaveForRequest()
{
	if (app.scene->CurrentPath().empty())
	{
		needsSave = true;
		settings.Choose("Save Scene As");
		return;
	}
	if (!app.scene->SaveScene(scene))
	{
		if (sceneRequest == SceneRequest::Build || sceneRequest == SceneRequest::BuildAndRun)
			sceneRequest = SceneRequest::None;
		Fail(app.scene->LastError());
		return;
	}
	ResumeSwitch();
}

void ProjectHistory::ResumeSwitch()
{
	const ProjectHistory::SceneRequest request = std::exchange(sceneRequest, SceneRequest::None);
	if (request == SceneRequest::Build || request == SceneRequest::BuildAndRun)
	{
		settings.Build(request == SceneRequest::BuildAndRun);
		// This popup runs after the frame's regular capture. Record the settings write now
		// so it isn't mistaken for an external change that clears the build result.
		Capture(true);
		return;
	}
	if (request != SceneRequest::Open)
		return;
	std::function<void()> opened = std::exchange(onSceneOpened, {});
	OpenTarget(target);
	Log(target.empty() ? "New scene" : "Open scene", scene);
	StoreRecovery();
	if (opened)
		opened();
}

std::string ProjectHistory::UnsavedSceneLabel() const
{
	return scene.starts_with("untitled-") ? "Untitled scene" : scene;
}

bool ProjectHistory::SaveSceneForClose(std::string& message)
{
	if (!Dirty())
		return true;
	if (app.scene->CurrentPath().empty())
	{
		message = "The untitled scene needs a file name.";
		return false;
	}
	if (!app.scene->SaveScene(scene))
	{
		message = app.scene->LastError();
		return false;
	}
	return true;
}

bool ProjectHistory::CanQuit()
{
	if (background && background->objects != background->saved)
	{
		Fail("Finish saving or reopen " + background->path + " before closing the project.");
		return false;
	}
	InspectorPlay* retention = InspectorPlay::Current(*app.scene);
	if (app.scene->Playing() && (Dirty() || (retention && retention->Any())))
	{
		Fail("Stop Play before closing a modified scene.");
		return false;
	}
	return true;
}

void ProjectHistory::Quit()
{
	closing = true;
	if (started && recovery.is_null())
	{
		std::error_code ec;
		fs::remove(recoveryFile, ec);
	}
}

void ProjectHistory::Recover()
{
	std::string path = recovery.at("path").get<std::string>();
	if (recovery.contains("objects"))
	{
		bool untitled = path.starts_with("untitled-");
		if (!untitled &&
			(!SceneFormat::IsAssetPath(path) || !fs::exists(Local(path)) ||
				GameFiles::Read(Local(path)) != recovery.at("base").get<std::string>()))
		{
			path = "untitled-" + LS_UUID::Generate();
			untitled = true;
		}
		if (!untitled)
		{
			if (!app.scene->LoadScene(path))
				throw std::runtime_error(app.scene->LastError());
			ResetScene();
		}
		else
		{
			app.scene->NewScene();
			ResetScene();
		}
		ReplaceScene(path, recovery.at("objects"));
	}
	for (const NlohmannUtilities::Item<nlohmann::ordered_json>& fileEntry : recovery.at("drafts").items())
	{
		const std::string& file = fileEntry.key();
		nlohmann::ordered_json& v = fileEntry.value();
		SetDraft(file, v);
	}
	recovery = nullptr;
	drafts = Drafts();
	StoreRecovery();
	Log("Recovered unsaved work", path);
}

void ProjectHistory::Configure(bool ember)
{
	int& count = ember ? taskDepth : depth;
	int limit = ember ? 100 : 1000;
	ImGui::SetNextItemWidth(150);
	if (ImGui::InputInt(ember ? "##taskDepth" : "##undoDepth", &count, 1, 10))
	{
		count = std::clamp(count, 1, limit);
	}
	ImGui::SetItemTooltip("1 to %d %s. Activity and pending deletions are kept.", limit, ember ? "tasks per chat" : "operations");
	if (ImGui::IsItemDeactivatedAfterEdit() && started)
	{
		Perform([&]
		{
			Trim();
			Save();
			Collect();
		});
	}
}

bool ProjectHistory::CanEdit() const
{
	return started && !app.scene->Playing() && !app.scene->Locked() && confirm.empty() && !Switching() && recovery.is_null();
}

void ProjectHistory::Shortcuts()
{
	const ImGuiContext* ctx = ImGui::GetCurrentContext();
	const ImGuiWindow* nav = ctx->NavWindow ? ctx->NavWindow->RootWindow : nullptr;
	const bool available = CanEdit();
	// The empty search box of the object picker has no use for these keys.
	const Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	const bool typing = picker.HasFocus() ? picker.IsSearching() : ctx->IO.WantTextInput || ctx->ActiveId;
	const bool keyboard = available && !typing && !code.Owns(nav) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	if (keyboard)
	{
		if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
			Request(0, false);
		if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y))
			Request(0, true);
	}
}

void ProjectHistory::Menu(PanelEditor* editor)
{
	const bool available = CanEdit();
	if (!ImGui::BeginMenu("Edit"))
		return;
	if (AssetEditor* asset = dynamic_cast<AssetEditor*>(editor))
	{
		asset->HistoryMenu();
		ImGui::Separator();
	}
	else if (!editor)
	{
		for (bool redo : {false, true})
		{
			const Json* group = Next(0, redo);
			std::string label = redo ? "Redo" : "Undo";
			if (group)
				label += " " + group->value("label", "");
			if (ImGui::MenuItem(label.c_str(), redo ? "Ctrl+Y" : "Ctrl+Z", false, available && group))
				Request(0, redo);
		}
		ImGui::Separator();
	}
	if (ImGui::MenuItem("Refresh Assets", nullptr, false, available))
		Perform([&]
		{
			Refresh();
		});
	ImGui::EndMenu();
}

void ProjectHistory::DrawChatHistoryMenu(const Ember::Conversation& chat)
{
	for (bool redo : {false, true})
	{
		const nlohmann::ordered_json* group = Next(chat.id, redo);
		const bool available = group && !chat.Busy() && !chat.task && !app.scene->Playing() && !app.scene->Locked();
		if (ImGui::MenuItem(redo ? "Redo" : "Undo", nullptr, false, available))
		{
			Request(chat.id, redo);
		}
		else if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			ImGui::SetTooltip("%s Task: %s", redo ? "Redo" : "Undo", group ? group->value("label", "").c_str() : "None");
		}
	}
}

void ProjectHistory::Update()
{
	if (BeginWindow() && started && ImGui::BeginTabBar("##history"))
	{
		if (ImGui::BeginTabItem("Activity"))
		{
			static std::string filter;
			ImGui::SetNextItemWidth(-1);
			ImGui::InputTextWithHint("##search", "Search actor, action, task or path", &filter);
			if (ImGui::BeginChild("##activity"))
			{
				for (nlohmann::ordered_json::reverse_iterator it = activity.rbegin(); it != activity.rend(); ++it)
				{
					nlohmann::ordered_json& row = *it;
					if (!filter.empty() && !ImStristr(row.dump().c_str(), nullptr, filter.c_str(), nullptr))
						continue;
					ImGui::PushID(int(it - activity.rbegin()));
					std::string summary = row.value("time", "") + "    " + row.value("actor", "") + "    " + row.value("action", "");
					bool open = ImGui::TreeNodeEx("##event", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", summary.c_str());
					ImGui::TextWrapped("%s", row.value("target", "").c_str());
					if (open)
					{
						if (row.contains("details"))
						{
							for (const NlohmannUtilities::Item<nlohmann::ordered_json>& kEntry : row.at("details").items())
							{
								const std::string& k = kEntry.key();
								nlohmann::ordered_json& v = kEntry.value();
								ImGui::TextWrapped("%s   %s", k.c_str(), v.get<std::string>().c_str());
							}
						}
						else
							ImGui::TextDisabled("Recorded locally");
						ImGui::TreePop();
					}
					ImGui::Separator();
					ImGui::PopID();
				}
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Undo / Redo"))
		{
			ImGui::BeginDisabled(app.scene->Playing() || app.scene->Locked());
			for (bool redo : {false, true})
			{
				if (redo)
					ImGui::SameLine();
				ImGui::BeginDisabled(!Next(0, redo));
				if (ImGui::Button(redo ? "Redo" : "Undo"))
					Request(0, redo);
				ImGui::EndDisabled();
			}
			ImGui::EndDisabled();
			ImGui::SeparatorText("Manual operations");
			if (state["stacks"].contains("0"))
			{
				nlohmann::ordered_json& stack = state.at("stacks").at("0");
				for (nlohmann::ordered_json::reverse_iterator it = stack.rbegin(); it != stack.rend(); ++it)
				{
					std::string label = it->value("label", "");
					if (&*it == Next(0, false))
						ImGui::SeparatorText("Current position");
					if (it->at("applied") == true)
						ImGui::TextUnformatted(label.c_str());
					else
						ImGui::TextDisabled("%s", label.c_str());
				}
			}
			if (!Next(0, false))
				ImGui::SeparatorText("Current position");
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Pending Deletions"))
		{
			ImGui::TextWrapped("Keep items here until you restore or permanently delete them.");
			ImGui::BeginDisabled(app.scene->Playing() || app.scene->Locked());
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : state.at("pending").items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::ordered_json& row = keyEntry.value();
				std::string id = std::string(key), path = row.value("path", "");
				ImGui::PushID(id.c_str());
				ImGui::Separator();
				ImGui::TextWrapped("%s", Describe(path, PendingFiles(row)).c_str());
				ImGui::TextDisabled("%s    %s", row.value("actor", "").c_str(), row.value("time", "").c_str());
				if (ImGui::Button("Restore"))
					Ask("Restore asset", "Restore " + path + " with its original identity?", [this, id]
					{
						Restore(id);
					});
				ImGui::SameLine();
				if (ImGui::Button("Delete permanently"))
				{
					Ask("Delete permanently",
						"Permanently remove " + path + "? Related manual and Ember undo operations will be removed. This cannot be undone.",
						[this, id]
					{
						Purge(id);
					});
				}
				ImGui::PopID();
			}
			ImGui::EndDisabled();
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	ImGui::End();
}

void ProjectHistory::Dialogs()
{
	if (needsSave && settings.dialog.empty())
	{
		needsSave = false;
		if (!Dirty())
			Perform([this]
			{
				ResumeSwitch();
			});
	}
	const char* title = !error.empty() ? "History conflict"
		: !recovery.is_null()		   ? "Recover unsaved work"
		: Switching() && !needsSave	   ? "Unsaved scene"
									   : confirm.c_str();
	if (!*title)
		return;
	ImGui::OpenPopup(title);
	ImGui::SetNextWindowSizeConstraints({320, 0}, {ImGui::GetFontSize() * 38, ImGui::GetMainViewport()->Size.y * .8f});
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;
	auto button = [](const char* label)
	{
		if (!ImGui::Button(label))
			return false;
		ImGui::CloseCurrentPopup();
		return true;
	};
	if (!error.empty())
	{
		ImGui::TextWrapped("%s", error.c_str());
		if (button("OK"))
			error.clear();
	}
	else if (!recovery.is_null())
	{
		ImGui::TextWrapped("A previous session ended with unsaved edits. Recover the drafts without overwriting saved files?");
		if (button("Recover"))
			Perform([this]
			{
				Recover();
			});
		ImGui::SameLine();
		if (button("Discard"))
		{
			Perform([this]
			{
				if (recovery.contains("objects"))
					RevertCursor(recovery.value("path", ""));
				recovery = nullptr;
				fs::remove(recoveryFile);
				Save();
				Collect();
			});
		}
	}
	else if (Switching() && !needsSave)
	{
		const bool building = sceneRequest == SceneRequest::Build || sceneRequest == SceneRequest::BuildAndRun;
		// An unsaved scene is keyed by an internal id that means nothing to the user.
		const std::string name = scene.starts_with("untitled-") ? "Untitled scene" : scene.substr(scene.find_last_of('/') + 1);
		ImGui::TextWrapped("Save changes to %s?", name.c_str());
		if (button("Save"))
			Perform([this]
			{
				SaveForRequest();
			});
		if (building)
		{
			ImGui::SetItemDefaultFocus();
			if (ImGui::IsWindowAppearing())
				ImGui::SetNavCursorVisible(true);
		}
		else
		{
			ImGui::SameLine();
			if (button("Discard"))
			{
				Perform([this]
				{
					Discard();
					ResumeSwitch();
				});
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || (building && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
		{
			sceneRequest = SceneRequest::None;
			onSceneOpened = {};
			ImGui::CloseCurrentPopup();
		}
	}
	else
	{
		const bool deleting = confirm == "Delete asset";
		if (deleting)
		{
			// Long reference lists scroll without hiding the buttons.
			ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ImGui::GetMainViewport()->Size.y * .6f});
			if (ImGui::BeginChild("##review", {ImGui::GetFontSize() * 34, 0}, ImGuiChildFlags_AutoResizeY))
			{
				ImGui::TextWrapped("%s", message.c_str());
			}
			ImGui::EndChild();
		}
		else
			ImGui::TextWrapped("%s", message.c_str());
		if (button("Cancel") || (deleting && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
		{
			pending = {};
			confirm.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		const bool accepted = button(deleting ? "Delete" : confirm == "Delete permanently" ? "Delete permanently" : "Continue");
		// Enter activates the focused button. Tab still reaches Cancel.
		if (deleting)
		{
			ImGui::SetItemDefaultFocus();
			if (ImGui::IsWindowAppearing())
				ImGui::SetNavCursorVisible(true);
		}
		if (accepted && pending)
		{
			confirm.clear();
			Perform(std::exchange(pending, {}));
		}
	}
	ImGui::EndPopup();
}

void ProjectHistory::Imported()
{
	imported = true;
}

bool ProjectHistory::MatchesSavedScene(uint64_t version, const Json& snapshot) const
{
	return started && !sceneDeleted && generation == version && recovery.is_null() && saved == snapshot;
}
