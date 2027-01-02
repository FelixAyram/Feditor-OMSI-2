#include "routegen/art.hpp"
#include "routegen/ground_art.hpp"
#include "routegen/signs.hpp"
#include "routegen/fronts.hpp"
#include "routegen/house_shapes.hpp"
#include "routegen/street_look.hpp"
#include "routegen/tall_fronts.hpp"

#include "routegen/spline_pack.hpp"

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <string>
#include <system_error>
#include <thread>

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
void asphalt(Canvas& c, double mx, double my, unsigned seed, int cracks = 3) {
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
    for (int k = 0; k < cracks; ++k) {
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
    static const std::uint8_t kN9[10][7] = {{14, 17, 17, 17, 17, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {14, 17, 1, 6, 1, 17, 14}, {2, 6, 10, 18, 31, 2, 2},
                                            {31, 16, 30, 1, 1, 17, 14}, {14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 4, 8, 8}, {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14}};
    static const std::uint8_t kW[7] = {17, 17, 17, 21, 21, 27, 17};
    if (c >= '0' && c <= '9') return kN9[c - '0'];
    if (c == 'W') return kW;
    static const std::uint8_t kB[7] = {30, 17, 17, 30, 17, 17, 30}, kU[7] = {17, 17, 17, 17, 17, 17, 14}, kS[7] = {15, 16, 16, 14, 1, 1, 30},
                              kO[7] = {14, 17, 17, 17, 17, 17, 14}, kL[7] = {16, 16, 16, 16, 16, 16, 31}, kM[7] = {17, 27, 21, 21, 17, 17, 17},
                              kE[7] = {31, 16, 16, 30, 16, 16, 31}, kT[7] = {31, 4, 4, 4, 4, 4, 4}, kR[7] = {30, 17, 17, 30, 20, 18, 17},
                              kP[7] = {30, 17, 17, 30, 16, 16, 16}, kA[7] = {14, 17, 17, 31, 17, 17, 17}, kN[7] = {17, 25, 25, 21, 19, 19, 17},
                              kI[7] = {14, 4, 4, 4, 4, 4, 14}, kY[7] = {17, 17, 10, 4, 4, 4, 4}, kD[7] = {30, 17, 17, 17, 17, 17, 30}, kH[7] = {17, 17, 17, 31, 17, 17, 17};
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
        case 'P': return kP;
        case 'A': return kA;
        case 'N': return kN;
        case 'I': return kI;
        case 'Y': return kY;
        case 'D': return kD;
        case 'H': return kH;
        default: return nullptr;
    }
}
// is there ink at u (0..1 across the word, from its left), v (0..1 down from its top)?
bool ink(std::string_view word, double u, double v) {
    const double n = static_cast<double>(word.size()) * 6 - 1, x = u * n, y = v * 7;
    if (x < 0 || y < 0 || x >= n || y >= 7) return false;
    const auto i = static_cast<std::size_t>(x / 6);
    const int cx = static_cast<int>(x - static_cast<double>(i) * 6);
    if (const auto brush = road_strokes(word[i]); !brush.empty()) // (street_look.hpp)
        return std::any_of(brush.begin(), brush.end(), [&](const BrushStroke& s) { return seg_dist({(x - static_cast<double>(i) * 6) * 2, y / 0.7 * 1.3}, {s.x0, s.y0 * 1.3}, {s.x1, s.y1 * 1.3}) < 0.55; }); // (they are drawn out along the street)
    const auto* g = glyph(word[i]);
    return g && cx < 5 && (g[static_cast<int>(y)] >> (4 - cx) & 1);
}

} // namespace
bool word_ink(std::string_view word, double u, double v) { return ink(word, u, v); }
namespace {
const Rgb kRoofRgb[kRoofs]
 = {{196, 194, 188}, {152, 148, 142}, {112, 110, 108}, {74, 74, 78},  {176, 92, 66},  {146, 76, 58},
                              {120, 66, 54},   {204, 150, 112}, {226, 224, 218}, {132, 142, 150}, {96, 112, 124}, {158, 138, 112},
                              {186, 172, 148}, {110, 92, 78},   {92, 104, 88},   {168, 120, 100}};

} // namespace

namespace {
std::uint16_t to565(const float* c) {
    const auto q = [](float v, int n) { return static_cast<int>(std::lround((std::clamp)(v, 0.f, 255.f) * static_cast<float>(n) / 255.f)); };
    return static_cast<std::uint16_t>(q(c[2], 31) << 11 | q(c[1], 63) << 5 | q(c[0], 31));
}
void from565(std::uint16_t v, float* c) {
    c[2] = static_cast<float>(v >> 11) * 255.f / 31.f, c[1] = static_cast<float>(v >> 5 & 63) * 255.f / 63.f, c[0] = static_cast<float>(v & 31) * 255.f / 31.f;
}
// 4 x 4 points (bgr) as a DXT1 block: its two colours at the ends of their main axis
void dxt1(const float (&b)[16][3], std::uint8_t* o) {
    float mid[3]{}, cov[6]{};
    if (std::all_of(std::begin(b), std::end(b), [&](const auto& p) { return p[0] == b[0][0] && p[1] == b[0][1] && p[2] == b[0][2]; })) { // (nearly all of a sheet at night)
        const std::uint16_t e = to565(b[0]);
        o[0] = o[2] = static_cast<std::uint8_t>(e), o[1] = o[3] = static_cast<std::uint8_t>(e >> 8), o[4] = o[5] = o[6] = o[7] = 0;
        return;
    }
    for (const auto& p : b)
        for (int k = 0; k < 3; ++k) mid[k] += p[k] / 16.f;
    for (const auto& p : b) {
        const float d[3] = {p[0] - mid[0], p[1] - mid[1], p[2] - mid[2]};
        cov[0] += d[0] * d[0], cov[1] += d[0] * d[1], cov[2] += d[0] * d[2], cov[3] += d[1] * d[1], cov[4] += d[1] * d[2], cov[5] += d[2] * d[2];
    }
    float a[3] = {1, 1, 1};
    for (int i = 0; i < 4; ++i) {
        const float v[3] = {cov[0] * a[0] + cov[1] * a[1] + cov[2] * a[2], cov[1] * a[0] + cov[3] * a[1] + cov[4] * a[2], cov[2] * a[0] + cov[4] * a[1] + cov[5] * a[2]};
        const float n = (std::max)({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
        if (n < 1e-4f) break;
        for (int k = 0; k < 3; ++k) a[k] = v[k] / n;
    }
    const float l2 = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
    float lo = 1e9f, hi = -1e9f;
    for (const auto& p : b) {
        const float t = ((p[0] - mid[0]) * a[0] + (p[1] - mid[1]) * a[1] + (p[2] - mid[2]) * a[2]) / l2;
        lo = (std::min)(lo, t), hi = (std::max)(hi, t);
    }
    const float in = (hi - lo) / 32.f; // (the ends a little inside: less error over the block)
    float c[4][3];
    for (int k = 0; k < 3; ++k) c[0][k] = mid[k] + a[k] * (hi - in), c[1][k] = mid[k] + a[k] * (lo + in);
    std::uint16_t e0 = to565(c[0]), e1 = to565(c[1]);
    if (e0 < e1) std::swap(e0, e1);
    from565(e0, c[0]), from565(e1, c[1]);
    for (int k = 0; k < 3; ++k) c[2][k] = (2 * c[0][k] + c[1][k]) / 3.f, c[3][k] = (c[0][k] + 2 * c[1][k]) / 3.f;
    std::uint32_t bits = 0;
    if (e0 != e1) // (the same: three colours and a hole, all of them the first)
        for (int i = 0; i < 16; ++i) {
            int best = 0;
            float least = 1e9f;
            for (int q = 0; q < 4; ++q) {
                const float x = b[i][0] - c[q][0], y = b[i][1] - c[q][1], z = b[i][2] - c[q][2];
                if (const float d = x * x + y * y + z * z; d < least) least = d, best = q;
            }
            bits |= static_cast<std::uint32_t>(best) << (2 * i);
        }
    o[0] = static_cast<std::uint8_t>(e0), o[1] = static_cast<std::uint8_t>(e0 >> 8), o[2] = static_cast<std::uint8_t>(e1), o[3] = static_cast<std::uint8_t>(e1 >> 8);
    for (int i = 0; i < 4; ++i) o[4 + i] = static_cast<std::uint8_t>(bits >> (8 * i));
}
Image picture_of(const Canvas& c) {
    Image im;
    im.w = c.w, im.h = c.h;
    im.bgr.resize(c.px.size());
    for (std::size_t i = 0; i + 2 < c.px.size(); i += 3)
        for (std::size_t k = 0; k < 3; ++k) im.bgr[i + k] = static_cast<std::uint8_t>((std::clamp)(c.px[i + 2 - k], 0.f, 255.f));
    return im;
}
} // namespace

bool save_dds(const fs::path& p, const Image& im) {
    if (!im.ok() || (im.w & (im.w - 1)) || (im.h & (im.h - 1)) || im.w < 4 || im.h < 4) return false;
    int levels = 1;
    while ((im.w | im.h) >> levels) ++levels;
    std::uint32_t h[32]{};
    h[0] = 0x20534444, h[1] = 124, h[2] = 0xA1007; // caps, height, width, pixel format, mipmaps, size
    h[3] = static_cast<std::uint32_t>(im.h), h[4] = static_cast<std::uint32_t>(im.w);
    const auto blocks = [](int size) { return (std::max)(1, size / 4 + (size % 4 != 0)); };
    h[5] = static_cast<std::uint32_t>(blocks(im.w) * blocks(im.h) * 8), h[7] = static_cast<std::uint32_t>(levels);
    h[19] = 32, h[20] = 4, h[21] = 0x31545844; // "DXT1"
    h[27] = 0x401008;
    std::vector<std::uint8_t> out;
    std::vector<std::uint8_t> f = im.bgr;
    for (int w = im.w, hh = im.h;;) {
        const auto at = out.size();
        const int bw = blocks(w), bh = blocks(hh);
        out.resize(at + static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh) * 8);
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                float b[16][3];
                for (int i = 0; i < 16; ++i) {
                    const int X = (std::min)(x * 4 + i % 4, w - 1), Y = (std::min)(y * 4 + i / 4, hh - 1);
                    for (std::size_t c = 0; c < 3; ++c) b[i][c] = f[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(X)) * 3 + c];
                }
                dxt1(b, &out[at + (static_cast<std::size_t>(y) * static_cast<std::size_t>(bw) + static_cast<std::size_t>(x)) * 8]);
            }
        if (w == 1 && hh == 1) break;
        const int nw = (std::max)(1, w / 2), nh = (std::max)(1, hh / 2);
        std::vector<std::uint8_t> g(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 3);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x)
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto px = [&](int X, int Y) -> int { return f[(static_cast<std::size_t>((std::min)(Y, hh - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(X, w - 1))) * 3 + k]; };
                    g[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 3 + k] =
                        static_cast<std::uint8_t>((px(2 * x, 2 * y) + px(2 * x + 1, 2 * y) + px(2 * x, 2 * y + 1) + px(2 * x + 1, 2 * y + 1) + 2) / 4);
                }
        f.swap(g), w = nw, hh = nh;
    }
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(h), sizeof(h));
    o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(o);
}

std::string road_tile(int tone) { return tone ? "f4_asfalto_" + std::to_string(tone) + ".dds" : "f4_asfalto.bmp"; }
std::string side_tile(int walk) { return walk ? "f4_vereda_" + std::to_string(walk) + ".dds" : "f4_vereda.bmp"; }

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
namespace {
Image decode_image(const fs::path* file, const std::vector<std::uint8_t>* bytes) {
    Image im;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        IWICStream* s = nullptr;
        IWICBitmapDecoder* d = nullptr;
        if (file) {
            (void)f->CreateDecoderFromFilename(file->c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d);
        } else if (bytes && !bytes->empty() && SUCCEEDED(f->CreateStream(&s)) &&
                   SUCCEEDED(s->InitializeFromMemory(const_cast<BYTE*>(bytes->data()), static_cast<DWORD>(bytes->size())))) {
            (void)f->CreateDecoderFromStream(s, nullptr, WICDecodeMetadataCacheOnDemand, &d);
        }
        if (d) {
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
        if (s) s->Release();
        f->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return im;
}
} // namespace
Image load_image(const fs::path& p) { return decode_image(&p, nullptr); }
Image load_image(const std::vector<std::uint8_t>& bytes) { return decode_image(nullptr, &bytes); }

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
        const bool ag = ln[q].dir == 1;
        const int from_kerb = ag == left_hand ? c.fwd + c.back - i : i + 1; // (1: the kerb's own)
        ++i;
        out[q] = c.bus_lane ? 2 : from_kerb == (ag ? c.bus_b : c.bus_f) ? 1 : 0;
    }
    return out;
}

