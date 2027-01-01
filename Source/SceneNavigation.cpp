#include "SceneNavigation.h"
#include "Renderer.h"
#include <algorithm>
#include <array>

namespace
{
	constexpr float duration = .2f;
	constexpr float rightMargin = 9.f;
	constexpr float radiusInEm = 3.2f;
	const char* views[] = {"Right", "Top", "Back", "Left", "Bottom", "Front"};
	const float3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0}, {0, 0, -1}};
	const ImU32 colors[] = {IM_COL32(241, 98, 91, 255), IM_COL32(146, 211, 85, 255), IM_COL32(84, 155, 250, 255)};

	float FocusDistance(Camera& camera)
	{
		CameraLens& f = camera.frustum;
		float distance = (camera.reference - f.pos).Dot(f.front);
		if (distance < .1f || !std::isfinite(distance))
			distance = 10.f;
		camera.reference = f.pos + f.front * distance;
		return distance;
	}
}

float SceneNavigation::Width()
{
	return 2 * ImGui::GetFontSize() * radiusInEm + rightMargin;
}

void SceneNavigation::ToggleProjection(Camera& camera)
{
	CameraLens& f = camera.frustum;
	const float ratio =
		f.type == OrthographicFrustum ? f.orthographicWidth / f.orthographicHeight : tanf(f.horizontalFov * .5f) / tanf(f.verticalFov * .5f);
	distance = FocusDistance(camera);
	if (f.type == PerspectiveFrustum)
	{
		lens = f.verticalFov;
		f.type = OrthographicFrustum;
		f.orthographicHeight = 2 * distance * tanf(lens * .5f);
	}
	else
	{
		distance = f.orthographicHeight / (2 * tanf(lens * .5f));
		f.type = PerspectiveFrustum;
		f.verticalFov = lens;
		camera.Move(camera.reference - f.front * distance);
	}
	camera.SetAspectRatio(ratio);
}

void SceneNavigation::Align(Camera& camera, float3 direction)
{
	distance = FocusDistance(camera);
	start = Quat(camera.frustum.WorldMatrix());
	Frustum goal = camera.frustum;
	goal.front = -direction.Normalized();
	float3 up = float3::unitY;
	if (fabsf(goal.front.y) > .999f)
		up = -float3::unitZ * goal.front.y;
	goal.up = goal.front.Cross(up.Cross(goal.front)).Normalized();
	target = Quat(goal.WorldMatrix());
	elapsed = 0;
}

void SceneNavigation::Animate(Camera& camera)
{
	if (elapsed >= duration)
		return;
	elapsed = (std::min)(duration, elapsed + ImGui::GetIO().DeltaTime);
	const float t = elapsed / duration;
	const Quat q = start.Slerp(target, t * t * (3.f - 2.f * t)).Normalized();
	camera.frustum.front = q.Transform(-float3::unitZ);
	camera.frustum.up = q.Transform(float3::unitY);
	camera.Move(camera.reference - camera.frustum.front * distance);
}

