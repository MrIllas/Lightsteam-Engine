#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "VaultPlayback.h"
#include "VaultModelGPU.h"
#include <cmath>
#include "Graphics.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <format>

using namespace Ember;
using namespace AssetVault;

void WindowVault::IndexClips(const AssetVault::Index& index)
{
	for (const std::pair<const std::string, Asset>& file : index.files)
	{
		const std::string& path = file.first;
		const Asset& asset = file.second;
		if (asset.clips.empty() || (asset.category == "Animations" && asset.clips.size() == 1) || !ModelFile(path))
			continue;
		for (const std::string& name : asset.clips)
		{
			const std::string key = path + "|clip|" + name;
			Asset& clip = clipEntries.files[key];
			clip.path = key;
			clip.name = name + " (" + Utf8(Native(asset.name).stem()) + ")";
			clip.clips = {name};
			clip.category = "Animations";
			clip.supported = true;
			clip.bytes = asset.bytes;
			clip.version = asset.version;
			clip.licenses = asset.licenses;
			clip.skinned = asset.skinned;
			clip.metadata = Json::object();
			if (asset.metadata.contains("clips") && asset.metadata.at("clips").contains(name))
				clip.metadata = asset.metadata.at("clips").at(name);
			clip.tags = clip.metadata.value("tags", Paths{});
			clip.automatic = asset.automatic;
			clip.automatic.append_range(asset.tags);
			const Paths hidden = clip.metadata.value("hidden", Paths{});
			std::erase_if(clip.automatic, [&](const std::string& tag)
			{
				return std::ranges::contains(hidden, tag) || std::ranges::contains(clip.tags, tag);
			});
			clip.key = LowerCase(path + " " + name + " animations");
			for (const Paths* tags : {&clip.tags, &clip.automatic})
			{
				for (const std::string& tag : *tags)
					clip.key += " " + tag;
			}
		}
	}
}

WindowVault::Paths WindowVault::SearchClips(const AssetVault::Index& index, Paths& assets)
{
	if (filter.category != "Animations" && (!filter.category.empty() || filter.search.empty()))
		return {};
	if (filter.category == "Animations")
	{
		std::erase_if(assets, [&](const std::string& path)
		{
			const Asset& asset = index.files.at(path);
			return asset.clips.size() > 1 && ModelFile(path);
		});
	}
	AssetVault::Query query = filter;
	query.format.clear();
	Paths clips = Search(clipEntries, query);
	std::erase_if(clips, [&](const std::string& key)
	{
		const std::string source = SourcePath(key);
		return !index.files.contains(source) || (!filter.format.empty() && Extension(source) != filter.format);
	});
	return clips;
}

void WindowVault::EditTags(const Paths& add, const Paths& remove)
{
	std::map<std::string, Paths> groups;
	Paths paths;
	for (const std::string& key : selected)
	{
		const std::string path = SourcePath(key);
		if (!groups.contains(path))
			paths.push_back(path);
		groups[path].push_back(ClipName(key));
	}
	catalog.Edit(paths, [&](const std::string& path, Json& data)
	{
		for (const std::string& name : groups.at(path))
		{
			Json& record = name.empty() ? data : data["clips"][name];
			if (!record.is_object())
				record = Json::object();
			ChangeTags(record, add, remove);
		}
	});
}

Extraction WindowVault::ImportOptions(std::string& path) const
{
	Extraction result;
	const std::string key = path;
	path = SourcePath(key);
	if (!ModelFile(path))
		return result;
	const Asset& asset = catalog.Data().files.at(path);
	result.clip = ClipName(key);
	if (!result.clip.empty())
		result.mode = ExtractMode::Clip;
	else if (asset.category == "Animations" && !asset.clips.empty())
		result.mode = ExtractMode::AllClips;
	else if (Extension(path) == ".obj")
		result.mode = ExtractMode::Model;
	if (mesh && mesh->file == path && selected.size() == 1 && selected.contains(key) && previewKey == key + ":" + asset.version)
	{
		result.mode = mode;
		result.clip = mesh->clipName;
		if (mode == ExtractMode::Objects)
			result.parts = mesh->VisibleParts();
		if (mode != ExtractMode::Complete)
		{
			if (mesh->Changed())
				throw std::runtime_error("Preview inputs have changed. Refresh the Vault before importing.");
			result.preview = mesh->source;
		}
	}
	return result;
}

