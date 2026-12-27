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
#include "ComponentMeshRenderer.h"
#include "SceneFormat.h"
#include "Prefabs.h"
#include "Primitives.h"
#include "Renderer.h"
#include "RenderTarget.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <numeric>
#include <fstream>

namespace Inspector
{
	// A preview never enters the game scene, camera registry, script host or
	// physics world. Keep its GPU target separate from Scene and Game.
	class Preview
	{
		std::unique_ptr<GameObject> root;
		std::map<ComponentMeshRenderer*, std::pair<std::string, uint64_t>> meshes;
		Camera camera;
		RenderTarget target;
		RenderScene scene;
		float3 center;
		float radius = 1, yaw = .45f, pitch = .3f, zoom = 1;
		size_t vertices = 0, faces = 0;

	public:
		std::string id;
		uint64_t revision = 0;
		explicit Preview(Resource& source) : id(source.GetUUID())
		{
			auto* pool = ResourceProperties::Instance();
			if (source.GetType() == RESOURCE_TYPE::MODEL || source.GetType() == RESOURCE_TYPE::PREFAB)
			{
				auto rows = source.GetType() == RESOURCE_TYPE::PREFAB
								? Prefabs::Resolve(id)
								: Json::parse(GameFiles::Load(source.GetProjectFile())).at("Model").get<Json>();
				for (auto& row : rows)
				{
					auto& list = row.at("Components").get_ref<Json::array_t&>();
					std::erase_if(list, [](const Json& c) { return c.at("Type") != TRANSFORM && c.at("Type") != MESH_RENDERER && c.at("Type") != ANIMATOR; });
				}
				root = SceneFormat::Instantiate(rows, false);
			}
			else
			{
				root = std::make_unique<GameObject>("Preview");
				auto* renderer = static_cast<ComponentMeshRenderer*>(root->CreateComponent(MESH_RENDERER));
				if (source.GetType() == RESOURCE_TYPE::MATERIAL)
				{
					for (auto* model : pool->GetResourcePool<ResourceModel>(RESOURCE_TYPE::MODEL))
						if (model->GetAssetsFile() == std::string(Primitives::folder) + "/uvSphere.fbx" && !model->meshes.empty())
							renderer->AssignMesh(model->meshes.front()->GetUUID());
					renderer->AssignMaterial(id);
				}
				else
				{
					renderer->AssignMesh(id);
					renderer->AssignMaterial(Primitives::DefaultMaterial());
				}
			}
			if (!root) throw std::runtime_error("No preview geometry");
			auto collect = [&](auto&& self, GameObject* node) -> void
			{
				auto* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				if (renderer && renderer->Resource())
				{
					auto* r = renderer->Resource();
					meshes.emplace(renderer, std::pair{r->GetUUID(), r->serial});
					if (r->meshRenderer)
					{
						vertices += r->meshRenderer->mesh.vertices.size();
						faces += r->meshRenderer->mesh.numFaces;
					}
				}
				for (auto* child : node->children)
					self(self, child);
			};
			collect(collect, root.get());
			Renderer::Collect(root.get(), scene);
			if (!scene.items.empty())
			{
				auto bounds = scene.items.front().bounds;
				for (auto& item : scene.items)
					bounds.Enclose(item.bounds);
				center = bounds.CenterPoint();
				radius = (std::max)(.001f, bounds.HalfSize().Length());
			}
			scene.ambient = {.32f, .32f, .34f};
			scene.lights.push_back({{0, 0, 0, 0}, {.4f, -.8f, -.45f, 0}, {.95f, .91f, .86f, 0}, {}});
			scene.lights.push_back({{0, 0, 0, 0}, {-.7f, -.1f, .7f, 0}, {.47f, .54f, .65f, 0}, {}});
			revision = Resource::Changes();
		}
		~Preview()
		{
			// A delete or reimport can retire a cached submesh before the next UI frame.
			for (auto& [renderer, ref] : meshes)
			{
				auto* current = ResourceProperties::Instance()->Find<ResourceMesh>(ref.first.c_str());
				if (!current || current->serial != ref.second) renderer->SetResourceMesh(nullptr);
			}
		}
		void Draw()
		{
			if (scene.items.empty())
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
			ScriptUI::Mark("Preview3D");
			if (ImGui::IsItemHovered() || ImGui::IsItemActive())
			{
				ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
				auto& io = ImGui::GetIO();
				if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
				{
					yaw -= io.MouseDelta.x * .012f;
					pitch = std::clamp(pitch + io.MouseDelta.y * .012f, -1.54f, 1.54f);
				}
				zoom = std::clamp(zoom * std::pow(1.13f, io.MouseWheel), .25f, 8.f);
				ImGui::SetTooltip("Drag to rotate. Scroll to zoom.");
			}
			if (ImGui::SmallButton("Reset view"))
			{
				yaw = .45f;
				pitch = .3f;
				zoom = 1;
			}
			ImGui::SameLine();
			ImGui::TextWrapped("%zu vertices, %zu triangles", vertices, faces);
			camera.SetAspectRatio(size.x / size.y);
			camera.frustum.nearPlaneDistance = radius * .005f;
			camera.frustum.farPlaneDistance = radius * 20;
			auto offset = float3(sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
			camera.Move(center + offset * (radius * 1.95f / zoom));
			camera.LookAt(center);
			std::vector<size_t> visible(scene.items.size());
			std::iota(visible.begin(), visible.end(), 0);
			target.Begin();
			try
			{
				Renderer::Draw(camera, size, scene, visible);
			}
			catch (...)
			{
				target.End();
				throw;
			}
			target.End();
		}
	};
} // namespace Inspector

namespace
{
	using namespace Inspector;

