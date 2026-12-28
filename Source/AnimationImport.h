#pragma once

#include "Animation.h"
#include "MeshRenderer.h"
#include "TextureSampling.h"
struct aiScene;
class ResourceModel;

namespace Animation
{
	struct Part
	{
		std::string name;
		Meshe mesh;
		std::string material;
		int sourceMaterial = -1;
	};

	struct SurfaceMap
	{
		int image = -1;
		int uv = 0;
		float4 transform = float4(1, 1, 0, 0);
		float rotation = 0;
		bool nearest = false;
		bool mipmaps = true;
		TextureSampling sampling{.anisotropic = true};
	};

	struct Surface
	{
		std::string name;
		bool pbr = false;
		bool doubleSided = false;
		bool blend = false;
		bool unlit = false;
		float cutoff = 0;
		float metallic = 1;
		float roughness = 1;
		float normalScale = 1;
		float occlusionStrength = 1;
		float4 color = float4(1, 1, 1, 1);
		float4 emission = float4(0, 0, 0, 1);
		std::map<std::string, SurfaceMap> maps;
	};

	struct Model
	{
		Rig rig;
		std::vector<Part> parts;
		std::map<int, std::string> images;
		std::map<int, Surface> materials;
	};

	void GenerateTangents(Meshe& mesh, Skin* skin, bool flippedV, bool useUV1);
	Rig ImportRig(const aiScene& scene);
	void ReimportClips(ResourceModel& model);
	Model ReadGltf(const std::string& path);
}
