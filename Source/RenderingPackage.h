#pragma once

#include <map>
#include <string>
#include <string_view>

namespace RenderingPackage
{
	inline constexpr std::string_view root = "Packages/Rendering/";
	using Sources = std::map<std::string, std::string, std::less<>>;

	// Editor sources are immutable for the lifetime of an engine installation.
	const Sources& Files();
	const std::string& Read(std::string_view path);
	const std::string* Include(std::string_view path);
	bool CanCopy(std::string_view path);
	std::string CopySource(std::string_view path, const std::string& name);
}
