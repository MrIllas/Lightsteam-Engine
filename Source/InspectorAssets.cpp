#include "AudioEditor.h"
#include "WindowInspector.h"
#include "InspectorComponents.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "ModuleEditor.h"
#include "ProjectFolder.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "LibraryThumbnails.h"
#include "Radiance.h"
#include "ResourceShader.h"
#include "ShaderManager.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "CameraAsset.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "MeshImporter.h"
#include "GameObject.h"
#include "Prefabs.h"
#include "AssetPreview.h"
#include "RenderTarget.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <fstream>

namespace Inspector
{
	class Preview
	{
		RenderTarget target;
		AssetPreview::Orbit orbit;

	public:
		AssetPreview asset;
		std::string id;

		explicit Preview(Resource& source) : asset(source), id(source.GetUUID())
		{
		}

		void Draw()
		{
			if (asset.Empty())
			{
				ImGui::TextDisabled("No visible mesh");
				return;
			}
			float width = ImGui::GetContentRegionAvail().x;
			if (width < 20 || !Graphics::Recording()) return;
			const float height = (std::min)({width * .72f, 300.f, (std::max)(110.f, ImGui::GetWindowHeight() * .6f)});
			float2 size{float(int(width)), float(int(height))};
			target.Resize(int(size.x), int(size.y));
			ImGui::InvisibleButton("##Orbit", {size.x, size.y});
			ImGui::GetWindowDrawList()->AddImage(Graphics::UiTexture(target.GetTexture()), ImGui::GetItemRectMin(),
												ImGui::GetItemRectMax(), {0, 1}, {1, 0});
			if (ImGui::IsItemHovered() || ImGui::IsItemActive())
			{
				ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
				auto& io = ImGui::GetIO();
				if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
				{
					orbit.yaw -= io.MouseDelta.x * .012f;
					orbit.pitch = std::clamp(orbit.pitch + io.MouseDelta.y * .012f, -1.54f, 1.54f);
				}
				orbit.zoom = std::clamp(orbit.zoom * std::pow(1.13f, io.MouseWheel), .25f, 8.f);
				ImGui::SetTooltip("Drag to rotate. Scroll to zoom.");
			}
			if (ImGui::SmallButton("Reset view"))
			{
				orbit = {};
			}
			ImGui::SameLine();
			ImGui::TextWrapped("%zu vertices, %zu triangles", asset.Vertices(), asset.Faces());
			asset.Render(target.GetTexture(), size, orbit);
		}
	};
} // namespace Inspector

namespace
{
	using namespace Inspector;

