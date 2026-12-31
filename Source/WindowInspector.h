#pragma once
#include "Window.h"
#include "MaterialEditor.h"
#include <memory>
#include <vector>

class GameObject;
class PanelMaximizer;
class WindowLibrary;
class WindowScene;
namespace pugi
{
	class xml_node;
}
namespace Inspector
{
	struct Panel;
	class Preview;
} // namespace Inspector
struct GameConfig;
struct SceneProperties;

class WindowInspector : public Window
{
	friend struct EmberCapture;
	GameObject* previewObject = nullptr;

public:
	explicit WindowInspector(const GameConfig& config, WindowLibrary* library = nullptr);
	~WindowInspector() override;

	void Start() override;

	void Update() override;
	void DrawWorkspace(const WindowScene* sceneView, PanelMaximizer* maximizer);
	bool HasOptions() const override { return true; }
	void DrawOptions() override;
	void SetAdaptive(bool value);
	void LoadSettings(const pugi::xml_node& settings);
	void SaveSettings(pugi::xml_node settings) const;
	void Open();

	bool showDebug = false;
	float column = .36f;
	// Width taken by Ember Chat on the right.
	float rightInset = 0;
	bool CanCapture() const;
	bool Inspects(const std::string& id) const;

private:
	SceneProperties* sceneInstance = nullptr;
	const GameConfig& config;
	bool expandDebug = true;
	WindowLibrary* library;
	std::unique_ptr<Inspector::Panel> panel;
	std::shared_ptr<Inspector::Preview> preview;
	std::vector<std::string> pinned, assets;
	std::vector<std::string> pinnedAssets;
	std::string mesh, document, target;
	bool frozen = false, showingAssets = false, wasPlaying = false;
	bool lockRequested = false;
	uint64_t sceneRevision = 0, assetRevision = 0;
	bool adaptive = true, waitingForSelection = false, resetPlacement = true, explicitOpen = false;
	ImRect manual, preferred, applied;
	bool Place(const WindowScene* sceneView, const std::vector<GameObject*>& objects, bool maximized);
	void DrawAssets();
	void PinSelection(const std::vector<GameObject*>& objects);
};
