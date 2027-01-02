// compat/win: what the map generator asks of Windows, done for Android (and Linux)
#include "compat/win/windows.h"
#include "compat/win/wincodec.h"

#include "gen/gen.hpp"
#include "gfx/common/texture_files.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb_truetype.h"

namespace fs = std::filesystem;
namespace {
std::mutex g_mu;
fs::path g_home;
} // namespace
void feditor::gen::set_home(const fs::path& p) {
    std::lock_guard lk(g_mu);
    g_home = p;
}
fs::path feditor::gen::home() {
    std::lock_guard lk(g_mu);
    return g_home;
}

DWORD GetCurrentThreadId() { return static_cast<DWORD>(syscall(SYS_gettid)); }
BOOL SetThreadPriority(HANDLE, int p) { return setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), p < 0 ? 8 : 0) == 0; }
DWORD GetLastError() { return static_cast<DWORD>(errno); }
DWORD GetModuleFileNameW(void*, wchar_t* out, DWORD n) {
    std::lock_guard lk(g_mu);
    const std::wstring w = (g_home / "Feditor").wstring();
    if (g_home.empty() || w.size() + 1 > n) return 0;
    std::copy(w.begin(), w.end(), out), out[w.size()] = 0;
    return static_cast<DWORD>(w.size());
}
BOOL MoveFileExW(const char* from, const char* to, DWORD) { return std::rename(from, to) == 0; }
int MultiByteToWideChar(UINT, DWORD, const char* s, int n, wchar_t* out, int room) {
    const int len = n < 0 ? static_cast<int>(std::strlen(s)) + 1 : n;
    int k = 0;
    for (int i = 0; i < len;) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int more = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
        std::uint32_t v = more <= 0 ? c : c & (0x3Fu >> more);
        if (more < 0 || i + more >= len + (more == 0 ? 1 : 0)) v = 0xFFFD, ++i;
        else {
            for (int j = 1; j <= more; ++j) v = v << 6 | (static_cast<unsigned char>(s[i + j]) & 0x3Fu);
            i += more + 1;
        }
        if (out && k < room) out[k] = static_cast<wchar_t>(v);
        ++k;
    }
    return out ? std::min(k, room) : k;
}
int WideCharToMultiByte(UINT, DWORD, const wchar_t* s, int n, char* out, int room, const char*, BOOL*) {
    const int len = n < 0 ? static_cast<int>(std::wcslen(s)) + 1 : n;
    std::string r;
    for (int i = 0; i < len; ++i) {
        const auto v = static_cast<std::uint32_t>(s[i]);
        const int more = v < 0x80 ? 0 : v < 0x800 ? 1 : v < 0x10000 ? 2 : 3;
        static constexpr std::uint32_t head[] = {0, 0xC0, 0xE0, 0xF0};
        r += static_cast<char>(head[more] | v >> (6 * more));
        for (int j = more - 1; j >= 0; --j) r += static_cast<char>(0x80u | (v >> (6 * j) & 0x3Fu));
    }
    if (!out || room <= 0) return static_cast<int>(r.size());
    const int k = std::min(room, static_cast<int>(r.size()));
    std::memcpy(out, r.data(), static_cast<std::size_t>(k));
    return k;
}
DWORD GetCurrentProcessId() { return static_cast<DWORD>(getpid()); }
void SetLastError(DWORD e) { errno = static_cast<int>(e); }
DWORD FormatMessageW(DWORD, const void*, DWORD code, DWORD, wchar_t* out, DWORD n, void*) {
    const char* s = std::strerror(static_cast<int>(code));
    return static_cast<DWORD>(std::max(0, MultiByteToWideChar(CP_UTF8, 0, s, -1, out, static_cast<int>(n)) - 1));
}
BOOL GetProcessTimes(HANDLE, FILETIME* made, FILETIME*, FILETIME*, FILETIME*) {
    static const auto t = static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    made->dwLowDateTime = static_cast<DWORD>(t), made->dwHighDateTime = static_cast<DWORD>(t >> 32);
    return 1;
}
int LCMapStringEx(const wchar_t* locale, DWORD, const wchar_t* s, int n, wchar_t* out, int room, void*, void*, int) {
    if (n > room) return 0;
    for (int i = 0; i < n; ++i) {
        auto c = static_cast<std::uint32_t>(s[i]);
        if (c == 'i' && locale && !std::wcscmp(locale, L"tr-TR")) c = 0x130;
        else if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3CB && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) c -= 32;
        else if (c >= 0x450 && c <= 0x45F) c -= 80;
        else if (c == 0x131) c = 'I';
        else if (c == 0xFF) c = 0x178;
        else if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x1E00 && c <= 0x1EFF)) c &= ~1u;
        else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) c -= c % 2 == 0;
        out[i] = static_cast<wchar_t>(c);
    }
    return n;
}
int GetLocaleInfoEx(const wchar_t* locale, LCTYPE what, wchar_t* out, int n) { // (and the ending 0 counts)
    std::string s;
    if (what == LOCALE_SISO3166CTRYNAME) s = feditor::gen::country ? feditor::gen::country("") : std::string();
    else if (feditor::gen::country && locale && std::wcslen(locale) == 6) s = feditor::gen::country(std::string{static_cast<char>(locale[4]), static_cast<char>(locale[5])});
    if (s.empty()) return 0;
    // (osm_data.cpp keeps it in 128 letters of two bytes, and here they have four)
    const int k = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out, std::min(n - 1, 62));
    out[k] = 0;
    return k + 1;
}
int GetGeoInfoW(GEOID, DWORD, wchar_t* out, int n, WORD) { return GetLocaleInfoEx(nullptr, LOCALE_SISO3166CTRYNAME, out, n); }
std::function<std::string(const std::string&)> feditor::gen::country;
int _wfopen_s(FILE** f, const char* name, const wchar_t* how) {
    std::string h;
    for (; *how && *how != L','; ++how) h += static_cast<char>(*how); // ("r, ccs=..." is Microsoft's own)
    *f = std::fopen(name, h.c_str());
    return *f ? 0 : 2;
}

