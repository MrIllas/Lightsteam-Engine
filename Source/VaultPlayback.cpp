#define NOMINMAX
#include "VaultPlayback.h"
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
			for (const auto& bone : rig.bones)
			{
				for (unsigned char ch : bone.name) hash = (hash ^ ch) * 1099511628211ull;
				hash = (hash ^ uint32_t(bone.parent)) * 1099511628211ull;
			}
			return std::to_string(hash);
		}

		Json Preferences(const fs::path& root)
		{
			try
			{
				auto path = CacheFile(root, "PreviewSettings.json");
				if (fs::exists(path) && fs::file_size(path) < 8 * 1024 * 1024)
				{
					std::ifstream stream(path, std::ios::binary);
					auto data = Json::parse(stream, nullptr, false);
					if (data.is_object()) return data;
				}
			}
			catch (const std::exception&) {}
			return Json::object();
		}

		std::string Preference(const Json& data, const std::string& group, const std::string& name)
		{
			if (!data.contains(group)) return {};
			const auto& values = data.at(group);
			if (!values.contains(name) || !values.at(name).is_string()) return {};
			return values.at(name);
		}

		std::string Stamp(const fs::path& root, const std::string& relative)
		{
			try { return Version(CheckedPath(root, relative)); }
			catch (const std::exception&) { return {}; }
		}

		bool MotionRoot(const std::string& name)
		{
			return name == "root" || name == "rootbone" || name == "rootmotion" || name == "motionroot";
		}

		int MotionBone(const Animation::Rig& rig, const Animation::Clip& clip, const std::vector<float4x4>& world, float span)
		{
			// Exporters often key stationary armature nodes at both ends of a take.
			std::vector<bool> moving(rig.bones.size());
			for (const auto& track : clip.tracks)
			{
				if (track.positions.size() < 2) continue;
				const int parent = rig.bones.at(track.bone).parent;
				const auto start = track.positions.front().value;
				for (const auto& key : track.positions)
				{
					auto delta = key.value - start;
					if (parent >= 0) delta = world.at(parent).TransformDir(delta);
					if (std::max(std::abs(delta.x), std::abs(delta.z)) <= span * .00001f) continue;
					moving[track.bone] = true;
					break;
				}
			}

			int root = -1, hips = -1;
			for (int i = 0; i < int(rig.bones.size()); ++i)
			{
				const auto name = Animation::Canonical(rig.bones[i].name);
				if (MotionRoot(name))
				{
					if (moving[i]) return i;
					root = i;
				}
				if (moving[i] && (name == "hips" || name == "hip" || name == "pelvis")) hips = i;
			}
			if (hips >= 0) return hips;
			if (root >= 0) return root;

			// On unnamed rigs, follow a moving ancestor shared by most joints, never a single paw.
			std::vector<size_t> joints(rig.bones.size());
			for (const auto& skin : rig.skins)
			{
				if (skin.joints.empty()) joints.at(skin.node) = 1;
				for (const auto& joint : skin.joints) joints.at(joint.bone) = 1;
			}
			if (rig.skins.empty()) std::ranges::fill(joints, 1);
			const size_t total = std::ranges::count(joints, 1);
			for (int i = int(joints.size()) - 1; i >= 0; --i)
			{
				const int parent = rig.bones[i].parent;
				if (parent >= 0) joints[parent] += joints[i];
			}
			for (size_t i = 0; i < joints.size(); ++i)
			{
				if (moving[i] && joints[i] > total / 2) return int(i);
			}
			return -1;
		}

		float HeadingCorrection(const float4x4& start, const float4x4& current)
		{
			// Project all three axes onto the floor. FBX rigs can have a vertical local Z axis.
			float dot = 0, cross = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				auto a = current.Col3(axis);
				auto b = start.Col3(axis);
				dot += a.x * b.x + a.z * b.z;
				cross += a.z * b.x - a.x * b.z;
			}
			return std::atan2(cross, dot);
		}

		Paths JointNames(const Animation::Rig& rig)
		{
			std::set<int> indices;
			for (const auto& skin : rig.skins)
			{
				for (const auto& joint : skin.joints) indices.insert(joint.bone);
			}
			Paths names;
			for (int index : indices) names.push_back(rig.bones.at(index).name);
			return names;
		}
	}

	std::string SourcePath(const std::string& key)
	{
		return key.substr(0, key.find(separator));
	}

	std::string ClipName(const std::string& key)
	{
		const auto at = key.find(separator);
		return at == key.npos ? "" : key.substr(at + separator.size());
	}

	bool PreviewModel(const std::string& path)
	{
		const auto ext = Extension(path);
		return ModelFile(path) || ext == ".animation" || ext == ".skeleton";
	}

	bool CanImport(const Asset& asset)
	{
		return asset.supported || Extension(asset.path) == ".obj";
	}

	std::vector<Candidate> PreviewCandidates(const Index& index, const std::string& path)
	{
		// Prefer a character close to the take, and never walk unrelated packs on disk.
		auto slash = path.find('/');
		if (slash != path.npos)
		{
			auto next = path.find('/', slash + 1);
			if (next != path.npos) slash = next;
		}
		const auto folder = path.substr(0, slash + 1);
		std::vector<std::pair<size_t, std::string>> ranked;
		for (auto it = index.files.lower_bound(folder); it != index.files.end() && it->first.starts_with(folder); ++it)
		{
			const auto& candidate = it->second;
			if (!candidate.skinned || candidate.category != "Models" || candidate.path == path) continue;
			auto common = std::mismatch(path.begin(), path.end(), candidate.path.begin(), candidate.path.end()).first - path.begin();
			size_t score = common * 2 + size_t(candidate.clips.empty());
			ranked.emplace_back(score, candidate.path);
		}
		std::ranges::stable_sort(ranked, std::greater<>(), &std::pair<size_t, std::string>::first);
		std::vector<Candidate> result;
		for (size_t i = 0; i < std::min<size_t>(128, ranked.size()); ++i)
		{
			const auto& candidate = index.files.at(ranked[i].second);
			result.push_back({candidate.path, candidate.joints});
		}
		return result;
	}

	Picture Playback::Poster(const fs::path& directory, const std::string& key, const std::string& version)
	{
		const auto prefix = key.contains(separator) ? "clip-pose2:" : "posed:";
		auto image = Thumbnail(directory, prefix + key, version);
		auto info = image;
		info.replace_extension(".json");
		std::string settings;
		try
		{
			auto config = CacheFile(directory, "PreviewSettings.json");
			if (fs::exists(config)) settings = Version(config);
			if (fs::is_regular_file(image) && fs::is_regular_file(info) && fs::file_size(info) < 1024 * 1024)
			{
				auto cache = Json::parse(GameFiles::Read(info));
				const auto& inputs = cache.at("inputs");
				bool valid = cache.at("settings") == settings && inputs.is_object() && inputs.contains(SourcePath(key));
				for (const auto& [path, stamp] : inputs.items())
				{
					BackgroundJobManager::ThrowIfCancelled();
					if (!valid || stamp.get<std::string>() != Stamp(directory, path))
					{
						valid = false;
						break;
					}
				}
				if (valid) return LoadPicture(image, 192);
			}
		}
		catch (const BackgroundJobCancelled&) { throw; }
		catch (const std::exception&) {}
		Playback player(directory, key);
		if (const auto* take = player.Current()) player.time = take->length * .25f;
		BackgroundJobManager::ThrowIfCancelled();
		auto picture = player.Render(160);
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
				auto count = Thumbnail(directory, key, version);
				GameFiles::Replace(count.replace_extension(".txt"), std::to_string(player.Triangles()));
			}
		}
		catch (const std::exception&) {}
		return picture;
	}

	std::string Playback::Compatibility(const Paths& joints) const
	{
		if (joints.empty()) return "Unchecked";
		size_t exact = 0, mapped = 0;
		for (const auto& name : joints)
		{
			if (boneNames.contains(name)) ++exact;
			if (aliases.contains(Animation::Canonical(name))) ++mapped;
		}
		if (exact == joints.size()) return "Compatible";
		if (mapped >= 3 && mapped * 2 >= joints.size()) return "Retargetable";
		return "Incompatible";
	}

	Playback::Playback(const fs::path& directory, const std::string& key, const std::vector<Candidate>& candidates)
		: root(directory), file(SourcePath(key)), meshFile(file)
	{
		source = target = Open(file);
		auto& rig = source->model.rig;
		signature = Signature(rig);
		ChooseClip(ClipName(key));
		visible.assign(source->model.parts.size(), 1);
		Watch();
		if (rig.clips.empty()) return;
		for (const auto& bone : rig.bones)
		{
			boneNames.insert(bone.name);
			aliases.insert(Animation::Canonical(bone.name));
		}
		auto saved = Preference(Preferences(root), "meshes", signature);
		if (saved == "skeleton" && ChooseMesh({}, false)) return;
		if (!saved.empty() && ChooseMesh(saved, false)) return;
		if (!source->model.parts.empty()) return;
		for (const auto& candidate : candidates) matches[candidate.path] = Compatibility(candidate.joints);
		int attempts = 0;
		for (const auto preference : {"Compatible", "Unchecked"})
		{
			for (const auto& candidate : candidates)
			{
				if (matches.at(candidate.path) != preference || candidate.path == saved) continue;
				if (++attempts > 4) break;
				if (ChooseMesh(candidate.path, false)) return;
			}
		}
		warning.clear();
	}

	std::shared_ptr<VaultModel> Playback::Open(const std::string& path)
	{
		auto model = std::make_shared<VaultModel>(LoadModel(root, path));
		BackgroundJobManager::ThrowIfCancelled();
		if (!model->error.empty()) throw std::runtime_error(model->error);
		if (model->model.parts.empty() && model->model.rig.bones.empty()) throw std::runtime_error("No mesh or skeleton in this file.");
		if (model->model.parts.empty()) return model;
		auto data = Preferences(root);
		if (data.contains(path) && data.at(path).is_object())
		{
			for (const auto& [key, value] : data.at(path).items())
			{
				BackgroundJobManager::ThrowIfCancelled();
				if (!value.is_string()) continue;
				auto split = key.find('/');
				if (split == key.npos) continue;
				for (const auto& part : model->model.parts)
				{
					if (std::to_string(part.sourceMaterial) != key.substr(0, split)) continue;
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
			auto data = Preferences(root);
			auto& record = data[group];
			if (!record.is_object()) record = Json::object();
			if (value.empty()) record.erase(key);
			else record[key] = value;
			GameFiles::Replace(CacheFile(root, "PreviewSettings.json"), data.dump());
		}
		catch (const std::exception& e) { warning = e.what(); }
	}

	void Playback::Watch()
	{
		versions.clear();
		for (const auto& path : {file, meshFile})
		{
			if (path.empty()) continue;
			versions[path] = Stamp(root, path);
			if (Extension(path) == ".obj")
			{
				auto mtl = Utf8(Native(path).replace_extension(".mtl"));
				versions[mtl] = Stamp(root, mtl);
			}
		}
		for (const auto& model : {source, target})
		{
			for (const auto& path : model->inputs) versions[path] = Stamp(root, path);
			for (const auto& [slot, maps] : model->textures)
			{
				BackgroundJobManager::ThrowIfCancelled();
				for (const auto& [name, map] : maps)
				{
					if (!map.path.empty()) versions[map.path] = Stamp(root, map.path);
				}
			}
		}
	}

	bool Playback::Changed() const
	{
		for (const auto& [path, stamp] : versions)
		{
			if (Stamp(root, path) != stamp) return true;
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
			auto updated = Open(meshFile);
			if (source == target) source = updated;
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
			auto next = path.empty() || path == file ? source : Open(path);
			Animation::Rig result;
			if (next != source)
			{
				auto& match = matches[path];
				auto names = JointNames(next->model.rig);
				match = names.empty() ? "Incompatible" : Compatibility(names);
				if (match != "Incompatible")
				{
					result.bones = next->model.rig.bones;
					Animation::Retarget(source->model.rig, result, Animation::Json::object());
					if (!result.Find(clipName)) match = "Incompatible";
				}
				if (match == "Incompatible") throw std::runtime_error("Incompatible skeleton. The previous preview is still active.");
			}
			remapped = std::move(result);
			target = std::move(next);
			meshFile = path;
			visible.assign(target->model.parts.size(), !path.empty());
			Watch();
			Reframe();
			if (remember) Save("meshes", signature, path.empty() ? "skeleton" : path);
			return true;
		}
		catch (const BackgroundJobCancelled&) { throw; }
		catch (const std::exception& e)
		{
			warning = e.what();
			return false;
		}
	}

	const Animation::Clip* Playback::Current() const
	{
		const auto& rig = target == source ? source->model.rig : remapped;
		return rig.Find(clipName);
	}

	void Playback::ChooseClip(const std::string& name)
	{
		auto& rig = source->model.rig;
		clipName = name;
		if (name.empty() && !rig.clips.empty()) clipName = rig.clips.front().name;
		if (!clipName.empty() && !rig.Find(clipName)) throw std::runtime_error("This take is no longer available.");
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
		span = 0;
		last = -1;
		motion = -1;
	}

	double Playback::FrameRate() const
	{
		const auto* clip = Current();
		if (clip && clip->framesPerSecond > 0 && std::isfinite(clip->framesPerSecond)) return clip->framesPerSecond;
		return 30;
	}

	int Playback::LastFrame() const
	{
		const auto* clip = Current();
		if (!clip || !(clip->length > 0)) return 0;
		// Allow one float step of rounding when converting an exact frame to seconds.
		// A genuine partial frame still gets its own endpoint.
		const double frames = std::ceil(double(std::nextafter(clip->length, 0.f)) * FrameRate());
		return int(std::clamp(frames, 1., double(std::numeric_limits<int>::max() - 1)));
	}

	int Playback::Frame() const
	{
		const int end = LastFrame();
		if (end == 0) return 0;
		const float length = Current()->length;
		if (time >= length) return end;
		const double frame = std::floor(double(std::nextafter(time, length)) * FrameRate());
		return int(std::clamp(frame, 0., double(end - 1)));
	}

	void Playback::SeekFrame(int frame)
	{
		const auto* clip = Current();
		if (!clip) return;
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
		const auto* clip = Current();
		if (!clip || !playing || !(clip->length > 0) || last < 0)
		{
			last = now;
			playhead = time;
			return dirty;
		}
		const double elapsed = now - last;
		if (elapsed < minimumInterval) return dirty;
		last = now;

		// Keep the clock continuous even when a display refresh falls between source frames.
		playhead += std::min(elapsed, .25) * speed;
		if (float(playhead) >= clip->length)
		{
			playing = loop;
			if (loop) playhead = playhead < clip->length ? 0 : std::fmod(playhead, clip->length);
			else playhead = clip->length;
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
			if (visible[i]) parts.push_back(i);
		}
		return parts;
	}

	size_t Playback::Triangles() const
	{
		size_t count = 0;
		for (auto i : VisibleParts()) count += target->model.parts[i].mesh.indices.size() / 3;
		return count;
	}

	void Playback::Pose()
	{
		const auto& model = target->model;
		const auto& rig = model.rig;
		const auto* clip = Current();
		if (clip) rig.Sample(*clip, time, poses);
		else
		{
			poses.resize(rig.bones.size());
			for (size_t i = 0; i < poses.size(); ++i) poses[i] = rig.bones[i].rest;
		}
		rig.Matrices(poses, world);
		if (motion >= 0 && inPlace && time != 0)
		{
			const auto& current = world.at(motion);
			auto anchor = motionStart.TranslatePart();
			anchor.y = current.TranslatePart().y;
			auto correction = float4x4::identity;
			if (lockHeading) correction = float4x4::RotateY(HeadingCorrection(motionStart, current));
			correction.SetTranslatePart(anchor - correction.TransformDir(current.TranslatePart()));
			for (auto& matrix : world) matrix = correction * matrix;
		}
		posed.resize(model.parts.size());
		for (size_t i = 0; i < model.parts.size(); ++i)
		{
			BackgroundJobManager::ThrowIfCancelled();
			auto& vertices = posed[i];
			vertices.clear();
			if (!visible[i]) continue;
			vertices = model.parts[i].mesh.vertices;
			if (i < rig.skins.size()) Animation::PoseVertices(vertices, rig.skins[i], world, clip, time);
		}
	}

	AABB Playback::PoseBounds() const
	{
		AABB bounds;
		bounds.SetNegativeInfinity();
		for (const auto& vertices : posed)
		{
			for (const auto& vertex : vertices) bounds.Enclose(vertex.position);
		}
		if (!bounds.IsFinite())
		{
			for (const auto& matrix : world) bounds.Enclose(matrix.TranslatePart());
		}
		if (!bounds.IsFinite()) throw std::runtime_error("No visible geometry or bones.");
		return bounds;
	}

	void Playback::Measure(const AABB& bounds)
	{
		// Freeze framing and floor height at the start of the take.
		center = bounds.CenterPoint();
		const auto size = bounds.Size();
		span = std::max({size.x, size.y, size.z, .0001f});
		halfSize = size * (.5f / span);
		const auto& rig = target->model.rig;
		const auto* clip = Current();
		if (!clip) return;
		motion = MotionBone(rig, *clip, world, span);
		if (motion < 0) return;
		motionStart = world.at(motion);
		lockHeading = MotionRoot(Animation::Canonical(rig.bones[motion].name));
	}

	Picture Playback::Render(int size, float yaw, float pitch, VaultModelGPU* gpu, Graphics::Handle* rendered,
		ViewportCamera* camera)
	{
		const bool reframe = span == 0;
		const float previous = time;
		if (reframe) time = 0;
		Pose();
		time = previous;
		AABB bounds;
		if (reframe)
		{
			bounds = PoseBounds();
			Measure(bounds);
			if (time != 0) Pose();
		}
		if (camera)
		{
			camera->Frame(yaw, pitch, halfSize);
			if (!reframe || time != 0) bounds = PoseBounds();
			camera->shadowCenter = (bounds.CenterPoint() - center) / span;
			camera->shadowRadius = bounds.Size() * (.5f / span);
		}
		dirty = false;
		if (skeleton || target->model.parts.empty() || meshFile.empty())
			return RenderModel(*target, posed, size, yaw, pitch, center, span, world, camera);
		if (gpu && rendered && Graphics::Recording())
		{
			*rendered = gpu->Render(*target, posed, size, yaw, pitch, center, span, camera);
			if (*rendered) return {};
		}
		return RenderModel(*target, posed, size, yaw, pitch, center, span, {}, camera);
	}
}
