#include "AnimationImport.h"
#include "Tools/NlohmannUtilities.h"
#include "GameConfig.h"
#include "Globals.h"
#include "ProjectCatalog.h"
#include <algorithm>
#include <charconv>
#include <set>
#include <filesystem>
#include <stdexcept>
#include <cstring>
#include <cmath>

namespace Animation
{
	namespace
	{
		namespace fs = std::filesystem;
		void Require(bool valid)
		{
			if (!valid)
				throw std::runtime_error("Invalid or unsupported glTF 2.0 data");
		}

		double FrameRate(const Json& item)
		{
			// glTF timestamps are seconds. Only use an explicit rate supplied by the exporter.
			const nlohmann::ordered_json::const_iterator extras = item.find("extras");
			if (extras == item.end() || !extras->is_object())
				return 0;
			for (const char* key : {"fps", "frameRate", "framesPerSecond"})
			{
				const nlohmann::ordered_json::const_iterator value = extras->find(key);
				if (value == extras->end() || !value->is_number())
					continue;
				const double rate = value->get<double>();
				if (std::isfinite(rate) && rate > 0)
					return rate;
			}
			return 0;
		}

		template<class T> T Number(std::string_view bytes, size_t offset)
		{
			Require(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset);
			T value;
			std::memcpy(&value, bytes.data() + offset, sizeof value);
			return value;
		}

		std::string UnescapeUri(const std::string& uri)
		{
			std::string result;
			for (size_t i = 0; i < uri.size(); ++i)
			{
				if (uri[i] != '%')
				{
					result.push_back(uri[i]);
					continue;
				}
				unsigned value = 0;
				const char* digits = uri.data() + i + 1;
				Require(i + 2 < uri.size() && std::from_chars(digits, digits + 2, value, 16).ptr == digits + 2);
				result.push_back(char(value));
				i += 2;
			}
			return result;
		}

		std::string ReadData(const fs::path& directory, const std::string& uri, const GltfReader& reader, int image = -1)
		{
			if (!uri.starts_with("data:"))
			{
				if (reader)
					return reader(UnescapeUri(uri), image);
				std::filesystem::path file = fs::weakly_canonical(directory / Projects::FromUtf8(UnescapeUri(uri)));
				std::filesystem::path relative = file.lexically_relative(fs::weakly_canonical(directory));
				Require(!relative.empty() && *relative.begin() != "..");
				return GameFiles::Read(file);
			}
			size_t begin = uri.find(";base64,");
			Require(begin != std::string::npos);
			constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			std::string result;
			uint32_t buffer = 0;
			int bits = 0;
			for (size_t i = begin + 8; i < uri.size() && uri[i] != '='; ++i)
			{
				size_t digit = alphabet.find(uri[i]);
				Require(digit < 64);
				buffer = (buffer << 6) | uint32_t(digit);
				bits += 6;
				if (bits >= 8)
				{
					bits -= 8;
					result.push_back(char((buffer >> bits) & 255));
				}
			}
			return result;
		}

		struct Values
		{
			std::string_view bytes;
			size_t count, stride, width, size;
			int type;
			bool normalized;

			float Get(size_t index, size_t component = 0) const
			{
				Require(index < count && component < width);
				size_t at = index * stride + component * size;
				switch (type)
				{
					case 5120:
						return std::max(-1.f, Number<int8_t>(bytes, at) / 127.f);
					case 5121:
						return Number<uint8_t>(bytes, at) / (normalized ? 255.f : 1.f);
					case 5122:
						return std::max(-1.f, Number<int16_t>(bytes, at) / 32767.f);
					case 5123:
						return Number<uint16_t>(bytes, at) / (normalized ? 65535.f : 1.f);
					case 5125:
						return float(Number<uint32_t>(bytes, at));
					default:
					{
						float value = Number<float>(bytes, at);
						Require(std::isfinite(value));
						return value;
					}
				}
			}

			float3 Vector(size_t i) const
			{
				return {Get(i), Get(i, 1), Get(i, 2)};
			}
		};

		struct Document
		{
			GltfReader reader;
			Json data;
			std::vector<std::string> buffers;
			mutable std::map<int, std::string> sparseBuffers;
			std::vector<int> nodes;
			fs::path directory;

