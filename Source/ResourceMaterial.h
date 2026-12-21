#pragma once
#include "Resource.h"

class Material;
class ComponentMaterial;

class ResourceMaterial : public Resource
{
public:
	ResourceMaterial(std::string uuid);
	~ResourceMaterial();

	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	void CleanInstance() override;
	void PlanDelete() override;

	void ImportToLibrary(Material* material = nullptr);
	void ImportFromLibrary(ComponentMaterial* component);

	Material* GetMaterial() { return material; }
	void SetMaterialToComponent(ComponentMaterial* component);
	void RemoveMaterialFromComponent(ComponentMaterial* component);

private:
	Material* material = nullptr;
	std::vector<ComponentMaterial*>* componentRef = nullptr;
};

