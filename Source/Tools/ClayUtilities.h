#pragma once
#include "../ComponentUI.h"
#include <vector>

namespace UI
{
	struct Rect
	{
		float x = 0, y = 0, w = 0, h = 0;
		bool operator==(const Rect&) const = default;
		bool Contains(float px, float py) const;
		Rect Intersect(Rect other) const;
	};
	struct Cell
	{
		bool operator==(const Cell&) const = default;
		Rect rect;
		float minW = 0, minH = 0, maxW = 0, maxH = 0;
		bool growX = false, growY = false;
	};
	class ClayUtilities
	{
	  public:
		void Begin();
		bool ArrangeGroup(const std::string& id, Rect box, const Json& layout, float scale, std::vector<Cell>& cells);
		void Arrange(Rect box, const Json& layout, float scale, std::vector<Cell>& cells);
		void Reset();

	  private:
		struct Group
		{
			Rect box;
			Json layout;
			float scale = 0;
			std::vector<Cell> input, output;
			bool used = false;
		};
		std::map<std::string, Group> groups;
		std::vector<char> memory;
		void* context = nullptr;
	};
} // namespace UI
