#include "AudioEditor.h"
#include "WindowCodeEditor.h"
#include "WindowLibrary.h"
#include "PrefabEditor.h"

#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ResourceTexture.h"

#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"

#include "LibraryThumbnails.h"

#include "RenderingPackage.h"
#include "JsonDocument.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iterator>
#include <map>
#include <shlobj.h>
#include <utility>
#include "ProjectHistory.h"

namespace fs = std::filesystem;

namespace
{
	float HeaderHeight()
	{
		return std::max(35.f, ImGui::GetFrameHeight() + 10.f);
	}
}

#pragma region Window lifecycle

WindowLibrary::WindowLibrary(LibraryThumbnails& thumbnails, bool enabled) : Window(enabled), thumbnails(thumbnails)
{
	name = "Library";
}

void WindowLibrary::Start()
{
	fsInstance = FileSystemProperties::Instance();
	resInstance = ResourceProperties::Instance();
	NavigateTo(*fsInstance->rootFolder);
}

void WindowLibrary::LoadZoom(const pugi::xml_node& settings)
{
	view.SetZoom(settings.attribute("zoom").as_float(.25f));
	const float height = settings.attribute("drawerHeight").as_float(.35f);
	drawer.height = std::isfinite(height) && height > 0 && height < 1 ? height : .35f;
}

void WindowLibrary::SaveZoom(pugi::xml_node settings) const
{
	if (!settings.attribute("zoom")) settings.append_attribute("zoom");
	settings.attribute("zoom") = view.zoom;
	if (!settings.attribute("drawerHeight")) settings.append_attribute("drawerHeight");
	settings.attribute("drawerHeight") = drawer.height;
}

void WindowLibrary::HandleDrawerInput(const ImGuiViewport& viewport)
{
	const auto& io = ImGui::GetIO();
	const auto* payload = ImGui::GetDragDropPayload();
	if (!enabled && payload && (payload->IsDataType("Nodes") || payload->IsDataType("VaultAssets")) &&
		!ScriptUI::Scene().Playing())
	{
		const float bottom = viewport.Pos.y + viewport.Size.y;
		const ImRect edge(viewport.Pos.x, bottom - ImGui::GetFontSize(), viewport.Pos.x + viewport.Size.x, bottom);
		if (edge.Contains(io.MousePos))
		{
			enabled = true;
			keepFocus = true;
		}
	}

	const auto* hovered = ImGui::GetCurrentContext()->HoveredWindow;
	const bool scene = hovered && hovered->ID == ImHashStr("Scene");
	if (payload && ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		if (scene && !drawer.placementSource && dragged.size() == 1 && payload->IsDataType("ContentBrowserItem") &&
			!ScriptUI::Scene().Playing())
		{
			const auto* asset = resInstance->Find<Resource>(static_cast<const char*>(payload->Data));
			if (asset)
			{
				const auto type = asset->GetType();
				if (type == RESOURCE_TYPE::MODEL || type == RESOURCE_TYPE::PREFAB || type == RESOURCE_TYPE::AUDIO_CLIP)
				{
					drawer.placementSource = payload->SourceId;
				}
			}
		}
		// The source tile can become completely clipped while the header is showing.
		if (drawer.placementSource) ImGui::KeepAliveID(drawer.placementSource);
		return;
	}

	// A clipped source tile cannot process its release. Finish its gesture before History records the drop.
	if (drawer.placementSource && ImGui::GetActiveID() == drawer.placementSource)
	{
		ImGui::ClearActiveID();
	}
	drawer.placementSource = 0;
}

void WindowLibrary::Slide(float target)
{
	drawer.opening = drawer.target == 0 && target > 0;
	if (drawer.target != target)
	{
		drawer.start = drawer.visible;
		drawer.target = target;
		drawer.progress = 0;
	}
	drawer.progress = std::min(1.f, drawer.progress + ImGui::GetIO().DeltaTime / .18f);
	const float t = drawer.progress;
	drawer.visible = std::lerp(drawer.start, target, t * t * (3.f - 2.f * t));
}

void WindowLibrary::ResetSlide()
{
	drawer = {.height = drawer.height};
}

float WindowLibrary::DrawerHeight(float viewportHeight) const
{
	const float header = HeaderHeight();
	const float maximum = std::max(header, viewportHeight - header);
	const float minimum = std::min(maximum, header + 5.f * ImGui::GetFrameHeightWithSpacing());
	return std::clamp(std::round(viewportHeight * drawer.height), minimum, maximum);
}

float WindowLibrary::VisibleHeight() const
{
	return std::ceil(drawer.visible * DrawerHeight(ImGui::GetMainViewport()->Size.y));
}

void WindowLibrary::SlideDrawer()
{
	const auto& viewport = *ImGui::GetMainViewport();
	if (hidden || viewport.Size.x < 1 || viewport.Size.y < 1)
	{
		ResetSlide();
		return;
	}
	float target = enabled ? 1.f : 0.f;
	if (enabled && drawer.placementSource) target = HeaderHeight() / DrawerHeight(viewport.Size.y);
	Slide(target);
}

void WindowLibrary::DrawDrawer()
{
	const auto& viewport = *ImGui::GetMainViewport();
	if (hidden || viewport.Size.x < 1 || viewport.Size.y < 1) return;
	HandleDrawerInput(viewport);
	const float visible = VisibleHeight();
	if (visible <= 0) return;

	// Slide the full-sized browser under the bottom edge so scrolling and layout stay stable.
	ImGui::SetNextWindowViewport(viewport.ID);
	ImGui::SetNextWindowPos({viewport.Pos.x, viewport.Pos.y + viewport.Size.y - visible});
	ImGui::SetNextWindowSize({viewport.Size.x, DrawerHeight(viewport.Size.y)});
	if (drawer.opening && !keepFocus) ImGui::SetNextWindowFocus();
	Update();
}

