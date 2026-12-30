#include "Camera.h"
#include "ComponentTransform.h"
#include "Globals.h"

#include "Renderer.h"

#include "MathGeoLib/include/Math/float3x3.h"
#include "MathGeoLib/include/Math/Quat.h"
#include "MathGeoLib/include/Geometry/Plane.h"

float3 CameraLens::WorldRight() const
{
	return positiveZ ? up.Cross(front) : Frustum::WorldRight();
}

float3x4 CameraLens::ViewMatrix() const
{
	auto view = Frustum::ViewMatrix();
	// Reflect the whole row, including translation, to keep local +X on the right.
	if (positiveZ) view.SetRow(0, -view.Row(0));
	return view;
}

float4x4 CameraLens::ViewProjMatrix() const
{
	return ProjectionMatrix() * ViewMatrix();
}

LineSegment CameraLens::UnProjectLineSegment(float x, float y) const
{
	return Frustum::UnProjectLineSegment(positiveZ ? -x : x, y);
}

void Camera::SyncTransform(ComponentTransform& transform)
{
	const auto rotation = transform.GetWorldRotation().Normalized();
	frustum.positiveZ = true;
	frustum.front = rotation.Transform(float3::unitZ);
	frustum.up = rotation.Transform(float3::unitY);
	position = reference = frustum.pos = transform.GetWorldMatrix().Transposed().TranslatePart();
}

Camera::Camera()
{
	position = float3(0.0f, 0.0f, 0.0f);
	reference = float3(0.0f, 0.0f, 0.0f);

	frustum.type = FrustumType::PerspectiveFrustum;
	frustum.verticalFov = DegToRad(60.0f);
	frustum.horizontalFov = 2.0f * atanf(tanf(frustum.verticalFov / 2.0f) * 1.7f);

	frustum.nearPlaneDistance = 0.1f;
	frustum.farPlaneDistance = 500.0f;
	frustum.front = float3::unitZ;
	frustum.up = float3::unitY;

	frustum.pos = position;
}

Camera::~Camera()
{
	RELEASE(renderer);
}

void Camera::LookAt(const float3& spot)
{
	const auto direction = spot - frustum.pos;
	if (direction.LengthSq() < 1e-12f) return;
	frustum.front = direction.Normalized();
	auto right = float3::unitY.Cross(frustum.front);
	if (right.LengthSq() < 1e-12f) right = float3::unitX;
	frustum.up = frustum.front.Cross(right).Normalized();
}

void Camera::Move(const float3& movement)
{
	frustum.pos = movement;
}

float* Camera::GetViewMatrix()
{
	viewMatrix = frustum.ViewMatrix();
	viewMatrix.Transpose();
	return &viewMatrix.v[0][0];
}

float* Camera::GetProjectionMatrix()
{
	projectionMatrix = frustum.ProjectionMatrix().Transposed();
	return &projectionMatrix.v[0][0];
}

void Camera::SetRenderer(float2 size)
{
	renderer = new Renderer(size, this);
}

void Camera::ResizeTarget(float2 size)
{
	if (size.x < 1 || size.y < 1) return;
	SetAspectRatio(size.x / size.y);
	if (!renderer) SetRenderer(size);
	else renderer->Resize(size);
}

LineSegment Camera::ScreenPointToRay(float2 screenPos)
{
	float2 translatedPos;

	translatedPos.x = screenPos.x;
	translatedPos.y = screenPos.y;

	return frustum.UnProjectLineSegment(translatedPos.x, translatedPos.y);
}

void Camera::SetAspectRatio(float aspectRatio)
{
	if (frustum.type == OrthographicFrustum)
	{
		frustum.orthographicWidth = frustum.orthographicHeight * aspectRatio;
		return;
	}
	frustum.horizontalFov = 2.0f * atanf(tanf(frustum.verticalFov * 0.5f) * aspectRatio);
}

void Camera::CullingPlanes(math::Plane (&planes)[6]) const
{
	if (frustum.type == PerspectiveFrustum)
	{
		frustum.GetPlanes(planes);
		return;
	}

	// Orthographic side planes are parallel to the viewing direction.
	const auto right = frustum.WorldRight();
	const auto horizontal = right * (frustum.orthographicWidth * .5f);
	const auto vertical = frustum.up * (frustum.orthographicHeight * .5f);
	planes[0] = frustum.NearPlane();
	planes[1] = frustum.FarPlane();
	planes[2] = math::Plane(frustum.pos - horizontal, -right);
	planes[3] = math::Plane(frustum.pos + horizontal, right);
	planes[4] = math::Plane(frustum.pos + vertical, frustum.up);
	planes[5] = math::Plane(frustum.pos - vertical, -frustum.up);
}

bool Camera::ContainsBBox(AABB& bBox)
{
	float3 vCorner[8];
	math::Plane frustumPlanes[6];
	CullingPlanes(frustumPlanes);

	bBox.GetCornerPoints(vCorner); // get the corners of the box into the vCorner array
	// test all 8 corners against the 6 sides
	// if all points are behind 1 specific plane, we are out
	for (int p = 0; p < 6; ++p)
	{
		int iInCount = 8;
		for (int i = 0; i < 8; ++i)
		{
			// test this point against the planes
			if (frustumPlanes[p].IsOnPositiveSide(vCorner[i]))
			{
				--iInCount;
			}
		}
		// were all the points outside of plane p?
		if (iInCount == 0)
		{
			return false;
		}
	}
	return true;
}
