// See stop_models.hpp.
#include "routegen/stop_models.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <tuple>

#include "routegen/name_plates.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

// ---- drawing in metres ----

class Brush { // on a box of a picture; y down
public:
    Brush(Image& im, double x, double y, double k) : im_(im), x_(x), y_(y), k_(k) {}
    template <class F> void shape(double x0, double y0, double x1, double y1, Rgb c, F&& in) { // where in(x, y) says so
        const int a0 = (std::max)(0, static_cast<int>(std::floor(x_ + x0 * k_))), a1 = (std::min)(im_.w, static_cast<int>(std::ceil(x_ + x1 * k_)));
        const int b0 = (std::max)(0, static_cast<int>(std::floor(y_ + y0 * k_))), b1 = (std::min)(im_.h, static_cast<int>(std::ceil(y_ + y1 * k_)));
        for (int q = b0; q < b1; ++q)
            for (int p = a0; p < a1; ++p) {
                int n = 0;
                for (int i = 0; i < 16; ++i) n += in((p + (i % 4 + 0.5) / 4 - x_) / k_, (q + (i / 4 + 0.5) / 4 - y_) / k_) ? 1 : 0;
                if (n) dab(p, q, c, n / 16.0);
            }
    }
    void rect(double x, double y, double w, double h, Rgb c) {
        shape(x, y, x + w, y + h, c, [&](double p, double q) { return p >= x && q >= y && p < x + w && q < y + h; });
    }
    void rounded(double x, double y, double w, double h, double r, Rgb c) {
        r = (std::min)({r, w / 2, h / 2});
        shape(x, y, x + w, y + h, c, [&](double p, double q) {
            const double u = (std::max)({x + r - p, p - (x + w - r), 0.0}), v = (std::max)({y + r - q, q - (y + h - r), 0.0});
            return u * u + v * v <= r * r;
        });
    }
    void disc(double x, double y, double r, Rgb c, double inner = 0) {
        shape(x - r, y - r, x + r, y + r, c, [&](double p, double q) {
            const double d = (p - x) * (p - x) + (q - y) * (q - y);
            return d <= r * r && d >= inner * inner;
        });
    }
    void slant(double x0, double y0, double x1, double y1, double wide, Rgb c) { // a line
        const double dx = x1 - x0, dy = y1 - y0, l = (std::max)(1e-9, dx * dx + dy * dy), r = wide / 2;
        shape((std::min)(x0, x1) - r, (std::min)(y0, y1) - r, (std::max)(x0, x1) + r, (std::max)(y0, y1) + r, c, [&](double p, double q) {
            const double t = (std::clamp)(((p - x0) * dx + (q - y0) * dy) / l, 0.0, 1.0), u = p - x0 - dx * t, v = q - y0 - dy * t;
            return u * u + v * v <= r * r;
        });
    }
    void shade(double x, double y, double w, double h, Rgb a, Rgb b) { // from a down to b
        for (int q = static_cast<int>(y_ + y * k_); q < y_ + (y + h) * k_ && q < im_.h; ++q) {
            const float t = static_cast<float>((std::clamp)((q - y_ - y * k_) / (h * k_), 0.0, 1.0));
            for (int p = static_cast<int>(x_ + x * k_); p < x_ + (x + w) * k_ && p < im_.w; ++p) dab(p, q, {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}, 1);
        }
    }
    // its capitals so high
    bool text(double x, double y, double w, double cap, const std::string& s, Rgb ink, Letters face = Letters::bold, int align = 0, const std::string& cc = {}) {
        return fit_text(im_, static_cast<int>(std::lround(x_ + x * k_)), static_cast<int>(std::lround(y_ + y * k_)), static_cast<int>(std::lround(w * k_)), (std::max)(3, static_cast<int>(std::lround(cap * k_))), s, ink, face, align, cc);
    }

    [[nodiscard]] Brush inside(double x, double y) const { return Brush(im_, x_ + x * k_, y_ + y * k_, k_); } // the same from there on

private:
    void dab(int x, int y, Rgb c, double a) {
        if (x < 0 || y < 0 || x >= im_.w || y >= im_.h) return;
        auto* p = &im_.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im_.w) + static_cast<std::size_t>(x)) * 3];
        const float ink[3] = {c.b, c.g, c.r};
        for (int i = 0; i < 3; ++i) p[i] = static_cast<std::uint8_t>((std::clamp)(p[i] + (ink[i] - p[i]) * a + 0.5, 0.0, 255.0));
    }
    Image& im_;
    double x_, y_, k_;
};

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr Rgb kInk{28, 28, 30}, kPaper{240, 240, 236};
Rgb mixed(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
double light(Rgb c) { return c.r * 0.3 + c.g * 0.59 + c.b * 0.11; }
Rgb over(Rgb ground) { return light(ground) > 140 ? kInk : kPaper; } // the ink that is read on it
double grain(int x, int y, int salt) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + static_cast<std::uint32_t>(salt) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
}

// ---- the pictures every map shares: 8 x 8 cells of 128 points, the last three rows four posters ----
enum Cell : int { // (first those of Coat, in its order)
    cDark, cSteel, cWhite, cBlack, cRed, cGreen, cBlue, cYellow, cOrange, cCream, cGrey, cTeal, cNavy, cWood, cMosaic, cRoof,
    cLamp, cSlats, cConcrete, cWorn, cBrick, cTiles, cShingle, cRibs, cRibsBlue, cRibsGreen, cRibsCream, cPoly, cDotsYellow, cDotsGrey, cDotsBuff, cBarsYellow,
    cBarsGrey, cBarsBuff, cPaper, cMap, cGrille, cHoles, cFloor, cUnder, cCells,
    cPoster = 100
};
constexpr int kKit = 1024, kCell = 128, kEdge = 4; // (its pattern goes on round it: nothing of its neighbours shows)
// how much of the world one of them is, m; 0 all the same colour
double metres_of(int c) {
    switch (c) {
    case cConcrete: case cWorn: case cFloor: return 2.0;
    case cMosaic: return 2.14; // (as high as the wall it is on)
    case cWood: case cBrick: case cTiles: case cShingle: case cRibs: case cRibsBlue: case cRibsGreen: case cRibsCream: case cPoly: return 1.0;
    case cSlats: case cHoles: return 0.5;
    case cDotsYellow: case cDotsGrey: case cDotsBuff: case cBarsYellow: case cBarsGrey: case cBarsBuff: return 0.4;
    default: return 0;
    }
}
constexpr Rgb kCoats[] = {{52, 55, 59}, {150, 154, 157}, {226, 227, 223}, {26, 27, 29}, {176, 28, 34}, {24, 84, 58}, {22, 84, 158}, {240, 188, 24}, {216, 104, 32}, {214, 204, 178}, {118, 121, 124}, {0, 118, 120}, {20, 40, 78}};

Rgb cell_ink(int c, double u, double v, int px, int py) { // u, v: 0..1 across its pattern
    const double n = grain(px, py, c);
    const auto speck = [&](Rgb b, double by) { const float d = static_cast<float>((n - 0.5) * by); return Rgb{b.r + d, b.g + d, b.b + d}; };
    const auto wave = [](double x) { return 0.5 + 0.5 * std::cos(x * 2 * kPi); };
    if (c <= cNavy) return speck(kCoats[c], 5);
    switch (c) {
    case cWood: { // boards, upright, 12.5 cm
        const double b = u * 8, in = b - std::floor(b);
        const int k = static_cast<int>(b);
        const float t = static_cast<float>(0.82 + 0.22 * grain(k, 3, 7) + 0.07 * std::sin((v * 2 + grain(k, 1, 9)) * 2 * kPi + in * 5) + (n - 0.5) * 0.08);
        const float dark = in < 0.05 || in > 0.95 ? 0.5f : 1.f;
        return {140 * t * dark, 98 * t * dark, 62 * t * dark};
    }
    case cMosaic: { // little squares of glass: waves, a sun, a rim
        const int x = static_cast<int>(u * 40), y = static_cast<int>(v * 40);
        const double fu = u * 40 - x, fv = v * 40 - y;
        if (fu < 0.14 || fv < 0.14) return {188, 184, 172};
        const double cx = (x + 0.5) / 40, cy = (y + 0.5) / 40, r = std::hypot(cx - 0.5, cy - 0.4), hill = 0.68 + 0.08 * std::sin(cx * 4 * kPi), low = hill + 0.13 + 0.03 * std::sin(cx * 6 * kPi);
        Rgb b = cy < 0.05 || cy > 0.95 ? Rgb{186, 44, 40} : r < 0.13 ? Rgb{240, 176, 40} : r < 0.22 && std::fmod(std::atan2(cy - 0.4, cx - 0.5) / kPi * 8 + 8, 1.0) < 0.5 ? Rgb{232, 140, 40} : cy > low ? Rgb{24, 92, 150} : cy > hill ? Rgb{70, 160, 188} : Rgb{206, 218, 214};
        const float t = static_cast<float>(0.86 + 0.26 * grain(x, y, 5));
        return {b.r * t, b.g * t, b.b * t};
    }
    case cRoof: return speck({176, 180, 182}, 8);
    case cLamp: return {250, 246, 226};
    case cSlats: { // of a bench, along u
        const double b = v * 5, in = b - std::floor(b);
        const float t = static_cast<float>(0.92 + 0.12 * std::sin(u * 4 * kPi + std::floor(b) * 2) + (n - 0.5) * 0.08);
        return in > 0.84 ? Rgb{30, 24, 20} : Rgb{158 * t, 108 * t, 66 * t};
    }
    case cConcrete: case cWorn: case cFloor: {
        const double big = 0.5 * wave(u + 0.3 * wave(v)) + 0.5 * wave(2 * v + u);
        float t = static_cast<float>(0.94 + 0.05 * big + (n - 0.5) * 0.07);
        if (c == cWorn) t -= static_cast<float>(0.10 * wave(3 * u) * v + (grain(px / 2, py / 9, 3) > 0.94 ? 0.12 : 0.0));
        if (c == cFloor && (std::fmod(u * 4, 1.0) < 0.02 || std::fmod(v * 4, 1.0) < 0.02)) t *= 0.84f;
        const Rgb b = c == cFloor ? Rgb{172, 170, 164} : Rgb{178, 175, 167};
        return {b.r * t, b.g * t, b.b * t};
    }
    case cBrick: { // 25 x 8.3 cm
        const double row = v * 12;
        const int y = static_cast<int>(row);
        const double col = u * 4 + (y % 2) * 0.5, fu = col - std::floor(col), fv = row - y;
        const int x = static_cast<int>(col) % 4;
        if (fu < 0.05 || fv < 0.13) return speck({188, 180, 168}, 14);
        const float t = static_cast<float>(0.80 + 0.34 * grain(x, y, 11) + (n - 0.5) * 0.12);
        return {162 * t, 82 * t, 60 * t};
    }
    case cTiles: { // in rows, their round ends down
        const double row = v * 5, col = u * 6;
        const int y = static_cast<int>(row), x = static_cast<int>(col);
        const double fu = col - x, fv = row - y;
        const float t = static_cast<float>((0.70 + 0.34 * std::sin(fu * kPi)) * (0.90 + 0.20 * grain(x, y, 13)) * (fv > 0.88 ? 0.62 : 1.0) + (n - 0.5) * 0.06);
        return {184 * t, 92 * t, 62 * t};
    }
    case cShingle: {
        const double row = v * 6;
        const int y = static_cast<int>(row);
        const double col = u * 5 + (y % 2) * 0.5, fu = col - std::floor(col), fv = row - y;
        const float t = static_cast<float>((0.84 + 0.26 * grain(static_cast<int>(col) % 5, y, 17)) * (fv > 0.88 || fu < 0.05 ? 0.66 : 1.0) + (n - 0.5) * 0.08);
        return {92 * t, 90 * t, 88 * t};
    }
    case cRibs: case cRibsBlue: case cRibsGreen: case cRibsCream: { // corrugated sheet, its waves along v
        const Rgb b = c == cRibs ? Rgb{176, 180, 182} : c == cRibsBlue ? Rgb{44, 104, 172} : c == cRibsGreen ? Rgb{46, 112, 78} : Rgb{214, 204, 180};
        const float t = static_cast<float>(0.80 + 0.30 * wave(u * 12) + (n - 0.5) * 0.04 - (grain(px, py / 24, 21) > 0.97 ? 0.10 : 0.0));
        return {b.r * t, b.g * t, b.b * t};
    }
    case cPoly: { // sheets of milky plastic with their chambers
        const float t = static_cast<float>(0.95 + 0.05 * wave(u * 30) + (n - 0.5) * 0.02);
        return u < 0.02 || u > 0.98 ? Rgb{120, 128, 134} : Rgb{176 * t, 206 * t, 218 * t};
    }
    case cDotsYellow: case cDotsGrey: case cDotsBuff: case cBarsYellow: case cBarsGrey: case cBarsBuff: {
        const bool dots = c <= cDotsBuff;
        const int tone = dots ? c - cDotsYellow : c - cBarsYellow;
        const Rgb b = tone == 0 ? Rgb{226, 178, 36} : tone == 1 ? Rgb{206, 205, 198} : Rgb{206, 168, 120};
        double up = 0; // how it catches the light
        if (dots) {
            const double x = std::fmod(u * 6, 1.0) - 0.5, y = std::fmod(v * 6, 1.0) - 0.5, r = std::hypot(x, y);
            up = r < 0.3 ? 0.10 - (x + y) * 0.35 : r < 0.42 ? -0.18 : 0;
        } else {
            const double x = std::fmod(v * 4, 1.0) - 0.5;
            up = std::fabs(x) < 0.24 ? 0.10 - x * 0.4 : std::fabs(x) < 0.34 ? -0.20 : 0;
        }
        if (u < 0.012 || v < 0.012 || u > 0.988 || v > 0.988) up = -0.25;
        const float t = static_cast<float>(0.92 + up + (n - 0.5) * 0.07);
        return {b.r * t, b.g * t, b.b * t};
    }
    case cGrille: return std::fmod(v * 14, 1.0) < 0.4 ? Rgb{70, 74, 78} : Rgb{206, 208, 206};
    case cHoles: { // punched steel
        const double x = std::fmod(u * 16 + (static_cast<int>(v * 16) % 2) * 0.5, 1.0) - 0.5, y = std::fmod(v * 16, 1.0) - 0.5;
        return x * x + y * y < 0.09 ? Rgb{58, 62, 66} : speck({164, 168, 170}, 6);
    }
    case cUnder: return speck({204, 206, 204}, 5);
    default: return {200, 60, 200};
    }
}

void draw_posters(Image& im, int which, int x, int y, int w, int h) { // things to look at, nobody's: 1.2 x 1.8 m
    Brush b(im, x, y, w / 1.2);
    const double W = 1.2, H = static_cast<double>(h) / w * 1.2;
    const auto lines = [&](double y0, Rgb c, std::initializer_list<double> l) {
        for (const double q : l) b.rounded(W / 2 - q / 2, y0, q, 0.035, 0.017, c), y0 += 0.075;
    };
    if (which == 0) { // the sea
        b.shade(0, 0, W, 0.95, {58, 160, 206}, {250, 222, 170});
        b.disc(0.82, 0.52, 0.17, {255, 240, 190});
        b.shade(0, 0.95, W, 0.42, {20, 116, 150}, {70, 190, 190});
        b.shape(0, 1.2, W, H, {238, 214, 160}, [&](double p, double q) { return q > 1.36 - 0.10 * std::sin(p * 2.6); });
        const Rgb trunk{88, 62, 44}, leaf{22, 92, 62};
        b.slant(0.20, 1.55, 0.30, 0.62, 0.055, trunk);
        for (const double a : {-2.9, -2.4, -1.9, -1.2, -0.7, -0.25, 0.15, 3.3})
            b.shape(-0.1, 0.1, 0.9, 1.2, leaf, [&](double p, double q) {
                const double u = (p - 0.30) * std::cos(a) + (q - 0.62) * std::sin(a), v = -(p - 0.30) * std::sin(a) + (q - 0.62) * std::cos(a) + u * u * (std::cos(a) > 0 ? -0.9 : 0.9);
                return u > 0 && u < 0.36 && std::fabs(v) < 0.045 * (1 - u / 0.38);
            });
        lines(1.58, {120, 92, 56}, {0.8, 0.5});
    } else if (which == 1) { // a cup of coffee
        b.shade(0, 0, W, H, {232, 122, 44}, {196, 70, 30});
        b.disc(0.6, 0.86, 0.44, {240, 156, 74});
        b.disc(0.93, 0.93, 0.15, kPaper, 0.09);
        b.shape(0.2, 0.7, 1.0, 1.25, kPaper, [&](double p, double q) { return q > 0.74 && q < 1.2 && std::fabs(p - 0.6) < 0.31 - (q > 1.0 ? (q - 1.0) * (q - 1.0) * 3.2 : 0.0); });
        b.shape(0.2, 0.6, 1.0, 0.9, {92, 50, 28}, [&](double p, double q) { return (p - 0.6) * (p - 0.6) / 0.080 + (q - 0.745) * (q - 0.745) / 0.0022 < 1; });
        b.rounded(0.2, 1.23, 0.8, 0.05, 0.025, kPaper);
        for (const double c : {0.46, 0.6, 0.74})
            b.shape(c - 0.1, 0.32, c + 0.1, 0.66, {252, 214, 170}, [&](double p, double q) { return q > 0.34 && q < 0.64 && std::fabs(p - c - 0.035 * std::sin(q * 21)) < 0.014; });
        lines(1.44, kPaper, {0.86, 0.6, 0.36});
    } else if (which == 2) { // a night of music
        b.shade(0, 0, W, H, {34, 18, 74}, {150, 32, 110});
        for (const auto& [x0, x1, c] : {std::tuple<double, double, Rgb>{0.15, 0.55, {120, 90, 200}}, {0.6, 0.35, {200, 90, 180}}, {1.05, 0.75, {90, 130, 220}}})
            b.shape(0, 0, W, 1.4, c, [&](double p, double q) { const double t = q / 1.35; return t < 1 && std::fabs(p - (x0 + (x1 - x0) * t)) < 0.02 + 0.12 * t; });
        b.disc(0.6, 0.62, 0.25, {248, 196, 40});
        b.shape(0.3, 0.3, 0.9, 0.95, {34, 18, 74}, [&](double p, double q) { const double a = std::atan2(q - 0.62, p - 0.6) + kPi / 2, r = std::hypot(p - 0.6, q - 0.62), s = std::fabs(std::remainder(a, 2 * kPi / 5)) / (kPi / 5); return r < 0.19 - 0.115 * s * (1.35 - 0.35 * s); });
        for (int i = 0; i < 15; ++i) {
            const double cx = 0.055 + i * 0.0775, cy = 1.32 + 0.05 * std::sin(i * 2.3);
            b.disc(cx, cy, 0.052, {14, 8, 26});
            b.rect(cx - 0.05, cy + 0.03, 0.1, 0.3, {14, 8, 26});
            if (i % 3 == 0) b.slant(cx, cy + 0.08, cx + 0.05, cy - 0.17, 0.022, {14, 8, 26});
        }
        b.rect(0, 1.42, W, H - 1.42, {14, 8, 26});
        lines(1.52, {248, 196, 40}, {0.84, 0.56, 0.4});
    } else { // fruit
        b.shade(0, 0, W, H, {176, 214, 84}, {96, 164, 60});
        const auto slice = [&](double x0, double y0, double r, Rgb skin, Rgb flesh) {
            b.disc(x0, y0, r, skin), b.disc(x0, y0, r * 0.90, {252, 244, 214}), b.disc(x0, y0, r * 0.83, flesh);
            for (int i = 0; i < 5; ++i) { const double a = i * kPi / 5 + 0.3; b.slant(x0 - std::cos(a) * r * 0.83, y0 - std::sin(a) * r * 0.83, x0 + std::cos(a) * r * 0.83, y0 + std::sin(a) * r * 0.83, r * 0.05, {252, 244, 214}); }
        };
        slice(0.40, 0.46, 0.31, {240, 130, 20}, {250, 164, 40}), slice(0.86, 0.80, 0.25, {206, 30, 60}, {236, 84, 90}), slice(0.36, 1.10, 0.22, {238, 206, 40}, {250, 230, 110});
        lines(1.45, kPaper, {0.9, 0.62, 0.42});
    }
    for (int q = y; q < y + h; ++q) // (printed paper: a little grain)
        for (int p = x; p < x + w; ++p) {
            auto* d = &im.bgr[(static_cast<std::size_t>(q) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(p)) * 3];
            for (int i = 0; i < 3; ++i) d[i] = static_cast<std::uint8_t>((std::clamp)(d[i] + (grain(p, q, 77) - 0.5) * 6, 0.0, 255.0));
        }
}

