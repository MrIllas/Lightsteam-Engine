#include <cfloat>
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
		{"Render Profiles", RESOURCE_TYPE::RENDER_PROFILE},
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
		if (!dragged.empty()) ScrollAtEdges();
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
	const bool selecting = box.pressed;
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
				for (const auto& entry : grid)
				{
					if (entry.mesh) continue;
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
		auto folders = currentFolder->children;
		std::ranges::sort(folders, [](auto* a, auto* b) { return _stricmp(a->name.c_str(), b->name.c_str()) < 0; });
		for (auto* folder : folders)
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
		for (auto* file : folder.projectItem)
		{
			if (!matches(allAssets ? file->path : file->name)) continue;
			if (typeFilter && ModuleResources::GetResourceType(file->extension) != types[typeFilter].type) continue;
			files.push_back({&folder, file});
		}
		if (allAssets)
		{
			for (auto* child : folder.children) self(self, *child);
		}
	};
	if (allAssets)
	{
		for (const auto& root : fsInstance->Roots()) collect(collect, *root);
	}
	else collect(collect, *currentFolder);

	std::ranges::sort(files, [](const Result& a, const Result& b)
	{
		const int order = _stricmp(a.file->name.c_str(), b.file->name.c_str());
		if (order != 0) return order < 0;
		return _stricmp(a.file->path.c_str(), b.file->path.c_str()) < 0;
	});
	entries.reserve(entries.size() + files.size());
	for (const auto& [folder, file] : files)
	{
		entries.push_back({GetFileType(*file), *folder, file});
		if (!file->active) continue;
		if (auto* model = dynamic_cast<ResourceModel*>(FindResource(*file)))
		{
			for (auto* mesh : model->meshes)
			{
				if (mesh) entries.push_back({FileType::Mesh, *folder, file, mesh});
			}
		}
	}
	return entries;
}

void WindowLibrary::DrawAssetGrid()
{
	thumbnails.BeginFrame();
	auto& layout = allAssets ? resultsView : view;
	if (allAssets) layout.SetZoom(0);
	const size_t size = currentFolder->children.size() + currentFolder->projectItem.size();
	if (gridDirty || folderSize != size || (allAssets && resourceVersion != Resource::Changes()))
	{
		grid = VisibleEntries();
		if ((allAssets || typeFilter) && !selected.empty())
		{
			std::set<std::string> visible;
			for (const auto& entry : grid)
			{
				if (!entry.mesh && selected.contains(entry.Path())) visible.insert(entry.Path());
			}
			selected = std::move(visible);
			if (!selected.contains(anchor)) anchor.clear();
		}
		layout.columns = 0;
		gridDirty = false;
		folderSize = size;
		resourceVersion = Resource::Changes();
	}
	if (grid.empty())
	{
		box = {};
		if (allAssets || typeFilter || !search.empty()) ImGui::TextDisabled("No matching assets");
		return;
	}

	layout.Layout([&]()
	{
		if (selected.empty()) return -1;
		const auto focus = std::ranges::find_if(grid, [&](const Entry& entry)
		{
			return !entry.mesh && selected.contains(entry.Path());
		});
		return focus == grid.end() ? -1 : static_cast<int>(focus - grid.begin());
	});
	const int columns = layout.columns;
	const int count = static_cast<int>(grid.size());
	if (restoreScroll >= 0) ImGui::SetScrollY(std::exchange(restoreScroll, -1.f));
	if (!revealTile.empty())
	{
		const auto item = std::ranges::find(grid, revealTile, &Entry::Path);
		if (item != grid.end())
		{
			const auto row = (item - grid.begin()) / columns;
			const float offset = (ImGui::GetWindowHeight() - layout.tile.y) * .5f;
			ImGui::SetScrollY(std::max(0.f, float(row) * layout.rowHeight - offset));
		}
		revealTile.clear();
	}
	const ImVec2 origin = ImGui::GetCursorScreenPos();

	// Expanded meshes occupy ordinary cells. Clip complete, fixed-height rows.
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, layout.spacing);
	ImGuiListClipper clipper;
	clipper.Begin((count + columns - 1) / columns, layout.rowHeight);
	if (!dragged.empty())
	{
		// Keep drawing the dragged tile after it scrolls away, because it also draws the drag label.
		const auto source = std::ranges::find_if(grid, [&](const Entry& entry) { return !entry.mesh && entry.Path() == dragPath; });
		if (source != grid.end()) clipper.IncludeItemByIndex(static_cast<int>(source - grid.begin()) / columns);
	}
	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
		{
			for (int col = 0; col < columns && row * columns + col < count; ++col)
			{
				if (col) ImGui::SameLine();
				DrawTile(row * columns + col, layout.tile, layout.preview);
			}
		}
	}
	ImGui::PopStyleVar();
	UpdateBoxSelect(origin, layout.tile, layout.spacing, columns);
	if (!dragged.empty()) ScrollAtEdges();
}

