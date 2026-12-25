#include "routegen/art.hpp"

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

// repeatable noise: value noise that wraps every `per` cells
float hash01(int x, int y, unsigned s) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float vnoise(float x, float y, int px, int py, unsigned s) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    auto w = [](int a, int p) { return ((a % p) + p) % p; };
    const float a = hash01(w(x0, px), w(y0, py), s), b = hash01(w(x0 + 1, px), w(y0, py), s);
    const float c = hash01(w(x0, px), w(y0 + 1, py), s), d = hash01(w(x0 + 1, px), w(y0 + 1, py), s);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

struct Canvas {
    int w, h;
    std::vector<float> px; // rgb
    Canvas(int W, int H, Rgb c) : w(W), h(H), px(static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 3) {
        for (std::size_t i = 0; i < px.size(); i += 3) px[i] = c.r, px[i + 1] = c.g, px[i + 2] = c.b;
    }
    float* at(int x, int y) { return &px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3]; }
    void add(int x, int y, float v) {
        float* p = at(x, y);
        p[0] += v;
        p[1] += v;
        p[2] += v;
    }
    void mix(int x, int y, Rgb c, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        float* p = at(x, y);
        p[0] += (c.r - p[0]) * a;
        p[1] += (c.g - p[1]) * a;
        p[2] += (c.b - p[2]) * a;
    }
    void rect(int x0, int y0, int x1, int y1, Rgb c, float a = 1.f) {
        for (int y = (std::max)(0, y0); y < (std::min)(h, y1); ++y)
            for (int x = (std::max)(0, x0); x < (std::min)(w, x1); ++x) mix(x, y, c, a);
    }
    bool save(const fs::path& p) const {
        std::ofstream o(p, std::ios::binary | std::ios::trunc);
        if (!o) return false;
        const int row = (w * 3 + 3) & ~3;
        const std::uint32_t size = static_cast<std::uint32_t>(row * h);
        std::uint8_t hd[54] = {'B', 'M'};
        auto put = [&](int at, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) hd[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
        };
        put(2, 54 + size);
        put(10, 54);
        put(14, 40);
        put(18, static_cast<std::uint32_t>(w));
        put(22, static_cast<std::uint32_t>(h));
        hd[26] = 1;
        hd[28] = 24;
        put(34, size);
        o.write(reinterpret_cast<const char*>(hd), 54);
        std::vector<std::uint8_t> line(static_cast<std::size_t>(row));
        for (int y = h - 1; y >= 0; --y) {
            for (int x = 0; x < w; ++x) {
                const float* q = &px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3];
                for (int k = 0; k < 3; ++k)
                    line[static_cast<std::size_t>(x * 3 + k)] = static_cast<std::uint8_t>((std::clamp)(q[2 - k], 0.f, 255.f));
            }
            o.write(reinterpret_cast<const char*>(line.data()), row);
        }
        return static_cast<bool>(o);
    }
};

// asphalt over the whole canvas; mx / my: metres it covers
void asphalt(Canvas& c, double mx, double my, unsigned seed) {
    const int gx = (std::max)(1, static_cast<int>(mx / 1.6)), gy = (std::max)(1, static_cast<int>(my / 1.6));
    const int sx = gx * 9, sy = gy * 9;
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(c.w), v = static_cast<float>(y) / static_cast<float>(c.h);
            float n = (vnoise(u * static_cast<float>(gx), v * static_cast<float>(gy), gx, gy, seed) - 0.5f) * 13.f;
            n += (vnoise(u * static_cast<float>(sx), v * static_cast<float>(sy), sx, sy, seed + 1) - 0.5f) * 8.f;
            n += (hash01(x, y, seed + 2) - 0.5f) * 20.f;
            c.add(x, y, n);
        }
    // a few sealed cracks
    for (int k = 0; k < 3; ++k) {
        float x = hash01(k, 7, seed) * static_cast<float>(c.w), y = hash01(k, 9, seed) * static_cast<float>(c.h);
        float a = hash01(k, 11, seed) * 6.28f;
        for (int i = 0; i < c.h / 2; ++i) {
            a += (hash01(i, k, seed + 5) - 0.5f) * 0.5f;
            x += std::cos(a);
            y += std::sin(a);
            const int X = static_cast<int>(x), Y = ((static_cast<int>(y) % c.h) + c.h) % c.h;
            for (int d = 0; d < (std::max)(1, c.w / 400); ++d) c.mix(X + d, Y, {48, 48, 50}, 0.45f);
        }
    }
}

// Letters 5 x 7, their rows from the top, as painted on the road or a sign.
const std::uint8_t* glyph(char c) {
    static const std::uint8_t kB[7] = {30, 17, 17, 30, 17, 17, 30}, kU[7] = {17, 17, 17, 17, 17, 17, 14}, kS[7] = {15, 16, 16, 14, 1, 1, 30},
                              kO[7] = {14, 17, 17, 17, 17, 17, 14}, kL[7] = {16, 16, 16, 16, 16, 16, 31}, kM[7] = {17, 27, 21, 21, 17, 17, 17},
                              kE[7] = {31, 16, 16, 30, 16, 16, 31}, kT[7] = {31, 4, 4, 4, 4, 4, 4}, kR[7] = {30, 17, 17, 30, 20, 18, 17};
    switch (c) {
        case 'B': return kB;
        case 'U': return kU;
        case 'S': return kS;
        case 'O': return kO;
        case 'L': return kL;
        case 'M': return kM;
        case 'E': return kE;
        case 'T': return kT;
        case 'R': return kR;
        default: return nullptr;
    }
}
// is there ink at u (0..1 across the word, from its left), v (0..1 down from its top)?
bool ink(std::string_view word, double u, double v) {
    const double n = static_cast<double>(word.size()) * 6 - 1, x = u * n, y = v * 7;
    if (x < 0 || y < 0 || x >= n || y >= 7) return false;
    const auto i = static_cast<std::size_t>(x / 6);
    const int cx = static_cast<int>(x - static_cast<double>(i) * 6);
    const auto* g = glyph(word[i]);
    return g && cx < 5 && (g[static_cast<int>(y)] >> (4 - cx) & 1);
}

const Rgb kRoofRgb[kRoofs]
 = {{196, 194, 188}, {152, 148, 142}, {112, 110, 108}, {74, 74, 78},  {176, 92, 66},  {146, 76, 58},
                              {120, 66, 54},   {204, 150, 112}, {226, 224, 218}, {132, 142, 150}, {96, 112, 124}, {158, 138, 112},
                              {186, 172, 148}, {110, 92, 78},   {92, 104, 88},   {168, 120, 100}};

} // namespace

Image half_image(Image im, int most) {
    if (im.w <= most || im.h < 2) return im;
    Image o;
    o.w = im.w / 2, o.h = im.h / 2;
    o.bgr.resize(static_cast<std::size_t>(o.w) * o.h * 3);
    const std::size_t s = static_cast<std::size_t>(im.w) * 3;
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            const std::uint8_t* q = &im.bgr[static_cast<std::size_t>(y) * 2 * s + static_cast<std::size_t>(x) * 6];
            for (int c = 0; c < 3; ++c)
                o.bgr[(static_cast<std::size_t>(y) * o.w + x) * 3 + c] = static_cast<std::uint8_t>((q[c] + q[c + 3] + q[s + c] + q[s + c + 3] + 2) / 4);
        }
    return o.w > most ? half_image(std::move(o), most) : o;
}
Image load_image(const fs::path& p) {
    Image im;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        IWICBitmapDecoder* d = nullptr;
        if (SUCCEEDED(f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))) {
            IWICBitmapFrameDecode* fr = nullptr;
            IWICFormatConverter* cv = nullptr;
            if (SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) &&
                SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0,
                                         WICBitmapPaletteTypeCustom))) {
                UINT w = 0, h = 0;
                cv->GetSize(&w, &h);
                im.bgr.resize(static_cast<std::size_t>(w) * h * 3);
                if (w && h && SUCCEEDED(cv->CopyPixels(nullptr, w * 3, static_cast<UINT>(im.bgr.size()), im.bgr.data())))
                    im.w = static_cast<int>(w), im.h = static_cast<int>(h);
            }
            if (cv) cv->Release();
            if (fr) fr->Release();
            d->Release();
        }
        f->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return im;
}

