#include "routegen/foot_sheet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <mutex>

namespace omsi::routegen::foot {
namespace fs = std::filesystem;
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int W = 1024, H = 2048;
// the rows of the sheet
constexpr int kFloor = 128, kRubber = 1280, kStep = 1408, kTiles = 1536, kShade = 1664, kIronSheet = 1728, kStripe = 1792, kStripeHigh = 20, kInk = 1856, kFaces = 1920;
constexpr double kPerFloor = 16, kPerRubber = 8, kPerStep = 8, kPerTiles = 8, kPerSheet = 16; // metres of 1024 points

constexpr Rgb kInks[static_cast<int>(Ink::count)] = {{154, 160, 163}, {58, 62, 66},  {232, 232, 228}, {232, 184, 28}, {188, 34, 30}, {48, 92, 66},  {24, 25, 27},   {96, 14, 12},
                                                     {96, 120, 128},  {186, 182, 172}, {150, 150, 146}, {28, 74, 142},  {92, 70, 50},  {66, 98, 44}, {128, 78, 48}, {5, 5, 6}};

// ---- paint ----
std::uint32_t mix(std::uint32_t h) {
    h ^= h >> 16, h *= 0x7feb352du, h ^= h >> 15, h *= 0x846ca68bu;
    return h ^ (h >> 16);
}
float rnd(int x, int y, unsigned s) { return static_cast<float>(mix(static_cast<std::uint32_t>(x) * 73856093u ^ static_cast<std::uint32_t>(y) * 19349663u ^ s * 83492791u) & 0xffff) / 65535.f; }
float soft(float x, float y, int nx, unsigned s) { // lattice noise 0..1 that comes round every nx in x
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    float u = x - static_cast<float>(ix), v = y - static_cast<float>(iy);
    u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
    const auto at = [&](int a, int b) { return rnd(((ix + a) % nx + nx) % nx, iy + b, s); };
    return (at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v;
}
Rgb by(Rgb c, float k) { return {c.r * k, c.g * k, c.b * k}; }
Rgb between(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
void set(Image& im, int x, int y, Rgb c) {
    auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
    const auto q = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 255.f)); };
    p[0] = q(c.b), p[1] = q(c.g), p[2] = q(c.r);
}

// Stones in rows across the way: `wide` along it, `deep` across, the odd rows half a stone on; joint 0..1 where it is one
struct Stone {
    int id = 0;
    float joint = 0, u = 0, v = 0;
};
Stone stone_at(float x, float y, float wide, float deep, bool shifted, float gap) { // (points)
    const int row = static_cast<int>(std::floor(y / deep));
    const float xs = x + (shifted && (row & 1) ? wide * 0.5f : 0.f);
    const int n = static_cast<int>(std::lround(W / wide)), col = static_cast<int>(std::floor(xs / wide)) % n;
    Stone s;
    s.id = row * 4099 + col;
    s.u = xs / wide - std::floor(xs / wide), s.v = y / deep - static_cast<float>(row);
    const float d = (std::min)((std::min)(s.u, 1 - s.u) * wide, (std::min)(s.v, 1 - s.v) * deep);
    s.joint = (std::clamp)((gap - d) / gap + 0.4f, 0.f, 1.f);
    if (d > gap) s.joint = 0;
    return s;
}

