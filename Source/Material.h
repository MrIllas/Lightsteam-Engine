#pragma once

#include "JsonUtils.h"

#include <string>
#include <vector>
class Shader;
class ShaderUniform;
class ResourceTexture;

class Material
{
public:
	Material(std::string name = "Material");
	~Material();

	Shader* GetShader();
	void SetShader(Shader* shader);
	void LoseShader(const std::string& id);
	void SetDefaultShader(ResourceTexture* texture);

	void Save(std::string filepath);
	void Load(nlohmann::JsonData data);
	std::vector<nlohmann::ordered_json> SerializedUniforms();

private:
	void CleanUniforms();
	std::vector<nlohmann::ordered_json> retained;

public:
	std::string missingShader;
	std::string uuid;
	std::string name;

	std::vector<ShaderUniform*> uniforms;

private:
	Shader* shader = nullptr;
	unsigned int layoutID = 0;
};
