#pragma once

#include <deque>
#include <string>
#include <string_view>
#include <vector>
#include "Tools/NlohmannUtilities.h"

struct aiMesh;
struct aiMaterial;
struct aiNode;
struct aiScene;
class GameObject;
class Material;
class ComponentMeshRenderer;
class ResourceModel;
class ProjectFolder;
class ResourceMesh;

struct Meshe;
namespace Animation
{
	struct Model;
	struct Skin;
	struct Surface;
}

class MeshImporter
{
public:
	static void Init();
	static void CleanUp();

public:
	static void ImportMeshFromProject(ResourceMesh* resource);
	static void ImportToProject(ResourceModel* resource);
	// Reads a changed source file. Placed objects, edited materials and texture settings are kept.
	static void ReimportModel(ResourceModel& resource);
	static size_t ReimportMaterials(ResourceModel& resource);
	static GameObject* ImportFromProject(ResourceModel* resource);

	static Meshe DecodeMesh(std::string_view bytes);
	static std::string EncodeMesh(const Meshe& mesh);
	static void Validate(const Meshe& mesh);
	static Meshe LoadMesh(const std::string& filePath);
	static Meshe GenerateMesh(aiMesh* mesh, Animation::Skin* skin = nullptr, const aiScene* scene = nullptr, bool logWarnings = true);
	static void SetSurface(Material& material, const Animation::Surface& surface);

	static void SaveGameObjects(GameObject* go, std::vector<nlohmann::ordered_json>& goPool);

private:
	static std::vector<std::string> GetMaterials(
		aiMaterial* const* materials, unsigned count, ResourceModel* model = nullptr, const aiScene* scene = nullptr);

	static void ImportModel(ResourceModel* resource, const std::string& path);
	static void SaveAnimated(Animation::Model& model, ResourceModel* resource, const std::string& path);
	static GameObject* GenerateGameObjects(aiNode* node, const aiScene* scene, const std::vector<std::string>& matUuid, GameObject* parent,
		ResourceModel& resource, std::deque<std::string>& meshIds);
	static void BindMesh(ResourceModel& resource, const std::string& id, Meshe mesh, ComponentMeshRenderer& renderer);
	static void SaveMesh(const Meshe& mesh, const std::string& filePath);

	static void IterateForFolders(ProjectFolder* fol, std::vector<ProjectFolder*>& folders);
};
