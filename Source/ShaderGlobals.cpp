#include "ShaderGlobals.h"
#include "TextureLease.h"
#include <map>
#include <stdexcept>

namespace
{
	struct Global
	{
		ShaderValue value;
		std::shared_ptr<TextureLease> texture;
	};
	std::map<std::string, Global> globals;
	uint64_t revision = 1;
}

void ShaderGlobals::Set(const std::string& name, const ShaderValue& value)
{
	if (name.empty())
		throw std::runtime_error("A shader property needs a name.");
	Global next{value};
	if (const TextureReference* texture = std::get_if<TextureReference>(&value))
		next.texture = std::make_shared<TextureLease>(texture->id);
	globals[name] = std::move(next);
	++revision;
}

std::optional<ShaderValue> ShaderGlobals::Get(const std::string& name)
{
	std::map<std::string, Global>::iterator it = globals.find(name);
	if (it == globals.end())
		return std::nullopt;
	return it->second.value;
}

std::shared_ptr<TextureLease> ShaderGlobals::Texture(const std::string& name)
{
	std::map<std::string, Global>::iterator it = globals.find(name);
	return it == globals.end() ? nullptr : it->second.texture;
}

void ShaderGlobals::Clear()
{
	globals.clear();
	++revision;
}

uint64_t ShaderGlobals::Revision()
{
	return revision;
}