void draw_paper(Brush& b, double w, double h, unsigned seed, Rgb head) { // a timetable: hours and minutes
    b.rect(0, 0, w, h, {236, 236, 230});
    b.rect(0, 0, w, h * 0.13, head);
    const int rows = 17;
    const double top = h * 0.17, step = (h - top - h * 0.03) / rows;
    for (int r = 0; r < rows; ++r) {
        const double y = top + r * step;
        if (r % 2) b.rect(w * 0.04, y, w * 0.92, step, {218, 224, 230});
        b.rect(w * 0.07, y + step * 0.22, w * 0.07, step * 0.55, {40, 40, 44});
        const int n = 2 + static_cast<int>(grain(r, static_cast<int>(seed), 3) * 5);
        for (int i = 0; i < n; ++i) b.rect(w * (0.20 + 0.11 * i), y + step * 0.25, w * 0.065, step * 0.46, {96, 98, 104});
    }
}
void draw_map(Brush& b, double w, double h) { // the lines round about
    b.rect(0, 0, w, h, {234, 232, 222});
    for (int i = 0; i < 9; ++i) b.slant(0, h * (0.08 + i * 0.12), w, h * (0.02 + i * 0.125), 0.004, {206, 204, 194}), b.slant(w * (0.05 + i * 0.12), 0, w * (0.0 + i * 0.13), h, 0.004, {206, 204, 194});
    b.shape(0, 0, w, h, {160, 200, 220}, [&](double p, double q) { return std::fabs(q / h - 0.72 - 0.08 * std::sin(p / w * 5)) < 0.05; });
    b.rounded(w * 0.12, h * 0.2, w * 0.2, h * 0.16, 0.02, {184, 210, 160});
    const Rgb c[] = {{196, 36, 44}, {0, 92, 168}, {0, 124, 78}, {232, 122, 22}};
    const double way[4][5] = {{0.15, 0.3, 0.45, 0.5, 0.62}, {0.85, 0.7, 0.45, 0.4, 0.2}, {0.55, 0.52, 0.45, 0.3, 0.32}, {0.3, 0.55, 0.45, 0.75, 0.85}};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k) b.slant(w * (0.04 + 0.23 * k), h * way[i][k], w * (0.27 + 0.23 * k), h * way[i][k + 1], w * 0.022, c[i]);
    b.disc(w * 0.5, h * 0.45, w * 0.045, kInk), b.disc(w * 0.5, h * 0.45, w * 0.028, kPaper);
    b.rect(0, 0, w, h * 0.07, {40, 66, 104});
}

// ---- pictures of a bus ----
void draw_bus(Brush& b, Bus what, double x, double y, double s, Rgb ink, Rgb ground) { // in a square of s
    const auto r = [&](double a, double c, double w, double h, double round, Rgb col) { b.rounded(x + a * s, y + c * s, w * s, h * s, round * s, col); };
    if (what == Bus::tram) {
        for (const double q : {-1.0, 1.0}) b.slant(x + 0.5 * s, y + 0.03 * s, x + (0.5 + q * 0.12) * s, y + 0.10 * s, 0.022 * s, ink), b.slant(x + (0.5 + q * 0.12) * s, y + 0.10 * s, x + 0.5 * s, y + 0.17 * s, 0.022 * s, ink);
        r(0.30, 0.01, 0.40, 0.025, 0.01, ink);
        r(0.23, 0.17, 0.54, 0.68, 0.12, ink), r(0.36, 0.21, 0.28, 0.06, 0.02, ground), r(0.29, 0.31, 0.42, 0.27, 0.03, ground);
        for (const double q : {0.33, 0.67}) b.disc(x + q * s, y + 0.70 * s, 0.045 * s, ground);
        r(0.10, 0.93, 0.80, 0.03, 0.01, ink);
        for (const double q : {-1.0, 1.0}) b.slant(x + (0.5 + q * 0.17) * s, y + 0.85 * s, x + (0.5 + q * 0.24) * s, y + 0.94 * s, 0.035 * s, ink);
    } else if (what == Bus::front) {
        r(0.17, 0.10, 0.66, 0.74, 0.10, ink);
        r(0.32, 0.15, 0.36, 0.07, 0.02, ground);
        r(0.24, 0.27, 0.52, 0.29, 0.03, ground);
        for (const double q : {0.27, 0.73}) b.disc(x + q * s, y + 0.70 * s, 0.052 * s, ground);
        for (const double q : {0.06, 0.875}) r(q, 0.30, 0.065, 0.19, 0.03, ink);
        for (const double q : {0.23, 0.63}) r(q, 0.80, 0.14, 0.13, 0.03, ink);
    } else if (what == Bus::side) {
        r(0.03, 0.22, 0.94, 0.56, 0.07, ink);
        for (int i = 0; i < 4; ++i) r(0.09 + 0.19 * i, 0.30, 0.155, 0.18, 0.015, ground);
        r(0.85, 0.30, 0.08, 0.24, 0.015, ground);
        for (const double q : {0.25, 0.73}) b.disc(x + q * s, y + 0.78 * s, 0.125 * s, ground), b.disc(x + q * s, y + 0.78 * s, 0.092 * s, ink), b.disc(x + q * s, y + 0.78 * s, 0.034 * s, ground);
    } else if (what == Bus::h) {
        r(0.24, 0.18, 0.13, 0.64, 0, ink), r(0.63, 0.18, 0.13, 0.64, 0, ink), r(0.3, 0.435, 0.4, 0.13, 0, ink);
    } else if (what == Bus::d) {
        b.disc(x + 0.5 * s, y + 0.5 * s, 0.46 * s, ink);
        b.text(x + 0.2 * s, y + 0.24 * s, 0.6 * s, 0.52 * s, "D", ground);
    }
}

} // namespace

// ---- a tile's picture ----

int StopSheet::add(const std::string& key, double wide, double tall, Draw draw, bool glow) {
    for (std::size_t i = 0; i < faces_.size(); ++i)
        if (faces_[i].key == key) return static_cast<int>(i);
    Face f;
    f.key = key, f.wide = wide, f.tall = tall, f.draw = std::move(draw), f.glow = glow;
    faces_.push_back(std::move(f));
    return static_cast<int>(faces_.size()) - 1;
}
int StopSheet::plain(Rgb c, bool glow) {
    char key[40];
    std::snprintf(key, sizeof(key), "c%d,%d,%d,%d", static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b), glow ? 1 : 0);
    const int i = add(key, 0.04, 0.04, [c](Brush& b) { b.rect(0, 0, 0.04, 0.04, c); }, glow);
    faces_[static_cast<std::size_t>(i)].plain = true;
    return i;
}
bool StopSheet::lit() const {
    return std::any_of(faces_.begin(), faces_.end(), [](const Face& f) { return f.glow; });
}
void StopSheet::uv(int face, float u, float v, float out[2]) const {
    const Face& f = faces_[static_cast<std::size_t>(face)];
    if (f.plain) u = v = 0.5f;
    // (half a point off its edge)
    out[0] = (static_cast<float>(f.x) + 0.5f + u * static_cast<float>(f.w - 1)) / static_cast<float>(w_);
    out[1] = (static_cast<float>(f.y) + 0.5f + v * static_cast<float>(f.h - 1)) / static_cast<float>(h_);
}
bool StopSheet::draw(Image& day, Image& night) {
    if (faces_.empty()) return false;
    std::vector<std::size_t> by(faces_.size());
    for (std::size_t i = 0; i < by.size(); ++i) by[i] = i;
    std::stable_sort(by.begin(), by.end(), [&](std::size_t a, std::size_t b) { return faces_[a].tall > faces_[b].tall; });
    constexpr int kGap = 4;
    double k = 290; // points a metre, as many as there is room for
    for (;; k *= 0.86) {
        bool fits = false;
        for (const auto& [w, h] : {std::pair{256, 256}, {512, 256}, {512, 512}, {1024, 256}, {1024, 512}, {1024, 1024}, {2048, 1024}}) {
            int x = kGap / 2, y = kGap / 2, row = 0;
            bool in = true;
            for (const std::size_t i : by) {
                Face& f = faces_[i];
                f.w = f.plain ? 6 : (std::max)(4, static_cast<int>(std::lround(f.wide * k))), f.h = f.plain ? 6 : (std::max)(4, static_cast<int>(std::lround(f.tall * k)));
                in = in && f.w + kGap <= w;
                if (x + f.w + kGap > w) x = kGap / 2, y += row + kGap, row = 0;
                f.x = x, f.y = y, x += f.w + kGap, row = (std::max)(row, f.h);
            }
            if (!in || y + row + kGap > h) continue;
            w_ = w, h_ = h, fits = true;
            break;
        }
        if (fits || k < 12) break;
    }
    if (!w_) return false;
    const auto blank = [](Image& im, int w, int h, std::uint8_t v) { im.w = w, im.h = h, im.bgr.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3, v); };
    blank(day, w_, h_, 128), blank(night, w_ / 2, h_ / 2, 0);
    const auto at = [](Image& im, int x, int y) { return &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3]; };
    for (const std::size_t i : by) {
        const Face& f = faces_[i];
        // (drawn on its own, then put in with its edge once more round it: the smaller sizes take their colour from there)
        Image one;
        blank(one, f.w, f.h, 200);
        Brush b(one, 0, 0, f.plain ? 200.0 : f.w / f.wide);
        f.draw(b);
        for (int y = -kGap / 2; y < f.h + kGap / 2; ++y)
            for (int x = -kGap / 2; x < f.w + kGap / 2; ++x)
                if (f.x + x >= 0 && f.y + y >= 0 && f.x + x < w_ && f.y + y < h_) std::copy_n(at(one, (std::clamp)(x, 0, f.w - 1), (std::clamp)(y, 0, f.h - 1)), 3, at(day, f.x + x, f.y + y));
        if (!f.glow) continue;
        for (int y = f.y / 2; y < (f.y + f.h) / 2; ++y)
            for (int x = f.x / 2; x < (f.x + f.w) / 2; ++x)
                for (int c = 0; c < 3; ++c) at(night, x, y)[c] = static_cast<std::uint8_t>((at(day, x * 2, y * 2)[c] + at(day, x * 2 + 1, y * 2)[c] + at(day, x * 2, y * 2 + 1)[c] + at(day, x * 2 + 1, y * 2 + 1)[c]) * 0.22);
    }
    return true;
}

namespace {

// ---- the pieces of the models ----
struct Maker {
    StopBody& b;
    enum { kit = 0, tile = 1, glass = 2 };

