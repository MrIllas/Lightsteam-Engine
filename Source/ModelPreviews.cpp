#define NOMINMAX
#include "ModelPreviews.h"
#include "BackgroundJobManager.h"
#include "GameTime.h"
#include "Globals.h"
#include "ModelStage.h"
#include "ModuleResources.h"
#include "PreviewFraming.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "imgui.h"
#include <algorithm>
#include <utility>

namespace
{
	constexpr size_t cacheBytes = 64 * 1024 * 1024;
	constexpr int picturesPerFrame = 2;
	constexpr size_t parallelLoads = 2;
	constexpr double checkInterval = .5;
	constexpr int checksPerFrame = 4;
	constexpr double stageLifetime = 2;
	constexpr size_t maxStages = 4;

	// Loading starts before the tile plays, so the take is ready in time.
	constexpr double loadDelay = .1;

	// Draw larger than the tile. The filtered reduction smooths the edges.
	int Resolution(float displaySize)
	{
		for (int size : {48, 128, 192, 320})
		{
			if (displaySize * 1.9f <= float(size))
				return size;
		}
		return 512;
	}

	std::string Key(const std::string& asset, const std::string& clip, const std::string& mesh)
	{
		return asset + "\n" + mesh + "\n" + clip;
	}
}

struct ModelPreviews::Load
{
	std::string asset;
	PreviewInputs inputs;
	BackgroundJob<ModelData> job;
};

ModelPreviews::ModelPreviews() = default;

ModelPreviews::~ModelPreviews()
{
	Clear();
}

ModelPreviews::Image ModelPreviews::Get(Resource& resource, float displaySize, bool hovered)
{
	if (!ModelRequest::Supports(resource))
		return {};
	return Find(resource, {}, {}, displaySize, hovered);
}

ModelPreviews::Image ModelPreviews::Get(ResourceModel& model, const std::string& clip, float displaySize, bool hovered)
{
	return Find(model, clip, {}, displaySize, hovered);
}

ModelPreviews::Image ModelPreviews::Get(ResourceModel& model, const ResourceMesh& mesh, float displaySize)
{
	return Find(model, {}, mesh.GetUUID(), displaySize, false);
}

ModelPreviews::Image ModelPreviews::Find(Resource& resource, const std::string& clip, const std::string& mesh, float displaySize, bool hovered)
{
	const std::string key = Key(resource.GetUUID(), clip, mesh);
	Entry& entry = entries[key];
	// The Library and picker can request the same image at different sizes.
	const int size = Resolution(displaySize);
	entry.size = entry.frame == frame ? std::max(entry.size, size) : size;
	entry.frame = frame;
	if (entry.asset.empty())
	{
		entry.asset = resource.GetUUID();
		entry.clip = clip;
		entry.mesh = mesh;
		entry.requested = true;
	}
	if (!GameTime::IsStopped())
		return entry.image;

	const double now = ImGui::GetTime();
	if (!entry.requested && now >= entry.nextCheck && checks < checksPerFrame)
	{
		// The old picture stays until the new one is ready.
		++checks;
		entry.nextCheck = now + checkInterval;
		if (entry.inputs.Changed())
		{
			// Material changes only need a redraw. Changed source data needs a new stage.
			entry.requested = true;
			const Stages::iterator stage = stages.find(entry.asset);
			if (stage != stages.end() && stage->second.inputs.Changed())
				stages.erase(stage);
		}
	}
	if (hovered && entry.length > 0)
	{
		const Image playing = Play(key, entry);
		if (playing.handle)
			return playing;
	}
	return entry.image;
}

ModelPreviews::Image ModelPreviews::Play(const std::string& key, Entry& entry)
{
	if (!hover.tile.Is(key))
		StopHover();
	if (!hover.tile.Play(key, frame))
		return {};
	ModelStage* stage = Ready(entry.asset);
	if (!stage || !Graphics::Recording())
		return hover.image;

	const double now = ImGui::GetTime();
	const double elapsed = now - hover.last;
	if (hover.image.handle && elapsed < TileHover::playInterval)
		return hover.image;
	try
	{
		if (hover.image.handle)
			hover.time += float(std::min(elapsed, .25));
		hover.last = now;
		const Image next = Draw(*stage, entry, hover.time);
		Graphics::Destroy(hover.image.handle);
		hover.image = next;
	}
	catch (const std::exception&)
	{
		// The still picture remains.
		hover.tile.Postpone();
	}
	return hover.image;
}

