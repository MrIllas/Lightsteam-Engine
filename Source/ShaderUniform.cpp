#include "ShaderUniform.h"
#include <stdint.h>

#include "ImGui/imgui.h"
#include "Graphics.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"

#include "TextureImporter.h"
#include "ModuleResources.h"

#include "ResourceTexture.h"
#include "ModuleResources.h"
#include "ModuleRenderer3D.h"

#include "Shader.h"
#include <cmath>
#include <memory>
#include <stdexcept>

#include "Application.h"
#include "GameTime.h"
ShaderUniform::ShaderUniform() = default;

ShaderUniform::~ShaderUniform()
{
	VariableDeleting();
}

void ShaderUniform::Update(Shader* shader)
{
	if (name == "LssTime")
	{
        shader->SetFloat(name,GameTime::RenderTime());
		return;
	}


	switch (type)
	{
	case Graphics::Bool: shader->SetBool(name, *static_cast<bool*>(value)); break;
	case Graphics::Int: shader->SetInt(name, *static_cast<int*>(value)); break;
	case Graphics::UInt: shader->SetInt(name, static_cast<int>(*static_cast<uint*>(value))); break;
	case Graphics::Float: shader->SetFloat(name, *static_cast<float*>(value)); break;
	case Graphics::Vec2: shader->SetVec2(name, &static_cast<float2*>(value)->At(0)); break;
	case Graphics::Vec3:	shader->SetVec3(name, &static_cast<float3*>(value)->At(0)); break;
	case Graphics::Vec4: shader->SetVec4(name, &static_cast<float4*>(value)->At(0)); break;
	case Graphics::Double: shader->SetDouble(name, *static_cast<double*>(value)); break;
	case Graphics::Sampler2D:
	{
        auto* tex=static_cast<Texture*>(value);
        shader->SetTexture(name,RenderProperties::Instance()->texture2D && tex && Graphics::isTexture(tex->id)?tex:nullptr);
	}
	break;
	case Graphics::Mat4: shader->SetMat4(name, &static_cast<float4x4*>(value)->v[0][0]);  break;
	}
}

bool ShaderUniform::isTexture(){ return type == Graphics::Sampler2D;}

void ShaderUniform::VariableSetting()
{
	switch (type)
	{
		case Graphics::Bool:
		{
			strType = "bool";
			bool* b = new bool(false);
			value = b;
		}
		break;
		case Graphics::Int:
		{
			strType = "int";
			int* i = new int(0);
			value = i;
		}
		break;
		case Graphics::UInt:
		{
			strType = "uint";
			uint* ui = new uint(0);
			value = ui;
		}
		break;
		case Graphics::Float:
		{
			strType = "float";
			float* f = new float(0.0f);
			value = f;
		}
		break;
		case Graphics::Vec2:
		{
			strType = "vec2";
			float2* f2 = new float2(0,0);
			value = f2;
		}
		break;
		case Graphics::Vec3:
		{
			strType = "vec3";
			float3* f3 = new float3(0,0,0);
			value = f3;
		}
		break;
		case Graphics::Vec4:
		{
			strType = "vec4";
			float4* f4 = new float4(0,0,0,0);
			value = f4;
		}
		break;
		case Graphics::Double:
		{
			strType = "double";
			double* d = new double(1.0);
			value = d;
		}
		break;
		case Graphics::Sampler2D:
		{
			strType = "sampler2D";
			Texture* s2d = new Texture();
			value = s2d;
		}
		break;
		case Graphics::Mat4:
		{
			strType = "mat4";
			float4x4* f44 = new float4x4(float4x4::identity);
			value = f44;
		}
		break;
	}
}