    void corner(P3m p, V2d uv, const float n[3], std::vector<o3d::Vertex>& to) const {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(b.left ? -p.x : p.x), v.position[1] = static_cast<float>(p.y), v.position[2] = static_cast<float>(p.z);
        for (int i = 0; i < 3; ++i) v.normal[i] = n[i];
        v.uv[0] = static_cast<float>(uv.x), v.uv[1] = static_cast<float>(uv.y);
        to.push_back(v);
    }
    // a, b, c, d: lower left, lower right, upper right, upper left as it is seen; uv: of a and of c
    void quad(P3m p0, P3m p1, P3m p2, P3m p3, V2d lo, V2d hi, int mat, int face = -1) {
        if (b.left) std::swap(p0, p1), std::swap(p2, p3); // (turned over: its left is its right, the picture stays as it was)
        const double s = b.left ? -1 : 1, ux = (p1.x - p0.x) * s, uy = p1.y - p0.y, uz = p1.z - p0.z, vx = (p3.x - p0.x) * s, vy = p3.y - p0.y, vz = p3.z - p0.z;
        double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const double l = (std::max)(1e-12, std::sqrt(nx * nx + ny * ny + nz * nz));
        const float n[3] = {static_cast<float>(nx / l), static_cast<float>(ny / l), static_cast<float>(nz / l)};
        const auto at = static_cast<std::uint32_t>(b.m.vertices.size());
        corner(p0, {lo.x, lo.y}, n, b.m.vertices), corner(p1, {hi.x, lo.y}, n, b.m.vertices), corner(p2, {hi.x, hi.y}, n, b.m.vertices), corner(p3, {lo.x, hi.y}, n, b.m.vertices);
        if (face >= 0)
            for (std::uint32_t i = 0; i < 4; ++i) b.on_sheet.push_back({at + i, face});
        b.m.triangles.push_back({at, at + 1, at + 2, static_cast<std::uint16_t>(mat)}), b.m.triangles.push_back({at, at + 2, at + 3, static_cast<std::uint16_t>(mat)});
    }
    void face(P3m a, P3m q, P3m c, P3m d, int f, double u0 = 0, double u1 = 1, double v0 = 0, double v1 = 1) { quad(a, q, c, d, {u0, v1}, {u1, v0}, tile, f); }
    static V2d kit_uv(int c, double u, double v) { // v: from its top
        if (c >= cPoster) {
            const int i = c - cPoster;
            return {(i * 256 + 1 + u * 254) / kKit, (640 + 1 + v * 382) / kKit};
        }
        if (metres_of(c) <= 0 && c != cPaper && c != cMap && c != cGrille) u = v = 0.5;
        return {((c % 8) * kCell + kEdge + u * (kCell - 2 * kEdge)) / kKit, ((c / 8) * kCell + kEdge + v * (kCell - 2 * kEdge)) / kKit};
    }
    void paint(P3m a, P3m q, P3m c, P3m d, int cell) { // its pattern as large as it is, repeated
        const auto along = [](P3m s, P3m e, double t) { return P3m{s.x + (e.x - s.x) * t, s.y + (e.y - s.y) * t, s.z + (e.z - s.z) * t}; };
        const auto far_ = [](P3m s, P3m e) { return std::sqrt((s.x - e.x) * (s.x - e.x) + (s.y - e.y) * (s.y - e.y) + (s.z - e.z) * (s.z - e.z)); };
        const double m = metres_of(cell), l = far_(a, q), h = far_(a, d);
        if (l < 1e-4 || h < 1e-4) return;
        const int nu = m > 0 ? (std::max)(1, static_cast<int>(std::ceil(l / m - 0.02))) : 1, nv = m > 0 ? (std::max)(1, static_cast<int>(std::ceil(h / m - 0.02))) : 1;
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                const double u0 = m > 0 ? (std::min)(1.0, i * m / l) : 0, u1 = m > 0 ? (std::min)(1.0, i + 1 == nu ? 1.0 : (i + 1) * m / l) : 1, v0 = m > 0 ? (std::min)(1.0, j * m / h) : 0, v1 = m > 0 ? (std::min)(1.0, j + 1 == nv ? 1.0 : (j + 1) * m / h) : 1;
                const auto at = [&](double u, double v) { return along(along(a, q, u), along(d, c, u), v); };
                const double fu = m > 0 ? (std::min)(1.0, (u1 - u0) * l / m) : 1, fv = m > 0 ? (std::min)(1.0, (v1 - v0) * h / m) : 1;
                quad(at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1), kit_uv(cell, 0, 1), kit_uv(cell, fu, 1 - fv), kit);
            }
    }
    enum Side { left_ = 1, right_ = 2, back_ = 4, ahead = 8, under = 16, top_ = 32 }; // -x, +x, -y, +y, -z, +z
    void box(P3m a, P3m c, int cell, unsigned skip = 0, int top = -1) {
        if (!(skip & left_)) paint({a.x, c.y, a.z}, {a.x, a.y, a.z}, {a.x, a.y, c.z}, {a.x, c.y, c.z}, cell);
        if (!(skip & right_)) paint({c.x, a.y, a.z}, {c.x, c.y, a.z}, {c.x, c.y, c.z}, {c.x, a.y, c.z}, cell);
        if (!(skip & back_)) paint({a.x, a.y, a.z}, {c.x, a.y, a.z}, {c.x, a.y, c.z}, {a.x, a.y, c.z}, cell);
        if (!(skip & ahead)) paint({c.x, c.y, a.z}, {a.x, c.y, a.z}, {a.x, c.y, c.z}, {c.x, c.y, c.z}, cell);
        if (!(skip & under)) paint({a.x, c.y, a.z}, {c.x, c.y, a.z}, {c.x, a.y, a.z}, {a.x, a.y, a.z}, cell);
        if (!(skip & top_)) paint({a.x, a.y, c.z}, {c.x, a.y, c.z}, {c.x, c.y, c.z}, {a.x, c.y, c.z}, top < 0 ? cell : top);
    }
    void soften(std::size_t from, V2d axis) { // round, not of flat faces: what does not lie flat
        for (std::size_t i = from; i < b.m.vertices.size(); ++i) {
            auto& v = b.m.vertices[i];
            if (std::fabs(v.normal[2]) > 0.95f) continue;
            const double x = v.position[0] - (b.left ? -axis.x : axis.x), y = v.position[1] - axis.y, l = (std::max)(1e-9, std::hypot(x, y)), f = std::sqrt((std::max)(0.0, 1.0 - v.normal[2] * v.normal[2]));
            v.normal[0] = static_cast<float>(x / l * f), v.normal[1] = static_cast<float>(y / l * f);
        }
    }
    void round(P3m foot, double z1, double r0, double r1, int cell, int sides = 8, bool lid = true) { // a pipe, a cone
        const auto from = b.m.vertices.size();
        const auto at = [&](int i, double r, double z) { const double a = 2 * kPi * i / sides; return P3m{foot.x + std::cos(a) * r, foot.y + std::sin(a) * r, z}; };
        for (int i = 0; i < sides; ++i) paint(at(i, r0, foot.z), at(i + 1, r0, foot.z), at(i + 1, r1, z1), at(i, r1, z1), cell);
        soften(from, {foot.x, foot.y});
        for (int i = 1; lid && i + 1 < sides; i += 2) quad(at(0, r1, z1), at(i, r1, z1), at(i + 1, r1, z1), at((std::min)(i + 2, sides - 1), r1, z1), kit_uv(cell, 0, 1), kit_uv(cell, 0.2, 0.8), kit);
    }
    void beam(P3m a, P3m c, double w, double h, int cell) { // from a to c, level across
        const double dx = c.x - a.x, dy = c.y - a.y, dz = c.z - a.z, l = std::sqrt(dx * dx + dy * dy + dz * dz), f = std::hypot(dx, dy);
        if (l < 1e-6) return;
        const V2d s = f > 1e-6 ? V2d{dy / f, -dx / f} : V2d{1, 0}; // to its right
        const P3m r{s.x * w / 2, s.y * w / 2, 0}, up = f > 1e-6 ? P3m{-dx / f * dz / l * h / 2, -dy / f * dz / l * h / 2, f / l * h / 2} : P3m{0, (dz > 0 ? -h : h) / 2, 0};
        const auto p = [&](const P3m& o, int i, int j) { return P3m{o.x + r.x * i + up.x * j, o.y + r.y * i + up.y * j, o.z + r.z * i + up.z * j}; };
        paint(p(a, 1, -1), p(c, 1, -1), p(c, 1, 1), p(a, 1, 1), cell);     // right
        paint(p(c, -1, -1), p(a, -1, -1), p(a, -1, 1), p(c, -1, 1), cell); // left
        paint(p(a, -1, 1), p(a, 1, 1), p(c, 1, 1), p(c, -1, 1), cell);     // top
        paint(p(a, 1, -1), p(a, -1, -1), p(c, -1, -1), p(c, 1, -1), cell); // under
        paint(p(a, -1, -1), p(a, 1, -1), p(a, 1, 1), p(a, -1, 1), cell), paint(p(c, 1, -1), p(c, -1, -1), p(c, -1, 1), p(c, 1, 1), cell);
    }
    void pane(P3m a, P3m c, double z0, double z1) { // glass over a line on the ground, seen from both sides
        const double l = std::hypot(c.x - a.x, c.y - a.y);
        quad({a.x, a.y, z0}, {c.x, c.y, z0}, {c.x, c.y, z1}, {a.x, a.y, z1}, {0, 1}, {l, 1 - (z1 - z0) / 2}, glass);
        quad({c.x, c.y, z0}, {a.x, a.y, z0}, {a.x, a.y, z1}, {c.x, c.y, z1}, {0, 1}, {l, 1 - (z1 - z0) / 2}, glass);
    }
    // a board across the way: read from behind (who drives up to it) and from ahead; x its middle
    void board(double x, double y, double z, double w, double h, double thick, int front, int behind, int rim) {
        const double a = x - w / 2, c = x + w / 2, f = y - thick / 2, r = y + thick / 2, z1 = z + h;
        face({a, f, z}, {c, f, z}, {c, f, z1}, {a, f, z1}, front);
        face({c, r, z}, {a, r, z}, {a, r, z1}, {c, r, z1}, behind);
        face({a, r, z}, {a, f, z}, {a, f, z1}, {a, r, z1}, rim), face({c, f, z}, {c, r, z}, {c, r, z1}, {c, f, z1}, rim);
        face({a, f, z1}, {c, f, z1}, {c, r, z1}, {a, r, z1}, rim), face({a, r, z}, {c, r, z}, {c, f, z}, {a, f, z}, rim);
    }
    // the same along the way: read from the street and from the houses
    void long_board(double x, double y, double z, double w, double h, double thick, int street, int inside, int rim) {
        const double a = y - w / 2, c = y + w / 2, f = x - thick / 2, r = x + thick / 2, z1 = z + h;
        face({f, c, z}, {f, a, z}, {f, a, z1}, {f, c, z1}, street);
        face({r, a, z}, {r, c, z}, {r, c, z1}, {r, a, z1}, inside);
        face({f, a, z}, {r, a, z}, {r, a, z1}, {f, a, z1}, rim), face({r, c, z}, {f, c, z}, {f, c, z1}, {r, c, z1}, rim);
        face({f, a, z1}, {r, a, z1}, {r, c, z1}, {f, c, z1}, rim), face({f, c, z}, {r, c, z}, {r, a, z}, {f, a, z}, rim);
    }
    void pipe(P3m foot, double z1, double r, int f, int sides = 8) { // of a colour of the sheet
        const auto from = b.m.vertices.size();
        for (int i = 0; i < sides; ++i) {
            const double a = 2 * kPi * i / sides, c = 2 * kPi * (i + 1) / sides;
            face({foot.x + std::cos(a) * r, foot.y + std::sin(a) * r, foot.z}, {foot.x + std::cos(c) * r, foot.y + std::sin(c) * r, foot.z}, {foot.x + std::cos(c) * r, foot.y + std::sin(c) * r, z1}, {foot.x + std::cos(a) * r, foot.y + std::sin(a) * r, z1}, f);
        }
        soften(from, {foot.x, foot.y});
        const auto at = [&](int i) { const double a = 2 * kPi * i / sides; return P3m{foot.x + std::cos(a) * r, foot.y + std::sin(a) * r, z1}; };
        for (int i = 1; i + 1 < sides; i += 2) face(at(0), at(i), at(i + 1), at((std::min)(i + 2, sides - 1)), f);
    }
    void round_board(double z, double r, double thick, int front, int rim) { // a disc across the way, its picture a square's
        constexpr int N = 20;
        const auto at = [&](int i) { const double a = 2 * kPi * i / N; return V2d{std::cos(a), std::sin(a)}; };
        for (int side = 0; side < 2; ++side) {
            const double y = side ? thick / 2 : -thick / 2, s = side ? -1 : 1;
            for (int i = 0; i < N; i += 2) { // (from its middle, two of its sides at once)
                const V2d p[4] = {{0, 0}, at(i), at(i + 1), at(i + 2)};
                P3m q[4];
                for (int j = 0; j < 4; ++j) q[j] = {p[j].x * r * s, y, z + p[j].y * r};
                const auto from = static_cast<std::uint32_t>(b.m.vertices.size());
                face(q[0], q[1], q[2], q[3], front);
                for (int j = 0; j < 4; ++j) { // (which of them each corner is now: Maker::quad may have changed them)
                    auto& v = b.m.vertices[from + static_cast<std::uint32_t>(j)];
                    const double x = v.position[0] * s;
                    v.uv[0] = static_cast<float>(0.5 + x / r / 2), v.uv[1] = static_cast<float>(0.5 - (v.position[2] - z) / r / 2);
                }
            }
        }
        for (int i = 0; i < N; ++i) {
            const V2d p = at(i), q = at(i + 1);
            face({p.x * r, thick / 2, z + p.y * r}, {p.x * r, -thick / 2, z + p.y * r}, {q.x * r, -thick / 2, z + q.y * r}, {q.x * r, thick / 2, z + q.y * r}, rim);
        }
    }
};

// ---- the faces of the posts ----
constexpr double kCap = 0.052, kRow = 0.074; // the capitals of a stop's name, a row of it

struct Names { // the stop's name on its rows, as wide as the plate lets them be
    std::vector<std::string> rows;
    std::string second;
    [[nodiscard]] double tall() const { return static_cast<double>(rows.size()) * kRow + (second.empty() ? 0.0 : 0.05); }
};
Names names_of(const StopForms& f, const StopText& t, std::size_t most, std::size_t rows) {
    Names n;
    std::string name = t.name;
    if (!name.empty() && text_wide(name, 1, Letters::bold, f.cc) <= 0) name = t.second; // (no letters for it on this computer)
    const auto wide = [](const std::string& s) { return std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xE3; }); }; // (Chinese and the like: each as wide as two)
    n.rows = stop_rows(f.caps ? capitals(name, f.cc) : name, wide(name) ? most / 2 : most, rows);
    if (t.second != name) n.second = t.second;
    return n;
}
void draw_names(Brush& b, const Names& n, double x, double y, double w, Rgb ink, const std::string& cc, int align = 0) {
    for (const auto& r : n.rows) b.text(x, y + (kRow - kCap) / 2, w, kCap, r, ink, Letters::bold, align, cc), y += kRow;
    if (!n.second.empty()) b.text(x, y + 0.008, w, 0.028, n.second, ink, Letters::plain, align, cc);
}
void draw_number(Brush& b, const StopForms& f, const std::string& ref, double x, double y, double w, double h) {
    const Rgb c = f.by_line ? line_colour(f.cc, ref) : f.tile;
    b.rounded(x, y, w, h, h * 0.16, c);
    b.text(x + w * 0.08, y + h * 0.2, w * 0.84, h * 0.6, ref, f.by_line ? over(c) : f.tile_ink, Letters::bold, 0, f.cc);
}
// the lines' numbers, `cols` a row, no more than `rows` of them. How high they come out.
double grid_tall(std::size_t lines, int cols, int rows, double h) { return (std::min)(rows, static_cast<int>((lines + static_cast<std::size_t>(cols) - 1) / static_cast<std::size_t>(cols))) * (h + 0.014); }
void draw_grid(Brush& b, const StopForms& f, const std::vector<StopLine>& l, double x, double y, double w, int cols, int rows, double h) {
    const double step = w / cols;
    const std::size_t most = static_cast<std::size_t>(cols * rows);
    for (std::size_t i = 0; i < l.size() && i < most; ++i)
        draw_number(b, f, i + 1 == most && l.size() > most ? "+" : l[i].ref, x + static_cast<double>(i % static_cast<std::size_t>(cols)) * step + 0.006, y + static_cast<double>(i / static_cast<std::size_t>(cols)) * (h + 0.014), step - 0.012, h);
}
void draw_head(Brush& b, const StopForms& f, double w, double h) { // the bus, the word under it
    b.rect(0, 0, w, h, f.head);
    const bool two = !f.word2.empty();
    const Bus what = f.picture == Bus::h ? Bus::side : f.picture;
    const double words = two ? 0.115 : 0.07, room = h - words - 0.03, s = what == Bus::none ? 0 : (std::min)(w * 0.74, what == Bus::side ? room / 0.70 : room);
    draw_bus(b, what, (w - s) / 2, 0.015 + (room - s) / 2 - (what == Bus::side ? 0.05 * s : 0.0), s, f.head_ink, f.head);
    b.text(0.02, h - words - 0.002, w - 0.04, 0.05, f.word, f.head_ink, Letters::bold, 0, f.cc);
    if (two) b.text(0.02, h - 0.048, w - 0.04, 0.034, f.word2, f.head_ink, Letters::plain, 0, f.cc);
}
void draw_rows(Brush& b, const StopForms& f, const std::vector<StopLine>& l, double x, double y, double w, std::size_t most, double h) { // number, where it goes
    for (std::size_t i = 0; i < l.size() && i < most; ++i, y += h) {
        const bool more = i + 1 == most && l.size() > most;
        if (i % 2 == 0) b.rect(x, y, w, h, mixed(f.ground, f.ink, 0.07f));
        draw_number(b, f, more ? "+" : l[i].ref, x + 0.01, y + 0.008, 0.115, h - 0.016);
        std::string to;
        if (more) for (std::size_t k = i; k < l.size() && k < i + 6; ++k) to += (to.empty() ? "" : "  ") + l[k].ref;
        else to = l[i].to;
        if (!to.empty()) {
            const auto two = stop_rows(to, 24, 1);
            b.text(x + 0.14, y + h * 0.29, w - 0.15, h * 0.42, two[0], f.ink, Letters::plain, -1, f.cc);
        }
    }
}
std::string key_of(const StopForms& f, const StopText& t, const char* what) {
    std::string k = std::string(what) + "|" + f.cc + "|" + t.name + "|" + t.second;
    for (const auto& l : t.lines) k += "|" + l.ref + ">" + l.to;
    return k;
}
int times_face(StopSheet& s, const StopForms& f, unsigned seed) {
    return s.add("times" + std::to_string(seed % 3), 0.27, 0.40, [f, seed](Brush& b) { draw_paper(b, 0.27, 0.40, seed % 3, f.head); });
}
int live_face(StopSheet& s, const StopForms& f, const StopText& t) { // amber on black: the next ones
    return s.add(key_of(f, t, "live"), 0.72, 0.22, [f, t](Brush& b) {
        b.rect(0, 0, 0.72, 0.22, {14, 14, 16});
        for (std::size_t i = 0; i < 3 && i < (std::max)(std::size_t{1}, t.lines.size()); ++i) {
            const double y = 0.022 + 0.064 * static_cast<double>(i);
            const Rgb amber{255, 168, 32};
            if (t.lines.empty()) { b.text(0.03, y, 0.6, 0.04, "--", amber, Letters::plain, -1); continue; }
            const auto& l = t.lines[(i + t.name.size()) % t.lines.size()];
            const int min = 1 + static_cast<int>(i) * 4 + static_cast<int>((t.name.size() * 7 + l.ref.size() * 5 + i) % 4);
            b.text(0.02, y, 0.13, 0.042, l.ref, amber, Letters::bold, -1, f.cc);
            if (const auto to = stop_rows(l.to, 20, 1); !to.empty()) b.text(0.17, y, 0.37, 0.042, to[0], amber, Letters::plain, -1, f.cc);
            b.text(0.55, y, 0.155, 0.042, std::to_string(min) + " min", amber, Letters::plain, 1);
        }
    }, true);
}

void draw_line_plate(Brush& b, const StopForms& f, const StopLine& l, double x, double y, double w, double h) { // China: its number, its stops one after the other
    b.rect(x, y, w, h, kPaper);
    const Rgb c = f.head;
    b.rect(x, y, 0.24, h, c);
    b.text(x + 0.02, y + h * 0.22, 0.2, h * 0.36, l.ref, f.head_ink, Letters::bold, 0, f.cc);
    b.text(x + 0.03, y + h * 0.72, 0.18, h * 0.11, "→", f.head_ink, Letters::bold);
    const double x0 = x + 0.28, x1 = x + w - 0.04, yl = y + h * 0.40;
    if (!l.to.empty()) b.text(x0, y + h * 0.08, x1 - x0, h * 0.12, (l.stops.empty() ? std::string() : l.stops.front() + " — ") + l.to, kInk, Letters::bold, -1, f.cc);
    const std::size_t n = (std::min)(l.stops.size(), static_cast<std::size_t>(14));
    if (n < 2) return;
    // (the ones round this one, where there are more than fit)
    const std::size_t from = l.stops.size() <= n || l.at < 0 ? 0 : (std::min)(l.stops.size() - n, static_cast<std::size_t>((std::max)(0, l.at - 5)));
    b.rect(x0, yl - h * 0.012, x1 - x0, h * 0.024, c);
    for (std::size_t i = 0; i < n; ++i) {
        const double cx = x0 + (x1 - x0) * (static_cast<double>(i) + 0.5) / static_cast<double>(n);
        const bool here = static_cast<int>(from + i) == l.at;
        b.disc(cx, yl, h * (here ? 0.05 : 0.032), here ? Rgb{208, 36, 36} : c), b.disc(cx, yl, h * 0.018, kPaper);
        // its characters one under the other; of letters, the first few
        const std::string& s = l.stops[from + i];
        double cy = yl + h * 0.085;
        int k = 0;
        for (std::size_t p = 0; p < s.size() && k < 6; ++k) {
            std::size_t e = p + 1;
            while (e < s.size() && (static_cast<unsigned char>(s[e]) & 0xC0) == 0x80) ++e;
            if (s[p] != ' ') b.text(cx - 0.03, cy, 0.06, h * 0.062, s.substr(p, e - p), here ? Rgb{208, 36, 36} : kInk, Letters::plain, 0, f.cc);
            cy += h * 0.085, p = e;
        }
    }
}

} // namespace

double pole_reach(Pole p) {
    switch (p) {
    case Pole::flag: return 0.05;
    case Pole::plates: return 0.21;
    case Pole::disc: return 0.31;
    case Pole::panel: case Pole::totem: return 0.25;
    case Pole::square: return 0.28;
    case Pole::drum: return 0.25;
    case Pole::board: return 0.07;
    case Pole::arm: case Pole::blades: return 0.22;
    }
    return 0.3;
}

