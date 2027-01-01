#include "Material.h"
#include "Tools/NlohmannUtilities.h"
#include "PassMaterials.h"
#include "CameraAsset.h"
#include "ModuleResources.h"
#include "Resource.h"
#include "ResourceTexture.h"
#include "ResourceMaterial.h"
#include "LSUUID.h"
#include "ShaderGlobals.h"
#include "ShaderManager.h"
#include "TextureImporter.h"
#include "TextureLease.h"

#include <algorithm>
#include <stdexcept>

namespace
{
	using Graphics::FieldType;
	constexpr const char* blendNames[] = {"Opaque", "Alpha", "Premultiplied", "Additive", "AlphaAdditive", "Multiply"};
	constexpr const char* cullNames[] = {"Off", "Front", "Back"};

	template<size_t count> uint32_t FindName(const char* const (&names)[count], const std::string& name)
	{
		const char* const* it = std::ranges::find(names, name);
		if (it != std::end(names))
			return uint32_t(it - names);
		std::string expected;
		for (const char* option : names)
		{
			expected += expected.empty() ? option : std::string(", ") + option;
		}
		throw std::runtime_error("Unknown value '" + name + "'. Use " + expected + ".");
	}

	template<class T> void Store(uint8_t* target, const T& value)
	{
		memcpy(target, &value, sizeof value);
	}

	// Returns false when the value cannot fill a uniform of this type.
	bool WriteField(uint8_t* target, FieldType type, const ShaderValue& value)
	{
		if (type == FieldType::Matrix)
		{
			const float4x4* matrix = std::get_if<float4x4>(&value);
			if (matrix)
				memcpy(target, matrix->Transposed().ptr(), 64);
			return matrix != nullptr;
		}
		if (type == FieldType::Float2 || type == FieldType::Float3 || type == FieldType::Float4)
		{
			const float4* vector = std::get_if<float4>(&value);
			const size_t count = size_t(type) - size_t(FieldType::Float2) + 2;
			if (vector)
				memcpy(target, vector->ptr(), count * sizeof(float));
			return vector != nullptr;
		}
		const float* number = std::get_if<float>(&value);
		const int* integer = std::get_if<int>(&value);
		if (!number && !integer)
			return false;
		if (type == FieldType::Float)
			Store(target, number ? *number : float(*integer));
		else
			Store(target, number ? int(*number) : *integer);
		return true;
	}
}

std::shared_ptr<Material> MaterialSlot::GetSharedMaterial()
{
	if (!runtimeMaterial && materialLookup != Resource::Changes())
	{
		ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(materialId.c_str());
		material = asset ? asset->Get() : nullptr;
		materialLookup = Resource::Changes();
	}
	return material;
}

std::shared_ptr<Material> MaterialSlot::GetMaterial()
{
	if (ownsMaterial)
		return material;
	std::shared_ptr<Material> shared = GetSharedMaterial();
	if (!shared)
		return nullptr;
	std::shared_ptr<Material> copy = std::make_shared<Material>(*shared);
	copy->uuid = LS_UUID::Generate();
	copy->name += " (Instance)";
	SetMaterial(copy);
	ownsMaterial = true;
	return copy;
}

void MaterialSlot::SetMaterial(std::shared_ptr<Material> next)
{
	materialId = next ? next->uuid : "";
	material = std::move(next);
	runtimeMaterial = material != nullptr;
	ownsMaterial = false;
}

void MaterialSlot::AssignMaterial(const std::string& id)
{
	material.reset();
	materialId = id;
	materialLookup = 0;
	runtimeMaterial = ownsMaterial = false;
}

void MaterialSlot::CopyMaterial(MaterialSlot& source)
{
	if (!source.runtimeMaterial)
	{
		AssignMaterial(source.materialId);
		return;
	}
	SetMaterial(source.material);
	if (!source.ownsMaterial)
		return;
	std::shared_ptr<Material> copy = std::make_shared<Material>(*source.material);
	copy->uuid = LS_UUID::Generate();
	SetMaterial(copy);
	ownsMaterial = true;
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
	if (id.empty())
		throw std::runtime_error("Select a shader.");
	if (id == shaderId)
		return;
	if (!inputs.values.empty())
		GetShader();
	shaderId = id;
	shaderLookup = 0;
	changed = true;
	if (!inputs.values.empty())
		GetShader();
}

