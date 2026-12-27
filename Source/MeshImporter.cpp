#include "MeshImporter.h"
#include "AnimationImport.h"
#include "Tools/AssimpUtilities.h"
#include "ComponentAnimator.h"
#include <memory>
#include <filesystem>
#include <map>

#include "assimp/cimport.h"
#include "assimp/scene.h"
#include "assimp/postprocess.h"

#pragma comment(lib, "assimp.lib")

#include "GameObject.h"

#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"

#include "ModuleScene.h"
#include "ProjectManager.h"
#include "ResourceModel.h"
#include "LSUUID.h"

#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "Tools/DevILUtilities.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "Material.h"
#include "Primitives.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "GameConfig.h"

#include "MathGeoLib/include/Math/MathFunc.h"

void MeshImporter::Init()
{
	// Assimp can emit diagnostics until the final import completes.
	static aiLogStream stream{[](const char* message, char*) { OutputDebugStringA(message); }, nullptr};
	aiAttachLogStream(&stream);
}

void MeshImporter::CleanUp()
{
	// detach log stream
	aiDetachAllLogStreams();
}

namespace
{
	std::string ImportBaseColor(ResourceModel& model, int index, const std::string& bytes)
	{
		auto source = std::filesystem::path(model.GetAssetsFile());
		auto base = source.parent_path() / (source.stem().string() + "_Albedo_" + std::to_string(index));
		auto textureFile = base.generic_string() + ".png";
		auto materialFile = base.generic_string() + ".material";
		auto* pool = ResourceProperties::Instance();
		if (!FileSystemProperties::Instance()->IsAssetPath(textureFile)) return {};
		if (std::filesystem::exists(materialFile))
		{
			if (!std::filesystem::exists(materialFile + ".meta")) return {};
			return Animation::Json::parse(GameFiles::Read(materialFile + ".meta")).at("UUID");
		}
		if (std::filesystem::exists(materialFile + ".meta")) return {};
		auto png = DevILUtilities::BaseColorPNG(bytes);
		if (std::filesystem::exists(textureFile))
		{
			if (GameFiles::Read(textureFile) != png) throw std::runtime_error("Different image at " + textureFile);
		}
		else
		{
			if (std::filesystem::exists(textureFile + ".meta")) return {};
			GameFiles::Write(textureFile, png);
		}
		std::string textureId;
		if (std::filesystem::exists(textureFile + ".meta"))
			textureId = Animation::Json::parse(GameFiles::Read(textureFile + ".meta")).at("UUID");
		else
		{
			textureId = LS_UUID::Generate();
			auto texture = std::make_unique<ResourceTexture>(textureId);
			texture->SetAssetsFile(textureFile);
			TextureImporter::ImportToProject(texture.get());
			texture->Save();
			pool->resources.emplace(textureId, texture.get());
			texture.release();
		}
		auto id = LS_UUID::Generate();
		Material material(base.filename().string());
		material.uuid = id;
		material.Set("albedo", TextureReference{textureId});
		auto resource = std::make_unique<ResourceMaterial>(id);
		resource->SetAssetsFile(materialFile);
		GameFiles::Write(materialFile, material.Save().dump(2));
		resource->ImportToProject();
		resource->Save();
		pool->resources.emplace(id, resource.get());
		resource.release();
		return id;
	}
}

