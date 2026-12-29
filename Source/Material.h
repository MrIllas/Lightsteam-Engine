#pragma once

#include "JsonUtils.h"
#include "Shader.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

class TextureLease;

struct MaterialProperties
{
	std::map<std::string, ShaderValue> values;
	std::map<std::string, std::shared_ptr<TextureLease>> textures;
	// Keep the role with the value while the owning shader is renamed or unavailable.
	std::map<std::string, std::string> semantics;
	void Set(const std::string& name, const ShaderValue& value, std::string_view semantic = {});
	void Clear(const std::string& name);
	void Load(const nlohmann::ordered_json& data, const nlohmann::ordered_json& roles = {});
	void Bind(const Shader* shader);
	void Remap(std::span<const ShaderProperty> properties);

private:
	Graphics::Handle boundProgram = 0;
};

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

// Exact inputs reflected by the motion pass. This excludes uniforms stripped
// from that shader and catches animated deformation, cutout and texture changes.
struct MotionInputs
{
	std::vector<uint8_t> values;
	std::vector<Graphics::Handle> textures;
	bool same = false;
};

// A shader and the values for its properties. Copies share nothing but loaded textures.
class Material
{
public:
	static const char* InitialShader();
	Material(std::string name = "Material", std::string shader = InitialShader());

	const std::string& ShaderId() const { return shaderId; }
	// Shared material roles follow the binding names in the selected shader.
	void SetShader(const std::string& id);
	// Null while the shader is missing or does not compile.
	Shader* GetShader() const;
	bool HasFeature(ShaderFeature feature) const;
	const ShaderProperty* FindSemantic(std::string_view semantic) const;
	void SetSemantic(const std::string& semantic, const ShaderValue& value);
	std::string Problem() const;

	bool Has(const std::string& name) const;
	// The value set here, or the default from the shader.
	std::optional<ShaderValue> Get(const std::string& name) const;
	void Set(const std::string& name, const ShaderValue& value);
	void Reset(const std::string& name);
	const std::map<std::string, ShaderValue>& Values() const { return inputs.values; }
	void BindForExport(const CompiledShader& shader);

	const MaterialState& Overrides() const { return overrides; }
	void SetOverrides(const MaterialState& state);
	Graphics::RenderState State() const;
	bool Transparent() const { return State().blend != Graphics::BlendMode::Opaque; }

	nlohmann::ordered_json Save() const;
	// Checks everything first. A failure leaves the material unchanged.
	void Load(const nlohmann::ordered_json& data);

	// Uploads the values once per frame, or again after a change.
	const MaterialDraw& Prepare();
	MaterialDraw PreparePass(ShaderPass pass, const MaterialProperties& properties, MotionInputs* history = nullptr,
		const std::map<std::string, Graphics::TextureBinding>* transient = nullptr);
	MaterialDraw PrepareEffect(Graphics::Handle source, Graphics::Handle depth);
	void ValidateValue(const std::string& name, const ShaderValue& value) const;

	std::string uuid;
	std::string name;

private:
	void WriteUniforms(const Shader& shader, const Graphics::Program& program, std::vector<uint8_t>& block,
		const MaterialProperties* properties = nullptr) const;
	Graphics::TextureBinding FindTexture(const Shader& shader, const std::string& name);

	std::string shaderId;
	mutable MaterialProperties inputs;
	MaterialState overrides;

	mutable Shader* shader = nullptr;
	mutable uint64_t shaderLookup = 0;

	MaterialDraw draw;
	bool changed = true;
	uint64_t globalsRevision = 0, shaderRevision = 0, cameraRevision = 0;
};

// Renderers and emitters share assets until a script requests a private copy.
class MaterialSlot
{
public:
	std::shared_ptr<Material> GetSharedMaterial();
	std::shared_ptr<Material> GetMaterial();
	void SetMaterial(std::shared_ptr<Material> next);
	void AssignMaterial(const std::string& id);
	void CopyMaterial(MaterialSlot& source);
	const std::string& MaterialId() const { return materialId; }

private:
	std::string materialId;
	std::shared_ptr<Material> material;
	uint64_t materialLookup = 0;
	// The material did not come from an asset, or it is a private copy.
	bool runtimeMaterial = false, ownsMaterial = false;
};

namespace MaterialFormat
{
	inline constexpr int version = 2;
	const char* BlendName(Graphics::BlendMode mode);
	const char* CullName(Graphics::CullMode mode);
	Graphics::BlendMode ParseBlend(const std::string& name);
	Graphics::CullMode ParseCull(const std::string& name);
}
