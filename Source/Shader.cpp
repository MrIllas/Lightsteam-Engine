#include "Shader.h"
#include "ShaderUniform.h"
#include "TextureImporter.h"
#include "ModuleRenderer3D.h"
#include <fstream>
#include <stdexcept>
#include <cstring>

namespace {
using Json = nlohmann::json;

std::string readSource(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("Cannot open shader: ") + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

Graphics::Program build(const std::string& source)
{
    return Graphics::compile("#define VERTEX_PROGRAM\n" + source, "#define FRAGMENT_PROGRAM\n" + source);
}

bool cached(const std::string& path, const std::string& source, Graphics::Program& program)
{
    if (path.empty()) return false;
    std::ifstream in(path,std::ios::binary);
    char magic[4];
    if (!in.read(magic,4) || memcmp(magic,"LSV1",4)) return false;
    try {
        auto j = Json::from_cbor(in);
        if (j.at("source") != source) return false;
        program.vertex = j.at("vertex").get<std::vector<uint32_t>>();
        program.fragment = j.at("fragment").get<std::vector<uint32_t>>();
        program.attributes = j.at("attributes");
        program.blockSize = j.at("bytes");
        if (program.vertex.size() < 5 || program.fragment.size() < 5 ||
            program.vertex.front() != 0x07230203 || program.fragment.front() != 0x07230203) return false;
        for (auto& f : j.at("fields")) {
            Graphics::Uniform field{f.at(0),f.at(1).get<Graphics::ValueType>(),f.at(2),f.at(3)};
            if (field.type == Graphics::Sampler2D ? field.offset >= 16 :
                uint64_t(field.offset) + field.size > program.blockSize) return false;
            program.uniforms.push_back(field);
        }
        return true;
    } catch (const Json::exception&) {
        return false;
    }
}
}

Shader::Shader(std::string fragment, std::string vertex, std::string label) : name(std::move(label))
{
    install(Graphics::compile(vertex,fragment));
}

Shader::Shader(const char* path, std::string label, const std::string& cache)
    : name(std::move(label)), source(readSource(path))
{
    Graphics::Program compiled;
    loadedCache = cached(cache,source,compiled);
    if (loadedCache) install(std::move(compiled));
    else install(build(source));
}

Shader::~Shader() { Graphics::destroy(ID); }

void Shader::install(Graphics::Program next)
{
    std::vector<uint8_t> block(next.blockSize);
    std::vector<Graphics::Handle> samplers;
    for (auto& u : next.uniforms) if (u.type == Graphics::Sampler2D) samplers.push_back(0);
    auto replacement = Graphics::createProgram(next);
    Graphics::destroy(ID);
    ID = replacement;
    data.swap(block);
    textures.swap(samplers);
    program = std::move(next);
}

bool Shader::Recompile(const char* path, std::string label)
{
    auto text = readSource(path);
    install(build(text)); // Keep the live pipeline until compilation and pipeline creation succeed.
    loadedCache = false;
    source.swap(text);
    name.swap(label);
    return true;
}

std::string Shader::GetBinary() const
{
    Json fields = Json::array();
    for (auto& u : program.uniforms) fields.push_back({u.name,u.type,u.offset,u.size});
    auto bytes = Json::to_cbor({{"source",source},{"vertex",program.vertex},{"fragment",program.fragment},
        {"bytes",program.blockSize},{"attributes",program.attributes},{"fields",fields}});
    return "LSV1" + std::string(bytes.begin(),bytes.end());
}

void Shader::VariableParser(std::vector<ShaderUniform*>& uniforms)
{
    for (auto& u : program.uniforms) {
        auto field = new ShaderUniform();
        field->name = u.name;
        field->type = u.type;
        field->index = int(uniforms.size());
        field->read = int(u.name.size());
        field->size = 1;
        field->VariableSetting();
        uniforms.push_back(field);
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

void Shader::write(const std::string& key, const void* src, size_t size)
{
    for (auto& field : program.uniforms)
        if (field.name == key && field.size == size) {
            memcpy(data.data()+field.offset,src,size);
            return;
        }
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
    for (auto& u : program.uniforms)
        if (u.name == key && u.type == Graphics::Sampler2D)
            textures.at(u.offset) = texture ? texture->id : 0;
}
