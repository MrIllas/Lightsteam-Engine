#define NOMINMAX
#include "VaultModelIndex.h"
#include "GameConfig.h"
#include "Tools/AssimpUtilities.h"
#include <assimp/scene.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace AssetVault
{
	namespace
	{
		constexpr unsigned cacheVersion = 2;
		constexpr size_t maxDocument = 64 * 1024 * 1024;
		constexpr size_t maxClips = 4096;
		constexpr size_t maxJoints = 4096;

		void Require(bool valid)
		{
			if (!valid)
				throw std::runtime_error("Invalid model metadata.");
		}

		struct Contents
		{
			Paths clips, joints;
			bool mesh = false;
			bool skin = false;

			void AddTake(std::string name)
			{
				// Match Animation::ImportRig, including the suffix for duplicate names.
				Require(clips.size() < maxClips && name.size() <= 4096);
				name.erase(0, name.rfind('|') + 1);
				if (name.empty())
					name = "Clip";
				if (std::ranges::contains(clips, name))
					name += "." + std::to_string(clips.size());
				clips.push_back(std::move(name));
			}
		};

		// The importer binds each skin cluster to its connected model, even for an unweighted joint.
		// Cluster names are often empty, and a LimbNode can be a helper outside the skin.
		struct SkinLinks
		{
			std::unordered_map<uint64_t, std::string> models;
			std::set<uint64_t> clusters;
			std::set<std::string> names;

			void Connect(uint64_t model, uint64_t cluster)
			{
				if (!clusters.contains(cluster))
					return;
				std::unordered_map<uint64_t, std::string>::iterator found = models.find(model);
				if (found == models.end() || found->second.empty())
					return;
				names.insert(found->second);
				clusters.erase(cluster);
			}

			Paths Joints() const
			{
				if (!clusters.empty() || names.size() > maxJoints)
					return {};
				return Paths(names.begin(), names.end());
			}
		};

		std::string ReadText(std::ifstream& stream, uint64_t bytes)
		{
			Require(bytes <= maxDocument);
			std::string text(size_t(bytes), '\0');
			Require(bool(stream.read(text.data(), text.size())));
			return text;
		}

		template<typename T> T Number(std::string_view bytes, size_t offset)
		{
			Require(offset <= bytes.size() && bytes.size() - offset >= sizeof(T));
			T value;
			std::memcpy(&value, bytes.data() + offset, sizeof(value));
			return value;
		}

		// FBX offsets are absolute. Walk only the headers and skip vertex, index and curve arrays.
		class BinaryFbx
		{
		public:
			BinaryFbx(std::ifstream& stream, uint64_t size, uint32_t version) : input(stream), length(size), width(version >= 7500 ? 8 : 4)
			{
			}

			Contents Inspect()
			{
				Node objects, definitions, takes, connections;
				uint64_t offset = 27;
				Node node;
				while (Next(offset, length, node))
				{
					if (node.name == "Objects")
						objects = node;
					if (node.name == "Definitions")
						definitions = node;
					if (node.name == "Takes")
						takes = node;
					if (node.name == "Connections")
						connections = node;
				}
				Require(objects.children < objects.end);
				Contents result;
				unsigned stacks = 0, models = 0, deformers = 0;
				bool curves = false;
				offset = definitions.children;
				while (Next(offset, definitions.end, node))
				{
					if (node.name != "ObjectType")
						continue;
					std::string type = String(Properties(node));
					uint64_t child = node.children;
					Node count;
					if (!Next(child, node.end, count) || count.name != "Count")
						continue;
					std::string_view value = Properties(count);
					Require(value.starts_with('I'));
					unsigned int amount = Number<uint32_t>(value, 1);
					if (type == "Geometry")
						result.mesh = amount > 0;
					if (type == "Model")
						models = amount;
					if (type == "Deformer")
						deformers = amount;
					if (type == "AnimationStack")
						stacks = amount;
					if (type == "AnimationCurve")
						curves = amount > 0;
				}

				result.skin = deformers > 0;
				// Ignore empty takes. Rigid props sometimes have a single key at the bind pose.
				if (!definitions.end || (!result.mesh && !stacks) || (curves && stacks && result.mesh && !result.skin))
					result = InspectObjects(objects);
				else if (curves && stacks)
				{
					offset = takes.children;
					while (Next(offset, takes.end, node))
					{
						if (node.name == "Take")
							result.AddTake(String(Properties(node)));
					}
					if (result.clips.size() != stacks)
						result = InspectObjects(objects);
				}
				if (result.mesh && result.skin && connections.end)
					result.joints = InspectJoints(objects, connections, models, deformers);
				return result;
			}

		private:
			struct Node
			{
				std::string name;
				uint64_t data = 0, children = 0, end = 0;
			};

			std::ifstream& input;
			uint64_t length;
			size_t width;
			std::array<char, 8192> block;
			uint64_t start = 0, stop = 0;

			std::string_view Read(uint64_t position, size_t size)
			{
				Require(position <= length && size <= length - position && size <= block.size());
				if (position < start || position + size > stop)
				{
					BackgroundJobManager::ThrowIfCancelled();
					start = position;
					stop = position + std::min<uint64_t>(length - position, block.size());
					Require(bool(input.seekg(position).read(block.data(), stop - start)));
				}
				return {block.data() + (position - start), size};
			}

			bool Next(uint64_t& offset, uint64_t limit, Node& node)
			{
				if (offset == limit)
					return false;
				const size_t header = 3 * width + 1;
				std::string_view bytes = Read(offset, header);
				node.end = width == 8 ? Number<uint64_t>(bytes, 0) : Number<uint32_t>(bytes, 0);
				if (!node.end)
					return false;
				uint64_t size = width == 8 ? Number<uint64_t>(bytes, 16) : Number<uint32_t>(bytes, 8);
				const unsigned char count = static_cast<uint8_t>(bytes.back());
				node.data = offset + header + count;
				Require(node.data <= node.end && node.end <= limit && size <= node.end - node.data);
				node.name = Read(offset + header, count);
				node.children = node.data + size;
				offset = node.end;
				return true;
			}

			std::string_view Properties(const Node& node)
			{
				return Read(node.data, node.children - node.data);
			}

			static std::string String(std::string_view data)
			{
				Require(data.starts_with('S'));
				unsigned int size = Number<uint32_t>(data, 1);
				Require(size <= data.size() - 5);
				std::string_view value = data.substr(5, size);
				return std::string(value.substr(0, value.find('\0')));
			}

			static std::string_view ObjectName(std::string_view data)
			{
				Require(data.size() >= 9 && data.starts_with('L'));
				return data.substr(9);
			}

			static std::string ObjectType(std::string_view name)
			{
				return String(name.substr(5ull + Number<uint32_t>(name, 1)));
			}

			Paths InspectJoints(const Node& objects, const Node& connections, unsigned models, unsigned deformers)
			{
				SkinLinks links;
				uint64_t offset = objects.children;
				Node node;
				size_t seen = 0;
				while (Next(offset, objects.end, node))
				{
					if (node.name != "Model" && node.name != "Deformer")
						continue;
					std::string_view data = Properties(node);
					uint64_t id = Number<uint64_t>(data, 1);
					std::string_view name = ObjectName(data);
					if (node.name == "Model")
						links.models.emplace(id, String(name));
					else if (ObjectType(name) == "Cluster")
						links.clusters.insert(id);
					if (++seen > 65536)
						return {};
					// Animation arrays often follow all the models and skin objects.
					if (models && deformers && seen == uint64_t(models) + deformers)
						break;
				}
				offset = connections.children;
				while (!links.clusters.empty() && Next(offset, connections.end, node))
				{
					if (node.name != "C")
						continue;
					std::string_view data = Properties(node);
					if (data.size() != 25 || data.substr(5, 2) != "OO" || data[7] != 'L' || data[16] != 'L')
						continue;
					links.Connect(Number<uint64_t>(data, 8), Number<uint64_t>(data, 17));
				}
				return links.Joints();
			}

			bool HasMotion(const Node& curve)
			{
				uint64_t offset = curve.children;
				Node key;
				while (Next(offset, curve.end, key))
				{
					if (key.name != "KeyTime" || key.children - key.data < 5)
						continue;
					std::string_view times = Read(key.data, 5);
					return times.starts_with('l') && Number<uint32_t>(times, 1) > 1;
				}
				return false;
			}

			Contents InspectObjects(const Node& objects)
			{
				Contents result;
				bool curves = false;
				uint64_t offset = objects.children;
				Node node;
				while (Next(offset, objects.end, node))
				{
					if (!curves && node.name == "AnimationCurve")
						curves = HasMotion(node);
					if (node.name != "Geometry" && node.name != "Deformer" && node.name != "AnimationStack")
						continue;
					std::string_view name = ObjectName(Properties(node));
					if (node.name == "AnimationStack")
						result.AddTake(String(name));
					else
					{
						std::string type = ObjectType(name);
						if (node.name == "Geometry" && type == "Mesh")
							result.mesh = true;
						if (node.name == "Deformer" && type == "Skin")
							result.skin = true;
					}
				}
				if (!curves)
					result.clips.clear();
				return result;
			}
		};

		bool ReadId(std::string_view& line, uint64_t& id)
		{
			size_t at = line.find_first_not_of(" \t,");
			if (at == line.npos)
				return false;
			std::from_chars_result parsed = std::from_chars(line.data() + at, line.data() + line.size(), id);
			if (parsed.ec != std::errc{})
				return false;
			line.remove_prefix(parsed.ptr - line.data());
			return true;
		}

		void ReadLink(std::string_view line, SkinLinks& links)
		{
			uint64_t id;
			if (line.starts_with("C:"))
			{
				if (links.clusters.empty())
					return;
				size_t type = line.find("\"OO\"");
				if (type == line.npos)
					return;
				line.remove_prefix(type + 4);
				uint64_t cluster;
				if (ReadId(line, id) && ReadId(line, cluster))
					links.Connect(id, cluster);
				return;
			}
			if (!line.starts_with("Model:") && !line.starts_with("Deformer:"))
				return;
			if (links.models.size() + links.clusters.size() > 65536)
				return;
			std::string_view fields = line.substr(line.find(':') + 1);
			if (!ReadId(fields, id))
				return;
			if (line.starts_with("Deformer:"))
			{
				if (fields.contains("\"Cluster\""))
					links.clusters.insert(id);
				return;
			}
			size_t first = fields.find('"');
			if (first == fields.npos)
				return;
			fields.remove_prefix(first + 1);
			if (fields.starts_with("Model::"))
				fields.remove_prefix(7);
			links.models.emplace(id, fields.substr(0, fields.find('"')));
		}

		Contents InspectFbx(std::ifstream& stream, uint64_t size)
		{
			std::string header = ReadText(stream, 27);
			if (header.starts_with("Kaydara FBX Binary  "))
			{
				Require(header.compare(20, 3, "\0\x1a\0", 3) == 0);
				return BinaryFbx(stream, size, Number<uint32_t>(header, 23)).Inspect();
			}

			stream.seekg(0);
			std::string text = ReadText(stream, size);
			std::string_view rest(text);
			Contents result;
			SkinLinks links;
			bool hasClusters = rest.contains("\"Cluster\"");
			bool objects = false, curves = false, keyed = false;
			while (!rest.empty())
			{
				BackgroundJobManager::ThrowIfCancelled();
				size_t end = rest.find('\n');
				std::string_view line = rest.substr(0, end);
				rest.remove_prefix(end == rest.npos ? rest.size() : end + 1);
				size_t indent = line.find_first_not_of(" \t\r");
				if (indent == line.npos)
					continue;
				line.remove_prefix(indent);
				if (line.starts_with("Objects:"))
					objects = true;
				if (!objects)
					continue;
				if (hasClusters)
					ReadLink(line, links);
				if (line.starts_with("Geometry:") && line.contains("\"Mesh\""))
					result.mesh = true;
				if (line.starts_with("Deformer:") && line.contains("\"Skin\""))
					result.skin = true;
				if (line.starts_with("AnimationCurve:"))
					curves = true;
				if (curves && line.starts_with("KeyTime:"))
				{
					size_t array = line.find('*');
					if (array == line.npos)
						continue;
					unsigned count = 0;
					std::from_chars_result parsed = std::from_chars(line.data() + array + 1, line.data() + line.size(), count);
					if (parsed.ec == std::errc{} && count > 1)
						keyed = true;
				}
				if (!line.starts_with("AnimationStack:"))
					continue;
				size_t first = line.find('"');
				Require(first != line.npos);
				size_t last = line.find('"', first + 1);
				Require(last != line.npos);
				std::string_view name = line.substr(first + 1, last - first - 1);
				if (name.starts_with("AnimStack::"))
					name.remove_prefix(11);
				else if (name.starts_with("AnimationStack::"))
					name.remove_prefix(16);
				result.AddTake(std::string(name));
			}
			if (!keyed)
				result.clips.clear();
			if (result.mesh && result.skin)
				result.joints = links.Joints();
			return result;
		}

		Json Parse(const std::string& text)
		{
			return Json::parse(text, [](int depth, Json::parse_event_t, Json&)
			{
				BackgroundJobManager::ThrowIfCancelled();
				Require(depth <= 64);
				return true;
			});
		}

		Contents InspectGltf(const Json& data)
		{
			Contents result;
			Require(data.at("asset").at("version") == "2.0");
			const nlohmann::json& nodes = data.at("nodes");
			Require(nodes.is_array());
			std::set<size_t> skins;
			for (const nlohmann::json& node : nodes)
			{
				if (!node.contains("mesh"))
					continue;
				const nlohmann::json& mesh = data.at("meshes").at(node.at("mesh").get<size_t>());
				if (mesh.at("primitives").empty())
					continue;
				result.mesh = true;
				if (node.contains("skin"))
					skins.insert(node.at("skin").get<size_t>());
			}
			std::set<size_t> joints;
			for (uint64_t index : skins)
			{
				const nlohmann::json& skin = data.at("skins").at(index);
				for (const nlohmann::json& joint : skin.at("joints"))
					joints.insert(joint.get<size_t>());
			}
			result.skin = !joints.empty();
			if (joints.size() <= maxJoints)
			{
				std::set<std::string> names;
				for (uint64_t index : joints)
				{
					std::string name = nodes.at(index).value("name", "Node" + std::to_string(index));
					std::string base = name;
					for (int i = 2; !names.insert(name).second; ++i)
						name = base + "." + std::to_string(i);
				}
				result.joints.assign(names.begin(), names.end());
			}
			if (!data.contains("animations"))
				return result;
			const nlohmann::json& animations = data.at("animations");
			Require(animations.is_array() && animations.size() <= maxClips);
			std::map<std::string, unsigned> suffixes;
			for (const nlohmann::json& animation : animations)
			{
				const nlohmann::json& samplers = animation.at("samplers");
				const nlohmann::json& channels = animation.at("channels");
				Require(samplers.is_array() && channels.is_array() && !channels.empty());
				bool targetsNode = false;
				for (const nlohmann::json& channel : channels)
				{
					const nlohmann::json& target = channel.at("target");
					if (!target.contains("node"))
						continue;
					Require(target.at("node").get<size_t>() < nodes.size());
					const nlohmann::json& sampler = samplers.at(channel.at("sampler").get<size_t>());
					const nlohmann::json& accessors = data.at("accessors");
					const nlohmann::json& times = accessors.at(sampler.at("input").get<size_t>());
					const nlohmann::json& values = accessors.at(sampler.at("output").get<size_t>());
					const nlohmann::json& path = target.at("path");
					Require(times.at("type") == "SCALAR" && times.at("componentType") == 5126);
					Require(times.at("count").is_number_unsigned() && times.at("count") > 0);
					Require(values.at("count").is_number_unsigned() && values.at("count") > 0);
					if (path == "rotation")
						Require(values.at("type") == "VEC4");
					else if (path == "weights")
						Require(values.at("type") == "SCALAR");
					else
						Require((path == "translation" || path == "scale") && values.at("type") == "VEC3");
					targetsNode = true;
				}
				if (!targetsNode)
					continue;
				// glTF uses its own naming rules in Document::Animate.
				std::string base = animation.value("name", "");
				Require(base.size() <= 4096);
				if (base.empty())
					base = "Clip" + std::to_string(result.clips.size() + 1);
				std::string name = base;
				while (suffixes.contains(name))
					name = base + "." + std::to_string(++suffixes.at(base));
				suffixes.emplace(name, 1);
				result.clips.push_back(std::move(name));
			}
			return result;
		}

		Contents InspectAnimation(const Json& data)
		{
			Contents result;
			const nlohmann::json& clips = data.at("take").at("clips");
			Require(clips.is_array() && clips.size() <= maxClips);
			for (const nlohmann::json& clip : clips)
			{
				std::string name = clip.at(0).get<std::string>();
				Require(name.size() <= 4096 && clip.at(1).is_number() && clip.at(2).is_array());
				result.clips.push_back(std::move(name));
			}
			return result;
		}

		Contents InspectCollada(const fs::path& path, const std::string& text)
		{
			Contents result;
			if (!text.contains("<library_animations") || !text.contains("<channel"))
			{
				result.mesh = text.contains("<mesh");
				result.skin = text.contains("<skin");
				return result;
			}

			// Assimp can combine several COLLADA channels into a single, renamed clip.
			BackgroundJobManager::ThrowIfCancelled();
			AssimpUtilities::Scene scene = AssimpUtilities::Import(Ember::Utf8(path));
			result.mesh = scene->HasMeshes();
			std::set<std::string> joints;
			for (unsigned i = 0; i < scene->mNumMeshes; ++i)
			{
				const aiMesh& mesh = *scene->mMeshes[i];
				for (unsigned j = 0; j < mesh.mNumBones; ++j)
					joints.insert(mesh.mBones[j]->mName.C_Str());
			}
			result.skin = !joints.empty();
			if (joints.size() <= maxJoints)
				result.joints.assign(joints.begin(), joints.end());
			for (unsigned i = 0; i < scene->mNumAnimations; ++i)
			{
				result.AddTake(scene->mAnimations[i]->mName.C_Str());
			}
			return result;
		}

		Contents InspectFile(const fs::path& path, uint64_t size, const std::string& ext)
		{
			std::ifstream stream(path, std::ios::binary);
			if (ext == ".fbx")
				return InspectFbx(stream, size);
			if (ext == ".dae")
				return InspectCollada(path, ReadText(stream, size));
			if (ext == ".lsanim")
				return InspectAnimation(Parse(ReadText(stream, size)));
			if (ext == ".glb")
			{
				std::string header = ReadText(stream, 20);
				Require(header.starts_with("glTF") && Number<uint32_t>(header, 4) == 2);
				Require(Number<uint32_t>(header, 8) == size && header.substr(16) == "JSON");
				unsigned int length = Number<uint32_t>(header, 12);
				Require(length <= size - 20);
				size = length;
			}
			return InspectGltf(Parse(ReadText(stream, size)));
		}

		bool Indexed(const std::string& ext)
		{
			return ext == ".fbx" || ext == ".dae" || ext == ".glb" || ext == ".gltf" || ext == ".lsanim";
		}
	}

	ModelIndex::ModelIndex(const fs::path& directory, const Index& current, bool full) : root(directory), previous(current)
	{
		if (!full || !current.files.empty())
			return;
		try
		{
			std::filesystem::path file = CacheFile(root, "ModelIndex.json");
			if (!fs::is_regular_file(file))
				return;
			std::ifstream stream(file, std::ios::binary);
			nlohmann::json cache = Parse(ReadText(stream, fs::file_size(file)));
			if (cache.at("version") != cacheVersion || !cache.at("files").is_array())
				return;
			for (nlohmann::json& row : cache.at("files"))
			{
				BackgroundJobManager::ThrowIfCancelled();
				Require(row.is_array() && row.size() == 7 && row[1].is_string() && row[2].is_string());
				Require(row[3].is_boolean() && row[4].is_boolean() && row[5].is_array() && row[5].size() <= maxClips);
				Require(row[6].is_array() && row[6].size() <= maxJoints);
				for (int i : {5, 6})
				{
					for (const nlohmann::json& name : row[i])
						Require(name.is_string() && name.get_ref<const std::string&>().size() <= 4096);
				}
				std::string path = row.at(0).get<std::string>();
				records.emplace(std::move(path), std::move(row));
			}
		}
		catch (const BackgroundJobCancelled&)
		{
			throw;
		}
		catch (const std::exception&)
		{
			// This file is disposable. A damaged cache must never block the catalog.
			records.clear();
		}
	}

	void ModelIndex::Inspect(Asset& asset)
	{
		if (asset.category != "Models" && asset.category != "Animations")
			return;
		std::string ext = Ember::Extension(asset.name);
		if (!Indexed(ext))
			return;
		if (std::map<std::string, AssetVault::Asset>::const_iterator old = previous.files.find(asset.path);
			old != previous.files.end() && old->second.identity == asset.identity && old->second.version == asset.version)
		{
			asset.category = old->second.category;
			asset.skinned = old->second.skinned;
			asset.clips = old->second.clips;
			asset.joints = old->second.joints;
			return;
		}
		if (std::unordered_map<std::string, nlohmann::json>::iterator found = records.find(asset.path); found != records.end())
		{
			const nlohmann::json& row = found->second;
			if (row[1] == asset.identity && row[2] == asset.version)
			{
				asset.clips = row[5].get<Paths>();
				if (row[3].get<bool>() && !asset.clips.empty())
					asset.category = "Animations";
				asset.skinned = row[4].get<bool>() && asset.category == "Models";
				if (asset.skinned)
					asset.joints = row[6].get<Paths>();
				records.erase(found);
				return;
			}
		}
		changed = true;
		try
		{
			AssetVault::Contents contents = InspectFile(root / Ember::Native(asset.path), asset.bytes, ext);
			if (!contents.mesh && !contents.clips.empty())
				asset.category = "Animations";
			asset.skinned = contents.mesh && contents.skin;
			asset.clips = std::move(contents.clips);
			asset.joints = std::move(contents.joints);
		}
		catch (const BackgroundJobCancelled&)
		{
			throw;
		}
		catch (const std::exception&)
		{
			// Preserve the extension-based category for damaged or unsupported containers.
		}
	}

	void ModelIndex::Save(const Index& index) const
	{
		if (!changed && records.empty())
			return;
		try
		{
			Json files = Json::array();
			for (const std::pair<const std::string, AssetVault::Asset>& pathEntry : index.files)
			{
				const std::string& path = pathEntry.first;
				const AssetVault::Asset& asset = pathEntry.second;
				BackgroundJobManager::ThrowIfCancelled();
				if (asset.category != "Models" && asset.category != "Animations")
					continue;
				if (!Indexed(Ember::Extension(asset.name)))
					continue;
				files.push_back(
					{path, asset.identity, asset.version, asset.category == "Animations", asset.skinned, asset.clips, asset.joints});
			}
			Json cache = {{"version", cacheVersion}, {"files", std::move(files)}};
			std::string data = cache.dump();
			BackgroundJobManager::ThrowIfCancelled();
			if (data.size() <= maxDocument)
				GameFiles::Replace(CacheFile(root, "ModelIndex.json"), data);
		}
		catch (const BackgroundJobCancelled&)
		{
			throw;
		}
		catch (const std::exception&)
		{
			// Browsing still works with a read-only cache.
		}
	}
}
