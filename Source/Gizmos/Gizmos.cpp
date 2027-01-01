#include "Gizmos.h"
#include "../Camera.h"
#include "../ModuleResources.h"
#include "../ResourceMesh.h"
#include "../ResourceTexture.h"
#include "imgui.h"
#include "ImGuizmo/ImGuizmo.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <cstring>

namespace Gizmos
{
	float4 color(1, 1, 1, 1);
	float4x4 matrix = float4x4::identity;
	bool depthTest = true;
	float lineWidth = 1;
	Detail::Viewport Detail::view;
	using Detail::view;
	namespace
	{
		struct Capture
		{
			unsigned id = 0;
			bool game = false;
			int frame = 0;
			bool panel = false;
		} capture;

		// Only one view can hold the mouse.
		bool HoldsCapture()
		{
			return capture.game == view.game && capture.panel == view.panel;
		}

		void CancelCapture()
		{
			ImGuizmo::Enable(false);
			ImGuizmo::Enable(true);
			capture = {};
		}
	}

	static void Open(Camera& camera, float2 origin, float2 size, bool hovered, bool frozen)
	{
		view.snaps = {};
		view.frozen = frozen;
		Reset();
		if (capture.id && (capture.frame < ImGui::GetFrameCount() - 1 || (HoldsCapture() && frozen)))
		{
			CancelCapture();
		}
		view.active = HoldsCapture() ? capture.id : 0;
		view.camera = &camera;
		view.projection = camera.frustum.ViewProjMatrix();
		if (camera.frustum.type == OrthographicFrustum)
		{
			// Gizmo clipping and the gizmo shader both expect depth in [-w, w].
			view.projection.SetRow(2, view.projection.Row(2) * 2 - view.projection.Row(3));
		}
		view.origin = origin;
		view.size = size;
		view.hovered = hovered && !frozen;
		view.claimed = view.submitted = false;
		ImGui::PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);
		ImGuizmo::SetOrthographic(camera.frustum.type == FrustumType::OrthographicFrustum);
	}

	void Reset()
	{
		color = float4(1, 1, 1, 1);
		matrix = float4x4::identity;
		depthTest = true;
		lineWidth = 1;
		view.sequence = 0;
	}

	void Begin(Camera& camera, float2 origin, float2 size, bool hovered, bool game, bool frozen)
	{
		view.game = game;
		view.panel = false;
		Detail::ClearGeometry(game);
		Open(camera, origin, size, hovered, frozen);
	}

	void BeginPanel(Camera& camera, float2 origin, float2 size, bool hovered)
	{
		view.game = false;
		view.panel = true;
		Detail::ClearPanel();
		Open(camera, origin, size, hovered, false);
	}

	void End()
	{
		if (view.active && (!view.submitted || !ImGui::IsMouseDown(ImGuiMouseButton_Left)))
		{
			CancelCapture();
			view.active = 0;
		}
		else if (view.active)
			capture = {view.active, view.game, ImGui::GetFrameCount(), view.panel};
		ImGui::PopClipRect();
		view.camera = nullptr;
		if (!view.panel)
			Detail::ReleaseAssets(view.game, false);
		view.panel = false;
		Reset();
	}

	void ClearGame()
	{
		if (capture.game)
			CancelCapture();
		Detail::ClearGeometry(true);
		Detail::ReleaseAssets(true);
	}

	bool CapturesMouse()
	{
		return view.claimed || view.active;
	}

	unsigned Detail::ControlID(const char* id)
	{
		return id ? ImGui::GetID(id) : ImGui::GetID(int(++view.sequence));
	}

	namespace Detail
	{
		using Json = nlohmann::ordered_json;

		static void DrawLines(const Json::binary_t& bytes)
		{
			if (bytes.empty() || bytes.size() % (6 * sizeof(float)))
				throw std::runtime_error("Invalid gizmo line batch");
			std::vector<float> points(bytes.size() / sizeof(float));
			std::memcpy(points.data(), bytes.data(), bytes.size());
			if (!std::all_of(points.begin(), points.end(), [](float v)
			{
				return std::isfinite(v);
			}))
			{
				throw std::runtime_error("Invalid gizmo line data");
			}
			for (size_t i = 0; i < points.size(); i += 6)
			{
				DrawLine({points[i], points[i + 1], points[i + 2]}, {points[i + 3], points[i + 4], points[i + 5]});
			}
		}

		Json Command(const Json& c)
		{
			const nlohmann::ordered_json& op = c.at(0);
			auto number = [&](int i)
			{
				return c.at(i).get<float>();
			};
			auto vec = [&](int i)
			{
				const nlohmann::ordered_json& v = c.at(i);
				return float3(v.at(0), v.at(1), v.at(2));
			};
			auto quat = [&](int i)
			{
				const nlohmann::ordered_json& v = c.at(i);
				Quat q(v.at(0), v.at(1), v.at(2), v.at(3));
				return q.LengthSq() > 1e-12f ? q.Normalized() : Quat::identity;
			};
			auto text = [&](int i)
			{
				return c.at(i).get_ref<const std::string&>().c_str();
			};
			auto result = [](float3 v)
			{
				return Json::array({v.x, v.y, v.z});
			};
			if (op == "reset")
				Reset();
			else if (op == "Color")
				color = float4(number(1), number(2), number(3), number(4));
			else if (op == "Matrix")
			{
				float4x4 next;
				for (int i = 0; i < 16; ++i)
				{
					next.v[i / 4][i % 4] = c.at(1).at(i);
				}
				if (next.ContainsProjection())
					throw std::runtime_error("Gizmos.Matrix requires an affine matrix");
				matrix = next;
			}
			else if (op == "DepthTest")
				depthTest = c.at(1);
			else if (op == "LineWidth")
				lineWidth = number(1);
			else if (op == "DrawLine")
				DrawLine(vec(1), vec(2));
			else if (op == "DrawLines")
				DrawLines(c.at(1).get_binary());
			else if (op == "DrawRay")
				DrawRay(vec(1), vec(2));
			else if (op == "DrawCube")
				DrawCube(vec(1), vec(2));
			else if (op == "DrawWireCube")
				DrawWireCube(vec(1), vec(2));
			else if (op == "DrawSphere")
				DrawSphere(vec(1), number(2));
			else if (op == "DrawWireSphere")
				DrawWireSphere(vec(1), number(2));
			else if (op == "DrawFrustum")
				DrawFrustum(vec(1), quat(2), number(3), number(4), number(5), number(6));
			else if (op == "DrawArc")
				DrawArc(vec(1), vec(2), vec(3), number(4), number(5));
			else if (op == "DrawBezier")
				DrawBezier(vec(1), vec(2), vec(3), vec(4));
			else if (op == "DrawMesh")
				DrawMesh(ResourceProperties::Instance()->Find<ResourceMesh>(text(1)), vec(2), quat(3), vec(4));
			else if (op == "DrawIcon")
				DrawIcon(vec(1), ResourceProperties::Instance()->Find<ResourceTexture>(text(2)), number(3));
			else if (op == "DrawText")
				DrawText({number(1), number(2)}, text(3));
			else if (op == "DrawLabel")
				DrawLabel(vec(1), text(2));
			else if (op == "PositionHandle")
				return result(PositionHandle(vec(1), quat(2), text(3)));
			else if (op == "RotationHandle")
			{
				Quat initial = quat(1);
				Quat q = RotationHandle(initial, vec(2), text(3));
				if (q.Equals(initial, 1e-7f))
					return c.at(1);
				return Json::array({q.x, q.y, q.z, q.w});
			}
			else if (op == "ScaleHandle")
				return result(ScaleHandle(vec(1), vec(2), quat(3), text(4)));
			else if (op == "RadiusHandle")
				return RadiusHandle(vec(1), number(2), text(3));
			else if (op == "Slider")
				return result(Slider(vec(1), vec(2), text(3)));
			else if (op == "Button")
				return Button(vec(1), number(2), text(3));
			else if (op == "FreeMoveHandle")
				return result(FreeMoveHandle(vec(1), text(2)));
			else
				throw std::runtime_error("Unknown gizmo command");
			return nullptr;
		}
	}
}
