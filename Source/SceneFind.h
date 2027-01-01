#pragma once

#include "Tools/ImGuiUtilities.h"
#include <map>
#include <set>
#include <vector>

class GameObject;
class ModuleEditor;
class SceneSettings;

// A view of the current selection. Only UUIDs survive a frame or a scene change.
class SceneFind
{
public:
	bool IsOpen() const;
	void Toggle();
	void Open();
	void Close();
	void Reveal(GameObject* node);
	void Rename(GameObject* node);
	bool Breadcrumb(const ImRect& available, bool input);
	bool Draw(ModuleEditor& editor, SceneSettings& settings, bool input);

private:
	enum class Kind
	{
		Both,
		Spatial,
		NonSpatial
	};

	struct View
	{
		std::string root, query, type, cursor;
		int component = 0;
		Kind kind = Kind::Both;
		float scroll = 0;
		bool Filtered() const;
	};

	struct Branch
	{
		std::set<std::string> expanded;
		bool collapsed = false;
	};

	struct Row
	{
		GameObject* node;
		int depth;
		bool matches, shown;
		bool extra = false;
	};

	GameObject* Scope();
	void Navigate(GameObject* node);
	void Back(GameObject* root);
	void ResetSearch();
	void Build(GameObject* root);
	void Search(GameObject* root);
	void DrawRows(SceneSettings& settings);
	void DrawRow(int index, SceneSettings& settings);
	void Select(int index, bool context, bool enter);
	// Stay on the current level while the node picked in the list remains the only selection.
	bool StaysOnLevel() const;
	void Keys(ModuleEditor& editor);
	bool Expanded(const Row& row) const;
	void Expand(const Row& row, bool expand);
	void Drop(GameObject* target, bool insert, bool collapsed);
	void Drag(const Row& row);
	void StartRename(GameObject* node);
	void EditName(GameObject* node);

	bool open = false, focus = false, picking = false, restoreScroll = false, scrollToCursor = false;
	bool holding = false, browsing = false, focusRename = false, entering = false, wantContext = false;
	uint64_t generation = 0;
	std::string sceneId, anchor, picked, filterQuery, rename, draft, draggingOver;
	double dragTime = 0;
	int dragFrame = -1;
	ImRect bounds;
	View view, beforePick;
	std::map<std::string, Branch> branches;
	std::vector<View> history;
	std::vector<Row> rows;
	int spatial = 0, nonSpatial = 0;
};
