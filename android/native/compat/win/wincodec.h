#pragma once
// Pictures read and written: the part of Windows' codecs that src/routegen uses, over stb (gen/win.cpp).
#include "windows.h"
#include <filesystem>
#include <memory>
#include <vector>

using WICPixelFormatGUID = int;
enum { GUID_WICPixelFormat24bppBGR = 24, GUID_WICPixelFormat32bppBGRA = 32, GUID_ContainerFormatJpeg = 1, CLSID_WICImagingFactory = 1, WICDecodeMetadataCacheOnDemand = 0, WICDecodeMetadataCacheOnLoad = 1, WICBitmapDitherTypeNone = 0, WICBitmapPaletteTypeCustom = 0, WICBitmapEncoderNoCache = 2 };
inline bool IsEqualGUID(int a, int b) { return a == b; }
#define IID_PPV_ARGS(p) 0, reinterpret_cast<void**>(p)
struct WinPicture {
    int w = 0, h = 0;
    std::vector<BYTE> rgba;
};
template <class T> struct WinCounted {
    void Release() { delete static_cast<T*>(this); }
};
struct IWICBitmap : WinCounted<IWICBitmap> {};
struct IPropertyBag2 : WinCounted<IPropertyBag2> {};
struct IWICStream : WinCounted<IWICStream> {
    std::string file;
    const BYTE* data = nullptr;
    DWORD size = 0;
    HRESULT InitializeFromFilename(const char* f, DWORD) { return file = f, S_OK; }
    HRESULT InitializeFromFilename(const wchar_t* f, DWORD) { return file = std::filesystem::path(f).string(), S_OK; }
    HRESULT InitializeFromMemory(BYTE* p, DWORD n) { return data = p, size = n, S_OK; }
};
struct IWICBitmapFrameDecode : WinCounted<IWICBitmapFrameDecode> {
    std::shared_ptr<const WinPicture> p;
    HRESULT GetSize(UINT* w, UINT* h) const { return *w = static_cast<UINT>(p->w), *h = static_cast<UINT>(p->h), S_OK; }
};
struct IWICBitmapDecoder : WinCounted<IWICBitmapDecoder> {
    std::shared_ptr<const WinPicture> p;
    HRESULT GetFrame(UINT, IWICBitmapFrameDecode** f) { return *f = new IWICBitmapFrameDecode, (*f)->p = p, S_OK; }
};
struct WICRect { int X, Y, Width, Height; };
struct IWICFormatConverter : WinCounted<IWICFormatConverter> {
    std::shared_ptr<const WinPicture> p;
    int bits = 24;
    HRESULT Initialize(IWICBitmapFrameDecode* f, int format, int, void*, double, int) { return p = f->p, bits = format, S_OK; }
    HRESULT GetSize(UINT* w, UINT* h) const { return *w = static_cast<UINT>(p->w), *h = static_cast<UINT>(p->h), S_OK; }
    HRESULT CopyPixels(const WICRect*, UINT stride, UINT n, BYTE* out) const;
};
struct IWICBitmapFrameEncode : WinCounted<IWICBitmapFrameEncode> {
    std::string file;
    UINT w = 0, h = 0;
    HRESULT Initialize(void*) { return S_OK; }
    HRESULT SetSize(UINT a, UINT b) { return w = a, h = b, S_OK; }
    HRESULT SetPixelFormat(WICPixelFormatGUID* g) { return *g = GUID_WICPixelFormat24bppBGR, S_OK; }
    HRESULT WritePixels(UINT lines, UINT stride, UINT n, const BYTE* bgr);
    HRESULT Commit() { return S_OK; }
};
struct IWICBitmapEncoder : WinCounted<IWICBitmapEncoder> {
    std::string file;
    HRESULT Initialize(IWICStream* s, int) { return file = s->file, S_OK; }
    HRESULT CreateNewFrame(IWICBitmapFrameEncode** f, void*) { return *f = new IWICBitmapFrameEncode, (*f)->file = file, S_OK; }
    HRESULT Commit() { return S_OK; }
};
struct IWICImagingFactory : WinCounted<IWICImagingFactory> {
    HRESULT CreateStream(IWICStream** s) { return *s = new IWICStream, S_OK; }
    HRESULT CreateFormatConverter(IWICFormatConverter** c) { return *c = new IWICFormatConverter, S_OK; }
    HRESULT CreateEncoder(int, void*, IWICBitmapEncoder** e) { return *e = new IWICBitmapEncoder, S_OK; }
    HRESULT CreateDecoderFromFilename(const char* f, void*, DWORD, int, IWICBitmapDecoder** d);
    HRESULT CreateDecoderFromStream(IWICStream* s, void*, int, IWICBitmapDecoder** d);
};
inline HRESULT CoCreateInstance(int, void*, DWORD, int, void** out) { return *out = new IWICImagingFactory, S_OK; }
