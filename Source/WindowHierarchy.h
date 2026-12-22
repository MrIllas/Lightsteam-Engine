#pragma once
#include "Window.h"
#include <functional>

struct SceneProperties;
class GameObject;

class WindowHierarchy : public Window
{
public:
	WindowHierarchy(bool enabled = false);
	~WindowHierarchy() override;

	void Start() override;

	void Update() override;
	std::function<bool()> sceneDirty;

private:
	GameObject* DisplayGameObject(GameObject* go);

	void RightClickMenuContent(GameObject* go);

	void GetSelectedNode(GameObject* go);
	inline bool CleanSelected(GameObject* go);

private:
	SceneProperties* sceneInstance = nullptr;
	std::string contextNode;
	std::string expandNode;
	GameObject* dropped = nullptr;
	GameObject* dropParent = nullptr;


	bool cleanSelected = false;
	bool winHover = false;
};

