#pragma once
#include <assimp/cimport.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

struct aiMaterial;
namespace Animation
{
	struct Surface;
}

namespace AssimpUtilities
{
	using Scene = std::unique_ptr<const aiScene, decltype(&aiReleaseImport)>;
	using ResolvePath = std::function<std::filesystem::path(const std::string&)>;
	Scene Import(const std::string& path, const ResolvePath& resolve = {});
	double FrameRate(const aiScene& scene, const std::string& sourcePath);
	bool ReadSurface(const aiMaterial& material, Animation::Surface& target);
}