void WindowLibrary::DrawHeader()
{
	const auto pos = ImGui::GetWindowPos();
	const float width = ImGui::GetWindowWidth();
	const float height = HeaderHeight();
	const float button = ImGui::GetFrameHeight();
	const float padding = ImGui::GetStyle().WindowPadding.x;
	const float center = pos.y + (height + 4.f) * .5f;
	const float font = ImGui::GetFontSize();
	const auto tint = ImGui::GetColorU32(ImGuiCol_Text);
	auto* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, ImGui::GetColorU32(ImGuiCol_TitleBgActive));
	if (drawer.visible == 1 && enabled)
	{
		ImGui::SetCursorScreenPos(pos);
		ImGui::InvisibleButton("##DrawerHeight", {width, 5});
		if (ImGui::IsItemHovered() || ImGui::IsItemActive())
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
			draw->AddRectFilled(pos, {pos.x + width, pos.y + 3}, ImGui::GetColorU32(ImGuiCol_SeparatorActive));
		}
		if (ImGui::IsItemActive())
		{
			const auto& viewport = *ImGui::GetMainViewport();
			const float bottom = viewport.Pos.y + viewport.Size.y;
			drawer.height = std::clamp((bottom - ImGui::GetMousePos().y) / viewport.Size.y, .1f, .95f);
		}
	}

	float left = pos.x + padding;
	const float right = pos.x + width - padding;
	if (auto icon = ImGui::GetLabelIcon("Library"))
	{
		draw->AddImage(icon, {left, center - font * .5f}, {left + font, center + font * .5f}, {0, 0}, {1, 1}, tint);
		left += font + padding;
	}
	const float textY = center - font * .5f;
	float end = right - button - padding;
	std::string title = "Library   /   " + currentFolder->path;
	if (drawer.placementSource && !dragged.empty())
	{
		constexpr const char* cancel = "Esc - Cancel";
		end = right - ImGui::CalcTextSize(cancel).x;
		draw->AddText({end, textY}, tint, cancel);
		end -= padding;
		title += "   /   " + dragged.front().name;
	}
	else
	{
		ImGui::SetCursorScreenPos({right - button, center - button * .5f});
		// Match the options button that other windows draw in their tab bar.
		const auto hover = ImGui::GetStyleColorVec4(ImGuiCol_TabHovered);
		ImGui::PushStyleColor(ImGuiCol_Button, 0);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
		ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().FramePadding.y);
		const bool clicked = ImGui::IconButton("Icon.More", "Library options");
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);
		if (clicked) ImGui::OpenPopup("##LibraryOptions");
		if (ImGui::BeginPopup("##LibraryOptions"))
		{
			DrawOptions();
			ImGui::EndPopup();
		}
	}
	if (end > left) ImGui::RenderTextEllipsis(draw, {left, textY}, {end, textY + font}, end, title.c_str(), nullptr, nullptr);
	ImGui::SetCursorScreenPos({pos.x + padding, pos.y + height + ImGui::GetStyle().ItemSpacing.y});
}

void WindowLibrary::Update()
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse;
	if (keepFocus) flags |= ImGuiWindowFlags_NoFocusOnAppearing;
	if (!enabled) flags |= ImGuiWindowFlags_NoInputs;
	ImGui::SetNextWindowDockID(0);
	if (ImGui::Begin(name.c_str(), nullptr, flags))
	{
		if (keepFocus) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
		// NewFrame may already have cancelled the payload. Keep dragged until after the
		// shortcut checks so Escape cannot cancel placement and dismiss the drawer together.
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !clipboard.cut &&
			CanUseShortcuts() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			enabled = false;
		}
		DrawHeader();
		if (!inspection) SynchronizeScripts();
		dropHint = std::exchange(nextDropHint, {});

		const float width = ImGui::GetContentRegionAvail().x;
		if (width >= 340)
		{
			DrawTreeView(width);
			ImGui::SameLine(0, 5);
		}
		DrawBoxGrid();
		PopUpFileName();
		RenameDialog();

		// Commit only after the tree and grid have released their iterators.
		if (!pendingDelete.empty())
		{
			if (ProjectHistory::current) ProjectHistory::current->RequestDelete(pendingDelete);
			pendingDelete.clear();
		}

		if (dropFolder)
		{
			for (auto& move : dragged)
			{
				move.destination = dropFolder;
			}
			// Releasing over the folder that already holds the items is a cancelled drag.
			const bool unchanged = dragged.empty() || dragged.front().parent == dropFolder;
			moveError = unchanged ? "" : ApplyMoves(dragged);
			if (!moveError.empty()) ImGui::OpenPopup("Cannot move or copy assets");
			dropFolder = nullptr;
		}

		if (pasteFolder)
		{
			Paste(*pasteFolder);
			pendingDuplicate.clear();
			if (!moveError.empty()) ImGui::OpenPopup("Cannot move or copy assets");
			pasteFolder = nullptr;
		}

		if (!ImGui::GetDragDropPayload())
		{
			dragged.clear();
			dragPath.clear();
		}
		else if (!dragged.empty() && !drawer.placementSource && ImGui::BeginTooltip())
		{
			if (dragged.size() == 1) ImGui::TextUnformatted(dragged.front().name.c_str());
			else ImGui::Text("%zu items", dragged.size());
			if (!dropHint.empty()) ImGui::TextUnformatted(dropHint.c_str());
			ImGui::EndTooltip();
		}

		if (nextFolder)
		{
			NavigateTo(*nextFolder);
			nextFolder = nullptr;
		}
		if (!pendingReveal.empty())
		{
			RevealFile(std::exchange(pendingReveal, {}), true);
		}

		if (ImGui::BeginPopupModal("Cannot move or copy assets", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::PushTextWrapPos(420);
			ImGui::TextUnformatted(moveError.c_str());
			ImGui::PopTextWrapPos();

			if (ImGui::Button("OK"))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}
	}
	ImGui::End();
	keepFocus = false;
}

