#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Projects
{
	inline constexpr char manifestFile[] = "project.lightsteam";

	struct Entry
	{
		std::filesystem::path root;
		std::string name;
		std::string version;
		std::filesystem::path icon;
		std::filesystem::file_time_type modified = (std::filesystem::file_time_type::min)();
		bool missing = false;
		bool versionMismatch = false;
		std::string error;

		bool Available() const;
	};

	std::vector<Entry> List();
	void Remember(const std::filesystem::path& directory);
	void Forget(const std::filesystem::path& directory);
	void RemoveMissing();
	void RenameProject(const std::filesystem::path& root, const std::string& name);
	enum class CopyMode
	{
		Full,
		WithoutVault,
		Practice
	};

	std::filesystem::path Duplicate(
		const std::filesystem::path& source, const std::filesystem::path& destination, const std::string& name, CopyMode mode = CopyMode::Full);

	std::string EngineVersion();
	int CompareVersions(const std::string& left, const std::string& right);
	bool MatchesEngineVersion(const std::string& version);
	std::string Utf8(const std::filesystem::path& path);
	std::filesystem::path FromUtf8(const std::string& value);
	std::filesystem::path ImportedModel(const std::filesystem::path& root, const std::string& path);
	std::filesystem::path DefaultDirectory();
	std::filesystem::path VaultDirectory();
	bool InAssetVault(const std::filesystem::path& path);

	void ValidateName(const std::string& name);
	void WriteManifest(const std::filesystem::path& root, const std::string& name);
	void UpdateEngineVersion(const std::filesystem::path& root);
	void MarkOpened(const std::filesystem::path& root);
	std::filesystem::path ImportProject(const std::filesystem::path& selection);
	std::string PrepareEditor(const std::filesystem::path& root);
}
