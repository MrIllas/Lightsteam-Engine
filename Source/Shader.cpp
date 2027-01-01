#include "Shader.h"
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
#include "RenderingPackage.h"
#endif
#include "GameConfig.h"
#include "GraphicsDepth.h"
#include "ModuleFileSystem.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;
	constexpr const char magic[] = "LSV1";
	constexpr int contract = 12;
	Shader::Compiler compiler = nullptr;

	uint64_t CacheVersion()
	{
#if defined(LIGHTSTEAM_PLAYER_PIPELINE)
		throw std::logic_error("The source shader cache requires the editor.");
#else
		static const uint64_t version = []
		{
			// Include generated code and the deployed compiler, even when the asset is unchanged.
			uint64_t hash = 14695981039346656037ull;
			for (const std::pair<const std::string, std::string>& pathEntry : RenderingPackage::Files())
			{
				const std::string& path = pathEntry.first;
				const std::string& text = pathEntry.second;
				if (path.ends_with(".shader") || path.starts_with("Templates/"))
					continue;
				for (unsigned char c : path)
					hash = (hash ^ c) * 1099511628211ull;
				for (unsigned char c : text)
				{
					hash = (hash ^ c) * 1099511628211ull;
				}
			}
			std::error_code error;
			std::filesystem::path dxc = GameFiles::Binaries() / "dxcompiler.dll";
			std::filesystem::file_time_type stamp = std::filesystem::last_write_time(dxc, error);
			if (!error)
				hash ^= uint64_t(stamp.time_since_epoch().count());
			return hash;
		}();
		return version;
#endif
	}

	Json ReadPackage(const std::string& bytes)
	{
		if (!bytes.starts_with(magic))
			throw std::runtime_error("Unknown file type");
		nlohmann::ordered_json data = Json::from_cbor(bytes.begin() + 4, bytes.end());
		if (data.at("contract") != contract)
			throw std::runtime_error("Unsupported shader contract");
		return data;
	}

	template<class T> T ReadEnum(const Json& data, T last)
	{
		const unsigned int value = data.get<uint32_t>();
		if (value > uint32_t(last))
			throw std::runtime_error("Invalid shader state");
		return T(value);
	}

	Graphics::Program ReadProgram(const Json& data, bool depthOnly, bool raySurface = false)
	{
		Graphics::ProgramCode code;
		code.vertex = data.at("vertex").get<std::vector<uint32_t>>();
		code.fragment = data.at("fragment").get<std::vector<uint32_t>>();
		code.vertexEntry = data.at("vertexEntry");
		code.fragmentEntry = data.at("fragmentEntry");
		if (raySurface)
			return Graphics::ReflectRaySurface(std::move(code));
		if (depthOnly)
			return Graphics::ReflectDepth(std::move(code));
		return Graphics::Reflect(std::move(code));
	}

	CompiledShader Unpack(const Json& data)
	{
		CompiledShader shader;
		shader.name = data.at("name");
		shader.features.mask = data.at("features").get<uint32_t>();
		if (shader.features.mask >> ShaderFeatures::Names().size())
			throw std::runtime_error("Unknown shader feature");
		shader.boundsPadding = data.value("boundsPadding", 0.f);
		if (!std::isfinite(shader.boundsPadding) || (shader.boundsPadding < 0 && shader.boundsPadding != -1))
			throw std::runtime_error("Invalid shader bounds padding");
		for (const nlohmann::ordered_json& item : data.at("properties"))
		{
			ShaderProperty property;
			property.name = item.at("name");
			property.label = item.at("label");
			property.type = ReadEnum(item.at("type"), PropertyType::Texture);
			property.minimum = item.at("minimum");
			property.maximum = item.at("maximum");
			property.initial = ShaderValues::Read(item.at("value"));
			property.semantic = item.at("semantic");
			if (!property.semantic.empty())
			{
				const std::vector<ShaderValues::Semantic>& slots = ShaderValues::Semantics();
				std::vector<ShaderValues::Semantic>::const_iterator slot =
					std::ranges::find(slots, property.semantic, &ShaderValues::Semantic::name);
				if (slot == slots.end() || !slot->Accepts(property.type) ||
					std::ranges::contains(shader.properties, property.semantic, &ShaderProperty::semantic))
					throw std::runtime_error("Invalid material semantic " + property.semantic);
			}
			if (!ShaderValues::Accepts(property.type, property.initial))
				throw std::runtime_error("Invalid shader property " + property.name);
			shader.properties.push_back(std::move(property));
		}
		const nlohmann::ordered_json& state = data.at("state");
		shader.state.blend = ReadEnum(state.at(0), Graphics::BlendMode::Multiply);
		shader.state.cull = ReadEnum(state.at(1), Graphics::CullMode::Back);
		shader.state.depthWrite = state.at(2);
		if (data.contains("generator"))
		{
			if (shader.features.mask || !shader.properties.empty() || !data.at("passes").empty() || !data.at("vertex").empty() ||
				!data.at("fragment").empty())
			{
				throw std::runtime_error("A texture generator cannot have material properties or graphics stages");
			}
			shader.program = Graphics::ReflectGenerator(data.at("generator").get<std::vector<uint32_t>>());
			return shader;
		}
		shader.program = ReadProgram(data, shader.name == Shader::shadow);
		if (shader.program.instanced)
			throw std::runtime_error("The forward program must support a single object");
		for (const nlohmann::ordered_json& entry : data.at("passes"))
		{
			const ShaderPass pass = ReadEnum(entry.at("pass"), ShaderPass::RaySurface);
			if (pass == ShaderPass::Forward || shader.passes.contains(pass))
			{
				throw std::runtime_error("Invalid surface pass");
			}
			Graphics::Program program =
				ReadProgram(entry, pass == ShaderPass::Depth || pass == ShaderPass::Shadow, pass == ShaderPass::RaySurface);
			if (program.instanced != (pass == ShaderPass::Instanced))
				throw std::runtime_error("Invalid surface instance layout");
			shader.passes.emplace(pass, std::move(program));
		}
		return shader;
	}

	ShaderPass SharedPass(const CompiledShader& shader, ShaderPass pass)
	{
		if (pass == ShaderPass::Shadow && !shader.passes.contains(pass))
			return ShaderPass::Depth;
		return pass;
	}
}