void WindowLibrary::DrawTile(int index, ImVec2 size, float previewSize)
{
	const auto& entry = grid[index];
	const auto& path = entry.Path();
	const auto& name = entry.item ? entry.item->name : entry.folder.name;
	const auto label = entry.mesh ? entry.mesh->GetUUID() : name;
	ImGui::PushID(path.c_str());
	if (entry.mesh) ImGui::PushID(entry.mesh);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float button = ImGui::CalcTextSize("Folder").x + ImGui::GetStyle().FramePadding.x * 2;
	const bool showFolder = allAssets && !entry.mesh && size.x > button + 100;
	if (showFolder) size.x -= button + ImGui::GetStyle().ItemSpacing.x;
	const bool clicked = ImGui::InvisibleButton("##tile", size);
	const bool hovered = ImGui::IsItemHovered();
	const bool toggle = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
	// A list row is wider than its content. The space after the name starts a box selection.
	const bool blank = !allAssets && view.zoom == 0 && ImGui::GetMousePos().x > pos.x + previewSize + 8 + ImGui::CalcTextSize(label.c_str()).x;
	if (hovered && blank && ImGui::IsMouseClicked(0)) box.pressed = true;
	if (entry.mesh && clicked)
	{
		ClearSelection();
		inspectedMesh = entry.mesh->GetUUID();
	}
	if (!entry.mesh)
	{
		if (clicked) Select(grid, index);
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

	const bool highlighted = entry.mesh ? inspectedMesh == entry.mesh->GetUUID() : selected.contains(path);
	if (highlighted || hovered)
	{
		const auto color = highlighted ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered;
		ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + size, ImGui::GetColorU32(color), 4);
	}
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (IsCut(path) ? 0.4f : 1.f));
	DrawPreview(entry, pos + ImVec2(2, 2), previewSize);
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
	if (entry.options.canDrag && !box.pressed) DragSource(entry);
	if (entry.type == FileType::Folder) DropTarget(entry.folder);
	if (entry.mesh) ImGui::PopID();
	else RightClickMenu(entry);
	if (showFolder)
	{
		ImGui::SameLine();
		if (ImGui::Button("Folder", {button, size.y})) pendingReveal = path;
		ImGui::SetItemTooltip("Open containing folder\n%s", entry.folder.path.c_str());
	}
	ImGui::PopID();
}

