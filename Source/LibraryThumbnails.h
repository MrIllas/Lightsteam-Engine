#pragma once
#include "Graphics.h"
#include "FontPreview.h"
#include "ModelPreviews.h"
#include "ScenePreviews.h"
#include <filesystem>
#include <memory>
#include <unordered_map>

class AssetPreview;
class ResourceMaterial;
class ResourceTexture;

// Only handles created by this cache are owned here. Scene textures are borrowed
// for the current draw call and remain under resource reference counting.
class LibraryThumbnails
{
public:
	LibraryThumbnails();
	~LibraryThumbnails();

	struct Preview
	{
		Graphics::Handle handle = 0;
		int width = 0, height = 0;
		bool flipY = false;
		int sourceWidth = 0, sourceHeight = 0;
	};

	FontPreview fonts;
	ScenePreviews scenes;
	ModelPreviews models;
	void BeginFrame();
	Preview Get(ResourceTexture& resource, float displaySize = 128);
	Preview Get(ResourceMaterial& resource, float displaySize = 128);
	void Remove(const std::string& id);
	void Clear();

private:
	struct Cached
	{
		Preview preview;
		int resolution = 0;
		std::filesystem::file_time_type modified;
		uint64_t lastUsed = 0;
		double checkAfter = 0;
		size_t slots = 0;
		uint64_t resources = 0, materialRevision = 0, shaderRevision = 0;
		std::string shader;
	};

	Cached* Reserve(const std::string& id, int resolution, size_t slots);
	std::unique_ptr<AssetPreview> materialPreview;
	std::unordered_map<std::string, Cached> cache;
	size_t usedSlots = 0;
	uint64_t frame = 0;
	int remaining = 0;
};
