#include "Gizmos.h"
#include "../Graphics.h"
#include "../Shader.h"
#include "../GameConfig.h"
#include "../BaseShaders.h"
#include <memory>

namespace Gizmos {
namespace {
struct Instance {
    Graphics::Handle geometry;
    float4x4 clipTransform;
    float4 color;
};
struct Batch {
    std::vector<Instance> instances;
    std::vector<Graphics::VertexData> vertices;
    Graphics::Handle meshes[Graphics::framesInFlight]{};
    bool empty() const { return instances.empty() && vertices.empty(); }
    void clear() { instances.clear(); vertices.clear(); }
};
struct Geometry {
    Batch opaque, transparent, overlay;
} geometry[2];
std::unique_ptr<Shader> shader;

Batch& current()
{
    auto& [opaque, transparent, overlay] = geometry[Detail::view.game];
    return !DepthTest ? overlay : Color.w < 1.f ? transparent : opaque;
}

float4 clip(float3 point)
{
    return Detail::view.projection.Mul(float4(Matrix.TransformPos(point), 1.f));
}

void triangle(float4 a, float4 b, float4 c)
{
    auto& batch = current();
    for (auto v : {a, b, c})
        batch.vertices.push_back({{v.x, v.y, v.z}, {Color.x, Color.y, Color.z}, {Color.w, v.w}});
}

void draw(Batch& batch, bool depth, bool blend)
{
    if (batch.empty()) return;
    Graphics::DrawOptions state{false,false,depth,false,blend};
    shader->Use();
    if (!batch.vertices.empty()) {
        auto& mesh = batch.meshes[Graphics::frameSlot()];
        Graphics::streamMesh(mesh, batch.vertices);
        shader->Draw(mesh,state);
    }
    shader->SetFloat("useMesh",1.f);
    for (auto& instance : batch.instances) {
        shader->SetMat4("clipTransform",&instance.clipTransform.v[0][0]);
        shader->SetVec4("meshColor",&instance.color.x);
        shader->Draw(instance.geometry,state);
    }
    batch.clear();
}
}

void Detail::ClearGeometry(bool game)
{
    auto& [opaque, transparent, overlay] = geometry[game];
    opaque.clear();
    transparent.clear();
    overlay.clear();
}

void Detail::Mesh(uint32_t geometry, const float4x4& model)
{
    current().instances.push_back({geometry, (view.projection * Matrix * model).Transposed(), Color});
}

void Detail::Triangle(float3 a, float3 b, float3 c)
{
    triangle(clip(a), clip(b), clip(c));
}

void DrawLine(float3 from, float3 to)
{
    if (LineWidth <= 0 || !Detail::view.camera) return;
    float4 a = clip(from), b = clip(to);
    // Clip before dividing by w so a line crossing the camera cannot flip.
    float da = a.z + a.w, db = b.z + b.w;
    if (da <= 0 && db <= 0) return;
    if (da < 0) a += (b-a) * (da / (da-db));
    if (db < 0) b += (a-b) * (db / (db-da));
    if (a.w <= 0 || b.w <= 0) return;
    auto size = Detail::view.size;
    float dx = (b.x/b.w - a.x/a.w) * size.x;
    float dy = (b.y/b.w - a.y/a.w) * size.y;
    float length = sqrtf(dx*dx + dy*dy);
    if (length < 0.0001f) return;
    float4 offset(-dy / size.x, dx / size.y, 0, 0);
    offset *= LineWidth / length;
    float4 u = offset * a.w, v = offset * b.w;
    triangle(a-u, a+u, b+v);
    triangle(a-u, b+v, b-v);
}

void InitPlayer()
{
    shader = std::make_unique<Shader>(Shader::LoadProgram("Shaders/Gizmos.lssbin"), "Gizmos");
}

bool HasGeometry(bool game)
{
    auto& [opaque, transparent, overlay] = geometry[game];
    return !opaque.empty() || !transparent.empty() || !overlay.empty();
}

void Render(bool game)
{
    if (!HasGeometry(game)) return;
    if (!Graphics::recording()) {
        Detail::ClearGeometry(game);
        return;
    }
    auto& [opaque, transparent, overlay] = geometry[game];
    if (!shader) shader = std::make_unique<Shader>(InEngineShaders::gizmoFragment, InEngineShaders::gizmoVertex, "Gizmos");
    draw(opaque, true, false);
    draw(transparent, true, true);
    draw(overlay, false, true);
}

void Shutdown()
{
    ClearGame();
    Detail::ReleaseAssets(false);
    shader.reset();
    for (auto& [opaque, transparent, overlay] : geometry) {
        for (auto batch : {&opaque, &transparent, &overlay}) {
            for (auto mesh : batch->meshes) Graphics::destroy(mesh);
            *batch = {};
        }
    }
    Detail::view = {};
}
}