void WindowLibrary::DrawPreview(const Entry& entry, ImVec2 pos, float previewSize)
{
	auto& draw = *ImGui::GetWindowDrawList();
	const auto color = ImGui::GetColorU32(ImGuiCol_Text);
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
	if (entry.type == FileType::Model || entry.type == FileType::Mesh || entry.type == FileType::Prefab)
	{
		const auto line = entry.type == FileType::Prefab ? ImGui::GetColorU32(ImGuiCol_TextLink) : color;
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
		const auto preview = thumbnails.scenes.Project(entry.Path());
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
	if (entry.type == FileType::Material && !allAssets && view.zoom > 0)
	{
		if (auto* material = dynamic_cast<ResourceMaterial*>(FindResource(*entry.item)))
		{
			image = thumbnails.Get(*material, previewSize);
		}
	}
	else if (entry.type == FileType::Texture)
	{
		if (auto* texture = dynamic_cast<ResourceTexture*>(FindResource(*entry.item)))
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

	const auto icon = ImGui::GetLabelIcon(entry.options.icon);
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

void WindowLibrary::BeginBoxSelect(ImVec2 origin)
{
	box.pressed = true;
	box.active = false;
	box.start = ImGui::GetIO().MouseClickedPos[0] - origin;
	box.previous = selected;
	box.previousAnchor = anchor;
}

void WindowLibrary::UpdateBoxSelect(ImVec2 origin, ImVec2 tile, ImVec2 spacing, int columns)
{
	auto& io = ImGui::GetIO();
	auto* window = ImGui::GetCurrentWindow();
	// Every tile has been drawn. IsAnyItemHovered would also report an item left during the previous frame.
	const bool empty = ImGui::IsWindowHovered() && !ImGui::GetCurrentContext()->HoveredId;
	if (ImGui::IsMouseClicked(0) && (empty || box.pressed))
	{
		BeginBoxSelect(origin);
		if (empty)
		{
			if (!io.KeyCtrl && !io.KeyShift) ClearSelection();
			// Owning the mouse keeps the drag from moving an undocked window.
			ImGui::SetActiveID(ImGui::GetID("##box"), window);
			ImGui::FocusWindow(window);
		}
	}
	if (!box.pressed) return;

	const ImGuiID id = ImGui::GetID("##box");
	const bool cancelled = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (cancelled || !ImGui::IsMouseDown(0))
	{
		if (cancelled)
		{
			selected = box.previous;
			anchor = box.previousAnchor;
		}
		if (ImGui::GetActiveID() == id) ImGui::ClearActiveID();
		box = {};
		return;
	}
	if (!box.active)
	{
		// Until the drag starts, a press on a list row can still become a click.
		if (ImGui::GetActiveID() == id) ImGui::KeepAliveID(id);
		if (!ImGui::IsMouseDragPastThreshold(0)) return;
		box.active = true;
	}
	if (ImGui::GetActiveID() != id) ImGui::SetActiveID(id, window);
	ImGui::KeepAliveID(id);
	SelectionChanged();

	const ImVec2 end = io.MousePos - origin;
	const ImRect area(ImMin(box.start, end), ImMax(box.start, end));
	const ImVec2 cell = tile + spacing;
	const int count = static_cast<int>(grid.size());
	const int firstRow = std::max(0, static_cast<int>(area.Min.y / cell.y));
	const int lastRow = std::min((count - 1) / columns, static_cast<int>(area.Max.y / cell.y));

	selected.clear();
	if (io.KeyCtrl || io.KeyShift) selected = box.previous;
	anchor.clear();
	for (int i = firstRow * columns; i < count && i < (lastRow + 1) * columns; ++i)
	{
		const ImVec2 position(i % columns * cell.x, i / columns * cell.y);
		if (grid[i].mesh || !area.Overlaps(ImRect(position, position + tile))) continue;
		const auto& path = grid[i].Path();
		if (anchor.empty()) anchor = path;
		if (io.KeyCtrl && box.previous.contains(path)) selected.erase(path);
		else selected.insert(path);
	}

	auto* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(origin + area.Min, origin + area.Max, ImGui::GetColorU32(ImGuiCol_HeaderHovered, .35f));
	draw->AddRect(origin + area.Min, origin + area.Max, ImGui::GetColorU32(ImGuiCol_HeaderActive));

	ScrollAtEdges();
}

void WindowLibrary::ScrollAtEdges()
{
	auto& io = ImGui::GetIO();
	auto* window = ImGui::GetCurrentWindow();
	// A box selection continues outside the view. A drag scrolls only the view under the mouse.
	if (!box.active && !window->InnerRect.Contains(io.MousePos)) return;

	// Scroll faster as the mouse moves further past the edge.
	const float margin = ImGui::GetFontSize();
	const float above = window->InnerRect.Min.y + margin - io.MousePos.y;
	const float below = io.MousePos.y - window->InnerRect.Max.y + margin;
	const float distance = above > 0 ? -above : std::max(0.f, below);
	if (distance != 0) ImGui::SetScrollY(std::clamp(window->Scroll.y + distance * 12 * io.DeltaTime, 0.f, window->ScrollMax.y));
}

void WindowLibrary::Select(const std::vector<Entry>& entries, int index)
{
	SelectionChanged();
	const auto& path = entries[index].Path();
	const auto& io = ImGui::GetIO();
	if (io.KeyShift && !anchor.empty())
	{
		const auto start = std::ranges::find(entries, anchor, &Entry::Path);
		if (start != entries.end())
		{
			const int first = static_cast<int>(start - entries.begin());
			for (int i = std::min(first, index); i <= std::max(first, index); ++i)
			{
				if (!entries[i].mesh) selected.insert(entries[i].Path());
			}
			return;
		}
	}
	if (!io.KeyCtrl) selected.clear();
	if (selected.contains(path)) selected.erase(path);
	else selected.insert(path);
	anchor = path;
}

void WindowLibrary::DragSource(const Entry& entry)
{
	if (!entry.item && entry.folder.ReadOnly()) return;
	if (!ImGui::BeginDragDropSource()) return;
	const auto& path = entry.Path();
	if (entry.mesh)
	{
		const auto id = entry.mesh->GetUUID();
		ImGui::SetDragDropPayload("MeshCFF", id.c_str(), id.size() + 1);
		ImGui::TextUnformatted(id.c_str());
		ImGui::EndDragDropSource();
		return;
	}

	if (!ImGui::GetDragDropPayload())
	{
		dragged.clear();
		dragPath = path;
		auto* parent = entry.item ? &entry.folder : entry.folder.parent;
		if (selected.contains(path))
		{
			for (const auto& source : selected)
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
	else if (const auto& id = entry.item->resUuid; !id.empty())
	{
		ImGui::SetDragDropPayload("ContentBrowserItem", id.c_str(), id.size() + 1);
	}
	else
	{
		ImGui::SetDragDropPayload("LibraryPaths", path.c_str(), path.size() + 1);
	}

	if (dragged.size() == 1) ImGui::TextUnformatted(dragged.front().name.c_str());
	else ImGui::Text("%zu items", dragged.size());
	if (!dropHint.empty()) ImGui::TextUnformatted(dropHint.c_str());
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
