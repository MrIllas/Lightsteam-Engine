#define IMGUI_DEFINE_MATH_OPERATORS
#include "AddMenu.h"
#include "InspectorGrid.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace
{
	constexpr const char* popupId = "##AddMenu";
	constexpr float slideSeconds = .15f;

	std::string ParentPage(const std::string& path)
	{
		const size_t slash = path.rfind('/');
		return slash == std::string::npos ? "" : path.substr(0, slash);
	}

	std::string PageName(const std::string& path)
	{
		return path.substr(path.rfind('/') + 1);
	}

	bool EnterPressed()
	{
		return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
	}
}

bool AddMenu::Button(const char* label, float width)
{
	const bool pressed = ImGui::Button(label, {width, 0});
	button = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
	if (pressed)
		Open();
	return pressed;
}

bool AddMenu::TabButton(const ImGuiTabBar& bar)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	float end = 0;
	for (const ImGuiTabItem& tab : bar.Tabs)
	{
		if (tab.Window)
			end = ImMax(end, tab.Offset + tab.Width - bar.ScrollingAnim);
	}
	const float width = ImGui::CalcTextSize("+").x + 2 * style.FramePadding.x;
	const bool pressed = ImGui::WindowTabButton("##AddPanel", "", "+", end + style.ItemInnerSpacing.x + width);
	button = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
	ImGui::SetItemTooltip("Add a panel here");
	return pressed;
}

void AddMenu::Open()
{
	search.clear();
	page.clear();
	previous.clear();
	selected.clear();
	slide = 1;
	resetScroll = true;
	ImGui::OpenPopup(popupId);
}

void AddMenu::Place() const
{
	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	const ImRect area(viewport->WorkPos, viewport->WorkPos + viewport->WorkSize);
	const float font = ImGui::GetFontSize();
	const float preferred = 24 * font;
	const float below = area.Max.y - button.Max.y;
	const float above = button.Min.y - area.Min.y;
	const bool upwards = below < preferred && above > below;
	const float height = ImClamp(upwards ? above : below, 8 * font, preferred);
	const float width = ImMin(ImMax(button.GetWidth(), 18 * font), area.GetWidth());
	const float x = ImMax(area.Min.x, ImMin(button.Min.x, area.Max.x - width));
	ImGui::SetNextWindowPos({x, upwards ? button.Min.y - height : button.Max.y});
	ImGui::SetNextWindowSize({width, height});
}

void AddMenu::Draw(const std::function<Entries()>& collect)
{
	if (!ImGui::IsPopupOpen(popupId))
		return;
	Place();
	if (!ImGui::BeginPopup(popupId))
		return;
	const Entries entries = collect();
	const bool appearing = ImGui::IsWindowAppearing();
	const bool wasEmpty = search.empty();
	const bool form = wasEmpty && Form(entries, page);
	if (!form && (appearing || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0))))
		ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(-FLT_MIN);
	if (ImGui::SearchField("##Search", &search))
	{
		if (form)
			page.clear();
		selected.clear();
		slide = 1;
		resetScroll = true;
	}

	const bool navigate = !form && !appearing;
	const bool back = navigate && wasEmpty && search.empty() && !page.empty() &&
		(ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false));
	if (back)
		Back();

	const std::string path = page;
	std::vector<Row> rows;
	if (!form || !search.empty())
		rows = search.empty() ? Rows(entries, page) : Matches(entries);
	// The key that opened the menu must not also choose its first entry.
	const Entry* chosen = navigate && !back ? Navigate(rows) : nullptr;
	if (page != path)
		rows = Rows(entries, page);
	bool finished = false;
	const Entry* clicked = DrawPages(entries, rows, finished);
	if (clicked)
		chosen = clicked;
	if (chosen || finished || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	if (chosen)
		chosen->add();
}

const AddMenu::Entry* AddMenu::Form(const Entries& entries, const std::string& path) const
{
	const Entries::const_iterator found = std::ranges::find_if(entries, [&path](const Entry& entry)
	{
		return entry.form && entry.name == path;
	});
	return found == entries.end() ? nullptr : &*found;
}

