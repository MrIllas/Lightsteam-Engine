#include "Graphics.h"
#include <shaderc/shaderc.hpp>
#include <spirv_reflect.h>
#include <algorithm>
#include <map>
#include <regex>
#include <stdexcept>

namespace Graphics {
namespace {
struct Field {
    std::string type, name;
};
const std::map<std::string, ValueType> types{
    {"bool", Bool}, {"int", Int}, {"uint", UInt}, {"float", Float}, {"double", Double},
    {"vec2", Vec2}, {"vec3", Vec3}, {"vec4", Vec4}, {"mat4", Mat4}, {"sampler2D", Sampler2D}
};

struct Reflection {
    SpvReflectShaderModule module{};
    explicit Reflection(const std::vector<uint32_t>& code)
    {
        if (spvReflectCreateShaderModule(code.size()*4, code.data(), &module) != SPV_REFLECT_RESULT_SUCCESS)
            throw std::runtime_error("Invalid SPIR-V");
    }
    ~Reflection() { spvReflectDestroyShaderModule(&module); }
};

struct Compiler {
    shaderc::Compiler compiler;
    shaderc::CompileOptions options;
    std::vector<Field> fields;
    std::map<std::string, unsigned> locations;
    std::string declarations;

    Compiler()
    {
        options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
        options.SetAutoMapLocations(true);
    }

    // Preprocess each stage first so inactive branches and comments never
    // contribute uniforms. Both stages receive exactly the same std140 layout.
    std::string preprocess(std::string source, bool vertex)
    {
        static const std::regex version(R"(#\s*version[^\n]*)");
        source = "#version 450\n" + std::regex_replace(source, version, "");
        auto result = compiler.PreprocessGlsl(source, vertex ? shaderc_vertex_shader : shaderc_fragment_shader,
            vertex ? "shader.vert" : "shader.frag", options);
        if (result.GetCompilationStatus() != shaderc_compilation_status_success)
            throw std::runtime_error(result.GetErrorMessage());
        std::string body(result.cbegin(), result.cend());
        body = std::regex_replace(body, version, "");
        body = std::regex_replace(body, std::regex(R"(\btexture2D\s*\()"), "texture(");
        static const std::regex uniform(R"(\buniform\s+(\w+)\s+(\w+)\s*;)");
        for (std::sregex_iterator it(body.begin(), body.end(), uniform), end; it != end; ++it) {
            Field field{(*it)[1], (*it)[2]};
            if (!types.contains(field.type)) throw std::runtime_error("Unsupported material type: " + field.type);
            auto found = std::find_if(fields.begin(), fields.end(), [&](auto& f){return f.name == field.name;});
            if (found == fields.end()) fields.push_back(field);
            else if (found->type != field.type) throw std::runtime_error("Conflicting uniform: " + field.name);
        }
        body = std::regex_replace(body, uniform, "");
        if (std::regex_search(body, std::regex(R"(\b(uniform|buffer)\b)")))
            throw std::runtime_error("Use individual engine uniforms, not resource blocks or arrays");

        // Match inter-stage locations by name rather than declaration order.
        static const std::regex varying(R"(\b(in|out)\s+(\w+)\s+(\w+)\s*;)");
        std::string out;
        size_t pos = 0;
        for (std::sregex_iterator it(body.begin(), body.end(), varying), end; it != end; ++it) {
            if ((*it)[1] != (vertex ? "out" : "in")) continue;
            const std::string name = (*it)[3];
            if (vertex) locations.emplace(name, static_cast<unsigned>(locations.size()));
            if (!locations.contains(name)) throw std::runtime_error("No vertex output for " + name);
            out.append(body, pos, it->position() - pos);
            out += "layout(location=" + std::to_string(locations.at(name)) + ") ";
            pos = it->position();
        }
        out.append(body, pos);
        if (vertex) {
            out = std::regex_replace(out, std::regex(R"(\bvoid\s+main\s*\()"), "void lightsteamVertex(");
            // MathGeoLib projections use a [-w,w] clip depth.
            out += "\nvoid main(){lightsteamVertex();gl_Position.z=(gl_Position.z+gl_Position.w)*0.5;}\n";
        }
        return out;
    }

    std::vector<uint32_t> build(const std::string& body, bool vertex)
    {
        auto result = compiler.CompileGlslToSpv("#version 450\n" + declarations + body,
            vertex ? shaderc_vertex_shader : shaderc_fragment_shader, vertex ? "shader.vert" : "shader.frag", options);
        if (result.GetCompilationStatus() != shaderc_compilation_status_success)
            throw std::runtime_error(result.GetErrorMessage());
        return {result.cbegin(), result.cend()};
    }
};
}

Program compile(const std::string& vertex, const std::string& fragment)
{
    Compiler c;
    auto vs = c.preprocess(vertex, true);
    auto fs = c.preprocess(fragment, false);
    std::string members;
    unsigned binding = 1;
    for (auto& f : c.fields) {
        if (f.type == "sampler2D")
            c.declarations += "layout(set=0,binding=" + std::to_string(binding++) + ") uniform sampler2D " + f.name + ";\n";
        else members += f.type + " " + f.name + ";\n";
    }
    if (!members.empty()) c.declarations += "layout(std140,set=0,binding=0) uniform MaterialBlock{\n" + members + "};\n";
    Program program;
    program.vertex = c.build(vs, true);
    program.fragment = c.build(fs, false);
    Reflection v(program.vertex), f(program.fragment);
    for (unsigned i = 0; i < f.module.input_variable_count; ++i) {
        auto input = f.module.input_variables[i];
        if (input->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) continue;
        auto output = spvReflectGetOutputVariableByLocation(&v.module, input->location, nullptr);
        if (!output || input->format != output->format) throw std::runtime_error("Incompatible shader stage interfaces");
    }
    for (unsigned i = 0; i < v.module.input_variable_count; ++i) {
        auto input = v.module.input_variables[i];
        if (input->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) continue;
        if (input->location > 2) throw std::runtime_error("Unknown vertex input location");
        program.attributes |= 1u << input->location;
    }
    auto block = spvReflectGetDescriptorBinding(&v.module, 0, 0, nullptr);
    if (block) program.blockSize = block->block.padded_size;
    unsigned index = 0, texture = 0;
    for (auto& field : c.fields) {
        auto type = types.at(field.type);
        if (type == Sampler2D) {
            program.uniforms.push_back({field.name, type, texture++, 0});
        } else {
            if (!block || index >= block->block.member_count) throw std::runtime_error("Missing material block member");
            auto& member = block->block.members[index++];
            program.uniforms.push_back({field.name, type, member.offset, member.size});
        }
    }
    validateProgram(program);
    return program;
}
}

