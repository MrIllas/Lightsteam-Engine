#pragma once
#include "GameConfig.h"

class Application;
class GameObject;

namespace PlayerAPI
{
	void Configure(const GameConfig& game);
	void ApplySettings(const GameConfig& game);
	GameConfig PlaySettings(GameConfig game);
	void BeginPlay(const GameConfig& game);
	void EndPlay();
	void StartPlayer(const GameConfig& game);
	const GameConfig& GetSettings();
	void SetGameViewport(float x, float y, float width, float height);
	void PreUpdate(Application& app);
	void BeginFrame();
	void UIPointer(const Application& app, float& x, float& y);
	int Project(const Application& app, GameObject* owner, const char* token, int length, float* point);
	void ScreenSize(const Application& app, int& width, int& height);
	void DrawDebugLines();
	void SceneChanged();
	void Reset();
	bool Process(const nlohmann::ordered_json& request, nlohmann::ordered_json& result,
		Application& app, GameObject* owner, bool input);
}
