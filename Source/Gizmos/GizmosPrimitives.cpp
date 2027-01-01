#include "Gizmos.h"
#include "MathGeoLib/include/Geometry/AABB.h"
#include "MathGeoLib/include/Geometry/LineSegment.h"
#include "MathGeoLib/include/Geometry/Sphere.h"
#include <algorithm>
#include <array>

namespace Gizmos
{
	void DrawRay(float3 origin, float3 direction)
	{
		DrawLine(origin, origin + direction);
	}

	void DrawCube(float3 center, float3 size)
	{
		float3 points[36];
		float3 half = size.Abs() * .5f;
		AABB(center - half, center + half).Triangulate(1, 1, 1, points, nullptr, nullptr, true);
		for (int i = 0; i < 36; i += 3)
		{
			Detail::Triangle(points[i], points[i + 1], points[i + 2]);
		}
	}

	void DrawWireCube(float3 center, float3 size)
	{
		float3 half = size.Abs() * .5f;
		AABB box(center - half, center + half);
		for (int i = 0; i < 12; ++i)
		{
			LineSegment edge = box.Edge(i);
			DrawLine(edge.a, edge.b);
		}
	}

	void DrawSphere(float3 center, float radius)
	{
		if (radius <= 0)
			return;
		static const std::array<float3, 1536> unit = []
		{
			std::array<float3, 1536> points;
			Sphere(float3::zero, 1.f).Triangulate(points.data(), nullptr, nullptr, int(points.size()), true);
			return points;
		}();
		auto point = [&](size_t i)
		{
			return center + unit[i] * radius;
		};
		for (size_t i = 0; i < unit.size(); i += 3)
		{
			Detail::Triangle(point(i), point(i + 1), point(i + 2));
		}
	}

	void DrawArc(float3 center, float3 normal, float3 from, float degrees, float radius)
	{
		if (radius <= 0 || normal.LengthSq() < 1e-12f || degrees == 0)
			return;
		normal.Normalize();
		from -= normal * from.Dot(normal);
		if (from.LengthSq() < 1e-12f)
			return;
		float3 x = from.Normalized() * radius, y = normal.Cross(x);
		int count = int(std::clamp(ceilf(fabsf(degrees) / 5.f), 1.f, 720.f));
		float3 last = center + x;
		for (int i = 1; i <= count; ++i)
		{
			float angle = math::DegToRad(degrees) * i / count;
			float3 next = center + x * cosf(angle) + y * sinf(angle);
			DrawLine(last, next);
			last = next;
		}
	}

	void DrawWireSphere(float3 center, float radius)
	{
		DrawArc(center, float3::unitX, float3::unitY, 360, radius);
		DrawArc(center, float3::unitY, float3::unitZ, 360, radius);
		DrawArc(center, float3::unitZ, float3::unitX, 360, radius);
	}

	void DrawBezier(float3 start, float3 control1, float3 control2, float3 end)
	{
		float3 last = start;
		for (int i = 1; i <= 48; ++i)
		{
			float t = float(i) / 48, s = 1 - t;
			float3 next = start * (s * s * s) + control1 * (3 * s * s * t) + control2 * (3 * s * t * t) + end * (t * t * t);
			DrawLine(last, next);
			last = next;
		}
	}

	void DrawFrustum(float3 position, Quat rotation, float verticalFov, float nearPlane, float farPlane, float aspect)
	{
		if (verticalFov <= 0 || verticalFov >= 180 || nearPlane < 0 || farPlane <= nearPlane || aspect <= 0)
			return;
		float y = tanf(math::DegToRad(verticalFov) * .5f), x = y * aspect;
		float3 corners[] = {{-x, -y, 1}, {x, -y, 1}, {x, y, 1}, {-x, y, 1}};
		for (float3& corner : corners)
		{
			corner = rotation * corner;
		}
		for (int i = 0; i < 4; ++i)
		{
			float3 a = corners[i], b = corners[(i + 1) % 4];
			DrawLine(position + a * nearPlane, position + b * nearPlane);
			DrawLine(position + a * farPlane, position + b * farPlane);
			DrawLine(position + a * nearPlane, position + a * farPlane);
		}
	}
}
