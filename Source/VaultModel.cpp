#define NOMINMAX
#include "VaultModel.h"
#include "AnimationEdit.h"
#include "AssetVault.h"
#include "GameConfig.h"
#include "MeshImporter.h"
#include "Tools/AssimpUtilities.h"
#include "Tools/DevILUtilities.h"
#include <assimp/scene.h>
#include <algorithm>

namespace AssetVault
{
	namespace
	{
		using namespace Ember;
		constexpr size_t maxTextureBytes = 128u * 1024 * 1024;
		constexpr size_t maxModelBytes = 512u * 1024 * 1024;

		std::string ReadTexture(const fs::path& root, const std::string& path)
		{
			auto source = CheckedPath(root, path);
			if (fs::file_size(source) > maxTextureBytes) throw std::runtime_error("Texture is too large.");
			return GameFiles::Read(source);
		}

		std::shared_ptr<const Picture> DecodeMap(const std::string& data, const std::string& name)
		{
			if (data.empty() || data.size() > maxTextureBytes) throw std::runtime_error("Invalid material image size.");
			return std::make_shared<Picture>(DecodeTexture(data, name, 1024));
		}

		int NextImage(const Animation::Model& model)
		{
			if (model.images.empty()) return 0;
			if (model.images.rbegin()->first == INT_MAX) throw std::runtime_error("Too many material images.");
			return model.images.rbegin()->first + 1;
		}

		bool MissingTextures(const VaultModel& asset)
		{
			for (const auto& [id, maps] : asset.textures)
			{
				for (const auto& [slot, item] : maps)
				{
					if (!item.error.empty()) return true;
				}
			}
			return false;
		}

		std::string Embedded(const aiTexture& image)
		{
			if (!image.pcData || !image.mWidth) throw std::runtime_error("Invalid embedded texture.");
			if (image.mHeight) return DevILUtilities::BgraPNG(image.mWidth, image.mHeight, image.pcData);
			if (image.mWidth > maxTextureBytes) throw std::runtime_error("Embedded texture is too large.");
			return std::string(reinterpret_cast<const char*>(image.pcData), image.mWidth);
		}

		struct Materials
		{
			VaultModel& asset;
			const fs::path& root;
			fs::path folder;
			std::map<int, std::string> paths;
			std::map<std::string, int> images;
			std::map<int, ModelMap> decoded;
			size_t bytes = 0;

			void Watch(const std::string& path)
			{
				if (std::ranges::find(asset.inputs, path) == asset.inputs.end()) asset.inputs.push_back(path);
			}

			int Image(const aiScene& scene, const std::string& requested)
			{
				if (images.contains(requested)) return images.at(requested);
				int index = NextImage(asset.model);
				std::string data;
				if (auto* embedded = scene.GetEmbeddedTexture(requested.c_str()))
				{
					data = Embedded(*embedded);
					paths[index] = Utf8(Native(embedded->mFilename.C_Str()).filename());
					if (paths[index].empty() && std::string_view(embedded->achFormatHint, 3) == "tga") paths[index] = "embedded.tga";
				}
				else paths[index] = requested;
				asset.model.images[index] = std::move(data);
				images[requested] = index;
				return index;
			}

			ModelMap Resolve(int image)
			{
				if (decoded.contains(image)) return decoded.at(image);
				auto& result = decoded[image];
				auto& data = asset.model.images.at(image);
				try
				{
					result.requested = paths[image];
					if (data.empty())
					{
						result.path = ResolveTexture(root, folder, result.requested);
						if (result.path.empty()) throw std::runtime_error("Texture missing or ambiguous in this pack.");
						data = ReadTexture(root, result.path);
					}
					if (bytes + data.size() > maxModelBytes) throw std::runtime_error("Model texture budget exceeded.");
					result.picture = DecodeMap(data, result.requested);
					bytes += data.size() + result.picture->rgba.size();
				}
				catch (const std::exception& e)
				{
					std::string{}.swap(data);
					result.error = e.what();
				}
				return result;
			}