void MeshImporter::ImportToProject(ResourceModel* resource)
{
	auto extension = std::filesystem::path(resource->GetAssetsFile()).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	if (extension == ".gltf" || extension == ".glb")
	{
		auto model = Animation::ReadGltf(resource->GetAssetsFile());
		for (auto& [index, bytes] : model.images)
		{
			auto material = ImportBaseColor(*resource, index, bytes);
			for (auto& part : model.parts) if (part.image == index) part.material = material;
		}
		SaveAnimated(model, resource);
		return;
	}
	std::unique_ptr<GameObject> parent;
	// GlobalScale converts the unit that the file declares to metres.
	auto imported = AssimpUtilities::Import(resource->GetAssetsFile());
	const aiScene* scene = imported.get();
	aiNode* node = nullptr;
	if (!scene || !scene->mRootNode) throw std::runtime_error(aiGetErrorString());
	bool animated = scene->HasAnimations();
	for (unsigned i = 0; i < scene->mNumMeshes; ++i)
	{
		auto mesh = scene->mMeshes[i];
		if (mesh->HasBones() || mesh->mNumAnimMeshes) animated = true;
	}
	if (animated)
	{
		Animation::Model model;
		model.rig = Animation::ImportRig(*scene);
		auto materials = GetMaterials(scene->mMaterials, scene->mNumMaterials);
		for (unsigned i = 0; i < scene->mNumMeshes; ++i)
		{
			auto mesh = scene->mMeshes[i];
			model.parts.push_back({mesh->mName.C_Str(), GenerateMesh(mesh), materials.at(mesh->mMaterialIndex)});
		}
		SaveAnimated(model, resource);
		return;
	}

	// Load model from assets
	if (scene != nullptr && scene->HasMeshes())
	{
		LOG(LOG_TYPE::SUCCESS, "IMPORTING MODEL TO PROJECT: %s", resource->GetAssetsFile().c_str());

		node = scene->mRootNode;

		std::vector<std::string> matUuid = GetMaterials(scene->mMaterials, scene->mNumMaterials);
		parent.reset(GenerateGameObjects(node, scene, matUuid, nullptr, resource));
	}


	if (parent != nullptr)
	{
		// Save model to Project/Model
		nlohmann::JsonData data;
		std::vector<nlohmann::ordered_json> goPool;

		SaveGameObjects(parent.get(), goPool);
		data.data.emplace("Model", goPool);

		std::string savePath = PROJECT_MODELS;
		savePath += "/";
		savePath += LS_UUID::Generate();
		savePath += ".mdl";

		ProjectManager::SaveJSON(savePath, data.data.dump(4));
		resource->SetProjectFile(savePath);
		resource->ReleaseRig();
	}


	parent.reset();

	// Unloads anything that has been loaded for Project import reasons.
	resource->CleanMeshRendererMap();
}

void MeshImporter::SaveAnimated(Animation::Model& model, ResourceModel* resource)
{
	auto* pool = ResourceProperties::Instance();
	auto root = std::make_unique<GameObject>(std::filesystem::path(resource->GetAssetsFile()).stem().string());
	auto* animator = static_cast<ComponentAnimator*>(root->CreateComponent(ANIMATOR));
	animator->settings["model"] = resource->GetUUID();
	auto& rig = model.rig;
	rig.Compress();
	if (!rig.clips.empty()) animator->settings["clip"] = rig.Find("Idle") ? "Idle" : rig.clips.front().name;
	for (size_t i = 0; i < model.parts.size(); ++i)
	{
		auto& part = model.parts[i];
		auto id = LS_UUID::Generate();
		auto path = std::string(PROJECT_MESHES) + "/" + id + ".mh";
		SaveMesh(part.mesh, path);
		auto mesh = std::make_unique<ResourceMesh>(id);
		mesh->modelUuid = resource->GetUUID();
		mesh->SetAssetsFile(resource->GetAssetsFile());
		mesh->SetProjectFile(path);
		mesh->meshRenderer = new MeshRenderer(std::move(part.mesh));
		mesh->meshRenderer->uuid = id;
		mesh->meshRenderer->modelUuid = resource->GetUUID();
		auto child = std::make_unique<GameObject>(part.name.empty() ? "Mesh" : part.name);
		auto* renderer = static_cast<ComponentMeshRenderer*>(child->CreateComponent(MESH_RENDERER));
		renderer->AssignMaterial(part.material.empty() ? Primitives::DefaultMaterial() : part.material);
		renderer->skinIndex = int(i);
		mesh->IncreaseRC();
		renderer->SetResourceMesh(mesh.get());
		pool->resources[id] = mesh.get();
		resource->meshes.push_back(mesh.release());
		root->AddChildren(child.release());
	}
	std::vector<Animation::Json> rows;
	SaveGameObjects(root.get(), rows);
	Animation::Json data = {{"Model", std::move(rows)}, {"Animation", rig.Write()}};
	auto path = std::string(PROJECT_MODELS) + "/" + LS_UUID::Generate() + ".mdl";
	ProjectManager::SaveJSON(path, data.dump());
	resource->SetProjectFile(path);
	resource->ReleaseRig();
	root.reset();
	resource->CleanMeshRendererMap();
}