// ---- pictures ----
namespace {
HRESULT decoder(unsigned char* px, int w, int h, IWICBitmapDecoder** d) {
    *d = nullptr;
    if (!px) return E_FAIL;
    auto p = std::make_shared<WinPicture>();
    p->w = w, p->h = h, p->rgba.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(px);
    *d = new IWICBitmapDecoder, (*d)->p = std::move(p);
    return S_OK;
}
} // namespace
HRESULT IWICImagingFactory::CreateDecoderFromStream(IWICStream* s, void*, int, IWICBitmapDecoder** d) {
    int w = 0, h = 0, n = 0;
    auto* px = stbi_load_from_memory(s->data, static_cast<int>(s->size), &w, &h, &n, 4);
    return decoder(px, w, h, d);
}
HRESULT IWICImagingFactory::CreateDecoderFromFilename(const char* f, void*, DWORD, int, IWICBitmapDecoder** d) {
    std::ifstream in(f, std::ios::binary);
    std::vector<unsigned char> b((std::istreambuf_iterator<char>(in)), {});
    if (b.size() > 4 && !std::memcmp(b.data(), "DDS ", 4)) {
        auto im = omsi::gfx::dx12::load_image_cpu_rgba_max(f, 8192);
        *d = nullptr;
        if (!im || !im->width) return E_FAIL;
        auto p = std::make_shared<WinPicture>();
        p->w = static_cast<int>(im->width), p->h = static_cast<int>(im->height), p->rgba = std::move(im->rgba);
        *d = new IWICBitmapDecoder, (*d)->p = std::move(p);
        return S_OK;
    }
    int w = 0, h = 0, n = 0;
    auto* px = b.empty() ? nullptr : stbi_load_from_memory(b.data(), static_cast<int>(b.size()), &w, &h, &n, 4);
    return decoder(px, w, h, d);
}
HRESULT IWICFormatConverter::CopyPixels(const WICRect*, UINT stride, UINT n, BYTE* out) const {
    const std::size_t each = static_cast<std::size_t>(bits / 8);
    if (static_cast<std::size_t>(stride) * static_cast<std::size_t>(p->h) > n || each * static_cast<std::size_t>(p->w) > stride) return E_FAIL;
    for (int y = 0; y < p->h; ++y) {
        const BYTE* q = &p->rgba[static_cast<std::size_t>(y) * static_cast<std::size_t>(p->w) * 4];
        BYTE* o = out + static_cast<std::size_t>(y) * stride;
        for (int x = 0; x < p->w; ++x, q += 4, o += each) {
            o[0] = q[2], o[1] = q[1], o[2] = q[0];
            if (each == 4) o[3] = q[3];
        }
    }
    return S_OK;
}
HRESULT IWICBitmapFrameEncode::WritePixels(UINT lines, UINT stride, UINT n, const BYTE* bgr) {
    if (static_cast<std::size_t>(stride) * lines > n || lines != h) return E_FAIL;
    std::vector<BYTE> rgb(static_cast<std::size_t>(w) * h * 3);
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x)
            for (UINT c = 0; c < 3; ++c) rgb[(static_cast<std::size_t>(y) * w + x) * 3 + c] = bgr[static_cast<std::size_t>(y) * stride + x * 3 + 2 - c];
    std::string bytes;
    const auto put = [](void* to, void* d, int k) { static_cast<std::string*>(to)->append(static_cast<const char*>(d), static_cast<std::size_t>(k)); };
    if (!stbi_write_jpg_to_func(put, &bytes, static_cast<int>(w), static_cast<int>(h), 3, rgb.data(), 90)) return E_FAIL;
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    return o.write(bytes.data(), static_cast<std::streamsize>(bytes.size())) ? S_OK : E_FAIL;
}