Rgb paving(Floor f, int x, int y) { // y 0..127 across a path of some 2.4 m; 64 points a metre along it, 53 across
    const float X = static_cast<float>(x), Y = static_cast<float>(y);
    const float grain = rnd(x, y, 11) - 0.5f, patch = soft(X / 64.f, Y / 64.f, 16, 12) - 0.5f, stain = soft(X / 21.333333f, Y / 18.f, 48, 13) - 0.5f;
    constexpr float kEdge = 10.5f;
    const float off = (std::min)(Y + 0.5f, 127.5f - Y);
    const bool edge = off < kEdge;
    if (edge && f != Floor::boards) { // its border: a kerb of cement laid flush, bricks on edge by a path of clay or gravel
        const bool bricks = f == Floor::clay || f == Floor::gravel;
        const float l = bricks ? 8.f : 64.f;
        const Stone s = stone_at(X, 1.f, l, 1000.f, false, 1.2f);
        const float d = (std::min)(s.u, 1 - s.u) * l;
        Rgb c = bricks ? between({150, 78, 56}, {124, 62, 48}, rnd(s.id, Y < 64 ? 1 : 2, 21)) : Rgb{178, 175, 166};
        c = by(c, 1.f + 0.10f * grain + 0.16f * stain + (bricks ? 0.f : 0.06f * (rnd(s.id, 3, 22) - 0.5f)));
        if (d < 0.9f) c = by(c, 0.62f);
        if (off > kEdge - 1.6f) c = by(c, 0.60f); // (the gap to what it holds)
        if (off < 1.5f) c = by(c, 0.78f);
        return c;
    }
    switch (f) {
    case Floor::tiles: { // the grey ones of 20 cm, some of them renewed
        const Stone s = stone_at(X, Y, 12.8f, 10.7f, false, 0.9f);
        const float t = rnd(s.id, 7, 31);
        Rgb c = by({156, 154, 147}, 0.94f + 0.12f * t + (t > 0.95f ? 0.12f : 0.f));
        return by(c, (1.f + 0.10f * grain + 0.18f * patch + 0.10f * stain) * (1.f - 0.30f * s.joint));
    }
    case Floor::vanilla: { // Buenos Aires': yellowish, three grooves each
        const Stone s = stone_at(X, Y, 12.8f, 10.7f, false, 0.9f);
        const float groove = std::fabs(s.u * 4 - std::floor(s.u * 4) - 0.5f) > 0.36f ? 0.10f : 0.f;
        return by({190, 176, 140}, (0.95f + 0.10f * rnd(s.id, 8, 32) + 0.10f * grain + 0.20f * patch + 0.08f * stain - groove) * (1.f - 0.28f * s.joint));
    }
    case Floor::slabs: {
        const Stone s = stone_at(X, Y, 32.f, 26.7f, true, 1.0f);
        return by({168, 163, 151}, (0.93f + 0.13f * rnd(s.id, 9, 33) + 0.09f * grain + 0.14f * patch + 0.10f * stain) * (1.f - 0.34f * s.joint));
    }
    case Floor::setts: {
        const Stone s = stone_at(X, Y, 8.f, 6.3f, true, 1.2f);
        const float round_ = 1.f - 0.5f * ((s.u - 0.5f) * (s.u - 0.5f) + (s.v - 0.5f) * (s.v - 0.5f));
        const float t = rnd(s.id, 10, 34);
        return by(between({150, 148, 145}, {168, 158, 146}, t), (0.88f + 0.20f * rnd(s.id, 4, 35) + 0.12f * grain + 0.14f * patch) * round_ * (1.f - 0.34f * s.joint));
    }
    case Floor::asphalt: {
        const float chip = rnd(x, y, 41) > 0.93f ? 0.18f : 0.f;
        return by({94, 94, 95}, 1.f + 0.20f * grain + chip + 0.18f * patch + 0.14f * stain);
    }
    case Floor::clay: { // ground brick ("granza", "polvo de ladrillo")
        const float bit = rnd(x, y, 42), pale = bit > 0.94f ? 0.25f : bit < 0.05f ? -0.22f : 0.f;
        return by({158, 104, 80}, 1.f + 0.22f * grain + pale + 0.18f * patch + 0.16f * stain - 0.08f * std::exp(-(off - kEdge) / 7.f));
    }
    case Floor::gravel: {
        const float bit = soft(X / 2.f, Y / 2.f, 512, 43) - 0.5f;
        return by({172, 160, 136}, 1.f + 0.34f * bit + 0.16f * grain + 0.14f * patch + 0.14f * stain);
    }
    case Floor::concrete: { // cast in panels of 2 m
        const float d = std::fabs(std::fmod(X + 64.f, 128.f) - 64.f);
        return by({164, 161, 153}, (1.f + 0.09f * grain + 0.14f * patch + 0.14f * stain) * (d < 1.f ? 0.62f : 1.f) * (0.97f + 0.06f * rnd(x / 128, 5, 44)));
    }
    case Floor::bricks: {
        const Stone s = stone_at(X, Y, 12.8f, 5.35f, true, 0.8f);
        return by(between({150, 92, 72}, {126, 74, 60}, rnd(s.id, 11, 36)), (0.94f + 0.14f * rnd(s.id, 6, 37) + 0.12f * grain + 0.16f * patch) * (1.f - 0.32f * s.joint));
    }
    default: { // planks across it
        const Stone s = stone_at(X, 1.f, 9.4814815f, 1000.f, false, 0.8f);
        const float vein = soft(X / 2.f, Y / 26.f, 512, 45) - 0.5f;
        return by({138, 112, 82}, (0.88f + 0.22f * rnd(s.id, 12, 38) + 0.16f * vein + 0.08f * grain) * ((std::min)(s.u, 1 - s.u) * 9.48f < 0.8f ? 0.42f : 1.f));
    }
    }
}

