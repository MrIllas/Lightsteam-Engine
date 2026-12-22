#include "MeshImporter.h"

#include "assimp/cimport.h"
#include "assimp/scene.h"
#include "assimp/postprocess.h"

#pragma comment (lib, "assimp.lib")

#include "GameObject.h"

#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"

#include "ModuleScene.h"
#include "ProjectManager.h"
#include "ResourceModel.h"
#include "LSUUID.h"

#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "Material.h"
#include "ComponentMaterial.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"

#include "MathGeoLib/include/Math/MathFunc.h"

void MeshImporter::Init()
{
	// Assimp can emit diagnostics until the final import completes.
	static aiLogStream stream{ [](const char* message, char*) { OutputDebugStringA(message); }, nullptr };
	aiAttachLogStream(&stream);
}

void MeshImporter::CleanUp()
{
	//detach log stream
	aiDetachAllLogStreams();
}

void MeshImporter::ImportToProject(ResourceModel* resource)
{
	GameObject* parent = nullptr;

	//if(resource->meshRendererMap == nullptr) resource->meshRendererMap = new std::map<std::string, SubMeshResource*>();

	const aiScene* scene = aiImportFile(resource->GetAssetsFile().c_str(), aiProcess_Triangulate | aiProcess_OptimizeMeshes | aiProcess_ValidateDataStructure | aiProcess_FindInstances);
	aiNode* node = nullptr;

	//Load model from assets
	if (scene != nullptr && scene->HasMeshes())
	{
		LOG(LOG_TYPE::SUCCESS, "IMPORTING MODEL TO PROJECT: %s", resource->GetAssetsFile().c_str());

		node = scene->mRootNode;

		std::vector<std::string> matUuid = GetMaterials(scene);
		parent = GenerateGameObjects(node, scene, matUuid, nullptr, resource);
	}
	if (scene) aiReleaseImport(scene);
	

	if (parent != nullptr)
	{
		//Save model to Project/Model
		nlohmann::JsonData data;
		std::vector<nlohmann::ordered_json> goPool;

		SaveGameObjects(parent, goPool);
		data.data.emplace("Model", goPool);

		std::string savePath = PROJECT_MODELS;
		savePath += "/";
		savePath += LS_UUID::Generate();
		savePath += ".mdl";

		ProjectManager::SaveJSON(savePath, data.data.dump(4));
		resource->SetProjectFile(savePath);
	}

	
	RELEASE(parent);

	//Unloads anything that has been loaded for Project import reasons.
	resource->CleanMeshRendererMap();
}

GameObject* MeshImporter::GenerateGameObjects(aiNode* node, const aiScene* scene, std::vector<std::string> matUuid, GameObject* parent, ResourceModel* resource)
{
	bool parentNoMesh = false;
	
	GameObject* go = new GameObject(node->mName.C_Str());

	//GET SET transform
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
			//New Spatial GameObject with MeshRenderer component
			aiMesh* aimesh = scene->mMeshes[node->mMeshes[i]];
			GameObject* meshGo = nullptr;

			uint matIn = aimesh->mMaterialIndex;


			if (node->mNumMeshes == 1) meshGo = go;
			else meshGo = new GameObject(aimesh->mName.C_Str());

			meshGo->CreateComponent(MESH_RENDERER);

			//Generate Material
			ComponentMaterial* mat = (ComponentMaterial*)meshGo->CreateComponent(MATERIAL);

			if (mat != nullptr && !matUuid.empty())
			{
				if (matUuid[aimesh->mMaterialIndex] != "")
				{
					ResourceMaterial* res = (ResourceMaterial*)ResourceProperties::Instance()->resources.at(matUuid[aimesh->mMaterialIndex]);
					
					if (res != nullptr)
					{
						if (res->GetMaterial() == nullptr)
						{
							res->ImportFromProject(mat);
						}
						else
						{
							res->SetMaterialToComponent(mat);
						}
					}
				}
			}

			Meshe mesh;

			//Checks if the mesh already exists in the engine's CFF
			std::string uuid = LS_UUID::Generate();
			std::string aux = PROJECT_MESHES;
			aux += "/";
			aux += uuid;
			aux += ".mh";

			mesh = GenerateMesh(aimesh);

			SaveMesh(mesh, aux);
			mesh.path = aux;

			MeshRenderer* meshRenderer = new MeshRenderer(mesh);
			//meshGo->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->SetMesh(meshRenderer);

			meshRenderer->uuid = uuid;
		

			//Store mesh in ModelResource
			if (resource != nullptr) {
				meshRenderer->modelUuid = resource->GetUUID();

				ResourceMesh* resMesh = (ResourceMesh*) ResourceProperties::Instance()->CreateResource(resource->GetAssetsFile(), RESOURCE_TYPE::MESH, uuid);
				resMesh->modelUuid = resource->GetUUID();
				resMesh->SetProjectFile(aux);
				resMesh->IncreaseRC();
				resMesh->meshRenderer = meshRenderer;
				resource->meshes.push_back(resMesh);

				meshGo->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->SetResourceMesh(resMesh);
				
				//Add Mesh to resources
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

			if (node->mNumMeshes != 1) go->AddChildren(meshGo);
		}
	}

	//Recursivnes
	if (node->mNumChildren >= 1)
	{
		for (uint k = 0; k < node->mNumChildren; ++k)
		{
			GenerateGameObjects(node->mChildren[k], scene, matUuid, go, resource);
		}
	}

	//Add GameObject to it's parent
	if (parent == nullptr) parent = go;
	else
	{
		parent->AddChildren(go);
	}

	return parent;
}