BackgroundJob<std::unique_ptr<Playback>> WindowVault::LoadPreview(const Asset& item, const char* label)
{
	std::vector<Candidate> candidates;
	if (!item.clips.empty())
		candidates = PreviewCandidates(catalog.Data(), SourcePath(item.path));
	return BackgroundJobManager::Instance().Start(label,
		[root = catalog.root, entry = item.path, candidates = std::move(candidates)](std::stop_token)
	{
		return std::make_unique<Playback>(root, entry, candidates);
	});
}

void WindowVault::ClearHover()
{
	hover.reset();
	hoverTile = {};
	hoverLoad.Cancel();
	hoverLoading.clear();
	if (hoverImage.handle)
		retired.push_back(hoverImage.handle);
	hoverImage = {};
}

void WindowVault::HoverPreview(const Asset& item, ImVec2 center, float side)
{
	const std::string key = item.path + ":" + item.version;
	if (!hoverTile.Is(key))
		ClearHover();
	if (!hoverTile.Play(key, lastFrame))
		return;
	try
	{
		if (hoverLoad.Ready())
		{
			if (hoverLoading == key)
				hover = hoverLoad.Get();
			else
				hoverLoad.Reset();
		}
		if (!hover && !hoverLoad.Valid())
		{
			hoverLoading = key;
			hoverLoad = LoadPreview(item, "Loading Vault hover preview");
		}
		if (hover && hover->Advance(ImGui::GetTime(), TileHover::playInterval))
		{
			const Picture picture = hover->Render(160);
			if (hoverImage.handle)
				retired.push_back(hoverImage.handle);
			hoverImage = {Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data()), picture.width, picture.height};
		}
		if (!hoverImage.handle)
			return;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImVec2 half(side * .5f, side * .5f);
		draw->AddRectFilled(center - half, center + half, ImGui::GetColorU32(ImGuiCol_FrameBg), 3);
		draw->AddImage(Graphics::UiTexture(hoverImage.handle), center - half, center + half);
	}
	catch (const std::exception&)
	{
		hoverTile.Postpone();
	}
}

