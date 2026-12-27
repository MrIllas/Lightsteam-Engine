#pragma once
#include <assimp/cimport.h>
#include <memory>
#include <string>

struct aiMaterial;
namespace Animation { struct Surface; }

namespace AssimpUtilities
{
	using Scene = std::unique_ptr<const aiScene, decltype(&aiReleaseImport)>;
	Scene Import(const std::string& path);
	bool ReadSurface(const aiMaterial& material, Animation::Surface& target);
}
