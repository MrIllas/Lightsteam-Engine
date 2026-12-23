#include "PlayerAPI.h"
#include "Application.h"
#include "ComponentCamera.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Gizmos/Gizmos.h"
#include "Graphics.h"
#include "ModuleInput.h"
#include "ModuleRenderer3D.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ScriptRuntime.h"
#include "imgui.h"
#include <algorithm>
#include <optional>

namespace PlayerAPI {
namespace {
using Json = nlohmann::ordered_json;
GameConfig config;
bool quitRequested = false;
std::optional<bool> savedVsync;

struct Viewport {
    SDL_WindowID window = 0;
    SDL_Rect image{};
    SDL_Rect clip{};
};
Viewport gameView;

struct Line {
    float3 from, to;
    float4 color;
    float end;
    bool depth;
    bool fresh = true;
};
std::vector<Line> lines;

enum class Lock { None, Locked, Confined };
struct {
    bool visible = true;
    Lock mode = Lock::None;
    SDL_WindowID appliedTo = 0;
    bool noCursorChange = false;
} cursor;

Viewport viewport(const Application& app)
{
    if (app.editor && gameView.image.w > 0) return gameView;
    Viewport view;
    view.image = {0, 0, std::clamp(config.width,320,16384), std::clamp(config.height,180,16384)};
    if (app.game) {
        auto* window = NativeWindowProperties::Instance()->window;
        view.window = SDL_GetWindowID(window);
        int w = 0, h = 0;
        if (SDL_GetWindowSize(window, &w, &h) && w > 0 && h > 0) {
            view.image.w = w;
            view.image.h = h;
        }
    }
    view.clip = view.image;
    return view;
}

bool focused(SDL_Window* window)
{
    return window && window == SDL_GetKeyboardFocus() &&
        !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
}

bool overGame(const Application& app, SDL_Window* window, const SDL_Rect& clip)
{
    SDL_Point mouse{int(std::floor(app.input->GetMouseX())), int(std::floor(app.input->GetMouseY()))};
    return window && window == SDL_GetMouseFocus() && SDL_PointInRect(&mouse,&clip);
}

void releaseCursor()
{
    if (!cursor.appliedTo) return;
    if (auto* window = SDL_GetWindowFromID(cursor.appliedTo)) {
        SDL_SetWindowRelativeMouseMode(window, false);
        SDL_SetWindowMouseRect(window, nullptr);
    }
    if (ImGui::GetCurrentContext() && !cursor.noCursorChange)
        ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    SDL_ShowCursor();
    cursor.appliedTo = 0;
}

void updateCursor(const Application& app)
{
    if (!app.game && !app.editor) return;
    if (app.editor && app.input->GetKey(SDL_SCANCODE_ESCAPE) == KEY_DOWN) {
        cursor.visible = true;
        cursor.mode = Lock::None;
    }
    if ((cursor.visible && cursor.mode == Lock::None) || GameTime::IsPaused() || GameTime::IsStopped() ||
        (app.editor && (!Scripts::gameFocused || !ImGui::GetCurrentContext() || ImGui::GetIO().WantTextInput))) {
        releaseCursor();
        return;
    }
    auto view = viewport(app);
    auto* window = view.window ? SDL_GetWindowFromID(view.window) : nullptr;
    if (!focused(window) || SDL_RectEmpty(&view.clip) ||
        (cursor.mode == Lock::None && !overGame(app,window,view.clip))) {
        releaseCursor();
        return;
    }
    if (cursor.appliedTo != view.window) releaseCursor();
    if (!cursor.appliedTo) {
        cursor.appliedTo = view.window;
        cursor.noCursorChange = ImGui::GetCurrentContext() && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange);
    }
    if (ImGui::GetCurrentContext()) ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    bool locked = cursor.mode == Lock::Locked;
    if (SDL_GetWindowRelativeMouseMode(window) != locked) SDL_SetWindowRelativeMouseMode(window, locked);
    auto current = SDL_GetWindowMouseRect(window);
    if (cursor.mode == Lock::Confined) {
        if (!current || !SDL_RectsEqual(current, &view.clip)) SDL_SetWindowMouseRect(window, &view.clip);
    } else if (current) SDL_SetWindowMouseRect(window, nullptr);
    if (locked || !cursor.visible) SDL_HideCursor();
    else SDL_ShowCursor();
}

Json pointer(const Application& app, bool input, bool motion)
{
    auto view = viewport(app);
    auto window = view.window ? SDL_GetWindowFromID(view.window) : nullptr;
    input = input && focused(window) && (SDL_GetWindowRelativeMouseMode(window) || overGame(app,window,view.clip));
    if (motion)
        return {{"X",input ? app.input->GetMouseXMotion() : 0.f},{"Y",input ? app.input->GetMouseYMotion() : 0.f}};
    if (!input) return {{"X",-1},{"Y",-1}};
    if (SDL_GetWindowRelativeMouseMode(window)) return {{"X",view.image.w*.5f},{"Y",view.image.h*.5f}};
    return {{"X",app.input->GetMouseX() - view.image.x},{"Y",app.input->GetMouseY() - view.image.y}};
}

Json xyz(float3 p) { return {{"X",p.x},{"Y",p.y},{"Z",p.z}}; }
float3 vec(const Json& a, int i=0) { return {a.at(i),a.at(i+1),a.at(i+2)}; }
Json matrix(const float4x4& m)
{
    Json result = Json::array();
    for (auto& row : m.v) for (float value : row) result.push_back(value);
    return result;
}

bool worldToScreen(const Frustum& f,const SDL_Rect& view,float3& point)
{
    auto relative=point-f.pos;
    float depth=f.front.Dot(relative);
    if (fabsf(depth)<1e-7f) return false;
    float x=f.WorldRight().Dot(relative)/(depth*tanf(f.horizontalFov*.5f));
    float y=f.up.Dot(relative)/(depth*tanf(f.verticalFov*.5f));
    point={(x+1)*.5f*view.w,(1-y)*.5f*view.h,depth};
    return true;
}

Json projection(GameObject* owner, const std::string& key, const Json& value, const SDL_Rect& view)
{
    auto* c = owner ? owner->GetComponent<ComponentCamera>(CAMERA) : nullptr;
    if (!c) throw std::runtime_error("Camera required");
    c->SyncTransform();
    auto* views=CameraProperties::Instance();
    const bool frozen=c->token==views->boundToken && key!="near" && key!="far";
    auto& camera = frozen?views->gameView:c->camera;
    auto& f = camera.frustum;
    float aspect = float(view.w) / view.h;
    if (!frozen) camera.SetAspectRatio(aspect);
    if (key == "near" || key == "far") {
        if (!value.is_null()) {
            if (GameTime::IsStopped()) throw std::runtime_error("Clip planes can only change in Play");
            auto d = value.get<float>();
            if (!std::isfinite(d) || (key == "near" ? !(d > 0 && d < f.farPlaneDistance) : !(d > f.nearPlaneDistance)))
                throw std::runtime_error("Camera requires 0 < NearClipPlane < FarClipPlane");
            (key == "near" ? f.nearPlaneDistance : f.farPlaneDistance) = d;
        }
        return key == "near" ? f.nearPlaneDistance : f.farPlaneDistance;
    }
    if (key == "aspect") return aspect;
    if (key == "forward") return xyz(f.front);
    if (key == "view") return matrix(f.ViewMatrix());
    if (key == "projection") return matrix(f.ProjectionMatrix());
    if (key == "visible") {
        float3 lo = vec(value), hi = vec(value,3);
        if (lo.x > hi.x || lo.y > hi.y || lo.z > hi.z) throw std::runtime_error("Negative bounds size");
        AABB box(lo, hi);
        return camera.ContainsBBox(box);
    }
    if (key == "worldToScreen") {
        auto p=vec(value);
        if (!worldToScreen(f,view,p)) throw std::runtime_error("Point lies on the camera plane");
        return xyz(p);
    }
    float halfWidth = tanf(f.horizontalFov*.5f), halfHeight = tanf(f.verticalFov*.5f);
    float2 ndc(2*value.at(0).get<float>()/view.w-1, 1-2*value.at(1).get<float>()/view.h);
    auto offset = f.front + f.WorldRight()*(ndc.x*halfWidth) + f.up*(ndc.y*halfHeight);
    if (key == "ray") return Json::array({xyz(f.pos + offset*f.nearPlaneDistance),xyz(offset.Normalized())});
    if (key == "screenToWorld") return xyz(f.pos + offset*value.at(2).get<float>());
    throw std::runtime_error("Unknown camera operation");
}

void setResolution(SDL_Window* window, const Json& value)
{
    int w = value.at(0), h = value.at(1);
    if (w < 320 || w > 16384 || h < 180 || h > 16384)
        throw std::runtime_error("Resolution must be between 320 x 180 and 16384 x 16384.");
    if (value.at(2).get<bool>()) {
        SDL_DisplayMode mode{};
        if (!SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window),w,h,0,true,&mode) ||
            !SDL_SetWindowFullscreenMode(window,&mode) || !SDL_SetWindowFullscreen(window,true))
            throw std::runtime_error(SDL_GetError());
    } else if (!SDL_SetWindowFullscreen(window,false) || !SDL_SetWindowSize(window,w,h)) {
        throw std::runtime_error(SDL_GetError());
    }
}
}

