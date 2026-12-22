#include "Renderer.h"
#include "Gizmos/Gizmos.h"

#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ShaderManager.h"

#include "FrameBuffer.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"

using namespace ShaderManager;

Renderer::Renderer(float2 size, Camera* camera)
{
	owner = camera;
	frameBuffer = new FrameBuffer();
	Resize(size);
}

Renderer::~Renderer()
{
	if (frameBuffer != nullptr) RELEASE(frameBuffer);
}

void Renderer::Init()
{

}

void Renderer::Start()
{

}

void Renderer::CleanUp()
{
	
}

void Renderer::Render(bool game)
{
    if (!game && cleanTarget) {
        auto copy = cleanCamera ? std::move(cleanMeshes) : meshes;
        Graphics::beginTarget(cleanTarget);
        while (!copy.empty()) {
            if (auto* mesh = copy.front()) mesh->Render(BaseShader(), DebugShader(), cleanCamera ? cleanCamera : owner, false);
            copy.pop();
        }
        Graphics::endTarget();
    }
	PreUpdate(game);
	Update(game);
	PostUpdate();
}

void Renderer::Resize(float2 size)
{
	this->size = size;
	frameBuffer->CreateBuffer(int(size.x), int(size.y));
}

#pragma region Renderer Update Phases
void Renderer::PreUpdate(bool game)
{
	frameBuffer->begin(meshes.empty() && !Gizmos::HasGeometry(game));
}

void Renderer::Update(bool game)
{
	while (meshes.size())
	{
		if (meshes.front() != nullptr)
		{
			meshes.front()->Render(BaseShader(), DebugShader(), owner, game);
		}
		meshes.pop();
	}
	numOfMeshes = 0;

	Gizmos::Render(game);
}

void Renderer::PostUpdate()
{
	frameBuffer->end();
}
#pragma endregion Renderer Update Phases

void Renderer::QueueMesh(ComponentMeshRenderer* mesh)
{
    if (cleanTarget && cleanCamera && cleanCamera->ContainsBBox(mesh->GetAABB())) cleanMeshes.emplace(mesh);
	if (owner->ContainsBBox(mesh->GetAABB())) //Checks if mesh is inside the render's camera frustum
	{
		meshes.emplace(mesh);
		numOfMeshes++;
	}
	//else LOG(LOG_TYPE::ATTENTION, "The mesh of the GO '%s' is outside frustum!", mesh->owner->name.c_str());
}
