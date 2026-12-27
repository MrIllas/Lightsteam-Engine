#pragma once
#include <assimp/cimport.h>
#include <memory>
#include <string>

namespace AssimpUtilities
{
	using Scene = std::unique_ptr<const aiScene, decltype(&aiReleaseImport)>;
	Scene Import(const std::string& path);
}
