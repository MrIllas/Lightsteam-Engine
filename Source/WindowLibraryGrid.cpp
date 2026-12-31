#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include "LibraryThumbnails.h"
#include "ModuleFileSystem.h"
#include "PrefabEditor.h"
#include "GameObject.h"
#include "ScriptRuntime.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ProjectFolder.h"
#include "ProjectCatalog.h"
#include "ProjectManager.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ResourceTexture.h"
#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	struct AssetType
	{
		const char* name;
		RESOURCE_TYPE type;
	};

	constexpr AssetType types[] = {
		{"All Types", RESOURCE_TYPE::UNKNOWN},
		{"Materials", RESOURCE_TYPE::MATERIAL},
		{"Textures", RESOURCE_TYPE::TEXTURE},
		{"Models", RESOURCE_TYPE::MODEL},
		{"Meshes", RESOURCE_TYPE::MESH},
		{"Prefabs", RESOURCE_TYPE::PREFAB},
		{"Scenes", RESOURCE_TYPE::SCENE},
		{"Scripts", RESOURCE_TYPE::SCRIPT},
		{"Shaders", RESOURCE_TYPE::SHADER},
		{"Audio Clips", RESOURCE_TYPE::AUDIO_CLIP},
		{"Playlists", RESOURCE_TYPE::AUDIO_PLAYLIST},
		{"Animation", RESOURCE_TYPE::ANIMATION_DATA},
		{"Skyboxes", RESOURCE_TYPE::SKYBOX},
		{"Render Textures", RESOURCE_TYPE::RENDER_TEXTURE},
		{"Post-Processing Profiles", RESOURCE_TYPE::RENDER_PROFILE},
		{"Lighting", RESOURCE_TYPE::LIGHTING},
		{"Fonts", RESOURCE_TYPE::UI_FONT},
		{"UI Styles", RESOURCE_TYPE::UI_STYLE},
		{"UI Themes", RESOURCE_TYPE::UI_THEME},
		{"UI Animations", RESOURCE_TYPE::UI_ANIMATION},
		{"Sprite Atlases", RESOURCE_TYPE::UI_ATLAS},
		{"Markdown", RESOURCE_TYPE::MARKDOWN},
		{"Text", RESOURCE_TYPE::PLAIN_TEXT},
		{"JSON", RESOURCE_TYPE::JSON_DOCUMENT},
		{"Other", RESOURCE_TYPE::UNKNOWN}
	};
}

void WindowLibrary::DrawOptions()
{
	if (allAssets) ImGui::TextDisabled("All Assets uses list view.");
	ImGui::BeginDisabled(allAssets);
	view.DrawZoom();
	ImGui::EndDisabled();
}

void WindowLibrary::DrawTreeView(float width)
{
	ImGui::SetNextWindowSizeConstraints({130, 0}, {width - 195, FLT_MAX});
	if (ImGui::BeginChild("Library##Hierarchy", {std::min(width * 0.25f, 300.0f), 0},
			ImGuiChildFlags_ResizeX | ImGuiChildFlags_Borders))
	{
		for (const auto& root : fsInstance->Roots())
		{
			if (root->CanUserRead())
			{
				DrawFolderNode(*root);
			}
		}
		revealCurrent = false;
		RightClickMenu({FileType::Background, *currentFolder});
		if (ImGui::IsWindowFocused()) Shortcuts(true);
		if (!dragged.empty()) box.ScrollAtEdges();
	}
	ImGui::EndChild();
}