StopBody stop_post(StopSheet& sheet, const StopForms& f, const StopLook& l, const StopText& t, const StopGround& g, bool left) {
    StopBody b;
    b.left = left;
    Maker m{b};
    const int steel = sheet.plain(f.post), rim = sheet.plain(mixed(f.post, {90, 92, 96}, 0.35f)), base = sheet.plain({120, 118, 112});
    const auto& lines = t.lines;
    const std::size_t n = lines.size();
    const double r = 0.034;
    double top = 2.7, hung = 0; // the post's end; where a timetable may hang
    const auto post = [&](double x, double y, double z, double rad) { m.pipe({x, y, -0.35}, z, rad, steel); };
    const auto times = [&](double x, double z) { // a case on the post
        const int paper = times_face(sheet, f, static_cast<unsigned>(t.name.size() + n)), back = sheet.plain({70, 74, 78});
        m.board(x, 0, z - 0.02, 0.31, 0.44, 0.10, back, back, back);
        m.face({x - 0.135, -0.053, z}, {x + 0.135, -0.053, z}, {x + 0.135, -0.053, z + 0.4}, {x - 0.135, -0.053, z + 0.4}, paper);
        m.face({x + 0.135, 0.053, z}, {x - 0.135, 0.053, z}, {x - 0.135, 0.053, z + 0.4}, {x + 0.135, 0.053, z + 0.4}, paper);
    };
    switch (l.pole) {
    case Pole::flag: { // to the houses' side of its post
        const double W = 0.46, head = f.word2.empty() ? 0.30 : 0.34;
        const Names nm = names_of(f, t, 17, 3);
        const double grid = grid_tall(n, 4, 4, 0.072), H = head + 0.025 + nm.tall() + 0.02 + grid + 0.012;
        const int face = sheet.add(key_of(f, t, "flag"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.ground);
            draw_head(q, f, W, head);
            draw_names(q, nm, 0.02, head + 0.025, W - 0.04, f.ink, f.cc);
            draw_grid(q, f, lines, 0.014, H - grid - 0.008, W - 0.028, 4, 4, 0.072);
        });
        top = 2.85;
        m.board(r + 0.012 + W / 2, 0, top - 0.06 - H, W, H, 0.024, face, face, rim);
        for (const double z : {top - 0.12, top - H + 0.02}) m.board(r / 2 + 0.01, 0, z - 0.02, r + 0.02, 0.04, 0.05, rim, rim, rim);
        post(0, 0, top, r), hung = 1.15;
        break;
    }
    case Pole::plates: { // a head, the stop, and a plate for each line, two abreast when they are many
        const double W = 0.42, head = f.word2.empty() ? 0.34 : 0.38, gap = 0.012;
        const Names nm = names_of(f, t, 16, 2);
        const int cols = n > 5 ? 2 : 1, rows = static_cast<int>((std::min)(std::size_t{6}, (n + static_cast<std::size_t>(cols) - 1) / static_cast<std::size_t>(cols)));
        const double each = 0.125, named = nm.tall() + 0.03, H = head + gap + named + rows * (each + gap);
        const Rgb between = mixed(f.post, {0, 0, 0}, 0.4f);
        const int face = sheet.add(key_of(f, t, "plates"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, between);
            draw_head(q, f, W, head);
            q.rect(0, head + gap, W, named, f.ground);
            draw_names(q, nm, 0.02, head + gap + 0.015, W - 0.04, f.ink, f.cc);
            if (cols > 1 && n % 2 && n < static_cast<std::size_t>(cols * rows)) q.rect((W + gap) / 2, H - each, (W - gap) / 2, each, f.ground); // (nobody's)
            for (std::size_t i = 0; i < n && i < static_cast<std::size_t>(cols * rows); ++i) {
                const bool more = i + 1 == static_cast<std::size_t>(cols * rows) && n > static_cast<std::size_t>(cols * rows);
                const double w = cols > 1 ? (W - gap) / 2 : W, x = static_cast<double>(i % static_cast<std::size_t>(cols)) * (w + gap), y = head + gap + named + gap + static_cast<double>(i / static_cast<std::size_t>(cols)) * (each + gap);
                const Rgb c = f.by_line ? line_colour(f.cc, lines[i].ref) : f.tile;
                q.rect(x, y, w, each, f.ground);
                const std::string ref = more ? "+" : lines[i].ref;
                if (cols > 1 || lines[i].to.empty()) {
                    q.rect(x, y, 0.028, each, c);
                    q.text(x + 0.036, y + 0.028, w - 0.044, 0.07, ref, f.ink, Letters::bold, 0, f.cc);
                } else {
                    q.rect(x, y, 0.15, each, c);
                    q.text(x + 0.008, y + 0.03, 0.134, 0.066, ref, over(c), Letters::bold, 0, f.cc);
                    const auto to = stop_rows(lines[i].to, 15, 2);
                    for (std::size_t k = 0; k < to.size(); ++k) q.text(x + 0.16, y + (to.size() > 1 ? 0.026 + 0.045 * static_cast<double>(k) : 0.046), w - 0.17, 0.030, to[k], f.ink, Letters::plain, -1, f.cc);
                }
            }
        });
        top = (std::max)(2.55, 1.35 + H);
        m.board(0, 0, top - H, W, H, 0.075, face, face, rim);
        post(0, 0, top - H + 0.02, r), hung = 0;
        break;
    }
    case Pole::disc: { // the H
        const double R = 0.24, W = 0.62;
        const Rgb green{0, 104, 62}, yellow{248, 204, 24};
        const int disc = sheet.add("h" + f.cc, 2 * R, 2 * R, [=](Brush& q) {
            q.rect(0, 0, 2 * R, 2 * R, green);
            q.disc(R, R, R * 0.86, yellow);
            draw_bus(q, Bus::h, R * 0.38, R * 0.38, R * 1.24, green, yellow);
        });
        const Names nm = names_of(f, t, 22, 2);
        const std::size_t rows = (std::min)(n, std::size_t{5});
        const double each = 0.075, named = nm.tall() + 0.03, H = named + static_cast<double>(rows) * each + (rows ? 0.02 : 0.0);
        const int face = sheet.add(key_of(f, t, "disc"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, kPaper);
            q.rect(0, 0, W, named, f.cc == "AT" ? kPaper : yellow);
            draw_names(q, nm, 0.02, 0.015, W - 0.04, kInk, f.cc);
            StopForms g2 = f;
            g2.ground = kPaper;
            draw_rows(q, g2, lines, 0.012, named + 0.01, W - 0.024, rows, each);
        });
        top = 2.98;
        m.round_board(top - R, R, 0.075, disc, rim);
        m.board(0, 0, top - 2 * R - 0.03 - H, W, H, 0.075, face, face, rim);
        post(0, 0, top - 2 * R + 0.06, r), hung = top - 2 * R - H > 1.75 ? 1.12 : 0.95;
        if (top - 2 * R - 0.03 - H < 1.5) hung = 0.9;
        break;
    }
    case Pole::panel: { // tall, a row for each line; Italy's, a column with its stops
        const double W = 0.5, head = f.word2.empty() ? 0.27 : 0.32;
        const Names nm = names_of(f, t, 18, 3);
        const bool stops = f.cc == "IT" && n > 0 && n <= 4 && std::any_of(lines.begin(), lines.end(), [](const StopLine& s) { return s.stops.size() > 2; });
        const std::size_t rows = (std::min)(n, std::size_t{7});
        const double each = 0.078, list = stops ? 0.62 : static_cast<double>(rows) * each, paper = l.times && !stops ? 0.34 : 0, H = head + 0.02 + nm.tall() + 0.02 + list + 0.02 + (paper > 0 ? paper + 0.02 : 0);
        const std::string key = key_of(f, t, l.times ? "panel+" : "panel");
        const int face = sheet.add(key, W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.ground);
            draw_head(q, f, W, head);
            draw_names(q, nm, 0.02, head + 0.02, W - 0.04, f.ink, f.cc);
            const double y = head + 0.04 + nm.tall();
            if (stops) {
                const double w = (W - 0.03) / static_cast<double>(n);
                for (std::size_t i = 0; i < n; ++i) {
                    const double x = 0.015 + static_cast<double>(i) * w;
                    draw_number(q, f, lines[i].ref, x + 0.008, y, (std::min)(0.15, w - 0.016), 0.062);
                    const auto& s = lines[i].stops;
                    std::size_t k = static_cast<std::size_t>((std::max)(0, lines[i].at));
                    for (int j = 0; k < s.size() && j < 17; ++j, ++k) q.text(x + 0.012, y + 0.078 + 0.031 * j, w - 0.02, 0.0165, s[k], f.ink, j ? Letters::plain : Letters::bold, -1, f.cc);
                    if (i) q.rect(x - 0.001, y, 0.0025, list, mixed(f.ground, f.ink, 0.35f));
                }
            } else draw_rows(q, f, lines, 0.012, y, W - 0.024, rows, each);
            if (paper > 0) {
                q.rect(0.05, H - paper - 0.02, W - 0.1, paper, {90, 92, 96});
                Brush inner = q.inside(0.056, H - paper - 0.014);
                draw_paper(inner, W - 0.112, paper - 0.012, static_cast<unsigned>(n), f.head);
            }
        });
        top = (std::max)(2.5, H + 0.85);
        m.board(0, 0, top - H, W, H, 0.05, face, face, rim);
        if (f.cc == "IT" || f.cc == "KR") post(-W / 2 - 0.03, 0, top + 0.03, 0.026), post(W / 2 + 0.03, 0, top + 0.03, 0.026); // (between two)
        else post(0, 0, top - H + 0.02, r + 0.006);
        break;
    }
    case Pole::square: { // the sign of the country, the name and the numbers under it
        const double S = 0.5, W = 0.56;
        const bool window = f.cc != "MX" && (f.picture == Bus::side || f.picture == Bus::tram); // (a white field in the blue: how most of Europe has it)
        const int sign = sheet.add("square" + f.cc + f.word, S, S, [=](Brush& q) {
            q.rect(0, 0, S, S, mixed(f.head, kPaper, 0.85f));
            q.rounded(0.008, 0.008, S - 0.016, S - 0.016, 0.03, f.head);
            if (window) {
                const double low = f.word2.empty() ? 0.10 : 0.145, W2 = S - low - 0.06;
                q.rounded((S - W2) / 2 - 0.01, 0.055, W2 + 0.02, W2, 0.02, kPaper);
                draw_bus(q, f.picture, (S - W2) / 2 + 0.03, 0.055 + 0.03 - (f.picture == Bus::side ? 0.02 : 0.0), W2 - 0.06, {20, 20, 22}, kPaper);
                q.text(0.03, S - low + 0.022, S - 0.06, 0.045, f.word, f.head_ink, Letters::bold, 0, f.cc);
                if (!f.word2.empty()) q.text(0.03, S - 0.058, S - 0.06, 0.034, f.word2, f.head_ink, Letters::plain, 0, f.cc);
            } else {
                const double words = f.word2.empty() ? 0.09 : 0.14;
                draw_bus(q, f.picture, (S - (S - words - 0.03)) / 2, 0.02, S - words - 0.03, f.head_ink, f.head);
                q.text(0.03, S - words + 0.005, S - 0.06, 0.05, f.word, f.head_ink, Letters::bold, 0, f.cc);
                if (!f.word2.empty()) q.text(0.03, S - 0.06, S - 0.06, 0.036, f.word2, f.head_ink, Letters::plain, 0, f.cc);
            }
        });
        const Names nm = names_of(f, t, 20, 2);
        const bool rows = n > 0 && n <= 4 && std::any_of(lines.begin(), lines.end(), [](const StopLine& s) { return !s.to.empty(); });
        const double grid = rows ? static_cast<double>(n) * 0.075 : grid_tall(n, 5, 3, 0.075), H = nm.tall() + 0.03 + (n ? grid + 0.014 : 0.0);
        const int face = sheet.add(key_of(f, t, "square"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.ground);
            q.rect(0, 0, W, 0.008, f.head), q.rect(0, H - 0.008, W, 0.008, f.head);
            draw_names(q, nm, 0.02, 0.015, W - 0.04, f.ink, f.cc);
            if (rows) draw_rows(q, f, lines, 0.012, nm.tall() + 0.024, W - 0.024, 4, 0.075);
            else draw_grid(q, f, lines, 0.012, nm.tall() + 0.026, W - 0.024, 5, 3, 0.075);
        });
        top = 2.95;
        m.board(0, 0, top - S, S, S, 0.045, sign, sign, rim);
        m.board(0, 0, top - S - 0.03 - H, W, H, 0.075, face, face, rim);
        post(0, 0, top - 0.02, r - 0.018), post(0, 0, top - S - 0.05, r), hung = 1.15;
        break;
    }
    case Pole::totem: {
        const double W = 0.5, H = 2.55, D = 0.13;
        const Names nm = names_of(f, t, 15, 3);
        const int face = sheet.add(key_of(f, t, "totem"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.head);
            draw_head(q, f, W, 0.5);
            q.rect(0.03, 0.52, W - 0.06, 0.006, f.head_ink);
            draw_names(q, nm, 0.03, 0.55, W - 0.06, f.head_ink, f.cc);
            const double y = 0.58 + nm.tall(), list = grid_tall(n, 3, 5, 0.098);
            q.rounded(0.03, y, W - 0.06, list + 0.02, 0.012, f.ground);
            StopForms g2 = f;
            if (!f.by_line && std::fabs(light(f.tile) - light(f.ground)) < 40) g2.tile = kInk, g2.tile_ink = kPaper;
            draw_grid(q, g2, lines, 0.04, y + 0.016, W - 0.08, 3, 5, 0.098);
            const double z = (std::clamp)(y + list + 0.12, 1.12, 1.56), tall = (std::min)(0.78, 2.16 - z);
            q.rect(0.05, z, W - 0.10, tall, {206, 208, 206});
            Brush inner = q.inside(0.06, z + 0.01);
            draw_paper(inner, W - 0.12, tall - 0.02, static_cast<unsigned>(n), mixed(f.head, {0, 0, 0}, 0.3f));
            q.rect(0, H - 0.26, W, 0.26, mixed(f.head, {0, 0, 0}, 0.45f));
        }, true);
        const int side = sheet.plain(mixed(f.head, {0, 0, 0}, 0.25f));
        m.board(0, 0, 0.0, W, H, D, face, face, side);
        m.board(0, 0, -0.35, W + 0.06, 0.38, D + 0.08, base, base, base);
        break;
    }
    case Pole::drum: { // Japan's: a round head, a board under it, a foot of concrete
        const double R = 0.24, W = 0.38;
        const Names nm = names_of(f, t, 13, 1);
        const Rgb red{208, 52, 44};
        const int disc = sheet.add("drum|" + f.cc + "|" + t.name + "|" + t.second, 2 * R, 2 * R, [=](Brush& q) {
            q.rect(0, 0, 2 * R, 2 * R, f.head);
            q.disc(R, R, R * 0.90, kPaper);
            q.shape(0, 0, 2 * R, 2 * R, f.head, [&](double x, double y) { return std::fabs(y - R) < 0.052 && (x - R) * (x - R) + (y - R) * (y - R) < R * R; });
            q.text(R * 0.42, R * 0.44, R * 1.16, 0.044, f.word, red, Letters::bold, 0, f.cc);
            if (!nm.rows.empty()) q.text(R * 0.16, R - 0.027, R * 1.68, 0.054, nm.rows[0], kPaper, Letters::bold, 0, f.cc);
            if (!nm.second.empty()) q.text(R * 0.42, R * 1.34, R * 1.16, 0.028, nm.second, kInk, Letters::plain, 0, f.cc);
            else draw_bus(q, Bus::front, R - 0.055, R * 1.27, 0.11, f.head, kPaper);
        });
        const std::size_t rows = (std::min)(n, std::size_t{4});
        const double H = 0.62 + static_cast<double>(rows) * 0.07;
        const int face = sheet.add(key_of(f, t, "board"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, kPaper);
            StopForms g2 = f;
            g2.ground = kPaper;
            draw_rows(q, g2, lines, 0.01, 0.012, W - 0.02, rows, 0.07);
            Brush inner = q.inside(0.02, H - 0.58);
            draw_paper(inner, W - 0.04, 0.56, static_cast<unsigned>(t.name.size()), f.head);
        });
        top = 2.42;
        m.round_board(top - R, R, 0.062, disc, rim);
        post(0, 0, top - 2 * R + 0.02, 0.028);
        m.board(0, 0, 0.92, W, H, 0.07, face, face, rim);
        const int stone = sheet.plain({176, 174, 166});
        m.pipe({0, 0, -0.1}, 0.12, 0.25, stone, 12), m.pipe({0, 0, 0.12}, 0.2, 0.15, stone, 10);
        break;
    }
    case Pole::board: { // China's: along the kerb, read from both sides
        const double W = 1.7, head = 0.34, each = 0.29;
        const int rows = static_cast<int>((std::min)(n, std::size_t{5}));
        const Names nm = names_of(f, t, 24, 1);
        const double H = head + (std::max)(1, rows) * (each + 0.012);
        const int face = sheet.add(key_of(f, t, "long"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, {126, 130, 134});
            q.rect(0, 0, W, head, f.head);
            draw_bus(q, Bus::front, 0.03, 0.03, head - 0.06, f.head_ink, f.head);
            if (!nm.rows.empty()) q.text(head, 0.06, W - head - 0.26, 0.12, nm.rows[0], f.head_ink, Letters::bold, 0, f.cc);
            if (!nm.second.empty()) q.text(head, 0.235, W - head - 0.26, 0.045, nm.second, f.head_ink, Letters::plain, 0, f.cc);
            q.text(W - 0.25, 0.10, 0.22, 0.05, f.word, f.head_ink, Letters::bold, 0, f.cc);
            for (int i = 0; i < rows; ++i) draw_line_plate(q, f, lines[static_cast<std::size_t>(i)], 0, head + 0.012 + i * (each + 0.012), W, each);
        }, true);
        const double z = (std::max)(0.55, 2.3 - H), dark = W / 2 + 0.05;
        m.long_board(0, 0, z, W, H, 0.07, face, face, rim);
        const int post_ = sheet.plain({84, 88, 92}), cap = sheet.plain(f.head);
        for (const double y : {-dark, dark}) m.long_board(0, y, -0.35, 0.09, z + H + 0.43, 0.09, post_, post_, post_);
        m.long_board(0, 0, z + H + 0.06, W + 0.34, 0.05, 0.42, cap, cap, cap); // (its little roof)
        break;
    }
    case Pole::arm: { // Buenos Aires': a row for each line, its number on the street's side of the pole, where it goes on the houses'
        constexpr std::size_t kMost = 6;
        const double R = 0.055, in = R - 0.012, NW = 0.17, W = 0.56, strip = 0.075; // in: where the plates go into the pole
        const std::size_t shown = (std::min)(n, kMost);
        const double each = shown <= 1 ? 0.26 : shown == 2 ? 0.17 : 0.115, tile = (std::min)(each - 0.012, 0.15), H = strip + static_cast<double>((std::max)(shown, std::size_t{1})) * each + 0.008;
        std::string name;
        const Names nm = names_of(f, t, 60, 2);
        for (const auto& s : nm.rows) name += (name.empty() ? "" : " / ") + s;
        const int numbers = sheet.add(key_of(f, t, "arm1"), NW, H, [=](Brush& q) {
            q.rect(0, 0, NW, H, f.post);
            for (std::size_t i = 0; i < shown; ++i) {
                const Rgb c = f.by_line ? line_colour(f.cc, lines[i].ref) : f.tile;
                const double y = strip + static_cast<double>(i) * each;
                q.rect(0.008, y, NW - 0.016, tile, c), q.rect(0.008, y, NW - 0.016, 0.010, kPaper);
                q.text(0.018, y + 0.010 + (tile - 0.010) * 0.27, NW - 0.036, (tile - 0.010) * 0.46, i + 1 == kMost && n > kMost ? "+" : lines[i].ref, over(c), Letters::bold, 0, f.cc);
            }
        });
        std::string key = key_of(f, t, "arm2"); // (and where each line is on its way: what it shows is from there on)
        for (const auto& s : lines) key += "@" + std::to_string(s.at);
        const int ways = sheet.add(key, W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.post);
            if (!name.empty()) q.text(0.02, 0.022, W - 0.04, 0.034, name, kPaper, Letters::bold, -1, f.cc);
            for (std::size_t i = 0; i < shown; ++i) {
                const StopLine& s = lines[i];
                const double y = strip + static_cast<double>(i) * each;
                q.rect(0, y, 0.010, tile, f.by_line ? line_colour(f.cc, s.ref) : f.tile);
                if (i + 1 == kMost && n > kMost) { // the rest of them
                    std::string more;
                    for (std::size_t k = i; k < n && k < i + 8; ++k) more += (more.empty() ? "" : "  ") + lines[k].ref;
                    q.text(0.025, y + 0.03, W - 0.045, 0.04, more, kPaper, Letters::bold, -1, f.cc);
                    continue;
                }
                if (const auto to = stop_rows(s.to, 30, 1); !to.empty()) q.text(0.025, y + 0.012, W - 0.045, 0.032, to[0], kPaper, Letters::bold, -1, f.cc);
                // some of its stops from here to its end: one under the other, or after it where there is no room
                const std::size_t from = static_cast<std::size_t>((std::max)(0, s.at) + 1), left_over = s.at >= 0 && s.stops.size() > from + 1 ? s.stops.size() - 1 - from : 0, some = (std::min)(left_over, static_cast<std::size_t>(shown <= 1 ? 4 : 2));
                std::string row;
                for (std::size_t k = 0; k < some; ++k) {
                    const auto one = stop_rows(s.stops[from + k * left_over / some], 40, 1);
                    if (one.empty()) continue;
                    if (shown <= 1) q.text(0.025, y + 0.068 + 0.044 * static_cast<double>(k), W - 0.045, 0.024, one[0], mixed(f.post, kPaper, 0.8f), Letters::plain, -1, f.cc);
                    else row += (row.empty() ? "" : " - ") + one[0];
                }
                if (!row.empty()) q.text(0.025, y + 0.064, W - 0.045, 0.022, row, mixed(f.post, kPaper, 0.8f), Letters::plain, -1, f.cc);
            }
        });
        top = 3.0, hung = 1.15;
        const double z = top - 0.13 - H;
        m.board(-in - NW / 2, 0, z, NW, H, 0.05, numbers, numbers, steel), m.board(in + W / 2, 0, z, W, H, 0.05, ways, ways, steel);
        post(0, 0, 1.95, 0.046), m.pipe({0, 0, 1.90}, top, R, steel, 10); // (a thicker sleeve holds them)
        break;
    }
    case Pole::blades: { // round Buenos Aires: a P with the stop's name to the street, "form a queue" and the lines to the houses, both read from either side
        const double W = 0.17, gap = 0.05, each = 0.082, first = 0.13;
        const std::size_t a = (std::min)(n, std::size_t{6}), c = (std::min)(n - a, std::size_t{5}); // (those with no room there go under the name)
        const double H = (std::max)({0.68, first + static_cast<double>(a) * each + 0.13, 0.33 + static_cast<double>(c) * each + 0.02});
        const Names nm = names_of(f, t, 11, 4);
        const auto number = [=](Brush& q, std::size_t i, double y) {
            q.rounded(0.016, y, W - 0.032, 0.070, 0.016, f.tile_ink);
            q.text(0.024, y + 0.018, W - 0.048, 0.036, i == 10 && n > 11 ? "+" : lines[i].ref, f.tile, Letters::bold, 0, f.cc);
        };
        const int letter = sheet.add(key_of(f, t, "blade1"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.tile);
            q.rounded(0.022, 0.022, W - 0.044, 0.118, 0.022, f.tile_ink);
            q.text(0.03, 0.045, W - 0.06, 0.072, "P", f.tile, Letters::bold, 0, f.cc);
            for (std::size_t i = 0; i < nm.rows.size(); ++i) q.text(0.01, 0.166 + 0.038 * static_cast<double>(i), W - 0.02, 0.023, nm.rows[i], f.tile_ink, Letters::bold, 0, f.cc);
            for (std::size_t i = 0; i < c; ++i) number(q, a + i, 0.33 + static_cast<double>(i) * each);
        });
        const int queue = sheet.add(key_of(f, t, "blade2"), W, H, [=](Brush& q) {
            q.rect(0, 0, W, H, f.tile);
            q.text(0.014, 0.024, W - 0.028, 0.032, "FORME", f.tile_ink, Letters::bold, 0, f.cc), q.text(0.014, 0.074, W - 0.028, 0.032, "FILA", f.tile_ink, Letters::bold, 0, f.cc);
            for (std::size_t i = 0; i < a; ++i) number(q, i, first + static_cast<double>(i) * each);
            q.rect(W / 2 - 0.013, H - 0.112, 0.026, 0.055, f.tile_ink); // an arrow down: here
            q.shape(W / 2 - 0.045, H - 0.064, W / 2 + 0.045, H - 0.020, f.tile_ink, [=](double x, double y) { return y >= H - 0.064 && std::fabs(x - W / 2) <= H - 0.020 - y; });
        });
        top = 2.7, hung = 1.15;
        const double z = top + 0.02 - H;
        m.board(-gap - W / 2, 0, z, W, H, 0.012, letter, letter, rim), m.board(gap + W / 2, 0, z, W, H, 0.012, queue, queue, rim);
        for (const double y : {z + 0.006, z + H - 0.022}) m.board(0, 0, y, 2 * gap + 0.05, 0.016, 0.07, base, base, base); // (what holds them to it)
        post(0, 0, top, 0.03);
        break;
    }
    }
    if (l.times && hung > 0) times(0.0, hung);
    if (l.live && l.shed == Shed::none && l.pole != Pole::board && l.pole != Pole::totem) { // when the next one comes, over the post
        const int led = live_face(sheet, f, t), box = sheet.plain({20, 20, 22});
        post(0, 0, top + 0.1, 0.022);
        m.board(l.pole == Pole::flag ? 0.2 : 0.06, 0, top + 0.1, 0.72, 0.22, 0.09, led, led, box);
    }

    // ---- on the ground round it ----
    if (l.tactile && g.at && g.walk > 1.2) { // from the houses to the front door, and a square before it
        const int dots = f.blister == 0 ? cDotsYellow : f.blister == 1 ? cDotsGrey : cDotsBuff, bars = f.blister == 0 ? cBarsYellow : f.blister == 1 ? cBarsGrey : cBarsBuff;
        const auto tile = [&](double y0, double x0, int cell, bool turned) {
            P3m a = g.at(y0, x0), c = g.at(y0, x0 + 0.4), d = g.at(y0 + 0.4, x0 + 0.4), e = g.at(y0 + 0.4, x0);
            for (P3m* p : {&a, &c, &d, &e}) p->z += 0.014;
            if (turned) m.quad(e, a, c, d, Maker::kit_uv(cell, 0, 1), Maker::kit_uv(cell, 1, 0), Maker::kit);
            else m.quad(a, c, d, e, Maker::kit_uv(cell, 0, 1), Maker::kit_uv(cell, 1, 0), Maker::kit);
        };
        const double door = -1.5;
        for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 2; ++k) tile(door - 0.4 + 0.4 * i, 0.32 + 0.4 * k, dots, false);
        for (double x = 1.12; x + 0.4 < g.walk - 0.05; x += 0.4) tile(door - 0.2, x, bars, false); // (its bars go the way one walks)
        if (f.cc == "JP" || f.cc == "KR" || f.cc == "CN" || f.cc == "TW" || f.cc == "BR")
            for (double y = door - 0.8; y > -9.0; y -= 0.4) tile(y, 0.32, dots, true);
    }
    if (l.bench && g.at && g.bench != 0) {
        const P3m o = g.at(g.bench, g.walk - 0.32);
        const int frame = cDark;
        m.box({o.x - 0.20, o.y - 0.8, o.z + 0.42}, {o.x + 0.18, o.y + 0.8, o.z + 0.46}, cSlats);
        m.paint({o.x + 0.20, o.y + 0.8, o.z + 0.55}, {o.x + 0.20, o.y - 0.8, o.z + 0.55}, {o.x + 0.26, o.y - 0.8, o.z + 0.86}, {o.x + 0.26, o.y + 0.8, o.z + 0.86}, cSlats);
        m.paint({o.x + 0.23, o.y - 0.8, o.z + 0.55}, {o.x + 0.23, o.y + 0.8, o.z + 0.55}, {o.x + 0.29, o.y + 0.8, o.z + 0.86}, {o.x + 0.29, o.y - 0.8, o.z + 0.86}, cWood);
        for (const double y : {-0.6, 0.6}) {
            m.box({o.x - 0.17, o.y + y - 0.03, o.z - 0.1}, {o.x - 0.12, o.y + y + 0.03, o.z + 0.42}, frame, Maker::top_);
            m.beam({o.x + 0.17, o.y + y, o.z - 0.1}, {o.x + 0.25, o.y + y, o.z + 0.88}, 0.06, 0.05, frame);
            m.box({o.x - 0.17, o.y + y - 0.03, o.z + 0.38}, {o.x + 0.18, o.y + y + 0.03, o.z + 0.42}, frame);
        }
    }
    if (l.bin && g.at && g.bin != 0) {
        const P3m o = g.at(g.bin, 0.72);
        const int c = f.cc == "GB" || f.cc == "AU" || f.cc == "NZ" || f.cc == "FR" || f.cc == "ES" ? cGreen : f.cc == "DE" || f.cc == "AT" ? cOrange : f.cc == "CN" || f.cc == "US" ? cGrey : cDark;
        m.round({o.x, o.y, o.z - 0.05}, o.z + 0.12, 0.05, 0.05, cDark, 6, false);
        m.round({o.x, o.y, o.z + 0.10}, o.z + 0.74, 0.17, 0.20, c, 10, false);
        m.round({o.x, o.y, o.z + 0.74}, o.z + 0.80, 0.21, 0.21, cBlack, 10, true);
    }
    return b;
}

