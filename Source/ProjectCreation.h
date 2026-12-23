#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace Projects
{
	std::filesystem::path Create(const std::filesystem::path& directory, const std::string& name);

	void PopulateEmptyFolder(
		const std::filesystem::path& directory,
		const std::function<void(const std::filesystem::path&)>& populate);
}