			std::string_view View(int index) const
			{
				const nlohmann::ordered_json& view = data.at("bufferViews").at(index);
				std::string_view bytes = buffers.at(view.at("buffer").get<size_t>());
				uint64_t start = view.value("byteOffset", size_t(0));
				uint64_t length = view.at("byteLength").get<size_t>();
				Require(start <= bytes.size() && length <= bytes.size() - start);
				return bytes.substr(start, length);
			}

			Values Access(int index) const
			{
				const nlohmann::ordered_json& a = data.at("accessors").at(index);
				int view = a.value("bufferView", -1), type = a.at("componentType");
				Require((type >= 5120 && type <= 5123) || type == 5125 || type == 5126);
				size_t size = type < 5122 ? 1 : type < 5125 ? 2 : 4;
				static const std::map<std::string, size_t> widths = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
				uint64_t width = widths.at(a.at("type").get<std::string>());
				size_t count = a.at("count");
				size_t element = size * width;
				std::string_view bytes;
				size_t stride = element;
				Require(count > 0);
				if (view >= 0)
				{
					bytes = View(view).substr(a.value("byteOffset", size_t(0)));
					stride = data.at("bufferViews").at(view).value("byteStride", element);
					Require(stride >= element && bytes.size() >= element && count - 1 <= (bytes.size() - element) / stride);
				}
				if (a.contains("sparse") || view < 0)
				{
					Require(count <= (256u << 20) / element);
					std::string& dense = sparseBuffers[index];
					if (dense.empty())
					{
						dense.resize(count * element);
						if (view >= 0)
						{
							for (size_t i = 0; i < count; ++i)
								std::memcpy(dense.data() + i * element, bytes.data() + i * stride, element);
						}
						if (a.contains("sparse"))
						{
							const nlohmann::ordered_json& sparse = a.at("sparse");
							const nlohmann::ordered_json& indices = sparse.at("indices");
							const nlohmann::ordered_json& values = sparse.at("values");
							std::string_view ids = View(indices.at("bufferView")).substr(indices.value("byteOffset", size_t(0)));
							std::string_view changes = View(values.at("bufferView")).substr(values.value("byteOffset", size_t(0)));
							int format = indices.at("componentType");
							Require(format == 5121 || format == 5123 || format == 5125);
							size_t n = sparse.at("count");
							Require(n <= count && changes.size() >= n * element);
							size_t next = 0;
							for (size_t i = 0; i < n; ++i)
							{
								size_t id = format == 5121 ? Number<uint8_t>(ids, i)
									: format == 5123	   ? Number<uint16_t>(ids, i * 2)
														   : Number<uint32_t>(ids, i * 4);
								Require(id >= next && id < count);
								std::memcpy(dense.data() + id * element, changes.data() + i * element, element);
								next = id + 1;
							}
						}
					}
					stride = element;
					bytes = dense;
				}
				Require(stride >= size * width && count && size * width <= bytes.size());
				Require(count - 1 <= (bytes.size() - size * width) / stride);
				return {bytes, count, stride, width, size, type, a.value("normalized", false)};
			}

			static bool IsLayerExtension(std::string_view name)
			{
				return name == "KHR_materials_clearcoat" || name == "KHR_materials_transmission" || name == "KHR_materials_volume" ||
					name == "KHR_materials_ior" || name == "KHR_materials_sheen" || name == "KHR_materials_anisotropy";
			}

			// Optional material extensions may fall back to the core material. Required ones cannot.
			void CheckExtensions() const
			{
				for (const std::string name : data.value("extensionsRequired", std::vector<std::string>{}))
				{
					if (IsLayerExtension(name) || name == "KHR_materials_unlit" || name == "KHR_materials_emissive_strength" ||
						name == "KHR_texture_transform" || name == "KHR_lights_punctual")
					{
						continue;
					}
					throw std::runtime_error("Export the glTF file without " + name);
				}
			}

