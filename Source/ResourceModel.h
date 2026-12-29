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
	void ReleaseRig();

private:
	std::shared_ptr<const Animation::Rig> rig;
	bool rigLoaded = false;
};
