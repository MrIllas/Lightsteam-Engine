#pragma once
#include "ThumbnailCache.h"
struct ImVec2;
#include <filesystem>
#include <map>

struct FontInformation
{
	std::string family, style, author, copyright, license, url;
};

class FontPreview
{
public:
	static bool Supports(const std::string& path);
	static FontInformation Describe(const std::filesystem::path& file);
	bool Tile(const std::filesystem::path& file, ImVec2 position, float size, bool list);
	const FontInformation* Specimen(const std::filesystem::path& file, float height = 0);
	void Controls();
	void Details(const std::filesystem::path& file);
	void ClearDetails();
	void Clear();

private:
	using Image = ThumbnailImage;
	struct Entry : ThumbnailEntry
	{
		std::filesystem::file_time_type modified;
		double nextCheck = 0;
	};
	Image Render(const std::filesystem::path& file, const std::string& text, int size, int wrap, bool requireGlyphs);
	std::map<std::pair<std::filesystem::path, bool>, Entry> tiles;
	int frame = -1, budget = 0;
	bool initialized = false;
	std::filesystem::path current;
	std::filesystem::file_time_type modified{};
	FontInformation info;
	std::string sample = "Lightsteam";
	bool sampleChanged = false;
	int pixels = 48, width = 0;
	Image specimen, alphabet;
};
