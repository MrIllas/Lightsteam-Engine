#include "Globals.h"
#include "Tools/NlohmannUtilities.h"
#include "LibraryFiles.h"
#include "Authoring.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ShaderManager.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <stdexcept>

namespace fs = std::filesystem;
using Projects::FromUtf8;
using Projects::Utf8;

namespace LibraryFiles
{
	std::string Move::Target() const
	{
		return destination->path + "/" + name;
	}

	bool Contains(const std::string& root, const std::string& path)
	{
		return path.starts_with(root) && (path.size() == root.size() || path[root.size()] == '/');
	}

	ProjectFolder* FindFolder(const std::string& path)
	{
		ProjectFolder* folder = FileSystemProperties::Instance()->RootOf(path);
		while (folder && folder->path != path)
		{
			auto containsPath = [&](const ProjectFolder* child)
			{
				return Contains(child->path, path);
			};
			std::vector<ProjectFolder*>::iterator next = std::ranges::find_if(folder->children, containsPath);
			if (next == folder->children.end())
			{
				// Inspector probes files as well as folders every frame. Only scan an unknown path.
				if (folder->GetFile(path))
					return nullptr;
				ProjectManager::FolderSystemUpdate(folder);
				next = std::ranges::find_if(folder->children, containsPath);
				if (next == folder->children.end())
					return nullptr;
			}
			folder = *next;
		}
		return folder;
	}

	bool ValidName(const std::string& name)
	{
		if (name.empty() || name.back() == '.' || name.back() == ' ' || name.find_first_of("\\/:*?\"<>|") != std::string::npos)
			return false;
		if (std::ranges::any_of(name, [](unsigned char ch)
		{
			return ch < 32;
		}))
			return false;

		// Windows reserves device names even when followed by an extension.
		const std::string device = name.substr(0, name.find('.'));
		for (const char* reserved : {"NUL", "AUX", "CON", "PRN", "CONIN$", "CONOUT$"})
		{
			if (!_stricmp(device.c_str(), reserved))
				return false;
		}
		return !(device.size() == 4 && device.back() >= '1' && device.back() <= '9' &&
			(!_strnicmp(device.c_str(), "COM", 3) || !_strnicmp(device.c_str(), "LPT", 3)));
	}

	namespace
	{
		struct Rename
		{
			fs::path from, to;
		};

		struct Metadata
		{
			fs::path target;
			std::string original, updated;
		};

		void CheckPath(const fs::path& path)
		{
			const FileSystemProperties& fs = *FileSystemProperties::Instance();
			const std::string value = Utf8(path);
			if (path.empty() || path.is_absolute() || !fs.IsProjectPath(value) || path != path.lexically_normal())
			{
				throw std::runtime_error("Choose a location inside the Library.");
			}

			fs::path current;
			for (const std::filesystem::path& part : path)
			{
				current /= part;
				const unsigned long attributes = GetFileAttributesW(current.c_str());
				if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
				{
					throw std::runtime_error("Missing or linked asset: " + Utf8(current));
				}
			}
		}

		bool IsRoot(const std::string& path)
		{
			const ProjectFolder* root = FileSystemProperties::Instance()->RootOf(path);
			return root && root->path == path;
		}

		bool HasAccess(const std::string& path, unsigned required)
		{
			return (FileSystemProperties::Instance()->AccessOf(path) & required) == required;
		}

		void CheckScripts(const Move& move)
		{
			const std::string target = move.Target();
			for (const std::pair<const std::string, Authoring::Document>& pathEntry : Authoring::GetProject().Buffers())
			{
				const std::string& path = pathEntry.first;
				const Authoring::Document& document = pathEntry.second;
				if (Contains(target, path))
				{
					throw std::runtime_error("A script already uses the destination: " + path);
				}
				if (!Contains(move.source, path))
					continue;
				if (document.Dirty())
				{
					throw std::runtime_error("Save or discard changes to " + path + " first.");
				}

				// Refresh creates an ID for an untracked script. Never let a missing
				// sidecar silently turn an existing behaviour into a different asset.
				const std::filesystem::path meta = FromUtf8(path + ".meta");
				if (!fs::exists(meta) || Authoring::Json::parse(GameFiles::Read(meta)).at("UUID") != document.id)
				{
					throw std::runtime_error("Script identity changed on disk: " + path);
				}
			}
		}

