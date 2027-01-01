#include "LightingBaker.h"
#include "NumberField.h"
#include "BackgroundJobManager.h"
#include "BakedLighting.h"
#include "CameraAsset.h"
#include "ComponentMeshRenderer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "IndirectBake.h"
#include "LSUUID.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "Renderer.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"
#include "SceneLighting.h"
#include "SkyFaces.h"
#include "TextureImporter.h"
#include "imgui.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <map>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;
	using BakeScene = IndirectBake::Scene;

	struct Destination
	{
		ComponentMeshRenderer* renderer;
		MeshRenderer* mesh;
		float4x4 pose;
		bool lod;
		std::string signature;
	};

	bool Static(const RenderItem& item)
	{
		ComponentMeshRenderer* renderer = item.component;
		if (renderer->skinIndex >= 0 || !renderer->Resource() || !renderer->Resource()->meshRenderer)
			return false;
		for (GameObject* node = renderer->owner; node; node = node->parent)
			if (node->components.contains(RIGIDBODY) || node->components.contains(ANIMATOR))
				return false;
		if (std::shared_ptr<Material> material = renderer->GetSharedMaterial())
		{
			if (material->Transparent() || material->HasFeature(ShaderFeature::Decal))
				return false;
			Shader* shader = material->GetShader();
			if (shader && shader->BoundsPadding() != 0)
				return false;
		}
		return true;
	}

	bool Selected(const ComponentMeshRenderer& renderer)
	{
		for (GameObject* node = renderer.owner; node; node = node->parent)
			if (node->selected)
				return true;
		return false;
	}

	// Vertex paint changes what a surface reflects, even if its UV chart stays valid.
	std::string VertexColors(const MeshRenderer& mesh)
	{
		uint64_t hash = 14695981039346656037ull;
		for (const Vertex& vertex : mesh.mesh.vertices)
			for (int axis = 0; axis < 4; ++axis)
				hash = (hash ^ std::bit_cast<uint32_t>(vertex.color[axis])) * 1099511628211ull;
		return std::to_string(hash);
	}

	struct UV
	{
		float4 transform;
		float sine, cosine;
		bool secondary;

		UV(const ComponentMeshRenderer& renderer, const Material* material, const std::string& map)
		{
			std::string prefix = map == "albedo" ? "uv" : map;
			transform = renderer.Property(material, prefix + "Transform", float4(1, 1, 0, 0));
			float angle = renderer.Property(material, prefix + "Rotation", 0.f);
			sine = sinf(angle);
			cosine = cosf(angle);
			secondary = renderer.Property(material, map + "UV", 0.f) > .5f;
		}

		float2 Apply(const Vertex& vertex) const
		{
			float2 uv = secondary ? vertex.uv1 : vertex.texCoords;
			float x = uv.x * transform.x;
			float y = uv.y * transform.y;
			return {x * cosine - y * sine + transform.z, x * sine + y * cosine + transform.w};
		}
	};

	void CopyMesh(BakeScene& scene, const Destination& destination, bool receiver)
	{
		const Meshe& source = destination.mesh->mesh;
		size_t count = source.indices.empty() ? source.vertices.size() : source.indices.size();
		if (!count || count % 3)
			throw std::runtime_error("Lightmap receivers require triangle meshes.");
		float4x4 world = destination.pose.Transposed();
		float4x4 inverse = destination.pose;
		if (!inverse.Inverse())
			throw std::runtime_error("Correct zero-scale objects before baking.");
		ComponentMeshRenderer& renderer = *destination.renderer;
		const std::shared_ptr<Material> shared = renderer.GetSharedMaterial();
		const Material* material = shared.get();
		UV albedo(renderer, material, "albedo");
		UV emission(renderer, material, "emissionMap");
		UV metallic(renderer, material, "metallicRoughness");
		float alpha = renderer.Property(material, "color", float4(1, 1, 1, 1)).w;
		const bool painted = renderer.UsesVertexColor(material);
		IndirectBake::Mesh& out = scene.meshes.emplace_back();
		out.surface = scene.surfaces.size() - 1;
		out.visible = !destination.lod;
		out.receiver = receiver;
		if (!out.visible && !out.receiver)
			return;
		out.faces.resize(count / 3);
		for (size_t i = 0; i < count; ++i)
		{
			const Vertex& vertex = source.vertices.at(source.indices.empty() ? i : source.indices[i]);
			IndirectBake::Face& face = out.faces[i / 3];
			int corner = int(i % 3);
			face.point[corner] = world.TransformPos(vertex.position);
			face.normal[corner] = inverse.TransformDir(vertex.normal);
			if (face.normal[corner].LengthSq() > 0)
				face.normal[corner].Normalize();
			face.uv[corner] = albedo.Apply(vertex);
			face.emissionUV[corner] = emission.Apply(vertex);
			face.metallicUV[corner] = metallic.Apply(vertex);
			face.color[corner] = painted ? vertex.color : float4(1, 1, 1, 1);
			face.color[corner].w *= alpha;
			if (!face.point[corner].IsFinite() || !face.normal[corner].IsFinite() || !face.uv[corner].IsFinite() ||
				!face.emissionUV[corner].IsFinite() || !face.metallicUV[corner].IsFinite() || !face.color[corner].IsFinite())
				throw std::runtime_error("Invalid mesh vertex or UV transform.");
		}
	}

	// Generate the same equirectangular orientation as the runtime sky.
	IndirectBake::Texture Panorama(const Json* settings, bool sun)
	{
		SkyFaces faces;
		if (settings && !faces.Load(*settings))
			throw std::runtime_error("Set all six skybox textures before baking.");
		IndirectBake::Texture image{256, 128};
		image.pixels.reserve(size_t(image.width) * image.height);
		for (int y = 0; y < image.height; ++y)
		{
			float latitude = 3.14159265f * ((y + .5f) / image.height - .5f);
			float radius = cosf(latitude);
			for (int x = 0; x < image.width; ++x)
			{
				float angle = 6.2831853f * ((x + .5f) / image.width - .5f);
				float3 d(radius * sinf(angle), sinf(latitude), radius * cosf(angle));
				float3 sample = settings ? faces.Sample(d) : TextureImporter::SampleDaylight(d, sun);
				image.pixels.emplace_back(sample, 1.f);
			}
		}
		return image;
	}

	void BakeSunGlow(IndirectBake::Texture& image, const Camera& camera, float rotation)
	{
		for (int y = 0; y < image.height; ++y)
		{
			const float latitude = 3.14159265f * ((y + .5f) / image.height - .5f);
			const float radius = cosf(latitude);
			for (int x = 0; x < image.width; ++x)
			{
				const float angle = 6.2831853f * ((x + .5f) / image.width - .5f) - rotation;
				const float3 ray(radius * sinf(angle), sinf(latitude), -radius * cosf(angle));
				float4& pixel = image.pixels[size_t(y) * image.width + x];
				pixel += float4(SceneLighting::SunGlow(camera, ray), 0);
			}
		}
	}

	// The bake must never hold a moving cloud, so its cover contributes as a mean layer.
	void BakeAtmosphere(IndirectBake::Texture& image, const Camera& camera, float rotation)
	{
		const float4 parameters = camera.environment->SkyParameters(0);
		const DiffuseSky sky(camera, parameters);
		const float3 light = camera.sunDirection.LengthSq() < .5f ? float3::one : camera.sunColor;
		for (int y = 0; y < image.height; ++y)
		{
			float latitude = 3.14159265f * ((y + .5f) / image.height - .5f);
			float radius = cosf(latitude);
			float height = sinf(latitude);
			for (int x = 0; x < image.width; ++x)
			{
				float4& pixel = image.pixels[size_t(y) * image.width + x];
				if (parameters.x > 0)
				{
					float angle = 6.2831853f * ((x + .5f) / image.width - .5f) - rotation;
					pixel = float4(sky.Radiance(float3(radius * sinf(angle), height, -radius * cosf(angle))), 1);
				}
				else if (height > 0)
				{
					// Clouds over a photographed sky keep its light where the cover is thin.
					float cover = parameters.y * std::clamp(height / .16f, 0.f, 1.f);
					pixel = float4(pixel.xyz() * (1 - .81f * cover) + light * (.72f * cover), 1);
				}
			}
		}
	}

	// All resource lookups and texture decoding happen on the editor thread.
	// Passing a null scene only fingerprints the current inputs, without copying meshes.
	class Snapshot
	{
	public:
		Snapshot(GameObject& root, const Camera& camera, std::map<uint32_t, std::pair<std::string, std::string>>& signatures,
			BakeScene* scene = nullptr, bool selectionOnly = false)
			: scene(scene)
		{
			RenderScene current;
			Renderer::Collect(&root, current);
			Add(root.lighting);
			Add(current.ambient);
			for (const Graphics::LightData& light : current.lights)
			{
				Add(light.position);
				Add(light.direction);
				Add(light.color);
				Add(light.spot);
			}
			if (scene)
				scene->lights = current.lights;
			Environment(camera, current);
			for (RenderItem& item : current.items)
			{
				if (!Static(item))
				{
					++skipped;
					continue;
				}
				ComponentMeshRenderer& renderer = *item.component;
				Add(renderer.uuid);
				Add(std::span<const float>(item.pose.ptr(), 16));
				MaterialInputs(renderer);
				bool receive = !selectionOnly || Selected(renderer);
				if (renderer.lightmap && renderer.lightmap->BakeId().empty())
				{
					receive = false;
					++skipped;
				}
				auto append = [&](MeshRenderer* mesh, bool lod)
				{
					if (!mesh->Geometry())
						throw std::runtime_error("A mesh is not ready to bake.");
					std::pair<std::map<unsigned int, std::pair<std::string, std::string>>::iterator, bool> itPair =
						signatures.try_emplace(mesh->Geometry());
					std::map<unsigned int, std::pair<std::string, std::string>>::iterator& it = itPair.first;
					bool& added = itPair.second;
					if (added)
						it->second = {BakedSurface::Signature(*mesh), VertexColors(*mesh)};
					const std::pair<std::string, std::string>& signaturePair = it->second;
					const std::string& signature = signaturePair.first;
					const std::string& colors = signaturePair.second;
					Add(signature);
					Add(colors);
					targets.push_back({&renderer, mesh, item.pose, lod, signature});
					if (scene)
						CopyMesh(*scene, targets.back(), receive);
				};
				append(renderer.Resource()->meshRenderer, false);
				for (const nlohmann::ordered_json& lod : renderer.Lods())
				{
					std::string id = lod.at("mesh").get<std::string>();
					ResourceMesh* resource = ResourceProperties::Instance()->Find<ResourceMesh>(id.c_str());
					if (resource && resource->meshRenderer)
						append(resource->meshRenderer, true);
					else
						++skipped;
				}
			}
			id = std::to_string(hash);
		}

		std::string id;
		std::vector<Destination> targets;
		size_t skipped = 0;

	private:
		BakeScene* scene;
		uint64_t hash = 14695981039346656037ull;
		std::map<std::string, int> textures;

		void Add(std::string_view text)
		{
			for (char c : text)
				hash = (hash ^ uint8_t(c)) * 1099511628211ull;
			hash = (hash ^ 255) * 1099511628211ull;
		}

		void Add(std::span<const float> numbers)
		{
			Add(std::string_view(reinterpret_cast<const char*>(numbers.data()), numbers.size_bytes()));
		}

		void Add(float3 value)
		{
			Add(std::span<const float>(value.ptr(), 3));
		}

		ResourceTexture* TextureInput(const std::string& id)
		{
			ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
			if (!resource || resource->GetProjectFile().empty())
				throw std::runtime_error("Missing or unimported bake texture " + id);
			Add(id);
			Add(resource->GetProjectFile());
			Add(resource->linear ? "linear" : "sRGB");
			std::error_code error;
			std::filesystem::file_time_type time = std::filesystem::last_write_time(resource->GetProjectFile(), error);
			if (!error)
				Add(std::to_string(time.time_since_epoch().count()));
			return resource;
		}

		int Texture(const std::string& id)
		{
			if (id.empty() || id == "white")
				return -1;
			std::pair<std::map<std::string, int>::iterator, bool> itPair = textures.try_emplace(id, -1);
			std::map<std::string, int>::iterator& it = itPair.first;
			bool& added = itPair.second;
			if (!added)
				return it->second;
			if (TextureLease::IsBuiltin(id))
			{
				Add(id);
				if (!scene)
					return -1;
				it->second = int(scene->textures.size());
				if (id == "LS_Daylight" || id == "LS_Clouds")
					scene->textures.push_back(Panorama(nullptr, id == "LS_Daylight"));
				else
				{
					float value = id == "black" ? 0.f : .21586f;
					scene->textures.push_back({1, 1, {float4(value, value, value, 1)}});
				}
				return it->second;
			}
			ResourceTexture* resource = TextureInput(id);
			Add(resource->nearest ? "point" : "linear-filter");
			Add(std::to_string(unsigned(resource->sampling.wrapU)));
			Add(std::to_string(unsigned(resource->sampling.wrapV)));
			if (!scene)
				return -1;
			it->second = int(scene->textures.size());
			IndirectBake::Texture& image = scene->textures.emplace_back();
			image.sampling = resource->sampling;
			image.nearest = resource->nearest;
			if (!TextureImporter::DecodeLighting(resource->GetProjectFile(), resource->linear, image.width, image.height, image.pixels))
				throw std::runtime_error("Cannot decode bake texture " + resource->GetName());
			return it->second;
		}

		void MaterialInputs(ComponentMeshRenderer& renderer)
		{
			const std::shared_ptr<Material> shared = renderer.GetSharedMaterial();
			const Material* material = shared.get();
			if (material)
			{
				Shader* shader = material->GetShader();
				Add(material->Save().dump());
				if (shader)
				{
					for (const ShaderProperty& property : shader->Properties())
					{
						if (property.semantic.empty())
							continue;
						Add(property.semantic);
						Add(property.name);
						Add(ShaderValues::Write(property.initial).dump());
					}
				}
			}
			for (const std::pair<const std::string, ShaderValue>& keyEntry : renderer.properties.values)
			{
				const std::string& key = keyEntry.first;
				const ShaderValue& value = keyEntry.second;
				Add(key);
				Add(ShaderValues::Write(value).dump());
			}
			IndirectBake::Surface surface;
			surface.casts = renderer.castShadows;
			Add(surface.casts ? "shadow" : "no-shadow");
			Add(renderer.UsesVertexColor(material) ? "vertex-color" : "unpainted");
			surface.diffuse = ShaderValues::ToLinear(renderer.Property(material, "color", float4(1, 1, 1, 1))).xyz();
			surface.emission = ShaderValues::ToLinear(renderer.Property(material, "emission", float4(0, 0, 0, 1))).xyz();
			surface.cutoff = renderer.Property(material, "cutoff", 0.f);
			surface.metallic = std::clamp(renderer.Property(material, "metallic", 0.f), 0.f, 1.f);
			surface.albedoMap = Texture(renderer.Property(material, "albedo", TextureReference{}).id);
			if (surface.emission.MaxElement() > 0)
				surface.emissionMap = Texture(renderer.Property(material, "emissionMap", TextureReference{}).id);
			if (surface.metallic > 0)
				surface.metallicMap = Texture(renderer.Property(material, "metallicRoughness", TextureReference{}).id);
			if (!surface.diffuse.IsFinite() || !surface.emission.IsFinite() || !std::isfinite(surface.cutoff) ||
				!std::isfinite(surface.metallic))
				throw std::runtime_error("Correct invalid material inputs before baking.");
			if (scene)
				scene->surfaces.push_back(surface);
		}

		void Environment(const Camera& camera, const RenderScene& current)
		{
			Add(camera.sunDirection);
			Add(camera.sunColor);
			Add(camera.options.skybox);
			if (scene)
				scene->sky = ShaderValues::ToLinear(float4(current.ambient, 1.f)).xyz();
			Graphics::ViewData view{};
			const Json* sky = nullptr;
			if (!camera.options.skybox.empty())
			{
				CameraAsset* asset = CameraAsset::Find(camera.options.skybox, RESOURCE_TYPE::SKYBOX);
				if (!asset)
					throw std::runtime_error("Replace the missing skybox before baking.");
				sky = &asset->Settings();
				Add(sky->dump());
				if (sky->at("type") == 0 && sky->at("panorama") == "")
					return;
				float angle = sky->at("rotation").get<float>() * .01745329252f;
				view.environment[0] = cosf(angle);
				view.environment[1] = sinf(angle);
				view.environment[2] = sky->at("irradianceIntensity");
			}
			else
			{
				if (camera.options.daylight <= 0)
					return;
				view.environment[0] = 1;
				view.environment[2] = .65f * camera.options.daylight;
			}
			const SceneLighting::SkySun sun = SceneLighting::DescribeSun(camera);
			const bool glow = sun == SceneLighting::SkySun::DiskAndGlow && camera.sunDirection.LengthSq() > .5f;
			if (glow)
				Add("glow");
			else
				Add(sun == SceneLighting::SkySun::Fixed ? "disk" : "clouds");
			if (camera.environment)
				camera.environment->Apply(view, sky);
			// Polyx draws neither effect, so its bake must not contain their light.
			const bool standard = camera.Pipeline() != GraphicsPipeline::Polyx;
			bool atmosphere = standard && camera.environment && camera.environment->atmosphere && !sky;
			bool cloudLayer = standard && camera.environment && camera.environment->clouds;
			if (atmosphere || cloudLayer)
			{
				float4 parameters = camera.environment->SkyParameters(0);
				Add(parameters.xyz());
				if (scene && atmosphere && current.sunId)
				{
					for (Graphics::LightData& light : scene->lights)
					{
						if (uint32_t(light.spot[3]) == current.sunId)
							memcpy(light.color, camera.sunColor.ptr(), sizeof(float) * 3);
					}
				}
			}
			Add(view.environment);
			Add(view.environmentTint);
			if (view.environment[2] <= 0)
				return;
			if (sky && sky->at("type") == 0)
			{
				int index = Texture(sky->at("panorama").get<std::string>());
				if (scene)
				{
					// A panorama may double as a material texture. Keep its original pixels.
					if (cloudLayer && index >= 0)
					{
						IndirectBake::Texture image = scene->textures.at(index);
						index = int(scene->textures.size());
						scene->textures.push_back(std::move(image));
					}
					scene->panorama = index;
				}
			}
			else
			{
				if (sky)
					for (const char* key : {"front", "back", "right", "left", "top", "bottom"})
						TextureInput(sky->at(key).get<std::string>());
				if (scene)
				{
					scene->panorama = int(scene->textures.size());
					scene->textures.push_back(Panorama(sky, sun == SceneLighting::SkySun::Fixed));
				}
			}
			if (scene)
			{
				scene->rotation = atan2f(view.environment[1], view.environment[0]);
				if (glow && scene->panorama >= 0)
					BakeSunGlow(scene->textures.at(scene->panorama), camera, scene->rotation);
				if ((atmosphere || cloudLayer) && scene->panorama >= 0)
					BakeAtmosphere(scene->textures.at(scene->panorama), camera, scene->rotation);
				const float* tint = view.environmentTint;
				scene->sky = float3(tint[0], tint[1], tint[2]) * view.environment[2];
			}
		}
	};

	std::unique_ptr<LightProbeGrid> Grid(const IndirectBake::Result& result, float spacing, const std::string& id)
	{
		nlohmann::ordered_json samples = Json::array();
		for (float3 value : result.probes)
		{
			if (!value.IsFinite())
				throw std::runtime_error("Probe lighting exceeded the finite range.");
			value = value.Clamp(0.f, 65504.f);
			samples.push_back({value.x, value.y, value.z});
		}
		float3 p = result.origin;
		const int* size = result.dimensions;
		return std::make_unique<LightProbeGrid>(Json{{"origin", {p.x, p.y, p.z}}, {"spacing", {spacing, spacing, spacing}},
			{"size", {size[0], size[1], size[2]}}, {"samples", std::move(samples)}, {"bake", id}});
	}

	std::string EncodeAtlas(const IndirectBake::Result& result, int resolution, float& gain)
	{
		for (float3 value : result.atlas)
		{
			if (!value.IsFinite())
				throw std::runtime_error("Atlas lighting exceeded the finite range.");
			gain = (std::max)(value.MaxElement(), gain);
		}
		gain = std::clamp(gain, .001f, 65504.f);
		std::string bytes(18 + result.atlas.size() * 3, 0);
		bytes[2] = 2;
		bytes[12] = bytes[14] = char(resolution & 255);
		bytes[13] = bytes[15] = char(resolution >> 8);
		bytes[16] = 24;
		// Bottom-left TGA in linear space. Gain restores values above white.
		for (size_t i = 0; i < result.atlas.size(); ++i)
		{
			for (int c = 0; c < 3; ++c)
			{
				float value = std::clamp(result.atlas[i][c] / gain, 0.f, 1.f);
				bytes[18 + i * 3 + (2 - c)] = char(uint8_t(value * 255.f + .5f));
			}
		}
		return bytes;
	}

	std::string Atlas(const IndirectBake::Result& result, int resolution, float& gain)
	{
		ResourceProperties* pool = ResourceProperties::Instance();
		FileSystemProperties* files = FileSystemProperties::Instance();
		std::string path = "Assets/Lightmap-" + LS_UUID::Generate() + ".tga";
		if (!files->IsAssetPath(path) || !files->CanUserWrite(path) || ProjectManager::Exists(path) || ProjectManager::Exists(path + ".meta"))
			throw std::runtime_error("Cannot write the lightmap to Assets.");
		std::string bytes = EncodeAtlas(result, resolution, gain);
		std::unique_ptr<ResourceTexture> texture(static_cast<ResourceTexture*>(pool->CreateResource(path, RESOURCE_TYPE::TEXTURE)));
		texture->SetName(ProjectManager::GetFilename(path));
		texture->linear = true;
		texture->mipmaps = false;
		texture->compressed = false;
		GameFiles::Write(path, bytes);
		pool->requestFolderFileCheck = true;
		TextureImporter::ImportToProject(texture.get());
		if (texture->GetProjectFile().empty())
			throw std::runtime_error("Could not import the baked atlas.");
		texture->Save();
		std::string id = texture->GetUUID();
		if (!pool->resources.emplace(id, texture.get()).second)
			throw std::runtime_error("Duplicate lightmap texture ID.");
		texture.release();
		return id;
	}

	uint64_t Revision(const GameObject& root, const Snapshot& inputs)
	{
		uint64_t hash = root.lightProbes ? root.lightProbes->Revision() : 0;
		for (const Destination& target : inputs.targets)
		{
			std::unique_ptr<BakedSurface>& map = target.renderer->lightmap;
			hash = (hash ^ (map ? map->Revision() : 0)) * 1099511628211ull;
		}
		return hash;
	}

	bool HasBake(GameObject& object)
	{
		if (object.lightProbes && !object.lightProbes->BakeId().empty())
			return true;
		ComponentMeshRenderer* renderer = object.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (renderer && renderer->lightmap && !renderer->lightmap->BakeId().empty())
			return true;
		for (GameObject* child : object.children)
			if (HasBake(*child))
				return true;
		return false;
	}

	void ClearGenerated(GameObject& object)
	{
		if (object.lightProbes && !object.lightProbes->BakeId().empty())
			object.lightProbes.reset();
		ComponentMeshRenderer* renderer = object.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (renderer && renderer->lightmap && !renderer->lightmap->BakeId().empty())
			renderer->lightmap.reset();
		for (GameObject* child : object.children)
			ClearGenerated(*child);
	}

	bool CheckInputs(GameObject& object, const std::string& id)
	{
		bool stale = false;
		if (object.lightProbes)
		{
			object.lightProbes->CheckInputs(id);
			stale = object.lightProbes->Stale();
		}
		ComponentMeshRenderer* renderer = object.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (renderer && renderer->lightmap)
		{
			renderer->lightmap->CheckInputs(id);
			if (renderer->lightmap->Stale())
				stale = true;
		}
		for (GameObject* child : object.children)
			if (CheckInputs(*child, id))
				stale = true;
		return stale;
	}
}