bool save_jpeg(const fs::path& p, const Image& im) {
    if (!im.ok()) return false;
    bool ok = false;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        IWICStream* s = nullptr;
        IWICBitmapEncoder* e = nullptr;
        IWICBitmapFrameEncode* fr = nullptr;
        WICPixelFormatGUID px = GUID_WICPixelFormat24bppBGR;
        const UINT w = static_cast<UINT>(im.w), h = static_cast<UINT>(im.h);
        std::vector<std::uint8_t> bytes = im.bgr; // (WritePixels takes them without const)
        ok = SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(p.c_str(), GENERIC_WRITE)) &&
             SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &e)) && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) &&
             SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h)) &&
             SUCCEEDED(fr->SetPixelFormat(&px)) && IsEqualGUID(px, GUID_WICPixelFormat24bppBGR) &&
             SUCCEEDED(fr->WritePixels(h, w * 3, static_cast<UINT>(bytes.size()), bytes.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
        if (fr) fr->Release();
        if (e) e->Release();
        if (s) s->Release();
        f->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return ok;
}

int draw_text(Image& im, const std::string& utf8, int x, int y, int x1, int px, bool bold, const Rgb* col) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0 || !im.ok()) return 0;
    std::wstring s(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), s.data(), n);
    int wide = 0;
    const HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return 0;
    const HFONT font = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    const HGDIOBJ old_font = font ? SelectObject(dc, font) : nullptr;
    SIZE sz{};
    GetTextExtentPoint32W(dc, s.c_str(), n, &sz);
    wide = (std::min)(static_cast<int>(sz.cx), (std::max)(0, x1 - x));
    if (col && wide > 0) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = im.w;
        bi.bmiHeader.biHeight = -im.h; // (from the top)
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 24;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        if (const HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); bm && bits) {
            const std::size_t row = static_cast<std::size_t>(im.w) * 3, stride = (row + 3) & ~static_cast<std::size_t>(3);
            auto* b = static_cast<std::uint8_t*>(bits);
            for (int q = 0; q < im.h; ++q) std::copy_n(&im.bgr[static_cast<std::size_t>(q) * row], row, b + static_cast<std::size_t>(q) * stride);
            const HGDIOBJ old = SelectObject(dc, bm);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(static_cast<int>(col->r), static_cast<int>(col->g), static_cast<int>(col->b)));
            RECT rc{x, y - px, (std::max)(x1, x + wide), y + px};
            DrawTextW(dc, s.c_str(), n, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
            GdiFlush();
            for (int q = 0; q < im.h; ++q) std::copy_n(b + static_cast<std::size_t>(q) * stride, row, &im.bgr[static_cast<std::size_t>(q) * row]);
            SelectObject(dc, old);
            DeleteObject(bm);
        }
    }
    if (old_font) SelectObject(dc, old_font);
    if (font) DeleteObject(font);
    DeleteDC(dc);
    return wide;
}

std::vector<int> bus_paths(const RoadClass& c, bool left_hand) {
    const auto ln = lanes_of(c, left_hand);
    std::vector<int> out(ln.size(), 0);
    int i = 0;
    for (std::size_t q = 0; q < ln.size(); ++q) {
        if (ln[q].typ != 0) continue;
        const bool ag = ln[q].dir == 1, first = i == 0, last = i == c.fwd + c.back - 1;
        ++i;
        const bool kerb = ag == left_hand ? last : first;
        out[q] = c.bus_lane ? 2 : (ag ? kerb && c.bus_b : (left_hand ? first : last) && c.bus_f) ? 1 : 0;
    }
    return out;
}

std::vector<SliLane> lanes_of(const RoadClass& c, bool left_hand) {
    std::vector<SliLane> v;
    if (c.bike) return v; // (nothing of the game's drives on it: no path)
    const double rh = c.road_half(), lw = c.lane_dm * 0.1;
    const double sl = c.side_l_dm * 0.1, sr = c.side_r_dm * 0.1; // (nobody walks along a narrow median)
    if (sl >= 2) v.push_back({1, -rh - sl * 0.5, (std::min)(2.0, sl * 0.7), 2});
    double x = -rh + (c.cyc_l_dm + c.park_l_dm) * 0.1; // (bike lanes have no path either)
    for (int i = 0; i < c.fwd + c.back; ++i) {
        const bool against = left_hand ? i >= c.fwd : i < c.back;
        v.push_back({0, x + lw * 0.5, lw, against ? 1 : 0});
        x += lw;
    }
    if (sr >= 2) v.push_back({1, rh + sr * 0.5, (std::min)(2.0, sr * 0.7), 2});
    return v;
}

// granite setts in rows across the street, every other row half a stone aside; mx / my: metres, and it repeats both ways
void setts(Canvas& c, double mx, double my, unsigned seed) {
    const int nx = (std::max)(2, static_cast<int>(std::lround(mx / 0.21))), ny = (std::max)(2, static_cast<int>(std::lround(my / 0.26)) * 2);
    const int gx = (std::max)(1, static_cast<int>(mx / 1.5)), gy = (std::max)(1, static_cast<int>(my / 1.5));
    const float ew = 0.012f * static_cast<float>(nx / mx), eh = 0.012f * static_cast<float>(ny / my); // (half a joint, in stones)
    for (int y = 0; y < c.h; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(c.h), fy = v * static_cast<float>(ny), b = fy - std::floor(fy);
        const int row = static_cast<int>(fy);
        const float shift = (row % 2 ? 0.5f : 0.f) + (hash01(row, 3, seed) - 0.5f) * 0.3f + 1.f, across = (std::min)(b, 1 - b) / eh;
        for (int x = 0; x < c.w; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(c.w);
            const float fx = u * static_cast<float>(nx) + shift;
            const int col = static_cast<int>(fx) % nx;
            const float a = fx - std::floor(fx);
            const float in = (std::min)((std::min)(a, 1 - a) / ew, across); // 1 at the joint's edge
            float n = (vnoise(u * static_cast<float>(gx), v * static_cast<float>(gy), gx, gy, seed + 1) - 0.5f) * 16.f; // worn and dirty places
            n += (hash01(col, row, seed + 2) - 0.5f) * 34.f + (hash01(x, y, seed + 3) - 0.5f) * 14.f;
            n += (std::clamp)((in - 1.f) * 0.5f, 0.f, 1.f) * 12.f - 6.f; // (their tops are round)
            c.add(x, y, n);
            if (in < 1.6f) c.mix(x, y, {62, 58, 52}, (std::min)(1.6f - in, 1.f) * 0.8f);
        }
    }
}

// slabs of light concrete: a joint across every `step` metres and, with `mid`, one along the middle and the left side
void slabs(Canvas& c, double mx, double my, double step, bool mid, unsigned seed) {
    asphalt(c, mx, my, seed);
    const int n = (std::max)(1, static_cast<int>(std::lround(my / step)));
    const int jy = (std::max)(2, static_cast<int>(0.03 * c.h / my)), jx = (std::max)(2, static_cast<int>(0.03 * c.w / mx));
    for (int k = 0; k < n; ++k) {
        const int y0 = c.h * k / n, y1 = c.h * (k + 1) / n;
        for (int s = 0; s < 2; ++s) { // each slab a tone of its own
            const float tone = (hash01(k, s, seed + 9) - 0.5f) * 12.f;
            for (int y = y0; y < y1; ++y)
                for (int x = c.w * s / 2; x < c.w * (s + 1) / 2; ++x) c.add(x, y, tone);
        }
        c.rect(0, y0, c.w, y0 + jy, {74, 72, 68}, 0.75f); // (sealed with tar)
    }
    if (mid) c.rect(0, 0, jx, c.h, {74, 72, 68}, 0.75f);
    c.rect(c.w / 2 - jx / 2, 0, c.w / 2 - jx / 2 + jx, c.h, {74, 72, 68}, 0.75f);
}

// trodden earth with some gravel
void earth(Canvas& c, double mx, double my, unsigned seed) {
    const int gx = (std::max)(1, static_cast<int>(mx / 1.2)), gy = (std::max)(1, static_cast<int>(my / 1.2));
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(c.w), v = static_cast<float>(y) / static_cast<float>(c.h);
            float n = (vnoise(u * static_cast<float>(gx), v * static_cast<float>(gy), gx, gy, seed) - 0.5f) * 26.f;
            n += (vnoise(u * static_cast<float>(gx * 7), v * static_cast<float>(gy * 7), gx * 7, gy * 7, seed + 1) - 0.5f) * 16.f;
            n += (hash01(x, y, seed + 2) - 0.5f) * 18.f;
            c.add(x, y, n);
            if (hash01(x / 2, y / 2, seed + 3) > 0.985f) c.mix(x, y, {176, 168, 152}, 0.5f);
        }
}

constexpr Rgb kSett{122, 117, 111}, kConcrete{170, 167, 158}, kEarth{146, 124, 97};