void ShaderUniform::VariableDeleting()
{
	if (!value) return;
	switch (type)
	{
		case Graphics::Bool:
		{
			bool* b = static_cast<bool*>(value);
			RELEASE(b);
		}
		break;
		case Graphics::Int:
		{
			int* i = static_cast<int*>(value);
			RELEASE(i);
		}
		break;
		case Graphics::UInt:
		{
			uint* ui = static_cast<uint*>(value);
			RELEASE(ui);
		}
		break;
		case Graphics::Float:
		{
			float* f = static_cast<float*>(value);
			RELEASE(f);
		}
		break;
		case Graphics::Vec2:
		{
			float2* f2 = static_cast<float2*>(value);
			RELEASE(f2);
		}
		break;
		case Graphics::Vec3:
		{
			float3* f3 = static_cast<float3*>(value);
			RELEASE(f3);
		}
		break;
		case Graphics::Vec4:
		{
			float4* f4 = static_cast<float4*>(value);
			RELEASE(f4);
		}
		break;
		case Graphics::Double:
		{
			double* d = static_cast<double*>(value);
			RELEASE(d);
		}
		break;
		case Graphics::Sampler2D:
		{
			Texture* s2d = static_cast<Texture*>(value);
			
			if (!s2d->resUuid.empty())
			{
				ResourceTexture* res = ResourceProperties::Instance()->Find<ResourceTexture>(s2d->resUuid.c_str());
				if (res && res->texture && res->texture->texture.id==s2d->id)
				{
					res->DecreaseRC();
				}
			}
			RELEASE(s2d);
			value = nullptr;
		}
		break;
		case Graphics::Mat4:
		{
			float4x4* f44 = static_cast<float4x4*>(value);
			RELEASE(f44);
		}
		break;
	}
    value=nullptr;
}

