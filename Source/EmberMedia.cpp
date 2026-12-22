#define NOMINMAX
#include "EmberMedia.h"
#include "GameConfig.h"
#include <windows.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <wincodec.h>
#include <mfplay.h>
#include <mfapi.h>
#include <DevIL/include/il.h>
#include <algorithm>
#pragma comment(lib,"windowscodecs.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mfplay.lib")

namespace Ember
{
using Microsoft::WRL::ComPtr;
static void check(HRESULT hr)
{
    if (FAILED(hr)) throw std::runtime_error("Cannot decode or play this media format.");
}
static ComPtr<IWICImagingFactory> factory()
{
    struct Apartment {
        HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
    };
    thread_local Apartment apartment;
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    return wic;
}

static Picture pixels(IWICBitmapSource* source,int limit)
{
    auto wic=factory();
    UINT w=0,h=0;
    check(source->GetSize(&w,&h));
    if (!w || !h || uint64_t(w)*h>100000000) throw std::runtime_error("Unsupported image dimensions.");
    ComPtr<IWICBitmapScaler> scale;
    if (std::max(w,h)>unsigned(limit)) {
        auto ratio=double(limit)/std::max(w,h);
        w=std::max(1u,UINT(w*ratio)); h=std::max(1u,UINT(h*ratio));
        check(wic->CreateBitmapScaler(&scale));
        check(scale->Initialize(source,w,h,WICBitmapInterpolationModeFant));
        source=scale.Get();
    }
    ComPtr<IWICFormatConverter> convert;
    check(wic->CreateFormatConverter(&convert));
    check(convert->Initialize(source,GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
    Picture result{int(w),int(h)};
    result.rgba.resize(w*h*4);
    check(convert->CopyPixels(nullptr,w*4,UINT(result.rgba.size()),result.rgba.data()));
    return result;
}
Picture fileIcon(const std::string& filename)
{
    SHFILEINFOW info{};
    const auto type=native("file"+extension(filename));
    if (!SHGetFileInfoW(type.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof(info),
                        SHGFI_ICON|SHGFI_LARGEICON|SHGFI_USEFILEATTRIBUTES)) return {};
    auto icon=std::unique_ptr<std::remove_pointer_t<HICON>,decltype(&DestroyIcon)>(info.hIcon,DestroyIcon);
    ComPtr<IWICBitmap> bitmap;
    check(factory()->CreateBitmapFromHICON(icon.get(),&bitmap));
    return pixels(bitmap.Get(),48);
}
Picture decode(const std::string& data,int limit)
{
    auto wic=factory();
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream));
    check(stream->InitializeFromMemory((BYTE*)data.data(),DWORD(data.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame));
    return pixels(frame.Get(),limit);
}
Picture picture(const fs::path& path,int limit)
{
    auto data=GameFiles::read(path);
    auto ext=extension(utf8(path));
    if (ext!=".dds" && ext!=".tga") return decode(data,limit);
    struct Scope {
        ILuint id;
        Scope() { ilPushAttrib(IL_ORIGIN_BIT); ilEnable(IL_ORIGIN_SET); ilOriginFunc(IL_ORIGIN_UPPER_LEFT); ilGenImages(1,&id); ilBindImage(id); }
        ~Scope() { ilDeleteImages(1,&id); ilPopAttrib(); }
    } scope;
    if (!ilLoadL(ext==".tga"?IL_TGA:IL_DDS,data.data(),ILuint(data.size())) || !ilConvertImage(IL_RGBA,IL_UNSIGNED_BYTE))
        throw std::runtime_error("Invalid texture.");
    auto w=ilGetInteger(IL_IMAGE_WIDTH),h=ilGetInteger(IL_IMAGE_HEIGHT);
    if (w<=0 || h<=0 || int64_t(w)*h>100000000) throw std::runtime_error("Invalid texture dimensions.");
    ComPtr<IWICBitmap> bitmap;
    check(factory()->CreateBitmapFromMemory(w,h,GUID_WICPixelFormat32bppRGBA,w*4,w*h*4,ilGetData(),&bitmap));
    return pixels(bitmap.Get(),limit);
}
std::string Picture::png() const
{
    if (rgba.empty()) throw std::runtime_error("Missing pixels.");
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream));
    ComPtr<IWICBitmapEncoder> encoder;
    check(factory()->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame,nullptr));
    check(frame->Initialize(nullptr));
    check(frame->SetSize(width,height));
    auto format=GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&format));
    if (format!=GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("PNG format unavailable.");
    auto bgra=rgba;
    for (size_t i=0;i<bgra.size();i+=4) std::swap(bgra[i],bgra[i+2]);
    check(frame->WritePixels(height,width*4,UINT(bgra.size()),bgra.data()));
    check(frame->Commit());
    check(encoder->Commit());
    STATSTG stat{};
    check(stream->Stat(&stat,STATFLAG_NONAME));
    check(stream->Seek({},STREAM_SEEK_SET,nullptr));
    std::string bytes(stat.cbSize.LowPart,'\0');
    check(stream->Read(bytes.data(),ULONG(bytes.size()),nullptr));
    return bytes;
}
Picture clipboard()
{
    if (!OpenClipboard(nullptr)) return {};
    struct Close { ~Close(){CloseClipboard();} } close;
    if (auto png=GetClipboardData(RegisterClipboardFormatW(L"PNG"))) {
        auto size=GlobalSize(png);
        if (size && size<=128*1024*1024) {
            if (auto* data=static_cast<const char*>(GlobalLock(png))) {
                struct Unlock { HANDLE mem; ~Unlock(){GlobalUnlock(mem);} } unlock{png};
                return decode(std::string(data,size),8192);
            }
        }
    }
    auto handle=(HBITMAP)GetClipboardData(CF_BITMAP);
    if (!handle) return {};
    ComPtr<IWICBitmap> bitmap;
    check(factory()->CreateBitmapFromHBITMAP(handle,nullptr,WICBitmapIgnoreAlpha,&bitmap));
    return pixels(bitmap.Get(),8192);
}
void Picture::copy() const
{
    auto encoded=png();
    if (rgba.empty() || !OpenClipboard(GetActiveWindow())) throw std::runtime_error("Cannot open clipboard.");
    EmptyClipboard();
    auto mem=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(BITMAPINFOHEADER)+rgba.size());
    auto* head=(BITMAPINFOHEADER*)GlobalLock(mem);
    if (head) {
        head->biSize=sizeof(*head);
        head->biWidth=width; head->biHeight=-height;
        head->biPlanes=1; head->biBitCount=32;
        auto* out=(BYTE*)(head+1);
        for (size_t i=0;i<rgba.size();i+=4) {
            out[i]=rgba[i+2]; out[i+1]=rgba[i+1]; out[i+2]=rgba[i]; out[i+3]=rgba[i+3];
        }
        GlobalUnlock(mem);
    }
    bool ok=head && SetClipboardData(CF_DIB,mem);
    if (!ok) GlobalFree(mem);
    if (auto bytes=GlobalAlloc(GMEM_MOVEABLE,encoded.size())) {
        auto* data=GlobalLock(bytes);
        if (data) {
            memcpy(data,encoded.data(),encoded.size());
            GlobalUnlock(bytes);
        }
        if (data && SetClipboardData(RegisterClipboardFormatW(L"PNG"),bytes)) ok=true;
        else GlobalFree(bytes);
    }
    CloseClipboard();
    if (!ok) throw std::runtime_error("Cannot copy image.");
}

void MediaPlayer::play(const fs::path& source)
{
    stop();
    factory();
    check(MFStartup(MF_VERSION));
    auto hwnd=CreateWindowExW(0,L"STATIC",L"Ember media",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
        CW_USEDEFAULT,CW_USEDEFAULT,760,460,GetActiveWindow(),nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!hwnd) { MFShutdown(); throw std::runtime_error("Cannot open a media window."); }
    window=hwnd;
    IMFPMediaPlayer* media=nullptr;
    auto hr=MFPCreateMediaPlayer(fs::absolute(source).c_str(),TRUE,0,nullptr,hwnd,&media);
    if (FAILED(hr)) {stop();check(hr);}
    player=media;
}
void MediaPlayer::stop()
{
    if (auto* p=(IMFPMediaPlayer*)player) {p->Shutdown();p->Release();player=nullptr;}
    if (window) {
        if (IsWindow((HWND)window)) DestroyWindow((HWND)window);
        window=nullptr;
        MFShutdown();
    }
}
}