void WindowLibrary::DrawFolderNode(ProjectFolder& folder)
{
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow |
		ImGuiTreeNodeFlags_NoTreePushOnOpen;
	if (!folder.parent) flags |= ImGuiTreeNodeFlags_DefaultOpen;
	if (folder.scanned && folder.children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
	if (currentFolder == &folder) flags |= ImGuiTreeNodeFlags_Selected;
	if (revealCurrent && LibraryFiles::Contains(folder.path, currentFolder->path))
	{
		ImGui::SetNextItemOpen(true);
	}

	ImGui::PushID(folder.path.c_str());
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (IsCut(folder.path) ? 0.5f : 1.f));
	const bool expanded = ImGui::TreeNodeEx("##folder", flags, "%s", folder.name.c_str());
	ImGui::PopStyleVar();
	const Entry entry{FileType::Folder, folder};
	if (revealCurrent && currentFolder == &folder) ImGui::SetScrollHereY();

	// A mouse press may start a drag. Navigate only on a completed label click.
	if (ImGui::IsItemDeactivated() && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) &&
		!ImGui::IsMouseDragPastThreshold(0) &&
		ImGui::GetMousePos().x >= ImGui::GetItemRectMin().x + ImGui::GetTreeNodeToLabelSpacing())
	{
		OpenEntry(entry);
	}

	if (folder.parent) DragSource(entry);
	DropTarget(folder);
	RightClickMenu(entry, true);
	if (expanded)
	{
		if (!folder.scanned)
		{
			ProjectManager::FolderSystemUpdate(&folder);
			resInstance->requestFullFolderFileCheck = true;
		}
		ImGui::Indent();
		for (auto* child : folder.children)
		{
			if (child->CanUserRead())
			{
				DrawFolderNode(*child);
			}
		}
		ImGui::Unindent();
	}
	ImGui::PopID();
}

void WindowLibrary::DrawBoxGrid()
{
	// Escape during a box selection only cancels that selection.
	const bool selecting = box.Pressed();
	if (ImGui::BeginChild("Library##Browser", {0, 0}, 0, ImGuiWindowFlags_NoScrollbar))
	{
		DrawToolbar();
		ImGui::Separator();
		if (scrollToTop) ImGui::SetNextWindowScroll({-1, 0});
		if (ImGui::BeginChild("Library##BoxView"))
		{
			scrollToTop = false;
			gridScroll = ImGui::GetScrollY();
			DrawAssetGrid();
			if (!selecting && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
				CanUseShortcuts() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
			{
				ImGui::FocusWindow(ImGui::GetCurrentWindow());
				ClearSelection();
				for (const Entry& entry : grid)
				{
					if (entry.IsPart()) continue;
					if (anchor.empty()) anchor = entry.Path();
					selected.insert(entry.Path());
				}
			}
			if (!currentFolder->ReadOnly() && !ScriptUI::Scene().Playing() && ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->InnerRect, ImGui::GetID("##SavePrefab")))
			{
				if (importVault && ImGui::AcceptDragDropPayload("VaultAssets")) importVault(currentFolder->path);
				if (auto payload = ImGui::AcceptDragDropPayload("Nodes"))
				{
					if (auto object = Scripts::Find(ScriptUI::Scene().Authored(), static_cast<const char*>(payload->Data)))
					{
						PrefabEditor::SaveAs(*object, *currentFolder);
					}
				}
				ImGui::EndDragDropTarget();
			}
			RightClickMenu({FileType::Background, *currentFolder});
		}
		ImGui::EndChild();
		if (!selecting && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
		{
			Shortcuts(false);
		}
	}
	ImGui::EndChild();
}

void WindowLibrary::ResetResults()
{
	ClearSelection();
	revealTile.clear();
	restoreScroll = -1;
	gridDirty = true;
	scrollToTop = true;
}

void WindowLibrary::DrawToolbar()
{
	const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	if (!previousSearch.folder.empty())
	{
		if (ImGui::Button("Back") || (focused && CanUseShortcuts() && ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_LeftArrow)))
		{
			RestoreSearch();
		}
		ImGui::SetItemTooltip("Return to All Assets (Alt+Left)");
		ImGui::SameLine();
	}
	ImGui::BeginDisabled(!currentFolder->parent);
	if (ImGui::ArrowButton("##up", ImGuiDir_Left)) nextFolder = currentFolder->parent;
	ImGui::SetItemTooltip("Parent folder");
	if (currentFolder->parent) DropTarget(*currentFolder->parent);
	ImGui::EndDisabled();
	ImGui::SameLine();

	const float size = ImGui::GetFrameHeight();
	const float gap = ImGui::GetStyle().ItemSpacing.x;
	const float available = ImGui::GetContentRegionAvail().x;
	const float combo = ImGui::CalcTextSize("Render Textures").x + size + 2 * ImGui::GetStyle().FramePadding.x;
	const bool wrap = available < size * 6 + 2 * (combo + gap);
	ImGui::SetNextItemWidth(std::clamp(wrap ? available : available - 2 * (combo + gap), size * 2, 580.f));
	const auto hint = allAssets ? "Search all assets" : "Search " + currentFolder->name;
	// Clip only the drawing. The icon remains part of the clickable input,
	// and long queries scroll behind it without tinting the frame twice.
	auto* draw = ImGui::GetWindowDrawList();
	const auto pos = ImGui::GetCursorScreenPos();
	draw->PushClipRect({pos.x + size, draw->GetClipRectMin().y}, draw->GetClipRectMax(), true);
	ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, size + 2);
	if (focusSearch || (focused && CanUseShortcuts() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)))
	{
		ImGui::SetKeyboardFocusHere();
		focusSearch = false;
	}
	if (ImGui::InputTextWithHint("##search", hint.c_str(), &search))
	{
		ResetResults();
	}
	ImGui::PopStyleVar();
	draw->PopClipRect();

	draw->PushClipRect(draw->GetClipRectMin(), {pos.x + size, draw->GetClipRectMax().y}, true);
	ImGui::RenderFrame(pos, ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_FrameBg), true, ImGui::GetStyle().FrameRounding);
	const ImVec2 center = pos + ImVec2(size * .45f, size * .43f);
	const auto color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	draw->AddCircle(center, size * .21f, color, 0, 1.6f);
	draw->AddLine(center + ImVec2(size * .15f, size * .15f), pos + ImVec2(size * .82f, size * .8f), color, 1.8f);
	draw->PopClipRect();

	if (!wrap) ImGui::SameLine();
	const float width = std::min(combo, (ImGui::GetContentRegionAvail().x - gap) * .5f);
	ImGui::SetNextItemWidth(width);
	int scope = allAssets ? 1 : 0;
	if (ImGui::Combo("##Scope", &scope, "This Folder\0All Assets\0"))
	{
		allAssets = scope == 1;
		previousSearch = {};
		ResetResults();
	}
	ImGui::SetItemTooltip("Search this folder or all readable Library roots");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(width);
	if (ImGui::BeginCombo("##Type", types[typeFilter].name))
	{
		for (int i = 0; i < IM_ARRAYSIZE(types); ++i)
		{
			if (ImGui::Selectable(types[i].name, i == typeFilter))
			{
				typeFilter = i;
				ResetResults();
			}
		}
		ImGui::EndCombo();
	}
}