// ---- the shelters ----

namespace {

int coat_cell(Coat c) { return static_cast<int>(c); }
Rgb coat_colour(Coat c) { return c <= Coat::navy ? kCoats[static_cast<int>(c)] : c == Coat::wood ? Rgb{126, 88, 56} : Rgb{24, 92, 150}; }

int near_coat(Rgb c) { // the one most like it, of those with a colour
    int best = cBlue;
    double off = 1e18;
    for (int i = cRed; i <= cNavy; ++i)
        if (const double d = (kCoats[i].r - c.r) * (kCoats[i].r - c.r) + (kCoats[i].g - c.g) * (kCoats[i].g - c.g) + (kCoats[i].b - c.b) * (kCoats[i].b - c.b); d < off) off = d, best = i;
    return best;
}

// the stop's name along a roof's edge, and its lines after it, on a ground of that colour; how wide it comes out
struct Band {
    int face = -1;
    double wide = 0, tall = 0;
};
Band name_band(StopSheet& s, const StopForms& f, const StopText& t, Rgb ground, double tall, double most, bool lines, bool glow) {
    Band o;
    o.tall = tall;
    std::string name = t.name;
    if (!name.empty() && text_wide(name, 1, Letters::bold, f.cc) <= 0) name = t.second;
    const auto row = stop_rows(name, 60, 1);
    std::string one = row.empty() ? std::string() : row[0];
    if (const auto rest = stop_rows(name, 60, 2); rest.size() > 1) one += " / " + rest[1];
    const double cap = tall * 0.5, tile = tall * 1.15;
    const std::size_t n = lines ? (std::min)(t.lines.size(), std::size_t{6}) : 0;
    const double tiles = static_cast<double>(n) * (tile + 0.02) + (n ? 0.06 : 0.0), words = one.empty() ? 0.0 : text_wide(one, cap, Letters::bold, f.cc) + cap;
    o.wide = (std::min)(most, (std::max)(words + tiles, 0.2));
    if (one.empty() && !n) return o;
    char key[96];
    std::snprintf(key, sizeof(key), "band%.2f,%.2f,%d,%d,", tall, o.wide, static_cast<int>(ground.r * 3 + ground.g * 5 + ground.b), glow ? 1 : 0);
    const auto all = t.lines;
    const double w = o.wide;
    o.face = s.add(key_of(f, t, key), w, tall, [=](Brush& q) {
        q.rect(0, 0, w, tall, ground);
        const double left = (std::max)(w - tiles, w * 0.4);
        q.text(cap * 0.3, tall * 0.25, left - cap * 0.6, cap, one, over(ground), Letters::bold, 0, f.cc);
        for (std::size_t i = 0; i < n; ++i) {
            StopForms g = f;
            if (!f.by_line && std::fabs(light(f.tile) - light(ground)) < 45) g.tile = over(ground), g.tile_ink = ground;
            const double each = (std::min)(tile + 0.02, (w - left) / static_cast<double>(n));
            draw_number(q, g, i == 5 && all.size() > 6 ? "+" : all[i].ref, left + 0.02 + static_cast<double>(i) * each, tall * 0.14, each - 0.02, tall * 0.72);
        }
    }, glow);
    return o;
}

struct ShedMaker : Maker {
    StopSheet& sheet;
    const StopForms& f;
    const StopLook& l;
    const StopText& t;
    double F, B, h; // its front, its back, half its length
    ShedMaker(StopBody& body, StopSheet& s, const StopForms& forms, const StopLook& look, const StopText& text)
        : Maker{body}, sheet(s), f(forms), l(look), t(text), F(-look.deep / 2), B(look.deep / 2), h(look.wide / 2) {}

    void bench(double x, double y0, double y1, int seat, int leg) { // x: its middle
        if (!l.seat || y1 - y0 < 0.5) return;
        box({x - 0.19, y0, 0.42}, {x + 0.19, y1, 0.46}, seat);
        const int n = (std::max)(2, static_cast<int>(std::lround((y1 - y0) / 1.3)) + 1);
        for (int i = 0; i < n; ++i) {
            const double y = y0 + 0.15 + (y1 - y0 - 0.3) * i / (n - 1);
            box({x - 0.03, y - 0.03, -0.05}, {x + 0.03, y + 0.03, 0.40}, leg, under | top_), box({x - 0.16, y - 0.025, 0.39}, {x + 0.16, y + 0.025, 0.42}, leg, top_);
        }
    }
    // a lit box with a poster on both sides, across the way (x0..x1) at y
    void poster(double x0, double x1, double y, double z0, double z1, int frame) {
        box({x0 - 0.05, y - 0.07, z0 - 0.05}, {x1 + 0.05, y + 0.07, z1 + 0.05}, frame);
        for (const double x : {x0 + 0.1, x1 - 0.1}) box({x - 0.04, y - 0.05, -0.35}, {x + 0.04, y + 0.05, z0}, frame, top_ | under);
        const int p = cPoster + (std::max)(0, l.poster) % 4, q = cPoster + ((std::max)(0, l.poster) + 1) % 4;
        const V2d lo = kit_uv(p, 0, 1), hi = kit_uv(p, 1, 0), lo2 = kit_uv(q, 0, 1), hi2 = kit_uv(q, 1, 0);
        quad({x0, y - 0.075, z0}, {x1, y - 0.075, z0}, {x1, y - 0.075, z1}, {x0, y - 0.075, z1}, lo, hi, kit);
        quad({x1, y + 0.075, z0}, {x0, y + 0.075, z0}, {x0, y + 0.075, z1}, {x1, y + 0.075, z1}, lo2, hi2, kit);
    }
    void wall_paper(double x, double y0, double y1, double z0, double z1, int cell) { // seen from the street
        box({x - 0.02, y0 - 0.03, z0 - 0.03}, {x + 0.02, y1 + 0.03, z1 + 0.03}, cDark);
        quad({x - 0.025, y1, z0}, {x - 0.025, y0, z0}, {x - 0.025, y0, z1}, {x - 0.025, y1, z1}, kit_uv(cell, 0, 1), kit_uv(cell, 1, 0), kit);
    }
    // the name on the edge over the street
    void name(double x, double z, double tall, Rgb ground, bool lines, double most = 0) {
        const Band n = name_band(sheet, f, t, ground, tall, most > 0 ? most : 2 * h - 0.3, lines, false);
        if (n.face < 0) return;
        const double w = n.wide / 2;
        face({x, w, z}, {x, -w, z}, {x, -w, z + tall}, {x, w, z + tall}, n.face);
    }
    void lamps(double x, double z) { // under its roof
        if (!l.lit) return;
        const double e = h - 0.45;
        box({x - 0.09, -e - 0.03, z - 0.035}, {x + 0.09, e + 0.03, z}, cGrey, under | top_);
        paint({x - 0.07, e, z - 0.036}, {x + 0.07, e, z - 0.036}, {x + 0.07, -e, z - 0.036}, {x - 0.07, -e, z - 0.036}, cLamp);
    }
    void live(double y, double z) { // hung from the roof
        if (!l.live) return;
        const int led = live_face(sheet, f, t), body = sheet.plain({20, 20, 22});
        const double w = (std::min)(0.72, B - F - 0.2), x = F + 0.12 + w / 2;
        board(x, y, z - 0.30, w, 0.22 * w / 0.72, 0.08, led, led, body);
        for (const double k : {-0.3, 0.3}) box({x + k * w - 0.012, y - 0.012, z - 0.12}, {x + k * w + 0.012, y + 0.012, z}, cDark, top_ | under);
    }
    // a roof that bends across: over x0..x1, z at both and in its middle
    void bent_roof(double x0, double x1, double z0, double z1, double mid, double y0, double y1, double thick, int over_, int under_, int edge) {
        constexpr int N = 8;
        const auto z = [&](double u) { return z0 + (z1 - z0) * u + (mid - (z0 + z1) / 2) * 4 * u * (1 - u); };
        for (int i = 0; i < N; ++i) {
            const double a = static_cast<double>(i) / N, c = static_cast<double>(i + 1) / N, xa = x0 + (x1 - x0) * a, xc = x0 + (x1 - x0) * c;
            paint({xa, y0, z(a) + thick}, {xc, y0, z(c) + thick}, {xc, y1, z(c) + thick}, {xa, y1, z(a) + thick}, over_);
            paint({xa, y1, z(a)}, {xc, y1, z(c)}, {xc, y0, z(c)}, {xa, y0, z(a)}, under_);
            for (const double y : {y0, y1}) {
                const bool far_ = y == y1;
                const double s0 = far_ ? xc : xa, s1 = far_ ? xa : xc, t0 = far_ ? c : a, t1 = far_ ? a : c;
                paint({s0, y, z(t0) - 0.02}, {s1, y, z(t1) - 0.02}, {s1, y, z(t1) + thick + 0.01}, {s0, y, z(t0) + thick + 0.01}, edge);
            }
        }
        paint({x0, y1, z0 - 0.02}, {x0, y0, z0 - 0.02}, {x0, y0, z0 + thick + 0.01}, {x0, y1, z0 + thick + 0.01}, edge);
        paint({x1, y0, z1 - 0.02}, {x1, y1, z1 - 0.02}, {x1, y1, z1 + thick + 0.01}, {x1, y0, z1 + thick + 0.01}, edge);
    }
    // two slopes, their ridge along the way
    void gable(double x0, double x1, double y0, double y1, double z0, double z1, int cover, int soffit, int edge) {
        const double m = (x0 + x1) / 2;
        paint({x0, y1, z0}, {x0, y0, z0}, {m, y0, z1}, {m, y1, z1}, cover), paint({x1, y0, z0}, {x1, y1, z0}, {m, y1, z1}, {m, y0, z1}, cover);
        paint({x0, y0, z0 - 0.06}, {x0, y1, z0 - 0.06}, {m, y1, z1 - 0.06}, {m, y0, z1 - 0.06}, soffit), paint({x1, y1, z0 - 0.06}, {x1, y0, z0 - 0.06}, {m, y0, z1 - 0.06}, {m, y1, z1 - 0.06}, soffit);
        paint({x0, y1, z0 - 0.10}, {x0, y0, z0 - 0.10}, {x0, y0, z0 + 0.01}, {x0, y1, z0 + 0.01}, edge), paint({x1, y0, z0 - 0.10}, {x1, y1, z0 - 0.10}, {x1, y1, z0 + 0.01}, {x1, y0, z0 + 0.01}, edge);
        for (const double y : {y0 - 0.01, y1 + 0.01}) { // the boards of its ends
            const double s = y < 0 ? 1 : -1;
            const double a = s > 0 ? x0 : x1, c = s > 0 ? x1 : x0;
            paint({a, y, z0 - 0.10}, {m, y, z1 - 0.10}, {m, y, z1 + 0.02}, {a, y, z0 + 0.02}, edge), paint({m, y, z1 - 0.10}, {c, y, z0 - 0.10}, {c, y, z0 + 0.02}, {m, y, z1 + 0.02}, edge);
        }
    }
    void triangle(double x0, double x1, double y, double z0, double z1, int cell, bool to_us) { // a wall's end up to its gable
        const double m = (x0 + x1) / 2;
        constexpr int N = 4; // (in strips, for its pattern to go on)
        for (int i = 0; i < 2 * N; ++i) {
            const double a = x0 + (x1 - x0) * i / (2.0 * N), c = x0 + (x1 - x0) * (i + 1) / (2.0 * N);
            const auto z = [&](double x) { return z1 - (z1 - z0) * std::fabs(x - m) / (m - x0); };
            if (to_us) paint({a, y, z0}, {c, y, z0}, {c, y, z(c)}, {a, y, z(a) + 1e-3}, cell);
            else paint({c, y, z0}, {a, y, z0}, {a, y, z(a)}, {c, y, z(c) + 1e-3}, cell); // (the 1 mm at its first edge, which paint measures)
        }
    }
    // a wall across the way with a window in it
    void end_wall(double x0, double x1, double y0, double y1, double z1, double wx0, double wx1, double wz0, double wz1, int low, int high, double turn) { // low up to `turn`
        const auto part = [&](double a, double c, double z, double e) {
            if (c - a < 0.01 || e - z < 0.01) return;
            if (z < turn && e > turn) box({a, y0, z}, {c, y1, turn}, low, top_), box({a, y0, turn}, {c, y1, e}, high);
            else box({a, y0, z}, {c, y1, e}, z < turn ? low : high);
        };
        if (wx1 - wx0 < 0.15) return part(x0, x1, -0.4, z1);
        part(x0, wx0, -0.4, z1), part(wx1, x1, -0.4, z1), part(wx0, wx1, -0.4, wz0), part(wx0, wx1, wz1, z1);
    }

