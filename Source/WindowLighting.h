#pragma once

#include "Window.h"
#include "LightingBaker.h"

class ModuleScene;
class GameObject;
class CameraAsset;

class WindowLighting : public Window
{
public:
	explicit WindowLighting(ModuleScene& scene);
	void Update() override;

private:
	void Draw(GameObject& root);
	void Environment(GameObject& root, CameraAsset& asset);
	void Baked(GameObject& root);
	void Reflections(GameObject& root);
	void Diagnostics(GameObject& root);

	ModuleScene& scene;
	LightingBaker baker;
	std::string error;
};
