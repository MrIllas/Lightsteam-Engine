#include "AudioTypes.h"
#include "SceneGizmos.h"
#include "Application.h"
#include "Authoring.h"
#include "ComponentCamera.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "ComponentAnimator.h"
#include "ComponentRigidbody.h"
#include "ComponentScript.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Material.h"
#include "MeshQueries.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "PhysicsGizmos.h"
#include "PlayerAPI.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"
#include <algorithm>
#include <unordered_map>

namespace
{
	constexpr const char* clusterPopup = "Choose node##SceneCluster";

	void Arrow(float3 start, float3 direction)
	{
		const auto end = start + direction;
		const auto side = direction.Perpendicular() * direction.Length() * .1f;
		Gizmos::DrawLine(start, end);
		Gizmos::DrawLine(end, end - direction * .22f - side);
		Gizmos::DrawLine(end, end - direction * .22f + side);
	}

	void DrawLight(const LightSettings& light, float3 position, float3 forward, float3 right)
	{
		if (light.type == LightType::Directional)
		{
			auto side = forward.Perpendicular();
			Gizmos::DrawArc(position, forward, side, 360, .32f);
			for (int i = 0; i < 4; ++i)
			{
				Arrow(position + side * .32f, forward * 1.2f);
				side = forward.Cross(side);
			}
			return;
		}
		if (light.type == LightType::Point)
		{
			Gizmos::DrawWireSphere(position, light.range);
			return;
		}
		if (light.type == LightType::Area)
		{
			auto up = forward.Cross(right);
			if (up.LengthSq() < 1e-10f) return;
			up = up.Normalized() * (light.height * .5f);
			right = up.Cross(forward).Normalized() * (light.width * .5f);
			for (float sign : {-1.f, 1.f})
			{
				Gizmos::DrawLine(position - right + up * sign, position + right + up * sign);
				Gizmos::DrawLine(position - up + right * sign, position + up + right * sign);
			}
			Arrow(position, forward);
			return;
		}
		for (float degrees : {light.innerSpotAngle, light.spotAngle})
		{
			if (degrees <= 0) continue;
			float angle = math::DegToRad(degrees * .5f);
			float radius = sinf(angle) * light.range;
			auto center = position + forward * (cosf(angle) * light.range);
			auto side = forward.Perpendicular();
			Gizmos::DrawArc(center, forward, side, 360, radius);
			for (int i = 0; i < 4; ++i)
			{
				Gizmos::DrawLine(position, center + side * radius);
				side = forward.Cross(side);
			}
		}
	}

	ImTextureID ScriptIcon(const std::string& path)
	{
		for (const auto& [id, resource] : ResourceProperties::Instance()->resources)
		{
			auto* texture = dynamic_cast<ResourceTexture*>(resource);
			if (texture && texture->GetAssetsFile() == path) return Gizmos::Detail::IconTexture(texture);
		}
		return 0;
	}
}

void SceneGizmos::Visit(GameObject* object, const SceneSettings& settings, bool active)
{
	const bool hidden = EditorProperties::Instance()->hierarchy.Hidden(object);
	if (object->GetComponent(SCRIPT))
	{
		if (hidden) filters["hidden"][object->uuid] = true;
		else if (object->selected) filters["selected"][object->uuid] = true;
	}
	active = active && object->active;
	if (!hidden && (active || object->selected) && object->GetComponent(TRANSFORM))
	{
		DrawObject(object, settings, active);
	}
	for (auto* child : object->children) Visit(child, settings, active);
}

