#define NOMINMAX
#include "Application.h"
#include "WindowConfiguration.h"
#include "Shader.h"
#include "Material.h"
#include "Camera.h"
#include "MeshRenderer.h"
#include "ModuleRenderer3D.h"
#include "ModuleCamera3D.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include <fstream>
#include <filesystem>
#include "imgui.h"
#include "imgui_internal.h"
#include "ModuleScene.h"
#include "GameBuilder.h"
#include "imgui_impl_vulkan.h"
#include "imgui_impl_sdl3.h"
#include "ImGuizmo/ImGuizmo.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include "RenderTarget.h"
#include "BaseShaders.h"
#include <SDL3/SDL.h>
#include "Graphics.h"
#include "ShaderUniform.h"
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.hpp>
#include <spirv_reflect.h>
#include <cstdio>
#include <stdexcept>

// Simulate input only in a local ImGui context. No OS mouse events are sent.
static void TestFrameLimit()
{
    Time settings;
    settings.frameCap = 180;
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {400,200};
    io.ConfigInputTrickleEventQueue = false;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    ImVec2 check, minimum, maximum;
    auto frame = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Limit", nullptr, ImGuiWindowFlags_NoDecoration);
        check = ImGui::GetCursorScreenPos();
        check.x += 6;
        check.y += 6;
        WindowConfiguration::DrawFrameLimit(settings);
        minimum = ImGui::GetItemRectMin();
        maximum = ImGui::GetItemRectMax();
        ImGui::End();
        ImGui::Render();
    };
    auto click = [&](ImVec2 pos) { frame(pos, false); frame(pos, true); frame(pos, false); };
    frame({0,0},false);
    click(check);
    click({maximum.x - 2, maximum.y - 5});
    bool disabled = !settings.capEnabled && settings.frameCap == 180;
    click(check);
    click({minimum.x + 2, minimum.y + 5});
    bool atMin = settings.capEnabled && settings.frameCap == 1;
    click({maximum.x - 2, maximum.y - 5});
    bool atMax = settings.capEnabled && settings.frameCap == 240;
    click(check);
    click(check);
    ImGui::DestroyContext();
    if (!disabled || !atMin || !atMax || !settings.capEnabled || settings.frameCap != 240)
        throw std::runtime_error("FPS toggle or slider failed");
    puts("FPS checkbox, disabled slider and remembered 240 FPS limit OK");
}

// Run only on a disposable project. Exercise the same keyboard route as the editor.
void TestBuildWorkflow(Application& app, int frame)
{
    auto& io = ImGui::GetIO();
    if (frame == 2) {
        auto settings = GameBuilder::loadSettings();
        auto path = settings.game.scenes.at(0);
        if (path != "Project/Scenes/RoundTrip.sc" || !SDL_getenv("LIGHTSTEAM_VERIFY_BUILD") ||
            std::filesystem::exists(path) || !app.scene->SaveScene(path) || !app.scene->LoadScene(path))
            throw std::runtime_error("Expected a new first scene for the build round trip.");
        io.ConfigInputTrickleEventQueue = false;
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiMod_Shift, true);
        io.AddKeyEvent(ImGuiKey_B, true);
    }
    if (frame == 4) {
        auto window = ImGui::FindWindowByName("Project Settings");
        bool buildPage = false;
        if (window && window->Active)
            for (auto child : window->DC.ChildWindows)
                if (child->Active && strstr(child->Name, "/General_")) buildPage = true;
        if (!buildPage) throw std::runtime_error("Build Settings shortcut failed.");
        io.AddKeyEvent(ImGuiKey_B, false);
        io.AddKeyEvent(ImGuiMod_Shift, false);
    }
    if (frame == 6) io.AddKeyEvent(ImGuiKey_B, true);
    if (frame == 8) {
        io.AddKeyEvent(ImGuiKey_B, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
    }
}

bool ValidateCameraImages()
{
    auto cameras = CameraProperties::Instance();
    auto rendered = [](const Camera& camera) {
        return camera.renderer && Graphics::hasImageDetail(camera.renderer->GetFrameBufffer()->texture());
    };
    bool scene = rendered(cameras->editorCamera);
    bool game = size_t(cameras->mainCameraId) < cameras->gameCameras.size() &&
        rendered(cameras->gameCameras[cameras->mainCameraId]->camera);
    printf("Non-uniform GPU images for Scene=%d and Game=%d\n", scene, game);
    return scene && game;
}

