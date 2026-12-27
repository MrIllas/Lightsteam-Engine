#pragma once

#include "TextureImporter.h"

// #include "Mesh.h"
#include "Graphics.h"

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Geometry/AABB.h"

#include <vector>

typedef unsigned int uint;

enum Debug_Normals
{
	OFF = 0,
	VERTEX,
	FACE,
	BOTH
};

struct Vertex
{
	Vertex();
	Vertex(float3 position, float3 normal, float2 texCoord);
	Graphics::VertexData Data() const;

	float3 position;
	float3 normal;
	float2 texCoords;
	float4 tangent = float4(1, 0, 0, 1);
	float4 color = float4(1, 1, 1, 1);
	float2 uv1 = float2(0, 0);
};

struct Meshe
{
	std::vector<Vertex> vertices;
	std::vector<unsigned int> indices;
	std::vector<Texture> textures;
	uint numFaces = 0;
	AABB localAABB;
	std::string path;
};

struct TextureData;

class MeshRenderer
{
public:
	MeshRenderer();
	MeshRenderer(Meshe meshData);
	~MeshRenderer();

	Graphics::Handle Geometry() const { return geometry; }
	// Line geometry for the Scene view, uploaded on first use so players never carry it.
	std::vector<Graphics::Handle> DebugGeometry(Debug_Normals normals, bool showBounds);
	Graphics::Handle Edges();

	void CreateNormals(float magnitude = 0.25f);
	void CreateBoundingBox();
	void CreateRay(float3 a, float3 b);
	void CleanNormals();

public:
	Meshe mesh;

	std::string modelUuid;
	std::string uuid;

	bool planDelete = false;

private:
	Graphics::Handle geometry = 0, edges = 0;

	// Vertex normals
	Graphics::Handle vertexNormals = 0;
	std::vector<float3> vNormals;

	// Face normals
	Graphics::Handle faceNormals = 0;
	std::vector<float3> fNormals;

	// Bounding box
	Graphics::Handle bounds = 0;
	std::vector<float3> bBox;
};
