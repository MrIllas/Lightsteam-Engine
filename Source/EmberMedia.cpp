#define NOMINMAX
#include "EmberMedia.h"
#include "GameConfig.h"
#include "Tools/DevILUtilities.h"
#include <windows.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <wincodec.h>
#include <mfplay.h>
#include <mfapi.h>
#include <DevIL/include/il.h>
#include <algorithm>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfplay.lib")

namespace Ember
{
	using Microsoft::WRL::ComPtr;
	static void Check(HRESULT hr)
	{
		if (FAILED(hr))
			throw std::runtime_error("Cannot decode or play this media format.");
	}
	static ComPtr<IWICImagingFactory> Factory()
	{
		struct Apartment
		{
			HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			~Apartment()
			{
				if (SUCCEEDED(hr))
					CoUninitialize();
			}
		};
		thread_local Apartment apartment;
		ComPtr<IWICImagingFactory> wic;
		Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
		return wic;
	}

	static Picture Pixels(IWICBitmapSource* source, int limit)
	{
		Microsoft::WRL::ComPtr<IWICImagingFactory> wic = Factory();
		UINT w = 0, h = 0;
		Check(source->GetSize(&w, &h));
		if (!w || !h || uint64_t(w) * h > 100000000)
			throw std::runtime_error("Unsupported image dimensions.");
		ComPtr<IWICBitmapScaler> scale;
		if (std::max(w, h) > unsigned(limit))
		{
			double ratio = double(limit) / std::max(w, h);
			w = std::max(1u, UINT(w * ratio));
			h = std::max(1u, UINT(h * ratio));
			Check(wic->CreateBitmapScaler(&scale));
			Check(scale->Initialize(source, w, h, WICBitmapInterpolationModeFant));
			source = scale.Get();
		}
		ComPtr<IWICFormatConverter> convert;
		Check(wic->CreateFormatConverter(&convert));
		Check(convert->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
		Picture result{int(w), int(h)};
		result.rgba.resize(w * h * 4);
		Check(convert->CopyPixels(nullptr, w * 4, UINT(result.rgba.size()), result.rgba.data()));
		return result;
	}
	Picture FileIcon(const std::string& filename)
	{
		SHFILEINFOW info{};
		const std::filesystem::path type = Native("file" + Extension(filename));
		if (!SHGetFileInfoW(type.c_str(), FILE_ATTRIBUTE_NORMAL, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES))
			return {};
		std::unique_ptr<std::remove_pointer_t<HICON>, decltype(&DestroyIcon)> icon(info.hIcon, DestroyIcon);
		ComPtr<IWICBitmap> bitmap;
		Check(Factory()->CreateBitmapFromHICON(icon.get(), &bitmap));
		return Pixels(bitmap.Get(), 48);
	}
	Picture Decode(const std::string& data, int limit)
	{
		Microsoft::WRL::ComPtr<IWICImagingFactory> wic = Factory();
		ComPtr<IWICStream> stream;
		Check(wic->CreateStream(&stream));
		Check(stream->InitializeFromMemory((BYTE*)data.data(), DWORD(data.size())));
		ComPtr<IWICBitmapDecoder> decoder;
		Check(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder));
		ComPtr<IWICBitmapFrameDecode> frame;
		Check(decoder->GetFrame(0, &frame));
		return Pixels(frame.Get(), limit);
	}
	Picture LoadPicture(const fs::path& path, int limit)
	{
		return DecodeTexture(GameFiles::Read(path), Utf8(path), limit);
	}
	Picture DecodeTexture(const std::string& data, const std::string& path, int limit)
	{
		std::string ext = Extension(path);
		ILenum type = IL_TYPE_UNKNOWN;
		if (data.starts_with("8BPS"))
			type = IL_PSD;
		else if (data.starts_with("DDS "))
			type = IL_DDS;
		else if (ext == ".tga" || data.ends_with(std::string_view("TRUEVISION-XFILE.\0", 18)))
			type = IL_TGA;
		else
			return Decode(data, limit);
		if (data.empty() || data.size() > UINT32_MAX)
			throw std::runtime_error("Invalid texture size.");
		struct Scope
		{
			std::lock_guard<std::mutex> lock{DevILUtilities::imageMutex};
			ILuint id;
			Scope()
			{
				ilPushAttrib(IL_ORIGIN_BIT);
				ilEnable(IL_ORIGIN_SET);
				ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
				ilGenImages(1, &id);
				ilBindImage(id);
			}
			~Scope()
			{
				ilDeleteImages(1, &id);
				ilPopAttrib();
			}
		} scope;
		if (!ilLoadL(type, data.data(), ILuint(data.size())) || !ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
		{
			throw std::runtime_error("Invalid texture.");
		}
		ILint w = ilGetInteger(IL_IMAGE_WIDTH), h = ilGetInteger(IL_IMAGE_HEIGHT);
		if (w <= 0 || h <= 0 || int64_t(w) * h > 100000000)
			throw std::runtime_error("Invalid texture dimensions.");
		ComPtr<IWICBitmap> bitmap;
		Check(Factory()->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppRGBA, w * 4, w * h * 4, ilGetData(), &bitmap));
		return Pixels(bitmap.Get(), limit);
	}
	std::string Picture::Png() const
	{
		if (rgba.empty())
			throw std::runtime_error("Missing pixels.");
		ComPtr<IStream> stream;
		Check(CreateStreamOnHGlobal(nullptr, TRUE, &stream));
		ComPtr<IWICBitmapEncoder> encoder;
		Check(Factory()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
		Check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
		ComPtr<IWICBitmapFrameEncode> frame;
		Check(encoder->CreateNewFrame(&frame, nullptr));
		Check(frame->Initialize(nullptr));
		Check(frame->SetSize(width, height));
		_GUID format = GUID_WICPixelFormat32bppBGRA;
		Check(frame->SetPixelFormat(&format));
		if (format != GUID_WICPixelFormat32bppBGRA)
			throw std::runtime_error("PNG format unavailable.");
		std::vector<unsigned char> bgra = rgba;
		for (size_t i = 0; i < bgra.size(); i += 4)
		{
			std::swap(bgra[i], bgra[i + 2]);
		}
		Check(frame->WritePixels(height, width * 4, UINT(bgra.size()), bgra.data()));
		Check(frame->Commit());
		Check(encoder->Commit());
		STATSTG stat{};
		Check(stream->Stat(&stat, STATFLAG_NONAME));
		Check(stream->Seek({}, STREAM_SEEK_SET, nullptr));
		std::string bytes(stat.cbSize.LowPart, '\0');
		Check(stream->Read(bytes.data(), ULONG(bytes.size()), nullptr));
		return bytes;
	}
	Picture Clipboard()
	{
		if (!OpenClipboard(nullptr))
			return {};
		struct Close
		{
			~Close()
			{
				CloseClipboard();
			}
		} close;
		if (HANDLE png = GetClipboardData(RegisterClipboardFormatW(L"PNG")))
		{
			SIZE_T size = GlobalSize(png);
			if (size && size <= 128 * 1024 * 1024)
			{
				if (const char* data = static_cast<const char*>(GlobalLock(png)))
				{
					struct Unlock
					{
						HANDLE mem;
						~Unlock()
						{
							GlobalUnlock(mem);
						}
					} unlock{png};
					return Decode(std::string(data, size), 8192);
				}
			}
		}
		HBITMAP handle = (HBITMAP)GetClipboardData(CF_BITMAP);
		if (!handle)
			return {};
		ComPtr<IWICBitmap> bitmap;
		Check(Factory()->CreateBitmapFromHBITMAP(handle, nullptr, WICBitmapIgnoreAlpha, &bitmap));
		return Pixels(bitmap.Get(), 8192);
	}
	void Picture::Copy() const
	{
		std::string encoded = Png();
		if (rgba.empty() || !OpenClipboard(GetActiveWindow()))
			throw std::runtime_error("Cannot open clipboard.");
		EmptyClipboard();
		void* mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + rgba.size());
		tagBITMAPINFOHEADER* head = (BITMAPINFOHEADER*)GlobalLock(mem);
		if (head)
		{
			head->biSize = sizeof(*head);
			head->biWidth = width;
			head->biHeight = -height;
			head->biPlanes = 1;
			head->biBitCount = 32;
			unsigned char* out = (BYTE*)(head + 1);
			for (size_t i = 0; i < rgba.size(); i += 4)
			{
				out[i] = rgba[i + 2];
				out[i + 1] = rgba[i + 1];
				out[i + 2] = rgba[i];
				out[i + 3] = rgba[i + 3];
			}
			GlobalUnlock(mem);
		}
		bool ok = head && SetClipboardData(CF_DIB, mem);
		if (!ok)
			GlobalFree(mem);
		if (void* bytes = GlobalAlloc(GMEM_MOVEABLE, encoded.size()))
		{
			void* data = GlobalLock(bytes);
			if (data)
			{
				memcpy(data, encoded.data(), encoded.size());
				GlobalUnlock(bytes);
			}
			if (data && SetClipboardData(RegisterClipboardFormatW(L"PNG"), bytes))
				ok = true;
			else
				GlobalFree(bytes);
		}
		CloseClipboard();
		if (!ok)
			throw std::runtime_error("Cannot copy image.");
	}

