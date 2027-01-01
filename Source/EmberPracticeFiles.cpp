#include "EmberPracticeFiles.h"
#include "Tools/NlohmannUtilities.h"
#include "BackgroundJobManager.h"
#include "EmberVault.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include "ScriptRuntime.h"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

namespace Ember::PracticeFiles
{
	namespace
	{
		using Json = nlohmann::ordered_json; // Scenes keep their order.
		using Names = std::map<std::string, std::string>; // Old IDs and paths with their new ones.
		constexpr const char* packagesFile = "packages.json";

		void Discard(const fs::path& staging)
		{
			std::error_code ignored;
			fs::remove_all(staging, ignored);
		}

		fs::path Sidecar(fs::path path)
		{
			path += ".meta";
			return path;
		}

		std::string Name(const fs::path& path)
		{
			return Utf8(path.generic_wstring());
		}

		bool IsScript(const fs::path& path)
		{
			return Extension(Name(path)) == ".cs";
		}

		// Assets that point to other assets by ID.
		bool HasReferences(const fs::path& path)
		{
			const std::string extension = Extension(Name(path));
			return extension == ".sc" || extension == ".prefab" || extension == ".skybox" || extension == ".rendertexture" ||
				extension == ".material" || extension == ".mat";
		}

		std::string ReadText(const fs::path& path)
		{
			std::string text = GameFiles::Read(path);
			if (text.starts_with("\xef\xbb\xbf"))
				text.erase(0, 3);
			return text;
		}

		std::vector<fs::path> ListFiles(const fs::path& root)
		{
			std::vector<fs::path> files;
			if (!fs::is_directory(root))
				return files;
			for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator(root))
			{
				const std::string extension = Extension(Name(entry.path()));
				if (entry.is_regular_file() && extension != ".meta" && extension != ".tmp")
					files.push_back(entry.path().lexically_relative(root));
			}
			std::ranges::sort(files);
			return files;
		}

		Json ReadSidecar(const fs::path& asset)
		{
			const std::filesystem::path path = Sidecar(asset);
			if (!fs::exists(path))
				return Json::object();
			nlohmann::ordered_json data = Json::parse(GameFiles::Read(path), nullptr, false);
			return data.is_object() ? data : Json::object();
		}

		std::string ReadId(const fs::path& asset)
		{
			return ReadSidecar(asset).value("UUID", "");
		}

		bool Same(const fs::path& first, const fs::path& second)
		{
			if (!fs::exists(second) || fs::file_size(first) != fs::file_size(second))
				return false;
			// Copies keep the time of their original, so large assets are rarely read.
			return fs::last_write_time(first) == fs::last_write_time(second) || GameFiles::Read(first) == GameFiles::Read(second);
		}

		// Every project imports the engine's packages with its own IDs.
		Json ReadPackages(const fs::path& project)
		{
			Json packages = Json::object();
			for (const std::filesystem::path& file : ListFiles(project / "Packages"))
			{
				const nlohmann::ordered_json data = ReadSidecar(project / "Packages" / file);
				nlohmann::ordered_json& ids = packages[Name(file)] = Json::array({data.value("UUID", "")});
				for (const nlohmann::ordered_json& mesh : data.value("Model Meshes", Json::array()))
				{
					ids.push_back(mesh.value("Uuid", ""));
				}
			}
			return packages;
		}

