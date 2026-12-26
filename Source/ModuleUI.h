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
	bool HasOverlay(GameObject* node) const;
	void Input(uint8_t* keys, uint8_t* buttons, float& wheel, float x, float y);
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
	bool consumeMouse = false, consumeKeys = false;

  private:
	UI::ClayUtilities clay;
	void Layout(UI::Canvas& canvas, GameObject* node, UI::Rect rect, UI::Rect clip, float scale, float alpha, bool input,
				std::vector<std::string>& sources, float angle);
	void BindList(GameObject* node, UI::Rect rect, float scale);
	void Fire(GameObject* node, const std::string& event, UI::Json value = nullptr);
	void EditText(GameObject* node, uint8_t* keys, std::string text);
	std::string textInput, rootId, popup, lastTarget, editing;
	size_t caret = 0, selection = 0;
	int selectedOption = -1;
	double hoverTime = 0;
	float pressX = 0, pressY = 0, lastX = 0, lastY = 0;
	double lastClick = -1;
	uint64_t generation = 0;
	bool dragging = false;
	std::set<int> pad;
	std::map<SDL_JoystickID, SDL_Gamepad*> controllers;
	bool gamepads = false;
	int frameWidth = 0, frameHeight = 0;
	bool previewOnly = false;
};
