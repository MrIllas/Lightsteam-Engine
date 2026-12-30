#pragma once
#include "GameConfig.h"
#include <set>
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
	using PlayAccess = std::set<std::string>;
	PlayAccess PlayFolders();
	void StagePlay(const std::filesystem::path& data, const GameConfig& game, const nlohmann::ordered_json& objects,
				   const PlayAccess& folders, std::stop_token stop = {});
	void Launch(const std::filesystem::path& executable);
	int CommandLine();
}
