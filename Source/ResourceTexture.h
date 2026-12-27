#pragma once
#include "Resource.h"

struct TextureData;

enum class TEXTURE_FORMAT
{
	COLOR_INDEX,
	RGB,
	RGBA,
	BGR,
	BGRA,
	LUMINANCE,
	UNKNOWN
};

class ResourceTexture : public Resource
{
public:
	ResourceTexture(std::string uuid);
	~ResourceTexture();

	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	void CleanInstance() override;
	// Saves the choice in the asset metadata.
	void SetLinear(bool value);
	void SetEnvironment(bool value);
	void SetCompressed(bool value);
	void SetMipFilter(bool normal, float cutoff);
	void SetSampling(bool point, bool generateMips);

public:
	TextureData* texture = nullptr;
	// Data such as normal maps skips the sRGB conversion that colors need.
	bool linear = false;
	bool nearest = false;
	bool environment = false;
	bool mipmaps = true;
	bool normalMap = false;
	bool compressed = false;
	float alphaCutoff = 0.f;
	nlohmann::ordered_json sprites = nlohmann::ordered_json::object();

private:
	void Rebuild(bool panorama, bool normal, float cutoff, bool useCompression, bool dataTexture);
	void UpdateSampling(bool dataTexture, bool point, bool generateMips);
};
