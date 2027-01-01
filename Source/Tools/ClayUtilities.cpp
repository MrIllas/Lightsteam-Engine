#include "ClayUtilities.h"
#define CLAY_IMPLEMENTATION
#pragma warning(push, 0)
#include "Clay/clay.h"
#pragma warning(pop)

namespace UI
{
	bool Rect::Contains(float px, float py) const
	{
		return px >= x && py >= y && px < x + w && py < y + h;
	}
	Rect Rect::Intersect(Rect other) const
	{
		float l = std::max(x, other.x), t = std::max(y, other.y);
		return {l, t, std::max(0.f, std::min(x + w, other.x + other.w) - l), std::max(0.f, std::min(y + h, other.y + other.h) - t)};
	}
	void ClayUtilities::Reset()
	{
		if (context && Clay_GetCurrentContext() == context)
			Clay_SetCurrentContext(nullptr);
		context = nullptr;
		memory.clear();
		groups.clear();
	}
	void ClayUtilities::Begin()
	{
		for (std::map<std::string, UI::ClayUtilities::Group>::iterator it = groups.begin(); it != groups.end();)
		{
			if (!it->second.used)
				it = groups.erase(it);
			else
			{
				it->second.used = false;
				++it;
			}
		}
	}
	bool ClayUtilities::ArrangeGroup(const std::string& id, Rect box, const Json& layout, float scale, std::vector<Cell>& cells)
	{
		UI::ClayUtilities::Group& group = groups[id];
		group.used = true;
		if (group.box == box && group.scale == scale && group.layout == layout && group.input == cells)
		{
			cells = group.output;
			return true;
		}
		std::vector<UI::Cell> input = cells;
		Arrange(box, layout, scale, cells);
		group.box = box;
		group.scale = scale;
		group.layout = layout;
		group.input = std::move(input);
		group.output = cells;
		return false;
	}
	static Clay_SizingAxis Axis(float size, bool grow = false, float min = 0, float max = 0)
	{
		Clay_SizingAxis a{};
		a.type = grow ? CLAY__SIZING_TYPE_GROW : CLAY__SIZING_TYPE_FIXED;
		a.size.minMax = grow ? Clay_SizingMinMax{min, max} : Clay_SizingMinMax{size, size};
		return a;
	}
	void ClayUtilities::Arrange(Rect box, const Json& layout, float scale, std::vector<Cell>& cells)
	{
		if (cells.empty() || box.w <= 0 || box.h <= 0)
			return;
		auto space = [&](const char* k)
		{
			return uint16_t(std::clamp(layout.value(k, 0.f) * scale, 0.f, 32767.f));
		};
		uint16_t gap = space("spacing"), pad = space("padding");
		if (layout.contains("columns"))
		{
			int columns = std::max(1, layout.value("columns", 1)), i = 0;
			float w = layout.value("cellWidth", 64.f) * scale, h = layout.value("cellHeight", 64.f) * scale;
			for (UI::Cell& item : cells)
			{
				item.rect = {box.x + pad + i % columns * (w + gap), box.y + pad + i / columns * (h + gap), w, h};
				++i;
			}
			return;
		}
		if (cells.size() > 16000)
			throw std::runtime_error("Use ListView for groups larger than 16000 elements");
		Clay_Dimensions dims{box.w, box.h};
		if (!context)
		{
			Clay_SetMaxElementCount(16384);
			memory.resize(Clay_MinMemorySize() + 64);
			context = Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(uint32_t(memory.size()), memory.data()), dims, {});
		}
		Clay_SetCurrentContext(static_cast<Clay_Context*>(context));
		Clay_SetLayoutDimensions(dims);
		Clay_BeginLayout();
		Clay_ElementDeclaration group{};
		group.layout.sizing = {Axis(box.w), Axis(box.h)};
		bool vertical = layout.value("direction", "Vertical") == "Vertical";
		group.layout.layoutDirection = vertical ? CLAY_TOP_TO_BOTTOM : CLAY_LEFT_TO_RIGHT;
		group.layout.padding = {pad, pad, pad, pad};
		group.layout.childGap = gap;
		std::string align = layout.value("align", "");
		if (align == "Center")
			group.layout.childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER};
		if (align == "End")
			group.layout.childAlignment = {CLAY_ALIGN_X_RIGHT, CLAY_ALIGN_Y_BOTTOM};
		bool expand = layout.value("expand", true);
		Clay__OpenElement();
		Clay__ConfigureOpenElement(group);
		uint32_t index = 0;
		for (UI::Cell& cell : cells)
		{
			Clay_ElementDeclaration item{};
			item.id = Clay_GetElementIdWithIndex(CLAY_STRING("Child"), index++);
			item.layout.sizing = {Axis(cell.rect.w, cell.growX || (vertical && expand), cell.minW, cell.maxW),
				Axis(cell.rect.h, cell.growY || (!vertical && expand), cell.minH, cell.maxH)};
			Clay__OpenElement();
			Clay__ConfigureOpenElement(item);
			Clay__CloseElement();
		}
		Clay__CloseElement();
		Clay_EndLayout();
		index = 0;
		for (UI::Cell& cell : cells)
		{
			Clay_BoundingBox b = Clay_GetElementData(Clay_GetElementIdWithIndex(CLAY_STRING("Child"), index++)).boundingBox;
			cell.rect = {box.x + b.x, box.y + b.y, b.width, b.height};
		}
	}
} // namespace UI