#pragma endregion

#pragma region File types and capabilities

const std::string& WindowLibrary::Entry::Path() const
{
	return item ? item->path : folder.path;
}

WindowLibrary::FileType WindowLibrary::GetFileType(const ProjectItem& item)
{
	switch (ModuleResources::GetResourceType(item.extension))
	{
		case RESOURCE_TYPE::SCRIPT:
			return FileType::Script;

		case RESOURCE_TYPE::ANIMATION_DATA:
		case RESOURCE_TYPE::JSON_DOCUMENT:
			return FileType::Json;

		case RESOURCE_TYPE::UI_STYLE:
		case RESOURCE_TYPE::UI_THEME:
		case RESOURCE_TYPE::UI_ANIMATION:
		case RESOURCE_TYPE::UI_ATLAS:
		case RESOURCE_TYPE::PLAIN_TEXT:
			return FileType::PlainText;

		case RESOURCE_TYPE::MARKDOWN:
			return FileType::Markdown;

		case RESOURCE_TYPE::AUDIO_CLIP: return FileType::AudioClip;
		case RESOURCE_TYPE::AUDIO_PLAYLIST: return FileType::Playlist;
		case RESOURCE_TYPE::SKYBOX: return FileType::Skybox;
		case RESOURCE_TYPE::LIGHTING: return FileType::Lighting;
		case RESOURCE_TYPE::RENDER_PROFILE: return FileType::PostProcessingProfile;
		case RESOURCE_TYPE::RENDER_TEXTURE: return FileType::RenderTexture;
		case RESOURCE_TYPE::MATERIAL:
			return FileType::Material;

		case RESOURCE_TYPE::SHADER:
			return FileType::Shader;

		case RESOURCE_TYPE::MODEL:
			return FileType::Model;

		case RESOURCE_TYPE::MESH:
			return FileType::Mesh;

		case RESOURCE_TYPE::TEXTURE:
			return FileType::Texture;

		case RESOURCE_TYPE::SCENE:
			return FileType::Scene;
		case RESOURCE_TYPE::PREFAB:
			return FileType::Prefab;

		default:
			return FileType::Unknown;
	}
}

WindowLibrary::FileOptions WindowLibrary::OptionsFor(FileType type)
{
	switch (type)
	{
		case FileType::Background:
			return {
				.canCreate = true};

		case FileType::Folder:
			return {.canOpen = true,
				.canCreate = true,
				.canRename = true,
				.canDelete = true,
				.canDrag = true};

		case FileType::Script:
			return {.icon = "Library.CSharp",
				.canOpen = true,
				.canRename = true,
				.canDelete = true,
				.canDrag = true};

		case FileType::Prefab:
		case FileType::Json:
		case FileType::PlainText:
		case FileType::Markdown:
		case FileType::Shader:
			return {
				.canOpen = true,
				.canRename = true,
				.canDelete = true,
				.canDrag = true};

		case FileType::Model:
			return {
				.canRename = true,
				.canDelete = true,
				.canExpand = true,
				.canDrag = true};

		case FileType::AudioClip:
		case FileType::Playlist:
			return {.icon = "Vault.Music", .canRename = true, .canDelete = true, .canDrag = true};

		case FileType::Skybox:
		case FileType::Lighting:
		case FileType::PostProcessingProfile:
		case FileType::RenderTexture:
		case FileType::Material:
			return {
				.icon = "Library.Material",
				.canRename = true,
				.canDelete = true,
				.canDrag = true};

		case FileType::Scene:
			return {.canOpen = true,
				.canRename = true,
				.canDelete = true,
				.canDrag = true};

		case FileType::Mesh:
		case FileType::Texture:

		case FileType::Unknown:
			return {
				.canRename = true,
				.canDelete = true,
				.canDrag = true};
	}
	return {};
}

#pragma endregion

#pragma region File operations

void WindowLibrary::FocusLibrary()
{
	if (revealLibrary)
	{
		revealLibrary();
		return;
	}
	enabled = true;
	ImGui::SetWindowCollapsed(name.c_str(), false);
	ImGui::SetWindowFocus(name.c_str());
}

void WindowLibrary::SearchAllAssets()
{
	allAssets = true;
	typeFilter = 0;
	search.clear();
	previousSearch = {};
	ResetResults();
	focusSearch = true;
	FocusLibrary();
}

bool WindowLibrary::RevealFile(const std::string& path, bool inspect)
{
	const auto slash = path.find_last_of('/');
	if (slash == path.npos || !fsInstance->CanUserRead(path)) return false;
	auto* folder = LibraryFiles::FindFolder(path.substr(0, slash));
	if (!folder || !folder->CanUserRead()) return false;
	if (!folder->GetFile(path)) ProjectManager::FolderSystemUpdate(folder);
	if (!folder->GetFile(path)) return false;

	const auto target = path;
	NavigateTo(*folder, inspect);
	selected.insert(target);
	anchor = revealTile = target;
	FocusLibrary();
	return true;
}

void WindowLibrary::RestoreSearch()
{
	auto* folder = LibraryFiles::FindFolder(previousSearch.folder);
	if (!folder || !folder->CanUserRead()) folder = fsInstance->rootFolder;
	NavigateTo(*folder);
	allAssets = true;
	search = std::move(previousSearch.query);
	typeFilter = previousSearch.type;
	selected = std::move(previousSearch.selected);
	anchor = std::move(previousSearch.anchor);
	inspectedMesh = std::move(previousSearch.mesh);
	restoreScroll = previousSearch.scroll;
	previousSearch = {};
}

