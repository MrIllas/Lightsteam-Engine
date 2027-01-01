#include "BakedLightingEditor.h"
#include "NumberField.h"
#include "InspectorReference.h"
#include "BakedLighting.h"
#include "CameraAsset.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ComponentReflectionProbe.h"
#include "SceneLighting.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "LSUUID.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "Renderer.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;

	bool ImportData(Json& data)
	{
		ResourceProperties* pool = ResourceProperties::Instance();
		bool imported = false;
		if (ImGui::BeginCombo("Import prepared data", "Choose or drop a project JSON file"))
		{
			for (Resource* item : pool->GetResourcePool<Resource>(RESOURCE_TYPE::JSON_DOCUMENT))
			{
				if (!ImGui::Selectable(item->GetAssetsFile().c_str()))
					continue;
				data = item->GetAssetsFile();
				imported = true;
			}
			ImGui::EndCombo();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
			{
				Resource* item = pool->Find<Resource>(static_cast<const char*>(payload->Data));
				if (item && item->GetType() == RESOURCE_TYPE::JSON_DOCUMENT)
				{
					data = item->GetAssetsFile();
					imported = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (!imported)
			return false;
		std::string path = data.get<std::string>();
		if (!FileSystemProperties::Instance()->CanUserRead(path))
			throw std::runtime_error("Cannot read the selected lighting data.");
		data = Json::parse(GameFiles::Read(path));
		return true;
	}

	void Preview(Graphics::Handle image, float aspect = 2)
	{
		if (!image || aspect <= 0)
			return;
		float width = (std::min)({ImGui::GetContentRegionAvail().x, 320.f, 320.f * aspect});
		ImGui::Image((ImTextureID)Graphics::UiTexture(image), {width, width / aspect}, {0, 1}, {1, 0});
	}

	bool ChooseAtlas(std::string& id, const char* label = "Lightmap atlas")
	{
		Inspector::FieldOptions options;
		options.filter = [](Resource& resource)
		{
			return resource.GetType() == RESOURCE_TYPE::TEXTURE;
		};
		return Inspector::AssetField(label, id, RESOURCE_TYPE::TEXTURE, false, options);
	}

	void ProbeStatus(const ComponentMeshRenderer& renderer)
	{
		GameObject* root = renderer.owner;
		while (root && root->parent)
			root = root->parent;
		if (!root || !root->lightProbes)
		{
			ImGui::TextDisabled("Using sky or scene ambient light.");
			return;
		}
		float4x4 world;
		AABB box;
		float3 color;
		if (!renderer.Bounds(world, box) || !root->lightProbes->Sample(box.CenterPoint(), color))
			ImGui::TextWrapped("Incomplete coverage at the center. Missing samples fade to sky or scene ambient light.");
		else
			ImGui::Text("Probe RGB at center   %.3f   %.3f   %.3f", color.x, color.y, color.z);
	}
}

void BakedLightingEditor::Probes(GameObject& root)
{
	ImGui::TextWrapped("Moving objects and unmapped surfaces sample the grid per pixel. Missing samples fade to the environment.");
	if (root.lightProbes)
	{
		ImGui::Text("%zu samples", root.lightProbes->Count());
		if (ImGui::Button("Remove light probes"))
			root.lightProbes.reset();
	}
	Json data;
	if (ImportData(data))
		root.lightProbes = std::make_unique<LightProbeGrid>(data);
}

void BakedLightingEditor::Surface(ComponentMeshRenderer& renderer)
{
	if (!ImGui::CollapsingHeader("Baked indirect light"))
		return;
	if (renderer.skinIndex >= 0)
	{
		ImGui::TextWrapped("Skinned renderers use light probes.");
		ProbeStatus(renderer);
		return;
	}
	MeshRenderer* mesh = renderer.Resource() ? renderer.Resource()->meshRenderer : nullptr;
	ComponentTransform* transform = renderer.owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!mesh || !transform)
	{
		ImGui::TextWrapped("Assign a mesh and transform before adding a lightmap.");
		return;
	}
	float4x4 world = transform->GetWorldMatrix();
	std::unique_ptr<BakedSurface>& surface = renderer.lightmap;
	// Avoid serializing a potentially large per-vertex stream on every inspector frame.
	nlohmann::ordered_json data = surface ? surface->Save(false) : Json::object();
	std::string id = data.value("atlas", "");
	Inspector::ObjectPicker& picker = Inspector::ObjectPicker::Instance();
	picker.Watch();
	bool changed = ChooseAtlas(id);
	const bool newAtlas = changed;
	// Another atlas drops the baked data, so cancelling needs the whole surface.
	Json previousSurface;
	if (picker.Opened())
		previousSurface = surface ? surface->Save() : Json::object();
	if (picker.Restore(previousSurface))
	{
		if (previousSurface.empty())
			surface.reset();
		else
			surface = std::make_unique<BakedSurface>(previousSurface);
		return;
	}
	if (changed && id.empty())
	{
		surface.reset();
		return;
	}
	if (changed)
		data["atlas"] = id;
	if (surface)
	{
		int uv = data.at("uv");
		float gain = data.at("gain");
		std::array<float, 4> st = data.at("transform").get<std::array<float, 4>>();
		if (ImGui::Combo("Bake coordinates", &uv, "UV0\0UV1\0Dedicated\0"))
		{
			if (uv == 2 && data.at("uv") != 2)
				throw std::runtime_error("Import JSON with dedicated coordinates first.");
			data["uv"] = uv;
			changed = true;
		}
		bool region = ImGui::DragNumbers("Atlas scale", st.data(), 2, .001f, .001f, 1, "", ImGuiSliderFlags_AlwaysClamp);
		region |= ImGui::DragNumbers("Atlas offset", st.data() + 2, 2, .001f, 0, 1, "", ImGuiSliderFlags_AlwaysClamp);
		if (region)
		{
			st[2] = (std::min)(st[2], 1 - st[0]);
			st[3] = (std::min)(st[3], 1 - st[1]);
			data["transform"] = st;
			changed = true;
		}
		if (ImGui::DragNumber("Lightmap gain", &gain, .01f, 0, 65504.f, "", ImGuiSliderFlags_AlwaysClamp))
		{
			data["gain"] = gain;
			changed = true;
		}
	}
	Json imported;
	bool replacing = ImportData(imported);
	if (replacing)
	{
		if (!imported.contains("atlas"))
			imported["atlas"] = id;
		data = std::move(imported);
		changed = true;
	}
	if (changed)
	{
		if (!replacing && surface)
		{
			if (data.at("uv") == 2)
			{
				nlohmann::ordered_json previous = surface->Save();
				data["coordinates"] = std::move(previous.at("coordinates"));
				if (previous.contains("levels"))
				{
					data["levels"] = std::move(previous.at("levels"));
					for (nlohmann::ordered_json& level : data["levels"])
					{
						for (const char* key : {"atlas", "transform", "gain"})
							level[key] = data.at(key);
						if (newAtlas)
							level.erase("bake");
					}
				}
			}
			else
				data.erase("corners");
			if (newAtlas || data.at("uv") != 2)
				data.erase("bake");
		}
		std::unique_ptr<BakedSurface> next = std::make_unique<BakedSurface>(data);
		if (replacing || newAtlas)
			next->Stamp(*mesh, world);
		surface = std::move(next);
	}
	if (surface)
	{
		Graphics::LightmapBinding binding = surface->Prepare(*mesh, world);
		if (binding.atlas)
		{
			ResourceTexture* texture = ResourceProperties::Instance()->Find<ResourceTexture>(data.at("atlas").get<std::string>().c_str());
			if (texture && texture->texture)
			{
				const Texture& map = texture->texture->texture;
				Preview(binding.atlas, float(map.w) / float(map.h));
			}
			ImGui::TextDisabled("Static receiver. Other LOD meshes use probes.");
			return;
		}
		ImGui::TextWrapped("%s", surface->Problem().c_str());
		if (ImGui::Button("Confirm refreshed bake"))
			surface->Stamp(*mesh, world);
		ImGui::SetItemTooltip("Use after updating the lightmap to match the current mesh and transform.");
	}
	ProbeStatus(renderer);
}

namespace
{
	constexpr int faceSize = 256;
	constexpr int panoramaWidth = 4 * faceSize;
	constexpr int panoramaHeight = panoramaWidth / 2;

	void SetFace(Frustum& face, int index)
	{
		const float3 axes[] = {float3::unitX, -float3::unitX, float3::unitY, -float3::unitY, float3::unitZ, -float3::unitZ};
		face.front = axes[index];
		face.up = std::abs(face.front.y) > .5f ? float3::unitZ : float3::unitY;
		face.horizontalFov = face.verticalFov = 1.570796327f;
		face.nearPlaneDistance = .03f;
	}

	struct Face
	{
		float3 front, right, up;
		std::vector<float> pixels;

		float3 Pixel(int x, int y) const
		{
			const float* rgba = pixels.data() + 4 * (y * faceSize + x);
			return {rgba[0], rgba[1], rgba[2]};
		}

		float3 Sample(float3 direction, float depth) const
		{
			auto coordinate = [&](float3 axis)
			{
				float uv = .5f + .5f * direction.Dot(axis) / depth;
				return std::clamp(uv * faceSize - .5f, 0.f, float(faceSize - 1));
			};
			float u = coordinate(right), v = coordinate(up);
			int x = int(u), y = int(v);
			int x1 = (std::min)(x + 1, faceSize - 1);
			int y1 = (std::min)(y + 1, faceSize - 1);
			float3 a = float3::Lerp(Pixel(x, y), Pixel(x1, y), u - x);
			float3 b = float3::Lerp(Pixel(x, y1), Pixel(x1, y1), u - x);
			return float3::Lerp(a, b, v - y);
		}
	};

	void WriteRGBE(std::string& bytes, float3 rgb)
	{
		const float peak = rgb.MaxElement();
		if (!rgb.IsFinite() || peak <= 1e-32f)
		{
			bytes.append(4, '\0');
			return;
		}
		int exponent = 0;
		float scale = std::frexp(peak, &exponent) * 256.f / peak;
		for (int c = 0; c < 3; ++c)
			bytes.push_back(char(uint8_t(std::clamp(rgb[c] * scale, 0.f, 255.f))));
		bytes.push_back(char(exponent + 128));
	}

	std::string Panorama(const std::array<Graphics::Handle, 6>& targets)
	{
		Face faces[6];
		Camera camera;
		for (int i = 0; i < 6; ++i)
		{
			SetFace(camera.frustum, i);
			faces[i] = {camera.frustum.front, camera.frustum.WorldRight(), camera.frustum.up, Graphics::CaptureRadiance(targets[i])};
		}

		std::string bytes =
			"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(panoramaHeight) + " +X " + std::to_string(panoramaWidth) + "\n";
		bytes.reserve(bytes.size() + panoramaHeight * panoramaWidth * 4);
		// Inverse of LS_PanoramaUV. Radiance scanlines run north to south.
		for (int y = 0; y < panoramaHeight; ++y)
		{
			float latitude = (.5f - (y + .5f) / panoramaHeight) * 3.141592654f;
			float vertical = std::sin(latitude);
			float radius = std::cos(latitude);
			for (int x = 0; x < panoramaWidth; ++x)
			{
				float angle = ((x + .5f) / panoramaWidth - .5f) * 6.283185307f;
				float3 direction{radius * std::sin(angle), vertical, -radius * std::cos(angle)};
				float depth = 0;
				int index = 0;
				for (int face = 0; face < 6; ++face)
				{
					float z = faces[face].front.Dot(direction);
					if (z <= depth)
						continue;
					index = face;
					depth = z;
				}
				WriteRGBE(bytes, faces[index].Sample(direction, depth));
			}
		}
		return bytes;
	}
}

using BakedLightingEditor::ProbeCapture;

ProbeCapture::~ProbeCapture()
{
	Reset();
}

void ProbeCapture::Reset()
{
	for (unsigned int& target : targets)
	{
		Graphics::Destroy(target);
		target = 0;
	}
}

void ProbeCapture::Record(CameraAsset& sky, int slot)
{
	if (slot < 0 || slot > 1 || sky.GetType() != RESOURCE_TYPE::SKYBOX)
		throw std::invalid_argument("Choose a primary or secondary Skybox probe.");
	if (targets[0])
		throw std::logic_error("A reflection capture is already in progress.");
	if (!Graphics::Recording())
		throw std::runtime_error("Wait for a drawable frame before capturing.");
	probeId.clear();
	assetId = sky.GetUUID();
	serial = sky.serial;
	field = slot == 0 ? "primary" : "secondary";
	RecordAt(sky.Settings().at(field + "Center").get<std::array<float, 3>>());
}

void ProbeCapture::RecordAt(const std::array<float, 3>& center)
{
	SceneProperties* props = SceneProperties::Instance();
	if (!props->root)
		throw std::runtime_error("Open a scene to capture its reflections.");
	RenderScene scene;
	Renderer::Collect(props->root, scene, props->hidden);
	Camera camera;
	camera.captureReflection = true;
	if (probeId.empty())
		camera.options.skybox = assetId;
	else
		SceneLighting::Resolve(camera, scene);
	camera.frustum.pos = {center[0], center[1], center[2]};
	camera.position = camera.frustum.pos;
	std::vector<size_t> visible;
	for (int i = 0; i < 6; ++i)
	{
		SetFace(camera.frustum, i);
		Renderer::Cull(camera, scene.items, visible);
		targets[i] = Graphics::CreateRadianceTarget(faceSize, faceSize);
		Graphics::BeginTarget(targets[i]);
		try
		{
			const float clear[] = {0, 0, 0, 1};
			Graphics::Viewport(0, 0, faceSize, faceSize, clear, true);
			Renderer::DrawSky(camera);
			Renderer::Draw(camera, float2(float(faceSize), float(faceSize)), scene, visible, true, false);
		}
		catch (...)
		{
			Graphics::EndTarget();
			throw;
		}
		Graphics::EndTarget();
	}
}

void ProbeCapture::Store(CameraAsset& sky, ComponentReflectionProbe* probe)
{
	ResourceProperties* pool = ResourceProperties::Instance();
	FileSystemProperties* files = FileSystemProperties::Instance();
	std::string source = sky.GetAssetsFile();
	std::string folder = source.substr(0, source.find_last_of('/') + 1);
	std::string path = folder + "Reflection-" + field + "-" + LS_UUID::Generate() + ".hdr";
	if (!files->IsAssetPath(path) || !files->CanUserWrite(path) || !files->CanUserWrite(source) || ProjectManager::Exists(path) ||
		ProjectManager::Exists(path + ".meta"))
		throw std::runtime_error("Choose a writable project folder for reflections.");
	std::string bytes = Panorama(targets);
	std::unique_ptr<ResourceTexture> texture(static_cast<ResourceTexture*>(pool->CreateResource(path, RESOURCE_TYPE::TEXTURE)));
	texture->SetName(ProjectManager::GetFilename(path));
	GameFiles::Write(path, bytes);
	pool->requestFolderFileCheck = true;
	TextureImporter::ImportToProject(texture.get());
	if (texture->GetProjectFile().empty())
		throw std::runtime_error("Could not import the captured panorama.");
	texture->Save();
	std::string id = texture->GetUUID();
	if (!pool->resources.emplace(id, texture.get()).second)
		throw std::runtime_error("Duplicate capture texture ID.");
	texture.release();
	Resource::NotifyChanged();
	if (probe)
		probe->texture = id;
	else
	{
		nlohmann::ordered_json updated = sky.Settings();
		updated[field + "Probe"] = id;
		sky.Store(updated);
	}
	message = "Captured " + path;
}

static ComponentReflectionProbe* FindProbe(GameObject& object, const std::string& id)
{
	ComponentReflectionProbe* probe = object.GetComponent<ComponentReflectionProbe>(REFLECTION_PROBE);
	if (probe && probe->uuid == id)
		return probe;
	for (GameObject* child : object.children)
	{
		if (ComponentReflectionProbe* match = FindProbe(*child, id))
			return match;
	}
	return nullptr;
}

void ProbeCapture::Finish()
{
	if (!targets[0])
		return;
	try
	{
		RESOURCE_TYPE kind = probeId.empty() ? RESOURCE_TYPE::SKYBOX : RESOURCE_TYPE::LIGHTING;
		CameraAsset* sky = CameraAsset::Find(assetId, kind);
		if (!sky || sky->serial != serial)
			throw std::runtime_error("Environment changed. Capture again.");
		ComponentReflectionProbe* probe = nullptr;
		if (!probeId.empty())
		{
			GameObject* root = SceneProperties::Instance()->root;
			if (root && root->uuid == rootId && root->lighting == assetId)
				probe = FindProbe(*root, probeId);
			if (!probe)
				throw std::runtime_error("Reflection probe changed. Capture again.");
		}
		Store(*sky, probe);
	}
	catch (const std::exception& e)
	{
		message = e.what();
		LOG(LOG_TYPE::ERRO, "Reflection probe capture failed. %s", e.what());
	}
	Reset();
}

void ProbeCapture::Draw(ComponentReflectionProbe& probe)
{
	GameObject* root = SceneProperties::Instance()->root;
	CameraAsset* lighting = root ? CameraAsset::Find(root->lighting, RESOURCE_TYPE::LIGHTING) : nullptr;
	ChooseAtlas(probe.texture, "Panorama");
	ImGui::DragNumbers("Box half size", probe.extents.ptr(), 3, .05f, .001f, 1e6f, "", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragNumber("Blend distance", &probe.fade, .05f, 0, 1e6f, "", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragNumber("Intensity", &probe.intensity, .02f, 0, 1e6f, "", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragInt("Priority", &probe.priority, 1, -100, 100, "%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::BeginDisabled(!lighting || targets[0] || !Graphics::Recording() || !probe.owner->GetComponent(TRANSFORM));
	bool capture = ImGui::Button("Capture reflection");
	ImGui::EndDisabled();
	if (!lighting)
		ImGui::TextWrapped("Link a scene lighting asset before capturing.");
	if (capture)
	{
		message.clear();
		try
		{
			probeId = probe.uuid;
			rootId = root->uuid;
			field = "Local";
			assetId = lighting->GetUUID();
			serial = lighting->serial;
			probe.Prepare();
			RecordAt({probe.center.x, probe.center.y, probe.center.z});
		}
		catch (const std::exception& e)
		{
			message = e.what();
			Reset();
		}
	}
	if (probeId == probe.uuid && !message.empty())
		ImGui::TextWrapped("%s", message.c_str());
	if (!probe.texture.empty())
		Preview(probe.Binding().texture);
}

void ProbeCapture::Draw(CameraAsset& sky, int slot)
{
	std::string key = slot == 0 ? "primary" : "secondary";
	ImGui::BeginDisabled(targets[0] != 0 || !Graphics::Recording());
	const bool capture = ImGui::Button(slot == 0 ? "Capture primary reflection" : "Capture secondary reflection");
	ImGui::SetItemTooltip("Save a new filtered HDR panorama beside the Skybox using the center below.");
	ImGui::EndDisabled();
	if (capture)
	{
		message.clear();
		try
		{
			Record(sky, slot);
		}
		catch (const std::exception& e)
		{
			message = e.what();
			Reset();
		}
	}
	if (assetId == sky.GetUUID() && field == key && !message.empty())
		ImGui::TextWrapped("%s", message.c_str());
	if (sky.Settings().at(key + "Probe") != "")
	{
		Graphics::ViewData view{};
		Preview(sky.Reflections(view)[slot].texture);
	}
}
