#include "GameArchive.h"
#include "GameConfig.h"
#include "Globals.h"
#ifndef _WIN32
#include <zlib.h>
#endif

namespace
{
	// The Windows x64 zlib DLL already ships with DevIL and Assimp.
	struct Zlib
	{
		using Size = unsigned long;
		using Bound = Size (*)(Size);
		using Zip = int (*)(void*, Size*, const void*, Size, int);
		using Crc = Size (*)(Size, const void*, unsigned);
#ifdef _WIN32
		HMODULE dll = GetModuleHandleW(L"zlib.dll");
		Bound bound = reinterpret_cast<Bound>(GetProcAddress(dll, "compressBound"));
		Zip zip = reinterpret_cast<Zip>(GetProcAddress(dll, "compress2"));
		Crc crc = reinterpret_cast<Crc>(GetProcAddress(dll, "crc32"));
		Zlib()
		{
			if (!bound || !zip || !crc) throw std::runtime_error("Missing zlib compression support.");
		}
#else
		Bound bound = compressBound;
		static int zip(void* out, Size* n, const void* in, Size count, int level)
		{
			return compress2(static_cast<Bytef*>(out), n, static_cast<const Bytef*>(in), count, level);
		}
		static uint32_t crc(Size seed, const void* data, unsigned n)
		{
			return uint32_t(crc32(seed, static_cast<const Bytef*>(data), n));
		}
#endif
	};
}

GameArchive::GameArchive(const std::filesystem::path& data, bool compress) : root(data)
{
	std::filesystem::create_directories(root);
	if (compress)
	{
		out.exceptions(std::ios::badbit | std::ios::failbit);
		out.open(root / "Resources.pak", std::ios::binary);
	}
}

void GameArchive::Word(uint16_t value)
{
	out.put(char(value));
	out.put(char(value >> 8));
}

void GameArchive::Dword(uint32_t value)
{
	Word(uint16_t(value));
	Word(uint16_t(value >> 16));
}

uint32_t GameArchive::Position()
{
	auto pos = out.tellp();
	if (pos < 0 || pos >= UINT32_MAX) throw std::runtime_error("ZIP exceeds 4 GiB. Disable compression.");
	return uint32_t(pos);
}

void GameArchive::Header(const Entry& e)
{
	Word(20);
	Word(0x800);
	Word(e.method); // ZIP 2.0, UTF-8
	Word(0);
	Word(33); // Fixed 1980-01-01 timestamp
	Dword(e.crc);
	Dword(e.packed);
	Dword(e.size);
	Word(uint16_t(e.name.size()));
	Word(0);
}

void GameArchive::Add(const std::string& path, const std::string& bytes)
{
	if (!out.is_open())
	{
		GameFiles::Write(root / path, bytes);
		return;
	}
	if (path.size() > UINT16_MAX || directory.size() >= UINT16_MAX - 1 || bytes.size() > INT32_MAX)
	{
		throw std::runtime_error("ZIP limit exceeded. Disable compression.");
	}
	static const Zlib lib;
	auto size = uint32_t(bytes.size());
	bool stream = path.starts_with("Audio/");
	auto length = stream ? 0u : lib.bound(size);
	std::string compressed(length, '\0');
	if (!stream && (lib.zip(compressed.data(), &length, bytes.data(), size, 6) != 0 || length < 6))
	{
		throw std::runtime_error("Compression failed for " + path);
	}
	// ZIP uses raw DEFLATE without zlib's two-byte header and four-byte Adler checksum.
	bool deflate = !stream && length - 6 < size;
	Entry entry{path, Position(), lib.crc(0, bytes.data(), size), deflate ? uint32_t(length - 6) : size,
		size, uint16_t(deflate ? 8 : 0)};
	directory.push_back(entry);
	Dword(0x04034b50);
	Header(entry);
	out.write(path.data(), path.size());
	out.write(deflate ? compressed.data() + 2 : bytes.data(), entry.packed);
}

void GameArchive::Finish()
{
	if (!out.is_open()) return;
	auto start = Position();
	for (auto& entry : directory)
	{
		Dword(0x02014b50);
		Word(20);
		Header(entry);
		Word(0);
		Word(0);
		Word(0);
		Dword(0);
		Dword(entry.offset);
		out.write(entry.name.data(), entry.name.size());
	}
	auto size = Position() - start;
	Dword(0x06054b50);
	Word(0);
	Word(0);
	Word(uint16_t(directory.size()));
	Word(uint16_t(directory.size()));
	Dword(size);
	Dword(start);
	Word(0);
	Position();
	out.close();
}