std::vector<AddMenu::Row> AddMenu::Rows(const Entries& entries, const std::string& path) const
{
	std::vector<Row> rows;
	const std::string prefix = path.empty() ? "" : path + "/";
	for (const Entry& entry : entries)
	{
		if (entry.category == path)
		{
			rows.push_back({entry.form ? entry.name : entry.id, entry.name, entry.icon, &entry, bool(entry.form)});
			continue;
		}
		if (!entry.category.starts_with(prefix))
			continue;
		const std::string category = entry.category.substr(0, entry.category.find('/', prefix.size()));
		if (std::ranges::find(rows, category, &Row::key) != rows.end())
			continue;
		rows.push_back({category, PageName(category), "Hierarchy.folder", nullptr, true});
	}
	std::ranges::stable_sort(rows, [](const Row& a, const Row& b)
	{
		const bool firstForm = a.page && a.entry;
		const bool secondForm = b.page && b.entry;
		if (firstForm != secondForm)
			return secondForm;
		return ImStricmp(a.name.c_str(), b.name.c_str()) < 0;
	});
	return rows;
}

std::vector<AddMenu::Row> AddMenu::Matches(const Entries& entries) const
{
	std::vector<Row> rows;
	for (const Entry& entry : entries)
	{
		if (!entry.form && !Inspector::Match(entry.name + " " + entry.category, search))
			continue;
		rows.push_back({entry.form ? entry.name : entry.id, entry.name, entry.icon, &entry, bool(entry.form)});
	}
	// Names that start with the search come first. Forms accept any text, so they stay last.
	const std::function<int(const Row&)> rank = [this](const Row& row)
	{
		if (row.page)
			return 2;
		return ImStrnicmp(row.name.c_str(), search.c_str(), search.size()) == 0 ? 0 : 1;
	};
	std::ranges::stable_sort(rows, [&rank](const Row& a, const Row& b)
	{
		const int first = rank(a);
		const int second = rank(b);
		if (first != second)
			return first < second;
		return ImStricmp(a.name.c_str(), b.name.c_str()) < 0;
	});
	return rows;
}

const AddMenu::Entry* AddMenu::Navigate(const std::vector<Row>& rows)
{
	if (rows.empty())
		return nullptr;
	const std::vector<Row>::const_iterator found = std::ranges::find(rows, selected, &Row::key);
	int index = found == rows.end() ? 0 : int(found - rows.begin());
	const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
	const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow);
	if (down)
		++index;
	if (up)
		--index;
	index = ImClamp(index, 0, int(rows.size()) - 1);
	if (down || up)
		reveal = true;

	const Row& row = rows[index];
	selected = row.key;
	const bool enter = EnterPressed();
	const bool right = search.empty() && row.page && ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
	return enter || right ? Activate(row) : nullptr;
}

const AddMenu::Entry* AddMenu::Activate(const Row& row)
{
	if (!row.page)
		return row.entry->unavailable.empty() ? row.entry : nullptr;
	const bool form = row.entry != nullptr;
	query = std::exchange(search, {});
	previous = std::exchange(page, row.key);
	selected.clear();
	forward = true;
	resetScroll = true;
	openingForm = form;
	// Focusing a text field scrolls it into view, so a form can't start outside the menu.
	slide = form ? 1.f : 0.f;
	return nullptr;
}

void AddMenu::Back()
{
	previous = page;
	selected = page;
	page = ParentPage(page);
	forward = false;
	reveal = true;
	slide = 0;
}

const AddMenu::Entry* AddMenu::DrawPages(const Entries& entries, const std::vector<Row>& rows, bool& finished)
{
	const Entry* chosen = nullptr;
	constexpr ImGuiWindowFlags fixed = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	if (!ImGui::BeginChild("##Pages", {0, 0}, ImGuiChildFlags_None, fixed))
	{
		ImGui::EndChild();
		return chosen;
	}
	const ImVec2 size = ImGui::GetContentRegionAvail();
	slide = ImMin(1.f, slide + ImGui::GetIO().DeltaTime / slideSeconds);
	const float remaining = (1 - slide) * (1 - slide) * size.x;
	const float direction = forward ? 1.f : -1.f;
	if (slide < 1)
	{
		ImGui::SetCursorPos({direction * (remaining - size.x), 0});
		if (ImGui::BeginChild(("##Page/" + previous).c_str(), size, ImGuiChildFlags_None, fixed | ImGuiWindowFlags_NoInputs))
		{
			if (!previous.empty())
				DrawBackButton(PageName(previous));
			if (!Form(entries, previous))
				DrawRows(Rows(entries, previous), false);
		}
		ImGui::EndChild();
	}

	const bool searching = !search.empty();
	const std::string path = page;
	ImGui::SetCursorPos({direction * remaining, 0});
	if (ImGui::BeginChild(searching ? "##Matches" : ("##Page/" + path).c_str(), size, ImGuiChildFlags_None, fixed))
	{
		const Entry* form = searching ? nullptr : Form(entries, path);
		if (!searching && !path.empty())
			DrawBackButton(PageName(path));
		if (form)
		{
			ImGui::Spacing();
			finished = form->form(query, std::exchange(openingForm, false));
		}
		else
			chosen = DrawRows(rows, true);
	}
	ImGui::EndChild();
	ImGui::EndChild();
	return chosen;
}

