#pragma once
#include "Resource.h"
#include "Graphics.h"
#include <memory>

class Material;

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
	void Import();
	void Store(const Json& values);
	const Json& Settings();
	void CleanInstance() override;

	Graphics::Handle NextImage();
	void Publish(uint64_t frame);
	inline static uint64_t revision = 0;
	Graphics::Handle image = 0;
	uint64_t lastUpdate = 0;
	std::unique_ptr<Material> sky;
	Graphics::Handle triangle = 0;

private:
	Json settings;
	Graphics::Handle pending = 0;
};