std::vector<WindowLibrary::Entry> WindowLibrary::VisibleEntries() const
{
	const auto matches = [&](const std::string& name)
	{
		return search.empty() || ImStristr(name.c_str(), nullptr, search.c_str(), nullptr) != nullptr;
	};
	std::vector<Entry> entries;
	if (!allAssets && !typeFilter)
	{
		std::vector<ProjectFolder*> folders = currentFolder->children;
		std::ranges::sort(folders, [](const ProjectFolder* a, const ProjectFolder* b) { return _stricmp(a->name.c_str(), b->name.c_str()) < 0; });
		for (ProjectFolder* folder : folders)
		{
			if (folder->CanUserRead() && matches(folder->name)) entries.push_back({FileType::Folder, *folder});
		}
	}

	struct Result
	{
		ProjectFolder* folder;
		ProjectItem* file;
	};
	std::vector<Result> files;
	auto collect = [&](auto& self, ProjectFolder& folder) -> void
	{
		if (!folder.CanUserRead()) return;
		// The folder tree loads lazily. Scan an unopened branch once, never on each keystroke.
		if (allAssets && !folder.scanned)
		{
			ProjectManager::FolderSystemUpdate(&folder);
			resInstance->requestFullFolderFileCheck = true;
		}
		for (ProjectItem* file : folder.projectItem)
		{
			if (!matches(allAssets ? file->path : file->name)) continue;
			if (typeFilter && ModuleResources::GetResourceType(file->extension) != types[typeFilter].type) continue;
			files.push_back({&folder, file});
		}
		if (allAssets)
		{
			for (ProjectFolder* child : folder.children) self(self, *child);
		}
	};
	if (allAssets)
	{
		for (const std::unique_ptr<ProjectFolder>& root : fsInstance->Roots()) collect(collect, *root);
	}
	else collect(collect, *currentFolder);

	std::ranges::sort(files, [](const Result& a, const Result& b)
	{
		const int order = _stricmp(a.file->name.c_str(), b.file->name.c_str());
		if (order != 0) return order < 0;
		return _stricmp(a.file->path.c_str(), b.file->path.c_str()) < 0;
	});
	entries.reserve(entries.size() + files.size());
	for (const Result& result : files)
	{
		const Entry entry{GetFileType(*result.file), *result.folder, result.file};
		entries.push_back(entry);
		if (result.file->active) AddParts(entry, entries);
	}
	return entries;
}

