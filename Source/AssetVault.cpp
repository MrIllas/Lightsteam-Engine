#define NOMINMAX
#include "AssetVault.h"
#include "Tools/NlohmannUtilities.h"
#include "VaultModelIndex.h"
#include "GameConfig.h"
#include "FontPreview.h"
#include "ProjectRecycle.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include <windows.h>
#include <algorithm>
#include <deque>
#include <fstream>
#include <format>
#include <mutex>
#include <sstream>

namespace AssetVault
{
	using namespace Ember;

	bool SameFileContents(const fs::path& left, const fs::path& right)
	{
		if (!fs::is_regular_file(right) || fs::file_size(left) != fs::file_size(right))
			return false;
		std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
		char x[8192], y[8192];
		while (a && b)
		{
			a.read(x, sizeof x);
			b.read(y, sizeof y);
			if (a.gcount() != b.gcount() || std::memcmp(x, y, a.gcount()))
				return false;
		}
		return a.eof() && b.eof();
	}

	bool LicenseDocument(const std::string& path)
	{
		std::string ext = Extension(path);
		return ext == ".txt" || ext == ".md" || ext == ".markdown";
	}

	bool LicenseName(const std::string& path)
	{
		if (!LicenseDocument(path))
			return false;
		const std::string stem = LowerCase(Utf8(Native(path).stem()));
		for (const char* word : {"license", "licence", "ofl", "copying"})
		{
			if (stem == word || stem.ends_with(std::string(" - ") + word))
				return true;
		}
		return false;
	}

	bool MatchesLicense(const fs::path& asset, const fs::path& license, bool unique)
	{
		if (!FontPreview::Supports(Utf8(asset)))
			return unique;
		FontInformation info = FontPreview::Describe(asset);
		if (info.copyright.empty())
			return unique;
		std::ifstream stream(license, std::ios::binary);
		std::string header(8192, 0);
		stream.read(header.data(), header.size());
		header.resize(stream.gcount());
		std::string text = LowerCase(header);
		if (text.contains(LowerCase(info.copyright)))
			return true;
		return unique && !text.contains("copyright");
	}

	bool Under(const std::string& path, const std::string& directory)
	{
		return directory.empty() || path == directory || path.starts_with(directory + "/");
	}

	bool Under(std::string path, const std::set<std::string>& entries)
	{
		while (!entries.contains(path))
		{
			const size_t slash = path.rfind('/');
			if (slash == path.npos)
				return false;
			path.resize(slash);
		}
		return true;
	}

	static void CheckEntry(const fs::path& path)
	{
		DWORD flags = GetFileAttributesW(path.c_str());
		if (flags == INVALID_FILE_ATTRIBUTES)
		{
			if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
				return;
			throw std::runtime_error("Cannot access Vault entry.");
		}
		if (flags & FILE_ATTRIBUTE_REPARSE_POINT)
			throw std::runtime_error("Links are not followed in Vault.");
	}

	fs::path CheckedPath(const fs::path& root, const std::string& relative)
	{
		if (root.empty())
			throw std::runtime_error("Vault unavailable.");
		CheckEntry(root);
		std::filesystem::path path = root;
		std::filesystem::path suffix = Native(relative);
		if (suffix.has_root_path())
			throw std::runtime_error("Choose a relative path.");
		for (const std::filesystem::path& part : suffix)
		{
			const std::string name = Utf8(part);
			if (!ValidFileName(name) || LowerCase(name) == ".lightsteam")
				throw std::runtime_error("Invalid or reserved folder or file name.");
			path /= part;
			CheckEntry(path);
		}
		return path;
	}

	static fs::path Storage(const fs::path& root)
	{
		CheckEntry(root);
		if (fs::exists(root / Projects::manifestFile))
			throw std::runtime_error("Vault is occupied by a project.");
		std::filesystem::path folder = root / ".lightsteam";
		CheckEntry(folder);
		if (fs::create_directories(folder))
			SetFileAttributesW(folder.c_str(), FILE_ATTRIBUTE_HIDDEN);
		CheckEntry(folder / "Catalog.json");
		return folder / "Catalog.json";
	}

	fs::path CacheFile(const fs::path& root, const std::string& name)
	{
		if (root.empty())
			throw std::runtime_error("Vault unavailable.");
		if (!ValidFileName(name) || LowerCase(name) == "catalog.json")
			throw std::runtime_error("Invalid Vault cache file name.");
		std::filesystem::path file = Storage(root).parent_path() / Native(name);
		CheckEntry(file);
		return file;
	}

	fs::path Thumbnail(const fs::path& root, const std::string& path, const std::string& version)
	{
		std::filesystem::path storage = Storage(root).parent_path() / "Thumbnails";
		CheckEntry(storage);
		std::string name = std::format("{:016x}-{}.png", std::hash<std::string>{}(path), version);
		std::filesystem::path result = storage / name;
		CheckEntry(result);
		CheckEntry(fs::path(result).replace_extension(".txt"));
		CheckEntry(fs::path(result).replace_extension(".json"));
		return result;
	}

	static std::string Details(const fs::path& root, const Asset& item)
	{
		if (ModelFile(item.name))
		{
			std::filesystem::path file = Thumbnail(root, item.path, item.version);
			file.replace_extension(".txt");
			CheckEntry(file);
			if (!fs::is_regular_file(file))
				return {};
			size_t count = 0;
			std::ifstream stream(file);
			if (stream >> count)
				return std::to_string(count) + " triangles";
		}
		std::string ext = Extension(item.name);
		if (ext != ".png" && ext != ".dds" && ext != ".tga")
			return {};
		std::ifstream stream(root / Native(item.path), std::ios::binary);
		unsigned char bytes[24]{};
		stream.read(reinterpret_cast<char*>(bytes), sizeof bytes);
		if (stream.gcount() < 18)
			return {};
		auto word = [&](int pos)
		{
			return unsigned(bytes[pos]) + (unsigned(bytes[pos + 1]) << 8);
		};
		auto big = [&](int pos)
		{
			unsigned value = 0;
			for (int i = 0; i < 4; ++i)
				value = value * 256 + bytes[pos + i];
			return value;
		};
		unsigned width = 0, height = 0;
		if (ext == ".png" && bytes[0] == 137)
		{
			width = big(16);
			height = big(20);
		}
		else if (ext == ".dds" && bytes[0] == 'D')
		{
			width = word(16);
			height = word(12);
		}
		else if (ext == ".tga")
		{
			width = word(12);
			height = word(14);
		}
		if (!width || !height)
			return {};
		return std::format("{}x{}", width, height);
	}

