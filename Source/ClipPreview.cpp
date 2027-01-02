#define NOMINMAX
#include "ClipPreview.h"
#include "AnimationPose.h"
#include "ComponentAnimator.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "Gizmos/Gizmos.h"
#include "Tools/ImGuiUtilities.h"
#include "ModuleCamera3D.h"
#include "Resource.h"
#include "SceneDisplay.h"
#include "ImGuizmo/ImGuizmo.h"

#include <algorithm>
#include <cmath>

using Animation::Json;

namespace
{
	constexpr float ghostGap = .1f;

	float DistanceToLine(float2 point, float2 from, float2 to)
	{
		const float2 line = to - from;
		const float length = line.LengthSq();
		const float along = length > 0 ? std::clamp((point - from).Dot(line) / length, 0.f, 1.f) : 0.f;
		return point.Distance(from + line * along);
	}
}

ClipPreview::ClipPreview(ModuleCamera3D& controls) : controls(controls)
{
	options.operation = ImGuizmo::ROTATE;
	camera.frustum.positiveZ = true;
	camera.sceneView = true;
	camera.options.background = float4(.16f, .17f, .2f, 1);
}

ClipPreview::~ClipPreview()
{
	Graphics::Destroy(quad);
}

#pragma region Character

float4x4 ClipPreview::Spot::At(float time) const
{
	std::vector<Animation::Pose> pose;
	std::vector<float4x4> bones;
	source.Sample(source.clips.empty() ? Animation::Clip{} : source.clips.front(), time, pose);
	source.Matrices(pose, bones);
	return anchor.Correction(bones);
}

void ClipPreview::Spot::Set(float start, float span)
{
	anchor.Clear();
	if (source.clips.empty())
		return;
	std::vector<Animation::Pose> pose;
	std::vector<float4x4> bones;
	source.Sample(source.clips.front(), start, pose);
	source.Matrices(pose, bones);
	anchor.Set(source, source.clips.front(), bones, span);
}

void ClipPreview::Load(const Animation::Rig& source, std::shared_ptr<const AnimatedModel> newModel, bool own)
{
	const bool sameModel = model && newModel && model->id == newModel->id;
	model = std::move(newModel);
	ownClip = own;
	take = source;
	spot = {};
	spot.source = source;
	offset = 0;
	dragging = pressed = false;
	LoadStage();
	Pose(0);
	Frame();
	// Another clip of the same character keeps the view.
	if (!sameModel || !framed)
		Focus({});
}

void ClipPreview::Reload()
{
	LoadStage();
	meshSpot.Set(offset, framing.span);
	SetClip(Animation::Clip(Clip()), offset);
}

void ClipPreview::Clear()
{
	stage.reset();
	shown.reset();
	model.reset();
	take = {};
	framed = false;
}

bool ClipPreview::Outdated() const
{
	return stage && stage->Revision() != Resource::Changes();
}

void ClipPreview::LoadStage()
{
	stage.reset();
	shown.reset();
	meshSpot = {};
	if (!model)
		return;
	Json rows = model->rows;
	AssetPreview::DetachAnimators(rows);
	stage = std::make_unique<AssetPreview>(std::move(rows));
	if (stage->Empty())
	{
		stage.reset();
		return;
	}
	shown = std::make_shared<Animation::Rig>();
	shown->bones = meshSpot.source.bones = model->rig.bones;
	shown->skins = model->rig.skins;
	if (!ownClip)
		Animation::Retarget(spot.source, meshSpot.source, Json::object());
	for (ComponentAnimator* animator : stage->Animators())
	{
		animator->Resolve();
		animator->rig = shown;
	}
}

void ClipPreview::SetClip(const Animation::Clip& clip, float newOffset)
{
	take.clips = {clip};
	if (offset != newOffset)
	{
		offset = newOffset;
		spot.Set(offset, framing.span);
		meshSpot.Set(offset, framing.span);
	}
	if (!shown)
		return;
	shown->clips.clear();
	if (ownClip)
		shown->clips.push_back(clip);
	else
		Animation::Retarget(take, *shown, Json::object());
}

