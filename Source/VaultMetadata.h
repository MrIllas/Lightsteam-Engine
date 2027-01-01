#pragma once

#include "AssetVault.h"
#include <functional>

namespace AssetVault
{
	using IdMap = std::map<std::string, std::string>;

	Json ReadSidecar(const fs::path& source);
	Paths ResourceIds(const Json& meta);
	void ClipReferences(Json& edits, const std::function<void(std::string&)>& visit);
	Json ProjectSettings(const std::string& path, const Json& meta);
	Json VaultSettings(const std::string& path, const Json& record);
	void SaveSettings(Json& record, const Json& settings);
	Json NewMetadata(const std::string& target, const Json& settings, const IdMap& ids);
	void ReplaceSettings(const std::string& id, const Json& settings);
}
