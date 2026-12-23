#pragma once
#include "GameConfig.h"
#include <stop_token>
namespace Authoring
{
	class Project;
}

namespace GameBuilder
{
	struct Settings
	{
		GameConfig game;
		std::string output = "Builds", icon;
		bool symbols = false;
		std::vector<std::string> include, disabledScenes;
		NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(Settings, game, output, icon, symbols, include, disabledScenes)
	};
	Settings LoadSettings();
	void SaveSettings(const Settings& settings);
	std::filesystem::path Build(const Settings& settings);
	std::filesystem::path Package(const Settings&, const Authoring::Project&, std::stop_token);
	void Launch(const std::filesystem::path& executable);
	int CommandLine();
}
