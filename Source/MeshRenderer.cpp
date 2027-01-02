#include "MeshRenderer.h"
#include <stdexcept>

#include "MeshImporter.h"

namespace
{
	Graphics::Handle UploadLines(const std::vector<float3>& points)
	{
		std::vector<Graphics::VertexData> data;
		for (const float3& p : points)
		{
			if (!p.IsFinite())
				throw std::runtime_error("Invalid debug geometry");
			data.push_back({{p.x, p.y, p.z}});
		}
		return Graphics::CreateMesh(data.data(), data.size(), nullptr, 0);
	}
}

MeshRenderer::MeshRenderer() = default;

MeshRenderer::MeshRenderer(Meshe meshData) : mesh(std::move(meshData))
{
	if (!mesh.numFaces)
	{
		mesh.numFaces = uint(mesh.indices.size() / 3);
		mesh.localAABB.SetNegativeInfinity();
		for (const Vertex& v : mesh.vertices)
		{
			mesh.localAABB.Enclose(v.position);
		}
	}
	MeshImporter::Validate(mesh);
	std::vector<Graphics::VertexData> vertices;
	vertices.reserve(mesh.vertices.size());
	for (Vertex& v : mesh.vertices)
	{
		vertices.push_back(v.Data());
	}
	geometry = Graphics::CreateMesh(vertices.data(), vertices.size(), mesh.indices.data(), mesh.indices.size());
}

void MeshRenderer::ReplaceGeometry(Meshe meshData)
{
	MeshRenderer replacement(std::move(meshData));
	std::swap(mesh, replacement.mesh);
	std::swap(geometry, replacement.geometry);
	std::swap(edges, replacement.edges);
	std::swap(bounds, replacement.bounds);
	bBox.clear();
	CleanNormals();
}

MeshRenderer::~MeshRenderer()
{
	Graphics::Destroy(geometry);
	Graphics::Destroy(edges);
	Graphics::Destroy(bounds);
	CleanNormals();
}

Graphics::Handle MeshRenderer::Edges()
{
	if (edges)
		return edges;
	std::vector<Graphics::VertexData> points;
	points.reserve(mesh.vertices.size());
	for (const Vertex& vertex : mesh.vertices)
	{
		const float3& p = vertex.position;
		points.push_back({{p.x, p.y, p.z}});
	}
	std::vector<uint32_t> pairs;
	pairs.reserve(mesh.indices.size() * 2);
	for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
	{
		unsigned int a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
		pairs.insert(pairs.end(), {a, b, b, c, c, a});
	}
	edges = Graphics::CreateMesh(points.data(), points.size(), pairs.data(), pairs.size());
	return edges;
}

std::vector<Graphics::Handle> MeshRenderer::DebugGeometry(Debug_Normals normals, bool showBounds)
{
	std::vector<Graphics::Handle> lines;
	if (normals != Debug_Normals::OFF && !vertexNormals)
		CreateNormals();
	if (normals == Debug_Normals::VERTEX || normals == Debug_Normals::BOTH)
		lines.push_back(vertexNormals);
	if (normals == Debug_Normals::FACE || normals == Debug_Normals::BOTH)
		lines.push_back(faceNormals);
	if (showBounds)
	{
		if (!bounds)
			CreateBoundingBox();
		lines.push_back(bounds);
	}
	return lines;
}

void MeshRenderer::CreateNormals(float magnitude)
{

	CleanNormals();
	vNormals.reserve(mesh.vertices.size() * 2);

	for (int i = 0; i < mesh.vertices.size(); ++i)
	{
		vNormals.emplace_back(mesh.vertices[i].position);
		vNormals.emplace_back(mesh.vertices[i].position + mesh.vertices[i].normal * magnitude);
	}

	vertexNormals = UploadLines(vNormals);

	/// FACE NORMALS
	fNormals.reserve((mesh.indices.size() / 3) * 2);

	for (int i = 0; i + 2 < mesh.indices.size(); i += 3)
	{
		uint32_t aux[3] = {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};

		float3 face = (mesh.vertices[aux[0]].position + mesh.vertices[aux[1]].position + mesh.vertices[aux[2]].position) / 3;
		float3 dir = (mesh.vertices[aux[0]].normal + mesh.vertices[aux[1]].normal + mesh.vertices[aux[2]].normal) / 3;
		if (dir.IsFinite() && dir.LengthSq() > 0)
			dir.Normalize();
		else
			dir = float3::zero;

		fNormals.emplace_back(face);
		fNormals.emplace_back(face + dir * magnitude);
	}

	faceNormals = UploadLines(fNormals);
}

void MeshRenderer::CreateBoundingBox()
{
	int i[24] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 4, 1, 5, 2, 6, 3, 7, 3, 1, 0, 2, 6, 4, 7, 5};

	float3 auxArr[8];
	mesh.localAABB.GetCornerPoints(auxArr);
	bBox.clear();
	bBox.reserve(24);

	for (int ii : i)
	{
		bBox.emplace_back(auxArr[ii]);
	}

	// Buffer
	Graphics::Destroy(bounds);
	bounds = UploadLines(bBox);
}

void MeshRenderer::CleanNormals()
{
	vNormals.clear();
	fNormals.clear();
	Graphics::Destroy(vertexNormals);
	Graphics::Destroy(faceNormals);
	vertexNormals = faceNormals = 0;
}

Vertex::Vertex()
{
	this->position = float3(0, 0, 0);
	this->normal = float3(0, 0, 0);
	this->texCoords = float2(0, 0);
}

Vertex::Vertex(float3 position, float3 normal, float2 texCoord)
{
	this->position = position;
	this->normal = normal;
	this->texCoords = texCoord;
}

Graphics::VertexData Vertex::Data() const
{
	return {{position.x, position.y, position.z}, {normal.x, normal.y, normal.z}, {texCoords.x, texCoords.y},
		{tangent.x, tangent.y, tangent.z, tangent.w}, {color.x, color.y, color.z, color.w}, {uv1.x, uv1.y}};
}

Graphics::Handle MeshRenderer::Geometry() const
{
	return geometry;
}
