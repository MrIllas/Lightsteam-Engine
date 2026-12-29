#include <cfloat>
#ifdef __APPLE__
#include "Platform/macOS/Desktop.h"
#endif
#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "ScenePreviews.h"
#include "AudioEditor.h"
#include "EditorTheme.h"
#include "ProjectCatalog.h"
#include "ProjectRecycle.h"
#include "ProjectHistory.h"
#include "Graphics.h"
#include "GameConfig.h"
#include "External/PugiXml/src/pugixml.hpp"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
#include <algorithm>
#include <fstream>

using namespace Ember;
using namespace AssetVault;

WindowVault::WindowVault(ModuleAI& module, ModuleAudio& audio, Ember::Vault* bridge)
	: Window(true), ai(module), audio(audio), library(bridge)
{
	name = "Vault";
	keepFocus = true;
}

void WindowVault::LoadIcons(const std::function<void(const char*, std::initializer_list<std::string_view>)>& load)
{
	load("Windows/window_documentation.png", {"Docs", "Open License"});
	load("Windows/winwow_scene.png", {"Scene"});
	load("dots-vertical.png", {"Icon.More"});
	load("plus.png", {"+", "Vault.Add"});
	load("Vault/file-import.png", {"Vault.Import"});
	load("Vault/refresh.png", {"Vault.Refresh"});
	load("Vault/photo.png", {"Vault.Photo"});
	load("Vault/alien.png", {"Vault.Sprite"});
	load("Vault/keyframe.png", {"Vault.Keyframe"});
	load("Vault/music.png", {"Vault.Music"});
	load("Vault/movie.png", {"Vault.Movie"});
	load("Vault/typography.png", {"Vault.Font"});
	load("Vault/file-zip.png", {"Vault.Archive"});
	load("ProjectManager/alert-triangle.png", {"Icon.Warning"});
	load("Library/icon_material.png", {"Library.Material"});
	load("Library/icon_default.png", {"Library.Default"});
	load("Hierarchy/folder.png", {"Hierarchy.folder"});
	load("Hierarchy/folder-open.png", {"Hierarchy.folder-open"});
	load("Hierarchy/cube.png", {"Hierarchy.cube"});
	load("Hierarchy/box.png", {"Hierarchy.box"});
	load("Hierarchy/packages.png", {"Hierarchy.packages", "Vault"});
	load("Hierarchy/file-code.png", {"Hierarchy.file-code"});
	load("Scene/grid-4x4.png", {"Scene.grid-4x4"});
	load("Scene/circle-half.png", {"Scene.circle-half"});
}

void WindowVault::Hide()
{
	enabled = false;
	ReleasePreviews();
}

void WindowVault::Start()
{
	try
	{
		if (directory == ".") return;
		catalog.Open(directory.empty() ? Projects::VaultDirectory() : directory);
	}
	catch (const std::exception& e)
	{
		catalog.root.clear();
		message = e.what();
	}
}

void WindowVault::Load(const pugi::xml_node& settings)
{
	folders = settings.attribute("folders").as_bool();
	filter.supported = settings.attribute("supported").as_bool();
	filter.category = settings.attribute("category").as_string();
	if (filter.category == "Documents") filter.category = "Other";
	folder = settings.attribute("folder").as_string();
	const float zoom = settings.attribute("zoom").as_float(.25f);
	if (settings.attribute("list").as_bool()) view.SetZoom(0);
	else if (zoom >= 72 && zoom <= 220) view.SetPreviewSize(zoom);
	else view.SetZoom(zoom);
	sort = std::clamp(settings.attribute("sort").as_int(), 0, 3);
	leftWidth = settings.attribute("left").as_float(160);
	rightWidth = settings.attribute("right").as_float(255);
}

void WindowVault::Save(pugi::xml_node settings) const
{
	auto set = [&](const char* key, auto value)
	{
		if (!settings.attribute(key)) settings.append_attribute(key);
		settings.attribute(key) = value;
	};
	set("folders", folders);
	settings.remove_attribute("list");
	set("category", filter.category.c_str());
	set("folder", folder.c_str());
	set("supported", filter.supported);
	set("sort", sort);
	set("zoom", view.zoom);
	set("left", leftWidth);
	set("right", rightWidth);
}

void WindowVault::Shutdown()
{
	if (tagging.job) tagging.job->Cancel();
	ReleasePreviews();
}

void WindowVault::EndFrame()
{
	// An inactive dock tab or a maximized sibling can hide an enabled window.
	if (lastFrame >= 0 && lastFrame != ImGui::GetFrameCount()) ReleasePreviews();
}

void WindowVault::ClearSelectionPreview()
{
	media.Stop();
	mesh.reset();
	audioPreview.reset();
	fonts.ClearDetails();
	if (preview.handle) retired.push_back(preview.handle);
	preview = {};
	previewKey.clear();
	std::string{}.swap(previewText);
	previewError.clear();
}

void WindowVault::ReleasePreviews()
{
	lastFrame = -10;
	// Let an outstanding CPU decode finish without blocking the UI or uploading a stale result.
	thumbnailKey.clear();
	ClearSelectionPreview();
	fonts.Clear();
	for (auto& [key, entry] : images)
	{
		if (entry.image.handle) Graphics::Destroy(entry.image.handle);
	}
	images.clear();
	for (auto id : retired) Graphics::Destroy(id);
	retired.clear();
}