void ShaderUniform::HandleShaderGUI()
{
	if (name == "LssTime" || name == "Projection" || name == "View" || name == "Model") return;

	ImGui::Text("Type: %s", strType.c_str());
	std::string name = this->name + "##" + std::to_string(index);
	std::string aux;
	switch (type)
	{
	case Graphics::Bool:
	{
		ImGui::Checkbox(name.c_str(), static_cast<bool*>(value));
	}
	break;
	case Graphics::Int:
	{
		ImGui::InputInt(name.c_str(), static_cast<int*>(value));
	}
	break;
	case Graphics::UInt:
	{
		ImGui::InputScalar(name.c_str(), ImGuiDataType_U32, value);
	}
	break;
	case Graphics::Float:
	{
		ImGui::InputFloat(name.c_str(), static_cast<float*>(value));
	}
	break;
	case Graphics::Vec2:
	{
		ImGui::InputFloat2(name.c_str(), &static_cast<float2*>(value)->At(0));
	}
	break;
	case Graphics::Vec3:
	{
		if (name.contains("Colour") || name.contains("Color") || name.contains("color") || name.contains("colour"))
		{
			std::string popName = "ColorPicker##" + std::to_string(index);
			float4 color = { *static_cast<float3*>(value), 1.0f };
			if (ImGui::ColorButton(name.c_str(), (ImVec4&)color, 0, { 50, 50 }))
			{
				ImGui::OpenPopup(popName.c_str());
			}
			ImGui::SameLine();
			ImGui::Text(name.c_str());

			if (ImGui::BeginPopup(popName.c_str()))
			{
				ImGui::ColorPicker3(name.c_str(), (float*) static_cast<float3*>(value), 0 | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview);

				ImGui::EndPopup();
			}

		} else ImGui::InputFloat3(name.c_str(), &static_cast<float3*>(value)->At(0));
	}
	break;
	case Graphics::Vec4:
	{
		if (name.contains("Colour") || name.contains("Color") || name.contains("color") || name.contains("colour"))
		{
			float4 color = *static_cast<float4*>(value);
			if (ImGui::ColorButton(name.c_str(), (ImVec4&) color, 0, {50, 50}))
			{
				ImGui::OpenPopup(name.c_str());
			}
			ImGui::SameLine();
			ImGui::Text(name.c_str());

			if (ImGui::BeginPopup(name.c_str()))
			{
				ImGui::ColorPicker4(name.c_str(), (float*) static_cast<float4*>(value), 0 | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview);

				ImGui::EndPopup();
			}
		}
		else ImGui::InputFloat4(name.c_str(), &static_cast<float4*>(value)->At(0));
		
	}
	break;
	case Graphics::Double:
	{
		ImGui::InputDouble(name.c_str(), static_cast<double*>(value));
	}
	break;
	case Graphics::Sampler2D:
	{
		Texture* tex = static_cast<Texture*>(value);

		if (tex->id && !Graphics::isTexture(tex->id)) {
            missingTexture=tex->resUuid;
            *tex=Texture{};
        }
        if (!missingTexture.empty()) {
			ImGui::TextWrapped("Missing Texture: %s",missingTexture.c_str());
			ImGui::PushID(this);
            if (ResourceProperties::Instance()->Find<ResourceTexture>(missingTexture.c_str())) {
                if (ImGui::SmallButton("Retry texture")) {
                    nlohmann::JsonData saved;
                    saved.data=GetJSON();
                    try { SetJSON(saved,false); }
                    catch (const std::exception& e) { LOG(LOG_TYPE::ERRO,"Could not restore texture: %s",e.what()); }
                    tex=static_cast<Texture*>(value);
                }
                ImGui::SameLine();
            }
			if (ImGui::SmallButton("Clear missing texture")) missingTexture.clear();
			ImGui::PopID();
		}
		ImGui::ImageButton(name.c_str(), Graphics::uiTexture(tex->id), { 75, 75 });
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
			{
				if (auto* res = ResourceProperties::Instance()->Find<ResourceTexture>(static_cast<const char*>(payload->Data)))
				{
                    auto replacement=std::make_unique<Texture>();
                    *replacement=TextureImporter::ImportFromProject(res);
                    if (replacement->id) {
                        VariableDeleting();
                        missingTexture.clear();
                        value=replacement.release();
                    }
					tex = static_cast<Texture*>(value);
				}
			}
			ImGui::EndDragDropTarget();
		}
		ImGui::SameLine();
		ImGui::Text("%s", name.c_str());
		std::string txt = "Size: " + std::to_string(tex->w) + " x " + std::to_string(tex->h);
		ImGui::Text(txt.c_str());
		txt = "Texture ID: " + std::to_string(tex->id);
		ImGui::Text(txt.c_str());
	}
	break;
	case Graphics::Mat4:
	{
		float4x4* f44 = static_cast<float4x4*>(value);
		aux = "1: " + name;
		ImGui::InputFloat4(aux.c_str(), &f44->v[0][0]);
		aux = "2: " + name;
		ImGui::InputFloat4(aux.c_str(), &f44->v[1][0]);
		aux = "3: " + name;
		ImGui::InputFloat4(aux.c_str(), &f44->v[2][0]);
		aux = "4: " + name;
		ImGui::InputFloat4(aux.c_str(), &f44->v[3][0]);
	}
	break;
	}
	ImGui::NewLine();
}

nlohmann::ordered_json ShaderUniform::GetJSON()
{
	nlohmann::JsonData toReturn;

	toReturn.SetString("Name", name);
	toReturn.SetInt("Type", type);
	toReturn.SetString("String Type", strType);
	toReturn.SetInt("Index", index);

	toReturn.SetInt("Read", read);
	toReturn.SetInt("Size", size);

	switch (type)
	{
		case Graphics::Bool: toReturn.SetBool("Value", *static_cast<bool*>(value)); break;
		case Graphics::Int: toReturn.SetInt("Value", *static_cast<int*>(value)); break;
		case Graphics::UInt: toReturn.data["Value"] = *static_cast<uint*>(value); break;
		case Graphics::Float: toReturn.SetFloat("Value", *static_cast<float*>(value)); break;
		case Graphics::Vec2: toReturn.SetFloat2("Value", *static_cast<float2*>(value)); break;
		case Graphics::Vec3: toReturn.SetFloat3("Value", *static_cast<float3*>(value)); break;
		case Graphics::Vec4: toReturn.SetFloat4("Value", *static_cast<float4*>(value)); break;
		case Graphics::Double: toReturn.SetDouble("Value", *static_cast<double*>(value)); break;
		case Graphics::Sampler2D:
		{
			Texture* tex = static_cast<Texture*>(value);

			toReturn.SetString("Value", missingTexture.empty()?tex->resUuid:missingTexture);
		}
			break;
		case Graphics::Mat4: toReturn.SetFloat4x4("Value", *static_cast<float4x4*>(value)); break;
	}

	return toReturn.data;
}