	static void CheckClipTags(const Json& item)
	{
		if (!item.contains("clips"))
			return;
		const nlohmann::json& clips = item.at("clips");
		if (!clips.is_object())
			throw std::runtime_error("Invalid Vault clip records.");
		for (const nlohmann::json& clip : clips)
		{
			if (!clip.is_object())
				throw std::runtime_error("Invalid Vault clip record.");
			for (const char* key : {"tags", "hidden"})
			{
				if (!clip.contains(key))
					continue;
				const nlohmann::json& tags = clip.at(key);
				if (!tags.is_array() ||
					!std::ranges::all_of(tags, [](const Json& tag)
				{
					return tag.is_string();
				}))
					throw std::runtime_error("Invalid Vault clip tags.");
			}
		}
	}

	static Json ReadCatalog(const fs::path& file)
	{
		if (!fs::exists(file))
			return Json::object();
		std::ifstream stream(file, std::ios::binary);
		nlohmann::json data = Json::parse(stream);
		if (!data.is_object())
			throw std::runtime_error("Invalid Vault catalog.");
		for (nlohmann::json& item : data)
		{
			BackgroundJobManager::ThrowIfCancelled();
			if (!item.is_object() || (item.contains("imports") && !item["imports"].is_object()))
				throw std::runtime_error("Invalid Vault record.");
			CheckClipTags(item);
			if (item.contains("licenses"))
			{
				if (!item["licenses"].is_array())
					throw std::runtime_error("Invalid Vault license links.");
				for (nlohmann::json& link : item["licenses"])
				{
					if (!link.is_string() || !LicenseDocument(link.get<std::string>()))
						throw std::runtime_error("Invalid Vault license link.");
				}
			}
			if (item.contains("imports"))
			{
				for (nlohmann::json& version : item["imports"])
				{
					if (!version.is_string())
						throw std::runtime_error("Invalid Vault import version.");
				}
			}
		}
		return data;
	}

