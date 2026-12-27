#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;
struct ImDrawData;

namespace Graphics
{
	using Handle = uint32_t; // Zero denotes an unbound resource. Handles are never native GPU pointers.

	// Uniform types that a material can fill. HLSL bool uniforms are stored as UInt.
	enum class FieldType : uint32_t
	{
		Float,
		Int,
		UInt,
		Float2,
		Float3,
		Float4,
		Matrix
	};
	struct Uniform
	{
		std::string name;
		FieldType type;
		uint32_t offset;
	};
	inline constexpr uint32_t unused = UINT32_MAX;
	struct TextureField
	{
		std::string name;
		uint32_t binding;
		uint32_t sampler = unused;
	};
	struct ProgramCode
	{
		std::vector<uint32_t> vertex, fragment;
		std::string vertexEntry, fragmentEntry;
	};
	// SPIR-V for both stages and the layout read from it. Set 0 holds the view,
	// set 1 the material and set 2 the object.
	struct Program : ProgramCode
	{
		std::vector<Uniform> uniforms;
		std::vector<TextureField> textures;
		uint32_t blockSize = 0;
		// Shader locations of POSITION, NORMAL and TEXCOORD0.
		std::array<uint32_t, 3> inputs{unused, unused, unused};
		bool usesView = false, usesObject = false;
	};
	// Check the code against the engine contract and read its layout.
	Program Reflect(ProgramCode code);
	inline constexpr uint32_t materialBlockBinding = 32;
	inline constexpr uint32_t maxTextures = 16;

	enum class BlendMode : uint32_t
	{
		Opaque,
		Alpha,
		Premultiplied,
		Additive,
		AlphaAdditive,
		Multiply
	};
	enum class CullMode : uint32_t
	{
		Off,
		Front,
		Back
	};
	struct RenderState
	{
		BlendMode blend = BlendMode::Opaque;
		CullMode cull = CullMode::Back;
		bool depthWrite = true;
		bool operator==(const RenderState&) const = default;
	};
	struct DrawOptions
	{
		RenderState state;
		bool depthTest = true;
		bool lines = false;
		bool surfaceOverlay = false;
		bool writeAlpha = false;
	};

	// These match the constant buffers in Lightsteam.hlsl.
	inline constexpr uint32_t maxLights = 32;
	struct LightData
	{
		float position[4];	// w is zero for directional lights.
		float direction[4]; // From the light into the scene.
		float color[4];		// Linear color times intensity. w is the range.
		float spot[4];		// Cone scale and offset.
	};
	struct ViewData
	{
		float view[16], projection[16], viewProjection[16];
		float time[4], cameraPosition[4], screen[4], ambient[4];
		uint32_t lightCount[4];
		LightData lights[maxLights];
	};
	struct ObjectData
	{
		float objectToWorld[16], worldToObject[16];
	};
	struct TextureBinding
	{
		Handle texture = 0;
		bool linear = false; // Read the stored values without sRGB conversion.
	};
	// Uniform memory and descriptors that stay valid for the frame that created them.
	struct MaterialBinding
	{
		uint64_t frame = 0, set = 0;
		uint32_t offset = 0;
		Handle program = 0;
	};
	struct VertexData
	{
		float position[3], normal[3], uv[2];
	};
	void Initialize(SDL_Window*, bool validation, bool player = false);
	void Shutdown();
	std::string DeviceName();
	std::string ApiVersion();
	int ValidationErrors();
	bool ValidationEnabled();
	void Resize();
	void SetVsync(bool);
	uint64_t FrameCount();
	inline constexpr uint32_t framesInFlight = 2;
	uint32_t FrameSlot();
	void SetRenderBenchmark();
	void FinishFrames();
	enum class FrameStatus
	{
		Idle,
		Ready,
		Offscreen,
		Skipped,
		Fatal
	};
	struct Frame
	{
		FrameStatus status = FrameStatus::Idle;
		uint32_t slot = framesInFlight;
		uint64_t serial = 0;
		bool Recording() const { return status == FrameStatus::Ready || status == FrameStatus::Offscreen; }
	};
	[[nodiscard]] Frame BeginFrame();
	bool Recording();
	void Present(Frame frame, ImDrawData*, Handle gameTarget = 0);
	void InitUI();
	void ShutdownUI();
	Handle CreateMesh(const VertexData*, size_t, const uint32_t*, size_t);
	void StreamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices = {});
	Handle CreateTexture(int width, int height, const void* rgba, bool nearest = false);
	Handle CreateTarget(int width, int height, bool nearest = false, bool clamp = false);
	Handle CloneTarget(Handle source);
	void Destroy(Handle);
	uint64_t UiTexture(Handle);
	uint32_t ReadCenter(Handle);
	bool HasImageDetail(Handle);
	std::vector<uint8_t> CaptureCamera(Handle, int& width, int& height);
	std::vector<uint8_t> CapturePanel(ImDrawData&, int width, int height);
	bool IsTexture(Handle);
	void BeginTarget(Handle, bool empty = false);
	void EndTarget();
	void Viewport(int x, int y, int width, int height, const float* clearColor, bool clearDepth);
	struct DrawCounts
	{
		uint64_t calls = 0, triangles = 0;
	};
	DrawCounts Counts();
	Handle CreateProgram(const Program&);
	// Every draw in the current target uses the last view.
	void SetView(const ViewData&);
	MaterialBinding BindMaterial(Handle program, const std::vector<uint8_t>& data, const std::vector<TextureBinding>& textures);
	bool IsBound(const MaterialBinding&);
	void Draw(Handle mesh, Handle program, const DrawOptions&, const MaterialBinding&, const ObjectData* object = nullptr);
}