std::vector<std::string> MeshImporter::GetMaterials(const aiScene* scene)
{
	std::vector<std::string> toReturn;
	std::string toAdd;

	if (scene->HasMaterials())
	{
		std::vector<ProjectFolder*> folders;
		IterateForFolders(FileSystemProperties::Instance()->rootFolder, folders);

		for (unsigned i = 0; i < scene->mNumMaterials; ++i)
		{
			if (scene->mMaterials[i]->GetTextureCount(aiTextureType_DIFFUSE) >= 1)
			{
				aiString aifilePath;
				scene->mMaterials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &aifilePath);

				std::string filePath = aifilePath.C_Str();

				for (int m = 0; m < folders.size(); ++m)
				{
					for (int k = 0; k < folders[m]->projectItem.size(); ++k)
					{
						if (folders[m]->projectItem[k]->name == filePath)
						{
							// A model import must not replace an existing, separately authored material.
							const auto existing = folders[m]->projectItem[k]->crudePath + ProjectManager::GetFilename(filePath) + ".material";
							if (ProjectManager::Exists(existing)) {
								if (auto* item = folders[m]->GetFile(existing)) toAdd = item->resUuid;
								continue;
							}
							ResourceProperties* resProps = ResourceProperties::Instance();
							ResourceTexture* resTex = nullptr;
							
							//Texture
							if (folders[m]->projectItem[k]->hasMeta && !folders[m]->projectItem[k]->resUuid.empty())
							{
								resTex = (ResourceTexture*)resProps->resources.at(folders[m]->projectItem[k]->resUuid);
								TextureImporter::ImportFromProject(resTex);
							}
							else// (!folders[m]->projectItem[k]->hasMeta && folders[m]->projectItem[k]->resUuid.empty())
							{
								folders[m]->projectItem[k]->hasMeta = true;

								resTex = (ResourceTexture*)resProps->CreateResource(folders[m]->projectItem[k]->path, RESOURCE_TYPE::TEXTURE);
								TextureImporter::ImportToProject(resTex);
								TextureImporter::ImportFromProject(resTex);
								resProps->resources[resTex->GetUUID()] = resTex;
								folders[m]->projectItem[k]->resUuid = resTex->GetUUID();
								resTex->Save();
							}

							//Material
							std::string matBuffer;
							std::string name = ProjectManager::GetFilename(folders[m]->projectItem[k]->name);
							std::string matName = folders[m]->projectItem[k]->crudePath + name + ".material";
							ResourceMaterial* resMat = nullptr;

							if (folders[m]->ContainsPath(folders[m]->path + "/" + ProjectManager::GetFilename(filePath) + ".material"))
							{
								ProjectItem* item = folders[m]->GetFile(folders[m]->path + "/" + ProjectManager::GetFilename(filePath) + ".material");
								if (item->resUuid.empty())
								{
									resMat = (ResourceMaterial*)resProps->CreateResource(matName, RESOURCE_TYPE::MATERIAL);
									item->resUuid = resMat->GetUUID();
								}
								else
								{
									resMat = (ResourceMaterial*)resProps->resources.at(item->resUuid);
								}
								
							}
							else
							{
								ProjectManager::SaveJSON(matName, matBuffer);
								resMat = (ResourceMaterial*)resProps->CreateResource(matName, RESOURCE_TYPE::MATERIAL);

							}
							Material* material = new Material(name);
							if (resTex != nullptr)	material->SetDefaultShader(resTex);
							resMat->ImportToProject(material);
							resProps->resources[resMat->GetUUID()] = resMat;
							resMat->Save();
														
							toAdd = resMat->GetUUID();

							break;
						}
						else if (folders[m]->projectItem[k]->name == (ProjectManager::GetFilename(filePath) + ".material"))
						{
							if (folders[m]->projectItem[k]->hasMeta && !folders[m]->projectItem[k]->resUuid.empty())
							{
								toAdd = folders[m]->projectItem[k]->resUuid;
							}
						}
					}
					if (!toAdd.empty())
					{
						toReturn.emplace_back(toAdd);
						toAdd = "";
						break;
					}
				}
			}
			else
			{
				toReturn.emplace_back("");
			}
		}
	}

	return toReturn;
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
	//newMesh.InitMesh();

	bool hasTex = mesh->HasTextureCoords(0);

	newMesh.numFaces = mesh->mNumFaces;

	//Vertex
	for (uint i = 0; i < mesh->mNumVertices; ++i)
	{
		float3 position = float3(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
		float3 normal; 
		float2 textCoords = float2(0.0f, 0.0f);

		if (mesh->HasNormals()) normal = float3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
		if (hasTex) textCoords = float2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);

		newMesh.vertices.emplace_back(position, normal, textCoords);

	}

	//Index
	if (mesh->HasFaces())
	{
		newMesh.indices.resize(mesh->mNumFaces * 3);
		for (uint i = 0; i < mesh->mNumFaces; ++i)
		{
			if (mesh->mFaces[i].mNumIndices != 3) 
			{
				LOG(LOG_TYPE::ATTENTION, "WARNING, geometry face with != 3 indices!");
			}
			else
			{
				memcpy(&newMesh.indices[i * 3], mesh->mFaces[i].mIndices, 3 * sizeof(uint));
			}
		}
	}

	//Generate AABB
	newMesh.localAABB.SetNegativeInfinity();
	newMesh.localAABB.Enclose((float3 *)mesh->mVertices, newMesh.vertices.size());

	return newMesh;
}