		// Prepare the entire selection, including sidecars in unopened subdirectories,
		// before touching the first source. The generated cache is keyed by UUID.
		struct Batch
		{
			std::vector<Rename> renames;
			std::vector<Metadata> metadata;
			bool hasScripts = false;
			std::map<std::string, std::string> scenes;

			void PrepareScene(const fs::path& from, const fs::path& to)
			{
				std::u8string oldPath = from.generic_u8string();
				std::u8string newPath = to.generic_u8string();
				scenes.emplace(std::string(oldPath.begin(), oldPath.end()), std::string(newPath.begin(), newPath.end()));
			}

			void PrepareSettings()
			{
				if (scenes.empty())
					return;
				if (ProjectHistory::current)
					ProjectHistory::current->CheckSettings(true);
				if (!fs::exists("BuildSettings.json"))
					return;
				const std::string original = GameFiles::Read("BuildSettings.json");
				nlohmann::ordered_json settings = nlohmann::ordered_json::parse(original);
				bool changed = false;
				auto update = [&](nlohmann::ordered_json& paths)
				{
					for (nlohmann::ordered_json& path : paths)
					{
						std::map<std::string, std::string>::iterator it = scenes.find(path.get<std::string>());
						if (it == scenes.end())
							continue;
						path = it->second;
						changed = true;
					}
				};
				if (settings.contains("game") && settings.at("game").contains("scenes"))
					update(settings["game"]["scenes"]);
				if (settings.contains("disabledScenes"))
					update(settings["disabledScenes"]);
				if (changed)
					metadata.push_back({"BuildSettings.json", original, settings.dump(2)});
			}

			void PrepareMetadata(const fs::path& from, const fs::path& to)
			{
				const std::string original = GameFiles::Read(from);
				nlohmann::ordered_json data = nlohmann::ordered_json::parse(original, nullptr, false);
				if (!data.is_object() || !data.contains("Asset Filepath"))
				{
					throw std::runtime_error("Cannot update metadata: " + Utf8(from));
				}

				std::filesystem::path asset = to;
				asset.replace_extension();
				const std::u8string path = asset.generic_u8string();
				data["Asset Filepath"] = std::string(path.begin(), path.end());
				if (data.value("Name", "") == Utf8(from.stem().stem()))
				{
					data["Name"] = Utf8(asset.stem());
				}
				metadata.push_back({to, original, data.dump(4)});
			}

			void Prepare(const Move& move)
			{
				const std::filesystem::path from = FromUtf8(move.source);
				const std::filesystem::path to = FromUtf8(move.Target());
				const std::filesystem::path folder = FromUtf8(move.destination->path);
				if (!ValidName(move.name) || from.parent_path() != FromUtf8(move.parent->path))
				{
					throw std::runtime_error("Choose a valid name without a path.");
				}
				if (IsRoot(move.source) || Contains(move.source, move.destination->path))
				{
					throw std::runtime_error("A Library root cannot be moved inside itself or a descendant.");
				}

				CheckPath(from);
				CheckPath(folder);
				CheckScripts(move);
				const bool directory = fs::is_directory(from);
				if (!directory && from.extension() != to.extension())
				{
					throw std::runtime_error("Keep the original file extension.");
				}
				if (!directory && !_wcsicmp(to.extension().c_str(), L".meta"))
				{
					throw std::runtime_error("The .meta extension is reserved for asset metadata.");
				}

				const std::filesystem::path fromMeta = FromUtf8(move.source + ".meta");
				const std::filesystem::path toMeta = FromUtf8(move.Target() + ".meta");
				const bool caseOnly = !_wcsicmp(from.c_str(), to.c_str());
				if (!caseOnly && (fs::exists(to) || fs::exists(toMeta)))
				{
					throw std::runtime_error("Already exists: " + move.Target());
				}

				renames.push_back({from, to});
				if (fs::exists(fromMeta))
				{
					CheckPath(fromMeta);
					renames.push_back({fromMeta, toMeta});
					PrepareMetadata(fromMeta, toMeta);
				}

				if (!directory)
				{
					if (from.extension() == ".sc")
						PrepareScene(from, to);
					if (!_wcsicmp(from.extension().c_str(), L".cs"))
						hasScripts = true;
					return;
				}

				for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(from))
				{
					const std::filesystem::path& path = entry.path();
					if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
					{
						throw std::runtime_error("Cannot move a folder containing links: " + move.source);
					}
					if (entry.is_directory())
						continue;
					if (path.extension() == ".sc")
						PrepareScene(path, to / path.lexically_relative(from));
					if (!_wcsicmp(path.extension().c_str(), L".cs"))
						hasScripts = true;
					if (!_wcsicmp(path.extension().c_str(), L".meta"))
					{
						PrepareMetadata(path, to / path.lexically_relative(from));
					}
				}
			}