void WindowLibrary::NavigateTo(ProjectFolder& folder, bool inspect)
{
	if (allAssets)
	{
		// Back must survive deletes and reloads, so remember paths, not grid pointers.
		previousSearch = {currentFolder->path, search, anchor, inspectedMesh, typeFilter, gridScroll, std::move(selected)};
	}
	currentFolder = &folder;
	fsInstance->currentFolder = currentFolder;
	ProjectManager::FolderSystemUpdate(currentFolder);
	resInstance->requestFolderFileCheck = true;
	allAssets = false;
	typeFilter = 0;
	focusSearch = false;
	search.clear();
	revealTile.clear();
	restoreScroll = -1;
	gridDirty = true;
	ClearSelection(inspect);
	box = {};
	scrollToTop = true;
	revealCurrent = true;
}

void WindowLibrary::SynchronizeScripts()
{
	if (currentFolder->ReadOnly() && !allAssets) return;
	const auto& project = Authoring::GetProject();
	if (!gridDirty && scriptVersion == project.Version())
	{
		return;
	}

	const bool initialized = scriptVersion != 0;
	scriptVersion = project.Version();
	const auto& scripts = project.Buffers();

	// Keep script files in sync without invalidating the resource manager's cached non-script items.
	auto removed = [&](ProjectItem* item)
	{
		if (GetFileType(*item) != FileType::Script || scripts.contains(item->path)) return false;
		selected.erase(item->path);
		gridDirty = true;
		delete item;
		return true;
	};
	if (!currentFolder->ReadOnly()) std::erase_if(currentFolder->projectItem, removed);

	std::vector<std::string> paths;

	for (const auto& [path, document] : scripts)
	{
		paths.push_back(path);
	}

	if (scannedScripts != paths)
	{
		// Code Editor can create or relocate a script in a different, already scanned folder.
		if (initialized)
		{
			std::vector<std::string> changed;
			std::ranges::set_symmetric_difference(paths, scannedScripts, std::back_inserter(changed));
			std::set<ProjectFolder*> refresh;
			for (const auto& path : changed)
			{
				if (!fsInstance->CanUserRead(path) || !fsInstance->CanUserWrite(path)) continue;
				auto* folder = LibraryFiles::FindFolder(path.substr(0, path.find_last_of('/')));
				if (folder && folder != currentFolder && folder->scanned) refresh.insert(folder);
			}
			for (auto* folder : refresh)
			{
				std::erase_if(folder->projectItem, removed);
				ProjectManager::FolderSystemUpdate(folder);
			}
		}
		if (allAssets) gridDirty = true;
		ProjectManager::FolderSystemUpdate(currentFolder);
		scannedScripts = std::move(paths);
		resInstance->requestFolderFileCheck = true;
	}
}

void WindowLibrary::OpenEntry(const Entry& entry)
{
	if (entry.folder.ReadOnly() && entry.type != FileType::Folder)
	{
		if (entry.Path().starts_with(RenderingPackage::root))
			EditorProperties::Instance()->codeEditor->OpenDocument(entry.Path());
		return;
	}
	switch (entry.type)
	{
		case FileType::Folder:
			nextFolder = &entry.folder;
			break;
		case FileType::Scene:
			if (ProjectHistory::current) ProjectHistory::current->Switch(entry.Path());
			break;
		case FileType::Script:
			ScriptUI::Open(entry.Path());
			break;
		case FileType::Prefab:
			PrefabEditor::Open(entry.item->resUuid);
			break;
		case FileType::Json:
		case FileType::PlainText:
		case FileType::Markdown:
			EditorProperties::Instance()->codeEditor->OpenDocument(entry.Path());
			break;
		case FileType::Shader:
			EditorProperties::Instance()->codeEditor->OpenShader(entry.item->resUuid);
			break;
	}
}

Resource* WindowLibrary::FindResource(const ProjectItem& item) const
{
	const auto it = resInstance->resources.find(item.resUuid);
	if (it == resInstance->resources.end() || !it->second || it->second->GetAssetsFile() != item.path)
	{
		return nullptr;
	}

	return it->second;
}

void WindowLibrary::DeleteResource(ProjectItem* item, ProjectFolder* folder)
{
	Resource* resource = FindResource(*item);
	if (!resource)
	{
		return;
	}

	if ((resource->GetType() >= RESOURCE_TYPE::UI_STYLE || resource->GetType() == RESOURCE_TYPE::SHADER ||
		 IsEditorDocument(resource->GetType())) &&
		!EditorProperties::Instance()->codeEditor->PrepareDeleteDocument(item->path))
		return;

	if (!ProjectManager::RemoveFile(item->path)) return;
	const auto cache = resource->GetProjectFile();
	if (!cache.empty() && ProjectManager::Exists(cache)) ProjectManager::RemoveFile(cache);
	if (ProjectManager::Exists(item->GetMeta())) ProjectManager::RemoveFile(item->GetMeta());

	thumbnails.Remove(item->resUuid);
	gridDirty = true;
	selected.erase(item->path);
	resInstance->resources.erase(item->resUuid);
	std::erase((folder ? folder : currentFolder)->projectItem, item);
	delete item;

	// Detach live references now. ModuleResources releases the resource next frame.
	resource->PlanDelete();
	resInstance->planDeleteLib.push_back(resource);
}

