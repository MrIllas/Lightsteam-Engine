#include "UIRenderer.h"
#include "UIStyle.h"
#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "ResourceMaterial.h"
#include "Material.h"
#include "ShaderManager.h"
#include "TextureLease.h"
#include "GameConfig.h"
#include "ComponentTransform.h"
#include "Camera.h"
#include "RenderPipeline.h"
#include "GameObject.h"
#include "SDL_ttf/include/SDL3_ttf/SDL_ttf.h"
#include <charconv>
#include <chrono>
#include <numbers>
#include <sstream>
#include <usp10.h>
#pragma comment(lib, "Usp10.lib")

namespace UI
{
	Renderer::Renderer() = default;
	Renderer::~Renderer() = default;
	void Renderer::Shutdown()
	{
		Graphics::Destroy(page.texture);
		page = {};
		for (std::pair<const std::string, UI::Pixels>& keyEntry : labels)
		{
			UI::Pixels& entry = keyEntry.second;
			Graphics::Destroy(entry.texture);
		}
		for (std::vector<unsigned int>& flight : streams)
		{
			for (unsigned int h : flight)
				Graphics::Destroy(h);
			flight.clear();
		}
		for (unsigned int h : temporary)
			Graphics::Destroy(h);
		for (std::pair<const std::string, UI::Pixels>& keyEntry : images)
		{
			UI::Pixels& entry = keyEntry.second;
			Graphics::Destroy(entry.texture);
		}
		temporary.clear();
		labels.clear();
		leases.clear();
		images.clear();
		atlases.clear();
		materials.clear();
		custom.reset();
		CloseFonts();
		if (initialized)
			TTF_Quit();
		initialized = false;
	}
	void Renderer::CloseFonts()
	{
		for (std::pair<const std::string, TTF_Font*>& keyEntry : fonts)
		{
			TTF_Font*& font = keyEntry.second;
			if (font)
				TTF_ClearFallbackFonts(font);
		}
		for (std::pair<const std::string, TTF_Font*>& keyEntry : fonts)
		{
			TTF_Font*& font = keyEntry.second;
			if (font)
				TTF_CloseFont(font);
		}
		fonts.clear();
		files.clear();
	}
	// A font can be imported again, or for the first time after a text asked for it.
	void Renderer::RefreshFonts()
	{
		if (std::ranges::all_of(files, [](const std::pair<const std::string, std::string>& file)
		{
			return AssetText(file.first) == file.second;
		}))
		{
			return;
		}
		CloseFonts();
		for (std::pair<const std::string, UI::Pixels>& keyEntry : labels)
		{
			UI::Pixels& label = keyEntry.second;
			Graphics::Destroy(label.texture);
		}
		labels.clear();
		pageFull = true;
	}
	void Renderer::Begin()
	{
		if (revision != Resource::Changes())
		{
			revision = Resource::Changes();
			for (std::pair<const std::string, UI::Pixels>& idEntry : images)
			{
				UI::Pixels& image = idEntry.second;
				Graphics::Destroy(image.texture);
			}
			images.clear();
			atlases.clear();
			materials.clear();
			RefreshFonts();
		}
		if (pageFull)
		{
			for (std::pair<const std::string, UI::Pixels>& keyEntry : labels)
			{
				UI::Pixels& entry = keyEntry.second;
				entry.atlasX = -1;
			}
			penX = penY = 1;
			rowHeight = 0;
			pageFull = false;
			page.bytes.clear();
		}
		previous = stats;
		stats = {};
		stats.cacheBytes = page.bytes.size();
		stream = 0;
		for (std::map<std::string, uint64_t>::iterator it = lastUse.begin(); it != lastUse.end();)
		{
			if (it->second + 120 < Graphics::FrameCount())
			{
				if (images.contains(it->first))
					Graphics::Destroy(images.at(it->first).texture);
				leases.erase(it->first);
				images.erase(it->first);
				materials.erase(it->first);
				it = lastUse.erase(it);
			}
			else
				++it;
		}
		for (unsigned int h : temporary)
			Graphics::Destroy(h);
		temporary.clear();
		for (std::map<std::string, UI::Pixels>::iterator it = labels.begin(); it != labels.end();)
		{
			UI::Pixels& p = it->second;
			if (p.last + 120 < Graphics::FrameCount() || stats.cacheBytes > 64 * 1024 * 1024)
			{
				Graphics::Destroy(p.texture);
				it = labels.erase(it);
			}
			else
			{
				stats.cacheBytes += p.bytes.size();
				++it;
			}
		}
	}
	TTF_Font* Renderer::Font(const std::string& id, int size)
	{
		if (!initialized)
			initialized = TTF_Init();
		if (!initialized)
			return nullptr;
		size = std::clamp(size, 4, 512);
		std::string key = id + ":" + std::to_string(size);
		if (fonts.contains(key))
			return fonts[key];
		TTF_Font*& f = fonts[key];
		if (id.empty())
			f = TTF_OpenFont((GameFiles::Binaries() / "Roboto-Medium.ttf").string().c_str(), float(size));
		else
		{
			if (!files.contains(id))
				files[id] = AssetText(id);
			std::string& bytes = files.at(id);
			if (!bytes.empty())
				f = TTF_OpenFontIO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true, float(size));
			if (!f)
			{
				fonts.erase(key);
				return Font("", size);
			}
		}
		return f;
	}
	static bool IsStyleTag(std::string_view tag)
	{
		return tag == "b" || tag == "i" || tag == "u" || tag.starts_with("run=") || tag.starts_with("color=") || tag.starts_with("size=") ||
			tag.starts_with("link=");
	}
	static std::string RemoveTags(const std::string& text)
	{
		std::string result;
		for (size_t i = 0; i < text.size(); ++i)
		{
			const size_t end = text[i] == '<' ? text.find('>', i) : text.npos;
			if (end != text.npos)
			{
				const std::string_view tag = std::string_view(text).substr(i + 1, end - i - 1);
				if (IsStyleTag(tag) || tag.starts_with("/") || tag.starts_with("sprite="))
				{
					i = end;
					continue;
				}
			}
			result += text[i];
		}
		return result;
	}
	float2 Renderer::Measure(const Json& p, float scale, float wrapWidth)
	{
		TTF_Font* font = Font(p.value("font", ""), int(scale * p.value("fontSize", 24.f)));
		if (!font)
		{
			return float2::zero;
		}
		const float letterSpacing = p.value("spacing", 0.f) * scale, wordSpacing = p.value("wordSpacing", 0.f) * scale;
		const float lineSpacing = p.value("lineSpacing", 0.f) * scale;
		const std::string content = p.value("content", "");
		TTF_SetFontStyle(font, TTF_STYLE_NORMAL);
		TTF_SetFontLineSkip(font, std::max(1, TTF_GetFontHeight(font) + int(lineSpacing)));
		std::istringstream lines(p.value("richText", false) ? RemoveTags(content) : content);
		std::string line;
		float2 size = float2::zero;
		while (std::getline(lines, line))
		{
			int w = 0, h = 0;
			TTF_GetStringSizeWrapped(font, line.c_str(), line.size(), int(wrapWidth), &w, &h);
			const float gaps = letterSpacing * SDL_utf8strlen(line.c_str()) + wordSpacing * std::count(line.begin(), line.end(), ' ');
			size.x = std::max(size.x, w + gaps);
			size.y += std::max(h, TTF_GetFontHeight(font)) + (size.y > 0 ? lineSpacing : 0);
		}
		return size;
	}
	Pixels* Renderer::Label(const Json& p, float scale, float width, float height)
	{
		std::string text = p.value("content", "");
		if (text.empty() || width < 1 || height < 1)
			return nullptr;
		int maxChars = p.value("maxCharacters", -1);
		if (maxChars >= 0)
		{
			size_t i = 0;
			while (i < text.size() && maxChars > 0)
			{
				++i;
				while (i < text.size() && (text[i] & 0xc0) == 0x80)
					++i;
				--maxChars;
			}
			text.resize(i);
		}
		if (text.empty())
			return nullptr;
		int size = std::clamp(int(p.value("fontSize", 24.f) * scale), 4, 512);
		std::string key = p.dump() + ":" + std::to_string(size) + ":" + std::to_string(int(width)) + ":" + std::to_string(int(height));
		UI::Pixels& result = labels[key];
		result.last = Graphics::FrameCount();
		if (!result.bytes.empty())
			return &result;
		std::string id = p.value("font", "");
		TTF_Font* f = Font(id, size);
		if (!f)
			return nullptr;
		int w = 0, h = 0;
		int wrap = p.value("wrap", true) ? int(width) : 0;
		while (f)
		{
			TTF_SetFontStyle(f, p.value("flags", 0u));
			TTF_SetFontDirection(f, p.value("rtl", false) ? TTF_DIRECTION_RTL : TTF_DIRECTION_LTR);
			TTF_SetFontScript(f, TTF_StringToTag(p.value("script", "Latn").c_str()));
			bool sdf = p.value("sdf", false);
			if (TTF_GetFontSDF(f) != sdf)
				TTF_SetFontSDF(f, sdf);
			result.sdf = TTF_GetFontSDF(f);
			result.label = true;
			TTF_ClearFallbackFonts(f);
			std::string fallback = p.value("fallback", "");
			if (!fallback.empty() && fallback != id)
			{
				if (TTF_Font* alternate = Font(fallback, size); alternate && alternate != f)
					TTF_AddFallbackFont(f, alternate);
			}
			TTF_SetFontLineSkip(f, std::max(1, TTF_GetFontHeight(f) + int(scale * p.value("lineSpacing", 0.f))));
			if (!TTF_GetStringSizeWrapped(f, text.c_str(), text.size(), wrap, &w, &h))
				return nullptr;
			if (!p.value("autoSize", false) || (w <= width && h <= height) || size <= std::max(4, int(p.value("minSize", 10.f) * scale)))
				break;
			f = Font(id, --size);
		}
		if (f && p.value("overflow", "") == "Ellipsis" && (w > width || h > height))
		{
			int dots = 0;
			TTF_GetStringSize(f, "...", 3, &dots, nullptr);
			size_t count = 0;
			int measured = 0;
			TTF_MeasureString(f, text.c_str(), text.size(), std::max(1, int(width) - dots), &measured, &count);
			text = text.substr(0, count) + "...";
			TTF_GetStringSizeWrapped(f, text.c_str(), text.size(), wrap, &w, &h);
		}
		if (!f || w < 1 || h < 1 || w > 16384 || h > 16384 || size_t(w) * h > 16000000)
			return nullptr;
		std::string align = p.value("align", "");
		TTF_SetFontWrapAlignment(f,
			align == "Center"	   ? TTF_HORIZONTAL_ALIGN_CENTER
				: align == "Right" ? TTF_HORIZONTAL_ALIGN_RIGHT
								   : TTF_HORIZONTAL_ALIGN_LEFT);
		SDL_Surface* raw = TTF_RenderText_Blended_Wrapped(f, text.c_str(), text.size(), {255, 255, 255, 255}, wrap);
		if (!raw)
			return nullptr;
		SDL_Surface* rgba = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
		SDL_DestroySurface(raw);
		if (!rgba)
			return nullptr;
		result.w = rgba->w;
		result.h = rgba->h;
		result.bytes.resize(size_t(result.w) * result.h * 4);
		for (int y = 0; y < result.h; ++y)
			memcpy(result.bytes.data() + size_t(y) * result.w * 4, (uint8_t*)rgba->pixels + y * rgba->pitch, result.w * 4);
		SDL_DestroySurface(rgba);
		return &result;
	}
	static uint32_t Color(const std::string& s, uint32_t fallback = 0xffffffff)
	{
		if ((s.size() != 7 && s.size() != 9) || s.front() != '#')
			return fallback;
		uint32_t n = 0;
		const char* end = s.data() + s.size();
		if (std::from_chars(s.data() + 1, end, n, 16).ptr != end)
			return fallback;
		return s.size() == 7 ? (n << 8) | 255 : n;
	}
	static std::optional<uint32_t> EndColor(ComponentUI* gradient)
	{
		if (!gradient)
		{
			return {};
		}
		return Color(gradient->properties.value("endColor", ""));
	}
	float4 Renderer::Project(float x, float y) const
	{
		if (world)
			return projection.Mul(float4(x - area.w * .5f, area.h * .5f - y, 0, 1));
		return {2 * x / width - 1, 1 - 2 * y / height, 0, 1};
	}
	Pixels* Renderer::LoadPixels(const std::string& id)
	{
		ResourceTexture* texture = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
		if (!texture || texture->GetType() != RESOURCE_TYPE::TEXTURE)
			return nullptr;
		lastUse[id] = Graphics::FrameCount();
		if (!images.contains(id))
		{
			UI::Pixels& entry = images[id];
			try
			{
				TextureImporter::DecodeUI(texture->GetProjectFile(), entry.w, entry.h, entry.bytes);
			}
			catch (const std::exception&)
			{
				return nullptr;
			}
		}
		return images.at(id).bytes.empty() ? nullptr : &images.at(id);
	}
	void Renderer::Triangle(Vertex a, Vertex b, Vertex c, Pixels* source)
	{
		if (cpu)
		{
			UI::Pixels& dst = surface;
			auto edge = [](Vertex p, Vertex q, float x, float y)
			{
				return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
			};
			float det = edge(a, b, c.x, c.y);
			if (fabsf(det) < 0.00001f)
				return;
			if (det < 0)
			{
				std::swap(b, c);
				det = -det;
			}
			// A shared edge belongs to one triangle, including on translucent quads.
			auto inclusive = [](const Vertex& from, const Vertex& to)
			{
				return from.y > to.y || (from.y == to.y && from.x < to.x);
			};
			bool first = inclusive(b, c), second = inclusive(c, a), third = inclusive(a, b);
			int bottom = std::min(dst.h, int(ceilf(std::max({a.y, b.y, c.y}))));
			int right = std::min(dst.w, int(ceilf(std::max({a.x, b.x, c.x}))));
			for (int y = std::max(0, int(std::min({a.y, b.y, c.y}))); y < bottom; ++y)
				for (int x = std::max(0, int(std::min({a.x, b.x, c.x}))); x < right; ++x)
				{
					float l = edge(b, c, x + .5f, y + .5f);
					float m = edge(c, a, x + .5f, y + .5f);
					float n = edge(a, b, x + .5f, y + .5f);
					if (l < 0 || m < 0 || n < 0 || (!first && l == 0) || (!second && m == 0) || (!third && n == 0))
						continue;
					l /= det;
					m /= det;
					n /= det;
					unsigned char* pixel = &dst.bytes[(size_t(y) * dst.w + x) * 4];
					const uint8_t* tex = nullptr;
					if (source)
					{
						int u = std::clamp(int((a.u * l + b.u * m + c.u * n) * source->w), 0, source->w - 1);
						int v = std::clamp(int((a.v * l + b.v * m + c.v * n) * source->h), 0, source->h - 1);
						tex = &source->bytes[(size_t(v) * source->w + u) * 4];
					}
					auto channel = [&](int i)
					{
						int shift = 24 - i * 8;
						return (((a.color >> shift) & 255) * l + ((b.color >> shift) & 255) * m + ((c.color >> shift) & 255) * n) *
							(tex ? tex[i] / 255.f : 1.f);
					};
					float alpha = channel(3) / 255.f;
					if (source && source->sdf && tex)
					{
						float coverage = std::clamp((float(tex[3]) - 120.f) / 16.f, 0.f, 1.f);
						alpha = coverage * ((a.color & 255) * l + (b.color & 255) * m + (c.color & 255) * n) / 255.f;
					}
					for (UI::Renderer::Mask& mask : masks)
					{
						UI::Rect& bounds = mask.rect;
						float u = (x + .5f - bounds.x) / std::max(1.f, bounds.w);
						float v = (y + .5f - bounds.y) / std::max(1.f, bounds.h);
						float coverage = 0;
						if (u >= 0 && u < 1 && v >= 0 && v < 1)
						{
							UI::Pixels& source = *mask.pixels;
							coverage = source.bytes[(int(v * source.h) * source.w + int(u * source.w)) * 4 + 3] / 255.f;
						}
						alpha *= mask.inverted ? 1 - coverage : coverage;
					}
					float remaining = pixel[3] / 255.f * (1 - alpha), out = alpha + remaining;
					if (out <= 0)
						continue;
					for (int k = 0; k < 3; ++k)
						pixel[k] = uint8_t(std::clamp((channel(k) * alpha + pixel[k] * remaining) / out, 0.f, 255.f));
					pixel[3] = uint8_t(std::min(255.f, out * 255 + .5f));
				}
			return;
		}
		if (batches.empty() || batches.back().atlas != usingPage || batches.back().material != custom ||
			batches.back().texture.texture != image.texture || batches.back().texture.linear != image.linear)
			batches.push_back({image, {}, custom, usingPage});
		for (const UI::Renderer::Vertex& v : {a, b, c})
		{
			float4 pos = Project(v.x, v.y);
			batches.back().vertices.push_back({{pos.x, pos.y, (pos.z + pos.w) * .5f},
				{pos.w, (source && source->sdf ? -1.f : 1.f) * (v.color & 255) / 255.f, float(v.color >> 8)}, {v.u, v.v}});
		}
	}
	bool Renderer::PackLabel(Pixels& label, Rect& uv)
	{
		if (label.w > pageSize / 2 || label.h > pageSize / 2)
			return false;
		if (label.atlasX < 0)
		{
			if (penX + label.w + 1 > pageSize)
			{
				penX = 1;
				penY += rowHeight + 2;
				rowHeight = 0;
			}
			if (penY + label.h + 1 > pageSize)
			{
				pageFull = true;
				return false;
			}
			if (page.bytes.empty())
				page.bytes.resize(pageSize * pageSize * 4);
			label.atlasX = penX;
			label.atlasY = penY;
			for (int y = 0; y < label.h; ++y)
				memcpy(page.bytes.data() + ((penY + y) * pageSize + penX) * 4, label.bytes.data() + y * label.w * 4, label.w * 4);
			penX += label.w + 2;
			rowHeight = std::max(rowHeight, label.h);
			pageDirty = true;
		}
		uv = {float(label.atlasX) / pageSize, float(label.atlasY) / pageSize, float(label.w) / pageSize, float(label.h) / pageSize};
		return true;
	}
	void Renderer::Quad(Rect r, uint32_t color, Pixels* pixels, Rect uv, std::optional<uint32_t> end, float radius)
	{
		if (r.w <= 0 || r.h <= 0)
			return;
		UI::Rect b = clip.Intersect(r);
		if (b.w <= 0 || b.h <= 0)
			return;
		usingPage = pixels && !cpu && pixels->label && PackLabel(*pixels, uv);
		if (pixels && !cpu && !usingPage)
		{
			if (!pixels->texture)
				pixels->texture = Graphics::CreateTexture(pixels->w, pixels->h, pixels->bytes.data());
			image = {pixels->texture, false};
		}
		const uint32_t endColor = end.value_or(color);
		auto point = [&](float x, float y)
		{
			float u = (x - r.x) / r.w, v = (y - r.y) / r.h;
			uint32_t col = 0;
			for (int i = 0; i < 32; i += 8)
			{
				float f = std::lerp(float((color >> i) & 255), float((endColor >> i) & 255), std::clamp(horizontal ? u : v, 0.f, 1.f));
				col |= uint32_t(f * (i ? 1.f : opacity)) << i;
			}
			float dx = x - cx, dy = y - cy;
			return Vertex{
				cx + dx * cosf(angle) - dy * sinf(angle), cy + dy * cosf(angle) + dx * sinf(angle), uv.x + u * uv.w, uv.y + v * uv.h, col};
		};
		radius = std::min(radius, std::min(b.w, b.h) * .5f);
		if (radial < 1)
		{
			UI::Renderer::Vertex center = point(b.x + b.w * .5f, b.y + b.h * .5f);
			auto edge = [&](float f)
			{
				float angle = f * 2 * std::numbers::pi_v<float>;
				float x = sinf(angle), y = -cosf(angle), factor = .5f / std::max(fabsf(x), fabsf(y));
				return point(b.x + b.w * (.5f + x * factor), b.y + b.h * (.5f + y * factor));
			};
			UI::Renderer::Vertex previous = edge(0);
			for (int i = 1; i <= 8 && (i - 1) / 8.f < radial; ++i)
			{
				UI::Renderer::Vertex next = edge(std::min(radial, i / 8.f));
				Triangle(center, previous, next, pixels);
				previous = next;
			}
		}
		else if (radius > 0)
		{
			UI::Renderer::Vertex center = point(b.x + b.w / 2, b.y + b.h / 2);
			Vertex last{}, first{};
			for (int i = 0; i < 28; ++i)
			{
				int k = i / 7;
				float a = (k + (i % 7) / 6.f) * std::numbers::pi_v<float> * .5f;
				UI::Renderer::Vertex p = point(b.x + (k == 0 || k == 3 ? b.w - radius : radius) + radius * cosf(a),
					b.y + (k < 2 ? b.h - radius : radius) + radius * sinf(a));
				if (i)
					Triangle(center, last, p, pixels);
				else
					first = p;
				last = p;
			}
			Triangle(center, last, first, pixels);
		}
		else
		{
			UI::Renderer::Vertex a = point(b.x, b.y), d = point(b.x, b.y + b.h), c = point(b.x + b.w, b.y + b.h), e = point(b.x + b.w, b.y);
			Triangle(a, e, c, pixels);
			Triangle(a, c, d, pixels);
		}
		image = {};
	}
	bool Renderer::BeginLayer()
	{
		surface.w = world ? int(area.w) : width;
		surface.h = world ? int(area.h) : height;
		if (surface.w < 1 || surface.h < 1 || size_t(surface.w) * surface.h > 33554432)
		{
			return false;
		}
		surface.bytes.assign(size_t(surface.w) * surface.h * 4, 0);
		return true;
	}
	void Renderer::FlushCPU()
	{
		if (!cpu || surface.bytes.empty())
			return;
		unsigned int texture = Graphics::CreateTexture(surface.w, surface.h, surface.bytes.data());
		temporary.push_back(texture);
		cpu = false;
		image = {texture, false};
		angle = 0;
		opacity = 1;
		clip = {0, 0, float(surface.w), float(surface.h)};
		Quad(clip, 0xffffffff);
		cpu = true;
		std::fill(surface.bytes.begin(), surface.bytes.end(), 0);
		++stats.cpuLayers;
	}
	void Renderer::Submit()
	{
		if (batches.empty())
			return;
		Shader* shader = ShaderManager::Find(Shader::ui);
		if (!shader)
		{
			batches.clear();
			return;
		}
		Graphics::DrawOptions opts;
		opts.state = {Graphics::BlendMode::Alpha, Graphics::CullMode::Off, false};
		opts.depthTest = depth;
		opts.writeAlpha = true;
		if (pageDirty)
		{
			Graphics::Destroy(page.texture);
			page.texture = Graphics::CreateTexture(pageSize, pageSize, page.bytes.data());
			pageDirty = false;
		}
		std::vector<unsigned int>& slots = streams[Graphics::FrameSlot()];
		for (UI::Renderer::Batch& batch : batches)
		{
			if (stream >= slots.size())
				slots.push_back(0);
			unsigned int& mesh = slots[stream++];
			Graphics::StreamMesh(mesh, batch.vertices);
			if (batch.atlas)
				batch.texture = {page.texture, false};
			if (batch.material && batch.material->GetShader())
			{
				const MaterialDraw& prepared = batch.material->Prepare();
				Graphics::Draw(mesh, prepared.program, opts, prepared.binding);
				++stats.batches;
				continue;
			}
			Graphics::MaterialBinding binding =
				Graphics::BindMaterial(shader->Handle(), std::vector<uint8_t>(shader->Program().blockSize), {batch.texture});
			Graphics::Draw(mesh, shader->Handle(), opts, binding);
			++stats.batches;
		}
		batches.clear();
	}
	void Renderer::Paint(const Element& e)
	{
		GameObject* node = e.node;
		UI::Rect b = e.box;
		ComponentUI* shape = Part(node, UI_SHAPE);
		ComponentUI* picture = Part(node, UI_IMAGE);
		ComponentUI* text = Part(node, UI_TEXT);
		bool popup = e.style.contains("option");
		if ((!shape && !picture && !text && !popup) || b.w <= 0 || b.h <= 0)
			return;
		auto setup = [&]()
		{
			clip = e.clip;
			opacity = std::clamp(e.opacity, 0.f, 1.f);
			angle = -e.angle * DEGTORAD;
			cx = b.x + b.w * .5f;
			cy = b.y + b.h * .5f;
			image = {};
		};
		setup();
		if (popup)
			Quad(b, Color(e.style.at("background").get<std::string>()));
		else if (shape || picture)
		{
			nlohmann::ordered_json& p = shape ? shape->properties : picture->properties;
			std::string s = e.style.value("background", p.value("color", ""));
			uint32_t color = Color(s, picture && !picture->properties.value("texture", "").empty() ? 0xffffffff : 0x314962ff);
			float radius = e.style.value("radius", p.value("radius", 0.f)) * e.scale;
			if (p.value("shape", "") == "Circle")
				radius = std::min(b.w, b.h) * .5f;
			if (ComponentUI* sh = Part(node, UI_SHADOW))
			{
				nlohmann::ordered_json& shadow = sh->properties;
				Quad({b.x + e.style.value("shadowX", shadow.value("offsetX", 2.f)) * e.scale,
						 b.y + e.style.value("shadowY", shadow.value("offsetY", 2.f)) * e.scale, b.w, b.h},
					Color(e.style.value("shadowColor", shadow.value("color", ""))), nullptr, {0, 0, 1, 1}, {}, radius);
			}
			ComponentUI* edge = Part(node, UI_OUTLINE);
			float border = (edge ? edge->properties.value("size", 1.f) : e.style.value("border", p.value("border", 0.f))) * e.scale;
			if (border > 0)
			{
				Quad({b.x - border, b.y - border, b.w + border * 2, b.h + border * 2},
					Color(edge ? edge->properties.value("color", "") : e.style.value("borderColor", p.value("borderColor", ""))), nullptr,
					{0, 0, 1, 1}, {}, radius + border);
			}
			ComponentUI* grad = Part(node, UI_GRADIENT);
			const std::optional<unsigned int> end = EndColor(grad);
			horizontal = grad && grad->properties.value("direction", "") == "Horizontal";
			std::string id = p.value("texture", "");
			std::string atlas = p.value("atlas", "");
			std::string material = p.value("material", "");
			bool old = cpu;
			Rect uv{p.value("u", 0.f), p.value("v", 0.f), p.value("uw", 1.f), p.value("vh", 1.f)};
			float slice = p.value("slice", 8.f);
			if (atlas.empty() && !p.value("sprite", "").empty())
			{
				ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
				std::string key = p.at("sprite").get<std::string>();
				if (resource && resource->sprites.contains(key))
				{
					nlohmann::ordered_json& sprite = resource->sprites.at(key);
					uv = {sprite.value("u", 0.f), sprite.value("v", 0.f), sprite.value("width", 1.f), sprite.value("height", 1.f)};
					slice = sprite.value("slice", slice);
				}
			}
			if (!atlas.empty())
			{
				try
				{
					if (!atlases.contains(atlas))
						atlases[atlas] = Json::parse(AssetText(atlas));
					nlohmann::ordered_json& data = atlases.at(atlas);
					nlohmann::ordered_json& sprite = data.at("sprites").at(p.value("sprite", ""));
					uv = {sprite.at("u"), sprite.at("v"), sprite.at("width"), sprite.at("height")};
					id = data.at("texture").get<std::string>();
					slice = sprite.value("slice", slice);
				}
				catch (const std::exception&)
				{
					atlases.try_emplace(atlas, nullptr);
				}
			}
			if (p.value("imageType", "") == "Filled")
			{
				float fill = std::clamp(e.style.value("fill", p.value("fill", 1.f)), 0.f, 1.f);
				if (p.value("direction", "") == "Radial")
					radial = fill;
				else if (p.value("direction", "") == "Vertical")
				{
					b.y += b.h * (1 - fill);
					b.h *= fill;
					uv.y += uv.h * (1 - fill);
					uv.h *= fill;
				}
				else
				{
					b.w *= fill;
					uv.w *= fill;
				}
			}
			Pixels* pixels = cpu && !id.empty() ? LoadPixels(id) : nullptr;
			Graphics::TextureBinding binding{};
			float tw = 0, th = 0;
			if (pixels)
			{
				tw = float(pixels->w);
				th = float(pixels->h);
			}
			if ((!pixels && !id.empty()) || !material.empty())
			{
				if (cpu)
				{
					++stats.gpuComposites;
					float fraction = radial;
					radial = 1;
					FlushCPU();
					radial = fraction;
					cpu = false;
					setup();
					pixels = nullptr;
				}
				if (!id.empty())
				{
					lastUse[id] = Graphics::FrameCount();
					std::unique_ptr<TextureLease>& lease = leases[id];
					if (!lease)
						lease = std::make_unique<TextureLease>(id);
					binding = lease->Binding();
					ResourceTexture* resource = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
					if (resource && resource->GetType() == RESOURCE_TYPE::TEXTURE && resource->texture)
					{
						tw = float(resource->texture->texture.w);
						th = float(resource->texture->texture.h);
					}
					uv.y = 1 - uv.y;
					uv.h = -uv.h;
				}
				if (!material.empty())
				{
					ResourceMaterial* resource = ResourceProperties::Instance()->Find<ResourceMaterial>(material.c_str());
					if (resource && resource->GetType() == RESOURCE_TYPE::MATERIAL)
					{
						lastUse[material] = Graphics::FrameCount();
						if (!materials[material])
							materials[material] = resource->Get();
						custom = materials[material];
					}
				}
			}
			tw *= fabsf(uv.w);
			th *= fabsf(uv.h);
			if (p.value("aspect", false) && tw > 0 && th > 0)
			{
				float factor = std::min(b.w / tw, b.h / th);
				b.x += (b.w - tw * factor) * .5f;
				b.y += (b.h - th * factor) * .5f;
				b.w = tw * factor;
				b.h = th * factor;
			}
			if (p.value("imageType", "") == "Sliced")
			{
				float border = std::max(0.f, slice);
				float d = std::min(border * e.scale, std::min(b.w, b.h) * .5f);
				float xs[] = {0, d, b.w - d, b.w}, ys[] = {0, d, b.h - d, b.h};
				float u = std::min(.5f, border / std::max(1.f, tw)), v = std::min(.5f, border / std::max(1.f, th));
				float us[] = {0, u, 1 - u, 1}, vs[] = {0, v, 1 - v, 1};
				for (int j = 0; j < 3; ++j)
					for (int i = 0; i < 3; ++i)
					{
						image = binding;
						Quad({b.x + xs[i], b.y + ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j]}, color, pixels,
							{uv.x + us[i] * uv.w, uv.y + vs[j] * uv.h, (us[i + 1] - us[i]) * uv.w, (vs[j + 1] - vs[j]) * uv.h}, end);
					}
			}
			else if (p.value("imageType", "") == "Tiled" && tw > 0 && th > 0)
			{
				clip = clip.Intersect(b);
				tw = std::max(1.f, tw * e.scale);
				th = std::max(1.f, th * e.scale);
				int tiles = 0;
				for (float y = 0; y < b.h && tiles < 16384; y += th)
					for (float x = 0; x < b.w && tiles < 16384; x += tw)
					{
						image = binding;
						Quad({b.x + x, b.y + y, tw, th}, color, pixels, uv, end);
						++tiles;
					}
			}
			else
			{
				image = binding;
				Quad(b, color, pixels, uv, end, radius);
			}
			custom.reset();
			image = {};
			horizontal = false;
			radial = 1;
			cpu = old;
		}
		if (text || popup)
		{
			setup();
			nlohmann::ordered_json p = popup ? Defaults(UI_TEXT) : text->properties;
			if (e.style.value("literal", false))
				p["richText"] = false;
			if (e.style.contains("fontSize"))
				p["fontSize"] = e.style["fontSize"];
			if (e.style.contains("content"))
				p["content"] = e.style["content"];
			if (e.style.contains("color"))
				p["color"] = e.style["color"];
			DrawTextRuns(e, std::move(p));
		}
	}
	float4x4 WorldMatrix(const Canvas& canvas, Camera& camera)
	{
		ComponentTransform* t = canvas.root->GetComponent<ComponentTransform>(TRANSFORM);
		const nlohmann::ordered_json& p = canvas.settings;
		float4x4 basis = t->GetWorldMatrix().Transposed();
		if (camera.rasterMapping)
			basis = RenderPipeline::For(camera.Pipeline()).VisualWorld(camera, *camera.rasterMapping, canvas.root, basis);
		float unit = 1 / std::max(.01f, p.value("pixelsPerUnit", 100.f));
		if (ComponentUI* scale = Part(canvas.root, UI_DISTANCESCALER))
			unit *= camera.frustum.pos.Distance(basis.TranslatePart()) / std::max(.01f, scale->properties.value("distance", 10.f));
		if (ComponentUI* billboard = Part(canvas.root, UI_BILLBOARD))
		{
			float3 pos = basis.TranslatePart();
			if (billboard->properties.value("verticalOnly", false))
			{
				float3 toCamera = camera.frustum.pos - pos;
				basis = float4x4::Translate(pos) * float4x4::RotateY(atan2f(toCamera.x, toCamera.z));
				if (camera.frustum.positiveZ)
					basis = basis * float4x4::Scale(-1, 1, 1);
			}
			else
				basis = float4x4::FromTRS(pos, camera.frustum.ViewMatrix().Inverted().RotatePart(), float3::one);
		}
		else if (camera.frustum.positiveZ)
		{
			// Drawing and pointer tests both use the canvas's local +Z as its visible side.
			basis = basis * float4x4::Scale(1, 1, -1);
		}
		return basis * float4x4::Scale(unit, unit, unit);
	}
	void Renderer::Draw(Canvas& canvas, int w, int h, Camera& camera)
	{
		std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		width = w;
		height = h;
		area = canvas.area;
		nlohmann::ordered_json& p = canvas.settings;
		world = p.value("mode", "") == "World";
		depth = world && p.value("depthTest", true);
		if (world)
		{
			ComponentTransform* t = canvas.root->GetComponent<ComponentTransform>(TRANSFORM);
			if (!t)
				return;
			float4x4 basis = WorldMatrix(canvas, camera);
			if (!p.value("doubleSided", false) && basis.TransformDir(float3::unitZ).Dot(camera.frustum.pos - basis.TranslatePart()) <= 0)
				return;
			projection = camera.frustum.ViewProjMatrix() * basis;
			// Triangle() maps [-w,w] to the Vulkan depth interval for all UI vertices.
			// MathGeoLib's orthographic projection already uses [0,w].
			if (camera.frustum.type == OrthographicFrustum)
				projection.SetRow(2, projection.Row(2) * 2 - projection.Row(3));
		}
		cpu = canvas.cpu;
		if (cpu && !BeginLayer())
		{
			return;
		}
		std::map<GameObject*, Mask> active;
		for (UI::Element& item : canvas.items)
		{
			masks.clear();
			for (GameObject* parent = item.node->parent; parent && !active.empty(); parent = parent->parent)
				if (active.contains(parent))
					masks.push_back(active.at(parent));
			if (ComponentUI* mask = Part(item.node, UI_MASK))
			{
				if (UI::Pixels* source = LoadPixels(mask->properties.value("texture", "")))
					active[item.node] = {source, item.box, mask->properties.value("invert", false)};
			}
			if (!canvas.cpu && cpu != !masks.empty())
			{
				// Masks need the CPU. Consecutive masked elements share one layer.
				FlushCPU();
				cpu = !cpu;
				if (cpu && !BeginLayer())
				{
					cpu = false;
					continue;
				}
			}
			Paint(item);
		}
		masks.clear();
		FlushCPU();
		Submit();
		stats.drawMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
} // namespace UI

