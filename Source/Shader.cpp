#include "Shader.h"
#include <algorithm>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;
	constexpr const char magic[] = "LSV1";
	constexpr int contract = 3;
	Shader::Compiler compiler = nullptr;

	Json ReadPackage(const std::string& bytes)
	{
		if (!bytes.starts_with(magic)) throw std::runtime_error("Unknown file type");
		auto data = Json::from_cbor(bytes.begin() + 4, bytes.end());
		if (data.at("contract") != contract) throw std::runtime_error("Unsupported shader contract");
		return data;
	}

	template<class T>
	T ReadEnum(const Json& data, T last)
	{
		const auto value = data.get<uint32_t>();
		if (value > uint32_t(last)) throw std::runtime_error("Invalid shader state");
		return T(value);
	}

	CompiledShader Unpack(const Json& data)
	{
		CompiledShader shader;
		shader.name = data.at("name");
		for (auto& item : data.at("properties"))
		{
			ShaderProperty property;
			property.name = item.at("name");
			property.label = item.at("label");
			property.type = ReadEnum(item.at("type"), PropertyType::Texture);
			property.minimum = item.at("minimum");
			property.maximum = item.at("maximum");
			property.initial = ShaderValues::Read(item.at("value"));
			if (!ShaderValues::Accepts(property.type, property.initial)) throw std::runtime_error("Invalid shader property " + property.name);
			shader.properties.push_back(std::move(property));
		}
		auto& state = data.at("state");
		shader.state.blend = ReadEnum(state.at(0), Graphics::BlendMode::Multiply);
		shader.state.cull = ReadEnum(state.at(1), Graphics::CullMode::Back);
		shader.state.depthWrite = state.at(2);
		Graphics::ProgramCode code;
		code.vertex = data.at("vertex").get<std::vector<uint32_t>>();
		code.fragment = data.at("fragment").get<std::vector<uint32_t>>();
		code.vertexEntry = data.at("vertexEntry");
		code.fragmentEntry = data.at("fragmentEntry");
		shader.program = Graphics::Reflect(std::move(code));
		return shader;
	}
}

Shader::Shader(CompiledShader shader, std::string id) : id(std::move(id)), compiled(std::move(shader))
{
	handle = Graphics::CreateProgram(compiled.program);
}

Shader::~Shader()
{
	Graphics::Destroy(handle);
}

void Shader::Replace(CompiledShader next)
{
	const auto replacement = Graphics::CreateProgram(next.program);
	Graphics::Destroy(handle);
	handle = replacement;
	compiled = std::move(next);
	++revision;
}

const ShaderProperty* Shader::FindProperty(const std::string& name) const
{
	auto it = std::ranges::find(compiled.properties, name, &ShaderProperty::name);
	return it == compiled.properties.end() ? nullptr : &*it;
}

bool Shader::Uses(const std::string& name) const
{
	return FindProperty(name) || std::ranges::contains(compiled.program.uniforms, name, &Graphics::Uniform::name) ||
		std::ranges::contains(compiled.program.textures, name, &Graphics::TextureField::name);
}

void Shader::SetCompiler(Compiler callback)
{
	compiler = callback;
}

CompiledShader Shader::Compile(const std::string& source, const std::string& path)
{
	if (!compiler) throw std::runtime_error("Shader source compilation requires the editor.");
	return compiler(source, path);
}

std::string Shader::Encode(const CompiledShader& shader, const std::string& source)
{
	Json properties = Json::array();
	for (auto& property : shader.properties)
	{
		properties.push_back({{"name", property.name}, {"label", property.label}, {"type", property.type},
			{"minimum", property.minimum}, {"maximum", property.maximum}, {"value", ShaderValues::Write(property.initial)}});
	}
	const auto& state = shader.state;
	const auto& program = shader.program;
	Json data = {{"contract", contract}, {"source", source}, {"name", shader.name}, {"properties", properties},
		{"state", Json::array({state.blend, state.cull, state.depthWrite})},
		{"vertexEntry", program.vertexEntry}, {"fragmentEntry", program.fragmentEntry},
		{"vertex", program.vertex}, {"fragment", program.fragment}};
	const auto bytes = Json::to_cbor(data);
	return magic + std::string(bytes.begin(), bytes.end());
}

CompiledShader Shader::Decode(const std::string& bytes)
{
	try
	{
		return Unpack(ReadPackage(bytes));
	}
	catch (const std::exception& e)
	{
		throw std::runtime_error(std::string("Invalid compiled game shader. ") + e.what());
	}
}

std::optional<CompiledShader> Shader::DecodeCache(const std::string& bytes, const std::string& source)
{
	try
	{
		const auto data = ReadPackage(bytes);
		if (data.at("source") != source) return std::nullopt;
		return Unpack(data);
	}
	catch (const std::exception&)
	{
		return std::nullopt; // Compile from source instead.
	}
}
