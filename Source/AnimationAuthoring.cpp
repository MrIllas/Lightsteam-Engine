#define NOMINMAX
#include "AnimationEditor.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include "InspectorReference.h"
#include "ModuleFileSystem.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "MotionTools.h"
#include "ProjectHistory.h"
#include "ResourceModel.h"
#include "ScriptRuntime.h"
#include "Tools/ImGuiUtilities.h"
#include "Tools/MathGeoLibUtilities.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <numbers>
#include <stdexcept>

namespace
{
	void Ensure(bool ok, const char* message)
	{
		if (!ok)
			throw std::runtime_error(message);
	}
}

bool AnimationEditor::AuthorBusy() const
{
	return Changing() || Holding() || Unsaved() || !pendingAsset.empty();
}

Graphics::Handle AnimationEditor::CaptureTexture() const
{
	const FileSystemProperties& files = *FileSystemProperties::Instance();
	if (!enabled || !HasClip() || !files.CanAIRead(open.Path()) || poseChanged || editChanged)
		return 0;
	if (model)
	{
		const ClipSource mesh{model->id, "", false};
		if (!files.CanAIRead(mesh.Path()))
			return 0;
	}
	return preview.CaptureTexture();
}

Animation::Rig AnimationEditor::Reference(const ClipSource& clip) const
{
	Animation::Rig rig;
	if (clip.file)
		rig = ClipAssets::ReadFile(clip);
	else
	{
		Ensure(model && model->id == clip.asset, "Open the reference model.");
		const Animation::Clip* found = model->rig.Find(clip.name);
		Ensure(found, "Reference clip is missing.");
		rig.bones = model->rig.bones;
		rig.clips.push_back(*found);
	}
	const Json edit = clip.ReadEdit();
	if (!edit.is_null())
		Animation::ApplyEdit(rig, edit);
	return rig;
}

void AnimationEditor::CancelDraft()
{
	if (!draft.active)
		return;
	draft = {};
	++revision;
	editChanged = true;
	playing = false;
}

AssetEditor::Json AnimationEditor::ApplyDraft()
{
	Ensure(draft.active && !AuthorBusy() && open.Stamp() == draft.stamp, "Clip changed. Inspect it again.");
	if (editChanged)
		Refresh();
	const std::string output = draft.output;
	if (output.empty())
	{
		Ensure(writable && open.Writable(), "Choose a writable copy.");
		if (ProjectHistory::current)
			ProjectHistory::current->Protect(open.Path() + (open.file ? "" : ".meta"));
		Json edit = draft.edit;
		CancelDraft();
		Store(std::move(edit));
		Ensure(Save(), "Could not save the animation. Changes remain in the editor.");
	}
	else
	{
		const size_t slash = output.find_last_of('/');
		Ensure(slash != output.npos && output.ends_with(".lsanim"), "Choose a .lsanim output.");
		const std::string name = output.substr(slash + 1, output.size() - slash - 8);
		Ensure(!name.empty(), "Choose a clip name.");
		GameObject* object = character.empty() ? nullptr : Scripts::Find(SceneProperties::Instance()->root, character);
		ComponentAnimator* animator = object ? object->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
		Ensure(character.empty() || (animator && !EditorProperties::Instance()->hierarchy.Locked(object)), "The target Animator changed or is locked.");
		Animation::Rig result = take;
		result.skins.clear();
		Animation::Clip& clip = result.clips.front();
		if (draft.blank)
			clip.name = name;
		const std::string id = ClipAssets::Create(resources, output.substr(0, slash), name, result);
		CancelDraft();
		if (animator)
			animator->LinkClip(id);
		ListClips();
		LoadClip({id, clip.name, true});
	}
	return {{"path", open.Path()}, {"id", open.asset}, {"clip", open.name}, {"revision", revision}};
}