void MeshImporter::SaveMesh(Meshe mesh, std::string filePath)
{
	const size_t bytesRequired = 3 * sizeof(uint) + sizeof(float3) * 2 +
		mesh.indices.size() * sizeof(uint) + mesh.vertices.size() * sizeof(Vertex);
	if (bytesRequired > UINT32_MAX) throw std::runtime_error("Mesh exceeds the project file size limit");
	uint ranges[2] = { uint(mesh.indices.size()), uint(mesh.vertices.size()) };
	uint size = uint(bytesRequired);

	
	char* fileBuffer = new char[size];//Allocate
	char* cursor = fileBuffer;

	uint bytes = 0;

	//Store ranges
	bytes = sizeof(ranges);
	memcpy(cursor, ranges, bytes);
	cursor += bytes;

	//Store indices
	bytes = sizeof(uint) * ranges[0];
	memcpy(cursor, &mesh.indices[0], bytes);
	
	cursor += bytes;

	//Store vertex position
	bytes = sizeof(Vertex) * ranges[1];
	memcpy(cursor, &mesh.vertices[0], bytes);
	cursor += bytes;

	//Store number of faces
	bytes = sizeof(uint);
	memcpy(cursor, &mesh.numFaces, bytes);
	cursor += bytes;

	//Bounding Box
	//Store BoundingBox MinPoint
	bytes = sizeof(float3);
	memcpy(cursor, &mesh.localAABB.minPoint[0], bytes);
	cursor += bytes;

	//Store BoundingBox MaxPoint
	bytes = sizeof(float3);
	memcpy(cursor, &mesh.localAABB.maxPoint[0], bytes);
	cursor += bytes;

	ProjectManager::Save(filePath, fileBuffer, size);

	RELEASE_ARRAY(fileBuffer);
}