std::vector<SliLane> lanes_of(const RoadClass& c, bool left_hand) {
    std::vector<SliLane> v;
    if (c.foot) return {{1, 0.0, (std::min)(4.0, c.road_half() * 1.4), 2}};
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

// A photographed tile's colour on this map: about as light as the photo has that street (trust: how far it goes by it), the hue its own
Rgb own_colour(Rgb tile, Rgb seen, float trust) {
    const float a = (std::max)(1.f, (tile.r + tile.g + tile.b) / 3.f), b = (std::max)(1.f, (seen.r + seen.g + seen.b) / 3.f), l = a + (b - a) * trust;
    const auto mix = [&](float t, float s) { return l * (t / a * 0.8f + s / b * 0.2f); };
    return {mix(tile.r, seen.r), mix(tile.g, seen.g), mix(tile.b, seen.b)};
}
// A tile over the whole canvas, mx x my metres of it, a whole number of times along the street (and across, where `both`). False: it has none.
bool lay(Canvas& c, const StreetStyle* st, const StreetTile& t, double mx, double my, Rgb seen, float trust, bool both = false) {
    if (!st || !t.ok()) return false;
    const auto p = st->picture(t, (std::max)(c.w / mx, c.h / my));
    if (!p) return false;
    const Image& im = p->im;
    const double ky = im.h * (std::max)(1.0, std::round(my / t.metres)) / my, kx = both ? im.w * (std::max)(1.0, std::round(mx * ky / im.w)) / mx : ky; // (its points a metre)
    const Rgb col = own_colour(p->mean, seen, trust);
    const float f[3] = {col.b / (std::max)(p->mean.b, 1.f), col.g / (std::max)(p->mean.g, 1.f), col.r / (std::max)(p->mean.r, 1.f)};
    const auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    for (int y = 0; y < c.h; ++y) {
        const double fy = (y + 0.5) / c.h * my * ky - 0.5, y0 = std::floor(fy);
        const float b = static_cast<float>(fy - y0);
        const auto row = [&](int q) { return &im.bgr[static_cast<std::size_t>(wrap(q, im.h)) * static_cast<std::size_t>(im.w) * 3]; };
        const std::uint8_t *r0 = row(static_cast<int>(y0)), *r1 = row(static_cast<int>(y0) + 1);
        for (int x = 0; x < c.w; ++x) {
            const double fx = (x + 0.5) / c.w * mx * kx - 0.5, x0 = std::floor(fx);
            const float a = static_cast<float>(fx - x0);
            const auto i = static_cast<std::size_t>(wrap(static_cast<int>(x0), im.w)) * 3, j = static_cast<std::size_t>(wrap(static_cast<int>(x0) + 1, im.w)) * 3;
            float* o = c.at(x, y);
            for (std::size_t k = 0; k < 3; ++k) {
                const float up = static_cast<float>(r0[i + k]) * (1 - a) + static_cast<float>(r0[j + k]) * a, down = static_cast<float>(r1[i + k]) * (1 - a) + static_cast<float>(r1[j + k]) * a;
                o[2 - k] = (up * (1 - b) + down * b) * f[k];
            }
        }
    }
    return true;
}
// A cover or a drain, its middle at cx, cy (metres from the canvas' corner), as wide as its tile says
void stamp(Canvas& c, const StreetStyle* st, const StreetTile& t, double mx, double my, double cx, double cy) {
    if (!st || !t.ok()) return;
    const double px = c.w / mx, py = c.h / my, half = t.metres * 0.5;
    const auto p = st->picture(t, (std::max)(px, py));
    if (!p) return;
    const Image& im = p->im;
    for (int y = static_cast<int>((cy - half) * py); y < static_cast<int>((cy + half) * py); ++y)
        for (int x = static_cast<int>((cx - half) * px); x < static_cast<int>((cx + half) * px); ++x) {
            const double u = ((x + 0.5) / px - cx) / t.metres, v = ((y + 0.5) / py - cy) / t.metres; // -0.5..0.5
            const double edge = t.round ? 0.49 - std::sqrt(u * u + v * v) : 0.5 - (std::max)(std::fabs(u), std::fabs(v));
            if (edge <= 0) continue;
            Rgb q = im.at(static_cast<int>((u + 0.5) * im.w), static_cast<int>((v + 0.5) * im.h));
            q = {q.r * 0.8f, q.g * 0.8f, q.b * 0.8f}; // (iron: darker than its picture beside the asphalt)
            c.mix(x, ((y % c.h) + c.h) % c.h, q, static_cast<float>((std::min)(1.0, edge * t.metres * px)) * 0.95f);
        }
}

// one of the asphalts (kTones) over a canvas of its colour; it repeats along the street. photo: over a photographed one, only what
// must not come back every few metres: its cracks, patches and stains
void surface(Canvas& c, double mx, double my, int tone, unsigned seed, bool photo = false) {
    const auto M = [&](double m, bool across) { return static_cast<int>(std::lround(m * (across ? c.w / mx : c.h / my))); };
    const float W = static_cast<float>(c.w), H = static_cast<float>(c.h);
    const auto wrap = [&](int y) { return ((y % c.h) + c.h) % c.h; };
    // (laid over and over on a crossing: a patch or a crack that comes back every 6 m is all one sees of it)
    const bool tiled = (std::max)(mx, my) < 8;
    // a crack: a line that wanders, thin, now and then with a branch
    const auto crack = [&](float x, float y, float a, double metres, int k, float dark, double wide, bool branch) {
        if (tiled) return;
        const float px = W / static_cast<float>(mx), py = H / static_cast<float>(my), st = 0.012f;
        for (int i = 0; i < static_cast<int>(metres / st); ++i) {
            a += (hash01(i / 6, k, seed + 5) - 0.5f) * 0.34f;
            x += std::cos(a) * st * px, y += std::sin(a) * st * py;
            const int w = (std::max)(1, static_cast<int>(wide * px)), h = (std::max)(1, static_cast<int>(wide * py));
            for (int d = 0; d < w; ++d)
                for (int e = 0; e < h; ++e) c.mix(static_cast<int>(x) + d, wrap(static_cast<int>(y) + e), {44, 43, 43}, dark);
            if (branch && i % 90 == 60) {
                float bx = x, by = y, ba = a + (hash01(i, k, seed + 6) > 0.5f ? 1.1f : -1.1f);
                for (int j = 0; j < 50; ++j) {
                    ba += (hash01(j / 5, i + k, seed + 7) - 0.5f) * 0.5f;
                    bx += std::cos(ba) * st * px, by += std::sin(ba) * st * py;
                    c.mix(static_cast<int>(bx), wrap(static_cast<int>(by)), {52, 51, 50}, dark * 0.8f);
                }
            }
        }
    };
    if (tone == 4) {
        if (!photo) slabs(c, mx, my, 4, false, seed);
        return;
    }
    if (!photo) asphalt(c, mx, my, seed, tone == 1 ? 0 : 1);
    const int area = (std::max)(1, static_cast<int>(mx * my / 12));
    const auto blotches = [&](float amount, double size, unsigned s) { // large soft stains
        const int gx = (std::max)(1, static_cast<int>(mx / size)), gy = (std::max)(1, static_cast<int>(my / size));
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < c.w; ++x) {
                const float n = vnoise(static_cast<float>(x) / W * static_cast<float>(gx), static_cast<float>(y) / H * static_cast<float>(gy), gx, gy, s);
                c.add(x, y, (n - 0.5f) * amount * (tiled ? 0.35f : 1.f));
            }
    };
    if (tone == 0) { // (only over a photographed one)
        blotches(9.f, 3.4, seed + 12);
        crack(hash01(1, 1, seed) * W, hash01(1, 2, seed) * H, 1.2f + hash01(1, 3, seed), 3.0, 1, 0.4f, 0.012, true);
        return;
    }
    if (tone == 1) { // rolled lately: even, the seam of the two passes just seen
        for (int y = 0; y < c.h; ++y) c.mix(c.w / 2 + static_cast<int>(2 * vnoise(0.5f, static_cast<float>(y) / 24.f, 1, (std::max)(1, c.h / 24), seed)), y, {40, 40, 42}, 0.35f);
        return;
    }
    if (tone == 2) { // the stones come through, a net of fine cracks
        for (int y = 0; y < c.h && !photo; ++y)
            for (int x = 0; x < c.w; ++x)
                if (const float n = hash01(x / 2, y / 2, seed + 21); n > 0.955f) c.add(x, y, n > 0.985f ? 24.f : -14.f);
        blotches(photo ? 11.f : 18.f, 3.0, seed + 22);
        for (int k = 0; k < area; ++k) crack(hash01(k, 1, seed) * W, hash01(k, 2, seed) * H, hash01(k, 3, seed) * 6.28f, 1.2 + 2.2 * hash01(k, 4, seed), k, 0.42f, 0.008, true);
        return;
    }
    if (tone == 3) { // dug up and filled again: patches with tarred edges, cracks sealed with tar
        blotches(16.f, 2.2, seed + 31);
        for (int k = 0; k < (std::max)(3, area * 2 / 3) && !tiled; ++k) {
            const bool trench = my > 8 && hash01(k, 11, seed) > 0.7f; // (a trench runs right across)
            const int w = trench ? c.w : M(0.8 + 1.8 * hash01(k, 12, seed), true), h = M(trench ? 0.7 : 0.8 + 2.4 * hash01(k, 13, seed), false);
            const int x0 = trench ? 0 : static_cast<int>(hash01(k, 14, seed) * (W - static_cast<float>(w))), y0 = static_cast<int>(hash01(k, 15, seed) * H);
            const float tone_of = (hash01(k, 16, seed) - 0.58f) * 34.f;
            const int ex = (std::max)(1, M(0.03, true)), ey = (std::max)(1, M(0.03, false));
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const int X = x0 + x, Y = wrap(y0 + y);
                    if (X < 0 || X >= c.w) continue;
                    c.add(X, Y, tone_of + (hash01(X, Y, seed + 33) - 0.5f) * 12.f);
                    if (y < ey || y >= h - ey || (!trench && (x < ex || x >= w - ex))) c.mix(X, Y, {42, 42, 43}, 0.55f);
                }
        }
        for (int k = 0; k < area; ++k) crack(hash01(k, 1, seed) * W, hash01(k, 2, seed) * H, hash01(k, 3, seed) * 6.28f, 1.5 + 3 * hash01(k, 4, seed), k, k % 2 ? 0.7f : 0.45f, k % 2 ? 0.03 : 0.01, k % 2 == 0);
        return;
    }
    if (tone == 5) { // years of dust and oil
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < c.w; ++x) {
                const int gx = (std::max)(1, static_cast<int>(mx / 1.1)), gy = (std::max)(1, static_cast<int>(my / 1.1));
                const float n = vnoise(static_cast<float>(x) / W * static_cast<float>(gx), static_cast<float>(y) / H * static_cast<float>(gy), gx, gy, seed + 41);
                c.mix(x, y, {128, 114, 94}, (std::clamp)(n - 0.45f, 0.f, 0.5f) * (photo ? 0.4f : 0.7f));
            }
        blotches(20.f, 2.6, seed + 42);
        for (int k = 0; k < (std::max)(1, area / 2); ++k) crack(hash01(k, 1, seed) * W, hash01(k, 2, seed) * H, hash01(k, 3, seed) * 6.28f, 2 + 2 * hash01(k, 4, seed), k, 0.45f, 0.012, true);
    }
}

// one of the sidewalks (kWalks), 3.2 x 3.2 m of it
Canvas pavement(int walk, Rgb col) {
    constexpr int N = 512; // 160 points a metre
    Canvas s(N, N, col);
    // how far to the nearest joint of a grid of tiles; every other row half a tile aside where `bond`
    const auto tile = [](int x, int y, int tw, int th, bool bond, int& cx, int& cy) {
        cy = y / th;
        const int X = (x + (bond && cy % 2 ? tw / 2 : 0)) % N;
        cx = X / tw;
        return (std::min)({X % tw, tw - 1 - X % tw, y % th, th - 1 - y % th});
    };
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            float n = (vnoise(static_cast<float>(x) / 85.33f, static_cast<float>(y) / 85.33f, 6, 6, 60 + static_cast<unsigned>(walk)) - 0.5f) * 18.f;
            n += (hash01(x, y, 4) - 0.5f) * 13.f;
            int cx = 0, cy = 0;
            if (walk == 1) { // ribbed tiles of 20 cm, five ribs each, every other one turned
                const int d = tile(x, y, 32, 32, false, cx, cy);
                n += (hash01(cx, cy, 3) - 0.5f) * 20.f;
                const int r = ((cx + cy) % 2 ? x : y) % 32 * 5 % 32;
                n += d < 1 ? -34.f : r < 7 ? -13.f : r < 13 ? 5.f : 0.f;
            } else if (walk == 2) { // sixty-four little squares to a tile of 40 cm
                const int d = tile(x, y, 64, 64, false, cx, cy);
                n += (hash01(cx, cy, 3) - 0.5f) * 17.f;
                n += d < 1 ? -34.f : x % 8 == 0 || y % 8 == 0 ? -15.f : 0.f;
                if (hash01(cx, cy, 9) > 0.95f) n -= 16.f; // (one that was replaced)
            } else if (walk == 3) { // cement, floated, a joint every 1.6 m
                const int d = tile(x, y, 256, 256, false, cx, cy);
                n += (vnoise(static_cast<float>(x) / 32.f, static_cast<float>(y) / 8.f, 16, 64, 66) - 0.5f) * 12.f + (hash01(cx, cy, 3) - 0.5f) * 10.f;
                if (d < 2) n -= 40.f;
            } else if (walk == 4) { // paving stones of 20 x 10 cm in running bond
                const int d = tile(x, y, 32, 16, true, cx, cy);
                n += (hash01(cx, cy, 3) - 0.5f) * 36.f;
                n += d < 1 ? -42.f : d < 2 ? -9.f : 0.f;
            } else { // slabs of 80 x 40 cm
                const int d = tile(x, y, 128, 64, true, cx, cy);
                n += (hash01(cx, cy, 3) - 0.5f) * 24.f + (vnoise(static_cast<float>(x) / 16.f, static_cast<float>(y) / 16.f, 32, 32, 67) - 0.5f) * 9.f;
                n += d < 2 ? -38.f : d < 4 ? 5.f : 0.f;
            }
            s.add(x, y, n);
        }
    return s;
}

