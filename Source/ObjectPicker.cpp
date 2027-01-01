#define IMGUI_DEFINE_MATH_OPERATORS
#include "ObjectPicker.h"
#include "Tools/ImGuiUtilities.h"
#include "InspectorGrid.h"
#include "LibraryThumbnails.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include "misc/cpp/imgui_stdlib.h"
#include "PugiXml/src/pugixml.hpp"
#include <algorithm>
#include <utility>

namespace Inspector
{
	namespace
	{
		constexpr const char* windowId = "###ObjectPicker";

		void DrawClipped(const std::string& text, ImVec2 min, ImVec2 max, ImGuiCol color)
		{
			if (max.x <= min.x)
				return;
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
			ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), min, max, max.x, text.c_str(), nullptr, nullptr);
			ImGui::PopStyleColor();
		}
	}

	ImGuiID ObjectPicker::subject = 0;

	ObjectPicker::Subject::Subject(const std::string& id) : previous(subject)
	{
		subject = ImHashStr(id.c_str(), id.size(), previous);
	}

	ObjectPicker::Subject::~Subject()
	{
		subject = previous;
	}

	ObjectPicker& ObjectPicker::Instance()
	{
		return EditorProperties::Instance()->objectPicker;
	}

	ImGuiID ObjectPicker::Field(const char* label)
	{
		return ImHashData(&subject, sizeof(subject), ImGui::GetID(label));
	}

	void ObjectPicker::Open(ImGuiID source, PickerRequest next, const std::optional<std::string>& current)
	{
		if (field)
			End();
		context = ImGui::GetCurrentContext();
		field = source;
		request = std::move(next);
		selected = original = current;
		event = Event::Opened;
		focus = reveal = true;
		hadFocus = false;
		seen = ImGui::GetFrameCount();
		assets = Resource::Changes();
		generation = ScriptUI::Scene().generation;
		playing = ScriptUI::Scene().Playing();
		anchor = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y};
		search.clear();
		typeFilter = 0;
		list.SetZoom(0);
		view.columns = list.columns = 0;
		Filter();
	}

	bool ObjectPicker::IsOpen(ImGuiID source) const
	{
		return IsOpen() && field == source && context == ImGui::GetCurrentContext();
	}

	bool ObjectPicker::IsOpen() const
	{
		return field && closing == Closing::No;
	}

	bool ObjectPicker::Current() const
	{
		const ModuleScene& scene = ScriptUI::Scene();
		return playing == scene.Playing() && generation == scene.generation;
	}

	bool ObjectPicker::Take(ImGuiID source, std::string& id, bool mixed)
	{
		// A capture draws the same fields in a context of its own.
		if (field != source || context != ImGui::GetCurrentContext() || !Current())
			return false;
		if (context->CurrentItemFlags & ImGuiItemFlags_Disabled)
			return false;
		seen = ImGui::GetFrameCount();
		if (pending)
		{
			id = *pending;
			pending.reset();
			if (closing == Closing::Cancel)
				event = Event::Cancelled;
			return true;
		}
		// The field may have refused the choice.
		if (!mixed && !request.deferred && selected != id)
			selected = id;
		return false;
	}

	void ObjectPicker::Follow(ImGuiID source, const std::string& id)
	{
		if (!IsOpen(source) || request.deferred)
			return;
		selected = id;
		pending.reset();
		touched = reveal = true;
	}

	void ObjectPicker::Watch()
	{
		event = Event::None;
	}

	bool ObjectPicker::Opened() const
	{
		return event == Event::Opened;
	}

	bool ObjectPicker::Restore(Json& value)
	{
		if (event == Event::Opened)
			state = value;
		if (event != Event::Cancelled || state.is_null())
			return false;
		value = state;
		return true;
	}

	bool ObjectPicker::Trying() const
	{
		return field && touched && !request.deferred;
	}

	bool ObjectPicker::Cancelling() const
	{
		return field && closing == Closing::Cancel;
	}

	void ObjectPicker::WhenDone(const std::string& key, std::function<void()> finish)
	{
		if (Trying())
			finishing[key] = std::move(finish);
		else
			finish();
	}

	void ObjectPicker::Accept()
	{
		if (!IsOpen())
			return;
		closing = Closing::Accept;
		if (request.deferred && touched)
			pending = selected;
		if (!pending)
			End();
	}

	void ObjectPicker::Finish(std::function<void()> action)
	{
		if (!field)
		{
			action();
			return;
		}
		next = std::move(action);
		if (IsOpen())
			Accept();
	}

	void ObjectPicker::Cancel()
	{
		if (!IsOpen())
			return;
		closing = Closing::Cancel;
		pending.reset();
		if (!Trying())
		{
			End();
			return;
		}
		// Watch and Restore bring back the values of a mixed field.
		pending = original.value_or("");
	}

	void ObjectPicker::End()
	{
		const bool tried = Trying();
		const std::map<std::string, std::function<void()>> callbacks = std::exchange(finishing, {});
		const std::function<void()> action = std::exchange(next, nullptr);
		field = 0;
		request = {};
		closing = Closing::No;
		selected.reset();
		original.reset();
		pending.reset();
		state = nullptr;
		touched = false;
		popupOpen = false;
		results.clear();
		for (const std::pair<const std::string, std::function<void()>>& callback : callbacks)
			callback.second();
		if (tried && record)
			record();
		if (action)
			action();
	}

	bool ObjectPicker::HasFocus() const
	{
		const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
		return IsOpen() && focused && focused->RootWindow->ID == ImHashStr(windowId);
	}

	bool ObjectPicker::IsSearching() const
	{
		return HasFocus() && !search.empty();
	}

	AssetGrid& ObjectPicker::View()
	{
		return request.scene ? list : view;
	}

	void ObjectPicker::HandleEscape()
	{
		// ImGui closes an open menu before the editor sees the key, so also check the last frame.
		const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		const bool closedPopup = std::exchange(popupOpen, popup);
		if (!IsOpen() || !ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			return;
		if (popup || closedPopup || ImGui::IsAnyMouseDown() || ImGui::GetDragDropPayload() || Scripts::gameFocused)
			return;
		if (EditorProperties::Instance()->referencePick.Active())
			return;
		// A text field in another window has its own use for the key.
		if (ImGui::GetActiveID() && !HasFocus())
			return;
		Cancel();
		ImGui::SetKeyOwner(ImGuiKey_Escape, ImHashStr(windowId), ImGuiInputFlags_LockThisFrame);
	}

	void ObjectPicker::LoadSettings(const pugi::xml_node& settings)
	{
		view.SetZoom(settings.attribute("zoom").as_float(.25f));
	}

	void ObjectPicker::SaveSettings(pugi::xml_node settings) const
	{
		if (!settings.attribute("zoom"))
			settings.append_attribute("zoom");
		settings.attribute("zoom") = view.zoom;
	}

	void ObjectPicker::Refresh()
	{
		const bool focused = HasFocus();
		const bool returned = focused && !hadFocus && !focus;
		const bool changed = !request.scene && assets != Resource::Changes();
		// Opening the window also gives it the focus. That is not a return to it.
		hadFocus = focused || focus;
		if (!request.refresh || (!changed && !(request.scene && returned)))
			return;
		assets = Resource::Changes();
		request.items = request.refresh();
		Filter();
	}

	void ObjectPicker::Filter()
	{
		results.clear();
		for (int i = 0; i < int(request.items.size()); ++i)
		{
			const PickerItem& item = request.items[i];
			if (!Match(item.name + " " + item.path, search))
				continue;
			if (typeFilter)
			{
				const Resource* resource = ResourceProperties::Instance()->Find<Resource>(item.id.c_str());
				if (!resource || resource->GetType() != LibraryTile::Filters()[typeFilter].type)
					continue;
			}
			results.push_back(i);
		}
	}

	int ObjectPicker::SelectedIndex() const
	{
		if (!selected)
			return -1;
		const std::vector<int>::const_iterator found = std::ranges::find_if(results, [&](int index)
		{
			return request.items[index].id == *selected;
		});
		return found == results.end() ? -1 : int(found - results.begin());
	}

	void ObjectPicker::Choose(const PickerItem& item)
	{
		if (selected == item.id)
			return;
		selected = item.id;
		touched = true;
		if (!request.deferred)
			pending = item.id;
	}

	bool ObjectPicker::MoveSelection()
	{
		if (results.empty() || !HasFocus() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
			return false;
		const AssetGrid& grid = View();
		const bool tiles = grid.zoom > 0;
		int step = 0;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
			step = std::max(1, grid.columns);
		else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
			step = -std::max(1, grid.columns);
		else if (tiles && ImGui::IsKeyPressed(ImGuiKey_RightArrow))
			step = 1;
		else if (tiles && ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
			step = -1;
		if (!step)
			return false;
		// The search box would also move its cursor.
		for (ImGuiKey key : {ImGuiKey_DownArrow, ImGuiKey_UpArrow, ImGuiKey_RightArrow, ImGuiKey_LeftArrow})
		{
			if (ImGui::IsKeyDown(key))
				ImGui::SetKeyOwner(key, ImHashStr(windowId), ImGuiInputFlags_LockThisFrame);
		}
		const int current = SelectedIndex();
		const int target = current < 0 ? 0 : current + step;
		if (target < 0 || target >= int(results.size()))
			return false;
		Choose(request.items[results[target]]);
		return true;
	}

	void ObjectPicker::Draw()
	{
		if (!field || context != ImGui::GetCurrentContext())
			return;
		// Closing the object, or hiding its field, keeps the last choice.
		if (!Current() || seen < ImGui::GetFrameCount() - 1)
		{
			End();
			return;
		}
		if (closing != Closing::No)
		{
			if (!pending)
				End();
			return;
		}
		Refresh();

		const float em = ImGui::GetFontSize();
		const ImGuiViewport& viewport = *ImGui::GetMainViewport();
		const ImVec2 size(em * 30, em * 32);
		const ImVec2 room = ImMax(viewport.WorkPos, viewport.WorkPos + viewport.WorkSize - size);
		ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImClamp(anchor, viewport.WorkPos, room), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSizeConstraints({em * 18, em * 14}, {FLT_MAX, FLT_MAX});
		if (focus)
			ImGui::SetNextWindowFocus();
		bool open = true;
		const std::string title = request.title + windowId;
		constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNavInputs |
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
		if (ImGui::Begin(title.c_str(), &open, flags))
		{
			if (MoveSelection())
				reveal = true;
			DrawSearch();
			const float footer = ImGui::GetFrameHeightWithSpacing();
			if (ImGui::BeginChild("##Results", {0, -footer}, 0, ImGuiWindowFlags_NoNavInputs) && DrawResults())
				open = false;
			ImGui::EndChild();
			DrawFooter();
		}
		const bool enter = HasFocus() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
			(ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
		ImGui::End();
		if (enter)
		{
			// After a search, Enter takes the first result unless the choice is still listed.
			if (SelectedIndex() < 0 && !search.empty() && !results.empty())
				Choose(request.items[results.front()]);
			Accept();
		}
		else if (!open)
			Accept();
	}

	void ObjectPicker::DrawSearch()
	{
		const bool types = request.anyType;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const float width = ImGui::GetContentRegionAvail().x;
		const float combo = types ? std::min(width * .4f, ImGui::GetFontSize() * 12) : 0.f;
		if (std::exchange(focus, false))
			ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(types ? width - combo - spacing : -FLT_MIN);
		if (ImGui::InputTextWithHint("##Search", "Search by name or path", &search))
		{
			Filter();
			scrollToTop = true;
		}
		if (!types)
			return;
		ImGui::SameLine();
		ImGui::SetNextItemWidth(combo);
		const std::span<const LibraryTile::Filter> filters = LibraryTile::Filters();
		if (!ImGui::BeginCombo("##Type", filters[typeFilter].name))
			return;
		for (int i = 0; i < int(filters.size()); ++i)
		{
			if (!ImGui::Selectable(filters[i].name, i == typeFilter))
				continue;
			typeFilter = i;
			Filter();
			scrollToTop = true;
		}
		ImGui::EndCombo();
	}

	void ObjectPicker::DrawFooter()
	{
		const int index = SelectedIndex();
		std::string text;
		if (index >= 0)
			text = request.items[results[index]].path;
		if (text.empty())
			text = request.deferred ? "Double-click or press Enter to use it" : "Enter to accept, Escape to restore";
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float height = ImGui::GetFrameHeight();
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const float slider = ImGui::GetFontSize() * 6;
		const float zoom = request.scene ? 0.f : slider + 2 * (height + spacing);
		const float width = ImGui::GetContentRegionAvail().x - zoom;
		DrawClipped(text, pos + ImVec2(0, ImGui::GetStyle().FramePadding.y), pos + ImVec2(width - spacing, height), ImGuiCol_TextDisabled);
		if (request.scene)
			return;
		ImGui::SetCursorScreenPos({pos.x + width, pos.y});
		view.DrawZoomSlider(slider);
	}

	bool ObjectPicker::DrawResults()
	{
		if (results.empty())
		{
			ImGui::TextDisabled("No matches");
			return false;
		}
		AssetGrid& grid = View();
		const int selection = SelectedIndex();
		grid.Layout([&]
		{
			return selection;
		});
		if (std::exchange(scrollToTop, false))
			ImGui::SetScrollY(0);
		if (std::exchange(reveal, false) && selection >= 0)
		{
			const float top = grid.RowTop(selection);
			const float height = ImGui::GetWindowHeight();
			const float scroll = ImGui::GetScrollY();
			if (top < scroll || top + grid.tile.y > scroll + height)
			{
				ImGui::SetScrollY(std::max(0.f, top - (height - grid.tile.y) * .5f));
			}
		}
		// Accepting a choice clears the list. Finish drawing every visible tile first.
		bool accept = false;
		grid.DrawTiles(int(results.size()), [&](int index)
		{
			accept |= DrawTile(index);
		});
		return accept;
	}

	bool ObjectPicker::DrawTile(int index)
	{
		const PickerItem& item = request.items[results[index]];
		const AssetGrid& grid = View();
		const ImVec2 size = grid.tile;
		ImGui::PushID(item.id.c_str());
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool clicked = ImGui::InvisibleButton("##tile", size);
		const bool hovered = ImGui::IsItemHovered();
		const bool chosen = selected == item.id;
		if (chosen || hovered)
		{
			const ImU32 color = ImGui::GetColorU32(chosen ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered);
			ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + size, color, 4);
		}
		if (!request.scene)
			DrawPicture(item, pos + ImVec2(2, 2), hovered);
		if (grid.zoom > 0)
			grid.DrawLabel(item.name, pos);
		else
		{
			const float indent = request.scene ? ImGui::GetStyle().FramePadding.x : grid.preview + 8;
			const float top = (size.y - ImGui::GetFontSize()) * .5f;
			const float split = item.path.empty() ? size.x : size.x * .5f;
			DrawClipped(item.name, pos + ImVec2(indent, top), pos + ImVec2(split - 8, size.y), ImGuiCol_Text);
			DrawClipped(item.path, pos + ImVec2(split, top), pos + size, ImGuiCol_TextDisabled);
		}
		if (hovered && !item.node.empty())
			EditorProperties::Instance()->referencePick.Show(item.node);
		const bool finish = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		if (clicked || finish)
			Choose(item);
		ImGui::PopID();
		return finish;
	}

	void ObjectPicker::DrawPicture(const PickerItem& item, ImVec2 pos, bool hovered) const
	{
		const float size = view.preview;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		if (item.special)
		{
			const ImVec2 inset(size * .12f, size * .12f);
			const ImVec2 end = pos + ImVec2(size, size);
			const ImU32 line = ImGui::GetColorU32(ImGuiCol_TextDisabled);
			if (item.color)
				draw->AddRectFilled(pos + inset, end - inset, item.color, 3);
			else
				draw->AddLine({pos.x + inset.x, end.y - inset.y}, {end.x - inset.x, pos.y + inset.y}, line);
			draw->AddRect(pos + inset, end - inset, line, 3);
			return;
		}
		if (!thumbnails)
			return;
		Resource* resource = ResourceProperties::Instance()->Find<Resource>(item.id.c_str());
		LibraryTile::Asset asset{LibraryTile::TypeOf(resource ? resource->GetType() : request.type), item.path, resource};
		if (ResourceMesh* mesh = dynamic_cast<ResourceMesh*>(resource))
		{
			asset.mesh = mesh;
			asset.resource = ResourceProperties::Instance()->Find<ResourceModel>(mesh->modelUuid.c_str());
		}
		LibraryTile::Draw(*thumbnails, asset, pos, size, view.zoom == 0, hovered);
	}
}
