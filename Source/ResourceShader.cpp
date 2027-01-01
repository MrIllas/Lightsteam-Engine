#include "ResourceShader.h"

ResourceShader::ResourceShader(std::string uuid) : Resource(uuid, RESOURCE_TYPE::SHADER)
{
}

ResourceShader::~ResourceShader()
{
}

void ResourceShader::CleanInstance()
{
	if (!shader)
		return;
	shader.reset();
	NotifyChanged();
}

void ResourceShader::SetShader(std::unique_ptr<Shader> next)
{
	shader = std::move(next);
	problem.clear();
	NotifyChanged();
}

#pragma region Save&Load
nlohmann::JsonData ResourceShader::SaveUnique(nlohmann::JsonData data)
{
	data.SetInt("Binary Format", this->binaryFormat);
	return data;
}

void ResourceShader::LoadUnique(nlohmann::JsonData data)
{
	this->binaryFormat = data.GetInt("Binary Format");
}
#pragma endregion

Shader* ResourceShader::GetShader() const
{
	return shader.get();
}

const std::string& ResourceShader::Problem() const
{
	return problem;
}

void ResourceShader::SetProblem(const std::string& message)
{
	problem = message;
}
