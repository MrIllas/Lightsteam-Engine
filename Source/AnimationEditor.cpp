#define NOMINMAX
#include "AnimationEditor.h"
#include "AnimationImport.h"
#include "AnimationPose.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include "Globals.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ObjectPicker.h"
#include "ResourceAnimation.h"
#include "ResourceModel.h"
#include "ScriptRuntime.h"
#include "External/PugiXml/src/pugixml.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

using Kind = ClipKey::Kind;

namespace
{
	std::string FileName(const std::string& path)
	{
		const std::string file = path.substr(path.find_last_of('/') + 1);
		return file.substr(0, file.find_last_of('.'));
	}

	template<class T> T* Find(const std::string& id)
	{
		return ResourceProperties::Instance()->Find<T>(id.c_str());
	}
}

AnimationEditor::AnimationEditor(ModuleCamera3D& controls, ModuleResources& resources)
	: AssetEditor("Animation"), resources(resources), preview(controls)
{
	document = shownDocument = Json::object();
	constexpr ImGuiWindowFlags view = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
	AddPanel("Clip details", [this]
	{
		DrawClipDetails();
	});
	AddPanel("Bones", [this]
	{
		DrawBones();
	});
	AddPanel("3D view", [this]
	{
		DrawView();
	}, view);
	AddPanel("Timeline", [this]
	{
		DrawTimeline();
	}, view);
	AddPanel("Curves", [this]
	{
		DrawCurves();
	}, view);
	AddPanel("Details", [this]
	{
		DrawDetails();
	});
	AddPanel("Clips", [this]
	{
		DrawClips();
	});
}

void AnimationEditor::BuildLayout(ImGuiID root)
{
	ImGuiID center = root;
	const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, .19f, nullptr, &center);
	ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, .27f, nullptr, &center);
	const ImGuiID clipList = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, .45f, nullptr, &right);
	const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, .38f, nullptr, &center);
	DockPanel("Clip details", left);
	DockPanel("Bones", left);
	DockPanel("3D view", center);
	DockPanel("Timeline", bottom);
	DockPanel("Curves", bottom);
	DockPanel("Details", right);
	DockPanel("Clips", clipList);
}

#pragma region Assets

std::string AnimationEditor::AssetName() const
{
	const Resource* resource = Find<Resource>(model ? model->id : open.asset);
	return resource ? FileName(resource->GetAssetsFile()) : name;
}

const ComponentAnimator* AnimationEditor::Character(const std::string& id) const
{
	GameObject* object = id.empty() ? nullptr : Scripts::Find(SceneProperties::Instance()->root, id);
	return object ? object->GetComponent<ComponentAnimator>(ANIMATOR) : nullptr;
}

std::string AnimationEditor::Folder() const
{
	const Resource* resource = Find<Resource>(open.asset.empty() && model ? model->id : open.asset);
	if (!resource)
		return "Assets";
	const std::string path = resource->GetAssetsFile();
	return path.substr(0, path.find_last_of('/'));
}

void AnimationEditor::RequestAsset(const std::string& asset)
{
	if (asset.empty())
		return;

	Resource* resource = ResourceProperties::Instance()->Find<Resource>(asset.c_str());
	ResourceModel* selected = dynamic_cast<ResourceModel*>(resource);
	const ResourceAnimation* animation = dynamic_cast<ResourceAnimation*>(resource);
	if (!selected && (!animation || !animation->IsClip()))
	{
		message = "Choose a model with a skeleton or an animation clip (.lsanim).";
		return;
	}
	if (selected && Unsaved())
	{
		try
		{
			const std::shared_ptr<const Animation::Rig> rig = selected->AnimationRig();
			if (!rig || rig->bones.empty())
			{
				message = selected->GetName() + " has no skeleton.";
				return;
			}
		}
		catch (const std::exception& e)
		{
			message = e.what();
			return;
		}
	}
	Settle([this, asset]
	{
		pendingAsset = asset;
	});
}