// The ground's other kinds, 6 m of each: grass gone dry, a car park, a flower bed, a square's path of brick dust,
// a wood's floor, stones, sand, wet sand.
Canvas ground_kind(int kind) {
    constexpr int N = 512;
    Canvas c(N, N, kind == 0 ? Rgb{160, 146, 98} : kind == 1 ? Rgb{104, 103, 101} : kind == 2 ? Rgb{84, 72, 54} : kind == 3 ? Rgb{176, 142, 112} : kind == 4 ? Rgb{104, 96, 70} : kind == 5 ? Rgb{134, 130, 123} : kind == 6 ? Rgb{208, 188, 152} : Rgb{150, 131, 103});
    const unsigned s = 300 + static_cast<unsigned>(kind) * 10;
    if (kind == 1) { // old asphalt with the oil of the cars
        surface(c, 6, 6, 2, s);
        for (int k = 0; k < 7; ++k) {
            const int x = static_cast<int>(hash01(k, 1, s) * N), y = static_cast<int>(hash01(k, 2, s) * N), r = 14 + static_cast<int>(hash01(k, 3, s) * 26);
            for (int b = -r; b <= r; ++b)
                for (int a = -r; a <= r; ++a)
                    if (const float d = std::sqrt(static_cast<float>(a * a + b * b)) / static_cast<float>(r); d < 1) c.mix((x + a + N) % N, (y + b + N) % N, {58, 56, 54}, (1 - d) * 0.5f);
        }
        return c;
    }
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const float X = static_cast<float>(x), Y = static_cast<float>(y);
            const float big = vnoise(X / 102.4f, Y / 102.4f, 5, 5, s) - 0.5f, mid = vnoise(X / 16.f, Y / 16.f, 32, 32, s + 1) - 0.5f, dot_ = hash01(x, y, s + 2) - 0.5f;
            if (kind == 0) { // blades: short strokes, straw among green
                const float blade = vnoise(X / 2.f, Y / 8.f, 256, 64, s + 3) - 0.5f + (vnoise(X / 7.f + Y / 16.f, Y / 2.f, 1 << 20, 256, s + 4) - 0.5f) * 0.5f;
                c.add(x, y, big * 22 + mid * 20 + blade * 52 + dot_ * 14);
                c.mix(x, y, {104, 116, 62}, (std::clamp)(big + mid * 0.8f + 0.18f, 0.f, 0.6f));
            } else if (kind == 2) { // earth, leaves, plants in tufts
                c.add(x, y, mid * 26 + dot_ * 26);
                const float tuft = vnoise(X / 21.33f, Y / 21.33f, 24, 24, s + 5) + (vnoise(X / 4.f, Y / 4.f, 128, 128, s + 6) - 0.5f) * 0.7f;
                if (tuft > 0.52f) {
                    const float l = hash01(x / 3, y / 3, s + 7);
                    c.mix(x, y, {52 + 40 * l, 78 + 44 * l, 38 + 24 * l}, (std::min)(1.f, (tuft - 0.52f) * 5));
                }
                if (hash01(x / 4, y / 4, s + 8) > 0.988f) c.mix(x, y, hash01(x / 4, y / 4, s + 9) > 0.5f ? Rgb{206, 72, 74} : Rgb{222, 196, 92}, 0.8f);
            } else if (kind == 4) { // fallen leaves and needles, each a few dots, moss here and there
                c.add(x, y, big * 20 + mid * 18 + dot_ * 16);
                const int row = y / 5, lx = (x + (row % 2) * 4) % N / 8;
                const float leaf = hash01(lx, row, s + 3), l = hash01(lx, row, s + 4);
                if (leaf > 0.42f) c.mix(x, y, {104 + 56 * l, 86 + 42 * l, 54 + 26 * l}, 0.25f + 0.3f * vnoise(X / 4.f, Y / 4.f, 128, 128, s + 5));
                if (vnoise(X / 2.f + Y / 8.f, Y / 2.f, 1 << 20, 256, s + 6) > 0.86f) c.add(x, y, -24); // (twigs)
                c.mix(x, y, {74, 90, 48}, (std::clamp)((vnoise(X / 32.f, Y / 32.f, 16, 16, s + 7) - 0.48f) * 2.2f, 0.f, 0.6f));
            } else if (kind == 5) { // stones of a hand's width, dark between them
                float near_ = 9, next = 9, one = 0;
                const int cx = x / 32, cy = y / 32;
                for (int b = -1; b <= 1; ++b)
                    for (int a = -1; a <= 1; ++a) {
                        const int gx = (cx + a + N / 32) % (N / 32), gy = (cy + b + N / 32) % (N / 32);
                        const float ox = static_cast<float>(cx + a) + 0.15f + 0.7f * hash01(gx, gy, s + 3) - X / 32.f, oy = static_cast<float>(cy + b) + 0.15f + 0.7f * hash01(gx, gy, s + 4) - Y / 32.f;
                        const float d = std::sqrt(ox * ox + oy * oy);
                        if (d < near_) next = near_, near_ = d, one = hash01(gx, gy, s + 5);
                        else if (d < next) next = d;
                    }
                c.add(x, y, (one - 0.5f) * 46 + mid * 12 + dot_ * 16 + (std::clamp)((next - near_) * 4.f - 1.f, -1.f, 0.f) * 58 + (0.4f - near_) * 26);
            } else if (kind == 6) { // dry sand: grains, footprints worn soft, a shell now and then
                c.add(x, y, big * 12 + mid * 10 + dot_ * 17 + (vnoise(X / 8.f, Y / 8.f, 64, 64, s + 3) - 0.5f) * 13);
                if (hash01(x / 2, y / 2, s + 4) > 0.9975f) c.add(x, y, hash01(x / 2, y / 2, s + 5) > 0.5f ? 30.f : -46.f);
            } else if (kind == 7) { // wet: smooth, the marks the water left along it
                c.add(x, y, big * 14 + dot_ * 9 + (vnoise(X / 64.f, Y / 5.12f, 8, 100, s + 3) - 0.5f) * 12);
            } else {
                c.add(x, y, big * 18 + mid * 12 + dot_ * 20);
                if (hash01(x / 2, y / 2, s + 4) > 0.97f) c.add(x, y, 22);
            }
        }
    return c;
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
    const StreetStyle* const st = pal.style.get();
    if (st) keep_style(dir, *st); // (what is added to the map later is paved alike)
    const float trust = pal.ref > 0 ? 0.65f : 0.3f;
    const fs::path to = dir / "texture";
    const int fine = st ? 1024 : 512; // (photographed stones and tiles are worth it)
    // each of them by itself, on a few threads: all the rest of the map waited for them, twice
    std::vector<std::function<bool()>> jobs;
    jobs.push_back([&] {
        Canvas a(512, 512, pal.asphalt);
        if (lay(a, st, st ? st->road[0] : StreetTile{}, 6, 6, pal.asphalt, trust, true)) surface(a, 6, 6, 0, 11, true);
        else asphalt(a, 6, 6, 11);
        return a.save(to / "f4_asfalto.bmp");
    });
    // the other surfaces, 6 m of each as the asphalt (the crossings), and the paving of the ground between the houses
    const auto plain_setts = [&] {
        Canvas s1(fine, fine, kSett);
        if (!lay(s1, st, st ? st->sett[0] : StreetTile{}, 6, 6, kSett, 0, true)) setts(s1, 6, 6, 41);
        return s1;
    };
    jobs.push_back([&] { return plain_setts().save(to / "f4_adoquin.bmp"); });
    for (int k = 1; st && k < kSetts; ++k)
        jobs.push_back([&, k] {
            Canvas t(fine, fine, kSett);
            return save_dds(to / street_tile(1, k), picture_of(lay(t, st, st->sett[k], 6, 6, kSett, 0, true) ? t : plain_setts()));
        });
    jobs.push_back([&] {
        Canvas s2(512, 512, kConcrete);
        if (!lay(s2, st, st ? st->concrete : StreetTile{}, 6, 6, kConcrete, 0, true)) slabs(s2, 6, 6, 3, true, 43);
        return s2.save(to / "f4_calle_hormigon.bmp");
    });
    jobs.push_back([&] {
        Canvas s3(512, 512, kEarth);
        earth(s3, 6, 6, 45);
        return s3.save(to / "f4_tierra.bmp");
    });
    jobs.push_back([&] {
        Canvas s4(512, 512, {156, 151, 143});
        slabs(s4, 6, 6, 1.5, true, 47);
        return s4.save(to / "f4_piso.bmp");
    });
    // paving stones of 40 cm over 3.2 m
    jobs.push_back([&] {
        Canvas s(fine, fine, pal.sidewalk);
        const bool paved = (pal.pack && !(st && st->own_walk) && pal.pack->draw_walk(3.2, fine, [&](int x, int y, Rgb q) { s.mix(x, y, q, 1.f); })) || // (the user's pack has one)
                           lay(s, st, st ? st->side[0] : StreetTile{}, 3.2, 3.2, pal.sidewalk, trust, true);
        if (!paved && fine != 512) s = Canvas(512, 512, pal.sidewalk);
        for (int y = 0; y < 512 && !paved; ++y)
            for (int x = 0; x < 512; ++x) {
                const int cx = x / 64, cy = y / 64;
                float n = (hash01(cx, cy, 3) - 0.5f) * 16.f + (hash01(x, y, 4) - 0.5f) * 14.f;
                n += (vnoise(static_cast<float>(x) / 85.33f, static_cast<float>(y) / 85.33f, 6, 6, 5) - 0.5f) * 18.f;
                const int jx = x % 64, jy = y % 64;
                if (jx < 2 || jy < 2) n -= 38.f;
                else if (jx % 21 == 0 || jy % 21 == 0) n -= 10.f; // (the grooves of a "vainilla" tile)
                s.add(x, y, n);
            }
        return s.save(to / "f4_vereda.bmp");
    });
    static const char* const kinds[] = {"f4_pasto_seco.bmp", "f4_estacionamiento.bmp", "f4_cantero.bmp", "f4_sendero.bmp",
                                        "f4_hojarasca.bmp",  "f4_piedras.bmp",         "f4_arena.bmp",   "f4_arena_mojada.bmp"};
    for (int k = 0; k < 8; ++k) jobs.push_back([&, k] { return k == 5 ? save_ground_picture(to / kinds[k], Cover::stones, {128, 122, 111}) : ground_kind(k).save(to / kinds[k]); });
    if (pal.ref > 0 || st) { // (measured, or as they are in this place: the streets have variants)
        for (int k = 1; k < kTones; ++k)
            jobs.push_back([&, k] {
                Canvas t(512, 512, pal.road[k]);
                const bool photo = lay(t, st, st ? st->road[k] : StreetTile{}, 6, 6, pal.road[k], trust, true);
                surface(t, 6, 6, k, 110 + static_cast<unsigned>(k), photo);
                return save_dds(to / road_tile(k), picture_of(t));
            });
        for (int k = 1; k < kWalks; ++k)
            jobs.push_back([&, k] {
                Canvas t(fine, fine, pal.side[k]);
                if (!lay(t, st, st ? st->side[k] : StreetTile{}, 3.2, 3.2, pal.side[k], trust, true)) t = pavement(k, pal.side[k]);
                return save_dds(to / side_tile(k), picture_of(t));
            });
    }
    jobs.push_back([&] {
        Canvas kb(128, 128, {214, 170, 44}); // a Metrobus' kerb: yellow and dark by turns
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x) kb.mix(x, y, {62, 62, 62}, y >= 64 ? 0.85f : 0.f), kb.add(x, y, (hash01(x, y, 8) - 0.5f) * 22.f);
        return kb.save(to / "f4_cordon_bus.bmp");
    });
    jobs.push_back([&] { return write_concrete(to); });
    jobs.push_back([&] {
        const Rgb k_grey{(pal.sidewalk.r + 180) / 2, (pal.sidewalk.g + 180) / 2, (pal.sidewalk.b + 178) / 2};
        if (st && st->kerb.ok()) // a photographed one: 4 m of it down the picture (write_road), its top and its face side by side
            if (Canvas t(256, 1024, pal.sidewalk); lay(t, st, st->kerb, 1, 4, k_grey, 0.3f, true)) return t.save(to / "f4_cordon.bmp");
        Canvas k(128, 128, k_grey);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x) k.add(x, y, (hash01(x, y, 6) - 0.5f) * 20.f - (y < 2 ? 40.f : 0.f));
        return k.save(to / "f4_cordon.bmp");
    });
    std::atomic<std::size_t> next{0};
    std::atomic<bool> ok{true};
    std::vector<std::thread> v;
    for (unsigned n = (std::clamp)(std::thread::hardware_concurrency(), 2u, 8u); n > 0; --n)
        v.emplace_back([&] {
            for (std::size_t i; (i = next++) < jobs.size();) {
                try {
                    if (!jobs[i]()) ok = false;
                } catch (const std::exception&) { // (no memory for it)
                    ok = false;
                }
            }
        });
    for (auto& t : v) t.join();
    return ok;
}

