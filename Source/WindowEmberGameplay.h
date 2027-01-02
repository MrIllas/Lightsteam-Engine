#pragma once

#include "EmberGameplay.h"
#include "Window.h"
#include <map>
#include <memory>

namespace pugi
{
	class xml_node;
}

class WindowAIChat;

class WindowEmberGameplay : public Window
{
public:
	static constexpr const char* Title = "Ember Gameplay";

	struct Run
	{
		Ember::GameplayFeed feed;
		const char* status = "Starting";
		const char* result = nullptr;
		float seconds = 0;
		bool ended = false;
	};

	explicit WindowEmberGameplay(WindowAIChat& chat);
	const char* SettingsKey() const override;
	void Load(const pugi::xml_node& settings);
	void Save(pugi::xml_node settings) const;
	void Clear();
	std::shared_ptr<Run> StartTest(int id, const std::string& workerName);
	bool HasTest(int id) const;
	void Watch(int id);
	void Update() override;
	void FinishFrame();

private:
	struct Tile
	{
		std::string name;
		std::shared_ptr<Run> run;
		unsigned int texture = 0;
		ImVec2 size, requested;
		float seconds = 0;
		int frames = 0;
		double since = 0;
		float rate = 0;
		std::string outcome;
	};

	void Controls();
	void DrawTile(int id, Tile& tile);
	void Receive(Tile& tile);
	void Dismiss(int id);

	WindowAIChat& chat;
	std::map<int, Tile> tiles;
	int maximized = 0;
	int dismiss = 0;
	int fps = 15;
	int height = 720;
	bool autoOpen = false;
	bool suppressed = false;
	bool focus = false;
};
