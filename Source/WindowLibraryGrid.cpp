#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include "LibraryThumbnails.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ResourceTexture.h"
#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace
{
constexpr float previewSize = 60;
constexpr float tileWidth = previewSize + 4;
constexpr float columnSpacing = 4;
constexpr float rowSpacing = 6;

void DrawName(const std::string& name, ImVec2 position)
{
	const float lineHeight = ImGui::GetFontSize();
	auto* draw = ImGui::GetWindowDrawList();
	auto* font = ImGui::GetFont();
	const auto color = ImGui::GetColorU32(ImGuiCol_Text);
	const char* start = name.c_str();
	const char* end = start + name.size();
	for (int line = 0; line < 2 && start < end; ++line)
	{
		const char* next = nullptr;
		font->CalcTextSizeA(lineHeight, previewSize, 0, start, end, &next);
		const bool truncate = line == 1 && next < end;
		if (truncate)
			font->CalcTextSizeA(lineHeight, previewSize - ImGui::CalcTextSize("...").x, 0, start, end, &next);
		draw->AddText(position, color, start, next);
		if (truncate)
			draw->AddText({position.x + ImGui::CalcTextSize(start, next).x, position.y}, color, "...");
		start = next;
		position.y += lineHeight;
	}
}

void DrawFolderIcon(ImDrawList& draw, ImVec2 pos, ImU32 color)
{
	draw.AddRectFilled(pos + ImVec2(3, 10), pos + ImVec2(26, 25), color, 4);
	draw.AddTriangleFilled(pos + ImVec2(22, 10), pos + ImVec2(34, 20), pos + ImVec2(22, 20), color);
	draw.AddRectFilled(pos + ImVec2(3, 17), pos + ImVec2(57, 51), color, 4);
}

void DrawCubeIcon(ImDrawList& draw, ImVec2 pos, ImU32 color)
{
	const ImVec2 corners[] = {{30, 4}, {53, 16}, {53, 43}, {30, 56}, {7, 43}, {7, 16}};
	for (int i = 0; i < 6; ++i)
		draw.AddLine(pos + corners[i], pos + corners[(i + 1) % 6], color, 2);
	for (int i : {1, 3, 5}) draw.AddLine(pos + ImVec2(30, 29), pos + corners[i], color, 2);
}
}

void WindowLibrary::DrawTreeView(float width)
{
	ImGui::SetNextWindowSizeConstraints({130, 0}, {width - 195, FLT_MAX});
	if (ImGui::BeginChild("Library##Hierarchy", {std::min(width * 0.25f, 300.0f), 0},
		ImGuiChildFlags_ResizeX | ImGuiChildFlags_Borders))
	{
		DrawFolderNode(*fsInstance->rootFolder);
		revealCurrent = false;
		RightClickMenu({ FileType::Background, *currentFolder });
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
		ImGui::SetNextItemOpen(true);

	ImGui::PushID(folder.path.c_str());
	const bool expanded = ImGui::TreeNodeEx("##folder", flags, "%s", folder.name.c_str());
	const Entry entry{ FileType::Folder, folder };
	if (revealCurrent && currentFolder == &folder) ImGui::SetScrollHereY();

	// A mouse press may start a drag. Navigate only on a completed label click.
	if (ImGui::IsItemDeactivated() && ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) &&
		!ImGui::IsMouseDragPastThreshold(0) &&
		ImGui::GetMousePos().x >= ImGui::GetItemRectMin().x + ImGui::GetTreeNodeToLabelSpacing())
		OpenEntry(entry);

	if (folder.parent) DragSource(entry);
	DropTarget(folder);
	RightClickMenu(entry);
	if (expanded)
	{
		if (!folder.scanned)
		{
			ProjectManager::FolderSystemUpdate(&folder);
			resInstance->requestFullFolderFileCheck = true;
		}
		ImGui::Indent();
		for (auto* child : folder.children) DrawFolderNode(*child);
		ImGui::Unindent();
	}
	ImGui::PopID();
}

void WindowLibrary::DrawBoxGrid()
{
	if (ImGui::BeginChild("Library##Browser", {0, 0}, 0, ImGuiWindowFlags_NoScrollbar))
	{
		DrawToolbar();
		ImGui::Separator();
		if (scrollToTop) ImGui::SetNextWindowScroll({-1, 0});
		if (ImGui::BeginChild("Library##BoxView"))
		{
			scrollToTop = false;
			DrawAssetGrid();
			if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(0))
				ClearSelection();
			RightClickMenu({ FileType::Background, *currentFolder });
		}
		ImGui::EndChild();
	}
	ImGui::EndChild();
}

