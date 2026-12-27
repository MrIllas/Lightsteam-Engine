#include "AssimpUtilities.h"
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <stdexcept>

AssimpUtilities::Scene AssimpUtilities::Import(const std::string& path)
{
	std::unique_ptr<aiPropertyStore, decltype(&aiReleasePropertyStore)> properties(aiCreatePropertyStore(), aiReleasePropertyStore);
	if (!properties) throw std::runtime_error("Cannot initialize model importer.");
	// A motion-only file must stay meshless when Assimp loads it.
	aiSetImportPropertyInteger(properties.get(), AI_CONFIG_IMPORT_NO_SKELETON_MESHES, 1);
	auto flags = aiProcess_Triangulate | aiProcess_OptimizeMeshes | aiProcess_ValidateDataStructure |
		aiProcess_FindInstances | aiProcess_GlobalScale;
	Scene scene(aiImportFileExWithProperties(path.c_str(), flags, nullptr, properties.get()), aiReleaseImport);
	if (!scene) throw std::runtime_error(path + ": " + aiGetErrorString());
	return scene;
}
