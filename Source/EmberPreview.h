#pragma once

#include "Nlohmann/json.hpp"
#include <functional>
#include <memory>
#include <string>

class Application;

namespace Ember
{
	struct Picture;

	std::unique_ptr<Application> StartPlay(const nlohmann::ordered_json& request, const std::string& assembly);
	Picture CapturePlay(Application& app, const std::string& cameraId);

	struct SimulationPreview
	{
		std::function<bool(const std::string& cameraId, Picture& image)> capture;
	};
}
