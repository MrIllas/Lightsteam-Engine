#define NOMINMAX
#include "ClipSource.h"
#include "AnimationEdit.h"
#include "ComponentAnimator.h"
#include "GameConfig.h"
#include "LibraryFiles.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "MotionPreview.h"
#include "ProjectCatalog.h"
#include "ProjectHistory.h"
#include "ResourceAnimation.h"
#include "ResourceModel.h"
#include "SceneFormat.h"

#include <stdexcept>
#include <system_error>

using Json = Animation::Json;

namespace
{
	std::filesystem::file_time_type WrittenAt(const std::string& file)
	{
		std::error_code error;
		return std::filesystem::last_write_time(file, error);
	}

	std::string FolderOf(const std::string& path)
	{
		return path.substr(0, path.find_last_of('/'));
	}

	template<class T> T& Need(const std::string& id)
	{
		T* resource = ResourceProperties::Instance()->Find<T>(id.c_str());
		if (!resource)
			throw std::runtime_error("The file of this clip is missing.");
		return *resource;
	}
}

std::string ClipSource::Path() const
{
	const Resource* resource = ResourceProperties::Instance()->Find<Resource>(asset.c_str());
	return resource ? resource->GetAssetsFile() : std::string();
}

bool ClipSource::Writable() const
{
	const std::string path = Path();
	return !path.empty() && FileSystemProperties::Instance()->CanUserWrite(path);
}

Json ClipSource::ReadEdit() const
{
	if (!file)
		return Need<ResourceModel>(asset).ClipEdits().value(name, Json());
	return Json::parse(GameFiles::Read(Path())).value("edit", Json());
}

void ClipSource::WriteEdit(const Json& edit) const
{
	if (!Writable())
		throw std::runtime_error("The clip is read-only.");
	if (file)
	{
		ResourceAnimation& resource = Need<ResourceAnimation>(asset);
		Json data = Json::parse(GameFiles::Read(resource.GetAssetsFile()));
		if (edit.is_null())
			data.erase("edit");
		else
			data["edit"] = edit;
		// Never store a clip that the game could not load again.
		Animation::ReadTake(data);
		GameFiles::Replace(resource.GetAssetsFile(), data.dump());
	}
	else
	{
		ResourceModel& model = Need<ResourceModel>(asset);
		const std::filesystem::path path = Projects::FromUtf8(model.GetAssetsFile() + ".meta");
		Json metadata = Json::parse(GameFiles::Read(path));
		if (metadata.at("UUID") != asset)
			throw std::runtime_error("The model was replaced. Reopen it before saving.");
		Json edits = metadata.value("Clip Edits", Json::object());
		if (edit.is_null())
			edits.erase(name);
		else
			edits[name] = edit;
		if (edits.empty())
			metadata.erase("Clip Edits");
		else
			metadata["Clip Edits"] = edits;
		GameFiles::Replace(path, metadata.dump(4));
		model.SetClipEdits(std::move(edits));
	}
	ClipAssets::Saved(asset);
}

void ClipAssets::Saved(const std::string& asset)
{
	ResourceAnimation* clip = ResourceProperties::Instance()->Find<ResourceAnimation>(asset.c_str());
	if (clip)
		clip->ReleaseTake();
	if (GameObject* root = SceneProperties::Instance()->root)
		ComponentAnimator::Refresh(root, asset);
	Resource::NotifyChanged();
	if (ProjectHistory::current)
		ProjectHistory::current->Imported();
}

uint64_t ClipSource::Stamp() const
{
	if (file)
		return uint64_t(WrittenAt(Path()).time_since_epoch().count());
	const ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(asset.c_str());
	return model ? model->ClipRevision() : 0;
}

std::shared_ptr<const AnimatedModel> AnimatedModel::Read(ResourceModel& model)
{
	std::shared_ptr<AnimatedModel> result = std::make_shared<AnimatedModel>();
	result->id = model.GetUUID();
	result->file = model.GetProjectFile();
	result->written = WrittenAt(result->file);
	Json data = Json::parse(GameFiles::Load(result->file));
	if (!data.contains("Animation"))
		throw std::runtime_error(model.GetName() + " has no skeleton.");
	result->rows = std::move(data.at("Model"));
	result->rig = Animation::Rig::Read(data.at("Animation"));
	return result;
}

bool AnimatedModel::Current(const ResourceModel& model) const
{
	return file == model.GetProjectFile() && written == WrittenAt(file);
}

Animation::Rig ClipAssets::ReadFile(const ClipSource& clip)
{
	return Animation::ReadTake(Json::parse(GameFiles::Read(clip.Path())), false);
}

std::vector<ClipSource> ClipAssets::InFolder(const std::string& folder, const AnimatedModel* model)
{
	std::vector<ClipSource> clips;
	const std::vector<std::string> joints = model ? Animation::JointNames(model->rig) : std::vector<std::string>();
	for (ResourceAnimation* asset : ResourceProperties::Instance()->GetResourcePool<ResourceAnimation>(RESOURCE_TYPE::ANIMATION_DATA))
	{
		if (!asset->IsClip() || FolderOf(asset->GetAssetsFile()) != folder)
			continue;
		const std::shared_ptr<const Animation::Rig> take = asset->Take();
		if (!take)
			continue;
		if (model && Animation::BoneNames(*take).Compare(joints) == Animation::JointMatch::None)
			continue;
		clips.push_back({asset->GetUUID(), take->clips.front().name, true});
	}
	return clips;
}

std::string ClipAssets::Create(ModuleResources& resources, const std::string& folder, const std::string& name, const Animation::Rig& take)
{
	FileSystemProperties* files = FileSystemProperties::Instance();
	const std::string path = folder + "/" + name + ".lsanim";
	if (!LibraryFiles::ValidName(name))
		throw std::runtime_error("Choose a name that a file can have.");
	if (!files->CanUserWrite(path))
		throw std::runtime_error("Choose a writable project folder.");
	const Json data = Animation::WriteTake(take.bones, take.clips.front());
	Animation::ReadTake(data);
	const std::string id = SceneFormat::CreateAsset({}, path, ".lsanim", RESOURCE_TYPE::ANIMATION_DATA, data);
	resources.RefreshPackage(files->RootOf(path));
	if (ProjectHistory::current)
		ProjectHistory::current->Imported();
	return id;
}

std::string ClipSource::Key() const
{
	return asset + "/" + name;
}
