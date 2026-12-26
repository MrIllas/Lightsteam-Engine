#pragma once

#include "Globals.h"

#include <iostream>
#include <vector>

#define PROJECT_TEXTURE "Project/Textures/"

typedef unsigned int uint;

struct Texture
{
	unsigned int id = 0;
	std::string resUuid;
	std::string path;
	uint w = 0, h = 0;
	int count = -1;
};

struct TextureData
{
	TextureData()
	{
	}
	Texture texture;
	BYTE* data = nullptr;
};

class ResourceTexture;

class TextureImporter
{
public:
	TextureImporter();
	~TextureImporter();

	static bool DecodeUI(const std::string& path, int& width, int& height, std::vector<uint8_t>& pixels);
	static TextureData* ImportTexture(std::string filePath);
	static int ImportResourceIcon(std::string filePath, bool monochrome = true);

	static Texture ImportFromProject(ResourceTexture* resource);
	static void ImportToProject(ResourceTexture* resource);

	static void CheckerImage();

public:
	static Texture checkers;
};
