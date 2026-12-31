#pragma once
#include "AssetVault.h"
#include "MotionPreview.h"
#include "PreviewFraming.h"
#include "VaultModel.h"

namespace AssetVault
{
	std::string SourcePath(const std::string& key);
	std::string ClipName(const std::string& key);
	bool PreviewModel(const std::string& path);
	bool CanImport(const Asset& asset);
	struct Candidate
	{
		std::string path;
		Paths joints;
	};
	std::vector<Candidate> PreviewCandidates(const Index& index, const std::string& path);

	class VaultModelGPU;
	struct ViewportCamera;

	class Playback
	{
	public:
		Playback(const fs::path& root, const std::string& key, const std::vector<Candidate>& candidates = {});
		static Ember::Picture Poster(const fs::path& directory, const std::string& key, const std::string& version);
		std::string Compatibility(const Paths& joints) const;
		const Animation::Clip* Current() const;
		void ChooseClip(const std::string& name);
		bool ChooseMesh(const std::string& path, bool remember);
		bool SetMap(int slot, const std::string& name, const std::string& path);
		bool Changed() const;
		double FrameRate() const;
		int LastFrame() const;
		int Frame() const;
		void SeekFrame(int frame);
		bool Advance(double now, double minimumInterval = 0);
		Ember::Picture Render(int size, float yaw = PreviewFraming::yaw, float pitch = PreviewFraming::pitch, VaultModelGPU* gpu = nullptr,
			Graphics::Handle* rendered = nullptr, ViewportCamera* camera = nullptr);
		size_t Triangles() const;
		std::vector<size_t> VisibleParts() const;
		void Reframe();

		std::shared_ptr<VaultModel> source, target;
		std::string file, meshFile, clipName, warning;
		std::map<std::string, std::string> matches;
		std::vector<uint8_t> visible;
		bool playing = true, loop = true, inPlace = true, skeleton = false, dirty = true;
		float time = 0, speed = 1;

	private:
		std::shared_ptr<VaultModel> Open(const std::string& path);
		void Watch();
		void Save(const std::string& group, const std::string& key, const std::string& value);
		void Pose();
		AABB PoseBounds() const;
		void Measure(const AABB& bounds);

		fs::path root;
		std::string signature;
		Animation::BoneNames bones;
		Animation::Rig remapped;
		std::map<std::string, std::string> versions;
		std::vector<Animation::Pose> poses;
		std::vector<float4x4> world;
		std::vector<std::vector<Vertex>> posed;
		PreviewFraming framing;
		float3 halfSize = float3::zero;
		double last = -1, playhead = 0;
		Animation::MotionAnchor anchor;
	};
}
