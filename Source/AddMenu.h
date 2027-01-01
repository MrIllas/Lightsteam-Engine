#pragma once

#include "Tools/ImGuiUtilities.h"

#include <functional>
#include <string>
#include <vector>

// A searchable popup below its button that lists what can be added, with one page for each category.
class AddMenu
{
public:
	struct Entry
	{
		std::string id, name;
		// Nested categories are separated by a slash. The first page shows entries without one.
		std::string category;
		const char* icon = "";
		std::string tip;
		// Why the entry is greyed out, or empty when it can be added.
		std::string unavailable;
		std::function<void()> add;
		// Draws a page of its own instead of adding at once. Returns whether the menu can close.
		std::function<bool(const std::string& query, bool opening)> form;
	};
	using Entries = std::vector<Entry>;

	// Call Button, Open and Draw with the same ImGui ID stack.
	bool Button(const char* label, float width = 0);
	// Draws a + after the last tab. Call it between BeginWindowTabBar and DockNodeEndAmendTabBar.
	// The popup belongs to the window, so call Open after them when this returns true.
	bool TabButton(const ImGuiTabBar& bar);
	void Open();
	void Draw(const std::function<Entries()>& collect);

private:
	struct Row
	{
		std::string key, name;
		const char* icon;
		const Entry* entry;
		bool page;
	};

	void Place() const;
	std::vector<Row> Rows(const Entries& entries, const std::string& path) const;
	std::vector<Row> Matches(const Entries& entries) const;
	const Entry* Form(const Entries& entries, const std::string& path) const;
	const Entry* Navigate(const std::vector<Row>& rows);
	const Entry* Activate(const Row& row);
	void Back();
	const Entry* DrawPages(const Entries& entries, const std::vector<Row>& rows, bool& finished);
	// The name of the open category. A click returns to the page before it.
	void DrawBackButton(const std::string& name);
	const Entry* DrawRows(const std::vector<Row>& rows, bool current);
	bool DrawRow(const Row& row) const;

	ImRect button;
	std::string search, query;
	std::string page, previous, selected;
	float slide = 1;
	bool forward = true, reveal = false, resetScroll = false, openingForm = false;
};
