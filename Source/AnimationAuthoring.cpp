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
#include <numbers>
#include <stdexcept>
#include <utility>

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
	Ensure(!AuthorBusy() && !draft.paused, "Finish manual animation edits and resume Ember before continuing.");
	Ensure(!draft.active || draft.actor == actor, "Another author has an animation preview. Apply or discard it first.");
	OpenAuthored(asset, args);
	if (editChanged)
		Refresh();
	if (op == "draft" || op == "save" || op == "discard")
		Ensure(args.at("revision").get<uint64_t>() == revision, "Animation changed. Inspect it again.");
	if (op == "draft" || op == "save")
	{
		const std::string output = args.value("to", "");
		const bool shared = args.value("shared", false);
		Ensure(output.empty() ? shared && writable : !shared, "Choose a new .lsanim path or explicitly edit a writable shared source.");
		Ensure(!draft.active || draft.output == output, "Keep the same preview destination.");
	}
	if (op == "save")
		return ApplyDraft();
	if (op == "discard")
		CancelDraft();
	else if (op == "draft")
		DraftSteps(args, actor);
	else
		Ensure(op == "inspect" || op == "view" || op == "analyze", "Unknown editor operation.");
	if (editChanged)
		Refresh();
	if (op == "draft" && !args.at("steps").empty())
		ShowStep(args.at("steps").back());
	ApplyView(args);

	Json result = {{"path", open.Path()}, {"clip", open.name}, {"revision", revision}, {"draft", draft.active},
		{"length", take.clips.front().length}, {"time", timeline.time}, {"writable", writable}, {"playing", playing}};
	if (op == "analyze")
		result["analysis"] = MotionTools::Analyze(take);
	if (op == "inspect")
		result.update(Describe());
	return result;
}

void AnimationEditor::OpenAuthored(const std::string& asset, const Json& args)
{
	const std::string clip = args.value("clip", "");
	const std::string node = args.value("node", "");
	const bool same = HasClip() && open.asset == asset && (clip.empty() || open.name == clip) && node == character;
	if (!same || open.Stamp() != openStamp)
	{
		Ensure(args.value("op", "inspect") == "inspect" && !draft.active, "Inspect this clip before making changes.");
		Ensure(Open(asset, clip, node), "Cannot open the requested animation.");
	}
	if (!HasClip() && model && model->id == asset && !model->rig.bones.empty())
		StartNewClip();
	Ensure(HasClip(), "Select a model with a skeleton or a .lsanim file.");
}

void AnimationEditor::StartNewClip()
{
	open = {model->id, "New clip", false};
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

Animation::Rig AnimationEditor::StepReference(const Json& step) const
{
	if (step.at("op") != "combine")
		return {};
	if (step.contains("file"))
		return Reference({step.at("file").get<std::string>(), "", true});
	const std::string name = step.at("reference");
	const std::vector<ClipSource>::const_iterator found = std::ranges::find(clips, name, &ClipSource::name);
	Ensure(found != clips.end() && FileSystemProperties::Instance()->CanAIRead(found->Path()), "Reference not available.");
	return Reference(*found);
}

void AnimationEditor::DraftSteps(const Json& args, int actor)
{
	const Json& steps = args.at("steps");
	Ensure(steps.is_array() && steps.size() <= 256, "Supply at most 256 animation operations.");
	const std::string output = args.value("to", "");
	const bool blank = args.value("blank", false);
	Json edit = Edit();
	if (blank)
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
		const Animation::Rig reference = StepReference(step);
		Json operation = step;
		if ((step.at("op") == "walk" || step.at("op") == "run") && !step.contains("rootMotion"))
		{
			const ComponentAnimator* animator = Character(character);
			operation["rootMotion"] = animator && animator->settings.value("rootMotion", "InPlace") != "InPlace";
		}
		MotionTools::Apply(source, edit, operation, reference.clips.empty() ? nullptr : &reference);
	}
	// Throws before the preview changes when the result is not a valid edit.
	Animation::Rig checked = source;
	if (!edit.is_null())
		Animation::ApplyEdit(checked, edit);
	search.Reset();
	draft = {actor, true, output, std::move(edit), openStamp, draft.blank || blank || !known.contains(open.Key())};
	++revision;
	editChanged = true;
	playing = false;
}