void WindowLibrary::AddParts(const Entry& entry, std::vector<Entry>& entries) const
{
	const ResourceModel* model = dynamic_cast<ResourceModel*>(FindResource(*entry.item));
	if (!model) return;
	// Use the same names as the Inspector.
	int number = 0;
	for (ResourceMesh* mesh : model->meshes)
	{
		++number;
		if (!mesh) continue;
		const std::string name = mesh->GetName().empty() ? "Mesh " + std::to_string(number) : mesh->GetName();
		entries.push_back({FileType::Mesh, entry.folder, entry.item, mesh, name});
	}
	// The model's own tile already plays a single clip.
	const std::vector<std::string> clips = thumbnails.models.Clips(*model);
	if (clips.size() < 2) return;
	for (const std::string& clip : clips)
	{
		if (!clip.empty()) entries.push_back({FileType::Clip, entry.folder, entry.item, nullptr, clip});
	}
}

void WindowLibrary::DrawAssetGrid()
{
	thumbnails.BeginFrame();
	AssetGrid& layout = allAssets ? resultsView : view;
	if (allAssets) layout.SetZoom(0);
	const size_t size = currentFolder->children.size() + currentFolder->projectItem.size();
	const uint64_t clips = thumbnails.models.ClipVersion();
	if (gridDirty || folderSize != size || clipVersion != clips || (allAssets && resourceVersion != Resource::Changes()))
	{
		grid = VisibleEntries();
		if ((allAssets || typeFilter) && !selected.empty())
		{
			std::set<std::string> visible;
			for (const Entry& entry : grid)
			{
				if (!entry.IsPart() && selected.contains(entry.Path())) visible.insert(entry.Path());
			}
			selected = std::move(visible);
			if (!selected.contains(anchor)) anchor.clear();
		}
		layout.columns = 0;
		gridDirty = false;
		folderSize = size;
		clipVersion = clips;
		resourceVersion = Resource::Changes();
	}
	if (grid.empty())
	{
		box.Reset();
		if (allAssets || typeFilter || !search.empty()) ImGui::TextDisabled("No matching assets");
		return;
	}

	layout.Layout([&]()
	{
		if (selected.empty()) return -1;
		const std::vector<Entry>::const_iterator focus = std::ranges::find_if(grid, [&](const Entry& entry)
		{
			return !entry.IsPart() && selected.contains(entry.Path());
		});
		return focus == grid.end() ? -1 : static_cast<int>(focus - grid.begin());
	});
	if (restoreScroll >= 0) ImGui::SetScrollY(std::exchange(restoreScroll, -1.f));
	if (!revealTile.empty())
	{
		const std::vector<Entry>::const_iterator item = std::ranges::find(grid, revealTile, &Entry::Path);
		if (item != grid.end())
		{
			const float offset = (ImGui::GetWindowHeight() - layout.tile.y) * .5f;
			ImGui::SetScrollY(std::max(0.f, layout.RowTop(static_cast<int>(item - grid.begin())) - offset));
		}
		revealTile.clear();
	}
	const ImVec2 origin = ImGui::GetCursorScreenPos();

	int dragSource = -1;
	if (!dragged.empty())
	{
		// Keep drawing the dragged tile after it scrolls away, because it also draws the drag label.
		const std::vector<Entry>::const_iterator source = std::ranges::find_if(grid, [&](const Entry& entry)
		{
			return !entry.IsPart() && entry.Path() == dragPath;
		});
		if (source != grid.end()) dragSource = static_cast<int>(source - grid.begin());
	}
	// Expanded meshes and clips occupy ordinary cells.
	const GridSelection::Tiles tiles = Tiles();
	layout.DrawTiles(tiles.count, [&](int index) { DrawTile(index, layout.tile, layout.preview); }, dragSource);
	if (box.UpdateBox(tiles, layout, origin)) SelectionChanged();
	if (!dragged.empty()) box.ScrollAtEdges();
}