// cast concrete, 4 m of it: the joints of the moulds, the holes of their ties, rain stains
bool write_concrete(const fs::path& texture_dir) {
    std::error_code ec;
    fs::create_directories(texture_dir, ec);
    Canvas c(512, 512, {158, 156, 150});
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x) {
            float n = (vnoise(static_cast<float>(x) / 64.f, static_cast<float>(y) / 64.f, 8, 8, 21) - 0.5f) * 22.f;
            n += (vnoise(static_cast<float>(x) / 8.f, static_cast<float>(y) / 128.f, 64, 4, 22) - 0.5f) * 14.f;
            n += (hash01(x, y, 23) - 0.5f) * 10.f;
            if (x % 256 < 2 || y % 256 < 2) n -= 26.f;
            const int hx = x % 128 - 64, hy = y % 128 - 64;
            if (hx * hx + hy * hy < 14) n -= 42.f;
            c.add(x, y, n);
        }
    return c.save(texture_dir / "f4_hormigon.bmp");
}

bool write_road_base(const fs::path& dir, const Palette& pal) {
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    Canvas a(512, 512, pal.asphalt);
    asphalt(a, 6, 6, 11);
    bool ok = a.save(dir / "texture" / "f4_asfalto.bmp");
    // the other surfaces, 6 m of each as the asphalt (the crossings), and the paving of the ground between the houses
    Canvas s1(512, 512, kSett), s2(512, 512, kConcrete), s3(512, 512, kEarth), s4(512, 512, {156, 151, 143});
    setts(s1, 6, 6, 41);
    slabs(s2, 6, 6, 3, true, 43);
    earth(s3, 6, 6, 45);
    slabs(s4, 6, 6, 1.5, true, 47);
    ok = s1.save(dir / "texture" / "f4_adoquin.bmp") && ok;
    ok = s2.save(dir / "texture" / "f4_calle_hormigon.bmp") && ok;
    ok = s3.save(dir / "texture" / "f4_tierra.bmp") && ok;
    ok = s4.save(dir / "texture" / "f4_piso.bmp") && ok;
    // paving stones of 40 cm over 3.2 m
    Canvas s(512, 512, pal.sidewalk);
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x) {
            const int cx = x / 64, cy = y / 64;
            float n = (hash01(cx, cy, 3) - 0.5f) * 16.f + (hash01(x, y, 4) - 0.5f) * 14.f;
            n += (vnoise(static_cast<float>(x) / 85.33f, static_cast<float>(y) / 85.33f, 6, 6, 5) - 0.5f) * 18.f;
            const int jx = x % 64, jy = y % 64;
            if (jx < 2 || jy < 2) n -= 38.f;
            else if (jx % 21 == 0 || jy % 21 == 0) n -= 10.f; // (the grooves of a "vainilla" tile)
            s.add(x, y, n);
        }
    ok = s.save(dir / "texture" / "f4_vereda.bmp") && ok;
    Canvas k(128, 128, {(pal.sidewalk.r + 180) / 2, (pal.sidewalk.g + 180) / 2, (pal.sidewalk.b + 178) / 2});
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x) k.add(x, y, (hash01(x, y, 6) - 0.5f) * 20.f - (y < 2 ? 40.f : 0.f));
    Canvas kb(128, 128, {214, 170, 44}); // a Metrobus' kerb: yellow and dark by turns
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x) kb.mix(x, y, {62, 62, 62}, y >= 64 ? 0.85f : 0.f), kb.add(x, y, (hash01(x, y, 8) - 0.5f) * 22.f);
    ok = kb.save(dir / "texture" / "f4_cordon_bus.bmp") && ok;
    ok = write_concrete(dir / "texture") && ok;
    return k.save(dir / "texture" / "f4_cordon.bmp") && ok;
}

std::string kind_suffix(int kind) {
    if (kind == 1) return "_puente";
    if (kind == 2) return "_rampa";
    if (kind > 40) return "_bajo" + std::to_string(kind - 40);
    if (kind > 10) return "_zanja" + std::to_string(kind - 10);
    return {};
}

constexpr Rgb kBikeGreen{84, 112, 82};

// the painted bicycle: is there ink at u (0..1 across, from its left), v (0..1 down from its top)?
bool bike_ink(double u, double v) {
    for (const double cx : {0.21, 0.79}) {
        const double a = (u - cx) / 0.19, b = (v - 0.70) / 0.24, r = std::sqrt(a * a + b * b);
        if (r < 1.12 && r > 0.78) return true;
    }
    constexpr V2d hub{0.21, 0.70}, crank{0.48, 0.72}, seat{0.38, 0.34}, head{0.68, 0.34}, fork{0.79, 0.70};
    const std::pair<V2d, V2d> bars[] = {{hub, seat}, {hub, crank}, {crank, {0.35, 0.24}}, {seat, head}, {crank, head}, {{0.65, 0.18}, fork},
                                        {{0.27, 0.22}, {0.44, 0.22}}, {{0.56, 0.16}, {0.70, 0.16}}};
    return std::any_of(std::begin(bars), std::end(bars), [&](const auto& b) { return seg_dist({u, v}, b.first, b.second) < 0.035; });
}

