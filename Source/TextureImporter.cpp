#include "TextureImporter.h"
#include "Tools/DevILUtilities.h"
#include <memory>
#include "ShaderValue.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>
#include <execution>
#include <numeric>
#include "GameConfig.h"

#include "ProjectManager.h"

#include "Graphics.h"
#include "GraphicsTexture.h"
#include "Radiance.h"
#include "BlockCompression.h"
#include <sstream>
#include <cctype>
#include "DevIL/include/il.h"
#include "DevIL/include/ilu.h"

#include "Nlohmann/json.hpp"

#include "MeshRenderer.h"

#include "ResourceTexture.h"

namespace
{
	constexpr uint32_t radianceTag = 0x4648534c; // LSHF, linear RGBA32F panorama DDS.
	constexpr uint32_t environmentTag = 0x4249534c; // LSIB, prefiltered environment DDS.
	constexpr uint32_t filteredTag = 0x504d534c; // LSMP, prefiltered normal or cutout DDS.
	constexpr float pi = 3.14159265358979323846f;

	// Evaluate once when the built-in daylight panorama is first requested.
	// Project onto a high cloud layer, so the poles and panorama seam stay continuous.
	float CloudNoise(float x, float y)
	{
		auto lattice = [](int x, int y)
		{
			uint32_t n = uint32_t(x) * 0x9e3779b9u + uint32_t(y) * 0x85ebca6bu;
			n = (n ^ (n >> 16)) * 0x7feb352du;
			n = (n ^ (n >> 15)) * 0x846ca68bu;
			return float(n >> 8) / 16777216.f;
		};
		const int i = int(floorf(x)), j = int(floorf(y));
		float u = x - i, v = y - j;
		u *= u * (3 - 2 * u);
		v *= v * (3 - 2 * v);
		return std::lerp(std::lerp(lattice(i, j), lattice(i + 1, j), u), std::lerp(lattice(i, j + 1), lattice(i + 1, j + 1), u), v);
	}

	float3 DaylightRadiance(const float3& d, bool fixedSun)
	{
		const float3 horizon(.83f, .94f, 1.08f);
		if (d.y < 0)
		{
			return horizon + (float3(.135f, .12f, .105f) - horizon) * sqrtf(-d.y);
		}
		const float3 zenith(.065f, .26f, .74f);
		float3 sky = horizon + (zenith - horizon) * sqrtf(d.y);
		// The shaders draw the disk and glow of a sun that follows a light.
		const float sun = fixedSun ? (std::max)(0.f, d.Dot(float3(.5f, .663414f, .55667f))) : 0.f;
		const float scale = 2.4f / (d.y + .14f);
		float x = d.x * scale, y = d.z * scale;
		float density = 0, weight = .48f;
		for (int octave = 0; octave < 6; ++octave)
		{
			density += weight * CloudNoise(x, y);
			const float next = 1.6f * x - 1.2f * y;
			y = 1.2f * x + 1.6f * y;
			x = next;
			weight *= .55f;
		}
		float coverage = std::clamp((density - .565f) * 5.2f, 0.f, 1.f);
		coverage *= coverage * (3 - 2 * coverage) * (std::min)(1.f, d.y * 5);
		const float3 cloud = float3(1.05f, 1.08f, 1.14f) * (1.55f - .68f * coverage + .45f * sun);
		sky += (cloud - sky) * coverage;
		return sky + float3(1.f, .92f, .8f) * (1.9f * powf(sun, 20.f) + 4.f * powf(sun, 160.f));
	}

	int MipCount(int width, int height)
	{
		int count = 1;
		while (width > 1 || height > 1)
		{
			width = (std::max)(1, width / 2);
			height = (std::max)(1, height / 2);
			++count;
		}
		return count;
	}

	// DDS with the engine's exact packed RGBA8 layout. A zero tag denotes
	// a base level only. Older compressed files still use the image decoder.
	using DdsHeader = std::array<uint32_t, 32>;
	static_assert(sizeof(DdsHeader) == 128);

	DdsHeader ColorHeader(int width, int height, uint32_t tag)
	{
		DdsHeader header = {0x20534444, 124, 0x100f, uint32_t(height), uint32_t(width), uint32_t(width) * 4, 0, 0, tag, 0, 0, 0, 0, 0, 0, 0, 0,
			0, 0, 32, 0x41, 0, 32, 0xff, 0xff00, 0xff0000, 0xff000000, 0x1000, 0, 0, 0, 0};
		if (tag)
		{
			header[2] |= 0x20000; // DDSD_MIPMAPCOUNT
			header[7] = MipCount(width, height);
			header[27] |= 0x400008; // DDSCAPS_MIPMAP | DDSCAPS_COMPLEX
		}
		return header;
	}

	bool ReadColorHeader(std::string_view bytes, DdsHeader& header)
	{
		if (!bytes.starts_with("DDS "))
			return false;
		if (bytes.size() < sizeof(header))
			throw std::runtime_error("Truncated DDS header");
		memcpy(header.data(), bytes.data(), sizeof(header));
		const bool baked = header[8] == environmentTag || header[8] == filteredTag;
		if (!baked &&
			(header[2] != 0x100f || header[7] || header[8] || header[20] != 0x41 || header[21] || header[22] != 32 || header[23] != 0xff ||
				header[24] != 0xff00 || header[25] != 0xff0000 || header[26] != 0xff000000))
			return false;

		const int width = int(header[4]), height = int(header[3]);
		if (width < 1 || height < 1 || uint64_t(width) * height > (bytes.size() - sizeof(header)) / 4 ||
			header != ColorHeader(width, height, header[8]))
			throw std::runtime_error("Invalid RGBA8 DDS header or extent");

		size_t remaining = bytes.size() - sizeof(header);
		for (uint32_t level = 0; level < (std::max)(header[7], 1u); ++level)
		{
			int w = (std::max)(1, width >> level), h = (std::max)(1, height >> level);
			size_t size = size_t(w) * h * 4;
			if (size > remaining)
				throw std::runtime_error("Truncated RGBA8 DDS mip chain");
			remaining -= size;
		}
		if (remaining)
			throw std::runtime_error("Unexpected RGBA8 DDS payload length");
		return true;
	}

