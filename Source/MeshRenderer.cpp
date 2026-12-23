#include "MeshRenderer.h"
#include "TextureImporter.h"

#include "MeshImporter.h"

#include "Shader.h"
#include "Material.h"
#include "ShaderUniform.h"

#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"

namespace
{
	Graphics::Handle UploadLines(const std::vector<float3>& points)
	{
		std::vector<Graphics::VertexData> data;
		for (auto& p : points)
		{
			if (!p.IsFinite()) throw std::runtime_error("Invalid debug geometry");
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
		for (const auto& v : mesh.vertices)
		{
			mesh.localAABB.Enclose(v.position);
		}
	}
	MeshImporter::Validate(mesh);
	std::vector<Graphics::VertexData> vertices;
	vertices.reserve(mesh.vertices.size());
	for (auto& v : mesh.vertices)
	{
		vertices.push_back({{v.position.x, v.position.y, v.position.z},
			{v.normal.x, v.normal.y, v.normal.z}, {v.texCoords.x, v.texCoords.y}});
	}
	geometry = Graphics::CreateMesh(vertices.data(), vertices.size(), mesh.indices.data(), mesh.indices.size());
}

MeshRenderer::~MeshRenderer()
{
	Graphics::Destroy(geometry);
	Graphics::Destroy(bounds);
	CleanNormals();
}

void MeshRenderer::LiteDraw(Material* material, float4x4 model, const CameraMatrices& camera)
{
	DrawMesh(material, camera, model);
}

void MeshRenderer::FullDraw(Material* material, Shader* debugShader, float4x4 model, const CameraMatrices& camera, Debug_Normals normals)
{
	DrawMesh(material, camera, model);

	// Debug
	debugShader->Use();
	debugShader->SetMat4("Projection", &camera.projection.v[0][0]);
	debugShader->SetMat4("View", &camera.view.v[0][0]);
	debugShader->SetMat4("Model", &model.v[0][0]);

	if (normals != Debug_Normals::OFF) DrawNormals(debugShader, normals);

	DrawBBox(debugShader);
}

void MeshRenderer::DrawMesh(Material* material, const CameraMatrices& camera, float4x4 model)
{
	if (material == nullptr || material->GetShader() == nullptr) return;
	if (geometry)
	{
		Shader* shader = material->GetShader();
		shader->Use();

		// Must have uniforms
		shader->SetMat4("Projection", &camera.projection.v[0][0]);
		shader->SetMat4("View", &camera.view.v[0][0]);
		shader->SetMat4("Model", &model.v[0][0]);

		for (int i = 0; i < material->uniforms.size(); ++i)
		{
			if (material->uniforms[i]->name == "Projection" || material->uniforms[i]->name == "View" || material->uniforms[i]->name == "Model") continue;
			material->uniforms[i]->Update(shader);
		}

		shader->Draw(geometry, false);
	}
}

void MeshRenderer::DrawNormals(Shader* shader, Debug_Normals normals)
{
	// Uploaded on first use, so players never carry debug geometry
	if (!vertexNormals) CreateNormals();

	if (normals == Debug_Normals::VERTEX || normals == Debug_Normals::BOTH)
	{

		shader->Draw(vertexNormals, true);
	}

	if (normals == Debug_Normals::FACE || normals == Debug_Normals::BOTH)
	{

		shader->Draw(faceNormals, true);
	}
}

void MeshRenderer::DrawBBox(Shader* shader)
{
	if (!bounds) CreateBoundingBox();
	shader->Draw(bounds, true);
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
		uint32_t aux[3] =
			{
				mesh.indices[i],
				mesh.indices[i + 1],
				mesh.indices[i + 2]};

		float3 face = (mesh.vertices[aux[0]].position + mesh.vertices[aux[1]].position + mesh.vertices[aux[2]].position) / 3;
		float3 dir = (mesh.vertices[aux[0]].normal + mesh.vertices[aux[1]].normal + mesh.vertices[aux[2]].normal) / 3;
		if (dir.IsFinite() && dir.LengthSq() > 0) dir.Normalize();
		else dir = float3::zero;

		fNormals.emplace_back(face);
		fNormals.emplace_back(face + dir * magnitude);
	}

	faceNormals = UploadLines(fNormals);
}

void MeshRenderer::CreateBoundingBox()
{
	int i[24] = {
		0, 1, 2, 3,
		4, 5, 6, 7,
		0, 4, 1, 5,
		2, 6, 3, 7,
		3, 1, 0, 2,
		6, 4, 7, 5};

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

void MeshRenderer::CreateRay(float3 a, float3 b)
{
	Graphics::Destroy(bounds);
	bounds = UploadLines({a, b});
}

void MeshRenderer::CleanNormals()
{
	vNormals.clear();
	fNormals.clear();
	Graphics::Destroy(vertexNormals);
	Graphics::Destroy(faceNormals);
	vertexNormals = faceNormals = 0;
}

void MeshRenderer::SetShader(Shader* shader)
{
	this->shader = shader;
}

void MeshRenderer::SetDebugShader(Shader* shader)
{
	this->debugShader = shader;
}
#pragma endregion Getters and Setters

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
