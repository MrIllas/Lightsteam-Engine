#pragma once
#include "Resource.h"

class MeshRenderer;

class ResourceMesh : public Resource
{
public:
	ResourceMesh(std::string uuid);
	~ResourceMesh();

	void CleanInstance() override;
	void PlanDelete() override;


	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;

public:
	MeshRenderer* meshRenderer = nullptr;
	std::string modelUuid;
};

