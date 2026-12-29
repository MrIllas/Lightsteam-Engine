#include "Material.h"
#include "PassMaterials.h"
#include "CameraAsset.h"
#include "Resource.h"
#include "ShaderGlobals.h"
#include "ShaderManager.h"
#include "TextureLease.h"

#include <algorithm>
#include <stdexcept>

namespace
{
	using Graphics::FieldType;
	constexpr const char* blendNames[] = {"Opaque", "Alpha", "Premultiplied", "Additive", "AlphaAdditive", "Multiply"};
	constexpr const char* cullNames[] = {"Off", "Front", "Back"};

	template<size_t count>
	uint32_t FindName(const char* const (&names)[count], const std::string& name)
	{
		auto it = std::ranges::find(names, name);
		if (it != std::end(names)) return uint32_t(it - names);
		std::string expected;
		for (auto* option : names)
		{
			expected += expected.empty() ? option : std::string(", ") + option;
		}
		throw std::runtime_error("Unknown value '" + name + "'. Use " + expected + ".");
	}

	template<class T>
	void Store(uint8_t* target, const T& value)
	{
		memcpy(target, &value, sizeof value);
	}

	// Returns false when the value cannot fill a uniform of this type.
	bool WriteField(uint8_t* target, FieldType type, const ShaderValue& value)
	{
		if (type == FieldType::Matrix)
		{
			auto* matrix = std::get_if<float4x4>(&value);
			if (matrix) memcpy(target, matrix->Transposed().ptr(), 64);
			return matrix != nullptr;
		}
		if (type == FieldType::Float2 || type == FieldType::Float3 || type == FieldType::Float4)
		{
			auto* vector = std::get_if<float4>(&value);
			const size_t count = size_t(type) - size_t(FieldType::Float2) + 2;
			if (vector) memcpy(target, vector->ptr(), count * sizeof(float));
			return vector != nullptr;
		}
		auto* number = std::get_if<float>(&value);
		auto* integer = std::get_if<int>(&value);
		if (!number && !integer) return false;
		if (type == FieldType::Float) Store(target, number ? *number : float(*integer));
		else Store(target, number ? int(*number) : *integer);
		return true;
	}
}

const char* MaterialFormat::BlendName(Graphics::BlendMode mode)
{
	return blendNames[size_t(mode)];
}

const char* MaterialFormat::CullName(Graphics::CullMode mode)
{
	return cullNames[size_t(mode)];
}

Graphics::BlendMode MaterialFormat::ParseBlend(const std::string& name)
{
	return Graphics::BlendMode(FindName(blendNames, name));
}

Graphics::CullMode MaterialFormat::ParseCull(const std::string& name)
{
	return Graphics::CullMode(FindName(cullNames, name));
}

Material::Material(std::string name, std::string shader) : name(std::move(name)), shaderId(std::move(shader))
{
}

const char* Material::InitialShader()
{
	return Shader::pbr;
}

void Material::SetShader(const std::string& id)
{
	if (id.empty()) throw std::runtime_error("Select a shader.");
	shaderId = id;
	shaderLookup = 0;
	changed = true;
}

Shader* Material::GetShader() const
{
	if (shaderLookup != Resource::Changes())
	{
		shader = ShaderManager::IsPrivatePass(shaderId) ? nullptr : ShaderManager::Find(shaderId);
		// Loading can change the resources, so read the number afterwards.
		shaderLookup = Resource::Changes();
	}
	return shader && !shader->IsGenerator() ? shader : nullptr;
}

std::string Material::Problem() const
{
	if (ShaderManager::IsPrivatePass(shaderId)) return shaderId + " is a private rendering pass. Choose a material shader.";
	if (GetShader()) return {};
	if (shader && shader->IsGenerator()) return "A render texture generator cannot shade a material.";
	return ShaderManager::Problem(shaderId);
}

bool Material::Has(const std::string& name) const
{
	auto* current = GetShader();
	return current && current->Uses(name);
}

std::optional<ShaderValue> Material::Get(const std::string& name) const
{
	auto* current = GetShader();
	auto* property = current ? current->FindProperty(name) : nullptr;
	auto it = values.find(name);
	if (it != values.end() && (!property || ShaderValues::Accepts(property->type, it->second))) return it->second;
	if (property) return property->initial;
	return std::nullopt;
}

void MaterialProperties::Set(const std::string& name, const ShaderValue& value)
{
	if (name.empty()) throw std::runtime_error("An override needs a property name.");
	if (auto* texture = std::get_if<TextureReference>(&value)) textures[name] = std::make_shared<TextureLease>(texture->id);
	else textures.erase(name);
	values[name] = value;
}

void MaterialProperties::Clear(const std::string& name)
{
	values.erase(name);
	textures.erase(name);
}

void MaterialProperties::Load(const nlohmann::ordered_json& data)
{
	if (!data.is_object()) throw std::runtime_error("Expected a map of renderer material overrides.");
	MaterialProperties next;
	for (const auto& [key, value] : data.items())
	{
		next.Set(key, ShaderValues::Read(value));
	}
	*this = std::move(next);
}

