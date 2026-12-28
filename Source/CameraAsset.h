#pragma once
#include "Resource.h"
#include "Graphics.h"
#include "RenderProfile.h"
#include <array>
#include <memory>

class Material;

struct RenderStyle
{
	RenderProfile profile = RenderProfile::Inherit;
	PostSettings post;
	std::vector<std::string> effects;
};

class CameraAsset : public Resource
{
public:
	using Json = nlohmann::ordered_json;
	CameraAsset(std::string id, RESOURCE_TYPE kind);
	CameraAsset(std::string id, RESOURCE_TYPE kind, const Json& snapshot);
	void SwapOutput(CameraAsset& other);
	std::string problem;
	~CameraAsset() override;
	static CameraAsset* Find(const std::string& id, RESOURCE_TYPE kind);
	static Json Validate(RESOURCE_TYPE kind, const Json& values);
	static void ValidateGenerator(const std::string& id);
	Json RuntimeSetting(const std::string& key, const Json& value);
	void ResetOverrides();
	void Import();
	void Store(const Json& values);
	const Json& Settings();
	const RenderStyle& Style();
	std::shared_ptr<const class SceneLighting> Lighting();
	void CleanInstance() override;

	Graphics::Handle NextImage();
	void Generate(uint64_t frame);
	void Publish(uint64_t frame);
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
	std::unique_ptr<RenderStyle> style;
	std::shared_ptr<const class SceneLighting> lighting;
	Json settings, authored;
	Graphics::Handle pending = 0;
	Graphics::Handle lastGenerator = 0;
};
