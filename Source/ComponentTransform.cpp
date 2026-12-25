#include "ComponentTransform.h"
#include <cstring>

#include "MathGeoLib/include/MathGeoLib.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "GameObject.h"

ComponentTransform::ComponentTransform(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::TRANSFORM;

	position = float3(.0f, .0f, .0f);
	rotation = float3::zero;
	rotation = float3(.0f, .0f, .0f);
	localScale = float3(1.0f, 1.0f, 1.0f);
}

ComponentTransform::~ComponentTransform()
{
}

void ComponentTransform::Init()
{
}

void ComponentTransform::Update()
{
}

void ComponentTransform::UpdateGUI()
{
	ImGui::NewLine();

	ImGui::DragFloat3("Position", &position[0], 0.25f, 0.0f, 0.0f, "%.2f", ImGuiSliderFlags_NoInput);
	ImGui::DragFloat3("Rotation", &rotation[0]);
	ImGui::DragFloat3("Scale", &localScale[0], 0.25f, 0.0f, 0.0f, "%.2f");
}

float4x4 ComponentTransform::GetWorldMatrix()
{
	float4x4 parentFloat = float4x4::identity;
	if (owner->parent != nullptr)
	{
		ComponentTransform* parentTransform = owner->parent->GetComponent<ComponentTransform>(TRANSFORM);
		if (parentTransform != nullptr)
		{
			parentFloat = parentTransform->GetWorldMatrix();
		}
	}

	// Public fields are also edited directly by the Inspector and native code.
	auto same = [](float3 a, float3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
	if (cached && same(position, lastPosition) && same(rotation, lastRotation) &&
		same(localScale, lastScale) && !std::memcmp(&parentFloat, &lastParent, sizeof(parentFloat)))
	{
		return globalTransform;
	}
	lastPosition = position;
	lastRotation = rotation;
	lastScale = localScale;
	lastParent = parentFloat;
	localTransform = GetLocalMatrix();
	globalTransform = localTransform * parentFloat;
	cached = true;
	return globalTransform;
}

float4x4 ComponentTransform::GetLocalMatrix()
{
	math::Quat q = Quat::FromEulerXYZ(math::DegToRad(rotation.x), math::DegToRad(rotation.y), math::DegToRad(rotation.z));
	float4x4 toReturn = float4x4::FromTRS(position, q.ToFloat4x4(), localScale);
	toReturn.Transpose();
	return toReturn;
}

// Takes the same row-vector layout that GetWorldMatrix returns.
void ComponentTransform::SetWorldMatrix(float4x4 matrix)
{
	auto* parent = owner->parent ? owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	const float4x4 basis = parent ? parent->GetWorldMatrix().Transposed() : float4x4::identity;
	if (fabsf(basis.Determinant3()) < 1e-8f) return;

	const float4x4 local = basis.Inverted() * matrix.Transposed();
	const float determinant = local.Determinant3();
	if (!local.IsFinite() || fabsf(determinant) < 1e-8f) return;

	float3 scale = local.ExtractScale();
	// A quaternion cannot mirror, so a mirrored matrix keeps its sign in the scale.
	if (determinant < 0) scale.x *= -1;
	float3x3 axes;
	for (int i = 0; i < 3; ++i)
	{
		axes.SetCol(i, local.Col3(i) / scale[i]);
	}
	axes.Orthonormalize(0, 1, 2);

	position = local.TranslatePart();
	rotation = Quat(axes).ToEulerXYZ() * RADTODEG;
	localScale = scale;
}

Quat ComponentTransform::GetRotationAsQuat()
{
	return Quat::FromEulerXYZ(math::DegToRad(rotation.x), math::DegToRad(rotation.y), math::DegToRad(rotation.z));
}

#pragma region Save/Load
nlohmann::ordered_json ComponentTransform::SaveUnique(nlohmann::JsonData data)
{
	data.SetFloat3("Position", position);
	data.SetFloat3("Rotation", rotation);
	data.SetFloat3("Scale", localScale);

	return data.data;
}

void ComponentTransform::LoadUnique(nlohmann::JsonData data)
{
	this->position = data.GetFloat3("Position");
	this->rotation = data.GetFloat3("Rotation");
	this->localScale = data.GetFloat3("Scale");
}

#pragma endregion Save& Load

Quat ComponentTransform::GetWorldRotation()
{
	Quat rotation = GetRotationAsQuat();
	for (auto* object = owner->parent; object; object = object->parent)
	{
		auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		if (!transform) break;
		rotation = transform->GetRotationAsQuat() * rotation;
	}
	return rotation;
}
