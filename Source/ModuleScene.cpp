#include "ModuleAudio.h"
#include "ModuleUI.h"
#include "ModuleInput.h"
#include "ModuleScene.h"

#include "Application.h"

#include "ProjectManager.h"

#include "ModuleCamera3D.h"
#include "ModuleFileSystem.h"
#include "ComponentCamera.h"

#include "GameObject.h"
#include "MeshImporter.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"

#include "GameConfig.h"
#include "EmberPaths.h"
#include "GameTime.h"
#include "Physics.h"
#include "PlayerAPI.h"
#include "ScriptRuntime.h"
#include "SceneFormat.h"
#include "SceneLighting.h"
#include "PostProfile.h"
#include "ModuleResources.h"
#include "Prefabs.h"
#include <algorithm>
#include <memory>
#include <cmath>
#include "Renderer.h"

#pragma region SceneProperties
SceneProperties::SceneProperties()
{
	root = new GameObject("Scene");
	root->DeleteComponent(TRANSFORM);
}

SceneProperties* SceneProperties::Instance()
{
	if (instance == nullptr)
		instance = new SceneProperties();

	return instance;
}

GameObject* SceneProperties::GetSelectedGO(GameObject* go)
{
	GameObject* first = nullptr;
	auto find = [&](auto& self, GameObject* object) -> GameObject*
	{
		if (!object)
			return nullptr;
		if (object->selected)
		{
			if (selectionOrder.empty() || object->uuid == selectionOrder.back())
				return object;
			if (!first)
				first = object;
		}
		for (GameObject* child : object->children)
		{
			if (GameObject* selected = self(self, child))
				return selected;
		}
		return nullptr;
	};
	GameObject* active = find(find, go ? go : root);
	return active ? active : first;
}

void SceneProperties::Select(GameObject* object, bool toggle)
{
	if (!object)
		return;
	if (!toggle)
		UnselectGO();
	SetSelected(object, !toggle || !object->selected);
}

void SceneProperties::SetSelected(GameObject* object, bool selected)
{
	if (!object)
		return;
	++selectionRevision;
	object->selected = selected;
	std::erase(selectionOrder, object->uuid);
	if (selected)
		selectionOrder.push_back(object->uuid);
}

void SceneProperties::UnselectGO()
{
	++selectionRevision;
	selectionOrder.clear();
	auto clear = [&](auto& self, GameObject* node) -> void
	{
		node->selected = false;
		for (GameObject* child : node->children)
		{
			self(self, child);
		}
	};
	if (root)
		clear(clear, root);
}

bool SceneProperties::Intersect(GameObject* go, LineSegment ray, bool toggle)
{
	if (!ray.a.IsFinite() || !ray.b.IsFinite())
		return false;
	for (GameObject* p = go ? go->parent : nullptr; p; p = p->parent)
	{
		if (!p->active)
			return false;
	}
	GameObject* hit = nullptr;
	float best = FLT_MAX;
	auto visit = [&](auto& self, GameObject* node) -> void
	{
		if (!node || !node->active || (hidden && hidden(node)))
			return;
		if (ComponentMeshRenderer* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER))
		{
			AABB box;
			float4x4 pose;
			float entry = 0, exit = 0;
			if (mesh->Bounds(pose, box) && box.Intersects(ray, entry, exit) && std::isfinite(entry) && std::isfinite(exit) && exit >= 0 &&
				entry < best)
			{
				hit = node;
				best = entry;
			}
		}
		for (GameObject* child : node->children)
		{
			self(self, child);
		}
	};
	visit(visit, go);
	if (!hit)
		return false;
	Select(hit, toggle);
	return true;
}

void SceneProperties::Delete()
{
	if (instance != nullptr)
	{
		RELEASE(instance);
	}
}

SceneProperties* SceneProperties::instance = nullptr;

#pragma endregion Scene Properties Singleton Struct

ModuleScene::ModuleScene(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Scene";
}

ModuleScene::~ModuleScene()
{
}

bool ModuleScene::Init()
{
	sProps = sProps->Instance();
	cProps = cProps->Instance();

	return true;
}

bool ModuleScene::Start()
{
	if (sProps->root == nullptr)
		return UPDATE_CONTINUE;
	InitGameObjects(sProps->root);

	if (app->game)
	{
		PlayerAPI::StartPlayer(*app->game);
		app->audio->Begin(*app->game);
		Physics::Configure(*app->game);
		included = app->game->scenes;
		std::filesystem::path assembly = GameFiles::Binaries() / "Managed/GameScripts.dll";
		if (std::filesystem::exists(assembly))
			Scripts::Start(*app, assembly);
		return RequestBuildScene(0);
	}
	return true;
}