// ---- the signs, by shapes on a square of 1 x 1, y down ----
using Paint = std::function<Rgb(float, float)>;
float seg(float x, float y, float ax, float ay, float bx, float by_) {
    const float vx = bx - ax, vy = by_ - ay, t = (std::clamp)(((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy + 1e-9f), 0.f, 1.f);
    return std::hypot(x - ax - vx * t, y - ay - vy * t);
}
bool stairs_ink(float x, float y, bool up) { // somebody on a flight of steps
    if (up) x = 1 - x;
    for (int i = 0; i < 4; ++i) { // the steps' line, going down to the right
        const float sx = 0.16f + 0.17f * static_cast<float>(i), sy = 0.46f + 0.11f * static_cast<float>(i);
        if (seg(x, y, sx, sy, sx + 0.17f, sy) < 0.028f || seg(x, y, sx + 0.17f, sy, sx + 0.17f, sy + 0.11f) < 0.028f) return true;
    }
    const float px = 0.45f, py = 0.18f; // the walker: head, trunk, legs, arms
    if (std::hypot(x - px, y - py) < 0.062f) return true;
    return seg(x, y, px, py + 0.12f, px - 0.015f, py + 0.25f) < 0.050f || seg(x, y, px - 0.015f, py + 0.26f, px - 0.10f, py + 0.42f) < 0.028f ||
           seg(x, y, px - 0.015f, py + 0.26f, px + 0.07f, py + 0.36f) < 0.028f || seg(x, y, px + 0.07f, py + 0.36f, px + 0.06f, py + 0.47f) < 0.026f ||
           seg(x, y, px - 0.01f, py + 0.11f, px - 0.12f, py + 0.22f) < 0.020f || seg(x, y, px + 0.01f, py + 0.11f, px + 0.11f, py + 0.20f) < 0.020f;
}
bool gate_ink(float x, float y) { // the gate that stands for a crossing with barriers
    if (y > 0.45f && y < 0.49f && x > 0.28f && x < 0.72f) return true;
    if (y > 0.60f && y < 0.64f && x > 0.28f && x < 0.72f) return true;
    for (int i = 0; i < 5; ++i)
        if (std::fabs(x - (0.31f + 0.095f * static_cast<float>(i))) < 0.017f && y > 0.40f && y < 0.70f) return true;
    return false;
}
void draw_faces(Image& im, const SheetLook& l) {
    const Rgb white{236, 236, 232}, black{20, 20, 22}, red{190, 28, 26}, blue{24, 72, 150}, yellow{240, 192, 24};
    const auto cell = [&](Face f, const Paint& of) {
        constexpr int N = 128, S = 4;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                Rgb s;
                for (int j = 0; j < S; ++j)
                    for (int i = 0; i < S; ++i) {
                        const Rgb c = of((static_cast<float>(x) + (static_cast<float>(i) + 0.5f) / S) / N, (static_cast<float>(y) + (static_cast<float>(j) + 0.5f) / S) / N);
                        s.r += c.r, s.g += c.g, s.b += c.b;
                    }
                set(im, static_cast<int>(f) * N + x, kFaces + y, by(s, 1.f / (S * S)));
            }
    };
    const auto framed = [&](float x, float y, Rgb rim, Rgb in) {
        const float d = (std::min)((std::min)(x, 1 - x), (std::min)(y, 1 - y));
        return d > 0.025f && d < 0.055f ? rim : in;
    };
    cell(Face::down, [&](float x, float y) { return stairs_ink(x, y, false) ? white : framed(x, y, white, blue); });
    cell(Face::up, [&](float x, float y) { return stairs_ink(x, y, true) ? white : framed(x, y, white, blue); });
    cell(Face::ahead, [&](float x, float y) {
        if (l.ahead == 'r') { // round, yellow, a black cross and R R
            const float r = std::hypot(x - 0.5f, y - 0.5f);
            if (r > 0.44f && r < 0.47f) return black;
            if ((std::min)(seg(x, y, 0.18f, 0.18f, 0.82f, 0.82f), seg(x, y, 0.18f, 0.82f, 0.82f, 0.18f)) < 0.045f) return black;
            for (const float cx : {0.24f, 0.70f}) { // the letters
                const float u = x - cx, v = y - 0.42f;
                if (u > -0.03f && u < 0.09f && v > -0.01f && v < 0.17f)
                    if (u < 0.0f || (std::hypot(u - 0.03f, v - 0.04f) < 0.055f && std::hypot(u - 0.03f, v - 0.04f) > 0.025f && u > 0) || seg(u, v, 0.02f, 0.09f, 0.07f, 0.17f) < 0.015f) return black;
            }
            return yellow;
        }
        if (l.ahead == 'd') { // on its point: |x| + |y| < 0.5
            const float d = 0.5f - (std::fabs(x - 0.5f) + std::fabs(y - 0.5f));
            if (d > 0.025f && d < 0.06f) return black;
            return gate_ink(x, y - 0.05f + 0.10f) ? black : yellow;
        }
        // point up: from (0.5, 0) to (0, 1), (1, 1)
        const float d = (std::min)(1 - y, (y - 2 * std::fabs(x - 0.5f)) * 0.4472f);
        if (d < 0.11f) return d < 0.012f ? white : red;
        return gate_ink(0.5f + (x - 0.5f) * 1.35f, 0.55f + (y - 0.70f) * 1.25f) ? black : l.yellow ? yellow : white;
    });
    cell(Face::plate, [&](float x, float y) { return framed(x, y, black, white); });
    if (!l.tracks.empty()) {
        const int x0 = static_cast<int>(Face::plate) * 128;
        const auto line = [&](const std::string& s, int y, int px) {
            const int w = draw_text(im, s, x0, y, x0 + 126, px, true, nullptr);
            (void)draw_text(im, s, x0 + (128 - (std::min)(w, 126)) / 2, y, x0 + 126, px, true, &black);
        };
        line(std::to_string((std::clamp)(l.many, 1, 9)), kFaces + 42, 74);
        line(l.tracks, kFaces + 96, l.tracks.size() > 5 ? 30 : 38);
    }
    cell(Face::lamps, [&](float x, float y) { // two red lamps side by side, out, each under its hood
        for (const float cx : {0.27f, 0.73f}) {
            const float r = std::hypot(x - cx, (y - 0.5f));
            if (r < 0.150f) {
                const float shine = std::hypot(x - cx + 0.05f, y - 0.44f) < 0.035f ? 1.9f : 1.f;
                return by({112, 20, 18}, shine * (0.75f + 1.6f * r));
            }
            if (r < 0.185f) return Rgb{46, 47, 50};
        }
        return Rgb{18, 18, 20};
    });
    cell(Face::volts, [&](float x, float y) { // the wire below is live
        const float d = (std::min)(1 - y, (y - 2 * std::fabs(x - 0.5f)) * 0.4472f);
        if (d > 0.02f && d < 0.07f) return black;
        const bool bolt = seg(x, y, 0.56f, 0.34f, 0.44f, 0.62f) < 0.032f || seg(x, y, 0.44f, 0.62f, 0.57f, 0.60f) < 0.030f || seg(x, y, 0.57f, 0.60f, 0.47f, 0.86f) < 0.026f;
        return bolt ? black : yellow;
    });
    cell(Face::none, [&](float, float) { return Rgb{150, 152, 154}; });
    cell(Face::night, [&](float, float) { return Rgb{4, 4, 5}; });
}

