#include "InspectorAnimator.h"
#include "AnimationWidgets.h"
#include "ComponentAnimator.h"
#include "GameObject.h"
#include "GameTime.h"
#include "InspectorReference.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ResourceAnimation.h"

#include <exception>

using Animation::Json;

namespace
{
	// The clip file that a character plays, or null for a clip of its model.
	ResourceAnimation* FindLink(const ComponentAnimator& animator, const std::string& clip)
	{
		if (!animator.settings.contains("clips")) return nullptr;
		for (const Json& link : animator.settings.at("clips"))
		{
			const std::string id = link;
			ResourceAnimation* asset = ResourceProperties::Instance()->Find<ResourceAnimation>(id.c_str());
			const std::shared_ptr<const Animation::Rig> take = asset ? asset->Take() : nullptr;
			if (take && take->clips.front().name == clip) return asset;
		}
		return nullptr;
	}

	void EditClip(ComponentAnimator& animator)
	{
		const ResourceAnimation* link = FindLink(animator, animator.current);
		const std::string asset = link ? link->GetUUID() : animator.settings.value("model", "");
		EditorProperties* editor = EditorProperties::Instance();
		if (editor->openClip) editor->openClip(asset, animator.current, animator.owner);
	}

	void ExposeBone(ComponentAnimator& animator, const std::string& bone)
	{
		const std::string label = "Socket " + bone;
		if (animator.settings.contains("attachments") && animator.settings.at("attachments").contains(label)) return;
		animator.owner->AddChildren(new GameObject(label));
		animator.settings["attachments"][label] = bone;
		animator.ApplyAttachments();
	}
}

std::string Inspector::ClipButton(const char* label)
{
	FieldOptions options;
	options.title = "Animation clips";
	options.filter = [](Resource& resource)
	{
		const ResourceAnimation* asset = dynamic_cast<const ResourceAnimation*>(&resource);
		return asset && asset->IsClip();
	};
	return AssetButton(label, RESOURCE_TYPE::ANIMATION_DATA, options);
}

void Inspector::AnimatorSection::Draw(ComponentAnimator& animator)
{
	if (character != animator.owner->uuid)
	{
		character = animator.owner->uuid;
		bone.clear();
		error.clear();
	}
	ImGui::BeginDisabled(!GameTime::IsStopped());
	Clips(animator);
	if (animator.rig) Bones(animator);
	ImGui::EndDisabled();
	if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
}

void Inspector::AnimatorSection::Clips(ComponentAnimator& animator)
{
	ImGui::BeginDisabled(!animator.rig || !animator.rig->Find(animator.current));
	if (ImGui::Button("Edit clip")) EditClip(animator);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Open this clip in the Animation window");
	ImGui::SameLine();
	const std::string added = ClipButton("Add clip");
	ImGui::SetItemTooltip("Play an .lsanim file on this character");
	if (!added.empty())
	{
		try
		{
			animator.LinkClip(added);
			error.clear();
		}
		catch (const std::exception& e)
		{
			error = e.what();
		}
	}
	if (!animator.settings.contains("clips")) return;
	ImGui::SeparatorText("Added clips");
	std::string removed;
	for (const Json& link : animator.settings.at("clips"))
	{
		const std::string id = link;
		const Resource* asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		ImGui::PushID(id.c_str());
		if (ImGui::SmallButton("Remove")) removed = id;
		ImGui::SameLine();
		if (asset) ImGui::TextUnformatted(asset->GetAssetsFile().c_str());
		else ImGui::TextDisabled("Missing clip");
		ImGui::PopID();
	}
	if (!removed.empty()) animator.UnlinkClip(removed);
}

void Inspector::AnimatorSection::Bones(ComponentAnimator& animator)
{
	ImGui::SeparatorText("Bones");
	AnimationWidgets::Choose("Bone", bone, AnimationWidgets::Bones(*animator.rig));
	ImGui::BeginDisabled(animator.rig->Index(bone) < 0);
	if (ImGui::Button("Expose bone")) ExposeBone(animator, bone);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Add a child object that follows this bone, for weapons and other attachments");
}