int project(const Application& app,GameObject* owner,const char* token,int length,float* point)
{
    auto camera=owner ? owner->GetComponent<ComponentCamera>(CAMERA) : nullptr;
    if (!camera || camera->uuid!=std::string_view(token,length)) return 0;
    camera->SyncTransform();
    auto view=viewport(app).image;
    camera->camera.SetAspectRatio(float(view.w)/view.h);
    float3 p(point[0],point[1],point[2]);
    auto* views=CameraProperties::Instance();
    auto& f=camera->token==views->boundToken?views->gameView.frustum:camera->camera.frustum;
    if (!worldToScreen(f,view,p)) return -1;
    point[0]=p.x; point[1]=p.y; point[2]=p.z;
    return 1;
}

void screenSize(const Application& app, int& width, int& height)
{
    auto image = viewport(app).image;
    width = image.w;
    height = image.h;
}

void configure(const GameConfig& game) { config = game; }
const GameConfig& settings() { return config; }

void setGameViewport(float x, float y, float width, float height)
{
    auto* platform = ImGui::GetWindowViewport();
    gameView.window = SDL_WindowID(reinterpret_cast<uintptr_t>(platform->PlatformHandle));
    gameView.image = {int(x-platform->Pos.x),int(y-platform->Pos.y),int(width),int(height)};
    auto* draw = ImGui::GetWindowDrawList();
    auto lo = draw->GetClipRectMin(), hi = draw->GetClipRectMax();
    SDL_Rect clip{int(lo.x-platform->Pos.x),int(lo.y-platform->Pos.y),int(hi.x-lo.x),int(hi.y-lo.y)};
    SDL_GetRectIntersection(&gameView.image,&clip,&gameView.clip);
}

