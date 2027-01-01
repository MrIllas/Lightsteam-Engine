#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "VaultPlayback.h"
#include "VaultModelGPU.h"
#include "EmberChat.h"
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
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <ranges>

using namespace Ember;
using namespace AssetVault;

namespace
{
	constexpr struct Category
	{
		const char* name;
		const char* icon;
	} categories[] = {{"All Assets", "Hierarchy.packages"}, {"Textures", "Scene.grid-4x4"}, {"Images", "Vault.Photo"},
		{"Sprites", "Vault.Sprite"}, {"Models", "Hierarchy.cube"}, {"Animations", "Vault.Keyframe"}, {"Materials", "Library.Material"},
		{"Shaders", "Scene.circle-half"}, {"Audio", "Vault.Music"}, {"Videos", "Vault.Movie"}, {"Fonts", "Vault.Font"},
		{"Scripts", "Hierarchy.file-code"}, {"Prefabs", "Hierarchy.box"}, {"Scenes", "Scene"}, {"Archives", "Vault.Archive"},
		{"Other", "Library.Default"}};

	float PreviewHeight()
	{
		return std::clamp(ImGui::GetWindowHeight() * .32f, 90.f, 320.f);
	}

	bool AudioClip(const std::string& path)
	{
		const std::string ext = Extension(path);
		return ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac";
	}

	constexpr const char* searchHint = "Search assets and tags";

	float HintWidth()
	{
		return ImGui::CalcTextSize(searchHint).x + 2 * ImGui::GetStyle().FramePadding.x;
	}

	void DrawCategory(const Category& category, ImVec2 pos)
	{
		const float size = ImGui::GetFontSize();
		const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddImage(ImGui::GetLabelIcon(category.icon), pos, pos + ImVec2(size, size), {0, 0}, {1, 1}, tint);
		draw->AddText(pos + ImVec2(size + ImGui::GetStyle().ItemInnerSpacing.x, 0), tint, category.name);
	}

	std::string SelectionCounts(size_t assets, size_t selected)
	{
		return std::format("{} {}    {} selected", assets, assets == 1 ? "asset" : "assets", selected);
	}
}

WindowVault::~WindowVault() = default;

void WindowVault::LoadIcons(const std::function<void(const char*, std::initializer_list<std::string_view>)>& load)
{
	load("Windows/window_documentation.png", {"Docs", "Open License"});
	load("Windows/winwow_scene.png", {"Scene Editor", "Scene"});
	load("dots-vertical.png", {"Icon.More"});
	load("plus.png", {"+", "Vault.Add", "Add Component"});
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
		if (directory == ".")
			return;
		catalog.Open(directory.empty() ? Projects::VaultDirectory() : directory);
		viewport.Load(catalog.root);
	}
	catch (const std::exception& e)
	{
		catalog.root.clear();
		message = e.what();
	}
}

void WindowVault::LoadSettings(const pugi::xml_node& settings)
{
	PanelEditor::LoadSettings(settings);
	filter.supported = settings.attribute("supported").as_bool();
	filter.category = settings.attribute("category").as_string();
	view.SetZoom(settings.attribute("zoom").as_float(.25f));
	sort = std::clamp(settings.attribute("sort").as_int(), 0, 3);
	dirty = true;
}

void WindowVault::SaveSettings(pugi::xml_node settings) const
{
	PanelEditor::SaveSettings(settings);
	for (const char* attribute : {"category", "supported", "sort", "zoom"})
	{
		if (!settings.attribute(attribute))
			settings.append_attribute(attribute);
	}
	settings.attribute("category") = filter.category.c_str();
	settings.attribute("supported") = filter.supported;
	settings.attribute("sort") = sort;
	settings.attribute("zoom") = view.zoom;
}

void WindowVault::Shutdown()
{
	if (tagging.job)
		tagging.job->Cancel();
	ReleasePreviews();
	catalog.Shutdown();
	// No decoder may still be using the importers when editor cleanup continues.
	thumbnail.Reset();
	hoverLoad.Reset();
	previewLoad.Reset();
}

void WindowVault::EndFrame()
{
	// An inactive dock tab or a maximized sibling can hide an enabled window.
	if (lastFrame >= 0 && lastFrame != ImGui::GetFrameCount())
		ReleasePreviews();
	else if (!previewVisible)
		media.Stop();
}

void WindowVault::ClearSelectionPreview()
{
	media.Stop();
	mesh.reset();
	mode = ExtractMode::Complete;
	previewLoad.Cancel();
	previewLoading.clear();
	audioPreview.reset();
	fonts.ClearDetails();
	if (preview.handle && !gpuPreview)
		retired.push_back(preview.handle);
	modelGPU.reset();
	gpuPreview = false;
	preview = {};
	previewKey.clear();
	std::string{}.swap(previewText);
	previewError.clear();
	controlsHeight = 0;
	previewSize = {};
	font.reset();
}

void WindowVault::ReleasePreviews()
{
	lastFrame = -10;
	// Poll reaps cancelled decodes without stalling tab switches.
	thumbnail.Cancel();
	thumbnailKey.clear();
	ClearHover();
	ClearSelectionPreview();
	fonts.Clear();
	for (const ThumbnailEntry& entry : images | std::views::values)
	{
		if (entry.image.handle)
			Graphics::Destroy(entry.image.handle);
	}
	images.clear();
	for (Graphics::Handle id : retired)
		Graphics::Destroy(id);
	retired.clear();
}

