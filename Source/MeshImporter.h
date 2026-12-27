#pragma once

#include <string>
#include <string_view>
#include <vector>
#include "JsonUtils.h"

struct aiMesh;
struct aiMaterial;
struct aiNode;
struct aiScene;
class Mesh;
class GameObject;
class ResourceModel;
class MeshRenderer;
class ProjectFolder;
class ResourceMesh;


struct Meshe;
namespace Animation { struct Model; }

class MeshImporter
{
public:
	static void Init();
	static void CleanUp();

public:
	static void ImportMeshFromProject(ResourceMesh* resource);
	static void ImportToProject(ResourceModel* resource);
	static GameObject* ImportFromProject(ResourceModel* resource);

	static GameObject* ImportMesh(std::string filePath, GameObject* parent = nullptr, bool dragAndDrop = false);

	static Meshe DecodeMesh(std::string_view bytes);
	static void Validate(const Meshe& mesh);
	static Meshe LoadMesh(std::string filePath);

	static void SaveGameObjects(GameObject* go, std::vector<nlohmann::ordered_json>& goPool);

private:
	friend void TestModelInputs(const std::string&);
	static std::vector<std::string> GetMaterials(aiMaterial* const* materials, unsigned count);

	static Meshe GenerateMesh(aiMesh* mesh);
	static void SaveAnimated(Animation::Model& model, ResourceModel* resource);
	static GameObject* GenerateGameObjects(aiNode* node, const aiScene* scene, std::vector<std::string> matUuid, GameObject* parent = nullptr, ResourceModel* resource = nullptr);
	static void SaveMesh(Meshe mesh, std::string filePath);

	static void IterateForFolders(ProjectFolder* fol, std::vector<ProjectFolder*>& folders);
};