	// Hammersley samples on the hemisphere. Reflect the view about GGX half vectors
	// with V = N for specular, or importance-sample cosine directly for diffuse.
	std::vector<float4> EnvironmentKernel(int samples, float roughness, bool diffuse)
	{
		std::vector<float4> kernel;
		float total = 0;
		const float alpha = roughness * roughness;
		for (int i = 0; i < samples; ++i)
		{
			float u = 0;
			float bit = .5f;
			for (int k = i; k; k >>= 1)
			{
				if (k & 1)
					u += bit;
				bit *= .5f;
			}
			const float v = (i + .5f) / samples;
			const float z = diffuse ? sqrtf(1 - v) : 2 * (1 - v) / (1 + (alpha * alpha - 1) * v) - 1;
			if (z <= 0)
				continue;
			const float radius = sqrtf((std::max)(0.f, 1 - z * z));
			const float weight = diffuse ? 1.f : z;
			kernel.emplace_back(radius * cosf(2 * pi * u), radius * sinf(2 * pi * u), z, weight);
			total += weight;
		}
		for (float4& sample : kernel)
			sample.w /= total;
		return kernel;
	}

	template<class Read> float3 ReadPanorama(int width, int height, const float3& d, const Read& rgb)
	{
		float x = (atan2f(d.x, d.z) / (2 * pi) + .5f) * width - .5f;
		float y = std::clamp((.5f - asinf(std::clamp(d.y, -1.f, 1.f)) / pi) * height - .5f, 0.f, float(height - 1));
		int left = int(floorf(x)), top = int(y);
		float u = x - left, v = y - top;
		left = (left + width) % width;
		int right = (left + 1) % width;
		int bottom = (std::min)(height - 1, top + 1);
		float3 a = rgb(left, top) * (1 - u) + rgb(right, top) * u;
		float3 b = rgb(left, bottom) * (1 - u) + rgb(right, bottom) * u;
		return a * (1 - v) + b * v;
	}

	// Average the solid angle covered by a convolution sample first. Otherwise a
	// single very bright sun pixel can turn into isolated fireflies in rough mips.
	template<class Read> std::vector<float3> ReducePanorama(int width, int height, int targetWidth, const Read& read)
	{
		const int targetHeight = targetWidth / 2;
		std::vector<float3> values(size_t(targetWidth) * targetHeight, float3::zero);
		for (int y = 0; y < targetHeight; ++y)
		{
			float3* row = values.data() + size_t(y) * targetWidth;
			float total = 0;
			for (int v = y * height / targetHeight; v < (y + 1) * height / targetHeight; ++v)
			{
				const float weight = sinf(pi * (v + .5f) / height);
				total += weight;
				for (int x = 0; x < targetWidth; ++x)
				{
					const int begin = x * width / targetWidth;
					const int end = (x + 1) * width / targetWidth;
					float3 sum = float3::zero;
					for (int u = begin; u < end; ++u)
						sum += read(u, v);
					row[x] += sum * (weight / (end - begin));
				}
			}
			for (int x = 0; x < targetWidth; ++x)
				row[x] /= total;
		}
		return values;
	}

	template<class Read, class Store>
	void FilterPanorama(int width, int height, int levels, const Read& read, const Store& store, bool hdr = false)
	{
		// The shader reads roughness from the upper levels and diffuse irradiance at 16 x 8.
		const int specularLevels = (std::max)(levels - 6, 1);
		std::vector<float3> reduced;
		int sourceWidth = width;
		auto sampleRGB = [&](int x, int y)
		{
			if (reduced.empty())
				return read(x, y);
			return reduced[size_t(y) * sourceWidth + x];
		};
		for (int level = 1; level < levels; ++level)
		{
			const int w = (std::max)(1, width >> level), h = (std::max)(1, height >> level);
			const int samples = std::clamp(3000000 / (w * h), 8, 256);
			const float roughness = (std::min)(1.f, float(level) / specularLevels);
			const std::vector<float4> kernel = EnvironmentKernel(samples, roughness, level > specularLevels);
			if (hdr)
			{
				// GGX peak PDF at V = N is 1 / (4 pi alpha²). Match the sample's
				// footprint at the equator and keep a small grid for diffuse lighting.
				const float target = sqrtf(pi * samples) / (roughness * roughness);
				int size = 32;
				while (size < target)
					size *= 2;
				if (size < sourceWidth)
				{
					reduced = ReducePanorama(sourceWidth, sourceWidth / 2, size, sampleRGB);
					sourceWidth = size;
				}
			}
			auto output = store(w, h);
			std::vector<int> rows(h);
			std::iota(rows.begin(), rows.end(), 0);
			std::for_each(std::execution::par, rows.begin(), rows.end(), [&](int y)
			{
				float latitude = pi * (.5f - (y + .5f) / h);
				float sy = sinf(latitude), cy = cosf(latitude);
				for (int x = 0; x < w; ++x)
				{
					float longitude = 2 * pi * ((x + .5f) / w - .5f);
					float sx = sinf(longitude), cx = cosf(longitude);
					const float3 right(cx, 0, -sx), up(-sx * sy, cy, -cx * sy), normal(sx * cy, sy, cx * cy);
					float3 sum = float3::zero;
					for (const float4& sample : kernel)
					{
						const float3 direction = right * sample.x + up * sample.y + normal * sample.z;
						sum += ReadPanorama(sourceWidth, reduced.empty() ? height : sourceWidth / 2, direction, sampleRGB) * sample.w;
					}
					output(size_t(y) * w + x, sum);
				}
			});
		}
	}

