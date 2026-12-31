#define NOMINMAX
#include "ModelStage.h"
#include "AnimationEdit.h"
#include "AnimationPose.h"
#include "BackgroundJobManager.h"
#include "ComponentAnimator.h"
#include "ComponentMeshRenderer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Material.h"
#include "ModuleResources.h"
#include "Prefabs.h"
#include "ProjectCatalog.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

using Json = nlohmann::ordered_json;

namespace
{
	ModelRequest::File FileOf(const Resource& resource, const std::string& path)
	{
		ModelRequest::File file{resource.GetUUID(), path, std::filesystem::absolute(Projects::FromUtf8(path))};
		if (const ResourceModel* model = dynamic_cast<const ResourceModel*>(&resource)) file.clipEdits = model->ClipEdits();
		return file;
	}

	Json Parse(const ModelRequest::File& file)
	{
		BackgroundJobManager::ThrowIfCancelled();
		Json data = Json::parse(GameFiles::Read(file.disk));
		BackgroundJobManager::ThrowIfCancelled();
		return data;
	}

	// Calls the visitor with the settings of every component of one type.
	template<class Visitor>
	void ForEachComponent(Json& rows, CO_TYPE type, Visitor visit)
	{
		for (Json& row : rows)
		{
			for (Json& component : row.at("Components"))
			{
				if (component.at("Type") == type) visit(component);
			}
		}
	}

	bool HasMesh(Json& rows)
	{
		bool found = false;
		ForEachComponent(rows, MESH_RENDERER, [&](Json&) { found = true; });
		return found;
	}

	// The stage supplies the rig. An animator that names its model would read the file again.
	void DetachAnimators(Json& rows)
	{
		ForEachComponent(rows, ANIMATOR, [](Json& component) { component.at("Animator")["model"] = ""; });
	}

	// Shows a take on the nearest model with the same joints. A model that needs retargeting is second best.
	void FindMatch(const ModelRequest& request, const Animation::Rig& motion, ModelData& data)
	{
		const Animation::BoneNames bones(motion);
		for (const ModelRequest::File& file : request.candidates)
		{
			const ModelJoints::const_iterator known = request.joints.find(file.path);
			if (known != request.joints.end() && bones.Compare(known->second) == Animation::JointMatch::None) continue;
			try
			{
				Json model = Parse(file);
				std::vector<std::string>& joints = data.joints[file.path];
				if (!model.contains("Animation")) continue;
				Animation::Rig target = Animation::Rig::Read(model.at("Animation"));
				joints = Animation::JointNames(target);
				const Animation::JointMatch match = bones.Compare(joints);
				if (match == Animation::JointMatch::None) continue;
				if (match == Animation::JointMatch::Retargetable && !data.match.empty()) continue;
				target.clips.clear();
				Animation::Retarget(motion, target, Json::object());
				if (!target.Find(data.clip)) continue;
				data.match = file.id;
				data.rows = std::move(model.at("Model"));
				data.rig = std::make_shared<Animation::Rig>(std::move(target));
				if (match == Animation::JointMatch::Exact) return;
			}
			catch (const BackgroundJobCancelled&)
			{
				throw;
			}
			catch (const std::exception&)
			{
				// An unreadable model cannot show the take. The next one still can.
				data.joints[file.path].clear();
			}
		}
	}

	// Gives a model the rig that the background job read, so its animators do not read it again.
	class LentRigs
	{
	public:
		explicit LentRigs(const std::map<std::string, ModelData::Rig>& rigs)
		{
			for (const std::pair<const std::string, ModelData::Rig>& rig : rigs)
			{
				ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(rig.first.c_str());
				if (!model || model->HasRig()) continue;
				model->SetRig(rig.second);
				models.push_back(model);
			}
		}

		~LentRigs()
		{
			for (ResourceModel* model : models) model->ReleaseRig();
		}

	private:
		std::vector<ResourceModel*> models;
	};
}

bool ModelRequest::Supports(const Resource& resource)
{
	switch (resource.GetType())
	{
		case RESOURCE_TYPE::MODEL:
		case RESOURCE_TYPE::PREFAB:
			return true;
		case RESOURCE_TYPE::ANIMATION_DATA:
		{
			const std::string extension = Ember::Extension(resource.GetAssetsFile());
			return extension == ".lsanim" || extension == ".skeleton";
		}
	}
	return false;
}