			void Commit()
			{
				size_t moved = 0, written = 0;
				try
				{
					// MoveFileW never replaces a different file, even if it appeared after preflight.
					for (const LibraryFiles::Rename& rename : renames)
					{
						if (!MoveFileW(rename.from.c_str(), rename.to.c_str()))
						{
							const unsigned long error = GetLastError();
							throw std::runtime_error("Cannot move " + Utf8(rename.from) + ": " + std::system_category().message(error));
						}
						++moved;
					}
					for (const LibraryFiles::Metadata& edit : metadata)
					{
						GameFiles::Replace(edit.target, edit.updated);
						++written;
					}
					if (hasScripts)
					{
						const Authoring::Result result = Authoring::GetProject().Refresh();
						if (!result.ok)
							throw std::runtime_error(result.Message());
					}
				}
				catch (const std::exception& error)
				{
					std::string failures;
					while (written)
					{
						const LibraryFiles::Metadata& edit = metadata[--written];
						try
						{
							GameFiles::Replace(edit.target, edit.original);
						}
						catch (...)
						{
							failures += "\n" + Utf8(edit.target);
						}
					}
					while (moved)
					{
						const LibraryFiles::Rename& rename = renames[--moved];
						if (!MoveFileW(rename.to.c_str(), rename.from.c_str()))
							failures += "\n" + Utf8(rename.to);
					}
					if (hasScripts)
						Authoring::GetProject().Refresh();
					if (!failures.empty())
					{
						throw std::runtime_error(std::string(error.what()) + "\nCould not restore:" + failures);
					}
					throw;
				}
			}
		};

		void SetFilePath(ProjectItem& file, const ProjectFolder& parent)
		{
			file.crudePath = parent.path + "/";
			file.path = file.crudePath + file.name;
		}

		void SetFolderPath(ProjectFolder& folder, ProjectFolder& parent)
		{
			folder.parent = &parent;
			folder.access = parent.access;
			folder.path = parent.path + "/" + folder.name;
			for (ProjectItem* file : folder.projectItem)
			{
				SetFilePath(*file, folder);
			}
			for (ProjectFolder* child : folder.children)
			{
				SetFolderPath(*child, folder);
			}
		}

		// Reparent existing objects so selection, the current folder and resource IDs
		// survive moves of any ancestor. A rescan alone would leave stale duplicates.
		void Reparent(const Move& move, ResourceProperties& resources)
		{
			if (ProjectItem* file = move.parent->GetFile(move.source))
			{
				std::erase(move.parent->projectItem, file);
				move.destination->projectItem.push_back(file);
				file->name = move.name;
				SetFilePath(*file, *move.destination);
			}
			else
			{
				std::vector<ProjectFolder*>& children = move.parent->children;
				ProjectFolder* folder = *std::ranges::find(children, move.source, &ProjectFolder::path);
				std::erase(children, folder);
				move.destination->children.push_back(folder);
				folder->name = move.name;
				SetFolderPath(*folder, *move.destination);
			}

			for (const std::pair<const std::string, Resource*>& idEntry : resources.resources)
			{
				Resource* const& resource = idEntry.second;
				if (!resource)
					continue;
				std::string path = resource->GetAssetsFile();
				if (!Contains(move.source, path))
					continue;
				if (path == move.source && resource->GetName() == ProjectManager::GetFilename(path))
				{
					resource->SetName(ProjectManager::GetFilename(move.name));
				}
				path.replace(0, move.source.size(), move.Target());
				resource->SetAssetsFile(path);
				if (resource->GetType() == RESOURCE_TYPE::SHADER)
				{
					// A move changes the base directory of relative HLSL includes.
					ResourceShader* shader = static_cast<ResourceShader*>(resource);
					if ((shader->GetShader() && !shader->GetShader()->Includes().empty()) || !shader->Problem().empty())
					{
						ShaderManager::ImportToProject(shader);
					}
				}
			}
			// Stylesheets find their imports by name.
			Resource::NotifyChanged();
		}

		// Copy a complete selection, or remove every file and folder created so far.
		struct CopyBatch
		{
			using Json = nlohmann::ordered_json;