    void glass_box(int frame) { // the back of glass, one end of it, a poster at the other
        for (const double y : {-h + 0.04, 0.0, h - 0.04}) box({B - 0.075, y - 0.035, -0.35}, {B - 0.005, y + 0.035, 2.42}, frame, under | top_);
        pane({B - 0.04, h - 0.09, 0}, {B - 0.04, 0.05, 0}, 0.17, 2.12), pane({B - 0.04, -0.05, 0}, {B - 0.04, -h + 0.09, 0}, 0.17, 2.12);
        for (const double z : {0.14, 2.12}) box({B - 0.06, -h + 0.07, z}, {B - 0.02, h - 0.07, z + 0.04}, frame);
        const double x0 = F + (B - F) * 0.28;
        const auto side = [&](double y) {
            pane({x0, y, 0}, {B - 0.09, y, 0}, 0.17, 2.12);
            box({x0 - 0.04, y - 0.025, -0.35}, {x0, y + 0.025, 2.42}, frame, under | top_);
            for (const double z : {0.14, 2.12}) box({x0, y - 0.02, z}, {B - 0.075, y + 0.02, z + 0.04}, frame);
        };
        side(-h + 0.05);
        if (l.poster >= 0) {
            const double w = (std::min)(1.16, B - F - 0.16);
            poster(B - 0.1 - w, B - 0.1, h - 0.1, 0.36, 0.36 + w * 1.5, frame);
        } else side(h - 0.05);
    }
};

} // namespace

