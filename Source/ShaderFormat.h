#pragma once
#include "Shader.h"

// The parts of a .shader file, before its HLSL code is compiled.
struct ShaderSource
{
	std::string name;
	std::vector<ShaderProperty> properties;
	Graphics::RenderState state;
	ShaderFeatures features;
	std::string code;
	std::string vertexEntry, fragmentEntry;
	std::string surfaceEntry, deformEntry, raySurfaceEntry;
	std::optional<float> boundsPadding;
	std::string generatorEntry;
	std::map<ShaderPass, std::string> passEntries;
	bool extended = false;
	int codeLine = 1;
	int meshLine = 0, raySurfaceLine = 0, vertexLine = 0, fragmentLine = 0;
	int surfaceLine = 0, deformLine = 0, generatorLine = 0;
};

namespace ShaderFormat
{
	// Errors start with the path and line, in the same form as compiler messages.
	ShaderSource Parse(const std::string& text, const std::string& path);
}