void SceneGizmos::DrawObject(GameObject* object, const SceneSettings& settings, bool active)
{
	auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	const auto world = transform->GetWorldMatrix().Transposed();
	const auto position = world.TranslatePart();
	const auto& view = Gizmos::Detail::view;
	const auto& f = view.camera->frustum;
	const float depth = (position - f.pos).Dot(f.front);
	const float height = f.type == OrthographicFrustum ? f.orthographicHeight
		: 2 * tanf(f.verticalFov * .5f) * (std::max)(depth, .01f);
	const float pixels = view.size.y / height;
	const float size = settings.icons3D ? pixels * .32f * settings.iconSize : 24 * settings.iconSize;
	const float fade = settings.fade ? std::clamp(pixels / settings.fadeSize, 0.f, 1.f) : 1.f;
	const float opacity = active ? fade : fade * .3f;
	const float iconOpacity = active ? 1.f : .3f;
	Badge badge{object, position, {}, std::clamp(size, 2.f, 96.f), depth, settings.Highlight(object)};
	const bool visible = object->parent && Gizmos::Detail::Project(position, badge.pixel);
	auto* mesh = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	float4x4 pose;
	AABB bounds;
	const bool geometry = visible && mesh && active && mesh->Bounds(pose, bounds);
	bool suppressed = false;
	// Badge priority follows the evaluation order. Gizmo geometry is independent of that choice.
	auto layer = [&](const std::string& key, bool enabled, float4 tint)
	{
		const auto& entry = settings.layers.at(key);
		if (!entry.showIcon) suppressed = true;
		if (!enabled && !object->selected) return false;
		tint.w = enabled ? opacity : opacity * .3f;
		if (!badge.texture && entry.showIcon && visible && !geometry)
		{
			badge.texture = ImGui::GetLabelIcon(entry.icon);
			badge.color = tint;
			badge.color.w = enabled ? iconOpacity : iconOpacity * .3f;
		}
		Gizmos::color = tint;
		return entry.Visible(object->selected);
	};

	if (auto* animator = object->GetComponent<ComponentAnimator>(ANIMATOR); animator && (animator->drawBones || animator->onion) && object->selected)
	{
		animator->Resolve();
		auto drawRig = [&](const std::vector<float4x4>& matrices, float4 tint)
		{
			for (size_t i = 0; i < matrices.size(); ++i)
			{
				auto& bone = animator->rig->bones[i];
				auto point = world.TransformPos(matrices[i].TranslatePart());
				Gizmos::color = bone.name == animator->selectedBone ? float4(1, .53f, .14f, tint.w) : tint;
				if (bone.parent >= 0) Gizmos::DrawLine(point, world.TransformPos(matrices[bone.parent].TranslatePart()));
				Gizmos::DrawSphere(point, std::clamp(.004f * height, .005f, .1f));
			}
		};
		if (animator->onion && animator->rig)
		{
			for (float offset : {-.1f, .1f})
			{
				std::vector<float4x4> ghost;
				animator->rig->Matrices(animator->PoseAt(animator->time + offset), ghost);
				drawRig(ghost, offset < 0 ? float4(.3f, .55f, 1, .4f) : float4(.92f, .35f, .7f, .4f));
			}
		}
		if (animator->drawBones) drawRig(animator->matrices, float4(.25f, 1, .8f, 1));
	}
	if (auto* sources = object->GetComponent<ComponentAudio>(AUDIO_SOURCE); sources && object->selected && sources->active)
	{
		for (auto& entry : sources->settings)
		{
			if (!entry.value("enabled", true) || entry.value("spatialBlend", 0.f) <= 0) continue;
			auto id = entry.value("instanceId", "");
			float inner = entry.value("minDistance", 1.f);
			float outer = entry.value("maxDistance", 100.f);
			Gizmos::color = {.23f, .8f, .95f, .9f};
			float a = Gizmos::RadiusHandle(position, inner, (id + "min").c_str());
			if (a != inner && !EditorProperties::Instance()->hierarchy.Locked(object)) entry["minDistance"] = std::clamp(a, .01f, std::max(.01f, outer));
			Gizmos::color = {.23f, .8f, .95f, .55f};
			float b = Gizmos::RadiusHandle(position, outer, (id + "max").c_str());
			if (b != outer && !EditorProperties::Instance()->hierarchy.Locked(object)) entry["maxDistance"] = std::max(inner, b);
			auto rotation = transform->GetWorldRotation();
			for (auto key : {"innerAngle", "outerAngle"})
			{
				float angle = entry.value(key, 360.f) * DEGTORAD * .5f;
				if (angle >= 3.14159f) continue;
				auto axis = rotation.Transform(float3(0, 0, 1));
				auto side = rotation.Transform(float3(1, 0, 0));
				auto center = position + axis * (outer * cosf(angle));
				float radius = outer * sinf(angle);
				Gizmos::DrawArc(center, axis, side, 360, radius);
				Gizmos::DrawLine(position, center + side * radius);
				Gizmos::DrawLine(position, center - side * radius);
			}
		}
	}

	const float4 white(1, 1, 1, 1);
	if (auto* camera = object->GetComponent<ComponentCamera>(CAMERA))
	{
		if (layer("Camera", camera->active, white))
		{
			camera->SyncTransform();
			auto& lens = camera->camera.frustum;
			if (lens.type == OrthographicFrustum)
			{
				Gizmos::matrix = float4x4(lens.WorldMatrix());
				float center = (lens.nearPlaneDistance + lens.farPlaneDistance) * .5f;
				Gizmos::DrawWireCube(float3(0, 0, -center),
					float3(lens.orthographicWidth, lens.orthographicHeight, lens.farPlaneDistance - lens.nearPlaneDistance));
				Gizmos::matrix = float4x4::identity;
			}
			else
			{
				auto rotation = Quat(lens.WorldMatrix()) * Quat::RotateY(math::pi);
				Gizmos::DrawFrustum(position, rotation, math::RadToDeg(lens.verticalFov), lens.nearPlaneDistance,
					lens.farPlaneDistance, tanf(lens.horizontalFov * .5f) / tanf(lens.verticalFov * .5f));
			}
		}
	}
	if (auto* light = object->GetComponent<ComponentLight>(LIGHT))
	{
		if (layer(SceneSettings::LightName(object), light->active, light->settings.color))
		{
			const auto direction = world.TransformDir(float3::unitZ);
			if (direction.LengthSq() > 1e-10f)
				DrawLight(light->settings, position, direction.Normalized(), world.TransformDir(float3::unitX));
		}
	}
	if (auto* scripts = object->GetComponent<ComponentScript>(SCRIPT); scripts && visible && !badge.texture)
	{
		for (const auto& script : scripts->entries)
		{
			const auto it = settings.scripts.find(script.className);
			if (it == settings.scripts.end() || it->second.icon.empty()) continue;
			if (!it->second.showIcon)
			{
				suppressed = true;
				continue;
			}
			const bool enabled = script.enabled && scripts->active;
			if (!enabled && !object->selected) continue;
			auto [entry, addedIcon] = scriptIcons.try_emplace(it->second.icon);
			if (addedIcon) entry->second = ScriptIcon(it->second.icon);
			if (!entry->second) continue;
			badge.texture = entry->second;
			badge.color.w = enabled ? iconOpacity : iconOpacity * .3f;
			badge.flipped = true;
			break;
		}
	}
	if (mesh && layer("MeshRenderer", mesh->active, white) && (!active || !mesh->active))
	{
		auto* resource = mesh->Resource();
		auto* renderer = resource ? resource->meshRenderer : nullptr;
		if (renderer && !renderer->planDelete && renderer->mesh.localAABB.IsFinite())
		{
			const auto& box = renderer->mesh.localAABB;
			Gizmos::matrix = world;
			Gizmos::color = float4(1, 0, 0, Gizmos::color.w);
			Gizmos::DrawWireCube(box.CenterPoint(), box.Size());
			Gizmos::matrix = float4x4::identity;
		}
	}
	if (auto* body = object->GetComponent<ComponentRigidbody>(RIGIDBODY))
	{
		if (layer("Rigidbody", body->active, white) && !GameTime::IsStopped())
		{
			const auto center = position + transform->GetWorldRotation().Transform(body->motion.centerOfMass);
			Gizmos::DrawWireSphere(center, .085f);
			if (body->motion.velocity.LengthSq() > .0001f) Arrow(center, body->motion.velocity);
		}
	}
	if (auto* colliders = object->GetComponent<ComponentColliders>(COLLIDERS))
	{
		for (const auto& c : colliders->entries) layer(c.shape, c.enabled && colliders->active, white);
	}
	if (auto* controller = object->GetComponent(CHARACTER_CONTROLLER)) layer("CharacterController", controller->active, white);
	if (auto* joints = object->GetComponent<ComponentJoints>(JOINTS))
	{
		for (const auto& joint : joints->entries) layer(joint.shape, joint.enabled && joints->active, white);
	}
	PhysicsGizmos::DrawColliders(object, settings, opacity);
	PhysicsGizmos::DrawJoints(object, settings, opacity);
	if (visible && !badge.texture && !geometry && !suppressed && settings.spatialIcons)
	{
		badge.texture = ImGui::GetLabelIcon("Hierarchy.point");
		badge.color.w = iconOpacity;
	}
	if (badge.texture) badges.push_back(badge);
}