void Material::ValidateValue(const std::string& name, const ShaderValue& value) const
{
	if (name.empty()) throw std::runtime_error("A material property needs a name.");
	auto* current = GetShader();
	auto* property = current ? current->FindProperty(name) : nullptr;
	if (property && !ShaderValues::Accepts(property->type, value))
	{
		throw std::runtime_error("Material property '" + name + "' has type " + ShaderValues::TypeName(property->type) + ".");
	}
	if (!current || property) return;
	auto check = [&](const Graphics::Program& program)
	{
		auto field = std::ranges::find(program.uniforms, name, &Graphics::Uniform::name);
		if (field != program.uniforms.end())
		{
			uint8_t test[64];
			if (!WriteField(test, field->type, value))
				throw std::runtime_error("Value does not match the reflected uniform '" + name + "'.");
		}
		if (!std::holds_alternative<TextureReference>(value) &&
			std::ranges::find(program.textures, name, &Graphics::TextureField::name) != program.textures.end())
			throw std::runtime_error("Shader property '" + name + "' expects a texture.");
	};
	check(current->Program());
	for (auto pass : {ShaderPass::Depth, ShaderPass::Shadow, ShaderPass::Motion, ShaderPass::Selection,
		ShaderPass::Capture, ShaderPass::Instanced})
		if (current->HasPass(pass)) check(current->PassProgram(pass));
}

void Material::Set(const std::string& name, const ShaderValue& value)
{
	ValidateValue(name, value);
	auto it = values.find(name);
	if (it != values.end() && ShaderValues::Equal(it->second, value)) return;
	auto* texture = std::get_if<TextureReference>(&value);
	if (texture) textures[name] = std::make_shared<TextureLease>(texture->id);
	else textures.erase(name);
	values[name] = value;
	changed = true;
}

void Material::Reset(const std::string& name)
{
	values.erase(name);
	textures.erase(name);
	changed = true;
}

void Material::SetOverrides(const MaterialState& state)
{
	overrides = state;
	changed = true;
}

Graphics::RenderState Material::State() const
{
	auto* current = GetShader();
	if (!current) return {};
	auto state = current->State();
	state.blend = overrides.blend.value_or(state.blend);
	state.cull = overrides.cull.value_or(state.cull);
	state.depthWrite = overrides.depthWrite.value_or(state.depthWrite);
	return state;
}

nlohmann::ordered_json Material::Save() const
{
	nlohmann::ordered_json data = {{"Format", MaterialFormat::version}, {"Name", name}, {"UUID", uuid}, {"Shader", shaderId}};
	data["Properties"] = nlohmann::ordered_json::object();
	for (auto& [key, value] : values)
	{
		if (!std::holds_alternative<float4x4>(value)) data["Properties"][key] = ShaderValues::Write(value);
	}
	data["State"] = nlohmann::ordered_json::object();
	if (overrides.blend) data["State"]["Blend"] = MaterialFormat::BlendName(*overrides.blend);
	if (overrides.cull) data["State"]["Cull"] = MaterialFormat::CullName(*overrides.cull);
	if (overrides.depthWrite) data["State"]["ZWrite"] = *overrides.depthWrite;
	return data;
}

void Material::Load(const nlohmann::ordered_json& data)
{
	if (!data.is_object()) throw std::runtime_error("Invalid material.");
	if (data.value("Format", 0) != MaterialFormat::version)
	{
		throw std::runtime_error("This material uses an unsupported format. Create a new material.");
	}
	Material next(data.at("Name"), data.at("Shader"));
	next.uuid = data.at("UUID");
	if (next.shaderId.empty()) throw std::runtime_error("The material has no shader.");
	for (auto& [key, saved] : data.at("Properties").items())
	{
		const auto value = ShaderValues::Read(saved);
		if (auto* texture = std::get_if<TextureReference>(&value)) next.textures[key] = std::make_shared<TextureLease>(texture->id);
		next.values.emplace(key, value);
	}
	if (next.shaderId == "Lightsteam/Polyx")
	{
		// Old materials saved only overrides. Keep their original band and lighting defaults.
		next.values.try_emplace("bands", 3.f);
		next.values.try_emplace("rim", .12f);
		next.values.try_emplace("highlight", 0.f);
		next.shaderId = Shader::cel;
	}
	else if (next.shaderId == "Lightsteam/Toon")
	{
		next.shaderId = Shader::cel;
	}
	auto& state = data.at("State");
	if (state.contains("Blend")) next.overrides.blend = MaterialFormat::ParseBlend(state.at("Blend"));
	if (state.contains("Cull")) next.overrides.cull = MaterialFormat::ParseCull(state.at("Cull"));
	if (state.contains("ZWrite")) next.overrides.depthWrite = state.at("ZWrite").get<bool>();
	*this = std::move(next);
}