bool AnimationEditor::Open(const std::string& asset, const std::string& clip, const std::string& newCharacter)
{
	if (draft.active)
	{
		message = "Apply or discard the animation preview before switching.";
		return false;
	}
	try
	{
		ClipSource first{asset, clip, Find<ResourceAnimation>(asset) != nullptr};
		std::string modelId = asset;
		if (first.file)
		{
			const std::shared_ptr<const Animation::Rig> clipRig = Find<ResourceAnimation>(asset)->Take();
			if (!clipRig)
				throw std::runtime_error("This file is not a readable clip.");
			first.name = clipRig->clips.front().name;
			const ComponentAnimator* animator = Character(newCharacter);
			modelId = animator ? animator->settings.value("model", "") : "";
		}
		std::shared_ptr<const AnimatedModel> newModel;
		if (ResourceModel* resource = Find<ResourceModel>(modelId))
			newModel = AnimatedModel::Read(*resource);
		if (!first.file && !newModel)
			throw std::runtime_error("The model of this clip is missing.");
		if (!first.file && newModel->rig.bones.empty())
			throw std::runtime_error("This model has no skeleton.");
		if (!first.file && !clip.empty() && !newModel->rig.Find(clip))
			throw std::runtime_error("The model no longer has the clip " + clip + ".");

		search.Reset();
		++revision;
		character = newCharacter;
		model = std::move(newModel);
		message.clear();
		known.clear();
		opened.clear();
		written.clear();
		shownDocument = Json::object();
		SetDocument(shownDocument);
		open = {};
		source = take = {};
		bone.clear();
		shape.clear();
		lastClip.clear();
		lastModel.clear();
		assetChanges = Resource::Changes();
		if (first.file || !first.name.empty())
			LoadClip(first);
		ListClips();
		if (!HasClip() && !clips.empty())
			LoadClip(clips.front());
		if (!HasClip())
			preview.Clear();
		lastAsset = asset;
		if (first.file && !model)
			FindModel();
	}
	catch (const std::exception& e)
	{
		message = e.what();
		LOG(LOG_TYPE::ERRO, "Cannot open the clip %s: %s", clip.c_str(), e.what());
		return false;
	}
	return true;
}

bool AnimationEditor::Show(const std::string& asset, const std::string& clip, const std::string& newCharacter)
{
	if (!enabled || draft.active || character != newCharacter)
		return false;
	const std::vector<ClipSource>::const_iterator found = std::ranges::find_if(clips, [&](const ClipSource& candidate)
	{
		return candidate.asset == asset && (clip.empty() || candidate.name == clip);
	});
	if (found == clips.end())
		return false;
	Select(ClipSource(*found));
	return true;
}

bool AnimationEditor::Reopen()
{
	if (HasClip() || model || lastAsset.empty())
		return true;
	const std::string clip = lastClip, preferred = lastModel;
	if (!Find<Resource>(lastAsset) || !Open(lastAsset, clip, {}))
	{
		lastAsset.clear();
		lastClip.clear();
		lastModel.clear();
		return true;
	}
	if (open.file && !preferred.empty() && Find<ResourceModel>(preferred))
		SetModel(preferred);
	return true;
}

void AnimationEditor::LoadSettings(const pugi::xml_node& settings)
{
	AssetEditor::LoadSettings(settings);
	lastAsset = settings.attribute("asset").as_string();
	lastClip = settings.attribute("clip").as_string();
	lastModel = settings.attribute("model").as_string();
	// A window that was left open shows its last clip again.
	if (enabled)
		enabled = Reopen();
}

void AnimationEditor::SaveSettings(pugi::xml_node settings) const
{
	AssetEditor::SaveSettings(settings);
	for (const char* attribute : {"asset", "clip", "model"})
	{
		if (!settings.attribute(attribute))
			settings.append_attribute(attribute);
	}
	settings.attribute("asset") = lastAsset.c_str();
	settings.attribute("clip") = lastClip.c_str();
	settings.attribute("model") = lastModel.c_str();
}

