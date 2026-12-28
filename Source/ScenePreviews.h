#pragma once

#include "Graphics.h"
#include <filesystem>
#include <map>
#include <string>

class ScenePreviews
{
public:
	struct Image
	{
		Graphics::Handle handle = 0;
		int width = 0, height = 0;
		bool flip = false;
	};
	~ScenePreviews();
	Image Project(const std::string& path, bool saved = false);
	Image Vault(const std::filesystem::path& root, const std::string& path, const std::string& version);
	void Record();
	void Finish();
	void Clear();

private:
	struct Entry
	{
		Image image;
		std::filesystem::path root;
		std::string path, version;
		uint64_t lastUse = 0, resources = 0;
		double nextCheck = 0;
		bool requested = false;
	};
	struct Capture
	{
		Graphics::Handle target = 0;
		std::filesystem::path root;
		std::string key, path, version;
	};

	std::map<std::string, Entry> entries;
	Capture pending;
	uint64_t frame = 0;
	void Request(Entry& entry, const std::string& version);
};
