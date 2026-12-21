#include "GameArchive.h"
#include "GameConfig.h"
#include "Globals.h"

namespace {
// The Windows x64 zlib DLL already ships with DevIL and Assimp.
struct Zlib {
    using Size = unsigned long;
    using Bound = Size (*)(Size);
    using Zip = int (*)(void*, Size*, const void*, Size, int);
    using Crc = Size (*)(Size, const void*, unsigned);
    HMODULE dll = GetModuleHandleW(L"zlib.dll");
    Bound bound = reinterpret_cast<Bound>(GetProcAddress(dll, "compressBound"));
    Zip zip = reinterpret_cast<Zip>(GetProcAddress(dll, "compress2"));
    Crc crc = reinterpret_cast<Crc>(GetProcAddress(dll, "crc32"));
    Zlib() {
        if (!bound || !zip || !crc) throw std::runtime_error("Missing zlib compression support.");
    }
};
}

GameArchive::GameArchive(const std::filesystem::path& data, bool compress) : root(data)
{
    std::filesystem::create_directories(root);
    if (compress) {
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.open(root / "Resources.pak", std::ios::binary);
    }
}

void GameArchive::word(uint16_t value)
{
    out.put(char(value));
    out.put(char(value >> 8));
}

void GameArchive::dword(uint32_t value)
{
    word(uint16_t(value));
    word(uint16_t(value >> 16));
}

uint32_t GameArchive::position()
{
    auto pos = out.tellp();
    if (pos < 0 || pos >= UINT32_MAX) throw std::runtime_error("ZIP exceeds 4 GiB. Disable compression.");
    return uint32_t(pos);
}

void GameArchive::header(const Entry& e)
{
    word(20); word(0x800); word(e.method); // ZIP 2.0, UTF-8
    word(0); word(33); // Fixed 1980-01-01 timestamp
    dword(e.crc); dword(e.packed); dword(e.size);
    word(uint16_t(e.name.size())); word(0);
}

void GameArchive::add(const std::string& path, const std::string& bytes)
{
    if (!out.is_open()) {
        GameFiles::write(root / path, bytes);
        return;
    }
    if (path.size() > UINT16_MAX || directory.size() >= UINT16_MAX - 1 || bytes.size() > INT32_MAX)
        throw std::runtime_error("ZIP limit exceeded. Disable compression.");
    static const Zlib lib;
    auto size = uint32_t(bytes.size());
    auto length = lib.bound(size);
    std::string compressed(length, '\0');
    if (lib.zip(compressed.data(), &length, bytes.data(), size, 6) != 0 || length < 6)
        throw std::runtime_error("Compression failed for " + path);
    // ZIP uses raw DEFLATE without zlib's two-byte header and four-byte Adler checksum.
    bool deflate = length - 6 < size;
    Entry entry{path, position(), lib.crc(0, bytes.data(), size), deflate ? uint32_t(length - 6) : size,
        size, uint16_t(deflate ? 8 : 0)};
    directory.push_back(entry);
    dword(0x04034b50);
    header(entry);
    out.write(path.data(), path.size());
    out.write(deflate ? compressed.data() + 2 : bytes.data(), entry.packed);
}

void GameArchive::finish()
{
    if (!out.is_open()) return;
    auto start = position();
    for (auto& entry : directory) {
        dword(0x02014b50); word(20);
        header(entry);
        word(0); word(0); word(0); dword(0);
        dword(entry.offset);
        out.write(entry.name.data(), entry.name.size());
    }
    auto size = position() - start;
    dword(0x06054b50); word(0); word(0);
    word(uint16_t(directory.size())); word(uint16_t(directory.size()));
    dword(size); dword(start); word(0);
    position();
    out.close();
}