bool SceneGizmos::Obscured(const Badge& badge) const
{
	const auto& f = Gizmos::Detail::view.camera->frustum;
	float3 start = f.pos;
	if (f.type == OrthographicFrustum) start = badge.position - f.front * badge.depth;
	const auto ray = badge.position - start;
	start += ray * (f.nearPlaneDistance / badge.depth);
	return MeshQueries::Occluded(SceneProperties::Instance()->root, start, badge.position, [&](GameObject* object)
	{
		if (object == badge.object || EditorProperties::Instance()->hierarchy.Hidden(object)) return false;
		auto material = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->GetSharedMaterial();
		return !material || !material->Transparent();
	});
}

void SceneGizmos::IconsIn(const ImRect& area, std::vector<std::string>& hits) const
{
	for (const auto& badge : badges)
	{
		if (badge.shown.GetWidth() > 0 && area.Overlaps(badge.shown)) hits.push_back(badge.object->uuid);
	}
}

bool SceneGizmos::HasIcon(GameObject* object) const
{
	return marked.contains(object);
}

bool SceneGizmos::OverCluster() const
{
	return !hovered.empty();
}

void SceneGizmos::OpenCluster(bool picking)
{
	if (!OverCluster()) return;
	// Keep the list in click order. Nodes may move or disappear while the chooser is open.
	choices.clear();
	for (auto* badge : hovered) choices.push_back(badge->object->uuid);
	choosingReference = picking;
	ImGui::OpenPopup(clusterPopup);
}

