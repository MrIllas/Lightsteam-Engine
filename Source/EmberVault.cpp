#define NOMINMAX
#include "EmberVault.h"
#include "GameConfig.h"
#include "ModuleFileSystem.h"
#include "LSUUID.h"
#include <algorithm>
#include <format>
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")

namespace Ember
{
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(File, id, name, family, asset, version, generated, created, sourceWindows)

	std::string Utf8(const fs::path& path)
	{
		std::u8string s = path.generic_u8string();
		return {reinterpret_cast<const char*>(s.data()), s.size()};
	}
	fs::path Native(const std::string& path)
	{
		return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(path.data()), path.size()));
	}
	std::string LowerCase(std::string value)
	{
		for (char& ch : value)
		{
			ch = char(std::tolower(static_cast<unsigned char>(ch)));
		}
		return value;
	}
	std::string Extension(const std::string& name)
	{
		return LowerCase(Utf8(Native(name).extension()));
	}
	bool ValidFileName(const std::string& name)
	{
		if (name.empty() || name.back() == '.' || name.back() == ' ' || name.find_first_of("\\/:*?\"<>|") != name.npos ||
			std::ranges::any_of(name, [](unsigned char c)
		{
			return c < 32;
		}))
			return false;
		std::string stem = LowerCase(name.substr(0, name.find('.')));
		return stem != "con" && stem != "prn" && stem != "nul" && stem != "aux" && stem != "conin$" && stem != "conout$" &&
			!(stem.size() == 4 && (stem.starts_with("lpt") || stem.starts_with("com")) && std::isdigit(stem.back()));
	}

	static bool Matches(const std::string& name, std::string_view types)
	{
		const std::string suffix = Extension(name);
		return !suffix.empty() && types.contains(" " + suffix + " ");
	}
	bool DocumentFile(const std::string& name)
	{
		return Matches(name, " .md .markdown .txt .json .lssui .uitheme .uianim .spriteatlas ");
	}
	bool SourceCode(const std::string& name)
	{
		return Matches(name, " .cs .shader .hlsl .hlsli .lss ");
	}
	bool Importable(const std::string& name)
	{
		return DocumentFile(name) || SourceCode(name) ||
			Matches(name, " .fbx .dae .glb .gltf .png .dds .tga .material .mat .ttf .otf .wav .mp3 .ogg .flac .playlist ");
	}
	bool ImageFile(const std::string& name)
	{
		return Matches(name, " .png .jpg .jpeg .bmp .gif .dds .tga .webp .tiff .tif .ico ");
	}
	bool ModelFile(const std::string& name)
	{
		return Matches(name, " .obj .fbx .dae .glb .gltf ");
	}
	bool ArchiveFile(const std::string& name)
	{
		return Matches(name, " .zip .7z .docx .pptx .xlsx ");
	}
	bool TextFile(const std::string& name)
	{
		return SourceCode(name) ||
			Matches(name,
				" .txt .md .markdown .json .xml .yaml .yml .toml .ini .csv .log .html .css .ts .tsx .jsx .js .py .c .h .cpp .hpp .cc .rs .java .go .rb .lua .glsl .vert .frag .hlsl .sql .sh .ps1 .svg .mat .material .sc ");
	}

	std::string SizeLabel(uint64_t bytes)
	{
		if (bytes < 1024)
			return std::to_string(bytes) + " B";
		if (bytes < 1048576)
			return std::format("{:.1f} KiB", bytes / 1024.);
		return std::format("{:.1f} MiB", bytes / 1048576.);
	}

	bool InVault(const fs::path& file)
	{
		for (const std::filesystem::path& part : fs::weakly_canonical(fs::absolute(file)))
		{
			if (!_wcsicmp(part.c_str(), L"Ember's Vault"))
				return true;
		}
		return false;
	}

	static void Safe(const fs::path& p)
	{
		DWORD flags = GetFileAttributesW(p.c_str());
		if (flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT))
		{
			throw std::runtime_error("Linked Vault paths are not supported.");
		}
	}
	static bool ValidId(const std::string& id)
	{
		return id.size() == 36 && id.find_first_not_of("0123456789abcdefABCDEF-") == id.npos;
	}
	Permissions File::Needs() const
	{
		if (asset.empty())
			return sourceWindows;
		return sourceWindows | Access::Library | ((SourceCode(name) || DocumentFile(name)) ? Access::Code : 0);
	}

	Json Vault::Open(const fs::path& project)
	{
		root.clear();
		files.clear();
		revision.clear();
		error.clear();
		std::filesystem::path folder = fs::canonical(project) / "Ember's Vault";
		Safe(folder);
		for (const char* sub : {"Attachments", "Generated", "Archives", "Scenes"})
		{
			Safe(folder / sub);
			fs::create_directories(folder / sub);
		}
		const std::filesystem::path index = folder / "session.json";
		Safe(index);
		Json data = Json::object();
		if (fs::exists(index))
		{
			revision = GameFiles::Read(index);
			data = Json::parse(revision);
			if (data.at("format") != 1)
				throw std::runtime_error("Unknown Vault format.");
			data.at("files").get_to(files);
			for (std::pair<const std::string, Ember::File>& idEntry : files)
			{
				const std::string& id = idEntry.first;
				Ember::File& file = idEntry.second;
				if (id != file.id || !ValidId(id) || !ValidId(file.family) || !ValidFileName(file.name) || file.version < 1)
				{
					throw std::runtime_error("Invalid Vault entry.");
				}
			}
		}
		root = folder;
		return data;
	}

	void Vault::Save(Json state)
	{
		if (!Enabled())
			return;
		std::filesystem::path index = root / "session.json";
		Safe(root);
		Safe(index);
		state["format"] = 1;
		state["files"] = files;
		std::string data = state.dump(-1, ' ', false, Json::error_handler_t::replace);
		if (data == revision)
			return;
		if (fs::exists(index) ? GameFiles::Read(index) != revision : !revision.empty())
		{
			throw std::runtime_error("This Vault changed in another editor. Reopen the project.");
		}
		GameFiles::Replace(index, data);
		revision = std::move(data);
	}

	void Vault::StoreArchive(const Json& history)
	{
		int64_t now = std::time(nullptr);
		std::tm local{};
		localtime_s(&local, &now);
		char time[32]{};
		std::strftime(time, sizeof(time), "%Y-%m-%d_%H-%M-%S", &local);
		const std::string id = std::string(time) + "_" + LS_UUID::Generate() + ".json";
		const std::filesystem::path path = root / "Archives" / id;
		Safe(root);
		Safe(path.parent_path());
		Safe(path);
		if (!Enabled() || fs::exists(path))
			throw std::runtime_error("Cannot reserve archive.");
		const std::string bytes = history.dump();
		GameFiles::Replace(path, bytes);
		if (GameFiles::Read(path) != bytes || ReadArchive(id) != history)
		{
			throw std::runtime_error("Archive verification failed.");
		}
	}

	std::string Vault::StoreScene(const std::string& scene)
	{
		if (!Enabled())
			throw std::runtime_error("Vault unavailable.");
		constexpr size_t limit = 32 * 1024 * 1024;
		if (scene.size() > limit)
			throw std::runtime_error("The scene is too large to keep.");
		Safe(root);
		Safe(root / "Scenes");
		const std::string hash = std::format("{:016x}", std::hash<std::string>{}(scene));
		for (int copy = 0;; ++copy)
		{
			const std::string name = hash + (copy ? "-" + std::to_string(copy) : "") + ".json";
			const std::filesystem::path path = root / "Scenes" / name;
			Safe(path);
			if (!fs::exists(path))
			{
				GameFiles::Replace(path, scene);
				return name;
			}
			if (GameFiles::Read(path) == scene)
				return name;
		}
	}

	std::string Vault::ReadScene(const std::string& name) const
	{
		if (!Enabled() || !ValidFileName(name) || Extension(name) != ".json")
			throw std::runtime_error("Invalid scene copy.");
		const std::filesystem::path path = root / "Scenes" / Native(name);
		Safe(root);
		Safe(path.parent_path());
		Safe(path);
		return GameFiles::Read(path);
	}

	std::vector<std::string> Vault::Archives() const
	{
		std::vector<std::string> result;
		if (!Enabled())
			return result;
		Safe(root);
		Safe(root / "Archives");
		for (const std::filesystem::directory_entry& item : fs::directory_iterator(root / "Archives"))
		{
			if (item.path().extension() == ".json" && item.is_regular_file())
			{
				result.push_back(Utf8(item.path().filename()));
			}
		}
		std::ranges::sort(result, std::greater<>());
		return result;
	}

	Json Vault::ReadArchive(const std::string& id) const
	{
		if (!Enabled() || !ValidFileName(id) || Extension(id) != ".json")
			throw std::runtime_error("Invalid archive name.");
		std::filesystem::path path = root / "Archives" / Native(id);
		Safe(root);
		Safe(path.parent_path());
		Safe(path);
		nlohmann::json data = Json::parse(GameFiles::Read(path));
		if (!data.at("turns").is_array())
			throw std::runtime_error("Invalid archive.");
		return data;
	}

	std::string Vault::TeamTranscript(const Json& team)
	{
		std::string text;
		text += "\n### Team\n\n" + team.at("board").get<std::string>() + "\n";
		for (const nlohmann::json& event : team.at("events"))
			text += "\n- " + event.at("name").get<std::string>() + "  " + event.at("text").get<std::string>();
		for (const nlohmann::json& w : team.at("workers"))
		{
			text += "\n\n#### " + w.at("name").get<std::string>() + " - " + w.at("specialty").get<std::string>() + "\n\n" +
				w.at("assignment").get<std::string>() + "\n\n" + w.at("report").get<std::string>() + "\n";
			for (const nlohmann::json& run : w.at("conversation").at("turns"))
			{
				text += "\n" + run.value("progress", "") + "\n";
				for (const nlohmann::json& step : run.at("steps"))
				{
					if (step.at("action") == "search_web")
						continue;
					text += "\n" + step.at("action").get<std::string>() + "\n" + step.at("result").get<std::string>() + "\n";
				}
			}
		}
		return text;
	}

	std::string Vault::Transcript(const Json& history, bool detailed)
	{
		std::string text = "# " + history.at("title").get<std::string>() + "\n";
		for (const nlohmann::json& turn : history.at("turns"))
		{
			const std::string prompt = turn.at("user").get<std::string>();
			if (!prompt.empty())
				text += "\n## You\n\n" + prompt + "\n";
			text += "\n## Ember\n\n" + turn.at("assistant").get<std::string>() + "\n";
			if (turn.contains("team"))
				text += TeamTranscript(turn.at("team"));
			if (!detailed)
			{
				std::string error = turn.value("error", "");
				if (!error.empty())
					text += "\n" + error + "\n";
				for (const nlohmann::json& step : turn.at("steps"))
				{
					if (step.at("action") == "search_web")
						continue;
					text += "\n" + step.at("action").get<std::string>() + "\n" + step.at("result").get<std::string>() + "\n";
				}
				for (const char* group : {"attached", "generated"})
				{
					for (const nlohmann::json& file : turn.at(group))
					{
						text += "\n" + history.at("files").value(file.get<std::string>(), "Missing file") + "\n";
					}
				}
			}
			else
			{
				if (turn.contains("web"))
				{
					for (const nlohmann::json& record : turn.at("web"))
					{
						text += "\n### Web research by " + record.at("author").get<std::string>() + "\n\n" +
							record.at("query").get<std::string>() + "\n\n" + record.at("findings").get<std::string>() + "\n";
						for (const nlohmann::json& source : record.at("sources"))
						{
							text += "\n- [" + source.at("title").get<std::string>() + "](" + source.at("url").get<std::string>() + ")";
						}
						text += "\n";
					}
				}
				nlohmann::json details = turn;
				details.erase("user");
				details.erase("assistant");
				text += "\n```json\n" + details.dump(2) + "\n```\n";
			}
		}
		if (!detailed && !history.at("draft").empty())
			text += "\n## Draft\n\n" + history.at("draft").get<std::string>() + "\n";
		if (detailed)
		{
			nlohmann::json metadata = history;
			metadata.erase("turns");
			text += "\n## Conversation details\n\n```json\n" + metadata.dump(2) + "\n```\n";
		}
		return text;
	}

	std::string Vault::ExportArchive(const std::string& id) const
	{
		std::string text = Transcript(ReadArchive(id), true);
		std::filesystem::path path = root / "Archives" / Native(id);
		path.replace_extension(".md");
		Safe(path);
		if (fs::exists(path))
			throw std::runtime_error("That Markdown export already exists in Archives.");
		GameFiles::Replace(path, text);
		return Utf8(path);
	}

	fs::path Vault::Path(const File& file) const
	{
		if (!Enabled() || !ValidFileName(file.name) || !ValidId(file.id))
			throw std::runtime_error("Invalid Vault path.");
		if (!file.asset.empty())
		{
			std::string p = resolve ? resolve(file.asset) : "";
			if (!FileSystemProperties::Instance()->CanUserRead(p) || p.contains('\\') || p.contains("/../") ||
				Extension(file.name) != Extension(p))
			{
				return {};
			}
			fs::path current;
			for (const std::filesystem::path& part : Native(p))
			{
				current /= part;
				Safe(current);
			}
			return current;
		}
		Safe(root);
		std::filesystem::path folder = root / (file.generated ? "Generated" : "Attachments");
		Safe(folder);
		folder /= file.id;
		Safe(folder);
		std::filesystem::path p = folder / Native(file.name);
		Safe(p);
		return p;
	}

	File& Vault::ById(const std::string& id)
	{
		if (!files.contains(id))
			throw std::runtime_error("File is no longer available.");
		Ember::File& file = files.at(id);
		if (!file.asset.empty() && resolve)
		{
			const std::string current = resolve(file.asset);
			if (!current.empty() && Extension(current) == Extension(file.name))
			{
				file.name = Utf8(Native(current).filename());
			}
		}
		return file;
	}
	File& Vault::Add(File file, const fs::path& source, const std::string* data)
	{
		file.id = LS_UUID::Generate();
		file.created = std::time(nullptr);
		if (file.family.empty())
			file.family = file.id;
		for (std::pair<const std::string, Ember::File>& idEntry : files)
		{
			Ember::File& other = idEntry.second;
			if (file.family == other.family)
				file.version = std::max(file.version, other.version + 1);
		}
		if (file.asset.empty())
		{
			const std::filesystem::path target = Path(file);
			if (!fs::create_directory(target.parent_path()))
				throw std::runtime_error("Cannot reserve a Vault folder.");
			if (data)
				GameFiles::Replace(target, *data);
			else
			{
				std::filesystem::path temp = target.parent_path() / "copy.tmp";
				if (target == temp)
					temp += L".part";
				try
				{
					fs::copy_file(source, temp);
					fs::rename(temp, target);
				}
				catch (...)
				{
					std::error_code ec;
					fs::remove(temp, ec);
					throw;
				}
			}
		}
		return files.emplace(file.id, file).first->second;
	}
	std::string Vault::ProjectRelative(const fs::path& absolute) const
	{
		std::wstring prefix = root.parent_path().native();
		if (!prefix.ends_with(L'\\'))
			prefix += L'\\';
		const std::wstring& path = absolute.native();
		if (path.size() <= prefix.size() || _wcsnicmp(path.c_str(), prefix.c_str(), prefix.size()))
			return {};
		return Utf8(path.substr(prefix.size()));
	}
	File& Vault::Attach(const fs::path& source)
	{
		if (!fs::is_regular_file(source))
			throw std::runtime_error("Choose a regular file.");
		const std::filesystem::path absolute = fs::canonical(source);
		if (InVault(absolute))
		{
			for (std::pair<const std::string, Ember::File>& idEntry : files)
			{
				Ember::File& file = idEntry.second;
				if (file.asset.empty() && Path(file) == absolute)
					return file;
			}
			throw std::runtime_error("Use the Vault browser to attach a saved file.");
		}
		File file;
		file.name = Utf8(absolute.filename());
		const std::string relative = ProjectRelative(absolute);
		const FileSystemProperties& library = *FileSystemProperties::Instance();
		if (library.IsProjectPath(relative))
		{
			if (!library.CanUserRead(relative) || !library.CanAIRead(relative))
			{
				throw std::runtime_error("This folder is not available to Ember.");
			}
			file.asset = identify ? identify(relative) : "";
			if (file.asset.empty())
				throw std::runtime_error("This Library item has no registered asset ID.");
			for (std::pair<const std::string, Ember::File>& idEntry : files)
			{
				const std::string& id = idEntry.first;
				Ember::File& item = idEntry.second;
				if (item.asset == file.asset)
					return ById(id);
			}
		}
		return Add(file, absolute, nullptr);
	}
	File& Vault::Store(std::string name, const std::string& bytes, bool generated, std::string family)
	{
		File file;
		file.name = std::move(name);
		file.family = std::move(family);
		file.generated = generated;
		return Add(file, {}, &bytes);
	}
	File& Vault::Restore(const File& file)
	{
		File copy;
		copy.family = file.family;
		copy.sourceWindows = file.sourceWindows;
		copy.generated = file.generated;
		copy.name = file.name;
		return Add(copy, Path(file), nullptr);
	}
	void Vault::Erase(const std::string& id)
	{
		Ember::File& file = ById(id);
		if (!file.asset.empty())
			throw std::runtime_error("Manage imported files in the Library.");
		std::filesystem::path p = Path(file);
		if (fs::is_regular_file(p))
			fs::remove(p);
		std::error_code ec;
		fs::remove(p.parent_path(), ec);
		files.erase(id);
	}
	void Vault::Rename(File& file, const std::string& name)
	{
		if (!file.asset.empty() || !ValidFileName(name) || Extension(name) != Extension(file.name))
		{
			throw std::runtime_error("Choose a valid filename with the same extension.");
		}
		File next = file;
		next.name = name;
		std::filesystem::path target = Path(next);
		if (fs::exists(target))
			throw std::runtime_error("This name already exists.");
		fs::rename(Path(file), target);
		file.name = name;
	}

	std::string Base64(std::string_view bytes)
	{
		const DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
		DWORD size = 0;
		const unsigned char* data = reinterpret_cast<const BYTE*>(bytes.data());
		if (bytes.empty() || !CryptBinaryToStringA(data, DWORD(bytes.size()), flags, nullptr, &size))
		{
			throw std::runtime_error("Cannot encode empty or invalid data.");
		}
		std::string result(size, '\0');
		if (!CryptBinaryToStringA(data, DWORD(bytes.size()), flags, result.data(), &size))
		{
			throw std::runtime_error("Cannot encode attachment.");
		}
		result.resize(size);
		return result;
	}
	std::string Unbase64(std::string_view bytes)
	{
		DWORD size = 0;
		auto decode = [&](BYTE* out)
		{
			return CryptStringToBinaryA(bytes.data(), DWORD(bytes.size()), CRYPT_STRING_BASE64, out, &size, nullptr, nullptr);
		};
		if (bytes.empty() || !decode(nullptr) || !size)
			throw std::runtime_error("Invalid encoded file.");
		std::string data(size, '\0');
		if (!decode(reinterpret_cast<BYTE*>(data.data())))
			throw std::runtime_error("Invalid encoded file.");
		return data;
	}
}

namespace Ember
{
	bool Vault::Enabled() const
	{
		return !root.empty();
	}
}