bool ModuleScene::CleanUp()
{
	Scripts::ClosePreview();
	Physics::Clear();
	RELEASE(sProps->root);
	sProps->Delete();

	return true;
}

UpdateStatus ModuleScene::PreUpdate()
{
	cProps->boundToken = 0;
	PlayerAPI::PreUpdate(*app);
	// Replace the scene before any renderer queues borrow its components.
	if (sProps->loadSceneRequest && !GameTime::IsPaused())
	{
		std::string path = std::exchange(sProps->scenePath, {});
		sProps->loadSceneRequest = false;
		if (!LoadScene(path) && app->game)
			throw std::runtime_error(lastError);
	}

	// Interactive game controls must see the press before FixedUpdate and Update.
	Scripts::BeginGameFrame();
	if (!GameTime::IsStopped() && !GameTime::IsPaused() && !Scripts::Running())
	{
		int w, h;
		float x, y;
		PlayerAPI::ScreenSize(*app, w, h);
		PlayerAPI::UIPointer(*app, x, y);
		app->ui->MatchTarget(w, h, x, y);
		app->ui->Frame(sProps->root, w, h, cProps->gameView);
		uint8_t keys[SDL_SCANCODE_COUNT]{}, buttons[MAX_MOUSE_BUTTONS + 1]{};
		float wheel = 0;
		if (Scripts::syntheticInput)
		{
			Scripts::ReadSyntheticInput(keys, buttons, wheel);
		}
		else if (app->game || Scripts::gameFocused)
		{
			wheel = app->input->GetMouseZ();
			for (int i = 0; i < SDL_SCANCODE_COUNT; ++i)
				keys[i] = uint8_t(app->input->GetGameKey(i));
			for (int i = 1; i <= MAX_MOUSE_BUTTONS; ++i)
				buttons[i] = uint8_t(app->input->GetMouseButton(i));
		}
		app->ui->Input(keys, buttons, wheel, x, y);
		app->ui->FinishEvents();
	}
	if (!Scripts::HasGameGizmos())
		Scripts::Step(*app->audio);

	return UPDATE_CONTINUE;
}

UpdateStatus ModuleScene::Update()
{
	if (sProps->root == nullptr)
		return UPDATE_CONTINUE;

	if (Scripts::HasGameGizmos())
	{
		Scripts::Step(*app->audio);
	}
	GameTime::SampleRenderTime();
	if (!cProps->boundToken && cProps->gameView.renderer)
	{
		cProps->Bind(generation, cProps->gameView.renderer->size);
	}

	// Update Game Objects
	UpdateGameObjects(sProps->root);
	app->audio->Frame(Time::Instance()->GetActiveDeltaTime());

	return UPDATE_CONTINUE;
}

void ModuleScene::Exchange(SceneDocument& document)
{
	std::swap(document.root, sProps->root);
	std::swap(document.path, currentPath);
	std::swap(document.generation, generation);
	std::swap(document.cameras, cProps->gameCameras);
	std::swap(document.mainCamera, cProps->mainCameraId);
	std::swap(document.selection, sProps->selectionOrder);
}

void ModuleScene::NewScene()
{
	if (Playing() || Locked())
		return;
	LoadSnapshot({}, SceneFormat::CreateDefault(ProjectGraphicsPipeline()).dump());
}

void ModuleScene::RelocateScene(const std::string& from, const std::string& to)
{
	if (currentPath == from)
		currentPath = to;
	if (authoredPath == from)
		authoredPath = to;
	if (sProps->scenePath == from)
		sProps->scenePath = to;
}

void ModuleScene::InitGameObjects(GameObject* go)
{
	go->Init();

	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			InitGameObjects(go->children[i]);
		}
	}
}

void ModuleScene::UpdateGameObjects(GameObject* go)
{
	if (!go->active)
		return;
	go->Update();

	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			UpdateGameObjects(go->children[i]);
		}
	}
}

bool ModuleScene::RequestBuildScene(size_t index)
{
	if (index >= included.size())
		return false;
	sProps->scenePath = included[index];
	sProps->loadSceneRequest = true;
	return true;
}