bool WindowVault::AssetPicker(const char* label, const std::string& value, bool models, std::string& choice)
{
	bool changed = false;
	ImGui::PushID(label);
	ImGui::SetNextItemWidth(-1);
	if (ImGui::BeginCombo("##assetPicker", value.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::IsWindowAppearing())
			assetSearch.clear();
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##find", models ? "Search compatible models" : "Search textures", &assetSearch);
		if (models)
		{
			if (!mesh->source->model.parts.empty() &&
				ImGui::Selectable("Original mesh", mesh->target == mesh->source && !mesh->meshFile.empty()))
			{
				choice = mesh->file;
				changed = true;
			}
			if (ImGui::Selectable("Skeleton only", mesh->meshFile.empty()))
			{
				choice.clear();
				changed = true;
			}
		}
		else if (ImGui::Selectable("Restore original"))
		{
			choice.clear();
			changed = true;
		}
		const std::string query = LowerCase(assetSearch);
		const std::map<std::string, Asset>& files = catalog.Data().files;
		int count = 0;
		for (const std::pair<const std::string, Asset>& file : files)
		{
			const std::string& path = file.first;
			const Asset& asset = file.second;
			if (models)
			{
				if (!asset.skinned || asset.category != "Models" || path == mesh->file)
					continue;
			}
			else if (asset.category != "Textures" && asset.category != "Images" && asset.category != "Sprites")
				continue;
			if (!asset.key.contains(query))
				continue;
			if (models)
			{
				const std::pair<std::map<std::string, std::string>::iterator, bool> result = mesh->matches.try_emplace(path);
				std::string& match = result.first->second;
				if (result.second)
					match = mesh->Compatibility(asset.joints);
				if (match != "Compatible")
					continue;
			}
			if (++count > 100)
			{
				ImGui::TextDisabled("Search to narrow results");
				break;
			}
			std::string name = asset.name;
			if (models)
				name += "  (Compatible)";
			ImGui::PushID(path.c_str());
			if (ImGui::Selectable(name.c_str(), models && path == mesh->meshFile))
			{
				choice = path;
				changed = true;
			}
			ImGui::SetItemTooltip("%s", path.c_str());
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	if (ImGui::BeginDragDropTarget())
	{
		if (ImGui::AcceptDragDropPayload("VaultAssets") && dragged.size() == 1)
		{
			choice = dragged.front();
			changed = true;
		}
		ImGui::EndDragDropTarget();
	}
	ImGui::PopID();
	return changed;
}

void WindowVault::SaveViewport()
{
	try
	{
		viewport.Save(catalog.root);
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

float WindowVault::ResizePreview(float defaultHeight)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float available = ImGui::GetWindowHeight();
	const float maximum = std::max(90.f, std::floor(available * .85f));
	const float height = viewport.height > 0 ? viewport.height : defaultHeight;
	float size = std::clamp(height, 90.f, maximum);
	float remaining = available - size;
	const ImVec2 edge = at + ImVec2(0, size + 2);
	const ImRect separator(edge, edge + ImVec2(std::max(10.f, ImGui::GetContentRegionAvail().x), 2));
	if (ImGui::SplitterBehavior(separator, ImGui::GetID("##previewHeight"), ImGuiAxis_Y, &size, &remaining, 90.f, available - maximum, 2.f) &&
		ImGui::IsItemEdited())
	{
		viewport.height = size;
	}
	if (ImGui::IsItemDeactivatedAfterEdit())
		SaveViewport();
	return size;
}

void WindowVault::ViewportTools()
{
	struct Tool
	{
		const char* label;
		const char* tooltip;
		bool* value;
	};
	const bool animated = mesh->Current() != nullptr;
	const Tool tools[] = {{"Floor", "Show the floor", &viewport.floor}, {"Grid", "Show the grid", &viewport.grid},
		{"Skybox", "Show the sky", &viewport.skybox},
		{"In place", "Keep the character from traveling across the floor", animated ? &mesh->inPlace : nullptr},
		{"Skeleton", "Show the joints over the character", animated ? &mesh->skeleton : nullptr}};

	const ImGuiStyle& style = ImGui::GetStyle();
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	const bool* changed = nullptr;
	for (const Tool& tool : tools)
	{
		if (!tool.value)
			continue;
		// The buttons continue below in a narrow panel.
		const float width = ImGui::CalcTextSize(tool.label).x + 2 * style.FramePadding.x;
		if (&tool != tools && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right)
			ImGui::SameLine();
		if (ImGui::ToggleButton(tool.label, *tool.value))
		{
			*tool.value = !*tool.value;
			changed = tool.value;
		}
		ImGui::SetItemTooltip("%s", tool.tooltip);
	}
	if (!changed)
		return;
	if (changed == &mesh->inPlace)
		mesh->Reframe();
	else if (changed == &mesh->skeleton)
		mesh->dirty = true;
	else
		SaveViewport();
}

void WindowVault::RenderPreview(ImVec2 box, bool cameraMoved)
{
	// Supersample small previews while bounding the cost of very large panels.
	const bool bones = mesh->skeleton || mesh->target->model.parts.empty() || mesh->meshFile.empty();
	const float density = std::min(bones ? 1.f : 2.f, 1280.f / std::max(box.x, box.y));
	const int width = std::max(1, int(std::round(box.x * density)));
	const int height = std::max(1, int(std::round(box.y * density)));
	if (mesh->dirty || cameraMoved || !preview.handle || camera.width != width || camera.height != height || camera.zoom != scale)
	{
		camera.width = width;
		camera.height = height;
		camera.zoom = scale;
		if (!modelGPU)
			modelGPU = std::make_unique<VaultModelGPU>();
		Graphics::Handle rendered = 0;
		const Picture picture = mesh->Render(height, yaw, pitch, modelGPU.get(), &rendered, &camera);
		Graphics::Handle texture = rendered;
		if (!texture)
			texture = Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data());
		if (preview.handle && !gpuPreview)
			retired.push_back(preview.handle);
		gpuPreview = rendered != 0;
		preview = {texture, width, height};
	}
}

bool WindowVault::PreviewInput(ImVec2 box)
{
	bool cameraMoved = false;
	ImGui::InvisibleButton("##preview", box);
	const ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsItemHovered())
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		scale = std::clamp(scale + io.MouseWheel * .15f, .25f, 8.f);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			scale = 1;
			yaw = ViewportCamera::defaultYaw;
			pitch = ViewportCamera::defaultPitch;
			cameraMoved = true;
		}
	}
	if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
	{
		yaw -= io.MouseDelta.x * .015f;
		pitch = std::clamp(pitch + io.MouseDelta.y * .015f, -1.57f, 1.57f);
		cameraMoved = true;
	}
	return cameraMoved;
}

