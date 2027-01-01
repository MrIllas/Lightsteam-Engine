#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "FontPreview.h"
#include <imgui.h>
#include "GameConfig.h"
#include "EmberVault.h"
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#include <SDL_ttf/include/SDL3_ttf/SDL_ttf.h>
#include <windows.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#include <algorithm>
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

bool FontPreview::Supports(const std::string& path)
{
	const std::string ext = Ember::Extension(path);
	return ext == ".ttf" || ext == ".otf" || ext == ".woff" || ext == ".woff2";
}

FontInformation FontPreview::Describe(const std::filesystem::path& file)
{
	ComPtr<IDWriteFactory> factory;
	ComPtr<IDWriteFontFile> font;
	ComPtr<IDWriteFontFace> face;
	ComPtr<IDWriteFontFace3> names;
	BOOL supported = false;
	DWRITE_FONT_FILE_TYPE type{};
	DWRITE_FONT_FACE_TYPE format{};
	UINT32 count = 0;
	if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.GetAddressOf()))))
		return {};
	if (FAILED(factory->CreateFontFileReference(std::filesystem::absolute(file).c_str(), nullptr, &font)))
		return {};
	if (FAILED(font->Analyze(&supported, &type, &format, &count)) || !supported || !count)
		return {};
	if (FAILED(factory->CreateFontFace(format, 1, font.GetAddressOf(), 0, DWRITE_FONT_SIMULATIONS_NONE, &face)) || FAILED(face.As(&names)))
		return {};

	auto read = [&](DWRITE_INFORMATIONAL_STRING_ID id) -> std::string
	{
		ComPtr<IDWriteLocalizedStrings> values;
		BOOL found = false;
		if (FAILED(names->GetInformationalStrings(id, &values, &found)) || !found)
			return {};
		UINT32 index = 0, length = 0;
		if (FAILED(values->FindLocaleName(L"en-us", &index, &found)) || !found)
			index = 0;
		if (FAILED(values->GetStringLength(index, &length)) || !length || length > 65535)
			return {};
		std::wstring value(length + 1, 0);
		if (FAILED(values->GetString(index, value.data(), length + 1)))
			return {};
		int bytes = WideCharToMultiByte(CP_UTF8, 0, value.data(), length, nullptr, 0, nullptr, nullptr);
		std::string result(bytes, 0);
		WideCharToMultiByte(CP_UTF8, 0, value.data(), length, result.data(), bytes, nullptr, nullptr);
		return result;
	};
	FontInformation result;
	result.family = read(DWRITE_INFORMATIONAL_STRING_TYPOGRAPHIC_FAMILY_NAMES);
	if (result.family.empty())
		result.family = read(DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES);
	result.style = read(DWRITE_INFORMATIONAL_STRING_TYPOGRAPHIC_SUBFAMILY_NAMES);
	if (result.style.empty())
		result.style = read(DWRITE_INFORMATIONAL_STRING_WIN32_SUBFAMILY_NAMES);
	result.author = read(DWRITE_INFORMATIONAL_STRING_DESIGNER);
	if (result.author.empty())
		result.author = read(DWRITE_INFORMATIONAL_STRING_MANUFACTURER);
	result.copyright = read(DWRITE_INFORMATIONAL_STRING_COPYRIGHT_NOTICE);
	result.license = read(DWRITE_INFORMATIONAL_STRING_LICENSE_DESCRIPTION);
	result.url = read(DWRITE_INFORMATIONAL_STRING_LICENSE_INFO_URL);
	return result;
}

