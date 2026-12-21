#pragma once
#include <filesystem>
#include <fstream>
#include <vector>

// The same relative names are used for loose files and the PhysicsFS ZIP mount.
class GameArchive {
public:
    GameArchive(const std::filesystem::path& data, bool compress);
    void add(const std::string& path, const std::string& bytes);
    void finish();
private:
    struct Entry {
        std::string name;
        uint32_t offset, crc, packed, size;
        uint16_t method;
    };
    void word(uint16_t value);
    void dword(uint32_t value);
    uint32_t position();
    void header(const Entry& entry);
    std::vector<Entry> directory;
    std::filesystem::path root;
    std::ofstream out;
};
