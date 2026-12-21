#include "ResourceMesh.h"

#include "MeshRenderer.h"

ResourceMesh::ResourceMesh(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MESH)
{

}

ResourceMesh::~ResourceMesh()
{

}

void ResourceMesh::CleanInstance()
{
	if (meshRenderer == nullptr) return;

	LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading mesh '%s' from memory!", libraryFile.c_str());
	RELEASE(meshRenderer);
	meshRenderer = nullptr;
	referenceCount = 0;
}

void ResourceMesh::PlanDelete()
{
	if (meshRenderer == nullptr) return;

	meshRenderer->planDelete = true;
}

nlohmann::JsonData ResourceMesh::SaveUnique(nlohmann::JsonData data)
{
	data.SetString("Uuid", uuid);
	data.SetString("Library Path", libraryFile);

	return data;
}