bool SceneNavigation::Update(Camera& camera, ImVec2 origin, ImVec2 size, bool hovered, bool& locked)
{
	ImGuiIO& io = ImGui::GetIO();
	if (locked || (hovered && (io.MouseWheel != 0 || io.MouseDown[1] || io.MouseDown[2] || ImGui::IsKeyPressed(ImGuiKey_F))))
	{
		elapsed = duration;
	}
	Animate(camera);
	float unit = ImGui::GetFontSize();
	float r = (std::min)({unit * radiusInEm, size.x * .38f, size.y * .32f});
	if (r < unit * 1.65f)
		return false;
	const ImVec2 center(origin.x + size.x - r - rightMargin, origin.y + r + 8);
	const ImVec2 mouse = io.MousePos;
	const ImVec2 cursor(mouse.x - center.x, mouse.y - center.y);
	const bool inside = hovered && !ImGui::IsMouseDragging(ImGuiMouseButton_Right) && !io.MouseDown[2] && fabsf(cursor.x) < r + 5 &&
		cursor.y > -r - 5 && cursor.y < r + unit * 1.5f;
	Frustum& f = camera.frustum;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImU32 white = IM_COL32(245, 245, 245, 255);
	const ImU32 shadow = IM_COL32(10, 15, 20, 190);
	struct Arm
	{
		int index;
		float depth;
		ImVec2 point;
	};
	std::array<Arm, 6> arms;
	for (int i = 0; i < 6; ++i)
	{
		const float3 axis = axes[i];
		const float x = f.WorldRight().Dot(axis);
		const float y = -f.up.Dot(axis);
		arms[i] = {i, f.front.Dot(axis), {center.x + x * r * .78f, center.y + y * r * .78f}};
	}
	std::ranges::sort(arms, std::greater<>(), &Arm::depth);
	int hit = -1;
	for (const Arm& arm : arms)
	{
		if (fabsf(arm.depth) > .965f)
			continue;
		float dx = mouse.x - arm.point.x;
		float dy = mouse.y - arm.point.y;
		if (inside && dx * dx + dy * dy < r * r * .046f)
			hit = arm.index;
	}
	for (const Arm& arm : arms)
	{
		if (fabsf(arm.depth) > .965f)
			continue;
		const int i = arm.index;
		ImU32 color = i < 3 ? colors[i] : IM_COL32(175, 181, 190, 230);
		if (hit == i && !locked)
			color = white;
		const ImVec2 p = arm.point;
		const ImVec2 dir((p.x - center.x) * .17f, (p.y - center.y) * .17f);
		const ImVec2 base(p.x - 3 * dir.x, p.y - 3 * dir.y);
		list->AddLine(center, base, color, 2.f);
		list->AddTriangleFilled({base.x + dir.y, base.y - dir.x}, {base.x - dir.y, base.y + dir.x}, p, color);
		list->AddCircleFilled(p, r * .17f, color);
		list->AddCircle(p, r * .17f, IM_COL32(0, 0, 0, 85));
		if (i < 3)
		{
			const char* label = "XYZ" + i;
			list->AddText(nullptr, unit * .8f, {p.x - unit * .25f, p.y - unit * .42f}, shadow, label, label + 1);
		}
	}
	float c = r * .17f;
	const bool cube = inside && fabsf(cursor.x) <= c * 1.4f && fabsf(cursor.y) <= c * 1.4f;
	const ImU32 faces[] = {IM_COL32(177, 182, 191, 255), IM_COL32(231, 235, 239, 255), IM_COL32(205, 209, 215, 255)};
	auto project = [&](float3 p)
	{
		return ImVec2(center.x + f.WorldRight().Dot(p) * c, center.y - f.up.Dot(p) * c);
	};
	for (const Arm& arm : arms)
	{
		if (arm.depth >= -.001f)
			continue;
		const float3 n = axes[arm.index];
		const float3 u = axes[(arm.index + 1) % 3];
		const float3 v = u.Cross(n);
		const ImVec2 corners[] = {project(n - u - v), project(n + u - v), project(n + u + v), project(n - u + v)};
		list->AddConvexPolyFilled(corners, 4, cube ? white : faces[arm.index % 3]);
		list->AddPolyline(corners, 4, shadow, 1.f, ImDrawFlags_Closed);
	}
	const char* label = f.type == PerspectiveFrustum ? "Persp" : "Ortho";
	ImVec2 p(center.x - ImGui::CalcTextSize(label).x * .5f, center.y + r + 1);
	list->AddText({p.x + 1, p.y + 1}, shadow, label);
	list->AddText(p, white, label);
	ImVec2 badge(center.x + r - unit, center.y - r);
	const ImTextureID icon = ImGui::GetLabelIcon(locked ? "Hierarchy.lock" : "Hierarchy.lock-open");
	if (icon)
		list->AddImage(icon, badge, {badge.x + unit, badge.y + unit}, {0, 0}, {1, 1}, locked ? colors[0] : white);
	bool lockHit = inside && mouse.x >= badge.x - 2 && mouse.y <= badge.y + unit + 2;
	const bool text = inside && cursor.y >= r && fabsf(cursor.x) < r * .65f;
	if (inside && ImGui::IsMouseClicked(1))
		ImGui::OpenPopup("Scene views");
	if (ImGui::BeginPopup("Scene views"))
	{
		for (int i = 0; i < 6; ++i)
		{
			if (ImGui::MenuItem(views[i], nullptr, false, !locked))
				Align(camera, axes[i]);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Orthographic", nullptr, f.type == OrthographicFrustum))
			ToggleProjection(camera);
		ImGui::MenuItem("Lock rotation", nullptr, &locked);
		ImGui::EndPopup();
		return true;
	}
	if (lockHit)
		ImGui::SetTooltip(locked ? "Unlock rotation" : "Lock rotation");
	else if (cube || text)
		ImGui::SetTooltip("Switch projection. Drag the cube to orbit.");
	else if (hit >= 0)
		ImGui::SetTooltip("%s", views[hit]);
	if (inside && ImGui::IsMouseClicked(0))
	{
		if (lockHit)
			locked = !locked;
		else if (text)
			ToggleProjection(camera);
		else if (cube)
		{
			orbiting = true;
			distance = FocusDistance(camera);
		}
		else if (hit >= 0 && !locked)
			Align(camera, axes[hit]);
	}
	if (orbiting)
	{
		if (!locked && ImGui::IsMouseDragging(0))
		{
			elapsed = duration;
			const Quat q = Quat::RotateY(io.MouseDelta.x * .01f) * Quat(f.WorldMatrix()) * Quat::RotateX(-io.MouseDelta.y * .01f);
			f.front = q.Transform(-float3::unitZ);
			f.up = q.Transform(float3::unitY);
			camera.Move(camera.reference - f.front * distance);
		}
		if (!io.MouseDown[0])
		{
			orbiting = false;
			if (cube && !ImGui::IsMouseDragPastThreshold(0))
			{
				if (io.KeyShift && !locked)
				{
					if (f.type == OrthographicFrustum)
						ToggleProjection(camera);
					Align(camera, float3(1, .8f, -1));
				}
				else
					ToggleProjection(camera);
			}
		}
		return true;
	}
	return inside;
}
