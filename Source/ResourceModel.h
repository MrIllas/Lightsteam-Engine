#pragma once
#include "Resource.h"

#include <memory>
namespace Animation { struct Rig; }
class ResourceMesh;

class ResourceModel : public Resource
{
public:
	ResourceModel(std::string uuid);
	void PlanDelete() override;

	void CleanMeshInstances();

protected:
	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

public:
	std::vector<ResourceMesh*> meshes;
	nlohmann::ordered_json importedMaterials = nlohmann::ordered_json::object();
	std::shared_ptr<const Animation::Rig> AnimationRig();
	bool HasRig() const { return rigLoaded; }
	// Takes a rig that was already read from the project file, with the clip edits.
	void SetRig(std::shared_ptr<const Animation::Rig> loaded);
	void ReleaseRig();

	// What the Animation window changed in the imported clips, by clip name.
	const nlohmann::ordered_json& ClipEdits() const { return clipEdits; }
	uint64_t ClipRevision() const { return clipRevision; }
	void SetClipEdits(nlohmann::ordered_json edits);

private:
	std::shared_ptr<const Animation::Rig> rig;
	bool rigLoaded = false;
	nlohmann::ordered_json clipEdits = nlohmann::ordered_json::object();
	uint64_t clipRevision = 0;
};