void WindowVault::Poll()
{
	try
	{
		for (Graphics::Handle id : retired)
			Graphics::Destroy(id);
		retired.clear();
		auto discard = []<class T>(BackgroundJob<T>& task, const std::string& key)
		{
			if (key.empty() && task.Ready())
				task.Reset();
		};
		discard(thumbnail, thumbnailKey);
		discard(previewLoad, previewLoading);
		discard(hoverLoad, hoverLoading);
		const bool changed = catalog.Poll();
		if (changed)
		{
			if (!discoveries.files.empty())
			{
				if (mesh && discoveries.files.contains(mesh->file) && mesh->source->model.parts.empty())
					ClearSelectionPreview();
				discoveries = {};
			}
			clipsDirty = true;
			ClearPosters();
			if (mesh && (mesh->Changed() || mesh->target->missingTextures))
				ClearSelectionPreview();
			else if (mesh)
			{
				// A replacement at the same path can have a different skeleton.
				std::erase_if(mesh->matches, [this](const std::pair<const std::string, std::string>& entry)
				{
					return entry.first != mesh->meshFile;
				});
			}
			if (hover && (hover->Changed() || hover->target->missingTextures))
				ClearHover();
			dirty = true;
		}
		else if (lastFrame >= 0)
			ShowDiscoveries();
		if (changed && catalog.error.empty())
		{
			for (const std::pair<const std::string, Paths>& suggestion : catalog.Data().suggestions)
			{
				Paths& candidates = suggestions[suggestion.first];
				const Paths& owners = suggestion.second;
				candidates.insert(candidates.end(), owners.begin(), owners.end());
			}
		}
		if (!thumbnailKey.empty() && thumbnail.Ready())
		{
			std::map<std::string, ThumbnailEntry>::iterator found = images.find(std::exchange(thumbnailKey, {}));
			Picture picture;
			try
			{
				picture = thumbnail.Get();
			}
			catch (const std::exception&)
			{
			} // Keep the extension label for unavailable thumbnails.
			if (found != images.end() && picture.width)
			{
				Graphics::Handle handle = Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data());
				found->second.image = {handle, picture.width, picture.height};
			}
		}
		TickTags();
		if (picker.valid() && picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		{
			Paths paths = picker.get();
			if (std::exchange(pickingLicense, false))
			{
				if (!paths.empty())
					catalog.ChangeLicense(licenseSelection, Native(paths.front()), oldLicense);
			}
			else if (!paths.empty() && destinationPicker)
			{
				const Path target = fs::canonical(Native(paths.front())).lexically_relative(fs::canonical("Assets"));
				if (target.empty() || *target.begin() == "..")
					throw std::runtime_error("Choose a destination inside Assets.");
				transfer.target = target == "." ? "Assets" : "Assets/" + Utf8(target);
				PlanImport();
			}
			else if (!paths.empty())
				dropped = std::move(paths);
		}
		if (!dropped.empty() && transfer.files.empty())
		{
			try
			{
				AddFiles(std::exchange(dropped, {}));
			}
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
	if (!enabled || ImGui::GetFrameCount() - lastFrame > 1)
		return false;
	// Detached panels still belong to Vault. A Library drawer in front of it does not.
	const ImVec2 point(x, y);
	if (library)
	{
		if (!Owns(ImGui::WindowAt(point)))
			return false;
	}
	else if (!pageBounds.Contains(point))
		return false;
	dropped.emplace_back(path);
	return true;
}

void WindowVault::Choose(bool chooseFolders, bool destination)
{
	if (picker.valid())
		return;
	std::promise<Paths>* promise = new std::promise<Paths>();
	picker = promise->get_future();
	destinationPicker = destination;
	auto chosen = [](void* data, const char* const* list, int)
	{
		std::unique_ptr<std::promise<Paths>> result(static_cast<std::promise<Paths>*>(data));
		Paths paths;
		if (list)
		{
			for (; *list; ++list)
				paths.emplace_back(*list);
		}
		result->set_value(std::move(paths));
	};
	if (pickingLicense)
	{
		static const SDL_DialogFileFilter filter{"License", "txt;md;markdown"};
		const std::string initial = Utf8(catalog.root);
		SDL_ShowOpenFileDialog(chosen, promise, nullptr, &filter, 1, initial.c_str(), false);
	}
	else if (chooseFolders)
	{
		const std::string initial = Utf8(fs::absolute("Assets"));
		SDL_ShowOpenFolderDialog(chosen, promise, nullptr, destination ? initial.c_str() : nullptr, !destination);
	}
	else
		SDL_ShowOpenFileDialog(chosen, promise, nullptr, nullptr, 0, nullptr, true);
}

void WindowVault::SuggestTags()
{
	if (!tagging.running && !tagging.review)
	{
		if (dirty)
			Filter();
		tagging.configuring = true;
		tagging.scope = selected.empty() ? Tagging::CurrentResults : Tagging::SelectedAssets;
		if (ai.Active())
			tagging.profile = *ai.Active();
		SetScope();
	}
	dialog = "Tagging";
}

void WindowVault::OpenFolder() const
{
	ShellExecuteW(nullptr, L"open", catalog.root.c_str(), nullptr, nullptr, SW_SHOW);
}

void WindowVault::DrawOptions()
{
	view.DrawZoom();
	ImGui::Separator();
	ImGui::BeginDisabled(catalog.root.empty());
	const bool indexed = discoveries.files.empty();
	if (ImGui::MenuItem("Suggest Tags with Ember", nullptr, false, indexed || tagging.running || tagging.review))
		SuggestTags();
	if (ImGui::MenuItem("Rename tag across Vault", nullptr, false, indexed))
		dialog = "Rename tag";
	if (ImGui::MenuItem("Open in Explorer") && !catalog.root.empty())
		OpenFolder();
	ImGui::EndDisabled();
}

void WindowVault::AddPopup()
{
	if (!ImGui::BeginPopup("Add"))
		return;
	if (ImGui::MenuItem("Files..."))
		Choose(false);
	if (ImGui::MenuItem("Folders..."))
		Choose(true);
	if (ImGui::MenuItem("New folder"))
	{
		entry.clear();
		editName.clear();
		dialog = "New folder";
	}
	ImGui::EndPopup();
}

float WindowVault::SearchToolsWidth() const
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float filterWidth = ImGui::CalcTextSize("Filter").x;
	const float refreshWidth = ImGui::GetFontSize();
	return filterWidth + refreshWidth + 4 * style.FramePadding.x + 2 * style.ItemSpacing.x;
}

void WindowVault::SearchBar()
{
	const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - SearchToolsWidth());
	ImGui::SetNextItemWidth(width);
	if (ImGui::InputTextWithHint("##search", width < HintWidth() ? "Search" : searchHint, &filter.search))
		dirty = true;
	ImGui::SameLine();
	if (ImGui::Button("Filter"))
		ImGui::OpenPopup("Filter");
	if (ImGui::BeginPopup("Filter"))
	{
		if (ImGui::Checkbox("Supported only", &filter.supported))
			dirty = true;
		if (ImGui::Combo("Sort", &sort, "Relevance\0Name\0Type\0Size\0"))
			dirty = true;
		if (ImGui::BeginCombo("Format", filter.format.empty() ? "All formats" : filter.format.c_str()))
		{
			if (ImGui::Selectable("All formats"))
			{
				filter.format.clear();
				dirty = true;
			}
			std::map<std::string, size_t> formats = catalog.Data().formats;
			formats.insert(discoveries.formats.begin(), discoveries.formats.end());
			for (const std::string& ext : formats | std::views::keys)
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
	ImGui::SameLine();
	if (ImGui::IconButton("Vault.Refresh", "Refresh"))
		catalog.Refresh();
}

WindowVault::FooterLayout WindowVault::MeasureFooter(float width) const
{
	FooterLayout layout;
	layout.width = width;
	const ImGuiStyle& style = ImGui::GetStyle();
	const float spacing = style.ItemSpacing.x;
	const float ring = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x;
	if (catalog.Busy())
	{
		layout.indexing = catalog.Progress();
		const size_t completed = layout.indexing.completed;
		const size_t total = layout.indexing.total;
		if (total)
			layout.indexingLabel = std::format("Indexing {} / {}", TokenCount(completed), TokenCount(total));
		else
			layout.indexingLabel = std::format("Scanning {} {}", TokenCount(completed), completed == 1 ? "file" : "files");
		layout.indexingWidth = ring + ImGui::CalcTextSize(layout.indexingLabel.c_str()).x;
		if (layout.indexingWidth > width)
		{
			if (total)
				layout.indexingLabel = std::format("{}/{}", completed, total);
			else
				layout.indexingLabel = std::format("Scanning {}", completed);
			layout.indexingWidth = ring + ImGui::CalcTextSize(layout.indexingLabel.c_str()).x;
		}
	}
	if (tagging.review)
		layout.tagLabel = "Review tags";
	else if (tagging.running || tagging.configuring)
		layout.tagLabel = "Tagging";
	if (layout.tagLabel)
		layout.taggingWidth = ring + ImGui::CalcTextSize(layout.tagLabel).x;

	layout.progressWidth = layout.indexingWidth + layout.taggingWidth;
	if (layout.progressWidth == 0)
		return layout;
	const bool both = layout.indexingWidth > 0 && layout.taggingWidth > 0;
	if (both)
		layout.progressWidth += spacing;

	// The grid can change the selection later in this frame. Reserve enough space for Select All.
	const std::string counts = SelectionCounts(visible.size(), visible.size());
	const float required = ImGui::CalcTextSize(counts.c_str()).x + spacing + layout.progressWidth;
	if (required > width)
		layout.rows = 2;
	if (both && layout.progressWidth > width)
		layout.rows = 3;
	return layout;
}

void WindowVault::Footer(const FooterLayout& layout)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float height = ImGui::GetFrameHeight();
	const float spacing = style.ItemSpacing.x;
	float statusWidth = layout.width;
	if (layout.rows == 1 && layout.progressWidth > 0)
		statusWidth -= layout.progressWidth + spacing;
	if (statusWidth > 0)
	{
		const ImVec2 start = ImGui::GetCursorScreenPos() + ImVec2(0, style.FramePadding.y);
		std::string status = SelectionCounts(visible.size(), selected.size());
		ImVec2 size = ImGui::CalcTextSize(status.c_str());
		ImGui::Dummy({std::min(size.x, statusWidth), height});
		if (size.x > statusWidth)
		{
			ImGui::SetItemTooltip("%s", status.c_str());
			status = std::format("{} / {}", selected.size(), visible.size());
			size = ImGui::CalcTextSize(status.c_str());
		}
		const ImVec2 end = start + ImVec2(statusWidth, ImGui::GetFontSize());
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), start, end, end.x, status.c_str(), nullptr, &size);
	}

	if (layout.progressWidth <= 0)
		return;
	if (layout.rows == 1)
		ImGui::SameLine();
	DrawProgress(layout);
}

