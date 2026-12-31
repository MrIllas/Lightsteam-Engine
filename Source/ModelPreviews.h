#pragma once

#include "PreviewInputs.h"
#include "ThumbnailCache.h"
#include "TileHover.h"
#include <memory>

class ModelStage;
class Resource;
class ResourceMesh;
class ResourceModel;

// Pictures of models, meshes, prefabs and takes for the Library. The files are read in the
// background and only a few pictures are drawn per frame. Nothing is made during Play.
class ModelPreviews
{
public:
	struct Image : ThumbnailImage
	{
		bool flipY = false;
	};

	ModelPreviews();
	~ModelPreviews();

	// Empty until the picture is ready. A hovered tile plays its take.
	Image Get(Resource& resource, float displaySize, bool hovered = false);
	Image Get(ResourceModel& model, const std::string& clip, float displaySize, bool hovered = false);
	Image Get(ResourceModel& model, const ResourceMesh& mesh, float displaySize);

	// The takes of a model that was read before. The version changes with any list.
	std::vector<std::string> Clips(const Resource& model) const;
	uint64_t ClipVersion() const { return clipVersion; }

	// Call once per frame, after the Library is drawn.
	void Record();
	void Remove(const std::string& id);
	void Clear();

private:
	struct Entry
	{
		Image image;
		int frame = 0;
		std::string asset, clip, mesh;
		int size = 0;
		float length = 0;
		bool requested = false;
		double nextCheck = 0;
		PreviewInputs inputs;
	};

	struct Load;

	struct Stage
	{
		std::unique_ptr<ModelStage> model;
		PreviewInputs inputs;
		double lastUse = 0;
	};

	struct Hover
	{
		TileHover tile;
		double last = 0;
		float time = 0;
		Image image;
	};

	using Entries = std::map<std::string, Entry>;
	using Stages = std::map<std::string, Stage>;

	Image Find(Resource& resource, const std::string& clip, const std::string& mesh, float displaySize, bool hovered);
	Image Play(const std::string& key, Entry& entry);
	void StopHover();
	bool Wanted(const Entry& entry) const;
	ModelStage* Ready(const std::string& asset);
	void FinishLoads();
	void DrawRequested();
	void StartLoads();
	bool StartLoad(const std::string& asset);
	void ReleaseStages();
	void Replace(Entry& entry, const Image& image);
	void Fail(const std::string& asset, const PreviewInputs& inputs);
	static Image Draw(ModelStage& stage, const Entry& entry, float seconds);

	Entries entries;
	std::vector<Load> loads;
	Stages stages;
	Hover hover;
	// Joint names by project file, and takes by asset ID.
	std::map<std::string, std::vector<std::string>> joints, clips;
	uint64_t clipVersion = 0;
	// The interface may still show these until its next frame.
	std::vector<Graphics::Handle> replaced;
	int frame = 0;
	int checks = 0;
};
