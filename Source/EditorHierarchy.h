#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <vector>
#include "Nlohmann/json.hpp"

class GameObject;

class EditorHierarchy
{
public:
	using Json = nlohmann::ordered_json;
	using Keys = std::set<std::string>;
	static constexpr int palette[] = {
		0x5599ea, 0x4cc4b6, 0x8dbb60, 0xe7be55, 0xea8a56, 0xd96870, 0xd671b4, 0x9775e2, 0x8294aa
	};

	void Sync(GameObject* root);
	void Close();
	void Save() const;
	void SaveColors() const;
	bool Hidden(GameObject* object) const;
	bool Locked(GameObject* object) const;
	bool Protected(GameObject* object) const;
	bool Inherited(GameObject* owner, std::string folder, const Keys& keys) const;
	static const Json& Folders(GameObject* owner);
	static std::string Folder(GameObject* object);
	static std::string Key(GameObject* owner, const std::string& folder);
	static bool Contains(GameObject* owner, std::string folder, const std::string& ancestor);
	static std::string UniqueName(GameObject* parent, std::string name);
	static std::string AddFolder(GameObject* owner, const std::string& parent, const std::string& name, int color = -1);
	static void Assign(GameObject* object, const std::string& folder);
	static void Dissolve(GameObject* owner, const std::string& folder);
	static std::vector<GameObject*> Selection(bool rootsOnly = false);
	static bool Move(const std::vector<GameObject*>& objects, GameObject* parent, const std::string& folder, GameObject* before,
		bool keepSiblingFolders = false);
	static void Focus();
	static void FocusObjects(const std::vector<GameObject*>& objects);

	std::vector<int> savedColors;
	Keys hidden, locked, collapsed;
private:
	std::filesystem::path file, colorFile;
	std::string scene;
};
