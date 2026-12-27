#pragma once

#include <filesystem>

namespace Projects
{
	void RecycleVaultEntry(const std::filesystem::path& path);
	void Recycle(const std::filesystem::path& directory);
}
