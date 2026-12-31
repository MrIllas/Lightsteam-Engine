#pragma once
#include "Module.h"
#include "Nlohmann/json.hpp"

// #include "GameObject.h"
#include <vector>
#include <functional>
#include <memory>
#include "MathGeoLib/include/Geometry/LineSegment.h"

class GameObject;
class ComponentCamera;
struct CameraProperties;

struct SceneDocument
{
	GameObject* root = nullptr;
	std::string path;
	uint64_t generation = 0;
	std::vector<ComponentCamera*> cameras;
	int mainCamera = -1;
	std::vector<std::string> selection;
};

struct SceneProperties
{
	friend class ModuleScene;
public:
	GameObject* root = nullptr;
	std::function<bool(GameObject*)> hidden, locked;
	std::function<void()> focus;
	uint64_t selectionRevision = 0;

	SceneProperties();

	static SceneProperties* Instance();

	static void Delete();

	GameObject* GetSelectedGO(GameObject* go = nullptr);
	void UnselectGO();
	void Select(GameObject* object, bool toggle);
	void SetSelected(GameObject* object, bool selected);

	bool Intersect(GameObject* go, LineSegment ray);

	bool loadSceneRequest = false;
	std::string scenePath = "";

private:
	std::vector<std::string> selectionOrder;
	static SceneProperties* instance;
};

// Only an editor Play session can opt in. The player has no dependency on editor code.
struct PlayInspection
{
	virtual ~PlayInspection() = default;
	virtual void Capture() = 0;
	virtual void Apply() = 0;
};

class ModuleScene : public Module
{
public:
	ModuleScene(Application* app, bool startEnabled = true);
	~ModuleScene();

	bool Init() override;
	bool Start() override;

	bool CleanUp() override;

	UpdateStatus PreUpdate() override;
	UpdateStatus Update() override;
	UpdateStatus PostUpdate() override;

	void SaveSettingsData(pugi::xml_node& save) override;
	void LoadSettingsData(pugi::xml_node& load) override;

	std::function<void(const std::string&)> beforeSave, afterSave;
	bool LoadSnapshot(const std::string& path, const std::string& content);
	bool editingPrefab = false;
	bool Locked() const { return editingPrefab; }
	uint64_t generation = 1;
	void NewScene();
	void CreateLighting(const std::string& scenePath);
	// Writes a post-processing asset next to the scene and links it.
	void CreatePostProcessing(const std::string& scenePath, const nlohmann::ordered_json& settings);
	void Exchange(SceneDocument& document);
	void RelocateScene(const std::string& from, const std::string& to);

	bool SaveScene(const std::string& path);
	bool LoadScene(const std::string& path);
	bool RequestBuildScene(size_t index);
	bool RequestBuildScene(const std::string& name);
	nlohmann::ordered_json PlaySnapshot() const;
	void Play(std::vector<std::string> scenes, const std::string& assembly);
	void Play(const nlohmann::ordered_json& data, std::vector<std::string> scenes, const std::string& assembly);
	void Stop();
	void Step(double delta, bool tick = false);
	GameObject* Authored() const { return authored ? authored : sProps->root; }
	const std::string& Path(bool edit) const { return edit && authored ? authoredPath : currentPath; }
	bool Playing() const { return authored != nullptr; }
	std::unique_ptr<PlayInspection> inspection;
	std::vector<std::string> included;

private:
	GameObject* authored = nullptr;
	std::string authoredPath;
	std::vector<std::string> authoredSelection;
	int cameraIndex = -1;
	std::vector<ComponentCamera*> cameras;

public:
	const std::string& CurrentPath() const { return currentPath; }
	const std::string& LastError() const { return lastError; }

private:
	void InitGameObjects(GameObject* go);
	void UpdateGameObjects(GameObject* go);

	// void SaveGameObjects(GameObject* go, nlohmann::JsonData data);

private:
	std::string currentPath, lastError;
	SceneProperties* sProps = nullptr;
	CameraProperties* cProps = nullptr;
};
