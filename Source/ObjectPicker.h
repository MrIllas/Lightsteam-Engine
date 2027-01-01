#pragma once
#include "AssetGrid.h"
#include "Tools/NlohmannUtilities.h"
#include "LibraryTile.h"
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class LibraryThumbnails;
class WindowLibrary;
namespace pugi
{
	class xml_node;
}

namespace Inspector
{
	// An asset, a node, a component or a built-in value that a reference can hold.
	struct PickerItem
	{
		std::string id, name, path;
		std::string node; // The node to highlight in the Scene.
		ImU32 color = 0; // Fills the picture of a built-in value.
		bool special = false; // Comes before the other results.
	};

	struct PickerRequest
	{
		std::string title;
		std::vector<PickerItem> items;
		// Lists the items again after the assets or the scene change.
		std::function<std::vector<PickerItem>()> refresh;
		RESOURCE_TYPE type = RESOURCE_TYPE::UNKNOWN;
		bool scene = false;
		bool anyType = false;
		// Hands over one choice at the end. For fields that add or load something.
		bool deferred = false;
	};

	// The window that reference fields share. It never writes a value itself. The field that
	// opened it takes the choice while it is drawn, so a hidden field cannot receive a late edit.
	class ObjectPicker
	{
	public:
		using Json = nlohmann::ordered_json;

		// Tells apart fields that are drawn in the same place for different objects.
		class Subject
		{
		public:
			explicit Subject(const std::string& id);
			~Subject();
			Subject(const Subject&) = delete;
			Subject& operator=(const Subject&) = delete;

		private:
			ImGuiID previous;
		};

		static ObjectPicker& Instance();

		// The ID of the field that is drawn next.
		static ImGuiID Field(const char* label);
		void Open(ImGuiID field, PickerRequest request, const std::optional<std::string>& current);
		bool IsOpen(ImGuiID field) const;
		bool IsOpen() const;
		// Call each frame that the field is drawn. Returns whether the field has a new value.
		bool Take(ImGuiID field, std::string& id, bool mixed);
		// The field got its value in another way, such as a drop.
		void Follow(ImGuiID field, const std::string& id);

		// For fields that change more than their own value. Call Watch before them and Restore after them.
		void Watch();
		// Whether a field opened the picker since Watch. Use it when the state is slow to build.
		bool Opened() const;
		// Keeps the state when the picker opens. Returns true with that state when the user cancels.
		bool Restore(Json& state);

		// A choice is in use, but the user can still cancel it. Files and history wait for this.
		bool Trying() const;
		bool Cancelling() const;
		// Runs once the user accepts or cancels, or at once when no choice is being tried.
		void WhenDone(const std::string& key, std::function<void()> finish);

		// Closes the picker with the current choice.
		void Accept();
		// Accepts and then runs the next action. Runs it at once when the picker is closed.
		void Finish(std::function<void()> next);
		void Cancel();
		bool HasFocus() const;
		bool IsSearching() const;

		// Call before the other windows, so that they do not see the key.
		void HandleEscape();
		// Call after the fields.
		void Draw();
		void LoadSettings(const pugi::xml_node& settings);
		void SaveSettings(pugi::xml_node settings) const;

		WindowLibrary* library = nullptr;
		LibraryThumbnails* thumbnails = nullptr;
		// Records the visit as one step in the history.
		std::function<void()> record;

	private:
		enum class Closing
		{
			No,
			Accept,
			Cancel
		};
		enum class Event
		{
			None,
			Opened,
			Cancelled
		};

		bool Current() const;
		void End();
		void Refresh();
		void Filter();
		void Choose(const PickerItem& item);
		void DrawSearch();
		void DrawFooter();
		bool DrawResults();
		bool DrawTile(int index);
		void DrawPicture(const PickerItem& item, ImVec2 position, bool hovered) const;
		int SelectedIndex() const;
		bool MoveSelection();
		AssetGrid& View();

		static ImGuiID subject;

		const ImGuiContext* context = nullptr;
		ImGuiID field = 0;
		PickerRequest request;
		Closing closing = Closing::No;
		Event event = Event::None;
		std::optional<std::string> selected, original, pending;
		Json state;
		std::map<std::string, std::function<void()>> finishing;
		std::function<void()> next;
		bool touched = false, focus = false, hadFocus = false, popupOpen = false;
		bool reveal = false, scrollToTop = false;
		int seen = -1;
		uint64_t assets = 0, generation = 0;
		bool playing = false;
		ImVec2 anchor;

		std::string search;
		int typeFilter = 0;
		std::vector<int> results;
		AssetGrid view, list;
	};
}
