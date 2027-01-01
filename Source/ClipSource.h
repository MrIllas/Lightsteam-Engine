#pragma once
#include "Animation.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class ModuleResources;
class ResourceModel;

// A clip that the Animation window can open. It belongs to a model, or has its own .lsanim file.
struct ClipSource
{
	using Json = Animation::Json;

	std::string asset; // ID of the model or the file.
	std::string name;
	bool file = false;

	std::string Key() const { return asset + "/" + name; }
	std::string Path() const;
	bool Writable() const;

	// The saved changes, or null.
	Json ReadEdit() const;
	void WriteEdit(const Json& edit) const;
	// Changes when the clip was saved, here or by another program.
	uint64_t Stamp() const;
};

// A model as it was imported, without the edits of its clips.
struct AnimatedModel
{
	static std::shared_ptr<const AnimatedModel> Read(ResourceModel& model);
	bool Current(const ResourceModel& model) const;

	std::string id;
	Animation::Json rows;
	Animation::Rig rig;

private:
	std::string file;
	std::filesystem::file_time_type written;
};

namespace ClipAssets
{
	void Saved(const std::string& asset);
	// The unedited bones and clip of a file. Throws when it cannot be read.
	Animation::Rig ReadFile(const ClipSource& clip);
	// The clip files in the folder that fit the model.
	std::vector<ClipSource> InFolder(const std::string& folder, const AnimatedModel* model);
	// Writes a new .lsanim file and returns its ID.
	std::string Create(ModuleResources& resources, const std::string& folder, const std::string& name, const Animation::Rig& take);
}