	void BakeEnvironment(const uint8_t* source, int width, int height, int levels, std::string& bytes)
	{
		std::array<float, 256> linear;
		for (int i = 0; i < 256; ++i)
			linear[i] = ShaderValues::ToLinear(float4(i / 255.f, 0, 0, 1)).x;
		auto read = [&](int x, int y)
		{
			const unsigned char* color = source + (size_t(y) * width + x) * 4;
			return float3(linear[color[0]], linear[color[1]], linear[color[2]]);
		};
		FilterPanorama(width, height, levels, read, [&](int w, int h)
		{
			size_t offset = bytes.size();
			bytes.resize(offset + size_t(w) * h * 4);
			uint8_t* output = reinterpret_cast<uint8_t*>(bytes.data()) + offset;
			return [output](size_t index, const float3& color)
			{
				float4 rgb = ShaderValues::ToGamma(float4(color, 1));
				uint8_t* dst = output + index * 4;
				for (int channel = 0; channel < 3; ++channel)
					dst[channel] = uint8_t(std::clamp(rgb[channel], 0.f, 1.f) * 255 + .5f);
				dst[3] = 255;
			};
		});
	}

	// DDS with the legacy A32B32G32R32F FourCC. Each texel contains linear RGBA.
	DdsHeader RadianceHeader(int width, int height)
	{
		std::array<unsigned int, 32> header = ColorHeader(width, height, radianceTag);
		header[5] = uint32_t(width) * 16;
		header[20] = 4;
		header[21] = 116;
		std::fill(header.begin() + 22, header.begin() + 27, 0u);
		return header;
	}

	size_t RadianceSize(int width, int height)
	{
		size_t bytes = sizeof(DdsHeader);
		const int levels = MipCount(width, height);
		for (int level = 0; level < levels; ++level)
			bytes += size_t((std::max)(1, width >> level)) * (std::max)(1, height >> level) * 16;
		return bytes;
	}

	bool IsRadiance(std::string_view bytes)
	{
		return bytes.size() >= sizeof(DdsHeader) && bytes.substr(0, 4) == "DDS " && bytes.substr(32, 4) == "LSHF";
	}

	void CheckPanoramaSize(int width, int height)
	{
		if (width <= 0 || height <= 0 || int64_t(height) * 2 != width || uint64_t(width) * height > INT_MAX / 16 ||
			RadianceSize(width, height) > INT_MAX)
			throw std::runtime_error("Expected a 2:1 Radiance panorama with a derived texture smaller than 2 GiB.");
	}

	DdsHeader ReadRadianceHeader(std::string_view bytes, size_t fileSize)
	{
		if (!IsRadiance(bytes))
			throw std::runtime_error("Reimport the .hdr panorama to rebuild its linear mip chain.");
		DdsHeader header;
		memcpy(header.data(), bytes.data(), sizeof(header));
		int width = int(header[4]), height = int(header[3]);
		CheckPanoramaSize(width, height);
		if (header != RadianceHeader(width, height) || fileSize != RadianceSize(width, height))
			throw std::runtime_error("Invalid Radiance DDS header or mip chain length");
		return header;
	}

	// Decode modern separate-channel scanlines and older interleaved RGBE rows.
	using Rgbe = std::array<uint8_t, 4>;
	void ReadScanline(std::string_view& source, std::vector<Rgbe>& row)
	{
		auto next = [&]()
		{
			if (source.empty())
				throw std::runtime_error("Truncated Radiance scanline");
			uint8_t value = uint8_t(source.front());
			source.remove_prefix(1);
			return value;
		};
		size_t width = row.size();
		if (width >= 8 && width <= 32767 && source.size() >= 4 && source[0] == 2 && source[1] == 2 && !(uint8_t(source[2]) & 128))
		{
			if ((size_t(uint8_t(source[2])) << 8 | uint8_t(source[3])) != width)
				throw std::runtime_error("Invalid Radiance scanline width");
			source.remove_prefix(4);
			for (int channel = 0; channel < 4; ++channel)
			{
				size_t x = 0;
				while (x < width)
				{
					int code = next();
					size_t count = code > 128 ? code - 128 : code;
					if (!count || count > width - x)
						throw std::runtime_error("Invalid Radiance scanline run");
					uint8_t repeated = code > 128 ? next() : 0;
					for (size_t i = 0; i < count; ++i)
						row[x++][channel] = code > 128 ? repeated : next();
				}
			}
			return;
		}
		size_t x = 0;
		unsigned shift = 0;
		while (x < width)
		{
			Rgbe value{next(), next(), next(), next()};
			if (value[0] == 1 && value[1] == 1 && value[2] == 1)
			{
				if (!x || shift >= 32)
					throw std::runtime_error("Invalid Radiance repeat code");
				size_t count = size_t(value[3]) << shift;
				if (count > width - x)
					throw std::runtime_error("Radiance repeat exceeds row");
				std::fill_n(row.begin() + x, count, row[x - 1]);
				x += count;
				shift += 8;
			}
			else
			{
				row[x++] = value;
				shift = 0;
			}
		}
	}

