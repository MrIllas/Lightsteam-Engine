#include "Renderer.h"
#include "RenderTrace.h"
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

void Renderer::Resize(float2 size)
{
    frameBuffer->CreateBuffer(int(size.x),int(size.y));
    this->size=size;
}

void Renderer::Collect(GameObject* node,std::vector<RenderItem>& items)
{
    if (!node || !node->active) return;
    if (auto* mesh=node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)) {
        RenderItem item;
        item.component=mesh;
        if (mesh->Bounds(item.pose,item.bounds)) items.push_back(item);
    }
    for (auto* child:node->children) Collect(child,items);
}

static void Cull(Camera& camera,const std::vector<RenderItem>& items,std::vector<size_t>& indices)
{
    Plane planes[6];
    camera.frustum.GetPlanes(planes);
    indices.clear();
    for (size_t i=0;i<items.size();++i) {
        auto& b=items[i].bounds;
        bool visible=true;
        for (const auto& plane:planes) {
            auto n=plane.normal;
            float3 nearest(n.x>=0?b.minPoint.x:b.maxPoint.x,n.y>=0?b.minPoint.y:b.maxPoint.y,n.z>=0?b.minPoint.z:b.maxPoint.z);
            if (plane.IsOnPositiveSide(nearest)) { visible=false; break; }
        }
        if (RenderTrace::enabled) {
            auto reference=b;
            if (visible!=camera.ContainsBBox(reference)) throw std::runtime_error("View culling mismatch");
        }
        if (visible) indices.push_back(i);
    }
}

void Renderer::Render(bool game,bool valid,const std::vector<RenderItem>& items)
{
    RenderTrace::Scope timing{game?"game":"scene"};
    meshes.clear();
    cleanMeshes.clear();
    numOfMeshes=0;
    if (!Graphics::recording()) {
        Gizmos::Detail::ClearGeometry(game);
        return;
    }
    if (valid) Cull(*owner,items,meshes);
    numOfMeshes=int(meshes.size());
    if (RenderTrace::enabled && valid) {
        RenderTrace::counts.candidates+=items.size();
        RenderTrace::counts.visible+=meshes.size();
    }
    auto draw=[&](Camera* camera,const std::vector<size_t>& indices) {
        const auto matrices=camera->GetMatrices();
        for (auto index:indices) {
            auto& item=items[index];
            item.component->Render(BaseShader(),DebugShader(),matrices,game,&item.pose);
        }
    };
    if (!game && cleanTarget) {
        if (cleanCamera) Cull(*cleanCamera,items,cleanMeshes);
        Graphics::beginTarget(cleanTarget);
        draw(cleanCamera?cleanCamera:owner,cleanCamera?cleanMeshes:meshes);
        Graphics::endTarget();
    }
    frameBuffer->begin(meshes.empty() && !Gizmos::HasGeometry(game));
    draw(owner,meshes);
    Gizmos::Render(game);
    frameBuffer->end();
}
