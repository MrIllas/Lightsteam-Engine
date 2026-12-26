#include "CameraAsset.h"
#include "GameConfig.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"

CameraAsset::CameraAsset(std::string id, RESOURCE_TYPE kind) : Resource(id, kind)
{
}

CameraAsset::CameraAsset(std::string id, RESOURCE_TYPE kind, const Json& snapshot) : CameraAsset(id, kind)
{
	settings = Validate(kind, snapshot);
}

void CameraAsset::SwapOutput(CameraAsset& other)
{
	std::swap(image, other.image);
	std::swap(pending, other.pending);
	std::swap(lastUpdate, other.lastUpdate);
	std::swap(problem, other.problem);
	++revision;
}

CameraAsset::~CameraAsset()
{
	CleanInstance();
}

CameraAsset* CameraAsset::Find(const std::string& id, RESOURCE_TYPE kind)
{
	auto* asset = ResourceProperties::Instance()->Find<CameraAsset>(id.c_str());
	if (asset && asset->GetType() == kind) return asset;
	return nullptr;
}

CameraAsset::Json CameraAsset::Validate(RESOURCE_TYPE kind, const Json& values)
{
	Json result;
	if (kind == RESOURCE_TYPE::SKYBOX)
	{
		result = {{"type", 0}, {"panorama", ""}, {"front", ""}, {"back", ""}, {"left", ""}, {"right", ""},
			{"top", ""}, {"bottom", ""}, {"rotation", 0.f}, {"tint", {1.f, 1.f, 1.f}}, {"exposure", 1.f}};
	}
	else
	{
		result = {{"width", 1024}, {"height", 1024}, {"depthBuffer", true}, {"filter", 1},
			{"wrap", 0}, {"updateMode", 0}, {"interval", 2}};
	}
	if (!values.is_object()) throw std::runtime_error("Expected camera asset properties");
	for (auto& [key, value] : values.items())
	{
		auto& field = result.at(key);
		if (field.is_number_integer())
		{
			int maximum = key == "updateMode" ? 2 : 1;
			bool size = key == "width" || key == "height" || key == "interval";
			if (!value.is_number_integer() || value < (size ? 1 : 0) || value > (size ? INT_MAX : maximum))
				throw std::runtime_error("Invalid value for " + key);
		}
		else if (field.is_number_float())
		{
			if (!value.is_number() || !std::isfinite(value.get<float>()) || (key == "exposure" && value < 0))
				throw std::runtime_error("Invalid skybox " + key);
		}
		else if (key == "tint")
		{
			if (!value.is_array() || value.size() != 3) throw std::runtime_error("Expected RGB tint");
			for (auto& v : value)
				if (!v.is_number() || !(v >= 0 && v <= 1)) throw std::runtime_error("Invalid tint");
		}
		else if (field.type() != value.type()) throw std::runtime_error("Incorrect type for " + key);
		field = value;
	}
	return result;
}

void CameraAsset::Import()
{
	SetName(ProjectManager::GetFilename(assetsFile));
	SetVersion("1");
	try
	{
		auto text = GameFiles::Read(assetsFile);
		auto next = Validate(type, text.empty() ? Json::object() : Json::parse(text));
		auto path = std::string(PROJECT_MATERIALS) + "/" + uuid + (type == RESOURCE_TYPE::SKYBOX ? ".skybox" : ".rendertexture");
		GameFiles::Write(path, next.dump(4));
		if (text.empty()) GameFiles::Replace(assetsFile, next.dump(4));
		CleanInstance();
		settings = std::move(next);
		SetProjectFile(path);
	}
	catch (const std::exception& e)
	{
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Camera asset %s: %s", assetsFile.c_str(), e.what());
	}
}

void CameraAsset::Store(const Json& values)
{
	auto* files = FileSystemProperties::Instance();
	if (!files->IsAssetPath(assetsFile) || !files->CanUserWrite(assetsFile)) throw std::runtime_error("Read-only camera asset");
	auto next = Validate(type, values);
	auto text = next.dump(4);
	GameFiles::Write(projectFile, text);
	GameFiles::Replace(assetsFile, text);
	CleanInstance();
	settings = std::move(next);
	NotifyChanged();
}

const CameraAsset::Json& CameraAsset::Settings()
{
	if (settings.is_null()) settings = Validate(type, Json::parse(GameFiles::Load(projectFile)));
	return settings;
}

void CameraAsset::CleanInstance()
{
	problem.clear();
	sky.reset();
	Graphics::Destroy(triangle);
	Graphics::Destroy(image);
	Graphics::Destroy(pending);
	triangle = image = pending = 0;
	lastUpdate = 0;
	settings = nullptr;
}

Graphics::Handle CameraAsset::NextImage()
{
	const auto& data = Settings();
	if (pending || !problem.empty()) return pending;
	try
	{
		pending = Graphics::CreateTarget(data.at("width"), data.at("height"), data.at("filter") == 0, data.at("wrap") == 0);
	}
	catch (const std::exception& e)
	{
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Cannot render %s: %s", name.c_str(), e.what());
	}
	return pending;
}

void CameraAsset::Publish(uint64_t frame)
{
	std::swap(image, pending);
	++revision;
	lastUpdate = frame;
}