void ShaderUniform::Validate(const nlohmann::ordered_json& field)
{
    const auto& v=field.at("Value");
    const auto& tag=field.at("Type");
    auto finite=[](const auto& n) { return n.is_number() && std::isfinite(n.template get<float>()); };
    if (tag.is_number_integer() && tag>0 && tag<=UINT32_MAX) {
        auto t=tag.get<uint>();
        switch (t) {
        case Graphics::Bool: if (v.is_boolean()) return; break;
        case Graphics::Int: if (v.is_number_integer() && v>=INT32_MIN && v<=INT32_MAX) return; break;
        case Graphics::UInt: if (v.is_number_integer() && v>=0 && v<=UINT32_MAX) return; break;
        case Graphics::Float: if (finite(v)) return; break;
        case Graphics::Double: if (v.is_number() && std::isfinite(v.get<double>())) return; break;
        case Graphics::Sampler2D: if (v.is_string()) return; break;
        case Graphics::Vec2: case Graphics::Vec3: case Graphics::Vec4: case Graphics::Mat4:
            if (v.is_array() && v.size()==(t==Graphics::Mat4?16u:2u+t-Graphics::Vec2)
                && std::all_of(v.begin(),v.end(),finite)) return;
        }
    }
    throw std::runtime_error("Invalid material value for "+field.value("Name",""));
}

void ShaderUniform::SetJSON(nlohmann::JsonData data, bool allowMissing)
{
    Validate(data.data);
    if (data.data.at("Type")!=type || data.data.at("Name")!=name)
        throw std::runtime_error("Mismatched uniform "+name);
    ShaderUniform next;
    next.type=type;
    next.ReadValue(data);
    if (!allowMissing && !next.missingTexture.empty()) throw std::runtime_error("Cannot load texture "+next.missingTexture);
    std::swap(value,next.value);
    missingTexture.swap(next.missingTexture);
}

void ShaderUniform::ReadValue(nlohmann::JsonData& data)
{
	switch (type)
	{
		case Graphics::Bool: value = new bool(data.GetBool("Value")); break;
		case Graphics::Int: value = new int(data.GetInt("Value")); break;
		case Graphics::UInt: value = new uint(data.data.at("Value").get<uint>()); break;
		case Graphics::Float: value = new float(data.GetFloat("Value")); break;
		case Graphics::Vec2: value = new float2(data.GetFloat2("Value")); break;
		case Graphics::Vec3: value = new float3(data.GetFloat3("Value")); break;
		case Graphics::Vec4: value = new float4(data.GetFloat4("Value")); break;
		case Graphics::Double: value = new double(data.GetDouble("Value")); break;
		case Graphics::Sampler2D:
		{
			std::string texUuid = data.GetString("Value");
			missingTexture.clear();
			if (!texUuid.empty())
			{
                auto* res=ResourceProperties::Instance()->Find<ResourceTexture>(texUuid.c_str());
                if (res) {
                    auto loaded=std::make_unique<Texture>();
                    *loaded=TextureImporter::ImportFromProject(res);
                    if (loaded->id) value=loaded.release();
                }
			}
			if (!value) { missingTexture=texUuid; value = new Texture(); }
		}
			break;
		case Graphics::Mat4: value = new float4x4(data.GetFloat4x4("Value"));  break;
	}
}