Shader* Material::GetShader() const
{
	if (shaderLookup != Resource::Changes())
	{
		shader = ShaderManager::IsPrivatePass(shaderId) ? nullptr : ShaderManager::Find(shaderId);
		// Loading can change the resources, so read the number afterwards.
		shaderLookup = Resource::Changes();
	}
	if (!shader || shader->IsGenerator())
		return nullptr;
	inputs.Bind(shader);
	return shader;
}

bool Material::HasFeature(ShaderFeature feature) const
{
	const Shader* current = GetShader();
	return current && current->Features().Has(feature);
}

const ShaderProperty* Material::FindSemantic(std::string_view semantic) const
{
	const Shader* current = GetShader();
	return current ? current->FindSemantic(semantic) : nullptr;
}

void Material::SetSemantic(const std::string& semantic, const ShaderValue& value)
{
	const ShaderProperty* property = FindSemantic(semantic);
	if (property)
		Set(property->name, value);
	else if (!Has(semantic))
	{
		// Reimport may update an inactive role under its previous shader's name.
		std::map<std::string, std::string>::iterator saved =
			std::ranges::find_if(inputs.semantics, [&](const std::pair<const std::string, std::string>& entry)
		{
			return entry.second == semantic;
		});
		const std::string& name = saved == inputs.semantics.end() ? semantic : saved->first;
		inputs.Set(name, value, semantic);
		changed = true;
	}
}

std::string Material::Problem() const
{
	if (ShaderManager::IsPrivatePass(shaderId))
		return shaderId + " is a private rendering pass. Choose a material shader.";
	if (GetShader())
		return {};
	if (shader && shader->IsGenerator())
		return "A render texture generator cannot shade a material.";
	return ShaderManager::Problem(shaderId);
}

bool Material::Has(const std::string& name) const
{
	Shader* current = GetShader();
	return current && current->Uses(name);
}

std::optional<ShaderValue> Material::Get(const std::string& name) const
{
	Shader* current = GetShader();
	const ShaderProperty* property = current ? current->FindProperty(name) : nullptr;
	std::map<std::string, ShaderValue>::iterator it = inputs.values.find(name);
	if (it != inputs.values.end() && (!property || ShaderValues::Accepts(property->type, it->second)))
		return it->second;
	if (property)
		return property->initial;
	return std::nullopt;
}

void MaterialProperties::Set(const std::string& name, const ShaderValue& value, std::string_view semantic)
{
	if (name.empty())
		throw std::runtime_error("An override needs a property name.");
	if (const TextureReference* texture = std::get_if<TextureReference>(&value))
		textures[name] = std::make_shared<TextureLease>(texture->id);
	else
		textures.erase(name);
	values[name] = value;
	if (!semantic.empty())
		semantics[name] = semantic;
	else
	{
		// An unrelated field may have reused a previous role's property name.
		semantics.erase(name);
		boundProgram = 0;
	}
}

void MaterialProperties::Clear(const std::string& name)
{
	values.erase(name);
	textures.erase(name);
	semantics.erase(name);
}

void MaterialProperties::Load(const nlohmann::ordered_json& data, const nlohmann::ordered_json& roles)
{
	if (!data.is_object())
		throw std::runtime_error("Expected a map of material properties.");
	MaterialProperties next;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : data.items())
	{
		const std::string& key = keyEntry.key();
		const nlohmann::ordered_json& value = keyEntry.value();
		const std::string semantic = roles.is_object() ? roles.value(key, "") : "";
		next.Set(key, ShaderValues::Read(value), semantic);
	}
	*this = std::move(next);
}

void MaterialProperties::Bind(const Shader* shader)
{
	if (!shader || boundProgram == shader->Handle() || values.empty())
		return;
	Remap(shader->Properties());
	boundProgram = shader->Handle();
}

