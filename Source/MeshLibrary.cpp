#include "MeshImporter.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "SceneFormat.h"
#include <memory>

void MeshImporter::ImportMeshFromLibrary(ResourceMesh* resource)
{
    if (!resource || resource->meshRenderer) return;
    resource->meshRenderer = new MeshRenderer(LoadMesh(resource->GetLibraryFile()));
    resource->meshRenderer->uuid = resource->GetUUID();
    resource->meshRenderer->modelUuid = resource->modelUuid;
    LOG(LOG_TYPE::ATTENTION, "RC > 0: Loading mesh '%s' to memory.", resource->GetLibraryFile().c_str());
}

GameObject* MeshImporter::ImportFromLibrary(ResourceModel* resource)
{
    try {
        auto model = nlohmann::ordered_json::parse(GameFiles::load(resource->GetLibraryFile()));
        auto& objects = model.at("Model");
        SceneFormat::validate({{"GameObjects", objects}}, false);
        return SceneFormat::instantiate(objects, true).release();
    } catch (const std::exception& e) {
        LOG(LOG_TYPE::ERRO, "Cannot load model: %s", e.what());
        return nullptr;
    }
}

Meshe MeshImporter::LoadMesh(std::string filePath)
{
	Meshe mesh;
	char* fileBuffer = nullptr;
	const auto size = LibraryManager::Load(filePath, &fileBuffer);
    std::unique_ptr<char[]> owned(fileBuffer);
    if (!fileBuffer || size < 8) throw std::runtime_error("Missing mesh " + filePath);
	mesh.path = filePath;

	char* cursor = fileBuffer;

	uint ranges[2];
	uint bytes = sizeof(ranges);
	memcpy(ranges, cursor, bytes);
	cursor += bytes;

	const uint64_t expected = 3 * sizeof(uint) + 2 * sizeof(float3) +
        uint64_t(ranges[0]) * sizeof(uint) + uint64_t(ranges[1]) * sizeof(Vertex);
    if (!ranges[0] || !ranges[1] || expected != size) throw std::runtime_error("Invalid mesh " + filePath);
    mesh.indices.resize(ranges[0]);
	mesh.vertices.resize(ranges[1]);
	mesh.numFaces = 0;

	//Load indices
	bytes = sizeof(uint) * ranges[0];

	memcpy(&mesh.indices[0], cursor, bytes);
	cursor += bytes;

	//Load vertices
	bytes = sizeof(Vertex) * ranges[1];

	memcpy(&mesh.vertices[0], cursor, bytes);
	cursor += bytes;

	//Load number of faces
	bytes = sizeof(uint);
	memcpy(&mesh.numFaces, cursor, bytes);
	cursor += bytes;

	//Bounding Box
	mesh.localAABB.SetNegativeInfinity();
	//Load BoundingBox MinPoint
	bytes = sizeof(float3);
	memcpy(&mesh.localAABB.minPoint[0], cursor, bytes);
	cursor += bytes;

	//Load BoundingBox MaxPoint
	bytes = sizeof(float3);
	memcpy(&mesh.localAABB.maxPoint[0], cursor, bytes);
	return mesh;
}

void MeshImporter::SaveGameObjects(GameObject* go, std::vector<nlohmann::ordered_json>& goPool)
{
	goPool.push_back(go->Save());

	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			SaveGameObjects(go->children[i], goPool);
		}
	}
}