	void DrawHierarchyPreview(Panel::FilePreview& filePreview, const std::filesystem::path& disk, bool scene, const std::string& id)
	{
		if (filePreview.hierarchy.empty())
		{
			Json rows;
			if (scene)
				rows = Json::parse(GameFiles::Read(disk)).at("GameObjects");
			else
				rows = Prefabs::Resolve(id);
			std::map<std::string, int> depth;
			for (auto& node : rows)
			{
				int level = node.contains("Parent_UUID") ? depth[node.at("Parent_UUID")] + 1 : 0;
				depth[node.at("UUID")] = level;
				filePreview.hierarchy.emplace_back(level, node.value("Name", ""));
			}
		}
		ImGui::Text("%zu objects", filePreview.hierarchy.size());
		ImGuiListClipper clipper;
		clipper.Begin(int(filePreview.hierarchy.size()));
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				const auto& [level, name] = filePreview.hierarchy[i];
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::min)(level, 10) * 12.f);
				ImGui::BulletText("%s", name.c_str());
			}
	}

	void DrawDocumentPreview(Panel::FilePreview& filePreview, const std::filesystem::path& disk, bool script, ResourceShader* shader)
	{
		const auto& path = filePreview.path;
		std::string_view source;
		bool fromBuffer = false;
		if (script)
		{
			auto& project = Authoring::GetProject();
			for (auto& [name, type] : project.Types().items())
			{
				if (type.at("path") != path) continue;
				ImGui::SeparatorText(name.c_str());
				for (auto& [key, shape] : type.at("fields").items())
					if (!shape.at("hidden").get<bool>()) ImGui::BulletText("%s  %s", key.c_str(), shape.value("type", "").c_str());
			}
			auto status = project.Status();
			if (!status.value("current", false)) ImGui::TextDisabled("Analysis is not current.");
			for (auto& d : status["diagnostics"])
				if (d.value("path", "") == path) ImGui::TextWrapped("%s", d.value("message", "").c_str());
			if (project.Buffers().contains(path))
			{
				source = project.Buffers().at(path).text;
				fromBuffer = true;
			}
		}
		if (shader)
		{
			if (!shader->Problem().empty()) ImGui::TextWrapped("%s", shader->Problem().c_str());
			if (auto* compiled = shader->GetShader())
				for (auto& prop : compiled->Properties())
					ImGui::BulletText("%s", prop.label.c_str());
		}
		const size_t limit = 16384;
		if (!fromBuffer && filePreview.text.empty())
		{
			std::ifstream stream(disk, std::ios::binary);
			filePreview.text.resize(limit + 1);
			stream.read(filePreview.text.data(), filePreview.text.size());
			filePreview.text.resize(stream.gcount());
		}
		if (!fromBuffer) source = filePreview.text;
		ImGui::SeparatorText("Preview");
		ImGui::PushTextWrapPos(0);
		ImGui::TextUnformatted(source.data(), source.data() + (std::min)(limit, source.size()));
		ImGui::PopTextWrapPos();
		if (source.size() > limit) ImGui::TextDisabled("Open the editor for the full file.");
	}
}

static void PostProcessingFields(CameraAsset& asset, Inspector::Objects& controls)
{
	if (!asset.problem.empty()) ImGui::TextWrapped("%s", asset.problem.c_str());
	auto data = asset.Settings();
	bool changed = false;
	ImGui::SeparatorText("Post-Processing Profile");
	for (auto scope : {Inspector::FieldScope::Shared, Inspector::FieldScope::Pipeline})
	{
		bool group = true;
		for (auto& [key, field] : data.items())
		{
			if (key == "version" || key == "effects" || Inspector::GraphicsField(CAMERA, key) != scope) continue;
			if (group && scope == Inspector::FieldScope::Pipeline)
			{
				ImGui::SeparatorText(GraphicsPipelineName(ProjectGraphicsPipeline()));
				group = false;
			}
			ImGui::PushID(key.c_str());
			{
				Inspector::Row row(Inspector::Label(key), controls.column, false, field.is_number());
				changed |= controls.Control(key, nullptr, {&field}, row.drag);
			}
			ImGui::PopID();
		}
	}
	ImGui::SeparatorText("Full-screen effects");
	ImGui::TextWrapped("Effects run in order on linear color before grading. Each reads the original camera depth.");
	auto& effects = data.at("effects");
	int remove = -1, move = -1;
	for (int i = 0; i < int(effects.size()); ++i)
	{
		ImGui::PushID(i);
		if (ImGui::SmallButton("Remove")) remove = i;
		if (i > 0)
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Up")) move = i;
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		if (controls.Control("postMaterial", nullptr, {&effects[i]}, 0))
		{
			if (effects[i] == "") remove = i;
			changed = true;
		}
		ImGui::PopID();
	}
	if (remove >= 0)
	{
		effects.erase(effects.begin() + remove);
		changed = true;
	}
	else if (move > 0)
	{
		std::swap(effects[move - 1], effects[move]);
		changed = true;
	}
	if (effects.size() < 8)
	{
		Inspector::Row row("Add effect", controls.column);
		Inspector::Json id = "";
		if (controls.Control("postMaterial", nullptr, {&id}, 0) && id != "")
		{
			effects.push_back(id);
			changed = true;
		}
	}
	if (changed) asset.Store(data);
}