Uv ink_uv(Ink i, double a = 0.5, double b = 0.5) { return {(static_cast<double>(i) * 64 + 8 + 48 * a) / W, (kInk + 8 + 48 * b) / H}; }

// ---- the railings: 512 x 256, its upper half bars, its lower one netting; 2 m and 1.1 m of them ----
bool save_iron(const fs::path& p) {
    int w = 512, h = 256;
    std::vector<float> a(static_cast<std::size_t>(w * h), 0.f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = y % 128;
            const auto in = [](float d, float half) { return (std::clamp)(half - d + 0.5f, 0.f, 1.f); };
            const float fx = static_cast<float>(x) + 0.5f, fv = static_cast<float>(v) + 0.5f;
            float q = (std::max)(in(std::fabs(fv - 5.f), 4.5f), in(std::fabs(fv - 116.f), 2.6f)); // the hand rail, the lower one
            if (y < 128) q = (std::max)(q, v < 117 ? in(std::fabs(std::fmod(fx, 32.f) - 16.f), 2.4f) : 0.f);
            else if (v < 117) {
                const auto wire = [&](float t) { return in(std::fabs(std::fmod(t, 16.f) - 8.f), 1.15f); };
                q = (std::max)({q, wire(fx + fv + 512.f), wire(fx - fv + 512.f)});
            }
            if (std::fabs(std::fmod(fx + 4.f, 512.f) - 4.f) < 4.f) q = 1.f; // (a post every 2 m)
            a[static_cast<std::size_t>(y * w + x)] = q;
        }
    std::uint32_t hd[32]{};
    int levels = 1;
    while ((w | h) >> levels) ++levels;
    hd[0] = 0x20534444, hd[1] = 124, hd[2] = 0xA1007, hd[3] = static_cast<std::uint32_t>(h), hd[4] = static_cast<std::uint32_t>(w);
    hd[5] = static_cast<std::uint32_t>(w * h), hd[7] = static_cast<std::uint32_t>(levels), hd[19] = 32, hd[20] = 4, hd[21] = 0x35545844, hd[27] = 0x401008; // "DXT5"
    std::vector<std::uint8_t> out;
    for (int level = 0;; ++level) {
        // (thin parts grow lighter in each smaller picture: brought back over the half that is still drawn)
        const float more = 1.f + 0.42f * static_cast<float>(level);
        for (int by_ = 0; by_ < (std::max)(1, h / 4); ++by_)
            for (int bx = 0; bx < (std::max)(1, w / 4); ++bx) {
                std::uint64_t bits = 0;
                for (int i = 0; i < 16; ++i) {
                    const int x = (std::min)(bx * 4 + i % 4, w - 1), y = (std::min)(by_ * 4 + i / 4, h - 1);
                    const int s = static_cast<int>((1 - (std::clamp)(a[static_cast<std::size_t>(y * w + x)] * more, 0.f, 1.f)) * 7 + 0.5f);
                    bits |= static_cast<std::uint64_t>(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
                }
                out.push_back(255), out.push_back(0);
                for (int i = 0; i < 6; ++i) out.push_back(static_cast<std::uint8_t>(bits >> (8 * i) & 255));
                constexpr std::uint16_t c = ((142 >> 3) << 11) | ((148 >> 2) << 5) | (150 >> 3);
                for (const std::uint16_t v : {c, c}) out.push_back(static_cast<std::uint8_t>(v & 255)), out.push_back(static_cast<std::uint8_t>(v >> 8));
                for (int i = 0; i < 4; ++i) out.push_back(0);
            }
        if (w == 1 && h == 1) break;
        const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2);
        std::vector<float> b(static_cast<std::size_t>(nw * nh));
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                const auto at = [&](int X, int Y) { return a[static_cast<std::size_t>((std::min)(Y, h - 1) * w + (std::min)(X, w - 1))]; };
                b[static_cast<std::size_t>(y * nw + x)] = (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1)) * 0.25f;
            }
        a.swap(b), w = nw, h = nh;
    }
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(hd), sizeof(hd));
    o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(o);
}

