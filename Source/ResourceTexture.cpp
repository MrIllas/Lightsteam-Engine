#include "ResourceTexture.h"

#include "TextureImporter.h"

#include "Graphics.h"
#include "Radiance.h"
#include <memory>
#include <stdexcept>

ResourceTexture::ResourceTexture(std::string uuid) : Resource(uuid, RESOURCE_TYPE::TEXTURE)
{
}

ResourceTexture::~ResourceTexture()
{
}

void ResourceTexture::CleanInstance()
{
	if (texture != nullptr)
	{
		LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading texture '%s' from memory!", projectFile.c_str());

		Graphics::Destroy(texture->texture.id);
		RELEASE(texture);
	}
}

void ResourceTexture::SetEnvironment(bool value)
{
	if (value == environment) return;
	if (Radiance::IsSource(assetsFile)) throw std::runtime_error("Radiance textures require environment filtering.");
	Rebuild(value, false, 0.f, false, false);
}

void ResourceTexture::SetCompressed(bool value)
{
	if (value == compressed) return;
	if (value && (normalMap || environment || Radiance::IsSource(assetsFile)))
		throw std::runtime_error("Normal maps and lighting panoramas require uncompressed textures.");
	Rebuild(environment, normalMap, alphaCutoff, value, linear);
}

void ResourceTexture::SetMipFilter(bool normal, float cutoff)
{
	if (environment || (normalMap == normal && alphaCutoff == cutoff)) return;
	if (!std::isfinite(cutoff) || cutoff < 0 || cutoff > 1)
		throw std::runtime_error("Texture alpha cutoff must be between 0 and 1.");
	Rebuild(false, normal, cutoff, compressed && !normal, normal || (linear && cutoff == 0));
}

void ResourceTexture::Rebuild(bool panorama, bool normal, float cutoff, bool useCompression, bool dataTexture)
{
	const auto oldPath = projectFile;
	const bool wasLinear = linear, wasNearest = nearest, hadMips = mipmaps;
	const bool wasEnvironment = environment, wasNormal = normalMap, wasCompressed = compressed;
	const float oldCutoff = alphaCutoff;
	environment = panorama;
	normalMap = normal;
	alphaCutoff = cutoff;
	linear = dataTexture;
	compressed = useCompression;
	if (panorama)
	{
		nearest = false;
		mipmaps = true;
	}
	try
	{
		projectFile.clear();
		TextureImporter::ImportToProject(this);
		if (projectFile.empty()) throw std::runtime_error("Cannot reimport texture");
	}
	catch (...)
	{
		projectFile = oldPath;
		environment = wasEnvironment;
		normalMap = wasNormal;
		compressed = wasCompressed;
		alphaCutoff = oldCutoff;
		linear = wasLinear;
		nearest = wasNearest;
		mipmaps = hadMips;
		throw;
	}
	Save();
	NotifyChanged();
}

void ResourceTexture::SetLinear(bool value)
{
	if (normalMap || environment || alphaCutoff > 0 || linear == value) return;
	// Compressed textures already contain mips filtered in the original color space.
	if (compressed) Rebuild(false, false, 0.f, true, value);
	else UpdateSampling(value, nearest, mipmaps);
}

void ResourceTexture::SetSampling(bool point, bool generateMips)
{
	UpdateSampling(linear, point, generateMips);
}

void ResourceTexture::UpdateSampling(bool dataTexture, bool point, bool generateMips)
{
	if (environment || (linear == dataTexture && nearest == point && mipmaps == generateMips)) return;
	if (texture)
	{
		std::unique_ptr<TextureData> next(TextureImporter::ImportTexture(projectFile, point, generateMips, dataTexture));
		if (!next) throw std::runtime_error("Cannot update texture sampling");
		next->texture.resUuid = uuid;
		auto previous = texture->texture.id;
		texture->texture = std::move(next->texture);
		Graphics::Destroy(previous);
	}
	linear = dataTexture;
	nearest = point;
	mipmaps = generateMips;
	Save();
	NotifyChanged();
}

nlohmann::JsonData ResourceTexture::SaveUnique(nlohmann::JsonData data)
{
	if (!sprites.empty())
		data.data["Sprites"] = sprites;
	if (linear) data.SetBool("Linear", true);
	if (compressed) data.SetBool("Compressed", true);
	if (normalMap) data.SetBool("NormalMap", true);
	if (alphaCutoff > 0) data.SetFloat("AlphaCutoff", alphaCutoff);
	if (environment) data.SetBool("PrefilterEnvironment", true);
	data.SetBool("Nearest", nearest);
	data.SetBool("Mipmaps", mipmaps);
	return data;
}

void ResourceTexture::LoadUnique(nlohmann::JsonData data)
{
	if (data.data.contains("Sprites") && data.data.at("Sprites").is_object())
		sprites = data.data.at("Sprites");
	linear = data.data.value("Linear", false);
	environment = data.data.value("PrefilterEnvironment", false);
	normalMap = data.data.value("NormalMap", false);
	compressed = !normalMap && !environment && data.data.value("Compressed", false);
	alphaCutoff = data.data.value("AlphaCutoff", 0.f);
	nearest = data.data.value("Nearest", false);
	mipmaps = data.data.value("Mipmaps", false);
}
