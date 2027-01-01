#pragma once
#include "Resource.h"
#include <memory>

class Material;
class Shader;

// Every user of the asset shares one Material. It unloads with its last user.
class ResourceMaterial : public Resource
{
public:
	ResourceMaterial(std::string uuid);
	~ResourceMaterial();

	void ImportToProject();

	// Null when the file cannot be read. Problem() then holds the reason.
	std::shared_ptr<Material> Get();
	// A menu can inspect the imported shader without loading every material's properties.
	Shader* GetShader();
	std::shared_ptr<Material> Loaded() const { return material.lock(); }
	const std::string& Problem() const { return problem; }
	uint64_t Revision() const { return revision; }
	void NotifyEdited() { ++revision; }

	// Write the loaded values to the asset.
	void Store();
	// Whether the asset already has the loaded values.
	bool Stored() const;
	// Return the loaded material to the saved values.
	void Reload();
	// Engine packages are shared by every scene and stay unchanged.
	bool Editable() const;

private:
	void Read(Material& target) const;

	std::weak_ptr<Material> material;
	std::string importedShader;
	uint64_t revision = 0;
	std::string problem;
};