bool pictures(const fs::path& dir, const SheetLook& l) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    if (fs::exists(dir / kSheet, ec) && fs::exists(dir / kIron, ec)) return true;
    fs::create_directories(dir, ec);
    const auto kept = [&](const char* name, auto&& save) { // (whole or not at all: another thread, the editor may look)
        const fs::path part = dir / (std::string(name) + ".part");
        if (!save(part)) return false;
        std::error_code e;
        fs::rename(part, dir / name, e);
        return !e;
    };
    return kept(kIron, save_iron) && kept(kSheet, [&](const fs::path& p) { return save_dds(p, draw_sheet(l)); });
}

P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
P3 crossed(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double long_of(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

} // namespace

Uv on_floor(Floor f, double along, double across) { return {along / kPerFloor, (static_cast<double>(f) * kFloor + 1.5 + 125 * across) / H}; }
double floor_long() { return kPerFloor; }
Uv on_rubber(double along, double across) { return {along / kPerRubber, (kRubber + 1.5 + 125 * across) / H}; }
Uv on_step(StepPart p, double along, double up) { return {along / kPerStep, (kStep + (p == StepPart::riser ? 46 - 44 * up : 50 + 75 * up)) / H}; }
Uv on_tiles(double along, double up) { return {along / kPerTiles, (kTiles + 1.5 + 125 * up) / H}; }
Uv on_shade(double along, double deep) { return {along / kPerTiles, (kShade + 1.5 + 61 * deep) / H}; }
Uv on_sheet(double along, double across) { return {along / kPerSheet, (kIronSheet + 1.5 + 61 * across) / H}; }

Image draw_sheet(const SheetLook& l) {
    Image im;
    im.w = W, im.h = H;
    im.bgr.resize(static_cast<std::size_t>(W) * H * 3);
    for (int y = 0; y < kFloor * static_cast<int>(Floor::count); ++y)
        for (int x = 0; x < W; ++x) set(im, x, y, paving(static_cast<Floor>(y / kFloor), x, y % kFloor));
    for (int y = 0; y < 128; ++y) // rubber panels, 0.6 m each, with their studs and a bolt at both ends
        for (int x = 0; x < W; ++x) {
            const float u = std::fmod(static_cast<float>(x), 78.76923f), X = static_cast<float>(x);
            const float grain = rnd(x, y, 51) - 0.5f, patch = soft(X / 85.33333f, static_cast<float>(y) / 60.f, 12, 52) - 0.5f;
            float k = 1.f + 0.18f * grain + 0.34f * patch;
            const float su = std::fmod(X, 8.f) - 4.f, sv = std::fmod(static_cast<float>(y) + 4.f, 8.f) - 4.f;
            k += std::fabs(su) + std::fabs(sv) < 3.f ? 0.16f : -0.04f;
            if (u < 1.8f) k *= 0.42f;
            for (const float bv : {14.f, 113.f})
                if (std::hypot(u - 39.f, static_cast<float>(y) - bv) < 3.4f) k = 0.55f;
            set(im, x, kRubber + y, by({74, 73, 72}, k));
        }
    for (int y = 0; y < 128; ++y) // a step: its riser (from the top of the row down), then its tread from the nosing back
        for (int x = 0; x < W; ++x) {
            const float X = static_cast<float>(x), grain = rnd(x, y, 61) - 0.5f, patch = soft(X / 64.f, static_cast<float>(y) / 30.f, 16, 62) - 0.5f, stain = soft(X / 16.f, static_cast<float>(y) / 14.f, 64, 63) - 0.5f;
            float k = 1.f + 0.10f * grain + 0.14f * patch + 0.12f * stain;
            Rgb c{172, 168, 158};
            if (y < 48) k *= 0.74f - 0.20f * (std::max)(0.f, static_cast<float>(y - 30)) / 18.f;
            else if (y < 60) c = {198, 194, 182}, k *= 0.98f + 0.10f * stain;
            else k *= 0.98f - 0.22f * (std::max)(0.f, static_cast<float>(y - 104)) / 24.f;
            set(im, x, kStep + y, by(c, k));
        }
    for (int y = 0; y < 128 + 64; ++y) // the walls of a way under ground: 2.6 m, a band of colour at the shoulder; the same going dark
        for (int x = 0; x < W; ++x) {
            const bool shade = y >= 128;
            const float Y = shade ? static_cast<float>((y - 128) * 2) : static_cast<float>(y), X = static_cast<float>(x);
            const Stone s = stone_at(X, Y, 21.333333f, 8.f, true, 0.8f);
            const bool band = !shade && Y > 40.f && Y < 56.f;
            Rgb c = band ? Rgb{52, 96, 112} : Rgb{198, 194, 180};
            float k = (0.95f + 0.09f * rnd(s.id, 14, 71)) * (1.f - (shade ? 0.07f : 0.24f) * s.joint) + 0.05f * (rnd(x, y, 72) - 0.5f);
            k -= 0.24f * soft(X / 42.666667f, Y / 90.f, 24, 73) * (Y / 128.f); // (dirt runs down)
            if (!shade && Y < 6.f) c = {172, 168, 158}, k = 0.92f;
            if (shade) {
                const float t = static_cast<float>(y - 128) / 63.f;
                k *= (1 - t) * (1 - t) * 0.72f, c = between(c, {60, 62, 66}, t);
                k += 0.015f;
            }
            set(im, x, kTiles + y, by(c, k));
        }
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < W; ++x) {
            const float X = static_cast<float>(x), rib = 0.5f + 0.5f * std::sin(X * 2.f * static_cast<float>(kPi) / 8.f);
            const float k = 0.74f + 0.30f * rib + 0.06f * (rnd(x, y, 81) - 0.5f) + 0.20f * (soft(X / 42.666667f, static_cast<float>(y) / 24.f, 24, 82) - 0.5f);
            set(im, x, kIronSheet + y, by({150, 158, 152}, k));
        }
    for (int y = 0; y < 64; ++y) // the booms' stripes, half a metre of each: 128 points
        for (int x = 0; x < W; ++x) {
            const int s = (std::min)(2, y / kStripeHigh);
            const bool odd = (x / 64) & 1;
            const Rgb red{192, 34, 28}, white{234, 234, 228}, yellow{238, 188, 24}, black{26, 26, 28};
            const Rgb c = s == 0 ? (odd ? white : red) : s == 1 ? (odd ? black : yellow) : odd ? yellow : red;
            set(im, x, kStripe + y, by(c, 1.f + 0.07f * (rnd(x, y, 91) - 0.5f)));
        }
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < W; ++x) {
            const float k = 1.f + 0.07f * (rnd(x, y, 92) - 0.5f) + 0.10f * (soft(static_cast<float>(x) / 16.f, static_cast<float>(y) / 16.f, 64, 93) - 0.5f);
            set(im, x, kInk + y, by(kInks[x / 64], k));
        }
    draw_faces(im, l);
    return im;
}

