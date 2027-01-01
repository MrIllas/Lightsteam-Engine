#pragma once
#include "Resource.h"
#include "Graphics.h"
#include <array>
#include <memory>

class Material;
class Shader;

class CameraAsset : public Resource
{
public:
	using Json = nlohmann::ordered_json;
	CameraAsset(std::string id, RESOURCE_TYPE kind);
	CameraAsset(std::string id, RESOURCE_TYPE kind, const Json& snapshot);
	std::string problem;
	~CameraAsset() override;
	static CameraAsset* Find(const std::string& id, RESOURCE_TYPE kind);
	static Json Validate(RESOURCE_TYPE kind, const Json& values);
	// Whether the material can run as a full-screen effect.
	static bool IsEffect(const std::string& id);
	static bool IsEffect(const Shader* shader);
	// Checks references on creation and on changes to an existing profile.
	static void CheckProfile(const Json& settings, const Json* previous = nullptr);
	static void ValidateGenerator(const std::string& id);
	Json RuntimeSetting(const std::string& key, const Json& value);
	// Reads or changes one value in Play. The name is a built-in effect or the ID of a full-screen material.
	Json RuntimeEffect(const std::string& name, const std::string& key, const Json& value);
	void ResetOverrides();
	void Import();
	void Store(const Json& values);
	// Uses the settings without writing the file.
	void Try(const Json& values);
	Json Stored() const;
	const Json& Settings();
	std::shared_ptr<const class PostProfile> Effects();
	std::shared_ptr<const class SceneLighting> Lighting();
	void CleanInstance() override;

	Graphics::Handle NextImage();
	void Generate(uint64_t frame);
	void Publish(uint64_t frame);
	void RestoreImage(std::span<const uint8_t> pixels, uint64_t frame);
	inline static uint64_t revision = 0;
	Graphics::Handle image = 0;
	uint64_t lastUpdate = 0;
	std::unique_ptr<Material> sky;
	Graphics::TextureBinding Environment(Graphics::ViewData& view, const SceneLighting* scene = nullptr);
	Graphics::ReflectionMaps Reflections(Graphics::ViewData& view);
	Graphics::Handle triangle = 0;

private:
	Graphics::Handle cubemap = 0;
	uint64_t faceRevision = 0;
	std::array<uint64_t, 6> faceSources{};
	std::unique_ptr<class TextureLease> panorama;
	std::unique_ptr<class TextureLease> probes[2];
	std::shared_ptr<const class PostProfile> effects;
	std::shared_ptr<const class SceneLighting> lighting;
	Json Check(const Json& values);
	void Use(Json next);
	Json settings, authored;
	Graphics::Handle pending = 0;
	Graphics::Handle lastGenerator = 0;
};
