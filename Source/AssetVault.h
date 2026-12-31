#pragma once
#include "BackgroundJobManager.h"
#include "EmberVault.h"
#include <atomic>
#include <set>
#include <unordered_map>

namespace AssetVault
{
	namespace fs = std::filesystem;
	using Paths = std::vector<std::string>;
	using Json = Ember::Json;

	struct Asset
	{
		std::string path, name, category, key, identity, version, details;
		uint64_t bytes = 0;
		bool supported = false;
		Paths automatic, tags, licenses;
		Json metadata;
		Paths clips, joints;
		bool skinned = false;
	};

	struct Index
	{
		std::map<std::string, Asset> files, licenses;
		std::map<std::string, Paths> references, projectLicenses, suggestions;
		Paths orphans;
		bool initialized = false;
		bool CanInspect(const std::string& path) const;
		std::map<std::string, Paths> folders{{"", {}}};
		std::map<std::string, size_t> vocabulary, formats;
	};

	struct IndexUpdate
	{
		Index entries;
		std::set<std::string> removed;
		bool full = false;
		bool contentOnly = false;
		bool Apply(Index& current);
	};

	struct Query
	{
		std::string search, category, folder, format;
		bool supported = false;
	};

	fs::path CacheFile(const fs::path& root, const std::string& name);
	fs::path Thumbnail(const fs::path& root, const std::string& path, const std::string& version);
	std::string Version(const fs::path& file);
	fs::path CheckedPath(const fs::path& root, const std::string& relative);
	Paths Tags(const std::string& text);
	Paths Search(const Index& index, const Query& query);
	bool LicenseDocument(const std::string& name);
	bool LicenseName(const std::string& name);
	bool SameFileContents(const fs::path& left, const fs::path& right);
	bool MatchesLicense(const fs::path& asset, const fs::path& license, bool unique);
	bool Under(const std::string& path, const std::string& directory);
	// Whether the path is one of these entries or inside one.
	bool Under(std::string path, const std::set<std::string>& entries);
	void ChangeTags(Json& data, const Paths& add, const Paths& remove);
	Index Scan(const fs::path& root, const Index& previous);

	struct IndexProgress
	{
		size_t completed = 0;
		size_t total = 0;
	};

	struct Discoveries;

	class Catalog
	{
	public:
		Catalog();
		~Catalog();
		void Open(const fs::path& directory);
		void Shutdown();
		void Refresh();
		void Refresh(const Paths& paths);
		bool Poll();
		std::unique_ptr<Index> TakeDiscoveries();
		void Edit(const Paths& paths, const std::function<void(const std::string&, Json&)>& modify);
		void ChangeLicense(const Paths& assets, const fs::path& source, const std::string& remove = {}, const std::string& preferred = {});
		void Recycle(const std::set<std::string>& entries);
		void RecycleOrphan(const std::string& path);
		fs::path Path(const std::string& relative) const;
		const Index& Data() const { return *index; }
		bool Busy() const { return pending.Valid() || rescan || metadataChanged || !queued.empty(); }
		IndexProgress Progress() const;
		fs::path root;
		std::string error;
	private:
		std::shared_ptr<Index> index = std::make_shared<Index>();
		std::shared_ptr<Discoveries> discoveries;
		// The worker must join before its progress counters are destroyed.
		std::atomic<IndexProgress> progress;
		BackgroundJob<IndexUpdate> pending;
		struct Watcher;
		void Watch();
		std::unique_ptr<Watcher> watch;
		std::set<std::string> queued;
		bool metadataChanged = false;
		uint64_t nextCheck = 0;
		bool rescan = false;
	};
}
