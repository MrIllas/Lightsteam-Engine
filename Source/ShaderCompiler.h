#pragma once
#include "Shader.h"
#include "RenderProfile.h"
#include <optional>
#include <filesystem>

// Compiles .shader files to SPIR-V with DXC. Only the editor contains it.
namespace ShaderCompiler
{
	// Project shaders use the running pipeline. Internal editor programs support all views.
	CompiledShader CompileEditor(const std::string& source, const std::string& path);
	CompiledShader CompileForPlayer(
		const std::string& source, const std::string& path, GraphicsPipeline pipeline, const Shader::IncludeAccess& canRead = {});
	CompiledShader CompileBuiltin(
		const std::string& source, const std::string& name, const std::filesystem::path& file, std::optional<GraphicsPipeline> target = {});
	CompiledShader Compile(const std::string& source, const std::string& path, std::optional<GraphicsPipeline> target = {},
		const Shader::IncludeAccess& canRead = {});
}
