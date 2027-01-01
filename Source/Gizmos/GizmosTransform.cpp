#include "Gizmos.h"
#include "../Camera.h"
#include "imgui.h"
#include "ImGuizmo/ImGuizmo.h"

namespace Gizmos
{
	using Detail::view;
	namespace
	{
		struct Drag
		{
			float3 position, scale;
			Quat rotation;
			bool cancelled = false;
		};

		Drag drags[2];

		float3 SnapPosition(const float3& start, float3 moved, const Quat& basis)
		{
			const Gizmos::SnapSettings& snap = view.snaps;
			const float step = snap.absolute ? snap.cell : snap.distance;
			const Quat axes = snap.absolute ? snap.grid : basis;
			const float3 anchor = snap.absolute ? snap.origin : start;
			float3 offset = axes.Inverted().Transform(moved - anchor);
			const float3 delta = axes.Inverted().Transform(moved - start);
			for (int i = 0; i < 3; ++i)
			{
				if (fabsf(delta[i]) > 1e-5f)
					offset[i] = roundf(offset[i] / step) * step;
			}
			return anchor + axes.Transform(offset);
		}

		Quat Basis()
		{
			float3 x = matrix.TransformDir(float3::unitX).Normalized();
			float3 z = x.Cross(matrix.TransformDir(float3::unitY)).Normalized();
			float3x3 axes;
			axes.SetCol(0, x);
			axes.SetCol(1, z.Cross(x));
			axes.SetCol(2, z);
			return Quat(axes);
		}

		bool Manipulate(float3& position, Quat& rotation, float3& scale, ImGuizmo::OPERATION op, const char* name)
		{
			if (!view.camera)
				return false;
			unsigned id = Detail::ControlID(name);
			if ((!view.frozen && !view.hovered && !view.active && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ||
				(view.claimed && ImGui::IsMouseDown(ImGuiMouseButton_Left)) || (view.active && view.active != id) ||
				fabsf(matrix.Determinant3()) < 1e-8f)
				return false;
			float3 world = matrix.TransformPos(position);
			float4 clip = view.projection.Mul(float4(world, 1));
			const bool perspective = view.camera->frustum.type == PerspectiveFrustum;
			if ((clip.w <= 0 || clip.z < -clip.w || clip.z > clip.w || (perspective && clip.z < .001f)) && view.active != id)
				return false;
			Quat frame = Basis();
			float3 displayScale = scale;
			for (int i = 0; i < 3; ++i)
			{
				if (fabsf(displayScale[i]) < 1e-6f)
					displayScale[i] = .001f;
			}
			float4x4 model = float4x4::FromTRS(world, frame * rotation, displayScale).Transposed();
			ImGuizmo::PushID(int(id));
			Gizmos::Drag& drag = drags[view.game];
			const bool starting = view.active != id;
			if (starting)
				drag = {position, scale, rotation};
			const bool invert = !view.game && ImGui::GetIO().KeyCtrl;
			const Gizmos::SnapSettings& snap = view.snaps;
			const float* step = nullptr;
			if (!view.game && op == ImGuizmo::ROTATE && snap.rotate != invert)
				step = &snap.angle;
			ImGuiIO& io = ImGui::GetIO();
			ImVec2 mouse = io.MousePos;
			if (view.frozen)
				io.MousePos = {-FLT_MAX, -FLT_MAX};
			// Scene and Game cameras are left-handed but project along -Z. ImGuizmo needs both matrices to use the
			// same handedness to find the near half of each ring. Negating eye Z in both keeps the same image.
			float4x4 eye(view.camera->frustum.ViewMatrix());
			float4x4 projection = view.camera->frustum.ProjectionMatrix();
			eye.SetRow(2, -eye.Row(2));
			projection.SetCol(2, -projection.Col(2));
			eye.Transpose();
			projection.Transpose();
			bool changed = ImGuizmo::Manipulate(&eye.v[0][0], &projection.v[0][0], op, ImGuizmo::LOCAL, &model.v[0][0], nullptr, step);
			io.MousePos = mouse;
			if (ImGuizmo::IsUsing())
				view.active = id;
			if (view.active == id)
				view.submitted = true;
			view.claimed |= view.active == id || (view.hovered && ImGuizmo::IsOver());
			ImGuizmo::PopID();
			if (view.active == id && !view.game)
			{
				if (ImGui::IsKeyPressed(ImGuiKey_Escape))
					drag.cancelled = true;
				if (drag.cancelled)
				{
					position = drag.position;
					scale = drag.scale;
					rotation = drag.rotation;
					return true;
				}
			}
			// ImGuizmo can return a small nonzero angle on the press that sets the drag origin.
			if (!changed || (starting && step))
				return false;
			model.Transpose();
			if (op == ImGuizmo::TRANSLATE)
			{
				float3 result = model.TranslatePart();
				if (!view.game && snap.move != invert)
				{
					result = SnapPosition(matrix.TransformPos(drag.position), result, frame * rotation);
				}
				position = matrix.Inverted().TransformPos(result);
			}
			else if (op == ImGuizmo::ROTATE)
				rotation = (frame.Inverted() * Quat(model.RotatePart())).Normalized();
			else
			{
				float3x3 axes = (frame * rotation).ToFloat3x3();
				for (int i = 0; i < 3; ++i)
				{
					scale[i] = axes.Col(i).Dot(model.Col3(i));
					if (!view.game && snap.scale != invert)
					{
						const float initial = drag.scale[i];
						const float units = roundf((scale[i] - initial) / snap.amount);
						scale[i] = initial + units * snap.amount;
						if (fabsf(scale[i]) < 1e-6f)
							scale[i] = copysignf(snap.amount, initial);
					}
				}
			}
			return true;
		}
	}

	float3 PositionHandle(float3 position, Quat rotation, const char* id)
	{
		float3 scale = float3::one;
		Manipulate(position, rotation, scale, ImGuizmo::TRANSLATE, id);
		return position;
	}

	Quat RotationHandle(Quat rotation, float3 position, const char* id)
	{
		float3 scale = float3::one;
		Manipulate(position, rotation, scale, ImGuizmo::ROTATE, id);
		return rotation;
	}

	float3 ScaleHandle(float3 scale, float3 position, Quat rotation, const char* id)
	{
		Manipulate(position, rotation, scale, ImGuizmo::SCALE, id);
		return scale;
	}
}
