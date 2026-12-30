#pragma once
#include "Graphics.h"
#include "ShaderValue.h"
#include <functional>
#include <map>
#include <optional>
#include <span>

enum class ShaderFeature : uint32_t
{
	Decal,
	Refraction,
	Subsurface,
	InstanceColor,
	StaticCoverage,
	ReflectionReplay,
	MaterialRoughness,
	VertexColor
};

struct ShaderFeatures
{
	uint32_t mask = 0;
	static std::span<const char* const> Names();
	bool Has(ShaderFeature feature) const;
	std::vector<std::string> List() const;
};

enum class ShaderPass
{
	Forward,
	Depth,
	Shadow,
	Motion,
	Selection,
	Capture,
	Instanced,
	RaySurface
};

// The result of compiling one .shader file. Player packages carry only this data.
struct CompiledShader
{
	std::string name;
	std::vector<ShaderProperty> properties;
	Graphics::RenderState state;
	ShaderFeatures features;
	Graphics::Program program;
	std::map<ShaderPass, Graphics::Program> passes;
	std::map<std::string, std::string> includes;
	// A negative value means vertex deformation without a declared bound.
	float boundsPadding = 0;
};

class Shader
{
public:
	static constexpr const char* lit = "Lightsteam/Lit";
	static constexpr const char* unlit = "Lightsteam/Unlit";
	static constexpr const char* pbr = "Lightsteam/PBR";
	static constexpr const char* layeredPbr = "Lightsteam/Layered PBR";
	static constexpr const char* glass = "Lightsteam/Glass";
	static constexpr const char* cel = "Lightsteam/Cel";
	static constexpr const char* decal = "Lightsteam/Decal";
	static constexpr const char* flat = "Lightsteam/Flat";
	static constexpr const char* vertexLit = "Lightsteam/VertexLit";
	static constexpr const char* matCap = "Lightsteam/MatCap";
	static constexpr const char* resolve = "Lightsteam/Resolve";
	static constexpr const char* temporal = "Lightsteam/Temporal";
	static constexpr const char* bloom = "Lightsteam/Bloom";
	static constexpr const char* depthRange = "Lightsteam/Depth Range";
	static constexpr const char* occlusion = "Lightsteam/Occlusion";
	static constexpr const char* shadow = "Lightsteam/Shadow";
	static constexpr const char* splat = "Lightsteam/TexelSplat";
	static constexpr const char* error = "Lightsteam/Error";
	static constexpr const char* gizmos = "Lightsteam/Gizmos";
	static constexpr const char* skybox = "Lightsteam/Skybox";
	static constexpr const char* volume = "Lightsteam/Volume";
	static constexpr const char* debug = "Lightsteam/Debug";
	static constexpr const char* grid = "Lightsteam/Grid";
	static constexpr const char* selection = "Lightsteam/Selection";
	static constexpr const char* outline = "Lightsteam/Outline";
	static constexpr const char* ui = "Lightsteam/UI";

	// The ID is an asset UUID, or the name of a built-in shader.
	Shader(CompiledShader compiled, std::string id);
	~Shader();
	Shader(const Shader&) = delete;
	Shader& operator=(const Shader&) = delete;

	// Swap in a new program. A failure keeps the working one.
	void Replace(CompiledShader next);

	const std::string& Id() const { return id; }
	const std::string& Name() const { return compiled.name; }
	const std::vector<ShaderProperty>& Properties() const { return compiled.properties; }
	const ShaderProperty* FindProperty(const std::string& name) const;
	const ShaderProperty* FindSemantic(std::string_view semantic) const;
	const ShaderFeatures& Features() const { return compiled.features; }
	bool Uses(const std::string& name) const;
	const Graphics::RenderState& State() const { return compiled.state; }
	float BoundsPadding() const { return compiled.boundsPadding; }
	const Graphics::Program& Program() const { return compiled.program; }
	bool IsGenerator() const { return !compiled.program.generator.empty(); }
	Graphics::Handle Handle() const { return handle; }
	bool HasPass(ShaderPass pass) const;
	const Graphics::Program& PassProgram(ShaderPass pass) const;
	Graphics::Handle PassHandle(ShaderPass pass) const;
	const std::map<std::string, std::string>& Includes() const { return compiled.includes; }
	uint64_t Revision() const { return revision; }

	// The editor supplies the compiler. Players only decode compiled shaders.
	using Compiler = CompiledShader (*)(const std::string& source, const std::string& path);
	static void SetCompiler(Compiler compiler);
	static CompiledShader Compile(const std::string& source, const std::string& path);
	// Moving a shader can change what its relative includes resolve to.
	// Player packages leave the source text and path empty.
	static std::string Encode(const CompiledShader& shader, const std::string& source = {}, const std::string& path = {});
	static CompiledShader Decode(const std::string& bytes);
	static std::optional<CompiledShader> DecodeCache(const std::string& bytes, const std::string& source, const std::string& path = {});
	using IncludeAccess = std::function<bool(const std::string&)>;
	static std::string ReadInclude(const std::string& path, const IncludeAccess& canRead = {});

private:
	std::string id;
	CompiledShader compiled;
	Graphics::Handle handle = 0;
	mutable std::map<ShaderPass, Graphics::Handle> passHandles;
	uint64_t revision = 1;
};
