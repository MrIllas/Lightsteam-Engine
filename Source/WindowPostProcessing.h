#pragma once

#include "MaterialEditor.h"
#include "PostProcessingEditor.h"
#include "Window.h"

class GameObject;
class ModuleScene;

// Chooses the post-processing asset of the scene and edits its effects.
class WindowPostProcessing : public Window
{
public:
	explicit WindowPostProcessing(ModuleScene& scene);
	void Update() override;

private:
	void Draw(GameObject& root);
	// Links a new asset with these settings to the scene.
	void Create(const nlohmann::ordered_json& settings);

	ModuleScene& scene;
	PostProcessingEditor editor;
	MaterialEditor materials;
	float column = .4f;
	std::string error;
};