std::vector<float4x4> ClipPreview::BonesAt(float time) const
{
	std::vector<Animation::Pose> pose;
	std::vector<float4x4> bones;
	take.Sample(Clip(), time, pose);
	take.Matrices(pose, bones);
	if (!options.inPlace)
		return bones;
	const float4x4 correction = spot.At(time + offset);
	for (float4x4& bone : bones)
		bone = correction * bone;
	return bones;
}

void ClipPreview::Pose(float seconds)
{
	cursor = seconds;
	take.Sample(Clip(), cursor, local);
	world = BonesAt(cursor);
	PoseMesh();
}

void ClipPreview::PoseMesh()
{
	if (!stage)
		return;
	float4x4 correction = float4x4::identity;
	if (options.inPlace)
		correction = (ownClip ? spot : meshSpot).At(cursor + offset);
	const std::string clip = shown->clips.empty() ? std::string() : shown->clips.front().name;
	for (ComponentAnimator* animator : stage->Animators())
	{
		if (!clip.empty() && animator->current != clip)
			animator->Play(clip, 0, true);
		animator->Seek(cursor);
		for (float4x4& bone : animator->matrices)
			bone = correction * bone;
		++animator->generation;
		animator->ApplyAttachments();
	}
	stage->Refresh();
}

float4x4 ClipPreview::Space() const
{
	if (!stage || stage->Animators().empty())
		return float4x4::identity;
	return stage->Animators().front()->owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix().Transposed();
}

#pragma endregion

#pragma region Camera

void ClipPreview::Frame()
{
	framing = {};
	if (stage)
		framing = stage->Measure();
	else
	{
		AABB bounds;
		bounds.SetNegativeInfinity();
		for (const float4x4& bone : world)
			bounds.Enclose(bone.TranslatePart());
		framing = PreviewFraming::Of(bounds);
	}
	spot.Set(offset, framing.span);
	meshSpot.Set(offset, framing.span);
	flySpeed = ModuleCamera3D::ClampFlySpeed(framing.span * 2);
}

void ClipPreview::Focus(const std::string& bone)
{
	const int index = take.Index(bone);
	float3 center = framing.center;
	float span = framing.span;
	if (index >= 0)
	{
		center = Space().TransformPos(world.at(index).TranslatePart());
		span *= .3f;
	}
	CameraLens& lens = camera.frustum;
	float3 direction = -lens.front;
	if (!framed)
	{
		const float yaw = PreviewFraming::yaw, pitch = PreviewFraming::pitch;
		direction = float3(-sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
	}
	framed = true;
	lens.nearPlaneDistance = framing.span * .005f;
	lens.farPlaneDistance = framing.span * 200;
	camera.reference = center;
	camera.Move(center + direction * (span * .75f / std::tan(lens.verticalFov * .5f)));
	camera.LookAt(center);
}

float ClipPreview::PixelSize(float3 point) const
{
	const float depth = std::max((point - camera.frustum.pos).Dot(camera.frustum.front), camera.frustum.nearPlaneDistance);
	return 2 * depth * std::tan(camera.frustum.verticalFov * .5f) / height;
}

void ClipPreview::Navigate(ImVec2 size, bool hovered, const std::string& bone)
{
	const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle);
	if (hovered && clicked)
	{
		navigating = true;
		ImGui::SetWindowFocus();
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
		navigating = false;
	if (dragging || (!hovered && !navigating))
		return;
	const int index = take.Index(bone);
	const float3 pivot = index >= 0 ? Space().TransformPos(world.at(index).TranslatePart()) : framing.center;
	controls.Navigate(camera, size.y, &pivot, false, flySpeed);
	Controls();
	const ImGuiIO& io = ImGui::GetIO();
	if (!io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false))
		Focus(bone);
}