void Material::WriteUniforms(const Shader& current, const Graphics::Program& program, std::vector<uint8_t>& block,
	const MaterialProperties* properties) const
{
	for (auto& field : program.uniforms)
	{
		auto* target = block.data() + field.offset;
		auto* property = current.FindProperty(field.name);
		const bool color = property && property->type == PropertyType::Color;
		auto write = [&](const ShaderValue& value)
		{
			auto* vector = std::get_if<float4>(&value);
			return WriteField(target, field.type, color && vector ? ShaderValue(ShaderValues::ToLinear(*vector)) : value);
		};
		if (properties)
		{
			auto entry = properties->values.find(field.name);
			if (entry != properties->values.end() && write(entry->second)) continue;
		}
		auto own = values.find(field.name);
		if (own != values.end() && write(own->second)) continue;
		if (property) write(property->initial);
		else if (auto global = ShaderGlobals::Get(field.name)) write(*global);
	}
}

Graphics::TextureBinding Material::FindTexture(const Shader& current, const std::string& name)
{
	if (name == "LS_BRDF") return TextureLease::Builtin("LS_BRDF");
	auto* property = current.FindProperty(name);
	auto own = textures.find(name);
	Graphics::TextureBinding result;
	if (own != textures.end()) result = own->second->Binding();
	else if (property) result = TextureLease::Builtin(std::get<TextureReference>(property->initial).id);
	else if (auto global = ShaderGlobals::Texture(name)) result = global->Binding();
	return result.texture ? result : TextureLease::Builtin("white");
}

MaterialDraw Material::PreparePass(ShaderPass pass, const MaterialProperties& properties, MotionInputs* history)
{
	auto* current = GetShader();
	if (!current || (pass == ShaderPass::Forward && properties.values.empty())) return Prepare();
	const auto& program = current->PassProgram(pass);
	std::vector<uint8_t> block(program.blockSize);
	WriteUniforms(*current, program, block, &properties);
	std::vector<Graphics::TextureBinding> bindings;
	for (auto& field : program.textures)
	{
		auto override = properties.textures.find(field.name);
		if (override == properties.textures.end()) bindings.push_back(FindTexture(*current, field.name));
		else bindings.push_back(override->second->Binding());
	}
	auto handle = current->PassHandle(pass);
	auto prepared = Graphics::BindMaterial(handle, block, bindings);
	if (history)
	{
		history->same = history->values == block && history->textures.size() == bindings.size();
		history->values = std::move(block);
		history->textures.resize(bindings.size());
		for (size_t i = 0; i < bindings.size(); ++i)
		{
			if (history->textures[i] != bindings[i].texture) history->same = false;
			history->textures[i] = bindings[i].texture;
		}
	}
	return {handle, State(), prepared};
}

PassMaterials::PassMaterials(ShaderPass pass) : pass(pass)
{
}

MaterialDraw PassMaterials::Prepare(Material& material, const MaterialProperties& properties, MotionInputs* history)
{
	if (!properties.values.empty() || !properties.textures.empty())
		return material.PreparePass(pass, properties, history);

	auto [it, inserted] = entries.try_emplace(&material);
	auto& entry = it->second;
	if (inserted)
	{
		entry.draw = material.PreparePass(pass, properties, pass == ShaderPass::Motion ? &entry.inputs : nullptr);
	}
	if (history)
	{
		// Sharing this frame's uniform block must not share the previous pose's validity.
		history->same = history->values == entry.inputs.values && history->textures == entry.inputs.textures;
		if (!history->same)
		{
			history->values = entry.inputs.values;
			history->textures = entry.inputs.textures;
		}
	}
	return entry.draw;
}

MaterialDraw Material::PrepareEffect(Graphics::Handle source, Graphics::Handle depth)
{
	auto* current = GetShader();
	if (!current || current->Program().usesObject) return {};
	const auto& program = current->Program();
	std::vector<Graphics::TextureBinding> textures;
	bool found = false;
	for (const auto& field : program.textures)
	{
		if (field.name == "source")
		{
			textures.push_back({source});
			found = true;
		}
		else if (field.name == "sceneDepth") textures.push_back({depth, true, depth != 0});
		else textures.push_back(FindTexture(*current, field.name));
	}
	if (!found) return {};
	std::vector<uint8_t> block(program.blockSize);
	WriteUniforms(*current, program, block);
	const auto handle = current->Handle();
	return {handle, State(), Graphics::BindMaterial(handle, block, textures)};
}

const MaterialDraw& Material::Prepare()
{
	auto* current = GetShader();
	const bool usable = current != nullptr;
	if (!usable) current = ShaderManager::Find(Shader::error);
	const bool valid = Graphics::IsBound(draw.binding) && draw.program == current->Handle() && !changed &&
		cameraRevision == CameraAsset::revision && globalsRevision == ShaderGlobals::Revision() && shaderRevision == current->Revision();
	if (valid) return draw;
	std::vector<uint8_t> block(current->Program().blockSize);
	WriteUniforms(*current, current->Program(), block);
	std::vector<Graphics::TextureBinding> bindings;
	for (auto& field : current->Program().textures)
	{
		bindings.push_back(FindTexture(*current, field.name));
	}
	draw.program = current->Handle();
	draw.state = usable ? State() : current->State();
	draw.binding = Graphics::BindMaterial(draw.program, block, bindings);
	changed = false;
	cameraRevision = CameraAsset::revision;
	globalsRevision = ShaderGlobals::Revision();
	shaderRevision = current->Revision();
	return draw;
}
