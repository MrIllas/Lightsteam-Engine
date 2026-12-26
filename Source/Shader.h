#pragma once
#include "Graphics.h"
#include "ShaderValue.h"
#include <optional>

// The result of compiling one .shader file. Player packages carry only this data.
struct CompiledShader
{
	std::string name;
	std::vector<ShaderProperty> properties;
	Graphics::RenderState state;
	Graphics::Program program;
};

class Shader
{
public:
	static constexpr const char* lit = "Lightsteam/Lit";
	static constexpr const char* unlit = "Lightsteam/Unlit";
	static constexpr const char* error = "Lightsteam/Error";
	static constexpr const char* gizmos = "Lightsteam/Gizmos";
	static constexpr const char* skybox = "Lightsteam/Skybox";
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
	bool Uses(const std::string& name) const;
	const Graphics::RenderState& State() const { return compiled.state; }
	const Graphics::Program& Program() const { return compiled.program; }
	Graphics::Handle Handle() const { return handle; }
	uint64_t Revision() const { return revision; }

	// The editor supplies the compiler. Players only decode compiled shaders.
	using Compiler = CompiledShader (*)(const std::string& source, const std::string& path);
	static void SetCompiler(Compiler compiler);
	static CompiledShader Compile(const std::string& source, const std::string& path);
	// The source text identifies a stale editor cache. Packages leave it empty.
	static std::string Encode(const CompiledShader& shader, const std::string& source = {});
	static CompiledShader Decode(const std::string& bytes);
	static std::optional<CompiledShader> DecodeCache(const std::string& bytes, const std::string& source);

private:
	std::string id;
	CompiledShader compiled;
	Graphics::Handle handle = 0;
	uint64_t revision = 1;
};