			void Gltf(const fs::path& file)
			{
				uint64_t total = 0;
				asset.model = Animation::ReadGltf(Utf8(file), [&](const std::string& uri, int image)
				{
					BackgroundJobManager::ThrowIfCancelled();
					if (image >= 0)
					{
						paths[image] = uri;
						return std::string{};
					}
					auto relative = Native(uri);
					if (relative.has_root_path()) throw std::runtime_error("Expected a relative glTF buffer.");
					auto name = Utf8((folder / relative).lexically_normal());
					auto buffer = CheckedPath(root, name);
					total += fs::file_size(buffer);
					if (total > maxModelBytes) throw std::runtime_error("glTF buffers are too large.");
					Watch(name);
					return GameFiles::Read(buffer);
				});
				for (auto& [id, surface] : asset.model.materials)
				{
					// glTF defaults metallic and roughness to 1, even without
					// explicit factors. Match the regular project importer.
					if (!surface.unlit) surface.pbr = true;
					for (auto& [slot, map] : surface.maps)
					{
						BackgroundJobManager::ThrowIfCancelled();
						asset.textures[id][slot] = Resolve(map.image);
					}
				}
			}

			void Read(const aiScene& scene, int id)
			{
				auto& model = asset.model;
				const auto& source = *scene.mMaterials[id];
				auto& surface = model.materials[id];
				AssimpUtilities::ReadSurface(source, surface);
				auto texture = [&](aiTextureType type)
				{
					aiString name;
					if (source.GetTexture(type, 0, &name) != AI_SUCCESS) return std::string{};
					return std::string(name.C_Str());
				};
				auto bind = [&](const char* slot, const std::string& name)
				{
					if (name.empty()) return;
					BackgroundJobManager::ThrowIfCancelled();
					auto& map = surface.maps[slot];
					auto& item = asset.textures[id][slot];
					try
					{
						map.image = Image(scene, name);
						item = Resolve(map.image);
					}
					catch (const std::exception& e)
					{
						item.requested = name;
						item.error = e.what();
					}
				};
				auto color = texture(aiTextureType_BASE_COLOR);
				bind("albedo", color.empty() ? texture(aiTextureType_DIFFUSE) : color);
				bind("normalMap", texture(aiTextureType_NORMALS));
				bind("occlusionMap", texture(aiTextureType_AMBIENT_OCCLUSION));
				bind("emissionMap", texture(aiTextureType_EMISSIVE));
				auto metal = texture(aiTextureType_METALNESS);
				auto rough = texture(aiTextureType_DIFFUSE_ROUGHNESS);
				if (metal == rough)
				{
					bind("metallicRoughness", metal);
					return;
				}
				auto& item = asset.textures[id]["metallicRoughness"];
				item.requested = metal.empty() ? rough : metal;
				try
				{
					auto channel = [&](const std::string& name) -> const std::string&
					{
						static const std::string empty;
						if (name.empty()) return empty;
						auto index = Image(scene, name);
						auto resolved = Resolve(index);
						if (!resolved.error.empty()) throw std::runtime_error(resolved.error);
						if (!resolved.path.empty()) Watch(resolved.path);
						if (item.path.empty()) item.path = resolved.path;
						return model.images.at(index);
					};
					const auto& metallic = channel(metal);
					const auto& roughness = channel(rough);
					auto data = DevILUtilities::PackMetallicRoughness(metallic, roughness);
					if (bytes + data.size() > maxModelBytes) throw std::runtime_error("Model texture budget exceeded.");
					item.picture = DecodeMap(data, "");
					bytes += data.size() + item.picture->rgba.size();
					int index = NextImage(model);
					surface.maps["metallicRoughness"].image = index;
					model.images[index] = std::move(data);
				}
				catch (const std::exception& e)
				{
					item.error = e.what();
				}
			}
		};

