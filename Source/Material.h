#pragma once

#include "JsonUtils.h"
#include "Shader.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

class TextureLease;

// Render state that a material changes on top of its shader.
struct MaterialState
{
	std::optional<Graphics::BlendMode> blend;
	std::optional<Graphics::CullMode> cull;
	std::optional<bool> depthWrite;
};

// Everything one draw call needs from a material.
struct MaterialDraw
{
	Graphics::Handle program = 0;
	Graphics::RenderState state;
	Graphics::MaterialBinding binding;
};

// A shader and the values for its properties. Copies share nothing but loaded textures.
class Material
{
public:
	Material(std::string name = "Material", std::string shader = Shader::lit);

	const std::string& ShaderId() const { return shaderId; }
	// Values stay stored by name, so switching back restores them.
	void SetShader(const std::string& id);
	// Null while the shader is missing or does not compile.
	Shader* GetShader() const;
	std::string Problem() const;

	bool Has(const std::string& name) const;
	// The value set here, or the default from the shader.
	std::optional<ShaderValue> Get(const std::string& name) const;
	void Set(const std::string& name, const ShaderValue& value);
	void Reset(const std::string& name);
	const std::map<std::string, ShaderValue>& Values() const { return values; }

	const MaterialState& Overrides() const { return overrides; }
	void SetOverrides(const MaterialState& state);
	Graphics::RenderState State() const;
	bool Transparent() const { return State().blend != Graphics::BlendMode::Opaque; }

	nlohmann::ordered_json Save() const;
	// Checks everything first. A failure leaves the material unchanged.
	void Load(const nlohmann::ordered_json& data);

	// Uploads the values once per frame, or again after a change.
	const MaterialDraw& Prepare();

	std::string uuid;
	std::string name;

private:
	void WriteUniforms(const Shader& shader, std::vector<uint8_t>& block) const;
	Graphics::TextureBinding FindTexture(const Shader& shader, const std::string& name);

	std::string shaderId;
	std::map<std::string, ShaderValue> values;
	std::map<std::string, std::shared_ptr<TextureLease>> textures;
	MaterialState overrides;

	mutable Shader* shader = nullptr;
	mutable uint64_t shaderLookup = 0;

	MaterialDraw draw;
	bool changed = true;
	uint64_t globalsRevision = 0, shaderRevision = 0, cameraRevision = 0;
};

namespace MaterialFormat
{
	inline constexpr int version = 2;
	const char* BlendName(Graphics::BlendMode mode);
	const char* CullName(Graphics::CullMode mode);
	Graphics::BlendMode ParseBlend(const std::string& name);
	Graphics::CullMode ParseCull(const std::string& name);
}
