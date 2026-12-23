#pragma once
#include "Shader.h"

// The parts of a .shader file, before its HLSL code is compiled.
struct ShaderSource
{
	std::string name;
	std::vector<ShaderProperty> properties;
	Graphics::RenderState state;
	std::string code;
	std::string vertexEntry, fragmentEntry;
	int codeLine = 1;
};

namespace ShaderFormat
{
	// Errors start with the path and line, in the same form as compiler messages.
	ShaderSource Parse(const std::string& text, const std::string& path);
}
