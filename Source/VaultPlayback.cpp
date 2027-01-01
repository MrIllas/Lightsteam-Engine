#define NOMINMAX
#include "VaultPlayback.h"
#include "Tools/NlohmannUtilities.h"
#include "VaultModelGPU.h"
#include "VaultViewport.h"
#include "AnimationPose.h"
#include "GameConfig.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>

using namespace Ember;

namespace AssetVault
{
	namespace
	{
		// The separator cannot occur in a Windows file name. Clip names are opaque.
		constexpr std::string_view separator = "|clip|";

		std::string Signature(const Animation::Rig& rig)
		{
			uint64_t hash = 14695981039346656037ull;
			for (const Animation::Bone& bone : rig.bones)
			{
				for (unsigned char ch : bone.name)
					hash = (hash ^ ch) * 1099511628211ull;
				hash = (hash ^ uint32_t(bone.parent)) * 1099511628211ull;
			}
			return std::to_string(hash);
		}

		Json Preferences(const fs::path& root)
		{
			try
			{
				std::filesystem::path path = CacheFile(root, "PreviewSettings.json");
				if (fs::exists(path) && fs::file_size(path) < 8 * 1024 * 1024)
				{
					std::ifstream stream(path, std::ios::binary);
					nlohmann::json data = Json::parse(stream, nullptr, false);
					if (data.is_object())
						return data;
				}
			}
			catch (const std::exception&)
			{
			}
			return Json::object();
		}

		std::string Preference(const Json& data, const std::string& group, const std::string& name)
		{
			if (!data.contains(group))
				return {};
			const nlohmann::json& values = data.at(group);
			if (!values.contains(name) || !values.at(name).is_string())
				return {};
			return values.at(name);
		}

		std::string Stamp(const fs::path& root, const std::string& relative)
		{
			try
			{
				return Version(CheckedPath(root, relative));
			}
			catch (const std::exception&)
			{
				return {};
			}
		}
	}

	std::string SourcePath(const std::string& key)
	{
		return key.substr(0, key.find(separator));
	}

	std::string ClipName(const std::string& key)
	{
		const size_t at = key.find(separator);
		return at == key.npos ? "" : key.substr(at + separator.size());
	}

	bool PreviewModel(const std::string& path)
	{
		const std::string ext = Extension(path);
		return ModelFile(path) || ext == ".lsanim" || ext == ".skeleton";
	}

	bool CanImport(const Asset& asset)
	{
		return asset.supported || Extension(asset.path) == ".obj";
	}

	std::vector<Candidate> PreviewCandidates(const Index& index, const std::string& path)
	{
		// Prefer a character close to the take, and never walk unrelated packs on disk.
		size_t slash = path.find('/');
		if (slash != path.npos)
		{
			const size_t next = path.find('/', slash + 1);
			if (next != path.npos)
				slash = next;
		}
		const std::string folder = path.substr(0, slash + 1);
		std::vector<Animation::Performer> models;
		for (std::map<std::string, Asset>::const_iterator it = index.files.lower_bound(folder);
			it != index.files.end() && it->first.starts_with(folder); ++it)
		{
			const Asset& candidate = it->second;
			if (!candidate.skinned || candidate.category != "Models" || candidate.path == path)
				continue;
			models.push_back({candidate.path, candidate.clips.empty()});
		}
		constexpr size_t limit = 128;
		std::vector<Candidate> result;
		for (size_t i : Animation::Rank(path, models))
		{
			if (result.size() == limit)
				break;
			const Asset& candidate = index.files.at(models[i].path);
			result.push_back({candidate.path, candidate.joints});
		}
		return result;
	}

	Picture Playback::Poster(const fs::path& directory, const std::string& key, const std::string& version)
	{
		const std::string prefix = key.contains(separator) ? "clip-pose2:" : "posed:";
		const fs::path image = Thumbnail(directory, prefix + key, version);
		fs::path info = image;
		info.replace_extension(".json");
		std::string settings;
		try
		{
			const fs::path config = CacheFile(directory, "PreviewSettings.json");
			if (fs::exists(config))
				settings = Version(config);
			if (fs::is_regular_file(image) && fs::is_regular_file(info) && fs::file_size(info) < 1024 * 1024)
			{
				const Json cache = Json::parse(GameFiles::Read(info));
				const Json& inputs = cache.at("inputs");
				bool valid = cache.at("settings") == settings && inputs.is_object() && inputs.contains(SourcePath(key));
				for (Json::const_iterator input = inputs.cbegin(); input != inputs.cend(); ++input)
				{
					BackgroundJobManager::ThrowIfCancelled();
					if (!valid || input->get<std::string>() != Stamp(directory, input.key()))
					{
						valid = false;
						break;
					}
				}
				if (valid)
					return LoadPicture(image, 192);
			}
		}
		catch (const BackgroundJobCancelled&)
		{
			throw;
		}
		catch (const std::exception&)
		{
		}
		Playback player(directory, key);
		if (const Animation::Clip* take = player.Current())
			player.time = take->length * PreviewFraming::still;
		BackgroundJobManager::ThrowIfCancelled();
		const Picture picture = player.Render(160);
		BackgroundJobManager::ThrowIfCancelled();
		try
		{
			if (!player.target->missingTextures)
			{
				GameFiles::Replace(image, picture.Png());
				Json cache = {{"settings", settings}, {"inputs", player.versions}};
				GameFiles::Replace(info, cache.dump());
			}
			if (key == player.file && player.Triangles() && player.source == player.target)
			{
				fs::path count = Thumbnail(directory, key, version);
				GameFiles::Replace(count.replace_extension(".txt"), std::to_string(player.Triangles()));
			}
		}
		catch (const std::exception&)
		{
		}
		return picture;
	}

