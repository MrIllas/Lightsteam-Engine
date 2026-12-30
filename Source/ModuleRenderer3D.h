#ifndef __MODULERENDERER3D_H__
#define __MODULERENDERER3D_H__

#include "Module.h"
#include "Graphics.h"
#include <functional>
#include "Renderer.h"

#include <SDL3/SDL.h>

struct RenderProperties
{
public:
	bool vsync = false;

	static RenderProperties* Instance();

	static void Delete();

	void ToggleVsync();

private:
	static RenderProperties* rProps;
};

struct NativeWindowProperties;
struct CameraProperties;

struct GameCameras
{
	Camera* primary = nullptr;
	std::vector<Camera*> screen, feeds;

	void Collect(GameObject* node, CameraProperties* bound = nullptr);
};

class ModuleRenderer3D : public Module
{
public:
	ModuleRenderer3D(Application* app, bool startEnabled = true);
	~ModuleRenderer3D();

	bool Init();
	UpdateStatus PreUpdate();
	UpdateStatus PostUpdate();
	bool CleanUp();

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

	void OnResize(int width, int height);
	std::function<void()> afterPresent;
	uint64_t initialFrame = 0;
	float2 offscreenSize = float2::zero;

private:
	RenderScene scene;
	Graphics::Frame frame;
	RenderProperties* rProps = nullptr;
	NativeWindowProperties* nativeWindowProps = nullptr;
	CameraProperties* cProps = nullptr;
};

#endif // !__MODULERENDERER3D_H__
