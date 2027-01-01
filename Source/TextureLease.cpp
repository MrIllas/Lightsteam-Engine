#define NOMINMAX
#include "TextureLease.h"
#include "CameraAsset.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <execution>
#include <map>
#include <numeric>

namespace
{
	std::map<std::string, Graphics::Handle> builtins;

	// Integrate correlated GGX over visible normals. Sampling the spherical cap
	// keeps the weights bounded even when the view grazes the surface.
	Graphics::Handle CreateBrdfLookup()
	{
		constexpr unsigned size = 64;
		constexpr unsigned samples = 233;
		std::vector<uint8_t> pixels(size * size * 4);
		std::array<float, samples> cosPhi{};
		for (unsigned i = 0; i < samples; ++i)
		{
			// A Fibonacci spiral distributes the azimuth across each latitude.
			cosPhi[i] = std::cos(2.39996323f * i);
		}

		std::array<unsigned, size> rows;
		std::iota(rows.begin(), rows.end(), 0u);
		std::for_each(std::execution::par, rows.begin(), rows.end(), [&](unsigned row)
		{
			// Include both endpoints. LS_SplitSum maps them to texel centers.
			const float roughness = std::max(.045f, float(row) / (size - 1));
			const float alpha = roughness * roughness;
			const float a2 = alpha * alpha;
			for (unsigned column = 0; column < size; ++column)
			{
				const float nv = std::max(.0001f, float(column) / (size - 1));
				const float vx = std::sqrt(1 - nv * nv);
				const float viewMask = std::sqrt(nv * nv * (1 - a2) + a2);
				const float stretchedX = alpha * vx / viewMask;
				const float stretchedZ = nv / viewMask;
				const float step = (1 + stretchedZ) / samples;
				float scale = 0, bias = 0;
				for (unsigned i = 0; i < samples; ++i)
				{
					const float z = 1 - (i + .5f) * step;
					const float radius2 = 1 - z * z;
					const float x = cosPhi[i] * std::sqrt(radius2);
					const float hx = alpha * (x + stretchedX);
					const float hy2 = a2 * (radius2 - x * x);
					const float hz = z + stretchedZ;
					const float inverseLength = 1 / std::sqrt(hx * hx + hy2 + hz * hz);
					const float vh = std::min((vx * hx + nv * hz) * inverseLength, 1.f);
					const float nl = 2 * vh * hz * inverseLength - nv;
					if (nl <= 0)
						continue;
					const float lightMask = std::sqrt(nl * nl * (1 - a2) + a2);
					const float weight = nl * (viewMask + nv) / (nl * viewMask + nv * lightMask);
					const float f = 1 - vh;
					const float fresnel = f * f * f * f * f;
					scale += (1 - fresnel) * weight;
					bias += fresnel * weight;
				}
				// Split two UNORM16 coefficients across RG and BA. Decoding after
				// interpolation preserves precision on devices with only RGBA8 filtering.
				unsigned char* pixel = pixels.data() + (row * size + column) * 4;
				auto pack = [](float sum, uint8_t* channel)
				{
					const unsigned int value = unsigned(std::clamp(sum / samples, 0.f, 1.f) * 65535 + .5f);
					channel[0] = uint8_t(value >> 8);
					channel[2] = uint8_t(value & 255);
				};
				pack(scale, pixel);
				pack(bias, pixel + 1);
			}
		});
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
	if (!resource)
		return;
	// A resource that changed since the last lookup may already be deleted.
	ResourceTexture* current = revision == Resource::Changes() ? resource : ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (current && current->serial == serial)
		current->DecreaseRC();
	resource = nullptr;
}

void TextureLease::Acquire()
{
	revision = Resource::Changes();
	resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
	if (!resource)
		return;
	try
	{
		if (!TextureImporter::ImportFromProject(resource).id)
			resource = nullptr;
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ERRO, "Could not load texture '%s': %s", resource->GetName().c_str(), e.what());
		resource = nullptr;
	}
	if (resource)
		serial = resource->serial;
}

Graphics::TextureBinding TextureLease::Binding()
{
	if (id.empty())
		return {};
	if (IsBuiltin(id))
		return Builtin(id);
	if (CameraAsset* feed = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_TEXTURE))
	{
		if (!Graphics::Inspecting())
			feed->Generate(Graphics::FrameCount() + 1);
		if (!feed->image)
			return Builtin("black");
		return {feed->image, false};
	}
	if (revision != Resource::Changes() || (resource && !resource->texture))
	{
		Release();
		Acquire();
	}
	if (!resource)
		return {};
	return {resource->texture->texture.id, resource->linear, false, resource->environment ? TextureSampling{} : resource->sampling};
}

bool TextureLease::IsBuiltin(const std::string& id)
{
	return id == "LS_Clouds" || id == "LS_Daylight" || id == "white" || id == "black" || id == "gray" || id == "bump";
}

Graphics::TextureBinding TextureLease::Builtin(const std::string& id)
{
	unsigned int& handle = builtins[id];
	if (id == "LS_Daylight" || id == "LS_Clouds")
	{
		if (!handle)
			handle = TextureImporter::CreateDaylight(id == "LS_Daylight");
		return {handle, true, false, {TextureWrap::Repeat, TextureWrap::Clamp}};
	}
	if (id == "LS_BRDF")
	{
		if (!handle)
			handle = CreateBrdfLookup();
		return {handle, true, false, {TextureWrap::Clamp, TextureWrap::Clamp}};
	}
	if (!handle)
	{
		uint8_t pixel[4] = {255, 255, 255, 255};
		if (id == "black")
			pixel[0] = pixel[1] = pixel[2] = 0;
		if (id == "gray")
			pixel[0] = pixel[1] = pixel[2] = 128;
		if (id == "bump")
			pixel[0] = pixel[1] = 128;
		handle = Graphics::CreateTexture(1, 1, pixel);
	}
	return {handle, id == "bump"};
}

void TextureLease::ReleaseBuiltins()
{
	for (std::pair<const std::string, unsigned int>& idEntry : builtins)
	{
		unsigned int& handle = idEntry.second;
		Graphics::Destroy(handle);
	}
	builtins.clear();
}

const std::string& TextureLease::Id() const
{
	return id;
}