	std::string Playback::Compatibility(const Paths& joints) const
	{
		if (joints.empty())
			return "Unchecked";
		const Animation::JointMatch match = bones.Compare(joints);
		if (match == Animation::JointMatch::Exact)
			return "Compatible";
		if (match == Animation::JointMatch::Retargetable)
			return "Retargetable";
		return "Incompatible";
	}

	Playback::Playback(const fs::path& directory, const std::string& key, const std::vector<Candidate>& candidates)
		: root(directory), file(SourcePath(key)), meshFile(file)
	{
		source = target = Open(file);
		const Animation::Rig& rig = source->model.rig;
		signature = Signature(rig);
		ChooseClip(ClipName(key));
		visible.assign(source->model.parts.size(), 1);
		Watch();
		if (rig.clips.empty())
			return;
		bones = Animation::BoneNames(rig);
		const std::string saved = Preference(Preferences(root), "meshes", signature);
		if (saved == "skeleton" && ChooseMesh({}, false))
			return;
		if (!saved.empty() && ChooseMesh(saved, false))
			return;
		if (!source->model.parts.empty())
			return;
		for (const AssetVault::Candidate& candidate : candidates)
			matches[candidate.path] = Compatibility(candidate.joints);
		int attempts = 0;
		for (const char* const preference : {"Compatible", "Unchecked"})
		{
			for (const AssetVault::Candidate& candidate : candidates)
			{
				if (matches.at(candidate.path) != preference || candidate.path == saved)
					continue;
				if (++attempts > 4)
					break;
				if (ChooseMesh(candidate.path, false))
					return;
			}
		}
		warning.clear();
	}

	std::shared_ptr<VaultModel> Playback::Open(const std::string& path)
	{
		std::shared_ptr<AssetVault::VaultModel> model = std::make_shared<VaultModel>(LoadModel(root, path));
		BackgroundJobManager::ThrowIfCancelled();
		if (!model->error.empty())
			throw std::runtime_error(model->error);
		if (model->model.parts.empty() && model->model.rig.bones.empty())
			throw std::runtime_error("No mesh or skeleton in this file.");
		if (model->model.parts.empty())
			return model;
		nlohmann::json data = Preferences(root);
		if (data.contains(path) && data.at(path).is_object())
		{
			for (const NlohmannUtilities::Item<nlohmann::json>& keyEntry : data.at(path).items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::json& value = keyEntry.value();
				BackgroundJobManager::ThrowIfCancelled();
				if (!value.is_string())
					continue;
				size_t split = key.find('/');
				if (split == key.npos)
					continue;
				for (const Animation::Part& part : model->model.parts)
				{
					if (std::to_string(part.sourceMaterial) != key.substr(0, split))
						continue;
					if (!AssignTexture(*model, part.sourceMaterial, key.substr(split + 1), root, value.get<std::string>()))
						warning = "Saved texture is unavailable. Showing the original material.";
					break;
				}
			}
		}
		return model;
	}

	void Playback::Save(const std::string& group, const std::string& key, const std::string& value)
	{
		try
		{
			nlohmann::json data = Preferences(root);
			nlohmann::json& record = data[group];
			if (!record.is_object())
				record = Json::object();
			if (value.empty())
				record.erase(key);
			else
				record[key] = value;
			GameFiles::Replace(CacheFile(root, "PreviewSettings.json"), data.dump());
		}
		catch (const std::exception& e)
		{
			warning = e.what();
		}
	}