	std::string BakeRadiance(std::string_view source, size_t& clipped)
	{
		clipped = 0;
		auto line = [&]()
		{
			size_t end = source.find('\n');
			if (end == std::string_view::npos || end > 4096)
				throw std::runtime_error("Invalid Radiance header");
			std::string_view text = source.substr(0, end);
			source.remove_prefix(end + 1);
			if (text.ends_with('\r'))
				text.remove_suffix(1);
			return text;
		};
		std::string_view magic = line();
		if (magic != "#?RADIANCE" && magic != "#?RGBE")
			throw std::runtime_error("Expected Radiance RGBE data");
		bool rgb = false;
		for (std::string_view field = line(); !field.empty(); field = line())
			if (field.starts_with("FORMAT="))
				rgb = field == "FORMAT=32-bit_rle_rgbe";
		std::istringstream dimensions{std::string(line())};
		std::string rows, columns;
		int width, height;
		if (!rgb || !(dimensions >> rows >> height >> columns >> width) || (rows != "-Y" && rows != "+Y") ||
			(columns != "+X" && columns != "-X"))
			throw std::runtime_error("Use RGBE Radiance format with Y scanlines and X pixels.");
		CheckPanoramaSize(width, height);
		if (source.size() < size_t(height) * 4)
			throw std::runtime_error("Truncated Radiance pixel data");
		const std::array<unsigned int, 32> header = RadianceHeader(width, height);
		std::string bytes(RadianceSize(width, height), 0);
		memcpy(bytes.data(), header.data(), sizeof(header));
		char* pixels = bytes.data() + sizeof(header);
		auto write = [pixels](size_t index, const float3& color)
		{
			// Limit derived mips too, since floating-point accumulation can overshoot.
			const float rgba[4]{(std::min)(color.x, 65504.f), (std::min)(color.y, 65504.f), (std::min)(color.z, 65504.f), 1};
			memcpy(pixels + index * 16, rgba, sizeof(rgba));
		};
		std::vector<Rgbe> row(width);
		for (int y = 0; y < height; ++y)
		{
			ReadScanline(source, row);
			size_t start = size_t(rows == "-Y" ? y : height - 1 - y) * width;
			for (int x = 0; x < width; ++x)
			{
				const std::array<unsigned char, 4>& pixel = row[columns == "+X" ? x : width - 1 - x];
				const float scale = pixel[3] ? std::ldexp(1.f, int(pixel[3]) - 136) : 0;
				float3 color(pixel[0] * scale, pixel[1] * scale, pixel[2] * scale);
				if (color.x > 65504 || color.y > 65504 || color.z > 65504)
					++clipped;
				write(start + x, color);
			}
		}
		auto read = [&](int x, int y)
		{
			float rgba[4];
			memcpy(rgba, pixels + (size_t(y) * width + x) * 16, sizeof(rgba));
			return float3(rgba[0], rgba[1], rgba[2]);
		};
		size_t offset = size_t(width) * height;
		FilterPanorama(width, height, int(header[7]), read, [&](int w, int h)
		{
			size_t start = offset;
			offset += size_t(w) * h;
			return [write, start](size_t index, const float3& color)
			{
				write(start + index, color);
			};
		}, true);
		return bytes;
	}

	// Choose the closest representable coverage at the material cutoff. Equal
	// alpha values stay together, even on a level too small for an exact match.
	void PreserveCoverage(uint8_t* pixels, size_t count, int cutoff, double coverage)
	{
		std::array<size_t, 256> histogram{};
		for (size_t i = 0; i < count; ++i)
			++histogram[pixels[4 * i + 3]];
		size_t visible = 0;
		double target = coverage * count;
		double best = target;
		int threshold = 256;
		for (int alpha = 255; alpha > 0; --alpha)
		{
			visible += histogram[alpha];
			double error = std::abs(double(visible) - target);
			if (error < best || (error == best && abs(alpha - cutoff) < abs(threshold - cutoff)))
			{
				best = error;
				threshold = alpha;
			}
		}
		if (threshold == cutoff)
			return;
		for (size_t i = 0; i < count; ++i)
		{
			uint8_t& alpha = pixels[i * 4 + 3];
			alpha = uint8_t((std::min)(255, int(alpha) * cutoff / threshold));
		}
	}

	void BakeSurfaceMips(int width, int height, bool normalMap, float cutoff, std::string& bytes, bool linear = false)
	{
		const int reference = int(ceilf(cutoff * 255));
		size_t previous = 128;
		double coverage = 0;
		if (reference > 0)
		{
			for (size_t i = previous + 3; i < bytes.size(); i += 4)
				if (uint8_t(bytes[i]) >= reference)
					++coverage;
			coverage /= double(width) * height;
		}
		while (width > 1 || height > 1)
		{
			int w = (std::max)(1, width / 2);
			int h = (std::max)(1, height / 2);
			size_t offset = bytes.size();
			size_t count = size_t(w) * h;
			bytes.resize(offset + count * 4);
			uint8_t* data = reinterpret_cast<uint8_t*>(bytes.data());
			uint8_t* output = data + offset;
			Graphics::ReduceMip(data + previous, output, width, height, normalMap || linear);
			if (normalMap)
			{
				for (size_t i = 0; i < count; ++i)
				{
					uint8_t* p = output + 4 * i;
					float3 normal(p[0] - 127.5f, p[1] - 127.5f, p[2] - 127.5f);
					if (normal.LengthSq() <= 1.f)
						normal = float3::unitZ;
					else
						normal.Normalize();
					for (int k = 0; k < 3; ++k)
						p[k] = uint8_t(std::clamp(normal[k] * 127.5f + 128.f, 0.f, 255.f));
				}
			}
			if (reference > 0)
				PreserveCoverage(output, count, reference, coverage);
			previous = offset;
			width = w;
			height = h;
		}
	}