void WindowVault::Categories()
{
	const float size = ImGui::GetFontSize();
	for (const Category& category : categories)
	{
		const bool all = &category == categories;
		const bool current = all ? filter.category.empty() : filter.category == category.name;
		ImGui::PushID(category.name);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		if (ImGui::Selectable("##category", current, 0, {0, size}))
		{
			filter.category = all ? "" : category.name;
			dirty = true;
		}
		if (current)
			ImGui::SetItemDefaultFocus();
		DrawCategory(category, pos);
		ImGui::PopID();
	}
}

void WindowVault::CategoryDropdown()
{
	const Category* current = categories;
	float textWidth = 0;
	for (const Category& category : categories)
	{
		textWidth = std::max(textWidth, ImGui::CalcTextSize(category.name).x);
		if (filter.category == category.name)
			current = &category;
	}

	const ImGuiStyle& style = ImGui::GetStyle();
	const float gap = ImGui::GetFontSize() + style.ItemInnerSpacing.x;
	const float width = gap + textWidth + 2 * style.FramePadding.x + ImGui::GetFrameHeight();
	ImGui::SetNextItemWidth(std::min(width, ImGui::GetContentRegionAvail().x));
	if (ImGui::BeginCombo("##VaultCategory", nullptr, ImGuiComboFlags_HeightLarge))
	{
		Categories();
		ImGui::EndCombo();
	}
	if (ImGui::BeginComboPreview())
	{
		DrawCategory(*current, ImGui::GetCursorScreenPos());
		ImGui::EndComboPreview();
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
	if (ImGui::MenuItem("Move to Recycle Bin"))
	{
		// The menu always opens on a selected tile. A clip has no file of its own.
		recycling = selected;
		std::erase_if(recycling, [&](const std::string& path)
		{
			return clipEntries.files.contains(path);
		});
		dialog = "Recycle";
	}
}

const AssetVault::Asset& WindowVault::DisplayAsset(const std::string& path) const
{
	const std::map<std::string, Asset>::const_iterator clip = clipEntries.files.find(path);
	if (clip != clipEntries.files.end())
		return clip->second;
	const std::map<std::string, Asset>& files = catalog.Data().files;
	const std::map<std::string, Asset>::const_iterator item = files.find(path);
	if (item != files.end())
		return item->second;
	return discoveries.files.at(path);
}

bool WindowVault::SelectionReady() const
{
	return discoveries.files.empty() ||
		std::ranges::none_of(selected, [&](const std::string& path)
	{
		return discoveries.files.contains(SourcePath(path));
	});
}

void WindowVault::SortResults(Paths& results) const
{
	if (!sort)
		return;
	std::ranges::stable_sort(results, [&](const std::string& left, const std::string& right)
	{
		const Asset& a = DisplayAsset(left);
		const Asset& b = DisplayAsset(right);
		if (sort == 1)
			return a.name < b.name;
		if (sort == 2)
			return a.category < b.category;
		return a.bytes > b.bytes;
	});
}

void WindowVault::ShowDiscoveries()
{
	std::unique_ptr<AssetVault::Index> batch = catalog.TakeDiscoveries();
	if (!batch)
		return;
	// Append matching arrivals so the tiles under the pointer stay put until the final sort.
	Paths matches;
	if (!dirty)
	{
		matches = Search(*batch, filter);
		if (!clipsDirty)
		{
			IndexClips(*batch);
			matches.append_range(SearchClips(*batch, matches));
		}
	}
	discoveries.files.merge(batch->files);
	discoveries.formats.merge(batch->formats);
	SortResults(matches);
	visible.append_range(std::move(matches));
}

void WindowVault::Filter()
{
	if (clipsDirty && (filter.category == "Animations" || (filter.category.empty() && !filter.search.empty())))
	{
		clipEntries.files.clear();
		IndexClips(catalog.Data());
		IndexClips(discoveries);
		clipsDirty = false;
	}
	visible = Search(catalog.Data(), filter);
	visible.append_range(SearchClips(catalog.Data(), visible));
	if (!discoveries.files.empty())
	{
		Paths batch = Search(discoveries, filter);
		batch.append_range(SearchClips(discoveries, batch));
		visible.append_range(std::move(batch));
	}
	SortResults(visible);
	if (!selected.empty())
	{
		std::set<std::string> shown(visible.begin(), visible.end());
		std::erase_if(selected, [&](const std::string& path)
		{
			return !shown.contains(path);
		});
	}
	dirty = false;
}

GridSelection::Tiles WindowVault::Tiles() const
{
	return {static_cast<int>(visible.size()), [this](int index)
	{
		return &visible[index];
	}};
}

void WindowVault::Tile(const Asset& item, int index)
{
	const float width = view.tile.x;
	const float height = view.tile.y;
	ImGui::PushID(item.path.c_str());
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const bool active = selected.contains(item.path);
	if (ImGui::Selectable("##asset", active, ImGuiSelectableFlags_None, {width, height}))
		box.Click(Tiles(), index);
	const bool hovered = ImGui::IsItemHovered();
	if (hovered && view.AfterLabel(item.name, at) && ImGui::IsMouseClicked(0))
		box.Press();
	const bool pending = discoveries.files.contains(SourcePath(item.path));
	if (!pending && !box.Pressed() && ImGui::BeginDragDropSource())
	{
		if (SelectionReady())
		{
			if (!ImGui::GetDragDropPayload())
			{
				dragged.assign(selected.begin(), selected.end());
				if (!active)
					dragged = {item.path};
			}
			ImGui::SetDragDropPayload("VaultAssets", nullptr, 0);
			ImGui::Text("%zu selected", dragged.size());
		}
		ImGui::EndDragDropSource();
	}
	if (ImGui::BeginPopupContextItem())
	{
		entry = item.path;
		if (!active)
			selected = {entry};
		if (SelectionReady())
		{
			// Licenses belong to files. A virtual clip cannot own one independently.
			if (std::ranges::none_of(selected, [this](const std::string& path)
			{
				return clipEntries.files.contains(path);
			}))
				LicenseMenu();
			if (library && ImGui::MenuItem("Import to Library", nullptr, false, CanImport(item)))
				ImportInto(library->destination());
			if (!clipEntries.files.contains(entry))
				Manage();
		}
		else
			ImGui::TextDisabled("Actions available when indexing finishes");
		ImGui::EndPopup();
	}
	const float side = view.preview;
	ImVec2 center = at + ImVec2(side * .5f + 2, side * .5f + 2);
	if (item.category != "Fonts" || !fonts.Tile(catalog.root / Native(item.path), at + ImVec2(2, 2), side, view.zoom == 0))
		DrawThumbnail(item, center, side);
	if (hovered && !item.clips.empty())
		HoverPreview(item, center, side);
	const bool badge = !CanImport(item) || !Imported(item).empty();
	view.DrawLabel(item.name, at, badge ? 22.f : 0.f);
	if (badge)
	{
		const ImVec2 pos = at + ImVec2(width - 10, 10);
		draw->AddCircleFilled(pos, 9, ImGui::GetColorU32(ImGuiCol_PopupBg));
		if (CanImport(item))
			ImGui::RenderCheckMark(draw, pos - ImVec2(6, 6), ImGui::GetColorU32(ImGuiCol_TextLink), 12);
		else
			draw->AddImage(ImGui::GetLabelIcon("Icon.Warning"), pos - ImVec2(7, 7), pos + ImVec2(7, 7), {0, 0}, {1, 1},
				ImGui::GetColorU32(EditorTheme::Warning));
	}
	ImGui::PopID();
}

void WindowVault::ClearPosters()
{
	if (thumbnailKey.starts_with("model:"))
	{
		thumbnail.Cancel();
		thumbnailKey.clear();
	}
	std::erase_if(images, [&](const std::pair<const std::string, ThumbnailEntry>& pair)
	{
		if (!pair.first.starts_with("model:"))
			return false;
		if (pair.second.image.handle)
			retired.push_back(pair.second.image.handle);
		return true;
	});
}

void WindowVault::DrawThumbnail(const Asset& item, ImVec2 center, float side)
{
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (scenePreviews && Extension(item.name) == ".sc")
	{
		const ScenePreviews::Image image = scenePreviews->Vault(catalog.root, item.path, item.version);
		if (image.handle)
		{
			const float ratio = side / std::max(image.width, image.height);
			ImVec2 half(image.width * ratio * .5f, image.height * ratio * .5f);
			draw->AddImage(Graphics::UiTexture(image.handle), center - half, center + half);
			return;
		}
	}
	const bool model = PreviewModel(SourcePath(item.path));
	const bool icon = !model && !ImageFile(item.name);
	std::string key = icon ? "icon:" + Extension(item.name) : item.version + ":" + item.path;
	if (model)
		key = "model:" + key;
	ThumbnailEntry& entry = images[key];
	if (!entry.frame && !thumbnail.Valid())
	{
		thumbnailKey = key;
		thumbnail = BackgroundJobManager::Instance().Start("Generating Vault thumbnail",
			[root = catalog.root, path = item.path, version = item.version, icon, name = item.name, model](std::stop_token)
		{
			if (model)
				return Playback::Poster(root, path, version);
			if (icon)
				return FileIcon(name);
			const Path source = CheckedPath(root, path);
			const Path cache = Thumbnail(root, path, version);
			if (fs::exists(cache))
			{
				try
				{
					return LoadPicture(cache, 224);
				}
				catch (const std::exception&)
				{
				}
			}
			BackgroundJobManager::ThrowIfCancelled();
			Picture picture = LoadPicture(source, 224);
			BackgroundJobManager::ThrowIfCancelled();
			try
			{
				GameFiles::Replace(cache, picture.Png());
			}
			catch (const std::exception&)
			{
			}
			return picture;
		});
	}
	if (entry.frame || thumbnailKey == key)
		entry.frame = lastFrame;
	const ThumbnailImage& image = entry.image;
	if (image.handle)
	{
		float ratio = side / std::max(image.width, image.height);
		if (icon)
			ratio = std::min(ratio, 1.5f);
		ImVec2 half(image.width * ratio * .5f, image.height * ratio * .5f);
		draw->AddImage(Graphics::UiTexture(image.handle), center - half, center + half);
	}
	else
	{
		if (item.category == "Animations")
		{
			const ImVec2 half(side * .18f, side * .18f);
			draw->AddImage(
				ImGui::GetLabelIcon("Vault.Keyframe"), center - half, center + half, {0, 0}, {1, 1}, ImGui::GetColorU32(ImGuiCol_TextDisabled));
			return;
		}
		std::string label = Extension(item.name);
		if (label.empty())
			label = "File";
		ImVec2 size = ImGui::CalcTextSize(label.c_str());
		if (size.x <= side)
			draw->AddText(center - size * .5f, ImGui::GetColorU32(ImGuiCol_TextDisabled), label.c_str());
	}
}

void WindowVault::Browser()
{
	view.Layout([&]()
	{
		if (selected.empty())
			return -1;
		const Paths::const_iterator focus = std::ranges::find(visible, selected.contains(anchor) ? anchor : *selected.begin());
		return focus == visible.end() ? -1 : static_cast<int>(focus - visible.begin());
	});
	if (std::exchange(revealSelection, false))
	{
		const Paths::const_iterator found = std::ranges::find(visible, anchor);
		if (found != visible.end())
			ImGui::SetScrollY(view.RowTop(static_cast<int>(found - visible.begin())));
	}
	if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A))
		selected.insert(visible.begin(), visible.end());
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const GridSelection::Tiles tiles = Tiles();
	view.DrawTiles(tiles.count, [&](int index)
	{
		Tile(DisplayAsset(visible[index]), index);
	});
	box.UpdateBox(tiles, view, origin);
	if (hoverTile.Left(lastFrame))
		ClearHover();
	TrimThumbnails(images, 32 * 1024 * 1024, lastFrame);
}

