#define NOMINMAX
#include "TextureLease.h"
#include "CameraAsset.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace
{
	std::map<std::string, Graphics::Handle> builtins;

	// Integrate the same correlated GGX visibility used by ShadePBR. Each Hammersley
	// sample produces one half-vector, shared by every view angle in the current row.
	Graphics::Handle CreateBrdfLookup()
	{
		constexpr unsigned size = 64;
		constexpr unsigned samples = 256;
		std::vector<uint8_t> pixels(size * size * 4);
		std::array<float, samples> cosPhi{}, xi{};
		for (unsigned i = 0; i < samples; ++i)
		{
			cosPhi[i] = std::cos(6.283185307f * i / samples);
			unsigned reversed = 0;
			for (unsigned bit = 0; bit < 8; ++bit)
			{
				reversed = reversed * 2 + ((i >> bit) & 1);
			}
			xi[i] = (reversed + .5f) / samples;
		}

		for (unsigned row = 0; row < size; ++row)
		{
			const float roughness = std::max(.045f, (row + .5f) / size);
			const float alpha = roughness * roughness;
			const float a2 = alpha * alpha;
			std::array<float, samples> hx{}, nh{};
			for (unsigned i = 0; i < samples; ++i)
			{
				nh[i] = std::sqrt((1 - xi[i]) / (1 + (a2 - 1) * xi[i]));
				hx[i] = cosPhi[i] * std::sqrt(std::max(0.f, 1 - nh[i] * nh[i]));
			}
			for (unsigned column = 0; column < size; ++column)
			{
				const float nv = (column + .5f) / size;
				const float vx = std::sqrt(1 - nv * nv);
				const float viewMask = std::sqrt(nv * nv * (1 - a2) + a2);
				float scale = 0, bias = 0;
				for (unsigned i = 0; i < samples; ++i)
				{
					const float vh = std::min(vx * hx[i] + nv * nh[i], 1.f);
					const float nl = 2 * vh * nh[i] - nv;
					if (nl <= 0) continue;
					const float lightMask = std::sqrt(nl * nl * (1 - a2) + a2);
					const float weight = 2 * nl * vh / (nh[i] * (nl * viewMask + nv * lightMask));
					const float f = 1 - vh;
					const float fresnel = f * f * f * f * f;
					scale += (1 - fresnel) * weight;
					bias += fresnel * weight;
				}
				// Split two UNORM16 coefficients across RG and BA. Decoding after
				// interpolation preserves precision on devices with only RGBA8 filtering.
				auto* pixel = pixels.data() + (row * size + column) * 4;
				auto pack = [](float sum, uint8_t* channel)
				{
					const auto value = unsigned(std::clamp(sum / samples, 0.f, 1.f) * 65535 + .5f);
					channel[0] = uint8_t(value >> 8);
					channel[2] = uint8_t(value & 255);
				};
				pack(scale, pixel);
				pack(bias, pixel + 1);
			}
		}
		return Graphics::CreateTexture(size, size, pixels.data(), false, false, true);
	}
}

TextureLease::TextureLease(std::string id) : id(std::move(id))
{
}

TextureLease::~TextureLease()
{
	Release();
}

void TextureLease::Release()
{
	if (!resource) return;
	// A resource that changed since the last lookup may already be deleted.
	auto* current = revision == Resource::Changes() ? resource : ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (current && current->serial == serial) current->DecreaseRC();
	resource = nullptr;
}

void TextureLease::Acquire()
{
	revision = Resource::Changes();
	resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (!resource) return;
	try
	{
		if (!TextureImporter::ImportFromProject(resource).id) resource = nullptr;
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not load texture '%s': %s", resource->GetName().c_str(), e.what());
		resource = nullptr;
	}
	if (resource) serial = resource->serial;
}

Graphics::TextureBinding TextureLease::Binding()
{
	if (id.empty()) return {};
	if (IsBuiltin(id)) return Builtin(id);
	if (auto* feed = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE))
	{
		feed->Generate(Graphics::FrameCount() + 1);
		if (!feed->image) return Builtin("black");
		return {feed->image, false};
	}
	if (revision != Resource::Changes() || (resource && !resource->texture))
	{
		Release();
		Acquire();
	}
	if (!resource) return {};
	return {resource->texture->texture.id, resource->linear, false,
		resource->environment ? TextureSampling{} : resource->sampling};
}

bool TextureLease::IsBuiltin(const std::string& id)
{
	return id == "LS_Clouds" || id == "LS_Daylight" || id == "white" || id == "black" || id == "gray" || id == "bump";
}

Graphics::TextureBinding TextureLease::Builtin(const std::string& id)
{
	auto& handle = builtins[id];
	if (id == "LS_Daylight" || id == "LS_Clouds")
	{
		if (!handle) handle = TextureImporter::CreateDaylight(id == "LS_Daylight");
		return {handle, true, false, {TextureWrap::Repeat, TextureWrap::Clamp}};
	}
	if (id == "LS_BRDF")
	{
		if (!handle) handle = CreateBrdfLookup();
		return {handle, true, false, {TextureWrap::Clamp, TextureWrap::Clamp}};
	}
	if (!handle)
	{
		uint8_t pixel[4] = {255, 255, 255, 255};
		if (id == "black") pixel[0] = pixel[1] = pixel[2] = 0;
		if (id == "gray") pixel[0] = pixel[1] = pixel[2] = 128;
		if (id == "bump") pixel[0] = pixel[1] = 128;
		handle = Graphics::CreateTexture(1, 1, pixel);
	}
	return {handle, id == "bump"};
}

void TextureLease::ReleaseBuiltins()
{
	for (auto& [id, handle] : builtins)
	{
		Graphics::Destroy(handle);
	}
	builtins.clear();
}
