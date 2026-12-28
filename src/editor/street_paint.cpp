// See street_paint.hpp.
#include "editor/street_paint.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::street {
namespace fs = std::filesystem;

const PaintFile kPaint[paint_count] = {{"f4c_linea.tga", true},     {"f4c_cordon.tga", false},  {"f4c_solobus.tga", true},   {"f4c_solobus_v.tga", true},
                                       {"f4c_hormigon.tga", false}, {"f4c_ladrillo.tga", false}, {"f4c_azulejo.tga", false},  {"f4c_luz.tga", false},
                                       {"f4c_baranda.tga", true},   {"f4c_reticulado.tga", true}, {"f4c_blanco.tga", false},  {"f4c_lomo.tga", false},
                                       {"f4c_cebra.tga", false},    {"f4c_losa.tga", false},    {"f4c_colores.tga", false},  {"f4c_parada.tga", false},
                                       {"f4c_barrera.tga", false},  {"f4c_asfalto.tga", false},  {"f4c_rampa.tga", false},
                                       {"f4c_senda.tga", true}};

bool is_paint(const std::string& file) {
    return std::any_of(std::begin(kPaint), std::end(kPaint), [&](const auto& p) { return file == p.name; });
}

namespace {
struct Px {
    float r = 0, g = 0, b = 0, a = 1; // 0..255, a 0..1
};
float rnd(int x, int y, unsigned s) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
Px dirty(Px p, float n) { return {p.r + n, p.g + n, p.b + n, p.a}; }

bool save(const fs::path& f, int W, int H, const std::function<Px(int, int)>& at) {
    std::vector<std::uint8_t> d(18 + static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 4);
    d[2] = 2;
    d[12] = static_cast<std::uint8_t>(W & 255), d[13] = static_cast<std::uint8_t>(W >> 8);
    d[14] = static_cast<std::uint8_t>(H & 255), d[15] = static_cast<std::uint8_t>(H >> 8);
    d[16] = 32, d[17] = 8;
    const auto b = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 255.f)); };
    auto* q = d.data() + 18;
    for (int y = H - 1; y >= 0; --y) // (its rows go up)
        for (int x = 0; x < W; ++x) {
            const Px p = at(x, y);
            *q++ = b(p.b), *q++ = b(p.g), *q++ = b(p.r), *q++ = b(p.a * 255.f);
        }
    // (another session of the editor may be reading it: whole or not at all)
    const auto part = fs::path(f).concat(".part");
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        o.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
        if (!o) return false;
    }
    std::error_code ec;
    fs::rename(part, f, ec);
    return !ec || fs::exists(f, ec);
}

// a word drawn w x h, white on black
struct Word {
    int w = 0, h = 0;
    routegen::Image im;
    Word(const char* t, int px, bool bold = true) {
        const routegen::Rgb white{255, 255, 255};
        im.w = 1024, im.h = px * 2;
        im.bgr.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 3, 0);
        w = (std::max)(1, routegen::draw_text(im, t, 0, px, im.w, px, bold, nullptr));
        (void)routegen::draw_text(im, t, 0, px, im.w, px, bold, &white);
        h = im.h;
        // (only the rows with ink)
        int lo = h, hi = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < (std::min)(w + 4, im.w); ++x)
                if (im.at(x, y).r > 100) lo = (std::min)(lo, y), hi = (std::max)(hi, y);
        y0 = lo < hi ? lo : 0, y1 = lo < hi ? hi + 1 : h;
    }
    int y0 = 0, y1 = 0;
    [[nodiscard]] float ink(float u, float v) const { // 0..1 of its box
        if (u < 0 || v < 0 || u >= 1 || v >= 1) return 0.f;
        return im.at(static_cast<int>(u * static_cast<float>(w)), y0 + static_cast<int>(v * static_cast<float>(y1 - y0))).r / 255.f;
    }
};

Px concrete(int x, int y, unsigned s) {
    const float n = (rnd(x, y, s) - 0.5f) * 16.f + (rnd(x / 9, y / 9, s + 1) - 0.5f) * 9.f;
    return dirty({158, 155, 148}, n);
}