std::span<const char* const> ShaderFeatures::Names()
{
	static constexpr const char* names[] = {
		"decal", "refraction", "subsurface", "instanceColor", "staticCoverage", "reflectionReplay", "materialRoughness", "vertexColor"};
	static_assert(std::size(names) == size_t(ShaderFeature::VertexColor) + 1);
	return names;
}

bool ShaderFeatures::Has(ShaderFeature feature) const
{
	return (mask & (1u << uint32_t(feature))) != 0;
}

std::vector<std::string> ShaderFeatures::List() const
{
	std::vector<std::string> result;
	const std::span<const char* const> names = Names();
	for (size_t i = 0; i < names.size(); ++i)
	{
		if (Has(ShaderFeature(i)))
			result.emplace_back(names[i]);
	}
	return result;
}

Shader::Shader(CompiledShader shader, std::string id) : id(std::move(id)), compiled(std::move(shader))
{
	handle = Graphics::CreateProgram(compiled.program);
}

Shader::~Shader()
{
	for (std::pair<const ShaderPass, unsigned int>& passEntry : passHandles)
	{
		unsigned int& program = passEntry.second;
		Graphics::Destroy(program);
	}
	Graphics::Destroy(handle);
}

void Shader::Replace(CompiledShader next)
{
	const Graphics::Handle replacement = Graphics::CreateProgram(next.program);
	for (std::pair<const ShaderPass, unsigned int>& passEntry : passHandles)
	{
		unsigned int& program = passEntry.second;
		Graphics::Destroy(program);
	}
	passHandles.clear();
	Graphics::Destroy(handle);
	handle = replacement;
	compiled = std::move(next);
	++revision;
}

bool Shader::HasPass(ShaderPass pass) const
{
	return !IsGenerator() && (pass == ShaderPass::Forward || compiled.passes.contains(SharedPass(compiled, pass)));
}

const Graphics::Program& Shader::PassProgram(ShaderPass pass) const
{
	if (pass == ShaderPass::Forward)
		return compiled.program;
	return compiled.passes.at(SharedPass(compiled, pass));
}

Graphics::Handle Shader::PassHandle(ShaderPass pass) const
{
	if (!HasPass(pass))
		return 0;
	if (pass == ShaderPass::Forward)
		return handle;
	unsigned int& program = passHandles[SharedPass(compiled, pass)];
	if (!program)
		program = Graphics::CreateProgram(PassProgram(pass));
	return program;
}

const ShaderProperty* Shader::FindProperty(const std::string& name) const
{
	std::vector<ShaderProperty>::const_iterator it = std::ranges::find(compiled.properties, name, &ShaderProperty::name);
	return it == compiled.properties.end() ? nullptr : &*it;
}

bool Shader::Uses(const std::string& name) const
{
	auto uses = [&](const Graphics::Program& program)
	{
		return std::ranges::contains(program.uniforms, name, &Graphics::Uniform::name) ||
			std::ranges::contains(program.textures, name, &Graphics::TextureField::name);
	};
	if (FindProperty(name) || uses(compiled.program))
		return true;
	for (const std::pair<const ShaderPass, Graphics::Program>& roleEntry : compiled.passes)
	{
		const Graphics::Program& pass = roleEntry.second;
		if (uses(pass))
			return true;
	}
	return false;
}

const ShaderProperty* Shader::FindSemantic(std::string_view semantic) const
{
	if (semantic.empty())
		return nullptr;
	std::vector<ShaderProperty>::const_iterator it = std::ranges::find(compiled.properties, semantic, &ShaderProperty::semantic);
	return it == compiled.properties.end() ? nullptr : &*it;
}

