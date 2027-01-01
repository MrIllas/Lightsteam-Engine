#pragma once
#include <functional>
#include <memory>
#include <string>
#include "Tools/NlohmannUtilities.h"
#include <vector>
class GameObject;
class ProjectFolder;
class ModuleScene;

namespace PrefabEditor
{
	struct Session
	{
		struct Isolation
		{
			std::string asset, path, selection, original;
			nlohmann::ordered_json scene, saved;
			std::vector<nlohmann::ordered_json> undo;
			size_t cursor = 0;
			int lastInput = 0; // The frame of the last possible edit.
			double checked = 0;
			bool dirty = false;
		} edit;
		struct SaveDialog
		{
			std::string root, folder, name;
			bool request = false;
		} dialog;

		std::function<void(ModuleScene&)> pending;
		std::string error;
		bool refreshNeeded = false;
		bool sceneReplaced = false;
	};

	void Open(const std::string& id);
	void RequestSave();
	void CreateAsset(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name);
	std::unique_ptr<GameObject> Instantiate(ModuleScene& scene, const std::string& id, const std::string& parent);
	void ApplyAsset(ModuleScene& scene, const std::string& root);
	nlohmann::ordered_json ReadAsset(ModuleScene& scene, const std::string& id);
	std::string SourceRevision(const std::string& id, const nlohmann::ordered_json& source);
	void EditAsset(ModuleScene& scene, const std::string& id, const std::string& revision,
		const std::function<void(GameObject&)>& edit);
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
	std::string CurrentPath();
	bool Unsaved(ModuleScene& scene);
	bool SaveForClose(ModuleScene& scene, std::string& message);
	void DiscardForClose(ModuleScene& scene);
}