GameObject* MeshImporter::GenerateGameObjects(aiNode* node, const aiScene* scene, std::vector<std::string> matUuid, GameObject* parent, ResourceModel* resource)
{
	auto owned = std::make_unique<GameObject>(node->mName.C_Str());
	auto* go = owned.get();

	// GET SET transform
	aiVector3D position;
	aiQuaternion rotation;
	aiVector3D localScale;
	node->mTransformation.Decompose(localScale, rotation, position);

	Quat q = Quat(rotation.x, rotation.y, rotation.z, rotation.w);
	float3 toDeg = q.ToEulerXYZ();
	toDeg.x = math::RadToDeg(toDeg.x);
	toDeg.y = math::RadToDeg(toDeg.y);
	toDeg.z = math::RadToDeg(toDeg.z);

	ComponentTransform* transform = go->GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = float3(position.x, position.y, position.z);
	transform->rotation = toDeg;
	transform->localScale = float3(localScale.x, localScale.y, localScale.z);


	if (node->mNumMeshes >= 1)
	{
		for (uint i = 0; i < node->mNumMeshes; ++i)
		{
			// New Spatial GameObject with MeshRenderer component
			if (node->mMeshes[i] >= scene->mNumMeshes) throw std::runtime_error("Invalid model mesh reference");
			aiMesh* aimesh = scene->mMeshes[node->mMeshes[i]];
			GameObject* meshGo = nullptr;

			if (aimesh->mMaterialIndex >= matUuid.size()) throw std::runtime_error("Invalid model material slot");


			meshGo = go;
			if (node->mNumMeshes != 1)
			{
				meshGo = new GameObject(aimesh->mName.C_Str());
				go->AddChildren(meshGo);
			}

			auto* renderer = static_cast<ComponentMeshRenderer*>(meshGo->CreateComponent(MESH_RENDERER));
			const auto& slot = matUuid[aimesh->mMaterialIndex];
			renderer->AssignMaterial(slot.empty() ? Primitives::DefaultMaterial() : slot);

			Meshe mesh;

			// Checks if the mesh already exists in the engine's CFF
			std::string uuid = LS_UUID::Generate();
			std::string aux = PROJECT_MESHES;
			aux += "/";
			aux += uuid;
			aux += ".mh";

			mesh = GenerateMesh(aimesh);

			SaveMesh(mesh, aux);
			mesh.path = aux;

			MeshRenderer* meshRenderer = new MeshRenderer(mesh);
			// meshGo->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->SetMesh(meshRenderer);

			meshRenderer->uuid = uuid;


			// Store mesh in ModelResource
			if (resource != nullptr)
			{
				meshRenderer->modelUuid = resource->GetUUID();

				ResourceMesh* resMesh = (ResourceMesh*)ResourceProperties::Instance()->CreateResource(resource->GetAssetsFile(), RESOURCE_TYPE::MESH, uuid);
				resMesh->modelUuid = resource->GetUUID();
				resMesh->SetProjectFile(aux);
				resMesh->IncreaseRC();
				resMesh->meshRenderer = meshRenderer;
				resource->meshes.push_back(resMesh);

				renderer->SetResourceMesh(resMesh);

				// Add Mesh to resources
				ResourceProperties::Instance()->resources[resMesh->GetUUID()] = resMesh;
				/*SubMeshResource* subRes = new SubMeshResource();
				subRes->projectPath = aux;
				subRes->referenceCount++;
				subRes->meshRenderer = meshRenderer;
				resource->meshRendererMap->emplace(uuid, subRes);*/
			}
			else
			{
				RELEASE(meshRenderer);
			}
		}
	}

	// Recursivnes
	if (node->mNumChildren >= 1)
	{
		for (uint k = 0; k < node->mNumChildren; ++k)
		{
			GenerateGameObjects(node->mChildren[k], scene, matUuid, go, resource);
		}
	}

	// Add GameObject to it's parent
	if (parent == nullptr) parent = go;
	else
	{
		parent->AddChildren(go);
	}

	owned.release();
	return parent;
}

