#pragma once
#include "InspectorGrid.h"
#include <unordered_set>

class WindowLibrary;
class GameObject;
enum class RESOURCE_TYPE;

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
		std::string locate;

	private:
		friend class ReferencePicker;
		unsigned field = 0;
		uint64_t revision = 0, generation = 0;
		int seen = -1, cancelled = -1, highlighted = -1;
		bool batch = false, finish = false;
		std::string candidate, highlight;
		std::unordered_set<std::string> compatible;
		std::vector<std::string> choices;
	};

	class ReferencePicker
	{
	public:
		WindowLibrary* library = nullptr;
		bool Asset(const char* label, std::string& id, RESOURCE_TYPE type, bool mixed = false);
		bool Scene(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type, bool mixed = false);
		bool Collection(Json& value, const Json& objects, const Json& element);

	private:
		bool SceneField(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type,
						bool mixed, Json* collection);
		std::string search;
		std::string droppedNode;
	};
}