			struct Asset
			{
				fs::path path;
				std::string id;
				RESOURCE_TYPE type;
			};

			std::vector<fs::path> created;
			std::vector<std::string> scripts;
			std::map<std::string, Asset> assets;
			std::vector<Json> models;

			void CopyMetadata(const fs::path& from, const fs::path& to)
			{
				std::filesystem::path source = from;
				source += ".meta";
				if (!fs::exists(source))
					return;
				nlohmann::ordered_json data = nlohmann::ordered_json::parse(GameFiles::Read(source), nullptr, false);
				if (!data.is_object())
					return;

				const std::u8string path = to.generic_u8string();
				const std::string original = data.value("UUID", "");
				if (original.empty())
					return;
				const RESOURCE_TYPE type = data.value("Type", RESOURCE_TYPE::UNKNOWN);
				Asset asset{to, LS_UUID::Generate(), type};
				if (!assets.emplace(original, asset).second)
					throw std::runtime_error("Two selected assets share the same UUID: " + original);
				if (type == RESOURCE_TYPE::MODEL)
				{
					// Resolve generated assets once all selected files have independent IDs.
					models.push_back(std::move(data));
					return;
				}
				data["UUID"] = asset.id;
				data["Asset Filepath"] = std::string(path.begin(), path.end());
				// The generated cache belongs to the original ID.
				data["Project Filepath"] = "";
				if (data.value("Name", "") == Utf8(from.stem()))
					data["Name"] = Utf8(to.stem());

				std::filesystem::path target = to;
				target += ".meta";
				created.push_back(target);
				GameFiles::Write(target, data.dump(4));
			}

			void RemapTextures(Json& material) const
			{
				if (!material.contains("Properties"))
					return;
				for (nlohmann::ordered_json& value : material.at("Properties"))
				{
					if (!value.is_string())
						continue;
					std::map<std::string, LibraryFiles::CopyBatch::Asset>::const_iterator found =
						assets.find(value.get_ref<const std::string&>());
					if (found != assets.end() && found->second.type == RESOURCE_TYPE::TEXTURE)
						value = found->second.id;
				}
			}

			void RemapCameraAsset(const Asset& asset) const
			{
				nlohmann::ordered_json data = Json::parse(GameFiles::Read(asset.path), nullptr, false);
				if (!data.is_object())
					return;
				bool changed = false;
				auto remap = [&](Json& id, RESOURCE_TYPE type)
				{
					if (!id.is_string())
						return;
					std::map<std::string, LibraryFiles::CopyBatch::Asset>::const_iterator found = assets.find(id.get_ref<const std::string&>());
					if (found == assets.end() || found->second.type != type)
						return;
					id = found->second.id;
					changed = true;
				};
				if (asset.type == RESOURCE_TYPE::RENDER_PROFILE)
				{
					const Json::json_pointer lookup("/effects/ColorLookup/texture");
					if (data.contains(lookup))
						remap(data.at(lookup), RESOURCE_TYPE::TEXTURE);
					if (data.contains("materials") && data.at("materials").is_array())
					{
						for (Json& entry : data.at("materials"))
							if (entry.is_object() && entry.contains("material"))
								remap(entry.at("material"), RESOURCE_TYPE::MATERIAL);
					}
				}
				else if (asset.type == RESOURCE_TYPE::LIGHTING)
				{
					if (data.contains("skybox"))
						remap(data.at("skybox"), RESOURCE_TYPE::SKYBOX);
				}
				else if (asset.type == RESOURCE_TYPE::SKYBOX)
				{
					for (nlohmann::ordered_json& field : data)
						remap(field, RESOURCE_TYPE::TEXTURE);
				}
				else if (data.contains("generator"))
				{
					remap(data.at("generator"), RESOURCE_TYPE::SHADER);
				}
				if (changed)
					GameFiles::Replace(asset.path, data.dump(4));
			}

