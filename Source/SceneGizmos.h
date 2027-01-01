#pragma once

#include "SceneSettings.h"
#include "Tools/ImGuiUtilities.h"
#include "Nlohmann/json.hpp"
#include <unordered_set>

class Application;

class SceneGizmos
{
public:
	GameObject* Draw(Application& app, const SceneSettings& settings);
	void IconsIn(const ImRect& area, std::vector<std::string>& hits) const;
	bool HasIcon(GameObject* object) const;
	bool OverCluster() const;
	void OpenCluster(bool picking);
	GameObject* ChooseNode(bool picking);

private:
	struct Badge
	{
		GameObject* object;
		float3 position;
		float2 pixel;
		float size, depth;
		SceneHighlight highlight;
		ImTextureID texture = 0;
		float4 color{1, 1, 1, 1};
		bool flipped = false;
		ImRect shown;
	};

	void Visit(GameObject* object, const SceneSettings& settings, bool active);
	void DrawObject(GameObject* object, const SceneSettings& settings, bool active);
	bool Obscured(const Badge& badge) const;
	GameObject* DrawIcons(const SceneSettings& settings);
	GameObject* DrawCluster(std::vector<Badge*>& members, GameObject* active);
	GameObject* DrawBadge(Badge& badge);
	static bool DrawChoice(const Badge& badge, bool interactive);
	std::map<std::string, ImTextureID> scriptIcons;
	std::vector<Badge> badges;
	std::unordered_set<GameObject*> marked;
	std::vector<Badge*> hovered;
	std::vector<std::string> choices;
	bool choosingReference = false;
	nlohmann::ordered_json filters;
};