// Checks that a new asset can be written next to the scene. Returns the scene path that names it.
static std::string AssetDestination(const std::string& path)
{
	const FileSystemProperties* files = FileSystemProperties::Instance();
	const std::string destination = path.empty() ? "Assets/Scenes/Untitled.sc" : path;
	if (!SceneFormat::IsAssetPath(destination) || !files->CanUserWrite(destination) || Ember::VaultPath(destination))
		throw std::runtime_error("Choose a writable scene location for the new asset.");
	if (!files->RootOf(destination))
		throw std::runtime_error("The scene must belong to a project folder.");
	return destination;
}

void ModuleScene::CreateLighting(const std::string& path)
{
	if (Playing() || Locked() || app->game)
		return;
	const std::string destination = AssetDestination(path);
	GameObject& root = *sProps->root;
	const float3& color = root.ambient;
	nlohmann::ordered_json data = {{"ambient", {color.x, color.y, color.z}}};
	if (const ComponentCamera* main = CameraProperties::Instance()->Main())
	{
		data["skybox"] = main->camera.options.skybox;
		data["daylight"] = main->camera.options.daylight;
	}
	const std::string id = SceneLighting::CreateAsset({}, destination, data);
	app->resources->RefreshPackage(FileSystemProperties::Instance()->RootOf(destination));
	root.lighting = id;
}

void ModuleScene::CreatePostProcessing(const std::string& path, const nlohmann::ordered_json& settings)
{
	if (Playing() || Locked() || app->game)
		return;
	const std::string destination = AssetDestination(path);
	const std::string id = PostProfile::CreateAsset({}, destination, settings);
	app->resources->RefreshPackage(FileSystemProperties::Instance()->RootOf(destination));
	sProps->root->postProcessing = id;
}

bool ModuleScene::SaveScene(const std::string& path)
{
	if (editingPrefab)
	{
		lastError = "Save the prefab or return to the scene first.";
		return false;
	}
	if (!SceneFormat::IsAssetPath(path) || !FileSystemProperties::Instance()->CanUserWrite(path) || Ember::VaultPath(path))
	{
		lastError = "Choose a writable .sc file in a project asset folder.";
		return false;
	}
	if (app->game || Playing())
		return false;
	try
	{
		if (currentPath.empty() && sProps->root->lighting.empty() && ProjectGraphicsPipeline() != GraphicsPipeline::Polyx)
			CreateLighting(path);
		std::vector<nlohmann::ordered_json> objects;
		MeshImporter::SaveGameObjects(sProps->root, objects);
		nlohmann::ordered_json scene = {{"GameObjects", objects}};
		SceneFormat::Validate(scene, false);
		if (beforeSave)
			beforeSave(path);
		GameFiles::Replace(std::filesystem::path(std::u8string(path.begin(), path.end())), scene.dump(4));
		currentPath = path;
		if (afterSave)
			afterSave(path);
		lastError.clear();
		return true;
	}
	catch (const std::exception& e)
	{
		lastError = "Cannot save " + path + ": " + e.what();
		LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
		return false;
	}
}

bool ModuleScene::LoadScene(const std::string& path)
{
	return LoadSnapshot(path, {});
}

bool ModuleScene::LoadSnapshot(const std::string& path, const std::string& content)
{
	if (content.empty() && !app->game && !SceneFormat::IsAssetPath(path))
	{
		lastError = "Choose a .sc file in a project asset folder.";
		return false;
	}
	if (content.empty() && !app->game && !Playing() && Locked())
	{
		lastError = "Return from prefab editing before switching scenes.";
		return false;
	}
	const int previousCamera = cProps->mainCameraId;
	bool replaced = false;
	try
	{
		nlohmann::ordered_json scene = nlohmann::ordered_json::parse(content.empty() ? GameFiles::Load(path) : content);
		if (!app->game && content.empty())
			Prefabs::Refresh(scene.at("GameObjects"), Playing());
		SceneFormat::Validate(scene, app->game != nullptr);
		std::unique_ptr<GameObject> root = SceneFormat::Instantiate(scene.at("GameObjects"), false);
		InitGameObjects(root.get());
		if (Playing() && inspection)
			inspection->Capture();
		if (app->game || Playing())
			Scripts::Leave();
		if (app->game || Playing())
			app->audio->Leave();
		Physics::Clear();
		RELEASE(sProps->root);
		sProps->root = root.release();
		if (Playing())
		{
			// Pending picks belong to the previous live scene.
			sProps->selectionOrder.clear();
			++sProps->selectionRevision;
		}
		replaced = true;
		if (!app->game && !Playing())
			++generation;
		currentPath = path;
		if (app->game || Playing())
			Scripts::Bind();
		lastError.clear();
		return true;
	}
	catch (const std::exception& e)
	{
		if (replaced && Playing())
		{
			Stop();
			lastError = "Cannot start " + path + ": " + e.what();
			LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
			return false;
		}
		// Camera registration occurs during component construction.
		cProps->mainCameraId = previousCamera;
		for (size_t i = 0; i < cProps->gameCameras.size(); ++i)
		{
			cProps->gameCameras[i]->isMainCamera = int(i) == previousCamera;
		}
		lastError = "Cannot open " + path + ": " + e.what();
		LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
		return false;
	}
}

