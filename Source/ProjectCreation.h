#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include "RenderProfile.h"

class ModuleResources;

namespace GameBuilder
{
	struct Settings;
}

namespace Projects
{
	inline constexpr char lastSceneFile[] = ".lightsteam/Undo/last-scene.txt";
	std::string StartupScene(GameBuilder::Settings& settings, bool settingsLoaded);
	std::filesystem::path Create(const std::filesystem::path& directory, const std::string& name,
		GraphicsPipeline pipeline = GraphicsPipeline::Rasterized, bool showcase = false);
	void PrepareRenderingShowcase(ModuleResources& resources);

	void PopulateEmptyFolder(
		const std::filesystem::path& directory,
		const std::function<void(const std::filesystem::path&)>& populate);
}