int VulkanTest()
{
    try {
        TestFrameLimit();
        uint32_t version = 0;
        if (vkEnumerateInstanceVersion(&version) != VK_SUCCESS || version < VK_API_VERSION_1_3)
            throw std::runtime_error("Vulkan 1.3 loader required");
        shaderc::Compiler compiler;
        auto spv = compiler.CompileGlslToSpv("#version 450\nvoid main(){gl_Position=vec4(0);}",
            shaderc_vertex_shader, "probe.vert");
        SpvReflectShaderModule module{};
        if (spv.GetCompilationStatus() != shaderc_compilation_status_success ||
            spvReflectCreateShaderModule((spv.cend()-spv.cbegin())*4, spv.cbegin(), &module) != SPV_REFLECT_RESULT_SUCCESS)
            throw std::runtime_error("Compiler/reflection probe failed");
        spvReflectDestroyShaderModule(&module);
        puts("Vulkan loader, GLSL and SPIR-V reflection OK");
        ShaderUniform uniform;
        uniform.type = Graphics::Vec4;
        uniform.VariableSetting();
        if (uniform.strType != "vec4" || uniform.type != 0x8B52)
            throw std::runtime_error("Material ABI mismatch");
        puts("Material type compatibility OK");
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        auto window = SDL_CreateWindow("Vulkan test", 320, 240, SDL_WINDOW_HIDDEN | SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        if (!window) throw std::runtime_error(SDL_GetError());
        Graphics::initialize(window, true);
        printf("%s Vulkan %s\n", Graphics::deviceName().c_str(), Graphics::apiVersion().c_str());
        for (int i = 0; i < 6; ++i) {
            if (i == 2) {
                SDL_SetWindowSize(window, 480, 300);
                SDL_SyncWindow(window);
                Graphics::resize();
            }
            if (i == 4) Graphics::setVsync(false);
            SDL_PumpEvents();
            Graphics::beginFrame();
            Graphics::present(nullptr);
        }
        if (Graphics::frameCount() < 4) throw std::runtime_error("Presentation failed");
        puts("Swapchain, resize and VSync OK");
        Graphics::VertexData vertices[3] = { {{-1,-1,0}}, {{1,-1,0}}, {{0,1,0}} };
        uint32_t indices[] = {0, 1, 2};
        auto mesh = Graphics::createMesh(vertices, 3, indices, 3);
        if (!mesh) throw std::runtime_error("No mesh");
        Graphics::destroy(mesh);
        Graphics::beginFrame();
        Graphics::present(nullptr);
        puts("Indexed mesh upload and retirement OK");
        uint32_t pixels[] = {1, 2, 3, 0xff1166ee};
        auto texture = Graphics::createTexture(2, 2, pixels, true);
        if (Graphics::readCenter(texture) != pixels[3]) throw std::runtime_error("RGBA mismatch");
        puts("RGBA upload/readback OK");
        auto base = Graphics::compile(InEngineShaders::baseVertex, InEngineShaders::baseFragment);
        auto debug = Graphics::compile(InEngineShaders::debugVertex, InEngineShaders::debugFragment);
        if (base.blockSize != 192 || base.uniforms.size() != 4 || debug.blockSize != 192)
            throw std::runtime_error("Reflected layout mismatch");
        bool rejected = false;
        try { Graphics::compile("void main(){broken}", InEngineShaders::debugFragment); }
        catch (const std::runtime_error&) { rejected = true; }
        if (!rejected) throw std::runtime_error("Invalid shader accepted");
        puts("Built-in shaders, material reflection and invalid source rejection OK");
        auto program = Graphics::createProgram(base);
        auto lines = Graphics::createProgram(debug);
        if (!program || !lines) throw std::runtime_error("Pipeline creation failed");
        puts("Material and debug pipelines OK");
        for (auto& vertex : vertices) vertex.uv[0] = vertex.uv[1] = 0.75f;
        mesh = Graphics::createMesh(vertices, 3, indices, 3);
        auto target = Graphics::createTarget(96, 96);
        std::vector<uint8_t> matrices(192);
        float identity[16]{};
        identity[0] = identity[5] = identity[10] = identity[15] = 1;
        for (int i = 0; i < 3; ++i) memcpy(matrices.data()+i*64, identity, 64);
        Graphics::beginFrame();
        Graphics::beginTarget(target);
        // Same sampler, different constants. Reusing the first draw's offset
        // would leave the center empty even after drawing the visible triangle.
        auto offscreen=matrices;
        float shift=10.f;
        memcpy(offscreen.data()+12*sizeof(float),&shift,sizeof(float));
        Graphics::draw(mesh, program, {false,false,true,true}, offscreen, {texture});
        Graphics::draw(mesh, program, {false,false,true,true}, matrices, {texture});
        Graphics::endTarget();
        Graphics::present(nullptr);
        if (Graphics::readCenter(target) != pixels[3]) throw std::runtime_error("Textured triangle mismatch");
        puts("Indexed triangle with depth, culling and material sampler OK");
        {
            RenderTarget scene, game;
            scene.resize(144, 96);
            game.resize(160, 90);
            auto first = scene.texture();
            for (int i = 0; i < 3; ++i) {
                Graphics::beginFrame();
                scene.resize(i == 0 ? 0 : 192, 96);
                scene.begin();
                Graphics::draw(mesh, lines, {false,false,true,false}, matrices, {});
                scene.end();
                game.begin();
                Graphics::draw(mesh, program, {false,false,true,false}, matrices, {texture});
                game.end();
                Graphics::present(nullptr);
            }
            if (Graphics::isTexture(first) || Graphics::readCenter(scene.texture()) != 0xff0000ff ||
                Graphics::readCenter(game.texture()) != pixels[3]) throw std::runtime_error("Camera isolation failed");
            puts("Separate Scene/Game targets and resize OK");
        }
        {
            // Every slot needs an independent target, descriptor pool and staging lifetime.
            RenderTarget camera;
            camera.resize(32,32);
            Graphics::Handle images[Graphics::framesInFlight]{};
            uint32_t expected[Graphics::framesInFlight]{};
            for (unsigned i = 0; i < 12; ++i) {
                if (i == 6) Graphics::setVsync(true);
                if (i == 9) Graphics::setVsync(false);
                Graphics::beginFrame();
                auto slot = Graphics::frameSlot();
                if (slot >= Graphics::framesInFlight) throw std::runtime_error("Invalid frame slot");
                images[slot] = camera.texture();
                expected[slot] = 0xff000055 + i * 0x1900;
                auto color = Graphics::createTexture(1,1,&expected[slot]);
                camera.begin();
                for (int draw = 0; draw < 280; ++draw)
                    Graphics::draw(mesh,program,{false,false,false,false},matrices,{color});
                camera.end();
                Graphics::destroy(color);
                Graphics::present(nullptr);
            }
            Graphics::finishFrames();
            if (!images[0] || !images[1] || images[0] == images[1])
                throw std::runtime_error("Missing or shared in-flight target");
            for (unsigned i = 0; i < Graphics::framesInFlight; ++i)
                if (Graphics::readCenter(images[i]) != expected[i])
                    throw std::runtime_error("In-flight frame contents changed");
            // Empty cameras should clear stale geometry once for each in-flight image.
            for (unsigned i = 0; i < 2 * Graphics::framesInFlight; ++i) {
                Graphics::beginFrame();
                camera.begin(true);
                camera.end();
                Graphics::present(nullptr);
            }
            for (auto image : images) {
                const auto pixel = Graphics::readCenter(image);
                const auto detail = Graphics::hasImageDetail(image);
                // The exact halfway value may round to either adjacent UNORM value.
                if (detail || (pixel != 0xff808080 && pixel != 0xff7f7f7f))
                    throw std::runtime_error("Stale camera content after scene cleared");
            }
            puts("Frame rotation, upload lifetime, descriptor rollover and empty cameras OK");
        }
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
        Graphics::initUI();
        TextEditor editor;
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetText("void main(){}");
        for (int i = 0; i < 6; ++i) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) ImGui_ImplSDL3_ProcessEvent(&e);
            if (i == 3) Graphics::setVsync(true);
            Graphics::beginFrame();
            ImGui_ImplVulkan_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            ImGuizmo::BeginFrame();
            ImGui::DockSpaceOverViewport();
            ImGui::SetNextWindowSize({300,200});
            ImGui::Begin("Scene");
            ImGui::Image(Graphics::uiTexture(target), {64,64});
            editor.Render("GLSL");
            ImGui::End();
            ImGui::Render();
            Graphics::present(ImGui::GetDrawData());
        }
        if (!ImGui::GetDrawData()->TotalVtxCount) throw std::runtime_error("Empty UI");
        Graphics::shutdownUI();
        ImGui::DestroyContext();
        puts("SDL3, Vulkan ImGui, Scene image and shader editor OK");
        {
            // Exercise the same Shader, Material and MeshRenderer paths as an editor camera.
            auto path = std::filesystem::path(SDL_GetBasePath()) / ("lightsteam-" + std::to_string(GetCurrentProcessId()) + ".shader");
            auto file = path.string();
            auto cache = file + ".lssbin";
            if (std::filesystem::exists(path) || std::filesystem::exists(cache)) throw std::runtime_error("Shader test file exists");
            auto save = [&](const std::string& text) {
                std::ofstream source(file, std::ios::binary);
                source << text;
                if (!source) throw std::runtime_error("Shader test file write failed");
            };
            save(InEngineShaders::newShaderTextFile);
            Shader live(file.c_str(),"test");
            std::ofstream(cache,std::ios::binary) << live.GetBinary();
            Shader cached(file.c_str(),"cached",cache);
            if (!cached.LoadedCache() || live.GetBinary() != cached.GetBinary()) throw std::runtime_error("Cache mismatch");
            std::ofstream(cache,std::ios::binary) << "LSV1truncated";
            Shader recovered(file.c_str(), "recovered", cache);
            if (recovered.LoadedCache() || live.GetBinary() != recovered.GetBinary()) throw std::runtime_error("Shader cache recovery failed");
            Material material;
            material.SetShader(&live);
            auto first = live.ID;
            save("bad shader");
            try { live.Recompile(file.c_str(),"invalid"); } catch (const std::runtime_error&) {}
            if (live.ID != first) throw std::runtime_error("Invalid reload replaced the pipeline");
            auto source = InEngineShaders::newShaderTextFile;
            auto at = source.find("FragColor = texture");
            source.replace(at,source.find(';',at)-at,"FragColor = vec4(tint,1.0)");
            source.insert(source.find("out vec4 FragColor"), "uniform vec3 tint;\n");
            save(source);
            live.Recompile(file.c_str(),"reloaded");
            material.GetShader();
            for (auto u : material.uniforms)
                if (u->name == "tint") *static_cast<float3*>(u->value) = float3(0,1,0);
            Camera camera;
            camera.frustum.front = float3(0,0,-1);
            Meshe shape{};
            for (auto& vertex : vertices)
                shape.vertices.emplace_back(float3(vertex.position[0],vertex.position[1],-2),float3(0,0,1),float2(0,0));
            shape.indices = {0,1,2};
            MeshRenderer renderer(shape,false);
            Graphics::beginFrame();
            Graphics::beginTarget(target);
            renderer.LiteDraw(&material,float4x4::identity,&camera);
            Graphics::endTarget();
            Graphics::present(nullptr);
            if (Graphics::readCenter(target) != 0xff00ff00) throw std::runtime_error("Hot reload draw mismatch");
            std::filesystem::remove(path);
            std::filesystem::remove(cache);
            delete RenderProperties::Instance()->worldLight;
            RenderProperties::Delete();
            puts("Shader cache, failed/valid hot reload, material, camera and mesh OK");
        }
        Graphics::shutdown();
        SDL_DestroyWindow(window);
        SDL_Quit();
        return Graphics::validationErrors() != 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        Graphics::shutdown();
        SDL_Quit();
        return 1;
    }
}
