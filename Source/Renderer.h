#pragma once

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Geometry/AABB.h"

#include <queue>

class FrameBuffer;
class ComponentMeshRenderer;
class MeshRenderer;

class Shader;
class Camera;

class Renderer
{
public:
	Renderer(){};
	Renderer(float2 size, Camera* camera);
	~Renderer();

	void Init();
	void Start();
	void CleanUp();

	void Render(bool game = true);
    unsigned cleanTarget = 0;
    Camera* cleanCamera = nullptr;
    std::queue<ComponentMeshRenderer*> cleanMeshes;
	void Resize(float2 size);

	FrameBuffer* GetFrameBufffer() { return frameBuffer; }

	void QueueMesh(ComponentMeshRenderer* mesh);

public:
	float2 size = {0, 0};
	int numOfMeshes = 0;
private:
	void PreUpdate(bool game);
	void Update(bool game);
	void PostUpdate();

	//std::vector<MeshRenderer*> meshes;
	std::queue<ComponentMeshRenderer*> meshes;

private:
	Camera* owner;
	FrameBuffer* frameBuffer = nullptr;
};

