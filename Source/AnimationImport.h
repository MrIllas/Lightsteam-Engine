#pragma once

#include "Animation.h"
#include "MeshRenderer.h"
struct aiScene;
class ResourceModel;

namespace Animation
{
	struct Part
	{
		std::string name;
		Meshe mesh;
		std::string material;
		int image = -1;
	};

	struct Model
	{
		Rig rig;
		std::vector<Part> parts;
		std::map<int, std::string> images;
	};

	Rig ImportRig(const aiScene& scene);
	void ReimportClips(ResourceModel& model);
	Model ReadGltf(const std::string& path);
}
