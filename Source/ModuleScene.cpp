#include "ModuleScene.h"

#include "Application.h"
#include "ModuleInput.h"

#include "ProjectManager.h"

#include "ModuleCamera3D.h"

#include "GameObject.h"
#include "MeshImporter.h"
#include "TextureImporter.h"
#include "ComponentTexture.h"
#include "ComponentMeshRenderer.h"

#include "GameConfig.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "SceneFormat.h"
#include <memory>
#include "ImGui/imgui_internal.h"
#include "ImGuizmo/ImGuizmo.h"

#pragma region SceneProperties
SceneProperties::SceneProperties()
{
	root = new GameObject("Scene");
	root->DeleteComponent(TRANSFORM);
}

SceneProperties* SceneProperties::Instance()
{
	if (instance == nullptr) instance = new SceneProperties();

	return instance;
}

GameObject* SceneProperties::GetSelectedGO(GameObject* go)
{
	GameObject* toReturn = go;
	if (go == nullptr) toReturn = root;

	if (toReturn->selected) return toReturn;
	else
	{
		GameObject* aux = nullptr;
		for (int i = 0; i < toReturn->children.size(); ++i)
		{
			aux = GetSelectedGO(toReturn->children[i]);
			if (aux != nullptr && aux->selected) return aux;
		}
	}

	return nullptr;
}

void SceneProperties::UnselectGO()
{
	GameObject* currentSelected = GetSelectedGO(root);
	if (currentSelected != nullptr) currentSelected->selected = false;
}

bool SceneProperties::Intersect(GameObject* go, LineSegment ray)
{
	ComponentMeshRenderer* meshRenderer = go->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	if (meshRenderer != nullptr)
	{
		if (meshRenderer->GetAABB().Intersects(ray))
		{
			UnselectGO(); //Unselects current selected GO;
			go->selected = true;
			return true;
		}
	}
	

	//Iteration and check of childrens
	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			if (Intersect(go->children[i], ray))
			{
				return true;
			}
		}
	}
	return false;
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


ModuleScene::ModuleScene(Application* app, bool start_enabled) : Module(app, start_enabled)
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
	if (sProps->root == nullptr) return UPDATE_CONTINUE;
	InitGameObjects(sProps->root);

	if (App->game) {
        included = App->game->scenes;
        auto assembly = GameFiles::binaries() / "Managed/GameScripts.dll";
        if (std::filesystem::exists(assembly)) Scripts::start(*App, assembly);
        return RequestBuildScene(0);
    }
	if (ProjectManager::Exists("project.lightsteam"))
		sProps->scenePath = "Project/Scenes/Main.sc";
	else
		sProps->scenePath = "Project/Scenes/Test.sc";
	sProps->loadSceneRequest = ProjectManager::Exists(sProps->scenePath);
	return true;
}

bool ModuleScene::CleanUp()
{
	RELEASE(sProps->root);
	sProps->Delete();

	return true;
}

UpdateStatus ModuleScene::PreUpdate()
{
	// Replace the scene before any renderer queues borrow its components.
	if(sProps->loadSceneRequest && !GameTime::IsPaused())
	{
		auto path = std::exchange(sProps->scenePath, {});
        sProps->loadSceneRequest = false;
        if (!LoadScene(path) && App->game) throw std::runtime_error(lastError);
	}

    if (!GameTime::IsStopped() && !GameTime::IsPaused()) Step(GameTime::GetDeltaTime());
    if (App->editor) SceneControls();

	return UPDATE_CONTINUE;
}

UpdateStatus ModuleScene::Update()
{
	if (sProps->root == nullptr) return UPDATE_CONTINUE;

	//Update Game Objects
	UpdateGameObjects(sProps->root);


	return UPDATE_CONTINUE;
}

UpdateStatus ModuleScene::PostUpdate()
{
	return UPDATE_CONTINUE;
}

void ModuleScene::NewScene()
{
	if (Playing()) return;
	RELEASE(sProps->root);

	sProps->root = new GameObject("Root", false);
	currentPath.clear();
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
	if (!go->active) return;
	go->Update();

	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			UpdateGameObjects(go->children[i]);
		}
	}
}