bool SceneGizmos::DrawChoice(const Badge& badge, bool interactive)
{
	const float size = ImGui::GetFontSize();
	auto* object = badge.object;
	const auto& parent = object->parent->name;
	const auto pos = ImGui::GetCursorScreenPos();
	const float width = interactive ? ImGui::GetContentRegionAvail().x : size * 17;
	bool click = false;
	if (interactive)
	{
		ImGui::PushID(object->uuid.c_str());
		click = ImGui::Selectable("##Choice", object->selected, 0, {width, size});
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s / %s", parent.c_str(), object->name.c_str());
		ImGui::PopID();
	}
	else ImGui::Dummy({width, size});
	auto* draw = ImGui::GetWindowDrawList();
	const ImVec2 end(pos.x + width, pos.y + size);
	const ImVec2 uv0(0, badge.flipped ? 1.f : 0.f), uv1(1, badge.flipped ? 0.f : 1.f);
	draw->AddImage(badge.texture, pos, {pos.x + size, end.y}, uv0, uv1, ImGui::GetColorU32(ImGuiCol_Text));
	const float split = pos.x + width * .62f;
	draw->PushClipRect(pos, {split - 4, end.y}, true);
	draw->AddText({pos.x + size + 5, pos.y}, ImGui::GetColorU32(ImGuiCol_Text), object->name.c_str());
	draw->PopClipRect();
	draw->PushClipRect(pos, end, true);
	draw->AddText({split, pos.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), parent.c_str());
	draw->PopClipRect();
	return click;
}