std::vector<std::string> MeshImporter::GetMaterials(aiMaterial* const* materials, unsigned count)
{
	std::vector<std::string> slots(count);
	if (!materials) return slots;
	auto* pool = ResourceProperties::Instance();
	std::vector<ProjectFolder*> folders;
	for (ProjectFolder* root : FileSystemProperties::Instance()->AssetRoots())
	{
		IterateForFolders(root, folders);
	}
	std::map<std::string, std::vector<ProjectItem*>> files;
	for (auto* folder : folders)
	{
		for (auto* item : folder->projectItem)
		{
			files[item->name].push_back(item);
		}
	}
	auto lookup = [&](const std::string& filename) -> ProjectItem*
	{
		auto& candidates = files[filename];
		if (candidates.size() > 1) throw std::runtime_error("Ambiguous material mapping for " + filename);
		return candidates.empty() ? nullptr : candidates.front();
	};
	std::vector<ProjectItem*> textures(slots.size());
	std::map<std::string, ProjectItem*> destinations;
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		aiString path;
		if (!materials[i] || materials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &path) != AI_SUCCESS) continue;
		auto filename = std::filesystem::path(path.C_Str()).filename().string();
		if (filename.empty()) continue;
		auto* texture = lookup(filename);
		auto material = ProjectManager::GetFilename(filename) + ".material";
		if (auto* existing = lookup(material))
		{
			slots[i] = existing->resUuid;
			if (!slots[i].empty() && !pool->Find<ResourceMaterial>(slots[i].c_str()))
			{
				throw std::runtime_error("Invalid material " + existing->path);
			}
		}
		else if (texture)
		{
			auto target = texture->crudePath + material;
			if (ProjectManager::Exists(target)) continue;
			auto [it, inserted] = destinations.emplace(target, texture);
			if (!inserted && it->second != texture) throw std::runtime_error("Ambiguous material " + target);
			textures[i] = texture;
		}
	}
	std::map<ProjectItem*, std::string> created;
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		auto* item = textures[i];
		if (!item) continue;
		if (auto it = created.find(item); it != created.end())
		{
			slots[i] = it->second;
			continue;
		}
		auto* texture = pool->Find<ResourceTexture>(item->resUuid.c_str());
		if (!texture)
		{
			if (!item->resUuid.empty()) throw std::runtime_error("Invalid texture " + item->path);
			auto owned = std::make_unique<ResourceTexture>(LS_UUID::Generate());
			owned->SetAssetsFile(item->path);
			TextureImporter::ImportToProject(owned.get());
			owned->Save();
			item->resUuid = owned->GetUUID();
			item->hasMeta = true;
			pool->resources.emplace(item->resUuid, owned.get());
			texture = owned.release();
		}
		auto name = ProjectManager::GetFilename(item->name);
		Material material(name);
		material.Set("albedo", TextureReference{texture->GetUUID()});
		auto res = std::make_unique<ResourceMaterial>(LS_UUID::Generate());
		material.uuid = res->GetUUID();
		res->SetAssetsFile(item->crudePath + name + ".material");
		GameFiles::Write(res->GetAssetsFile(), material.Save().dump(4));
		res->ImportToProject();
		res->Save();
		slots[i] = created[item] = res->GetUUID();
		pool->resources.emplace(slots[i], res.get());
		res.release();
	}
	return slots;
}