bool WindowLibrary::CanUseShortcuts() const
{
	return !box.pressed && dragged.empty() && !ImGui::GetDragDropPayload() &&
		!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

void WindowLibrary::Shortcuts(bool tree)
{
	if (!CanUseShortcuts() || ScriptUI::Scene().Playing()) return;
	if ((tree || !allAssets) && currentFolder->ReadOnly()) return;

	if (clipboard.cut && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) clipboard = {};
	if (!currentFolder->ReadOnly() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) pasteFolder = currentFolder;

	auto* parent = tree ? currentFolder->parent : currentFolder;
	if (!parent || (tree && parent->ReadOnly()) || (!tree && selected.empty())) return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_2))
	{
		if (tree)
		{
			BeginRename({FileType::Folder, *currentFolder});
		}
		else if (selected.size() == 1)
		{
			auto entry = std::ranges::find(grid, *selected.begin(), &Entry::Path);
			if (entry != grid.end() && !entry->mesh && entry->options.canRename && !entry->folder.ReadOnly())
			{
				BeginRename(*entry);
			}
		}
		return;
	}

	const bool remove = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
	const bool duplicate = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D);
	const bool cut = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X);
	const bool copy = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C);
	if (!remove && !duplicate && !cut && !copy) return;

	std::vector<std::string> targets;
	if (tree) targets.push_back(currentFolder->path);
	else targets.assign(selected.begin(), selected.end());
	if (allAssets && std::ranges::any_of(targets, [&](const auto& path) { return !fsInstance->CanUserWrite(path); })) return;
	if (remove) pendingDelete = std::move(targets);
	else if (duplicate)
	{
		pasteFolder = parent;
		pendingDuplicate = std::move(targets);
	}
	else StoreClipboard(targets, cut);
}

void WindowLibrary::StoreClipboard(const std::vector<std::string>& paths, bool cut)
{
	clipboard = {paths, cut};
}

bool WindowLibrary::IsCut(const std::string& path) const
{
	return clipboard.cut && std::ranges::any_of(clipboard.paths, [&](const std::string& source)
	{
		return LibraryFiles::Contains(source, path);
	});
}

void WindowLibrary::Paste(ProjectFolder& folder)
{
	moveError.clear();
	const bool duplicate = !pendingDuplicate.empty();
	const bool cut = !duplicate && clipboard.cut;
	const auto& paths = duplicate ? pendingDuplicate : clipboard.paths;
	std::vector<LibraryFiles::Move> items;
	std::map<ProjectFolder*, std::set<std::string>> names;
	for (const auto& path : paths)
	{
		auto* parent = LibraryFiles::FindFolder(path.substr(0, path.find_last_of('/')));
		const auto source = Projects::FromUtf8(path);
		if (!parent || !fs::exists(source))
		{
			moveError = "This item no longer exists: " + path;
			return;
		}
		if (cut && parent == &folder) continue;
		auto* destination = duplicate ? parent : &folder;
		auto& reserved = names[destination];
		const auto name = LibraryFiles::UniqueName(destination->path, ProjectManager::GetFilename(path, true), fs::is_directory(source), reserved);
		reserved.insert(name);
		items.push_back({parent, path, destination, name});
	}

	if (cut)
	{
		if (!items.empty()) moveError = ApplyMoves(items);
		if (moveError.empty()) clipboard = {};
		return;
	}

	if (items.empty()) return;
	moveError = ScriptUI::Scene().Playing() ? "Stop Play before copying assets." : LibraryFiles::Copy(items, *resInstance);
	if (!moveError.empty()) return;
	gridDirty = true;
	if (duplicate && &folder != currentFolder)
	{
		nextFolder = LibraryFiles::FindFolder(items.front().Target());
		return;
	}
	if (!allAssets && &folder != currentFolder) return;
	ClearSelection();
	for (const auto& item : items)
	{
		const auto target = item.Target();
		const auto& label = allAssets ? target : item.name;
		if (duplicate && !search.empty() && !ImStristr(label.c_str(), nullptr, search.c_str(), nullptr))
		{
			search.clear();
		}
		selected.insert(target);
	}
}

#pragma endregion

#pragma region Rename and move

void WindowLibrary::BeginRename(const Entry& entry)
{
	rename = {};
	rename.parent = entry.item ? &entry.folder : entry.folder.parent;
	rename.path = entry.Path();
	rename.name = entry.item ? entry.item->name : entry.folder.name;
	if (entry.item && !entry.item->extension.empty())
	{
		rename.suffix = "." + entry.item->extension;
		rename.name.resize(rename.name.size() - rename.suffix.size());
	}
	rename.open = true;
}