			void ResolveMaterials()
			{
				for (const std::pair<const std::string, LibraryFiles::CopyBatch::Asset>& originalEntry : assets)
				{
					const std::string& original = originalEntry.first;
					const LibraryFiles::CopyBatch::Asset& asset = originalEntry.second;
					if (asset.type == RESOURCE_TYPE::LIGHTING || asset.type == RESOURCE_TYPE::RENDER_PROFILE ||
						asset.type == RESOURCE_TYPE::SKYBOX || asset.type == RESOURCE_TYPE::RENDER_TEXTURE)
					{
						RemapCameraAsset(asset);
						continue;
					}
					if (asset.type != RESOURCE_TYPE::MATERIAL)
						continue;
					nlohmann::ordered_json material = Json::parse(GameFiles::Read(asset.path), nullptr, false);
					if (!material.is_object() || material.value("UUID", "") != original)
						continue;
					material["UUID"] = asset.id;
					std::map<std::string, LibraryFiles::CopyBatch::Asset>::iterator shader = assets.find(material.value("Shader", ""));
					if (shader != assets.end() && shader->second.type == RESOURCE_TYPE::SHADER)
						material["Shader"] = shader->second.id;
					RemapTextures(material);
					GameFiles::Replace(asset.path, material.dump(4));
				}

				for (nlohmann::ordered_json& model : models)
				{
					const std::string original = model.at("UUID").get<std::string>();
					const LibraryFiles::CopyBatch::Asset& asset = assets.at(original);
					Json imports = Json::object();
					for (const NlohmannUtilities::Item<nlohmann::ordered_json>& slotEntry : model["Imported Materials"].items())
					{
						const std::string& slot = slotEntry.key();
						nlohmann::ordered_json& entry = slotEntry.value();
						if (!entry.is_object() || entry.value("SourceModel", "") != original)
							continue;
						std::map<std::string, LibraryFiles::CopyBatch::Asset>::iterator found = assets.find(entry.value("UUID", ""));
						if (found == assets.end() || found->second.type != RESOURCE_TYPE::MATERIAL)
							continue;
						entry["UUID"] = found->second.id;
						entry["SourceModel"] = asset.id;
						RemapTextures(entry);
						imports[slot] = std::move(entry);
					}
					// A standalone model import generates its own materials and meshes.
					if (imports.empty())
						continue;
					model["Imported Materials"] = std::move(imports);
					model["Model Meshes"] = Json::array();
					model["UUID"] = asset.id;
					model["Asset Filepath"] = Utf8(asset.path.generic_wstring());
					model["Project Filepath"] = "";
					std::filesystem::path target = asset.path;
					target += ".meta";
					created.push_back(target);
					GameFiles::Write(target, model.dump(4));
				}
			}

			void CopyFile(const fs::path& from, const fs::path& to)
			{
				const std::filesystem::path extension = from.extension();
				if (!_wcsicmp(extension.c_str(), L".meta") || !_wcsicmp(extension.c_str(), L".tmp"))
					return;
				CopyMetadata(from, to);
				created.push_back(to);
				fs::copy_file(from, to);
				if (!_wcsicmp(extension.c_str(), L".cs"))
					scripts.push_back(Utf8(to.generic_wstring()));
			}

			void Copy(const Move& copy)
			{
				const std::filesystem::path from = FromUtf8(copy.source);
				const std::filesystem::path to = FromUtf8(copy.Target());
				if (!fs::is_directory(from))
				{
					CopyFile(from, to);
					return;
				}

				created.push_back(to);
				fs::create_directory(to);
				for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(from))
				{
					if (GetFileAttributesW(entry.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
					{
						throw std::runtime_error("Cannot copy a folder containing links: " + copy.source);
					}
					const std::filesystem::path target = to / entry.path().lexically_relative(from);
					if (!entry.is_directory())
					{
						CopyFile(entry.path(), target);
						continue;
					}
					created.push_back(target);
					fs::create_directory(target);
				}
			}

			void Rollback()
			{
				std::error_code ignored;
				for (std::reverse_iterator<std::vector<std::filesystem::path>::iterator> it = created.rbegin(); it != created.rend(); ++it)
				{
					fs::remove(*it, ignored);
				}
				if (!scripts.empty())
					Authoring::GetProject().Refresh();
			}
		};

		void CheckCopy(const Move& copy)
		{
			const std::filesystem::path from = FromUtf8(copy.source);
			if (!HasAccess(copy.source, FolderAccess::UserRead) || !HasAccess(copy.destination->path, FolderAccess::UserWrite))
			{
				throw std::runtime_error("Choose a readable source and a writable destination in the Library.");
			}
			CheckPath(from);
			CheckPath(FromUtf8(copy.destination->path));
			if (IsRoot(copy.source) || (fs::is_directory(from) && Contains(copy.source, copy.destination->path)))
			{
				throw std::runtime_error("A Library root cannot be copied inside itself or a descendant.");
			}
			if (!ValidName(copy.name))
				throw std::runtime_error("Choose a valid name without a path.");
			if (fs::exists(FromUtf8(copy.Target())) || fs::exists(FromUtf8(copy.Target() + ".meta")))
			{
				throw std::runtime_error("Already exists: " + copy.Target());
			}
		}

	} // namespace

