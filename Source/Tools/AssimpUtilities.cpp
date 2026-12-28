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

namespace
{
	bool ReadCoordinates(const aiMaterial& source, aiTextureType type, Animation::Surface& surface, const char* slot)
	{
		aiString path;
		unsigned uv = 0;
		aiTextureMapMode modes[3]{};
		if (source.GetTexture(type, 0, &path, nullptr, &uv, nullptr, nullptr, modes) != AI_SUCCESS) return false;
		if (uv > 1) throw std::runtime_error(std::string(slot) + " requires an unsupported UV set");
		auto wrap = [](aiTextureMapMode mode)
		{
			if (mode == aiTextureMapMode_Clamp) return TextureWrap::Clamp;
			if (mode == aiTextureMapMode_Mirror) return TextureWrap::Mirror;
			return TextureWrap::Repeat;
		};
		auto& map = surface.maps[slot];
		map.uv = int(uv);
		map.sampling.wrapU = wrap(modes[0]);
		map.sampling.wrapV = wrap(modes[1]);
		return true;
	}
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
	if (!ReadCoordinates(material, aiTextureType_BASE_COLOR, target, "albedo"))
		ReadCoordinates(material, aiTextureType_DIFFUSE, target, "albedo");
	const bool normals = ReadCoordinates(material, aiTextureType_NORMALS, target, "normalMap");
	const bool occlusion = ReadCoordinates(material, aiTextureType_AMBIENT_OCCLUSION, target, "occlusionMap");
	const bool emissive = ReadCoordinates(material, aiTextureType_EMISSIVE, target, "emissionMap");
	const bool metal = ReadCoordinates(material, aiTextureType_METALNESS, target, "metallicRoughness");
	const bool rough = ReadCoordinates(material, aiTextureType_DIFFUSE_ROUGHNESS, target, "metallicRoughness");
	if (metal && !hasMetal) target.metallic = 1;
	if (emissive) target.emission = float4(1, 1, 1, 1);
	target.pbr = hasMetal || hasRoughness || metal || rough || normals || occlusion || emissive;
	if (target.maps.contains("albedo") && target.maps.at("albedo").uv == 1) target.pbr = true;
	aiColor3D emission;
	if (material.Get(AI_MATKEY_COLOR_EMISSIVE, emission) == AI_SUCCESS &&
		(emission.r > 0 || emission.g > 0 || emission.b > 0))
	{
		target.emission = float4(emission.r, emission.g, emission.b, 1);
		target.pbr = true;
	}
	return hasColor || target.pbr || target.doubleSided || target.blend;
}