void WindowLibrary::RenameDialog()
{
	if (rename.open)
	{
		ImGui::OpenPopup("Rename");
		rename.open = false;
	}
	if (!ImGui::BeginPopupModal("Rename", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

	ImGui::TextUnformatted(rename.path.c_str());

	if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(300);
	const bool enter = ImGui::InputText("##name", &rename.name,
		ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);

	if (ImGui::IsItemEdited()) rename.error.clear();

	if (!rename.suffix.empty())
	{
		ImGui::SameLine();
		ImGui::TextUnformatted(rename.suffix.c_str());
	}

	const std::string filename = rename.name + rename.suffix;
	const bool valid = LibraryFiles::ValidName(rename.name) && LibraryFiles::ValidName(filename);
	if (!valid) ImGui::TextUnformatted("Enter a valid name without a path.");
	else if (!rename.error.empty()) ImGui::TextWrapped("%s", rename.error.c_str());

	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
	ImGui::SameLine();
	ImGui::BeginDisabled(!valid);
	if (ImGui::Button("Rename") || (valid && enter))
	{
		LibraryFiles::Move change{rename.parent, rename.path, rename.parent, filename};
		rename.error = change.source == change.Target() ? "" : ApplyMoves({change});
		if (rename.error.empty()) ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::EndPopup();
}

std::string WindowLibrary::ApplyMoves(const std::vector<LibraryFiles::Move>& moves, bool background)
{
	if (ScriptUI::Scene().Playing()) return "Stop Play before moving assets.";
	try
	{
		if (ProjectHistory::current)
		{
			for (auto& move : moves)
			{
				ProjectHistory::current->Protect(move.source);
			}
		}
	}
	catch (const std::exception& e)
	{
		return e.what();
	}

	// Moving needs the saved text on disk. Put unsaved script edits back afterwards.
	auto& project = Authoring::GetProject();
	struct Draft
	{
		std::string path, target, text;
	};
	std::vector<Draft> drafts;
	for (const auto& [path, document] : project.Buffers())
	{
		if (background || !document.Dirty() || document.conflict) continue;
		for (const auto& move : moves)
		{
			if (!LibraryFiles::Contains(move.source, path)) continue;
			drafts.push_back({path, move.Target() + path.substr(move.source.size()), document.text});
			break;
		}
	}
	for (const auto& draft : drafts)
	{
		const auto& document = project.Buffers().at(draft.path);
		const auto saved = document.disk;
		project.Edit(draft.path, document.revision, saved);
	}
	const auto error = LibraryFiles::Apply(moves, *resInstance);
	for (const auto& draft : drafts)
	{
		const auto& path = error.empty() ? draft.target : draft.path;
		project.Edit(path, project.Buffers().at(path).revision, draft.text);
	}
	if (!error.empty()) return error;

	if (!background) ClearSelection();
	gridDirty = true;
	for (const auto& move : moves)
	{
		EditorProperties::Instance()->codeEditor->AssetMoved(move.source, move.Target(), background);
		for (auto& path : clipboard.paths)
		{
			if (LibraryFiles::Contains(move.source, path)) path.replace(0, move.source.size(), move.Target());
		}
		if ((!background || selected.erase(move.source)) && (allAssets || move.destination == currentFolder)) selected.insert(move.Target());
	}
	if (!background) revealCurrent = true;
	return {};
}

#pragma endregion

#pragma region Right-click menu

std::string WindowLibrary::UsageTarget() const
{
	if (selected.size() != 1 || !inspectedMesh.empty()) return {};
	const auto& path = *selected.begin();
	auto* folder = LibraryFiles::FindFolder(path.substr(0, path.find_last_of('/')));
	if (!folder || !folder->CanUserRead()) return {};
	auto* file = folder->GetFile(path);
	if (!file || (file->resUuid.empty() && !file->hasMeta && GetFileType(*file) != FileType::Scene)) return {};
	return path;
}

void WindowLibrary::RightClickMenu(const Entry& entry, bool tree)
{
	constexpr auto flags = ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverExistingPopup;
	const bool open = entry.type == FileType::Background
		? ImGui::BeginPopupContextWindow("LibraryMenu", flags | ImGuiPopupFlags_NoOpenOverItems)
		: ImGui::BeginPopupContextItem("LibraryMenu", flags);
	if (!open) return;

	auto options = entry.options;
	if (entry.folder.ReadOnly())
	{
		options.canOpen = entry.type == FileType::Folder || (entry.item && entry.Path().starts_with(RenderingPackage::root));
		options.canCreate = options.canRename = options.canDelete = false;
	}
	if (options.canOpen && ImGui::MenuItem("Open")) OpenEntry(entry);
	if (entry.item && entry.Path().starts_with(RenderingPackage::root) && RenderingPackage::CanCopy(entry.Path()) &&
		ImGui::MenuItem("Create editable copy in Assets...", nullptr, false, !ScriptUI::Scene().Playing()))
	{
		const auto type = entry.type == FileType::Shader ? FileType::Shader : FileType::ShaderInclude;
		auto name = Projects::Utf8(Projects::FromUtf8(entry.Path()).stem());
		if (name == "Lightsteam") name = "MyLightsteam";
		newFileData = {type, fsInstance->rootFolder, name, true};
		newFileData.packageSource = entry.Path();
	}
	if (options.canCreate) DrawNewMenu(entry.folder);
	if (options.canExpand && ImGui::MenuItem("Show meshes", nullptr, &entry.item->active))
	{
		gridDirty = true;
	}

	if (entry.type == FileType::Texture && entry.item && !entry.folder.ReadOnly())
	{
		auto* texture = dynamic_cast<ResourceTexture*>(FindResource(*entry.item));
		if (texture && ImGui::MenuItem("Linear data (normal maps, masks)", nullptr, texture->linear, !ScriptUI::Scene().Playing()))
		{
			texture->SetLinear(!texture->linear);
		}
	}

	if (options.canOpen || options.canCreate || options.canExpand) ImGui::Separator();
	if (entry.item && !entry.mesh && findUsages && UsageTarget() == entry.Path() && ImGui::MenuItem("Find Usages"))
	{
		findUsages(entry.Path());
	}
	DrawPathActions(entry);

	const bool root = !entry.item && !entry.folder.parent;
	const bool renameable = options.canRename && !root;
	const bool deletable = options.canDelete && !root;
	const bool editable = !ScriptUI::Scene().Playing();
	// Opening the menu on a tile also selects it. The tree has no selection of its own.
	std::vector<std::string> targets(selected.begin(), selected.end());
	if (tree) targets = {entry.Path()};
	const bool writable = editable && (!allAssets || std::ranges::all_of(targets, [&](const auto& path)
	{
		return fsInstance->CanUserWrite(path);
	}));
	if (deletable || options.canCreate) ImGui::Separator();
	if (deletable && ImGui::MenuItem("Cut", "Ctrl+X", false, writable)) StoreClipboard(targets, true);
	if (deletable && ImGui::MenuItem("Copy", "Ctrl+C", false, writable)) StoreClipboard(targets, false);
	if (options.canCreate && ImGui::MenuItem("Paste", "Ctrl+V", false, editable && !clipboard.paths.empty()))
	{
		pasteFolder = &entry.folder;
	}
	if (deletable && ImGui::MenuItem("Duplicate", "Ctrl+D", false, writable))
	{
		pasteFolder = tree ? entry.folder.parent : currentFolder;
		pendingDuplicate = std::move(targets);
	}
	if (renameable || deletable) ImGui::Separator();
	if (renameable && ImGui::MenuItem("Rename", "Ctrl+2", false, editable))
	{
		BeginRename(entry);
	}

	if (deletable && ImGui::MenuItem("Delete", "Del", false, writable)) pendingDelete = targets;
	ImGui::EndPopup();
}

static bool ShowInExplorer(const std::filesystem::path& path, bool selectItem)
{
	if (!selectItem)
	{
		if (!std::filesystem::is_directory(path)) return false;
		return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
	}

	const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	if (FAILED(init) && init != RPC_E_CHANGED_MODE) return false;

	PIDLIST_ABSOLUTE target = nullptr;
	HRESULT result = SHParseDisplayName(path.c_str(), nullptr, &target, 0, nullptr);
	if (SUCCEEDED(result))
	{
		// With a zero count, the shell selects this item in its parent folder.
		result = SHOpenFolderAndSelectItems(target, 0, nullptr, 0);
		CoTaskMemFree(target);
	}
	if (SUCCEEDED(init)) CoUninitialize();
	return SUCCEEDED(result);
}

void WindowLibrary::DrawPathActions(const Entry& entry)
{
	if (allAssets && entry.item && ImGui::MenuItem("Open Containing Folder")) pendingReveal = entry.Path();
	const bool show = ImGui::MenuItem("Show in Explorer");
	const bool copy = ImGui::MenuItem("Copy Path");
	if (!show && !copy) return;

	try
	{
		auto path = std::filesystem::absolute(Projects::FromUtf8(entry.Path()));
		path.make_preferred();
		if (copy) ImGui::SetClipboardText(Projects::Utf8(path).c_str());
		if (show && !ShowInExplorer(path, entry.type != FileType::Background))
		{
			LOG(LOG_TYPE::ERRO, "Could not show '%s' in Explorer.", entry.Path().c_str());
		}
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Cannot resolve '%s': %s", entry.Path().c_str(), error.what());
	}
}

#pragma endregion

#pragma region File creation

void WindowLibrary::DrawNewMenu(ProjectFolder& folder)
{
	// ImGui subtracts ItemInnerSpacing.x from the parent edge for submenus.
	// Reverse that overlap only while positioning New, on either side.
	ImGui::PushStyleVarX(ImGuiStyleVar_ItemInnerSpacing, -3.0f);
	const bool open = ImGui::BeginMenu("New");
	ImGui::PopStyleVar();
	if (!open) return;

	if (ImGui::MenuItem("Folder"))
	{
		newFileData = {FileType::Folder, &folder, "New Folder", true};
	}
	if (ImGui::MenuItem("Behaviour..."))
	{
		ScriptUI::NewBehaviour(folder.path);
	}
	if (ImGui::MenuItem("Skybox"))
		newFileData = {FileType::Skybox, &folder, "New Skybox", true};
	if (ImGui::MenuItem("Lighting"))
		newFileData = {FileType::Lighting, &folder, "New Lighting", true};
	if (ImGui::MenuItem("Post-Processing Profile"))
		newFileData = {FileType::PostProcessingProfile, &folder, "New Post-Processing Profile", true};
	if (ImGui::MenuItem("Render Texture"))
		newFileData = {FileType::RenderTexture, &folder, "New Render Texture", true};
	if (ImGui::MenuItem("Material"))
	{
		newFileData = {FileType::Material, &folder, "NewMaterialFile", true};
	}
	if (ImGui::MenuItem("Shader"))
	{
		newFileData = {FileType::Shader, &folder, "NewShaderFile", true};
	}
	if (ImGui::MenuItem("Shader Include"))
	{
		newFileData = {FileType::ShaderInclude, &folder, "Shared", true};
	}
	if (ImGui::MenuItem("Markdown"))
	{
		newFileData = {FileType::Markdown, &folder, "New Document", true};
	}
	if (ImGui::MenuItem("Text File"))
	{
		newFileData = {FileType::PlainText, &folder, "New Text File", true};
	}
	if (ImGui::MenuItem("JSON File"))
	{
		newFileData = {FileType::Json, &folder, "New JSON File", true};
	}
	if (ImGui::BeginMenu("Audio"))
	{
		if (ImGui::MenuItem("Playlist")) newFileData = {FileType::Playlist, &folder, "New Playlist", true};
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("UI"))
	{
		if (ImGui::MenuItem("Stylesheet"))
			newFileData = {FileType::Style, &folder, "New Style", true};
		if (ImGui::MenuItem("Theme"))
			newFileData = {FileType::Theme, &folder, "New Theme", true};
		if (ImGui::MenuItem("Animation"))
			newFileData = {FileType::Animation, &folder, "New Animation", true};
		if (ImGui::MenuItem("Sprite Atlas"))
			newFileData = {FileType::Atlas, &folder, "New Atlas", true};
		ImGui::EndMenu();
	}

	ImGui::EndMenu();
}

void WindowLibrary::PopUpFileName()
{
	struct ShaderTemplate
	{
		const char* label;
		const char* path;
	};
	static const ShaderTemplate templates[] = {
		{"Surface", "Templates/Surface.shader"},
		{"Water surface", "Templates/Water.shader"},
		{"Vertex and fragment", "Templates/VertexFragment.shader"},
		{"Fullscreen post effect", "Templates/Fullscreen.shader"},
		{"Render texture generator", "Templates/Generator.shader"},
		{"Unlit surface", "Shaders/Unlit.shader"},
		{"Lit", "Shaders/Lit.shader"},
		{"PBR", "Shaders/PBR.shader"},
		{"Layered PBR", "Shaders/LayeredPBR.shader"},
		{"Glass", "Shaders/Glass.shader"},
		{"Cel", "Shaders/Cel.shader"},
		{"Decal", "Shaders/Decal.shader"},
		{"Flat", "Shaders/Flat.shader"},
		{"Vertex Lit", "Shaders/VertexLit.shader"},
		{"MatCap", "Shaders/MatCap.shader"}
	};
	if (newFileData.openPopup)
	{
		ImGui::OpenPopup("PopUpFileName");
		newFileData.openPopup = false;
	}
	if (!ImGui::BeginPopup("PopUpFileName", ImGuiWindowFlags_AlwaysAutoResize)) return;

	if (!newFileData.folder)
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	const bool folder = newFileData.type == FileType::Folder;
	const bool shader = newFileData.type == FileType::Shader;
	const char* extension = "";
	switch (newFileData.type)
	{
		case FileType::Style:
			extension = ".lssui";
			break;
		case FileType::Theme:
			extension = ".uitheme";
			break;
		case FileType::Animation:
			extension = ".uianim";
			break;
		case FileType::Atlas:
			extension = ".spriteatlas";
			break;
		case FileType::Json: extension = ".json"; break;
		case FileType::PlainText: extension = ".txt"; break;
		case FileType::Markdown: extension = ".md"; break;
		case FileType::Shader: extension = ".shader"; break;
		case FileType::ShaderInclude: extension = ".hlsli"; break;
		case FileType::Playlist: extension = ".playlist"; break;
		case FileType::Skybox: extension = ".skybox"; break;
		case FileType::Lighting: extension = ".lighting"; break;
		case FileType::PostProcessingProfile: extension = ".renderprofile"; break;
		case FileType::RenderTexture: extension = ".rendertexture"; break;
		case FileType::Material: extension = ".material"; break;
		default: break;
	}
	ImGui::TextUnformatted(folder ? "Folder name" : "File name");
	if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
	ImGui::InputText("##Name", &newFileData.name, ImGuiInputTextFlags_AutoSelectAll);
	const auto& package = newFileData.packageSource;
	if (!package.empty())
	{
		if (package.ends_with(".hlsl")) extension = ".hlsl";
		ImGui::TextDisabled("Copy of %s", package.c_str());
	}
	else if (shader && ImGui::BeginCombo("Template", templates[newFileData.shaderTemplate].label))
	{
		for (int i = 0; i < IM_ARRAYSIZE(templates); ++i)
		{
			const bool selected = i == newFileData.shaderTemplate;
			if (ImGui::Selectable(templates[i].label, selected)) newFileData.shaderTemplate = i;
			if (selected) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}

	const auto& name = newFileData.name;
	const auto path = newFileData.folder->path + "/" + name + extension;
	const bool writable = newFileData.folder->CanUserWrite();
	const bool reserved = package.ends_with(".hlsl") && name == "Lightsteam";
	const bool valid = writable && !reserved && LibraryFiles::ValidName(name);
	const bool exists = valid && (ProjectManager::Exists(path) || ProjectManager::Exists(path + ".meta"));
	if (!writable)
	{
		ImGui::TextUnformatted("This folder is read-only.");
	}
	else if (reserved)
	{
		ImGui::TextUnformatted("Lightsteam.hlsl is reserved for the engine shader library.");
	}
	else if (!valid)
	{
		ImGui::TextUnformatted("Enter a valid name without a path.");
	}
	if (exists) ImGui::TextUnformatted("That name is already in use.");
	if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
	ImGui::SameLine(0, 4);
	ImGui::BeginDisabled(!valid || exists);
	if (ImGui::Button("Create"))
	{
		if (newFileData.type == FileType::Playlist)
			ProjectManager::SaveJSON(path, Audio::Playlist().dump(2));
		else if (newFileData.type == FileType::Style || newFileData.type == FileType::Theme)
			ProjectManager::SaveJSON(path, "Button\n{\n\tbackground-color: #314962;\n\tborder-radius: "
										   "6px;\n}\n\nButton:hover\n{\n\tbackground-color: #4673ae;\n}\n");
		else if (newFileData.type == FileType::Animation)
			ProjectManager::SaveJSON(path, R"({"duration":0.3,"tracks":[]})");
		else if (newFileData.type == FileType::Atlas)
			ProjectManager::SaveJSON(path, R"({"texture":"","sprites":{}})");
		else if (newFileData.type == FileType::Json)
			ProjectManager::SaveJSON(path, JsonDocument::EmptyObject);
		else if (!package.empty()) ProjectManager::SaveJSON(path, RenderingPackage::CopySource(package, name));
		else if (newFileData.type == FileType::ShaderInclude)
			ProjectManager::SaveJSON(path, "// Include this file after Lightsteam.hlsl to share HLSL functions.\n");
		else if (shader)
			ProjectManager::SaveJSON(path, RenderingPackage::CopySource(templates[newFileData.shaderTemplate].path, name));
		else if (!folder) ProjectManager::SaveJSON(path, "");
		const bool created = folder ? ProjectManager::CreateDir(path) : ProjectManager::Exists(path);
		if (created)
		{
			ProjectManager::FolderSystemUpdate(newFileData.folder);
			if (newFileData.folder == currentFolder) resInstance->requestFolderFileCheck = true;
			else resInstance->requestFullFolderFileCheck = true;
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::EndDisabled();
	ImGui::EndPopup();
}

#pragma endregion