StopBody stop_shed(StopSheet& sheet, const StopForms& f, const StopLook& l, const StopText& t, bool left) {
    StopBody b;
    b.left = left;
    ShedMaker m(b, sheet, f, l, t);
    using K = Maker;
    const double F = m.F, B = m.B, h = m.h;
    const int coat = coat_cell(l.coat);
    const Rgb ground = coat_colour(l.coat);
    const int frame = l.coat == Coat::steel || l.coat == Coat::white || l.coat == Coat::green || l.coat == Coat::dark ? coat : cDark;
    switch (l.shed) {
    case Shed::none: return b;
    case Shed::glass: {
        m.glass_box(frame);
        m.box({F - 0.25, -h - 0.06, 2.42}, {B + 0.06, h + 0.06, 2.50}, coat, K::under, cRoof);
        m.paint({F - 0.25, h + 0.06, 2.42}, {B + 0.06, h + 0.06, 2.42}, {B + 0.06, -h - 0.06, 2.42}, {F - 0.25, -h - 0.06, 2.42}, cUnder);
        m.box({F - 0.31, -h - 0.09, 2.34}, {F - 0.25, h + 0.09, 2.58}, coat);
        m.name(F - 0.315, 2.36, 0.20, ground, true);
        m.lamps(-0.05, 2.42), m.live(-h * 0.45, 2.42);
        m.bench(B - 0.33, -h + 0.45, l.poster >= 0 ? h - 1.35 : h - 0.7, l.coat == Coat::steel || l.coat == Coat::dark ? cHoles : cSlats, frame);
        m.wall_paper(B - 0.08, h - 1.15, h - 0.55, 1.0, 1.85, cMap), m.wall_paper(B - 0.08, h - 0.48 - 0.0, h - 0.18, 1.2, 1.7, cPaper);
        break;
    }
    case Shed::arch: {
        for (const double y : {-h + 0.2, h - 0.2}) {
            m.round({B - 0.06, y, -0.35}, 2.32, 0.04, 0.04, coat, 8, false), m.round({F + 0.14, y, -0.35}, 2.36, 0.04, 0.04, coat, 8, false);
            for (int i = 0; i < 6; ++i) { // the bow over them
                const auto at = [&](double u) { return P3m{F + 0.14 + (B - F - 0.2) * u, y, 2.33 + 0.30 * 4 * u * (1 - u) - 0.02}; };
                m.beam(at(i / 6.0), at((i + 1) / 6.0), 0.05, 0.05, coat);
            }
        }
        m.round({B - 0.06, 0, -0.35}, 2.30, 0.035, 0.035, coat, 8, false);
        m.bent_roof(F - 0.22, B + 0.18, 2.24, 2.24, 2.66, -h, h, 0.03, cPoly, cPoly, coat);
        m.pane({B - 0.06, h - 0.26, 0}, {B - 0.06, 0.05, 0}, 0.25, 2.05), m.pane({B - 0.06, -0.05, 0}, {B - 0.06, -h + 0.26, 0}, 0.25, 2.05);
        for (const double z : {0.21, 2.05}) m.box({B - 0.08, -h + 0.2, z}, {B - 0.04, h - 0.2, z + 0.04}, coat);
        if (l.poster >= 0 && B - F > 1.2) m.poster(F + 0.24, B - 0.14, h - 0.2, 0.4, 0.4 + (B - F - 0.38) * 1.5, coat);
        else m.pane({F + 0.4, h - 0.2, 0}, {B - 0.12, h - 0.2, 0}, 0.25, 2.05);
        m.pane({F + 0.55, -h + 0.2, 0}, {B - 0.12, -h + 0.2, 0}, 0.25, 2.05);
        m.box({F - 0.27, -h - 0.02, 2.12}, {F - 0.23, h + 0.02, 2.36}, coat); // the board with its name, before the roof's edge
        for (const double y : {-h + 0.2, h - 0.2}) m.box({F - 0.23, y - 0.02, 2.20}, {F + 0.12, y + 0.02, 2.24}, coat, K::left_ | K::right_);
        m.name(F - 0.275, 2.14, 0.20, ground, true, 2 * h - 0.3);
        m.lamps(B - 0.35, 2.36), m.live(-h * 0.4, 2.42);
        m.bench(B - 0.32, -h + 0.5, h - 0.9, cSlats, coat);
        m.wall_paper(B - 0.10, 0.3, 0.9, 1.0, 1.8, cMap);
        break;
    }
    case Shed::bent: {
        for (const double y : {-h + 0.35, 0.0, h - 0.35}) {
            m.box({B - 0.14, y - 0.045, -0.35}, {B - 0.05, y + 0.045, 2.24}, coat, K::under);
            m.beam({B - 0.10, y, 2.20}, {B - 0.32, y, 2.42}, 0.08, 0.10, coat), m.beam({B - 0.30, y, 2.41}, {F - 0.12, y, 2.60}, 0.07, 0.09, coat);
        }
        if (f.clear_roof) { // tinted glass over a grid of bars: darker from above than with the sky behind it
            const int above = sheet.plain({104, 128, 124}), below = sheet.plain({146, 174, 168});
            m.face({F - 0.22, -h, 2.70}, {B + 0.02, -h, 2.44}, {B + 0.02, h, 2.44}, {F - 0.22, h, 2.70}, above), m.face({F - 0.22, h, 2.66}, {B + 0.02, h, 2.40}, {B + 0.02, -h, 2.40}, {F - 0.22, -h, 2.66}, below);
            for (const double y : {-0.5 * (h - 0.35), 0.5 * (h - 0.35)}) m.beam({B, y, 2.38}, {F - 0.20, y, 2.636}, 0.04, 0.05, coat);
            const double mid = (F + B) / 2 - 0.10;
            m.beam({mid, -h, 2.51}, {mid, h, 2.51}, 0.05, 0.05, coat);
        } else m.paint({F - 0.22, -h, 2.70}, {B + 0.02, -h, 2.44}, {B + 0.02, h, 2.44}, {F - 0.22, h, 2.70}, cRoof), m.paint({F - 0.22, h, 2.66}, {B + 0.02, h, 2.40}, {B + 0.02, -h, 2.40}, {F - 0.22, -h, 2.66}, cUnder);
        for (const double s : {-1.0, 1.0}) {
            const double y = s * h, a = s < 0 ? F - 0.22 : B + 0.02, c = s < 0 ? B + 0.02 : F - 0.22, za = s < 0 ? 2.64 : 2.38, zc = s < 0 ? 2.38 : 2.64;
            m.paint({a, y, za}, {c, y, zc}, {c, y, zc + 0.08}, {a, y, za + 0.08}, coat);
        }
        m.box({F - 0.27, -h, 2.56}, {F - 0.22, h, 2.76}, coat), m.box({B + 0.02, -h, 2.36}, {B + 0.05, h, 2.47}, coat);
        m.name(F - 0.275, 2.57, 0.18, ground, true);
        const double low = f.clear_roof ? 0.22 : 0.55; // (where its glass begins)
        m.pane({B - 0.095, h - 0.4, 0}, {B - 0.095, 0.05, 0}, low, 2.05), m.pane({B - 0.095, -0.05, 0}, {B - 0.095, -h + 0.4, 0}, low, 2.05);
        for (const double z : {low - 0.04, 2.05}) m.box({B - 0.115, -h + 0.35, z}, {B - 0.075, h - 0.35, z + 0.04}, coat);
        if (f.clear_roof) { // one bench of wood, and a poster across its far end
            if (l.seat) {
                m.box({B - 0.50, -h + 0.45, 0.44}, {B - 0.15, 0.55, 0.49}, cSlats);
                for (const double y : {-h + 0.7, -0.35, 0.35}) m.beam({B - 0.12, y, 0.32}, {B - 0.44, y, 0.42}, 0.04, 0.05, coat);
            }
            const double w = (std::min)(1.0, B - F - 0.16);
            if (l.poster >= 0) m.poster(B - 0.1 - w, B - 0.1, h - 0.1, 0.36, 0.36 + w * 1.5, coat);
            m.lamps(B - 0.36, 2.40), m.live(-h * 0.4, 2.44);
            break;
        }
        if (l.seat) m.box({B - 0.42, -h + 0.45, 0.46}, {B - 0.15, -0.1, 0.50}, cSlats), m.beam({B - 0.30, 0.15, 0.76}, {B - 0.30, h - 0.45, 0.76}, 0.09, 0.05, cSteel);
        for (const double y : {-h + 0.7, -0.35}) m.beam({B - 0.12, y, 0.34}, {B - 0.36, y, 0.45}, 0.04, 0.05, coat);
        for (const double y : {0.4, h - 0.6}) m.beam({B - 0.12, y, 0.70}, {B - 0.29, y, 0.74}, 0.04, 0.04, coat);
        m.wall_paper(B - 0.13, h - 1.2, h - 0.6, 1.0, 1.8, cMap);
        m.lamps(B - 0.36, 2.40), m.live(-h * 0.4, 2.44);
        break;
    }
    case Shed::sheet: {
        const int ribs = l.coat == Coat::blue ? cRibsBlue : l.coat == Coat::green ? cRibsGreen : l.coat == Coat::cream || l.coat == Coat::orange ? cRibsCream : cRibs;
        const auto z = [&](double x) { return 2.60 - (x - (F - 0.30)) * 0.44 / (B - F + 0.52); }; // the roof falls to the back
        for (const double y : {-h + 0.1, h - 0.1}) {
            m.box({F + 0.05, y - 0.035, -0.35}, {F + 0.12, y + 0.035, z(F + 0.12) - 0.05}, coat, K::under | K::top_), m.box({B - 0.12, y - 0.035, -0.35}, {B - 0.05, y + 0.035, z(B - 0.05) - 0.05}, coat, K::under | K::top_);
            m.beam({F - 0.22, y, z(F - 0.22) - 0.09}, {B + 0.16, y, z(B + 0.16) - 0.09}, 0.06, 0.08, coat);
        }
        m.box({B - 0.12, -0.035, -0.35}, {B - 0.05, 0.035, z(B - 0.05) - 0.05}, coat, K::under | K::top_);
        // (its waves run down the slope)
        m.paint({B + 0.22, -h - 0.15, z(B + 0.22)}, {B + 0.22, h + 0.15, z(B + 0.22)}, {F - 0.30, h + 0.15, 2.60}, {F - 0.30, -h - 0.15, 2.60}, ribs), m.paint({B + 0.22, h + 0.15, z(B + 0.22) - 0.02}, {B + 0.22, -h - 0.15, z(B + 0.22) - 0.02}, {F - 0.30, -h - 0.15, 2.58}, {F - 0.30, h + 0.15, 2.58}, cRibs);
        for (const double x : {F - 0.18, 0.0, B + 0.05}) m.box({x - 0.03, -h - 0.1, z(x) - 0.08}, {x + 0.03, h + 0.1, z(x) - 0.025}, coat);
        m.paint({B - 0.045, -h + 0.13, 0.12}, {B - 0.045, h - 0.13, 0.12}, {B - 0.045, h - 0.13, 1.25}, {B - 0.045, -h + 0.13, 1.25}, ribs), m.paint({B - 0.055, h - 0.13, 0.12}, {B - 0.055, -h + 0.13, 0.12}, {B - 0.055, -h + 0.13, 1.25}, {B - 0.055, h - 0.13, 1.25}, ribs);
        for (const double z : {0.10, 1.23, 1.70}) m.box({B - 0.10, -h + 0.13, z}, {B - 0.06, h - 0.13, z + 0.04}, coat);
        m.box({F - 0.33, -h * 0.72, 2.36}, {F - 0.30, h * 0.72, 2.62}, cWhite);
        m.name(F - 0.335, 2.385, 0.21, kCoats[cWhite], true, 2 * h * 0.70);
        m.bench(B - 0.36, -h + 0.35, h - 0.35, cSlats, coat);
        m.lamps(0.1, 2.24), m.live(-h * 0.4, 2.40);
        break;
    }
    case Shed::slab: {
        const bool mosaic = l.coat == Coat::mosaic;
        const int low = coat, high = mosaic ? cMosaic : l.coat == Coat::white ? cWhite : cWorn;
        const double turn = mosaic ? 0.0 : 0.95, x0 = F + 0.2;
        m.box({F - 0.05, -h - 0.02, -0.5}, {B + 0.02, h + 0.02, 0.03}, cConcrete, K::under, cFloor);
        m.end_wall(B - 0.14, B, -h, h, 2.26, 0, 0, 0, 0, mosaic ? cConcrete : low, high, mosaic ? 0.12 : turn);
        m.end_wall(x0, B - 0.14, -h, -h + 0.14, 2.26, x0 + 0.28, (std::max)(x0 + 0.29, B - 0.45), 1.05, 1.72, mosaic ? cConcrete : low, high, mosaic ? 0.12 : turn);
        m.end_wall(x0, B - 0.14, h - 0.14, h, 2.26, 0, 0, 0, 0, mosaic ? cConcrete : low, high, mosaic ? 0.12 : turn);
        // the slab, its edge a little higher at the front
        m.box({F - 0.35, -h - 0.22, 2.26}, {B + 0.16, h + 0.22, 2.38}, cWorn, 0, cConcrete);
        m.box({F - 0.37, -h - 0.24, 2.22}, {F - 0.27, h + 0.24, 2.46}, mosaic ? cWorn : l.coat == Coat::white ? cBlue : coat);
        const Rgb edge = mosaic ? Rgb{168, 165, 157} : l.coat == Coat::white ? kCoats[cBlue] : ground;
        m.name(F - 0.375, 2.245, 0.19, edge, true);
        if (l.seat) {
            m.box({B - 0.56, -h + 0.16, 0.38}, {B - 0.14, h - 0.16, 0.46}, cSlats);
            for (const double y : {-h * 0.55, 0.0, h * 0.55}) m.box({B - 0.50, y - 0.08, 0.02}, {B - 0.18, y + 0.08, 0.38}, cConcrete, K::under | K::top_);
        }
        m.wall_paper(B - 0.17, 0.35, 0.80, 1.25, 1.85, cPaper);
        m.lamps(0, 2.26), m.live(-h * 0.4, 2.26);
        break;
    }
    case Shed::brick: {
        const double x0 = F + 0.12, w = 0.2;
        const int side = l.coat == Coat::cream ? cCream : cBrick;
        m.box({F - 0.05, -h - 0.02, -0.5}, {B + 0.02, h + 0.02, 0.04}, cConcrete, K::under, cFloor);
        m.end_wall(B - w, B, -h, h, 2.12, 0, 0, 0, 0, cBrick, side, 0.6);
        for (const int s : {-1, 1}) {
            const double a = s < 0 ? -h : h - w, c = a + w, wx0 = x0 + 0.38, wx1 = B - w - 0.18;
            m.end_wall(x0, B - w, a, c, 2.12, wx0, wx1, 1.0, 1.75, cBrick, side, 0.6);
            m.pane({wx0, (a + c) / 2, 0}, {wx1, (a + c) / 2, 0}, 1.0, 1.75);
            m.box({wx0 - 0.03, a - 0.03, 0.95}, {wx1 + 0.03, c + 0.03, 1.0}, cConcrete);
            m.triangle(x0, B, s < 0 ? a : c, 2.12, 2.12 + (B - x0) * 0.42, side, s < 0), m.triangle(x0, B, s < 0 ? c : a, 2.12, 2.12 + (B - x0) * 0.42, side, s > 0);
            m.box({x0, s < 0 ? c : a - 0.42, -0.4}, {x0 + w, s < 0 ? c + 0.42 : a, 2.12}, cBrick, K::under); // (the front comes in a little at both ends)
        }
        m.box({x0, -h + w, 2.0}, {x0 + 0.16, h - w, 2.14}, cWhite);
        m.gable(x0 - 0.26, B + 0.26, -h - 0.18, h + 0.18, 2.04, 2.04 + ((B - x0) / 2 + 0.26) * 0.84 + 0.02, f.cc == "GB" || f.cc == "IE" ? cShingle : cTiles, cWood, cWhite);
        m.box({x0 - 0.30, -h * 0.62, 1.88}, {x0 - 0.26, h * 0.62, 2.10}, cWhite); // (before the eaves)
        m.name(x0 - 0.305, 1.90, 0.18, kCoats[cWhite], true, h * 1.2);
        m.bench(B - w - 0.24, -h + 0.45, h - 0.45, cSlats, cDark);
        m.wall_paper(B - w - 0.03, -0.3, 0.3, 1.05, 1.8, cPaper);
        break;
    }
    case Shed::wood: {
        const int wall = l.coat == Coat::red ? cRed : cWood, trim = l.coat == Coat::red ? cWhite : cWood;
        const double x0 = F + 0.08;
        m.box({F - 0.05, -h - 0.05, -0.5}, {B + 0.05, h + 0.05, 0.04}, cConcrete, K::under, cFloor);
        for (const double y : {-h + 0.06, h - 0.06})
            for (const double x : {x0 + 0.06, B - 0.06}) m.box({x - 0.06, y - 0.06, -0.3}, {x + 0.06, y + 0.06, 2.12}, trim, K::under | K::top_);
        m.box({B - 0.08, -h + 0.12, 0.10}, {B - 0.03, h - 0.12, 2.06}, wall);
        for (const int s : {-1, 1}) {
            const double y = s * (h - 0.06), a = y - 0.025, c = y + 0.025, wx0 = x0 + 0.42, wx1 = B - 0.32;
            for (const auto& [p, q, z0, z1] : {std::array<double, 4>{x0 + 0.12, wx0, 0.1, 2.06}, {wx1, B - 0.12, 0.1, 2.06}, {wx0, wx1, 0.1, 1.05}, {wx0, wx1, 1.72, 2.06}}) m.box({p, a, z0}, {q, c, z1}, wall);
            for (const auto& [p, q, z0, z1] : {std::array<double, 4>{wx0 - 0.04, wx1 + 0.04, 1.02, 1.08}, {wx0 - 0.04, wx1 + 0.04, 1.69, 1.75}, {wx0 - 0.04, wx0 + 0.02, 1.02, 1.75}, {wx1 - 0.02, wx1 + 0.04, 1.02, 1.75}}) m.box({p, a - 0.015, z0}, {q, c + 0.015, z1}, trim);
            const double top = 2.10 + (B - x0) * 0.40;
            m.triangle(x0, B, y - 0.02, 2.10, top, wall, true), m.triangle(x0, B, y + 0.02, 2.10, top, wall, false);
        }
        for (const double x : {x0 + 0.06, B - 0.06}) m.box({x - 0.06, -h - 0.15, 2.06}, {x + 0.06, h + 0.15, 2.18}, trim);
        for (const double s : {-1.0, 1.0}) m.beam({x0 + 0.06, s * (h - 0.55), 2.08}, {x0 + 0.06, s * (h - 0.12), 1.62}, 0.08, 0.08, trim); // braces
        m.gable(x0 - 0.30, B + 0.28, -h - 0.28, h + 0.28, 2.10, 2.10 + ((B - x0) / 2 + 0.29) * 0.80 + 0.04, f.cc == "JP" ? cRibs : cShingle, cWood, trim);
        m.box({x0 - 0.34, -h * 0.60, 1.95}, {x0 - 0.30, h * 0.60, 2.17}, l.coat == Coat::red ? cWhite : cCream); // (before the eaves)
        m.name(x0 - 0.345, 1.97, 0.18, l.coat == Coat::red ? kCoats[cWhite] : kCoats[cCream], true, h * 1.15);
        m.bench(B - 0.32, -h + 0.25, h - 0.25, cSlats, cWood);
        m.wall_paper(B - 0.11, -0.28, 0.28, 1.05, 1.75, cPaper);
        break;
    }
    case Shed::cabin: { // closed, its door in the middle
        const double z1 = 2.45, door = 0.55;
        m.box({F - 0.04, -h - 0.04, -0.4}, {B + 0.04, h + 0.04, 0.05}, cConcrete, K::under, cFloor);
        for (const double y : {-h + 0.04, -h / 3, h / 3, h - 0.04}) m.box({B - 0.08, y - 0.04, 0.05}, {B, y + 0.04, z1}, coat, K::top_ | K::under);
        for (const double y : {-h + 0.04, -door - 0.03, door + 0.03, h - 0.04}) m.box({F, y - 0.04, 0.05}, {F + 0.08, y + 0.04, z1}, coat, K::top_ | K::under);
        m.pane({B - 0.04, h - 0.08, 0}, {B - 0.04, -h + 0.08, 0}, 0.3, z1);
        m.pane({F + 0.04, -h + 0.08, 0}, {F + 0.04, -door - 0.07, 0}, 0.3, z1), m.pane({F + 0.04, door + 0.07, 0}, {F + 0.04, h - 0.08, 0}, 0.3, z1);
        m.pane({F + 0.13, door + 0.1, 0}, {F + 0.13, door + 1.05, 0}, 0.1, 2.15); // (the door, pushed aside)
        m.pane({F + 0.08, -h + 0.04, 0}, {B - 0.08, -h + 0.04, 0}, 0.3, z1);
        m.poster(F + 0.3, F + 0.3 + (std::min)(1.16, B - F - 0.5), h - 0.09, 0.42, 0.42 + (std::min)(1.16, B - F - 0.5) * 1.5, coat);
        for (const double x : {F + 0.04, B - 0.04})
            for (const double z : {0.05, 1.05})
                for (const int s : {-1, 1}) {
                    if (x < 0) m.box({x - 0.03, s < 0 ? -h + 0.08 : door + 0.07, z}, {x + 0.03, s < 0 ? -door - 0.07 : h - 0.08, z + (z < 0.5 ? 0.25 : 0.05)}, coat);
                    else if (s < 0) m.box({x - 0.03, -h + 0.08, z}, {x + 0.03, h - 0.08, z + (z < 0.5 ? 0.25 : 0.05)}, coat);
                }
        m.box({F - 0.35, -h - 0.15, z1}, {B + 0.15, h + 0.15, z1 + 0.32}, coat, K::under, cRoof);
        m.paint({F - 0.35, h + 0.15, z1}, {B + 0.15, h + 0.15, z1}, {B + 0.15, -h - 0.15, z1}, {F - 0.35, -h - 0.15, z1}, cUnder);
        m.name(F - 0.355, z1 + 0.05, 0.22, ground, true);
        for (const double y : {-h * 0.55, h * 0.45}) { // what cools it
            m.box({-0.35, y - 0.55, z1 + 0.32}, {0.40, y + 0.55, z1 + 0.72}, cWhite, K::under | K::left_);
            m.quad({-0.35, y + 0.55, z1 + 0.32}, {-0.35, y - 0.55, z1 + 0.32}, {-0.35, y - 0.55, z1 + 0.72}, {-0.35, y + 0.55, z1 + 0.72}, K::kit_uv(cGrille, 0, 1), K::kit_uv(cGrille, 1, 0), K::kit);
        }
        m.bench(B - 0.36, -h + 0.35, h - 0.6, cHoles, cDark);
        m.lamps(0, z1), m.live(-door - 0.5, z1);
        break;
    }
    case Shed::lights: { // three lit boxes between four posts: the lines in the middle one
        const double w = (2 * h - 0.3) / 3, z0 = 0.42, z1 = 2.10;
        for (int i = 0; i < 4; ++i) {
            const double y = -h + 0.06 + i * (2 * h - 0.12) / 3;
            m.box({B - 0.16, y - 0.06, -0.35}, {B - 0.04, y + 0.06, 2.5}, coat, K::under | K::top_);
            m.beam({B - 0.10, y, 2.44}, {F - 0.28, y, 2.52}, 0.08, 0.10, coat);
        }
        const int lines = [&] {
            const std::size_t n = (std::min)(t.lines.size(), std::size_t{5});
            const double W = w - 0.16, H = z1 - z0 - 0.1;
            const auto all = t.lines;
            return sheet.add(key_of(f, t, "wall"), W, H, [=](Brush& q) {
                q.rect(0, 0, W, H, {206, 210, 212});
                if (n == 0) return draw_map(q, W, H);
                const double each = (std::min)(0.40, H / static_cast<double>(n));
                for (std::size_t i = 0; i < n; ++i) draw_line_plate(q, f, all[i], 0, each * static_cast<double>(i), W, each - 0.012);
                Brush under_ = q.inside(0, each * static_cast<double>(n));
                if (H - each * static_cast<double>(n) > 0.12) draw_map(under_, W, H - each * static_cast<double>(n));
            }, true);
        }();
        for (int i = 0; i < 3; ++i) {
            const double y0 = -h + 0.12 + i * (2 * h - 0.12) / 3, y1 = y0 + w - 0.02;
            m.box({B - 0.18, y0 + 0.02, z0}, {B - 0.02, y1 - 0.02, z1}, coat);
            const double x = B - 0.185, a = y0 + 0.07, c = y1 - 0.07;
            if (i == 1) m.face({x, c, z0 + 0.05}, {x, a, z0 + 0.05}, {x, a, z1 - 0.05}, {x, c, z1 - 0.05}, lines);
            else
                for (int k = 0; k < 2; ++k) { // two posters side by side
                    const double p = a + (c - a) * k / 2 + 0.01, q = a + (c - a) * (k + 1) / 2 - 0.01;
                    const int one = cPoster + ((std::max)(0, l.poster) + i / 2 + k * 2) % 4;
                    m.quad({x, q, z0 + 0.05}, {x, p, z0 + 0.05}, {x, p, z1 - 0.05}, {x, q, z1 - 0.05}, K::kit_uv(one, 0, 0.93), K::kit_uv(one, 1, 0), K::kit);
                }
            for (int k = 0; k < 2; ++k) { // and to the houses
                const double p = y0 + 0.07 + (c - a) * k / 2 + 0.01, q = y0 + 0.07 + (c - a) * (k + 1) / 2 - 0.01;
                const int one = cPoster + ((std::max)(0, l.poster) + i + k) % 4;
                m.quad({B - 0.015, p, z0 + 0.05}, {B - 0.015, q, z0 + 0.05}, {B - 0.015, q, z1 - 0.05}, {B - 0.015, p, z1 - 0.05}, K::kit_uv(one, 0, 0.93), K::kit_uv(one, 1, 0), K::kit);
            }
        }
        m.box({F - 0.35, -h - 0.2, 2.54}, {B + 0.15, h + 0.2, 2.62}, coat, K::under, cRoof);
        m.paint({F - 0.35, h + 0.2, 2.54}, {B + 0.15, h + 0.2, 2.54}, {B + 0.15, -h - 0.2, 2.54}, {F - 0.35, -h - 0.2, 2.54}, cUnder);
        m.box({F - 0.42, -h - 0.24, 2.48}, {F - 0.35, h + 0.24, 2.80}, coat);
        m.name(F - 0.425, 2.50, 0.28, ground, false);
        m.lamps(F + 0.2, 2.54), m.live(-h * 0.33, 2.54);
        m.bench(B - 0.42, -h + 0.4, -h + 0.4 + w * 0.8, cSlats, coat), m.bench(B - 0.42, h - 0.4 - w * 0.8, h - 0.4, cSlats, coat);
        break;
    }
    case Shed::hoarding: { // India's: posters at the back, the name in large letters over the roof
        for (const double y : {-h + 0.1, 0.0, h - 0.1}) {
            m.round({B - 0.08, y, -0.35}, 2.42, 0.045, 0.045, cSteel, 8, false);
            if (y != 0) m.round({F + 0.10, y, -0.35}, 2.42, 0.045, 0.045, cSteel, 8, false);
        }
        m.box({F - 0.25, -h - 0.1, 2.40}, {B + 0.1, h + 0.1, 2.48}, cWhite, 0, cRoof);
        m.box({F - 0.28, -h - 0.1, 2.44}, {F - 0.18, h + 0.1, 3.06}, f.cc == "IN" ? cBlue : cGreen);
        const Rgb sign = f.cc == "IN" ? kCoats[cBlue] : kCoats[cGreen];
        const Names nm = names_of(f, t, 40, 1);
        const double W = 2 * h - 0.3;
        const int big = sheet.add(key_of(f, t, "over"), W, 0.5, [=](Brush& q) {
            q.rect(0, 0, W, 0.5, sign);
            draw_bus(q, Bus::front, 0.03, 0.03, 0.44, kPaper, sign);
            if (!nm.rows.empty()) q.text(0.55, nm.second.empty() ? 0.16 : 0.08, W - 1.4, 0.17, nm.rows[0], kPaper, Letters::bold, 0, f.cc);
            if (!nm.second.empty()) q.text(0.55, 0.35, W - 1.4, 0.085, nm.second, kPaper, Letters::plain, 0, f.cc);
            q.text(W - 0.8, f.word2.empty() ? 0.19 : 0.12, 0.74, 0.09, f.word, {250, 214, 60}, Letters::bold, 0, f.cc);
            if (!f.word2.empty()) q.text(W - 0.8, 0.29, 0.74, 0.08, f.word2, {250, 214, 60}, Letters::bold, 0, f.cc);
        }, true);
        m.face({F - 0.285, W / 2, 2.5}, {F - 0.285, -W / 2, 2.5}, {F - 0.285, -W / 2, 3.0}, {F - 0.285, W / 2, 3.0}, big);
        m.box({B - 0.12, -h + 0.16, 0.55}, {B - 0.05, h - 0.16, 2.0}, cSteel);
        for (int i = 0; i < 4 && l.poster >= 0; ++i) {
            const double p = -h + 0.3 + i * (2 * h - 0.6) / 4 + 0.05, q = p + (2 * h - 0.6) / 4 - 0.1;
            const int one = cPoster + (l.poster + i) % 4;
            m.quad({B - 0.125, q, 0.62}, {B - 0.125, p, 0.62}, {B - 0.125, p, 1.93}, {B - 0.125, q, 1.93}, K::kit_uv(one, 0, 0.88), K::kit_uv(one, 1, 0.08), K::kit);
        }
        m.bench(B - 0.40, -h + 0.3, h - 0.3, cHoles, cSteel);
        m.lamps(0, 2.40), m.live(-h * 0.4, 2.40);
        break;
    }
    }
    return b;
}

// ---- a Metrobus' station ----