bool write_road(const fs::path& dir, const RoadClass& c, const std::set<int>& kinds, const Palette& pal, bool left_hand, bool paint) {
    const bool words = c.bus_lane || c.bus_f || c.bus_b; // ("SOLO BUS" every 24 m)
    const bool bikes = c.bike || c.cyc_l_dm || c.cyc_r_dm; // (and a bicycle)
    const double rh = c.road_half(), w = rh * 2, vlen = words || bikes ? 24.0 : 12.0;
    const int W = w > 9 ? 1024 : 512, H = words || bikes ? 2048 : 1024;
    const int surf = c.bus_lane ? 0 : c.surf;
    // (a Metrobus is cast in concrete, lighter than the street)
    Canvas t(W, H, c.bus_lane ? Rgb{146, 142, 134} : c.bike ? kBikeGreen : surf == 1 ? kSett : surf == 2 ? kConcrete : surf == 3 ? kEarth : pal.asphalt);
    const auto seed = static_cast<unsigned>(c.fwd * 7 + c.back * 31 + c.lane_dm);
    if (surf == 1) setts(t, w, vlen, seed);
    else if (surf == 2) slabs(t, w, vlen, 4, false, seed);
    else if (surf == 3) earth(t, w, vlen, seed);
    else asphalt(t, w, vlen, seed);
    const double px = W / w, py = H / vlen;
    auto X = [&](double m) { return static_cast<int>(std::lround((m + rh) * px)); };
    const Rgb white{226, 226, 222}, yellow{226, 178, 48};
    auto stripe = [&](double x0, double x1, double y0, double y1, Rgb col) {
        for (int y = static_cast<int>(y0 * py); y < static_cast<int>(y1 * py); ++y)
            for (int x = X(x0); x < (std::max)(X(x0) + 1, X(x1)); ++x)
                t.mix(x, y, col, 0.62f + 0.33f * vnoise(static_cast<float>(x) * 0.12f, static_cast<float>(y) / 16.f, 1 << 20, H / 16, 91));
    };
    const double lw = c.lane_dm * 0.1;
    const auto lanes = lanes_of(c, left_hand);
    // tyres darken the lanes' tracks, the gutters collect dirt
    for (const auto& l : lanes) {
        if (l.typ != 0) continue;
        for (int side = -1; side <= 1; side += 2)
            for (int x = X(l.x + side * 0.8 - 0.35); x < X(l.x + side * 0.8 + 0.35); ++x)
                for (int y = 0; y < H; ++y) t.mix(x, y, {58, 58, 60}, surf == 1 || surf == 3 ? 0.07f : 0.12f);
    }
    for (int x = 0; x < X(-rh + 0.35); ++x)
        for (int y = 0; y < H; ++y) t.mix(x, y, {104, 98, 88}, 0.35f), t.mix(W - 1 - x, y, {104, 98, 88}, 0.35f);
    if (c.bus_lane) // the joints of its slabs
        for (int k = 0; k < 6; ++k) t.rect(0, static_cast<int>(k * 4.0 * py), W, static_cast<int>(k * 4.0 * py) + (std::max)(2, static_cast<int>(0.03 * py)), {84, 82, 78}, 0.7f);
    // the words lie the way each lane drives
    const auto word = [&](double cx, bool against, double y0, std::string_view s) {
        const double tall = 2.4, wide = (std::min)(0.78 * c.lane_dm * 0.1, 0.62 * static_cast<double>(s.size()));
        for (int y = static_cast<int>(y0 * py); y < static_cast<int>((y0 + tall) * py); ++y)
            for (int xx = X(cx - wide / 2); xx < X(cx + wide / 2); ++xx) {
                const double u = (xx / px - rh - (cx - wide / 2)) / wide, v = 1 - (y / py - y0) / tall;
                if (ink(s, against ? 1 - u : u, against ? 1 - v : v))
                    t.mix(xx, y, white, 0.66f + 0.3f * vnoise(static_cast<float>(xx) * 0.12f, static_cast<float>(y) / 16.f, 1 << 20, H / 16, 93));
            }
    };
    {
        int i = 0;
        for (const auto& l : lanes) {
            if (l.typ != 0) continue;
            const bool ag = l.dir == 1;
            const bool kerb = ag ? (left_hand ? i == c.fwd + c.back - 1 : i == 0) : (left_hand ? i == 0 : i == c.fwd + c.back - 1);
            ++i;
            if (!c.bus_lane && !(kerb && (ag ? c.bus_b : c.bus_f))) continue;
            if (!c.bus_lane) t.rect(X(l.x - l.w * 0.5), 0, X(l.x + l.w * 0.5), H, {128, 74, 62}, 0.22f); // (a bus lane in the street: reddish)
            word(l.x, ag, ag ? 8.0 : 4.0, "SOLO");
            word(l.x, ag, ag ? 4.0 : 8.0, "BUS");
        }
    }
    // bikes: a green strip at the kerb with its bicycles, and what keeps the cars off it. As wide as for both ways: a
    // broken line down its middle.
    const auto bicycle = [&](double cx, double wide, bool against, double y0) {
        const double tall = wide * 1.5;
        for (int y = static_cast<int>(y0 * py); y < static_cast<int>((y0 + tall) * py); ++y)
            for (int xx = X(cx - wide / 2); xx < X(cx + wide / 2); ++xx) {
                const double u = (xx / px - rh - (cx - wide / 2)) / wide, v = 1 - (y / py - y0) / tall;
                if (bike_ink(against ? 1 - u : u, against ? 1 - v : v)) t.mix(xx, y, white, 0.85f);
            }
    };
    const auto bike_strip = [&](double x0, double x1, bool against) {
        if (!c.bike) t.rect(X(x0), 0, X(x1), H, kBikeGreen, surf == 1 || surf == 3 ? 0.45f : 0.62f);
        const double wide = x1 - x0, mid = (x0 + x1) * 0.5;
        if (wide > 2.2) {
            for (double y = 0; y < vlen; y += 3) stripe(mid - 0.04, mid + 0.04, y, y + 1.5, white);
            const double q = wide * 0.25;
            bicycle(mid + (left_hand ? -q : q), 0.85, false, 5.0);
            bicycle(mid + (left_hand ? q : -q), 0.85, true, 17.0);
        } else {
            bicycle(mid, 1.0, against, 11.0);
        }
    };
    if (c.bike) {
        bike_strip(-rh, rh, false);
        stripe(-rh + 0.06, -rh + 0.14, 0, vlen, white), stripe(rh - 0.14, rh - 0.06, 0, vlen, white);
    }
    for (const int side : {-1, 1}) {
        const double wide = 0.1 * (side < 0 ? c.cyc_l_dm : c.cyc_r_dm);
        if (wide <= 0 || c.bike) continue;
        const bool against = c.back > 0 && c.fwd > 0 ? (side < 0) != left_hand : c.fwd == 0;
        const double in = side * (rh - wide); // its inner edge
        bike_strip((std::min)(in, side * rh), (std::max)(in, side * rh), against);
        const double a = in - 0.12, b = in + 0.12;
        if (pal.yellow_centre) for (double y = 0; y < vlen; y += 2) stripe(a, b, y, y + 0.95, yellow), stripe(a, b, y + 1, y + 1.95, white); // (kerb blocks, one after another)
        else stripe(a + 0.04, b - 0.04, 0, vlen, white);
    }
    const bool quiet = c.rank == 0 && c.fwd + c.back <= 2 && !c.bus_lane;
    double x = -rh + (c.cyc_l_dm + c.park_l_dm) * 0.1;
    if (c.bus_lane) stripe(-rh + 0.12, -rh + 0.27, 0, vlen, yellow), stripe(rh - 0.27, rh - 0.12, 0, vlen, yellow);
    const bool lines = surf == 1 ? c.rank >= 2 || words : surf != 3; // (nobody paints a cobbled side street, or earth)
    if (lines && c.rank >= 2 && c.park_l_dm + c.cyc_l_dm == 0) stripe(-rh + 0.25, -rh + 0.37, 0, vlen, white);
    if (lines && c.rank >= 2 && c.park_r_dm + c.cyc_r_dm == 0) stripe(rh - 0.37, rh - 0.25, 0, vlen, white);
    const int first = left_hand ? c.fwd : c.back;
    for (int i = 1; lines && i < c.fwd + c.back; ++i) {
        const double at = x + lw * i;
        if (i == first) {
            if (quiet && c.back && !pal.yellow_centre) for (double y = 0; y < vlen; y += 6) stripe(at - 0.05, at + 0.05, y, y + 3, white);
            else if (quiet) continue; // (small streets of Argentina: no line at all)
            else {
                const Rgb col = pal.yellow_centre || c.bus_lane ? yellow : white;
                stripe(at - 0.18, at - 0.06, 0, vlen, col);
                stripe(at + 0.06, at + 0.18, 0, vlen, col);
            }
        } else if (const int last = c.fwd + c.back - 1; (i == 1 && (left_hand ? c.bus_f : c.bus_b)) || (i == last && (left_hand ? c.bus_b : c.bus_f))) {
            stripe(at - 0.09, at + 0.09, 0, vlen, yellow); // the bus lane's edge
        } else {
            for (double y = 0; y < vlen; y += 6) stripe(at - 0.06, at + 0.06, y, y + 3, white);
        }
    }
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    const std::string stem = c.stem(), tex = c.road_stem();
    if (paint && !t.save(dir / "texture" / (tex + ".bmp"))) return false;

    bool all_ok = true;
    for (const int kind : kinds) {
    spline::SplineDefinition d;
    const float R = static_cast<float>(rh), Sl = static_cast<float>(c.side_l_dm) * 0.1f, Sr = static_cast<float>(c.side_r_dm) * 0.1f;
    const float zr = 0.10f, zs = 0.25f; // (nothing goes down at the sidewalk's outer edge: the ground lies right under it)
    d.textures = {tex + ".bmp", "f4_vereda.bmp", c.bus_lane ? "f4_cordon_bus.bmp" : "f4_cordon.bmp", "f4_hormigon.bmp"};
    d.texture_alpha = {0, 0, 0, 0};
    auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
        d.profiles.push_back({{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
        d.profile_comments.emplace_back();
    };
    const float vr = 1.f / static_cast<float>(vlen), vs = 1.f / 3.2f, vk = 1.f / 1.f;
    if (Sl > 0) {
        d.height_profiles.push_back({-R - Sl, -R, zs, zs});
        strip(1, -R - Sl, zs, 0.f, -R - 0.15f, zs, (Sl - 0.15f) * vs, vs);
        strip(2, -R - 0.15f, zs, 0.f, -R, zs, 0.45f, vk);
        strip(2, -R, zs, 0.45f, -R, zr, 0.9f, vk);
    } else if (kind != 0) { // (up to the parapet or the wall)
        strip(0, -R - 0.6f, -0.35f, 0.02f, -R, zr, 0.03f, vr);
    }
    d.height_profiles.push_back({-R, R, zr, zr});
    strip(0, -R, zr, 0.f, R, zr, 1.f, vr);
    if (Sr > 0) {
        d.height_profiles.push_back({R, R + Sr, zs, zs});
        strip(2, R, zr, 0.9f, R, zs, 0.45f, vk);
        strip(2, R, zs, 0.45f, R + 0.15f, zs, 0.f, vk);
        strip(1, R + 0.15f, zs, 0.f, R + Sr, zs, (Sr - 0.15f) * vs, vs);
    } else if (kind != 0) {
        strip(0, R, zr, 0.97f, R + 0.6f, -0.35f, 0.98f, vr);
    }
    // concrete: parapets, decks, the walls of ramps and cuttings
    const float HL = Sl > 0 ? R + Sl : R + 0.35f, HR = Sr > 0 ? R + Sr : R + 0.35f, zl = Sl > 0 ? zs : zr - 0.2f, zi = Sr > 0 ? zs : zr - 0.2f, vc = 0.25f;
    auto wall = [&](float x0, float z0, float x1, float z1) {
        const float l = std::sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
        strip(3, x0, z0, 0.f, x1, z1, l * 0.25f, vc);
    };
    if (kind == 1 || kind == 2) {
        const float top = (std::max)(zl, zi) + 0.95f, T = 0.22f, bot = kind == 1 ? -0.9f : -12.f;
        wall(-HL - T, bot, -HL - T, top);
        wall(-HL - T, top, -HL, top);
        wall(-HL, top, -HL, zl);
        wall(HR, zi, HR, top);
        wall(HR, top, HR + T, top);
        wall(HR + T, top, HR + T, bot);
        if (kind == 1) wall(HR + T, bot, -HL - T, bot);
    } else if (kind > 10) {
        const bool roofed = kind > 40;
        const float g = static_cast<float>(roofed ? kind - 40 : kind - 10) * 0.5f, top = roofed ? g : g + 0.9f, T = 0.25f;
        wall(-HL, top, -HL, zl);
        wall(HR, zi, HR, top);
        if (!roofed) { // a parapet above, and paving over the gap the ground leaves behind the wall
            wall(-HL - T, g - 0.3f, -HL - T, top);
            wall(-HL - T, top, -HL, top);
            wall(HR, top, HR + T, top);
            wall(HR + T, top, HR + T, g - 0.3f);
            strip(1, -HL - 10.f, g - 0.12f, 0.f, -HL - T, g - 0.02f, 10.f * vs, vs);
            strip(1, HR + T, g - 0.02f, 0.f, HR + 10.f, g - 0.12f, 10.f * vs, vs);
        }
    } else if (c.rank >= 3 && c.side_dm() == 0) { // a motorway: concrete barriers
        for (const float s : {-1.f, 1.f}) {
            const float a = s * (R + 0.25f) - 0.25f, b = a + 0.5f;
            wall(a, -0.35f, a + 0.15f, 0.9f);
            wall(a + 0.15f, 0.9f, b - 0.15f, 0.9f);
            wall(b - 0.15f, 0.9f, b, -0.35f);
        }
    }
    for (const auto& l : lanes) {
        spline::SliPath p;
        p.typ = l.typ;
        p.lateral = static_cast<float>(l.x);
        p.height = l.typ == 1 ? zs : zr;
        p.width = static_cast<float>(l.w);
        p.direction = l.dir;
        d.paths.push_back(p);
    }
    all_ok = spline::write_sli(d, dir / (stem + kind_suffix(kind) + ".sli")) && all_ok;
    }
    return all_ok;
}

bool write_rails(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    { // 4.8 m of the bed, 3.8 m wide: broken stone, eight sleepers of concrete
        Canvas t(512, 512, {112, 106, 98});
        for (int y = 0; y < 512; ++y)
            for (int x = 0; x < 512; ++x) {
                const float s = vnoise(static_cast<float>(x) / 5.f, static_cast<float>(y) / 5.f, 103, 103, 71) - 0.5f;
                t.add(x, y, s * 62.f + (hash01(x, y, 72) - 0.5f) * 34.f);
            }
        for (int i = 0; i < 8; ++i)
            for (int y = i * 64 + 18; y < i * 64 + 46; ++y)
                for (int x = 82; x < 430; ++x) t.mix(x, y, {150, 144, 134}, 0.86f), t.add(x, y, (hash01(x / 2, y / 2, 73 + static_cast<unsigned>(i)) - 0.5f) * 14.f);
        for (const int c : {157, 355}) // rust by the rails
            for (int y = 0; y < 512; ++y)
                for (int x = c - 16; x < c + 16; ++x) t.mix(x, y, {112, 74, 52}, 0.30f);
        if (!t.save(dir / "texture" / "f4_via.bmp")) return false;
        Canvas r(32, 32, {128, 126, 124});
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                if (x < 8 || x >= 24) r.mix(x, y, {92, 66, 50}, 0.8f);
                r.add(x, y, (hash01(x, y, 75) - 0.5f) * 14.f);
            }
        if (!r.save(dir / "texture" / "f4_riel.bmp")) return false;
    }
    bool ok = true;
    for (const bool street : {false, true}) {
        spline::SplineDefinition d;
        d.textures = {"f4_via.bmp", "f4_riel.bmp"};
        d.texture_alpha = {0, 0};
        const auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
            d.profiles.push_back({{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
            d.profile_comments.emplace_back();
        };
        constexpr float v = 1.f / 4.8f;
        // (a street's asphalt is 0.10 over its spline's height, the ground's own at it)
        const float top = street ? 0.062f : 0.15f, low = street ? 0.03f : -0.01f;
        if (!street) {
            strip(0, -2.3f, -0.5f, 0.f, -1.7f, 0.f, 0.06f, v);
            strip(0, -1.7f, 0.f, 0.06f, 1.7f, 0.f, 0.94f, v);
            strip(0, 1.7f, 0.f, 0.94f, 2.3f, -0.5f, 1.f, v);
        }
        for (const float c : {-0.7525f, 0.7525f}) {
            const float w = street ? 0.06f : 0.036f;
            strip(1, c - w, low, 0.02f, c - w, top, 0.2f, 1.f);
            strip(1, c - w, top, 0.3f, c + w, top, 0.7f, 1.f);
            strip(1, c + w, top, 0.8f, c + w, low, 0.98f, 1.f);
        }
        spline::SliPath p;
        p.typ = 2;
        p.height = top;
        p.width = 2.6f;
        p.direction = 2;
        d.paths.push_back(p);
        ok = spline::write_sli(d, dir / (street ? "f4_tranvia.sli" : "f4_via.sli")) && ok;
    }
    return ok;
}

bool write_pillar_sco(const fs::path& dir) {
    write_concrete(dir / "texture");
    o3d::WritableMesh m;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f;
    mt.texture = "f4_hormigon.bmp";
    m.materials.push_back(mt);
    constexpr int N = 12;
    constexpr float r = 0.65f, down = 16.f;
    for (int i = 0; i <= N; ++i)
        for (int k = 0; k < 2; ++k) {
            const float a = static_cast<float>(i) * 6.2831853f / N;
            o3d::Vertex v{};
            v.position[0] = r * std::cos(a);
            v.position[1] = r * std::sin(a);
            v.position[2] = k ? 0.f : -down;
            v.normal[0] = std::cos(a);
            v.normal[1] = std::sin(a);
            v.uv[0] = static_cast<float>(i) / N;
            v.uv[1] = k ? 0.f : down * 0.25f;
            m.vertices.push_back(v);
        }
    for (std::uint32_t i = 0; i < N; ++i) {
        const std::uint32_t a = i * 2, b = a + 1, c = a + 2, d = a + 3;
        m.triangles.push_back({a, c, d, 0});
        m.triangles.push_back({a, d, b, 0});
    }
    return write_house_sco(dir, "pilar", std::move(m));
}

bool write_station_sco(const fs::path& dir, int dm) {
    write_concrete(dir / "texture");
    { // the sign's band, the roof, the glass
        Canvas s(512, 256, {232, 186, 36});
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 512; ++x)
                if (ink("METROBUS", (x - 130) / 252.0, (y - 14) / 36.0)) s.mix(x, y, {34, 34, 38}, 0.95f);
        s.rect(0, 64, 512, 128, {72, 76, 82});
        s.rect(0, 128, 512, 192, {150, 176, 186});
        for (int x = 0; x < 512; x += 128) s.rect(x, 128, x + 6, 192, {60, 64, 70});
        s.rect(0, 192, 512, 256, {214, 170, 44});
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 512; ++x) s.add(x, y, (hash01(x, y, 31) - 0.5f) * 8.f);
        if (!s.save(dir / "texture" / "f4_metrobus.bmp")) return false;
    }
    o3d::WritableMesh m;
    for (const char* t : {"f4_hormigon.bmp", "f4_metrobus.bmp"}) {
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = t;
        m.materials.push_back(mt);
    }
    // a box, its faces with the band v0..v1 of the picture across, once every ul metres along
    const auto box = [&](float x0, float y0, float z0, float x1, float y1, float z1, std::uint16_t mat, float v0, float v1, float ul) {
        const float c[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
        static const int f[6][4] = {{0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}, {4, 5, 6, 7}, {3, 2, 1, 0}};
        static const float nn[6][3] = {{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        for (int k = 0; k < 6; ++k) {
            const auto a = static_cast<std::uint32_t>(m.vertices.size());
            const float* p = c[f[k][0]];
            const float* q = c[f[k][1]];
            const float along = std::fabs(q[0] - p[0]) + std::fabs(q[1] - p[1]);
            for (int i = 0; i < 4; ++i) {
                o3d::Vertex v{};
                for (int j = 0; j < 3; ++j) v.position[j] = c[f[k][i]][j], v.normal[j] = nn[k][j];
                v.uv[0] = (i == 1 || i == 2) ? along / ul : 0.f;
                v.uv[1] = i >= 2 ? v0 : v1;
                m.vertices.push_back(v);
            }
            m.triangles.push_back({a, a + 1, a + 2, mat});
            m.triangles.push_back({a, a + 2, a + 3, mat});
        }
    };
    const float w = static_cast<float>(dm) * 0.1f, L = static_cast<float>(kStationLen) * 0.5f, top = static_cast<float>(kStationTop);
    box(0.25f, -L, -0.4f, w, L, top, 0, 0.f, 0.5f, 4.f);
    box(0.f, -L, -0.4f, 0.25f, L, top, 1, 0.77f, 0.98f, 4.f); // the yellow edge
    for (const float y : {-0.62f * L, -0.21f * L, 0.21f * L, 0.62f * L}) box(w - 0.42f, y - 0.09f, top, w - 0.24f, y + 0.09f, 2.75f, 1, 0.3f, 0.45f, 1.f);
    box(w - 0.36f, -0.62f * L, top + 0.35f, w - 0.31f, 0.62f * L, 2.3f, 1, 0.52f, 0.73f, 6.f); // glass at its back
    box(0.35f, -0.72f * L, 2.75f, w, 0.72f * L, 2.9f, 1, 0.3f, 0.45f, 4.f);
    box(0.30f, -0.72f * L, 2.7f, 0.36f, 0.72f * L, 3.05f, 1, 0.01f, 0.24f, 8.64f); // the name along the front
    box(0.5f, -0.72f * L - 0.05f, 2.7f, w, -0.72f * L, 3.05f, 1, 0.3f, 0.45f, 4.f);
    box(0.9f, -0.45f * L, top + 0.40f, 1.3f > w - 0.5f ? w - 0.5f : 1.3f, -0.05f * L, top + 0.46f, 1, 0.3f, 0.45f, 2.f); // a bench
    return write_house_sco(dir, "parada_metrobus_" + std::to_string(dm), std::move(m));
}

// ---- plazas ----

void place_materials(o3d::WritableMesh& m) {
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f;
    mt.texture = "f4_plaza.bmp";
    m.materials.push_back(mt);
}
void add_block(o3d::WritableMesh& m, V2d c, V2d d, double hl, double hw, double z0, double z1, int band) {
    const V2d l{-d.y, d.x};
    const V2d q[4] = {c - d * hl - l * hw, c + d * hl - l * hw, c + d * hl + l * hw, c - d * hl + l * hw};
    const V2d nn[4] = {{-l.x, -l.y}, d, l, {-d.x, -d.y}};
    const float v0 = (static_cast<float>(band) + 0.08f) / 8.f, v1 = (static_cast<float>(band) + 0.92f) / 8.f;
    const auto quad = [&](const V2d (&p)[4], const double (&z)[4], V2d n, float nz, double wide) {
        const auto a = static_cast<std::uint32_t>(m.vertices.size());
        for (int i = 0; i < 4; ++i) {
            o3d::Vertex v{};
            v.position[0] = static_cast<float>(p[i].x), v.position[1] = static_cast<float>(p[i].y), v.position[2] = static_cast<float>(z[i]);
            v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = nz;
            v.uv[0] = (i == 1 || i == 2) ? static_cast<float>(wide / 2.0) : 0.f;
            v.uv[1] = i >= 2 ? v0 : v1;
            m.vertices.push_back(v);
        }
        m.triangles.push_back({a, a + 1, a + 2, 0});
        m.triangles.push_back({a, a + 2, a + 3, 0});
    };
    for (int i = 0; i < 4; ++i) {
        const V2d a = q[i], b = q[(i + 1) % 4];
        quad({a, b, b, a}, {z0, z0, z1, z1}, nn[i], 0.f, len(b - a));
    }
    quad({q[0], q[1], q[2], q[3]}, {z1, z1, z1, z1}, {0, 0}, 1.f, 2 * hl);
}
bool write_place_scos(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    static const Rgb band[8] = {{186, 182, 174}, {104, 104, 108}, {214, 192, 146}, {196, 52, 40}, {44, 96, 176}, {236, 190, 46}, {140, 100, 64}, {222, 218, 208}};
    Canvas s(256, 256, {0, 0, 0});
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            const int b = y / 32;
            s.rect(x, y, x + 1, y + 1, band[b]);
            s.add(x, y, (hash01(x, y, 57) - 0.5f) * (b < 3 || b == 7 ? 22.f : b == 6 ? 26.f : 6.f));
        }
    if (!s.save(dir / "texture" / "f4_plaza.bmp")) return false;
    const V2d ex{1, 0}, ey{0, 1};
    bool ok = true;
    { // sand between boards, two swings, a slide
        o3d::WritableMesh m;
        place_materials(m);
        add_block(m, {0, 0}, ey, 4.9, 3.4, -0.6, 0.06, 2);
        for (const int i : {-1, 1}) {
            add_block(m, {i * 3.45, 0}, ey, 5.0, 0.06, -0.6, 0.24, 6);
            add_block(m, {0, i * 4.95}, ex, 3.5, 0.06, -0.6, 0.24, 6);
        }
        for (const double y : {-3.9, -1.0})
            for (const double x : {-0.7, 0.7}) add_block(m, {x, y}, ex, 0.05, 0.05, 0, 2.3, 4);
        for (const double y : {-3.9, -1.0}) add_block(m, {0, y}, ex, 0.75, 0.05, 2.2, 2.3, 4);
        add_block(m, {0, -2.45}, ey, 1.5, 0.05, 2.3, 2.4, 5);
        for (const double y : {-3.2, -1.7}) {
            add_block(m, {0, y}, ey, 0.25, 0.12, 0.5, 0.55, 3);
            for (const double o : {-0.22, 0.22}) add_block(m, {0, y + o}, ex, 0.015, 0.015, 0.55, 2.3, 1);
        }
        for (const double x : {-0.35, 0.35})
            for (const double y : {3.2, 4.0}) add_block(m, {x, y}, ex, 0.05, 0.05, 0, y > 3.5 ? 2.2 : 1.6, 3);
        add_block(m, {0, 3.6}, ey, 0.45, 0.4, 1.35, 1.42, 6);
        for (int i = 0; i < 8; ++i) add_block(m, {0, 3.1 - i * 0.3}, ey, 0.17, 0.3, 1.2 - i * 0.15, 1.3 - i * 0.15, 5);
        for (int i = 0; i < 4; ++i) add_block(m, {0, 4.15 + (3 - i) * 0.12}, ex, 0.3, 0.05, 0.28 + i * 0.3, 0.33 + i * 0.3, 1);
        ok = write_house_sco(dir, "juegos", std::move(m)) && ok;
    }
    {
        o3d::WritableMesh m;
        place_materials(m);
        add_block(m, {0, 0}, ey, 1.6, 1.6, -0.6, 0.2, 0);
        add_block(m, {0, 0}, ey, 1.2, 1.2, 0.2, 0.4, 0);
        add_block(m, {0, 0}, ey, 0.75, 0.75, 0.4, 2.2, 7);
        add_block(m, {0, 0}, ey, 0.85, 0.85, 2.2, 2.35, 0);
        for (int i = 0; i < 3; ++i) add_block(m, {0, 0}, ey, 0.42 - i * 0.08, 0.42 - i * 0.08, 2.35 + i * 1.3, 3.65 + i * 1.3, 1);
        ok = write_house_sco(dir, "monumento", std::move(m)) && ok;
    }
    { // light blue is not among the bands: blue, white, blue
        o3d::WritableMesh m;
        place_materials(m);
        add_block(m, {0, 0}, ey, 0.5, 0.5, -0.5, 0.35, 0);
        add_block(m, {0, 0}, ey, 0.045, 0.045, 0.35, 7.5, 7);
        for (int i = 0; i < 3; ++i) add_block(m, {0.75, 0}, ex, 0.7, 0.01, 6.3 + i * 0.35, 6.65 + i * 0.35, i == 1 ? 7 : 4);
        ok = write_house_sco(dir, "mastil", std::move(m)) && ok;
    }
    return ok;
}

// ---- houses ----

bool write_house_textures(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    static const Rgb wall[kFacades] = {{222, 214, 196}, {198, 186, 162}, {176, 104, 78},  {214, 212, 208},
                                       {204, 174, 138}, {166, 162, 156}, {226, 204, 160}, {186, 196, 200}};
    bool ok = true;
    for (int k = 0; k < kFacades; ++k) {
        constexpr int W = 1024, H = 512, B = 256; // 4 bays of 3.5 m; upper floor on top, ground floor below, 3 m each
        const Rgb c = wall[k];
        Canvas t(W, H, c);
        const unsigned s = static_cast<unsigned>(k * 97 + 5);
        const bool brick = k == 2;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float n = (vnoise(static_cast<float>(x) / 64.f, static_cast<float>(y) / 64.f, 16, 8, s) - 0.5f) * 14.f +
                          (hash01(x, y, s + 1) - 0.5f) * 9.f;
                if (brick) {
                    const int row = y / 6, bx = (x + (row & 1) * 9) / 18;
                    n += (hash01(bx, row, s + 2) - 0.5f) * 30.f;
                    if (y % 6 == 0 || (x + (row & 1) * 9) % 18 == 0) n += 26.f;
                }
                if (y >= H / 2) n -= 10.f * static_cast<float>(y - H / 2) / 256.f; // (dirt near the ground)
                t.add(x, y, n);
            }
        const Rgb dark{(c.r) * 0.72f, (c.g) * 0.72f, (c.b) * 0.72f}, lite{(std::min)(255.f, c.r * 1.12f), (std::min)(255.f, c.g * 1.12f), (std::min)(255.f, c.b * 1.12f)};
        t.rect(0, 0, W, 9, lite);
        t.rect(0, 9, W, 12, dark);
        t.rect(0, H / 2, W, H / 2 + 7, lite);
        t.rect(0, H / 2 + 7, W, H / 2 + 10, dark);
        t.rect(0, H - 34, W, H, {c.r * 0.6f, c.g * 0.6f, c.b * 0.6f}, 0.8f);
        auto window = [&](int x0, int y0, int x1, int y1, int id) {
            t.rect(x0 - 8, y0 - 8, x1 + 8, y1 + 8, lite);
            t.rect(x0 - 10, y1 + 8, x1 + 12, y1 + 13, dark);
            t.rect(x0, y0, x1, y1, {236, 236, 232});
            for (int half = 0; half < 2; ++half) {
                const int a = x0 + 5 + half * (x1 - x0) / 2, b = x0 + (half + 1) * (x1 - x0) / 2 - 3;
                for (int y = y0 + 5; y < y1 - 5; ++y)
                    for (int x = a; x < b; ++x) {
                        const float g = 46.f + 46.f * static_cast<float>(y1 - y) / static_cast<float>(y1 - y0) +
                                        ((x + y) % 97 < 14 ? 26.f : 0.f);
                        t.mix(x, y, {g * 0.86f, g * 0.98f, g * 1.12f}, 1.f);
                    }
            }
            // a roller blind part of the way down
            const int down = y0 + static_cast<int>(hash01(id, k, 77) * 0.7f * static_cast<float>(y1 - y0));
            for (int y = y0; y < down; ++y) t.rect(x0 + 2, y, x1 - 2, y + 1, (y % 7) < 2 ? Rgb{150, 146, 138} : Rgb{202, 198, 188});
            // the lintel's shade
            t.rect(x0, y0, x1, y0 + 6, {20, 20, 24}, 0.5f);
        };
        for (int b = 0; b < 4; ++b) {
            const int x = b * B;
            if (k % 3 == 1 && b % 2 == 0) {
                window(x + 58, 52, x + 198, 236, b); // a balcony door and its rail
                t.rect(x + 34, 160, x + 222, 166, {58, 58, 62});
                for (int q = x + 36; q < x + 222; q += 11) t.rect(q, 166, q + 3, 246, {58, 58, 62});
                t.rect(x + 26, 244, x + 230, 254, dark);
            } else {
                window(x + 72, 66, x + 184, 184, b);
            }
            const int y = H / 2;
            if (b == 0) { // the door
                t.rect(x + 82, y + 40, x + 170, H - 6, lite);
                t.rect(x + 92, y + 50, x + 160, H - 6, k % 2 ? Rgb{92, 62, 42} : Rgb{60, 74, 70});
                t.rect(x + 100, y + 60, x + 122, H - 100, {36, 40, 46});
                t.rect(x + 130, y + 60, x + 152, H - 100, {36, 40, 46});
            } else if (b == 2 && k % 2 == 0) { // a garage door
                t.rect(x + 22, y + 44, x + 234, H - 4, dark);
                for (int q = y + 50; q < H - 4; ++q) t.rect(x + 28, q, x + 228, q + 1, (q % 22) < 3 ? Rgb{112, 110, 106} : Rgb{170, 168, 160});
            } else if (b == 2) { // a shop
                t.rect(x + 14, y + 26, x + 242, y + 62, k == 5 ? Rgb{36, 82, 128} : k == 1 ? Rgb{150, 44, 40} : Rgb{38, 104, 70});
                t.rect(x + 14, y + 66, x + 242, H - 40, {34, 42, 50});
                for (int q = 0; q < 3; ++q) t.rect(x + 14 + q * 76, y + 66, x + 20 + q * 76, H - 40, {196, 196, 192});
            } else {
                window(x + 64, y + 70, x + 192, y + 180, b + 4);
                if (k % 2 == 0)
                    for (int q = x + 68; q < x + 190; q += 14) t.rect(q, y + 72, q + 3, y + 178, {52, 52, 54}); // bars
            }
        }
        ok = t.save(dir / ("f4_frente" + std::to_string(k + 1) + ".bmp")) && ok;
    }
    // the roofs: 16 swatches
    Canvas r(1024, 1024, {128, 128, 128});
    for (int i = 0; i < kRoofs; ++i) {
        const int ox = (i % 4) * 256, oy = (i / 4) * 256;
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 256; ++x) {
                float n = (vnoise(static_cast<float>(x) / 32.f, static_cast<float>(y) / 32.f, 8, 8, static_cast<unsigned>(i)) - 0.5f) * 26.f +
                          (hash01(x, y, static_cast<unsigned>(i + 40)) - 0.5f) * 14.f;
                if (i >= 4 && i <= 7) n += (y % 16 < 3 ? -26.f : 0.f) + (x % 12 < 2 ? -14.f : 0.f); // tiles
                else if (y % 85 < 2) n -= 18.f;                                                     // membrane joints
                float* p = r.at(ox + x, oy + y);
                p[0] = kRoofRgb[i].r + n;
                p[1] = kRoofRgb[i].g + n;
                p[2] = kRoofRgb[i].b + n;
            }
    }
    return r.save(dir / "f4_techos.bmp") && ok;
}

int nearest_roof(Rgb c) {
    int best = 0;
    float bd = 1e9f;
    for (int i = 0; i < kRoofs; ++i) {
        const float dr = c.r - kRoofRgb[i].r, dg = c.g - kRoofRgb[i].g, db = c.b - kRoofRgb[i].b;
        const float d = dr * dr + dg * dg + db * db;
        if (d < bd) bd = d, best = i;
    }
    return best;
}

void house_materials(o3d::WritableMesh& m) {
    for (int i = 0; i <= kFacades; ++i) {
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = i < kFacades ? "f4_frente" + std::to_string(i + 1) + ".bmp" : "f4_techos.bmp";
        m.materials.push_back(std::move(mt));
    }
}

void add_house(o3d::WritableMesh& m, const House& h) {
    std::vector<V2d> p;
    for (const auto& q : h.poly)
        if (p.empty() || len(q - p.back()) > 0.15) p.push_back(q);
    while (p.size() > 1 && len(p.front() - p.back()) < 0.15) p.pop_back();
    if (p.size() < 3) return;
    double area = 0;
    for (std::size_t i = 0; i < p.size(); ++i) area += cross(p[i], p[(i + 1) % p.size()]);
    int mask = h.plain_mask;
    if (area < 0) std::reverse(p.begin(), p.end()), mask = 0; // counter-clockwise
    if (std::fabs(area) < 8) return;
    const bool sorted_out = area > 0 && h.hidden.size() == p.size() && p.size() == h.poly.size(); // (wall for wall the same)
    const auto hidden = [&](std::size_t i) { return sorted_out ? h.hidden[i] : 0.f; };
    auto vert = [&](V2d q, double z, V2d n, double nz, double u, double v) {
        o3d::Vertex x{};
        x.position[0] = static_cast<float>(q.x);
        x.position[1] = static_cast<float>(q.y);
        x.position[2] = static_cast<float>(z);
        x.normal[0] = static_cast<float>(n.x);
        x.normal[1] = static_cast<float>(n.y);
        x.normal[2] = static_cast<float>(nz);
        x.uv[0] = static_cast<float>(u);
        x.uv[1] = static_cast<float>(v);
        m.vertices.push_back(x);
        return static_cast<std::uint32_t>(m.vertices.size() - 1);
    };
    auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, int mat) {
        m.triangles.push_back({a, b, c, static_cast<std::uint16_t>(mat)});
    };
    const double z0 = h.base, z1 = h.base + h.height;
    const int floors = (std::max)(1, h.floors);
    const double fh = h.height / floors;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double l = len(b - a);
        const V2d n = right_of(norm(b - a)); // (outwards for a counter-clockwise outline)
        const bool plain = (mask >> i) & 1 || l < 1.8;
        const int bays = (std::max)(1, static_cast<int>(l / 3.5 + 0.5));
        const double u0 = static_cast<double>((h.seed >> (i % 8)) % 4) * 0.25;
        const double ua = plain ? u0 + 0.01 : u0, ub = plain ? u0 + 0.045 : u0 + bays * 0.25;
        for (int f = 0; f < floors; ++f) {
            const double lo = z0 + fh * f, hi = z0 + fh * (f + 1);
            if (hi - z0 <= hidden(i) + 0.02) continue;
            const double vt = f == 0 ? 0.5 : 0.0, vb = f == 0 ? 0.999 : 0.5;
            const auto v0 = vert(a, lo, n, 0, ua, vb), v1 = vert(b, lo, n, 0, ub, vb);
            const auto v2 = vert(b, hi, n, 0, ub, vt + 0.002), v3 = vert(a, hi, n, 0, ua, vt + 0.002);
            tri(v0, v1, v2, h.facade);
            tri(v0, v2, v3, h.facade);
        }
        if (h.deep <= 0 || hidden(i) > 0) continue;
        // its plinth down into the ground, a wall of its own in the facade's dark foot: stretched down there, the
        // ground floor had its doors half buried
        const auto w0 = vert(a, z0 - h.deep, n, 0, ua, 0.998), w1 = vert(b, z0 - h.deep, n, 0, ub, 0.998);
        const auto w2 = vert(b, z0, n, 0, ub, 0.995), w3 = vert(a, z0, n, 0, ua, 0.995);
        tri(w0, w1, w2, h.facade);
        tri(w0, w2, w3, h.facade);
    }
    if (!h.roofed) return;
    const double ru = (h.roof % 4) * 0.25, rv = (h.roof / 4) * 0.25;
    V2d lo = p[0];
    for (const auto& q : p) lo.x = (std::min)(lo.x, q.x), lo.y = (std::min)(lo.y, q.y);
    double span = 1;
    for (const auto& q : p) span = (std::max)({span, q.x - lo.x, q.y - lo.y});
    const double k = 0.235 / (std::max)(span, 8.0);
    auto rvert = [&](V2d q, double z, V2d n, double nz) {
        return vert(q, z, n, nz, ru + 0.0075 + (q.x - lo.x) * k, rv + 0.0075 + (q.y - lo.y) * k);
    };
    if (h.gable && p.size() == 4) {
        // the ridge along the long side
        const bool along = len(p[1] - p[0]) >= len(p[2] - p[1]);
        const std::array<V2d, 4> q = along ? std::array<V2d, 4>{p[0], p[1], p[2], p[3]} : std::array<V2d, 4>{p[1], p[2], p[3], p[0]};
        const V2d r0 = (q[0] + q[3]) * 0.5, r1 = (q[1] + q[2]) * 0.5;
        const double w = len(q[3] - q[0]) * 0.5, rise = w * 0.55;
        const double nz = w / std::sqrt(w * w + rise * rise), nh = rise / std::sqrt(w * w + rise * rise);
        const V2d n0 = right_of(norm(q[1] - q[0])) * nh, n1 = right_of(norm(q[3] - q[2])) * nh;
        const auto a0 = rvert(q[0], z1, n0, nz), a1 = rvert(q[1], z1, n0, nz), a2 = rvert(r1, z1 + rise, n0, nz), a3 = rvert(r0, z1 + rise, n0, nz);
        tri(a0, a1, a2, kFacades);
        tri(a0, a2, a3, kFacades);
        const auto b0 = rvert(q[2], z1, n1, nz), b1 = rvert(q[3], z1, n1, nz), b2 = rvert(r0, z1 + rise, n1, nz), b3 = rvert(r1, z1 + rise, n1, nz);
        tri(b0, b1, b2, kFacades);
        tri(b0, b2, b3, kFacades);
        const V2d e1 = right_of(norm(q[2] - q[1])), e0 = right_of(norm(q[0] - q[3]));
        if (hidden(along ? 1 : 2) < 1e8f) // (the wall under it)
            tri(vert(q[1], z1, e1, 0, 0.01, 0.4), vert(q[2], z1, e1, 0, 0.03, 0.4), vert(r1, z1 + rise, e1, 0, 0.02, 0.1), h.facade);
        if (hidden(along ? 3 : 0) < 1e8f)
            tri(vert(q[3], z1, e0, 0, 0.01, 0.4), vert(q[0], z1, e0, 0, 0.03, 0.4), vert(r0, z1 + rise, e0, 0, 0.02, 0.1), h.facade);
        return;
    }
    // a flat roof (ear clipping) a little under a parapet's top
    std::vector<std::uint32_t> id;
    for (const auto& q : p) id.push_back(rvert(q, z1, {0, 0}, 1));
    std::vector<std::size_t> r(p.size());
    for (std::size_t i = 0; i < r.size(); ++i) r[i] = i;
    int guard = 0;
    while (r.size() > 2 && guard++ < 4000) {
        bool cut = false;
        for (std::size_t i = 0; i < r.size(); ++i) {
            const auto a = r[(i + r.size() - 1) % r.size()], b = r[i], c = r[(i + 1) % r.size()];
            if (cross(p[b] - p[a], p[c] - p[b]) <= 1e-9) {
                if (std::fabs(cross(p[b] - p[a], p[c] - p[b])) < 1e-9) { // (on a straight line)
                    r.erase(r.begin() + static_cast<std::ptrdiff_t>(i));
                    cut = true;
                    break;
                }
                continue;
            }
            bool in = false;
            for (const auto o : r) {
                if (o == a || o == b || o == c) continue;
                if (cross(p[b] - p[a], p[o] - p[a]) >= 0 && cross(p[c] - p[b], p[o] - p[b]) >= 0 && cross(p[a] - p[c], p[o] - p[c]) >= 0) {
                    in = true;
                    break;
                }
            }
            if (in) continue;
            tri(id[a], id[b], id[c], kFacades);
            r.erase(r.begin() + static_cast<std::ptrdiff_t>(i));
            cut = true;
            break;
        }
        if (!cut) break;
    }
}

