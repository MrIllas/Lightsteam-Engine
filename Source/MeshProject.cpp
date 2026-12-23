#include "MeshImporter.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "SceneFormat.h"
#include <memory>

void MeshImporter::ImportMeshFromProject(ResourceMesh* resource)
{
    if (!resource || resource->meshRenderer) return;
    resource->meshRenderer = new MeshRenderer(LoadMesh(resource->GetProjectFile()));
    resource->meshRenderer->uuid = resource->GetUUID();
    resource->meshRenderer->modelUuid = resource->modelUuid;
    LOG(LOG_TYPE::ATTENTION, "RC > 0: Loading mesh '%s' to memory.", resource->GetProjectFile().c_str());
}

GameObject* MeshImporter::ImportFromProject(ResourceModel* resource)
{
    try {
        auto model = nlohmann::ordered_json::parse(GameFiles::load(resource->GetProjectFile()));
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
    auto mesh=DecodeMesh(GameFiles::load(filePath));
    mesh.path=std::move(filePath);
    return mesh;
}

void MeshImporter::Validate(const Meshe& mesh)
{
    if (mesh.vertices.empty() || mesh.vertices.size()>UINT32_MAX || mesh.indices.empty() ||
        mesh.indices.size()>UINT32_MAX || 3ull*mesh.numFaces!=mesh.indices.size() ||
        !mesh.localAABB.IsFinite()) throw std::runtime_error("Invalid triangle mesh or bounds");
    for (auto index:mesh.indices)
        if (index>=mesh.vertices.size()) throw std::runtime_error("Mesh index out of range");
    for (auto& v:mesh.vertices)
        if (!v.position.IsFinite() || !v.normal.IsFinite() || !v.texCoords.IsFinite() ||
            !mesh.localAABB.Contains(v.position)) throw std::runtime_error("Invalid mesh vertex or bounds");
}

Meshe MeshImporter::DecodeMesh(std::string_view data)
{
    Meshe mesh{};
    const auto size=data.size();
    if (size<8 || size>UINT32_MAX) throw std::runtime_error("Invalid mesh size");
    const char* cursor=data.data();

	uint ranges[2];
	uint bytes = sizeof(ranges);
	memcpy(ranges, cursor, bytes);
	cursor += bytes;

	const uint64_t expected = 3 * sizeof(uint) + 2 * sizeof(float3) +
        uint64_t(ranges[0]) * sizeof(uint) + uint64_t(ranges[1]) * sizeof(Vertex);
    if (!ranges[0] || ranges[0]%3 || !ranges[1] || expected != size) throw std::runtime_error("Invalid mesh data");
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
    Validate(mesh);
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