#pragma once

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Geometry/AABB.h"

#include <vector>
#include "Camera.h"

class FrameBuffer;
class ComponentMeshRenderer;
class MeshRenderer;

class Shader;
class Camera;

struct RenderItem {
    ComponentMeshRenderer* component;
    float4x4 pose;
    AABB bounds;
};

class Renderer
{
public:
	Renderer(){};
	Renderer(float2 size, Camera* camera);
	~Renderer();

	void Init();
	void Start();
	void CleanUp();

	void Render(bool game=true, bool valid=true, const std::vector<RenderItem>& items={});
    unsigned cleanTarget = 0;
    Camera* cleanCamera = nullptr;
    std::vector<size_t> cleanMeshes;
	void Resize(float2 size);

	FrameBuffer* GetFrameBufffer() { return frameBuffer; }

	static void Collect(class GameObject* node, std::vector<RenderItem>& items);

public:
	float2 size = {0, 0};
	int numOfMeshes = 0;
private:
    std::vector<size_t> meshes;

private:
	Camera* owner;
	FrameBuffer* frameBuffer = nullptr;
};

