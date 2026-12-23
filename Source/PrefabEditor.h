#pragma once
#include <string>
class GameObject;
class ProjectFolder;
class ModuleScene;

namespace PrefabEditor
{
	void Open(const std::string& id);
	void SaveAs(GameObject& object, ProjectFolder& folder);
	void Drop(const char* item, GameObject* parent, const std::string& folder = {});
	void Inspector(GameObject& object);
	void Toolbar();
	bool Finish(ModuleScene& scene);
	void ScheduleRefresh();
	void Test(ModuleScene& scene);
}
