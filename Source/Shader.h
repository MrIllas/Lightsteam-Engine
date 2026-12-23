#pragma once
#include "Graphics.h"
#include <unordered_map>
class ShaderUniform;
struct Texture;

class Shader {
public:
    Shader(std::string fragment, std::string vertex, std::string name);
    explicit Shader(const char* path, std::string name = "Shader", const std::string& cache = {});
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    bool Recompile(const char* path, std::string name);
    std::string GetBinary() const;
    // Source compilation is supplied by the editor. Player packages carry SPIR-V.
    static void SetCompiler(decltype(&Graphics::compile) compiler);
    static std::string CompileForPlayer(const std::string& source);
    static std::string PackProgram(const Graphics::Program& program);
    static Graphics::Program LoadProgram(const std::string& path);
    static Graphics::Program DecodeProgram(const std::string& bytes);
    Shader(Graphics::Program program, std::string name);
    bool LoadedCache() const { return loadedCache; }
    void Use();
    void Draw(Graphics::Handle mesh, bool lines);
    void Draw(Graphics::Handle mesh, Graphics::DrawOptions options) { Graphics::draw(mesh,ID,options,data,textures); }
    void SetBool(const std::string&, bool);
    void SetInt(const std::string&, int);
    void SetFloat(const std::string&, float);
    void SetDouble(const std::string&, double);
    void SetMat4(const std::string&, const float*);
    void SetVec2(const std::string&, const float*);
    void SetVec3(const std::string&, const float*);
    void SetVec4(const std::string&, const float*);
    void SetTexture(const std::string&, Texture*);
    size_t UniformIndex(const std::string& name) const;
    void VariableParser(std::vector<ShaderUniform*>& uniforms);
    Graphics::Handle ID = 0;
    std::string uuid, name;
private:
    void install(Graphics::Program program);
    void write(const std::string&, const void*, size_t);
    Graphics::Program program;
    std::unordered_map<std::string,size_t> indices;
    std::vector<uint8_t> data;
    std::vector<Graphics::Handle> textures;
    std::string source;
    bool loadedCache = false;
};
