#pragma once

#include "Shader.h"
#include "ResourceShader.h"

#include <span>

namespace ShaderManager
{
	// A shader that ships with the engine. Its name is also its ID.
	struct Builtin
	{
		const char* name;
		const std::string& source;
		// The path inside player packages. Null for editor-only shaders.
		const char* package;
		bool selectable;
	};
	std::span<const Builtin> Builtins();

	struct Entry
	{
		std::string id, name;
	};

	inline constexpr uint32_t VulkanFormat = 0x4c535633;
	void Init(bool player);
	void Shutdown();
	bool SaveSource(ResourceShader* resource, const std::string& text);

	// Compiles the source and updates the materials that use it. Returns true on failure.
	bool ImportToProject(ResourceShader* resource);
	Shader* ImportFromProject(ResourceShader* resource);

	// Null when the shader is missing or does not compile. Problem() explains why.
	Shader* Find(const std::string& id);
	std::string Problem(const std::string& id);
	// The ID of the shader that declares this name, or an empty string.
	std::string FindId(const std::string& name);
	// Every shader a material can use.
	std::vector<Entry> List();
};
