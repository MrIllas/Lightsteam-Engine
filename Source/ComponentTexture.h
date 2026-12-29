#pragma once
#include "Component.h"

#include "TextureImporter.h"

class ComponentTexture : public Component
{
public:
	ComponentTexture(GameObject* owner, std::string uuid);
	~ComponentTexture() override;

	void Init() override;

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

private:
	void TextureDrop();

private:
	Texture texture;
	Texture checkersTexture;

	bool isCheckers;
};