StopBody stop_station(StopSheet& sheet, const StopForms& f, const StopText& t, double w, double metres, unsigned seed, bool left) {
    StopBody b;
    b.left = left;
    StopLook l;
    l.lit = true, l.poster = static_cast<int>(seed % 4), l.wide = metres, l.deep = w;
    ShedMaker m(b, sheet, f, l, t);
    using K = Maker;
    const int accent = f.cc == "AR" || f.cc.empty() ? static_cast<int>(cYellow) : near_coat(f.cc == "MX" || f.cc == "CO" ? kCoats[cRed] : f.head), seats = accent == cNavy ? static_cast<int>(cBlue) : accent;
    const double L = metres / 2, F = L - 3.0, top = kStationTop; // (as write_station_sco's: ramps of 3 m)
    // the platform: paving, a strip to be felt along its edge, the edge itself
    m.box({0.0, -F, -0.4}, {w, F, top}, cConcrete, K::under, cFloor);
    b.solid.push_back({{0.0, -F, -0.4}, {w, F, top}});
    m.paint({0.02, -F, top + 0.006}, {0.17, -F, top + 0.006}, {0.17, F, top + 0.006}, {0.02, F, top + 0.006}, cWhite);
    for (double y = -F; y + 0.4 <= F + 1e-6; y += 0.4) m.quad({0.22, y, top + 0.008}, {0.62, y, top + 0.008}, {0.62, y + 0.4, top + 0.008}, {0.22, y + 0.4, top + 0.008}, K::kit_uv(cDotsYellow, 0, 1), K::kit_uv(cDotsYellow, 1, 0), K::kit);
    for (const double s : {-1.0, 1.0}) { // down to the ground at both ends
        const double y0 = s * F, y1 = s * L, z = 0.02;
        const P3m a{0, y0, top}, c{w, y0, top}, d{w, y1, z}, e{0, y1, z};
        if (s > 0) m.paint(a, c, d, e, cConcrete);
        else m.paint(e, d, c, a, cConcrete);
        const auto cheek = [&](double x, bool street) {
            const P3m p{x, y0, -0.4}, q{x, y1, -0.4}, r{x, y1, z}, u{x, y0, top};
            if (street == (s > 0)) m.paint(q, p, u, r, cConcrete);
            else m.paint(p, q, r, u, cConcrete);
        };
        cheek(0, true), cheek(w, false);
    }
    // its frames, bent over to the edge; under a roof that lets light in by the back
    const double S = F - 1.6, bays = std::round(2 * S / 4.8), bay = 2 * S / bays, back = w - 0.16, z1 = top + 2.62;
    for (int i = 0; i <= static_cast<int>(bays); ++i) {
        const double y = -S + i * bay;
        m.box({back - 0.09, y - 0.07, top}, {back + 0.09, y + 0.07, z1 - 0.20}, cDark, K::under);
        m.beam({back, y, z1 - 0.26}, {back - 0.30, y, z1 + 0.02}, 0.14, 0.15, cDark), m.beam({back - 0.26, y, z1}, {0.42, y, z1 + 0.16}, 0.12, 0.13, cDark);
    }
    const double x0 = 0.30, zf = z1 + 0.24, zb = z1 + 0.09, mid = x0 + (w - x0) * 0.62; // (the front higher than the back)
    const auto slope = [&](double x) { return zf + (zb - zf) * (x - x0) / (w + 0.1 - x0); };
    const double e = S + 0.35;
    const auto deck = [&](double a, double c, int over_, int under_) {
        m.paint({a, -e, slope(a) + 0.05}, {c, -e, slope(c) + 0.05}, {c, e, slope(c) + 0.05}, {a, e, slope(a) + 0.05}, over_), m.paint({a, e, slope(a)}, {c, e, slope(c)}, {c, -e, slope(c)}, {a, -e, slope(a)}, under_);
    };
    deck(x0, mid, cRoof, cUnder), deck(mid, w + 0.1, cPoly, cPoly);
    for (const double y : {-e, e}) {
        const bool far_ = y > 0;
        const double a = far_ ? w + 0.1 : x0, c = far_ ? x0 : w + 0.1;
        m.paint({a, y, slope(a) - 0.06}, {c, y, slope(c) - 0.06}, {c, y, slope(c) + 0.09}, {a, y, slope(a) + 0.09}, accent);
    }
    m.box({w + 0.10, -e, zb - 0.04}, {w + 0.13, e, zb + 0.08}, cDark);
    // the edge with the stop's name, over the buses' doors
    m.box({x0 - 0.06, -e, zf - 0.22}, {x0, e, zf + 0.12}, accent);
    const Band name = name_band(sheet, f, t, kCoats[accent], 0.28, (std::min)(6.0, 2 * e * 0.4), true, true);
    if (name.face >= 0) {
        const int n = (std::max)(1, static_cast<int>(2 * e / (name.wide + 4.5)));
        for (int i = 0; i < n; ++i) {
            const double y = -e + 2 * e * (i + 0.5) / n, q = name.wide / 2;
            m.face({x0 - 0.065, y + q, zf - 0.19}, {x0 - 0.065, y - q, zf - 0.19}, {x0 - 0.065, y - q, zf + 0.09}, {x0 - 0.065, y + q, zf + 0.09}, name.face);
        }
    }
    // the back: glass, a poster now and then; seats with their backs
    for (int i = 0; i < static_cast<int>(bays); ++i) {
        const double y0 = -S + i * bay + 0.1, y1 = y0 + bay - 0.2, ym = (y0 + y1) / 2;
        const bool ad = i % 3 == 1;
        if (ad) {
            m.box({back - 0.06, ym - 0.98, top + 0.25}, {back + 0.06, ym + 0.98, top + 2.0}, cDark);
            for (int k = 0; k < 2; ++k)
                for (const bool in : {true, false}) {
                    const double p = ym - 0.93 + 0.95 * k, q = p + 0.91, x = in ? back - 0.065 : back + 0.065;
                    const int one = cPoster + static_cast<int>(seed + static_cast<unsigned>(i + k + (in ? 0 : 1))) % 4;
                    m.quad({x, in ? q : p, top + 0.32}, {x, in ? p : q, top + 0.32}, {x, in ? p : q, top + 1.93}, {x, in ? q : p, top + 1.93}, K::kit_uv(one, 0, 1), K::kit_uv(one, 1, 0), K::kit);
                }
        }
        for (const auto& [p, q] : {std::pair<double, double>{y0, ad ? ym - 1.05 : ym - 0.03}, {ad ? ym + 1.05 : ym + 0.03, y1}}) {
            if (q - p < 0.15) continue;
            m.pane({back, q, 0}, {back, p, 0}, top + 0.28, top + 2.05);
            for (const double z : {top + 0.24, top + 2.05}) m.box({back - 0.025, p, z}, {back + 0.025, q, z + 0.04}, cDark);
        }
        if (!ad) m.box({back - 0.025, ym - 0.03, top}, {back + 0.025, ym + 0.03, top + 2.09}, cDark, K::under);
        if (w > 1.4 && !ad) {
            const double x = back - 0.36, a = ym - 1.0, c = ym + 1.0;
            for (int k = 0; k < 4; ++k) { // each its own
                const double p = a + 0.5 * k + 0.02, q = p + 0.46;
                m.box({x - 0.20, p, top + 0.42}, {x + 0.18, q, top + 0.46}, seats);
                m.beam({x + 0.17, (p + q) / 2, top + 0.44}, {x + 0.24, (p + q) / 2, top + 0.84}, q - p, 0.03, seats);
            }
            m.box({x - 0.04, a, top + 0.36}, {x + 0.04, c, top + 0.42}, cDark);
            for (const double y : {a + 0.3, c - 0.3}) m.box({x - 0.03, y - 0.03, top}, {x + 0.03, y + 0.03, top + 0.36}, cDark, K::under | K::top_);
        }
    }
    for (double y = -S + bay / 2; y < S; y += bay) // light under the roof
        m.box({x0 + 0.45, y - 1.1, slope(x0 + 0.5) - 0.06}, {x0 + 0.60, y + 1.1, slope(x0 + 0.5) - 0.02}, cGrey, K::under | K::top_), m.paint({x0 + 0.46, y + 1.08, slope(x0 + 0.5) - 0.062}, {x0 + 0.59, y + 1.08, slope(x0 + 0.5) - 0.062}, {x0 + 0.59, y - 1.08, slope(x0 + 0.5) - 0.062}, {x0 + 0.46, y - 1.08, slope(x0 + 0.5) - 0.062}, cLamp);
    for (const double s : {-1.0, 1.0}) { // the rail on from the glass, down the ramp
        const double y0 = s * (S + 0.07), y1 = s * F, y2 = s * (L - 0.15);
        for (const double z : {0.55, 1.0}) m.beam({back, y0, top + z}, {back, y1, top + z}, 0.045, 0.045, cSteel), m.beam({back, y1, top + z}, {back, y2, 0.05 + z}, 0.045, 0.045, cSteel);
        m.round({back, y1, top}, top + 1.0, 0.028, 0.028, cSteel, 6), m.round({back, y2, 0.0}, 1.05, 0.028, 0.028, cSteel, 6);
    }
    // the lines, hung across: whoever drives up to it reads them, and whoever waits
    if (!t.lines.empty()) {
        const std::size_t n = (std::min)(t.lines.size(), std::size_t{8});
        const double W = (std::min)(w - 0.75, 1.25), H = 0.36;
        if (W > 0.35) {
            const auto all = t.lines;
            const int cols = n > 4 ? 4 : static_cast<int>(n), rows = n > 4 ? 2 : 1;
            const int face = sheet.add(key_of(f, t, "hang") + std::to_string(static_cast<int>(W * 10)), W, H, [=](Brush& q) {
                q.rect(0, 0, W, H, kCoats[cDark]);
                StopForms g = f;
                if (!f.by_line) g.tile = kCoats[cYellow], g.tile_ink = kInk;
                draw_grid(q, g, all, 0.015, 0.02, W - 0.03, cols, rows, (H - 0.04) / rows - 0.014);
            }, true);
            const int rim = sheet.plain(kCoats[cDark]);
            for (const double y : {-S + bay * 0.5, S - bay * 0.5}) {
                const double x = 0.55 + W / 2;
                m.board(x, y, z1 - 0.42, W, H, 0.07, face, face, rim);
                for (const double k : {-0.35, 0.35}) m.box({x + k * W - 0.012, y - 0.012, z1 - 0.08}, {x + k * W + 0.012, y + 0.012, z1 + 0.2}, cDark, K::under | K::top_);
            }
        }
    }
    if (w >= 1.2) { // at its head, a slab with the name and all the lines
        StopLook tot;
        tot.pole = Pole::totem;
        StopForms g = f;
        g.head = kCoats[cDark], g.head_ink = {246, 200, 40}, g.word2.clear();
        StopText full = t;
        StopBody p = stop_post(sheet, g, tot, full, {}, false);
        const double x = w - 0.42, y = F - 0.55;
        const auto from = static_cast<std::uint32_t>(b.m.vertices.size());
        for (auto& v : p.m.vertices) v.position[0] = static_cast<float>((v.position[0] + x)), v.position[1] += static_cast<float>(y), v.position[2] += static_cast<float>(top);
        if (left) { // (it was made for the right: put over without turning its letters)
            StopBody q = stop_post(sheet, g, tot, full, {}, true);
            for (auto& v : q.m.vertices) v.position[0] = static_cast<float>(v.position[0] - x), v.position[1] += static_cast<float>(y), v.position[2] += static_cast<float>(top);
            p = std::move(q);
        }
        for (const auto& v : p.m.vertices) b.m.vertices.push_back(v);
        for (auto tr : p.m.triangles) tr.i0 += from, tr.i1 += from, tr.i2 += from, b.m.triangles.push_back(tr);
        for (const auto& [i, face] : p.on_sheet) b.on_sheet.push_back({i + from, face});
    }
    return b;
}

// ---- the files ----

namespace {
constexpr const char *kKitDay = "f4_paradas.dds", *kKitNight = "f4_paradas_n.dds", *kKitGlass = "f4_paradas_vidrio.tga";
}

bool write_stop_kit(const fs::path& dir) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    if (fs::exists(dir / kKitDay, ec) && fs::exists(dir / kKitNight, ec) && fs::exists(dir / kKitGlass, ec)) return true;
    fs::create_directories(dir, ec);
    Image day, night;
    day.w = day.h = kKit, night.w = night.h = kKit / 2;
    day.bgr.assign(static_cast<std::size_t>(kKit) * kKit * 3, 0), night.bgr.assign(static_cast<std::size_t>(kKit / 2) * (kKit / 2) * 3, 0);
    const auto px = [](Image& im, int x, int y) { return &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3]; };
    constexpr int kIn = kCell - 2 * kEdge;
    for (int c = 0; c < cCells; ++c) {
        const int x0 = (c % 8) * kCell, y0 = (c / 8) * kCell;
        if (c == cPaper || c == cMap) {
            Brush b(day, x0, y0, kCell);
            if (c == cPaper) draw_paper(b, 1, 1, 5, {60, 66, 78});
            else draw_map(b, 1, 1);
            continue;
        }
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kCell; ++x) {
                Rgb s{};
                for (int k = 0; k < 4; ++k) {
                    const double u = (((x - kEdge + kIn) % kIn) + 0.25 + 0.5 * (k & 1)) / kIn, v = (((y - kEdge + kIn) % kIn) + 0.25 + 0.5 * (k >> 1)) / kIn;
                    const Rgb q = cell_ink(c, u, v, (x - kEdge + kIn) % kIn, (y - kEdge + kIn) % kIn);
                    s.r += q.r / 4, s.g += q.g / 4, s.b += q.b / 4;
                }
                auto* p = px(day, x0 + x, y0 + y);
                p[0] = static_cast<std::uint8_t>((std::clamp)(s.b, 0.f, 255.f)), p[1] = static_cast<std::uint8_t>((std::clamp)(s.g, 0.f, 255.f)), p[2] = static_cast<std::uint8_t>((std::clamp)(s.r, 0.f, 255.f));
            }
    }
    for (int i = 0; i < 4; ++i) draw_posters(day, i, i * 256, 640, 256, 384);
    const auto lights = [&](int x0, int y0, int w, int h, double k) {
        for (int y = y0 / 2; y < (y0 + h) / 2; ++y)
            for (int x = x0 / 2; x < (x0 + w) / 2; ++x)
                for (int c = 0; c < 3; ++c) px(night, x, y)[c] = static_cast<std::uint8_t>(px(day, x * 2, y * 2)[c] * k);
    };
    lights((cLamp % 8) * kCell, (cLamp / 8) * kCell, kCell, kCell, 1.0), lights((cMap % 8) * kCell, (cMap / 8) * kCell, kCell, kCell, 0.55), lights((cUnder % 8) * kCell, (cUnder / 8) * kCell, kCell, kCell, 0.35);
    lights(0, 640, 1024, 384, 0.9);
    // the glass: a little green, two rows of dots so that nobody walks into it
    std::vector<std::uint8_t> g;
    constexpr int N = 128; // 1 m wide, 2 m high
    g.reserve(N * N * 4);
    for (int y = N - 1; y >= 0; --y)
        for (int x = 0; x < N; ++x) {
            const double m = (N - 1 - y) * 2.0 / N, d = std::fabs(std::fmod(x * 16.0 / N, 1.0) - 0.5) * (1.0 / 16);
            const bool dot = (std::fabs(m - 1.02) < 0.05 || std::fabs(m - 1.42) < 0.05) && std::hypot(d, std::fmod(m * 24, 1.0) / 24 - 1.0 / 48) < 0.017;
            const double shine = 26 + 16 * (std::max)(0.0, std::sin((x + y * 0.7) * 2 * kPi / N));
            const std::uint8_t q[4] = {static_cast<std::uint8_t>(dot ? 236 : 196), static_cast<std::uint8_t>(dot ? 238 : 208), static_cast<std::uint8_t>(dot ? 238 : 190), static_cast<std::uint8_t>(dot ? 190 : shine)};
            g.insert(g.end(), q, q + 4);
        }
    std::ofstream o(dir / kKitGlass, std::ios::binary | std::ios::trunc);
    std::uint8_t head[18]{};
    head[2] = 2, head[12] = N, head[14] = N, head[16] = 32, head[17] = 8;
    o.write(reinterpret_cast<const char*>(head), 18), o.write(reinterpret_cast<const char*>(g.data()), static_cast<std::streamsize>(g.size()));
    return static_cast<bool>(o) && save_dds(dir / kKitNight, night) && save_dds(dir / kKitDay, day);
}

bool write_stop_sco(const fs::path& dir, const std::string& stem, StopBody&& b, const StopSheet& sheet, const std::string& sheet_file, double metres) {
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    if (b.m.triangles.empty()) return false;
    for (const auto& [i, face] : b.on_sheet) {
        auto& v = b.m.vertices[i];
        sheet.uv(face, v.uv[0], v.uv[1], v.uv);
    }
    // the glass last, over what is behind it; only what it uses
    std::stable_sort(b.m.triangles.begin(), b.m.triangles.end(), [](const auto& x, const auto& y) { return x.material < y.material; });
    const std::string names[3] = {kKitDay, sheet_file, kKitGlass};
    int to[3] = {-1, -1, -1};
    b.m.materials.clear();
    for (auto& t : b.m.triangles) {
        if (to[t.material] < 0) {
            to[t.material] = static_cast<int>(b.m.materials.size());
            o3d::Material mt{};
            for (float& d : mt.fixed.diffuse) d = 1.f;
            mt.fixed.power = t.material == 2 ? 30.f : 5.f, mt.texture = names[t.material];
            b.m.materials.push_back(mt);
        }
        t.material = static_cast<std::uint16_t>(to[t.material]);
    }
    b.m.z_up = true;
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), b.m)) return false;
    double far_ = 0;
    for (const auto& v : b.m.vertices) far_ = (std::max)(far_, std::sqrt(static_cast<double>(v.position[0]) * v.position[0] + static_cast<double>(v.position[1]) * v.position[1] + static_cast<double>(v.position[2]) * v.position[2]));
    // (the last level is always drawn: a speck at the object's place)
    static std::mutex mu;
    {
        std::lock_guard<std::mutex> lk(mu);
        if (!fs::exists(dir / "model" / "parada_nada.o3d", ec)) {
            o3d::WritableMesh none;
            o3d::Material mt{};
            for (float& d : mt.fixed.diffuse) d = 1.f;
            mt.texture = kKitDay;
            none.z_up = true, none.materials = {mt};
            for (int i = 0; i < 3; ++i) {
                o3d::Vertex v{};
                v.position[0] = i == 1 ? 0.005f : 0.f, v.position[1] = i == 2 ? 0.005f : 0.f, v.normal[2] = 1.f;
                none.vertices.push_back(v);
            }
            none.triangles.push_back({0, 1, 2, 0});
            if (!o3d::write_o3d_file(dir / "model" / "parada_nada.o3d", none)) return false;
        }
    }
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * far_ / (metres * 1.047)); // (its size on the screen from there on, of 60 degrees)
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[LOD]\n" << near_ << "\n\n[mesh]\n" << stem << ".o3d\n\n";
    if (to[0] >= 0) s << "[matl]\n" << kKitDay << "\n0\n\n[matl_nightmap]\n" << kKitNight << "\n\n";
    if (to[1] >= 0 && sheet.lit()) s << "[matl]\n" << sheet_file << "\n0\n\n[matl_nightmap]\n" << sheet_file.substr(0, sheet_file.rfind('.')) << "_n.dds\n\n";
    if (to[2] >= 0) s << "[matl]\n" << kKitGlass << "\n0\n\n[matl_alpha]\n2\n\n";
    s << "[LOD]\n0\n\n[mesh]\nparada_nada.o3d\n\n";
    if (!b.solid.empty()) { // what a bus runs into: upright faces alone, as write_house_sco has them
        o3d::WritableMesh w;
        w.z_up = true, w.materials = {b.m.materials.front()};
        for (auto [a, c] : b.solid) {
            if (b.left) { const double x = a.x; a.x = -c.x, c.x = -x; }
            const V2d q[4] = {{a.x, a.y}, {c.x, a.y}, {c.x, c.y}, {a.x, c.y}};
            for (int i = 0; i < 4; ++i) {
                const V2d p = q[i], r = q[(i + 1) % 4];
                const auto at = static_cast<std::uint32_t>(w.vertices.size());
                for (const auto& [e, z] : {std::pair{p, a.z}, std::pair{r, a.z}, std::pair{r, c.z}, std::pair{p, c.z}}) {
                    o3d::Vertex v{};
                    v.position[0] = static_cast<float>(e.x), v.position[1] = static_cast<float>(e.y), v.position[2] = static_cast<float>(z);
                    v.normal[0] = static_cast<float>(i == 1 ? 1 : i == 3 ? -1 : 0), v.normal[1] = static_cast<float>(i == 2 ? 1 : i == 0 ? -1 : 0);
                    w.vertices.push_back(v);
                }
                w.triangles.push_back({at, at + 1, at + 2, 0}), w.triangles.push_back({at, at + 2, at + 3, 0});
            }
        }
        if (o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), w)) s << "[collision_mesh]\n" << stem << "_c.o3d\n\n";
    } else s << "[nocollision]\n\n";
    s << "[fixed]\n\n[absheight]\n\n";
    return static_cast<bool>(s);
}

} // namespace omsi::routegen