			void Load(const std::string& path)
			{
				directory = fs::absolute(Projects::FromUtf8(path)).parent_path();
				std::string bytes = GameFiles::Read(Projects::FromUtf8(path));
				std::string bin;
				if (bytes.starts_with("glTF"))
				{
					Require(Number<unsigned>(bytes, 4) == 2 && Number<unsigned>(bytes, 8) == bytes.size());
					for (size_t pos = 12; pos < bytes.size();)
					{
						unsigned size = Number<unsigned>(bytes, pos), tag = Number<unsigned>(bytes, pos + 4);
						pos += 8;
						Require(size <= bytes.size() - pos);
						std::string_view chunk = std::string_view(bytes).substr(pos, size);
						if (tag == 0x4e4f534a)
							data = Json::parse(chunk);
						if (tag == 0x004e4942)
							bin = chunk;
						pos += size;
					}
				}
				else
					data = Json::parse(bytes);
				Require(data.at("asset").at("version") == "2.0");
				CheckExtensions();
				for (nlohmann::ordered_json& b : data.at("buffers"))
				{
					buffers.push_back(b.contains("uri") ? ReadData(directory, b.at("uri"), reader) : std::move(bin));
					Require(buffers.back().size() >= b.at("byteLength").get<size_t>());
				}
			}

			void AddNode(Rig& rig, int index, int parent, int depth)
			{
				Require(depth < 512 && nodes.at(index) < 0);
				nlohmann::ordered_json& source = data.at("nodes").at(index);
				Pose p;
				auto vector = [](const Json& v)
				{
					return float3(v.at(0), v.at(1), v.at(2));
				};
				if (source.contains("matrix"))
				{
					float4x4 matrix;
					for (int i = 0; i < 16; ++i)
						matrix[i % 4][i / 4] = source.at("matrix").at(i);
					matrix.Decompose(p.position, p.rotation, p.scale);
				}
				else
				{
					if (source.contains("translation"))
						p.position = vector(source.at("translation"));
					if (source.contains("scale"))
						p.scale = vector(source.at("scale"));
					if (source.contains("rotation"))
					{
						nlohmann::ordered_json& q = source.at("rotation");
						p.rotation = Quat(q.at(0), q.at(1), q.at(2), q.at(3));
						Require(p.rotation.IsFinite() && p.rotation.LengthSq() > 1e-10f);
						p.rotation = p.rotation.Normalized();
					}
				}
				int bone = int(rig.bones.size());
				nodes[index] = bone;
				rig.bones.push_back({source.value("name", "Node" + std::to_string(index)), parent, p});
				for (int child : source.value("children", std::vector<int>{}))
					AddNode(rig, child, bone, depth + 1);
			}

			void Bind(Skin& skin, const Json& source, const Json& attributes)
			{
				const nlohmann::ordered_json& joints = source.at("joints");
				for (int index : joints)
					skin.joints.push_back({nodes.at(index)});
				if (source.contains("inverseBindMatrices"))
				{
					Animation::Values matrices = Access(source.at("inverseBindMatrices"));
					for (size_t i = 0; i < joints.size(); ++i)
					{
						for (int j = 0; j < 16; ++j)
							skin.joints[i].inverseBind[j % 4][j / 4] = matrices.Get(i, j);
					}
				}
				for (int group = 0; group < 2; ++group)
				{
					std::string suffix = std::to_string(group);
					if (!attributes.contains("JOINTS_" + suffix))
						break;
					Animation::Values ids = Access(attributes.at("JOINTS_" + suffix));
					Animation::Values weights = Access(attributes.at("WEIGHTS_" + suffix));
					Require(ids.type == 5121 || ids.type == 5123);
					Require(
						ids.width == 4 && weights.width == 4 && ids.count == skin.influences.size() && weights.count == skin.influences.size());
					for (size_t i = 0; i < skin.influences.size(); ++i)
					{
						for (int j = 0; j < 4; ++j)
						{
							uint32_t joint = uint32_t(ids.Get(i, j));
							Require(joint < skin.joints.size());
							skin.influences[i].Add(joint, weights.Get(i, j));
						}
					}
				}
				for (Animation::Influence& influence : skin.influences)
					influence.Normalize();
			}

			static std::string Target(const Json& mesh, size_t index)
			{
				if (mesh.contains("extras") && mesh.at("extras").contains("targetNames"))
					return mesh.at("extras").at("targetNames").at(index);
				return "Shape" + std::to_string(index);
			}

