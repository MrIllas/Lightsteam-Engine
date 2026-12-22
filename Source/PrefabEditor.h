#pragma once
#include <string>
class GameObject;
class ProjectFolder;
class ModuleScene;

namespace PrefabEditor {
    void open(const std::string& id);
    void saveAs(GameObject& object, ProjectFolder& folder);
    void drop(const char* item, GameObject* parent);
    void inspector(GameObject& object);
    void toolbar();
    bool finish(ModuleScene& scene);
    void scheduleRefresh();
    void test(ModuleScene& scene);
}
