#include "Camera.h"
#include "Globals.h"

#include "Renderer.h"

#include "MathGeoLib/include/Math/float3x3.h"
#include "MathGeoLib/include/Math/Quat.h"
#include "MathGeoLib/include/Geometry/Plane.h"

Camera::Camera()
{
	x = float3(1.0f, 0.0f, 0.0f);
	y = float3(0.0f, 1.0f, 0.0f);
	z = float3(0.0f, 0.0f, 1.0f);

	position = float3(0.0f, 0.0f, 0.0f);
	reference = float3(0.0f, 0.0f, 0.0f);

	frustum.type = FrustumType::PerspectiveFrustum;
	frustum.verticalFov = DegToRad(60.0f);
	frustum.horizontalFov = 2.0f * atanf(tanf(frustum.verticalFov / 2.0f) * 1.7f);

	frustum.nearPlaneDistance = 0.1f;
	frustum.farPlaneDistance = 500.0f;
	frustum.front = z;
	frustum.up = y;

	frustum.pos = position;
}

Camera::~Camera()
{
	RELEASE(renderer);
}

void Camera::Look(const float3& position, const float3& reference, bool rotateAroundReference)
{
	this->position = position;
	this->reference = reference;

	z = (position - reference).Normalized();
	x = (float3(0.0f, 1.0f, 0.0f).Cross(z)).Normalized();
	y = Cross(z, x); // cross(Z, X);

	if (!rotateAroundReference)
	{
		this->reference = this->position;
		this->position += z * 0.05f;
	}
}

void Camera::LookAt(const float3& spot)
{
	frustum.front = (spot - frustum.pos).Normalized();
	frustum.up = frustum.front.Cross(float3(.0f, 1.0f, .0f).Cross(frustum.front).Normalized()); // normalize(cross(float3(0.0f, 1.0f, 0.0f), Z));
}

void Camera::Move(const float3& movement)
{
	frustum.pos = movement;
}

float* Camera::GetViewMatrix()
{
	viewMatrix = frustum.ViewMatrix();
	viewMatrix.Transpose();
	// float4x4 aux = frustum.ViewMatrix();
	/// aux.Transpose();
	return &viewMatrix.v[0][0];
}

float* Camera::GetProjectionMatrix()
{
	projectionMatrix = frustum.ProjectionMatrix().Transposed();
	/*float4x4 aux = frustum.ProjectionMatrix();
	aux = aux.Transposed();*/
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
	int iTotalIn = 0;
	math::Plane frustumPlanes[6];
	CullingPlanes(frustumPlanes);

	bBox.GetCornerPoints(vCorner); // get the corners of the box into the vCorner array
	// test all 8 corners against the 6 sides
	// if all points are behind 1 specific plane, we are out
	// if we are in with all points, then we are fully in
	for (int p = 0; p < 6; ++p)
	{
		int iInCount = 8;
		int iPtIn = 1;
		for (int i = 0; i < 8; ++i)
		{
			// test this point against the planes
			if (frustumPlanes[p].IsOnPositiveSide(vCorner[i]))
			{ //<-- “IsOnPositiveSide” from MathGeoLib
				iPtIn = 0;
				--iInCount;
			}
		}
		// were all the points outside of plane p?
		if (iInCount == 0)
		{
			return false;
		}
		// check if they were all on the right side of the plane
		iTotalIn += iPtIn;
	}
	// so if iTotalIn is 6, then all are inside the view
	return true;
}