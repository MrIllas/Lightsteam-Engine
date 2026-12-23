#include "Shader.h"
#include "GameConfig.h"
#include "ShaderUniform.h"
#include "TextureImporter.h"
#include "ModuleRenderer3D.h"
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <cstring>

namespace {
using Json = nlohmann::json;
decltype(&Graphics::compile) compiler = nullptr;
Graphics::Program compileSource(const std::string& vertex, const std::string& fragment)
{
    if (!compiler) throw std::runtime_error("Shader source compilation requires the editor.");
    return compiler(vertex, fragment);
}

std::string readSource(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("Cannot open shader: ") + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

Graphics::Program build(const std::string& source)
{
    return compileSource("#define VERTEX_PROGRAM\n" + source, "#define FRAGMENT_PROGRAM\n" + source);
}

bool decode(std::istream& in, const std::string* source, Graphics::Program& program)
{
    char magic[4];
    if (!in.read(magic,4) || memcmp(magic,"LSV1",4)) return false;
    try {
        auto j = Json::from_cbor(in);
        if (source && (!j.contains("contract") || j.at("source") != *source)) return false;
        if (j.contains("contract") && j.at("contract")!=2) throw std::runtime_error("Unsupported shader contract");
        auto word=[](const Json& n) {
            if (!n.is_number_unsigned() || n.get<uint64_t>()>UINT32_MAX)
                throw std::runtime_error("Invalid shader word");
            return n.get<uint32_t>();
        };
        auto module=[&](const Json& words, std::vector<uint32_t>& code) {
            if (!words.is_array() || words.size()>4*1024*1024) throw std::runtime_error("Invalid shader size");
            for (const auto& n:words) code.push_back(word(n));
        };
        module(j.at("vertex"), program.vertex);
        module(j.at("fragment"), program.fragment);
        program.attributes = word(j.at("attributes"));
        program.blockSize = word(j.at("bytes"));
        if (!j.at("fields").is_array() || j.at("fields").size()>16400) throw std::runtime_error("Invalid shader fields");
        for (auto& f : j.at("fields")) {
            if (!f.is_array() || f.size()!=4) throw std::runtime_error("Invalid shader field");
            program.uniforms.push_back({f.at(0),Graphics::ValueType(word(f.at(1))),word(f.at(2)),word(f.at(3))});
        }
        Graphics::validateProgram(program);
        return true;
    } catch (const std::exception& e) {
        if (!source) throw std::runtime_error(std::string("Invalid compiled game shader. ")+e.what());
        return false;
    }
}
}

Shader::Shader(std::string fragment, std::string vertex, std::string label) : name(std::move(label))
{
    install(compileSource(vertex,fragment));
}

Shader::Shader(const char* path, std::string label, const std::string& cache)
    : name(std::move(label)), source(readSource(path))
{
    Graphics::Program compiled;
    std::ifstream in(cache, std::ios::binary);
    loadedCache = in && decode(in, &source, compiled);
    if (loadedCache) install(std::move(compiled));
    else try { install(build(source)); }
    catch (const std::exception& e) { throw std::runtime_error(std::string(path)+" - "+e.what()); }
}

Shader::~Shader() { Graphics::destroy(ID); }

void Shader::install(Graphics::Program next)
{
    std::vector<uint8_t> block(next.blockSize);
    std::vector<Graphics::Handle> samplers;
    for (auto& u : next.uniforms) if (u.type == Graphics::Sampler2D) samplers.push_back(0);
    decltype(indices) fields;
    for (size_t i=0;i<next.uniforms.size();++i) fields.emplace(next.uniforms[i].name,i);
    Graphics::Handle replacement;
    try { replacement = Graphics::createProgram(next); }
    catch (const std::exception& e) { throw std::runtime_error(name+" - "+e.what()); }
    indices.swap(fields);
    Graphics::destroy(ID);
    ID = replacement;
    data.swap(block);
    textures.swap(samplers);
    program = std::move(next);
}

bool Shader::Recompile(const char* path, std::string label)
{
    auto text = readSource(path);
    try { install(build(text)); }
    catch (const std::exception& e) { throw std::runtime_error(std::string(path)+" - "+e.what()); }
    loadedCache = false;
    source.swap(text);
    name.swap(label);
    return true;
}

static std::string encode(const Graphics::Program& program, const std::string& source)
{
    Json fields = Json::array();
    for (auto& u : program.uniforms) fields.push_back({u.name,u.type,u.offset,u.size});
    auto bytes = Json::to_cbor({{"contract",2},{"source",source},{"vertex",program.vertex},{"fragment",program.fragment},
        {"bytes",program.blockSize},{"attributes",program.attributes},{"fields",fields}});
    return "LSV1" + std::string(bytes.begin(),bytes.end());
}

std::string Shader::GetBinary() const { return encode(program, source); }

void Shader::SetCompiler(decltype(&Graphics::compile) callback) { compiler = callback; }

std::string Shader::PackProgram(const Graphics::Program& program) { return encode(program, {}); }

std::string Shader::CompileForPlayer(const std::string& text)
{
    return encode(build(text), {}); // Strip original GLSL from game packages.
}

Graphics::Program Shader::LoadProgram(const std::string& path)
{
    try { return DecodeProgram(GameFiles::load(path)); }
    catch (const std::exception& e) { throw std::runtime_error(path+" - "+e.what()); }
}

Graphics::Program Shader::DecodeProgram(const std::string& bytes)
{
    std::istringstream in(bytes);
    Graphics::Program program;
    if (!decode(in, nullptr, program)) throw std::runtime_error("Invalid compiled game shader.");
    return program;
}

Shader::Shader(Graphics::Program compiled, std::string label) : name(std::move(label)), loadedCache(true)
{
    install(std::move(compiled));
}

void Shader::VariableParser(std::vector<ShaderUniform*>& uniforms)
{
    for (auto& u : program.uniforms) {
        auto field = std::make_unique<ShaderUniform>();
        field->name = u.name;
        field->type = u.type;
        field->index = int(uniforms.size());
        field->read = int(u.name.size());
        field->size = 1;
        field->VariableSetting();
        uniforms.push_back(field.get());
        field.release();
    }
}

void Shader::Use()
{
    std::fill(data.begin(), data.end(), 0);
    std::fill(textures.begin(), textures.end(), 0);
}

void Shader::Draw(Graphics::Handle mesh, bool lines)
{
    auto props = RenderProperties::Instance();
    Graphics::draw(mesh, ID, {lines,props->wireframe,props->depthTest,props->cullFace}, data, textures);
}

size_t Shader::UniformIndex(const std::string& name) const
{
    auto it=indices.find(name);
    return it==indices.end() ? program.uniforms.size() : it->second;
}

void Shader::write(const std::string& key, const void* src, size_t size)
{
    auto index=UniformIndex(key);
    if (index==program.uniforms.size()) return;
    const auto& field=program.uniforms[index];
    if (field.type!=Graphics::Sampler2D && field.size==size) memcpy(data.data()+field.offset,src,size);
}

void Shader::SetBool(const std::string& key, bool b) { SetInt(key, b ? 1 : 0); }
void Shader::SetInt(const std::string& key, int i) { write(key,&i,sizeof(i)); }
void Shader::SetFloat(const std::string& key, float f) { write(key,&f,sizeof(f)); }
void Shader::SetDouble(const std::string& key, double d) { write(key,&d,sizeof(d)); }
void Shader::SetMat4(const std::string& key, const float* p) { write(key,p,16*sizeof(float)); }
void Shader::SetVec2(const std::string& key, const float* p) { write(key,p,2*sizeof(float)); }
void Shader::SetVec3(const std::string& key, const float* p) { write(key,p,3*sizeof(float)); }
void Shader::SetVec4(const std::string& key, const float* p) { write(key,p,4*sizeof(float)); }

void Shader::SetTexture(const std::string& key, Texture* texture)
{
    auto index=UniformIndex(key);
    if (index==program.uniforms.size()) return;
    const auto& field=program.uniforms[index];
    if (field.type==Graphics::Sampler2D) textures.at(field.offset)=texture ? texture->id : 0;
}