		void MapPackages(const Json& from, const Json& to, Names& names)
		{
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& fileEntry : from.items())
			{
				const std::string& file = fileEntry.key();
				const nlohmann::ordered_json& ids = fileEntry.value();
				if (!to.contains(file) || to.at(file).size() != ids.size())
					continue;
				for (size_t i = 0; i < ids.size(); ++i)
				{
					const std::string before = ids[i].get<std::string>(), after = to.at(file)[i].get<std::string>();
					if (!before.empty() && !after.empty())
						names[before] = after;
				}
			}
		}

		// IDs and asset paths are always complete strings in scenes, materials and scripts.
		std::string ReplaceQuoted(const std::string& text, const Names& names)
		{
			std::string result;
			size_t position = 0;
			while (position < text.size())
			{
				const size_t start = text.find('"', position);
				const size_t end = start == text.npos ? text.npos : text.find('"', start + 1);
				if (end == text.npos)
					break;
				result += text.substr(position, start + 1 - position);
				const std::map<std::string, std::string>::const_iterator name = names.find(text.substr(start + 1, end - start - 1));
				if (name == names.end())
				{
					position = start + 1;
					continue;
				}
				result += name->second + '"';
				position = end + 1;
			}
			return result + text.substr(position);
		}

		struct Scripts
		{
			Json files = Json::array(); // In the format of the compiler.
			std::set<std::string> ids, types;
			bool compiles = true;
		};

		std::string ScopedType(const std::string& type, const std::set<std::string>& types, const std::string& scope)
		{
			// Fields hold a type, an array or a list of it.
			const bool list = type.starts_with("List<") && type.ends_with('>'), array = type.ends_with("[]");
			std::string name = list ? type.substr(5, type.size() - 6) : array ? type.substr(0, type.size() - 2) : type;
			if (!types.contains(name))
				return type;
			name = scope + "." + name;
			return list ? "List<" + name + ">" : array ? name + "[]" : name;
		}

		// Scenes and prefabs name the class and the field types of every attached script.
		void RenameClasses(Json& data, const Scripts& scripts, const std::string& scope)
		{
			if (!data.is_structured())
				return;
			if (data.is_object() && data.contains("className") && data.contains("assetId") && data.at("assetId").is_string() &&
				scripts.ids.contains(data.at("assetId").get<std::string>()))
			{
				data["className"] = scope + "." + data.at("className").get<std::string>();
				for (nlohmann::ordered_json& field : data.value("fields", Json::object()))
				{
					if (field.contains("type") && field.at("type").is_string())
						field["type"] = ScopedType(field.at("type"), scripts.types, scope);
				}
				return;
			}
			for (nlohmann::ordered_json& value : data)
			{
				RenameClasses(value, scripts, scope);
			}
		}

		Json ReadScripts(const fs::path& project)
		{
			Json scripts = Json::array();
			for (const char* root : {"Assets", folder})
			{
				for (const std::filesystem::path& file : ListFiles(project / root))
				{
					if (IsScript(file))
					{
						const std::filesystem::path path = project / root / file;
						scripts.push_back({{"path", Name(fs::path(root) / file)}, {"id", ReadId(path)}, {"text", ReadText(path)}});
					}
				}
			}
			return scripts;
		}

		bool Compiles(const Json& scripts, const Json& projectScripts)
		{
			nlohmann::ordered_json files = projectScripts;
			std::set<std::string> paths;
			for (const nlohmann::ordered_json& script : scripts)
			{
				files.push_back(script);
				paths.insert(script.at("path").get<std::string>());
			}
			const nlohmann::ordered_json result = ::Scripts::Invoke({{"tool", "analyze"}, {"files", files}});
			// Errors in the user's own scripts say nothing about this run.
			return std::ranges::none_of(result.at("diagnostics"), [&](const Json& item)
			{
				return item.at("severity") == "Error" && paths.contains(item.at("path").get<std::string>());
			});
		}

		Scripts PrepareScripts(const fs::path& project, const fs::path& source, const std::vector<fs::path>& files, const std::string& name,
			const std::string& scope, const Names& names)
		{
			Scripts scripts;
			for (const std::filesystem::path& file : files)
			{
				if (!IsScript(file))
					continue;
				const std::map<std::string, std::string>::const_iterator id = names.find(ReadId(source / file));
				if (id != names.end())
					scripts.ids.insert(id->second);
				scripts.files.push_back({{"path", name + "/" + Name(file)}, {"id", id == names.end() ? "" : id->second},
					{"text", ReplaceQuoted(ReadText(source / file), names)}});
			}
			if (scripts.files.empty())
				return scripts;
			const nlohmann::ordered_json enclosed = ::Scripts::Invoke({{"tool", "enclose"}, {"files", scripts.files}, {"scope", scope}});
			enclosed.at("types").get_to(scripts.types);
			nlohmann::ordered_json scoped = scripts.files;
			for (size_t i = 0; i < scoped.size(); ++i)
			{
				scoped[i]["text"] = enclosed.at("texts").at(i);
			}
			scripts.compiles = Compiles(scoped, ReadScripts(project));
			if (scripts.compiles)
				scripts.files = std::move(scoped);
			return scripts;
		}

		void WriteSidecar(const fs::path& source, const fs::path& target, const std::string& path, const Names& names)
		{
			nlohmann::ordered_json data = ReadSidecar(source);
			const std::map<std::string, std::string>::const_iterator id = names.find(data.value("UUID", ""));
			if (id == names.end())
				return; // The editor creates it.
			data["UUID"] = id->second;
			data["Asset Filepath"] = path;
			data["Project Filepath"] = ""; // The generated cache belongs to the practice copy.
			GameFiles::Write(Sidecar(target), data.dump(4));
		}

		void WriteFiles(const fs::path& source, const std::vector<fs::path>& files, const std::string& name, const Work& work,
			const Names& names, const Scripts& scripts, const fs::path& target)
		{
			size_t script = 0;
			for (size_t i = 0; i < files.size(); ++i)
			{
				BackgroundJobManager::ReportProgress(i, files.size());
				const std::filesystem::path& file = files[i];
				const std::string path = name + "/" + Name(file);
				if (IsScript(file))
				{
					const std::string text = scripts.files.at(script++).at("text").get<std::string>();
					// One script with errors would stop the whole project from compiling.
					GameFiles::Write(target / (scripts.compiles ? file : fs::path(file.wstring() + L".txt")), text);
					if (scripts.compiles)
						WriteSidecar(source / file, target / file, path, names);
					continue;
				}
				if (HasReferences(file))
				{
					std::string text = ReplaceQuoted(ReadText(source / file), names);
					nlohmann::ordered_json data = Json::parse(text, nullptr, false);
					if (scripts.compiles && !scripts.ids.empty() && !data.is_discarded())
					{
						RenameClasses(data, scripts, work.scope);
						text = data.dump(4);
					}
					GameFiles::Write(target / file, text);
				}
				else
				{
					fs::create_directories((target / file).parent_path());
					fs::copy_file(source / file, target / file);
				}
				WriteSidecar(source / file, target / file, path, names);
			}
			BackgroundJobManager::ReportProgress(files.size(), files.size());
		}
	}

	void Keep(const fs::path& project, const fs::path& original, const std::string& scenePath, const fs::path& target)
	{
		const std::filesystem::path source = project / "Assets";
		const std::vector<std::filesystem::path> files = ListFiles(source);
		std::set<fs::path> kept;
		std::set<std::string> ids;
		const auto keep = [&](const fs::path& file)
		{
			if (!kept.insert(file).second)
				return;
			if (const std::string id = ReadId(source / file); !id.empty())
				ids.insert(id);
		};

		bool replacedScript = false;
		for (const std::filesystem::path& file : files)
		{
			const bool scene = "Assets/" + Name(file) == scenePath;
			if (!original.empty() && !scene && Same(source / file, original / "Assets" / file))
				continue;
			// Practice cannot make models. A moved one is still in the user's project.
			if (!original.empty() && ReadSidecar(source / file).contains("Model Meshes"))
				continue;
			keep(file);
			replacedScript |= IsScript(file) && fs::exists(original / "Assets" / file);
		}
		// Unchanged assets that use a changed one would still show the user's version.
		for (size_t before = 0; before != kept.size();)
		{
			before = kept.size();
			for (const std::filesystem::path& file : files)
			{
				if (kept.contains(file))
					continue;
				if (IsScript(file))
				{
					if (replacedScript)
						keep(file);
					continue;
				}
				if (!HasReferences(file) || Extension(Name(file)) == ".sc")
					continue;
				const std::string text = ReadText(source / file);
				if (std::ranges::any_of(ids, [&](const std::string& id)
				{
					return text.contains(id);
				}))
					keep(file);
			}
		}

		for (const std::filesystem::path& file : kept)
		{
			const std::filesystem::path to = target / "Assets" / file;
			fs::create_directories(to.parent_path());
			fs::copy_file(source / file, to);
			if (fs::exists(Sidecar(source / file)))
				fs::copy_file(Sidecar(source / file), Sidecar(to));
		}
		GameFiles::Write(target / packagesFile, ReadPackages(project).dump());
	}

	Staged Stage(const fs::path& project, const Work& run)
	{
		const std::filesystem::path source = run.files / "Assets";
		const std::vector<std::filesystem::path> files = ListFiles(source);
		const std::string name = std::string(folder) + "/" + run.name;

		Names names;
		MapPackages(Json::parse(GameFiles::Read(run.files / packagesFile)), ReadPackages(project), names);
		for (const std::filesystem::path& file : files)
		{
			if (const std::string id = ReadId(source / file); !id.empty())
				names[id] = LS_UUID::Generate();
			names["Assets/" + Name(file)] = name + "/" + Name(file);
		}
		const Ember::PracticeFiles::Scripts scripts = PrepareScripts(project, source, files, name, run.scope, names);

		Staged staged{project / ".lightsteam" / ("Practice-" + LS_UUID::Generate()), project / Native(name)};
		if (!scripts.compiles)
			staged.notes = run.name + ": its scripts do not compile, so they were saved as .cs.txt files.\n";
		try
		{
			WriteFiles(source, files, name, run, names, scripts, staged.files);
		}
		catch (...)
		{
			Discard(staged.files);
			throw;
		}
		return staged;
	}

	void Publish(const Staged& run)
	{
		try
		{
			if (fs::exists(run.target))
				throw std::runtime_error("The folder already exists.");
			fs::create_directories(run.target.parent_path());
			fs::rename(run.files, run.target);
		}
		catch (...)
		{
			Discard(run.files);
			throw;
		}
	}
}
