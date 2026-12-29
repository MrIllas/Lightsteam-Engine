#pragma once
#include "InspectorGrid.h"

class WindowLibrary;
enum class RESOURCE_TYPE;

namespace Inspector
{
	class ReferencePicker
	{
	public:
		WindowLibrary* library = nullptr;
		bool Asset(const char* label, std::string& id, RESOURCE_TYPE type, bool mixed = false);
		bool Scene(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type, bool mixed = false);

	private:
		std::string search;
		std::string droppedNode;
	};
}