GridSelection::Tiles WindowLibrary::Tiles() const
{
	// A mesh or clip belongs to its model, so only files and folders can be selected.
	return {static_cast<int>(grid.size()), [this](int index) { return grid[index].IsPart() ? nullptr : &grid[index].Path(); }};
}

void WindowLibrary::DrawTile(int index, ImVec2 size, float previewSize)
{
	const Entry& entry = grid[index];
	const std::string& path = entry.Path();
	const std::string& name = entry.item ? entry.item->name : entry.folder.name;
	const std::string label = entry.IsPart() ? entry.part : name;
	ImGui::PushID(path.c_str());
	if (entry.mesh) ImGui::PushID(entry.mesh);
	else if (entry.IsPart()) ImGui::PushID(entry.part.c_str());
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float button = ImGui::CalcTextSize("Folder").x + ImGui::GetStyle().FramePadding.x * 2;
	const bool showFolder = allAssets && !entry.IsPart() && size.x > button + 100;
	if (showFolder) size.x -= button + ImGui::GetStyle().ItemSpacing.x;
	const bool clicked = ImGui::InvisibleButton("##tile", size);
	const bool hovered = ImGui::IsItemHovered();
	const bool toggle = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
	if (hovered && !allAssets && view.AfterLabel(label, pos) && ImGui::IsMouseClicked(0)) box.Press();
	if (entry.mesh && clicked)
	{
		ClearSelection();
		inspectedMesh = entry.mesh->GetUUID();
	}
	if (entry.type == FileType::Clip && clicked)
	{
		// A clip has no file of its own, so select the model that contains it.
		Select(static_cast<int>(std::ranges::find(grid, path, &Entry::Path) - grid.begin()));
	}
	if (!entry.IsPart())
	{
		if (clicked) Select(index);
		if (hovered && ImGui::IsMouseClicked(1) && !selected.contains(path))
		{
			ClearSelection();
			selected.insert(path);
			anchor = path;
		}
		// Open on release. The second press of a double-click can also start a drag.
		if (clicked && !toggle && ImGui::IsMouseReleased(0) && ImGui::GetIO().MouseClickedLastCount[0] == 2 &&
			!ImGui::IsMouseDragPastThreshold(0))
		{
			if (entry.options.canOpen) OpenEntry(entry);
			if (entry.options.canExpand)
			{
				entry.item->active = !entry.item->active;
				gridDirty = true;
			}
		}
	}

	bool highlighted = !entry.IsPart() && selected.contains(path);
	if (entry.mesh) highlighted = inspectedMesh == entry.mesh->GetUUID();
	if (highlighted || hovered)
	{
		const ImGuiCol color = highlighted ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered;
		ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + size, ImGui::GetColorU32(color), 4);
	}
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (IsCut(path) ? 0.4f : 1.f));
	DrawPreview(entry, pos + ImVec2(2, 2), previewSize, hovered);
	if (allAssets)
	{
		const float split = std::max(previewSize + 40, size.x * .45f);
		resultsView.DrawLabel(label, pos, resultsView.tile.x - split);
		if (size.x > split + 16)
		{
			const ImVec2 start = pos + ImVec2(split + 8, (size.y - ImGui::GetFontSize()) * .5f);
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), start, pos + size, pos.x + size.x,
				entry.folder.path.c_str(), nullptr, nullptr);
			ImGui::PopStyleColor();
		}
	}
	else view.DrawLabel(label, pos);
	ImGui::PopStyleVar();
	ImGui::SetItemTooltip("%s", allAssets ? path.c_str() : label.c_str());
	if (entry.options.canDrag && !box.Pressed()) DragSource(entry);
	if (entry.type == FileType::Folder) DropTarget(entry.folder);
	if (entry.IsPart()) ImGui::PopID();
	else RightClickMenu(entry);
	if (showFolder)
	{
		ImGui::SameLine();
		if (ImGui::Button("Folder", {button, size.y})) pendingReveal = path;
		ImGui::SetItemTooltip("Open containing folder\n%s", entry.folder.path.c_str());
	}
	ImGui::PopID();
}