bool write_house_sco(const fs::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs_height) {
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    mesh.z_up = true;
    // only the materials it uses
    std::vector<int> map(mesh.materials.size(), -1);
    std::vector<o3d::Material> used;
    for (auto& t : mesh.triangles) {
        int& k = map[t.material];
        if (k < 0) k = static_cast<int>(used.size()), used.push_back(mesh.materials[t.material]);
        t.material = static_cast<std::uint16_t>(k);
    }
    mesh.materials = std::move(used);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), mesh)) return false;
    // What a bus runs into is its walls alone. The flat faces (roofs, the ground of a lot) are laid along their diagonal by
    // openOMSI and stuck out over the street: the bus stopped at nothing there.
    o3d::WritableMesh walls;
    walls.z_up = true;
    std::vector<int> vmap(mesh.vertices.size(), -1);
    for (const auto& t : mesh.triangles) {
        const auto& a = mesh.vertices[t.i0].position;
        const auto& b = mesh.vertices[t.i1].position;
        const auto& c = mesh.vertices[t.i2].position;
        const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        if (nz * nz > 0.25 * (nx * nx + ny * ny + nz * nz)) continue;
        o3d::TriangleU32 w = t;
        w.material = 0;
        for (auto* i : {&w.i0, &w.i1, &w.i2}) {
            int& k = vmap[*i];
            if (k < 0) k = static_cast<int>(walls.vertices.size()), walls.vertices.push_back(mesh.vertices[*i]);
            *i = static_cast<std::uint32_t>(k);
        }
        walls.triangles.push_back(w);
    }
    if (!mesh.materials.empty()) walls.materials.push_back(mesh.materials.front());
    const bool has_walls = !walls.triangles.empty() && o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), walls);
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n";
    if (has_walls) o << "[collision_mesh]\n" << stem << "_c.o3d\n\n";
    o << "[mesh]\n"
      << stem << ".o3d\n\n[fixed]\n\n" << (abs_height ? "[absheight]\n\n" : "");
    return static_cast<bool>(o);
}

} // namespace omsi::routegen
