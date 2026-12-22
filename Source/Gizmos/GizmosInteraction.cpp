#include "Gizmos.h"
#include "../Camera.h"
#include "imgui.h"
#include <algorithm>

namespace Gizmos {
using Detail::view;
namespace {
struct Drag {
    float3 start, anchor, normal;
};
Drag drag;

float3 intersect(float3 origin, float3 normal, float3 fallback)
{
    auto mouse = ImGui::GetMousePos();
    auto ray = view.camera->ScreenPointToRay({
        2*(mouse.x - view.origin.x)/view.size.x - 1,
        1 - 2*(mouse.y - view.origin.y)/view.size.y
    });
    auto direction = ray.b - ray.a;
    float d = direction.Dot(normal);
    if (fabsf(d) < 1e-6f) return fallback;
    return ray.a + direction * ((origin-ray.a).Dot(normal)/d);
}

bool point(unsigned id, float3 position, float pixels, bool button)
{
    float2 p;
    bool visible = Detail::Project(position, p);
    auto mouse = ImGui::GetMousePos();
    bool over = visible && view.hovered && !view.claimed && (!view.active || view.active == id)
        && (p - float2(mouse.x, mouse.y)).LengthSq() <= pixels*pixels;
    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        view.active = id;
        drag.start = position;
    }
    bool active = view.active == id;
    if (active) view.submitted = true;
    if (over || active) view.claimed = true;
    if (visible) {
        auto list = ImGui::GetWindowDrawList();
        auto color = ImGui::ColorConvertFloat4ToU32({Color.x,Color.y,Color.z,Color.w});
        list->AddCircleFilled({p.x,p.y}, pixels + 1.5f, IM_COL32(20,20,20,210));
        list->AddCircleFilled({p.x,p.y}, pixels, over || active ? IM_COL32(255,195,55,255) : color);
        if (button) list->AddCircle({p.x,p.y}, pixels*.6f, IM_COL32(45,45,45,220));
    }
    return button ? active && over && ImGui::IsMouseReleased(ImGuiMouseButton_Left) : active;
}

float3 move(float3 position, float3 axis, const char* id)
{
    if (!view.camera || fabsf(Matrix.Determinant3()) < 1e-8f) return position;
    auto world = Matrix.TransformPos(position);
    if (!point(Detail::ControlID(id), world, 6, false)) return position;
    bool constrained = axis.LengthSq() > 0;
    if (constrained) axis = Matrix.TransformDir(axis).Normalized();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        drag.normal = view.camera->frustum.front;
        if (constrained) drag.normal -= axis * axis.Dot(drag.normal);
        drag.anchor = intersect(world, drag.normal, world);
        return position;
    }
    auto delta = intersect(drag.start, drag.normal, drag.anchor) - drag.anchor;
    if (constrained) delta = axis * delta.Dot(axis);
    return Matrix.Inverted().TransformPos(drag.start + delta);
}
}

bool Button(float3 position, float pixels, const char* id)
{
    return view.camera && pixels > 0 && point(Detail::ControlID(id), Matrix.TransformPos(position), pixels, true);
}

float3 Slider(float3 position, float3 direction, const char* id)
{
    if (direction.LengthSq() < 1e-12f) return position;
    return move(position, direction, id);
}

float3 FreeMoveHandle(float3 position, const char* id)
{
    return move(position, float3::zero, id);
}

float RadiusHandle(float3 center, float radius, const char* id)
{
    radius = (std::max)(radius, 0.f);
    if (!view.camera || fabsf(Matrix.Determinant3()) < 1e-8f) return radius;
    auto direction = Matrix.Inverted().TransformDir(view.camera->frustum.WorldRight()).Normalized();
    auto edge = center + direction * radius;
    float2 p, q;
    if (Detail::Project(Matrix.TransformPos(center), p) && Detail::Project(Matrix.TransformPos(edge), q))
        ImGui::GetWindowDrawList()->AddCircle({p.x,p.y}, (p-q).Length(),
            ImGui::ColorConvertFloat4ToU32({Color.x,Color.y,Color.z,Color.w}), 0, (std::max)(1.f,LineWidth));
    auto result = Slider(edge, direction, id);
    if (result.Equals(edge, 1e-7f)) return radius;
    return (std::max)(0.f, (result-center).Dot(direction));
}
}
