#include "AssimpUtilities.h"
#include "../AnimationImport.h"
#include "../Globals.h"
#include <assimp/material.h>
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <stdexcept>

AssimpUtilities::Scene AssimpUtilities::Import(const std::string& path)
{
	std::unique_ptr<aiPropertyStore, decltype(&aiReleasePropertyStore)> properties(aiCreatePropertyStore(), aiReleasePropertyStore);
	if (!properties) throw std::runtime_error("Cannot initialize model importer.");
	// A motion-only file must stay meshless when Assimp loads it.
	aiSetImportPropertyInteger(properties.get(), AI_CONFIG_IMPORT_NO_SKELETON_MESHES, 1);
	auto flags = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_OptimizeMeshes | aiProcess_ValidateDataStructure |
		aiProcess_FindInstances | aiProcess_GlobalScale;
	Scene scene(aiImportFileExWithProperties(path.c_str(), flags, nullptr, properties.get()), aiReleaseImport);
	if (!scene) throw std::runtime_error(path + ": " + aiGetErrorString());
	return scene;
}

bool AssimpUtilities::ReadSurface(const aiMaterial& material, Animation::Surface& target)
{
	aiString name;
	if (material.Get(AI_MATKEY_NAME, name) == AI_SUCCESS) target.name = name.C_Str();
	aiColor4D color;
	bool hasColor = material.Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS ||
		material.Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS;
	if (hasColor) target.color = float4(color.r, color.g, color.b, color.a);
	int twoSided = 0;
	if (material.Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS) target.doubleSided = twoSided != 0;
	float opacity;
	if (material.Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS) target.color.w = opacity;
	target.blend = target.color.w < 1.f;
	target.metallic = 0;
	bool hasMetal = material.Get(AI_MATKEY_METALLIC_FACTOR, target.metallic) == AI_SUCCESS;
	bool hasRoughness = material.Get(AI_MATKEY_ROUGHNESS_FACTOR, target.roughness) == AI_SUCCESS;
	target.pbr = hasMetal || hasRoughness;
	aiColor3D emission;
	if (material.Get(AI_MATKEY_COLOR_EMISSIVE, emission) == AI_SUCCESS &&
		(emission.r > 0 || emission.g > 0 || emission.b > 0))
	{
		target.emission = float4(emission.r, emission.g, emission.b, 1);
		target.pbr = true;
	}
	if (material.GetTextureCount(aiTextureType_METALNESS) || material.GetTextureCount(aiTextureType_DIFFUSE_ROUGHNESS))
		LOG(LOG_TYPE::ATTENTION, "%s has unpacked metallic or roughness maps. Assign a packed map in the material.", name.C_Str());
	return hasColor || target.pbr || target.doubleSided || target.blend;
}