void AnimationEditor::LoadClip(const ClipSource& clip)
{
	CancelDraft();
	++revision;
	Animation::Rig loaded;
	if (clip.file)
		loaded = ClipAssets::ReadFile(clip);
	else
	{
		const Animation::Clip* found = model && model->id == clip.asset ? model->rig.Find(clip.name) : nullptr;
		if (!found)
			throw std::runtime_error("The model no longer has the clip " + clip.name + ".");
		loaded.bones = model->rig.bones;
		loaded.clips.push_back(*found);
	}
	const Json edit = clip.ReadEdit();
	const std::string key = clip.Key();
	opened.try_emplace(key, edit);
	known[key] = clip;
	const bool sameClip = HasClip() && open.Key() == key;
	open = clip;
	writable = open.Writable();
	openStamp = open.Stamp();
	source = std::move(loaded);
	take = source;
	heldPoses.clear();
	heldShapes.clear();
	if (!sameClip)
	{
		timeline.Reset();
		playing = false;
		fps = source.clips.front().framesPerSecond > 0 ? float(source.clips.front().framesPerSecond) : 30.f;
	}
	timeline.selected.clear();
	if (take.Index(bone) < 0)
		bone.clear();
	shapes.clear();
	if (model)
	{
		for (const Animation::Skin& skin : model->rig.skins)
		{
			for (const std::pair<const std::string, std::vector<Animation::Delta>>& target : skin.shapes)
			{
				if (!std::ranges::contains(shapes, target.first))
					shapes.push_back(target.first);
			}
		}
	}
	if (!std::ranges::contains(shapes, shape))
		shape.clear();
	timeline.active = bone.empty() ? shape : bone;
	lastClip = open.name;
	lastAsset = open.asset;
	lastModel = model ? model->id : "";
	preview.Load(source, model, !open.file);
	editChanged = poseChanged = true;
}