void WindowVault::ModelPreview(float height, bool resizable)
{
	ViewportTools();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	if (resizable)
		height = ResizePreview(height);
	const ImVec2 box(std::max(10.f, ImGui::GetContentRegionAvail().x), height);
	const bool cameraMoved = PreviewInput(box);

	// Process scrubbing before rendering so the pose and playhead agree in this frame.
	mesh->Advance(ImGui::GetTime());
	PlaybackPanel();
	RenderPreview(box, cameraMoved);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(at, at + box, true);
	draw->AddRectFilled(at, at + box, ImGui::GetColorU32(ImGuiCol_FrameBg));
	DrawViewportBackground(*draw, at, box, camera, viewport);
	if (gpuPreview)
		draw->AddImage(Graphics::UiTexture(preview.handle), at, at + box, {0, 1}, {1, 0});
	else
		draw->AddImage(Graphics::UiTexture(preview.handle), at, at + box);
	draw->PopClipRect();
}

void WindowVault::PlaybackPanel()
{
	Playback& player = *mesh;
	const std::vector<Animation::Clip>& clips = player.source->model.rig.clips;
	if (clips.empty())
		return;
	const std::string title = std::format("Animation  {}###VaultPlayback", clips.size());
	if (!ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		return;
	if (clips.size() > 1)
	{
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##clip", player.clipName.c_str()))
		{
			const bool child = selected.size() == 1 && clipEntries.files.contains(*selected.begin());
			for (const Animation::Clip& clip : clips)
			{
				const std::string key = player.file + "|clip|" + clip.name;
				if (child && !std::ranges::contains(visible, key))
					continue;
				if (!ImGui::Selectable(clip.name.c_str(), player.clipName == clip.name))
					continue;
				player.ChooseClip(clip.name);
				if (child)
				{
					anchor = key;
					selected = {key};
					previewKey = key + ":" + DisplayAsset(key).version;
					revealSelection = true;
				}
			}
			ImGui::EndCombo();
		}
	}
	if (!player.Current())
		return;
	PlaybackTimeline();

	std::string choice;
	std::string name =
		player.meshFile.empty() || player.target->model.parts.empty() ? std::string("Skeleton only") : Utf8(Native(player.meshFile).filename());
	if (player.matches.contains(player.meshFile))
		name += " (" + player.matches.at(player.meshFile) + ")";
	ImGui::TextDisabled("Preview mesh");
	if (AssetPicker("Preview mesh", name, true, choice))
	{
		if (player.ChooseMesh(choice, true))
		{
			if (mode == ExtractMode::Objects)
				mode = ExtractMode::Complete;
			ClearPosters();
		}
	}
	ImGui::SetItemTooltip("Choose or drop a skinned model. Saved for this skeleton.");
}

void WindowVault::MaterialsPanel()
{
	Playback& player = *mesh;
	if (player.meshFile.empty() || player.target->model.parts.empty())
		return;
	std::set<int> slots;
	for (const Animation::Part& part : player.target->model.parts)
		slots.insert(part.sourceMaterial);
	const std::string title = std::format("Materials  {}###VaultMaterials", slots.size());
	if (!ImGui::CollapsingHeader(title.c_str()))
		return;
	if (ImGui::Checkbox("Textures", &player.target->showTextures))
		player.dirty = true;
	for (int slot : slots)
	{
		const std::map<int, Animation::Surface>& materials = player.target->model.materials;
		std::string label = materials.contains(slot) ? materials.at(slot).name : "";
		if (label.empty())
			label = "Default";
		ImGui::PushID(slot);
		bool open = slots.size() == 1 || ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
		if (open)
		{
			if (slots.size() == 1)
				ImGui::TextDisabled("%s", label.c_str());
			constexpr struct Map
			{
				const char* key;
				const char* label;
			} maps[] = {{"albedo", "Albedo"}, {"normalMap", "Normal"}, {"metallicRoughness", "Metallic / roughness"},
				{"occlusionMap", "Occlusion"}, {"emissionMap", "Emission"}};
			const ImGuiStyle& style = ImGui::GetStyle();
			float column =
				ImGui::GetFrameHeight() + ImGui::CalcTextSize("Metallic / roughness").x + style.ItemInnerSpacing.x + style.ItemSpacing.x;
			for (const Map& map : maps)
			{
				ModelMap& input = player.target->textures[slot][map.key];
				const std::string caption =
					input.path.empty() ? (input.picture ? "Embedded" : "Choose texture...") : Utf8(Native(input.path).filename());
				const float pickerX = ImGui::GetCursorPosX() + column;
				bool enabled = input.picture && input.enabled;
				ImGui::BeginDisabled(!input.picture || !player.target->showTextures);
				if (ImGui::Checkbox(map.label, &enabled))
				{
					input.enabled = enabled;
					player.dirty = true;
				}
				ImGui::EndDisabled();
				if (ImGui::GetContentRegionAvail().x > column + 110)
					ImGui::SameLine(pickerX);
				std::string choice;
				if (AssetPicker(map.key, caption, false, choice) && player.SetMap(slot, map.key, choice))
					ClearPosters();
				const ModelMap& current = player.target->textures[slot][map.key];
				const std::string& path = current.path.empty() ? current.requested : current.path;
				ImGui::SetItemTooltip("%s", path.empty() ? "Choose or drop a texture" : path.c_str());
				if (!current.error.empty())
					ImGui::TextWrapped("%s", current.error.c_str());
			}
			if (slots.size() > 1)
				ImGui::TreePop();
		}
		ImGui::PopID();
	}
}

void WindowVault::ObjectsPanel()
{
	Playback& player = *mesh;
	const Animation::Model& model = player.target->model;
	if (model.parts.size() < 2 || player.meshFile.empty() || model.parts.size() != model.rig.skins.size())
		return;

	// A single object can have several primitives split by material. Toggle the whole node.
	struct Group
	{
		std::vector<size_t> parts;
		std::vector<int> children;
	};
	std::map<int, Group> nodes;
	for (size_t i = 0; i < model.parts.size(); ++i)
	{
		int node = model.rig.skins[i].node;
		nodes[node].parts.push_back(i);
	}
	const size_t count = nodes.size();
	if (count < 2)
		return;
	const std::string title = std::format("Objects  {}###VaultObjects", count);
	if (!ImGui::CollapsingHeader(title.c_str()))
		return;
	if (ImGui::SmallButton("Show all"))
	{
		std::ranges::fill(player.visible, uint8_t(1));
		player.Reframe();
	}
	if (player.target != player.source)
		ImGui::TextDisabled("Preview mesh only");
	for (int i = int(model.rig.bones.size()) - 1; i >= 0; --i)
	{
		const std::map<int, Group>::iterator found = nodes.find(i);
		if (found == nodes.end())
			continue;
		Group& parent = nodes[model.rig.bones[i].parent];
		parent.children.push_back(i);
		parent.parts.append_range(found->second.parts);
	}
	auto draw = [&](auto& self, int node) -> void
	{
		const Group& group = nodes.at(node);
		const std::string& name = model.rig.bones.at(node).name;
		ImGui::PushID(node);
		bool show = std::ranges::all_of(group.parts, [&](size_t part)
		{
			return player.visible.at(part) != 0;
		});
		bool partial = !show &&
			std::ranges::any_of(group.parts, [&](size_t part)
		{
			return player.visible.at(part) != 0;
		});
		if (partial)
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
		if (ImGui::Checkbox("##visible", &show))
		{
			for (size_t i : group.parts)
				player.visible[i] = show;
			if (player.VisibleParts().empty())
			{
				for (size_t i : group.parts)
					player.visible[i] = 1;
			}
			player.Reframe();
		}
		if (partial)
			ImGui::PopItemFlag();
		ImGui::SameLine();
		if (ImGui::SmallButton("Solo"))
		{
			std::ranges::fill(player.visible, uint8_t(0));
			for (size_t i : group.parts)
				player.visible[i] = 1;
			player.Reframe();
		}
		ImGui::SameLine();
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (group.children.empty())
			flags |= ImGuiTreeNodeFlags_Leaf;
		if (ImGui::TreeNodeEx("##node", flags, "%s", name.c_str()))
		{
			for (std::vector<int>::const_reverse_iterator it = group.children.rbegin(); it != group.children.rend(); ++it)
				self(self, *it);
			ImGui::TreePop();
		}
		ImGui::PopID();
	};
	const std::vector<int>& roots = nodes[-1].children;
	for (std::vector<int>::const_reverse_iterator it = roots.rbegin(); it != roots.rend(); ++it)
		draw(draw, *it);
}

void WindowVault::ImportPanel(const Asset& item)
{
	if (!library || selected.size() != 1 || !ModelFile(mesh->file) || !CanImport(item))
		return;
	const Animation::Model& model = mesh->source->model;
	const bool objects = mesh->target == mesh->source && !mesh->meshFile.empty() &&
		std::ranges::any_of(model.rig.skins, [&](const Animation::Skin& part)
	{
		return part.node != model.rig.skins.front().node;
	});
	const bool animated = !model.rig.clips.empty();
	if (!objects && !animated && !item.skinned && model.parts.empty())
		return;
	constexpr struct Option
	{
		ExtractMode mode;
		const char* label;
	} options[] = {{ExtractMode::Complete, "Complete asset"}, {ExtractMode::Model, "Model only"}, {ExtractMode::Clip, "Selected clip"},
		{ExtractMode::AllClips, "All clips"}, {ExtractMode::Skeleton, "Skeleton only"}, {ExtractMode::Objects, "Visible objects"}};
	ImGui::TextDisabled("Import");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-1);
	if (ImGui::BeginCombo("##importMode", options[int(mode)].label))
	{
		for (const Option& option : options)
		{
			if ((option.mode == ExtractMode::Complete || option.mode == ExtractMode::Model) && model.parts.empty())
				continue;
			if (option.mode == ExtractMode::Complete && Extension(mesh->file) == ".obj")
				continue;
			if (option.mode == ExtractMode::Skeleton && !animated && !item.skinned)
				continue;
			if (option.mode == ExtractMode::Objects && !objects)
				continue;
			if ((option.mode == ExtractMode::Clip || option.mode == ExtractMode::AllClips) && !animated)
				continue;
			if (ImGui::Selectable(option.label, mode == option.mode))
				mode = option.mode;
		}
		ImGui::EndCombo();
	}
	if (mode == ExtractMode::Objects)
		ImGui::TextDisabled("%zu of %zu parts", mesh->VisibleParts().size(), model.parts.size());
}

void WindowVault::ModelPanel(const Asset& item)
{
	try
	{
		if (!mesh->warning.empty())
			ImGui::TextWrapped("%s", mesh->warning.c_str());
		MaterialsPanel();
		ObjectsPanel();
		ImportPanel(item);
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}
