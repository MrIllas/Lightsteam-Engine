#pragma once
#include <filesystem>
#include <fstream>
#include <vector>

// The same relative names are used for loose files and the PhysicsFS ZIP mount.
class GameArchive
{
public:
	GameArchive(const std::filesystem::path& data, bool compress);
	void Add(const std::string& path, const std::string& bytes);
	void Finish();

private:
	struct Entry
	{
		std::string name;
		uint32_t offset, crc, packed, size;
		uint16_t method;
	};
	void Word(uint16_t value);
	void Dword(uint32_t value);
	uint32_t Position();
	void Header(const Entry& entry);
	std::vector<Entry> directory;
	std::filesystem::path root;
	std::ofstream out;
};
