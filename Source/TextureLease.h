#pragma once
#include "Graphics.h"
#include <memory>
#include <string>

class ResourceTexture;

// Keeps one texture asset loaded while a material or global value uses it.
// The names white, black, gray and bump refer to built-in textures.
class TextureLease
{
public:
	explicit TextureLease(std::string id);
	~TextureLease();
	TextureLease(const TextureLease&) = delete;
	TextureLease& operator=(const TextureLease&) = delete;

	const std::string& Id() const { return id; }
	// Loads the texture on first use. The texture is zero while the asset is missing.
	Graphics::TextureBinding Binding();

	static bool IsBuiltin(const std::string& id);
	static Graphics::TextureBinding Builtin(const std::string& id);
	static void ReleaseBuiltins();

private:
	void Release();
	void Acquire();

	std::string id;
	ResourceTexture* resource = nullptr;
	uint64_t serial = 0, revision = 0;
};