void ModelPreviews::StopHover()
{
	Graphics::Destroy(hover.image.handle);
	hover = {};
}

ModelPreviews::Image ModelPreviews::Draw(ModelStage& stage, const Entry& entry, float seconds)
{
	const ModelStage::Image drawn = stage.Draw(entry.clip, entry.mesh, seconds, entry.size);
	return {{drawn.handle, drawn.width, drawn.height}, drawn.flipY};
}

std::vector<std::string> ModelPreviews::Clips(const Resource& model) const
{
	const std::map<std::string, std::vector<std::string>>::const_iterator found = clips.find(model.GetUUID());
	return found == clips.end() ? std::vector<std::string>() : found->second;
}

bool ModelPreviews::Wanted(const Entry& entry) const
{
	return entry.frame == frame && (entry.requested || (entry.image.handle && entry.size != entry.image.width));
}

ModelStage* ModelPreviews::Ready(const std::string& asset)
{
	const Stages::iterator found = stages.find(asset);
	if (found == stages.end())
		return nullptr;
	if (!found->second.model->Current())
	{
		stages.erase(found);
		return nullptr;
	}
	found->second.lastUse = ImGui::GetTime();
	return found->second.model.get();
}

void ModelPreviews::Record()
{
	for (Graphics::Handle handle : replaced)
		Graphics::Destroy(handle);
	replaced.clear();
	checks = 0;
	if (hover.tile.Left(frame))
		StopHover();
	if (!GameTime::IsStopped())
	{
		// The running game owns the project's meshes and rigs.
		StopHover();
		stages.clear();
		for (Load& load : loads)
			load.job.Cancel();
		std::erase_if(loads, [](const Load& load)
		{
			return load.job.Ready();
		});
	}
	else if (Graphics::Recording())
	{
		FinishLoads();
		DrawRequested();
		StartLoads();
		ReleaseStages();
	}
	TrimThumbnails(entries, cacheBytes, frame);
	++frame;
}

void ModelPreviews::FinishLoads()
{
	// Building the objects uploads their meshes, so take one model per frame.
	const std::vector<Load>::iterator done = std::ranges::find_if(loads, [](const Load& load)
	{
		return load.job.Ready();
	});
	if (done == loads.end())
		return;
	Load load = std::move(*done);
	loads.erase(done);
	try
	{
		ModelData data = load.job.Get();
		if (load.asset.empty() || load.inputs.Changed())
			return;
		for (const ModelJoints::value_type& names : data.joints)
			joints[names.first] = names.second;
		if (clips[load.asset] != data.clips)
		{
			clips[load.asset] = data.clips;
			++clipVersion;
		}
		Stage stage;
		stage.model = std::make_unique<ModelStage>(std::move(data));
		stage.model->AddModelInputs(load.inputs);
		stage.inputs = std::move(load.inputs);
		stage.lastUse = ImGui::GetTime();
		stages[load.asset] = std::move(stage);
	}
	catch (const BackgroundJobCancelled&)
	{
	}
	catch (const std::exception& exception)
	{
		const Resource* resource = ResourceProperties::Instance()->Find<Resource>(load.asset.c_str());
		if (resource)
			LOG(LOG_TYPE::ENGINE, "Cannot preview %s: %s", resource->GetAssetsFile().c_str(), exception.what());
		Fail(load.asset, load.inputs);
	}
}

void ModelPreviews::Fail(const std::string& asset, const PreviewInputs& inputs)
{
	// Show the icon and try again when one of the files changes.
	for (Entries::value_type& item : entries)
	{
		Entry& entry = item.second;
		if (entry.asset != asset || (!entry.requested && !Wanted(entry)))
			continue;
		Replace(entry, {});
		entry.length = 0;
		entry.inputs = inputs;
	}
}