			void ReadMap(Model& model, Surface& surface, const Json& info, const std::string& slot)
			{
				const nlohmann::ordered_json& texture = data.at("textures").at(info.at("index").get<size_t>());
				if (!texture.contains("source"))
				{
					// An extension supplies the image, such as WebP or KTX2. Import the rest of the model.
					if (!reader)
						LOG(LOG_TYPE::ATTENTION, "%s uses an unsupported image format. Assign a texture in the material.", slot.c_str());
					return;
				}
				Animation::SurfaceMap& map = surface.maps[slot];
				if (slot != "albedo")
					surface.pbr = true;
				map.image = texture.at("source");
				Require(map.image >= 0);
				if (!model.images.contains(map.image))
				{
					const nlohmann::ordered_json& image = data.at("images").at(map.image);
					std::string bytes = image.contains("bufferView") ? std::string(View(image.at("bufferView")))
																	 : ReadData(directory, image.at("uri"), reader, map.image);
					Require(reader || bytes.starts_with("\x89PNG\r\n\x1a\n") || bytes.starts_with("\xff\xd8\xff"));
					model.images.emplace(map.image, std::move(bytes));
				}
				map.uv = info.value("texCoord", 0);
				if (info.contains("extensions") && info.at("extensions").contains("KHR_texture_transform"))
				{
					const nlohmann::ordered_json& transform = info.at("extensions").at("KHR_texture_transform");
					map.uv = transform.value("texCoord", map.uv);
					std::array<float, 2> offset = transform.value("offset", std::array<float, 2>{0, 0});
					std::array<float, 2> scale = transform.value("scale", std::array<float, 2>{1, 1});
					const float angle = transform.value("rotation", 0.f);
					// Convert the whole transform from glTF's top-left UV convention.
					map.rotation = -angle;
					map.transform = float4(scale[0], scale[1], offset[0] - sinf(angle) * scale[1], 1 - offset[1] - cosf(angle) * scale[1]);
					Require(map.transform.IsFinite());
					surface.pbr = true;
				}
				if (map.uv > 1 || map.uv < 0)
					throw std::runtime_error(slot + " requires an unsupported UV set");
				if (map.uv == 1)
					surface.pbr = true;
				if (texture.contains("sampler"))
				{
					const nlohmann::ordered_json& sampler = data.at("samplers").at(texture.at("sampler").get<size_t>());
					const int filter = sampler.value("minFilter", 9987);
					map.mipmaps = filter != 9728 && filter != 9729;
					map.nearest = sampler.value("magFilter", 9729) == 9728;
					auto wrap = [](int mode)
					{
						if (mode == 33071)
							return TextureWrap::Clamp;
						if (mode == 33648)
							return TextureWrap::Mirror;
						return TextureWrap::Repeat;
					};
					map.sampling.wrapU = wrap(sampler.value("wrapS", 10497));
					map.sampling.wrapV = wrap(sampler.value("wrapT", 10497));
					switch (filter)
					{
						case 9728:
						case 9984:
							map.sampling.minFilter = MinFilter::PointMipPoint;
							break;
						case 9985:
							map.sampling.minFilter = MinFilter::LinearMipPoint;
							break;
						case 9986:
							map.sampling.minFilter = MinFilter::PointMipLinear;
							break;
						default:
							map.sampling.minFilter = MinFilter::LinearMipLinear;
							break;
					}
				}
			}

