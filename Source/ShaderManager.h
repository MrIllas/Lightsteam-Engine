#pragma once

#include "Shader.h"
#include "ResourceShader.h"

#define BASE_SHADER_KEY "BASE SHADER"

namespace ShaderManager
{
	inline constexpr uint32_t VulkanFormat = 0x4c535631;
	void Init(bool player);
	void Shutdown();
	bool SaveSource(ResourceShader* resource, const std::string& text);

	bool ImportToProject(ResourceShader* resource);
	Shader* ImportFromProject(ResourceShader* resource);

	Shader* BaseShader();
	Shader* DebugShader();

};