// ---- the pen ----
void Pen::face(P3 a, P3 b, P3 q, P3 d, Uv ta, Uv tb, Uv tq, Uv td, bool cut) {
    if (m.materials.empty()) {
        for (const char* t : {kSheet, kIron}) {
            o3d::Material mt{};
            for (float& v : mt.fixed.diffuse) v = 1.f;
            mt.fixed.power = 5.f, mt.texture = t;
            m.materials.push_back(mt);
        }
        m.z_up = true;
    }
    const P3 p[4] = {a, b, q, d};
    const Uv t[4] = {ta, tb, tq, td};
    P3 n = crossed(q - a, d - b);
    const double l = long_of(n);
    if (l < 1e-9) return;
    n = n * (1 / l);
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (int i = 0; i < 4; ++i) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>((p[i].x - c.x) * k), v.position[1] = static_cast<float>((p[i].y - c.y) * k), v.position[2] = static_cast<float>(p[i].z - z0);
        v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
        v.uv[0] = static_cast<float>(t[i].u), v.uv[1] = static_cast<float>(t[i].v);
        m.vertices.push_back(v);
    }
    const std::uint16_t mt = cut ? 1 : 0;
    if (long_of(p[1] - p[0]) > 1e-6 && long_of(p[2] - p[1]) > 1e-6) m.triangles.push_back({at, at + 1, at + 2, mt});
    if (long_of(p[3] - p[2]) > 1e-6 && long_of(p[0] - p[3]) > 1e-6) m.triangles.push_back({at, at + 2, at + 3, mt});
}
void Pen::plain(P3 a, P3 b, P3 q, P3 d, Ink i) { face(a, b, q, d, ink_uv(i, 0, 1), ink_uv(i, 1, 1), ink_uv(i, 1, 0), ink_uv(i, 0, 0)); }

