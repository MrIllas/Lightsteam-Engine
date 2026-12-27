#pragma once
#include "Module.h"
#include "UIRenderer.h"
#include "UIStyle.h"
#include <set>
#include <SDL3/SDL.h>
class ModuleUI final : public Module
{
public:
	explicit ModuleUI(Application* application);
	bool Init() override;
	bool CleanUp() override;
	void Frame(GameObject* root, int w, int h, Camera& camera);
	void Draw(int w, int h, Camera& camera);
	void DrawTextures(Camera& camera);
	void PreviewFeeds(GameObject* root, const std::vector<Camera*>& cameras, const struct RenderScene& scene,
		uint64_t frame, const std::set<std::string>& allowed);
	std::set<std::string> textureConflicts;
	bool HasOverlay(GameObject* node) const;
	void Input(uint8_t* keys, uint8_t* buttons, float& wheel, float x, float y);
	void RunAction(const std::string& id, const std::string& event, const UI::Json& value);
	UI::Json FinishEvents();
	bool ConsumesMouse(int button) const;
	bool ConsumesWheel() const;
	void ResetScene();
	void MatchTarget(int& w, int& h, float& x, float& y);
	void PreviewPrefab(GameObject* root, int width, int height);
	void DrawPreview(GameObject* root, int width, int height, Camera& camera, bool spatialOnly);
	void Handle(const SDL_Event& event);
	UI::Json Command(GameObject* node, const std::string& key, const UI::Json& data);
	UI::Element* Lookup(const std::string& id);
	UI::Styles styles;
	UI::Renderer renderer;
	std::vector<UI::Canvas> canvases;
	UI::Json events = UI::Json::array();
	std::string focus, hover, pressed;
	bool consumeKeys = false;

private:
	using Targets = std::vector<UI::Element*>;

	// What the pointer and the navigation keys can reach this frame.
	struct Reach
	{
		Targets targets;
		UI::Element* hit = nullptr;
		GameObject* scroll = nullptr;
		float2 pointer = float2::zero; // In the space of the canvas that was hit.
		bool modal = false;
	};

	void CollectCanvases(GameObject* root, GameObject* node, Camera& camera);
	UI::Rect CanvasArea(GameObject* root, const UI::Json& settings, Camera& camera) const;
	void AddDropdown(UI::Canvas& canvas, UI::Element item) const;
	void AddTooltip(UI::Canvas& canvas, UI::Element item) const;

	void Layout(UI::Canvas& canvas, GameObject* node, UI::Rect rect, UI::Rect clip, float scale, float alpha, bool input,
		std::vector<std::string>& sources, float angle);
	std::vector<UI::Cell> ArrangeChildren(UI::Canvas& canvas, GameObject* node, UI::Rect rect, float scale,
		std::vector<std::string>& sources);
	const char* ControlState(GameObject* node, const ComponentUI& control) const;
	UI::Json ResolveStyle(UI::Canvas& canvas, GameObject* node, const std::string& state, const std::vector<std::string>& sources);
	void FitContent(GameObject* node, const UI::Json& style, float scale, UI::Rect& box);
	void DescribeField(GameObject* field, UI::Json& style) const;
	void BindList(GameObject* node, UI::Rect rect, float scale);

	std::optional<float2> ScreenPosition(const std::string& id) const;
	std::optional<float2> PointerOn(const UI::Canvas& canvas, float x, float y) const;
	std::optional<float2> PointerOnSurface(const UI::Canvas& canvas, const LineSegment& ray) const;
	std::optional<float2> PointerInWorld(const UI::Canvas& canvas, const LineSegment& ray, Camera& camera) const;
	Reach FindReach(float x, float y);
	GameObject* Reachable(const std::string& id);
	void SetFocus(GameObject* node);
	void SetHover(GameObject* node);
	void SetValue(ComponentUI& bar, float fraction);
	void Scroll(GameObject* node, float wheel);
	float ScrollLimit(GameObject* node);
	void ConsumeButtons(const uint8_t* buttons, GameObject* hot, GameObject* held, bool modal);
	void UsePointer(const Reach& reach, const uint8_t* buttons);
	void HoldPointer(GameObject* held);
	void ReleasePointer(GameObject* held, const Reach& reach);
	void FireLinks(GameObject* node, const float2& point);
	void Activate(GameObject* node);
	void ActivateToggle(ComponentUI& toggle);
	void ActivateDropdown(ComponentUI& dropdown);
	void Navigate(const Targets& targets, const uint8_t* keys, const std::set<int>& gamepad);
	GameObject* NextTarget(const Targets& targets, GameObject* current, bool back) const;
	GameObject* TargetTowards(const Targets& targets, GameObject* current, const std::string& direction);
	void EditText(GameObject* node, uint8_t* keys, std::string text);
	void Fire(GameObject* node, const std::string& event, UI::Json value = nullptr);

	UI::ClayUtilities clay;
	std::string textInput, rootId, popup, lastTarget, editing;
	size_t caret = 0, selection = 0;
	int selectedOption = -1;
	double hoverTime = 0;
	float2 pointer = float2::zero; // On the canvas of the pressed element.
	std::optional<float2> grab; // Where the pressed element was first held.
	float2 lastDrag = float2::zero;
	double lastClick = -1;
	uint64_t generation = 0;
	uint8_t consumedButtons = 0; // One bit for each mouse button.
	bool holding = false; // The pressed element follows the pointer.
	bool dragging = false;
	std::set<int> pad;
	std::map<SDL_JoystickID, SDL_Gamepad*> controllers;
	bool gamepads = false;
	int frameWidth = 0, frameHeight = 0;
	bool previewOnly = false;
};