bool ModuleScene::RequestBuildScene(const std::string& name)
{
	for (size_t i = 0; i < included.size(); ++i)
	{
		if (std::filesystem::path(included[i]).stem() == name || included[i] == name)
			return RequestBuildScene(i);
	}
	return false;
}

nlohmann::ordered_json ModuleScene::PlaySnapshot() const
{
	nlohmann::ordered_json data = Scripts::Snapshot(Authored());
	Prefabs::Refresh(data, true);
	Prefabs::StripLinks(data);
	return data;
}

void ModuleScene::Play(std::vector<std::string> scenes, const std::string& assembly)
{
	Play(PlaySnapshot(), std::move(scenes), assembly);
}

void ModuleScene::Play(const nlohmann::ordered_json& data, std::vector<std::string> scenes, const std::string& assembly)
{
	if (editingPrefab)
		throw std::runtime_error("Return to the scene before entering Play.");
	if (Playing() || sProps->loadSceneRequest)
		throw std::runtime_error("Wait for the scene to finish loading");
	SceneFormat::Validate({{"GameObjects", data}}, false);
	authoredPath = currentPath;
	authoredSelection = std::exchange(sProps->selectionOrder, {});
	++sProps->selectionRevision;
	authored = std::exchange(sProps->root, nullptr);
	cameraIndex = std::exchange(cProps->mainCameraId, -1);
	cameras.swap(cProps->gameCameras);
	included = std::move(scenes);
	try
	{
		sProps->root = SceneFormat::Instantiate(data, false).release();
		InitGameObjects(sProps->root);
		app->ui->ResetScene();
		GameTime::Play();
		app->audio->Begin(PlayerAPI::GetSettings(), !app->editor);
		Scripts::Start(*app, assembly);
		Scripts::Bind();
	}
	catch (...)
	{
		Stop();
		throw;
	}
}

void ModuleScene::Step(double delta, bool tick)
{
	if (GameTime::IsStopped())
		return;
	if (tick)
	{
		GameTime::Tick();
	}
	else
	{
		if (GameTime::IsPaused())
			return;
		GameTime::Update(delta);
	}
	Scripts::Step(*app->audio);
	app->audio->Frame(GameTime::GetDeltaTime(), tick);
}

void ModuleScene::Stop()
{
	std::unique_ptr<PlayInspection> keep = std::move(inspection);
	if (keep && authored)
		keep->Capture();
	Scripts::Stop();
	app->audio->Stop();
	GameTime::Stop();
	PlayerAPI::EndPlay();
	app->ui->ResetScene();
	if (!authored)
		return;
	delete sProps->root;
	sProps->root = std::exchange(authored, nullptr);
	sProps->selectionOrder = std::move(authoredSelection);
	++sProps->selectionRevision;
	cProps->gameCameras.swap(cameras);
	cProps->mainCameraId = cameraIndex;
	currentPath = authoredPath;
	sProps->loadSceneRequest = false;
	sProps->scenePath.clear();
	included.clear();
	if (keep)
		keep->Apply();
}

bool ModuleScene::Locked() const
{
	return editingPrefab;
}

GameObject* ModuleScene::Authored() const
{
	return authored ? authored : sProps->root;
}

const std::string& ModuleScene::Path(bool edit) const
{
	return edit && authored ? authoredPath : currentPath;
}

bool ModuleScene::Playing() const
{
	return authored != nullptr;
}

const std::string& ModuleScene::CurrentPath() const
{
	return currentPath;
}

const std::string& ModuleScene::LastError() const
{
	return lastError;
}