namespace {
void sides_of(P3 a, P3 b, double half, P3 (&r)[4], P3 (&s)[4]) { // the corners of a rod's ends
    P3 d = b - a;
    d = d * (1 / (std::max)(1e-9, long_of(d)));
    P3 u = crossed(d, std::fabs(d.z) > 0.9 ? P3{1, 0, 0} : P3{0, 0, 1});
    u = u * (1 / (std::max)(1e-9, long_of(u)));
    const P3 v = crossed(u, d);
    const P3 o[4] = {u * half + v * half, u * -half + v * half, u * -half + v * -half, u * half + v * -half};
    for (int i = 0; i < 4; ++i) r[i] = a + o[i], s[i] = b + o[i];
}
} // namespace

void Pen::bar(P3 a, P3 b, double wide, Ink ink) {
    P3 r[4], s[4];
    sides_of(a, b, wide * 0.5, r, s);
    for (int i = 0; i < 4; ++i) plain(r[(i + 1) % 4], r[i], s[i], s[(i + 1) % 4], ink);
    if (wide > 0.05) plain(r[0], r[1], r[2], r[3], ink), plain(s[3], s[2], s[1], s[0], ink);
}
void Pen::striped(P3 a, P3 b, double wide, double deep, Stripe st, double every) {
    const P3 d = b - a;
    const double l = long_of(d);
    if (l < 1e-6) return;
    const P3 e = d * (1 / l);
    P3 side = crossed(e, std::fabs(e.z) > 0.97 ? P3{1, 0, 0} : P3{0, 0, 1}); // level, across the boom
    side = side * (1 / (std::max)(1e-9, long_of(side)));
    const P3 up = crossed(side, e);
    const double v0 = (kStripe + static_cast<int>(st) * kStripeHigh + 4.0) / H, v1 = v0 + 11.0 / H, u1 = l / every * 64 / W;
    const P3 o[4] = {side * (deep / 2) + up * (wide / 2), side * (-deep / 2) + up * (wide / 2), side * (-deep / 2) + up * (-wide / 2), side * (deep / 2) + up * (-wide / 2)};
    for (int i = 0; i < 4; ++i) {
        const P3 p = o[i], q = o[(i + 1) % 4];
        face(a + q, a + p, b + p, b + q, {0, v1}, {0, v0}, {u1, v0}, {u1, v1});
    }
    const Ink end = st == Stripe::yellow_black ? Ink::yellow : Ink::red;
    plain(a + o[0], a + o[1], a + o[2], a + o[3], end), plain(b + o[3], b + o[2], b + o[1], b + o[0], end);
}
void Pen::block(V2d at, V2d d, double hl, double hw, double za, double zb, Ink side, Ink top) {
    const V2d r = right_of(d);
    const auto p = [&](double l, double w, double z) { const V2d q = at + d * l + r * w; return P3{q.x, q.y, z}; };
    const P3 b[4] = {p(-hl, hw, za), p(hl, hw, za), p(hl, -hw, za), p(-hl, -hw, za)}, t[4] = {p(-hl, hw, zb), p(hl, hw, zb), p(hl, -hw, zb), p(-hl, -hw, zb)};
    for (int i = 0; i < 4; ++i) plain(b[i], b[(i + 1) % 4], t[(i + 1) % 4], t[i], side);
    plain(t[0], t[1], t[2], t[3], top);
}
void Pen::pipe(V2d at, double r0, double r1, double za, double zb, int sides, Ink ink, bool lid) {
    const auto p = [&](int i, double r, double z) {
        const double a = 2 * kPi * i / sides;
        return P3{at.x + std::cos(a) * r, at.y + std::sin(a) * r, z};
    };
    for (int i = 0; i < sides; ++i) {
        plain(p(i, r0, za), p(i + 1, r0, za), p(i + 1, r1, zb), p(i, r1, zb), ink);
        if (lid && r1 > 0.01) plain(p(i, r1, zb), p(i + 1, r1, zb), {at.x, at.y, zb}, {at.x, at.y, zb}, ink);
    }
}
void Pen::sign(P3 p, V2d out, double wide, double tall, Face f, int corners) {
    const V2d r = right_of(out * -1.0); // to the right of who looks at it
    std::vector<Uv> c; // its corners on the picture, against the clock as it is seen
    if (corners == 3) c = {{0, 1}, {1, 1}, {0.5, 0}};
    else if (corners == 5) c = {{0.5, 1}, {1, 0.5}, {0.5, 0}, {0, 0.5}};
    else if (corners <= 4) c = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    else
        for (int i = 0; i < corners; ++i) c.push_back({0.5 + 0.5 * std::cos(2 * kPi * (i + 0.5) / corners), 0.5 - 0.5 * std::sin(2 * kPi * (i + 0.5) / corners)});
    const auto at = [&](Uv q, double fwd) { const V2d w = r * ((q.u - 0.5) * wide) + out * fwd; return P3{p.x + w.x, p.y + w.y, p.z + (0.5 - q.v) * tall}; };
    const auto on = [&](Uv q, Face g) { return Uv{(static_cast<double>(g) * 128 + 2 + 124 * q.u) / W, (kFaces + 2 + 124 * q.v) / H}; };
    for (std::size_t i = 1; i + 1 < c.size(); i += 2) { // (two triangles at a time; the last alone where they are odd)
        const Uv a = c[0], b = c[i], q = c[i + 1], d = c[(std::min)(i + 2, c.size() - 1)];
        face(at(a, 0.012), at(b, 0.012), at(q, 0.012), at(d, 0.012), on(a, f), on(b, f), on(q, f), on(d, f));
        face(at(d, -0.012), at(q, -0.012), at(b, -0.012), at(a, -0.012), on(d, Face::none), on(q, Face::none), on(b, Face::none), on(a, Face::none));
    }
}
void Pen::rail(P3 a, P3 b, double high, bool mesh, double from) {
    const double l = std::hypot(b.x - a.x, b.y - a.y), u0 = from / 2, u1 = (from + l) / 2, v0 = (mesh ? 128.5 : 0.5) / 256, v1 = (mesh ? 255.0 : 127.0) / 256;
    const P3 h{0, 0, high};
    face(a, b, b + h, a + h, {u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}, true);
    face(b, a, a + h, b + h, {u1, v1}, {u0, v1}, {u0, v0}, {u1, v0}, true);
}