	struct Decoder
	{
		std::lock_guard<std::mutex> lock{DevILUtilities::imageMutex};
		ILuint id{};
		Decoder()
		{
			ilPushAttrib(IL_ORIGIN_BIT);
			ilGenImages(1, &id);
			ilBindImage(id);
		}
		~Decoder()
		{
			ilDeleteImages(1, &id);
			ilPopAttrib();
		}
	};
}
bool Radiance::IsSource(std::string_view path)
{
	if (path.size() < 4)
		return false;
	const std::string_view ext = path.substr(path.size() - 4);
	return ext[0] == '.' && std::tolower(uint8_t(ext[1])) == 'h' && std::tolower(uint8_t(ext[2])) == 'd' &&
		std::tolower(uint8_t(ext[3])) == 'r';
}

std::string Radiance::Encode(std::string_view source, size_t& clipped)
{
	return BakeRadiance(source, clipped);
}

void Radiance::Validate(std::string_view bytes)
{
	ReadRadianceHeader(bytes, bytes.size());
}

std::pair<int, int> Radiance::Dimensions(std::string_view header, size_t fileSize)
{
	const std::array<unsigned int, 32> hdr = ReadRadianceHeader(header, fileSize);
	return {int(hdr[4]), int(hdr[3])};
}

void Radiance::PreviewPixel(const float* color, uint8_t* output)
{
	float4 mapped(0, 0, 0, 1);
	for (int k = 0; k < 3; ++k)
	{
		if (!(color[k] >= 0 && color[k] <= 65504.f))
			throw std::runtime_error("Invalid Radiance preview data");
		mapped[k] = color[k] / (1 + color[k]);
	}
	float4 gamma = ShaderValues::ToGamma(mapped);
	for (int k = 0; k < 3; ++k)
		output[k] = uint8_t(gamma[k] * 255 + .5f);
	output[3] = 255;
}

Texture TextureImporter::checkers;

// The same linear panorama drives the visible sky, diffuse irradiance and rough
// reflections. Its broad highlights avoid baking a second sharp sun into the scene.
uint TextureImporter::CreateDaylight(bool sun)
{
	return CreateEnvironment([sun](const float3& d)
	{
		return DaylightRadiance(d, sun);
	});
}

uint TextureImporter::CreateEnvironment(const std::function<float3(const float3&)>& sample)
{
	constexpr int width = 1024, height = 512;
	const int levels = MipCount(width, height);
	bool hdr = true;
	size_t count = 0;
	try
	{
		count = Graphics::ValidateRadiance(width, height);
	}
	catch (const std::runtime_error& error)
	{
		LOG(LOG_TYPE::ATTENTION, "Using linear RGBA8 daylight. %s", error.what());
		hdr = false;
		for (int level = 0; level < levels; ++level)
		{
			count += size_t((std::max)(width >> level, 1)) * (std::max)(height >> level, 1) * 4;
		}
	}
	std::vector<float> pixels(count, 1.f);
	auto write = [&](size_t pixel, const float3& value)
	{
		memcpy(pixels.data() + 4 * pixel, value.ptr(), 3 * sizeof(float));
	};
	std::vector<int> rows(height);
	std::iota(rows.begin(), rows.end(), 0);
	std::for_each(std::execution::par, rows.begin(), rows.end(), [&](int y)
	{
		const float latitude = pi * ((y + .5f) / height - .5f);
		const float up = sinf(latitude);
		const float radius = cosf(latitude);
		for (int x = 0; x < width; ++x)
		{
			const float angle = 2 * pi * ((x + .5f) / width - .5f);
			write(y * width + x, sample(float3(radius * sinf(angle), up, radius * cosf(angle))));
		}
	});
	auto read = [&](int x, int y)
	{
		float* rgb = pixels.data() + 4 * (y * width + x);
		return float3(rgb[0], rgb[1], rgb[2]);
	};
	size_t offset = width * height;
	FilterPanorama(width, height, levels, read, [&](int w, int h)
	{
		const size_t start = offset;
		offset += size_t(w) * h;
		return [write, start](size_t index, const float3& value)
		{
			write(start + index, value);
		};
	});
	if (hdr)
		return Graphics::CreateRadiance(width, height, pixels.data(), pixels.size());
	std::vector<uint8_t> bytes(count);
	std::transform(pixels.begin(), pixels.end(), bytes.begin(), [](float value)
	{
		return uint8_t(std::clamp(value, 0.f, 1.f) * 255 + .5f);
	});
	return Graphics::CreateTexture(width, height, bytes.data(), false, true, true, true);
}

TextureImporter::TextureImporter()
{
	ilInit();
	iluInit();
}

TextureImporter::~TextureImporter()
{
}

void TextureImporter::CheckerImage()
{
	const uint checkersHeight = 255;
	const uint checkersWidth = 255;

	unsigned char checkerImage[checkersHeight][checkersWidth][4];
	for (int i = 0; i < checkersHeight; i++)
	{
		for (int j = 0; j < checkersWidth; j++)
		{
			int c = ((((i & 0x8) == 0) ^ (((j & 0x8)) == 0))) * 255;
			checkerImage[i][j][0] = (unsigned char)c;
			checkerImage[i][j][1] = (unsigned char)c;
			checkerImage[i][j][2] = (unsigned char)c;
			checkerImage[i][j][3] = (unsigned char)255;
		}
	}

	checkers.id = Graphics::CreateTexture(checkersWidth, checkersHeight, checkerImage, true);

	checkers.path = "DEBUG TEXTURE(CHECKERS)";
	checkers.w = checkersWidth;
	checkers.h = checkersHeight;
}

