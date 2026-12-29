#pragma once

#include "SceneSettings.h"
#include "ImGuiUtilities.h"
#include "Nlohmann/json.hpp"

class Application;

class SceneGizmos
{
public:
	GameObject* Draw(Application& app, const SceneSettings& settings);
	void IconsIn(const ImRect& area, std::vector<std::string>& hits) const;

private:
	struct Icon
	{
		ImTextureID texture;
		float4 color;
		bool flipped;
	};
	struct Badge
	{
		GameObject* object;
		float3 position;
		float2 pixel;
		float size, depth;
		std::vector<Icon> icons;
		ImRect shown;
	};

	void Visit(GameObject* object, const SceneSettings& settings, bool active);
	void DrawObject(GameObject* object, const SceneSettings& settings, bool active);
	bool Obscured(const Badge& badge) const;
	GameObject* DrawIcons(const SceneSettings& settings);
	std::map<std::string, ImTextureID> scriptIcons;
	std::vector<Badge> badges;
	nlohmann::ordered_json filters;
};
