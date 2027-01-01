#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace AssetVault
{
	struct VaultModel;

	enum class ExtractMode
	{
		Complete,
		Model,
		Clip,
		AllClips,
		Skeleton,
		Objects
	};

	struct Extraction
	{
		ExtractMode mode = ExtractMode::Complete;
		std::string clip;
		std::vector<size_t> parts;
		std::shared_ptr<const VaultModel> preview;
	};

	std::string Extract(const VaultModel& source, const Extraction& options);
	std::string GltfInputs(
		const std::filesystem::path& root, const std::filesystem::path& source, std::map<std::string, std::string>& inputs, bool pack);
}