static void CameraAssetFields(CameraAsset& asset)
{
	if (!asset.problem.empty()) ImGui::TextWrapped("%s", asset.problem.c_str());
	auto data = asset.Settings();
	bool changed = false;
	if (asset.GetType() == RESOURCE_TYPE::RENDER_TEXTURE) ImGui::TextDisabled("Color Format   RGBA8");
	for (auto& [key, field] : data.items())
	{
		auto label = Inspector::Label(key);
		if (key == "primaryProbe")
		{
			ImGui::SeparatorText("Local reflections");
			ImGui::TextWrapped("Set each center, then capture the scene or choose a panorama. Extents are half sizes. The primary box fades into the secondary box, then the sky.");
		}
		if (key.ends_with("Probe"))
			EditorProperties::Instance()->reflectionCapture.Draw(asset, key == "primaryProbe" ? 0 : 1);
		if (key == "generator")
		{
			auto* pool = ResourceProperties::Instance();
			auto* current = pool->Find<ResourceShader>(field.get_ref<const std::string&>().c_str());
			std::string preview = current ? current->GetName() : (field == "" ? "Camera or UI" : "Missing generator");
			if (ImGui::BeginCombo("Generator", preview.c_str()))
			{
				if (ImGui::Selectable("Camera or UI", field == "")) field = "";
				for (auto* item : pool->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
				{
					if (!ShaderManager::IsGenerator(*item)) continue;
					if (ImGui::Selectable((item->GetName() + "##" + item->GetUUID()).c_str(), current == item))
						field = item->GetUUID();
				}
				ImGui::EndCombo();
			}
			if (ImGui::BeginDragDropTarget())
			{
				if (auto* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
				{
					auto* item = pool->Find<ResourceShader>(static_cast<const char*>(payload->Data));
					if (item && ShaderManager::IsGenerator(*item)) field = item->GetUUID();
				}
				ImGui::EndDragDropTarget();
			}
			if (field != asset.Settings().at(key)) changed = true;
			if (field != "") ImGui::TextWrapped("A generator owns this texture. Cameras and UI canvases cannot write into it.");
		}
		else if (key == "parameter")
		{
			if (data.at("generator") == "") continue;
			float parameter = field;
			changed |= ImGui::DragFloat("Parameter", &parameter, .01f);
			field = parameter;
		}
		else if (field.is_string())
		{
			if (!key.ends_with("Probe") && (data.at("type") == 0) != (key == "panorama")) continue;
			auto* pool = ResourceProperties::Instance();
			auto* current = pool->Find<ResourceTexture>(field.get_ref<const std::string&>().c_str());
			std::string preview = field == "" ? "None" : "Missing";
			if (current) preview = current->GetName();
			if (ImGui::BeginCombo(label.c_str(), preview.c_str()))
			{
				if (ImGui::Selectable("None")) field = "";
				for (auto* item : pool->GetResourcePool<ResourceTexture>(RESOURCE_TYPE::TEXTURE))
					if (ImGui::Selectable((item->GetName() + "##" + item->GetUUID()).c_str(), current == item)) field = item->GetUUID();
				ImGui::EndCombo();
			}
			if (ImGui::BeginDragDropTarget())
			{
				if (auto* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
					if (auto* item = pool->Find<ResourceTexture>(static_cast<const char*>(payload->Data))) field = item->GetUUID();
				ImGui::EndDragDropTarget();
			}
			if (field != asset.Settings().at(key)) changed = true;
		}
		else if (key == "tint")
		{
			float v[3] = {field[0], field[1], field[2]};
			if (ImGui::ColorEdit3("Tint", v))
			{
				field = {v[0], v[1], v[2]};
				changed = true;
			}
		}
		else if (key.ends_with("Extents") || key.ends_with("Center"))
		{
			float v[3] = {field[0], field[1], field[2]};
			const float low = key.ends_with("Extents") ? .001f : -FLT_MAX;
			if (ImGui::DragFloat3(label.c_str(), v, .05f, low, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp))
			{
				field = {v[0], v[1], v[2]};
				changed = true;
			}
		}
		else if (key == "rotation" || key == "exposure" || key.ends_with("Intensity") || key.ends_with("Fade"))
		{
			float v = field;
			changed |= ImGui::DragFloat(label.c_str(), &v, key == "rotation" ? .2f : .01f, key == "rotation" ? -360.f : 0.f, 360.f);
			field = v;
		}
		else if (field.is_boolean())
		{
			bool v = field;
			changed |= ImGui::Checkbox(label.c_str(), &v);
			field = v;
		}
		else
		{
			if (key == "interval" && data.at("updateMode") != 1) continue;
			int v = field;
			if (key == "type") changed |= ImGui::Combo("Type", &v, "Panoramic\0Six Sided\0");
			else if (key == "filter") changed |= ImGui::Combo("Filter", &v, "Point\0Bilinear\0");
			else if (key == "wrap") changed |= ImGui::Combo("Wrap", &v, "Clamp\0Repeat\0");
			else if (key == "updateMode") changed |= ImGui::Combo("Update Mode", &v, "Every Frame\0Every N Frames\0Manual\0");
			else changed |= ImGui::InputInt(label.c_str(), &v, 1, 16, ImGuiInputTextFlags_EnterReturnsTrue);
			field = v;
		}
	}
	if (changed) asset.Store(data);
}

void WindowInspector::DrawAssets()
{
	using Kind = WindowLibrary::FileType;
	using namespace Inspector;
	auto* pool = ResourceProperties::Instance();
	auto* fs = FileSystemProperties::Instance();
	auto missing = [&]
	{
		ImGui::TextDisabled("Selection is no longer available.");
		frozen = false;
		preview.reset();
	};
	auto draw3d = [&](Resource& asset)
	{
		if (!preview || preview->id != asset.GetUUID() || preview->asset.Revision() != Resource::Changes())
		{
			preview.reset();
			preview = std::make_shared<Preview>(asset);
		}
		preview->Draw();
	};
	if (!mesh.empty())
	{
		if (auto* selected = pool->Find<ResourceMesh>(mesh.c_str()))
			draw3d(*selected);
		else
			missing();
		return;
	}
	if (assets.empty()) return;
	std::vector<WindowLibrary::Entry> entries;
	std::vector<Resource*> resources;
	for (size_t i = 0; i < assets.size(); ++i)
	{
		auto& path = assets[i];
		if (frozen && i < pinnedAssets.size() && !pinnedAssets[i].empty())
		{
			auto* current = pool->Find<Resource>(pinnedAssets[i].c_str());
			if (!current)
			{
				missing();
				return;
			}
			path = current->GetAssetsFile();
		}
		if (!fs->CanUserRead(path))
		{
			missing();
			return;
		}
		auto* parent = LibraryFiles::FindFolder(path.substr(0, path.find_last_of('/')));
		auto* file = parent ? parent->GetFile(path) : nullptr;
		if (!file)
		{
			missing();
			return;
		}
		auto kind = WindowLibrary::GetFileType(*file);
		entries.push_back({kind, *parent, file});
		resources.push_back(library->FindResource(*file));
	}
	auto& entry = entries.front();
	auto kind = entry.type;
	auto* asset = resources.front();
	auto& path = assets.front();
	auto disk = Projects::FromUtf8(path);
	auto& filePreview = panel->file;
	if (entries.size() == 1)
	{
		std::error_code ec;
		auto stamp = std::filesystem::last_write_time(disk, ec);
		if (filePreview.path != path || stamp != filePreview.modified || filePreview.revision != Resource::Changes())
		{
			filePreview = {path, {}, stamp, Resource::Changes()};
			if (kind == Kind::Prefab || kind == Kind::Model) preview.reset();
		}
	}
	const bool hasPreview = assets.size() == 1 && asset &&
		(kind == Kind::Model || kind == Kind::Prefab || kind == Kind::Material || kind == Kind::Mesh);
	if (!hasPreview) preview.reset();
	if (std::ranges::any_of(entries, [&](auto& e) { return e.type != kind; }))
	{
		ImGui::TextDisabled("Mixed selection");
		for (auto& name : assets)
			ImGui::TextWrapped("%s", name.c_str());
		return;
	}
	if (assets.size() == 1)
	{
		if (entry.options.canOpen && !entry.folder.ReadOnly() && !ScriptUI::Scene().Playing())
		{
			const char* button = "Open Editor";
			if (kind == Kind::Prefab) button = "Open Prefab";
			else if (kind == Kind::Scene) button = "Open Scene";
			if (ImGui::Button(button)) library->OpenEntry(entry);
		}
		if (showDebug && asset) ImGui::TextWrapped("UUID: %s", asset->GetUUID().c_str());
		if (library->showLicense) library->showLicense(path, entry.item->resUuid);
		if (FontPreview::Supports(path)) library->thumbnails.fonts.Details(disk);
		if (hasPreview)
		{
			try
			{
				draw3d(*asset);
			}
			catch (const std::exception& e)
			{
				ImGui::TextWrapped("Preview unavailable. %s", e.what());
			}
		}
	}
	if (assets.size() == 1 && asset && (asset->GetType() == RESOURCE_TYPE::UI_STYLE || asset->GetType() == RESOURCE_TYPE::UI_THEME))
	{
		EditorProperties::Instance()->codeEditor->InspectStyle(path, fs->CanUserWrite(path));
	}
	else if (assets.size() == 1 && asset && (kind == Kind::AudioClip || kind == Kind::Playlist))
	{
		try
		{
			AudioEditor::Asset(AudioEditor::Engine(), *asset, entry.folder.CanUserWrite() && !ScriptUI::Scene().Playing());
		}
		catch (const std::exception& e)
		{
			ImGui::TextWrapped("Audio unavailable. %s", e.what());
		}
	}
	else if (kind == Kind::Lighting && asset && assets.size() == 1)
	{
		auto* root = SceneProperties::Instance()->root;
		ImGui::BeginDisabled(!root || ScriptUI::Scene().Playing() || ScriptUI::Scene().Locked());
		const bool assigned = root && root->lighting == asset->GetUUID();
		if (ImGui::Button(assigned ? "Open Lighting" : "Use for scene and open Lighting"))
		{
			root->lighting = asset->GetUUID();
			EditorProperties::Instance()->openLighting();
		}
		ImGui::EndDisabled();
	}
	else if (kind == Kind::Skybox || kind == Kind::RenderTexture || kind == Kind::PostProcessingProfile)
	{
		if (assets.size() != 1 || !dynamic_cast<CameraAsset*>(asset)) return;
		ImGui::BeginDisabled(entry.folder.ReadOnly() || ScriptUI::Scene().Playing());
		try
		{
			if (kind == Kind::PostProcessingProfile)
			{
				const std::vector<GameObject*> none;
				Inspector::Objects controls{*panel, ScriptUI::Scene(), column, none};
				PostProcessingFields(*static_cast<CameraAsset*>(asset), controls);
			}
			else CameraAssetFields(*static_cast<CameraAsset*>(asset));
		}
		catch (const std::exception& e)
		{
			ImGui::TextWrapped("%s", e.what());
		}
		ImGui::EndDisabled();
	}
	else if (kind == Kind::Texture)
	{
		std::vector<ResourceTexture*> textures;
		for (auto* res : resources)
		{
			auto* t = dynamic_cast<ResourceTexture*>(res);
			if (!t)
			{
				ImGui::TextDisabled("Texture has not been imported.");
				return;
			}
			textures.push_back(t);
		}
		if (textures.size() == 1)
		{
			auto& texture = *textures.front();
			auto image = library->thumbnails.Get(*textures.front(), 256);
			if (image.handle)
			{
				auto scale = (std::min)(ImGui::GetContentRegionAvail().x / image.width, 300.f / image.height);
				ImGui::Image(Graphics::UiTexture(image.handle), {image.width * scale, image.height * scale},
							 {0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f});
				auto lo = ImGui::GetItemRectMin();
				auto size = ImGui::GetItemRectSize();
				for (auto& [key, sprite] : texture.sprites.items())
				{
					if (!sprite.is_object())
						continue;
					float x = lo.x + size.x * sprite.value("u", 0.f), y = lo.y + size.y * sprite.value("v", 0.f);
					float w = size.x * sprite.value("width", 1.f), h = size.y * sprite.value("height", 1.f);
					ImGui::GetWindowDrawList()->AddRect({x, y}, {x + w, y + h}, IM_COL32(92, 207, 255, 255));
					ImGui::GetWindowDrawList()->AddCircleFilled(
						{x + w * sprite.value("pivotX", .5f), y + h * (1 - sprite.value("pivotY", .5f))}, 3, IM_COL32_WHITE);
				}
				ImGui::Text("%d x %d", image.sourceWidth ? image.sourceWidth : image.width,
							image.sourceHeight ? image.sourceHeight : image.height);
			}
			if (ImGui::CollapsingHeader("Sprite editor"))
			{
				ImGui::BeginDisabled(ScriptUI::Scene().Playing() || !entry.folder.CanUserWrite());
				bool changed = false;
				std::string remove;
				if (ImGui::Button("Add region"))
				{
					int number = 1;
					while (texture.sprites.contains("Sprite" + std::to_string(number)))
						++number;
					texture.sprites["Sprite" + std::to_string(number)] = {
						{"u", 0.f}, {"v", 0.f}, {"width", 1.f}, {"height", 1.f}, {"pivotX", .5f}, {"pivotY", .5f}, {"slice", 8.f}};
					changed = true;
				}
				for (auto& [key, sprite] : texture.sprites.items())
				{
					ImGui::PushID(key.c_str());
					if (ImGui::TreeNode(key.c_str()))
					{
						for (auto field : {"u", "v", "width", "height", "pivotX", "pivotY", "slice"})
						{
							if (!sprite.contains(field) || !sprite.at(field).is_number())
								continue;
							float current = sprite.at(field).get<float>();
							float high = std::string_view(field) == "slice" ? 4096.f : 1.f;
							if (ImGui::DragFloat(field, &current, .005f, 0, high, "%.3f", ImGuiSliderFlags_AlwaysClamp))
								sprite[field] = current;
							changed |= ImGui::IsItemDeactivatedAfterEdit();
						}
						if (ImGui::SmallButton("Remove region"))
							remove = key;
						ImGui::TreePop();
					}
					ImGui::PopID();
				}
				if (!remove.empty())
				{
					texture.sprites.erase(remove);
					changed = true;
				}
				if (changed)
				{
					texture.Save();
					Resource::NotifyChanged();
					if (ProjectHistory::current)
						ProjectHistory::current->Imported();
				}
				ImGui::EndDisabled();
			}
		}
		auto update = [&](auto apply)
		{
			for (auto* texture : textures)
			{
				try
				{
					apply(*texture);
					if (ProjectHistory::current) ProjectHistory::current->Imported();
				}
				catch (const std::exception& e)
				{
					LOG(LOG_TYPE::ERRO, "Cannot change sampling for %s: %s", texture->GetAssetsFile().c_str(), e.what());
				}
			}
		};
		if (std::ranges::any_of(textures, [](auto* t) { return Radiance::IsSource(t->GetAssetsFile()); }))
		{
			ImGui::TextWrapped("Radiance HDR panoramas use linear color with prefiltered reflections and diffuse lighting. Select ordinary textures separately to edit sampling.");
			return;
		}
		bool linear = textures[0]->linear;
		ImGui::BeginDisabled(ScriptUI::Scene().Playing() ||
							 std::ranges::any_of(entries, [](auto& e) { return !e.folder.CanUserWrite(); }));
		{
			Row row("Environment", column);
			bool environment = textures.front()->environment;
			if (Toggle("##Environment", environment, std::ranges::any_of(textures, [&](auto* t) { return t->environment != environment; })))
			{
				update([&](ResourceTexture& t) { t.SetEnvironment(environment); });
			}
			ImGui::SetItemTooltip("Bake an sRGB panorama into GGX specular and diffuse lighting mip levels for a Skybox.");
		}
		ImGui::BeginDisabled(std::ranges::any_of(textures, [](auto* t) { return t->environment; }));
		{
			Row row("Normal map", column);
			bool normal = textures.front()->normalMap;
			if (Toggle("##NormalMap", normal, std::ranges::any_of(textures, [&](auto* t) { return t->normalMap != normal; })))
				update([&](ResourceTexture& t) { t.SetMipFilter(normal, t.alphaCutoff); });
			ImGui::SetItemTooltip("Use linear data and normalize normals at each mip level.");
		}
		{
			Row row("Alpha cutoff", column);
			float cutoff = textures.front()->alphaCutoff;
			if (ImGui::InputFloat("##MipCutoff", &cutoff, 0, 0, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue))
				update([&](ResourceTexture& t) { t.SetMipFilter(t.normalMap, cutoff); });
			ImGui::SetItemTooltip("Match the material cutoff to preserve coverage in distant mips. Enter 0 to disable.");
		}
		ImGui::BeginDisabled(std::ranges::any_of(textures, [](auto* t) { return t->normalMap || t->alphaCutoff > 0; }));
		{
			Row row("Linear data", column);
			if (Toggle("##Linear", linear, std::ranges::any_of(textures, [&](auto* t) { return t->linear != linear; })))
			{
				update([&](ResourceTexture& t) { t.SetLinear(linear); });
			}
			ImGui::SetItemTooltip("Use linear data for normal maps and masks. Leave off for sRGB color.");
		}
		ImGui::EndDisabled();
		{
			Row row("Point filter", column);
			bool nearest = textures.front()->nearest;
			if (Toggle("##Nearest", nearest, std::ranges::any_of(textures, [&](auto* t) { return t->nearest != nearest; })))
			{
				update([&](ResourceTexture& t) { t.SetSampling(nearest, t.mipmaps); });
			}
			ImGui::SetItemTooltip("Use nearest sampling to keep pixel art crisp.");
		}
		auto address = [&](const char* label, TextureWrap TextureSampling::*axis)
		{
			Row row(label, column);
			const char* modes[] = {"Repeat", "Clamp", "Mirror"};
			auto mode = textures.front()->sampling.*axis;
			const bool mixed = std::ranges::any_of(textures, [&](auto* t) { return t->sampling.*axis != mode; });
			ImGui::PushID(label);
			if (ImGui::BeginCombo("##Wrap", mixed ? "Mixed" : modes[int(mode)]))
			{
				for (int i = 0; i < IM_ARRAYSIZE(modes); ++i)
				{
					if (ImGui::Selectable(modes[i], !mixed && int(mode) == i))
					{
						update([&](ResourceTexture& t)
						{
							auto settings = t.sampling;
							settings.*axis = TextureWrap(i);
							t.SetSampler(settings);
						});
					}
				}
				ImGui::EndCombo();
			}
			ImGui::PopID();
		};
		address("Wrap U", &TextureSampling::wrapU);
		address("Wrap V", &TextureSampling::wrapV);
		{
			Row row("Anisotropic", column);
			bool enabled = textures.front()->sampling.anisotropic;
			if (Toggle("##Anisotropic", enabled, std::ranges::any_of(textures, [&](auto* t) { return t->sampling.anisotropic != enabled; })))
			{
				update([&](ResourceTexture& t)
				{
					auto settings = t.sampling;
					settings.anisotropic = enabled;
					t.SetSampler(settings);
				});
			}
			ImGui::SetItemTooltip("Improve detail at grazing angles. Uses up to 8x on trilinear textures with mipmaps when supported.");
		}
		{
			Row row("Mipmaps", column);
			bool mipmaps = textures.front()->mipmaps;
			if (Toggle("##Mipmaps", mipmaps, std::ranges::any_of(textures, [&](auto* t) { return t->mipmaps != mipmaps; })))
			{
				update([&](ResourceTexture& t) { t.SetSampling(t.nearest, mipmaps); });
			}
			ImGui::SetItemTooltip("Reduce shimmer in distant textures. Leave off for pixel art and unpadded atlases.");
		}
		ImGui::BeginDisabled(std::ranges::any_of(textures, [](auto* t) { return t->normalMap; }));
		{
			Row row("Compression", column);
			bool compressed = textures.front()->compressed;
			if (Toggle("##Compressed", compressed, std::ranges::any_of(textures, [&](auto* t) { return t->compressed != compressed; })))
			{
				update([&](ResourceTexture& t) { t.SetCompressed(compressed); });
			}
			ImGui::SetItemTooltip("Compress color as BC1 or BC3 with alpha. Keep off for precise palettes, masks and pixel art.");
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		ImGui::EndDisabled();
	}
	else if (kind == Kind::Material)
	{
		std::vector<ResourceMaterial*> materials;
		for (auto* res : resources)
		{
			if (auto* m = dynamic_cast<ResourceMaterial*>(res))
				materials.push_back(m);
			else
			{
				ImGui::TextDisabled("Material has not been imported.");
				return;
			}
		}
		ImGui::TextDisabled("Shared material");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##MaterialFilter", "Filter properties...", &panel->filter);
		panel->materials.Assets(materials, panel->filter, column);
	}
	else if (assets.size() > 1)
		for (auto& name : assets)
			ImGui::TextWrapped("%s", name.c_str());
	else if (kind == Kind::Model && asset)
	{
		auto* model = static_cast<ResourceModel*>(asset);
		if (!model->importedMaterials.empty())
		{
			ImGui::BeginDisabled(ScriptUI::Scene().Playing() || !entry.folder.CanUserWrite());
			if (ImGui::Button("Reimport materials"))
			{
				try
				{
					auto count = MeshImporter::ReimportMaterials(*model);
					if (ProjectHistory::current) ProjectHistory::current->Imported();
					LOG(LOG_TYPE::SUCCESS, "Updated %zu linked material(s) from %s", count, model->GetAssetsFile().c_str());
				}
				catch (const std::exception& e)
				{
					LOG(LOG_TYPE::ERRO, "Cannot reimport materials: %s", e.what());
				}
			}
			ImGui::SetItemTooltip("Refresh linked colors, factors and render state. Keep assigned maps, shaders and edited values.");
			ImGui::EndDisabled();
		}
		size_t index = 0;
		for (auto* m : model->meshes)
		{
			++index;
			if (m->GetName().empty())
				ImGui::BulletText("Mesh %zu", index);
			else
				ImGui::BulletText("%s", m->GetName().c_str());
			if (showDebug) ImGui::TextDisabled("%s", m->GetUUID().c_str());
		}
	}
	else if (kind == Kind::Scene || kind == Kind::Prefab)
	{
		DrawHierarchyPreview(filePreview, disk, kind == Kind::Scene, entry.item->resUuid);
	}
	else if (kind == Kind::Shader || kind == Kind::Script || kind == Kind::Markdown || kind == Kind::PlainText || kind == Kind::Json)
	{
		DrawDocumentPreview(filePreview, disk, kind == Kind::Script, dynamic_cast<ResourceShader*>(asset));
	}
}
