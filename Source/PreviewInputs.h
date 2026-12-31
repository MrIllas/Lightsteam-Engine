#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

class Material;

// The files and assets behind a picture. The picture is out of date when one of them changes.
class PreviewInputs
{
public:
	void AddFile(const std::string& path);
	void AddAsset(const std::string& id);
	// Covers the material, its shader and the textures it uses.
	void AddMaterial(const Material& material);
	// Any new or removed model can change the picture.
	void AddModels();
	bool Changed();

private:
	std::map<std::string, std::filesystem::file_time_type> files;
	std::map<std::string, std::string> assets;
	std::string models;
	uint64_t modelLookup = 0;
};