bool draw(int k, const fs::path& f) {
    switch (k) {
    case paint_line:
        return save(f, 16, 256, [](int x, int y) { return Px{228, 228, 222, y < 128 && x > 0 && x < 15 ? 0.9f : 0.f}; });
    case paint_kerb:
        return save(f, 64, 128, [](int x, int y) {
            const bool gap = y % 64 < 2;
            return dirty(gap ? Px{70, 68, 62} : y < 64 ? Px{226, 182, 40} : Px{176, 172, 164}, (rnd(x, y, 3) - 0.5f) * 16.f);
        });
    case paint_bus:
    case paint_bus_back: { // 2.4 x 24 m; what is further along the way is further along the picture
        static const Word solo("SOLO", 90), bus("BUS", 90);
        const bool back = k == paint_bus_back;
        return save(f, 128, 1024, [back](int x, int y) {
            float u = (static_cast<float>(x) + 0.5f) / 128.f, v = (static_cast<float>(y) + 0.5f) / 1024.f * 24.f;
            if (back) u = 1.f - u, v = 24.f - v;
            const float a = (std::max)(solo.ink((u - 0.06f) / 0.88f, 1.f - (v - 6.f) / 2.4f), bus.ink((u - 0.14f) / 0.72f, 1.f - (v - 10.f) / 2.4f));
            return Px{228, 228, 222, a * 0.92f};
        });
    }
    case paint_concrete:
        return save(f, 256, 256, [](int x, int y) { return dirty(concrete(x, y, 11), y < 2 || x < 2 ? -26.f : 0.f); });
    case paint_ramp:
        return save(f, 256, 256, [](int x, int y) {
            const int px = x % 128, mid = std::abs(px - 64);
            float n = (rnd(x, y, 51) - 0.5f) * 22.f + (rnd(x / 9, y / 9, 52) - 0.5f) * 12.f;
            if (px < 3 || px > 124 || y < 3) return dirty(Px{74, 72, 68}, n * 0.5f); // the joints
            if (y > 158 && y < 246 && mid < 54) { // ridges that meet in the middle
                const int k = (y + mid / 2) % 16;
                n += k < 6 ? 20.f : k < 9 ? -34.f : 0.f;
            } else if (y > 12 && y <= 150 && mid < 54) { // short bars in rows
                const int bx = (px + (y / 12 % 2) * 7) % 14, by = y % 12;
                n += bx < 9 && by > 2 && by < 7 ? 16.f : bx < 10 && by == 7 ? -30.f : 0.f;
            }
            return dirty(Px{152, 149, 143}, n);
        });
    case paint_worn:
        return save(f, 256, 256, [](int x, int y) {
            float gone = 0.f; // where the wheels took it off, at three sizes, the same on both edges
            for (const int c : {64, 32, 16}) {
                const int n = 256 / c, i = x / c, j = y / c;
                const float a = static_cast<float>(x % c) / static_cast<float>(c), b = static_cast<float>(y % c) / static_cast<float>(c);
                const auto at = [&](int p, int q) { return rnd(p % n, q % n, 60u + static_cast<unsigned>(c)); };
                gone += ((at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b) * (c == 64 ? 0.5f : 0.25f);
            }
            const float g = rnd(x, y, 71);
            const float a = 0.94f - (std::clamp)((gone - 0.56f) * 3.f, 0.f, 0.55f) - (g > 0.93f ? 0.35f : 0.f);
            return Px{222 + (g - 0.5f) * 12.f, 222 + (g - 0.5f) * 12.f, 216 + (g - 0.5f) * 12.f, a};
        });
    case paint_asphalt:
        return save(f, 256, 256, [](int x, int y) { return Px{96 + (rnd(x, y, 41) - 0.5f) * 34.f, 97 + (rnd(x, y, 41) - 0.5f) * 34.f, 99 + (rnd(x, y, 41) - 0.5f) * 34.f}; });
    case paint_slab:
        return save(f, 256, 256, [](int x, int y) { return dirty(concrete(x, y, 17), (y % 128 < 3 ? -46.f : 10.f)); });
    case paint_brick:
        return save(f, 256, 256, [](int x, int y) {
            const int row = y / 16, bx = (x + (row & 1) * 16) / 32;
            const bool joint = y % 16 < 2 || (x + (row & 1) * 16) % 32 < 2;
            return joint ? dirty({176, 168, 154}, (rnd(x, y, 5) - 0.5f) * 14.f) : dirty({158, 82, 58}, (rnd(bx, row, 6) - 0.5f) * 46.f + (rnd(x, y, 7) - 0.5f) * 14.f);
        });
    case paint_tiles:
        return save(f, 256, 256, [](int x, int y) {
            const bool joint = x % 32 < 2 || y % 32 < 2;
            return joint ? Px{150, 150, 144} : dirty({222, 222, 212}, (rnd(x / 32, y / 32, 8) - 0.5f) * 18.f + (rnd(x, y, 9) - 0.5f) * 5.f);
        });
    case paint_light:
        return save(f, 32, 128, [](int x, int y) { return y > 40 && y < 88 && x > 3 && x < 28 ? Px{255, 250, 228} : Px{120, 118, 112}; });
    case paint_rail: // 2 m along, 1.1 m up: u across is up here (0 top), v along
        return save(f, 128, 256, [](int x, int y) {
            const bool on = x < 9 || (x > 60 && x < 65) || x > 119 || y < 10 || (y % 32 < 4);
            return Px{104, 108, 112, on ? 1.f : 0.f};
        });
    case paint_truss: // 5 m along, 4.6 m up
        return save(f, 256, 256, [](int x, int y) {
            const float u = static_cast<float>(x) / 256.f, v = static_cast<float>(y) / 256.f;
            const float dia = std::fabs(u - (v < 0.5f ? 1.f - 2.f * v : 2.f * v - 1.f));
            const bool on = x < 18 || x > 236 || y < 8 || y > 248 || std::fabs(v - 0.5f) < 0.022f || dia < 0.055f;
            const bool rivet = on && (x % 12 == 5) && (y % 12 == 5);
            return dirty({78, 102, 98, on ? 1.f : 0.f}, rivet ? 40.f : (rnd(x, y, 21) - 0.5f) * 12.f);
        });
    case paint_white:
        return save(f, 32, 32, [](int x, int y) { return dirty({226, 226, 220}, (rnd(x, y, 31) - 0.5f) * 14.f); });
    case paint_bump: // yellow and black, slanting
        return save(f, 256, 256, [](int x, int y) {
            const bool yellow = ((x + y) / 64) % 2 == 0;
            return dirty(yellow ? Px{230, 184, 36} : Px{54, 54, 56}, (rnd(x, y, 33) - 0.5f) * 20.f);
        });
    case paint_table:
        return save(f, 256, 64, [](int x, int y) { return dirty(x % 256 < 128 ? Px{230, 230, 224} : Px{150, 74, 58}, (rnd(x, y, 35) - 0.5f) * 16.f); });
    case paint_colours: {
        static const Px c[8] = {{150, 154, 158}, {46, 48, 52}, {116, 84, 56}, {226, 226, 222}, {232, 184, 40}, {40, 92, 168}, {190, 44, 38}, {52, 122, 74}};
        return save(f, 64, 256, [](int x, int y) { return dirty(c[y / 32], (rnd(x, y, 37) - 0.5f) * (y / 32 == 2 ? 30.f : 8.f)); });
    }
    case paint_sign: {
        static const Word stop("PARADA", 60), bus("BUS", 60);
        return save(f, 512, 512, [](int x, int y) {
            const int cx = x / 128, cy = y / 128;
            const float u = static_cast<float>(x % 128) / 128.f, v = static_cast<float>(y % 128) / 128.f;
            const auto mix = [](Px a, Px b, float t) { return Px{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; };
            const Px white{236, 236, 232};
            if (cy == 0 && cx < 4) { // the stop's sign, two cells wide: 0-1 the words, 2 the bus
                if (cx < 2) {
                    const float w = (static_cast<float>(x) / 256.f - 0.08f) / 0.84f;
                    return mix({30, 78, 158}, white, stop.ink(w, (v - 0.3f) / 0.4f));
                }
                if (cx == 2) {
                    const bool body = u > 0.2f && u < 0.8f && v > 0.16f && v < 0.8f, glass = u > 0.27f && u < 0.73f && v > 0.26f && v < 0.52f;
                    const bool lamp = v > 0.62f && v < 0.7f && ((u > 0.27f && u < 0.36f) || (u > 0.64f && u < 0.73f));
                    const bool wheel = v >= 0.8f && v < 0.88f && ((u > 0.26f && u < 0.38f) || (u > 0.62f && u < 0.74f));
                    return (body && !glass && !lamp) || wheel ? white : Px{30, 78, 158};
                }
                return mix({232, 184, 40}, {30, 30, 32}, bus.ink((u - 0.1f) / 0.8f, (v - 0.3f) / 0.4f));
            }
            if (cy == 1 && cx == 0) { // a plan with its lines
                const bool a = std::fabs(v - 0.3f - 0.25f * u) < 0.02f, b = std::fabs(u - 0.55f) < 0.015f, c = std::fabs(v - 0.75f + 0.3f * u) < 0.018f;
                return u < 0.05f || u > 0.95f || v < 0.05f || v > 0.95f ? Px{60, 62, 66} : a ? Px{200, 40, 40} : b ? Px{40, 110, 180} : c ? Px{50, 150, 80} : white;
            }
            if (cy == 1 && cx == 1) return dirty({168, 192, 198}, (u + v) * 26.f); // glass
            if (cy == 1 && cx == 2) { // an advert
                const float r = std::hypot(u - 0.5f, v - 0.42f);
                return r < 0.22f ? Px{246, 206, 70} : v > 0.72f ? Px{34, 40, 60} : Px{218, 86, 60};
            }
            return dirty({96, 98, 102}, (rnd(x, y, 41) - 0.5f) * 8.f);
        });
    }
    case paint_barrier: // 4 bands: red and white, black, grey, a red lamp
        return save(f, 256, 256, [](int x, int y) {
            const int b = y / 64;
            const Px p = b == 0 ? (x < 128 ? Px{200, 34, 30} : Px{232, 232, 228}) : b == 1 ? Px{30, 30, 32} : b == 2 ? Px{150, 152, 154} : Px{255, 48, 34};
            return dirty(p, (rnd(x, y, 43) - 0.5f) * 8.f);
        });
    default: return false;
    }
}
} // namespace

bool write_paint(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    for (int k = 0; k < paint_count; ++k)
        if (!fs::exists(dir / kPaint[k].name, ec)) ok = draw(k, dir / kPaint[k].name) && ok;
    return ok;
}

} // namespace omsi::street