	void MediaPlayer::Play(const fs::path& source, bool showWindow)
	{
		Stop();
		Factory();
		Check(MFStartup(MF_VERSION));
		HWND hwnd = CreateWindowExW(0, L"STATIC", L"Ember media", WS_OVERLAPPEDWINDOW | (showWindow ? WS_VISIBLE : 0), CW_USEDEFAULT,
			CW_USEDEFAULT, 760, 460, GetActiveWindow(), nullptr, GetModuleHandleW(nullptr), nullptr);
		if (!hwnd)
		{
			MFShutdown();
			throw std::runtime_error("Cannot open a media window.");
		}
		window = hwnd;
		IMFPMediaPlayer* media = nullptr;
		HRESULT hr = MFPCreateMediaPlayer(fs::absolute(source).c_str(), TRUE, 0, nullptr, hwnd, &media);
		if (FAILED(hr))
		{
			Stop();
			Check(hr);
		}
		player = media;
	}
	void MediaPlayer::Stop()
	{
		if (IMFPMediaPlayer* p = (IMFPMediaPlayer*)player)
		{
			p->Shutdown();
			p->Release();
			player = nullptr;
		}
		if (window)
		{
			if (IsWindow((HWND)window))
				DestroyWindow((HWND)window);
			window = nullptr;
			MFShutdown();
		}
	}
}

namespace Ember
{
	MediaPlayer::~MediaPlayer()
	{
		Stop();
	}
}