void ClipPreview::Controls()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper || io.MouseDown[0] || io.MouseDown[1])
		return;
	if (ImGui::IsKeyPressed(ImGuiKey_W, false))
		options.operation = ImGuizmo::TRANSLATE;
	if (ImGui::IsKeyPressed(ImGuiKey_E, false))
		options.operation = ImGuizmo::ROTATE;
	if (ImGui::IsKeyPressed(ImGuiKey_R, false))
		options.operation = ImGuizmo::SCALE;
	if (ImGui::IsKeyPressed(ImGuiKey_X, false))
		options.local = !options.local;
}

#pragma endregion

#pragma region View

bool ClipPreview::Draw(ImVec2 size, std::string& bone, Animation::Pose& pose, bool editable)
{
	size = {std::max(1.f, std::floor(size.x)), std::max(1.f, std::floor(size.y))};
	height = size.y;
	camera.SetAspectRatio(size.x / size.y);
	target.Resize(int(size.x), int(size.y));
	if (target.GetTexture())
		ImGui::Image(Graphics::UiTexture(target.GetTexture()), size, {0, 1}, {1, 0});
	else
		ImGui::Dummy(size);
	const ImVec2 origin = ImGui::GetItemRectMin();
	// Buttons that were drawn before the view lie on top of it.
	const bool hovered = ImGui::IsItemHovered() && !ImGui::IsAnyItemHovered() && !ImGui::GetDragDropPayload();
	Navigate(size, hovered, bone);

	Gizmos::BeginPanel(camera, {origin.x, origin.y}, {size.x, size.y}, hovered && !navigating);
	const int selected = take.Index(bone);
	const int pointed = hovered && !navigating && !dragging && options.bones ? PointedBone() : -1;
	if (options.ghosts)
	{
		for (float gap : {-ghostGap, ghostGap})
		{
			const float moment = std::clamp(cursor + gap, 0.f, Clip().length);
			if (moment == cursor)
				continue;
			DrawSkeleton(BonesAt(moment), gap < 0 ? float4(.3f, .55f, 1, .4f) : float4(.92f, .35f, .7f, .4f), -1, -1);
		}
	}
	if (options.bones)
		DrawSkeleton(world, float4(.25f, 1, .8f, .9f), selected, pointed);
	bool changed = false;
	const bool wasDragging = dragging;
	dragging = false;
	if (selected >= 0 && editable)
		changed = DrawHandles(selected, pose);
	const bool overHandles = Gizmos::CapturesMouse();
	Gizmos::End();
	Render({size.x, size.y});

	if (pointed >= 0 && !overHandles)
		ImGui::SetTooltip("%s", take.bones.at(pointed).name.c_str());
	if (hovered && !overHandles && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		pressed = true;
	if (pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		pressed = false;
		const bool click = !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left) && !wasDragging;
		if (click && hovered)
			bone = pointed >= 0 ? take.bones.at(pointed).name : std::string();
	}
	return changed;
}

void ClipPreview::DrawSkeleton(const std::vector<float4x4>& pose, float4 tint, int selected, int pointed) const
{
	const float4x4 space = Space();
	// Bones stay visible inside the mesh.
	Gizmos::depthTest = false;
	for (int i = 0; i < int(pose.size()); ++i)
	{
		const float3 point = space.TransformPos(pose[i].TranslatePart());
		const int parent = take.bones[i].parent;
		if (parent >= 0)
		{
			// The line belongs to the bone that turns it.
			Gizmos::color = parent == selected ? float4(1, .53f, .14f, tint.w) : tint;
			if (parent == pointed)
				Gizmos::color = float4(1, 1, 1, 1);
			Gizmos::lineWidth = parent == selected || parent == pointed ? 2.5f : 1.5f;
			Gizmos::DrawLine(space.TransformPos(pose[parent].TranslatePart()), point);
		}
		Gizmos::color = i == selected ? float4(1, .53f, .14f, tint.w) : tint;
		if (i == pointed)
			Gizmos::color = float4(1, 1, 1, 1);
		Gizmos::DrawSphere(point, PixelSize(point) * (i == selected || i == pointed ? 5.f : 3.f));
	}
	Gizmos::Reset();
}

