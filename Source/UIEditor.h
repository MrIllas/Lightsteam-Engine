#pragma once
#include "ModuleUI.h"
#include "RenderTarget.h"
#include "imgui.h"
struct SceneProperties;
class SceneSettings;
namespace Inspector
{
	class ReferencePicker;
}
namespace UIEditor
{
	void PreserveRect(ModuleUI& ui, GameObject* child, GameObject* parent);
	void Fields(CO_TYPE type, const std::vector<GameObject*>& selection, Inspector::ReferencePicker& references);
	class SceneTool
	{
	public:
		void Toggle();
		bool Active() const;
		bool Dragging() const;
		bool Draw(ModuleUI& ui, SceneProperties& scene, Camera& camera, ImVec2 size, bool input, const SceneSettings& settings);
		bool snap = true;
		bool isolate = false;
		ImVec2 selectionMin{}, selectionMax{};

	private:
		// Where the canvas is in the window.
		struct View
		{
			ImVec2 origin;
			float scale = 1;
			ImVec2 ToScreen(float x, float y) const;
			float2 ToCanvas(const ImVec2& point) const;
		};
		void DrawCanvases(ModuleUI& ui, GameObject* root, Camera& camera, int w, int h);
		bool Visible(const UI::Canvas& canvas, GameObject* root) const;
		void DrawHighlights(const ModuleUI& ui, const SceneProperties& scene, const SceneSettings& settings,
			GameObject* root, const View& view, const UI::Element* selected) const;
		void MoveView(const UI::Element* focused, const ImVec2& size, int w, int h, float fit);
		void Focus(const UI::Element* focused, const ImVec2& size, int w, int h, float fit);
		void BeginDrag(int handle, const UI::Element& item);
		int DrawHandles(const UI::Element& item, const UI::Rect& area, const View& view) const;
		float Align(const ModuleUI& ui, const UI::Element& item, const UI::Rect& moved, const UI::Rect& area, const View& view,
					bool horizontal) const;
		void Drag(const ModuleUI& ui, const UI::Element& item, const UI::Rect& area, const View& view);
		void EditSelected(const ModuleUI& ui, const UI::Element& item, const UI::Rect& area, const View& view, bool locked, bool click);
		GameObject* Hit(ModuleUI& ui, SceneProperties& scene, GameObject* root, const View& view) const;

		bool active = false;
		float zoom = 1;
		ImVec2 pan{}, start{};
		int drag = -1;
		UI::Json original, originalOverrides;
		UI::Rect originalBox;
		std::string target;
		RenderTarget texture;
	};
} // namespace UIEditor
