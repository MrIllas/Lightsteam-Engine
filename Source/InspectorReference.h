#pragma once
#include "InspectorGrid.h"
#include "ObjectPicker.h"
#include <unordered_set>

class CameraAsset;
class GameObject;

namespace Inspector
{
	// The Scene only supplies node IDs. The originating field resolves and commits
	// the choice, so a hidden field or changed selection cannot receive a late edit.
	class ReferencePick
	{
	public:
		bool Active() const;
		bool Cancelled() const;
		void Cancel();
		bool Compatible(const GameObject& node) const;
		void Choose(GameObject* node);
		bool Multiple() const;
		void Finish();
		void Point(GameObject* node, bool hovered);
		std::string Highlight() const;
		// Outlines the node in the Scene while a control for it is hovered.
		void Show(const std::string& node);
		std::string locate;

	private:
		friend class NodeField;
		unsigned field = 0;
		uint64_t revision = 0, generation = 0;
		int seen = -1, cancelled = -1, highlighted = -1;
		bool batch = false, finish = false;
		std::string candidate, highlight, dropped;
		std::unordered_set<std::string> compatible;
		std::vector<std::string> choices;
	};

	struct FieldOptions
	{
		const char* empty = "None";
		// Whether the user can choose to leave the field empty.
		bool optional = true;
		// Hands over one choice at the end. For fields that add or load something.
		bool deferred = false;
		std::string title;
		std::vector<PickerItem> builtin;
		std::function<bool(Resource&)> filter;
		// Replaces the assets of the type or the nodes of the scene.
		std::function<std::vector<PickerItem>()> items;
	};

	// Reference fields. Double-click the name to find it, use the button to choose, or drop an item on the field.
	bool AssetField(const char* label, std::string& id, RESOURCE_TYPE type, bool mixed = false, const FieldOptions& options = {});
	bool SceneField(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type,
		bool mixed = false, const FieldOptions& options = {});
	bool CollectionField(Json& value, const Json& objects, const Json& element);
	// A button that picks an asset, or takes one that is dropped on it. Returns the ID once.
	std::string AssetButton(const char* label, RESOURCE_TYPE type, const FieldOptions& options = {});
	// An asset button for .lsanim files.
	std::string ClipButton(const char* label);

	PickerItem NodeItem(const GameObject& node);
	// The nodes that a joint of these owners can connect to.
	std::vector<PickerItem> JointTargets(const std::vector<std::string>& owners);

	// Shows the settings at once. Writes the file when the user accepts the choice.
	void StoreSettings(CameraAsset& asset, const Json& settings);
}