void preUpdate(Application& app)
{
    if (quitRequested && app.editor && app.scene->Playing()) app.scene->Stop();
    updateCursor(app);
}

void beginFrame()
{
    auto elapsed = GameTime::GetGameTimeSinceStart();
    std::erase_if(lines,[&](const Line& line){ return !line.fresh && line.end <= elapsed; });
    for (auto& line : lines) line.fresh = false;
}

void drawDebugLines()
{
    if (lines.empty()) return;
    for (auto& line : lines) {
        Gizmos::Color = line.color;
        Gizmos::DepthTest = line.depth;
        Gizmos::DrawLine(line.from,line.to);
        line.fresh = false;
    }
    Gizmos::Reset();
}

void sceneChanged() { lines.clear(); }
void reset()
{
    quitRequested = false;
    releaseCursor();
    cursor = {};
    if (savedVsync) {
        RenderProperties::Instance()->vsync = *savedVsync;
        Graphics::setVsync(*savedVsync);
        savedVsync.reset();
    }
}

bool process(const Json& r, Json& result, Application& app, GameObject* owner, bool input)
{
    const auto& op = r.at("op");
    const auto& key = r.at("key").get_ref<const std::string&>();
    const auto& value = r.at("value");
    bool set = !value.is_null();
    if (op == "pointer" || op == "motion") result = pointer(app,input,op=="motion");
    else if (op == "projection") result = projection(owner,key,value,viewport(app).image);
    else if (op != "player") return false;
    else if (key == "frame") result = int(GameTime::GetFrameCount());
    else if (key == "paused") result = GameTime::IsPaused();
    else if (key == "editor") result = !app.game;
    else if (key == "playing") result = !GameTime::IsStopped();
    else if (key == "product") result = config.product;
    else if (key == "version") result = config.version;
    else if (key == "width") result = viewport(app).image.w;
    else if (key == "height") result = viewport(app).image.h;
    else if (key == "device") result = Graphics::deviceName();
    else if (key == "api") result = Graphics::apiVersion();
    else if (key == "quit") {
        if (app.game) app.StopEngine();
        else if (app.editor && app.scene->Playing()) quitRequested = true;
        result = true;
    } else if (key == "fullscreen" || key == "resolution") {
        result = false;
        if (!app.game) return true;
        auto window = NativeWindowProperties::Instance()->window;
        if (key == "resolution") setResolution(window,value);
        else if (set && !SDL_SetWindowFullscreen(window,value.get<bool>())) throw std::runtime_error(SDL_GetError());
        result = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
    } else if (key == "vsync") {
        if (!app.editor && !app.game) { result = false; return true; }
        auto props = RenderProperties::Instance();
        if (set) {
            if (app.editor && !savedVsync) savedVsync = props->vsync;
            props->vsync = value.get<bool>();
            props->ToggleVsync();
        }
        result = props->vsync;
    } else if (key == "cursor" || key == "lock") {
        if (set) {
            if (key == "cursor") cursor.visible = value.get<bool>();
            else {
                int mode = value.get<int>();
                if (mode < 0 || mode > int(Lock::Confined)) throw std::runtime_error("Invalid cursor lock mode");
                cursor.mode = Lock(mode);
            }
            updateCursor(app);
        }
        if (key == "cursor") result = cursor.visible;
        else result = int(cursor.mode);
    } else if (key == "line") {
        if (app.editor) {
            auto end = GameTime::GetGameTimeSinceStart() + std::max(0.f,value.at(10).get<float>());
            lines.push_back({vec(value),vec(value,3),float4(vec(value,6),value.at(9).get<float>()),end,value.at(11).get<bool>()});
        }
        result = true;
    } else return false;
    return true;
}
}