const Asset* WindowVault::ShownAsset() const
{
	if (selected.empty())
		return nullptr;
	return &DisplayAsset(selected.contains(anchor) ? anchor : *selected.begin());
}

void WindowVault::LoadSelection(const Asset& item)
{
	const std::string key = item.path + ":" + item.version;
	const bool changed = previewKey != key;
	if (changed)
	{
		ClearSelectionPreview();
		previewKey = key;
		loadPicture = true;
		scale = 1;
		pan = {};
		pitch = ViewportCamera::defaultPitch;
		yaw = ViewportCamera::defaultYaw;
		page = pages = 0;
	}
	const std::string path = SourcePath(item.path);
	try
	{
		if (PreviewModel(path))
		{
			if (!mesh && previewError.empty())
				LoadMesh(item, key);
		}
		else if (changed && item.category == "Fonts")
		{
			font = FontPreview::Describe(catalog.Path(path));
		}
		else if (changed && AudioClip(path))
		{
			const std::string file = Utf8(catalog.Path(path));
			audioPreview = std::make_unique<ResourceAudioClip>("vault:" + file);
			audioPreview->SetAssetsFile(file);
		}
		else if (changed && Extension(path) != ".sc" && TextFile(item.name))
		{
			std::ifstream stream(catalog.Path(path), std::ios::binary);
			previewText.resize(size_t(std::min<uint64_t>(item.bytes, 65536)));
			stream.read(previewText.data(), previewText.size());
		}
	}
	catch (const BackgroundJobCancelled&)
	{
	}
	catch (const std::exception& e)
	{
		previewError = e.what();
	}
}

