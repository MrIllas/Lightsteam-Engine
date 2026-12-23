#pragma once
#include "ShaderValue.h"
#include <memory>
#include <optional>

class TextureLease;

// Values for shader uniforms that a shader does not list in its Properties block.
// A value set on the material wins over the global value.
namespace ShaderGlobals
{
	void Set(const std::string& name, const ShaderValue& value);
	std::optional<ShaderValue> Get(const std::string& name);
	std::shared_ptr<TextureLease> Texture(const std::string& name);
	void Clear();
	// Changes with every write, so materials know when to upload again.
	uint64_t Revision();
}