std::string kind_suffix(int form) {
    if (form >= 1000) { // (no wall on the left, on the right, on neither side: Piece::open)
        static constexpr const char* kOpen[4] = {"", "_ai", "_ad", "_aid"};
        return kind_suffix(form % 1000) + kOpen[form / 1000 & 3];
    }
    const int kind = form;
    if (kind == 1) return "_puente";
    if (kind == 2) return "_rampa";
    if (kind > 100) return "_tunel" + std::to_string(kind - 100);
    if (kind > 40) return "_bajo" + std::to_string(kind - 40);
    if (kind > 10) return "_zanja" + std::to_string(kind - 10);
    return {};
}

constexpr Rgb kGravel{122, 116, 106};
constexpr float kGuide = 1.3f; // m from the middle of a guided lane to its kerbs
// The gravel between the strips of a guided busway: stones of 3 to 8 px, lighter and darker.
void gravel(Canvas& t, unsigned seed) {
    for (int y = 0; y < t.h; ++y)
        for (int x = 0; x < t.w; ++x) {
            const float a = vnoise(static_cast<float>(x) / 4.f, static_cast<float>(y) / 4.f, t.w / 4, t.h / 4, seed + 7), b = vnoise(static_cast<float>(x) / 32.f, static_cast<float>(y) / 32.f, t.w / 32, t.h / 32, seed + 8);
            const float k = (a - 0.5f) * 70.f + (b - 0.5f) * 26.f;
            for (int i = 0; i < 3; ++i) t.at(x, y)[i] = (std::clamp)(t.at(x, y)[i] + k, 0.f, 255.f);
        }
}