void ModelRequest::Prepare(Resource& resource)
{
	inputs.AddAsset(resource.GetUUID());
	if (resource.GetType() == RESOURCE_TYPE::PREFAB)
	{
		kind = Kind::Prefab;
		rows = Prefabs::Resolve(resource.GetUUID(), [&](const std::string& id)
		{
			inputs.AddAsset(id);
			const Resource* prefab = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			if (prefab) inputs.AddFile(prefab->GetAssetsFile());
			return Prefabs::Read(id);
		});
		std::set<ResourceModel*> models;
		ForEachComponent(rows, ANIMATOR, [&](Json& component)
		{
			const Json& settings = component.at("Animator");
			std::vector<std::string> ids{settings.value("model", "")};
			if (settings.contains("sources"))
			{
				for (const Json& profile : settings.at("sources")) ids.push_back(profile.value("model", ""));
			}
			for (const std::string& id : ids)
			{
				inputs.AddAsset(id);
				ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(id.c_str());
				if (model) models.insert(model);
			}
		});
		for (ResourceModel* model : models)
		{
			inputs.AddFile(model->GetProjectFile());
			if (!model->HasRig()) rigs.push_back(FileOf(*model, model->GetProjectFile()));
		}
		return;
	}

	if (const ResourceModel* model = dynamic_cast<ResourceModel*>(&resource))
	{
		source = FileOf(resource, resource.GetProjectFile());
		if (model->meshes.empty()) FindCandidates(resource);
	}
	else
	{
		source = FileOf(resource, resource.GetAssetsFile());
		kind = Ember::Extension(resource.GetAssetsFile()) == ".skeleton" ? Kind::Skeleton : Kind::Take;
		if (kind == Kind::Take) FindCandidates(resource);
	}
	inputs.AddFile(source.path);
}

void ModelRequest::FindCandidates(const Resource& resource)
{
	std::vector<Animation::Performer> performers;
	std::vector<const ResourceModel*> models;
	for (const ResourceModel* model : ResourceProperties::Instance()->GetResourcePool<ResourceModel>(RESOURCE_TYPE::MODEL))
	{
		if (model->meshes.empty() || model->GetProjectFile().empty()) continue;
		performers.push_back({model->GetAssetsFile()});
		models.push_back(model);
	}
	for (size_t i : Animation::Rank(resource.GetAssetsFile(), performers))
	{
		candidates.push_back(FileOf(*models[i], models[i]->GetProjectFile()));
	}
}

ModelData ModelData::Read(const ModelRequest& request)
{
	ModelData data;
	if (request.kind == ModelRequest::Kind::Prefab)
	{
		data.rows = request.rows;
		for (const ModelRequest::File& file : request.rigs)
		{
			const Json model = Parse(file);
			Rig& rig = data.rigs[file.id];
			if (!model.contains("Animation")) continue;
			Animation::Rig source = Animation::Rig::Read(model.at("Animation"));
			Animation::ApplyEdits(source, file.clipEdits);
			rig = std::make_shared<Animation::Rig>(std::move(source));
		}
		return data;
	}

	Json file = Parse(request.source);
	const char* section = "Animation";
	if (request.kind == ModelRequest::Kind::Take) section = "take";
	if (request.kind == ModelRequest::Kind::Skeleton) section = "skeleton";
	if (request.kind == ModelRequest::Kind::Model) data.rows = std::move(file.at("Model"));
	if (!file.contains(section))
	{
		if (request.kind == ModelRequest::Kind::Model) return data;
		throw std::runtime_error("No animation data in this file.");
	}

	Animation::Rig rig;
	if (request.kind == ModelRequest::Kind::Take) rig = Animation::ReadTake(file);
	else rig = Animation::Rig::Read(file.at(section));
	Animation::ApplyEdits(rig, request.source.clipEdits);
	for (const Animation::Clip& clip : rig.clips) data.clips.push_back(clip.name);
	if (!data.clips.empty()) data.clip = data.clips.front();
	ForEachComponent(data.rows, ANIMATOR, [&](Json& component)
	{
		const std::string start = component.at("Animator").value("clip", "");
		if (rig.Find(start)) data.clip = start;
	});
	if (request.kind == ModelRequest::Kind::Model) data.joints[request.source.path] = Animation::JointNames(rig);
	if (!HasMesh(data.rows))
	{
		data.rows = {};
		if (!rig.clips.empty()) FindMatch(request, rig, data);
		data.unmatched = !rig.clips.empty() && data.match.empty();
	}
	if (!data.rig) data.rig = std::make_shared<Animation::Rig>(std::move(rig));
	if (!data.rows.empty()) DetachAnimators(data.rows);
	return data;
}

ModelStage::ModelStage(ModelData data) : match(std::move(data.match)), unmatched(data.unmatched)
{
	if (data.rows.empty())
	{
		if (!data.rig || data.rig->bones.empty()) throw std::runtime_error("No mesh or skeleton in this file.");
		bones.model.rig = *data.rig;
		boneClip = data.clip;
		return;
	}
	const LentRigs lent(data.rigs);
	preview = std::make_unique<AssetPreview>(std::move(data.rows));
	FindActors(preview->Root());
	for (Actor& actor : actors)
	{
		actor.animator->Resolve();
		if (data.rig)
		{
			actor.animator->rig = data.rig;
			actor.entry = data.clip;
		}
		else actor.entry = actor.animator->current;
	}
}

ModelStage::~ModelStage() = default;

void ModelStage::FindActors(GameObject* node)
{
	ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR);
	if (animator && animator->active) actors.push_back({animator});
	for (GameObject* child : node->children) FindActors(child);
}

bool ModelStage::Current() const
{
	return !preview || preview->Revision() == Resource::Changes();
}

