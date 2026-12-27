#pragma once
#include "Shader.h"
#include <filesystem>

// Compiles .shader files to SPIR-V with DXC. Only the editor contains it.
namespace ShaderCompiler
{
	// Editor and game export share the same built-in cache. Project shaders have
	// their own resource cache, and a cold compile is always available to tests.
	CompiledShader CompileEditor(const std::string& source, const std::string& path);
	CompiledShader CompileBuiltin(const std::string& source, const std::string& name, const std::filesystem::path& file);
	CompiledShader Compile(const std::string& source, const std::string& path);
}
