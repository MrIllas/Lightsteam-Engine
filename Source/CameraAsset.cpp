#include "CameraAsset.h"
#include "SceneLighting.h"
#include "SkyFaces.h"
#include "TextureImporter.h"
#include "Camera.h"
#include "TextureLease.h"
#include "GameConfig.h"
#include "Material.h"
#include "ShaderManager.h"
#include "GameTime.h"
#include "ResourceShader.h"
#include "ResourceMaterial.h"
#include <algorithm>
#include "ModuleResources.h"
#include "ModuleFileSystem.h"

CameraAsset::CameraAsset(std::string id, RESOURCE_TYPE kind) : Resource(id, kind)
{
}

CameraAsset::CameraAsset(std::string id, RESOURCE_TYPE kind, const Json& snapshot) : CameraAsset(id, kind)
{
	settings = Validate(kind, snapshot);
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

namespace
{
	using Json = CameraAsset::Json;

	// Use camera validation for the exact same ranges, defaults and color space.
	Json ValidateStyle(const Json& values)
	{
		Camera camera;
		const auto defaults = camera.Settings();
		Json result = {{"version", 1}, {"effects", Json::array()}};
		for (auto key : {"bloom", "bloomThreshold", "saturation", "contrast", "vignette", "outline",
			"crease", "outlineWidth", "inkColor", "colorLevels", "palette", "dither",
			"lift", "gamma", "gain", "gradingLut", "lutStrength", "localExposure", "gradingVolumes",
			"depthOfField", "focusDistance", "motionBlur", "grain", "lensDistortion", "chromaticAberration",
			"temperature", "tint", "fogDensity", "fogHeight", "fogFalloff", "fogColor"})
			result[key] = defaults.at(key);
		if (!values.is_object()) throw std::runtime_error("Expected a post-processing profile");
		Json fields = Json::object();
		for (const auto& [key, value] : values.items())
		{
			result.at(key) = value;
			if (key != "version" && key != "effects") fields[key] = value;
		}
		if (!result.at("version").is_number_integer() || result.at("version") != 1)
			throw std::runtime_error("Unsupported post-processing profile version");
		const auto& effects = result.at("effects");
		if (!effects.is_array() || effects.size() > 8)
			throw std::runtime_error("A post-processing profile supports up to eight full-screen materials");
		for (const auto& effect : effects)
			if (!effect.is_string() || effect == "") throw std::runtime_error("Expected a full-screen material ID");
		camera.Configure(fields);
		return result;
	}
}

const RenderStyle& CameraAsset::Style()
{
	if (type != RESOURCE_TYPE::RENDER_PROFILE) throw std::logic_error("Expected a post-processing profile");
	if (!style)
	{
		auto fields = Settings();
		auto result = std::make_unique<RenderStyle>();
		result->effects = fields.at("effects").get<std::vector<std::string>>();
		fields.erase("effects");
		fields.erase("version");
		Camera camera;
		camera.Configure(fields);
		result->post = camera.options.post;
		style = std::move(result);
	}
	return *style;
}

std::shared_ptr<const SceneLighting> CameraAsset::Lighting()
{
	if (type != RESOURCE_TYPE::LIGHTING) throw std::logic_error("Expected a Lighting asset");
	if (!lighting) lighting = std::make_shared<SceneLighting>(Settings());
	return lighting;
}

CameraAsset::Json CameraAsset::Validate(RESOURCE_TYPE kind, const Json& values)
{
	if (kind == RESOURCE_TYPE::LIGHTING) return SceneLighting::Validate(values);
	if (kind == RESOURCE_TYPE::RENDER_PROFILE) return ValidateStyle(values);
	Json result;
	if (kind == RESOURCE_TYPE::SKYBOX)
	{
		result = {{"type", 0}, {"panorama", ""}, {"front", ""}, {"back", ""}, {"left", ""}, {"right", ""},
			{"top", ""}, {"bottom", ""}, {"rotation", 0.f}, {"tint", {1.f, 1.f, 1.f}}, {"exposure", 1.f},
			{"irradianceIntensity", 0.f}, {"specularIntensity", 0.f},
			{"primaryProbe", ""}, {"primaryCenter", {0.f, 0.f, 0.f}}, {"primaryExtents", {5.f, 3.f, 5.f}},
			{"primaryFade", 1.f}, {"primaryIntensity", 1.f},
			{"secondaryProbe", ""}, {"secondaryCenter", {0.f, 0.f, 0.f}}, {"secondaryExtents", {5.f, 3.f, 5.f}},
			{"secondaryFade", 1.f}, {"secondaryIntensity", 1.f}};
	}
	else
	{
		result = {{"width", 1024}, {"height", 1024}, {"depthBuffer", true}, {"filter", 1},
			{"wrap", 0}, {"updateMode", 0}, {"interval", 2}, {"generator", ""}, {"parameter", 0.f}};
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
			if (!value.is_number() || !std::isfinite(value.get<float>()) ||
				(key != "rotation" && key != "parameter" && value < 0))
				throw std::runtime_error("Invalid camera asset " + key);
		}
		else if (key.ends_with("Center") || key.ends_with("Extents"))
		{
			if (!value.is_array() || value.size() != 3) throw std::runtime_error("Expected three values for " + key);
			for (const auto& v : value)
			{
				if (!v.is_number() || !std::isfinite(v.get<float>()) || (key.ends_with("Extents") && v <= 0))
					throw std::runtime_error("Expected finite probe coordinates and positive half sizes");
			}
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

void CameraAsset::ValidateGenerator(const std::string& id)
{
	if (id.empty()) return;
	auto* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
	auto* shader = resource ? ShaderManager::Find(id) : nullptr;
	if (!shader || !shader->IsGenerator())
		throw std::runtime_error("Choose a project shader with #pragma generate for this Render Texture.");
}

CameraAsset::Json CameraAsset::RuntimeSetting(const std::string& key, const Json& value)
{
	const bool generator = type == RESOURCE_TYPE::RENDER_TEXTURE && (key == "generator" || key == "parameter");
	const bool skySetting = type == RESOURCE_TYPE::SKYBOX && (key == "irradianceIntensity" || key == "specularIntensity" ||
		key == "primaryIntensity" || key == "secondaryIntensity");
	const bool sceneSetting = type == RESOURCE_TYPE::LIGHTING && key != "version" && key != "sun";
	if (!generator && !skySetting && !sceneSetting) throw std::runtime_error("Unknown camera asset setting");
	if (sceneSetting && key == "skybox" && !value.is_null() && value != "" &&
		!Find(value.get<std::string>(), RESOURCE_TYPE::SKYBOX)) throw std::runtime_error("Invalid skybox reference");
	const auto& current = Settings().at(key);
	if (value.is_null() || value == current) return current;
	auto next = settings;
	next[key] = value;
	next = Validate(type, next);
	if (generator) ValidateGenerator(next.at("generator").get<std::string>());
	if (authored.is_null()) authored = settings;
	if (key == "generator")
	{
		// Storage targets and ordinary camera targets have different image usage.
		Graphics::Destroy(image);
		Graphics::Destroy(pending);
		image = pending = 0;
		++revision;
	}
	if (sceneSetting)
	{
		lighting.reset();
		++revision;
	}
	settings = std::move(next);
	lastUpdate = 0;
	problem.clear();
	return settings.at(key);
}

void CameraAsset::ResetOverrides()
{
	if (authored.is_null()) return;
	auto original = std::move(authored);
	CleanInstance();
	settings = std::move(original);
	++revision;
}

void CameraAsset::Import()
{
	SetName(ProjectManager::GetFilename(assetsFile));
	SetVersion("1");
	try
	{
		auto text = GameFiles::Read(assetsFile);
		auto next = Validate(type, text.empty() ? Json::object() : Json::parse(text));
		const char* extension = type == RESOURCE_TYPE::SKYBOX ? ".skybox" : ".rendertexture";
		if (type == RESOURCE_TYPE::RENDER_PROFILE) extension = ".renderprofile";
		if (type == RESOURCE_TYPE::LIGHTING) extension = ".lighting";
		auto path = std::string(PROJECT_MATERIALS) + "/" + uuid + extension;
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

bool CameraAsset::IsEffect(const std::string& id)
{
	ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
	const std::shared_ptr<Material> material = asset ? asset->Get() : nullptr;
	Shader* shader = material ? material->GetShader() : nullptr;
	if (!shader || shader->Program().usesObject) return false;
	return std::ranges::find(shader->Program().textures, "source", &Graphics::TextureField::name) != shader->Program().textures.end();
}

CameraAsset::Json CameraAsset::Check(const Json& values)
{
	FileSystemProperties* files = FileSystemProperties::Instance();
	if (!files->IsAssetPath(assetsFile) || !files->CanUserWrite(assetsFile)) throw std::runtime_error("Read-only camera asset");
	Json next = Validate(type, values);
	if (type == RESOURCE_TYPE::RENDER_TEXTURE) ValidateGenerator(next.at("generator").get<std::string>());
	if (type == RESOURCE_TYPE::RENDER_PROFILE)
	{
		// Check new assignments before writing. A missing older reference can still be removed or repaired.
		const std::vector<std::string> previous = Settings().at("effects").get<std::vector<std::string>>();
		for (const Json& effect : next.at("effects"))
		{
			const std::string& id = effect.get_ref<const std::string&>();
			if (std::ranges::contains(previous, id)) continue;
			if (!IsEffect(id)) throw std::runtime_error("Choose a material with a full-screen shader that reads the source texture.");
		}
	}
	return next;
}

void CameraAsset::Store(const Json& values)
{
	Json next = Check(values);
	const std::string text = next.dump(4);
	GameFiles::Write(projectFile, text);
	GameFiles::Replace(assetsFile, text);
	Use(std::move(next));
}

void CameraAsset::Try(const Json& values)
{
	Use(Check(values));
}

CameraAsset::Json CameraAsset::Stored() const
{
	return Validate(type, Json::parse(GameFiles::Load(projectFile)));
}

void CameraAsset::Use(Json next)
{
	// Rotation, tint and exposure do not change the filtered radiance.
	const bool keepFaces = cubemap && next.at("type") == 1 && SkyFaces::Revisions(next) == faceSources;
	const Graphics::Handle filtered = keepFaces ? cubemap : 0;
	if (keepFaces) cubemap = 0;
	CleanInstance();
	cubemap = filtered;
	settings = std::move(next);
	NotifyChanged();
}

const CameraAsset::Json& CameraAsset::Settings()
{
	if (settings.is_null()) settings = Stored();
	return settings;
}

Graphics::TextureBinding CameraAsset::Environment(Graphics::ViewData& view, const SceneLighting* scene)
{
	const auto& values = Settings();
	if (scene) scene->Apply(view, &values);
	else
	{
		const float angle = values.at("rotation").get<float>() * .01745329252f;
		view.environment[0] = cosf(angle);
		view.environment[1] = sinf(angle);
		view.environment[2] = values.at("irradianceIntensity");
		view.environment[3] = values.at("specularIntensity");
	}
	if (view.environment[2] <= 0 && view.environment[3] <= 0) return {};
	if (values.at("type") == 0)
	{
		if (values.at("panorama") == "") return {};
		if (!panorama) panorama = std::make_unique<TextureLease>(values.at("panorama").get<std::string>());
		return panorama->Binding();
	}

	if (faceRevision != Changes() || !faceRevision)
	{
		faceRevision = Changes();
		const auto revisions = SkyFaces::Revisions(values);
		if (cubemap && revisions == faceSources)
			return {cubemap, true, false, {TextureWrap::Repeat, TextureWrap::Clamp}};
		faceSources = revisions;
		Graphics::Destroy(cubemap);
		cubemap = 0;
		try
		{
			SkyFaces faces;
			if (faces.Load(values))
			{
				cubemap = TextureImporter::CreateEnvironment([&](const float3& d) { return faces.Sample(d); });
			}
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ATTENTION, "Cannot filter skybox. %s", e.what());
		}
	}
	return {cubemap, true, false, {TextureWrap::Repeat, TextureWrap::Clamp}};
}

Graphics::ReflectionMaps CameraAsset::Reflections(Graphics::ViewData& view)
{
	Graphics::ReflectionMaps maps{};
	const auto& values = Settings();
	auto bind = [&](int index, const char* texture, const char* intensity, const char* center,
		const char* extents, const char* fade)
	{
		view.probeCenter[index][3] = 0;
		const auto& id = values.at(texture).get_ref<const std::string&>();
		if (id.empty() || values.at(intensity) == 0) return;
		// Only imported textures are valid here. Never read a live feed from its own view.
		if (Find(id, RESOURCE_TYPE::RENDER_TEXTURE)) return;
		if (!probes[index]) probes[index] = std::make_unique<TextureLease>(id);
		maps[index] = probes[index]->Binding();
		if (!maps[index].texture) return;
		for (int axis = 0; axis < 3; ++axis)
		{
			view.probeCenter[index][axis] = values.at(center)[axis];
			view.probeExtents[index][axis] = values.at(extents)[axis];
		}
		view.probeCenter[index][3] = values.at(intensity);
		view.probeExtents[index][3] = values.at(fade);
	};
	bind(0, "primaryProbe", "primaryIntensity", "primaryCenter", "primaryExtents", "primaryFade");
	bind(1, "secondaryProbe", "secondaryIntensity", "secondaryCenter", "secondaryExtents", "secondaryFade");
	return maps;
}

void CameraAsset::CleanInstance()
{
	problem.clear();
	sky.reset();
	panorama.reset();
	for (auto& probe : probes) probe.reset();
	style.reset();
	lighting.reset();
	Graphics::Destroy(cubemap);
	cubemap = 0;
	faceRevision = 0;
	Graphics::Destroy(triangle);
	Graphics::Destroy(image);
	Graphics::Destroy(pending);
	triangle = image = pending = 0;
	lastGenerator = 0;
	lastUpdate = 0;
	settings = nullptr;
	authored = nullptr;
}

Graphics::Handle CameraAsset::NextImage()
{
	const auto& data = Settings();
	if (pending || !problem.empty()) return pending;
	try
	{
		if (data.at("generator") != "")
			pending = Graphics::CreateGeneratedTarget(data.at("width"), data.at("height"), data.at("filter") == 0, data.at("wrap") == 0);
		else
			pending = Graphics::CreateTarget(data.at("width"), data.at("height"), data.at("filter") == 0, data.at("wrap") == 0);
	}
	catch (const std::exception& e)
	{
		problem = e.what();
		LOG(LOG_TYPE::ERRO, "Cannot render %s: %s", name.c_str(), e.what());
	}
	return pending;
}

void CameraAsset::Generate(uint64_t frame)
{
	if (!Graphics::Recording() || !problem.empty() || (settings.is_null() && projectFile.empty())) return;
	const auto& data = Settings();
	if (data.at("generator") == "") return;
	auto* shader = ShaderManager::Find(data.at("generator").get<std::string>());
	if (!shader || !shader->IsGenerator()) return;
	if (image && shader->Handle() == lastGenerator && lastUpdate)
	{
		int mode = data.at("updateMode");
		if (lastUpdate == frame || mode == 2) return;
		if (mode == 1 && frame < lastUpdate + data.at("interval").get<unsigned>()) return;
	}
	auto target = NextImage();
	if (!target) return;
	if (!Graphics::GenerateTexture(shader->Handle(), target, GameTime::RenderTime(), data.at("parameter")))
	{
		problem = "Texture generation is unavailable on this device. Choose a camera target or a smaller texture.";
		LOG(LOG_TYPE::ERRO, "Cannot render %s: %s", name.c_str(), problem.c_str());
		return;
	}
	lastGenerator = shader->Handle();
	Publish(frame);
}

void CameraAsset::RestoreImage(std::span<const uint8_t> pixels, uint64_t frame)
{
	Graphics::RestoreTarget(NextImage(), pixels);
	const auto& generator = Settings().at("generator");
	if (generator != "")
	{
		auto* shader = ShaderManager::Find(generator.get<std::string>());
		if (shader && shader->IsGenerator()) lastGenerator = shader->Handle();
	}
	Publish(frame);
}

void CameraAsset::Publish(uint64_t frame)
{
	std::swap(image, pending);
	++revision;
	lastUpdate = frame;
}