namespace UI
{
	// Resolve visual order per paragraph, then let HarfBuzz shape each logical run.
	static std::string VisualRuns(const std::string& text)
	{
		if (text.empty() || text.size() > 65536 || text.contains('<') || text.contains('\n'))
			return {};
		std::string::const_iterator multibyte = std::find_if(text.begin(), text.end(), [](unsigned char c)
		{
			return c >= 0xd6;
		});
		if (multibyte == text.end())
			return {};
		std::wstring wide(text.size(), L'\0');
		int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), wide.data(), int(wide.size()));
		if (!length)
			return {};
		SCRIPT_STATE state{};
		bool rtl = false, strong = false;
		for (int i = 0; i < length; ++i)
		{
			bool right = wide[i] >= 0x590 && wide[i] <= 0x8ff;
			if (right)
				rtl = true;
			if (!strong && (right || iswalpha(wide[i])))
			{
				state.uBidiLevel = right ? 1 : 0;
				strong = true;
			}
		}
		if (!rtl)
			return {};
		std::vector<SCRIPT_ITEM> items(length + 2);
		int count = 0;
		SCRIPT_CONTROL control{};
		if (FAILED(ScriptItemize(wide.data(), length, int(items.size()), &control, &state, items.data(), &count)))
			return {};
		std::vector<BYTE> levels(count);
		std::vector<int> order(count);
		for (int i = 0; i < count; ++i)
			levels[i] = items[i].a.s.uBidiLevel;
		if (FAILED(ScriptLayout(count, levels.data(), order.data(), nullptr)))
			return {};
		std::string result;
		for (int i : order)
		{
			int start = items[i].iCharPos;
			int n = items[i + 1].iCharPos - start;
			if (!n)
				continue;
			std::string bytes(size_t(n) * 4, '\0');
			int size = WideCharToMultiByte(CP_UTF8, 0, wide.data() + start, n, bytes.data(), int(bytes.size()), nullptr, nullptr);
			if (!size)
				return {};
			bytes.resize(size);
			const char* tag = levels[i] % 2 ? (wide[start] >= 0x590 && wide[start] < 0x600 ? "Hebr" : "Arab") : "Latn";
			result += "<run=" + std::string(tag) + ">" + bytes + "</run>";
		}
		return result;
	}
	void Renderer::DrawTextRuns(const Element& e, Json p)
	{
		ComponentUI* text = Part(e.node, UI_TEXT);
		if (text)
			text->links.clear();
		UI::Rect box = e.box;
		std::string content = p.value("content", "");
		if (content.empty() || box.w <= 0 || box.h <= 0)
			return;
		bool rich = p.value("richText", false) && content.contains('<');
		if (!rich)
		{
			std::string visual = VisualRuns(content);
			if (!visual.empty())
			{
				rich = true;
				content = std::move(visual);
			}
		}
		float letter = p.value("spacing", 0.f) * e.scale;
		float space = p.value("wordSpacing", 0.f) * e.scale;
		std::string align = p.value("align", "");
		std::string vertical = p.value("vertical", "");
		ComponentUI* shadow = Part(e.node, UI_SHADOW);
		ComponentUI* outline = Part(e.node, UI_OUTLINE);
		ComponentUI* gradient = Part(e.node, UI_GRADIENT);
		if (p.value("overflow", "") != "Visible")
			clip = clip.Intersect(box);
		struct Run
		{
			Pixels* pixels;
			Rect rect;
			uint32_t color;
			std::string link;
		};
		std::vector<Run> runs;
		float lineWidth = 0, lineHeight = 0, totalHeight = 0;
		size_t lineStart = 0;
		auto finishLine = [&]()
		{
			float offset = (box.w - lineWidth) * (align == "Right" ? 1.f : align == "Center" ? .5f : 0.f);
			for (size_t i = lineStart; i < runs.size(); ++i)
			{
				UI::Rect& b = runs[i].rect;
				b.x += offset;
				b.y += totalHeight + (lineHeight - b.h) * .5f;
			}
			lineStart = runs.size();
			totalHeight += lineHeight;
			lineWidth = lineHeight = 0;
		};
		if (!rich && letter == 0 && space == 0)
		{
			UI::Pixels* pixels = Label(p, e.scale, box.w, box.h);
			if (!pixels)
				return;
			lineWidth = float(pixels->w);
			lineHeight = float(pixels->h);
			runs.push_back({pixels, {box.x, box.y, lineWidth, lineHeight}, Color(p.value("color", "")), {}});
		}
		else
		{
			bool wrap = p.value("wrap", true);
			int limit = p.value("maxCharacters", -1);
			p["maxCharacters"] = -1;
			p["richText"] = false;
			p["wrap"] = false;
			std::string link;
			std::vector<Json> stack;
			for (size_t i = 0; i < content.size() && limit != 0 && runs.size() < 8192;)
			{
				Pixels* sprite = nullptr;
				if (rich && content[i] == '<')
				{
					size_t end = content.find('>', i);
					if (end != content.npos)
					{
						std::string tag = content.substr(i + 1, end - i - 1);
						if (tag.starts_with("/") && !stack.empty())
						{
							p = std::move(stack.back());
							stack.pop_back();
							link = p.value("link", "");
							i = end + 1;
							continue;
						}
						if (tag.starts_with("sprite="))
						{
							sprite = LoadPixels(tag.substr(7));
							i = end + 1;
							if (!sprite)
								continue;
						}
						else if (IsStyleTag(tag))
						{
							if (stack.size() >= 64)
								break;
							stack.push_back(p);
							unsigned int flags = p.value("flags", 0u);
							if (tag.starts_with("run="))
							{
								p["script"] = tag.substr(4);
								p["rtl"] = tag != "run=Latn";
							}
							if (tag == "b")
								flags |= TTF_STYLE_BOLD;
							if (tag == "i")
								flags |= TTF_STYLE_ITALIC;
							if (tag == "u")
								flags |= TTF_STYLE_UNDERLINE;
							if (tag.starts_with("link="))
							{
								link = tag.substr(5);
								p["link"] = link;
								flags |= TTF_STYLE_UNDERLINE;
							}
							if (tag.starts_with("color="))
								p["color"] = tag.substr(6);
							if (tag.starts_with("size="))
							{
								int fontSize = 0;
								std::from_chars(tag.data() + 5, tag.data() + tag.size(), fontSize);
								p["fontSize"] = std::clamp(fontSize, 4, 512);
							}
							p["flags"] = flags;
							i = end + 1;
							continue;
						}
					}
				}
				float fontSize = p.value("fontSize", 24.f) * e.scale;
				bool blank = !sprite && content[i] == ' ';
				Pixels* pixels = sprite;
				if (!sprite)
				{
					if (content[i] == '\n')
					{
						lineHeight = std::max(lineHeight, fontSize);
						finishLine();
						totalHeight += p.value("lineSpacing", 0.f) * e.scale;
						++i;
						continue;
					}
					size_t start = i;
					do
					{
						++i;
						while (i < content.size() && (content[i] & 0xc0) == 0x80)
							++i;
						if (limit > 0)
							--limit;
					} while (i < content.size() && limit && letter == 0 && (!blank || p.contains("script")) && content[i] != '<' &&
						(content[i] != ' ' || p.contains("script")) && content[i] != '\n');
					p["content"] = content.substr(start, i - start);
					pixels = Label(p, e.scale, box.w, box.h);
				}
				else if (limit > 0)
					--limit;
				if (!pixels)
					continue;
				float h = sprite ? fontSize : float(pixels->h), w = sprite ? fontSize : float(pixels->w);
				if (wrap && lineWidth > 0 && lineWidth + w > box.w)
				{
					finishLine();
					totalHeight += p.value("lineSpacing", 0.f) * e.scale;
				}
				runs.push_back({pixels, {box.x + lineWidth, box.y, w, h}, sprite ? 0xffffffff : Color(p.value("color", "")), link});
				lineWidth += w + letter + (blank ? space : 0);
				lineHeight = std::max(lineHeight, h);
			}
		}
		finishLine();
		float dy = (box.h - totalHeight) * (vertical == "Bottom" ? 1.f : vertical == "Center" ? .5f : 0.f);
		for (Run& run : runs)
		{
			UI::Rect b = run.rect;
			b.y += dy;
			if (shadow)
			{
				nlohmann::ordered_json& s = shadow->properties;
				Quad({b.x + e.style.value("shadowX", s.value("offsetX", 2.f)) * e.scale,
						 b.y + e.style.value("shadowY", s.value("offsetY", 2.f)) * e.scale, b.w, b.h},
					Color(e.style.value("shadowColor", s.value("color", ""))), run.pixels);
			}
			if (outline)
			{
				float d = outline->properties.value("size", 1.f) * e.scale;
				for (int i = 0; i < 8; ++i)
				{
					float a = float(i) * std::numbers::pi_v<float> * .25f;
					Quad({b.x + d * cosf(a), b.y + d * sinf(a), b.w, b.h}, Color(outline->properties.value("color", "")), run.pixels);
				}
			}
			horizontal = gradient && gradient->properties.value("direction", "") == "Horizontal";
			Quad(b, run.color, run.pixels, {0, 0, 1, 1}, EndColor(gradient));
			horizontal = false;
			if (text && !run.link.empty())
				text->links.push_back({{b.x, b.y, b.w, b.h}, run.link});
		}
	}
} // namespace UI
