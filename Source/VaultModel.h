#pragma once

#include "AnimationImport.h"
#include "EmberMedia.h"

namespace AssetVault
{
	struct ViewportCamera;

	struct ModelMap
	{
		std::string requested, path, error;
		bool enabled = true;
		std::shared_ptr<const Ember::Picture> picture;
	};

	struct VaultModel
	{
		Animation::Model model;
		std::map<int, std::map<std::string, ModelMap>> textures;
		std::vector<std::string> inputs;
		bool showTextures = true;
		bool missingTextures = false;
		std::string error;
	};

	VaultModel LoadModel(const std::filesystem::path& root, const std::string& path);
	std::string ResolveTexture(const std::filesystem::path& root, std::filesystem::path folder,
		const std::string& requested);
	bool AssignTexture(VaultModel& asset, int material, const std::string& map,
		const std::filesystem::path& root, const std::string& path);
	Ember::Picture RenderModel(const VaultModel& asset, const std::vector<std::vector<Vertex>>& posed,
		int size, float yaw, float pitch, float3 center, float span, const std::vector<float4x4>& world = {},
		const ViewportCamera* camera = nullptr);
}