void MeshImporter::IterateForFolders(ProjectFolder* fol, std::vector<ProjectFolder*>& folders)
{
	folders.emplace_back(fol);
	for (int i = 0; i < fol->children.size(); ++i)
	{
		IterateForFolders(fol->children[i], folders);
	}
}

Meshe MeshImporter::GenerateMesh(aiMesh* mesh)
{
	Meshe newMesh = Meshe();
	// newMesh.InitMesh();

	bool hasTex = mesh->HasTextureCoords(0);

	newMesh.numFaces = mesh->mNumFaces;

	// Vertex
	for (uint i = 0; i < mesh->mNumVertices; ++i)
	{
		float3 position = float3(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
		float3 normal = float3::zero;
		float2 textCoords = float2(0.0f, 0.0f);

		if (mesh->HasNormals()) normal = float3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
		if (hasTex) textCoords = float2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);

		newMesh.vertices.emplace_back(position, normal, textCoords);
	}

	// Index
	if (mesh->HasFaces())
	{
		if (mesh->mNumFaces > UINT32_MAX / 3) throw std::runtime_error("Too many triangles");
		newMesh.indices.resize(mesh->mNumFaces * 3);
		for (uint i = 0; i < mesh->mNumFaces; ++i)
		{
			if (mesh->mFaces[i].mNumIndices != 3)
			{
				throw std::runtime_error("Only triangles can be imported");
			}
			else
			{
				memcpy(&newMesh.indices[i * 3], mesh->mFaces[i].mIndices, 3 * sizeof(uint));
			}
		}
	}

	// Generate AABB
	newMesh.localAABB.SetNegativeInfinity();
	for (auto& vertex : newMesh.vertices)
	{
		newMesh.localAABB.Enclose(vertex.position);
	}
	Validate(newMesh);

	return newMesh;
}

void MeshImporter::SaveMesh(Meshe mesh, std::string filePath)
{
	Validate(mesh);
	const size_t bytesRequired = 3 * sizeof(uint) + sizeof(float3) * 2 +
		mesh.indices.size() * sizeof(uint) + mesh.vertices.size() * sizeof(Vertex);
	if (bytesRequired > UINT32_MAX) throw std::runtime_error("Mesh exceeds the project file size limit");
	uint ranges[2] = {uint(mesh.indices.size()), uint(mesh.vertices.size())};
	uint size = uint(bytesRequired);


	char* fileBuffer = new char[size]; // Allocate
	char* cursor = fileBuffer;

	uint bytes = 0;

	// Store ranges
	bytes = sizeof(ranges);
	memcpy(cursor, ranges, bytes);
	cursor += bytes;

	// Store indices
	bytes = sizeof(uint) * ranges[0];
	memcpy(cursor, &mesh.indices[0], bytes);

	cursor += bytes;

	// Store vertex position
	bytes = sizeof(Vertex) * ranges[1];
	memcpy(cursor, &mesh.vertices[0], bytes);
	cursor += bytes;

	// Store number of faces
	bytes = sizeof(uint);
	memcpy(cursor, &mesh.numFaces, bytes);
	cursor += bytes;

	// Bounding Box
	// Store BoundingBox MinPoint
	bytes = sizeof(float3);
	memcpy(cursor, &mesh.localAABB.minPoint[0], bytes);
	cursor += bytes;

	// Store BoundingBox MaxPoint
	bytes = sizeof(float3);
	memcpy(cursor, &mesh.localAABB.maxPoint[0], bytes);
	cursor += bytes;

	ProjectManager::Save(filePath, fileBuffer, size);

	RELEASE_ARRAY(fileBuffer);
}