void Shader::SetCompiler(Compiler callback)
{
	compiler = callback;
}

CompiledShader Shader::Compile(const std::string& source, const std::string& path)
{
	if (!compiler)
		throw std::runtime_error("Shader source compilation requires the editor.");
	return compiler(source, path);
}

std::string Shader::Encode(const CompiledShader& shader, const std::string& source, const std::string& path)
{
	Json properties = Json::array();
	for (const ShaderProperty& property : shader.properties)
	{
		properties.push_back({{"name", property.name}, {"label", property.label}, {"type", property.type}, {"semantic", property.semantic},
			{"minimum", property.minimum}, {"maximum", property.maximum}, {"value", ShaderValues::Write(property.initial)}});
	}
	const Graphics::RenderState& state = shader.state;
	const Graphics::Program& program = shader.program;
	Json data = {{"contract", contract}, {"source", source}, {"name", shader.name}, {"properties", properties},
		{"state", Json::array({state.blend, state.cull, state.depthWrite})}, {"vertexEntry", program.vertexEntry},
		{"fragmentEntry", program.fragmentEntry}, {"vertex", program.vertex}, {"fragment", program.fragment}};
	data["passes"] = Json::array();
	data["boundsPadding"] = shader.boundsPadding;
	data["features"] = shader.features.mask;
	if (!program.generator.empty())
		data["generator"] = program.generator;
	for (const std::pair<const ShaderPass, Graphics::Program>& roleEntry : shader.passes)
	{
		const ShaderPass& role = roleEntry.first;
		const Graphics::Program& pass = roleEntry.second;
		data["passes"].push_back({{"pass", role}, {"vertexEntry", pass.vertexEntry}, {"fragmentEntry", pass.fragmentEntry},
			{"vertex", pass.vertex}, {"fragment", pass.fragment}});
	}
	if (!source.empty())
	{
		data["cacheVersion"] = CacheVersion();
		data["includes"] = shader.includes;
		data["path"] = path;
	}
	const std::vector<unsigned char> bytes = Json::to_cbor(data);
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

std::optional<CompiledShader> Shader::DecodeCache(const std::string& bytes, const std::string& source, const std::string& path)
{
	try
	{
		const nlohmann::ordered_json data = ReadPackage(bytes);
		if (data.at("source") != source || data.at("path") != path || data.at("cacheVersion") != CacheVersion())
			return std::nullopt;
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE)
		if (data.at("name") == Shader::splat && path != Shader::splat)
			return std::nullopt;
#endif
		std::map<std::string, std::string> includes = data.at("includes").get<std::map<std::string, std::string>>();
		for (const std::pair<const std::string, std::string>& includeEntry : includes)
		{
			const std::string& include = includeEntry.first;
			const std::string& content = includeEntry.second;
			if (ReadInclude(include) != content)
				return std::nullopt;
		}
		CompiledShader shader = Unpack(data);
		shader.includes = std::move(includes);
		return shader;
	}
	catch (const std::exception&)
	{
		return std::nullopt; // Compile from source instead.
	}
}

std::string Shader::ReadInclude(const std::string& path, const IncludeAccess& canRead)
{
	namespace fs = std::filesystem;
	const std::filesystem::path file = fs::weakly_canonical(fs::path(std::u8string(path.begin(), path.end())));
	const std::u8string name = fs::relative(file, fs::current_path()).generic_u8string();
	const std::string relative(name.begin(), name.end());
	const std::filesystem::path extension = file.extension();
	const bool readable = canRead ? canRead(relative) : FileSystemProperties::Instance()->CanUserRead(relative);
	if (!readable || (_wcsicmp(extension.c_str(), L".hlsl") && _wcsicmp(extension.c_str(), L".hlsli")))
	{
		throw std::runtime_error("Use an accessible .hlsl or .hlsli file in the project Library");
	}
	if (fs::file_size(file) > 4 * 1024 * 1024)
		throw std::runtime_error("Shader include exceeds 4 MiB");
	return GameFiles::Read(file);
}

const std::string& Shader::Id() const
{
	return id;
}

const std::string& Shader::Name() const
{
	return compiled.name;
}

const std::vector<ShaderProperty>& Shader::Properties() const
{
	return compiled.properties;
}

const ShaderFeatures& Shader::Features() const
{
	return compiled.features;
}

const Graphics::RenderState& Shader::State() const
{
	return compiled.state;
}

float Shader::BoundsPadding() const
{
	return compiled.boundsPadding;
}

const Graphics::Program& Shader::Program() const
{
	return compiled.program;
}

bool Shader::IsGenerator() const
{
	return !compiled.program.generator.empty();
}

Graphics::Handle Shader::Handle() const
{
	return handle;
}

const std::map<std::string, std::string>& Shader::Includes() const
{
	return compiled.includes;
}

uint64_t Shader::Revision() const
{
	return revision;
}