		void ReadScene(Materials& materials, const std::string& path)
		{
			auto& model = materials.asset.model;
			auto scene = AssimpUtilities::Import(path, [&](const std::string& name)
			{
				BackgroundJobManager::ThrowIfCancelled();
				auto relative = Native(name).lexically_normal();
				if (relative.has_root_path()) return fs::path{};
				if (relative != Native(path) && Extension(name) != ".mtl") return fs::path{};
				auto input = Utf8(relative);
				auto file = CheckedPath(materials.root, input);
				if (!fs::is_regular_file(file) || fs::file_size(file) > maxModelBytes) return fs::path{};
				if (relative != Native(path)) materials.Watch(input);
				return file;
			});
			BackgroundJobManager::ThrowIfCancelled();
			if (!scene->mRootNode) throw std::runtime_error("Missing scene root.");
			auto& rig = model.rig;
			rig = Animation::ImportRig(*scene, Utf8(CheckedPath(materials.root, path)));

			// ImportRig stores one skin per source mesh. Expand references in the
			// same depth-first order as the bones to retain every node instance.
			auto skins = std::move(rig.skins);
			rig.skins.clear();
			int nextNode = 0;
			size_t triangles = 0;
			auto visit = [&](auto& self, const aiNode& node) -> void
			{
				int bone = nextNode++;
				for (unsigned i = 0; i < node.mNumMeshes; ++i)
				{
					BackgroundJobManager::ThrowIfCancelled();
					unsigned index = node.mMeshes[i];
					auto* mesh = scene->mMeshes[index];
					if (!(mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) continue;
					triangles += mesh->mNumFaces;
					if (triangles > 1000000) throw std::runtime_error("Model exceeds the preview limit.");
					auto& skin = rig.skins.emplace_back(skins.at(index));
					skin.node = bone;
					auto& part = model.parts.emplace_back();
					part.name = mesh->mName.length ? mesh->mName.C_Str() : rig.bones.at(bone).name;
					part.mesh = MeshImporter::GenerateMesh(mesh, &skin, scene.get(), false);
					if (mesh->mMaterialIndex < scene->mNumMaterials)
					{
						part.sourceMaterial = int(mesh->mMaterialIndex);
						if (!model.materials.contains(part.sourceMaterial)) materials.Read(*scene, part.sourceMaterial);
						part.material = model.materials.at(part.sourceMaterial).name;
					}
				}
				for (unsigned i = 0; i < node.mNumChildren; ++i) self(self, *node.mChildren[i]);
			};
			visit(visit, *scene->mRootNode);
		}
	}