struct LightingBaker::Job
{
	std::string sceneId;
	std::string path;
	std::string id;
	uint64_t revision;
	size_t skipped;
	IndirectBake::Options settings;
	IndirectBake::Progress progress;
	IndirectBake::Result result;
	BackgroundJob<IndirectBake::Result> worker;
};

LightingBaker::LightingBaker() = default;
LightingBaker::~LightingBaker() = default;

void LightingBaker::Start(GameObject& root, const Camera& environment)
{
	std::unique_ptr<LightingBaker::Job> bake = std::make_unique<Job>();
	bake->sceneId = root.uuid;
	bake->path = SceneProperties::Instance()->scenePath;
	bake->settings.resolution = surfaces ? resolution : 0;
	bake->settings.samples = rays;
	const bool manual = root.lightProbes && root.lightProbes->BakeId().empty();
	bake->settings.spacing = probes && !manual ? spacing : 0.f;
	BakeScene scene;
	geometry.clear();
	Snapshot inputs(root, environment, geometry, &scene, selectionOnly);
	bake->revision = Revision(root, inputs);
	bake->id = inputs.id;
	bake->skipped = inputs.skipped;
	bake->worker = BackgroundJobManager::Instance().Start("Baking indirect lighting",
		[settings = bake->settings, progress = &bake->progress, scene = std::move(scene)](std::stop_token stop)
	{
		return IndirectBake::Run(scene, settings, stop, *progress);
	});
	job = std::move(bake);
	report.clear();
}

