#pragma once
#include <functional>
#include <string>
#include "JsonUtils.h"
#include <vector>
class GameObject;
class ProjectFolder;
class ModuleScene;

namespace PrefabEditor
{
	void Open(const std::string& id);
	void RequestSave();
	void CreateAsset(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name);
	void SaveAs(GameObject& object, ProjectFolder& folder);
	void Drop(const char* item, GameObject* parent, const std::string& folder = {}, std::function<void(GameObject&)> place = {});
	void Inspector(GameObject& object);
	struct Inheritance
	{
		std::string root, path;
		nlohmann::ordered_json source, local;
	};
	std::vector<Inheritance> Sources(GameObject& object);
	bool Property(const std::vector<Inheritance>& sources, const std::vector<std::string>& keys, bool menu);
	void Toolbar(float reserve = 0);
	bool Finish(ModuleScene& scene);
	void ScheduleRefresh();
}
