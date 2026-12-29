#include "Application.h"
#include "GameConfig.h"
#include "GameTime.h"
#include "Graphics.h"
#include "GraphicsLimits.h"
#include "GraphicsTexture.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <string_view>

namespace
{
	void VerifyPrograms(const nlohmann::json& manifest)
	{
		if (!manifest.contains("shaderRequirements")) return;
		const auto& requirements = manifest.at("shaderRequirements");
		if (requirements.value("viewBlockBytes", sizeof(Graphics::ViewData)) != sizeof(Graphics::ViewData) ||
			requirements.value("objectBlockBytes", sizeof(Graphics::ObjectData)) != sizeof(Graphics::ObjectData))
			throw std::runtime_error("Shader layout changed. Rebuild the game with the installed player.");
		if (requirements.contains("images"))
		{
			for (const auto& [path, image] : requirements.at("images").items())
			{
				try
				{
					const auto width = image.at("width").get<uint32_t>();
					const auto height = image.at("height").get<uint32_t>();
					if (image.at("format") == "RGBA16F sampled") Graphics::ValidateRadiance(width, height);
					else if (image.at("format") == "RGBA8 storage") Graphics::ValidateTextureGenerator(width, height);
					else throw std::runtime_error("Unknown image requirement. Rebuild the game with the installed player.");
				}
				catch (const std::exception& e)
				{
					throw std::runtime_error(path + " - " + e.what());
				}
			}
		}
		for (const auto& [path, entry] : requirements.at("programs").items())
		{
			try
			{
				if (entry.value("generator", false)) Graphics::ValidateTextureGenerator(1, 1);
				Graphics::ValidateProgramLimits(entry.at("uniformBlockBytes"), entry.at("sampledImages"),
					entry.value("instancing", false));
			}
			catch (const std::exception& e)
			{
				throw std::runtime_error(path + " - " + e.what());
			}
		}
	}
}

int main(int argc, char** argv)
{
	try
	{
		std::filesystem::current_path(GameFiles::Binaries());
		auto manifest = nlohmann::json::parse(GameFiles::Read("Game_Data/GameConfig.json"));
		if (manifest.at("format") != 1) throw std::runtime_error("Unsupported game package version.");
		auto game = manifest.get<GameConfig>();
		game.Validate();
		const auto startup = argc == 3 && std::string(argv[1]) == "--scene" ? std::stoul(argv[2]) : 0UL;
		SDL_SetAppMetadata(game.product.c_str(), game.version.c_str(), nullptr);
		Application app(nullptr, &game);
		if (!app.Init()) throw std::runtime_error("Could not initialize the game. Check Game_Data and Vulkan support.");
		VerifyPrograms(manifest);
		if (startup && !app.scene->RequestBuildScene(startup)) throw std::runtime_error("Invalid startup scene");
		const bool smoke = argc == 2 && std::string_view(argv[1]) == "--smoke-test";
		int frames = 0;
		auto window = NativeWindowProperties::Instance()->window;
		for (;;)
		{
			auto result = app.Update();
			if (result == UPDATE_ERROR) throw std::runtime_error("Game update failed.");
			if (result == UPDATE_STOP) break;
			++frames;
			if (smoke && frames == 5) break;
			if (game.development && frames % 30 == 1)
			{
				auto title = game.product + " [Development]  " + app.scene->CurrentPath() + "  " +
					std::to_string(int(GameTime::GetDeltaTime() * 1000)) + " ms";
				SDL_SetWindowTitle(window, title.c_str());
			}
		}
		if (!app.CleanUp() || Graphics::ValidationErrors() || (smoke && frames < 5)) return EXIT_FAILURE;
		return EXIT_SUCCESS;
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "Lightsteam Player: %s\n", e.what());
		Graphics::Shutdown();
		SDL_Quit();
		if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Player", e.what(), nullptr);
		return EXIT_FAILURE;
	}
}
