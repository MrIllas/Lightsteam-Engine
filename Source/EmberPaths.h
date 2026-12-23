#pragma once
#include <filesystem>

namespace Ember
{
	bool VaultPath(const std::filesystem::path& path);
	bool VaultPath(const std::string& path);
}