void LightingBaker::Apply(GameObject& root, const Camera& environment)
{
	Snapshot inputs(root, environment, geometry);
	if (job->sceneId != root.uuid || job->path != SceneProperties::Instance()->scenePath || inputs.id != job->id ||
		(!job->result.atlas.empty() && job->result.coordinates.size() != inputs.targets.size()) || Revision(root, inputs) != job->revision)
		throw std::runtime_error("Scene or lighting changed. Bake again to use the current inputs.");
	IndirectBake::Result& result = job->result;
	std::unique_ptr<LightProbeGrid> grid;
	if (!result.probes.empty())
		grid = Grid(result, job->settings.spacing, inputs.id);
	std::vector<std::pair<ComponentMeshRenderer*, std::unique_ptr<BakedSurface>>> maps;
	if (!result.atlas.empty())
	{
		float gain = 0;
		std::string atlas = Atlas(result, job->settings.resolution, gain);
		auto surface = [&](size_t i)
		{
			const Destination& target = inputs.targets[i];
			const float* matrix = target.pose.ptr();
			return Json{{"atlas", atlas}, {"gain", gain}, {"uv", 2}, {"coordinates", result.coordinates[i]}, {"corners", true},
				{"signature", target.signature}, {"pose", std::vector<float>(matrix, matrix + 16)}, {"bake", inputs.id}};
		};
		for (size_t i = 0; i < inputs.targets.size(); ++i)
		{
			Destination& target = inputs.targets[i];
			if (target.lod || result.coordinates[i].empty())
				continue;
			nlohmann::ordered_json data = surface(i);
			while (i + 1 < inputs.targets.size() && inputs.targets[i + 1].lod)
			{
				++i;
				data["levels"][inputs.targets[i].mesh->uuid] = surface(i);
			}
			maps.emplace_back(target.renderer, std::make_unique<BakedSurface>(data));
		}
	}
	// Only replace live bindings once every result has been validated.
	if (grid)
		root.lightProbes = std::move(grid);
	for (std::pair<ComponentMeshRenderer*, std::unique_ptr<BakedSurface>>& rendererEntry : maps)
	{
		ComponentMeshRenderer*& renderer = rendererEntry.first;
		std::unique_ptr<BakedSurface>& map = rendererEntry.second;
		renderer->lightmap = std::move(map);
	}
	report = "Applied " + std::to_string(maps.size()) + " lightmaps and " + std::to_string(result.probes.size()) +
		" probes. Save the scene to keep them.";
	if (job->skipped)
		report += " Skipped " + std::to_string(job->skipped) + " ineligible or manually mapped items.";
	nextCheck = 0;
	job.reset();
}

