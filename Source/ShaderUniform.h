#pragma once

typedef unsigned int uint;
#include <string>
#include "JsonUtils.h"

class Shader;

class ShaderUniform
{
public:
	ShaderUniform();
	~ShaderUniform();

	void Update(Shader* shader);

	int read = 0, size = 0;
	uint type = 0;
	std::string strType;
	std::string name;
	std::string missingTexture;
	int index = 0;
	void* value = nullptr;

public:
	bool IsTexture();

	void VariableSetting();
	void VariableDeleting();
	void HandleShaderGUI();

	nlohmann::ordered_json GetJSON();
	static void Validate(const nlohmann::ordered_json& field);
	void SetJSON(nlohmann::JsonData data, bool allowMissing = true);

private:
	void ReadValue(nlohmann::JsonData& data);
};
