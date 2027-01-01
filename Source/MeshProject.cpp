#include "MeshImporter.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "SceneFormat.h"
#include <memory>
#include <cstring>

namespace
{
	// Version 1 was untagged and contained only position, normal and UV0.
	constexpr uint32_t meshMagic = 0x484d534c; // LSMH
	constexpr uint32_t meshVersion = 2;
	constexpr uint32_t legacyStride = 8 * sizeof(float);
	constexpr uint32_t vertexStride = 18 * sizeof(float);
	static_assert(sizeof(Graphics::VertexData) == vertexStride);
}

void MeshImporter::ImportMeshFromProject(ResourceMesh* resource)
{
	if (!resource || resource->meshRenderer)
		return;
	resource->meshRenderer = new MeshRenderer(LoadMesh(resource->GetProjectFile()));
	resource->meshRenderer->uuid = resource->GetUUID();
	resource->meshRenderer->modelUuid = resource->modelUuid;
	LOG(LOG_TYPE::ENGINE, "RC > 0: Loading mesh '%s' to memory.", resource->GetProjectFile().c_str());
}

GameObject* MeshImporter::ImportFromProject(ResourceModel* resource)
{
	try
	{
		nlohmann::ordered_json model = nlohmann::ordered_json::parse(GameFiles::Load(resource->GetProjectFile()));
		nlohmann::ordered_json& objects = model.at("Model");
		SceneFormat::Validate({{"GameObjects", objects}}, false);
		return SceneFormat::Instantiate(objects, true).release();
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Cannot load model: %s", e.what());
		return nullptr;
	}
}

Meshe MeshImporter::LoadMesh(const std::string& filePath)
{
	return DecodeMesh(GameFiles::Load(filePath));
}

void MeshImporter::Validate(const Meshe& mesh)
{
	if (mesh.vertices.empty() || mesh.vertices.size() > UINT32_MAX || mesh.indices.empty() || mesh.indices.size() > UINT32_MAX ||
		3ull * mesh.numFaces != mesh.indices.size() || !mesh.localAABB.IsFinite())
		throw std::runtime_error("Invalid triangle mesh or bounds");
	for (unsigned int index : mesh.indices)
	{
		if (index >= mesh.vertices.size())
			throw std::runtime_error("Mesh index out of range");
	}
	for (const Vertex& v : mesh.vertices)
	{
		if (!v.position.IsFinite() || !v.normal.IsFinite() || !v.texCoords.IsFinite() || !v.tangent.IsFinite() || !v.color.IsFinite() ||
			!v.uv1.IsFinite() || !mesh.localAABB.Contains(v.position))
			throw std::runtime_error("Invalid mesh vertex or bounds");
	}
}

std::string MeshImporter::EncodeMesh(const Meshe& mesh)
{
	Validate(mesh);
	const uint32_t header[] = {meshMagic, meshVersion, vertexStride, uint32_t(mesh.indices.size()), uint32_t(mesh.vertices.size())};
	const size_t total =
		sizeof(header) + mesh.indices.size() * sizeof(uint32_t) + mesh.vertices.size() * vertexStride + sizeof(uint32_t) + 2 * sizeof(float3);
	if (total > UINT32_MAX)
		throw std::runtime_error("Mesh exceeds the project file size limit");
	std::string bytes;
	bytes.reserve(total);
	bytes.append(reinterpret_cast<const char*>(header), sizeof(header));
	bytes.append(reinterpret_cast<const char*>(mesh.indices.data()), mesh.indices.size() * sizeof(uint32_t));
	for (const Vertex& vertex : mesh.vertices)
	{
		const Graphics::VertexData packed = vertex.Data();
		bytes.append(reinterpret_cast<const char*>(&packed), vertexStride);
	}
	bytes.append(reinterpret_cast<const char*>(&mesh.numFaces), sizeof(mesh.numFaces));
	bytes.append(reinterpret_cast<const char*>(&mesh.localAABB.minPoint), sizeof(float3));
	bytes.append(reinterpret_cast<const char*>(&mesh.localAABB.maxPoint), sizeof(float3));
	return bytes;
}

Meshe MeshImporter::DecodeMesh(std::string_view data)
{
	Meshe mesh{};
	const size_t size = data.size();
	if (size < 8 || size > UINT32_MAX)
		throw std::runtime_error("Invalid mesh size");
	const char* cursor = data.data();

	uint32_t tag;
	memcpy(&tag, cursor, sizeof(tag));
	const bool tagged = tag == meshMagic;
	uint32_t stride = legacyStride;
	if (tagged)
	{
		uint32_t header[3];
		if (size < sizeof(header) + 2 * sizeof(uint32_t))
			throw std::runtime_error("Truncated mesh header");
		memcpy(header, cursor, sizeof(header));
		if (header[1] != meshVersion || header[2] != vertexStride)
			throw std::runtime_error("Unsupported mesh version or layout");
		stride = header[2];
		cursor += sizeof(header);
	}
	uint ranges[2];
	uint bytes = sizeof(ranges);
	memcpy(ranges, cursor, bytes);
	cursor += bytes;

	const uint64_t expected =
		(cursor - data.data()) + sizeof(uint) + 2 * sizeof(float3) + uint64_t(ranges[0]) * sizeof(uint) + uint64_t(ranges[1]) * stride;
	if (!ranges[0] || ranges[0] % 3 || !ranges[1] || expected != size)
		throw std::runtime_error("Invalid mesh data");
	mesh.indices.resize(ranges[0]);
	mesh.vertices.resize(ranges[1]);
	mesh.numFaces = 0;

	// Load indices
	bytes = sizeof(uint) * ranges[0];

	memcpy(&mesh.indices[0], cursor, bytes);
	cursor += bytes;

	// Load vertices
	for (Vertex& vertex : mesh.vertices)
	{
		float values[18];
		memcpy(values, cursor, stride);
		cursor += stride;
		vertex.position = float3(values[0], values[1], values[2]);
		vertex.normal = float3(values[3], values[4], values[5]);
		vertex.texCoords = float2(values[6], values[7]);
		if (tagged)
		{
			vertex.tangent = float4(values[8], values[9], values[10], values[11]);
			vertex.color = float4(values[12], values[13], values[14], values[15]);
			vertex.uv1 = float2(values[16], values[17]);
		}
	}

	// Load number of faces
	bytes = sizeof(uint);
	memcpy(&mesh.numFaces, cursor, bytes);
	cursor += bytes;

	// Bounding Box
	mesh.localAABB.SetNegativeInfinity();
	// Load BoundingBox MinPoint
	bytes = sizeof(float3);
	memcpy(&mesh.localAABB.minPoint[0], cursor, bytes);
	cursor += bytes;

	// Load BoundingBox MaxPoint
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