static bool DecodePreview(const std::string& bytes, int& width, int& height, std::vector<uint8_t>& pixels)
{
	if (BlockCompression::IsCompressed(bytes))
	{
		BlockCompression::Image image = BlockCompression::Validate(bytes);
		if (size_t(image.width) * image.height > 33554432)
			return false;
		width = image.width;
		height = image.height;
		pixels = BlockCompression::Decode(image, false, true);
		return true;
	}
	if (IsRadiance(bytes))
	{
		std::array<unsigned int, 32> hdr = ReadRadianceHeader(bytes, bytes.size());
		const size_t count = size_t(hdr[4]) * hdr[3];
		if (count > 33554432)
			return false;
		width = int(hdr[4]);
		height = int(hdr[3]);
		pixels.resize(count * 4);
		// Tone map only the CPU preview. The sky and its lighting stay linear.
		for (size_t i = 0; i < count; ++i)
		{
			float rgba[4];
			memcpy(rgba, bytes.data() + sizeof(hdr) + i * 16, sizeof(rgba));
			Radiance::PreviewPixel(rgba, pixels.data() + 4 * i);
		}
		return true;
	}
	DdsHeader header;
	if (ReadColorHeader(bytes, header))
	{
		const size_t count = size_t(header[4]) * header[3];
		if (count > 33554432)
			return false;
		width = int(header[4]);
		height = int(header[3]);
		const unsigned char* first = reinterpret_cast<const uint8_t*>(bytes.data()) + sizeof(header);
		pixels.assign(first, first + count * 4);
		return true;
	}
	Decoder decoder;
	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
	if (!ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) || !ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
		return false;
	int w = ilGetInteger(IL_IMAGE_WIDTH), h = ilGetInteger(IL_IMAGE_HEIGHT);
	if (w < 1 || h < 1 || size_t(w) * h > 33554432)
		return false;
	width = w;
	height = h;
	pixels.assign(ilGetData(), ilGetData() + size_t(w) * h * 4);
	return true;
}

bool TextureImporter::DecodeUI(const std::string& path, int& width, int& height, std::vector<uint8_t>& pixels)
{
	return DecodePreview(GameFiles::Load(path), width, height, pixels);
}

float3 TextureImporter::SampleDaylight(const float3& direction, bool sun)
{
	return DaylightRadiance(direction, sun);
}

bool TextureImporter::DecodeLighting(const std::string& path, bool linear, int& width, int& height, std::vector<float4>& pixels)
{
	std::string bytes = GameFiles::Load(path);
	std::vector<uint8_t> rgba;
	const bool hdr = IsRadiance(bytes);
	int w = 0, h = 0;
	if (hdr)
	{
		std::array<unsigned int, 32> header = ReadRadianceHeader(bytes, bytes.size());
		w = int(header[4]);
		h = int(header[3]);
	}
	else if (!DecodePreview(bytes, w, h, rgba))
		return false;
	// Match the runtime's bottom-up UVs. Limit storage for large source textures.
	width = (std::min)(1024, w);
	height = (std::min)(1024, h);
	pixels.resize(size_t(width) * height);
	for (int y = 0; y < height; ++y)
	{
		const int row = h - 1 - int((y + .5f) * h / height);
		for (int x = 0; x < width; ++x)
		{
			size_t i = size_t(row) * w + int((x + .5f) * w / width);
			float4& color = pixels[y * width + x];
			if (hdr)
			{
				memcpy(color.ptr(), bytes.data() + sizeof(DdsHeader) + i * 16, 16);
			}
			else
			{
				const unsigned char* p = rgba.data() + 4 * i;
				color = float4(p[0], p[1], p[2], p[3]) * (1.f / 255.f);
				if (!linear)
					color = ShaderValues::ToLinear(color);
			}
		}
	}
	return true;
}

namespace
{
	// Keep probe sampling independent of Vulkan readback and packaged file I/O.
	// Pick the centers of the same cells in every format, including tiny images.
	void CaptureLighting(TextureData& data, int width, int height, const void* rgba, bool hdr = false)
	{
		constexpr int side = TextureData::sampleSide;
		auto offset = [&](int x, int y)
		{
			size_t col = size_t(2 * x + 1) * width / (2 * side);
			size_t row = size_t(2 * y + 1) * height / (2 * side);
			return 4 * (row * width + col);
		};
		data.lightingScale = 1;
		const float* pixels = static_cast<const float*>(rgba);
		if (hdr)
		{
			for (int y = 0; y < side; ++y)
				for (int x = 0; x < side; ++x)
					for (int i = 0; i < 3; ++i)
						data.lightingScale = (std::max)(data.lightingScale, pixels[offset(x, y) + i]);
		}
		for (int y = 0; y < side; ++y)
		{
			for (int x = 0; x < side; ++x)
			{
				const size_t index = offset(x, y);
				unsigned char* sample = data.lighting.data() + (y * side + x) * 4;
				if (hdr)
				{
					for (int i = 0; i < 3; ++i)
						sample[i] = uint8_t(std::clamp(pixels[index + i] / data.lightingScale, 0.f, 1.f) * 255 + .5f);
					sample[3] = 255;
				}
				else
					memcpy(sample, static_cast<const uint8_t*>(rgba) + index, 4);
			}
		}
	}

	void CaptureBlocks(TextureData& data, BlockCompression::Image level)
	{
		while ((std::max)(level.width, level.height) > TextureData::sampleSide * 2)
		{
			level.blocks.remove_prefix(level.baseBytes);
			level.width = (std::max)(1, level.width / 2);
			level.height = (std::max)(1, level.height / 2);
			level.baseBytes = size_t((level.width + 3) / 4) * ((level.height + 3) / 4) * (level.bc3 ? 16 : 8);
		}
		std::vector<unsigned char> pixels = BlockCompression::Decode(level, false, false);
		CaptureLighting(data, level.width, level.height, pixels.data());
	}
}

