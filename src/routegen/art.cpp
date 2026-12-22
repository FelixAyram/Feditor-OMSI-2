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

const Rgb kRoofRgb[kRoofs] = {{196, 194, 188}, {152, 148, 142}, {112, 110, 108}, {74, 74, 78},  {176, 92, 66},  {146, 76, 58},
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

std::vector<SliLane> lanes_of(const RoadClass& c, bool left_hand) {
    std::vector<SliLane> v;
    const double rh = c.road_half(), lw = c.lane_dm * 0.1;
    const double sw = c.side_dm * 0.1;
    if (sw > 0) v.push_back({1, -rh - sw * 0.5, (std::min)(2.0, sw * 0.7), 2});
    double x = -rh + c.park_l_dm * 0.1;
    for (int i = 0; i < c.fwd + c.back; ++i) {
        const bool against = left_hand ? i >= c.fwd : i < c.back;
        v.push_back({0, x + lw * 0.5, lw, against ? 1 : 0});
        x += lw;
    }
    if (sw > 0) v.push_back({1, rh + sw * 0.5, (std::min)(2.0, sw * 0.7), 2});
    return v;
}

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

bool write_road(const fs::path& dir, const RoadClass& c, const std::set<int>& kinds, const Palette& pal, bool left_hand) {
    const double rh = c.road_half(), w = rh * 2, vlen = 12.0;
    const int W = w > 9 ? 1024 : 512, H = 1024;
    Canvas t(W, H, pal.asphalt);
    asphalt(t, w, vlen, static_cast<unsigned>(c.fwd * 7 + c.back * 31 + c.lane_dm));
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
                for (int y = 0; y < H; ++y) t.mix(x, y, {58, 58, 60}, 0.12f);
    }
    for (int x = 0; x < X(-rh + 0.35); ++x)
        for (int y = 0; y < H; ++y) t.mix(x, y, {104, 98, 88}, 0.35f), t.mix(W - 1 - x, y, {104, 98, 88}, 0.35f);
    const bool quiet = c.rank == 0 && c.fwd + c.back <= 2;
    double x = -rh + c.park_l_dm * 0.1;
    if (c.rank >= 2 && c.park_l_dm == 0) stripe(-rh + 0.25, -rh + 0.37, 0, vlen, white);
    if (c.rank >= 2 && c.park_r_dm == 0) stripe(rh - 0.37, rh - 0.25, 0, vlen, white);
    const int first = left_hand ? c.fwd : c.back;
    for (int i = 1; i < c.fwd + c.back; ++i) {
        const double at = x + lw * i;
        if (i == first) {
            if (quiet && c.back && !pal.yellow_centre) stripe(at - 0.05, at + 0.05, 0, 3, white), stripe(at - 0.05, at + 0.05, 6, 9, white);
            else if (quiet) continue; // (small streets of Argentina: no line at all)
            else {
                const Rgb col = pal.yellow_centre ? yellow : white;
                stripe(at - 0.18, at - 0.06, 0, vlen, col);
                stripe(at + 0.06, at + 0.18, 0, vlen, col);
            }
        } else {
            stripe(at - 0.06, at + 0.06, 0, 3, white);
            stripe(at - 0.06, at + 0.06, 6, 9, white);
        }
    }
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    const std::string stem = c.stem();
    if (!t.save(dir / "texture" / (stem + ".bmp"))) return false;

    bool all_ok = true;
    for (const int kind : kinds) {
    spline::SplineDefinition d;
    const float R = static_cast<float>(rh), S = static_cast<float>(c.side_dm) * 0.1f;
    const float zr = 0.10f, zs = 0.25f, zb = -0.60f;
    d.textures = {stem + ".bmp", "f4_vereda.bmp", "f4_cordon.bmp", "f4_hormigon.bmp"};
    d.texture_alpha = {0, 0, 0, 0};
    auto strip = [&](int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
        d.profiles.push_back({{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
        d.profile_comments.emplace_back();
    };
    const float vr = 1.f / static_cast<float>(vlen), vs = 1.f / 3.2f, vk = 1.f / 1.f;
    if (S > 0) {
        d.height_profiles.push_back({-R - S, -R, zs, zs});
        strip(1, -R - S, zb, 0.f, -R - S, zs, 0.26f, vs); // (its outer side goes down into the ground)
        strip(1, -R - S, zs, 0.f, -R - 0.15f, zs, (S - 0.15f) * vs, vs);
        strip(2, -R - 0.15f, zs, 0.f, -R, zs, 0.45f, vk);
        strip(2, -R, zs, 0.45f, -R, zr, 0.9f, vk);
    } else {
        strip(0, -R - 0.6f, -0.35f, 0.02f, -R, zr, 0.03f, vr);
    }
    d.height_profiles.push_back({-R, R, zr, zr});
    strip(0, -R, zr, 0.f, 0.f, zr, 0.5f, vr);
    strip(0, 0.f, zr, 0.5f, R, zr, 1.f, vr);
    if (S > 0) {
        d.height_profiles.push_back({R, R + S, zs, zs});
        strip(2, R, zr, 0.9f, R, zs, 0.45f, vk);
        strip(2, R, zs, 0.45f, R + 0.15f, zs, 0.f, vk);
        strip(1, R + 0.15f, zs, 0.f, R + S, zs, (S - 0.15f) * vs, vs);
        strip(1, R + S, zs, 0.f, R + S, zb, 0.26f, vs);
    } else {
        strip(0, R, zr, 0.97f, R + 0.6f, -0.35f, 0.98f, vr);
    }
    // concrete: parapets, decks, the walls of ramps and cuttings
    const float H = S > 0 ? R + S : R + 0.35f, zi = S > 0 ? zs : zr - 0.2f, vc = 0.25f;
    auto wall = [&](float x0, float z0, float x1, float z1) {
        const float l = std::sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
        strip(3, x0, z0, 0.f, x1, z1, l * 0.25f, vc);
    };
    if (kind == 1 || kind == 2) {
        const float top = zi + 0.95f, T = 0.22f, bot = kind == 1 ? -0.9f : -12.f;
        wall(-H - T, bot, -H - T, top);
        wall(-H - T, top, -H, top);
        wall(-H, top, -H, zi);
        wall(H, zi, H, top);
        wall(H, top, H + T, top);
        wall(H + T, top, H + T, bot);
        if (kind == 1) wall(H + T, bot, -H - T, bot);
    } else if (kind > 10) {
        const bool roofed = kind > 40;
        const float g = static_cast<float>(roofed ? kind - 40 : kind - 10) * 0.5f, top = roofed ? g : g + 0.9f, T = 0.25f;
        wall(-H, top, -H, zi);
        wall(H, zi, H, top);
        if (!roofed) { // a parapet above, and paving over the gap the ground leaves behind the wall
            wall(-H - T, g - 0.3f, -H - T, top);
            wall(-H - T, top, -H, top);
            wall(H, top, H + T, top);
            wall(H + T, top, H + T, g - 0.3f);
            strip(1, -H - 10.f, g - 0.12f, 0.f, -H - T, g - 0.02f, 10.f * vs, vs);
            strip(1, H + T, g - 0.02f, 0.f, H + 10.f, g - 0.12f, 10.f * vs, vs);
        }
    } else if (c.rank >= 3 && S == 0.f) { // a motorway: concrete barriers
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
            const double lo = f == 0 ? z0 - 1.5 : z0 + fh * f, hi = z0 + fh * (f + 1);
            const double vt = f == 0 ? 0.5 : 0.0, vb = f == 0 ? 0.5 + 0.5 * (1.0 + 1.5 / fh * 0.06) : 0.5;
            const auto v0 = vert(a, lo, n, 0, ua, (std::min)(vb, 0.999)), v1 = vert(b, lo, n, 0, ub, (std::min)(vb, 0.999));
            const auto v2 = vert(b, hi, n, 0, ub, vt + 0.002), v3 = vert(a, hi, n, 0, ua, vt + 0.002);
            tri(v0, v1, v2, h.facade);
            tri(v0, v2, v3, h.facade);
        }
    }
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
        tri(vert(q[1], z1, e1, 0, 0.01, 0.4), vert(q[2], z1, e1, 0, 0.03, 0.4), vert(r1, z1 + rise, e1, 0, 0.02, 0.1), h.facade);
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

bool write_house_sco(const fs::path& dir, const std::string& stem, o3d::WritableMesh mesh) {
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
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n[collision_mesh]\n" << stem << ".o3d\n\n[mesh]\n"
      << stem << ".o3d\n\n[fixed]\n\n";
    return static_cast<bool>(o);
}

} // namespace omsi::routegen
