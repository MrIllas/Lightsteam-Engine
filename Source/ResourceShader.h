#pragma once
#include "Resource.h"

#include "Shader.h"
#include <memory>

// Owns the compiled shader from its first use until the asset goes away.
class ResourceShader : public Resource
{
public:
	ResourceShader(std::string uuid);
	~ResourceShader();

	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	void CleanInstance() override;

	Shader* GetShader() const { return shader.get(); }
	void SetShader(std::unique_ptr<Shader> next);

	// The last compile error. The previous shader stays in use while there is one.
	const std::string& Problem() const { return problem; }
	void SetProblem(const std::string& message) { problem = message; }

public:
	uint binaryFormat = 0;

private:
	std::unique_ptr<Shader> shader;
	std::string problem;
};