void LightingBaker::Draw(GameObject& root, const Camera& environment)
{
	ImGui::PushID(this);
	try
	{
		if (job && (job->sceneId != root.uuid || job->path != SceneProperties::Instance()->scenePath))
		{
			job->worker.Cancel();
			if (!job->worker.Valid() || job->worker.Ready())
			{
				job.reset();
				nextCheck = 0;
				report = "Discarded the previous scene's lighting bake.";
			}
		}
		if (!job && ImGui::GetTime() >= nextCheck)
		{
			nextCheck = ImGui::GetTime() + 2;
			stale = false;
			generated = HasBake(root);
			if (generated)
			{
				try
				{
					Snapshot current(root, environment, geometry);
					stale = CheckInputs(root, current.id);
				}
				catch (const std::exception& e)
				{
					stale = CheckInputs(root, {});
					report = e.what();
				}
			}
		}
		if (stale)
			ImGui::TextWrapped("Baked lighting is out of date. Rebuild after editing geometry, lights or materials.");
		ImGui::TextWrapped("Bake sky visibility, emissive light and one diffuse bounce. Direct lights remain live.");
		ImGui::BeginDisabled(bool(job));
		ImGui::Checkbox("Lightmap static meshes", &surfaces);
		if (surfaces)
		{
			ImGui::Checkbox("Selected hierarchies only", &selectionOnly);
			int index = 0;
			while ((128 << index) < resolution)
				++index;
			const char* sizes[] = {"128", "256", "512", "1024", "2048", "4096"};
			if (ImGui::Combo("Atlas size", &index, sizes, 6))
				resolution = 128 << index;
			ImGui::TextWrapped(
				"All eligible opaque meshes block light. Skinned, animated, physics and transparent objects use probes. Imported lightmaps are preserved.");
		}
		const bool manual = root.lightProbes && root.lightProbes->BakeId().empty();
		if (manual)
			ImGui::TextWrapped("Prepared probe grid preserved. Remove it to generate new probes.");
		else
		{
			ImGui::Checkbox("Generate light probes", &probes);
			if (probes)
				ImGui::DragNumber("Probe spacing", &spacing, .05f, .05f, 1000.f, "", ImGuiSliderFlags_AlwaysClamp);
		}
		ImGui::SliderInt("Samples per texel", &rays, 4, 256, "%d", ImGuiSliderFlags_AlwaysClamp);
		ImGui::EndDisabled();
		if (!job)
		{
			ImGui::BeginDisabled(!surfaces && (!probes || manual));
			bool start = ImGui::Button("Bake indirect lighting");
			ImGui::EndDisabled();
			if (start)
				Start(root, environment);
			else if (generated)
			{
				if (ImGui::Button("Clear generated lighting..."))
					ImGui::OpenPopup("Clear lighting");
				if (ImGui::BeginPopup("Clear lighting"))
				{
					ImGui::TextUnformatted("Detach all generated lightmaps and probes in this scene?");
					ImGui::TextUnformatted("Project textures and manually assigned data will be kept.");
					if (ImGui::Button("Clear bindings"))
					{
						ClearGenerated(root);
						nextCheck = 0;
						report = "Detached generated lighting. Save the scene to keep this change.";
						ImGui::CloseCurrentPopup();
					}
					ImGui::SameLine();
					if (ImGui::Button("Cancel"))
						ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
				}
			}
		}
		else if (job->worker.Valid() && !job->worker.Ready())
		{
			uint64_t total = job->progress.total.load();
			uint64_t completed = job->progress.completed.load();
			ImGui::ProgressBar(total ? float(completed) / float(total) : 0.f, {-1, 0}, total ? nullptr : "Building charts");
			if (ImGui::Button("Cancel bake"))
				job->worker.Cancel();
		}
		else
		{
			if (job->worker.Valid())
				job->result = job->worker.Get();
			if (ImGui::Button("Apply bake"))
				Apply(root, environment);
			ImGui::SameLine();
			if (ImGui::Button("Discard bake"))
				job.reset();
		}
	}
	catch (const BackgroundJobCancelled&)
	{
		report = "Bake cancelled.";
		job.reset();
	}
	catch (const std::exception& e)
	{
		report = e.what();
		job.reset();
	}
	if (!report.empty())
		ImGui::TextWrapped("%s", report.c_str());
	ImGui::PopID();
}