void WindowVault::Poll()
{
	try
	{
		for (auto id : retired) Graphics::Destroy(id);
		retired.clear();
		if (catalog.Poll())
		{
			dirty = true;
			for (auto& [link, owners] : catalog.Data().suggestions)
			{
				auto& candidates = suggestions[link];
				candidates.insert(candidates.end(), owners.begin(), owners.end());
			}
			const auto& directories = catalog.Data().folders;
			if (!directories.contains(folder)) folder.clear();
			std::erase_if(collapsed, [&](auto& path) { return !directories.contains(path); });
		}
		if (thumbnail.valid() && thumbnail.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		{
			auto picture = thumbnail.get();
			if (picture.width && !thumbnailModel.empty()) catalog.Refresh({thumbnailModel});
			thumbnailModel.clear();
			auto found = images.find(thumbnailKey);
			if (found != images.end() && picture.width)
			{
				auto handle = Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data());
				found->second.image = {handle, picture.width, picture.height};
			}
			thumbnailKey.clear();
		}
		TickTags();
		if (picker.valid() && picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		{
			auto paths = picker.get();
			if (std::exchange(pickingLicense, false))
			{
				if (!paths.empty()) catalog.ChangeLicense(licenseSelection, Native(paths.front()), oldLicense);
			}
			else if (!paths.empty() && destinationPicker)
			{
				auto target = fs::canonical(Native(paths.front())).lexically_relative(fs::canonical("Assets"));
				if (target.empty() || *target.begin() == "..") throw std::runtime_error("Choose a destination inside Assets.");
				transfer.target = target == "." ? "Assets" : "Assets/" + Utf8(target);
				PlanImport();
			}
			else if (!paths.empty()) dropped = std::move(paths);
		}
		if (!dropped.empty() && transfer.files.empty())
		{
			try { AddFiles(std::exchange(dropped, {})); }
			catch (...)
			{
				transfer = {};
				throw;
			}
		}
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

bool WindowVault::Drop(const char* path, float x, float y)
{
	if (!enabled || ImGui::GetFrameCount() - lastFrame > 1 || x < topLeft.x || x > bottomRight.x ||
		y < topLeft.y || y > bottomRight.y) return false;
	dropped.emplace_back(path);
	return true;
}

void WindowVault::Choose(bool chooseFolders, bool destination)
{
	if (picker.valid()) return;
	auto* promise = new std::promise<Paths>();
	picker = promise->get_future();
	destinationPicker = destination;
	auto chosen = [](void* data, const char* const* list, int)
	{
		std::unique_ptr<std::promise<Paths>> result(static_cast<std::promise<Paths>*>(data));
		Paths paths;
		if (list)
		{
			for (; *list; ++list) paths.emplace_back(*list);
		}
		result->set_value(std::move(paths));
	};
	if (pickingLicense)
	{
		static const SDL_DialogFileFilter filter{"License", "txt;md;markdown"};
		auto initial = Utf8(catalog.root);
		SDL_ShowOpenFileDialog(chosen, promise, nullptr, &filter, 1, initial.c_str(), false);
	}
	else if (chooseFolders)
	{
		auto initial = Utf8(fs::absolute("Assets"));
		SDL_ShowOpenFolderDialog(chosen, promise, nullptr, destination ? initial.c_str() : nullptr, !destination);
	}
	else SDL_ShowOpenFileDialog(chosen, promise, nullptr, nullptr, 0, nullptr, true);
}

void WindowVault::DrawOptions()
{
	view.DrawZoom();
	ImGui::Separator();
	if (ImGui::MenuItem("Suggest Tags with Ember"))
	{
		if (!tagging.running && !tagging.review)
		{
			if (dirty) Filter();
			tagging.configuring = true;
			tagging.scope = selected.empty() ? 2 : 0;
			if (ai.Active()) tagging.profile = *ai.Active();
			SetScope();
		}
		dialog = "Tagging";
	}
	if (ImGui::MenuItem("Rename tag across Vault")) dialog = "Rename tag";
	if (ImGui::MenuItem("Open in Explorer") && !catalog.root.empty())
#ifdef _WIN32
		ShellExecuteW(nullptr, L"open", catalog.root.c_str(), nullptr, nullptr, SW_SHOW);
#else
		Mac::Open(catalog.root);
#endif
}

void WindowVault::Toolbar()
{
	const bool compact = ImGui::GetContentRegionAvail().x < 520;
	const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
	if (compact)
	{
		if (ImGui::Button("Browse")) ImGui::OpenPopup("Browse");
		ImGui::SetNextWindowSizeConstraints({220, 0}, {360, ImGui::GetWindowViewport()->WorkSize.y * .75f});
		if (ImGui::BeginPopup("Browse", ImGuiWindowFlags_HorizontalScrollbar))
		{
			Navigation();
			ImGui::EndPopup();
		}
		ImGui::SameLine();
	}
	if (ImGui::IconButton("Vault.Add", "Add to Vault")) ImGui::OpenPopup("Add");
	if (ImGui::BeginPopup("Add"))
	{
		if (ImGui::MenuItem("Files...")) Choose(false);
		if (ImGui::MenuItem("Folders...")) Choose(true);
		if (ImGui::MenuItem("New folder"))
		{
			entry = folders ? folder : "";
			editName.clear();
			dialog = "New folder";
		}
		ImGui::EndPopup();
	}
	if (library)
	{
		ImGui::SameLine();
		const bool canImport = std::ranges::any_of(selected, [&](auto& path) { return catalog.Data().files.at(path).supported; });
		ImGui::BeginDisabled(!canImport);
		if (ImGui::IconButton("Vault.Import", "Import to Library")) ImportInto(library->destination());
		ImGui::EndDisabled();
	}
	ImGui::SameLine();
	if (ImGui::IconButton("Vault.Refresh", "Refresh")) catalog.Refresh();
	if (!compact) ImGui::SameLine();
	const bool progress = tagging.configuring || tagging.running || tagging.review;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float button = ImGui::CalcTextSize("Filter").x + 2 * ImGui::GetStyle().FramePadding.x;
	const float reserve = button + spacing + (progress ? ImGui::GetFrameHeight() + spacing : 0);
	ImGui::SetNextItemWidth(std::max(64.f, ImGui::GetContentRegionAvail().x - reserve));
	if (ImGui::InputTextWithHint("##search", "Search assets and tags", &filter.search)) dirty = true;
	ImGui::SameLine();
	if (ImGui::Button("Filter")) ImGui::OpenPopup("Filter");
	if (ImGui::BeginPopup("Filter"))
	{
		if (ImGui::Checkbox("Supported only", &filter.supported)) dirty = true;
		if (ImGui::Combo("Sort", &sort, "Relevance\0Name\0Type\0Size\0")) dirty = true;
		if (ImGui::BeginCombo("Format", filter.format.empty() ? "All formats" : filter.format.c_str()))
		{
			if (ImGui::Selectable("All formats"))
			{
				filter.format.clear();
				dirty = true;
			}
			for (auto& [ext, uses] : catalog.Data().formats)
			{
				if (!ext.empty() && ImGui::Selectable(ext.c_str(), filter.format == ext))
				{
					filter.format = ext;
					dirty = true;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::EndPopup();
	}
	if (progress)
	{
		ImGui::SameLine(right - ImGui::GetFrameHeight());
		DrawProgress();
	}
}

void WindowVault::Navigation()
{
	if (ImGui::RadioButton("Categories", !folders))
	{
		folders = false;
		dirty = true;
	}
	if (ImGui::RadioButton("Folders", folders))
	{
		folders = true;
		dirty = true;
	}
	ImGui::Separator();
	if (!folders)
	{
		static constexpr struct Category
		{
			const char* name;
			const char* icon;
		} categories[] = {
			{"All Assets", "Hierarchy.packages"},
			{"Textures", "Scene.grid-4x4"},
			{"Images", "Vault.Photo"},
			{"Sprites", "Vault.Sprite"},
			{"Models", "Hierarchy.cube"},
			{"Animations", "Vault.Keyframe"},
			{"Materials", "Library.Material"},
			{"Shaders", "Scene.circle-half"},
			{"Audio", "Vault.Music"},
			{"Videos", "Vault.Movie"},
			{"Fonts", "Vault.Font"},
			{"Scripts", "Hierarchy.file-code"},
			{"Prefabs", "Hierarchy.box"},
			{"Scenes", "Scene"},
			{"Archives", "Vault.Archive"},
			{"Other", "Library.Default"}
		};
		const float size = ImGui::GetFontSize();
		const auto tint = ImGui::GetColorU32(ImGuiCol_Text);
		auto* draw = ImGui::GetWindowDrawList();
		for (auto& category : categories)
		{
			const char* key = &category == categories ? "" : category.name;
			ImGui::PushID(category.name);
			const auto pos = ImGui::GetCursorScreenPos();
			if (ImGui::Selectable("##category", filter.category == key, 0, {0, size}))
			{
				filter.category = key;
				dirty = true;
			}
			draw->AddImage(ImGui::GetLabelIcon(category.icon), pos, pos + ImVec2(size, size), {0, 0}, {1, 1}, tint);
			draw->AddText(pos + ImVec2(size + ImGui::GetStyle().ItemInnerSpacing.x, 0), tint, category.name);
			ImGui::PopID();
		}
		return;
	}
	FolderNode("", 0);
}

void WindowVault::FolderNode(const std::string& path, int depth)
{
	const auto& children = catalog.Data().folders.at(path);
	const bool branch = !children.empty();
	bool open = branch && !collapsed.contains(path);
	const float height = ImGui::GetFrameHeight();
	const float indent = ImGui::HierarchyIndent();
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float x = pos.x + depth * indent;
	const auto slash = path.rfind('/');
	const char* label = path.empty() ? "Vault" : path.c_str();
	if (slash != std::string::npos) label += slash + 1;
	const float content = (depth + 1) * indent + height + ImGui::CalcTextSize(label).x;
	const float width = std::max(content, ImGui::GetContentRegionAvail().x);
	ImGui::PushID(path.c_str());
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
	bool clicked = ImGui::InvisibleButton("##folder", {width, height}, ImGuiButtonFlags_EnableNav);
	ImGui::PopStyleVar();
	if (clicked)
	{
		const float mouse = ImGui::GetMousePos().x;
		if (branch && ImGui::IsItemHovered() && mouse >= x && mouse < x + indent)
		{
			if (open) collapsed.insert(path);
			else collapsed.erase(path);
			open = !open;
		}
		else
		{
			folder = path;
			dirty = true;
		}
	}
	if (ImGui::IsItemVisible())
	{
		auto* draw = ImGui::GetWindowDrawList();
		const auto tint = ImGui::GetColorU32(ImGuiCol_Text);
		if (folder == path || ImGui::IsItemHovered())
		{
			auto color = folder == path ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered;
			draw->AddRectFilled(pos, pos + ImVec2(width, height), ImGui::GetColorU32(color));
		}
		ImGui::DrawHierarchyGuides(pos, depth);
		if (branch) ImGui::DrawHierarchyArrow({x, pos.y}, tint, open);
		auto icon = ImGui::GetLabelIcon(open ? "Hierarchy.folder-open" : "Hierarchy.folder");
		const float start = x + indent;
		draw->AddImage(icon, {start, pos.y + 3}, {start + height - 6, pos.y + height - 3}, {0, 0}, {1, 1}, tint);
		draw->AddText({start + height, pos.y + (height - ImGui::GetFontSize()) * .5f}, tint, label);
		if (pos.x + content > ImGui::GetWindowPos().x + ImGui::GetWindowWidth()) ImGui::SetItemTooltip("%s", label);
	}
	if (!path.empty() && ImGui::BeginPopupContextItem())
	{
		if (ImGui::MenuItem("Open in Explorer"))
		{
#ifdef _WIN32
			try { ShellExecuteW(nullptr, L"open", catalog.Path(path).c_str(), nullptr, nullptr, SW_SHOW); }
#else
			try { Mac::Open(catalog.Path(path)); }
#endif
			catch (const std::exception& e) { message = e.what(); }
		}
		if (library && ImGui::MenuItem("Import folder"))
		{
			StartImport(Search(catalog.Data(), {"", "", path}), library->destination(), path);
		}
		entry = path;
		Manage();
		ImGui::EndPopup();
	}
	ImGui::PopID();
	if (open)
	{
		for (auto& child : children) FolderNode(child, depth + 1);
	}
}

void WindowVault::Manage()
{
	if (ImGui::MenuItem("Rename"))
	{
		editName = Utf8(Native(entry).filename());
		dialog = "Rename";
	}
	if (ImGui::MenuItem("Move to folder"))
	{
		editName.clear();
		dialog = "Move";
	}
	if (ImGui::MenuItem("Move to Recycle Bin")) dialog = "Recycle";
}

void WindowVault::Filter()
{
	auto query = filter;
	if (folders) query.category.clear();
	query.folder = folders ? folder : "";
	auto& data = catalog.Data();
	visible = Search(data, query);
	if (sort)
	{
		std::ranges::stable_sort(visible, [&](auto& left, auto& right)
		{
			auto& a = data.files.at(left);
			auto& b = data.files.at(right);
			if (sort == 1) return a.name < b.name;
			if (sort == 2) return a.category < b.category;
			return a.bytes > b.bytes;
		});
	}
	std::erase_if(selected, [&](auto& path) { return !data.files.contains(path); });
	if (!selected.empty())
	{
		std::set<std::string> shown(visible.begin(), visible.end());
		std::erase_if(selected, [&](auto& path) { return !shown.contains(path); });
	}
	dirty = false;
}

void WindowVault::Tile(const Asset& item, int index)
{
	const float width = view.tile.x;
	const float height = view.tile.y;
	ImGui::PushID(item.path.c_str());
	auto at = ImGui::GetCursorScreenPos();
	auto* draw = ImGui::GetWindowDrawList();
	auto active = selected.contains(item.path);
	if (ImGui::Selectable("##asset", active, ImGuiSelectableFlags_None, {width, height}))
	{
		auto start = std::ranges::find(visible, anchor);
		if (ImGui::GetIO().KeyShift && start != visible.end())
		{
			auto end = visible.begin() + index;
			selected.insert(std::min(start, end), std::max(start, end) + 1);
		}
		else
		{
			if (!ImGui::GetIO().KeyCtrl) selected.clear();
			if (!selected.erase(item.path)) selected.insert(item.path);
			anchor = item.path;
		}
	}
	ImGui::SetItemTooltip("%s\n%s   %s%s", item.path.c_str(), item.category.c_str(), SizeLabel(item.bytes).c_str(),
		item.supported ? "" : "\nUnsupported format in the Library. Preview may still be available.");
	if (library && ImGui::BeginDragDropSource())
	{
		if (!ImGui::GetDragDropPayload())
		{
			dragged.assign(selected.begin(), selected.end());
			if (!active) dragged = {item.path};
		}
		ImGui::SetDragDropPayload("VaultAssets", nullptr, 0);
		ImGui::Text("Import %zu assets", dragged.size());
		ImGui::EndDragDropSource();
	}
	if (ImGui::BeginPopupContextItem())
	{
		entry = item.path;
		if (!active) selected = {entry};
		LicenseMenu();
		if (library && ImGui::MenuItem("Import to Library", nullptr, false, item.supported)) ImportInto(library->destination());
		Manage();
		ImGui::EndPopup();
	}
	const float side = view.preview;
	ImVec2 center = at + ImVec2(side * .5f + 2, side * .5f + 2);
	if (item.category != "Fonts" || !fonts.Tile(catalog.root / Native(item.path), at + ImVec2(2, 2), side, view.zoom == 0))
		DrawThumbnail(item, center, side);
	const bool badge = !item.supported || !Imported(item).empty();
	view.DrawLabel(item.name, at, badge ? 22.f : 0.f);
	if (badge)
	{
		auto pos = at + ImVec2(width - 10, 10);
		draw->AddCircleFilled(pos, 9, ImGui::GetColorU32(ImGuiCol_PopupBg));
		if (item.supported) ImGui::RenderCheckMark(draw, pos - ImVec2(6, 6), ImGui::GetColorU32(ImGuiCol_TextLink), 12);
		else draw->AddImage(ImGui::GetLabelIcon("Icon.Warning"), pos - ImVec2(7, 7), pos + ImVec2(7, 7),
			{0, 0}, {1, 1}, ImGui::GetColorU32(EditorTheme::Warning));
	}
	ImGui::PopID();
}

void WindowVault::DrawThumbnail(const Asset& item, ImVec2 center, float side)
{
	auto* draw = ImGui::GetWindowDrawList();
	if (scenePreviews && Extension(item.name) == ".sc")
	{
		auto image = scenePreviews->Vault(catalog.root, item.path, item.version);
		if (image.handle)
		{
			const float ratio = side / std::max(image.width, image.height);
			ImVec2 half(image.width * ratio * .5f, image.height * ratio * .5f);
			draw->AddImage(Graphics::UiTexture(image.handle), center - half, center + half);
			return;
		}
	}
	const bool icon = !ImageFile(item.name) && !ModelFile(item.name);
	auto key = icon ? "icon:" + Extension(item.name) : item.version + ":" + item.path;
	auto& entry = images[key];
	if (!entry.frame && !thumbnail.valid())
	{
		thumbnailKey = key;
		if (ModelFile(item.name) && item.details.empty()) thumbnailModel = item.path;
		auto load = [root = catalog.root, path = item.path, version = item.version, icon, name = item.name]
		{
			try
			{
				if (icon) return FileIcon(name);
				auto source = CheckedPath(root, path);
				auto cache = Thumbnail(root, path, version);
				if (fs::exists(cache))
				{
					try { return LoadPicture(cache, 224); }
					catch (const std::exception&) {}
				}
				Picture picture;
				size_t triangles = 0;
				if (ModelFile(name))
				{
					MeshPreview model(source);
					triangles = model.triangles.size();
					picture = model.Render(192);
				}
				else picture = LoadPicture(source, 224);
				try
				{
					GameFiles::Replace(cache, picture.Png());
					if (triangles) GameFiles::Replace(cache.replace_extension(".txt"), std::to_string(triangles));
				}
				catch (const std::exception&) {} // A read-only cache must not prevent a preview.
				return picture;
			}
			catch (...) { return Picture{}; }
		};
		auto ext = Extension(item.name);
		if (ext == ".dds" || ext == ".tga")
		{
			// DevIL uses global state shared with the engine importers.
			std::promise<Picture> ready;
			thumbnail = ready.get_future();
			ready.set_value(load());
		}
		else thumbnail = std::async(std::launch::async, load);
	}
	if (entry.frame || thumbnailKey == key) entry.frame = lastFrame;
	auto& image = entry.image;
	if (image.handle)
	{
		float ratio = side / std::max(image.width, image.height);
		if (icon) ratio = std::min(ratio, 1.5f);
		ImVec2 half(image.width * ratio * .5f, image.height * ratio * .5f);
		draw->AddImage(Graphics::UiTexture(image.handle), center - half, center + half);
	}
	else
	{
		auto label = Extension(item.name);
		if (label.empty()) label = "File";
		auto size = ImGui::CalcTextSize(label.c_str());
		if (size.x <= side) draw->AddText(center - size * .5f, ImGui::GetColorU32(ImGuiCol_TextDisabled), label.c_str());
	}
}

void WindowVault::Browser()
{
	view.Layout([&]()
	{
		if (selected.empty()) return -1;
		const auto focus = std::ranges::find(visible, selected.contains(anchor) ? anchor : *selected.begin());
		return focus == visible.end() ? -1 : static_cast<int>(focus - visible.begin());
	});
	const int columns = view.columns;
	if (std::exchange(revealSelection, false))
	{
		auto found = std::ranges::find(visible, anchor);
		if (found != visible.end()) ImGui::SetScrollY(float((found - visible.begin()) / columns) * view.rowHeight);
	}
	if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A))
		selected.insert(visible.begin(), visible.end());
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, view.spacing);
	ImGuiListClipper clipper;
	clipper.Begin(int(visible.size() + columns - 1) / columns, view.rowHeight);
	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
		{
			for (int col = 0; col < columns; ++col)
			{
				int index = row * columns + col;
				if (index >= visible.size()) break;
				if (col) ImGui::SameLine();
				Tile(catalog.Data().files.at(visible[index]), index);
			}
		}
	}
	ImGui::PopStyleVar();
	TrimThumbnails(images, 32 * 1024 * 1024, lastFrame);
}

void WindowVault::ShowPreview(const Asset& item)
{
	auto key = item.path + ":" + item.version;
	bool refresh = previewKey != key;
	if (refresh)
	{
		ClearSelectionPreview();
		previewKey = key;
		scale = 1;
		pan = {};
		pitch = .34f;
		yaw = .55f;
		page = pages = 0;
	}
	auto ext = Extension(item.name);
	try
	{
		if (refresh)
		{
			auto source = catalog.Path(item.path);
			if (ModelFile(item.name)) mesh = std::make_unique<MeshPreview>(source);
			else if (ext != ".sc" && TextFile(item.name))
			{
				std::ifstream stream(source, std::ios::binary);
				previewText.resize(size_t(std::min<uint64_t>(item.bytes, 65536)));
				stream.read(previewText.data(), previewText.size());
			}
		}
		if (pages > 1)
		{
			if (ImGui::SmallButton("<") && page > 0)
			{
				--page;
				refresh = true;
			}
			ImGui::SameLine();
			ImGui::Text("%d / %d", page + 1, pages);
			ImGui::SameLine();
			if (ImGui::SmallButton(">") && page + 1 < pages)
			{
				++page;
				refresh = true;
			}
		}
		const bool scene = ext == ".sc" && scenePreviews;
		if (ImageFile(item.name) || mesh || ext == ".pdf" || scene)
		{
			auto at = ImGui::GetCursorScreenPos();
			ImVec2 box(std::max(10.f, ImGui::GetContentRegionAvail().x), std::clamp(ImGui::GetWindowHeight() * .32f, 90.f, 320.f));
			ImGui::InvisibleButton("##preview", box);
			auto& io = ImGui::GetIO();
			if (ImGui::IsItemHovered())
			{
				ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
				scale = std::clamp(scale + io.MouseWheel * .15f, .25f, 8.f);
				if (ImGui::IsMouseDoubleClicked(0))
				{
					pan = {};
					scale = 1;
					yaw = .55f;
					pitch = .34f;
					refresh = true;
				}
			}
			if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
			{
				if (mesh)
				{
					yaw += io.MouseDelta.x * .015f;
					pitch += io.MouseDelta.y * .015f;
					refresh = true;
				}
				else pan += io.MouseDelta;
			}
			if (refresh && !scene)
			{
				Picture picture;
				if (mesh) picture = mesh->Render(512, yaw, pitch);
				else if (ext == ".pdf") picture = PdfPage(catalog.Path(item.path), page, pages);
				else picture = LoadPicture(catalog.Path(item.path), 2048);
				if (preview.handle) retired.push_back(preview.handle);
				preview = {Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data()), picture.width, picture.height};
			}
			auto display = preview;
			if (scene)
			{
				auto image = scenePreviews->Vault(catalog.root, item.path, item.version);
				display = {image.handle, image.width, image.height};
			}
			if (display.handle)
			{
				auto center = at + box * .5f + pan;
				auto half = ImVec2(float(display.width), float(display.height)) *
					(.5f * scale * std::min(box.x / display.width, box.y / display.height));
				auto draw = ImGui::GetWindowDrawList();
				draw->PushClipRect(at, at + box, true);
				draw->AddImage(Graphics::UiTexture(display.handle), center - half, center + half);
				draw->PopClipRect();
				if (mesh) ImGui::TextDisabled("%zu triangles", mesh->triangles.size());
				else ImGui::TextDisabled("Preview %d x %d", display.width, display.height);
			}
			else if (scene) ImGui::TextDisabled("Main camera preview unavailable");
		}
		if (!previewText.empty())
		{
			if (ImGui::BeginChild("##source", {0, 170}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
				ImGui::TextUnformatted(previewText.c_str());
			ImGui::EndChild();
		}
		if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac")
		{
			if (!audioPreview)
			{
				auto path = Projects::Utf8(catalog.Path(item.path));
				audioPreview = std::make_unique<ResourceAudioClip>("vault:" + path);
				audioPreview->SetAssetsFile(path);
			}
			AudioEditor::Asset(audio, *audioPreview, false, true);
		}
		else if (ext == ".playlist")
		{
			ImGui::TextDisabled("Import the playlist and its clips to preview the sequence.");
		}
		else if (item.category == "Audio" || item.category == "Videos")
		{
			if (ImGui::Button("Play")) media.Play(catalog.Path(item.path));
			ImGui::SameLine();
			if (ImGui::Button("Stop")) media.Stop();
		}
	}
	catch (const std::exception& e)
	{
		previewError = e.what();
	}
	if (!previewError.empty()) ImGui::TextWrapped("%s", previewError.c_str());
}

void WindowVault::TagsPanel(const Asset& item)
{
	auto change = [&](const Paths& add, const Paths& remove)
	{
		try
		{
			catalog.Edit(Paths(selected.begin(), selected.end()), [&](auto&, auto& data) { ChangeTags(data, add, remove); });
		}
		catch (const std::exception& e) { message = e.what(); }
	};
	ImGui::SeparatorText("Tags");
	if (selected.size() > 1) ImGui::TextWrapped("Apply changes to %zu selected assets", selected.size());
	for (auto* tags : {&item.automatic, &item.tags})
	{
		if (tags->empty()) continue;
		if (tags == &item.tags) ImGui::TextDisabled("Assigned");
		for (auto& tag : *tags)
		{
			ImGui::PushID(tag.c_str());
			if (ImGui::SmallButton("x")) change({}, {tag});
			ImGui::SameLine();
			if (ImGui::Selectable(tag.c_str()))
			{
				filter.search = tag;
				dirty = true;
			}
			ImGui::PopID();
		}
	}
	ImGui::SetNextItemWidth(-52);
	bool submit = ImGui::InputTextWithHint("##tags", "Comma-separated tags", &tagText, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if ((ImGui::Button("Add") || submit) && !tagText.empty())
	{
		change(Tags(tagText), {});
		tagText.clear();
	}
	if (!tagText.empty())
	{
		int count = 0;
		for (auto& [tag, uses] : catalog.Data().vocabulary)
		{
			if (!tag.starts_with(LowerCase(tagText))) continue;
			if (ImGui::SmallButton(tag.c_str())) tagText = tag;
			if (++count == 6) break;
		}
		if (ImGui::SmallButton("Remove tags from selection"))
		{
			change({}, Tags(tagText));
			tagText.clear();
		}
	}
}

void WindowVault::Details()
{
	if (selected.empty()) return;
	auto& item = catalog.Data().files.at(selected.contains(anchor) ? anchor : *selected.begin());
	ImGui::TextWrapped("%s", item.name.c_str());
	LicenseButton(item.licenses);
	ShowPreview(item);
	if (item.category == "Fonts") fonts.Details(catalog.root / Native(item.path));
	ImGui::TextWrapped("%s   %s", item.path.c_str(), SizeLabel(item.bytes).c_str());
	if (!item.details.empty() && !mesh) ImGui::TextDisabled("%s", item.details.c_str());
	ImGui::TextUnformatted(item.category.c_str());
	if (!item.supported)
	{
		const float size = ImGui::GetFontSize();
		ImGui::ImageWithBg(ImGui::GetLabelIcon("Icon.Warning"), {size, size}, {0, 0}, {1, 1}, {}, EditorTheme::Warning);
		ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
		ImGui::TextWrapped("Unsupported Library format");
		ImGui::PopStyleColor();
	}
	else if (library && ImGui::Button("Import to Library")) ImportInto(library->destination());
	auto path = Imported(item);
	if (library && !path.empty())
	{
		if (ImGui::SmallButton("Show in Library"))
		{
			try { library->reveal(path); }
			catch (const std::exception& e) { message = e.what(); }
		}
		if (item.metadata.contains("textureSettings") || item.metadata.contains("audioSettings") ||
			(item.metadata.contains("dependencies") && !item.metadata.at("dependencies").empty()))
		{
			if (ImGui::Button("Restore import settings...")) StartSettingsImport(item.path);
		}
		auto id = library->identify(path);
		if (item.metadata.at("imports").value(id, "") != item.version)
		{
			ImGui::TextWrapped("Vault source has changed.");
			if (ImGui::Button("Reimport..."))
			{
				StartImport({item.path}, Utf8(Native(path).parent_path()), {}, Utf8(Native(path).filename()));
			}
		}
	}
	TagsPanel(item);
}

void WindowVault::Dialogs()
{
	if (!dialog.empty())
	{
		ImGui::OpenPopup(dialog.c_str());
		dialog.clear();
	}
	LicenseDialogs();
	TagDialog();
	ImportDialog();
	for (auto mode : {"Rename", "New folder", "Recycle", "Move", "Rename tag"})
	{
		if (!ImGui::BeginPopupModal(mode, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) continue;
		DialogFields(mode);
		if (ImGui::Button("Confirm"))
		{
			try
			{
				ApplyDialog(mode);
				message.clear();
				ImGui::CloseCurrentPopup();
			}
			catch (const std::exception& e) { message = e.what(); }
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
		ImGui::EndPopup();
	}
}

void WindowVault::DialogFields(std::string_view mode)
{
	if (mode == "Rename tag")
	{
		ImGui::InputText("Current tag", &oldTag);
		ImGui::InputText("New tag", &newTag);
		return;
	}
	ImGui::TextUnformatted(entry.c_str());
	if (mode == "Move")
	{
		if (!ImGui::BeginCombo("Destination", editName.empty() ? "Vault" : editName.c_str())) return;
		if (ImGui::Selectable("Vault")) editName.clear();
		for (auto& [path, children] : catalog.Data().folders)
		{
			if (!path.empty() && !Under(path, entry) && ImGui::Selectable(path.c_str())) editName = path;
		}
		ImGui::EndCombo();
	}
	else if (mode == "Recycle")
	{
		ImGui::TextUnformatted("Move this entry and all its contents to the Recycle Bin?");
		for (auto& [link, owners] : catalog.Data().references)
		{
			if (std::ranges::all_of(owners, [&](auto& owner) { return Under(owner, entry); }))
				ImGui::Text("Also recycle %s (%zu references)", link.c_str(), owners.size());
		}
	}
	else ImGui::InputText("Name", &editName);
}

void WindowVault::ApplyDialog(std::string_view mode)
{
	if (mode == "Rename tag") RenameTag();
	else if (mode == "Recycle") catalog.Recycle(entry);
	else if (mode == "Move") MoveEntry(Utf8(Native(editName) / Native(entry).filename()));
	else
	{
		if (!ValidFileName(editName)) throw std::runtime_error("Invalid name.");
		if (mode == "Rename") MoveEntry(Utf8(Native(entry).parent_path() / Native(editName)));
		else CreateFolder(Utf8(Native(entry) / Native(editName)));
	}
}

void WindowVault::RenameTag()
{
	auto before = Tags(oldTag), after = Tags(newTag);
	if (before.size() != 1 || after.size() != 1) throw std::runtime_error("Specify one old and one new tag.");
	Paths matches;
	for (auto& [path, asset] : catalog.Data().files)
	{
		if (std::ranges::contains(asset.tags, before.front()) || std::ranges::contains(asset.automatic, before.front()))
			matches.push_back(path);
	}
	catalog.Edit(matches, [&](auto&, Json& data) { ChangeTags(data, after, before); });
}

void WindowVault::CreateFolder(const std::string& target)
{
	auto path = catalog.Path(target);
	if (fs::exists(path)) throw std::runtime_error("Name already in use.");
	fs::create_directory(path);
	catalog.Refresh({target});
}

void WindowVault::MoveEntry(const std::string& target)
{
	const auto from = catalog.Path(entry), to = catalog.Path(target);
	// Windows finds the same entry when a rename only changes upper and lower case.
	if (fs::exists(to) && !fs::equivalent(from, to)) throw std::runtime_error("Name already in use.");
	if (!MoveFileW(from.c_str(), to.c_str())) throw std::runtime_error("Could not move file or folder.");
	catalog.Refresh({entry, target});
}

void WindowVault::LibraryDrop()
{
	auto* window = ImGui::GetCurrentWindow();
	if (!ImGui::BeginDragDropTargetCustom(window->InnerRect, window->GetID("LibraryDrop"))) return;
	for (auto type : {"ContentBrowserItem", "ScriptPath", "LibraryPaths"})
	{
		if (ImGui::AcceptDragDropPayload(type)) dropped = library->drag();
	}
	ImGui::EndDragDropTarget();
}

void WindowVault::Update()
{
	ImGui::DockBesideScene("Vault");
	if (BeginWindow(ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar) && enabled)
	{
		DrawContents();
	}
	ImGui::End();
}

void WindowVault::DrawContents()
{
	topLeft = ImGui::GetWindowPos();
	if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable))
	{
		int x = 0, y = 0;
		if (auto* sdl = SDL_GetKeyboardFocus(); sdl && SDL_GetWindowPosition(sdl, &x, &y))
			topLeft += ImVec2(float(x), float(y));
	}
	bottomRight = topLeft + ImGui::GetWindowSize();
	lastFrame = ImGui::GetFrameCount();
	if (catalog.root.empty())
	{
		ImGui::TextWrapped("%s", message.empty() ? "Vault unavailable." : message.c_str());
		return;
	}
	if (dirty) Filter();
	if (selected.empty() && !previewKey.empty()) ClearSelectionPreview();
	Toolbar();
	if (!message.empty() || !catalog.error.empty())
	{
		if (catalog.error.empty())
		{
			if (ImGui::SmallButton("x##error")) message.clear();
			ImGui::SetItemTooltip("Dismiss error");
			ImGui::SameLine();
		}
		ImGui::TextWrapped("%s", catalog.error.empty() ? message.c_str() : catalog.error.c_str());
	}
	auto room = ImGui::GetContentRegionAvail();
	float height = std::max(30.f, room.y - ImGui::GetFrameHeightWithSpacing());
	bool compact = room.x < 520;
	bool stacked = room.x < 315;
	if (!compact)
	{
		float maxLeft = room.x * .32f;
		ImGui::SetNextWindowSizeConstraints({110, 0}, {maxLeft, FLT_MAX});
		if (ImGui::BeginChild("##navigation", {std::clamp(leftWidth, 110.f, maxLeft), height},
			ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_ResizeX, ImGuiWindowFlags_HorizontalScrollbar))
		{
			leftWidth = ImGui::GetWindowWidth();
			Navigation();
		}
		ImGui::EndChild();
		ImGui::SameLine();
	}
	float available = ImGui::GetContentRegionAvail().x;
	float spacing = ImGui::GetStyle().ItemSpacing.x;
	float side = std::clamp(rightWidth, 135.f, std::max(135.f, available * .57f));
	float center = stacked ? available : available - side - spacing;
	if (!stacked)
	{
		ImVec2 start = ImGui::GetCursorScreenPos() + ImVec2(center, 0);
		ImRect separator(start, start + ImVec2(spacing, height));
		if (ImGui::SplitterBehavior(separator, ImGui::GetID("##detailWidth"), ImGuiAxis_X, &center, &side,
				available * .40f, 135.f)) rightWidth = side;
	}
	if (!stacked || selected.empty())
	{
		if (ImGui::BeginChild("##browser", {center, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
		{
			Browser();
			if (library) LibraryDrop();
		}
		ImGui::EndChild();
	}
	if (!stacked) ImGui::SameLine();
	if (!stacked || !selected.empty())
	{
		if (ImGui::BeginChild("##details", {0, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
		{
			if (stacked && ImGui::SmallButton("< Assets")) selected.clear();
			Details();
		}
		ImGui::EndChild();
	}
	ImGui::AlignTextToFramePadding();
	ImGui::Text("%zu %s    %zu selected%s", visible.size(), visible.size() == 1 ? "asset" : "assets", selected.size(), catalog.Busy() ? "    Indexing..." : "");
	Dialogs();
}