AssetEditor::Json AnimationEditor::Author(const std::string& asset, const Json& args, int actor)
{
	const std::string op = args.value("op", "inspect");
	const std::string clip = args.value("clip", "");
	const std::string node = args.value("node", "");
	Ensure(!AuthorBusy() && !draft.paused, "Finish manual animation edits and resume Ember before continuing.");
	Ensure(!draft.active || draft.actor == actor, "Another author has an animation preview. Apply or discard it first.");
	const bool same = HasClip() && open.asset == asset && (clip.empty() || open.name == clip) && node == character;
	if (!same || (HasClip() && open.Stamp() != openStamp))
	{
		Ensure(op == "inspect" && !draft.active, "Inspect this clip before making changes.");
		Ensure(Open(asset, clip, node), "Cannot open the requested animation.");
	}
	if (!HasClip() && model && model->id == asset && !model->rig.bones.empty())
	{
		open = {asset, "New clip", false};
		openStamp = open.Stamp();
		writable = false;
		source.bones = model->rig.bones;
		source.clips = {{"New clip", 1.f}};
		opened[open.Key()] = nullptr;
		take = source;
		timeline.Reset();
		playing = false;
		shapes.clear();
		preview.Load(source, model, true);
		editChanged = true;
	}
	Ensure(HasClip(), "Select a model with a skeleton or a .lsanim file.");
	if (editChanged)
		Refresh();
	const bool write = op == "draft" || op == "save" || op == "discard";
	if (write)
		Ensure(args.at("revision").get<uint64_t>() == revision, "Animation changed. Inspect it again.");
	const std::string output = args.value("to", "");
	if (op == "save" || op == "draft")
	{
		Ensure((!output.empty() && !args.value("shared", false)) || (output.empty() && args.value("shared", false) && writable),
			"Choose a new .lsanim path or explicitly edit a writable shared source.");
		Ensure(!draft.active || draft.output == output, "Keep the same preview destination.");
	}
	if (op == "save")
		return ApplyDraft();
	if (op == "discard")
		CancelDraft();
	else if (op == "draft")
	{
		const Json& steps = args.at("steps");
		Ensure(steps.is_array() && steps.size() <= 256, "Supply at most 256 animation operations.");
		Json edit = Edit();
		if (args.value("blank", false))
		{
			Ensure(!output.empty() && !draft.active, "Start a new file to create a blank animation.");
			edit = Animation::NewEdit(source.clips.front());
			edit["events"] = Json::array();
			for (const ClipTrack& track : tracks)
			{
				if (track.kind != ClipKey::Kind::Event)
					edit[track.kind == ClipKey::Kind::Bone ? "bones" : "shapes"][track.name] = Json::array();
			}
		}
		for (const Json& step : steps)
		{
			Animation::Rig reference;
			if (step.at("op") == "combine" && step.contains("file"))
				reference = Reference({step.at("file").get<std::string>(), "", true});
			else if (step.at("op") == "combine")
			{
				const std::string name = step.at("reference");
				const std::vector<ClipSource>::const_iterator found = std::ranges::find(clips, name, &ClipSource::name);
				Ensure(found != clips.end() && FileSystemProperties::Instance()->CanAIRead(found->Path()), "Reference not available.");
				reference = Reference(*found);
			}
			Json operation = step;
			if ((step.at("op") == "walk" || step.at("op") == "run") && !step.contains("rootMotion"))
			{
				const ComponentAnimator* animator = Character(character);
				operation["rootMotion"] = animator && animator->settings.value("rootMotion", "InPlace") != "InPlace";
			}
			MotionTools::Apply(source, edit, operation, reference.clips.empty() ? nullptr : &reference);
		}
		Animation::Rig checked = source;
		if (!edit.is_null())
			Animation::ApplyEdit(checked, edit);
		search.Reset();
		draft = {actor, true, output, std::move(edit), openStamp, draft.blank || args.value("blank", false) || !known.contains(open.Key())};
		++revision;
		editChanged = true;
		playing = false;
	}
	else
		Ensure(op == "inspect" || op == "view" || op == "analyze", "Unknown editor operation.");
	if (editChanged)
		Refresh();
	if (op == "draft" && !args.at("steps").empty())
	{
		const Json& last = args.at("steps").back();
		if (last.contains("bone") && take.Index(last.at("bone").get<std::string>()) >= 0)
			ChooseBone(last.at("bone").get<std::string>());
		else if (last.contains("shape"))
			ChooseShape(last.at("shape").get<std::string>());
		if (last.contains("time"))
			SetTime(last.at("time"));
	}
	if (args.contains("bone"))
	{
		const std::string selected = args.at("bone");
		Ensure(take.Index(selected) >= 0, "Unknown bone.");
		ChooseBone(selected);
	}
	if (args.contains("shape"))
		ChooseShape(args.at("shape").get<std::string>());
	if (args.contains("time"))
	{
		playing = false;
		SetTime(args.at("time"));
	}
	loop = args.value("loop", loop);
	rate = std::clamp(args.value("rate", rate), -8.f, 8.f);
	fps = std::clamp(args.value("fps", fps), 1.f, 240.f);
	playing = args.value("playing", playing);
	preview.options.bones = args.value("skeleton", preview.options.bones);
	preview.options.ghosts = args.value("ghosts", preview.options.ghosts);
	if (args.contains("inPlace"))
	{
		preview.options.inPlace = args.at("inPlace");
		poseChanged = true;
	}
	if (args.contains("yaw") || args.contains("pitch"))
	{
		const float radians = std::numbers::pi_v<float> / 180;
		preview.Orbit(args.value("yaw", 0.f) * radians, std::clamp(args.value("pitch", 0.f), -89.f, 89.f) * radians);
	}
	Json result = {{"path", open.Path()}, {"clip", open.name}, {"revision", revision}, {"draft", draft.active},
		{"length", take.clips.front().length}, {"time", timeline.time}, {"writable", writable}, {"playing", playing}};
	if (op == "analyze")
		result["analysis"] = MotionTools::Analyze(take);
	if (op == "inspect")
	{
		Json edit = Edit();
		const ClipEditor editor(source, edit);
		for (const Animation::Bone& joint : take.bones)
			result["bones"].push_back({joint.name, joint.parent});
		for (const ClipSource& candidate : clips)
		{
			if (FileSystemProperties::Instance()->CanAIRead(candidate.Path()))
				result["clips"].push_back(candidate.name);
		}
		result["shapes"] = shapes;
		if (draft.active)
			result["destination"] = draft.output;
		result["events"] = events;
		if (!bone.empty())
		{
			result["keys"] = editor.Keys(ClipKey::Kind::Bone, bone);
			std::vector<Animation::Pose> pose;
			take.Sample(take.clips.front(), timeline.time, pose);
			const Animation::Pose& local = pose.at(take.Index(bone));
			const float3 degrees = MathGeoLibUtilities::ToEulerDegrees(local.rotation);
			result["pose"] = {{"position", {local.position.x, local.position.y, local.position.z}},
				{"rotation", {degrees.x, degrees.y, degrees.z}}, {"scale", {local.scale.x, local.scale.y, local.scale.z}}};
		}
		if (!shape.empty())
			result["keys"] = editor.Keys(ClipKey::Kind::Shape, shape);
	}
	return result;
}