	static std::string Identity(const fs::path& file)
	{
		HANDLE handle = CreateFileW(file.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
		if (handle == INVALID_HANDLE_VALUE)
			return {};
		BY_HANDLE_FILE_INFORMATION info{};
		bool found = GetFileInformationByHandle(handle, &info) && info.nNumberOfLinks == 1;
		CloseHandle(handle);
		if (!found)
			return {};
		return std::format("{}-{}-{}-{}-{}", info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow,
			info.ftCreationTime.dwHighDateTime, info.ftCreationTime.dwLowDateTime);
	}

	std::string Version(const fs::path& file)
	{
		return std::format("{}-{}", fs::last_write_time(file).time_since_epoch().count(), fs::file_size(file));
	}

	Paths Tags(const std::string& text)
	{
		Paths result;
		std::istringstream input(text);
		std::string tag;
		while (std::getline(input, tag, ','))
		{
			size_t first = tag.find_first_not_of(" \t\r\n");
			if (first == tag.npos)
				continue;
			tag = LowerCase(tag.substr(first, tag.find_last_not_of(" \t\r\n") - first + 1));
			if (!std::ranges::contains(result, tag))
				result.push_back(tag);
		}
		return result;
	}

	static Paths AutomaticTags(const std::string& path)
	{
		std::string words;
		unsigned char last = 0;
		for (unsigned char c : path.substr(0, path.find_last_of('.')))
		{
			if (std::islower(last) && std::isupper(c))
				words += ',';
			words += std::isalnum(c) || c >= 128 ? char(c) : ',';
			last = c;
		}
		std::vector<std::string> result = Tags(words);
		std::erase_if(result, [](const std::string& word)
		{
			return word.find_first_not_of("0123456789") == word.npos;
		});
		return result;
	}

	void ChangeTags(Json& data, const Paths& add, const Paths& remove)
	{
		std::vector<std::string> tags = data.value("tags", Paths{});
		std::vector<std::string> hidden = data.value("hidden", Paths{});
		for (const std::string& tag : remove)
		{
			std::erase(tags, tag);
			if (!std::ranges::contains(hidden, tag))
				hidden.push_back(tag);
		}
		for (const std::string& tag : add)
		{
			std::erase(hidden, tag);
			if (!std::ranges::contains(tags, tag))
				tags.push_back(tag);
		}
		data["tags"] = tags;
		data["hidden"] = hidden;
	}

	static std::string Category(const std::string& path)
	{
		std::string ext = Extension(path);
		auto is = [&](std::string_view list)
		{
			return !ext.empty() && list.contains(" " + ext + " ");
		};
		if (is(" .spriteatlas .ase .aseprite "))
			return "Sprites";
		if (ImageFile(path) || is(" .exr .hdr .psd .svg .avif .ktx .ktx2 "))
		{
			std::string lower = LowerCase(path);
			if (lower.contains("sprite"))
				return "Sprites";
			if (lower.contains("texture") || lower.contains("albedo") || lower.contains("normal") || lower.contains("roughness") ||
				is(" .dds .tga .ktx .ktx2 .hdr .exr "))
				return "Textures";
			return "Images";
		}
		if (ModelFile(path) || is(" .glb .gltf .blend .stl .3ds .mh .ply .usd .usdz "))
			return "Models";
		if (is(" .anim .uianim .bvh .animator .lsanim .skeleton .motion .bonemask .retarget .timeline "))
			return "Animations";
		if (is(" .mat .material .mtl .skybox .lighting .renderprofile .uitheme .lssui "))
			return "Materials";
		if (is(" .rendertexture "))
			return "Textures";
		if (is(" .lss .shader .hlsl .hlsli .glsl .vert .frag .spv .compute "))
			return "Shaders";
		if (is(" .playlist .mp3 .wav .ogg .m4a .flac .aac .aiff .opus .mid .wma "))
			return "Audio";
		if (is(" .mp4 .webm .mov .avi .mkv .wmv .mpeg "))
			return "Videos";
		if (is(" .ttf .otf .woff .woff2 "))
			return "Fonts";
		if (is(" .cs .cpp .py .js .lua .ts .h .c .hpp .ps1 "))
			return "Scripts";
		if (is(" .prefab "))
			return "Prefabs";
		if (is(" .sc .scene "))
			return "Scenes";
		if (is(" .zip .rar .tar .gz .7z .bz2 "))
			return "Archives";
		return "Other";
	}

	class CatalogLock
	{
	public:
		CatalogLock()
		{
			for (int elapsed = 0; elapsed < 1500; elapsed += 50)
			{
				BackgroundJobManager::ThrowIfCancelled();
				DWORD status = WaitForSingleObject(lock.get(), 50);
				if (status == WAIT_OBJECT_0 || status == WAIT_ABANDONED)
					return;
				if (status != WAIT_TIMEOUT)
					break;
			}
			throw std::runtime_error("Vault is busy. Try again.");
		}
		~CatalogLock()
		{
			ReleaseMutex(lock.get());
		}

	private:
		std::unique_ptr<void, decltype(&CloseHandle)> lock{CreateMutexW(nullptr, FALSE, L"Local\\LightsteamAssetVault"), CloseHandle};
	};

	// Persist Explorer renames by relative path as well, so they survive copying the collection to another drive.
	static void Reconcile(const fs::path& root, Index& index, Json& data, const std::map<std::string, std::string>& moved)
	{
		if (moved.empty())
			return;
		CatalogLock lock;
		std::filesystem::path file = Storage(root);
		nlohmann::json latest = ReadCatalog(file);
		nlohmann::json updated = latest;
		bool changed = false;
		for (const std::pair<const std::string, std::string>& fromEntry : moved)
		{
			const std::string& from = fromEntry.first;
			const std::string& to = fromEntry.second;
			BackgroundJobManager::ThrowIfCancelled();
			if (!latest.contains(from) || latest.at(from).value("identity", "") != index.files.at(to).identity)
				continue;
			if (Identity(CheckedPath(root, to)) != index.files.at(to).identity)
				continue;
			if (!index.files.contains(from))
				updated.erase(from);
			updated[to] = latest.at(from);
			changed = true;
		}
		if (!changed)
			return;
		for (const NlohmannUtilities::Item<nlohmann::json>& pathEntry : updated.items())
		{
			const std::string& path = pathEntry.key();
			nlohmann::json& record = pathEntry.value();
			BackgroundJobManager::ThrowIfCancelled();
			for (const char* key : {"dependencies", "licenses"})
			{
				if (!record.contains(key))
					continue;
				for (nlohmann::json& value : record.at(key))
				{
					std::string old = value.get<std::string>();
					if (moved.contains(old))
						value = moved.at(old);
				}
				if (index.files.contains(path))
					index.files.at(path).metadata[key] = record.at(key);
			}
		}
		BackgroundJobManager::ThrowIfCancelled();
		GameFiles::Replace(file, updated.dump());
		data = std::move(updated);
	}

	static void CountTerms(Index& index, const Asset& item, bool add)
	{
		auto count = [&](std::map<std::string, uint64_t>& counts, const std::string& value)
		{
			if (add)
				++counts[value];
			else if (--counts.at(value) == 0)
				counts.erase(value);
		};
		count(index.formats, Extension(item.name));
		for (const std::string& tag : item.tags)
			count(index.vocabulary, tag);
		for (const std::string& tag : item.automatic)
			count(index.vocabulary, tag);
	}

	static void SetProgress(std::atomic<IndexProgress>& progress, size_t completed, size_t total = 0)
	{
		progress.store({completed, total}, std::memory_order_relaxed);
		BackgroundJobManager::ReportProgress(completed, total);
	}

	static void IndexLicenses(
		Index& index, const Json& records, const Index& previous, const IndexUpdate& update, std::atomic<IndexProgress>& progress)
	{
		// Incremental updates only know the complete batch after merging metadata changes.
		const size_t total = index.files.size();
		size_t indexed = 0;
		if (!update.full)
			SetProgress(progress, 0, total);
		std::set<std::string> missing;
		for (const NlohmannUtilities::Item<const nlohmann::json>& pathEntry : records.items())
		{
			const std::string& path = pathEntry.key();
			const nlohmann::json& record = pathEntry.value();
			BackgroundJobManager::ThrowIfCancelled();
			const bool present =
				index.files.contains(path) || (!update.full && previous.files.contains(path) && !update.removed.contains(path));
			std::vector<std::string> links = record.value("licenses", Paths{});
			if (links.empty())
				continue;
			for (std::string& license : links)
			{
				if (!present)
					missing.insert(license);
				else
					index.references[license].push_back(path);
			}
			if (!record.contains("imports"))
				continue;
			for (const NlohmannUtilities::Item<const nlohmann::json>& idEntry : record.at("imports").items())
			{
				const std::string& id = idEntry.key();
				std::vector<std::string>& result = index.projectLicenses[id];
				if (!present)
					continue;
				for (std::string& link : links)
				{
					if (!std::ranges::contains(result, link))
						result.push_back(link);
				}
			}
		}
		for (std::map<std::string, AssetVault::Asset>::iterator it = index.files.begin(); it != index.files.end();)
		{
			BackgroundJobManager::ThrowIfCancelled();
			AssetVault::Asset& item = it->second;
			if (LicenseDocument(item.path) &&
				(LicenseName(item.path) || item.metadata.value("license", false) || index.references.contains(item.path)))
			{
				index.licenses.insert(index.files.extract(it++));
			}
			else
			{
				item.licenses = item.metadata.value("licenses", Paths{});
				if (update.full)
					CountTerms(index, item, true);
				++it;
			}
			SetProgress(progress, ++indexed, total);
		}
		for (const std::string& path : missing)
		{
			BackgroundJobManager::ThrowIfCancelled();
			if (!index.references.contains(path) && index.licenses.contains(path))
				index.orphans.push_back(path);
		}
		index.initialized = true;
	}

	// The initial index is a baseline. Never infer links for an existing collection.
	static void DetectAdditions(const fs::path& root, Index& index, const Index& previous, const Json& records)
	{
		if (!previous.initialized || index.licenses.empty())
			return;
		std::map<fs::path, Paths> candidates;
		for (std::pair<const std::string, AssetVault::Asset>& pathEntry : index.licenses)
		{
			const std::string& path = pathEntry.first;
			BackgroundJobManager::ThrowIfCancelled();
			if (LicenseName(path))
				candidates[Native(path).parent_path()].push_back(path);
		}
		std::map<std::string, Paths> matches;
		for (std::pair<const std::string, AssetVault::Asset>& ownerEntry : index.files)
		{
			const std::string& owner = ownerEntry.first;
			BackgroundJobManager::ThrowIfCancelled();
			if (previous.files.contains(owner) || records.contains(owner) || previous.licenses.contains(owner))
				continue;
			std::filesystem::path folder = Native(owner).parent_path();
			while (!folder.empty() && !candidates.contains(folder))
				folder = folder.parent_path();
			if (!candidates.contains(folder))
				continue;
			std::vector<std::string>& choices = candidates.at(folder);
			for (std::string& link : choices)
			{
				BackgroundJobManager::ThrowIfCancelled();
				bool sameBatch = !previous.licenses.contains(link);
				if (folder.empty() && !sameBatch && !FontPreview::Supports(owner))
					continue;
				bool unique = choices.size() == 1 && (!folder.empty() || sameBatch);
				if (MatchesLicense(CheckedPath(root, owner), CheckedPath(root, link), unique))
					matches[owner].push_back(link);
				else
					index.suggestions[link].push_back(owner);
			}
		}
		if (matches.empty())
			return;
		CatalogLock lock;
		std::filesystem::path file = Storage(root);
		nlohmann::json latest = ReadCatalog(file);
		for (std::pair<const std::string, std::vector<std::string>>& ownerEntry : matches)
		{
			const std::string& owner = ownerEntry.first;
			std::vector<std::string>& links = ownerEntry.second;
			BackgroundJobManager::ThrowIfCancelled();
			AssetVault::Asset& asset = index.files.at(owner);
			if (latest.contains(owner) || asset.identity != Identity(CheckedPath(root, owner)))
				continue;
			for (std::string& link : links)
			{
				BackgroundJobManager::ThrowIfCancelled();
				AssetVault::Asset& license = index.licenses.at(link);
				if (license.identity != Identity(CheckedPath(root, link)))
					continue;
				latest[link]["license"] = true;
				latest[link]["identity"] = license.identity;
				license.metadata = latest.at(link);
				asset.licenses.push_back(link);
				index.references[link].push_back(owner);
			}
			latest[owner]["identity"] = asset.identity;
			latest[owner]["licenses"] = asset.licenses;
			asset.metadata = latest.at(owner);
		}
		BackgroundJobManager::ThrowIfCancelled();
		GameFiles::Replace(file, latest.dump());
	}

	static void Describe(Asset& item)
	{
		item.tags = item.metadata.value("tags", Paths{});
		item.automatic = AutomaticTags(item.path);
		std::vector<std::string> hidden = item.metadata.value("hidden", Paths{});
		std::erase_if(item.automatic, [&](const std::string& tag)
		{
			return std::ranges::contains(hidden, tag) || std::ranges::contains(item.tags, tag);
		});
		item.key = LowerCase(item.path + " " + item.category + " " + item.details);
		if (item.category == "Animations" && item.clips.size() == 1)
			item.key += " " + LowerCase(item.clips.front());
		for (std::vector<std::string>* list : {&item.tags, &item.automatic})
		{
			for (std::string& tag : *list)
				item.key += " " + tag;
		}
	}

	// Only Poll publishes changes. The worker reads the current index without copying its files.
	bool IndexUpdate::Apply(Index& current)
	{
		if (full)
		{
			current = std::move(entries);
			return true;
		}
		current.suggestions = std::move(entries.suggestions);
		if (contentOnly)
		{
			for (std::pair<const std::string, AssetVault::Asset>& pathEntry : entries.files)
			{
				const std::string& path = pathEntry.first;
				AssetVault::Asset& asset = pathEntry.second;
				current.files.at(path) = std::move(asset);
			}
			return !entries.files.empty();
		}
		for (const std::string& path : removed)
		{
			std::map<std::string, AssetVault::Asset>::iterator it = current.files.find(path);
			if (it == current.files.end())
				continue;
			CountTerms(current, it->second, false);
			current.files.erase(it);
		}
		for (std::pair<const std::string, AssetVault::Asset>& pathEntry : entries.files)
		{
			AssetVault::Asset& asset = pathEntry.second;
			CountTerms(current, asset, true);
		}
		bool changed = !entries.files.empty() || !removed.empty();
		current.files.merge(entries.files);
		current.licenses = std::move(entries.licenses);
		current.references = std::move(entries.references);
		current.projectLicenses = std::move(entries.projectLicenses);
		current.orphans = std::move(entries.orphans);
		if (!entries.folders.empty())
		{
			changed |= current.folders != entries.folders;
			current.folders = std::move(entries.folders);
		}
		return changed;
	}

	static void ReadAsset(const fs::path& root, const fs::directory_entry& file, Asset& item)
	{
		item.path = Utf8(file.path().lexically_relative(root));
		item.name = Utf8(file.path().filename());
		item.bytes = file.file_size();
		item.version = std::format("{}-{}", file.last_write_time().time_since_epoch().count(), item.bytes);
		item.identity = Identity(file.path());
		std::string ext = Extension(item.name);
		item.supported = !ext.empty() && ext != ".mh" && ModuleResources::GetResourceType(ext.substr(1)) != RESOURCE_TYPE::UNKNOWN;
		item.category = Category(item.path);
		item.details = Details(root, item);
	}

	static void AddFolder(Index& index, const std::string& path)
	{
		if (!index.folders.try_emplace(path).second)
			return;
		std::string parent = Utf8(Native(path).parent_path());
		AddFolder(index, parent);
		std::vector<std::string>& children = index.folders.at(parent);
		children.push_back(path);
	}

	// Browsing never shares mutable assets with the worker or changes its comparison index.
	struct Discoveries
	{
		std::mutex mutex;
		std::deque<std::unique_ptr<Index>> batches;
	};

	static void Publish(Discoveries& discoveries, const Asset& item)
	{
		// Copy only what the grid, search and read-only previews need.
		Asset copy;
		copy.path = item.path;
		copy.name = item.name;
		copy.category = item.category;
		copy.key = item.key;
		copy.version = item.version;
		copy.details = item.details;
		copy.bytes = item.bytes;
		copy.supported = item.supported;
		copy.automatic = item.automatic;
		copy.tags = item.tags;
		copy.clips = item.clips;
		copy.joints = item.joints;
		copy.skinned = item.skinned;
		std::lock_guard lock(discoveries.mutex);
		std::deque<std::unique_ptr<AssetVault::Index>>& batches = discoveries.batches;
		if (batches.empty() || batches.back()->files.size() >= 256)
			batches.push_back(std::make_unique<Index>());
		AssetVault::Index& batch = *batches.back();
		++batch.formats[Extension(item.name)];
		batch.files.emplace(item.path, std::move(copy));
	}

	using OnAsset = std::function<void(const std::string&, Asset&&)>;

	static void ReadTree(const fs::path& root, const fs::path& directory, Index& index, const OnAsset& found)
	{
		std::error_code ec;
		for (fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied), end; it != end; it.increment(ec))
		{
			BackgroundJobManager::ThrowIfCancelled();
			const std::filesystem::path& file = it->path();
			if (LowerCase(Utf8(file.filename())) == ".lightsteam" || (GetFileAttributesW(file.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
			{
				it.disable_recursion_pending();
				continue;
			}
			std::string path = Utf8(file.lexically_relative(root));
			if (it->is_directory(ec))
				AddFolder(index, path);
			else if (it->is_regular_file(ec))
			{
				Asset item;
				try
				{
					ReadAsset(root, *it, item);
				}
				catch (const fs::filesystem_error&)
				{
					continue;
				}
				found(path, std::move(item));
			}
		}
		// The iterator stops at an error. A partial index would report the remaining assets as missing.
		if (ec)
			throw fs::filesystem_error("Cannot read Vault", directory, ec);
	}

	static void RemoveTree(IndexUpdate& update, const Index& previous, const std::string& path)
	{
		AssetVault::Index& index = update.entries;
		std::string prefix = path + "/";
		std::vector<std::string>& children = index.folders.at(Utf8(Native(path).parent_path()));
		std::erase(children, path);
		index.folders.erase(path);
		std::map<std::string, std::vector<std::string>>::iterator child = index.folders.lower_bound(prefix);
		while (child != index.folders.end() && child->first.starts_with(prefix))
			child = index.folders.erase(child);
		std::map<std::string, AssetVault::Asset>::const_iterator asset = previous.files.lower_bound(prefix);
		while (asset != previous.files.end() && asset->first.starts_with(prefix))
		{
			BackgroundJobManager::ThrowIfCancelled();
			update.removed.insert(asset->first);
			++asset;
		}
		std::map<std::string, AssetVault::Asset>::const_iterator license = previous.licenses.lower_bound(prefix);
		while (license != previous.licenses.end() && license->first.starts_with(prefix))
		{
			BackgroundJobManager::ThrowIfCancelled();
			update.removed.insert(license->first);
			++license;
		}
	}

	// Never traverse a junction or an internal cache directory from a notification.
	static fs::directory_entry ChangedEntry(const fs::path& root, const std::string& path)
	{
		std::filesystem::path file = root;
		std::filesystem::path relative = Native(path);
		if (relative.has_root_path())
			return {};
		for (const std::filesystem::path& part : relative)
		{
			if (part == "." || part == ".." || LowerCase(Utf8(part)) == ".lightsteam")
				return {};
			file /= part;
			DWORD flags = GetFileAttributesW(file.c_str());
			if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
				return {};
		}
		// After a case-only rename Windows still opens the old spelling. Only index the actual name.
		WIN32_FIND_DATAW found{};
		HANDLE match = FindFirstFileW(file.c_str(), &found);
		if (match == INVALID_HANDLE_VALUE)
			return {};
		FindClose(match);
		if (file.filename() != found.cFileName)
			return {};
		std::error_code ec;
		return fs::directory_entry(file, ec);
	}

	static bool ReadChanges(
		const fs::path& root, const Index& previous, IndexUpdate& update, const std::set<std::string>& paths, const OnAsset& found)
	{
		AssetVault::Index& index = update.entries;
		bool contentOnly = true;
		// A file-only update needs neither a folder snapshot nor the license tables.
		index.folders.clear();
		auto editFolders = [&]
		{
			if (index.folders.empty())
				index.folders = previous.folders;
		};
		std::set<std::string> trees;
		std::error_code ec;
		for (const std::string& path : paths)
		{
			BackgroundJobManager::ThrowIfCancelled();
			if (path.empty() || Native(path).has_root_path())
				continue;
			std::filesystem::path parent = Native(path).parent_path();
			bool covered = false;
			for (std::filesystem::path folder = parent; !folder.empty(); folder = folder.parent_path())
			{
				if (trees.contains(Utf8(folder)))
				{
					covered = true;
					break;
				}
			}
			if (covered)
				continue;
			std::filesystem::directory_entry file = ChangedEntry(root, path);
			if (previous.folders.contains(path))
			{
				editFolders();
				RemoveTree(update, previous, path);
				trees.insert(path);
				contentOnly = false;
			}
			if (file.is_regular_file(ec))
			{
				Asset item;
				ReadAsset(root, file, item);
				std::map<std::string, AssetVault::Asset>::const_iterator old = previous.files.find(path);
				if (old == previous.files.end() || old->second.identity != item.identity)
					contentOnly = false;
				else if (old->second.version == item.version && old->second.details == item.details)
					continue;
				if (!previous.folders.contains(Utf8(parent)))
				{
					editFolders();
					AddFolder(index, Utf8(parent));
				}
				found(path, std::move(item));
			}
			else
			{
				if (previous.files.contains(path) || previous.licenses.contains(path))
					update.removed.insert(path);
				contentOnly = false;
				if (file.is_directory(ec))
				{
					editFolders();
					AddFolder(index, path);
					ReadTree(root, file.path(), index, found);
					trees.insert(path);
				}
			}
		}
		return contentOnly;
	}

	static void UpdateMetadata(IndexUpdate& update, const Index& previous, const Json& records, std::atomic<IndexProgress>& progress)
	{
		std::map<std::string, AssetVault::Asset>& files = update.entries.files;
		for (const std::pair<const std::string, AssetVault::Asset>& pathEntry : previous.files)
		{
			const std::string& path = pathEntry.first;
			const AssetVault::Asset& old = pathEntry.second;
			BackgroundJobManager::ThrowIfCancelled();
			if (files.contains(path) || update.removed.contains(path))
				continue;
			nlohmann::json::const_iterator found = records.find(path);
			if (found == records.end() ? old.metadata.empty() : *found == old.metadata)
				continue;
			AssetVault::Asset& item = files.emplace(path, old).first->second;
			item.metadata = records.value(path, Json::object());
			Describe(item);
			update.removed.insert(path);
			SetProgress(progress, files.size());
		}
	}

	static IndexUpdate BuildIndex(const fs::path& root, const Index& previous, bool full, const std::set<std::string>& paths,
		bool metadataChanged, std::atomic<IndexProgress>& progress, Discoveries* discoveries = nullptr)
	{
		IndexUpdate update;
		update.full = full;
		AssetVault::Index& result = update.entries;
		const std::filesystem::path catalog = Storage(root);
		ModelIndex models(root, previous, full);
		Json records;
		std::unordered_map<std::string, std::string> identities;
		std::set<std::string> linked;
		std::map<std::string, std::string> moved;
		// A content-only notification can still skip reading the catalog entirely.
		auto loadRecords = [&]
		{
			if (!records.is_null())
				return;
			records = ReadCatalog(catalog);
			for (const NlohmannUtilities::Item<nlohmann::json>& pathEntry : records.items())
			{
				const std::string& path = pathEntry.key();
				nlohmann::json& record = pathEntry.value();
				BackgroundJobManager::ThrowIfCancelled();
				std::string id = record.value("identity", "");
				if (!id.empty())
					identities[id] = path;
				if (!record.contains("licenses"))
					continue;
				for (const nlohmann::json& link : record.at("licenses"))
					linked.insert(link.get<std::string>());
			}
		};
		auto describe = [&](Asset& item) -> const std::string&
		{
			const std::string& path = item.path;
			const std::string& key = identities.contains(item.identity) ? identities.at(item.identity) : path;
			if (key != path)
				moved[key] = path;
			item.metadata = records.value(key, Json::object());
			Describe(item);
			return key;
		};
		const OnAsset found = [&](const std::string& path, Asset&& item)
		{
			BackgroundJobManager::ThrowIfCancelled();
			models.Inspect(item);
			if (discoveries && !previous.files.contains(path) && !previous.licenses.contains(path))
			{
				loadRecords();
				const std::string& key = describe(item);
				// A linked document can have an ordinary name or have moved in Explorer.
				const bool license = LicenseDocument(path) &&
					(LicenseName(path) || item.metadata.value("license", false) || linked.contains(path) || linked.contains(key) ||
						previous.licenses.contains(key));
				if (!license)
					Publish(*discoveries, item);
			}
			result.files.insert_or_assign(path, std::move(item));
			SetProgress(progress, result.files.size());
		};
		if (full)
		{
			ReadTree(root, root, result, found);
			models.Save(result);
		}
		else
		{
			if (ReadChanges(root, previous, update, paths, found) && !metadataChanged)
			{
				update.contentOnly = true;
				size_t indexed = 0;
				SetProgress(progress, 0, result.files.size());
				for (std::pair<const std::string, AssetVault::Asset>& pathEntry : result.files)
				{
					const std::string& path = pathEntry.first;
					AssetVault::Asset& asset = pathEntry.second;
					BackgroundJobManager::ThrowIfCancelled();
					const AssetVault::Asset& old = previous.files.at(path);
					asset.metadata = old.metadata;
					asset.licenses = old.licenses;
					Describe(asset);
					SetProgress(progress, ++indexed, result.files.size());
				}
				return update;
			}
			for (const std::pair<const std::string, AssetVault::Asset>& pathEntry : previous.licenses)
			{
				const std::string& path = pathEntry.first;
				const AssetVault::Asset& license = pathEntry.second;
				BackgroundJobManager::ThrowIfCancelled();
				if (!update.removed.contains(path))
					result.files.try_emplace(path, license);
			}
		}

		// Discovery is complete. Count files before license documents leave the asset list.
		const size_t total = result.files.size();
		if (full)
			SetProgress(progress, 0, total);
		loadRecords();
		for (std::pair<const std::string, AssetVault::Asset>& pathEntry : result.files)
		{
			const std::string& path = pathEntry.first;
			AssetVault::Asset& item = pathEntry.second;
			BackgroundJobManager::ThrowIfCancelled();
			if (item.metadata.is_null() || previous.licenses.contains(path))
				describe(item);
			if (!full && previous.files.contains(path))
				update.removed.insert(path);
		}
		Reconcile(root, result, records, moved);
		if (!full && (metadataChanged || !moved.empty()))
			UpdateMetadata(update, previous, records, progress);
		IndexLicenses(result, records, previous, update, progress);
		DetectAdditions(root, result, previous, records);
		for (std::pair<const std::string, std::vector<std::string>>& parentEntry : result.folders)
		{
			std::vector<std::string>& children = parentEntry.second;
			BackgroundJobManager::ThrowIfCancelled();
			std::ranges::sort(children);
		}
		// If Vault stayed closed, release undisplayed tiles on the worker before joining.
		if (discoveries)
		{
			decltype(discoveries->batches) unused;
			std::lock_guard lock(discoveries->mutex);
			unused.swap(discoveries->batches);
		}
		return update;
	}

	Index Scan(const fs::path& root, const Index& previous)
	{
		std::atomic<IndexProgress> progress;
		return BuildIndex(root, previous, true, {}, true, progress).entries;
	}

	bool Index::CanInspect(const std::string& path) const
	{
		return files.contains(path) || (licenses.contains(path) && references.contains(path));
	}

	Paths Search(const Index& index, const Query& query)
	{
		std::istringstream input(LowerCase(query.search));
		Paths terms, result;
		std::string word;
		while (input >> word)
			terms.push_back(word);
		std::vector<std::pair<int, std::string>> ranked;
		for (const std::pair<const std::string, AssetVault::Asset>& pathEntry : index.files)
		{
			const std::string& path = pathEntry.first;
			const AssetVault::Asset& item = pathEntry.second;
			if ((query.supported && !item.supported) || !Under(path, query.folder))
				continue;
			if (!query.category.empty() && (query.category == "Documents" ? "Other" : query.category) != item.category)
				continue;
			if (!query.format.empty() && Extension(path) != query.format)
				continue;
			if (terms.empty())
			{
				result.push_back(path);
				continue;
			}
			int score = 0;
			for (const std::string& term : terms)
			{
				if (!item.key.contains(term))
					continue;
				score += 10;
				if (std::ranges::contains(item.tags, term) || std::ranges::contains(item.automatic, term))
					score += 2;
				if (LowerCase(item.name).contains(term))
					++score;
			}
			if (score)
				ranked.emplace_back(-score, path);
		}
		std::ranges::sort(ranked);
		for (std::pair<int, std::string>& entry : ranked)
			result.push_back(std::move(entry.second));
		return result;
	}

	void Catalog::Open(const fs::path& directory)
	{
		root = directory;
		Storage(root);
		Poll();
	}

	fs::path Catalog::Path(const std::string& relative) const
	{
		return CheckedPath(root, relative);
	}

	void Catalog::Refresh()
	{
		rescan = true;
	}

	void Catalog::Refresh(const Paths& paths)
	{
		queued.insert(paths.begin(), paths.end());
	}

	IndexProgress Catalog::Progress() const
	{
		if (!pending.Valid())
			return {};
		return progress.load(std::memory_order_relaxed);
	}

	std::unique_ptr<Index> Catalog::TakeDiscoveries()
	{
		if (!discoveries)
			return {};
		std::unique_lock lock(discoveries->mutex, std::try_to_lock);
		if (!lock || discoveries->batches.empty())
			return {};
		std::unique_ptr<AssetVault::Index> batch = std::move(discoveries->batches.front());
		discoveries->batches.pop_front();
		return batch;
	}

	bool Catalog::Poll()
	{
		if (root.empty())
			return false;
		Watch();
		bool changed = false;
		if (pending.Ready())
		{
			try
			{
				changed = pending.Get().Apply(*index);
				error.clear();
			}
			catch (const BackgroundJobCancelled&)
			{
				// Discard provisional tiles and keep the last complete index.
				changed = true;
			}
			catch (const std::exception& e)
			{
				error = e.what();
				changed = true;
			}
			discoveries.reset();
		}
		if (!pending.Valid() && Busy())
		{
			const bool full = std::exchange(rescan, false) || !index->initialized || !error.empty();
			const bool metadata = std::exchange(metadataChanged, false);
			progress.store({}, std::memory_order_relaxed);
			discoveries = std::make_shared<Discoveries>();
			pending = BackgroundJobManager::Instance().Start("Indexing Vault",
				[directory = root, previous = index, full, metadata, &progress = progress, paths = std::exchange(queued, {}),
					discoveries = discoveries](std::stop_token)
			{
				return BuildIndex(directory, *previous, full, paths, metadata, progress, discoveries.get());
			});
		}
		return changed;
	}

	static void RecordLicense(Json& data, const fs::path& root, const std::string& path)
	{
		nlohmann::json& record = data[path];
		record["identity"] = Identity(CheckedPath(root, path));
		record["license"] = true;
	}

	static bool Referenced(const Json& records, const std::string& path, const fs::path& existingRoot = {})
	{
		for (const NlohmannUtilities::Item<const nlohmann::json>& ownerEntry : records.items())
		{
			const std::string& owner = ownerEntry.key();
			const nlohmann::json& record = ownerEntry.value();
			if (!std::ranges::contains(record.value("licenses", Paths{}), path))
				continue;
			if (existingRoot.empty() || fs::exists(CheckedPath(existingRoot, owner)))
				return true;
		}
		return false;
	}

	static bool VerifiedLicense(const Json& data, const fs::path& root, const std::string& name)
	{
		if (!LicenseDocument(name) || !data.contains(name) || !data.at(name).value("license", false))
			return false;
		std::filesystem::path file = CheckedPath(root, name);
		std::string id = data.at(name).value("identity", "");
		return !id.empty() && fs::is_regular_file(file) && Identity(file) == id;
	}

	static std::string StoreLicense(
		const fs::path& root, const fs::path& source, const std::string& preferred, const std::string& owner, const Index& index, Json& data)
	{
		if (!LicenseDocument(Utf8(source)) || !fs::is_regular_file(source))
			throw std::runtime_error("Choose a TXT or Markdown license.");
		CheckEntry(source);
		std::filesystem::path local = fs::absolute(source).lexically_normal().lexically_relative(fs::absolute(root).lexically_normal());
		if (!local.empty() && *local.begin() != "..")
		{
			std::string name = Utf8(local);
			CheckedPath(root, name);
			return name;
		}
		std::filesystem::path destination = preferred.empty() ? Native(owner).parent_path() / source.filename() : Native(preferred);
		std::filesystem::path target = CheckedPath(root, Utf8(destination));
		if (!LicenseDocument(Utf8(destination)))
			throw std::runtime_error("Invalid license destination.");
		if (LicenseName(Utf8(destination)) && SameFileContents(source, target))
			return Utf8(destination);
		for (const NlohmannUtilities::Item<nlohmann::json>& pathEntry : data.items())
		{
			const std::string& path = pathEntry.key();
			nlohmann::json& record = pathEntry.value();
			if (record.value("license", false) && LicenseDocument(path) && SameFileContents(source, CheckedPath(root, path)))
				return path;
		}
		for (const std::pair<const std::string, AssetVault::Asset>& pathEntry : index.licenses)
		{
			const std::string& path = pathEntry.first;
			const AssetVault::Asset& item = pathEntry.second;
			if (item.bytes == fs::file_size(source) && SameFileContents(source, CheckedPath(root, path)))
				return path;
		}
		if (fs::exists(target) || Referenced(data, Utf8(destination)))
		{
			std::string prefix;
			if (FontPreview::Supports(owner))
				prefix = FontPreview::Describe(CheckedPath(root, owner)).family;
			if (!ValidFileName(prefix))
				prefix = Utf8(Native(owner).stem());
			const std::string stem = prefix + " - " + Utf8(destination.stem());
			std::string ext = Utf8(destination.extension());
			for (int i = 1;; ++i)
			{
				std::string suffix = i == 1 ? "" : " (" + std::to_string(i) + ")";
				destination = destination.parent_path() / Native(stem + suffix + ext);
				target = CheckedPath(root, Utf8(destination));
				if (!fs::exists(target) && !Referenced(data, Utf8(destination)))
					break;
			}
		}
		fs::create_directories(target.parent_path());
		fs::copy_file(source, target);
		return Utf8(destination);
	}

	void Catalog::ChangeLicense(const Paths& assets, const fs::path& source, const std::string& remove, const std::string& preferred)
	{
		if (assets.empty() || (source.empty() && remove.empty()))
			return;
		CatalogLock lock;
		std::filesystem::path file = Storage(root);
		nlohmann::json data = ReadCatalog(file);
		for (const std::string& owner : assets)
		{
			std::filesystem::path path = Path(owner);
			if (!fs::is_regular_file(path) || LicenseName(owner) || (data.contains(owner) && data.at(owner).value("license", false)))
				throw std::runtime_error("Choose an available Vault asset.");
			if (!source.empty() && fs::equivalent(source, path))
				throw std::runtime_error("An asset cannot license itself.");
		}
		std::string added;
		if (!source.empty())
		{
			added = StoreLicense(root, source, preferred, assets.front(), *index, data);
			if (data.contains(added) && !data.at(added).value("licenses", Paths{}).empty())
				throw std::runtime_error("This document already has its own license.");
			RecordLicense(data, root, added);
		}
		bool removed = false;
		for (const std::string& owner : assets)
		{
			nlohmann::json& record = data[owner];
			if (record.is_null())
				record = Json::object();
			std::vector<std::string> links = record.value("licenses", Paths{});
			if (!remove.empty() && !std::ranges::contains(links, remove))
				continue;
			if (!remove.empty())
				removed |= std::erase(links, remove) != 0;
			if (!added.empty() && !std::ranges::contains(links, added))
				links.push_back(added);
			record["identity"] = Identity(Path(owner));
			record["licenses"] = links;
		}
		GameFiles::Replace(file, data.dump());
		metadataChanged = true;
		Refresh(assets);
		if (!added.empty())
			Refresh({added});
		if (removed && VerifiedLicense(data, root, remove) && !Referenced(data, remove, root))
		{
			Projects::RecycleVaultEntry(Path(remove));
			Refresh({remove});
		}
	}

	void Catalog::RecycleOrphan(const std::string& path)
	{
		CatalogLock lock;
		std::filesystem::path file = Storage(root);
		nlohmann::json data = ReadCatalog(file);
		if (!std::ranges::contains(index->orphans, path) || !VerifiedLicense(data, root, path))
			throw std::runtime_error("License changed. Refresh Vault first.");
		if (Referenced(data, path, root))
			throw std::runtime_error("The license is still in use.");
		Projects::RecycleVaultEntry(Path(path));
		Refresh({path});
	}

	void Catalog::Recycle(const std::set<std::string>& entries)
	{
		CatalogLock lock;
		const fs::path file = Storage(root);
		Json data = ReadCatalog(file);
		std::set<std::string> candidates, keep;
		for (Json::const_iterator record = data.cbegin(); record != data.cend(); ++record)
		{
			const std::string& owner = record.key();
			for (const std::string& link : record->value("licenses", Paths{}))
			{
				if (!fs::exists(Path(owner)))
					continue;
				if (Under(owner, entries))
					candidates.insert(link);
				else
					keep.insert(link);
			}
		}
		// Move shared companions out of a folder before recycling that folder.
		for (const std::string& link : keep)
		{
			if (!Under(link, entries) || !fs::exists(Path(link)))
				continue;
			if (!VerifiedLicense(data, root, link))
				throw std::runtime_error("Shared license changed. Relink it first.");
			const fs::path name = Native(link).filename();
			std::string target = Utf8(name);
			for (int i = 2; fs::exists(Path(target)) || data.contains(target); ++i)
				target = Utf8(name.stem()) + " (" + std::to_string(i) + ")" + Utf8(name.extension());
			fs::rename(Path(link), Path(target));
			Refresh({link, target});
			metadataChanged = true;
			data[target] = data.at(link);
			data.erase(link);
			for (Json& record : data)
			{
				if (!record.contains("licenses"))
					continue;
				for (Json& value : record["licenses"])
				{
					if (value == link)
						value = target;
				}
			}
			GameFiles::Replace(file, data.dump());
		}
		for (const std::string& entry : entries)
		{
			Projects::RecycleVaultEntry(Path(entry));
			Refresh({entry});
		}
		for (const std::string& link : candidates)
		{
			if (keep.contains(link) || Under(link, entries) || !VerifiedLicense(data, root, link))
				continue;
			Projects::RecycleVaultEntry(Path(link));
			Refresh({link});
		}
	}

	void Catalog::Edit(const Paths& paths, const std::function<void(const std::string&, Json&)>& modify)
	{
		// Read the latest revision inside the lock. Other projects may have edited different tags.
		std::filesystem::path file = Storage(root);
		CatalogLock lock;
		nlohmann::json data = ReadCatalog(file);
		std::unordered_map<std::string, std::string> identities;
		for (const NlohmannUtilities::Item<nlohmann::json>& pathEntry : data.items())
		{
			const std::string& path = pathEntry.key();
			nlohmann::json& record = pathEntry.value();
			identities[record.value("identity", "")] = path;
		}
		for (const std::string& path : paths)
		{
			std::filesystem::path source = Path(path);
			if (!fs::is_regular_file(source))
				throw std::runtime_error("Asset no longer exists.");
			std::string id = Identity(source);
			if (!id.empty() && identities.contains(id) && identities.at(id) != path)
			{
				std::string old = identities.at(id);
				data[path] = data.at(old);
				data.erase(old);
			}
			nlohmann::json& record = data[path];
			record["identity"] = id;
			modify(path, record);
			CheckClipTags(record);
		}
		GameFiles::Replace(file, data.dump());
		metadataChanged = true;
		Refresh(paths);
	}
}

namespace AssetVault
{
	const Index& Catalog::Data() const
	{
		return *index;
	}

	bool Catalog::Busy() const
	{
		return pending.Valid() || rescan || metadataChanged || !queued.empty();
	}
}
