#pragma once
#include "Component.h"

class Material;
class Shader;
struct ResourceProperties;

class ComponentMaterial : public Component
{
public:
	ComponentMaterial(GameObject* owner, std::string uuid);
	~ComponentMaterial() override;

	void Init() override;
	void Update() override;

	void UpdateGUI() override;
	

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

private:
	void UpdateDragDrop();
	void ShaderSelectorCombo();
	void ShaderCustomGUI();

	ResourceProperties* resInstance = nullptr;

public:
	void Isolate();
	void CopyRuntime(Material& source);
	std::string missingMaterial;
	bool isolated = false;
	Material* material = nullptr;
};