bool WindowLibrary::DrawModel(const Entry& entry, ImVec2 pos, float previewSize, bool hovered)
{
	if (!entry.item) return false;
	Resource* resource = FindResource(*entry.item);
	if (!resource) return false;
	// Rows are too small to follow a take.
	const bool play = hovered && !allAssets && view.zoom > 0 && !box.Pressed();
	ModelPreviews::Image image;
	ResourceModel* model = dynamic_cast<ResourceModel*>(resource);
	if (model && entry.mesh) image = thumbnails.models.Get(*model, *entry.mesh, previewSize);
	else if (model && entry.type == FileType::Clip) image = thumbnails.models.Get(*model, entry.part, previewSize, play);
	else image = thumbnails.models.Get(*resource, previewSize, play);
	if (!image.handle) return false;
	ImGui::GetWindowDrawList()->AddImage(Graphics::UiTexture(image.handle), pos, pos + ImVec2(previewSize, previewSize),
		{0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f}, ImGui::GetColorU32(IM_COL32_WHITE));
	return true;
}

void WindowLibrary::DrawPreview(const Entry& entry, ImVec2 pos, float previewSize, bool hovered)
{
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
	// The vector icons share the original 60 x 60 design coordinates.
	const float unit = previewSize / 60.f;
	const float stroke = std::max(1.f, 2 * unit);
	const auto point = [&](float x, float y) { return pos + ImVec2(x, y) * unit; };
	if (entry.type == FileType::Folder)
	{
		draw.AddRectFilled(point(3, 10), point(26, 25), color, 4 * unit);
		draw.AddTriangleFilled(point(22, 10), point(34, 20), point(22, 20), color);
		draw.AddRectFilled(point(3, 17), point(57, 51), color, 4 * unit);
		return;
	}
	if (DrawModel(entry, pos, previewSize, hovered)) return;
	if (entry.type == FileType::Clip)
	{
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddTriangleFilled(point(23, 19), point(41, 30), point(23, 41), color);
		return;
	}
	if (entry.type == FileType::Model || entry.type == FileType::Mesh || entry.type == FileType::Prefab)
	{
		const ImU32 line = entry.type == FileType::Prefab ? ImGui::GetColorU32(ImGuiCol_TextLink) : color;
		const ImVec2 corners[] = {point(30, 4), point(53, 16), point(53, 43), point(30, 56), point(7, 43), point(7, 16)};
		for (int i = 0; i < 6; ++i)
		{
			draw.AddLine(corners[i], corners[(i + 1) % 6], line, stroke);
		}
		for (int i : {1, 3, 5})
		{
			draw.AddLine(point(30, 29), corners[i], line, stroke);
		}
		return;
	}
	if (entry.type == FileType::Json)
	{
		for (float side : {-1.f, 1.f})
		{
			const float x = 30 + side * 14;
			draw.AddBezierCubic(point(30 + side * 6, 6), point(x, 6), point(x, 10), point(x, 18), color, stroke);
			draw.AddBezierCubic(point(x, 18), point(x, 26), point(x, 30), point(30 + side * 23, 30), color, stroke);
			draw.AddBezierCubic(point(30 + side * 23, 30), point(x, 30), point(x, 34), point(x, 42), color, stroke);
			draw.AddBezierCubic(point(x, 42), point(x, 50), point(x, 54), point(30 + side * 6, 54), color, stroke);
		}
		return;
	}
	if (entry.type == FileType::PlainText)
	{
		draw.AddRect(point(10, 4), point(50, 56), color, 3 * unit, stroke);
		for (float y : {15.f, 25.f, 35.f, 45.f})
		{
			draw.AddLine(point(17, y), point(y == 45 ? 33.f : 43.f, y), color, stroke);
		}
		return;
	}
	if (entry.type == FileType::Markdown)
	{
		draw.AddRect(point(3, 10), point(57, 50), color, 4 * unit, stroke);
		const ImVec2 m[] = {point(12, 40), point(12, 20), point(21, 31), point(30, 20), point(30, 40)};
		draw.AddPolyline(m, 5, color, 2 * stroke, 0);
		draw.AddLine(point(43, 20), point(43, 34), color, 2 * stroke);
		draw.AddTriangleFilled(point(36, 32), point(50, 32), point(43, 41), color);
		return;
	}
	if (entry.type == FileType::Shader)
	{
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddLine(point(4, 18), point(56, 18), color, stroke);
		draw.AddLine(point(22, 27), point(14, 34), color, stroke);
		draw.AddLine(point(14, 34), point(22, 41), color, stroke);
		draw.AddLine(point(34, 25), point(26, 43), color, stroke);
		draw.AddLine(point(38, 27), point(46, 34), color, stroke);
		draw.AddLine(point(46, 34), point(38, 41), color, stroke);
		return;
	}
	if (entry.type == FileType::Scene)
	{
		const ScenePreviews::Image preview = thumbnails.scenes.Project(entry.Path());
		if (preview.handle)
		{
			const float scale = previewSize / (std::max)(preview.width, preview.height);
			const ImVec2 size{preview.width * scale, preview.height * scale};
			const ImVec2 start = pos + (ImVec2(previewSize, previewSize) - size) * .5f;
			draw.AddImageRounded(Graphics::UiTexture(preview.handle), start, start + size,
				{0, 1}, {1, 0}, IM_COL32_WHITE, 3 * unit);
			return;
		}
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddCircleFilled(point(41, 22), 6 * unit, color);
		draw.AddTriangleFilled(point(8, 46), point(23, 24), point(38, 46), color);
		draw.AddTriangleFilled(point(25, 46), point(40, 32), point(52, 46), color);
		return;
	}

	if (entry.item && FontPreview::Supports(entry.Path()) &&
		thumbnails.fonts.Tile(Projects::FromUtf8(entry.Path()), pos, previewSize, allAssets || view.zoom == 0)) return;

	LibraryThumbnails::Preview image;
	if (entry.type == FileType::Material)
	{
		if (ResourceMaterial* material = dynamic_cast<ResourceMaterial*>(FindResource(*entry.item)))
		{
			image = thumbnails.Get(*material, previewSize);
		}
	}
	else if (entry.type == FileType::Texture)
	{
		if (ResourceTexture* texture = dynamic_cast<ResourceTexture*>(FindResource(*entry.item)))
		{
			image = thumbnails.Get(*texture, previewSize);
		}
	}
	if (image.handle)
	{
		const float scale = previewSize / std::max(image.width, image.height);
		const ImVec2 size{image.width * scale, image.height * scale};
		const ImVec2 start = pos + (ImVec2(previewSize, previewSize) - size) * .5f;
		draw.AddImageRounded(Graphics::UiTexture(image.handle), start, start + size,
			{0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f}, ImGui::GetColorU32(IM_COL32_WHITE), 3);
		return;
	}

	const ImTextureID icon = ImGui::GetLabelIcon(entry.options.icon);
	if (icon) draw.AddImage(icon, pos, pos + ImVec2(previewSize, previewSize), {0, 0}, {1, 1}, color);
	else draw.AddRect(point(8, 4), point(52, 56), color, 3 * unit, stroke);
}

