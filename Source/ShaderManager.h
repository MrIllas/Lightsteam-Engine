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
		const char* path;
		const std::string& Source() const;
		// The path inside player packages. Null for editor-only shaders.
		const char* package;
		bool selectable;
	};
	std::span<const Builtin> Builtins();
	bool IsPrivatePass(const std::string& id);

	struct Entry
	{
		std::string id, name;
	};

	inline constexpr uint32_t VulkanFormat = 0x4c535637;
	inline constexpr uint32_t GeneratorFormat = 0x4c534737;
	bool CurrentFormat(uint32_t format);
	// The importer records the stage so asset pickers do not compile unloaded shaders.
	bool IsGenerator(const ResourceShader& resource);
	void Init(bool player);
	void Shutdown();
	void RefreshIncludes();
	// The last failed compile may depend on files absent from the working shader.
	bool FailedInclude(const ResourceShader& resource, const std::string& path);
	bool SaveSource(ResourceShader* resource, const std::string& text);

	// Compiles the source and updates the materials that use it. Returns true on failure.
	bool ImportToProject(ResourceShader* resource);
	Shader* ImportFromProject(ResourceShader* resource);

	// Null when the shader is missing or does not compile. Problem() explains why.
	Shader* Find(const std::string& id);
	std::string Problem(const std::string& id);
	// The ID of the shader that declares this name, or an empty string.
	std::string FindId(const std::string& name);
	// Project shaders, including generators, and user-selectable builtins.
	std::vector<Entry> List();
};