void MaterialProperties::Remap(std::span<const ShaderProperty> properties)
{
	// Collect the moves before applying any of them. Two properties can swap
	// names in a single shader edit, including two texture bindings.
	std::map<std::string, std::string> moves;
	for (const std::pair<const std::string, std::string>& nameEntry : semantics)
	{
		const std::string& name = nameEntry.first;
		const std::string& semantic = nameEntry.second;
		const std::span<const ShaderProperty>::iterator target = std::ranges::find(properties, semantic, &ShaderProperty::semantic);
		if (target == properties.end() || target->name == name)
			continue;
		std::map<std::string, ShaderValue>::iterator value = values.find(name);
		if (value != values.end() && ShaderValues::Accepts(target->type, value->second))
			moves.emplace(name, target->name);
	}
	if (!moves.empty())
	{
		MaterialProperties renamed;
		for (const std::pair<const std::string, std::string>& fromEntry : moves)
		{
			const std::string& from = fromEntry.first;
			const std::string& to = fromEntry.second;
			renamed.values.emplace(to, std::move(values.at(from)));
			renamed.semantics.emplace(to, std::move(semantics.at(from)));
			if (std::map<std::string, std::shared_ptr<TextureLease>>::iterator texture = textures.find(from); texture != textures.end())
				renamed.textures.emplace(to, std::move(texture->second));
			Clear(from);
		}
		for (const std::pair<const std::string, ShaderValue>& nameEntry : renamed.values)
		{
			const std::string& name = nameEntry.first;
			Clear(name);
		}
		values.merge(renamed.values);
		textures.merge(renamed.textures);
		semantics.merge(renamed.semantics);
	}
	for (const ShaderProperty& property : properties)
	{
		if (property.semantic.empty())
			continue;
		const std::map<std::string, ShaderValue>::iterator value = values.find(property.name);
		if (value != values.end() && ShaderValues::Accepts(property.type, value->second))
			semantics[property.name] = property.semantic;
	}
}

void Material::BindForExport(const CompiledShader& shader)
{
	inputs.Remap(shader.properties);
}

