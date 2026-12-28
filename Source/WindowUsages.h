#pragma once
#include "ProjectHistory.h"

class GameObject;

class WindowUsages final : public Window
{
public:
	WindowUsages();
	const char* SettingsKey() const override { return "FindUsages"; }
	void Find(const std::string& path);
	void Update() override;

	std::function<void(GameObject*)> revealObject;
	std::function<bool(const std::string&)> revealAsset;
	std::function<void()> revealSettings;

private:
	void Search(const std::string& path);
	void Navigate(const ProjectHistory::Usage& usage);
	void DrawMatches();

	ProjectHistory::UsageResults results;
	std::string asset;
	std::string rootId;
	std::string message;
	std::vector<std::string> previous;
};