void AnimationEditor::Select(const ClipSource& clip)
{
	if (HasClip() && open.Key() == clip.Key())
		return;
	message.clear();
	try
	{
		LoadClip(clip);
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

void AnimationEditor::SetModel(const std::string& id)
{
	message.clear();
	try
	{
		std::shared_ptr<const AnimatedModel> chosen;
		if (ResourceModel* resource = Find<ResourceModel>(id))
		{
			chosen = AnimatedModel::Read(*resource);
			if (Animation::BoneNames(source).Compare(Animation::JointNames(chosen->rig)) == Animation::JointMatch::None)
			{
				throw std::runtime_error(resource->GetName() + " has different bones than this clip.");
			}
		}
		search.Reset();
		model = std::move(chosen);
		LoadClip(ClipSource(open));
		ListClips();
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

void AnimationEditor::FindModel()
{
	ResourceAnimation* resource = Find<ResourceAnimation>(open.asset);
	if (!resource)
		return;
	ModelRequest request;
	request.joints = joints;
	request.Prepare(*resource);
	search = BackgroundJobManager::Instance().Start("Find preview model", [request = std::move(request)](std::stop_token)
	{
		return ModelData::Read(request);
	});
}

void AnimationEditor::ListClips()
{
	clips.clear();
	if (!model && !HasClip())
		return;
	const auto add = [this](const ClipSource& clip)
	{
		const std::string key = clip.Key();
		if (std::ranges::find(clips, key, &ClipSource::Key) == clips.end())
			clips.push_back(clip);
	};
	if (model)
	{
		for (const Animation::Clip& clip : model->rig.clips)
			add({model->id, clip.name, false});
	}
	const ComponentAnimator* animator = Character(character);
	if (animator)
	{
		for (const ComponentAnimator::LinkedClip& link : animator->LinkedClips())
		{
			add({link.asset, link.take->clips.front().name, true});
		}
	}
	if (HasClip() && open.file)
		add(open);
	for (const ClipSource& clip : ClipAssets::InFolder(Folder(), model.get()))
		add(clip);
}

void AnimationEditor::CheckAssets()
{
	if (search.Ready())
	{
		try
		{
			const ModelData found = search.Get();
			for (const std::pair<const std::string, std::vector<std::string>>& names : found.joints)
				joints[names.first] = names.second;
			search.Reset();
			if (!found.match.empty())
				SetModel(found.match);
		}
		catch (const std::exception&)
		{
			// Without a match, the clip still shows its bones.
			search.Reset();
		}
	}
	if (assetChanges == Resource::Changes())
		return;
	assetChanges = Resource::Changes();
	try
	{
		bool reload = false;
		if (model)
		{
			ResourceModel* resource = Find<ResourceModel>(model->id);
			if (!resource)
			{
				model.reset();
				if (!open.file)
					throw std::runtime_error("The model was deleted.");
				reload = true;
			}
			else if (!model->Current(*resource))
			{
				model = AnimatedModel::Read(*resource);
				reload = true;
			}
		}
		if (HasClip() && open.Path().empty())
			throw std::runtime_error("The file of this clip was deleted.");
		if (HasClip() && open.Stamp() != openStamp)
		{
			// Another program changed the clip. Without unsaved edits, show what it wrote.
			if (!Unsaved())
			{
				opened.clear();
				written.clear();
				shownDocument = Json::object();
				SetDocument(shownDocument);
			}
			reload = true;
		}
		if (reload && draft.active)
		{
			draft.paused = true;
			message = "The source changed. Discard the preview and inspect the new version.";
			return;
		}
		if (reload && HasClip())
			LoadClip(ClipSource(open));
		else if (preview.Outdated())
		{
			preview.Reload();
			editChanged = true;
		}
		ListClips();
		message.clear();
	}
	catch (const std::exception& e)
	{
		preview.Clear();
		open = {};
		message = e.what();
		ListClips();
	}
}

void AnimationEditor::Create(const std::string& folder, const std::string& fileName, Animation::Rig clip)
{
	message.clear();
	try
	{
		clip.skins.clear();
		const std::string id = ClipAssets::Create(resources, folder, fileName, clip);
		ListClips();
		ClipSource created{id, clip.clips.front().name, true};
		if (std::ranges::find(clips, created.Key(), &ClipSource::Key) == clips.end())
			clips.push_back(created);
		Select(created);
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

void AnimationEditor::Duplicate()
{
	Animation::Rig copy = source;
	const Json edit = Edit();
	if (!edit.is_null())
		Animation::ApplyEdit(copy, edit);
	Create("Assets", open.file ? FileName(open.Path()) : open.name, std::move(copy));
}

void AnimationEditor::Reimport()
{
	message.clear();
	try
	{
		ResourceModel* resource = model ? Find<ResourceModel>(model->id) : nullptr;
		if (!resource)
			return;
		Animation::ReimportClips(*resource);
		model = AnimatedModel::Read(*resource);
		if (HasClip())
			LoadClip(ClipSource(open));
		ListClips();
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
}

#pragma endregion

#pragma region Document

bool AnimationEditor::Changing() const
{
	const bool event = timeline.selected.size() == 1 && timeline.selected.begin()->kind == Kind::Event;
	return preview.Dragging() || (event && Inspector::ObjectPicker::Instance().Trying());
}

AssetEditor::Json AnimationEditor::Edit() const
{
	if (draft.active)
		return draft.edit;
	if (!HasClip())
		return nullptr;
	const std::string key = open.Key();
	const Json::const_iterator changed = document.find(key);
	return changed == document.end() ? opened.at(key) : *changed;
}

void AnimationEditor::Store(Json edit)
{
	++revision;
	if (draft.active)
	{
		draft.edit = std::move(edit);
		draft.paused = true;
		editChanged = true;
		return;
	}
	const std::string key = open.Key();
	if (edit == opened.at(key))
		document.erase(key);
	else
		document[key] = std::move(edit);
	shownDocument = document;
	editChanged = true;
	Edited();
}

void AnimationEditor::Change(const std::function<void(ClipEditor& editor)>& change)
{
	if (!CanEdit())
		return;
	Json edit = Edit();
	ClipEditor editor(source, edit);
	change(editor);
	Store(std::move(edit));
}

void AnimationEditor::Write()
{
	std::set<std::string> keys = written;
	for (Json::const_iterator edit = document.begin(); edit != document.end(); ++edit)
		keys.insert(edit.key());
	for (const std::string& key : keys)
	{
		const ClipSource& clip = known.at(key);
		const Json::const_iterator changed = document.find(key);
		const Json& edit = changed == document.end() ? opened.at(key) : *changed;
		if (clip.ReadEdit() == edit)
			continue;
		clip.WriteEdit(edit);
		written.insert(key);
	}
	if (HasClip())
		openStamp = open.Stamp();
}

void AnimationEditor::DocumentChanged()
{
	CancelDraft();
	++revision;
	Release();
	timeline.selected.clear();
	editChanged = true;
	const auto differs = [this](const std::string& key)
	{
		const Json::const_iterator now = document.find(key), before = shownDocument.find(key);
		if (now == document.end() || before == shownDocument.end())
			return (now == document.end()) != (before == shownDocument.end());
		return *now != *before;
	};
	const bool here = HasClip() && differs(open.Key());
	std::string other;
	for (const std::pair<const std::string, ClipSource>& clip : known)
	{
		if (differs(clip.first))
			other = clip.first;
	}
	shownDocument = document;
	// Show the clip that changed.
	if (!here && !other.empty())
		Select(ClipSource(known.at(other)));
}

void AnimationEditor::Refresh()
{
	if (!HasClip())
		return;
	Json edit = Edit();
	ClipEditor editor(source, edit);
	const float offset = editor.Offset();
	if (editChanged)
	{
		tracks = editor.Tracks();
		events = editor.Keys(Kind::Event, "");
		timeline.time = std::min(timeline.time, editor.Length());
	}
	// Poses without a key show as if they had one, so the mesh and the curves follow them.
	for (const std::pair<const std::string, Animation::Pose>& held : heldPoses)
		editor.KeyPose(held.first, timeline.time, held.second);
	for (const std::pair<const std::string, float>& held : heldShapes)
		editor.KeyShape(held.first, timeline.time, held.second);
	try
	{
		Animation::Rig edited = source;
		if (!edit.is_null())
			Animation::ApplyEdit(edited, edit);
		take = std::move(edited);
	}
	catch (const std::exception& e)
	{
		message = e.what();
	}
	preview.SetClip(take.clips.front(), offset);
	editChanged = false;
	poseChanged = true;
}

#pragma endregion

#pragma region Playback and keys

void AnimationEditor::BeginFrame()
{
	if (!pendingAsset.empty())
		Open(std::exchange(pendingAsset, {}), {}, {});
	if (!model && !HasClip())
		return;
	CheckAssets();
	if (!HasClip())
		return;
	Advance();
	if (editChanged)
		Refresh();
	if (!poseChanged)
		return;
	preview.Pose(timeline.time);
	poseChanged = false;
}

void AnimationEditor::Advance()
{
	if (!playing)
		return;
	const float length = take.clips.front().length;
	float next = timeline.time + ImGui::GetIO().DeltaTime * rate;
	if (loop)
		next = Animation::Wrap(next, length);
	else if (next >= length || next <= 0)
	{
		next = std::clamp(next, 0.f, length);
		playing = false;
	}
	SetTime(next);
}

void AnimationEditor::SetTime(float seconds)
{
	timeline.time = std::clamp(seconds, 0.f, take.clips.front().length);
	Release();
	poseChanged = true;
}

void AnimationEditor::Step(int frames)
{
	playing = false;
	SetTime((std::round(timeline.time * fps) + frames) / fps);
}

void AnimationEditor::TogglePlay()
{
	playing = !playing;
	const float length = take.clips.front().length;
	if (playing && !loop && timeline.time >= length)
		SetTime(0);
	// Stop on a frame, where a key belongs.
	if (!playing)
		SetTime(std::round(timeline.time * fps) / fps);
}

void AnimationEditor::Release()
{
	if (!Holding())
		return;
	heldPoses.clear();
	heldShapes.clear();
	editChanged = true;
}

void AnimationEditor::Hold(const std::string& target, const Animation::Pose& pose)
{
	if (!CanEdit())
		return;
	playing = false;
	if (record)
	{
		const float time = timeline.time;
		Change([&](ClipEditor& editor)
		{
			editor.KeyPose(target, time, pose);
		});
		return;
	}
	heldPoses[target] = pose;
	editChanged = true;
}

void AnimationEditor::HoldShape(const std::string& target, float weight)
{
	if (!CanEdit())
		return;
	playing = false;
	if (record)
	{
		const float time = timeline.time;
		Change([&](ClipEditor& editor)
		{
			editor.KeyShape(target, time, weight);
		});
		return;
	}
	heldShapes[target] = weight;
	editChanged = true;
}

void AnimationEditor::Key()
{
	if (!CanEdit())
		return;
	playing = false;
	const float time = timeline.time;
	Change([&](ClipEditor& editor)
	{
		for (const std::pair<const std::string, Animation::Pose>& held : heldPoses)
			editor.KeyPose(held.first, time, held.second);
		for (const std::pair<const std::string, float>& held : heldShapes)
			editor.KeyShape(held.first, time, held.second);
		if (Holding())
			return;
		// Without a new pose, the key keeps the one that shows.
		if (const int index = take.Index(bone); index >= 0)
			editor.KeyPose(bone, time, preview.LocalPose(index));
		else if (!shape.empty())
		{
			const std::map<std::string, std::vector<Animation::Key<float>>>& curves = take.clips.front().shapes;
			const std::map<std::string, std::vector<Animation::Key<float>>>::const_iterator curve = curves.find(shape);
			editor.KeyShape(shape, time, curve == curves.end() ? 0.f : Animation::SampleCurve(curve->second, time));
		}
	});
	heldPoses.clear();
	heldShapes.clear();
}

void AnimationEditor::AddEvent()
{
	Inspector::ObjectPicker::Instance().Accept();
	const float time = timeline.time;
	Change([&](ClipEditor& editor)
	{
		timeline.selected = {editor.AddEvent(time, "Event")};
	});
}

void AnimationEditor::DeleteKeys()
{
	if (timeline.selected.empty())
		return;
	Inspector::ObjectPicker::Instance().Accept();
	Change([this](ClipEditor& editor)
	{
		editor.Remove(timeline.selected);
	});
	if (CanEdit())
		timeline.selected.clear();
}

void AnimationEditor::CopyKeys()
{
	if (!HasClip() || timeline.selected.empty())
		return;
	Json edit = Edit();
	copied = ClipEditor(source, edit).Copy(timeline.selected);
}

void AnimationEditor::PasteKeys()
{
	if (copied.is_null())
		return;
	Inspector::ObjectPicker::Instance().Accept();
	const float time = timeline.time;
	Change([&](ClipEditor& editor)
	{
		timeline.selected = editor.Paste(copied, time);
	});
}

void AnimationEditor::SelectAll()
{
	timeline.selected.clear();
	for (const ClipTrack& track : tracks)
		timeline.selected.insert(track.keys.begin(), track.keys.end());
}

void AnimationEditor::ChooseBone(const std::string& newBone)
{
	bone = newBone;
	shape.clear();
	timeline.active = bone;
	timeline.Reveal(bone);
}

void AnimationEditor::ChooseShape(const std::string& newShape)
{
	shape = newShape;
	bone.clear();
	timeline.active = shape;
	timeline.Reveal(shape);
}

void AnimationEditor::Keys()
{
	if (!HasClip())
		return;
	const ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
		CopyKeys();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X))
	{
		CopyKeys();
		DeleteKeys();
	}
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
		PasteKeys();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
		SelectAll();
	if (io.KeyCtrl || io.KeyAlt || io.KeySuper || io.MouseDown[1])
		return;
	// Lists and fields use the arrows themselves, and Space once the user moved there with the keyboard.
	if (!io.NavVisible && ImGui::IsKeyPressed(ImGuiKey_Space, false))
		TogglePlay();
	else if (ImGui::IsKeyPressed(ImGuiKey_K, false))
		Key();
	else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
		DeleteKeys();
	else if (!io.NavActive && ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
		Step(-1);
	else if (!io.NavActive && ImGui::IsKeyPressed(ImGuiKey_RightArrow))
		Step(1);
	else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		Release();
}

#pragma endregion

bool AnimationEditor::HasClip() const
{
	return !open.asset.empty();
}

bool AnimationEditor::CanEdit() const
{
	return HasClip() && (writable || draft.active);
}

bool AnimationEditor::Holding() const
{
	return !heldPoses.empty() || !heldShapes.empty();
}
