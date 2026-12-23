#include "EmberPaths.h"

namespace Ember
{
	bool VaultPath(const std::filesystem::path& path)
	{
		for (const auto& part : path.lexically_normal())
		{
			if (!_wcsicmp(part.c_str(), L"Ember's Vault")) return true;
		}
		return false;
	}

	bool VaultPath(const std::string& path)
	{
		auto utf8 = std::u8string_view(reinterpret_cast<const char8_t*>(path.data()), path.size());
		return VaultPath(std::filesystem::path(utf8));
	}
}
