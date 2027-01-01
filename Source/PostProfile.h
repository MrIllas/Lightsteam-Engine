#pragma once

#include "PostEffects.h"
#include <filesystem>
#include <set>
#include <string>
#include <vector>

class CameraAsset;
class GameObject;
struct RenderScene;

// The effects of one post-processing asset, ready to draw. Every camera of a scene shares them.
class PostProfile
{
public:
	using Json = nlohmann::ordered_json;
	static constexpr size_t maximumMaterials = 8;

	explicit PostProfile(const Json& values);
	static Json Validate(const Json& values);
	// The values of an effect that was just added.
	static Json Start(const PostEffect& effect);
	// The names of the built-in effects and the IDs of the materials in the asset, in drawing order.
	static Json List(const Json& values);
	static std::string CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const Json& values);
	// The asset of the scene, or the project default while the scene has none.
	static CameraAsset* Find(const GameObject& root);
	static CameraAsset* Find(const std::string& sceneProfile);
	static void Collect(const GameObject& root, RenderScene& scene);

	bool Active() const;
	// The Scene view can hide effects by name, or materials by ID, without changing the asset.
	PostProfile Without(const std::set<std::string>& hidden) const;

	PostSettings settings;
	// Full-screen materials by ID. The final ones draw after every built-in effect, on the finished picture.
	std::vector<std::string> materials, finalMaterials;

private:
	void Resolve(const std::set<std::string>& hidden);

	PostSettings authored;
	std::vector<const PostEffect*> enabled;
};
