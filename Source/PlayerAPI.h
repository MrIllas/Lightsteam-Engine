#pragma once
#include "GameConfig.h"

class Application;
class GameObject;

namespace PlayerAPI {
void configure(const GameConfig& game);
const GameConfig& settings();
void setGameViewport(float x, float y, float width, float height);
void preUpdate(Application& app);
void beginFrame();
int project(const Application& app,GameObject* owner,const char* token,int length,float* point);
void screenSize(const Application& app, int& width, int& height);
void drawDebugLines();
void sceneChanged();
void reset();
bool process(const nlohmann::ordered_json& request, nlohmann::ordered_json& result,
    Application& app, GameObject* owner, bool input);
}