void AddMenu::DrawBackButton(const std::string& name)
{
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight());
	const ImVec2 padding = ImGui::GetStyle().FramePadding;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const bool pressed = ImGui::InvisibleButton("##Back", size);
	const bool hovered = ImGui::IsItemHovered();
	draw->AddRectFilled(start, start + size, ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_TableHeaderBg));
	const float text = ImGui::CalcTextSize(name.c_str()).x;
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
	draw->AddText(start + ImVec2(ImTrunc((size.x - text) * .5f), padding.y), color, name.c_str());
	ImGui::RenderArrow(draw, start + padding, color, ImGuiDir_Left);
	if (pressed)
		Back();
}

const AddMenu::Entry* AddMenu::DrawRows(const std::vector<Row>& rows, bool current)
{
	std::optional<Row> pressed;
	if (ImGui::BeginChild("##List"))
	{
		if (current && std::exchange(resetScroll, false))
			ImGui::SetScrollY(0);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
		ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
		for (const Row& row : rows)
		{
			ImGui::PushID(row.key.c_str());
			if (DrawRow(row))
				pressed = row;
			const ImVec2 movement = ImGui::GetIO().MouseDelta;
			if (ImGui::IsItemHovered() && (movement.x != 0 || movement.y != 0))
				selected = row.key;
			if (current && reveal && selected == row.key)
			{
				ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
				reveal = false;
			}
			ImGui::PopID();
		}
		ImGui::PopItemFlag();
		ImGui::PopStyleVar();
		if (rows.empty())
			ImGui::TextDisabled("No matches");
	}
	ImGui::EndChild();
	return pressed ? Activate(*pressed) : nullptr;
}

bool AddMenu::DrawRow(const Row& row) const
{
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const float height = ImGui::GetFrameHeight();
	const float font = ImGui::GetFontSize();
	const ImVec2 padding = ImGui::GetStyle().FramePadding;
	const bool unavailable = row.entry && !row.entry->unavailable.empty();
	ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
	const bool pressed = ImGui::Selectable("##Row", selected == row.key, ImGuiSelectableFlags_NoAutoClosePopups, {0, height});
	ImGui::PopStyleColor();
	const ImU32 color = ImGui::GetColorU32(unavailable ? ImGuiCol_TextDisabled : ImGuiCol_Text);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	float x = start.x + padding.x;
	const float y = start.y + padding.y;
	if (const ImTextureID icon = ImGui::GetLabelIcon(row.icon))
	{
		draw->AddImage(icon, {x, y}, {x + font, y + font}, {0, 0}, {1, 1}, color);
		x += font + ImGui::GetStyle().ItemInnerSpacing.x;
	}
	float right = start.x + width - padding.x;
	if (row.page)
	{
		right -= font;
		ImGui::RenderArrow(draw, {right, y}, color, ImGuiDir_Right, .8f);
	}
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::RenderTextEllipsis(draw, {x, y}, {right, start.y + height}, right, row.name.c_str(), nullptr, nullptr);
	ImGui::PopStyleColor();
	if (!row.entry)
		return pressed;

	std::string tip = row.entry->tip;
	if (unavailable)
		tip += (tip.empty() ? "" : "\n") + row.entry->unavailable;
	if (!tip.empty())
		ImGui::SetItemTooltip("%s", tip.c_str());
	return pressed;
}