			void ReadLayer(Model& model, Surface& surface, const std::string& name, const Json& value)
			{
				auto map = [&](const char* key, const char* slot)
				{
					if (value.contains(key))
						ReadMap(model, surface, value.at(key), slot);
				};
				auto factor = [&](const char* key)
				{
					const float result = value.value(key, 0.f);
					Require(result >= 0 && result <= 1);
					return result;
				};
				auto tint = [&](const char* key, float fallback)
				{
					const std::array<float, 3> rgb = value.value(key, std::array<float, 3>{fallback, fallback, fallback});
					for (float channel : rgb)
						Require(channel >= 0 && channel <= 1);
					return float3(rgb[0], rgb[1], rgb[2]);
				};
				if (!surface.layers)
					surface.layers.emplace();
				Animation::SurfaceLayers& layer = *surface.layers;
				surface.pbr = true;
				if (name == "KHR_materials_clearcoat")
				{
					layer.coat = factor("clearcoatFactor");
					layer.coatRoughness = factor("clearcoatRoughnessFactor");
					map("clearcoatTexture", "coatMap");
					map("clearcoatRoughnessTexture", "coatRoughnessMap");
					map("clearcoatNormalTexture", "coatNormalMap");
					if (value.contains("clearcoatNormalTexture"))
					{
						layer.coatNormalScale = value.at("clearcoatNormalTexture").value("scale", 1.f);
						Require(std::isfinite(layer.coatNormalScale));
					}
				}
				else if (name == "KHR_materials_transmission")
				{
					layer.transmission = factor("transmissionFactor");
					map("transmissionTexture", "transmissionMap");
				}
				else if (name == "KHR_materials_volume")
				{
					layer.thickness = value.value("thicknessFactor", 0.f);
					Require(std::isfinite(layer.thickness) && layer.thickness >= 0);
					layer.attenuationColor = tint("attenuationColor", 1);
					// glTF defaults to infinite attenuation distance. The shader uses zero to disable absorption.
					if (value.contains("attenuationDistance"))
					{
						layer.attenuationDistance = value.at("attenuationDistance").get<float>();
						Require(std::isfinite(layer.attenuationDistance) && layer.attenuationDistance > 0);
					}
					map("thicknessTexture", "thicknessMap");
				}
				else if (name == "KHR_materials_ior")
				{
					layer.ior = value.value("ior", 1.5f);
					Require(std::isfinite(layer.ior) && layer.ior >= 1);
				}
				else if (name == "KHR_materials_sheen")
				{
					layer.sheenColor = tint("sheenColorFactor", 0);
					layer.sheenRoughness = factor("sheenRoughnessFactor");
					map("sheenColorTexture", "sheenColorMap");
					map("sheenRoughnessTexture", "sheenRoughnessMap");
				}
				else if (name == "KHR_materials_anisotropy")
				{
					layer.anisotropy = factor("anisotropyStrength");
					layer.anisotropyRotation = value.value("anisotropyRotation", 0.f);
					Require(std::isfinite(layer.anisotropyRotation));
					map("anisotropyTexture", "anisotropyMap");
				}
			}

			void ReadSurface(Model& model, int index)
			{
				if (model.materials.contains(index))
					return;
				Animation::Surface& surface = model.materials[index];
				const nlohmann::ordered_json& source = data.at("materials").at(index);
				surface.name = source.value("name", "");
				surface.doubleSided = source.value("doubleSided", false);
				std::string alpha = source.value("alphaMode", "OPAQUE");
				Require(alpha == "OPAQUE" || alpha == "MASK" || alpha == "BLEND");
				surface.blend = alpha == "BLEND";
				if (alpha == "MASK")
				{
					surface.cutoff = source.value("alphaCutoff", .5f);
					surface.pbr = true;
				}
				if (source.contains("pbrMetallicRoughness"))
				{
					const nlohmann::ordered_json& pbr = source.at("pbrMetallicRoughness");
					std::array<float, 4> color = pbr.value("baseColorFactor", std::array<float, 4>{1, 1, 1, 1});
					surface.color = float4(color[0], color[1], color[2], color[3]);
					surface.metallic = pbr.value("metallicFactor", 1.f);
					surface.roughness = pbr.value("roughnessFactor", 1.f);
					if (pbr.contains("metallicFactor") || pbr.contains("roughnessFactor"))
						surface.pbr = true;
					if (pbr.contains("baseColorTexture"))
						ReadMap(model, surface, pbr.at("baseColorTexture"), "albedo");
					if (pbr.contains("metallicRoughnessTexture"))
					{
						ReadMap(model, surface, pbr.at("metallicRoughnessTexture"), "metallicRoughness");
					}
				}
				if (source.contains("normalTexture"))
				{
					const nlohmann::ordered_json& normal = source.at("normalTexture");
					ReadMap(model, surface, normal, "normalMap");
					surface.normalScale = normal.value("scale", 1.f);
				}
				if (source.contains("occlusionTexture"))
				{
					const nlohmann::ordered_json& occlusion = source.at("occlusionTexture");
					ReadMap(model, surface, occlusion, "occlusionMap");
					surface.occlusionStrength = occlusion.value("strength", 1.f);
				}
				if (source.contains("emissiveFactor") || source.contains("emissiveTexture"))
				{
					std::array<float, 3> emission = source.value("emissiveFactor", std::array<float, 3>{0, 0, 0});
					surface.emission = float4(emission[0], emission[1], emission[2], 1);
					surface.pbr = true;
					if (source.contains("emissiveTexture"))
						ReadMap(model, surface, source.at("emissiveTexture"), "emissionMap");
				}
				if (source.contains("extensions"))
				{
					for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : source.at("extensions").items())
					{
						const std::string& name = nameEntry.key();
						const nlohmann::ordered_json& value = nameEntry.value();
						if (name == "KHR_materials_unlit")
							surface.unlit = true;
						else if (name == "KHR_materials_emissive_strength")
						{
							surface.emission *= value.value("emissiveStrength", 1.f);
							surface.emission.w = 1.f;
						}
						else if (IsLayerExtension(name))
						{
							ReadLayer(model, surface, name, value);
						}
						else if (!reader)
							LOG(LOG_TYPE::ATTENTION, "Unsupported glTF material extension %s", name.c_str());
					}
				}
				if (surface.unlit)
					surface.pbr = false;
				Require(surface.color.IsFinite() && surface.emission.IsFinite() && surface.cutoff >= 0 && surface.metallic >= 0 &&
					surface.metallic <= 1 && surface.roughness >= 0 && surface.roughness <= 1 && std::isfinite(surface.normalScale) &&
					surface.occlusionStrength >= 0 && surface.occlusionStrength <= 1);
			}