constexpr Rgb kBikeGreen{84, 112, 82}, kBikeRed{142, 72, 60};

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
    const bool words = !c.guided && (c.bus_lane || c.bus_f || c.bus_b); // ("SOLO BUS" every 24 m)
    const bool bikes = (c.bike && !c.foot) || c.cyc_l_dm || c.cyc_r_dm; // (and a bicycle)
    const int surf = c.bus_lane ? 0 : c.surf;
    // the place's photographed tiles (a street added to a map with some: the map's own); not on a Metrobus or a bike path
    const auto style = pal.style ? pal.style : kept_style(dir);
    const StreetStyle* const st = c.bike || c.bus_lane ? nullptr : style.get();
    const RoadPaint how = style ? style->paint : RoadPaint{};
    const StreetTile tile = !st || surf == 3 ? StreetTile{} : surf == 1 ? st->sett[c.tone < kSetts ? c.tone : 0] : surf == 2 ? st->concrete : st->road[c.tone < kTones ? c.tone : 0];
    const bool styled = tile.ok();
    PackWant want{{}, c.lane_dm * 0.1, 0.1 * (c.cyc_l_dm + c.park_l_dm), 0.1 * (c.cyc_r_dm + c.park_r_dm), c.rank, c.bus_f || c.bus_b}; // (and the pack's street that is like it)
    for (const auto& l : lanes_of(c, left_hand))
        if (l.typ == 0) want.ways.push_back(l.dir);
    const PackFit packed = !pal.pack || c.bike || c.foot || c.bus_lane || (c.surf != 0 && c.surf != 2) ? PackFit{} : pal.pack->like(want);
    const bool longer = words || bikes || packed.ok() || (styled && surf != 1); // (24 m until it comes back: photographed asphalt shows it more)
    const double rh = c.road_half(), w = rh * 2, vlen = longer ? 24.0 : 12.0;
    const int W = w > 9 || (styled && surf == 1) ? 1024 : 512, H = longer || styled ? 2048 : 1024;
    // (a Metrobus is cast in concrete, lighter than the street)
    Canvas t(W, H, c.guided ? kGravel : c.bus_lane ? Rgb{146, 142, 134} : c.bike && !c.foot ? (how.bike_red ? kBikeRed : kBikeGreen) : surf == 1 ? kSett : surf == 2 ? kConcrete : surf == 3 ? kEarth : c.tone ? pal.road[c.tone] : pal.asphalt);
    const auto seed = static_cast<unsigned>(c.fwd * 7 + c.back * 31 + c.lane_dm);
    if (lay(t, st, tile, w, vlen, surf == 1 ? kSett : surf == 2 ? kConcrete : c.tone ? pal.road[c.tone] : pal.asphalt, surf ? 0.f : pal.ref > 0 ? 0.65f : 0.3f)) {
        if (surf == 0) surface(t, w, vlen, c.tone, seed, true);
    } else if (c.guided) gravel(t, seed);
    else if (surf == 1) setts(t, w, vlen, seed);
    else if (surf == 2) slabs(t, w, vlen, 4, false, seed);
    else if (surf == 3) earth(t, w, vlen, seed);
    else if (c.tone && !c.bike) surface(t, w, vlen, c.tone, seed);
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
    if (c.guided) // what it runs on: a strip of concrete under the wheels of each side, cast 12 m at a time
        for (const auto& l : lanes) {
            if (l.typ != 0) continue;
            for (const double side : {-1.0, 1.0}) {
                const int a = X(l.x + side * 0.93 - 0.37), b = X(l.x + side * 0.93 + 0.37);
                t.rect(a, 0, b, H, {158, 155, 147}, 0.94f);
                for (double y = 0; y < vlen - 0.01; y += 12) t.rect(a, static_cast<int>(y * py), b, static_cast<int>(y * py) + (std::max)(2, static_cast<int>(0.03 * py)), {84, 82, 78}, 0.7f);
            }
        }
    // tyres darken the lanes' tracks, the gutters collect dirt
    for (const auto& l : lanes) {
        if (l.typ != 0) continue;
        for (int side = -1; side <= 1; side += 2)
            for (int x = X(l.x + side * 0.8 - 0.5); x < X(l.x + side * 0.8 + 0.5); ++x) { // (fading out to both sides)
                const float a = 0.5f + 0.5f * static_cast<float>(std::cos((x / px - rh - l.x - side * 0.8) * 2 * 3.14159265));
                for (int y = 0; y < H; ++y) t.mix(x, y, {58, 58, 60}, a * (surf == 1 || surf == 3 ? 0.09f : 0.16f));
            }
    }
    for (int x = 0; !c.guided && x < X(-rh + 0.35); ++x)
        for (int y = 0; y < H; ++y) t.mix(x, y, {104, 98, 88}, 0.35f), t.mix(W - 1 - x, y, {104, 98, 88}, 0.35f);
    if (st && surf != 3 && c.rank < 3) { // a cover in the middle of a lane, a drain in each gutter
        for (const auto& l : lanes)
            if (l.typ == 0) {
                stamp(t, st, st->cover, w, vlen, l.x + rh, longer ? 15.4 : 9.2);
                break;
            }
        for (const int side : {-1, 1}) stamp(t, st, st->drain, w, vlen, rh + side * (rh - 0.06 - st->drain.metres * 0.5), side < 0 ? 2.6 : 2.9);
    }
    if (c.bus_lane && !c.guided) // the joints of its slabs
        for (int k = 0; k < 6; ++k) t.rect(0, static_cast<int>(k * 4.0 * py), W, static_cast<int>(k * 4.0 * py) + (std::max)(2, static_cast<int>(0.03 * py)), {84, 82, 78}, 0.7f);
    // the words lie the way each lane drives
    const auto word = [&](double cx, bool against, double y0, std::string_view s) {
        const double tall = 2.4, wide = (std::min)(0.78 * c.lane_dm * 0.1, (!s.empty() && s.front() < ' ' ? 1.15 : 0.62) * static_cast<double>(s.size()));
        for (int y = static_cast<int>(y0 * py); y < static_cast<int>((y0 + tall) * py); ++y)
            for (int xx = X(cx - wide / 2); xx < X(cx + wide / 2); ++xx) {
                const double u = (xx / px - rh - (cx - wide / 2)) / wide, v = 1 - (y / py - y0) / tall;
                if (ink(s, against ? 1 - u : u, against ? 1 - v : v))
                    t.mix(xx, y, white, 0.66f + 0.3f * vnoise(static_cast<float>(xx) * 0.12f, static_cast<float>(y) / 16.f, 1 << 20, H / 16, 93));
            }
    };
    const auto bus_words = [&] {
        if (c.guided) return;
        const auto own = bus_paths(c, left_hand);
        for (std::size_t q = 0; q < lanes.size(); ++q) {
            const auto& l = lanes[q];
            if (l.typ != 0 || !own[q]) continue;
            const bool ag = l.dir == 1;
            if (!c.bus_lane && how.bus_red) t.rect(X(l.x - l.w * 0.5), 0, X(l.x + l.w * 0.5), H, {128, 74, 62}, 0.22f); // (a bus lane in the street: reddish)
            word(l.x, ag, ag ? 8.0 : 4.0, how.bus_near);
            word(l.x, ag, ag ? 4.0 : 8.0, how.bus_far);
        }
    };
    bus_words();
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
        if (!c.bike) t.rect(X(x0), 0, X(x1), H, how.bike_red ? kBikeRed : kBikeGreen, surf == 1 || surf == 3 ? 0.45f : 0.62f);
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
    if (c.bike && !c.foot) {
        bike_strip(-rh, rh, false);
        stripe(-rh + 0.06, -rh + 0.14, 0, vlen, white), stripe(rh - 0.14, rh - 0.06, 0, vlen, white);
    }
    const auto bike_lanes = [&] {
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
    };
    bike_lanes();
    const bool quiet = c.rank == 0 && c.fwd + c.back <= 2 && !c.bus_lane;
    double x = -rh + (c.cyc_l_dm + c.park_l_dm) * 0.1;
    if (c.bus_lane && !c.guided) stripe(-rh + 0.12, -rh + 0.27, 0, vlen, yellow), stripe(rh - 0.27, rh - 0.12, 0, vlen, yellow);
    const bool lines = c.guided ? false : surf == 1 ? c.rank >= 2 || words : surf != 3; // (nobody paints a cobbled side street, or earth)
    // a broken line, its marks and gaps as often as they go into the picture
    const auto broken = [&](double a, double b, double mark, double gap, Rgb col) {
        double per = mark + gap;
        if (std::fabs(std::remainder(vlen, per)) > 0.01) mark = 3, per = 6;
        for (double y = 0; y < vlen - 0.01; y += per) stripe(a, b, y, y + mark, col);
    };
    const auto kerb_lines = [&](int side) {
        if (!lines || (side < 0 ? c.park_l_dm + c.cyc_l_dm : c.park_r_dm + c.cyc_r_dm) != 0) return;
        const auto along = [&](double a, double b, Rgb col) { side < 0 ? stripe(-rh + a, -rh + b, 0, vlen, col) : stripe(rh - b, rh - a, 0, vlen, col); };
        if (c.rank >= how.edge_rank) along(0.25, 0.37, white);
        else if (const bool told = (c.yellow & (side < 0 ? 1 : 2)) != 0; how.kerb_yellow && (told || (c.rank >= 2 - how.kerb_yellow && (how.kerb_yellow == 2 || c.side_dm() > 0)))) { // no waiting: at any time (two), by day (one)
            along(0.22, 0.29, yellow);
            if (told || c.rank >= 3 - how.kerb_yellow) along(0.36, 0.43, yellow);
        }
    };
    kerb_lines(-1), kerb_lines(1);
    const int first = left_hand ? c.fwd : c.back;
    std::vector<int> for_bus; // by lane, from the left
    if (c.bus_f || c.bus_b) {
        const auto own = bus_paths(c, left_hand);
        for (std::size_t q = 0; q < lanes.size(); ++q)
            if (lanes[q].typ == 0) for_bus.push_back(own[q]);
    }
    const auto lane_lines = [&](bool middle, bool bus, bool others) {
      for (int i = 1; lines && i < c.fwd + c.back; ++i) {
        const double at = x + lw * i;
        if (!(i == first ? middle : i < static_cast<int>(for_bus.size()) && for_bus[static_cast<std::size_t>(i - 1)] != for_bus[static_cast<std::size_t>(i)] ? bus : others)) continue;
        if (i == first) {
            if (quiet && c.back && (how.quiet_mid < 0 ? !pal.yellow_centre : how.quiet_mid > 0)) broken(at - 0.05, at + 0.05, how.mid_dash, how.mid_gap, white);
            else if (quiet) continue; // (small streets of Argentina: no line at all)
            else {
                const Rgb col = pal.yellow_centre || c.bus_lane ? yellow : white;
                if (!c.bus_lane && how.main_mid == 2 && c.fwd + c.back <= 2) {
                    broken(at - 0.06, at + 0.06, how.mid_dash, how.mid_gap, col);
                    continue;
                }
                if (!c.bus_lane && how.main_mid == 1 && c.fwd + c.back <= 2) {
                    stripe(at - 0.06, at + 0.06, 0, vlen, col);
                    continue;
                }
                stripe(at - 0.18, at - 0.06, 0, vlen, col);
                stripe(at + 0.06, at + 0.18, 0, vlen, col);
            }
        } else if (i > 0 && i < static_cast<int>(for_bus.size()) && for_bus[static_cast<std::size_t>(i - 1)] != for_bus[static_cast<std::size_t>(i)]) {
            stripe(at - 0.09, at + 0.09, 0, vlen, how.bus_yellow ? yellow : white); // the bus lane's edge
        } else {
            broken(at - 0.06, at + 0.06, how.dash, how.gap, white);
        }
      }
    };
    lane_lines(true, true, true);
    if (packed.ok() && paint) {
        // as light as the crossings are: the pack's asphalt is brought to ours, its lines with it
        Canvas p = t;
        if (SplinePack::draw(packed, want, vlen, W, H, [&](int x, int y, Rgb q, float a) { p.mix(x, y, q, a); })) {
            const auto usual = [&](Canvas& v) {
                std::vector<float> s;
                for (int y = 3; y < H; y += 37)
                    for (int x = W / 12; x < W - W / 12; x += 11) s.push_back((v.at(x, y)[0] + v.at(x, y)[1] + v.at(x, y)[2]) / 3.f);
                std::nth_element(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(s.size() / 2), s.end());
                return s[s.size() / 2];
            };
            const float k = (std::clamp)(usual(t) / (std::max)(1.f, usual(p)), 0.7f, 1.45f);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    float* const q = p.at(x, y);
                    const float l = (q[0] + q[1] + q[2]) / 3.f, g = l > 170 ? 1 + (k - 1) * (std::max)(0.f, (230 - l) / 60) : k; // (white stays white)
                    for (int i = 0; i < 3; ++i) q[i] = (std::clamp)(q[i] * g, 0.f, 255.f);
                }
            t = std::move(p);
            // what a street of the pack does not have painted, and ours does
            if (packed.parts.size() > 1) lane_lines(true, false, false); // (between two halves)
            if (words && !packed.bus) bus_words(), lane_lines(false, true, false);
            if (bikes) bike_lanes();
            for (const int side : {-1, 1}) {
                int lit = 0, all = 0; // (any line of its own at the kerb?)
                for (double m = 0.1; m < 0.75; m += 0.05, ++all) {
                    double sum = 0;
                    for (int y = 0; y < H; y += 16) sum += t.at((std::clamp)(X(side * (rh - m)), 0, W - 1), y)[0]; // (red: white and yellow alike)
                    lit += sum / (H / 16) > pal.asphalt.r + 45;
                }
                if (how.kerb_yellow && lit == 0) kerb_lines(side);
            }
        } else {
            log::warn("routegen: the pictures of " + path_utf8(packed.parts[0].s->file) + " cannot be read");
        }
    }
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    const std::string stem = c.stem(), tex = c.road_stem();
    const bool dds = c.tone || styled;
    const std::string file = tex + (dds ? ".dds" : ".bmp"); // (one more file a street: small, and with mipmaps)
    // (a picture that stays as it was, open somewhere else, is no reason to go without the street itself)
    bool all_ok = !paint || insist([&] { return dds ? save_dds(dir / "texture" / file, picture_of(t)) : t.save(dir / "texture" / file); });
    if (!all_ok) log::warn("routegen: texture not written, in use by another program? " + file + (fs::exists(dir / "texture" / file, ec) ? " (the one there stays)" : " (missing)"));
    for (const int form : kinds) {
    const int kind = form % 1000, open = form / 1000; // (Piece::form)
    spline::SplineDefinition d;
    const float R = static_cast<float>(rh), Sl = static_cast<float>(c.side_l_dm) * 0.1f, Sr = static_cast<float>(c.side_r_dm) * 0.1f;
    const float zr = 0.10f, zs = 0.25f; // (nothing goes down at the sidewalk's outer edge: the ground lies right under it)
    d.textures = {file, side_tile(c.walk), c.bus_lane ? "f4_cordon_bus.bmp" : "f4_cordon.bmp", "f4_hormigon.bmp"};
    d.texture_alpha = {0, 0, 0, 0};
    auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
        d.profiles.push_back({{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
        d.profile_comments.emplace_back();
    };
    const float vr = 1.f / static_cast<float>(vlen), vs = 1.f / 3.2f, vk = !c.bus_lane && style && style->kerb.ok() ? 0.25f : 1.f; // (4 m of a photographed kerb)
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
    if (c.guided) // the kerbs that steer: on both sides of each lane, 2.60 m apart and 18 cm high
        for (const auto& l : lanes) {
            if (l.typ != 0) continue;
            for (const float side : {-1.f, 1.f}) {
                const float in = static_cast<float>(l.x) + side * kGuide, out = in + side * 0.16f, lo = (std::min)(in, out), hi = (std::max)(in, out);
                strip(3, lo, zr - 0.02f, 0.f, lo, zr + 0.18f, 0.05f, 0.25f);
                strip(3, lo, zr + 0.18f, 0.05f, hi, zr + 0.18f, 0.09f, 0.25f);
                strip(3, hi, zr + 0.18f, 0.09f, hi, zr - 0.02f, 0.14f, 0.25f);
            }
        }
    // concrete: parapets, decks, the walls of ramps and cuttings
    const float HL = Sl > 0 ? R + Sl : R + 0.35f, HR = Sr > 0 ? R + Sr : R + 0.35f, zl = Sl > 0 ? zs : zr - 0.2f, zi = Sr > 0 ? zs : zr - 0.2f, vc = 0.25f;
    auto wall = [&](float x0, float z0, float x1, float z1) {
        const float l = std::sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
        strip(3, x0, z0, 0.f, x1, z1, l * 0.25f, vc);
    };
    if (kind == 1 || kind == 2) {
        const float top = (std::max)(zl, zi) + 0.95f, T = 0.22f, bot = kind == 1 ? -0.9f : -12.f;
        if (open & 1) { // another street's lanes there: its slab ends level with the road
            wall(-HL - T, bot, -HL - T, zl - 0.02f);
            wall(-HL - T, zl - 0.02f, -HL, zl);
        } else {
            wall(-HL - T, bot, -HL - T, top);
            wall(-HL - T, top, -HL, top);
            wall(-HL, top, -HL, zl);
        }
        if (open & 2) {
            wall(HR, zi, HR + T, zi - 0.02f);
            wall(HR + T, zi - 0.02f, HR + T, bot);
        } else {
            wall(HR, zi, HR, top);
            wall(HR, top, HR + T, top);
            wall(HR + T, top, HR + T, bot);
        }
        if (kind == 1) wall(HR + T, bot, -HL - T, bot);
    } else if (kind > 100) { // a closed box, and over it the ground that was dug away: paved, as wide as the ground's grid leaves open
        const float g = static_cast<float>(kind - 100) * 0.5f, in = (std::min)(5.4f, g - 0.6f);
        wall(-HL, in, -HL, zl);
        wall(HR, zi, HR, in);
        wall(HR, in, -HL, in);
        strip(1, -HL - 10.f, g - 0.1f, 0.f, HR + 10.f, g - 0.1f, (HL + HR + 20.f) * vs, vs);
        if (g - in < 2.f) { // (its brow, seen from the road before it)
            wall(-HL - 0.25f, g - 0.1f, -HL, in);
            wall(HR, in, HR + 0.25f, g - 0.1f);
        }
    } else if (kind > 10) {
        const bool roofed = kind > 40;
        const float g = static_cast<float>(roofed ? kind - 40 : kind - 10) * 0.5f, top = roofed ? g : g + 0.9f, T = 0.25f;
        if (!(open & 1)) wall(-HL, top, -HL, zl);
        if (!(open & 2)) wall(HR, zi, HR, top);
        if (!roofed && !(open & 1)) { // a parapet above, and paving over the gap the ground leaves behind the wall
            wall(-HL - T, g - 0.3f, -HL - T, top);
            wall(-HL - T, top, -HL, top);
            strip(1, -HL - 10.f, g - 0.12f, 0.f, -HL - T, g - 0.02f, 10.f * vs, vs);
        }
        if (!roofed && !(open & 2)) {
            wall(HR, top, HR + T, top);
            wall(HR + T, top, HR + T, g - 0.3f);
            strip(1, HR + T, g - 0.02f, 0.f, HR + 10.f, g - 0.12f, 10.f * vs, vs);
        }
    } else if (c.rank >= 3 && c.side_dm() == 0) { // a motorway: concrete barriers
        for (const float s : {-1.f, 1.f}) {
            if (open & (s < 0 ? 1 : 2)) continue;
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
        p.height = l.typ == 1 && !c.foot ? zs : zr;
        p.width = static_cast<float>(l.w);
        p.direction = l.dir;
        d.paths.push_back(p);
    }
    all_ok = insist([&] { return spline::write_sli(d, dir / (stem + kind_suffix(form) + ".sli")); }) && all_ok;
    }
    return all_ok;
}

const char* rail_deck_file(int rims) {
    static constexpr const char* kFile[4] = {"f4_via_puente.sli", "f4_via_puente_i.sli", "f4_via_puente_d.sli", "f4_via_puente_id.sli"};
    return kFile[rims & 3];
}

// A railway's deck seen along it, once round it: to a free side (1 left, 2 right) it reaches out over its girder, with a
// path a hand higher than the track's bed and a parapet; to the other it meets the next track's as a plain slab.
template <class F> static void deck_with_rims(int rims, F&& strip) {
    using P = std::array<float, 2>;
    const std::vector<P> rim{{2.15f, -0.95f}, {2.55f, -0.5f}, {3.42f, -0.3f}, {3.5f, -0.22f}, {3.5f, 1.0f}, {3.28f, 1.0f}, {3.28f, 0.1f}, {2.42f, 0.1f}, {2.42f, -0.04f}}, plain{{2.7f, -0.95f}, {2.7f, -0.04f}};
    std::vector<P> v; // clockwise: up the left side, over, and down the right one
    for (const auto& p : rims & 1 ? rim : plain) v.push_back({-p[0], p[1]});
    const auto& r = rims & 2 ? rim : plain;
    v.insert(v.end(), r.rbegin(), r.rend());
    v.push_back(v.front());
    float u = 0;
    for (std::size_t i = 0; i + 1 < v.size(); ++i) {
        const float l = std::hypot(v[i + 1][0] - v[i][0], v[i + 1][1] - v[i][1]) * 0.25f;
        strip(v[i][0], v[i][1], u, v[i + 1][0], v[i + 1][1], u + l);
        u += l;
    }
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
    write_concrete(dir / "texture");
    for (int form = 0; form < 7; ++form) { // on its bed, in a street, on a deck, in a paving of its own; a deck with its parapet left, right, on both sides
        const int kind = form < 4 ? form : 2, rims = form < 4 ? 0 : form - 3;
        const bool street = kind == 1 || kind == 3;
        spline::SplineDefinition d;
        d.textures = {"f4_via.bmp", "f4_riel.bmp", "f4_hormigon.bmp"};
        d.texture_alpha = {0, 0, 0};
        const auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
            d.profiles.push_back({{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
            d.profile_comments.emplace_back();
        };
        constexpr float v = 1.f / 4.8f;
        // (a street's asphalt is 0.10 over its spline's height, the ground's own at it)
        const float top = street ? 0.055f : 0.15f, low = street ? 0.03f : -0.01f;
        if (kind == 3) strip(2, -1.95f, 0.02f, 0.f, -1.7f, 0.045f, 0.06f, 0.25f), strip(2, -1.7f, 0.045f, 0.06f, 1.7f, 0.045f, 0.91f, 0.25f), strip(2, 1.7f, 0.045f, 0.91f, 1.95f, 0.02f, 0.97f, 0.25f);
        if (!street) {
            strip(0, -2.3f, -0.5f, 0.f, -1.7f, 0.f, 0.06f, v);
            strip(0, -1.7f, 0.f, 0.06f, 1.7f, 0.f, 0.94f, v);
            strip(0, 1.7f, 0.f, 0.94f, 2.3f, -0.5f, 1.f, v);
        }
        if (kind == 2 && rims) deck_with_rims(rims, [&](float x0, float z0, float u0, float x1, float z1, float u1) { strip(2, x0, z0, u0, x1, z1, u1, 0.25f); });
        else if (kind == 2) { // 0.9 m of concrete, wide enough to meet the next track's
            const float hw = 2.7f, up = -0.04f, bot = -0.95f;
            strip(2, -hw, bot, 0.f, -hw, up, 0.23f, 0.25f);
            strip(2, -hw, up, 0.f, hw, up, 1.35f, 0.25f);
            strip(2, hw, up, 0.f, hw, bot, 0.23f, 0.25f);
            strip(2, hw, bot, 0.f, -hw, bot, 1.35f, 0.25f);
        }
        for (const float c : {-0.7525f, 0.7525f}) {
            const float w = 0.036f;
            if (street) { // a grooved rail, level with the paving: its head, and the dark groove on the inner side
                const float in = c < 0 ? 1.f : -1.f, g0 = c + in * w, g1 = c + in * (w + 0.05f);
                strip(1, c - w, top, 0.3f, c + w, top, 0.7f, 1.f);
                strip(1, (std::min)(g0, g1), top - 0.002f, 0.02f, (std::max)(g0, g1), top - 0.002f, 0.2f, 1.f);
                continue;
            }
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
        ok = spline::write_sli(d, dir / (kind == 2 ? rail_deck_file(rims) : kind == 3 ? "f4_tranvia_losa.sli" : street ? "f4_tranvia.sli" : "f4_via.sli")) && ok;
    }
    { // a monorail's beam: 0.85 m by 1.5, the train astride it, the current rails along its sides
        spline::SplineDefinition d;
        d.textures = {"f4_hormigon.bmp", "f4_riel.bmp"};
        d.texture_alpha = {0, 0};
        const auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1) {
            d.profiles.push_back({{x0, z0, u0, 0.25f, mat}, {x1, z1, u1, 0.25f, mat}});
            d.profile_comments.emplace_back();
        };
        constexpr float w = 0.425f, deep = -1.5f;
        strip(0, -w, deep, 0.f, -w, 0.f, 0.37f), strip(0, -w, 0.f, 0.f, w, 0.f, 0.21f), strip(0, w, 0.f, 0.f, w, deep, 0.37f), strip(0, w, deep, 0.f, -w, deep, 0.21f);
        for (const float s : {-1.f, 1.f}) {
            const float x = s * (w + 0.06f);
            if (s < 0) strip(1, x, -0.8f, 0.3f, x, -0.6f, 0.7f), strip(1, x, -0.6f, 0.3f, -w, -0.6f, 0.7f);
            else strip(1, x, -0.6f, 0.3f, x, -0.8f, 0.7f), strip(1, w, -0.6f, 0.3f, x, -0.6f, 0.7f);
        }
        spline::SliPath p;
        p.typ = 2, p.height = 0.f, p.width = 2.6f, p.direction = 2;
        d.paths.push_back(p);
        ok = spline::write_sli(d, dir / "f4_monorriel.sli") && ok;
    }
    return ok;
}

std::string station_stem(int dm, int metres) { return "parada_metrobus_" + std::to_string(dm) + "_" + std::to_string(metres); }

// As the stations of Juan B. Justo: a raised platform with a ramp at each end and a yellow edge, dark frames that bend
// over to the front, an amber roof with the name along it, glass and a rail at the back, seats.
bool write_station_sco(const fs::path& dir, int dm, int metres) {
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
    const float w = static_cast<float>(dm) * 0.1f, L = static_cast<float>(metres) * 0.5f, top = static_cast<float>(kStationTop);
    const float R = 3.f, F = L - R; // the ramps; the level part
    box(0.25f, -F, -0.4f, w, F, top, 0, 0.f, 0.5f, 4.f);
    box(0.f, -F, -0.4f, 0.25f, F, top, 1, 0.77f, 0.98f, 4.f); // the yellow edge
    for (const float s : {-1.f, 1.f}) { // down to the ground at each end, for whoever comes over the zebra
        const float y0 = s * F, y1 = s * L, zl = 0.02f;
        const auto face = [&](std::array<std::array<float, 3>, 4> p, std::array<float, 3> nn) {
            // (seen from outside: counter-clockwise)
            const float ax = p[1][0] - p[0][0], ay = p[1][1] - p[0][1], az = p[1][2] - p[0][2], bx = p[2][0] - p[0][0], by = p[2][1] - p[0][1], bz = p[2][2] - p[0][2];
            if ((ay * bz - az * by) * nn[0] + (az * bx - ax * bz) * nn[1] + (ax * by - ay * bx) * nn[2] < 0) std::swap(p[1], p[3]);
            const auto a = static_cast<std::uint32_t>(m.vertices.size());
            for (const auto& q : p) {
                o3d::Vertex v{};
                for (int j = 0; j < 3; ++j) v.position[j] = q[static_cast<std::size_t>(j)], v.normal[j] = nn[static_cast<std::size_t>(j)];
                v.uv[0] = q[1] * 0.25f, v.uv[1] = (nn[2] > 0.5f ? q[0] : q[2]) * 0.25f;
                m.vertices.push_back(v);
            }
            m.triangles.push_back({a, a + 1, a + 2, 0});
            m.triangles.push_back({a, a + 2, a + 3, 0});
        };
        face({{{0.f, y0, top}, {w, y0, top}, {w, y1, zl}, {0.f, y1, zl}}}, {0.f, 0.f, 1.f});
        face({{{0.f, y0, -0.4f}, {0.f, y1, -0.4f}, {0.f, y1, zl}, {0.f, y0, top}}}, {-1.f, 0.f, 0.f});
        face({{{w, y0, -0.4f}, {w, y1, -0.4f}, {w, y1, zl}, {w, y0, top}}}, {1.f, 0.f, 0.f});
    }
    const float S = F - 2.f, bay = 2.f * S / std::round(2.f * S / 4.5f), back = w - 0.14f; // the shelter, a frame every 4.5 m or so
    for (float y = -S; y < S + 0.1f; y += bay) {
        box(back - 0.08f, y - 0.07f, top, back + 0.08f, y + 0.07f, 2.75f, 1, 0.3f, 0.45f, 1.f);
        box(back - 0.24f, y - 0.07f, 2.6f, back + 0.02f, y + 0.07f, 2.86f, 1, 0.3f, 0.45f, 1.f); // (bent over)
        box(0.34f, y - 0.07f, 2.78f, back - 0.1f, y + 0.07f, 2.92f, 1, 0.3f, 0.45f, 1.f);
    }
    for (float y = -S; y < S - 0.1f; y += bay) {
        box(back - 0.02f, y + 0.12f, top + 0.35f, back + 0.02f, y + bay - 0.12f, 2.3f, 1, 0.52f, 0.73f, 6.f); // glass
        box(0.3f, y + 0.01f, 2.92f, w, y + bay - 0.01f, 2.98f, 1, 0.8f, 0.95f, 4.f); // the amber roof
        if (w > 1.4f) // seats, each its own, in every bay but the space for a wheelchair in the middle
            for (int k = 0; k < 4 && std::fabs(y + bay * 0.5f) > bay * 0.4f; ++k)
                box(back - 0.52f, y + 0.9f + 0.62f * k, top + 0.42f, back - 0.12f, y + 1.35f + 0.62f * k, top + 0.47f, 1, 0.8f, 0.95f, 2.f);
    }
    box(0.27f, -S, 2.72f, 0.33f, S, 3.06f, 1, 0.01f, 0.24f, 8.64f); // the name along the front
    for (const float s : {-1.f, 1.f}) { // the rail from the shelter to the ramp
        const float a0 = s > 0 ? S : -F, a1 = s > 0 ? F : -S;
        box(back - 0.03f, a0, top + 0.95f, back + 0.03f, a1, top + 1.01f, 1, 0.3f, 0.45f, 2.f);
        box(back - 0.03f, a0, top + 0.5f, back + 0.03f, a1, top + 0.54f, 1, 0.3f, 0.45f, 2.f);
        box(back - 0.03f, s * F - 0.03f, top, back + 0.03f, s * F + 0.03f, top + 1.f, 1, 0.3f, 0.45f, 1.f);
    }
    return write_house_sco(dir, station_stem(dm, metres), std::move(m));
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
namespace {
enum GbBand { kGbBlack, kGbWhite, kGbAmber, kGbRed, kGbMetal, kGbAsphalt, kGbRedAsphalt, kGbRubber };
struct P3 {
    double x, y, z;
};
void gb_poly(o3d::WritableMesh& m, std::vector<P3> p, P3 n, int band) { // convex, seen from where n points
    P3 c{0, 0, 0};
    for (std::size_t i = 1; i + 1 < p.size(); ++i) {
        const P3 a{p[i].x - p[0].x, p[i].y - p[0].y, p[i].z - p[0].z}, b{p[i + 1].x - p[0].x, p[i + 1].y - p[0].y, p[i + 1].z - p[0].z};
        c.x += a.y * b.z - a.z * b.y, c.y += a.z * b.x - a.x * b.z, c.z += a.x * b.y - a.y * b.x;
    }
    if (c.x * n.x + c.y * n.y + c.z * n.z < 0) std::reverse(p.begin(), p.end()), c = {-c.x, -c.y, -c.z};
    const double l = (std::max)(1e-9, std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z));
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (const P3& q : p) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(q.x), v.position[1] = static_cast<float>(q.y), v.position[2] = static_cast<float>(q.z);
        v.normal[0] = static_cast<float>(c.x / l), v.normal[1] = static_cast<float>(c.y / l), v.normal[2] = static_cast<float>(c.z / l);
        v.uv[0] = static_cast<float>(0.25 + q.x * 0.1 + q.y * 0.1), v.uv[1] = (static_cast<float>(band) + 0.5f) / 8.f;
        m.vertices.push_back(v);
    }
    for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.triangles.push_back({at, at + i, at + i + 1, 0});
}
void gb_materials(o3d::WritableMesh& m) {
    if (m.materials.empty()) place_materials(m);
    m.materials[0].texture = "f4_gb.bmp";
}
} // namespace

void draw_hump(o3d::WritableMesh& m, double cx, double hx, double hy, double side, double ramp, int ways, int tone, const std::vector<double>& tri) {
    gb_materials(m);
    const double z0 = -0.02, z1 = 0.055, ix = hx - side, iy = hy - ramp;
    const int band = tone == 1 || tone == 3 ? kGbRedAsphalt : tone == 2 ? kGbRubber : kGbAsphalt;
    const auto P = [&](double x, double y, double z) { return P3{cx + x, y, z}; };
    gb_poly(m, {P(-ix, -iy, z1), P(ix, -iy, z1), P(ix, iy, z1), P(-ix, iy, z1)}, {0, 0, 1}, band);
    for (const int s : {-1, 1}) {
        gb_poly(m, {P(-hx, s * hy, z0), P(hx, s * hy, z0), P(ix, s * iy, z1), P(-ix, s * iy, z1)}, {0, 0, 1}, band);
        gb_poly(m, {P(s * hx, -hy, z0), P(s * hx, hy, z0), P(s * ix, iy, z1), P(s * ix, -iy, z1)}, {0, 0, 1}, band);
    }
    if (tone == 1)
        for (const int s : {-1, 1}) {
            gb_poly(m, {P(-hx - 0.1, s * hy, 0.0), P(hx + 0.1, s * hy, 0.0), P(hx + 0.1, s * (hy + 0.1), 0.0), P(-hx - 0.1, s * (hy + 0.1), 0.0)}, {0, 0, 1}, kGbWhite);
            gb_poly(m, {P(s * hx, -hy, 0.0), P(s * hx, hy, 0.0), P(s * (hx + 0.1), hy, 0.0), P(s * (hx + 0.1), -hy, 0.0)}, {0, 0, 1}, kGbWhite);
        }
    // the triangles on its ramps, their points up it
    const auto up = [&](double f) { return z0 + (z1 - z0) * f + 0.008; };
    if (tone >= 3) // yellow bars up its ramps, as in Italy
        for (const int s : {-1, 1})
            for (double x = -ix + 0.25; x + 0.5 <= ix; x += 1.0)
                gb_poly(m, {P(x, s * (hy - ramp * 0.08), up(0.08)), P(x + 0.5, s * (hy - ramp * 0.08), up(0.08)), P(x + 0.5, s * (hy - ramp * 0.95), up(0.95)), P(x, s * (hy - ramp * 0.95), up(0.95))}, {0, 0, 1}, kGbAmber);
    for (const int s : {-1, 1}) {
        if (!(ways & (s < 0 ? 1 : 2))) continue;
        for (const double x : tri)
            if (x * s <= 0.01 || tri.size() == 1) gb_poly(m, {P(x - 0.38, s * (hy - ramp * 0.06), up(0.06)), P(x + 0.38, s * (hy - ramp * 0.06), up(0.06)), P(x, s * (hy - ramp), up(1.0))}, {0, 0, 1}, kGbWhite);
    }
}

namespace {
constexpr double kPi = 3.14159265358979323846;
bool gb_texture(const fs::path& dir) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    if (fs::exists(dir / "texture" / "f4_gb.bmp", ec)) return true;
    fs::create_directories(dir / "texture", ec);
    Canvas s(64, 64, {0, 0, 0});
    static const Rgb band[8] = {{24, 24, 26}, {236, 236, 232}, {255, 176, 24}, {196, 24, 32}, {138, 142, 146}, {84, 85, 88}, {126, 54, 46}, {44, 45, 48}};
    for (int y = 0; y < 64; ++y) s.rect(0, y, 64, y + 1, band[y / 8]);
    return s.save(dir / "texture" / "f4_gb.bmp");
}
} // namespace

bool write_blisters(const fs::path& dir, int tone) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    tone = (std::clamp)(tone, 0, 2);
    if (fs::exists(dir / ("f4_tactil_" + std::to_string(tone) + ".bmp"), ec)) return true; // (the editor may be showing it)
    static const Rgb col[3] = {{214, 176, 52}, {206, 180, 128}, {168, 66, 54}};
    Canvas s(64, 64, col[tone]);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const int bx = x % 8 - 4, by = y % 8 - 4, r2 = bx * bx + by * by, d = r2 <= 6 ? (bx + by < 0 ? 26 : 6) : r2 <= 12 && bx + by > 0 ? -44 : 0;
            const auto c = [&](float v) { return (std::clamp)(v + static_cast<float>(d), 0.f, 255.f); };
            if (d) s.rect(x, y, x + 1, y + 1, {c(col[tone].r), c(col[tone].g), c(col[tone].b)});
        }
    return s.save(dir / ("f4_tactil_" + std::to_string(tone) + ".bmp"));
}