void ModuleScene::SceneControls()
{
	if (!cProps->isMouseOnScene) return;
	//Translate
	if (App->input->GetKey(SDL_SCANCODE_W) == KEY_DOWN && App->input->GetMouseButton(SDL_BUTTON_RIGHT) != KEY_REPEAT)
	{
		sProps->SetGuizmoOperation(ImGuizmo::OPERATION::TRANSLATE);
	}
	//Rotate
	if (App->input->GetKey(SDL_SCANCODE_E) == KEY_DOWN && App->input->GetMouseButton(SDL_BUTTON_RIGHT) != KEY_REPEAT)
	{
		sProps->SetGuizmoOperation(ImGuizmo::OPERATION::ROTATE);
	}
	//Scale
	if (App->input->GetKey(SDL_SCANCODE_R) == KEY_DOWN && App->input->GetMouseButton(SDL_BUTTON_RIGHT) != KEY_REPEAT)
	{
		sProps->SetGuizmoOperation(ImGuizmo::OPERATION::SCALE);
	}
}

#pragma region Save/Load Settings
bool ModuleScene::RequestBuildScene(size_t index)
{
    if (index >= included.size()) return false;
    sProps->scenePath = included[index];
    sProps->loadSceneRequest = true;
    return true;
}

bool ModuleScene::SaveScene(const std::string& path)
{
    if (App->game || Playing()) return false;
    try {
        std::vector<nlohmann::ordered_json> objects;
        MeshImporter::SaveGameObjects(sProps->root, objects);
        nlohmann::ordered_json scene = {{"GameObjects", objects}};
        SceneFormat::validate(scene, false);
        GameFiles::replace(path, scene.dump(4));
        currentPath = path;
        lastError.clear();
        return true;
    } catch (const std::exception& e) {
        lastError = "Cannot save " + path + ": " + e.what();
        LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
        return false;
    }
}

bool ModuleScene::LoadScene(const std::string& path)
{
    const int previousCamera = cProps->mainCameraId;
    bool replaced = false;
    try {
        auto scene = nlohmann::ordered_json::parse(GameFiles::load(path));
        SceneFormat::validate(scene, App->game != nullptr);
        auto root = SceneFormat::instantiate(scene.at("GameObjects"), false);
        InitGameObjects(root.get());
        if (App->game || Playing()) Scripts::leave();
        RELEASE(sProps->root);
        sProps->root = root.release();
        replaced = true;
        currentPath = path;
        if (App->game || Playing()) Scripts::bind();
        lastError.clear();
        return true;
    } catch (const std::exception& e) {
        if (replaced && Playing()) {
            Stop();
            lastError = "Cannot start " + path + ": " + e.what();
            LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
            return false;
        }
        // Camera registration occurs during component construction.
        cProps->mainCameraId = previousCamera;
        for (size_t i = 0; i < cProps->gameCameras.size(); ++i)
            cProps->gameCameras[i]->isMainCamera = int(i) == previousCamera;
        lastError = "Cannot open " + path + ": " + e.what();
        LOG(LOG_TYPE::ERRO, "%s", lastError.c_str());
        return false;
    }
}

void ModuleScene::LoadSettingsData(pugi::xml_node& load)
{

}

void ModuleScene::SaveSettingsData(pugi::xml_node& save)
{

}
#pragma endregion Save & Load of Settings

bool ModuleScene::RequestBuildScene(const std::string& name)
{
    for (size_t i=0; i<included.size(); ++i)
        if (std::filesystem::path(included[i]).stem()==name || included[i]==name) return RequestBuildScene(i);
    return false;
}

void ModuleScene::Play(std::vector<std::string> scenes, const std::string& assembly)
{
    if (Playing() || sProps->loadSceneRequest) throw std::runtime_error("Wait for the scene to finish loading");
    auto data=Scripts::snapshot(sProps->root);
    SceneFormat::validate({{"GameObjects",data}},false);
    authoredPath=currentPath;
    authored=std::exchange(sProps->root,nullptr);
    cameraIndex=std::exchange(cProps->mainCameraId,-1);
    cameras.swap(cProps->gameCameras);
    included=std::move(scenes);
    try {
        sProps->root=SceneFormat::instantiate(data,false).release();
        InitGameObjects(sProps->root);
        GameTime::Play();
        Scripts::start(*App,assembly);
        Scripts::bind();
    } catch (...) { Stop(); throw; }
}

void ModuleScene::Step(float delta,bool tick)
{
    if (tick) GameTime::Tick(delta);
    Scripts::step(delta,tick);
}

void ModuleScene::Stop()
{
    Scripts::stop();
    GameTime::Stop();
    if (!authored) return;
    delete sProps->root;
    sProps->root=std::exchange(authored,nullptr);
    cProps->gameCameras.swap(cameras);
    cProps->mainCameraId=cameraIndex;
    currentPath=authoredPath;
    sProps->loadSceneRequest=false;
    sProps->scenePath.clear();
    included.clear();
}