	void Playback::Watch()
	{
		versions.clear();
		for (const std::string& path : {file, meshFile})
		{
			if (path.empty())
				continue;
			versions[path] = Stamp(root, path);
			if (Extension(path) == ".obj")
			{
				std::string mtl = Utf8(Native(path).replace_extension(".mtl"));
				versions[mtl] = Stamp(root, mtl);
			}
		}
		for (const std::shared_ptr<AssetVault::VaultModel>& model : {source, target})
		{
			for (const std::string& path : model->inputs)
				versions[path] = Stamp(root, path);
			for (const std::pair<const int, std::map<std::string, AssetVault::ModelMap>>& slotEntry : model->textures)
			{
				const std::map<std::string, AssetVault::ModelMap>& maps = slotEntry.second;
				BackgroundJobManager::ThrowIfCancelled();
				for (const std::pair<const std::string, AssetVault::ModelMap>& nameEntry : maps)
				{
					const AssetVault::ModelMap& map = nameEntry.second;
					if (!map.path.empty())
						versions[map.path] = Stamp(root, map.path);
				}
			}
		}
	}

	bool Playback::Changed() const
	{
		for (const std::pair<const std::string, std::string>& pathEntry : versions)
		{
			const std::string& path = pathEntry.first;
			const std::string& stamp = pathEntry.second;
			if (Stamp(root, path) != stamp)
				return true;
		}
		return false;
	}

	bool Playback::SetMap(int slot, const std::string& name, const std::string& path)
	{
		warning.clear();
		if (!path.empty() && !AssignTexture(*target, slot, name, root, path))
		{
			warning = "Could not read the selected texture.";
			return false;
		}
		Save(meshFile, std::to_string(slot) + "/" + name, path);
		if (path.empty())
		{
			std::shared_ptr<AssetVault::VaultModel> updated = Open(meshFile);
			if (source == target)
				source = updated;
			target = updated;
		}
		Watch();
		dirty = true;
		return true;
	}

	bool Playback::ChooseMesh(const std::string& path, bool remember)
	{
		warning.clear();
		try
		{
			std::shared_ptr<VaultModel> next = path.empty() || path == file ? source : Open(path);
			Animation::Rig result;
			if (next != source)
			{
				std::string& match = matches[path];
				const std::vector<std::string> names = Animation::JointNames(next->model.rig);
				match = names.empty() ? "Incompatible" : Compatibility(names);
				if (match != "Incompatible")
				{
					result.bones = next->model.rig.bones;
					Animation::Retarget(source->model.rig, result, Animation::Json::object());
					if (!result.Find(clipName))
						match = "Incompatible";
				}
				if (match == "Incompatible")
					throw std::runtime_error("Incompatible skeleton. The previous preview is still active.");
			}
			remapped = std::move(result);
			target = std::move(next);
			meshFile = path;
			visible.assign(target->model.parts.size(), !path.empty());
			Watch();
			Reframe();
			if (remember)
				Save("meshes", signature, path.empty() ? "skeleton" : path);
			return true;
		}
		catch (const BackgroundJobCancelled&)
		{
			throw;
		}
		catch (const std::exception& e)
		{
			warning = e.what();
			return false;
		}
	}

	const Animation::Clip* Playback::Current() const
	{
		const Animation::Rig& rig = target == source ? source->model.rig : remapped;
		return rig.Find(clipName);
	}

	void Playback::ChooseClip(const std::string& name)
	{
		Animation::Rig& rig = source->model.rig;
		clipName = name;
		if (name.empty() && !rig.clips.empty())
			clipName = rig.clips.front().name;
		if (!clipName.empty() && !rig.Find(clipName))
			throw std::runtime_error("This take is no longer available.");
		if (!Current() && target != source)
		{
			ChooseMesh(file, false);
			warning = "No matching tracks on the selected mesh. Showing the source.";
		}
		time = 0;
		Reframe();
	}

	void Playback::Reframe()
	{
		dirty = true;
		framing.span = 0;
		last = -1;
		anchor.Clear();
	}

	double Playback::FrameRate() const
	{
		const Animation::Clip* clip = Current();
		if (clip && clip->framesPerSecond > 0 && std::isfinite(clip->framesPerSecond))
			return clip->framesPerSecond;
		return 30;
	}

	int Playback::LastFrame() const
	{
		const Animation::Clip* clip = Current();
		if (!clip || !(clip->length > 0))
			return 0;
		// Allow one float step of rounding when converting an exact frame to seconds.
		// A genuine partial frame still gets its own endpoint.
		const double frames = std::ceil(double(std::nextafter(clip->length, 0.f)) * FrameRate());
		return int(std::clamp(frames, 1., double(std::numeric_limits<int>::max() - 1)));
	}

	int Playback::Frame() const
	{
		const int end = LastFrame();
		if (end == 0)
			return 0;
		const float length = Current()->length;
		if (time >= length)
			return end;
		const double frame = std::floor(double(std::nextafter(time, length)) * FrameRate());
		return int(std::clamp(frame, 0., double(end - 1)));
	}