static TextureData* UploadImage(const std::string& filePath, std::string bytes, bool nearest, bool mipmaps, bool linear)
{
	if (BlockCompression::IsCompressed(bytes))
	{
		const BlockCompression::Image image = BlockCompression::Validate(bytes);
		if (image.linear != linear)
			throw std::runtime_error("Reimport the BC texture after changing its color space.");
		std::unique_ptr<TextureData> data = std::make_unique<TextureData>();
		data->texture.w = image.width;
		data->texture.h = image.height;
		CaptureBlocks(*data, image);
		data->texture.path = filePath;
		const size_t size = mipmaps ? image.blocks.size() : image.baseBytes;
		data->texture.id =
			Graphics::CreateCompressedTexture(image.width, image.height, image.blocks.data(), size, image.bc3, nearest, mipmaps, linear);
		if (!data->texture.id)
		{
			// The same decoded levels also drive CPU previews, including partial edge blocks.
			std::vector<unsigned char> rgba = BlockCompression::Decode(image, mipmaps, false);
			data->texture.id = Graphics::CreateTexture(image.width, image.height, rgba.data(), nearest, mipmaps, linear, true);
		}
		return data.release();
	}
	if (IsRadiance(bytes))
	{
		const std::array<unsigned int, 32> hdr = ReadRadianceHeader(bytes, bytes.size());
		int width = int(hdr[4]), height = int(hdr[3]);
		std::vector<float> pixels((bytes.size() - sizeof(hdr)) / sizeof(float));
		size_t offset = 0;
		for (uint32_t level = 0; level < hdr[7]; ++level)
		{
			int w = (std::max)(1, width >> level), h = (std::max)(1, height >> level);
			size_t pitch = size_t(w) * 4;
			for (int y = 0; y < h; ++y)
			{
				const char* src = bytes.data() + sizeof(hdr) + (offset + y * pitch) * sizeof(float);
				memcpy(pixels.data() + offset + (h - 1 - y) * pitch, src, pitch * sizeof(float));
			}
			offset += pitch * h;
		}
		std::string().swap(bytes);
		std::unique_ptr<TextureData> data = std::make_unique<TextureData>();
		data->texture.w = width;
		data->texture.h = height;
		data->texture.path = filePath;
		CaptureLighting(*data, width, height, pixels.data(), true);
		data->texture.id = Graphics::CreateRadiance(width, height, pixels.data(), pixels.size());
		return data.release();
	}
	DdsHeader header;
	if (ReadColorHeader(bytes, header))
	{
		const int width = int(header[4]), height = int(header[3]);
		const bool panorama = header[8] == environmentTag;
		const bool supplied = header[7] != 0;
		// The DDS is top-left. Flip every supplied level for the engine's lower-left UV convention.
		size_t offset = sizeof(header);
		for (uint32_t level = 0; level < (std::max)(header[7], 1u); ++level)
		{
			int w = (std::max)(1, width >> level), h = (std::max)(1, height >> level);
			size_t pitch = size_t(w) * 4;
			for (int y = 0; y < h / 2; ++y)
			{
				char* top = bytes.data() + offset + y * pitch;
				std::swap_ranges(top, top + pitch, bytes.data() + offset + (h - 1 - y) * pitch);
			}
			offset += pitch * h;
		}
		std::unique_ptr<TextureData> data = std::make_unique<TextureData>();
		data->texture.w = width;
		data->texture.h = height;
		data->texture.path = filePath;
		CaptureLighting(*data, width, height, bytes.data() + sizeof(header));
		data->texture.id =
			Graphics::CreateTexture(width, height, bytes.data() + sizeof(header), nearest, panorama || mipmaps, linear, supplied);
		return data.release();
	}
	Decoder decoder;

	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_LOWER_LEFT);

	ILboolean success = ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) && ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE);

	if (success == IL_TRUE)
	{
		uint w = ilGetInteger(IL_IMAGE_WIDTH);
		uint h = ilGetInteger(IL_IMAGE_HEIGHT);
		LOG(LOG_TYPE::SUCCESS, "SUCCESS: Loading image '%s' of size (%i x %i) pixels .", filePath.c_str(), w, h);

		if (!Graphics::IsTexture(TextureImporter::checkers.id))
			TextureImporter::CheckerImage();
		std::unique_ptr<TextureData> txtData = std::make_unique<TextureData>();
		txtData->texture.w = w;
		txtData->texture.h = h;
		txtData->texture.path = filePath;
		CaptureLighting(*txtData, int(w), int(h), ilGetData());
		txtData->texture.id = Graphics::CreateTexture(w, h, ilGetData(), nearest, mipmaps, linear);
		return txtData.release();
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "ERROR: Could not load Texture '%s'", iluErrorString(ilGetError()));
	}

	// return checkers;
	return nullptr;
}

TextureData* TextureImporter::ImportTexture(std::string filePath, bool nearest, bool mipmaps, bool linear)
{
	return UploadImage(filePath, GameFiles::Load(filePath), nearest, mipmaps, linear);
}

int TextureImporter::ImportResourceIcon(std::string filePath, bool monochrome)
{
	std::string bytes;
	try
	{
		bytes = GameFiles::Read(GameFiles::Binaries() / filePath);
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Could not read icon %s: %s", filePath.c_str(), error.what());
		return 0;
	}

	// ImGui uses top-left UVs, unlike imported game textures.
	Decoder decoder;
	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_UPPER_LEFT);

	uint id = 0;
	if (ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) && ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
	{
		const int w = ilGetInteger(IL_IMAGE_WIDTH);
		const int h = ilGetInteger(IL_IMAGE_HEIGHT);
		unsigned char* pixels = ilGetData();
		// Treat monochrome PNGs as alpha masks so even black strokes can be tinted.
		if (monochrome)
		{
			for (int i = 0; i < w * h * 4; i += 4)
			{
				pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
			}
		}
		id = Graphics::CreateTexture(w, h, pixels);
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "Could not load icon %s: %s", filePath.c_str(), iluErrorString(ilGetError()));
	}

	return id;
}

