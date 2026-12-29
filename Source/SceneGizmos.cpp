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
#include <set>

namespace
{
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
	Badge badge{object, position, {}, std::clamp(size, 2.f, 96.f), depth};
	const bool visible = Gizmos::Detail::Project(position, badge.pixel);
	std::set<std::string> added;
	auto layer = [&](const std::string& key, bool enabled, float4 tint)
	{
		const auto& entry = settings.layers.at(key);
		if (!enabled && !object->selected) return false;
		tint.w = enabled ? opacity : opacity * .3f;
		if (entry.showIcon && visible && added.insert(key).second)
		{
			if (auto icon = ImGui::GetLabelIcon(entry.icon))
			{
				auto color = tint;
				color.w = enabled ? iconOpacity : iconOpacity * .3f;
				badge.icons.push_back({icon, color, false});
			}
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
	if (auto* mesh = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER))
	{
		if (layer("MeshRenderer", mesh->active, white) && (!active || !mesh->active))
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
	}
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
	if (auto* scripts = object->GetComponent<ComponentScript>(SCRIPT); scripts && visible)
	{
		for (const auto& script : scripts->entries)
		{
			const auto it = settings.scripts.find(script.className);
			if (it == settings.scripts.end() || !it->second.showIcon || it->second.icon.empty()) continue;
			const bool enabled = script.enabled && scripts->active;
			if (!enabled && !object->selected) continue;
			if (!added.insert(script.className).second) continue;
			auto [entry, addedIcon] = scriptIcons.try_emplace(it->second.icon);
			if (addedIcon) entry->second = ScriptIcon(it->second.icon);
			const auto texture = entry->second;
			if (texture) badge.icons.push_back({texture, float4(1, 1, 1, enabled ? iconOpacity : iconOpacity * .3f), true});
		}
	}
	if (!badge.icons.empty()) badges.push_back(std::move(badge));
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

GameObject* SceneGizmos::DrawIcons(const SceneSettings& settings)
{
	// Inspector edits can move meshes without a physics step.
	if (settings.icons3D && !badges.empty()) MeshQueries::Invalidate();
	std::ranges::sort(badges, std::greater<>(), &Badge::depth);
	auto* list = ImGui::GetWindowDrawList();
	GameObject* hover = nullptr;
	for (auto& badge : badges)
	{
		const float spacing = badge.size + 2;
		float x = badge.pixel.x - (spacing * badge.icons.size() - 2) * .5f;
		float y = badge.pixel.y - badge.size * .5f;
		if (!ImGui::IsRectVisible({x, y}, {x + spacing * badge.icons.size(), y + badge.size})) continue;
		if (settings.icons3D && Obscured(badge)) continue;
		for (const auto& icon : badge.icons)
		{
			auto color = icon.color;
			if (settings.fade && settings.icons3D) color.w *= (std::min)(1.f, badge.size / settings.fadeSize);
			if (color.w > .025f)
			{
				const ImVec2 topLeft(x, y), bottomRight(x + badge.size, y + badge.size);
				if (badge.shown.GetWidth() == 0) badge.shown = ImRect(topLeft, bottomRight);
				else badge.shown.Add(bottomRight);
				const ImVec2 uv0(0, icon.flipped ? 1.f : 0.f), uv1(1, icon.flipped ? 0.f : 1.f);
				const auto shadow = ImGui::ColorConvertFloat4ToU32({.03f, .03f, .03f, color.w * .8f});
				for (auto d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
				{
					list->AddImage(icon.texture, {x + d.x, y + d.y}, {bottomRight.x + d.x, bottomRight.y + d.y}, uv0, uv1, shadow);
				}
				list->AddImage(icon.texture, topLeft, bottomRight, uv0, uv1, ImGui::ColorConvertFloat4ToU32({color.x, color.y, color.z, color.w}));
				if (badge.object->selected) list->AddRect(topLeft, bottomRight, IM_COL32(255, 155, 44, 230), 3);
				if (ImGui::IsMouseHoveringRect(topLeft, bottomRight)) hover = badge.object;
			}
			x += spacing;
		}
	}
	return hover;
}

GameObject* SceneGizmos::Draw(Application& app, const SceneSettings& settings)
{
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
