#include "Graphics.h"
#include <spirv_reflect.h>
#include <cstring>
#include <stdexcept>
#include <set>
#include <map>

namespace Graphics {
namespace {
struct Module {
    SpvReflectShaderModule data{};
    Module(const std::vector<uint32_t>& code, const char* stage) try
    {
        if (code.size()<6 || code[0]!=0x07230203 || code[1]>0x10600 || !code[3] || code[4])
            throw std::runtime_error("Invalid SPIR-V header");
        for (size_t i=5;i<code.size();) {
            auto words=code[i]>>16;
            if (!words || words>code.size()-i) throw std::runtime_error("Invalid SPIR-V instruction length");
            i+=words;
        }
        if (spvReflectCreateShaderModule(code.size()*4,code.data(),&data)!=SPV_REFLECT_RESULT_SUCCESS)
            throw std::runtime_error("Invalid SPIR-V module");
    }
    catch (const std::runtime_error& e) { throw std::runtime_error(std::string(stage)+" shader - "+e.what()); }
    ~Module() { spvReflectDestroyShaderModule(&data); }
};

bool matches(const Uniform& u, const SpvReflectBlockVariable& member)
{
    if (!member.type_description || !member.name || u.name!=member.name ||
        member.offset!=u.offset || member.size!=u.size || member.array.dims_count || member.member_count) return false;
    auto& n=member.numeric;
    auto flags=member.type_description->type_flags;
    if (u.type==Mat4) return (flags & SPV_REFLECT_TYPE_FLAG_FLOAT) && n.scalar.width==32 &&
        n.matrix.row_count==4 && n.matrix.column_count==4 && n.matrix.stride==16 &&
        (member.decoration_flags & SPV_REFLECT_DECORATION_COLUMN_MAJOR) && u.size==64;
    if (flags & SPV_REFLECT_TYPE_FLAG_MATRIX) return false;
    if (u.type>=Vec2 && u.type<=Vec4)
        return (flags & SPV_REFLECT_TYPE_FLAG_FLOAT) && n.scalar.width==32 &&
            n.vector.component_count==2u+u.type-Vec2 && u.size==4*n.vector.component_count;
    if (flags & SPV_REFLECT_TYPE_FLAG_VECTOR) return false;
    if (u.type==Double) return (flags & SPV_REFLECT_TYPE_FLAG_FLOAT) && n.scalar.width==64 && u.size==8;
    if (n.scalar.width!=32 || u.size!=4) return false;
    if (u.type==Float) return (flags & SPV_REFLECT_TYPE_FLAG_FLOAT)!=0;
    // GLSL bool in uniform storage lowers to unsigned 32-bit data.
    return (u.type==Int || u.type==UInt || u.type==Bool) && (flags & SPV_REFLECT_TYPE_FLAG_INT) &&
        n.scalar.signedness==(u.type==Int);
}

using Interface=std::map<uint32_t,SpvReflectFormat>;
Interface interfaceOf(SpvReflectInterfaceVariable** variables, uint32_t count, const char* label)
{
    Interface fields;
    for (uint32_t i=0;i<count;++i) {
        auto& v=*variables[i];
        if (v.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) continue;
        if (v.array.dims_count || v.member_count || v.numeric.matrix.column_count || v.location>=32 ||
            (v.component && v.component!=UINT32_MAX) || v.numeric.scalar.width!=32 ||
            !fields.emplace(v.location,v.format).second) throw std::runtime_error(label);
    }
    return fields;
}
}

ProgramRequirements validateProgram(const Program& p, bool allowDouble)
{
    if (p.blockSize>65536) throw std::runtime_error("Material block exceeds supported size");
    std::set<std::string> names;
    std::vector<const Uniform*> values, samplers;
    uint32_t end=0;
    for (auto& u:p.uniforms) {
        if (u.name.empty() || !names.insert(u.name).second ||
            ((u.name=="Model" || u.name=="View" || u.name=="Projection") && u.type!=Mat4) ||
            (u.name=="LssTime" && u.type!=Float)) throw std::runtime_error("Invalid or duplicate uniform "+u.name);
        if (u.type==Sampler2D) {
            if (u.size || u.offset!=samplers.size() || u.offset>=16) throw std::runtime_error("Invalid sampler "+u.name);
            samplers.push_back(&u);
        } else {
            if (u.offset<end || !u.size || uint64_t(u.offset)+u.size>p.blockSize)
                throw std::runtime_error("Invalid uniform range "+u.name);
            end=u.offset+u.size;
            values.push_back(&u);
        }
    }
    if (values.empty() != (p.blockSize==0)) throw std::runtime_error("Invalid material block metadata");
    bool usesDouble=false;
    Module vertex(p.vertex,"Vertex"), fragment(p.fragment,"Fragment");
    for (auto* m : {&vertex.data,&fragment.data}) {
        const bool vs=m==&vertex.data;
        std::string stage=vs?"Vertex shader - ":"Fragment shader - ";
        if (m->entry_point_count!=1 || !m->entry_point_name || strcmp(m->entry_point_name,"main") ||
            m->shader_stage!=(vs?SPV_REFLECT_SHADER_STAGE_VERTEX_BIT:SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT) ||
            m->push_constant_block_count || m->spec_constant_count)
            throw std::runtime_error(stage+"unsupported entry point or constants");
        for (uint32_t i=0;i<m->capability_count;++i) {
            auto cap=m->capabilities[i].value;
            if (cap==SpvCapabilityFloat64) {
                if (!allowDouble) throw std::runtime_error(stage+"device does not support shaderFloat64");
                usesDouble=true;
            } else if (cap!=SpvCapabilityShader && cap!=SpvCapabilityMatrix)
                throw std::runtime_error(stage+"unsupported capability "+std::to_string(cap));
        }
        if (m->descriptor_binding_count!=samplers.size()+!values.empty())
            throw std::runtime_error(stage+"descriptor count mismatch");
        std::set<uint32_t> bindings;
        for (uint32_t i=0;i<m->descriptor_binding_count;++i) {
            auto& d=m->descriptor_bindings[i];
            if (d.set || d.count!=1 || d.array.dims_count || !bindings.insert(d.binding).second)
                throw std::runtime_error(stage+"unsupported descriptor");
            if (d.binding) {
                if (d.binding>samplers.size() || !d.name || samplers[d.binding-1]->name!=d.name ||
                    d.descriptor_type!=SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
                    d.image.dim!=SpvDim2D || d.image.arrayed || d.image.ms || d.image.depth==1)
                    throw std::runtime_error(stage+"invalid texture binding");
            } else {
                if (d.descriptor_type!=SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                    d.block.member_count!=values.size() || d.block.padded_size!=p.blockSize)
                    throw std::runtime_error(stage+"invalid material layout");
                for (uint32_t j=0;j<values.size();++j)
                    if (!matches(*values[j],d.block.members[j]))
                        throw std::runtime_error(stage+"incorrect uniform "+values[j]->name);
            }
        }
    }
    auto& v=vertex.data;
    auto& f=fragment.data;
    uint32_t mask=0;
    for (auto [loc,fmt]:interfaceOf(v.input_variables,v.input_variable_count,"Invalid vertex input")) {
        if (loc>2 || (fmt!=SPV_REFLECT_FORMAT_R32_SFLOAT && fmt!=SPV_REFLECT_FORMAT_R32G32_SFLOAT &&
            fmt!=SPV_REFLECT_FORMAT_R32G32B32_SFLOAT && fmt!=SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT))
            throw std::runtime_error("Vertex shader requires 32-bit floating inputs at locations 0 to 2");
        mask|=1u<<loc;
    }
    if (p.attributes!=mask) throw std::runtime_error("Vertex attribute mask mismatch");
    auto outputs=interfaceOf(v.output_variables,v.output_variable_count,"Invalid vertex output");
    for (auto [loc,fmt]:interfaceOf(f.input_variables,f.input_variable_count,"Invalid fragment input"))
        if (!outputs.contains(loc) || outputs.at(loc)!=fmt) throw std::runtime_error("Stage interface mismatch");
    auto colors=interfaceOf(f.output_variables,f.output_variable_count,"Invalid fragment output");
    if (colors.size()!=1 || !colors.contains(0) || colors.at(0)!=SPV_REFLECT_FORMAT_R32G32B32A32_SFLOAT)
        throw std::runtime_error("Fragment shader requires a single vec4 color at location zero");
    return {usesDouble,p.blockSize,uint32_t(samplers.size())};
}
}