void WindowVault::LoadMesh(const Asset& item, const std::string& key)
{
	if (previewLoad.Ready())
	{
		if (previewLoading == key)
			mesh = previewLoad.Get();
		else
			previewLoad.Reset();
	}
	if (!mesh && !previewLoad.Valid())
	{
		if (item.bytes < 512 * 1024 && item.clips.empty())
			mesh = std::make_unique<Playback>(catalog.root, item.path);
		else
		{
			previewLoading = key;
			previewLoad = LoadPreview(item, "Loading Vault preview");
		}
	}
	if (!mesh)
		return;
	const std::string path = SourcePath(item.path);
	if (ModelFile(path) && item.category == "Animations")
		mode = ExtractMode::Clip;
	if (Extension(path) == ".obj")
		mode = ExtractMode::Model;
}

void WindowVault::ShowPreview(const Asset& item, float height, bool resizable)
{
	const std::string path = SourcePath(item.path);
	const std::string ext = Extension(path);
	if (PreviewModel(path) && !mesh && previewError.empty())
	{
		ImGui::TextDisabled("Loading preview...");
		return;
	}
	try
	{
		if (mesh)
			ModelPreview(height, resizable);
		else if (ImageFile(path) || ext == ".pdf" || (ext == ".sc" && scenePreviews))
			PicturePreview(item, height);
		if (!previewText.empty())
		{
			if (ImGui::BeginChild("##source", {0, height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
				ImGui::TextUnformatted(previewText.c_str());
			ImGui::EndChild();
		}
		if (item.category == "Audio" || item.category == "Videos")
			AudioPreview(item);
	}
	catch (const BackgroundJobCancelled&)
	{
	}
	catch (const std::exception& e)
	{
		previewError = e.what();
	}
	if (!previewError.empty())
		ImGui::TextWrapped("%s", previewError.c_str());
	if (item.category != "Fonts")
		return;
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
	ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ImGui::GetStyle().FrameRounding);
	fonts.Specimen(catalog.root / Native(item.path), height);
	ImGui::PopStyleVar();
	ImGui::PopStyleColor();
	fonts.Controls();
}

void WindowVault::PicturePreview(const Asset& item, float height)
{
	if (pages > 1)
	{
		if (ImGui::SmallButton("<") && page > 0)
		{
			--page;
			loadPicture = true;
		}
		ImGui::SameLine();
		ImGui::Text("%d / %d", page + 1, pages);
		ImGui::SameLine();
		if (ImGui::SmallButton(">") && page + 1 < pages)
		{
			++page;
			loadPicture = true;
		}
	}
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const ImVec2 box(std::max(10.f, ImGui::GetContentRegionAvail().x), height);
	ImGui::GetWindowDrawList()->AddRectFilled(at, at + box, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
	ImGui::InvisibleButton("##preview", box);
	const ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsItemHovered())
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		scale = std::clamp(scale + io.MouseWheel * .15f, .25f, 8.f);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			pan = {};
			scale = 1;
		}
	}
	if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		pan += io.MouseDelta;

	const std::string ext = Extension(item.path);
	const bool scene = ext == ".sc";
	if (std::exchange(loadPicture, false) && !scene)
	{
		Picture picture;
		if (ext == ".pdf")
			picture = PdfPage(catalog.Path(item.path), page, pages);
		else
			picture = LoadPicture(catalog.Path(item.path), 2048);
		if (preview.handle)
			retired.push_back(preview.handle);
		preview = {Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data()), picture.width, picture.height};
	}
	ThumbnailImage display = preview;
	if (scene)
	{
		const ScenePreviews::Image image = scenePreviews->Vault(catalog.root, item.path, item.version);
		display = {image.handle, image.width, image.height};
	}
	if (!display.handle)
	{
		if (scene)
			ImGui::TextDisabled("Main camera preview unavailable");
		return;
	}
	previewSize = ImVec2(float(display.width), float(display.height));
	const ImVec2 center = at + box * .5f + pan;
	const ImVec2 half = previewSize * (.5f * scale * std::min(box.x / display.width, box.y / display.height));
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(at, at + box, true);
	draw->AddImage(Graphics::UiTexture(display.handle), center - half, center + half);
	draw->PopClipRect();
}

