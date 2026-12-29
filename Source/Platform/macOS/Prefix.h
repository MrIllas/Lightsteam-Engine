#pragma once

// Apple's libc++ shipped stop_token and jthread as experimental in Xcode 16.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <ranges>
#include <thread>
#include <unordered_map>
#include <vector>
#include <Nlohmann/json.hpp>
#include <sys/stat.h>
#include <strings.h>

// Narrow paths on macOS are UTF-8. Match the engine's case-insensitive
// extension comparisons without changing the encoding used on disk.
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsicmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _wcsicmp(const char* a, const wchar_t* b)
{
	return strcasecmp(a, std::filesystem::path(b).c_str());
}
inline int localtime_s(tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : errno; }

// Filesystem calls shared by the Windows editor's asset transactions.
inline constexpr unsigned INVALID_FILE_ATTRIBUTES = ~0u;
inline constexpr unsigned FILE_ATTRIBUTE_REPARSE_POINT = 0x400;
inline constexpr unsigned FILE_ATTRIBUTE_DIRECTORY = 0x10;
inline constexpr int ERROR_FILE_NOT_FOUND = ENOENT, ERROR_PATH_NOT_FOUND = ENOTDIR;
inline unsigned GetFileAttributesW(const char* name)
{
	struct stat info{};
	if (lstat(name, &info)) return INVALID_FILE_ATTRIBUTES;
	if (S_ISLNK(info.st_mode)) return FILE_ATTRIBUTE_REPARSE_POINT;
	return S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0;
}
inline bool MoveFileW(const char* from, const char* to)
{
	return renamex_np(from, to, RENAME_EXCL) == 0;
}
inline int GetLastError() { return errno; }
