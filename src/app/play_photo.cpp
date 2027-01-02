#include "app/play_photo.hpp"

#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <chrono>
#include <thread>

namespace omsi::app {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

fs::path photo_folder() {
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &p))) out = fs::path(p) / L"Feditor";
    CoTaskMemFree(p);
    std::error_code ec;
    if (!out.empty()) fs::create_directories(out, ec);
    return ec ? fs::path() : out;
}

namespace {
bool convert(const fs::path& bmp, const fs::path& jpg) {
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICBitmapDecoder> in;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgb;
    ComPtr<IWICStream> to;
    ComPtr<IWICBitmapEncoder> out;
    ComPtr<IWICBitmapFrameEncode> page;
    ComPtr<IPropertyBag2> how;
    UINT w = 0, h = 0;
    WICPixelFormatGUID px = GUID_WICPixelFormat24bppBGR;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) ||
        FAILED(f->CreateDecoderFromFilename(bmp.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &in)) || FAILED(in->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&w, &h)) || FAILED(f->CreateFormatConverter(&rgb)) ||
        FAILED(rgb->Initialize(frame.Get(), px, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) || FAILED(f->CreateStream(&to)) ||
        FAILED(to->InitializeFromFilename(jpg.c_str(), GENERIC_WRITE)) || FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &out)) ||
        FAILED(out->Initialize(to.Get(), WICBitmapEncoderNoCache)) || FAILED(out->CreateNewFrame(&page, &how)))
        return false;
    PROPBAG2 name{};
    name.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT q;
    VariantInit(&q);
    q.vt = VT_R4, q.fltVal = 0.92f;
    (void)how->Write(1, &name, &q);
    return SUCCEEDED(page->Initialize(how.Get())) && SUCCEEDED(page->SetSize(w, h)) && SUCCEEDED(page->SetPixelFormat(&px)) &&
           SUCCEEDED(page->WriteSource(rgb.Get(), nullptr)) && SUCCEEDED(page->Commit()) && SUCCEEDED(out->Commit());
}
} // namespace

bool photo_to_jpg(const fs::path& bmp, const fs::path& jpg) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool ok = false;
    for (int k = 0; k < 30 && !ok; ++k) { // (the renderer writes it a frame or two later)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::error_code ec;
        if (fs::file_size(bmp, ec) > 100 && !ec) ok = convert(bmp, jpg);
    }
    std::error_code ec;
    if (ok) fs::remove(bmp, ec);
    if (SUCCEEDED(co)) CoUninitialize();
    return ok;
}
} // namespace omsi::app
