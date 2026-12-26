#include "WindowInspector.h"
#include "InspectorComponents.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "ProjectFolder.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "LibraryThumbnails.h"
#include "ResourceShader.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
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
					std::erase_if(list, [](const Json& c) { return c.at("Type") != TRANSFORM && c.at("Type") != MESH_RENDERER; });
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
			auto collect = [&](auto&& self, GameObject* node) -> void {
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

void WindowInspector::DrawAssets()
{
	using Kind = WindowLibrary::FileType;
	using namespace Inspector;
	auto* pool = ResourceProperties::Instance();
	auto* fs = FileSystemProperties::Instance();
	auto missing = [&] {
		ImGui::TextDisabled("Selection is no longer available.");
		frozen = false;
		preview.reset();
	};
	auto draw3d = [&](Resource& asset) {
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
	if (assets.size() > 1 || !asset || (kind != Kind::Model && kind != Kind::Prefab && kind != Kind::Material && kind != Kind::Mesh))
		preview.reset();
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
			const char* button = kind == Kind::Prefab	? "Open Prefab"
								 : kind == Kind::Scene	? "Open Scene"
								 : kind == Kind::Folder ? "Open Folder"
														: "Open Editor";
			if (ImGui::Button(button)) library->OpenEntry(entry);
		}
		if (showDebug && asset) ImGui::TextWrapped("UUID: %s", asset->GetUUID().c_str());
		if (kind != Kind::Folder)
		{
			std::error_code ec;
			auto size = std::filesystem::file_size(disk, ec);
			if (!ec) ImGui::TextDisabled("%s   %llu bytes", entry.item->extension.c_str(), static_cast<unsigned long long>(size));
		}
		if (asset && (kind == Kind::Model || kind == Kind::Prefab || kind == Kind::Material || kind == Kind::Mesh))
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
			uintmax_t bytes = 0;
			size_t files = 0, folders = 0;
			std::error_code ec;
			for (auto& file : std::filesystem::directory_iterator(Projects::FromUtf8(e.Path()), ec))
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
			summary = e.Path() + "  /  " + std::to_string(folders) + " folders, " + std::to_string(files) +
					  " files, " + std::to_string(bytes) + " bytes";
			ImGui::TextWrapped("%s", summary.c_str());
		}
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
			auto image = library->thumbnails.Get(*textures.front(), 256);
			if (image.handle)
			{
				auto scale = (std::min)(ImGui::GetContentRegionAvail().x / image.width, 300.f / image.height);
				ImGui::Image(Graphics::UiTexture(image.handle), {image.width * scale, image.height * scale},
							 {0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f});
				ImGui::Text("%d x %d", image.sourceWidth ? image.sourceWidth : image.width,
							image.sourceHeight ? image.sourceHeight : image.height);
			}
		}
		bool linear = textures[0]->linear;
		ImGui::BeginDisabled(ScriptUI::Scene().Playing() ||
							 std::ranges::any_of(entries, [](auto& e) { return !e.folder.CanUserWrite(); }));
		Row row("Linear data", column);
		if (Toggle("##Linear", linear, std::ranges::any_of(textures, [&](auto* t) { return t->linear != linear; })))
		{
			for (auto* t : textures)
				t->SetLinear(linear);
			if (ProjectHistory::current) ProjectHistory::current->Imported();
		}
		ImGui::SetItemTooltip("Use linear data for normal maps and masks. Leave off for sRGB color.");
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
		size_t index = 0;
		for (auto* m : static_cast<ResourceModel*>(asset)->meshes)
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
		if (filePreview.hierarchy.empty())
		{
			auto rows = kind == Kind::Scene ? Json::parse(GameFiles::Read(disk)).at("GameObjects").get<Json>()
											: Prefabs::Resolve(entry.item->resUuid);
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
	else if (kind == Kind::Shader || kind == Kind::Script || kind == Kind::Markdown || kind == Kind::PlainText || kind == Kind::Json)
	{
		std::string_view source;
		bool fromBuffer = false;
		if (kind == Kind::Script)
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
		if (auto* shader = dynamic_cast<ResourceShader*>(asset))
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