	std::string ResolveTexture(const fs::path& root, fs::path folder, const std::string& requested)
	{
		using namespace Ember;
		std::set<std::string> visited;
		auto find = [&](const fs::path& relative)
		{
			const auto name = Utf8(relative.lexically_normal());
			if (!visited.insert(LowerCase(name)).second) return std::string{};
			try
			{
				if (fs::is_regular_file(CheckedPath(root, name))) return name;
			}
			catch (const std::exception&)
			{
				// A stale authored path may point outside this Vault or at a link.
			}
			return std::string{};
		};
		auto path = Native(requested);
		if (!path.has_root_path())
		{
			auto exact = find(folder / path);
			if (!exact.empty()) return exact;
		}
		// A relocated pack often retains the last few directories of an author's
		// absolute texture path. Only probe local suffixes, never that absolute path.
		auto name = path.filename();
		if (!ValidFileName(Utf8(name))) return {};
		// Collection/Pack/Models and Pack/Models are both common. Probe a
		// bounded set of filenames, never walk an entire asset tree per map.
		if (folder == ".") folder.clear();
		fs::path pack;
		for (const auto& component : folder)
		{
			const auto key = LowerCase(Utf8(component));
			if (!pack.empty() && (key == "models" || key == "model" || key == "meshes" ||
				key == "mesh" || key == "geometry" || key == "fbx")) break;
			pack /= component;
			if (pack.has_parent_path()) break;
		}
		std::vector<fs::path> folders;
		for (int level = 0; level < 6; ++level)
		{
			folders.push_back(folder);
			if (folder.empty() || folder == pack) break;
			folder = folder.parent_path();
		}
		std::vector<fs::path> suffixes;
		fs::path suffix = name;
		for (auto parent = path.parent_path(); parent.has_filename() && suffixes.size() < 5; parent = parent.parent_path())
		{
			if (!ValidFileName(Utf8(parent.filename()))) break;
			suffix = parent.filename() / suffix;
			suffixes.push_back(suffix);
		}
		std::ranges::reverse(suffixes);
		for (const auto& candidate : suffixes)
		{
			std::string best;
			for (const auto& base : folders)
			{
				auto result = find(base / candidate);
				if (result.empty()) continue;
				if (!best.empty()) return {};
				best = std::move(result);
			}
			if (!best.empty()) return best;
		}
		std::string best;
		for (const auto& base : folders)
		{
			for (const auto& candidate : {name, "Textures" / name, "Texture" / name, "Images" / name})
			{
				auto result = find(base / candidate);
				if (result.empty()) continue;
				if (!best.empty()) return {};
				best = std::move(result);
			}
		}
		return best;
	}

	VaultModel LoadModel(const fs::path& root, const std::string& path)
	{
		VaultModel asset;
		try
		{
			BackgroundJobManager::ThrowIfCancelled();
			auto file = CheckedPath(root, path);
			if (fs::file_size(file) > maxModelBytes) throw std::runtime_error("Model is too large.");
			const std::string ext = Ember::Extension(path);
			if (ext == ".lsanim") asset.model.rig = Animation::ReadTake(Animation::Json::parse(GameFiles::Read(file)));
			else if (ext == ".skeleton")
			{
				asset.model.rig = Animation::Rig::Read(Animation::Json::parse(GameFiles::Read(file)).at("skeleton"));
			}
			else
			{
				Materials materials{asset, root, Ember::Native(path).parent_path()};
				if (ext == ".gltf" || ext == ".glb") materials.Gltf(file);
				else ReadScene(materials, path);
			}
			asset.missingTextures = MissingTextures(asset);
		}
		catch (const BackgroundJobCancelled&) { throw; }
		catch (const std::exception& e)
		{
			asset = {};
			asset.error = e.what();
		}
		return asset;
	}

	bool AssignTexture(VaultModel& asset, int material, const std::string& map,
		const fs::path& root, const std::string& path)
	{
		try
		{
			auto data = ReadTexture(root, path);
			ModelMap replacement;
			replacement.path = path;
			replacement.picture = DecodeMap(data, path);
			auto& model = asset.model;
			auto& surface = model.materials[material];
			if (!surface.pbr) surface.metallic = 0;
			if (map == "metallicRoughness" && !surface.maps.contains(map)) surface.metallic = 1;
			if (map == "emissionMap" && !surface.maps.contains(map)) surface.emission = float4(1, 1, 1, 1);
			if (map != "albedo") surface.pbr = true;
			auto& current = asset.textures[material][map];
			replacement.requested = current.requested;
			// A glTF image can belong to multiple materials or channels. Reuse its
			// storage only when replacing the last binding.
			auto& index = surface.maps[map].image;
			int references = 0;
			for (const auto& [id, other] : model.materials)
			{
				for (const auto& [slot, binding] : other.maps)
				{
					if (binding.image == index) ++references;
				}
			}
			if (index < 0 || references > 1) index = NextImage(model);
			model.images[index] = std::move(data);
			current = std::move(replacement);
			asset.missingTextures = MissingTextures(asset);
			return true;
		}
		catch (const std::exception&)
		{
			return false;
		}
	}
}