void ModelPreviews::Replace(Entry& entry, const Image& image)
{
	if (entry.image.handle)
		replaced.push_back(entry.image.handle);
	entry.image = image;
	entry.requested = false;
}

void ModelPreviews::DrawRequested()
{
	int remaining = picturesPerFrame;
	for (Entries::value_type& item : entries)
	{
		Entry& entry = item.second;
		if (!remaining)
			return;
		if (!Wanted(entry))
			continue;
		ModelStage* stage = Ready(entry.asset);
		if (!stage)
			continue;
		--remaining;
		PreviewInputs inputs = stages.at(entry.asset).inputs;
		Image image;
		try
		{
			entry.length = entry.mesh.empty() ? stage->Length(entry.clip) : 0;
			image = Draw(*stage, entry, stage->Length(entry.clip) * PreviewFraming::still);
		}
		catch (const std::exception&)
		{
			// An empty model or prefab keeps its icon.
			entry.length = 0;
		}
		stage->AddSurfaceInputs(inputs);
		Replace(entry, image);
		entry.inputs = std::move(inputs);
	}
}

void ModelPreviews::StartLoads()
{
	if (hover.tile.Rested(loadDelay))
		StartLoad(entries.at(hover.tile.Key()).asset);
	for (const Entries::value_type& item : entries)
	{
		if (Wanted(item.second) && !StartLoad(item.second.asset))
			return;
	}
}

bool ModelPreviews::StartLoad(const std::string& asset)
{
	if (loads.size() >= parallelLoads)
		return false;
	if (Ready(asset) || std::ranges::contains(loads, asset, &Load::asset))
		return true;
	Resource* resource = ResourceProperties::Instance()->Find<Resource>(asset.c_str());
	if (!resource)
		return true;
	ModelRequest request;
	try
	{
		request.Prepare(*resource);
		if (!request.candidates.empty())
			request.joints = joints;
		PreviewInputs inputs = request.inputs;
		BackgroundJob<ModelData> job =
			BackgroundJobManager::Instance().Start("Loading Library preview", [request = std::move(request)](std::stop_token)
		{
			return ModelData::Read(request);
		});
		loads.push_back({asset, std::move(inputs), std::move(job)});
	}
	catch (const std::exception&)
	{
		Fail(asset, request.inputs);
	}
	return true;
}

void ModelPreviews::ReleaseStages()
{
	const double now = ImGui::GetTime();
	std::erase_if(stages, [&](const Stages::value_type& item)
	{
		return now - item.second.lastUse > stageLifetime;
	});
	while (stages.size() > maxStages)
	{
		const Stages::iterator oldest = std::ranges::min_element(stages, {}, [](const Stages::value_type& item)
		{
			return item.second.lastUse;
		});
		if (oldest->second.lastUse == now)
			return;
		stages.erase(oldest);
	}
}

void ModelPreviews::Remove(const std::string& id)
{
	const std::string& hovered = hover.tile.Key();
	if (!hovered.empty() && entries.at(hovered).asset == id)
		StopHover();
	stages.erase(id);
	clips.erase(id);
	for (Load& load : loads)
	{
		// Erasing a running job would wait for it. Ignore its result instead.
		if (load.asset != id)
			continue;
		load.job.Cancel();
		load.asset.clear();
	}
	std::erase_if(entries, [&](const Entries::value_type& item)
	{
		if (item.second.asset != id)
			return false;
		Graphics::Destroy(item.second.image.handle);
		return true;
	});
}

void ModelPreviews::Clear()
{
	StopHover();
	loads.clear();
	stages.clear();
	for (const Entries::value_type& item : entries)
		Graphics::Destroy(item.second.image.handle);
	for (Graphics::Handle handle : replaced)
		Graphics::Destroy(handle);
	entries.clear();
	replaced.clear();
	clips.clear();
	joints.clear();
}

uint64_t ModelPreviews::ClipVersion() const
{
	return clipVersion;
}