void WindowLibrary::DrawToolbar()
{
	ImGui::BeginDisabled(!currentFolder->parent);
	if (ImGui::ArrowButton("##up", ImGuiDir_Left)) nextFolder = currentFolder->parent;
	ImGui::SetItemTooltip("Parent folder");
	ImGui::EndDisabled();
	ImGui::SameLine();

	const float size = ImGui::GetFrameHeight();
	ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x, size * 3, 580.f));
	const auto hint = "Search " + currentFolder->name;
	// Clip only the drawing. The icon remains part of the clickable input,
	// and long queries scroll behind it without tinting the frame twice.
	auto* draw = ImGui::GetWindowDrawList();
	const auto pos = ImGui::GetCursorScreenPos();
	draw->PushClipRect({pos.x + size, draw->GetClipRectMin().y}, draw->GetClipRectMax(), true);
	ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, size + 2);
	if (ImGui::InputTextWithHint("##search", hint.c_str(), &search))
	{
		ClearSelection();
		gridDirty = true;
		scrollToTop = true;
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
}

std::vector<WindowLibrary::Entry> WindowLibrary::VisibleEntries() const
{
	auto folders = currentFolder->children;
	auto files = currentFolder->projectItem;
	const auto byName = [](const auto* a, const auto* b) {
		return _stricmp(a->name.c_str(), b->name.c_str()) < 0;
	};
	std::ranges::sort(folders, byName);
	std::ranges::sort(files, byName);

	const auto matches = [&](const std::string& name) {
		return search.empty() || ImStristr(name.c_str(), nullptr, search.c_str(), nullptr) != nullptr;
	};
	std::vector<Entry> entries;
	entries.reserve(folders.size() + files.size());
	for (auto* folder : folders)
		if (matches(folder->name)) entries.push_back({ FileType::Folder, *folder });

	for (auto* file : files)
	{
		if (!matches(file->name)) continue;
		entries.push_back({ GetFileType(*file), *currentFolder, file });
		if (!file->active) continue;
		if (auto* model = dynamic_cast<ResourceModel*>(FindResource(*file)))
			for (auto* mesh : model->meshes)
				if (mesh) entries.push_back({ FileType::Mesh, *currentFolder, file, mesh });
	}
	return entries;
}

void WindowLibrary::DrawAssetGrid()
{
	thumbnails.BeginFrame();
	const size_t size = currentFolder->children.size() + currentFolder->projectItem.size();
	if (gridDirty || folderSize != size)
	{
		grid = VisibleEntries();
		gridDirty = false;
		folderSize = size;
	}
	if (grid.empty())
	{
		if (!search.empty()) ImGui::TextDisabled("No matching assets");
		return;
	}

	const float width = ImGui::GetContentRegionAvail().x;
	const int columns = std::max(1, static_cast<int>((width + columnSpacing) / (tileWidth + columnSpacing)));
	const int count = static_cast<int>(grid.size());
	const float rowHeight = previewSize + 8 + 2 * ImGui::GetFontSize() + rowSpacing;

	// Expanded meshes occupy ordinary cells. Clip complete, fixed-height rows.
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {columnSpacing, rowSpacing});
	ImGuiListClipper clipper;
	clipper.Begin((count + columns - 1) / columns, rowHeight);
	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
		{
			for (int col = 0; col < columns && row * columns + col < count; ++col)
			{
				if (col) ImGui::SameLine();
				DrawTile(grid, row * columns + col);
			}
		}
	}
	ImGui::PopStyleVar();
}

void WindowLibrary::DrawTile(const std::vector<Entry>& entries, int index)
{
	const auto& entry = entries[index];
	const auto& path = entry.Path();
	const auto& name = entry.item ? entry.item->name : entry.folder.name;
	const auto label = entry.mesh ? entry.mesh->GetUUID() : name;
	ImGui::PushID(path.c_str());
	if (entry.mesh) ImGui::PushID(entry.mesh);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const ImVec2 size{tileWidth, previewSize + 8 + 2 * ImGui::GetFontSize()};
	const bool clicked = ImGui::InvisibleButton("##tile", size);
	const bool hovered = ImGui::IsItemHovered();
	const bool toggle = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
	if (!entry.mesh)
	{
		if (clicked) Select(entries, index);
		if (hovered && ImGui::IsMouseClicked(1) && !selected.contains(path))
		{
			ClearSelection();
			selected.insert(path);
			anchor = path;
		}
		if (hovered && !toggle && ImGui::IsMouseDoubleClicked(0))
		{
			if (entry.options.canOpen) OpenEntry(entry);
			if (entry.options.canExpand)
			{
				entry.item->active = !entry.item->active;
				gridDirty = true;
			}
		}
	}

	const bool highlighted = !entry.mesh && selected.contains(path);
	if (highlighted || hovered)
	{
		const auto color = highlighted ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered;
		ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + size, ImGui::GetColorU32(color), 4);
	}
	DrawPreview(entry, pos + ImVec2(2, 2));
	DrawName(label, pos + ImVec2(2, previewSize + 6));
	ImGui::SetItemTooltip("%s", label.c_str());
	if (entry.options.canDrag) DragSource(entry);
	if (entry.type == FileType::Folder) DropTarget(entry.folder);
	if (entry.mesh) ImGui::PopID();
	else RightClickMenu(entry);
	ImGui::PopID();
}