bool write_drop_sco(const fs::path& dir, const std::string& stem, int tone, bool level) {
    const std::string tex = "f4_tactil_" + std::to_string(tone) + ".bmp";
    if (!gb_texture(dir) || !write_blisters(dir / "texture", tone)) return false;
    o3d::WritableMesh m;
    gb_materials(m);
    const double h = 1.3;
    if (!level) {
        gb_poly(m, {{-0.02, -h, 0.004}, {0.42, -h, -0.125}, {0.42, h, -0.125}, {-0.02, h, 0.004}}, {0, 0, 1}, kGbMetal);
        for (const int k : {-1, 1}) gb_poly(m, {{-0.02, k * h, 0.004}, {0.42, k * h, -0.125}, {-0.02, k * (h + 0.35), -0.13}}, {0, static_cast<double>(k), 1}, kGbMetal);
    }
    const auto from = m.vertices.size(), tris = m.triangles.size();
    gb_poly(m, {{-0.95, -h, 0.012}, {-0.15, -h, 0.012}, {-0.15, h, 0.012}, {-0.95, h, 0.012}}, {0, 0, 1}, kGbMetal);
    for (auto i = from; i < m.vertices.size(); ++i) m.vertices[i].uv[0] = m.vertices[i].position[1] / 0.4f, m.vertices[i].uv[1] = m.vertices[i].position[0] / 0.4f;
    m.materials.push_back(m.materials[0]);
    m.materials[1].texture = tex;
    for (auto i = tris; i < m.triangles.size(); ++i) m.triangles[i].material = 1;
    return write_house_sco(dir, stem, std::move(m), true);
}

