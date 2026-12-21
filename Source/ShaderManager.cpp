#include "ShaderManager.h"
#include "GameConfig.h"
#include <filesystem>
#include <fstream>

#include "ProjectManager.h"

#include "BaseShaders.h"

#include <memory>
#include "LSUUID.h"

static Shader* baseShader;
Shader* ShaderManager::BaseShader() { return baseShader; }

static Shader* debugShader;
Shader* ShaderManager::DebugShader() { return debugShader; }

void ShaderManager::Init(bool player)
{
    if (player) {
        auto program = Shader::DecodeProgram(GameFiles::load("Shaders/Base.lssbin"));
        baseShader = new Shader(std::move(program), "Lightsteam basic");
        return;
    }
	LOG(LOG_TYPE::ATTENTION, "Compiling In-Engine shaders.");

	baseShader = new Shader(InEngineShaders::baseFragment,
		InEngineShaders::baseVertex,
		"Lighsteam basic");

	debugShader = new Shader(InEngineShaders::debugFragment,
		InEngineShaders::debugVertex,
		"Lightsteam debug");

}

void ShaderManager::Shutdown()
{
	if (baseShader != nullptr) RELEASE(baseShader);
	if (debugShader != nullptr) RELEASE(debugShader);
}

// Stage beside the destination so
// a failed write cannot truncate the source or the last working binary.
static bool WriteShaderFile(const std::string& path, const char* data, size_t size)
{
	const auto temporary = path + "." + LS_UUID::Generate() + ".tmp";
	std::ofstream out(temporary, std::ios::binary);
	if (out) out.write(data, static_cast<std::streamsize>(size));
	out.close();
	std::error_code error;
	if (out)
	{
		std::filesystem::rename(temporary, path, error);
		if (!error) return true;
	}
	std::filesystem::remove(temporary, error);
	LOG(LOG_TYPE::ERRO, "Could not write shader file '%s'", path.c_str());
	return false;
}

bool ShaderManager::SaveSource(ResourceShader* resource, const std::string& text)
{
	return WriteShaderFile(resource->GetAssetsFile(), text.data(), text.size());
}

namespace {
bool SaveProgram(ResourceShader* resource, const Shader& shader)
{
    std::string path = std::string(PROJECT_SHADERS) + "/" + resource->GetUUID() + ".lssbin";
    auto bytes = shader.GetBinary();
    if (!WriteShaderFile(path,bytes.data(),bytes.size())) return false;
    resource->SetProjectFile(path);
    resource->binaryFormat = ShaderManager::VulkanFormat;
    resource->SetName(shader.name);
    resource->SetVersion(LS_UUID::Generate());
    return true;
}
}

bool ShaderManager::ImportToProject(ResourceShader* resource)
{
    try {
        auto path = resource->GetAssetsFile();
        auto name = ProjectManager::GetFilename(path);
        if (auto shader = resource->GetShader()) {
            shader->Recompile(path.c_str(),name);
            return !SaveProgram(resource,*shader);
        }
        Shader shader(path.c_str(),name);
        return !SaveProgram(resource,shader);
    } catch (const std::exception& e) {
        LOG(LOG_TYPE::ERRO, "Shader compilation failed: %s",e.what());
        return true;
    }
}

Shader* ShaderManager::ImportFromProject(ResourceShader* resource)
{
    if (auto shader = resource->GetShader()) return shader;
    if (resource->GetAssetsFile().empty()) {
        auto program = Shader::DecodeProgram(GameFiles::load(resource->GetProjectFile()));
        resource->SetShader(new Shader(std::move(program), resource->GetName()));
        return resource->GetShader();
    }
    try {
        auto cache = resource->GetProjectFile();
        auto shader = std::make_unique<Shader>(resource->GetAssetsFile().c_str(),resource->GetName(),cache);
        if (resource->binaryFormat != VulkanFormat || !shader->LoadedCache())
            SaveProgram(resource,*shader);
        resource->SetShader(shader.release());
        return resource->GetShader();
    } catch (const std::exception& e) {
        LOG(LOG_TYPE::ERRO, "Could not load shader: %s",e.what());
        return nullptr;
    }
}