			void Mesh(Model& result, int index)
			{
				nlohmann::ordered_json& node = data.at("nodes").at(index);
				nlohmann::ordered_json& src = data.at("meshes").at(node.at("mesh").get<size_t>());
				for (nlohmann::ordered_json& primitive : src.at("primitives"))
				{
					Require(primitive.value("mode", 4) == 4);
					Animation::Part& part = result.parts.emplace_back();
					part.name = src.value("name", result.rig.bones[nodes.at(index)].name);
					bool tangentUV1 = false;
					if (primitive.contains("material"))
					{
						part.sourceMaterial = primitive.at("material");
						ReadSurface(result, part.sourceMaterial);
						const std::map<std::string, Animation::SurfaceMap>& maps = result.materials.at(part.sourceMaterial).maps;
						for (const char* slot : {"normalMap", "coatNormalMap", "anisotropyMap"})
						{
							if (!maps.contains(slot))
								continue;
							tangentUV1 = maps.at(slot).uv == 1;
							break;
						}
					}
					Meshe& mesh = part.mesh;
					nlohmann::ordered_json& attrs = primitive.at("attributes");
					Animation::Values points = Access(attrs.at("POSITION"));
					Require(points.width == 3 && points.count <= UINT32_MAX);
					auto attribute = [&](const std::string& name, size_t width)
					{
						Animation::Values values = Access(attrs.at(name));
						if (values.count != points.count || values.width != width)
							throw std::runtime_error(part.name + " has mismatched " + name + " data");
						return values;
					};
					mesh.vertices.resize(points.count);
					for (size_t i = 0; i < points.count; ++i)
						mesh.vertices[i] = Vertex(points.Vector(i), float3::zero, float2(0, 0));
					if (attrs.contains("NORMAL"))
					{
						Animation::Values normals = attribute("NORMAL", 3);
						for (size_t i = 0; i < points.count; ++i)
							mesh.vertices[i].normal = normals.Vector(i);
					}
					if (attrs.contains("TEXCOORD_0"))
					{
						Animation::Values tex = attribute("TEXCOORD_0", 2);
						for (size_t i = 0; i < points.count; ++i)
							mesh.vertices[i].texCoords = float2(tex.Get(i), 1 - tex.Get(i, 1));
					}
					if (attrs.contains("TEXCOORD_1"))
					{
						Animation::Values tex = attribute("TEXCOORD_1", 2);
						for (size_t i = 0; i < points.count; ++i)
							mesh.vertices[i].uv1 = float2(tex.Get(i), 1 - tex.Get(i, 1));
					}
					if (attrs.contains("COLOR_0"))
					{
						Animation::Values colors = Access(attrs.at("COLOR_0"));
						Require(colors.count == points.count && (colors.width == 3 || colors.width == 4));
						for (size_t i = 0; i < points.count; ++i)
							mesh.vertices[i].color = float4(colors.Vector(i), colors.width == 4 ? colors.Get(i, 3) : 1.f);
					}
					if (attrs.contains("TANGENT"))
					{
						Animation::Values tangents = attribute("TANGENT", 4);
						for (size_t i = 0; i < points.count; ++i)
						{
							float sign = tangents.Get(i, 3);
							Require(sign == 1 || sign == -1);
							mesh.vertices[i].tangent = float4(tangents.Vector(i), sign);
						}
					}
					if (primitive.contains("indices"))
					{
						Animation::Values indices = Access(primitive.at("indices"));
						Require(indices.type == 5121 || indices.type == 5123 || indices.type == 5125);
						for (size_t i = 0; i < indices.count; ++i)
						{
							uint32_t v = indices.type == 5125 ? Number<uint32_t>(indices.bytes, i * indices.stride) : uint32_t(indices.Get(i));
							Require(v < points.count);
							mesh.indices.push_back(v);
						}
					}
					else
						for (size_t i = 0; i < points.count; ++i)
							mesh.indices.push_back(uint32_t(i));
					Require(!mesh.indices.empty() && mesh.indices.size() % 3 == 0);
					if (!attrs.contains("NORMAL"))
					{
						for (size_t i = 0; i < mesh.indices.size(); i += 3)
						{
							Vertex& a = mesh.vertices[mesh.indices[i]];
							Vertex& b = mesh.vertices[mesh.indices[i + 1]];
							Vertex& c = mesh.vertices[mesh.indices[i + 2]];
							float3 normal = (b.position - a.position).Cross(c.position - a.position);
							a.normal += normal;
							b.normal += normal;
							c.normal += normal;
						}
						for (Vertex& vertex : mesh.vertices)
						{
							if (vertex.normal.LengthSq() > 1e-12f)
								vertex.normal.Normalize();
						}
					}
					mesh.numFaces = unsigned(mesh.indices.size() / 3);
					mesh.localAABB.SetNegativeInfinity();
					for (Vertex& v : mesh.vertices)
						mesh.localAABB.Enclose(v.position);
					Animation::Skin& skin = result.rig.skins.emplace_back();
					skin.node = nodes.at(index);
					skin.influences.resize(points.count);
					if (node.contains("skin"))
						Bind(skin, data.at("skins").at(node.at("skin").get<size_t>()), attrs);
					if (primitive.contains("targets"))
					{
						size_t shape = 0;
						for (nlohmann::ordered_json& target : primitive.at("targets"))
						{
							std::vector<Animation::Delta>& deltas = skin.shapes[Target(src, shape++)];
							for (std::string key : {"POSITION", "NORMAL", "TANGENT"})
							{
								if (!target.contains(key))
									continue;
								Animation::Values delta = Access(target.at(key));
								Require(delta.count == points.count && delta.width == 3);
								for (size_t i = 0; i < points.count; ++i)
								{
									float3 v = delta.Vector(i);
									if (v.LengthSq() == 0)
										continue;
									Delta d{uint32_t(i), float3::zero, float3::zero};
									if (key == "POSITION")
										d.position = v;
									else if (key == "NORMAL")
										d.normal = v;
									else
										d.tangent = v;
									deltas.push_back(d);
								}
							}
						}
					}
					if (!attrs.contains("TANGENT") && attrs.contains(tangentUV1 ? "TEXCOORD_1" : "TEXCOORD_0"))
						GenerateTangents(mesh, &skin, true, tangentUV1, !reader);
				}
			}

