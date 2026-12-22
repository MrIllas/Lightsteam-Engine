#include "Gizmos.h"
#include "../Camera.h"
#include "../GameObject.h"
#include "../ComponentTransform.h"
#include "imgui.h"
#include "ImGuizmo/ImGuizmo.h"

namespace Gizmos {
using Detail::view;
namespace {
Quat basis()
{
    auto x = Matrix.TransformDir(float3::unitX).Normalized();
    auto z = x.Cross(Matrix.TransformDir(float3::unitY)).Normalized();
    float3x3 axes;
    axes.SetCol(0,x);
    axes.SetCol(1,z.Cross(x));
    axes.SetCol(2,z);
    return Quat(axes);
}

bool manipulate(float3& position, Quat& rotation, float3& scale, ImGuizmo::OPERATION op, const char* name)
{
    if (!view.camera) return false;
    unsigned id = Detail::ControlID(name);
    if ((!view.frozen && !view.hovered && !view.active && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ||
        (view.claimed && ImGui::IsMouseDown(ImGuiMouseButton_Left)) || (view.active && view.active != id) ||
        fabsf(Matrix.Determinant3()) < 1e-8f) return false;
    auto world = Matrix.TransformPos(position);
    auto clip = view.projection.Mul(float4(world,1));
    if (clip.z < .001f && view.active != id) return false;
    auto frame = basis();
    auto displayScale = scale;
    for (int i=0; i<3; ++i) if (fabsf(displayScale[i]) < 1e-6f) displayScale[i] = .001f;
    auto model = float4x4::FromTRS(world, frame*rotation, displayScale).Transposed();
    ImGuizmo::PushID(int(id));
    auto mode = op == ImGuizmo::TRANSLATE ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
    auto& io = ImGui::GetIO();
    auto mouse = io.MousePos;
    if (view.frozen) io.MousePos = {-FLT_MAX,-FLT_MAX};
    bool changed = ImGuizmo::Manipulate(view.camera->GetViewMatrix(), view.camera->GetProjectionMatrix(),
        op, mode, &model.v[0][0]);
    io.MousePos = mouse;
    if (ImGuizmo::IsUsing()) view.active = id;
    if (view.active == id) view.submitted = true;
    view.claimed |= view.active == id || (view.hovered && ImGuizmo::IsOver());
    ImGuizmo::PopID();
    if (!changed) return false;
    model.Transpose();
    if (op == ImGuizmo::TRANSLATE) position = Matrix.Inverted().TransformPos(model.TranslatePart());
    else if (op == ImGuizmo::ROTATE) rotation = (frame.Inverted() * Quat(model.RotatePart())).Normalized();
    else {
        auto axes = (frame * rotation).ToFloat3x3();
        for (int i = 0; i < 3; ++i) scale[i] = axes.Col(i).Dot(model.Col3(i));
    }
    return true;
}
}

float3 PositionHandle(float3 position, Quat rotation, const char* id)
{
    float3 scale = float3::one;
    manipulate(position, rotation, scale, ImGuizmo::TRANSLATE, id);
    return position;
}

Quat RotationHandle(Quat rotation, float3 position, const char* id)
{
    float3 scale = float3::one;
    manipulate(position, rotation, scale, ImGuizmo::ROTATE, id);
    return rotation;
}

float3 ScaleHandle(float3 scale, float3 position, Quat rotation, const char* id)
{
    manipulate(position, rotation, scale, ImGuizmo::SCALE, id);
    return scale;
}

void TransformHandle(GameObject* object, int operation)
{
    if (!object) return;
    auto t = object->GetComponent<ComponentTransform>(TRANSFORM);
    if (!t) return;
    Reset();
    auto parent = object->parent ? object->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
    auto m = parent ? parent->GetWorldMatrix().Transposed() : float4x4::identity;
    if (fabsf(m.Determinant3()) < 1e-8f) return;
    auto position = m.TransformPos(t->position);
    Quat orientation = Quat::identity;
    for (auto p = parent; p; p = p->owner->parent ? p->owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr)
        orientation = p->GetRotationAsQuat() * orientation;
    auto rotation = orientation * t->GetRotationAsQuat();
    auto id = object->uuid.c_str();
    if (operation == ImGuizmo::TRANSLATE) {
        auto result = PositionHandle(position, Quat::identity, id);
        if (!result.Equals(position, 1e-7f)) t->position = m.Inverted().TransformPos(result);
    } else if (operation == ImGuizmo::ROTATE) {
        auto result = RotationHandle(rotation, position, id);
        if (!result.Equals(rotation, 1e-7f))
            t->rotation = (orientation.Inverted()*result).ToEulerXYZ() * math::RadToDeg(1.f);
    } else if (operation == ImGuizmo::SCALE) {
        t->localScale = ScaleHandle(t->localScale, position, rotation, id);
    }
}
}