void WindowVault::AudioPreview(const Asset& item)
{
	if (audioPreview)
	{
		AudioEditor::Asset(audio, *audioPreview, false, true);
		return;
	}
	if (Extension(item.path) == ".playlist")
	{
		ImGui::TextDisabled("Import the playlist and its clips to preview the sequence.");
		return;
	}
	if (ImGui::Button("Play"))
		media.Play(catalog.Path(item.path));
	ImGui::SameLine();
	if (ImGui::Button("Stop"))
		media.Stop();
}

void WindowVault::AssetHeader(const Asset& item) const
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float size = ImGui::GetFontSize();
	const float side = size * 2 + style.ItemSpacing.y;
	const ImVec2 start = ImGui::GetCursorScreenPos();
	for (const Category& category : categories)
	{
		if (item.category != category.name)
			continue;
		if (const ImTextureID icon = ImGui::GetLabelIcon(category.icon))
		{
			ImDrawList* draw = ImGui::GetWindowDrawList();
			const ImVec2 inset(side * .2f, side * .2f);
			const ImVec2 end = start + ImVec2(side, side);
			draw->AddRectFilled(start, end, ImGui::GetColorU32(ImGuiCol_Button), style.FrameRounding);
			draw->AddImage(icon, start + inset, end - inset, {0, 0}, {1, 1}, ImGui::GetColorU32(ImGuiCol_TextLink));
			ImGui::Dummy({side, side});
			ImGui::SameLine();
		}
		break;
	}
	ImGui::BeginGroup();
	ImGui::TextWrapped("%s", item.name.c_str());
	ImGui::TextDisabled("%s", item.category.c_str());
	ImGui::EndGroup();
}

