#pragma once
#include "Resource.h"
#include <memory>

class Material;

// Every user of the asset shares one Material. It unloads with its last user.
class ResourceMaterial : public Resource
{
public:
	ResourceMaterial(std::string uuid);
	~ResourceMaterial();

	void ImportToProject();

	// Null when the file cannot be read. Problem() then holds the reason.
	std::shared_ptr<Material> Get();
	std::shared_ptr<Material> Loaded() const { return material.lock(); }
	const std::string& Problem() const { return problem; }

	// Write the loaded values to the asset.
	void Store();
	// Return the loaded material to the saved values.
	void Reload();
	// Engine packages are shared by every scene and stay unchanged.
	bool Editable() const { return assetsFile.starts_with("Assets/"); }

private:
	void Read(Material& target) const;

	std::weak_ptr<Material> material;
	std::string problem;
};
