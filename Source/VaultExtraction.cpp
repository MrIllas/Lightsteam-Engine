#define NOMINMAX
#include "VaultExtraction.h"
#include "VaultModel.h"
#include "AnimationEdit.h"
#include "AssetVault.h"
#include "GameConfig.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace AssetVault
{
	namespace
	{
		void Append(std::string& data, uint32_t value)
		{
			data.append(reinterpret_cast<const char*>(&value), sizeof(value));
		}

		void Align(std::string& data, char fill = '\0')
		{
			while (data.size() % 4)
				data.push_back(fill);
		}

		std::string Glb(const Json& document, std::string_view chunks)
		{
			std::string header = document.dump();
			Align(header, ' ');
			const size_t size = 20 + header.size() + chunks.size();
			if (size > 0x7fffffff)
				throw std::runtime_error("This model exceeds the Library size limit.");
			std::string output("glTF");
			output.reserve(size);
			Append(output, 2);
			Append(output, uint32_t(size));
			Append(output, uint32_t(header.size()));
			Append(output, 0x4e4f534a);
			output += header;
			output += chunks;
			return output;
		}

		// A glTF URI is relative to the file, including when a whole folder was selected.
		fs::path RelativeUri(const std::string& uri)
		{
			std::string file;
			for (size_t i = 0; i < uri.size(); ++i)
			{
				if (uri[i] == '%')
				{
					const char* start = uri.data() + i + 1;
					unsigned digit = 0;
					if (i + 2 >= uri.size() || std::from_chars(start, start + 2, digit, 16).ptr != start + 2)
						throw std::runtime_error("Invalid glTF file reference.");
					file.push_back(char(digit));
					i += 2;
				}
				else
					file.push_back(uri[i]);
			}
			return Ember::Native(file);
		}

		int Wrap(TextureWrap wrap)
		{
			if (wrap == TextureWrap::Clamp)
				return 33071;
			if (wrap == TextureWrap::Mirror)
				return 33648;
			return 10497;
		}

		int Filter(const Animation::SurfaceMap& map)
		{
			if (!map.mipmaps)
				return map.nearest ? 9728 : 9729;
			switch (map.sampling.minFilter)
			{
				case MinFilter::PointMipPoint:
					return 9984;
				case MinFilter::LinearMipPoint:
					return 9985;
				case MinFilter::PointMipLinear:
					return 9986;
				case MinFilter::LinearMipLinear:
					return 9987;
				default:
					return map.nearest ? 9984 : 9987;
			}
		}

		Json Vector(const float3& vector)
		{
			return {vector.x, vector.y, vector.z};
		}

		// Only the selected geometry is written. Keep the rig hierarchy so a separate
		// animation can still target the original node names and local transforms.
		struct ModelWriter
		{
			const VaultModel& source;
			Json data;
			std::map<int, size_t> images, materials;
			std::set<std::string> extensions;
			std::string binary;

			size_t View(std::string_view bytes)
			{
				Align(binary);
				nlohmann::json& views = data["bufferViews"];
				views.push_back({{"buffer", 0}, {"byteOffset", binary.size()}, {"byteLength", bytes.size()}});
				binary += bytes;
				return views.size() - 1;
			}

			template<class T> size_t Access(const std::vector<T>& values, const char* type, int component = 5126)
			{
				std::string_view bytes = std::string_view(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
				nlohmann::json& accessors = data["accessors"];
				accessors.push_back({{"bufferView", View(bytes)}, {"componentType", component}, {"type", type}, {"count", values.size()}});
				return accessors.size() - 1;
			}

			size_t Image(int image, const std::string& path)
			{
				if (images.contains(image))
					return images.at(image);
				const std::string& raw = source.model.images.at(image);
				const bool jpeg = raw.starts_with("\xff\xd8\xff");
				const size_t view =
					jpeg || raw.starts_with("\x89PNG\r\n\x1a\n") ? View(raw) : View(Ember::DecodeTexture(raw, path, 16384).Png());
				const size_t index = data["images"].size();
				data["images"].push_back({{"bufferView", view}, {"mimeType", jpeg ? "image/jpeg" : "image/png"}});
				images[image] = index;
				return index;
			}

			Json Texture(const Animation::SurfaceMap& map, const std::string& path)
			{
				const size_t image = Image(map.image, path);
				size_t sampler = data["samplers"].size();
				data["samplers"].push_back({{"wrapS", Wrap(map.sampling.wrapU)}, {"wrapT", Wrap(map.sampling.wrapV)},
					{"magFilter", map.nearest ? 9728 : 9729}, {"minFilter", Filter(map)}});
				Json info = {{"index", data["textures"].size()}, {"texCoord", map.uv}};
				data["textures"].push_back({{"source", image}, {"sampler", sampler}});
				const float4& t = map.transform;
				if (t.x != 1 || t.y != 1 || t.z != 0 || t.w != 0 || map.rotation != 0)
				{
					extensions.insert("KHR_texture_transform");
					const float angle = -map.rotation;
					info["extensions"]["KHR_texture_transform"] = {
						{"scale", {t.x, t.y}}, {"rotation", angle}, {"offset", {t.z + sinf(angle) * t.y, 1 - t.w - cosf(angle) * t.y}}};
				}
				return info;
			}

			size_t Material(int index)
			{
				if (materials.contains(index))
					return materials.at(index);
				const Animation::Surface& surface = source.model.materials.at(index);
				const float4& color = surface.color;
				Json material = {{"name", surface.name}, {"doubleSided", surface.doubleSided}};
				nlohmann::json& pbr = material["pbrMetallicRoughness"];
				pbr["baseColorFactor"] = {color.x, color.y, color.z, color.w};
				pbr["metallicFactor"] = surface.metallic;
				pbr["roughnessFactor"] = surface.roughness;
				if (surface.blend)
					material["alphaMode"] = "BLEND";
				else if (surface.cutoff > 0)
				{
					material["alphaMode"] = "MASK";
					material["alphaCutoff"] = surface.cutoff;
				}
				auto layer = [&](const std::string& name, const Json& values)
				{
					extensions.insert(name);
					material["extensions"][name] = values;
				};
				if (surface.unlit)
					layer("KHR_materials_unlit", Json::object());
				const float4& emission = surface.emission;
				const float strength = std::max({1.f, emission.x, emission.y, emission.z});
				if (strength > 1)
					layer("KHR_materials_emissive_strength", {{"emissiveStrength", strength}});
				if (emission.x || emission.y || emission.z)
					material["emissiveFactor"] = {emission.x / strength, emission.y / strength, emission.z / strength};

				auto bind = [&](const std::string& slot, Json& owner, const char* key)
				{
					if (!surface.maps.contains(slot))
						return;
					const Animation::SurfaceMap& map = surface.maps.at(slot);
					if (!source.model.images.contains(map.image) || source.model.images.at(map.image).empty())
						return;
					std::string path;
					if (source.textures.contains(index) && source.textures.at(index).contains(slot))
					{
						const AssetVault::ModelMap& texture = source.textures.at(index).at(slot);
						if (!texture.error.empty())
							return;
						path = texture.path.empty() ? texture.requested : texture.path;
					}
					owner[key] = Texture(map, path);
				};
				bind("albedo", pbr, "baseColorTexture");
				bind("metallicRoughness", pbr, "metallicRoughnessTexture");
				bind("normalMap", material, "normalTexture");
				bind("occlusionMap", material, "occlusionTexture");
				bind("emissionMap", material, "emissiveTexture");
				if (material.contains("normalTexture"))
					material["normalTexture"]["scale"] = surface.normalScale;
				if (material.contains("occlusionTexture"))
					material["occlusionTexture"]["strength"] = surface.occlusionStrength;
				if (surface.layers)
				{
					const Animation::SurfaceLayers& l = *surface.layers;
					Json coat = {{"clearcoatFactor", l.coat}, {"clearcoatRoughnessFactor", l.coatRoughness}};
					bind("coatMap", coat, "clearcoatTexture");
					bind("coatRoughnessMap", coat, "clearcoatRoughnessTexture");
					bind("coatNormalMap", coat, "clearcoatNormalTexture");
					if (coat.contains("clearcoatNormalTexture"))
						coat["clearcoatNormalTexture"]["scale"] = l.coatNormalScale;
					if (l.coat || coat.size() > 2)
						layer("KHR_materials_clearcoat", coat);
					Json sheen = {{"sheenColorFactor", Vector(l.sheenColor)}, {"sheenRoughnessFactor", l.sheenRoughness}};
					bind("sheenColorMap", sheen, "sheenColorTexture");
					bind("sheenRoughnessMap", sheen, "sheenRoughnessTexture");
					if (l.sheenColor.LengthSq() || sheen.size() > 2)
						layer("KHR_materials_sheen", sheen);
					Json transmission = {{"transmissionFactor", l.transmission}};
					bind("transmissionMap", transmission, "transmissionTexture");
					if (l.transmission || transmission.size() > 1)
						layer("KHR_materials_transmission", transmission);
					if (l.ior != 1.5f)
						layer("KHR_materials_ior", {{"ior", l.ior}});
					Json volume = {{"thicknessFactor", l.thickness}, {"attenuationColor", Vector(l.attenuationColor)}};
					bind("thicknessMap", volume, "thicknessTexture");
					if (l.attenuationDistance > 0)
						volume["attenuationDistance"] = l.attenuationDistance;
					if (l.thickness || volume.size() > 2)
						layer("KHR_materials_volume", volume);
					Json direction = {{"anisotropyStrength", l.anisotropy}, {"anisotropyRotation", l.anisotropyRotation}};
					bind("anisotropyMap", direction, "anisotropyTexture");
					if (l.anisotropy || direction.size() > 2)
						layer("KHR_materials_anisotropy", direction);
				}
				const size_t slot = data["materials"].size();
				data["materials"].push_back(std::move(material));
				materials[index] = slot;
				return slot;
			}

			size_t Bind(const Animation::Skin& skin, Json& attributes, size_t count)
			{
				if (skin.influences.size() != count || skin.joints.size() > 65536)
					throw std::runtime_error("Invalid skin for the selected mesh.");
				Json joints = Json::array();
				std::vector<std::array<float, 16>> matrices;
				for (const Animation::Joint& joint : skin.joints)
				{
					joints.push_back(joint.bone);
					std::array<float, 16>& matrix = matrices.emplace_back();
					for (int i = 0; i < 16; ++i)
						matrix[i] = joint.inverseBind[i % 4][i / 4];
				}
				for (int group = 0; group < 2; ++group)
				{
					std::vector<std::array<uint16_t, 4>> indices(count);
					std::vector<std::array<float, 4>> weights(count);
					bool used = false;
					for (size_t i = 0; i < count; ++i)
					{
						const Animation::Influence& influence = skin.influences[i];
						for (int k = 0; k < 4; ++k)
						{
							const int j = group * 4 + k;
							if (influence.weights[j] == 0)
								continue;
							if (influence.joints[j] >= skin.joints.size())
								throw std::runtime_error("Invalid skin joint.");
							indices[i][k] = uint16_t(influence.joints[j]);
							weights[i][k] = influence.weights[j];
							used = true;
						}
					}
					if (group && !used)
						break;
					attributes["JOINTS_" + std::to_string(group)] = Access(indices, "VEC4", 5123);
					attributes["WEIGHTS_" + std::to_string(group)] = Access(weights, "VEC4");
				}
				const size_t matricesIndex = Access(matrices, "MAT4");
				data["skins"].push_back({{"joints", std::move(joints)}, {"inverseBindMatrices", matricesIndex}});
				return data["skins"].size() - 1;
			}

			void Shapes(const Animation::Skin& skin, Json& mesh, Json& primitive, size_t count)
			{
				for (const std::pair<const std::string, std::vector<Animation::Delta>>& nameEntry : skin.shapes)
				{
					const std::string& name = nameEntry.first;
					const std::vector<Animation::Delta>& deltas = nameEntry.second;
					mesh["extras"]["targetNames"].push_back(name);
					Json target;
					auto write = [&](const char* key, float3 Animation::Delta::* field)
					{
						std::vector<std::array<float, 3>> values(count);
						bool used = false;
						for (const Animation::Delta& delta : deltas)
						{
							const float3& v = delta.*field;
							if (v.LengthSq() == 0)
								continue;
							values.at(delta.vertex) = {v.x, v.y, v.z};
							used = true;
						}
						if (used || field == &Animation::Delta::position)
							target[key] = Access(values, "VEC3");
					};
					write("POSITION", &Animation::Delta::position);
					write("NORMAL", &Animation::Delta::normal);
					write("TANGENT", &Animation::Delta::tangent);
					primitive["targets"].push_back(std::move(target));
				}
			}

			void Mesh(size_t index)
			{
				const Animation::Part& part = source.model.parts.at(index);
				const Animation::Skin& skin = source.model.rig.skins.at(index);
				const std::vector<Vertex>& vertices = part.mesh.vertices;
				if (vertices.empty() || part.mesh.indices.empty())
					throw std::runtime_error("Selected mesh is empty.");
				Json primitive;
				Json mesh = {{"name", part.name}};
				nlohmann::json& attributes = primitive["attributes"];
				auto write = [&]<class Read>(const char* name, const char* type, Read read)
				{
					std::vector<decltype(read(vertices.front()))> values;
					values.reserve(vertices.size());
					for (const Vertex& vertex : vertices)
						values.push_back(read(vertex));
					attributes[name] = Access(values, type);
				};
				write("POSITION", "VEC3", [](const Vertex& v)
				{
					return std::array{v.position.x, v.position.y, v.position.z};
				});
				nlohmann::json& position = data["accessors"].back();
				AABB bounds;
				bounds.SetNegativeInfinity();
				for (const Vertex& vertex : vertices)
					bounds.Enclose(vertex.position);
				position["min"] = Vector(bounds.minPoint);
				position["max"] = Vector(bounds.maxPoint);
				write("NORMAL", "VEC3", [](const Vertex& v)
				{
					return std::array{v.normal.x, v.normal.y, v.normal.z};
				});
				write("TEXCOORD_0", "VEC2", [](const Vertex& v)
				{
					return std::array{v.texCoords.x, 1.f - v.texCoords.y};
				});
				write("TEXCOORD_1", "VEC2", [](const Vertex& v)
				{
					return std::array{v.uv1.x, 1.f - v.uv1.y};
				});
				write("COLOR_0", "VEC4", [](const Vertex& v)
				{
					return std::array{v.color.x, v.color.y, v.color.z, v.color.w};
				});
				write("TANGENT", "VEC4", [](const Vertex& v)
				{
					return std::array{v.tangent.x, v.tangent.y, v.tangent.z, v.tangent.w < 0 ? -1.f : 1.f};
				});
				primitive["indices"] = Access(part.mesh.indices, "SCALAR", 5125);
				if (source.model.materials.contains(part.sourceMaterial))
					primitive["material"] = Material(part.sourceMaterial);
				Shapes(skin, mesh, primitive, vertices.size());
				nlohmann::json& nodes = data["nodes"];
				size_t node = skin.node;
				if (nodes.at(node).contains("mesh"))
				{
					node = nodes.size();
					nodes.at(skin.node)["children"].push_back(node);
					nodes.push_back({{"name", part.name}});
				}
				if (!skin.joints.empty())
					nodes[node]["skin"] = Bind(skin, attributes, vertices.size());
				mesh["primitives"].push_back(std::move(primitive));
				nodes[node]["mesh"] = data["meshes"].size();
				data["meshes"].push_back(std::move(mesh));
			}

			std::string Write(const Extraction& options)
			{
				const Animation::Model& model = source.model;
				if (model.parts.empty() || model.parts.size() != model.rig.skins.size())
					throw std::runtime_error("No mesh available for extraction.");
				data["asset"] = {{"version", "2.0"}, {"generator", "Lightsteam Vault"}};
				data["scene"] = 0;
				Json roots = Json::array();
				for (const Animation::Bone& bone : model.rig.bones)
				{
					const Animation::Pose& rest = bone.rest;
					const Quat& q = rest.rotation;
					nlohmann::json& nodes = data["nodes"];
					if (bone.parent < 0)
						roots.push_back(nodes.size());
					else
						nodes.at(bone.parent)["children"].push_back(nodes.size());
					nodes.push_back({{"name", bone.name}, {"translation", Vector(rest.position)}, {"rotation", {q.x, q.y, q.z, q.w}},
						{"scale", Vector(rest.scale)}});
				}
				data["scenes"].push_back({{"nodes", std::move(roots)}});
				if (options.mode == ExtractMode::Objects)
				{
					const std::set<size_t> parts(options.parts.begin(), options.parts.end());
					if (parts.empty() || *parts.rbegin() >= model.parts.size())
						throw std::runtime_error("Select at least one valid object.");
					for (const uint64_t index : parts)
						Mesh(index);
				}
				else
				{
					for (size_t i = 0; i < model.parts.size(); ++i)
						Mesh(i);
				}
				if (!extensions.empty())
					data["extensionsUsed"] = extensions;
				Align(binary);
				data["buffers"].push_back({{"byteLength", binary.size()}});
				std::string chunk;
				Append(chunk, uint32_t(binary.size()));
				Append(chunk, 0x004e4942);
				binary.insert(0, chunk);
				return Glb(data, binary);
			}
		};
	}

	std::string Extract(const VaultModel& source, const Extraction& options)
	{
		if (!source.error.empty())
			throw std::runtime_error(source.error);
		if (options.mode == ExtractMode::Model || options.mode == ExtractMode::Objects)
		{
			// glTF is right-handed.
			VaultModel converted = source;
			Animation::MirrorX(converted.model.rig);
			for (Animation::Part& part : converted.model.parts)
				Animation::MirrorX(part.mesh);
			return ModelWriter{converted}.Write(options);
		}
		const Animation::Rig& rig = source.model.rig;
		if (rig.bones.empty())
			throw std::runtime_error("No skeleton available for extraction.");
		Animation::Rig result;
		result.bones = rig.bones;
		if (options.mode == ExtractMode::Skeleton)
			return Animation::Json{{"skeleton", result.Write()}}.dump(4);
		if (options.mode != ExtractMode::Clip)
			throw std::runtime_error("Choose one clip, model or skeleton to extract.");
		const Animation::Clip* clip = rig.Find(options.clip);
		if (!clip)
			throw std::runtime_error("Animation clip not found: " + options.clip);
		return Animation::WriteTake(rig.bones, *clip).dump(4);
	}

	std::string GltfInputs(const fs::path& root, const fs::path& source, std::map<std::string, std::string>& inputs, bool pack)
	{
		const std::string bytes = GameFiles::Read(source);
		const bool glb = bytes.starts_with("glTF");
		std::string_view header = bytes, chunks;
		if (glb)
		{
			if (bytes.size() < 20 || bytes.compare(16, 4, "JSON") != 0)
				throw std::runtime_error("Invalid GLB header.");
			uint32_t size;
			std::memcpy(&size, bytes.data() + 12, 4);
			if (size > bytes.size() - 20)
				throw std::runtime_error("Invalid GLB document length.");
			chunks = header.substr(20 + size);
			header = header.substr(20, size);
		}
		nlohmann::json document = Json::parse(header);
		for (std::string section : {"buffers", "images"})
		{
			if (!document.contains(section))
				continue;
			for (nlohmann::json& item : document.at(section))
			{
				const std::string uri = item.value("uri", "");
				if (uri.empty() || uri.starts_with("data:"))
					continue;
				const std::filesystem::path relative = RelativeUri(uri);
				if (relative.has_root_path())
					throw std::runtime_error("Expected a relative glTF file reference.");
				const std::filesystem::path folder = source.parent_path().lexically_relative(root);
				const std::filesystem::path path = CheckedPath(root, Ember::Utf8((folder / relative).lexically_normal()));
				const std::string key = Ember::Utf8(path);
				const std::string ext = Ember::Extension(key);
				if (section == "images" ? (!Ember::ImageFile(key) && ext != ".psd") : (ext != ".bin" && ext != ".buffer"))
					throw std::runtime_error("Unsupported glTF reference: " + uri);
				inputs[key] = Version(path);
				if (!pack)
					continue;
				std::string raw = GameFiles::Read(path);
				std::string mime = "application/octet-stream";
				if (section == "images")
				{
					const bool jpeg = raw.starts_with("\xff\xd8\xff");
					if (!jpeg && !raw.starts_with("\x89PNG\r\n\x1a\n"))
						raw = Ember::DecodeTexture(raw, key, 16384).Png();
					mime = jpeg ? "image/jpeg" : "image/png";
				}
				item["uri"] = "data:" + mime + ";base64," + Ember::Base64(raw);
			}
		}
		if (!pack || inputs.empty())
			return {};
		return glb ? Glb(document, chunks) : document.dump();
	}
}