GameObject* SceneGizmos::ChooseNode(bool picking)
{
	if (!ImGui::IsPopupOpen(clusterPopup)) return nullptr;
	const auto size = ImGui::GetFontSize();
	const auto available = ImGui::GetWindowViewport()->WorkSize;
	ImGui::SetNextWindowSizeConstraints({ImMin(size * 18, available.x), 0}, {available.x, ImMin(size * 18, available.y)});
	if (!ImGui::BeginPopup(clusterPopup)) return nullptr;
	std::unordered_map<std::string_view, const Badge*> visible;
	for (const auto& badge : badges)
	{
		if (HasIcon(badge.object)) visible.emplace(badge.object->uuid, &badge);
	}
	GameObject* chosen = nullptr;
	auto& pick = EditorProperties::Instance()->referencePick;
	if (choosingReference != picking) choices.clear();
	std::erase_if(choices, [&](const auto& id) { return !visible.contains(id); });
	ImGuiListClipper clipper;
	clipper.Begin(int(choices.size()), ImGui::GetTextLineHeightWithSpacing());
	while (clipper.Step())
	{
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
		{
			const auto& badge = *visible.at(choices[i]);
			ImGui::BeginDisabled(picking && !pick.Compatible(*badge.object));
			if (DrawChoice(badge, true)) chosen = badge.object;
			ImGui::EndDisabled();
		}
	}
	if (choices.empty()) ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	return chosen;
}