Texture TextureImporter::ImportFromProject(ResourceTexture* resource)
{
	if (resource == nullptr)
		return Texture();

	// Increase Reference Count
	resource->IncreaseRC();

	TextureData* toReturn = nullptr;
	// Check if it has been already loaded
	if (resource->GetRC() > 1 && resource->texture)
	{
		LOG(LOG_TYPE::SUCCESS, "RC '%i': Texture '%s' is already loaded.", resource->GetRC(), resource->GetProjectFile().c_str());
		toReturn = resource->texture;
	}
	else
	{
		// LOG(LOG_TYPE::ATTENTION, "Loading new texture to memory.");
		try
		{
			resource->texture = ImportTexture(resource->GetProjectFile(), resource->nearest, resource->mipmaps, resource->linear);
		}
		catch (...)
		{
			resource->DecreaseRC();
			throw;
		}
		if (!resource->texture)
		{
			resource->DecreaseRC();
			return {};
		}
		resource->texture->texture.resUuid = resource->GetUUID(); // Assign the res uuid to the texture.
		toReturn = resource->texture;
	}

	if (toReturn == nullptr)
		return Texture();
	else
		return toReturn->texture;
}

void TextureImporter::ImportToProject(ResourceTexture* resource)
{
	const bool hdr = Radiance::IsSource(resource->GetAssetsFile());
	std::string bytes;
	if (hdr)
	{
		try
		{
			size_t clipped = 0;
			bytes = Radiance::Encode(GameFiles::Read(resource->GetAssetsFile()), clipped);
			if (clipped)
			{
				LOG(LOG_TYPE::ATTENTION,
					"%s: limited %zu panorama pixels to the RGBA16F maximum (65504). Lower the source exposure to preserve those highlights.",
					resource->GetAssetsFile().c_str(), clipped);
			}
		}
		catch (const std::runtime_error& error)
		{
			LOG(LOG_TYPE::ERRO, "Cannot import %s: %s", resource->GetAssetsFile().c_str(), error.what());
			return;
		}
	}
	else
	{
		Decoder decoder;
		ilEnable(IL_ORIGIN_SET);
		ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
		if (!ilLoadImage(resource->GetAssetsFile().c_str()) || !ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
		{
			LOG(LOG_TYPE::ERRO, "Could not decode '%s': %s", resource->GetAssetsFile().c_str(), iluErrorString(ilGetError()));
			return;
		}
		const int width = ilGetInteger(IL_IMAGE_WIDTH), height = ilGetInteger(IL_IMAGE_HEIGHT);
		bytes = EncodeColorDDS(ilGetData(), width, height, resource->environment, resource->normalMap, resource->alphaCutoff);
		if (resource->compressed && !resource->normalMap && !resource->environment)
		{
			// Alpha-tested textures already contain coverage-adjusted mips.
			if (resource->alphaCutoff == 0)
				BakeSurfaceMips(width, height, false, 0, bytes, resource->linear);
			std::string_view rgba = std::string_view(bytes).substr(sizeof(DdsHeader));
			bytes = BlockCompression::Encode(width, height, rgba, resource->linear, resource->alphaCutoff);
		}
	}
	const std::string path = std::string(PROJECT_TEXTURE) + resource->GetUUID() + ".dds";
	// Stage resident image replacement before publishing a new derived texture.
	std::unique_ptr<TextureData> next;
	if (resource->texture)
	{
		next.reset(UploadImage(path, bytes, resource->nearest, resource->mipmaps, resource->linear));
		if (!next)
			throw std::runtime_error("Cannot update the resident texture");
		next->texture.resUuid = resource->GetUUID();
	}
	try
	{
		GameFiles::Replace(path, bytes);
	}
	catch (...)
	{
		if (next)
			Graphics::Destroy(next->texture.id);
		throw;
	}
	if (next)
	{
		unsigned int previous = resource->texture->texture.id;
		resource->texture->texture = std::move(next->texture);
		Graphics::Destroy(previous);
	}
	if (hdr)
	{
		resource->environment = true;
		resource->mipmaps = true;
		resource->linear = true;
		resource->nearest = false;
		resource->normalMap = false;
		resource->alphaCutoff = 0.f;
	}
	if (resource->environment || resource->normalMap)
		resource->compressed = false;
	resource->SetProjectFile(path);
	resource->SetVersion("2");
	Resource::NotifyChanged();
	resource->pixelRevision = Resource::Changes();
}

std::string TextureImporter::EncodeColorDDS(const uint8_t* pixels, int width, int height, bool environment, bool normalMap, float alphaCutoff)
{
	// A lossless RGBA8 DDS keeps existing package readers and avoids DXT5 errors in packed maps.
	if (!pixels || width < 1 || height < 1 || uint64_t(width) * height > (UINT32_MAX - 128) / 4)
		throw std::runtime_error("Invalid texture dimensions");
	if (!std::isfinite(alphaCutoff) || alphaCutoff < 0 || alphaCutoff > 1)
		throw std::runtime_error("Invalid texture alpha cutoff");
	uint32_t tag = 0;
	if (environment)
		tag = environmentTag;
	else if (normalMap || alphaCutoff > 0)
		tag = filteredTag;
	const std::array<unsigned int, 32> header = ColorHeader(width, height, tag);
	std::string bytes(reinterpret_cast<const char*>(header.data()), sizeof(header));
	bytes.append(reinterpret_cast<const char*>(pixels), size_t(width) * height * 4);
	if (environment)
		BakeEnvironment(pixels, width, height, header[7], bytes);
	else if (normalMap || alphaCutoff > 0)
		BakeSurfaceMips(width, height, normalMap, alphaCutoff, bytes);
	return bytes;
}
