#pragma once
#include "Shader.h"

// Compiles .shader files to SPIR-V with DXC. Only the editor contains it.
namespace ShaderCompiler
{
	CompiledShader Compile(const std::string& source, const std::string& path);
}
