#pragma once

#include "CameraAsset.h"
#include <map>
#include <deque>

class GameObject;
class ModuleUI;

namespace Ember
{
	struct SimulationPreview
	{
		nlohmann::json view;
		uint64_t startFrame = Graphics::FrameCount();
		void Seed(CameraAsset& asset);
		void Receive(nlohmann::json snapshot);

	private:
		friend class PreviewScope;
		std::map<std::string, std::unique_ptr<CameraAsset>> feeds;
		std::deque<nlohmann::json> pending;
		nlohmann::json state;
	};

	class PreviewScope
	{
	public:
		explicit PreviewScope(SimulationPreview& preview);
		~PreviewScope();
		bool Replay(GameObject* root, ModuleUI* ui = nullptr);
		PreviewScope(const PreviewScope&) = delete;
		PreviewScope& operator=(const PreviewScope&) = delete;

	private:
		SimulationPreview& preview;
		std::map<CameraAsset*, CameraAsset*> saved;
	};
}