bool write(const fs::path& dir, const std::string& stem, const o3d::WritableMesh& mesh, double metres, const SheetLook& l, const std::vector<P3>* hole) {
    if (mesh.triangles.empty() || !pictures(dir / "texture", l)) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    o3d::WritableMesh m = mesh;
    std::vector<int> to(m.materials.size(), -1);
    std::vector<o3d::Material> used;
    for (auto& t : m.triangles) {
        int& k = to[t.material];
        if (k < 0) k = static_cast<int>(used.size()), used.push_back(m.materials[t.material]);
        t.material = static_cast<std::uint16_t>(k);
    }
    m.materials = std::move(used);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    static std::mutex mu;
    {
        std::lock_guard<std::mutex> lk(mu); // (the last level is always drawn: a speck at the object's place)
        if (!fs::exists(dir / "model" / "pasos_nada.o3d", ec)) {
            o3d::WritableMesh none;
            none.z_up = true, none.materials = {m.materials.front()};
            for (int i = 0; i < 3; ++i) {
                o3d::Vertex v{};
                v.position[0] = i == 1 ? 0.005f : 0.f, v.position[1] = i == 2 ? 0.005f : 0.f, v.normal[2] = 1.f;
                none.vertices.push_back(v);
            }
            none.triangles.push_back({0, 1, 2, 0});
            if (!o3d::write_o3d_file(dir / "model" / "pasos_nada.o3d", none)) return false;
        }
    }
    if (hole && hole->size() >= 3) { // the plate that cuts the terrain, and its outline as OMSI's own editor keeps it beside it
        o3d::WritableMesh q;
        q.z_up = true, q.materials = {m.materials.front()};
        for (const P3& p : *hole) {
            o3d::Vertex v{};
            v.position[0] = static_cast<float>(p.x), v.position[1] = static_cast<float>(p.y), v.position[2] = static_cast<float>(p.z), v.normal[2] = 1.f;
            q.vertices.push_back(v);
        }
        for (std::uint32_t i = 1; i + 1 < q.vertices.size(); ++i) q.triangles.push_back({0, i, i + 1, 0});
        if (!o3d::write_o3d_file(dir / "model" / (stem + "_hueco.o3d"), q)) return false;
        std::ofstream o(dir / "model" / (stem + "_hueco.o3d.hole"), std::ios::trunc);
        o << "[date]\n0\n\n[hole]\n" << hole->size() << "\n";
        char b[96];
        for (const P3& p : *hole) std::snprintf(b, sizeof(b), "%.5f\n%.5f\n%.5f\n", p.x, p.z, p.y), o << b; // (x, up, forward)
        if (!o) return false;
    }
    double far_ = 1;
    for (const auto& v : m.vertices) far_ = (std::max)(far_, std::sqrt(static_cast<double>(v.position[0]) * v.position[0] + static_cast<double>(v.position[1]) * v.position[1] + static_cast<double>(v.position[2]) * v.position[2]));
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * far_ / (metres * 1.047)); // (its size on the screen from there on, of 60 degrees)
    const bool cuts = hole && hole->size() >= 3; // (those few are drawn from afar too: levels and a cutter in one file nobody has tried)
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
    if (!cuts) s << "[LOD]\n" << near_ << "\n\n";
    s << "[mesh]\n" << stem << ".o3d\n\n";
    for (const auto& t : m.materials)
        if (t.texture == kIron) s << "[matl]\n" << t.texture << "\n0\n\n[matl_alpha]\n1\n\n";
    if (cuts) s << "[terrainhole]\n" << stem << "_hueco.o3d\n\n";
    else s << "[LOD]\n0\n\n[mesh]\npasos_nada.o3d\n\n";
    s << "[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    return static_cast<bool>(s);
}

} // namespace omsi::routegen::foot
