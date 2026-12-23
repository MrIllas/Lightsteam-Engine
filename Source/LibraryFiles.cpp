#include "Globals.h"
#include "LibraryFiles.h"
#include "Authoring.h"
#include "GameConfig.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"

#include <algorithm>
#include <filesystem>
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

	bool ValidName(const std::string& name)
	{
		if (name.empty() || name.back() == '.' || name.back() == ' ' ||
			name.find_first_of("\\/:*?\"<>|") != std::string::npos) return false;
		if (std::ranges::any_of(name, [](unsigned char ch) { return ch < 32; })) return false;

		// Windows reserves device names even when followed by an extension.
		const auto device = name.substr(0, name.find('.'));
		for (auto reserved : {"NUL", "AUX", "CON", "PRN", "CONIN$", "CONOUT$"})
		{
			if (!_stricmp(device.c_str(), reserved)) return false;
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
			if (path.empty() || *path.begin() != "Assets" || path != path.lexically_normal())
			{
				throw std::runtime_error("Choose a location inside Assets.");
			}

			fs::path current;
			for (const auto& part : path)
			{
				current /= part;
				const auto attributes = GetFileAttributesW(current.c_str());
				if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
				{
					throw std::runtime_error("Missing or linked asset: " + Utf8(current));
				}
			}
		}

		void CheckScripts(const Move& move)
		{
			const auto target = move.Target();
			for (const auto& [path, document] : Authoring::GetProject().Buffers())
			{
				if (Contains(target, path))
				{
					throw std::runtime_error("A script already uses the destination: " + path);
				}
				if (!Contains(move.source, path)) continue;
				if (document.Dirty())
				{
					throw std::runtime_error("Save or discard changes to " + path + " first.");
				}

				// Refresh creates an ID for an untracked script. Never let a missing
				// sidecar silently turn an existing behaviour into a different asset.
				const auto meta = FromUtf8(path + ".meta");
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
				auto oldPath = from.generic_u8string();
				auto newPath = to.generic_u8string();
				scenes.emplace(std::string(oldPath.begin(), oldPath.end()), std::string(newPath.begin(), newPath.end()));
			}

			void PrepareSettings()
			{
				if (scenes.empty()) return;
				if (ProjectHistory::current) ProjectHistory::current->CheckSettings(true);
				if (!fs::exists("BuildSettings.json")) return;
				const auto original = GameFiles::Read("BuildSettings.json");
				auto settings = nlohmann::ordered_json::parse(original);
				bool changed = false;
				auto update = [&](nlohmann::ordered_json& paths)
				{
					for (auto& path : paths)
					{
						auto it = scenes.find(path.get<std::string>());
						if (it == scenes.end()) continue;
						path = it->second;
						changed = true;
					}
				};
				if (settings.contains("game") && settings.at("game").contains("scenes")) update(settings["game"]["scenes"]);
				if (settings.contains("disabledScenes")) update(settings["disabledScenes"]);
				if (changed) metadata.push_back({"BuildSettings.json", original, settings.dump(2)});
			}

			void PrepareMetadata(const fs::path& from, const fs::path& to)
			{
				const auto original = GameFiles::Read(from);
				auto data = nlohmann::ordered_json::parse(original, nullptr, false);
				if (!data.is_object() || !data.contains("Asset Filepath"))
				{
					throw std::runtime_error("Cannot update metadata: " + Utf8(from));
				}

				auto asset = to;
				asset.replace_extension();
				const auto path = asset.generic_u8string();
				data["Asset Filepath"] = std::string(path.begin(), path.end());
				if (data.value("Name", "") == Utf8(from.stem().stem()))
				{
					data["Name"] = Utf8(asset.stem());
				}
				metadata.push_back({to, original, data.dump(4)});
			}

			void Prepare(const Move& move)
			{
				const auto from = FromUtf8(move.source);
				const auto to = FromUtf8(move.Target());
				const auto folder = FromUtf8(move.destination->path);
				if (!ValidName(move.name) || from.parent_path() != FromUtf8(move.parent->path))
				{
					throw std::runtime_error("Choose a valid name without a path.");
				}
				if (from == "Assets" || Contains(move.source, move.destination->path))
				{
					throw std::runtime_error("A folder cannot be moved into itself or a descendant.");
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

				const auto fromMeta = FromUtf8(move.source + ".meta");
				const auto toMeta = FromUtf8(move.Target() + ".meta");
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
					if (from.extension() == ".sc") PrepareScene(from, to);
					if (!_wcsicmp(from.extension().c_str(), L".cs")) hasScripts = true;
					return;
				}

				for (const auto& entry : fs::recursive_directory_iterator(from))
				{
					const auto& path = entry.path();
					if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
					{
						throw std::runtime_error("Cannot move a folder containing links: " + move.source);
					}
					if (entry.is_directory()) continue;
					if (path.extension() == ".sc") PrepareScene(path, to / path.lexically_relative(from));
					if (!_wcsicmp(path.extension().c_str(), L".cs")) hasScripts = true;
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
					for (const auto& rename : renames)
					{
						if (!MoveFileW(rename.from.c_str(), rename.to.c_str()))
						{
							const auto error = GetLastError();
							throw std::runtime_error("Cannot move " + Utf8(rename.from) + ": " +
								std::system_category().message(error));
						}
						++moved;
					}
					for (const auto& edit : metadata)
					{
						GameFiles::Replace(edit.target, edit.updated);
						++written;
					}
					if (hasScripts)
					{
						const auto result = Authoring::GetProject().Refresh();
						if (!result.ok) throw std::runtime_error(result.Message());
					}
				}
				catch (const std::exception& error)
				{
					std::string failures;
					while (written)
					{
						const auto& edit = metadata[--written];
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
						const auto& rename = renames[--moved];
						if (!MoveFileW(rename.to.c_str(), rename.from.c_str())) failures += "\n" + Utf8(rename.to);
					}
					if (hasScripts) Authoring::GetProject().Refresh();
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
			folder.path = parent.path + "/" + folder.name;
			for (auto* file : folder.projectItem)
			{
				SetFilePath(*file, folder);
			}
			for (auto* child : folder.children)
			{
				SetFolderPath(*child, folder);
			}
		}

		// Reparent existing objects so selection, the current folder and resource IDs
		// survive moves of any ancestor. A rescan alone would leave stale duplicates.
		void Reparent(const Move& move, ResourceProperties& resources)
		{
			if (auto* file = move.parent->GetFile(move.source))
			{
				std::erase(move.parent->projectItem, file);
				move.destination->projectItem.push_back(file);
				file->name = move.name;
				SetFilePath(*file, *move.destination);
			}
			else
			{
				auto& children = move.parent->children;
				auto* folder = *std::ranges::find(children, move.source, &ProjectFolder::path);
				std::erase(children, folder);
				move.destination->children.push_back(folder);
				folder->name = move.name;
				SetFolderPath(*folder, *move.destination);
			}

			for (const auto& [id, resource] : resources.resources)
			{
				if (!resource) continue;
				auto path = resource->GetAssetsFile();
				if (!Contains(move.source, path)) continue;
				if (path == move.source && resource->GetName() == ProjectManager::GetFilename(path))
				{
					resource->SetName(ProjectManager::GetFilename(move.name));
				}
				path.replace(0, move.source.size(), move.Target());
				resource->SetAssetsFile(path);
			}
		}
	} // namespace

	std::string Apply(const std::vector<Move>& moves, ResourceProperties& resources)
	{
		Batch batch;
		try
		{
			for (const auto& move : moves)
			{
				if (!move.parent || !move.destination ||
					(!move.parent->GetFile(move.source) &&
						std::ranges::find(move.parent->children, move.source, &ProjectFolder::path) == move.parent->children.end()))
				{
					return "The selection has changed. Select the assets again.";
				}
				if (move.source == move.Target()) return "The item is already in this location.";
				batch.Prepare(move);
			}
			batch.PrepareSettings();
			batch.Commit();
		}
		catch (const std::exception& error)
		{
			return error.what();
		}
		for (const auto& move : moves)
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
} // namespace LibraryFiles