	void Scan(ProjectFolder& folder)
	{
		ProjectManager::FolderSystemUpdate(&folder);
		for (ProjectFolder* child : folder.children)
		{
			Scan(*child);
		}
	}

	std::string UniqueName(const std::string& folder, const std::string& name, bool directory, const std::set<std::string>& reserved)
	{
		const auto available = [&](const std::string& candidate)
		{
			const std::filesystem::path path = FromUtf8(folder + "/" + candidate);
			const std::filesystem::path meta = FromUtf8(folder + "/" + candidate + ".meta");
			return !fs::exists(path) && !fs::exists(meta) && !reserved.contains(candidate);
		};
		if (available(name))
			return name;

		const size_t dot = directory ? std::string::npos : name.find_last_of('.');
		const std::string extension = dot == std::string::npos ? "" : name.substr(dot);
		std::string stem = name.substr(0, dot);
		int number = 0;
		const size_t space = stem.find_last_of(' ');
		if (space != std::string::npos && space > 0)
		{
			const std::string digits = stem.substr(space + 1);
			const bool numbered = !digits.empty() && digits.size() < 9 &&
				std::ranges::all_of(digits, [](unsigned char ch)
			{
				return ch >= '0' && ch <= '9';
			});
			if (numbered)
			{
				number = std::stoi(digits);
				stem.resize(space);
			}
		}

		std::string candidate;
		do
		{
			candidate = stem + " " + std::to_string(++number) + extension;
		} while (!available(candidate));
		return candidate;
	}

	std::string Apply(const std::vector<Move>& moves, ResourceProperties& resources)
	{
		Batch batch;
		try
		{
			for (const LibraryFiles::Move& move : moves)
			{
				if (!move.parent || !move.destination ||
					(!move.parent->GetFile(move.source) &&
						std::ranges::find(move.parent->children, move.source, &ProjectFolder::path) == move.parent->children.end()))
				{
					return "The selection has changed. Select the assets again.";
				}
				if (!HasAccess(move.source, FolderAccess::UserRead | FolderAccess::UserWrite) ||
					!HasAccess(move.destination->path, FolderAccess::UserWrite))
				{
					return "Choose a writable Library location.";
				}
				if (move.source == move.Target())
					return "The item is already in this location.";
				batch.Prepare(move);
			}
			batch.PrepareSettings();
			batch.Commit();
		}
		catch (const std::exception& error)
		{
			return error.what();
		}
		for (const LibraryFiles::Move& move : moves)
		{
			Reparent(move, resources);
		}
		if (ProjectHistory::current && !batch.scenes.empty())
		{
			ProjectHistory::current->ScenesMoved(batch.scenes);
		}
		resources.requestFullFolderFileCheck = true;
		return {};
	}

	std::string Copy(const std::vector<Move>& copies, ResourceProperties& resources)
	{
		CopyBatch batch;
		try
		{
			for (const LibraryFiles::Move& copy : copies)
			{
				CheckCopy(copy);
			}
			for (const LibraryFiles::Move& copy : copies)
			{
				batch.Copy(copy);
			}
			batch.ResolveMaterials();
			if (!batch.scripts.empty())
			{
				const Authoring::Result result = Authoring::GetProject().Refresh();
				if (!result.ok)
					throw std::runtime_error(result.Message());
			}
		}
		catch (const std::exception& error)
		{
			batch.Rollback();
			return error.what();
		}

		for (const LibraryFiles::Move& copy : copies)
		{
			ProjectManager::FolderSystemUpdate(copy.destination);
			const std::vector<ProjectFolder*>::iterator folder =
				std::ranges::find(copy.destination->children, copy.Target(), &ProjectFolder::path);
			// Import nested files now, so one undo covers everything the copy creates.
			if (folder != copy.destination->children.end())
				Scan(**folder);
		}
		for (const std::string& script : batch.scripts)
		{
			LOG(LOG_TYPE::ATTENTION, "Rename the class in %s. Scripts cannot compile while two files define it.", script.c_str());
		}
		resources.requestFullFolderFileCheck = true;
		return {};
	}
} // namespace LibraryFiles
