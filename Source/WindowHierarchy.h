#pragma once
#include "Window.h"
#include "EditorHierarchy.h"
#include <functional>

struct SceneProperties;
class ModuleEditor;

class WindowHierarchy : public Window
{
	friend struct EmberCapture;
	friend class CommandPalette;
public:
	WindowHierarchy(bool enabled = false);
	void Start() override;
	void Update() override;
	void Reveal(GameObject* object);
	void SceneActions(ModuleEditor& editor, bool menu);
	std::function<bool()> sceneDirty;
	std::function<void(GameObject*)> createEmber;

private:
	struct Row
	{
		GameObject* object;
		std::string folder, key, label;
		int parent, depth, color;
		bool branch, match = true, visible = false;
	};

	void Build(GameObject* object, int parent, int depth, int color);
	void Toolbar();
	void ComponentFilter();
	bool MatchesComponent(const Row& row) const;
	void DrawRow(int index);
	void Select(int index, bool toggle, bool range);
	void Drag(int index);
	void OrderFolders(int target, bool below, const std::string& movedFolder, const std::vector<GameObject*>& moved);
	void Menu(const Row& row);
	void CreateMenu(GameObject* parent, const std::string& folder = {});
	struct Creation
	{
		const char* group;
		std::string name;
		std::function<void(GameObject*)> create;
	};
	const std::vector<Creation>& Creations();
	std::vector<Creation> creations;
	void Commands(const Row& row, bool menu);
	void FinishCommands();
	void FolderColor(const Row& row);
	void Rename(const Row& row);
	void Group(const Row& row, bool selection);
	void Copy(bool cut);
	void Paste(GameObject* parent, const std::string& folder);
	void Remove(bool contents, const Row& row);
	void Toggle(EditorHierarchy::Keys& keys, const std::string& key);
	void Marquee();

	SceneProperties* scene = nullptr;
	EditorHierarchy* tree = nullptr;
	std::vector<Row> rows;
	std::string search, context, anchor, rename, draft, selectedFolder, previous, reveal;
	std::string copiedScene;
	EditorHierarchy::Json clipboard;
	std::vector<std::string> cutIds;
	std::function<void()> pending;
	int filter = 0;
	std::string filterQuery, filterKind;
	bool startRename = false, marquee = false, save = false;
	ImVec2 origin = {};
	EditorHierarchy::Keys initial;
};