int ClipPreview::PointedBone() const
{
	const float4x4 space = Space();
	const ImVec2 pointer = ImGui::GetMousePos();
	const float2 mouse(pointer.x, pointer.y);
	std::vector<float2> pixels(world.size());
	std::vector<bool> inside(world.size());
	int found = -1;
	float nearest = 9;
	for (int i = 0; i < int(world.size()); ++i)
	{
		inside[i] = Gizmos::Detail::Project(space.TransformPos(world[i].TranslatePart()), pixels[i]);
		if (!inside[i])
			continue;
		const float distance = pixels[i].Distance(mouse);
		if (distance >= nearest)
			continue;
		nearest = distance;
		found = i;
	}
	if (found >= 0)
		return found;
	nearest = 6;
	for (int i = 0; i < int(world.size()); ++i)
	{
		const int parent = take.bones[i].parent;
		if (parent < 0 || !inside[i] || !inside[parent])
			continue;
		const float distance = DistanceToLine(mouse, pixels[parent], pixels[i]);
		if (distance >= nearest)
			continue;
		nearest = distance;
		found = parent;
	}
	return found;
}

bool ClipPreview::DrawHandles(int bone, Animation::Pose& pose)
{
	const char* id = "##BoneHandles";
	const int parentBone = take.bones.at(bone).parent;
	float4x4 parent = Space();
	if (parentBone >= 0)
		parent = parent * world.at(parentBone);
	else if (options.inPlace)
		parent = parent * spot.At(cursor + offset);
	float4x4 inverse = parent;
	if (!inverse.Inverse())
		return false;
	pose = local.at(bone);
	const float3 position = parent.TransformPos(pose.position);
	Animation::Pose basis;
	parent.Decompose(basis.position, basis.rotation, basis.scale);
	const Quat rotation = (basis.rotation * pose.rotation).Normalized();
	const Quat axes = options.local ? rotation : Quat::identity;
	if (options.operation == ImGuizmo::TRANSLATE)
		pose.position = inverse.TransformPos(Gizmos::PositionHandle(position, axes, id));
	else if (options.operation == ImGuizmo::ROTATE)
	{
		pose.rotation = (basis.rotation.Conjugated() * Gizmos::RotationHandle(rotation, position, id)).Normalized();
	}
	else
		pose.scale = Gizmos::ScaleHandle(pose.scale, position, rotation, id);
	if (Gizmos::Detail::view.active != Gizmos::Detail::ControlID(id))
		return false;
	dragging = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	return pose.position.IsFinite() && pose.rotation.IsFinite() && pose.scale.IsFinite();
}

void ClipPreview::Orbit(float yaw, float pitch)
{
	const float3 direction(-sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
	camera.Move(camera.reference + direction * std::max(.01f, (camera.frustum.pos - camera.reference).Length()));
	camera.LookAt(camera.reference);
	framed = true;
}

Graphics::Handle ClipPreview::CaptureTexture() const
{
	return renderedFrame + 1 == Graphics::FrameCount() ? rendered : 0;
}

void ClipPreview::Render(float2 size)
{
	if (!Graphics::Recording() || !target.GetTexture())
		return;
	if (!quad)
		quad = SceneDisplay::CreateQuad();
	AssetPreview& character = stage ? *stage : empty;
	rendered = target.GetTexture();
	renderedFrame = Graphics::FrameCount();
	character.Render(rendered, size, camera, [this]
	{
		if (options.floor)
		{
			SceneGrid grid;
			grid.size = std::pow(10.f, std::round(std::log10(framing.span * .3f)));
			SceneDisplay::DrawGrid(camera, grid, quad);
		}
		Gizmos::RenderPanel();
	});
}

#pragma endregion

bool ClipPreview::Loaded() const
{
	return !take.bones.empty();
}

bool ClipPreview::HasMesh() const
{
	return stage != nullptr;
}

const Animation::Clip& ClipPreview::Clip() const
{
	return take.clips.front();
}

const Animation::Pose& ClipPreview::LocalPose(int bone) const
{
	return local.at(bone);
}

bool ClipPreview::Dragging() const
{
	return dragging;
}
