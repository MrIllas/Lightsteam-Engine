#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;
struct ImDrawData;

namespace Graphics {
using Handle = uint32_t; // Zero denotes an unbound resource. Handles are never native GPU pointers.

// Stable material file tags. Old .material files store these numeric values.
enum ValueType : uint32_t {
    Int = 0x1404, UInt = 0x1405, Float = 0x1406, Double = 0x140A,
    Vec2 = 0x8B50, Vec3 = 0x8B51, Vec4 = 0x8B52, Bool = 0x8B56,
    Mat4 = 0x8B5C, Sampler2D = 0x8B5E
};
struct Uniform {
    std::string name;
    ValueType type;
    uint32_t offset, size;
};
struct Program {
    std::vector<uint32_t> vertex, fragment;
    std::vector<Uniform> uniforms;
    uint32_t blockSize = 0, attributes = 0;
};
struct DrawOptions {
    bool lines, wireframe, depth, cull;
    bool blend = false;
};
struct VertexData {
    float position[3], normal[3], uv[2];
};
void initialize(SDL_Window*, bool validation, bool player = false);
void shutdown();
std::string deviceName();
std::string apiVersion();
int validationErrors();
bool validationEnabled();
void resize();
void setVsync(bool);
uint64_t frameCount();
inline constexpr uint32_t framesInFlight = 2;
uint32_t frameSlot();
void setRenderBenchmark();
void finishFrames();
enum class FrameStatus { Idle, Ready, Offscreen, Skipped, Fatal };
struct Frame {
    FrameStatus status = FrameStatus::Idle;
    uint32_t slot = framesInFlight;
    uint64_t serial = 0;
    bool recording() const { return status == FrameStatus::Ready || status == FrameStatus::Offscreen; }
};
[[nodiscard]] Frame beginFrame();
bool recording();
void present(Frame frame, ImDrawData*, Handle gameTarget = 0);
void initUI();
void shutdownUI();
Handle createMesh(const VertexData*, size_t, const uint32_t*, size_t);
void streamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices);
Handle createTexture(int width, int height, const void* rgba, bool nearest = false);
Handle createTarget(int width, int height);
void destroy(Handle);
uint64_t uiTexture(Handle);
uint32_t readCenter(Handle);
bool hasImageDetail(Handle);
std::vector<uint8_t> captureCamera(Handle, int& width, int& height);
std::vector<uint8_t> capturePanel(ImDrawData&, int width, int height);
bool isTexture(Handle);
void beginTarget(Handle, bool empty = false);
void endTarget();
Program compile(const std::string& vertex, const std::string& fragment);
struct ProgramRequirements {
    bool shaderFloat64;
    uint32_t uniformBlockBytes, sampledImages;
};
ProgramRequirements validateProgram(const Program&, bool allowDouble = true);
Handle createProgram(const Program&);
void draw(Handle mesh, Handle shader, DrawOptions, const std::vector<uint8_t>& data, const std::vector<Handle>& textures);
}
