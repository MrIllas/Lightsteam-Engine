#include "Application.h"
#include "GameConfig.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include "NativeWindow/NativeWindowProperties.h"
#include <SDL3/SDL_main.h>
#include <cstdio>

int main(int argc, char** argv)
{
    try {
        std::filesystem::current_path(GameFiles::binaries());
        auto manifest = nlohmann::json::parse(GameFiles::read("Game_Data/GameConfig.json"));
        if (manifest.at("format") != 1) throw std::runtime_error("Unsupported game package version.");
        auto game = manifest.get<GameConfig>();
        game.validate();
        const bool scriptTest = argc==2 && std::string(argv[1])=="--script-test";
        const bool verify = argc == 2 && std::string(argv[1]) == "--verify-scene";
        const bool smoke = verify || (argc == 2 && std::string(argv[1]) == "--smoke");
        const auto startup=argc==3 && std::string(argv[1])=="--scene" ? std::stoul(argv[2]) : 0UL;
        SDL_SetAppMetadata(game.product.c_str(), game.version.c_str(), nullptr);
        Application app(nullptr, &game);
        if (!app.Init()) throw std::runtime_error("Could not initialize the game. Check Game_Data and Vulkan support.");
        if (startup && !app.scene->RequestBuildScene(startup)) throw std::runtime_error("Invalid startup scene");
        size_t sceneIndex = 0;
        int frames = 0;
        bool passed = !smoke;
        auto window = NativeWindowProperties::Instance()->window;
        for (;;) {
            auto result = app.Update();
            if (result == UPDATE_ERROR) throw std::runtime_error("Game update failed.");
            if (result == UPDATE_STOP) break;
            ++frames;
            if (game.development && frames % 30 == 1) {
                auto title = game.product + " [Development]  " + app.scene->CurrentPath() + "  " +
                    std::to_string(int(GameTime::GetDeltaTime() * 1000)) + " ms";
                SDL_SetWindowTitle(window, title.c_str());
            }
            if (scriptTest && (frames==1 || frames==4)) {
                auto cameras=CameraProperties::Instance();
                auto& view=cameras->gameView;
                Scripts::Json trace={{"frame",frames},{"scene",app.scene->CurrentPath()},
                    {"cameraX",view.Position.x},{"messages",Scripts::messages}};
                puts(trace.dump().c_str());
                if (frames==4) break;
            }
            if (!smoke) continue;
            if (frames == 5 && game.mode == "Windowed") SDL_SetWindowSize(window, 800, 450);
            if (frames == 20) {
                Graphics::finishFrames();
                auto cameras = CameraProperties::Instance();
                auto renderer = cameras->gameView.renderer;
                if (verify && !Graphics::hasImageDetail(renderer->GetFrameBufffer()->texture()))
                    throw std::runtime_error("No image detail in " + app.scene->CurrentPath());
                if (app.scene->CurrentPath() != game.scenes.at(sceneIndex) || GameTime::IsStopped())
                    throw std::runtime_error("Scene did not start.");
                if (++sceneIndex == game.scenes.size()) {
                    passed = Graphics::frameCount() >= 15 * sceneIndex;
                    break;
                }
                app.scene->RequestBuildScene(sceneIndex);
                frames = 0;
            }
        }
        if (!app.CleanUp() || !passed || Graphics::validationErrors()) return EXIT_FAILURE;
        if (smoke) printf("Player: %zu scenes, %llu frames, %s\n", sceneIndex,
            static_cast<unsigned long long>(Graphics::frameCount()),
            Graphics::validationEnabled() ? "validation enabled, zero errors" : "validation disabled");
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        fprintf(stderr, "Lightsteam Player: %s\n", e.what());
        Graphics::shutdown();
        SDL_Quit();
        if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lightsteam Player", e.what(), nullptr);
        return EXIT_FAILURE;
    }
}