	void Playback::SeekFrame(int frame)
	{
		const Animation::Clip* clip = Current();
		if (!clip)
			return;
		const float position = frame >= LastFrame() ? clip->length : float(std::max(frame, 0) / FrameRate());
		last = -1;
		playing = false;
		if (time != position)
		{
			time = position;
			dirty = true;
		}
	}

	bool Playback::Advance(double now, double minimumInterval)
	{
		const Animation::Clip* clip = Current();
		if (!clip || !playing || !(clip->length > 0) || last < 0)
		{
			last = now;
			playhead = time;
			return dirty;
		}
		const double elapsed = now - last;
		if (elapsed < minimumInterval)
			return dirty;
		last = now;

		// Keep the clock continuous even when a display refresh falls between source frames.
		playhead += std::min(elapsed, .25) * speed;
		if (float(playhead) >= clip->length)
		{
			playing = loop;
			if (loop)
				playhead = playhead < clip->length ? 0 : std::fmod(playhead, clip->length);
			else
				playhead = clip->length;
		}
		const double rate = FrameRate();
		const double frame = std::floor(double(std::nextafter(float(playhead), clip->length)) * rate);
		const float position = playing ? float(frame / rate) : clip->length;
		if (time != position)
		{
			time = position;
			dirty = true;
		}
		return dirty;
	}

	std::vector<size_t> Playback::VisibleParts() const
	{
		std::vector<size_t> parts;
		for (size_t i = 0; i < visible.size(); ++i)
		{
			if (visible[i])
				parts.push_back(i);
		}
		return parts;
	}

	size_t Playback::Triangles() const
	{
		size_t count = 0;
		for (uint64_t i : VisibleParts())
			count += target->model.parts[i].mesh.indices.size() / 3;
		return count;
	}

	void Playback::Pose()
	{
		const Animation::Model& model = target->model;
		const Animation::Rig& rig = model.rig;
		const Animation::Clip* clip = Current();
		if (clip)
			rig.Sample(*clip, time, poses);
		else
		{
			poses.resize(rig.bones.size());
			for (size_t i = 0; i < poses.size(); ++i)
				poses[i] = rig.bones[i].rest;
		}
		rig.Matrices(poses, world);
		if (inPlace && time != 0)
			anchor.Apply(world);
		posed.resize(model.parts.size());
		for (size_t i = 0; i < model.parts.size(); ++i)
		{
			BackgroundJobManager::ThrowIfCancelled();
			std::vector<Vertex>& vertices = posed[i];
			vertices.clear();
			if (!visible[i])
				continue;
			vertices = model.parts[i].mesh.vertices;
			if (i < rig.skins.size())
				Animation::PoseVertices(vertices, rig.skins[i], world, clip, time);
		}
	}

	AABB Playback::PoseBounds() const
	{
		AABB bounds;
		bounds.SetNegativeInfinity();
		for (const std::vector<Vertex>& vertices : posed)
		{
			for (const Vertex& vertex : vertices)
				bounds.Enclose(vertex.position);
		}
		if (!bounds.IsFinite())
		{
			for (const float4x4& matrix : world)
				bounds.Enclose(matrix.TranslatePart());
		}
		if (!bounds.IsFinite())
			throw std::runtime_error("No visible geometry or bones.");
		return bounds;
	}

	void Playback::Measure(const AABB& bounds)
	{
		// Freeze framing and floor height at the start of the take.
		framing = PreviewFraming::Of(bounds);
		halfSize = bounds.Size() * (.5f / framing.span);
		if (const Animation::Clip* clip = Current())
			anchor.Set(target->model.rig, *clip, world, framing.span);
	}

	Picture Playback::Render(int size, float yaw, float pitch, VaultModelGPU* gpu, Graphics::Handle* rendered, ViewportCamera* camera)
	{
		const bool reframe = framing.span == 0;
		const float previous = time;
		if (reframe)
			time = 0;
		Pose();
		time = previous;
		AABB bounds;
		if (reframe)
		{
			bounds = PoseBounds();
			Measure(bounds);
			if (time != 0)
				Pose();
		}
		if (camera)
		{
			camera->Frame(yaw, pitch, halfSize);
			if (!reframe || time != 0)
				bounds = PoseBounds();
			camera->shadowCenter = (bounds.CenterPoint() - framing.center) / framing.span;
			camera->shadowRadius = bounds.Size() * (.5f / framing.span);
		}
		dirty = false;
		if (skeleton || target->model.parts.empty() || meshFile.empty())
			return RenderModel(*target, posed, size, yaw, pitch, framing.center, framing.span, world, camera);
		if (gpu && rendered && Graphics::Recording())
		{
			*rendered = gpu->Render(*target, posed, size, yaw, pitch, framing.center, framing.span, camera);
			if (*rendered)
				return {};
		}
		return RenderModel(*target, posed, size, yaw, pitch, framing.center, framing.span, {}, camera);
	}
}