void AnimationEditor::DrawMotionTools()
{
	if (!CanEdit() || !ImGui::CollapsingHeader("Motion tools"))
		return;
	ImGui::DragFloat("From", &motionFrom, .01f, 0, take.clips.front().length);
	ImGui::DragFloat("Duration", &motionLength, .01f, .01f, 600);
	ImGui::DragFloat("Speed", &motionSpeed, .01f, .05f, 20);
	ImGui::DragFloat("Stride", &motionStride, .01f, 0, 5);
	ImGui::DragFloat("Weight", &motionWeight, .01f, 0, 3);
	ImGui::DragFloat("Intensity", &motionStrength, .01f, 0, 5);
	ImGui::DragFloat("Stiffness", &motionStiffness, .01f, 0, 1);
	ImGui::DragFloat("Exaggeration", &motionExaggeration, .01f, 0, 3);
	ImGui::Checkbox("Root motion", &motionTravel);
	ImGui::DragFloat3("IK target", &motionTarget.x, .01f);
	const std::string picked = Inspector::ClipButton("Reference file");
	if (!picked.empty())
		motionReference = picked;
	const std::vector<ClipSource>::const_iterator selected = std::ranges::find(clips, motionReference, &ClipSource::Key);
	const std::string referenceLabel = selected != clips.end() ? selected->name : ClipSource{motionReference, "", true}.Path();
	if (ImGui::BeginCombo("Reference", referenceLabel.c_str()))
	{
		for (const ClipSource& candidate : clips)
		{
			ImGui::PushID(candidate.Key().c_str());
			if (ImGui::Selectable(candidate.name.c_str(), candidate.Key() == motionReference))
				motionReference = candidate.Key();
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	for (const char* action : {"copy", "mirror", "retime", "combine", "ik", "plant", "smooth", "walk", "run", "breathe", "anticipate", "overlap"})
	{
		std::string label = action;
		label.front() = char(std::toupper(static_cast<unsigned char>(label.front())));
		if (label == "Ik")
			label = "Bake IK";
		if (!ImGui::Button(label.c_str(), {-1, 0}))
			continue;
		try
		{
			const std::string op = action;
			Json args = {{"op", op}, {"time", timeline.time}, {"length", motionLength}, {"duration", motionLength},
				{"speed", motionSpeed}, {"stride", motionStride}, {"weight", motionWeight}, {"intensity", motionStrength},
				{"stiffness", motionStiffness}, {"exaggeration", motionExaggeration}, {"rootMotion", motionTravel}};
			if (op == "ik" || op == "smooth" || op == "plant" || op == "breathe" || op == "anticipate" || op == "overlap")
				args["bone"] = bone;
			if (op == "ik")
				args["target"] = {motionTarget.x, motionTarget.y, motionTarget.z};
			if (op == "plant")
				args["end"] = std::min(timeline.time + motionLength, take.clips.front().length);
			if (op == "copy" || op == "mirror" || op == "combine")
				args["from"] = motionFrom;
			Animation::Rig reference;
			if (op == "combine")
			{
				const std::vector<ClipSource>::const_iterator found = std::ranges::find(clips, motionReference, &ClipSource::Key);
				Ensure(!motionReference.empty(), "Choose a reference clip.");
				reference = found == clips.end() ? Reference({motionReference, "", true}) : Reference(*found);
			}
			Json changed = Edit();
			MotionTools::Apply(source, changed, args, &reference);
			Animation::Rig checked = source;
			Animation::ApplyEdit(checked, changed);
			Store(std::move(changed));
			message.clear();
		}
		catch (const std::exception& error)
		{
			message = error.what();
		}
	}
}
