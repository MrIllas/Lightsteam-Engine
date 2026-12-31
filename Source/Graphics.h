#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "PostSettings.h"
#include "TextureSampling.h"

struct SDL_Window;
struct ImDrawData;
class Material;
struct ExposureHistory;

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
		// A generator has a compute entry point in place of both graphics stages.
		std::vector<uint32_t> generator;
		std::vector<Uniform> uniforms;
		std::vector<TextureField> textures;
		uint32_t blockSize = 0;
		// POSITION, NORMAL, TEXCOORD0, TANGENT, COLOR0, TEXCOORD1 and PREVIOUSPOSITION.
		std::array<uint32_t, 7> inputs{unused, unused, unused, unused, unused, unused, unused};
		bool usesView = false, usesObject = false;
		bool specializesLighting = false;
		bool readsOpaqueColor = false, readsOpaqueDepth = false, readsHierarchy = false;
		bool instanced = false;
		bool raySurface = false;
	};
	// Check the code against the engine contract and read its layout.
	Program Reflect(ProgramCode code);
	Program ReflectRaySurface(ProgramCode code);
	Program ReflectGenerator(std::vector<uint32_t> code);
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
	struct LightmapBinding
	{
		Handle atlas = 0;
		Handle coordinates = 0;
		bool operator==(const LightmapBinding&) const = default;
	};
	struct DrawOptions
	{
		RenderState state;
		bool depthTest = true;
		bool lines = false;
		bool surfaceOverlay = false;
		bool writeAlpha = false;
		bool mirrored = false;
		uint32_t instances = 1;
		LightmapBinding lightmap;
		bool depthEqual = false;
		Handle previousGeometry = 0;
		bool maskColor = false;
	};

	// These match the constant buffers in Lightsteam.hlsl.
	inline constexpr uint32_t maxLights = 32;
	inline constexpr int shadowTiles = 28;
	struct LightData
	{
		float position[4];	// w is zero for directional lights.
		float direction[4]; // From the light into the scene.
		float color[4];		// Linear color times intensity. w is the range.
		float spot[4];		// Cone scale and offset.
	};
	inline constexpr int irradianceCount = 5 * 4 * 5;
	inline constexpr int detailVolumeCount = 2;
	inline constexpr int detailProbeCount = 3 * 3 * 3;
	inline constexpr int irradianceCapacity = irradianceCount + detailVolumeCount * detailProbeCount;
	inline constexpr int fogVolumeCount = 4;
	struct IrradianceProbe
	{
		float light[4]{}; // Bounced radiance, one plus sky visibility. Zero means no sample.
		float positive[4]{}, negative[4]{}; // Axial visibility, in grid cells.
		uint32_t direction[4]{}; // First-order directional coefficients for RGB and sky.
	};
	struct LocalFog
	{
		float centerDensity[4]{}, extentsFade[4]{}, color[4]{};
	};
	struct ViewData
	{
		float view[16], projection[16], viewProjection[16];
		float time[4], cameraPosition[4], screen[4], ambient[4];
		uint32_t lightCount[4];
		LightData lights[maxLights];
		float style[4], grid[4], raster[4];
		float shadowVP[shadowTiles][16];
		float shadowSettings[shadowTiles][4];
		float shadowRect[shadowTiles][4];
		float shadowControl[shadowTiles][4];
		float shadow[4];
		float environment[4];
		float revealControl[4], reveal[8][4];
		float probeCenter[2][4], probeExtents[2][4];
		float fog[4], fogColor[4], occlusion[4], sceneInputs[4];
		float detail[4]{}, contactRay[4]{};
		uint32_t rayLights[4]{};
		float raySettings[4]{}; // Trace width, height, diffuse and reflection weights
		float probeProjection[2][16]{}, probePlane[2][4]{};
		float environmentTint[4] = {1, 1, 1, 1};
		float worldSun[4]{}, worldRadiance[4]{}, worldSky[4]{}, worldFog[4]{};
		float cloudLayer[4]{};
		LocalFog localFog[fogVolumeCount]{};
		float giGrid[4]{}, giVolumes[detailVolumeCount][4]{};
		IrradianceProbe giProbes[irradianceCapacity]{};
		float skyIrradiance[7][4]{}; // RGB linear, quadratic and x*x - y*y coefficients.
	};
	struct ObjectData
	{
		float objectToWorld[16], worldToObject[16];
		float previousMVP[16]{}, settings[4]{};
		float lightmapST[4]{};
		float indirect[4]{}; // RGB probe or lightmap gain. w = 0 sky, 1 probe, -1 UV0, -2 UV1, -3 dedicated UVs.
	};
	inline constexpr uint32_t maxInstances = 64;
	struct InstanceData
	{
		ObjectData object;
		float tint[4]{0, 0, 0, -1};
	};
	static_assert(sizeof(InstanceData) == 256);
	struct TextureBinding
	{
		Handle texture = 0;
		bool linear = false; // Read the stored values without sRGB conversion.
		bool depth = false;
		TextureSampling sampling;
		bool filteredClamp = false;
	};
	using ReflectionMaps = std::array<TextureBinding, 2>;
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
		float tangent[4]{};
		float color[4]{1, 1, 1, 1};
		float uv1[2]{};
	};
	void Initialize(SDL_Window*, bool validation, bool player = false, uint64_t initialFrame = 0);
	void Shutdown();
	std::string DeviceName();
	uint64_t AvailableDeviceBytes();
	std::string ApiVersion();
	int ValidationErrors();
	bool ValidationEnabled();
	bool RayQueriesSupported();
	void Resize();
	void SetVsync(bool);
	uint64_t FrameCount();
	// Names are string literals. Results arrive after the ordinary flight fence, in milliseconds.
	class GpuTimer
	{
	public:
		explicit GpuTimer(const char* name);
		GpuTimer(const GpuTimer&) = delete;
		GpuTimer& operator=(const GpuTimer&) = delete;
		~GpuTimer();

	private:
		const char* name;
		uint32_t start = unused;
	};

	float GpuMilliseconds(const char* name);
	inline constexpr uint32_t framesInFlight = 2;
	uint32_t FrameSlot();
	void FinishFrames();
	enum class FrameStatus
	{
		Idle,
		Ready,
		Skipped,
		Fatal
	};
	struct Frame
	{
		FrameStatus status = FrameStatus::Idle;
		uint32_t slot = framesInFlight;
		uint64_t serial = 0;
		bool inspection = false;
		bool Recording() const { return status == FrameStatus::Ready; }
	};
	[[nodiscard]] Frame BeginFrame(bool inspection = false);
	bool Recording();
	bool BetweenFrames();
	bool Inspecting();
	void Present(Frame frame, ImDrawData*, Handle gameTarget = 0);
	void InitUI();
	void ShutdownUI();
	Handle CreateMesh(const VertexData*, size_t, const uint32_t*, size_t);
	Handle CreateLightmapCoordinates(std::span<const float> coordinates);
	void StreamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices = {});
	void ReduceMip(const uint8_t* src, uint8_t* dst, int width, int height, bool linear);
	Handle CreateTexture(int width, int height, const void* rgba, bool nearest = false, bool mipmaps = false,
		bool linear = false, bool suppliedMipChain = false);
	Handle CreateTarget(int width, int height, bool nearest = false, bool clamp = false);
	std::vector<uint8_t> CaptureTarget(Handle source);
	void RestoreTarget(Handle target, std::span<const uint8_t> rgba);
	Handle CreateRadianceTarget(int width, int height);
	std::vector<float> CaptureRadiance(Handle target);
	Handle CreateGeneratedTarget(int width, int height, bool nearest = false, bool clamp = false);
	bool GenerateTexture(Handle program, Handle target, float time, float parameter);
	void Destroy(Handle);
	uint64_t UiTexture(Handle);
	std::vector<uint8_t> CaptureCamera(Handle, int& width, int& height);
	std::vector<uint8_t> CapturePanel(ImDrawData&, int width, int height);
	bool IsTexture(Handle);
	void BeginTarget(Handle, bool empty = false);
	void EndTarget();
	Handle ScreenTriangle();
	int BeginLayer(int width, int height, int requested = 1);
	void AbortLayer();
	bool BeginShadow(int size, bool preserve = false);
	void EndShadow();
	void SetWriteCoverage(bool enabled);
	struct MotionStream
	{
		Handle current = 0;
		Handle previous = 0;
	};
	struct CameraFinish
	{
		TextureBinding lut;
		float nearClip = .1f, farClip = 500;
		bool orthographic = false;
		bool temporal = false, historyValid = false;
		float jitterX = 0, jitterY = 0;
		float preExposure = 1, previousScale = 1;
		bool displayFxaa = false;
		// Keep the finished picture open as a layer on the same grid. Later cameras draw over it.
		bool reopen = false;
		Handle vectors = 0, previous = 0, output = 0;
		bool lutActive = false, focusActive = false;
		float skyReprojection[3][4]{};
	};
	// Full-screen materials that draw over the finished picture, and the view that they read.
	struct FinalEffects
	{
		std::span<const std::shared_ptr<Material>> materials;
		const ViewData* view = nullptr;
	};
	Handle BeginMotion(int outputWidth, int outputHeight);
	void EndMotion(std::span<MotionStream*> streams);
	void EndLayer(int x, int y, int width, int height, const float* crop,
		bool opaque = true, bool fxaa = false, const PostSettings& post = {},
		std::span<const std::shared_ptr<Material>> effects = {}, const ViewData* view = nullptr, ExposureHistory* metering = nullptr, CameraFinish* finish = nullptr,
		const FinalEffects& finalEffects = {});
	void Viewport(int x, int y, int width, int height, const float* clearColor, bool clearDepth);
	struct DrawCounts
	{
		uint64_t calls = 0, triangles = 0;
	};
	DrawCounts Counts();
	Handle CreateProgram(const Program&);
	struct SceneInputs
	{
		Handle color = 0, depth = 0, occlusion = 0, hierarchy = 0, rays = 0;
	};
	// Every draw in the current target uses the last view. Reuse clusters only
	// when rebinding probes within the same camera draw and viewport.
	void SetView(const ViewData&, const std::vector<uint32_t>& clusters = {}, TextureBinding environment = {},
		const ReflectionMaps& reflections = {}, SceneInputs inputs = {}, bool reuseClusters = false);
	MaterialBinding BindMaterial(Handle program, const std::vector<uint8_t>& data, const std::vector<TextureBinding>& textures);
	bool IsBound(const MaterialBinding&);
	void Draw(Handle mesh, Handle program, const DrawOptions&, const MaterialBinding&,
		const ObjectData* object = nullptr, const InstanceData* instances = nullptr);
}
