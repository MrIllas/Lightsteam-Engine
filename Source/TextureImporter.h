#pragma once

#include "Globals.h"
#include "MathGeoLib/include/Math/float4.h"

#include <iostream>
#include <array>
#include <functional>
#include <vector>

#define PROJECT_TEXTURE "Project/Textures/"

typedef unsigned int uint;

struct Texture
{
	unsigned int id = 0;
	std::string resUuid;
	std::string path;
	uint w = 0, h = 0;
};

struct TextureData
{
	Texture texture;
	// Small bottom-up CPU sample retained from upload. Zero scale = unavailable.
	static constexpr int sampleSide = 8;
	std::array<uint8_t, sampleSide * sampleSide * 4> lighting{};
	float lightingScale = 0;
};

class ResourceTexture;

class TextureImporter
{
public:
	TextureImporter();
	~TextureImporter();

	static bool DecodeUI(const std::string& path, int& width, int& height, std::vector<uint8_t>& pixels);
	static bool DecodeLighting(const std::string& path, bool linear, int& width, int& height,
		std::vector<float4>& pixels);
	static float3 SampleDaylight(const float3& direction, bool sun = true);
	static TextureData* ImportTexture(std::string filePath, bool nearest = false, bool mipmaps = false, bool linear = false);
	static int ImportResourceIcon(std::string filePath, bool monochrome = true);

	static Texture ImportFromProject(ResourceTexture* resource);
	static void ImportToProject(ResourceTexture* resource);
	static std::string EncodeColorDDS(const uint8_t* pixels, int width, int height, bool environment,
		bool normalMap = false, float alphaCutoff = 0.f);

	static uint CreateDaylight(bool sun = true);
	static uint CreateEnvironment(const std::function<float3(const float3&)>& sample);
	static void CheckerImage();

public:
	static Texture checkers;
};