void WindowLibrary::SelectionChanged()
{
	++inspectionRevision;
	inspectedMesh.clear();
}

void WindowLibrary::ClearSelection(bool inspect)
{
	if (inspect) SelectionChanged();
	else inspectedMesh.clear();
	selected.clear();
	anchor.clear();
}

void WindowLibrary::Select(int index)
{
	SelectionChanged();
	box.Click(Tiles(), index);
}

void WindowLibrary::DragSource(const Entry& entry)
{
	if (!entry.item && entry.folder.ReadOnly()) return;
	// Draw the asset label from the drawer, even if its source tile slides out of view.
	if (!ImGui::BeginDragDropSource(entry.mesh ? 0 : ImGuiDragDropFlags_SourceNoPreviewTooltip)) return;
	const std::string& path = entry.Path();
	if (entry.mesh)
	{
		const std::string id = entry.mesh->GetUUID();
		ImGui::SetDragDropPayload("MeshCFF", id.c_str(), id.size() + 1);
		ImGui::TextUnformatted(entry.part.c_str());
		ImGui::EndDragDropSource();
		return;
	}

	if (!ImGui::GetDragDropPayload())
	{
		dragged.clear();
		dragPath = path;
		ProjectFolder* parent = entry.item ? &entry.folder : entry.folder.parent;
		if (selected.contains(path))
		{
			for (const std::string& source : selected)
			{
				if (allAssets) parent = LibraryFiles::FindFolder(source.substr(0, source.find_last_of('/')));
				if (!parent)
				{
					dragged.clear();
					ImGui::EndDragDropSource();
					return;
				}
				dragged.push_back({parent, source, nullptr, ProjectManager::GetFilename(source, true)});
			}
		}
		else
		{
			dragged.push_back({parent, path, nullptr, ProjectManager::GetFilename(path, true)});
		}
	}

	// Only a single file can be assigned to a component or opened in the scene.
	if (dragged.size() > 1 || !entry.item)
	{
		ImGui::SetDragDropPayload("LibraryPaths", path.c_str(), path.size() + 1);
	}
	else if (entry.type == FileType::Script)
	{
		ImGui::SetDragDropPayload("ScriptPath", path.c_str(), path.size() + 1);
	}
	else if (const std::string& id = entry.item->resUuid; !id.empty())
	{
		ImGui::SetDragDropPayload("ContentBrowserItem", id.c_str(), id.size() + 1);
	}
	else
	{
		ImGui::SetDragDropPayload("LibraryPaths", path.c_str(), path.size() + 1);
	}

	ImGui::EndDragDropSource();
}