const Animation::Clip* ModelStage::Take(const Actor& actor, const std::string& clip)
{
	if (!actor.animator->rig) return nullptr;
	return actor.animator->rig->Find(clip.empty() ? actor.entry : clip);
}

const Animation::Clip* ModelStage::BoneTake(const std::string& clip) const
{
	return bones.model.rig.Find(clip.empty() ? boneClip : clip);
}

float ModelStage::Length(const std::string& clip) const
{
	if (!preview)
	{
		const Animation::Clip* take = BoneTake(clip);
		return take ? take->length : 0;
	}
	float length = 0;
	for (const Actor& actor : actors)
	{
		if (const Animation::Clip* take = Take(actor, clip)) length = std::max(length, take->length);
	}
	return length;
}

void ModelStage::PoseBones(const Animation::Clip* take, float seconds)
{
	const Animation::Rig& rig = bones.model.rig;
	std::vector<Animation::Pose> pose;
	rig.Sample(take ? *take : Animation::Clip{}, take ? Animation::Wrap(seconds, take->length) : 0, pose);
	rig.Matrices(pose, world);
	boneAnchor.Apply(world);
}

void ModelStage::Pose(const std::string& clip, float seconds)
{
	if (!preview)
	{
		PoseBones(BoneTake(clip), seconds);
		return;
	}
	for (Actor& actor : actors)
	{
		ComponentAnimator& animator = *actor.animator;
		if (!animator.rig) continue;
		const Animation::Clip* take = Take(actor, clip);
		if (take && animator.current != take->name) animator.Play(take->name, 0, true);
		animator.Seek(take ? Animation::Wrap(seconds, take->length) : 0);
		actor.anchor.Apply(animator.matrices);
		++animator.generation;
		animator.ApplyAttachments();
	}
	preview->Refresh();
}

void ModelStage::Frame(const std::string& clip)
{
	if (framing.span > 0 && framedClip == clip) return;

	// Like the Vault, freeze the view and the starting spot at the first frame of the take.
	framing = {};
	boneAnchor.Clear();
	for (Actor& actor : actors) actor.anchor.Clear();
	Pose(clip, 0);
	if (preview)
	{
		framing = preview->Measure();
		for (Actor& actor : actors)
		{
			const Animation::Clip* take = Take(actor, clip);
			if (take) actor.anchor.Set(*actor.animator->rig, *take, actor.animator->matrices, framing.span);
		}
	}
	else
	{
		AABB bounds;
		bounds.SetNegativeInfinity();
		for (const float4x4& matrix : world) bounds.Enclose(matrix.TranslatePart());
		if (!bounds.IsFinite()) throw std::runtime_error("No visible bones.");
		framing = PreviewFraming::Of(bounds);
		const Animation::Clip* take = BoneTake(clip);
		if (take) boneAnchor.Set(bones.model.rig, *take, world, framing.span);
	}
	framedClip = clip;
}

ModelStage::Image ModelStage::Draw(const std::string& clip, const std::string& mesh, float seconds, int size)
{
	GameTime::PreviewTime time(seconds);
	Frame(clip);
	Pose(clip, seconds);
	if (!preview)
	{
		const Ember::Picture picture = AssetVault::RenderModel(bones, {}, size, PreviewFraming::yaw, PreviewFraming::pitch,
			framing.center, framing.span, world);
		return {Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data()), picture.width, picture.height, false};
	}

	const PreviewFraming view = mesh.empty() ? framing : preview->Measure(mesh);
	const Graphics::Handle target = Graphics::CreateTarget(size, size);
	try
	{
		preview->RenderTile(target, size, view, mesh);
	}
	catch (...)
	{
		Graphics::Destroy(target);
		throw;
	}
	return {target, size, size, true};
}

void ModelStage::AddInputs(PreviewInputs& inputs) const
{
	// A bare skeleton can still find a model that is imported later.
	if (unmatched) inputs.AddModels();
	if (!match.empty())
	{
		inputs.AddAsset(match);
		const ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(match.c_str());
		if (model) inputs.AddFile(model->GetProjectFile());
	}
	if (!preview) return;
	const std::function<void(GameObject*)> visit = [&](GameObject* node)
	{
		ComponentMeshRenderer* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (renderer)
		{
			inputs.AddAsset(renderer->MaterialId());
			const std::shared_ptr<Material> material = renderer->GetSharedMaterial();
			if (material) inputs.AddMaterial(*material);
			for (const std::pair<const std::string, ShaderValue>& property : renderer->properties.values)
			{
				if (const TextureReference* texture = std::get_if<TextureReference>(&property.second)) inputs.AddAsset(texture->id);
			}
			if (const ResourceMesh* mesh = renderer->Resource())
			{
				// An import writes the model file together with its meshes.
				inputs.AddAsset(mesh->GetUUID());
				const ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(mesh->modelUuid.c_str());
				if (model) inputs.AddFile(model->GetProjectFile());
			}
		}
		for (GameObject* child : node->children) visit(child);
	};
	visit(preview->Root());
}