	std::string FolderSummary(const std::string& path)
	{
		uintmax_t bytes = 0;
		size_t files = 0, folders = 0;
		std::error_code ec;
		for (auto& file : std::filesystem::directory_iterator(Projects::FromUtf8(path), ec))
		{
			if (file.is_symlink(ec)) continue;
			if (file.is_directory(ec))
				++folders;
			else if (file.path().extension() != ".meta" && file.is_regular_file(ec))
			{
				auto size = file.file_size(ec);
				if (ec) continue;
				++files;
				bytes += size;
			}
		}
		return path + "  /  " + std::to_string(folders) + " folders, " + std::to_string(files) +
				  " files, " + std::to_string(bytes) + " bytes";
	}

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
		ScriptUI::Mark("PreviewHierarchy");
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

static void RenderingProfileFields(CameraAsset& asset, Inspector::Objects& controls)
{
	if (!asset.problem.empty()) ImGui::TextWrapped("%s", asset.problem.c_str());
	auto data = asset.Settings();
	bool changed = false;
	for (auto& [key, field] : data.items())
	{
		if (key == "version" || key == "effects") continue;
		ImGui::PushID(key.c_str());
		{
			Inspector::Row row(Inspector::Label(key), controls.column, false, field.is_number());
			changed |= controls.Control(key, nullptr, {&field}, row.drag);
		}
		ImGui::PopID();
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
			ImGui::TextWrapped("Choose panoramas captured at each center. Extents are half sizes. The primary box fades into the secondary box, then the sky.");
		}
		if (key.starts_with("primary") && key != "primaryProbe" && data.at("primaryProbe") == "") continue;
		if (key.starts_with("secondary") && key != "secondaryProbe" && data.at("secondaryProbe") == "") continue;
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
		if (!preview || preview->id != asset.GetUUID() || preview->revision != Resource::Changes())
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
		if (auto* folder = LibraryFiles::FindFolder(path))
		{
			entries.push_back({Kind::Folder, *folder});
			resources.push_back(nullptr);
			continue;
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
	if (entries.size() == 1 && kind != Kind::Folder)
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
			else if (kind == Kind::Folder) button = "Open Folder";
			if (ImGui::Button(button)) library->OpenEntry(entry);
		}
		if (showDebug && asset) ImGui::TextWrapped("UUID: %s", asset->GetUUID().c_str());
		if (kind != Kind::Folder)
		{
			std::error_code ec;
			auto size = std::filesystem::file_size(disk, ec);
			if (!ec) ImGui::TextDisabled("%s   %llu bytes", entry.item->extension.c_str(), static_cast<unsigned long long>(size));
			if (library->showLicense) library->showLicense(path, entry.item->resUuid);
			if (!ec && FontPreview::Supports(path)) library->thumbnails.fonts.Details(disk);
		}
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
	if (kind == Kind::Folder)
	{
		if (ImGui::GetTime() >= panel->refreshFolders)
		{
			panel->folderSummaries.clear();
			panel->refreshFolders = ImGui::GetTime() + 2;
		}
		for (auto& e : entries)
		{
			auto& summary = panel->folderSummaries[e.Path()];
			if (!summary.empty())
			{
				ImGui::TextWrapped("%s", summary.c_str());
				continue;
			}
			summary = FolderSummary(e.Path());
			ImGui::TextWrapped("%s", summary.c_str());
		}
	}
	else if (assets.size() == 1 && asset && (asset->GetType() == RESOURCE_TYPE::UI_STYLE || asset->GetType() == RESOURCE_TYPE::UI_THEME))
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
	else if (kind == Kind::Skybox || kind == Kind::RenderTexture || kind == Kind::RenderProfile)
	{
		if (assets.size() != 1 || !dynamic_cast<CameraAsset*>(asset)) return;
		ImGui::BeginDisabled(entry.folder.ReadOnly() || ScriptUI::Scene().Playing());
		try
		{
			if (kind == Kind::RenderProfile)
			{
				const std::vector<GameObject*> none;
				Inspector::Objects controls{*panel, ScriptUI::Scene(), column, none};
				RenderingProfileFields(*static_cast<CameraAsset*>(asset), controls);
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