			void Animate(Rig& rig, const Json& animation)
			{
				std::string base = animation.value("name", "");
				if (base.empty())
					base = "Clip" + std::to_string(rig.clips.size() + 1);
				std::string name = base;
				for (int i = 2; rig.Find(name); ++i)
					name = base + "." + std::to_string(i);
				Animation::Clip& clip = rig.clips.emplace_back();
				clip.name = name;
				clip.framesPerSecond = FrameRate(animation);
				if (!clip.framesPerSecond)
					clip.framesPerSecond = FrameRate(data.at("asset"));
				if (!clip.framesPerSecond)
					clip.framesPerSecond = FrameRate(data);
				std::map<int, size_t> tracks;
				std::set<std::pair<int, std::string>> channels;
				for (const nlohmann::ordered_json& channel : animation.at("channels"))
				{
					const nlohmann::ordered_json& target = channel.at("target");
					// Extensions animate other properties and leave out the node.
					if (!target.contains("node"))
						continue;
					int node = target.at("node");
					std::map<std::string, std::vector<Key<float>>> shapes;
					const nlohmann::ordered_json& sampler = animation.at("samplers").at(channel.at("sampler").get<size_t>());
					Animation::Values times = Access(sampler.at("input")), output = Access(sampler.at("output"));
					std::string interpolation = sampler.value("interpolation", "LINEAR");
					bool cubic = interpolation == "CUBICSPLINE";
					Require(cubic || interpolation == "LINEAR" || interpolation == "STEP");
					size_t factor = cubic ? 3 : 1;
					std::string field = target.at("path").get<std::string>();
					Require(channels.emplace(node, field).second);
					Require(times.width == 1 && times.type == 5126);
					Require(output.count % (times.count * factor) == 0);
					if (field == "weights")
						Require(output.width == 1);
					else
					{
						Require(field == "rotation" || field == "translation" || field == "scale");
						Require(output.count == times.count * factor && output.width == (field == "rotation" ? 4 : 3));
					}
					if (!tracks.contains(node))
					{
						tracks[node] = clip.tracks.size();
						clip.tracks.emplace_back().bone = nodes.at(node);
					}
					Animation::Track& t = clip.tracks.at(tracks.at(node));
					for (size_t i = 0; i < times.count; ++i)
					{
						float time = times.Get(i);
						Require(time >= 0 && (!i || time > times.Get(i - 1)));
						clip.length = std::max(clip.length, time);
						size_t v = i * factor + (cubic ? 1 : 0);
						auto add = [&]<class T>(std::vector<Key<T>>& keys, T value, size_t count = 1, size_t shape = 0)
						{
							Key<T>& key = keys.emplace_back(Key<T>{time, value});
							if (interpolation == "STEP")
								key.mode = Key<T>::Mode::Step;
							if (!cubic)
								return;
							key.mode = Key<T>::Mode::Curve;
							Require(output.width <= 4);
							for (size_t axis = 0; axis < output.width; ++axis)
							{
								key.in[axis] = output.Get((v - 1) * count + shape, axis);
								key.out[axis] = output.Get((v + 1) * count + shape, axis);
							}
						};
						if (field == "translation")
							add(t.positions, output.Vector(v));
						else if (field == "scale")
							add(t.scales, output.Vector(v));
						else if (field == "rotation")
						{
							Quat q = Quat(output.Get(v), output.Get(v, 1), output.Get(v, 2), output.Get(v, 3));
							Require(q.LengthSq() > 1e-10f);
							add(t.rotations, q.Normalized());
						}
						else if (field == "weights")
						{
							nlohmann::ordered_json& mesh = data.at("meshes").at(data.at("nodes").at(node).at("mesh").get<size_t>());
							size_t count = output.count / (times.count * factor);
							for (size_t j = 0; j < count; ++j)
								add(shapes[Target(mesh, j)], output.Get(v * count + j), count, j);
						}
					}
					// Separate face meshes share expressions by name. Keep the first curve.
					clip.shapes.merge(shapes);
				}
			}
		};
	}

	Model ReadGltf(const std::string& path, const GltfReader& reader)
	{
		Document document;
		document.reader = reader;
		document.Load(path);
		Model model;
		nlohmann::ordered_json& nodes = document.data.at("nodes");
		document.nodes.assign(nodes.size(), -1);
		std::vector<bool> child(nodes.size());
		for (nlohmann::ordered_json& node : nodes)
		{
			for (int i : node.value("children", std::vector<int>{}))
				child.at(i) = true;
		}
		for (int i = 0; i < int(nodes.size()); ++i)
		{
			if (!child[i])
				document.AddNode(model.rig, i, -1, 0);
		}
		Require(model.rig.bones.size() == nodes.size());
		for (int i = 0; i < int(nodes.size()); ++i)
		{
			if (nodes.at(i).contains("mesh"))
				document.Mesh(model, i);
		}
		if (document.data.contains("animations"))
		{
			for (nlohmann::ordered_json& animation : document.data.at("animations"))
				document.Animate(model.rig, animation);
		}
		std::set<int> joints;
		for (Animation::Skin& skin : model.rig.skins)
		{
			for (Animation::Joint& joint : skin.joints)
				joints.insert(joint.bone);
		}
		std::set<std::string> unique;
		for (bool joint : {true, false})
		{
			for (int i = 0; i < int(model.rig.bones.size()); ++i)
			{
				if (joints.contains(i) != joint)
					continue;
				std::string& name = model.rig.bones[i].name;
				std::string base = name;
				for (int j = 2; !unique.insert(name).second; ++j)
					name = base + "." + std::to_string(j);
			}
		}
		MirrorX(model.rig);
		for (Part& part : model.parts)
			MirrorX(part.mesh);
		return model;
	}
}