// ---- text: the phone's own fonts ----
namespace {
struct Face {
    std::vector<unsigned char> file;
    stbtt_fontinfo f{};
    bool bold = false;
};
const std::vector<std::unique_ptr<Face>>& faces() { // the first one that has a letter writes it
    static const auto all = [] {
        std::vector<std::unique_ptr<Face>> v;
        struct Name { const char* file; bool bold; };
        for (const Name n : {Name{"/system/fonts/Roboto-Bold.ttf", true}, Name{"/system/fonts/Roboto-Regular.ttf", false}, Name{"/system/fonts/NotoNaskhArabic-Regular.ttf", false}, Name{"/system/fonts/NotoSansHebrew-Regular.ttf", false},
                             Name{"/system/fonts/NotoSansThai-Regular.ttf", false}, Name{"/system/fonts/NotoSansCJK-Regular.ttc", false}, Name{"/system/fonts/DroidSansFallback.ttf", false}, Name{"/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf", true},
                             Name{"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf", false}, Name{"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", true}, Name{"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", false}}) {
            std::ifstream in(n.file, std::ios::binary);
            auto f = std::make_unique<Face>();
            f->file.assign((std::istreambuf_iterator<char>(in)), {});
            f->bold = n.bold;
            if (f->file.size() > 1000 && stbtt_InitFont(&f->f, f->file.data(), std::max(0, stbtt_GetFontOffsetForIndex(f->file.data(), 0)))) v.push_back(std::move(f));
        }
        return v;
    }();
    return all;
}
} // namespace
struct WinObject {
    bool font = false;
    int px = 12;
    bool bold = false;
    std::wstring face;
    int w = 0, h = 0, bytes = 3;
    bool down = true; // the first row is the top one
    std::vector<BYTE> bits;
    [[nodiscard]] std::size_t stride() const { return (static_cast<std::size_t>(w) * static_cast<std::size_t>(bytes) + 3) & ~static_cast<std::size_t>(3); }
};
struct WinPaper {
    WinObject plain{true}, none;
    WinObject *font = &plain, *bitmap = &none;
    COLORREF color = 0;
    UINT align = 0;
    XFORM at{1, 0, 0, 1, 0, 0};
};
namespace {
struct Glyph {
    const Face* face = nullptr;
    int index = 0;
    float scale = 1;
};
Glyph glyph(const WinObject& o, wchar_t c) {
    Glyph g;
    for (int pass = 0; pass < 2 && !g.index; ++pass)
        for (const auto& f : faces()) {
            if (pass == 0 && f->bold != o.bold) continue;
            if (const int i = stbtt_FindGlyphIndex(&f->f, static_cast<int>(c))) {
                g.face = f.get(), g.index = i;
                break;
            }
        }
    if (!g.face && !faces().empty()) g.face = faces()[0].get();
    if (g.face) g.scale = stbtt_ScaleForMappingEmToPixels(&g.face->f, static_cast<float>(o.px));
    return g;
}
float advance(const Glyph& g) {
    int a = 0, l = 0;
    if (g.face) stbtt_GetGlyphHMetrics(&g.face->f, g.index, &a, &l);
    return static_cast<float>(a) * g.scale;
}
float wide(const WinObject& o, const wchar_t* s, int n) {
    float w = 0;
    for (int i = 0; i < n; ++i) w += advance(glyph(o, s[i]));
    return w;
}
TEXTMETRICW metrics(const WinObject& o) {
    TEXTMETRICW m{};
    if (const auto g = glyph(o, L'H'); g.face) {
        int a = 0, d = 0, l = 0;
        stbtt_GetFontVMetrics(&g.face->f, &a, &d, &l);
        m.tmAscent = static_cast<LONG>(std::lround(static_cast<float>(a) * g.scale)), m.tmDescent = static_cast<LONG>(std::lround(static_cast<float>(-d) * g.scale));
    }
    m.tmHeight = m.tmAscent + m.tmDescent, m.tmInternalLeading = std::max<LONG>(0, m.tmHeight - o.px);
    return m;
}
void write(WinPaper& p, float x, float base, const wchar_t* s, int n) { // (x and base in the picture, after the transform)
    auto& b = *p.bitmap;
    if (b.bits.empty()) return;
    const BYTE ink[3] = {static_cast<BYTE>(p.color >> 16), static_cast<BYTE>(p.color >> 8), static_cast<BYTE>(p.color)};
    std::vector<unsigned char> a;
    for (int i = 0; i < n; ++i) {
        const auto g = glyph(*p.font, s[i]);
        if (!g.face) continue;
        const float sx = g.scale * p.at.eM11;
        const bool thick = p.font->bold && !g.face->bold; // (no bold one: written twice, a little apart)
        for (int again = 0; again <= (thick ? 1 : 0); ++again) {
            const float fx = x + (again ? std::max(0.6f, static_cast<float>(p.font->px) * 0.035f * p.at.eM11) : 0.f), part = fx - std::floor(fx);
            int x0, y0, x1, y1;
            stbtt_GetGlyphBitmapBoxSubpixel(&g.face->f, g.index, sx, g.scale, part, 0, &x0, &y0, &x1, &y1);
            const int w = x1 - x0, h = y1 - y0;
            if (w <= 0 || h <= 0 || w > 8192 || h > 8192) break;
            a.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
            stbtt_MakeGlyphBitmapSubpixel(&g.face->f, a.data(), w, h, w, sx, g.scale, part, 0, g.index);
            const int px = static_cast<int>(std::floor(fx)) + x0, py = static_cast<int>(std::lround(base)) + y0;
            for (int v = std::max(0, -py); v < h && py + v < b.h; ++v)
                for (int u = std::max(0, -px); u < w && px + u < b.w; ++u) {
                    const int k = a[static_cast<std::size_t>(v) * static_cast<std::size_t>(w) + static_cast<std::size_t>(u)];
                    if (!k) continue;
                    BYTE* q = &b.bits[static_cast<std::size_t>(b.down ? py + v : b.h - 1 - py - v) * b.stride() + static_cast<std::size_t>(px + u) * static_cast<std::size_t>(b.bytes)];
                    for (int c = 0; c < 3; ++c) q[c] = static_cast<BYTE>(q[c] + (ink[c] - q[c]) * k / 255);
                }
        }
        x += advance(g) * p.at.eM11;
    }
}
} // namespace
HDC CreateCompatibleDC(HDC) { return new WinPaper; }
void DeleteDC(HDC d) { delete d; }
HFONT CreateFontW(int height, int, int, int, int weight, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, const wchar_t* face) {
    auto* o = new WinObject;
    o->font = true, o->px = std::max(1, std::abs(height)), o->bold = weight >= FW_SEMIBOLD, o->face = face ? face : L"";
    return o;
}
HBITMAP CreateDIBSection(HDC, const BITMAPINFO* i, UINT, void** bits, HANDLE, DWORD) {
    const auto& h = i->bmiHeader;
    *bits = nullptr;
    if (h.biWidth <= 0 || h.biHeight == 0 || (h.biBitCount != 24 && h.biBitCount != 32)) return nullptr;
    auto* o = new WinObject;
    o->w = h.biWidth, o->h = std::abs(h.biHeight), o->down = h.biHeight < 0, o->bytes = h.biBitCount / 8;
    o->bits.assign(o->stride() * static_cast<std::size_t>(o->h), 0);
    *bits = o->bits.data();
    return o;
}
HGDIOBJ SelectObject(HDC d, HGDIOBJ o) {
    if (!d || !o) return nullptr;
    auto*& at = o->font ? d->font : d->bitmap;
    auto* was = at;
    at = o;
    return was;
}
BOOL DeleteObject(HGDIOBJ o) { return delete o, 1; }
BOOL GetTextExtentPoint32W(HDC d, const wchar_t* s, int n, SIZE* z) {
    z->cx = static_cast<LONG>(std::ceil(wide(*d->font, s, n))), z->cy = metrics(*d->font).tmHeight;
    return 1;
}
int GetTextFaceW(HDC d, int n, wchar_t* out) { // (whatever it was asked for: each letter finds the font that has it)
    std::wcsncpy(out, d->font->face.c_str(), static_cast<std::size_t>(n) - 1);
    out[n - 1] = 0;
    return static_cast<int>(std::wcslen(out));
}
DWORD GetGlyphIndicesW(HDC d, const wchar_t* s, int n, WORD* out, DWORD) {
    if (faces().empty()) return GDI_ERROR;
    for (int i = 0; i < n; ++i) {
        const auto g = glyph(*d->font, s[i]);
        out[i] = g.index ? static_cast<WORD>(g.index) : WORD{0xffff};
    }
    return static_cast<DWORD>(n);
}
BOOL GetTextMetricsW(HDC d, TEXTMETRICW* m) { return *m = metrics(*d->font), 1; }
DWORD GetGlyphOutlineW(HDC d, UINT c, UINT, GLYPHMETRICS* m, DWORD, void*, const MAT2*) {
    const auto g = glyph(*d->font, static_cast<wchar_t>(c));
    if (!g.index) return GDI_ERROR;
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBox(&g.face->f, g.index, g.scale, g.scale, &x0, &y0, &x1, &y1);
    m->gmBlackBoxX = static_cast<UINT>(std::max(0, x1 - x0)), m->gmBlackBoxY = static_cast<UINT>(std::max(0, y1 - y0));
    m->gmptGlyphOrigin = {x0, -y0}, m->gmCellIncX = static_cast<short>(std::lround(advance(g))), m->gmCellIncY = 0;
    return 0;
}
BOOL TextOutW(HDC d, int x, int y, const wchar_t* s, int n) {
    const float base = static_cast<float>(y) + ((d->align & TA_BASELINE) == TA_BASELINE ? 0.f : static_cast<float>(metrics(*d->font).tmAscent));
    write(*d, static_cast<float>(x) * d->at.eM11 + d->at.eDx, base + d->at.eDy, s, n);
    return 1;
}
int DrawTextW(HDC d, const wchar_t* s, int n, RECT* r, UINT) { // (as the generator asks: one line, in the middle of its height, cut with dots)
    std::wstring t(s, static_cast<std::size_t>(n));
    const auto room = static_cast<float>(r->right - r->left);
    if (wide(*d->font, t.data(), static_cast<int>(t.size())) > room + 1.f)
        while (!t.empty()) {
            t.pop_back();
            const std::wstring u = t + L"\u2026";
            if (wide(*d->font, u.data(), static_cast<int>(u.size())) <= room || t.empty()) {
                t = u;
                break;
            }
        }
    const auto m = metrics(*d->font);
    write(*d, static_cast<float>(r->left), static_cast<float>((r->top + r->bottom - m.tmHeight) / 2 + m.tmAscent), t.data(), static_cast<int>(t.size()));
    return m.tmHeight;
}
COLORREF SetTextColor(HDC d, COLORREF c) { return std::exchange(d->color, c); }
UINT SetTextAlign(HDC d, UINT a) { return std::exchange(d->align, a); }
int SetGraphicsMode(HDC, int) { return 1; }
BOOL SetWorldTransform(HDC d, const XFORM* x) { return d->at = *x, 1; }