void Material::ValidateValue(const std::string& name, const ShaderValue& value) const
{
	if (name.empty())
		throw std::runtime_error("A material property needs a name.");
	Shader* current = GetShader();
	const ShaderProperty* property = current ? current->FindProperty(name) : nullptr;
	if (property && !ShaderValues::Accepts(property->type, value))
	{
		throw std::runtime_error("Material property '" + name + "' has type " + ShaderValues::TypeName(property->type) + ".");
	}
	if (!current || property)
		return;
	auto check = [&](const Graphics::Program& program)
	{
		std::vector<Graphics::Uniform>::const_iterator field = std::ranges::find(program.uniforms, name, &Graphics::Uniform::name);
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
	for (ShaderPass pass : {ShaderPass::Depth, ShaderPass::Shadow, ShaderPass::Motion, ShaderPass::Selection, ShaderPass::Capture,
			 ShaderPass::Instanced, ShaderPass::RaySurface})
		if (current->HasPass(pass))
			check(current->PassProgram(pass));
}

void Material::Set(const std::string& name, const ShaderValue& value)
{
	ValidateValue(name, value);
	std::map<std::string, ShaderValue>::iterator it = inputs.values.find(name);
	if (it != inputs.values.end() && ShaderValues::Equal(it->second, value))
		return;
	Shader* current = GetShader();
	const ShaderProperty* property = current ? current->FindProperty(name) : nullptr;
	inputs.Set(name, value, property ? property->semantic : "");
	changed = true;
}

void Material::Reset(const std::string& name)
{
	GetShader();
	inputs.Clear(name);
	changed = true;
}

void Material::SetOverrides(const MaterialState& state)
{
	overrides = state;
	changed = true;
}

Graphics::RenderState Material::State() const
{
	Shader* current = GetShader();
	if (!current)
		return {};
	Graphics::RenderState state = current->State();
	state.blend = overrides.blend.value_or(state.blend);
	state.cull = overrides.cull.value_or(state.cull);
	state.depthWrite = overrides.depthWrite.value_or(state.depthWrite);
	return state;
}

nlohmann::ordered_json Material::Save() const
{
	if (shaderLookup)
		GetShader();
	nlohmann::ordered_json data = {{"Format", MaterialFormat::version}, {"Name", name}, {"UUID", uuid}, {"Shader", shaderId}};
	data["Properties"] = nlohmann::ordered_json::object();
	for (std::pair<const std::string, ShaderValue>& keyEntry : inputs.values)
	{
		const std::string& key = keyEntry.first;
		ShaderValue& value = keyEntry.second;
		if (!std::holds_alternative<float4x4>(value))
			data["Properties"][key] = ShaderValues::Write(value);
	}
	if (!inputs.semantics.empty())
		data["PropertySemantics"] = inputs.semantics;
	data["State"] = nlohmann::ordered_json::object();
	if (overrides.blend)
		data["State"]["Blend"] = MaterialFormat::BlendName(*overrides.blend);
	if (overrides.cull)
		data["State"]["Cull"] = MaterialFormat::CullName(*overrides.cull);
	if (overrides.depthWrite)
		data["State"]["ZWrite"] = *overrides.depthWrite;
	return data;
}

void Material::Load(const nlohmann::ordered_json& data)
{
	if (!data.is_object())
		throw std::runtime_error("Invalid material.");
	if (data.value("Format", 0) != MaterialFormat::version)
	{
		throw std::runtime_error("This material uses an unsupported format. Create a new material.");
	}
	Material next(data.at("Name"), data.at("Shader"));
	next.uuid = data.at("UUID");
	if (next.shaderId.empty())
		throw std::runtime_error("The material has no shader.");
	next.inputs.Load(data.at("Properties"), data.value("PropertySemantics", nlohmann::ordered_json::object()));
	const nlohmann::ordered_json& state = data.at("State");
	if (state.contains("Blend"))
		next.overrides.blend = MaterialFormat::ParseBlend(state.at("Blend"));
	if (state.contains("Cull"))
		next.overrides.cull = MaterialFormat::ParseCull(state.at("Cull"));
	if (state.contains("ZWrite"))
		next.overrides.depthWrite = state.at("ZWrite").get<bool>();
	*this = std::move(next);
}

void Material::WriteUniforms(
	const Shader& current, const Graphics::Program& program, std::vector<uint8_t>& block, const MaterialProperties* properties) const
{
	for (const Graphics::Uniform& field : program.uniforms)
	{
		unsigned char* target = block.data() + field.offset;
		const ShaderProperty* property = current.FindProperty(field.name);
		const bool color = property && property->type == PropertyType::Color;
		auto write = [&](const ShaderValue& value)
		{
			const float4* vector = std::get_if<float4>(&value);
			return WriteField(target, field.type, color && vector ? ShaderValue(ShaderValues::ToLinear(*vector)) : value);
		};
		if (properties)
		{
			std::map<std::string, ShaderValue>::const_iterator entry = properties->values.find(field.name);
			if (entry != properties->values.end() && write(entry->second))
				continue;
		}
		std::map<std::string, ShaderValue>::iterator own = inputs.values.find(field.name);
		if (own != inputs.values.end() && write(own->second))
			continue;
		if (property)
			write(property->initial);
		else if (std::optional<ShaderValue> global = ShaderGlobals::Get(field.name))
			write(*global);
	}
}

Graphics::TextureBinding Material::FindTexture(const Shader& current, const std::string& name)
{
	if (name == "LS_BRDF")
		return TextureLease::Builtin("LS_BRDF");
	const ShaderProperty* property = current.FindProperty(name);
	std::map<std::string, std::shared_ptr<TextureLease>>::iterator own = inputs.textures.find(name);
	Graphics::TextureBinding result;
	if (own != inputs.textures.end())
		result = own->second->Binding();
	else if (property)
		result = TextureLease::Builtin(std::get<TextureReference>(property->initial).id);
	else if (std::shared_ptr<TextureLease> global = ShaderGlobals::Texture(name))
		result = global->Binding();
	return result.texture ? result : TextureLease::Builtin("white");
}

MaterialDraw Material::PreparePass(ShaderPass pass, const MaterialProperties& properties, MotionInputs* history,
	const std::map<std::string, Graphics::TextureBinding>* transient)
{
	Shader* current = GetShader();
	if (!current || (pass == ShaderPass::Forward && properties.values.empty() && !transient))
		return Prepare();
	const Graphics::Program& program = current->PassProgram(pass);
	std::vector<uint8_t> block(program.blockSize);
	WriteUniforms(*current, program, block, &properties);
	std::vector<Graphics::TextureBinding> bindings;
	for (const Graphics::TextureField& field : program.textures)
	{
		if (transient && transient->contains(field.name))
		{
			bindings.push_back(transient->at(field.name));
			continue;
		}
		std::map<std::string, std::shared_ptr<TextureLease>>::const_iterator override = properties.textures.find(field.name);
		if (override == properties.textures.end())
			bindings.push_back(FindTexture(*current, field.name));
		else
			bindings.push_back(override->second->Binding());
	}
	Graphics::Handle handle = current->PassHandle(pass);
	Graphics::MaterialBinding prepared = Graphics::BindMaterial(handle, block, bindings);
	if (history)
	{
		history->same = history->values == block && history->textures.size() == bindings.size();
		history->values = std::move(block);
		history->textures.resize(bindings.size());
		for (size_t i = 0; i < bindings.size(); ++i)
		{
			if (history->textures[i] != bindings[i].texture)
				history->same = false;
			history->textures[i] = bindings[i].texture;
		}
	}
	return {handle, State(), prepared};
}

CoverageKey::CoverageKey()
{
	Write(ShaderGlobals::Revision());
	Write(Resource::Changes());
}

void CoverageKey::Write(const std::string& value)
{
	Write(value.size());
	bytes += value;
}

bool CoverageKey::Properties(const std::map<std::string, ShaderValue>& values)
{
	Write(values.size());
	for (const std::pair<const std::string, ShaderValue>& nameEntry : values)
	{
		const std::string& name = nameEntry.first;
		const ShaderValue& value = nameEntry.second;
		Write(name);
		Write(value.index());
		if (const TextureReference* ref = std::get_if<TextureReference>(&value))
		{
			Write(ref->id);
			if (TextureLease::IsBuiltin(ref->id) || ref->id.empty())
				continue;
			ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(ref->id.c_str());
			if (!resource || !resource->texture || !resource->texture->texture.id)
				return false;
			Write(resource->texture->texture.id);
			Write(resource->linear);
		}
		else if (const float4* vector = std::get_if<float4>(&value))
			bytes.append(reinterpret_cast<const char*>(vector->ptr()), 4 * sizeof(float));
		else if (const float4x4* matrix = std::get_if<float4x4>(&value))
			bytes.append(reinterpret_cast<const char*>(matrix->ptr()), 16 * sizeof(float));
		else if (const float* scalar = std::get_if<float>(&value))
			Write(*scalar);
		else if (const int* integer = std::get_if<int>(&value))
			Write(*integer);
		else
			return false;
	}
	return true;
}

bool CoverageKey::Append(const Material& material, const MaterialProperties& overrides, ShaderPass pass)
{
	const Shader* shader = material.GetShader();
	if (!shader || !shader->Features().Has(ShaderFeature::StaticCoverage))
		return false;
	Write(shader->Handle());
	Write(shader->Revision());
	for (const Graphics::TextureField& field : shader->PassProgram(pass).textures)
	{
		if (overrides.values.contains(field.name) || material.Values().contains(field.name) || shader->FindProperty(field.name))
			continue;
		if (ShaderGlobals::Texture(field.name))
			return false;
	}
	return Properties(material.Values()) && Properties(overrides.values);
}

PassMaterials::PassMaterials(ShaderPass pass) : pass(pass)
{
}

MaterialDraw PassMaterials::Prepare(Material& material, const MaterialProperties& properties, MotionInputs* history)
{
	if (!properties.values.empty() || !properties.textures.empty())
		return material.PreparePass(pass, properties, history);

	std::pair<std::unordered_map<Material*, PassMaterials::Entry>::iterator, bool> itPair = entries.try_emplace(&material);
	std::unordered_map<Material*, PassMaterials::Entry>::iterator& it = itPair.first;
	bool& inserted = itPair.second;
	PassMaterials::Entry& entry = it->second;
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
	Shader* current = GetShader();
	if (!current || current->Program().usesObject)
		return {};
	const Graphics::Program& program = current->Program();
	std::vector<Graphics::TextureBinding> textures;
	bool found = false;
	for (const Graphics::TextureField& field : program.textures)
	{
		if (field.name == "source")
		{
			textures.push_back({source});
			found = true;
		}
		else if (field.name == "sceneDepth")
			textures.push_back({depth, true, depth != 0});
		else
			textures.push_back(FindTexture(*current, field.name));
	}
	if (!found)
		return {};
	std::vector<uint8_t> block(program.blockSize);
	WriteUniforms(*current, program, block);
	const Graphics::Handle handle = current->Handle();
	return {handle, State(), Graphics::BindMaterial(handle, block, textures)};
}

const MaterialDraw& Material::Prepare()
{
	Shader* current = GetShader();
	const bool usable = current != nullptr;
	if (!usable)
		current = ShaderManager::Find(Shader::error);
	const bool valid = Graphics::IsBound(draw.binding) && draw.program == current->Handle() && !changed &&
		cameraRevision == CameraAsset::revision && globalsRevision == ShaderGlobals::Revision() && shaderRevision == current->Revision();
	if (valid)
		return draw;
	std::vector<uint8_t> block(current->Program().blockSize);
	WriteUniforms(*current, current->Program(), block);
	std::vector<Graphics::TextureBinding> bindings;
	for (const Graphics::TextureField& field : current->Program().textures)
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

const std::string& Material::ShaderId() const
{
	return shaderId;
}

const std::map<std::string, ShaderValue>& Material::Values() const
{
	return inputs.values;
}

const MaterialState& Material::Overrides() const
{
	return overrides;
}

bool Material::Transparent() const
{
	return State().blend != Graphics::BlendMode::Opaque;
}

const std::string& MaterialSlot::MaterialId() const
{
	return materialId;
}