GameObject* SceneGizmos::DrawBadge(Badge& badge)
{
	auto* list = ImGui::GetWindowDrawList();
	const auto& color = badge.color;
	const ImVec2 uv0(0, badge.flipped ? 1.f : 0.f), uv1(1, badge.flipped ? 0.f : 1.f);
	const auto shadow = ImGui::ColorConvertFloat4ToU32({.03f, .03f, .03f, color.w * .8f});
	const auto& rect = badge.shown;
	for (auto d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
	{
		list->AddImage(badge.texture, {rect.Min.x + d.x, rect.Min.y + d.y}, {rect.Max.x + d.x, rect.Max.y + d.y}, uv0, uv1, shadow);
	}
	list->AddImage(badge.texture, rect.Min, rect.Max, uv0, uv1, ImGui::ColorConvertFloat4ToU32({color.x, color.y, color.z, color.w}));
	if (auto border = SceneSettings::HighlightColor(badge.highlight)) list->AddRect(rect.Min, rect.Max, border, 3);
	if (!ImGui::IsMouseHoveringRect(rect.Min, rect.Max)) return nullptr;
	hovered.clear();
	return badge.object;
}

GameObject* SceneGizmos::DrawCluster(std::vector<Badge*>& members, GameObject* active)
{
	if (members.size() == 1) return DrawBadge(*members.front());
	// Keep the active node exactly at its projected position, offset only the count.
	auto priority = [active](const Badge* badge)
	{
		if (badge->object == active) return 4;
		if (badge->highlight == SceneHighlight::Preview) return 3;
		if (badge->object->selected) return 2;
		return badge->highlight == SceneHighlight::Child ? 1 : 0;
	};
	auto primary = std::ranges::max_element(members, {}, priority);
	Badge* separate = nullptr;
	if (priority(*primary) >= 2)
	{
		separate = *primary;
		members.erase(primary);
	}

	const auto label = std::to_string(members.size());
	const auto text = ImGui::CalcTextSize(label.c_str());
	const float halfHeight = text.y * .5f + 3;
	const float halfWidth = ImMax(halfHeight, text.x * .5f + 5);
	const auto& view = Gizmos::Detail::view;
	float2 center = members.front()->pixel;
	if (separate)
	{
		center = separate->pixel;
		const float delta = separate->size * .5f + halfWidth + 3;
		center.x += center.x + delta + halfWidth > view.origin.x + view.size.x ? -delta : delta;
		center.y += center.y - delta - halfHeight < view.origin.y ? delta : -delta;
	}
	const ImRect rect(center.x - halfWidth, center.y - halfHeight, center.x + halfWidth, center.y + halfHeight);
	for (auto* badge : members) badge->shown = rect;
	const auto* highlighted = *std::ranges::max_element(members, {}, priority);
	auto* list = ImGui::GetWindowDrawList();
	auto border = SceneSettings::HighlightColor(highlighted->highlight);
	if (!border) border = IM_COL32(172, 182, 199, 205);
	list->AddRectFilled(rect.Min, rect.Max, IM_COL32(32, 32, 38, 240), halfHeight);
	list->AddRect(rect.Min, rect.Max, border, halfHeight);
	list->AddText({center.x - text.x * .5f, center.y - text.y * .5f}, IM_COL32_WHITE, label.c_str());
	if (ImGui::IsMouseHoveringRect(rect.Min, rect.Max)) hovered = members;
	return separate ? DrawBadge(*separate) : nullptr;
}

GameObject* SceneGizmos::DrawIcons(const SceneSettings& settings)
{
	// Inspector edits can move meshes without a physics step.
	if (settings.icons3D && !badges.empty()) MeshQueries::Invalidate();
	std::ranges::sort(badges, [](const Badge& a, const Badge& b)
	{
		if (a.pixel.x != b.pixel.x) return a.pixel.x < b.pixel.x;
		return a.depth < b.depth;
	});
	// Sweep left to right. Compare with group origins, so a chain of nearby icons
	// cannot swallow a whole row of nodes.
	std::vector<std::vector<Badge*>> groups;
	const float radius = ImGui::GetFontSize() * 1.5f;
	for (auto& badge : badges)
	{
		if (settings.fade && settings.icons3D) badge.color.w *= ImMin(1.f, badge.size / settings.fadeSize);
		if (badge.color.w <= .025f) continue;
		const auto p = badge.pixel;
		const float r = badge.size * .5f;
		badge.shown = ImRect(p.x - r, p.y - r, p.x + r, p.y + r);
		if (!ImGui::IsRectVisible(badge.shown.Min, badge.shown.Max) || (settings.icons3D && Obscured(badge)))
		{
			badge.shown = {};
			continue;
		}
		marked.insert(badge.object);
		bool joined = false;
		for (auto it = groups.rbegin(); it != groups.rend(); ++it)
		{
			auto* anchor = it->front();
			if (p.x - anchor->pixel.x > radius) break;
			const float distance = ImMin(radius, (anchor->size + badge.size) * .38f);
			if (p.DistanceSq(anchor->pixel) >= distance * distance) continue;
			it->push_back(&badge);
			joined = true;
			break;
		}
		if (!joined) groups.push_back({&badge});
	}

	auto* active = SceneProperties::Instance()->GetSelectedGO();
	GameObject* hover = nullptr;
	for (auto& group : groups)
	{
		if (auto* object = DrawCluster(group, active)) hover = object;
	}
	if (!OverCluster()) return hover;
	if (Gizmos::Detail::view.hovered && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && ImGui::BeginTooltip())
	{
		const size_t count = (std::min)(size_t(6), hovered.size());
		for (size_t i = 0; i < count; ++i) DrawChoice(*hovered[i], false);
		if (count < hovered.size()) ImGui::TextDisabled("+%zu more", hovered.size() - count);
		ImGui::EndTooltip();
	}
	return nullptr;
}

GameObject* SceneGizmos::Draw(Application& app, const SceneSettings& settings)
{
	hovered.clear();
	marked.clear();
	scriptIcons.clear();
	badges.clear();
	filters = nlohmann::ordered_json::object();
	if (!settings.gizmos) return nullptr;
	auto* scene = SceneProperties::Instance();
	if (scene->root) Visit(scene->root, settings, true);
	auto* icon = DrawIcons(settings);
	Gizmos::Reset();
	if (settings.debugLines) PlayerAPI::DrawDebugLines();
	for (const auto& [name, script] : settings.scripts)
	{
		if (!script.visible) filters["disabled"][name] = true;
	}
	Authoring::GetProject().DrawGizmos(app, "", filters);
	return icon;
}