FontPreview::Image FontPreview::Render(const std::filesystem::path& file, const std::string& text, int size, int wrap, bool requireGlyphs)
{
	if (text.empty())
		return {};
	if (!initialized)
		initialized = TTF_Init();
	if (!initialized)
		return {};
	std::string bytes = GameFiles::Read(file);
	SDL_IOStream* stream = SDL_IOFromConstMem(bytes.data(), bytes.size());
	if (!stream)
		return {};
	std::unique_ptr<TTF_Font, decltype(&TTF_CloseFont)> font(TTF_OpenFontIO(stream, true, float(size)), TTF_CloseFont);
	if (!font)
		return {};
	if (requireGlyphs)
	{
		for (char ch : text)
		{
			if (!TTF_FontHasGlyph(font.get(), ch))
				return {};
		}
	}
	int w = 0, h = 0;
	if (!TTF_GetStringSizeWrapped(font.get(), text.data(), text.size(), wrap, &w, &h) || w <= 0 || h <= 0 || w > 4096 || h > 4096 ||
		w * h > 4194304)
		return {};
	using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
	Surface raw(TTF_RenderText_Blended_Wrapped(font.get(), text.data(), text.size(), {255, 255, 255, 255}, wrap), SDL_DestroySurface);
	if (!raw)
		return {};
	Surface surface(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
	if (!surface)
		return {};
	return {Graphics::CreateTexture(surface->w, surface->h, surface->pixels), surface->w, surface->h};
}

bool FontPreview::Tile(const std::filesystem::path& file, ImVec2 position, float size, bool list)
{
	const int now = ImGui::GetFrameCount();
	if (frame != now)
	{
		frame = now;
		budget = 3;
		TrimThumbnails(tiles, 8 * 1024 * 1024, frame - 1);
	}
	FontPreview::Entry& entry = tiles[{file, list}];
	if (budget && entry.frame != frame && entry.nextCheck <= ImGui::GetTime())
	{
		std::error_code error;
		std::filesystem::file_time_type stamp = std::filesystem::last_write_time(file, error);
		if (!entry.nextCheck || stamp != entry.modified)
		{
			--budget;
			if (entry.image.handle)
				Graphics::Destroy(entry.image.handle);
			entry.image = {};
			entry.modified = stamp;
			try
			{
				if (!error)
					entry.image = Render(file, list ? "Ls" : "Lightsteam", list ? 24 : 56, 0, true);
			}
			catch (const std::exception&)
			{
			}
		}
		entry.nextCheck = ImGui::GetTime() + 1;
	}
	entry.frame = frame;
	ThumbnailImage& image = entry.image;
	if (!image.handle)
		return false;
	float scale = size / std::max(image.width, image.height);
	ImVec2 extent(image.width * scale, image.height * scale);
	ImVec2 start = position + (ImVec2(size, size) - extent) * .5f;
	ImGui::GetWindowDrawList()->AddImage(
		Graphics::UiTexture(image.handle), start, start + extent, {0, 0}, {1, 1}, ImGui::GetColorU32(ImGuiCol_Text));
	return true;
}

void FontPreview::Controls()
{
	ImGui::PushID("FontPreview");
	ImGui::SetNextItemWidth(-1);
	bool typed = ImGui::InputTextWithHint("##sample", "Sample text", &sample);
	ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Reset").x - 30);
	bool resized = ImGui::SliderInt("##size", &pixels, 8, 128, "%d px", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	if (ImGui::Button("Reset"))
	{
		sample = "Lightsteam";
		pixels = 48;
		resized = true;
	}
	if (typed || resized)
		sampleChanged = true;
	ImGui::PopID();
}

const FontInformation* FontPreview::Specimen(const std::filesystem::path& file, float height)
{
	std::error_code error;
	std::filesystem::file_time_type stamp = std::filesystem::last_write_time(file, error);
	if (error)
		return nullptr;
	const bool changed = current != file || modified != stamp;
	if (changed)
	{
		current = file;
		modified = stamp;
		info = Describe(file);
	}
	ImGui::PushID("FontPreview");
	const int available = std::max(32, int(ImGui::GetContentRegionAvail().x) - 16);
	const bool reflow = changed || width != available;
	width = available;
	auto update = [&](Image& image, const std::string& text, int size, int wrap)
	{
		if (image.handle)
			Graphics::Destroy(image.handle);
		image = {};
		try
		{
			image = Render(file, text, size, wrap, false);
		}
		catch (const std::exception&)
		{
		}
	};
	if (sampleChanged || reflow)
		update(specimen, sample, pixels, sample == "Lightsteam" && pixels <= 48 ? 0 : width);
	sampleChanged = false;
	if (reflow)
		update(alphabet, "ABCDEFGHIJKLMNOPQRSTUVWXYZ\nabcdefghijklmnopqrstuvwxyz\n0123456789\n.,:;!?+-*/()[]{}<>#%&@'\"", 20, 0);
	auto extent = [&](const Image& image)
	{
		float scale = image.width > width ? float(width) / image.width : 1.f;
		return ImVec2(image.width * scale, image.height * scale);
	};
	auto draw = [&](const Image& image)
	{
		if (!image.handle)
			return;
		if (height > 0)
		{
			const float space = ImGui::GetContentRegionAvail().x - extent(image).x;
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, space * .5f));
		}
		ImGui::ImageWithBg(Graphics::UiTexture(image.handle), extent(image), {0, 0}, {1, 1}, {}, ImGui::GetStyleColorVec4(ImGuiCol_Text));
	};
	const float content = extent(specimen).y + extent(alphabet).y;
	const float box = height > 0 ? height : std::clamp(content + 16, 92.f, 310.f);
	const ImGuiWindowFlags_ flags = height > 0 ? ImGuiWindowFlags_NoScrollbar : ImGuiWindowFlags_None;
	if (ImGui::BeginChild("##specimen", {0, box}, ImGuiChildFlags_None, flags))
	{
		if (height > 0 && content > 0)
		{
			const float space = box - content - ImGui::GetStyle().ItemSpacing.y;
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.f, space * .5f));
		}
		draw(specimen);
		draw(alphabet);
	}
	ImGui::EndChild();
	if (!specimen.handle && !sample.empty())
		ImGui::TextDisabled("Sample unavailable");
	ImGui::PopID();
	return &info;
}

void FontPreview::Details(const std::filesystem::path& file)
{
	Controls();
	if (!Specimen(file))
		return;
	auto field = [](const char* name, const std::string& value)
	{
		if (!value.empty())
			ImGui::TextWrapped("%s: %s", name, value.c_str());
	};
	field("Family", info.family);
	field("Style", info.style);
	field("Author", info.author);
	if (info.copyright.starts_with("Copyright"))
		ImGui::TextWrapped("%s", info.copyright.c_str());
	else
		field("Copyright", info.copyright);
	field("License", info.license);
	field("URL", info.url);
}

void FontPreview::ClearDetails()
{
	if (specimen.handle)
		Graphics::Destroy(specimen.handle);
	if (alphabet.handle)
		Graphics::Destroy(alphabet.handle);
	specimen = alphabet = {};
	current.clear();
	info = {};
}

void FontPreview::Clear()
{
	for (std::pair<const std::pair<std::filesystem::path, bool>, FontPreview::Entry>& keyEntry : tiles)
	{
		FontPreview::Entry& entry = keyEntry.second;
		if (entry.image.handle)
			Graphics::Destroy(entry.image.handle);
	}
	tiles.clear();
	ClearDetails();
	frame = -1;
	if (initialized)
		TTF_Quit();
	initialized = false;
}
