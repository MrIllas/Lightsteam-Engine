#pragma once
#include "ModuleUI.h"
#include "RenderTarget.h"
#include "imgui.h"
struct SceneProperties;
namespace UIEditor
{
	void PreserveRect(ModuleUI& ui, GameObject* child, GameObject* parent);
	void Fields(CO_TYPE type, const std::vector<GameObject*>& selection);
	class SceneTool
	{
	  public:
		void Toolbar();
		bool Draw(ModuleUI& ui, SceneProperties& scene, Camera& camera, ImVec2 size);

	  private:
		bool active = false, snap = true, isolate = false;
		float zoom = 1;
		ImVec2 pan{}, start{};
		int drag = -1;
		UI::Json original, originalOverrides;
		UI::Rect originalBox;
		std::string target;
		RenderTarget texture;
	};
} // namespace UIEditor