std::string WindowLibrary::DropProblem(const ProjectFolder& folder) const
{
	if (ScriptUI::Scene().Playing()) return "Stop Play to move assets";
	if (folder.ReadOnly()) return "This folder is read-only";
	const auto less = [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; };
	std::set<std::string, decltype(less)> names;
	for (const auto& move : dragged)
	{
		if (move.parent->ReadOnly()) return "The selection includes read-only assets";
		if (move.parent == &folder) return "Already in " + folder.name + ": " + move.name;
		if (!names.insert(move.name).second) return "Multiple files named " + move.name;
		if (LibraryFiles::Contains(move.source, folder.path)) return "Cannot move " + move.name + " into itself";
		if (ProjectManager::Exists(folder.path + "/" + move.name)) return folder.name + " already contains " + move.name;
	}
	return {};
}

void WindowLibrary::DropTarget(ProjectFolder& folder)
{
	if (!ImGui::BeginDragDropTarget()) return;
	const bool editable = !folder.ReadOnly() && !ScriptUI::Scene().Playing();
	if (editable)
	{
		if (importVault && ImGui::AcceptDragDropPayload("VaultAssets")) importVault(folder.path);
		if (auto payload = ImGui::AcceptDragDropPayload("Nodes"))
		{
			if (auto object = Scripts::Find(ScriptUI::Scene().Authored(), static_cast<const char*>(payload->Data)))
			{
				PrefabEditor::SaveAs(*object, folder);
			}
		}
	}
	if (!dragged.empty())
	{
		const auto problem = DropProblem(folder);
		nextDropHint = problem.empty() ? "Move to " + folder.name : problem;
		const auto flags = problem.empty() ? ImGuiDragDropFlags_None : ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
		if (problem.empty())
		{
			for (auto type : {"LibraryPaths", "ContentBrowserItem", "ScriptPath"})
			{
				if (ImGui::AcceptDragDropPayload(type, flags)) dropFolder = &folder;
			}
		}
	}
	ImGui::EndDragDropTarget();
}
