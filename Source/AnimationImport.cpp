#include "AnimationImport.h"
#include <assimp/scene.h>
#include "Tools/AssimpUtilities.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ResourceModel.h"
#include "GameConfig.h"
#include "ModuleFileSystem.h"
#include "ModuleScene.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include <algorithm>
#include <set>
#include <cmath>

namespace Animation
{
	void MirrorX(Meshe& mesh)
	{
		mesh.localAABB.SetNegativeInfinity();
		for (Vertex& vertex : mesh.vertices)
		{
			vertex.position = MathGeoLibUtilities::MirrorX(vertex.position);
			vertex.normal = MathGeoLibUtilities::MirrorX(vertex.normal);
			// The cross product that rebuilds the bitangent also changes sign.
			vertex.tangent = float4(MathGeoLibUtilities::MirrorX(vertex.tangent.xyz()), -vertex.tangent.w);
			mesh.localAABB.Enclose(vertex.position);
		}
		// Keep each triangle facing outward.
		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
		}
	}

	void MirrorX(Rig& rig)
	{
		for (Bone& bone : rig.bones)
		{
			bone.rest.position = MathGeoLibUtilities::MirrorX(bone.rest.position);
			bone.rest.rotation = MathGeoLibUtilities::MirrorX(bone.rest.rotation);
		}
		for (Clip& clip : rig.clips)
		{
			for (Track& track : clip.tracks)
			{
				for (Key<float3>& key : track.positions)
				{
					key.value = MathGeoLibUtilities::MirrorX(key.value);
					key.in[0] = -key.in[0];
					key.out[0] = -key.out[0];
				}
				for (Key<Quat>& key : track.rotations)
				{
					key.value = MathGeoLibUtilities::MirrorX(key.value);
					for (int axis : {1, 2})
					{
						key.in[axis] = -key.in[axis];
						key.out[axis] = -key.out[axis];
					}
				}
			}
		}
		for (Skin& skin : rig.skins)
		{
			for (Joint& joint : skin.joints)
			{
				joint.inverseBind = MathGeoLibUtilities::MirrorX(joint.inverseBind);
			}
			for (std::pair<const std::string, std::vector<Delta>>& shape : skin.shapes)
			{
				for (Delta& delta : shape.second)
				{
					delta.position = MathGeoLibUtilities::MirrorX(delta.position);
					delta.normal = MathGeoLibUtilities::MirrorX(delta.normal);
					delta.tangent = MathGeoLibUtilities::MirrorX(delta.tangent);
				}
			}
		}
	}

	void GenerateTangents(Meshe& mesh, Skin* skin, bool flippedV, bool useUV1, bool logWarnings)
	{
		const size_t count = mesh.vertices.size();
		if (skin && skin->influences.size() != count) throw std::runtime_error("Mismatched skin weights");
		std::vector<int> orientation(count);
		std::vector<uint32_t> opposite(count, UINT32_MAX);
		std::vector<float3> tangents(count, float3::zero);
		unsigned degenerate = 0;
		auto uv = [&](uint32_t index)
		{
			const auto& vertex = mesh.vertices.at(index);
			return useUV1 ? vertex.uv1 : vertex.texCoords;
		};
		for (size_t face = 0; face + 2 < mesh.indices.size(); face += 3)
		{
			const auto a = mesh.indices[face];
			const auto b = mesh.indices[face + 1];
			const auto c = mesh.indices[face + 2];
			const auto u = uv(b) - uv(a);
			const auto v = uv(c) - uv(a);
			const float determinant = u.x * v.y - u.y * v.x;
			if (fabsf(determinant) < 1e-12f)
			{
				++degenerate;
				continue;
			}
			const auto edgeU = mesh.vertices[b].position - mesh.vertices[a].position;
			const auto edgeV = mesh.vertices[c].position - mesh.vertices[a].position;
			const auto tangent = (edgeU * v.y - edgeV * u.y) / determinant;
			const auto bitangent = (edgeV * u.x - edgeU * v.x) / determinant;
			for (size_t corner = face; corner < face + 3; ++corner)
			{
				auto& index = mesh.indices[corner];
				const auto& normal = mesh.vertices[index].normal;
				int sign = normal.Cross(tangent).Dot(bitangent) < 0 ? -1 : 1;
				if (flippedV) sign = -sign;
				// Split a shared vertex where the texture basis changes handedness.
				if (orientation[index] && orientation[index] != sign)
				{
					auto& copy = opposite[index];
					if (copy == UINT32_MAX)
					{
						if (mesh.vertices.size() >= UINT32_MAX) throw std::runtime_error("Too many tangent seams");
						copy = uint32_t(mesh.vertices.size());
						mesh.vertices.push_back(mesh.vertices[index]);
						if (skin) skin->influences.push_back(skin->influences[index]);
						tangents.push_back(float3::zero);
						orientation.push_back(sign);
					}
					index = copy;
				}
				orientation[index] = sign;
				tangents[index] += tangent;
			}
		}
		if (skin && mesh.vertices.size() > count)
		{
			for (auto& [name, deltas] : skin->shapes)
			{
				const auto original = deltas.size();
				for (size_t i = 0; i < original; ++i)
				{
					auto delta = deltas[i];
					delta.vertex = opposite.at(delta.vertex);
					if (delta.vertex != UINT32_MAX) deltas.push_back(delta);
				}
			}
		}
		if (logWarnings && degenerate) LOG(LOG_TYPE::ATTENTION, "Degenerate UVs on %u triangles. Using fallback tangents.", degenerate);
		for (size_t i = 0; i < mesh.vertices.size(); ++i)
		{
			auto& vertex = mesh.vertices[i];
			auto normal = vertex.normal;
			if (normal.LengthSq() > 1e-12f) normal.Normalize();
			auto tangent = tangents[i] - normal * normal.Dot(tangents[i]);
			if (tangent.LengthSq() < 1e-12f)
			{
				tangent = fabsf(normal.x) < .9f ? float3::unitX : float3::unitY;
				tangent -= normal * tangent.Dot(normal);
			}
			tangent.Normalize();
			vertex.tangent = float4(tangent, orientation[i] < 0 ? -1.f : 1.f);
		}
	}

	static float3 Convert(aiVector3D v)
	{
		return {v.x, v.y, v.z};
	}

	static Quat Convert(aiQuaternion q)
	{
		return Quat(q.x, q.y, q.z, q.w).Normalized();
	}

	static void AddNode(Rig& rig, const aiNode& node, int parent)
	{
		int id = int(rig.bones.size());
		aiVector3D position, scale;
		aiQuaternion rotation;
		node.mTransformation.Decompose(scale, rotation, position);
		rig.bones.push_back({node.mName.C_Str(), parent, {Convert(position), Convert(rotation), Convert(scale)}});
		for (unsigned i = 0; i < node.mNumMeshes; ++i)
		{
			rig.skins.at(node.mMeshes[i]).node = id;
		}
		for (unsigned i = 0; i < node.mNumChildren; ++i) AddNode(rig, *node.mChildren[i], id);
	}

	static std::string ShapeName(const aiMesh& mesh, unsigned index)
	{
		const auto& name = mesh.mAnimMeshes[index]->mName;
		if (name.length) return name.C_Str();
		return std::string(mesh.mName.C_Str()) + "." + std::to_string(index);
	}

	static void ReadSkin(const Rig& rig, const aiMesh& mesh, Skin& skin)
	{
		skin.influences.resize(mesh.mNumVertices);
		for (unsigned i = 0; i < mesh.mNumBones; ++i)
		{
			const auto& source = *mesh.mBones[i];
			Joint joint;
			joint.bone = rig.Index(source.mName.C_Str());
			if (joint.bone < 0) throw std::runtime_error("Mesh references a missing bone");
			for (int row = 0; row < 4; ++row)
			{
				for (int col = 0; col < 4; ++col) joint.inverseBind[row][col] = source.mOffsetMatrix[row][col];
			}
			skin.joints.push_back(joint);
			for (unsigned j = 0; j < source.mNumWeights; ++j)
			{
				const auto& weight = source.mWeights[j];
				skin.influences.at(weight.mVertexId).Add(i, weight.mWeight);
			}
		}
		for (auto& inf : skin.influences) inf.Normalize();
		for (unsigned i = 0; i < mesh.mNumAnimMeshes; ++i)
		{
			auto& shape = *mesh.mAnimMeshes[i];
			if (shape.mNumVertices != mesh.mNumVertices) throw std::runtime_error("Mismatched morph topology");
			auto& deltas = skin.shapes[ShapeName(mesh, i)];
			for (unsigned v = 0; v < mesh.mNumVertices; ++v)
			{
				auto p = shape.mVertices ? Convert(shape.mVertices[v] - mesh.mVertices[v]) : float3::zero;
				auto n = shape.mNormals && mesh.mNormals ? Convert(shape.mNormals[v] - mesh.mNormals[v]) : float3::zero;
				auto t = shape.mTangents && mesh.mTangents ? Convert(shape.mTangents[v] - mesh.mTangents[v]) : float3::zero;
				if (p.LengthSq() || n.LengthSq() || t.LengthSq()) deltas.push_back({v, p, n, t});
			}
		}
	}

	template<class T, class Source>
	static void ConvertKeys(std::vector<Key<T>>& destination, const Source* source, unsigned count, double seconds)
	{
		for (unsigned i = 0; i < count; ++i)
		{
			auto value = Convert(source[i].mValue);
			float time = float(source[i].mTime * seconds);
			if (!value.IsFinite() || !std::isfinite(time)) throw std::runtime_error("Non-finite motion");
			if (destination.size() >= 2 && destination.back().value.Equals(value, 1e-7f)
				&& destination[destination.size() - 2].value.Equals(value, 1e-7f))
			{
				destination.back().time = time;
			}
			else destination.push_back({time, value});
		}
	}

	Rig ImportRig(const aiScene& scene, const std::string& sourcePath)
	{
		Rig rig;
		rig.skins.resize(scene.mNumMeshes);
		AddNode(rig, *scene.mRootNode, -1);
		std::set<std::string> jointNames;
		for (unsigned i = 0; i < scene.mNumMeshes; ++i)
		{
			auto& mesh = *scene.mMeshes[i];
			for (unsigned j = 0; j < mesh.mNumBones; ++j) jointNames.insert(mesh.mBones[j]->mName.C_Str());
		}
		std::set<int> meshNodes;
		for (auto& skin : rig.skins) meshNodes.insert(skin.node);
		for (int index : meshNodes)
		{
			auto& name = rig.bones.at(index).name;
			if (!jointNames.contains(name)) continue;
			for (int i = 0; i < int(rig.bones.size()); ++i)
			{
				if (meshNodes.contains(i) || rig.bones[i].name != name) continue;
				name += ".Mesh";
				break;
			}
		}
		std::set<std::string> unique;
		for (auto& bone : rig.bones)
		{
			auto base = bone.name;
			for (int i = 2; !unique.insert(bone.name).second; ++i) bone.name = base + "." + std::to_string(i);
		}
		for (unsigned i = 0; i < scene.mNumMeshes; ++i) ReadSkin(rig, *scene.mMeshes[i], rig.skins[i]);
		const double framesPerSecond = AssimpUtilities::FrameRate(scene, sourcePath);
		for (unsigned i = 0; i < scene.mNumAnimations; ++i)
		{
			const auto& src = *scene.mAnimations[i];
			double seconds = 1.0 / (src.mTicksPerSecond > 0 ? src.mTicksPerSecond : 30);
			Clip clip;
			clip.framesPerSecond = framesPerSecond;
			clip.name = src.mName.C_Str();
			clip.name.erase(0, clip.name.rfind('|') + 1);
			if (clip.name.empty()) clip.name = "Clip";
			if (rig.Find(clip.name)) clip.name += "." + std::to_string(i);
			clip.length = float(src.mDuration * seconds);
			for (unsigned c = 0; c < src.mNumChannels; ++c)
			{
				const auto& channel = *src.mChannels[c];
				int bone = rig.Index(channel.mNodeName.C_Str());
				if (bone < 0) continue;
				auto& track = clip.tracks.emplace_back();
				track.bone = bone;
				ConvertKeys(track.positions, channel.mPositionKeys, channel.mNumPositionKeys, seconds);
				ConvertKeys(track.rotations, channel.mRotationKeys, channel.mNumRotationKeys, seconds);
				ConvertKeys(track.scales, channel.mScalingKeys, channel.mNumScalingKeys, seconds);
			}
			for (unsigned c = 0; c < src.mNumMorphMeshChannels; ++c)
			{
				const auto& channel = *src.mMorphMeshChannels[c];
				for (unsigned m = 0; m < scene.mNumMeshes; ++m)
				{
					auto& mesh = *scene.mMeshes[m];
					if (channel.mName != mesh.mName && rig.bones[rig.skins[m].node].name != channel.mName.C_Str()) continue;
					std::map<std::string, std::vector<Key<float>>> shapes;
					for (unsigned k = 0; k < channel.mNumKeys; ++k)
					{
						auto& key = channel.mKeys[k];
						for (unsigned v = 0; v < key.mNumValuesAndWeights; ++v)
						{
							if (key.mValues[v] >= mesh.mNumAnimMeshes) throw std::runtime_error("Invalid morph key");
							auto& keys = shapes[ShapeName(mesh, key.mValues[v])];
							keys.push_back({float(key.mTime * seconds), float(key.mWeights[v])});
						}
					}
					// Meshes split by material share their shapes. Keep the first curve.
					clip.shapes.merge(shapes);
				}
			}
			rig.clips.push_back(std::move(clip));
		}
		MirrorX(rig);
		return rig;
	}
}