void AnimationEditor::ShowStep(const Json& step)
{
	if (step.contains("bone") && take.Index(step.at("bone").get<std::string>()) >= 0)
		ChooseBone(step.at("bone").get<std::string>());
	else if (step.contains("shape"))
		ChooseShape(step.at("shape").get<std::string>());
	if (step.contains("time"))
		SetTime(step.at("time"));
}

void AnimationEditor::ApplyView(const Json& args)
{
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
}

AssetEditor::Json AnimationEditor::Describe() const
{
	Json result;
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
	Json edit = Edit();
	const ClipEditor editor(source, edit);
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
	return result;
}

void AnimationEditor::DrawMotionTools()
{
	if (!CanEdit() || !ImGui::CollapsingHeader("Motion tools"))
		return;
	DrawMotionSettings();
	constexpr std::pair<const char*, const char*> tools[] = {
		{"copy", "Copy"}, {"mirror", "Mirror"}, {"retime", "Retime"}, {"combine", "Combine"}, {"ik", "Bake IK"}, {"plant", "Plant"},
		{"smooth", "Smooth"}, {"walk", "Walk"}, {"run", "Run"}, {"breathe", "Breathe"}, {"anticipate", "Anticipate"},
		{"overlap", "Overlap"}};
	for (const std::pair<const char*, const char*>& tool : tools)
	{
		if (ImGui::Button(tool.second, {-1, 0}))
			ApplyMotion(tool.first);
	}
}

void AnimationEditor::DrawMotionSettings()
{
	ImGui::DragFloat("From", &motion.from, .01f, 0, take.clips.front().length);
	ImGui::DragFloat("Duration", &motion.length, .01f, .01f, 600);
	ImGui::DragFloat("Speed", &motion.speed, .01f, .05f, 20);
	ImGui::DragFloat("Stride", &motion.stride, .01f, 0, 5);
	ImGui::DragFloat("Weight", &motion.weight, .01f, 0, 3);
	ImGui::DragFloat("Intensity", &motion.intensity, .01f, 0, 5);
	ImGui::DragFloat("Stiffness", &motion.stiffness, .01f, 0, 1);
	ImGui::DragFloat("Exaggeration", &motion.exaggeration, .01f, 0, 3);
	ImGui::Checkbox("Root motion", &motion.travel);
	ImGui::DragFloat3("IK target", &motion.target.x, .01f);
	const std::string picked = Inspector::ClipButton("Reference file");
	if (!picked.empty())
		motion.reference = picked;
	const std::vector<ClipSource>::const_iterator selected = std::ranges::find(clips, motion.reference, &ClipSource::Key);
	const std::string label = selected != clips.end() ? selected->name : ClipSource{motion.reference, "", true}.Path();
	if (!ImGui::BeginCombo("Reference", label.c_str()))
		return;
	for (const ClipSource& candidate : clips)
	{
		ImGui::PushID(candidate.Key().c_str());
		if (ImGui::Selectable(candidate.name.c_str(), candidate.Key() == motion.reference))
			motion.reference = candidate.Key();
		ImGui::PopID();
	}
	ImGui::EndCombo();
}

void AnimationEditor::ApplyMotion(const std::string& op)
{
	try
	{
		Json args = {{"op", op}, {"time", timeline.time}, {"length", motion.length}, {"duration", motion.length},
			{"speed", motion.speed}, {"stride", motion.stride}, {"weight", motion.weight}, {"intensity", motion.intensity},
			{"stiffness", motion.stiffness}, {"exaggeration", motion.exaggeration}, {"rootMotion", motion.travel}};
		if (op == "ik" || op == "smooth" || op == "plant" || op == "breathe" || op == "anticipate" || op == "overlap")
			args["bone"] = bone;
		// The other tools accept more weight than a blend does.
		if (op == "smooth")
			args["weight"] = std::min(motion.weight, 1.f);
		if (op == "ik")
			args["target"] = {motion.target.x, motion.target.y, motion.target.z};
		if (op == "plant")
			args["end"] = std::min(timeline.time + motion.length, take.clips.front().length);
		if (op == "copy" || op == "mirror" || op == "combine")
			args["from"] = motion.from;
		Animation::Rig reference;
		if (op == "combine")
		{
			Ensure(!motion.reference.empty(), "Choose a reference clip.");
			const std::vector<ClipSource>::const_iterator found = std::ranges::find(clips, motion.reference, &ClipSource::Key);
			reference = found == clips.end() ? Reference({motion.reference, "", true}) : Reference(*found);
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