void WindowVault::AssetDetails(const Asset& item)
{
	if (!CanImport(item))
	{
		const float size = ImGui::GetFontSize();
		ImGui::ImageWithBg(ImGui::GetLabelIcon("Icon.Warning"), {size, size}, {0, 0}, {1, 1}, {}, EditorTheme::Warning);
		ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
		ImGui::TextWrapped("Unsupported Library format");
		ImGui::PopStyleColor();
	}
	if (mesh)
		ModelPanel(item);
	if (ImGui::CollapsingHeader("Details", ImGuiTreeNodeFlags_DefaultOpen))
		Properties(item);
	TagsPanel(item);
}

void WindowVault::Details()
{
	const Asset* item = ShownAsset();
	if (!item)
		return;
	LoadSelection(*item);
	AssetHeader(*item);
	ShowPreview(*item, PreviewHeight(), true);
	AssetDetails(*item);
}

void WindowVault::DrawDialogs()
{
	if (!dialog.empty())
	{
		ImGui::OpenPopup(dialog.c_str());
		dialog.clear();
	}
	LicenseDialogs();
	TagDialog();
	ImportDialog();
	for (const char* mode : {"Rename", "New folder", "Recycle", "Move", "Rename tag"})
	{
		if (!ImGui::BeginPopupModal(mode, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			continue;
		DialogFields(mode);
		if (ImGui::Button("Confirm"))
		{
			try
			{
				ApplyDialog(mode);
				message.clear();
				ImGui::CloseCurrentPopup();
			}
			catch (const std::exception& e)
			{
				message = e.what();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
			ImGui::CloseCurrentPopup();
		if (!message.empty())
			ImGui::TextWrapped("%s", message.c_str());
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
	if (mode == "Recycle")
	{
		RecycleFields();
		return;
	}
	ImGui::TextUnformatted(entry.c_str());
	if (mode == "Move")
	{
		if (!ImGui::BeginCombo("Destination", editName.empty() ? "Vault" : editName.c_str()))
			return;
		if (ImGui::Selectable("Vault"))
			editName.clear();
		for (const std::string& path : catalog.Data().folders | std::views::keys)
		{
			if (!path.empty() && !Under(path, entry) && ImGui::Selectable(path.c_str()))
				editName = path;
		}
		ImGui::EndCombo();
	}
	else
		ImGui::InputText("Name", &editName);
}

void WindowVault::RecycleFields()
{
	constexpr size_t limit = 8;
	size_t listed = 0;
	for (const std::string& path : recycling)
	{
		if (listed == limit)
			break;
		ImGui::TextUnformatted(path.c_str());
		++listed;
	}
	if (recycling.size() > listed)
		ImGui::TextDisabled("and %zu more", recycling.size() - listed);
	if (recycling.size() == 1)
		ImGui::TextUnformatted("Move this entry and all its contents to the Recycle Bin?");
	else
		ImGui::Text("Move these %zu entries and all their contents to the Recycle Bin?", recycling.size());
	if (std::ranges::any_of(selected, [&](const std::string& path)
	{
		return clipEntries.files.contains(path);
	}))
	{
		ImGui::TextDisabled("Selected clips belong to a model file and are not removed on their own.");
	}
	for (const std::pair<const std::string, Paths>& reference : catalog.Data().references)
	{
		const Paths& owners = reference.second;
		if (std::ranges::all_of(owners, [&](const std::string& owner)
		{
			return Under(owner, recycling);
		}))
		{
			ImGui::Text("Also recycle %s (%zu references)", reference.first.c_str(), owners.size());
		}
	}
}

void WindowVault::ApplyDialog(std::string_view mode)
{
	if (mode == "Rename tag")
		RenameTag();
	else if (mode == "Recycle")
		Recycle();
	else if (mode == "Move")
		MoveEntry(Utf8(Native(editName) / Native(entry).filename()));
	else
	{
		if (!ValidFileName(editName))
			throw std::runtime_error("Invalid name.");
		if (mode == "Rename")
			MoveEntry(Utf8(Native(entry).parent_path() / Native(editName)));
		else
			CreateFolder(Utf8(Native(entry) / Native(editName)));
	}
}

void WindowVault::Recycle()
{
	try
	{
		catalog.Recycle(recycling);
	}
	catch (const std::exception&)
	{
		// Keep what is still there, so Confirm can try it again.
		std::erase_if(recycling, [&](const std::string& path)
		{
			return !fs::exists(catalog.Path(path));
		});
		throw;
	}
	recycling.clear();
}

void WindowVault::RenameTag()
{
	const Paths before = Tags(oldTag), after = Tags(newTag);
	if (before.size() != 1 || after.size() != 1)
		throw std::runtime_error("Specify one old and one new tag.");
	Paths matches;
	std::map<std::string, Paths> changes;
	for (const Asset& asset : catalog.Data().files | std::views::values)
	{
		Paths names;
		if (std::ranges::contains(asset.tags, before.front()) || std::ranges::contains(asset.automatic, before.front()))
			names.emplace_back();
		if (asset.metadata.contains("clips"))
		{
			const Json& clips = asset.metadata.at("clips");
			for (Json::const_iterator clip = clips.begin(); clip != clips.end(); ++clip)
			{
				if (std::ranges::contains(clip->value("tags", Paths{}), before.front()))
					names.push_back(clip.key());
			}
		}
		if (names.empty())
			continue;
		matches.push_back(asset.path);
		changes.emplace(asset.path, std::move(names));
	}
	catalog.Edit(matches, [&](const std::string& path, Json& data)
	{
		for (const std::string& name : changes.at(path))
		{
			if (name.empty())
				ChangeTags(data, after, before);
			else if (data.contains("clips") && data.at("clips").contains(name))
				ChangeTags(data["clips"][name], after, before);
		}
	});
}

void WindowVault::CreateFolder(const std::string& target)
{
	const Path path = catalog.Path(target);
	if (fs::exists(path))
		throw std::runtime_error("Name already in use.");
	fs::create_directory(path);
	catalog.Refresh({target});
}

void WindowVault::MoveEntry(const std::string& target)
{
	const Path from = catalog.Path(entry), to = catalog.Path(target);
	// Windows finds the same entry when a rename only changes upper and lower case.
	if (fs::exists(to) && !fs::equivalent(from, to))
		throw std::runtime_error("Name already in use.");
	if (!MoveFileW(from.c_str(), to.c_str()))
		throw std::runtime_error("Could not move file or folder.");
	catalog.Refresh({entry, target});
}

void WindowVault::LibraryDrop()
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (!ImGui::BeginDragDropTargetCustom(window->InnerRect, window->GetID("LibraryDrop")))
		return;
	for (const char* type : {"ContentBrowserItem", "ScriptPath", "LibraryPaths"})
	{
		if (ImGui::AcceptDragDropPayload(type))
			dropped = library->drag();
	}
	ImGui::EndDragDropTarget();
}

void WindowVault::TrackPage(const ImGuiWindow& window)
{
	ImVec2 topLeft = window.Pos;
	if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable))
	{
		int x = 0, y = 0;
		if (SDL_Window* sdl = SDL_GetKeyboardFocus(); sdl && SDL_GetWindowPosition(sdl, &x, &y))
			topLeft += ImVec2(float(x), float(y));
	}
	pageBounds = ImRect(topLeft, topLeft + window.Size);
	lastFrame = ImGui::GetFrameCount();
}

void WindowVault::UpdateResults()
{
	if (dirty)
		Filter();
	if (selected.empty() && !previewKey.empty())
		ClearSelectionPreview();
}

bool WindowVault::DrawUnavailable() const
{
	if (!catalog.root.empty())
		return false;
	ImGui::TextWrapped("%s", message.empty() ? "Vault unavailable." : message.c_str());
	return true;
}

void WindowVault::DrawMessages()
{
	if (message.empty() && catalog.error.empty())
		return;
	if (catalog.error.empty())
	{
		if (ImGui::SmallButton("x##error"))
			message.clear();
		ImGui::SetItemTooltip("Dismiss error");
		ImGui::SameLine();
	}
	ImGui::TextWrapped("%s", catalog.error.empty() ? message.c_str() : catalog.error.c_str());
}

void WindowVault::DrawContents()
{
	TrackPage(*ImGui::GetCurrentWindow());
	if (DrawUnavailable())
		return;
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	if (ImGui::IconButton("Vault.Add", "Add to Vault"))
		ImGui::OpenPopup("Add");
	AddPopup();
	ImGui::SameLine();
	CategoryDropdown();
	if (right - ImGui::GetItemRectMax().x >= spacing + HintWidth() + SearchToolsWidth())
		ImGui::SameLine();
	SearchBar();
	UpdateResults();
	DrawMessages();

	const ImVec2 room = ImGui::GetContentRegionAvail();
	const FooterLayout footer = MeasureFooter(room.x);
	const float height = std::max(30.f, room.y - footer.rows * ImGui::GetFrameHeightWithSpacing());
	const bool stacked = room.x < 315;
	float side = std::clamp(rightWidth, 135.f, std::max(135.f, room.x * .57f));
	float center = stacked ? room.x : room.x - side - spacing;
	if (!stacked)
	{
		const ImVec2 start = ImGui::GetCursorScreenPos() + ImVec2(center, 0);
		const ImRect separator(start, start + ImVec2(spacing, height));
		if (ImGui::SplitterBehavior(separator, ImGui::GetID("##detailWidth"), ImGuiAxis_X, &center, &side, room.x * .40f, 135.f))
			rightWidth = side;
	}
	// A narrow window shows either the browser or the details. A box selection finishes first.
	const bool details = !selected.empty() && !box.Pressed();
	if (!stacked || !details)
	{
		if (ImGui::BeginChild("##browser", {center, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
		{
			Browser();
		}
		ImGui::EndChild();
	}
	if (!stacked)
		ImGui::SameLine();
	if (!stacked || details)
	{
		if (ImGui::BeginChild("##details", {0, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
		{
			if (stacked && ImGui::SmallButton("< Assets"))
				selected.clear();
			Details();
		}
		ImGui::EndChild();
	}
	Footer(footer);
	DrawDialogs();
}

bool WindowVault::HasOptions() const
{
	return true;
}

bool WindowVault::Importing() const
{
	return !transfer.files.empty() && !transfer.toVault;
}