void Animation::ReimportClips(ResourceModel& model)
{
	auto path = model.GetAssetsFile();
	auto* files = FileSystemProperties::Instance();
	if (!files->IsAssetPath(path) || !files->CanUserRead(path)) throw std::runtime_error("Choose a model in your Library.");
	auto cache = std::filesystem::weakly_canonical(model.GetProjectFile());
	auto directory = std::filesystem::weakly_canonical(std::filesystem::path(PROJECT_MODELS));
	if (cache.parent_path() != directory || cache.extension() != ".mdl") throw std::runtime_error("Missing imported model.");
	auto data = Json::parse(GameFiles::Read(cache));
	auto rig = Rig::Read(data.at("Animation"));
	Rig fresh;
	auto ext = std::filesystem::path(path).extension().string();
	if (_stricmp(ext.c_str(), ".glb") == 0 || _stricmp(ext.c_str(), ".gltf") == 0)
		fresh = ReadGltf(path).rig;
	else
	{
		auto imported = AssimpUtilities::Import(path);
		fresh = ImportRig(*imported, path);
	}
	if (fresh.clips.empty()) throw std::runtime_error("The source file has no animation clips.");
	for (auto& clip : fresh.clips)
	{
		for (auto& track : clip.tracks)
		{
			const auto& bone = fresh.bones.at(track.bone);
			int index = rig.Index(bone.name);
			if (index < 0) throw std::runtime_error("New bone " + bone.name + " requires a new model import.");
			int parent = rig.bones.at(index).parent;
			if ((parent < 0) != (bone.parent < 0) || (parent >= 0 && rig.bones[parent].name != fresh.bones[bone.parent].name))
				throw std::runtime_error("Bone hierarchy changed. Import as a separate model.");
			track.bone = index;
		}
	}
	rig.clips = std::move(fresh.clips);
	rig.Compress();
	auto result = rig.Write();
	Rig::Read(result);
	data["Animation"] = std::move(result);
	GameFiles::Replace(cache, data.dump());
	model.ReleaseRig();
	auto id = model.GetUUID();
	auto refresh = [&](auto& recurse, GameObject* node) -> void
	{
		if (auto* animator = node->GetComponent<ComponentAnimator>(ANIMATOR))
		{
			auto& settings = animator->settings;
			bool used = settings.value("model", "") == id;
			if (settings.contains("sources"))
			{
				for (auto& source : settings.at("sources")) used |= source.value("model", "") == id;
			}
			if (used) animator->Reset();
		}
		for (auto* child : node->children) recurse(recurse, child);
	};
	refresh(refresh, SceneProperties::Instance()->root);
}