bool write_ground_sco(const fs::path& dir, const std::string& stem, o3d::WritableMesh mesh) {
    if (!write_house_sco(dir, stem, std::move(mesh), true)) return false;
    std::ofstream o(dir / (stem + ".sco"), std::ios::app);
    o << "[rendertype]\nsurface\n\n[surface]\n\n";
    return static_cast<bool>(o);
}


namespace {
// a bar of `wide` metres from a to b
void bar(o3d::WritableMesh& m, P3 a, P3 b, double wide, int band) {
    const P3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const double l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (l < 1e-6) return;
    const double fl = std::sqrt(d.x * d.x + d.y * d.y);
    const P3 u = fl > 1e-3 * l ? P3{-d.y / fl, d.x / fl, 0} : P3{1, 0, 0};
    const P3 v{(d.y * u.z - d.z * u.y) / l, (d.z * u.x - d.x * u.z) / l, (d.x * u.y - d.y * u.x) / l};
    const double r = wide * 0.5;
    const auto at = [&](const P3& p, double x, double y) { return P3{p.x + (u.x * x + v.x * y) * r, p.y + (u.y * x + v.y * y) * r, p.z + (u.z * x + v.z * y) * r}; };
    static constexpr int kc[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; ++i) {
        const int *p = kc[i], *q = kc[(i + 1) % 4];
        const P3 n{u.x * (p[0] + q[0]) + v.x * (p[1] + q[1]), u.y * (p[0] + q[0]) + v.y * (p[1] + q[1]), u.z * (p[0] + q[0]) + v.z * (p[1] + q[1])};
        gb_poly(m, {at(a, p[0], p[1]), at(a, q[0], q[1]), at(b, q[0], q[1]), at(b, p[0], p[1])}, n, band);
    }
}
} // namespace

bool write_tower_sco(const fs::path& dir, const std::string& stem, double h, bool sight) {
    if (!gb_texture(dir)) return false;
    o3d::WritableMesh m;
    gb_materials(m);
    const int band = sight ? kGbRedAsphalt : kGbMetal;
    const double top = sight ? h * 0.72 : h * 0.94, foot = sight ? h * 0.097 : (std::max)(1.0, h * 0.045), neck = sight ? h * 0.02 : 0.35;
    const auto half = [&](double z) { return neck + (foot - neck) * std::pow((std::max)(0.0, 1 - z / top), sight ? 1.6 : 1.0); };
    static constexpr int kc[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    const auto corner = [&](int i, double z) { return P3{kc[i % 4][0] * half(z), kc[i % 4][1] * half(z), z}; };
    const double leg = sight ? (std::max)(0.5, h * 0.007) : 0.16, thin = leg * 0.45;
    double z = 0;
    for (int k = 0; k < 40 && z < top - 0.5; ++k) { // (each field about as high as it is wide)
        const double up = (std::min)(top, z + (std::max)(sight ? h * 0.035 : 1.8, half(z) * 1.7));
        for (int i = 0; i < 4; ++i) {
            bar(m, corner(i, z == 0 ? -1.5 : z), corner(i, up), leg, band);
            bar(m, corner(i, up), corner(i + 1, up), thin, band);
            bar(m, corner(i, z), corner(i + 1, up), thin, band);
            bar(m, corner(i + 1, z), corner(i, up), thin, band);
        }
        z = up;
    }
    if (!sight) {
        add_block(m, {0, 0}, {1, 0}, 0.06, 0.06, top, h, kGbRed);
        return write_house_sco(dir, stem, std::move(m));
    }
    // the closed platforms, the crow's nest over them, the crown and the mast
    const V2d x{1, 0};
    add_block(m, {0, 0}, x, h * 0.034, h * 0.034, top, h * 0.733, band);
    add_block(m, {0, 0}, x, h * 0.030, h * 0.030, h * 0.733, h * 0.757, kGbMetal);
    add_block(m, {0, 0}, x, h * 0.034, h * 0.034, h * 0.757, h * 0.785, band);
    for (int i = 0; i < 4; ++i) {
        const double a = h * 0.03, b = h * 0.014;
        const P3 p{kc[i][0] * a, kc[i][1] * a, h * 0.785}, q{kc[i][0] * b, kc[i][1] * b, h * 0.85}, p1{kc[(i + 1) % 4][0] * a, kc[(i + 1) % 4][1] * a, h * 0.785}, q1{kc[(i + 1) % 4][0] * b, kc[(i + 1) % 4][1] * b, h * 0.85};
        bar(m, p, q, leg, band), bar(m, p, q1, thin, band), bar(m, p1, q, thin, band);
    }
    add_block(m, {0, 0}, x, h * 0.02, h * 0.02, h * 0.85, h * 0.865, band);
    add_block(m, {0, 0}, x, h * 0.013, h * 0.013, h * 0.865, h * 0.9, band);
    for (int i = 0; i < 5; ++i) add_block(m, {0, 0}, x, h * (0.015 - i * 0.0026), h * (0.015 - i * 0.0026), h * (0.9 + i * 0.007), h * (0.907 + i * 0.007), band);
    add_block(m, {0, 0}, x, 0.18, 0.18, h * 0.93, h, kGbWhite);
    return write_house_sco(dir, stem, std::move(m));
}

bool write_lights_sco(const fs::path& dir, const std::string& stem, double half, int motif) {
    if (!gb_texture(dir)) return false;
    std::error_code ec;
    static const Rgb col[8] = {{236, 48, 40}, {255, 196, 40}, {60, 200, 74}, {52, 120, 255}, {236, 70, 214}, {255, 244, 214}, {255, 128, 30}, {70, 226, 230}};
    if (!fs::exists(dir / "texture" / "f4_luces_n.bmp", ec)) {
        Canvas day(64, 64, {0, 0, 0}), night(64, 64, {0, 0, 0});
        for (int y = 0; y < 64; ++y) {
            const Rgb c = col[y / 8];
            day.rect(0, y, 64, y + 1, {c.r * 0.75f + 30, c.g * 0.75f + 30, c.b * 0.75f + 30}), night.rect(0, y, 64, y + 1, c);
        }
        if (!day.save(dir / "texture" / "f4_luces.bmp") || !night.save(dir / "texture" / "f4_luces_n.bmp")) return false;
    }
    o3d::WritableMesh m;
    gb_materials(m);
    const double high = 7.4, sag = 0.7; // (6.3 m free at the middle, with its motif)
    for (const int s : {-1, 1}) add_block(m, {s * half, 0}, {1, 0}, 0.06, 0.06, -0.4, high + 0.35, kGbMetal);
    const auto wire = [&](double x, double up) { return high + up - sag * (1 - (x / half) * (x / half)); };
    const int n = (std::max)(8, static_cast<int>(half * 2 / 0.55));
    for (const double up : {0.0, 0.3 + sag})
        for (int i = 0; i < 12; ++i) {
            const double a = -half + 2 * half * i / 12, b = -half + 2 * half * (i + 1) / 12;
            bar(m, {a, 0, wire(a, up)}, {b, 0, wire(b, up)}, 0.02, kGbBlack);
        }
    const auto bulbs = m.triangles.size();
    m.materials.push_back(m.materials[0]);
    const auto light = [&](double x, double z, double r, int c) {
        const P3 p[6] = {{x + r, 0, z}, {x, r, z}, {x - r, 0, z}, {x, -r, z}, {x, 0, z + r}, {x, 0, z - r}};
        for (int i = 0; i < 4; ++i)
            for (const int k : {4, 5}) {
                const P3 &a = p[i], &b = p[(i + 1) % 4], &e = p[k];
                gb_poly(m, {a, b, e}, {a.x + b.x - 2 * x, a.y + b.y, k == 4 ? r : -r}, c);
            }
    };
    for (int i = 0; i <= n; ++i) {
        const double x = -half * 0.97 + 2 * half * 0.97 * i / n;
        light(x, wire(x, 0) - 0.12, 0.1, i % 8), light(x, wire(x, 0.3 + sag) - 0.12, 0.1, (i + 4) % 8);
    }
    for (int i = 0; i < 24; ++i) { // hung in the middle: a star, a ring, a heart
        const double a = i * 6.283185307179586 / 24;
        double x = std::cos(a), z = std::sin(a);
        if (motif == 0) x *= i % 4 == 0 ? 1.0 : i % 2 ? 0.5 : 0.62, z *= i % 4 == 0 ? 1.0 : i % 2 ? 0.5 : 0.62;
        if (motif == 2) x = std::pow(std::sin(a), 3.0), z = (13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a)) / 16;
        light(x * 0.95, high + 0.2 + z * 0.75, 0.12, motif == 2 ? 0 : motif == 1 ? 7 : 1);
    }
    for (auto i = bulbs; i < m.triangles.size(); ++i) m.triangles[i].material = 1;
    m.materials[1].texture = "f4_luces.bmp";
    if (!write_house_sco(dir, stem, std::move(m), true)) return false;
    std::ofstream o(dir / (stem + ".sco"), std::ios::app);
    o << "[matl]\nf4_luces.bmp\n0\n\n[matl_nightmap]\nf4_luces_n.bmp\n\n";
    return static_cast<bool>(o);
}

std::vector<Stroke> letter_strokes(const std::string& text, double wide, double tall, double thick) {
    using Line = std::vector<V2d>; // in a box 1 wide, 1 high, y up
    const auto arc = [](double cx, double cy, double rx, double ry, double from, double to, Line l = {}) {
        const int n = (std::max)(3, static_cast<int>(std::fabs(to - from) / 18));
        for (int i = 0; i <= n; ++i) {
            const double a = (from + (to - from) * i / n) * kPi / 180;
            l.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
        }
        return l;
    };
    const auto glyph_of = [&](char c) -> std::vector<Line> {
        switch (c) {
        case '0':
        case 'O': return {arc(0.5, 0.5, 0.5, 0.5, 0, 360)};
        case '1': return {{{0.2, 0.78}, {0.55, 1}, {0.55, 0}}};
        case '2': {
            auto l = arc(0.5, 0.7, 0.48, 0.3, 170, -35);
            l.push_back({0, 0}), l.push_back({1, 0});
            return {l};
        }
        case '3': return {arc(0.46, 0.76, 0.44, 0.24, 160, -90), arc(0.46, 0.27, 0.52, 0.27, 90, -160)};
        case '4': return {{{0.72, 0}, {0.72, 1}, {0, 0.3}, {1, 0.3}}};
        case '5': {
            Line l{{0.92, 1}, {0.14, 1}, {0.06, 0.52}};
            return {arc(0.46, 0.33, 0.5, 0.33, 135, -150, l)};
        }
        case '6': return {arc(0.5, 0.31, 0.48, 0.31, 0, 360), {{0.02, 0.34}, {0.2, 0.68}, {0.68, 1}}};
        case '7': return {{{0, 1}, {1, 1}, {0.35, 0}}};
        case '8': return {arc(0.5, 0.76, 0.42, 0.24, 0, 360), arc(0.5, 0.27, 0.5, 0.27, 0, 360)};
        case '9': return {arc(0.5, 0.69, 0.48, 0.31, 0, 360), {{0.98, 0.66}, {0.8, 0.32}, {0.32, 0}}};
        case 'S': return {arc(0.5, 0.74, 0.46, 0.26, 35, 250), arc(0.5, 0.26, 0.48, 0.26, 90, -145)};
        case 'L': return {{{0, 1}, {0, 0}, {1, 0}}};
        case 'W': return {{{0, 1}, {0.22, 0}, {0.5, 0.75}, {0.78, 0}, {1, 1}}};
        case 'B': return {{{0.5, 0.52}, {0, 0.52}}, {{0.5, 0}, {0, 0}, {0, 1}, {0.45, 1}}, arc(0.45, 0.76, 0.42, 0.24, 90, -90), arc(0.5, 0.26, 0.5, 0.26, 90, -90)};
        case 'U': {
            Line l{{0, 1}};
            l = arc(0.5, 0.35, 0.5, 0.35, 180, 360, l);
            l.push_back({1, 1});
            return {l};
        }
        case 'T': return {{{0, 1}, {1, 1}}, {{0.5, 1}, {0.5, 0}}};
        case 'A': return {{{0, 0}, {0.5, 1}, {1, 0}}, {{0.2, 0.34}, {0.8, 0.34}}};
        case 'C': return {arc(0.5, 0.5, 0.5, 0.5, 50, 310)};
        case 'D': return {{{0.4, 0}, {0, 0}, {0, 1}, {0.4, 1}}, arc(0.4, 0.5, 0.6, 0.5, 90, -90)};
        case 'E': return {{{1, 1}, {0, 1}, {0, 0}, {1, 0}}, {{0, 0.52}, {0.8, 0.52}}};
        case 'F': return {{{1, 1}, {0, 1}, {0, 0}}, {{0, 0.52}, {0.8, 0.52}}};
        case 'G': {
            auto l = arc(0.5, 0.5, 0.5, 0.5, 50, 345);
            l.push_back({1, 0.46}), l.push_back({0.6, 0.46});
            return {l};
        }
        case 'H': return {{{0, 0}, {0, 1}}, {{1, 0}, {1, 1}}, {{0, 0.52}, {1, 0.52}}};
        case 'I': return {{{0.5, 0}, {0.5, 1}}};
        case 'J': {
            auto l = arc(0.42, 0.3, 0.42, 0.3, 190, 360);
            l.push_back({0.84, 1});
            return {l};
        }
        case 'K': return {{{0, 0}, {0, 1}}, {{1, 1}, {0.05, 0.4}}, {{0.35, 0.6}, {1, 0}}};
        case 'M': return {{{0, 0}, {0, 1}, {0.5, 0.35}, {1, 1}, {1, 0}}};
        case 'N': return {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}};
        case 'Q': return {arc(0.5, 0.5, 0.5, 0.5, 0, 360), {{0.6, 0.3}, {1, 0}}};
        case 'R': return {{{0.5, 0.46}, {0, 0.46}}, {{0, 0}, {0, 1}, {0.5, 1}}, arc(0.5, 0.73, 0.5, 0.27, 90, -90), {{0.5, 0.46}, {1, 0}}};
        case 'V': return {{{0, 1}, {0.5, 0}, {1, 1}}};
        case 'X': return {{{0, 0}, {1, 1}}, {{0, 1}, {1, 0}}};
        case 'Y': return {{{0, 1}, {0.5, 0.48}, {1, 1}}, {{0.5, 0.48}, {0.5, 0}}};
        case 'Z': return {{{0, 1}, {1, 1}, {0, 0}, {1, 0}}};
        case '-': return {{{0.15, 0.5}, {0.85, 0.5}}};
        case '.': return {{{0.45, 0}, {0.55, 0}}};
        case '<': return {{{1, 0.5}, {0, 0.5}}, {{0.4, 0.9}, {0, 0.5}, {0.4, 0.1}}};
        case '>': return {{{0, 0.5}, {1, 0.5}}, {{0.6, 0.9}, {1, 0.5}, {0.6, 0.1}}};
        case '^': return {{{0.5, 0}, {0.5, 1}}, {{0.1, 0.62}, {0.5, 1}, {0.9, 0.62}}};
        case 'P': return {{{0.5, 0.46}, {0, 0.46}}, {{0, 0}, {0, 1}, {0.5, 1}}, arc(0.5, 0.73, 0.5, 0.27, 90, -90)};
        default: return {};
        }
    };
    std::vector<Stroke> out;
    const double n = static_cast<double>(text.size()), gap = 0.42, box = wide / (n + (n - 1) * gap); // (each letter's place)
    const double w = box - thick, h = tall - thick;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const double x0 = -wide / 2 + static_cast<double>(i) * box * (1 + gap) + thick / 2;
        for (auto l : glyph_of(text[i])) {
            for (auto& p : l) p = {x0 + p.x * w, -h / 2 + p.y * h};
            const bool round = len(l.front() - l.back()) < 1e-6;
            for (std::size_t k = 0; k + 1 < l.size(); ++k) { // each stretch by itself, and a round joint after it: a tight bend folded over itself
                V2d a = l[k], b = l[k + 1];
                const V2d d = norm(b - a), n{-d.y * thick / 2, d.x * thick / 2};
                if (!round && k == 0) a = a - d * (thick / 2);
                if (!round && k + 2 == l.size()) b = b + d * (thick / 2);
                out.push_back({a + n, a - n, b - n, b + n});
                if (!round && k + 2 == l.size()) continue;
                const double r = thick / 2, q = r * 0.70710678;
                const V2d c = l[k + 1];
                out.push_back({c + V2d{r, 0}, c + V2d{0, r}, c - V2d{r, 0}, c - V2d{0, r}});
                out.push_back({c + V2d{q, q}, c + V2d{-q, q}, c - V2d{q, q}, c + V2d{q, -q}});
            }
        }
    }
    return out;
}