void WindowLibrary::DrawPreview(const Entry& entry, ImVec2 pos)
{
	auto& draw = *ImGui::GetWindowDrawList();
	const auto color = ImGui::GetColorU32(ImGuiCol_Text);
	if (entry.type == FileType::Folder) return DrawFolderIcon(draw, pos, color);
	if (entry.type == FileType::Model || entry.type == FileType::Mesh) return DrawCubeIcon(draw, pos, color);
	if (entry.type == FileType::Shader)
	{
		draw.AddRect(pos + ImVec2(4, 9), pos + ImVec2(56, 51), color, 5, 2);
		draw.AddLine(pos + ImVec2(4, 18), pos + ImVec2(56, 18), color, 2);
		draw.AddText(pos + ImVec2(12, 26), color, "< / >");
		return;
	}
	if (entry.type == FileType::Scene)
	{
		draw.AddRect(pos + ImVec2(4, 9), pos + ImVec2(56, 51), color, 5, 2);
		draw.AddCircleFilled(pos + ImVec2(41, 22), 6, color);
		draw.AddTriangleFilled(pos + ImVec2(8, 46), pos + ImVec2(23, 24), pos + ImVec2(38, 46), color);
		draw.AddTriangleFilled(pos + ImVec2(25, 46), pos + ImVec2(40, 32), pos + ImVec2(52, 46), color);
		return;
	}

	if (entry.type == FileType::Texture)
	{
		if (auto* texture = dynamic_cast<ResourceTexture*>(FindResource(*entry.item)))
		{
			auto image = thumbnails.Get(*texture);
			if (image.handle)
			{
				const float scale = previewSize / std::max(image.width, image.height);
				const ImVec2 size{image.width * scale, image.height * scale};
				const ImVec2 start = pos + (ImVec2(previewSize, previewSize) - size) * .5f;
				draw.AddImageRounded(Graphics::uiTexture(image.handle), start, start + size,
					{0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f}, IM_COL32_WHITE, 3);
				return;
			}
		}
	}

	const auto icon = ImGui::GetCurrentContext()->GetLabelIcon(entry.options.icon);
	if (icon) draw.AddImage(icon, pos, pos + ImVec2(previewSize, previewSize), {0, 0}, {1, 1}, color);
	else draw.AddRect(pos + ImVec2(8, 4), pos + ImVec2(52, 56), color, 3);
}

void WindowLibrary::ClearSelection()
{
	selected.clear();
	anchor.clear();
}

void WindowLibrary::Select(const std::vector<Entry>& entries, int index)
{
	const auto& path = entries[index].Path();
	const auto& io = ImGui::GetIO();
	if (io.KeyShift && !anchor.empty())
	{
		const auto start = std::ranges::find(entries, anchor, &Entry::Path);
		if (start != entries.end())
		{
			const int first = static_cast<int>(start - entries.begin());
			for (int i = std::min(first, index); i <= std::max(first, index); ++i)
				if (!entries[i].mesh) selected.insert(entries[i].Path());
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
		auto* parent = entry.item ? &entry.folder : entry.folder.parent;
		if (selected.contains(path))
		{
			for (const auto& source : selected)
				dragged.push_back({parent, source, nullptr, ProjectManager::GetFilename(source, true)});
		}
		else
		{
			dragged.push_back({parent, path, nullptr, ProjectManager::GetFilename(path, true)});
		}
	}

	// Only a single file can be assigned to a component or opened in the scene.
	if (dragged.size() > 1 || !entry.item)
		ImGui::SetDragDropPayload("LibraryPaths", path.c_str(), path.size() + 1);
	else if (entry.type == FileType::Script)
		ImGui::SetDragDropPayload("ScriptPath", path.c_str(), path.size() + 1);
	else if (const auto& id = entry.item->resUuid; !id.empty())
		ImGui::SetDragDropPayload("ContentBrowserItem", id.c_str(), id.size() + 1);
	else
		ImGui::SetDragDropPayload("LibraryPaths", path.c_str(), path.size() + 1);

	if (dragged.size() == 1) ImGui::TextUnformatted(dragged.front().name.c_str());
	else ImGui::Text("%zu items", dragged.size());
	ImGui::EndDragDropSource();
}

void WindowLibrary::DropTarget(ProjectFolder& folder)
{
	if (dragged.empty() || ScriptUI::scene().Playing() || !ImGui::BeginDragDropTarget()) return;
	for (auto type : {"LibraryPaths", "ContentBrowserItem", "ScriptPath"})
		if (ImGui::AcceptDragDropPayload(type)) dropFolder = &folder;
	ImGui::EndDragDropTarget();
}
