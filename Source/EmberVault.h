#pragma once
#include "EmberActions.h"
#include <filesystem>
#include <ctime>
#include <stop_token>

namespace Ember
{
	namespace fs = std::filesystem;
	using FileIds = std::vector<std::string>;

	std::string Utf8(const fs::path& path);
	fs::path Native(const std::string& path);
	std::string LowerCase(std::string value);
	std::string Extension(const std::string& name);
	bool ValidFileName(const std::string& name);
	bool Importable(const std::string& name);
	bool InVault(const fs::path& file);
	bool DocumentFile(const std::string& name);
	bool SourceCode(const std::string& name);
	bool ImageFile(const std::string& name);
	bool ModelFile(const std::string& name);
	bool TextFile(const std::string& name);
	bool ArchiveFile(const std::string& name);
	std::string DescribeDocument(const fs::path& path);
	std::string SizeLabel(uint64_t bytes);

	struct File
	{
		std::string id, name, family, asset;
		int version = 1;
		bool generated = false;
		int64_t created = 0;
		Permissions sourceWindows = 0;
		Permissions Needs() const;
	};

	std::string ContentKind(const File& file, const Profile* profile);
	void AppendContent(Request& request, const Profile& profile, const File& file, const fs::path& path, size_t& total);

	struct Vault
	{
		fs::path root;
		std::map<std::string, File> files;
		std::string error;
		std::function<std::string(const std::string&)> resolve, identify;
		std::function<void(const std::string&)> reveal;
		std::function<std::string(const fs::path&, const std::string&, const Json&)> transfer;
		std::function<std::string()> destination;
		std::function<FileIds()> drag;
		std::string ProjectRelative(const fs::path& absolute) const;
		fs::path Path(const File& file) const;
		File& Attach(const fs::path& source);
		File& Store(std::string name, const std::string& bytes, bool generated = true, std::string family = {});
		File& Restore(const File& file);
		void Rename(File& file, const std::string& name);
		void Erase(const std::string& id);
		std::string Describe(const File& file, const Profile* profile) const;
		void Append(Request& request, const Profile& profile, const FileIds& ids) const;
		File& ById(const std::string& id);
		bool Enabled() const;
		Json Open(const fs::path& project);
		void Save(Json state);
		void StoreArchive(const Json& history);
		std::vector<std::string> Archives() const;
		Json ReadArchive(const std::string& id) const;
		std::string ExportArchive(const std::string& id) const;
		// Scenes are named by their content, so an unchanged scene is stored once.
		std::string StoreScene(const std::string& scene);
		std::string ReadScene(const std::string& name) const;
		static std::string TeamTranscript(const Json& team);
		static std::string Transcript(const Json& history, bool detailed);

	private:
		std::string revision;
		File& Add(File file, const fs::path& source, const std::string* data);
	};

	std::string Base64(std::string_view bytes);
	std::string Unbase64(std::string_view bytes);
	std::string ResolveImageOptions(ImageOptions& options, const Profile* active);
	const char* ImageWorkflow(const ImageOptions& options);
	Json NativeImageRequest(const Request& request);
	void ReadNativeImages(const Json& response, Result& result);
	void GenerateImages(const Profile&, const std::string& key, const Request&, std::stop_token, unsigned&, Result&,
		const std::function<void(RequestPhase)>& progress);
	bool WantsImage(const std::string& text);
}