bool write_limit_sco(const fs::path& dir, const std::string& stem, int limit, bool plate) {
    const int what = plate ? board_plate : board_limit;
    const double wide = plate ? 0.6 : 0.64, tall = plate ? 0.76 : 0.64, zc = 2.45;
    const std::string text = std::to_string(limit), face = mark_file(what, text, wide, tall), behind = "f4_dorso_" + std::to_string(what) + ".tga";
    if (!gb_texture(dir) || !write_mark(dir / "texture" / face, what, text, wide, tall) || !write_mark(dir / "texture" / behind, what, text, wide, tall, true)) return false;
    o3d::WritableMesh m;
    gb_materials(m);
    add_block(m, {0, 0.04}, {1, 0}, 0.03, 0.03, -0.3, 2.75, kGbMetal);
    for (const auto& t : {face, behind}) m.materials.push_back(m.materials[0]), m.materials.back().texture = t;
    for (const bool back : {false, true}) { // a plane with its picture, and its back
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        const float y = back ? 0.004f : -0.002f;
        for (int i = 0; i < 4; ++i) {
            o3d::Vertex v{};
            const bool r = i == 1 || i == 2, t = i > 1;
            v.position[0] = static_cast<float>(r ? wide / 2 : -wide / 2), v.position[1] = y, v.position[2] = static_cast<float>(zc + (t ? tall / 2 : -tall / 2));
            v.normal[1] = back ? 1.f : -1.f, v.uv[0] = r ? 1.f : 0.f, v.uv[1] = t ? 0.f : 1.f;
            m.vertices.push_back(v);
        }
        const auto mat = static_cast<std::uint16_t>(back ? 2 : 1);
        if (back) m.triangles.push_back({at, at + 2, at + 1, mat}), m.triangles.push_back({at, at + 3, at + 2, mat});
        else m.triangles.push_back({at, at + 1, at + 2, mat}), m.triangles.push_back({at, at + 2, at + 3, mat});
    }
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    m.z_up = true;
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[mesh]\n" << stem << ".o3d\n\n";
    for (const auto& t : {face, behind}) s << "[matl]\n" << t << "\n0\n\n[matl_alpha]\n1\n\n";
    s << "[fixed]\n\n[absheight]\n\n";
    return static_cast<bool>(s);
}

bool write_british_scos(const fs::path& dir) {
    if (!gb_texture(dir)) return false;
    bool ok = true;
    {
        o3d::WritableMesh m;
        gb_materials(m);
        // the lowest band black, each 0.3 m; the globe 0.3 m across, 2.4 m over the ground
        for (int i = 0; i < 8; ++i) add_block(m, {0, 0}, {1, 0}, 0.045, 0.045, i ? i * 0.3 : -0.3, (i + 1) * 0.3, i % 2);
        const double r[5] = {0.075, 0.13, 0.15, 0.13, 0.075};
        for (int i = 0; i < 5; ++i)
            for (const V2d d : {V2d{1, 0}, V2d{0.7071, 0.7071}}) add_block(m, {0, 0}, d, r[i], r[i] * 0.75, 2.4 + i * 0.06, 2.46 + i * 0.06, kGbAmber);
        ok = write_house_sco(dir, "belisha", std::move(m), true) && ok;
    }
    { // three panels of 2 m, 1 m high
        o3d::WritableMesh m;
        gb_materials(m);
        for (int k = 0; k < 3; ++k) {
            const double c = (k - 1) * 2.0;
            for (const double z : {0.12, 0.98}) add_block(m, {0, c}, {0, 1}, 0.97, 0.02, z, z + 0.04, kGbMetal);
            for (const double y : {-0.97, 0.97}) add_block(m, {0, c + y}, {0, 1}, 0.025, 0.025, -0.3, 1.05, kGbMetal);
            for (int i = 0; i < 13; ++i) { // (thin: two faces each)
                const double y = c - 0.83 + i * 0.1383;
                for (const int f : {-1, 1}) gb_poly(m, {{0, y - 0.008, 0.16}, {0, y + 0.008, 0.16}, {0, y + 0.008, 0.98}, {0, y - 0.008, 0.98}}, {static_cast<double>(f), 0, 0}, kGbMetal);
            }
        }
        ok = write_house_sco(dir, "reja_gb", std::move(m), true) && ok;
    }
    for (int kind = 0; kind < 3; ++kind) {
        o3d::WritableMesh m;
        gb_materials(m);
        add_block(m, {0, 0.04}, {1, 0}, 0.03, 0.03, -0.3, 2.95, kGbMetal);
        const double zc = 2.55, up = kind == 0 ? -1 : 1; // (give way stands on its point)
        const auto tri = [&](double r, double y, int b, double face) {
            gb_poly(m, {{-r * 0.866, y, zc - up * r * 0.5}, {r * 0.866, y, zc - up * r * 0.5}, {0, y, zc + up * r}}, {0, face, 0}, b);
        };
        tri(0.4, 0.005, kGbMetal, 1), tri(0.4, 0.0, kGbRed, -1), tri(0.27, -0.004, kGbWhite, -1);
        const auto ink = [&](std::vector<std::pair<double, double>> q) {
            std::vector<P3> p;
            for (const auto& [x, z] : q) p.push_back({x, -0.008, zc + z});
            gb_poly(m, std::move(p), {0, -1, 0}, kGbBlack);
        };
        if (kind == 1) ink({{-0.15, -0.09}, {0.15, -0.09}, {0.09, -0.045}, {0.045, -0.015}, {0.0, -0.005}, {-0.045, -0.015}, {-0.09, -0.045}});
        if (kind == 2) { // somebody walking over stripes
            ink({{-0.02, 0.11}, {0.02, 0.11}, {0.03, 0.085}, {0.02, 0.06}, {-0.02, 0.06}, {-0.03, 0.085}});
            ink({{-0.025, 0.055}, {0.025, 0.055}, {0.02, -0.02}, {-0.02, -0.02}});
            ink({{-0.02, -0.02}, {0.005, -0.02}, {-0.04, -0.09}, {-0.065, -0.09}});
            ink({{-0.005, -0.02}, {0.02, -0.02}, {0.065, -0.09}, {0.04, -0.09}});
            for (const double x : {-0.13, -0.05, 0.03, 0.11}) ink({{x - 0.02, -0.12}, {x + 0.025, -0.12}, {x + 0.02, -0.1}, {x - 0.015, -0.1}});
        }
        ok = write_house_sco(dir, kind == 0 ? "senal_ceda_gb" : kind == 1 ? "senal_loma_gb" : "senal_cebra_gb", std::move(m), true) && ok;
    }
    return ok;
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
// (DXT1 with its mipmaps: an eighth of the memory a .bmp takes on the card)
static std::string facade_texture(int k) { return "f4_frente" + std::to_string(k + 1) + ".dds"; }
static const std::string kRoofsTexture = "f4_techos.dds";

bool write_house_textures(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    // (the same for every map: once it is there it is not drawn again; whole or not at all)
    const auto there = [&](const std::string& name) { return fs::exists(dir / name, ec); };
    const auto keep = [&](const Canvas& t, const std::string& name) {
        const fs::path part = dir / (name + ".part");
        std::error_code e2;
        if (save_dds(part, picture_of(t))) fs::rename(part, dir / name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (!e2) return true;
        std::error_code e3;
        fs::remove(part, e3);
        return false;
    };
    static const Rgb wall[kFacades] = {{222, 214, 196}, {198, 186, 162}, {176, 104, 78},  {214, 212, 208},
                                       {204, 174, 138}, {166, 162, 156}, {226, 204, 160}, {186, 196, 200}};
    bool ok = true;
    for (int k = 0; k < kFacades; ++k) {
        if (there(facade_texture(k))) continue;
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
        ok = keep(t, facade_texture(k)) && ok;
    }
    // the roofs: 16 swatches
    if (there(kRoofsTexture)) return ok;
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
    return keep(r, kRoofsTexture) && ok;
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
        mt.texture = i < kFacades ? facade_texture(i) : kRoofsTexture;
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
    const bool photos = h.kind != Built::drawn && area > 0 && h.sides.size() == p.size() && p.size() == h.poly.size();
    if (h.tall >= 0) add_tall_walls(m, h, p, sorted_out ? h.hidden : std::vector<float>{}, mask);
    else if (photos) add_front_walls(m, h, p, sorted_out ? h.hidden : std::vector<float>{});
    for (std::size_t i = 0; i < p.size() && !photos && h.tall < 0; ++i) {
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
            const bool doors = f == 0 && h.street;
            const double vt = doors ? 0.5 : 0.0, vb = doors ? 0.999 : 0.5;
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

bool write_house_sco(const fs::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs_height,
                     bool emit_opaque_materials) {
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
        if (is_trim(mesh.materials[t.material].texture)) continue; // (no bus stops at a balcony)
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
      << stem << ".o3d\n\n";
    for (const auto& t : mesh.materials) { // (the photographed fronts have their windows lit at night)
        if (emit_opaque_materials && !t.texture.empty()) {
            o << "[matl]\n" << t.texture << "\n0\n\n[matl_alpha]\n0\n\n";
        } else if (t.texture == kThingsTexture) {
            o << "[matl]\n" << t.texture << "\n0\n\n[matl_alpha]\n1\n\n[matl_nightmap]\n" << kThingsNight << "\n\n";
        } else if (const std::string night = front_night(t.texture); !night.empty()) {
            o << "[matl]\n" << t.texture << "\n0\n\n[matl_nightmap]\n" << night << "\n\n";
        } else if (is_cut_out(t.texture) || t.texture == kIronTexture) {
            o << "[matl]\n" << t.texture << "\n0\n\n[matl_alpha]\n1\n\n";
        }
    }
    o << "[fixed]\n\n" << (abs_height ? "[absheight]\n\n" : "");
    return static_cast<bool>(o);
}

} // namespace omsi::routegen
