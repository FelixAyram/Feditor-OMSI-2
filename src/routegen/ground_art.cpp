#include "routegen/ground_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

namespace omsi::routegen {

namespace {

constexpr int N = 512;
constexpr float kTurn = 6.2831853f;

float dice(std::int64_t a, std::int64_t b) { // 0..1
    std::uint64_t x = static_cast<std::uint64_t>(a) * 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(b) + 0x7F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31;
    x *= 0x94D049BB133111EBull;
    return static_cast<float>((x ^ (x >> 29)) & 0xFFFFFFu) / 16777216.f;
}
int round_(int v) { return ((v % N) + N) % N; }
// -0.5..0.5, n waves a side
float soft(float x, float y, int n, int seed) {
    const float fx = x * static_cast<float>(n) / N, fy = y * static_cast<float>(n) / N;
    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
    const auto at = [&](int a, int b) { return dice(static_cast<std::int64_t>(((a % n) + n) % n) * 4099 + ((b % n) + n) % n, seed); };
    float u = fx - static_cast<float>(ix), v = fy - static_cast<float>(iy);
    u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
    return (at(ix, iy) * (1 - u) + at(ix + 1, iy) * u) * (1 - v) + (at(ix, iy + 1) * (1 - u) + at(ix + 1, iy + 1) * u) * v - 0.5f;
}

struct Sheet {
    std::vector<Rgb> p = std::vector<Rgb>(static_cast<std::size_t>(N) * N);
    Rgb& at(int x, int y) { return p[static_cast<std::size_t>(round_(y)) * N + static_cast<std::size_t>(round_(x))]; }
    void lay(int x, int y, Rgb c, float k) {
        Rgb& q = at(x, y);
        q.r += (c.r - q.r) * k, q.g += (c.g - q.g) * k, q.b += (c.b - q.b) * k;
    }
    void base(Rgb c, int coarse, int fine, float a, float b, int seed) {
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const float q = 1 + soft(static_cast<float>(x), static_cast<float>(y), coarse, seed + 1) * a + soft(static_cast<float>(x), static_cast<float>(y), fine, seed + 2) * b;
                at(x, y) = {c.r * q, c.g * q, c.b * q};
            }
    }
    // a blade, a leaf: from x, y on in the direction a, `length` long, bending; from one colour at its foot to another
    void blade(float x, float y, float a, float length, float wide, float bend, Rgb from, Rgb to, float cover) {
        const int n = static_cast<int>(length * 1.6f) + 1;
        const float step = length / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(n), way = a + bend * t, k = (std::min)(1.f, wide * (1 - 0.75f * t)) * cover;
            x += std::cos(way) * step, y += std::sin(way) * step;
            const float fx = std::floor(x - 0.5f), fy = std::floor(y - 0.5f), u = x - 0.5f - fx, v = y - 0.5f - fy;
            const Rgb c{from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t, from.b + (to.b - from.b) * t};
            for (int q = 0; q < 2; ++q)
                for (int p2 = 0; p2 < 2; ++p2) lay(static_cast<int>(fx) + p2, static_cast<int>(fy) + q, c, (p2 ? u : 1 - u) * (q ? v : 1 - v) * k);
        }
    }
};
Rgb times(Rgb c, float r, float g, float b) { return {c.r * r, c.g * g, c.b * b}; }
Rgb times(Rgb c, float k) { return times(c, k, k, k); }

void lawn(Sheet& s) {
    constexpr int seed = 11, kBlades = 30000;
    s.base({62, 70, 34}, 40, 128, 0.5f, 0.5f, seed);
    for (int i = 0; i < kBlades; ++i) {
        const float x = dice(i, seed + 3) * N, y = dice(i, seed + 4) * N, z = static_cast<float>(i) / kBlades;
        // (the wind and the mower lean them the same way for half a metre)
        const float a = soft(x, y, 7, seed + 5) * 7 + soft(x, y, 23, seed + 6) * 4 + (dice(i, seed + 7) - 0.5f) * 2.6f;
        const float q = (0.62f + 0.50f * z) * (1 + (dice(i, seed + 10) - 0.5f) * 0.42f + soft(x, y, 17, seed + 9) * 0.34f), k = dice(i, seed + 11);
        const Rgb c = k > 0.93f ? Rgb{150, 142, 84} : k > 0.45f ? Rgb{118, 146, 58} : Rgb{92, 132, 54};
        s.blade(x, y, a, 8 + dice(i, seed + 8) * 20, 0.9f + dice(i, seed + 12) * 0.5f, (dice(i, seed + 13) - 0.5f) * 1.6f, times(c, q * 0.55f, q * 0.60f, q * 0.55f), times(c, q * 1.12f, q * 1.08f, q), 0.85f);
    }
}

// Bushes to the knee and grass as high between them.
void brush(Sheet& s) {
    constexpr int seed = 31, kTufts = 230;
    s.base({34, 42, 22}, 24, 96, 0.6f, 0.6f, seed);
    const auto high_grass = [&](std::int64_t i, int salt, float length) {
        const float x = dice(i, salt) * N, y = dice(i, salt + 1) * N, q = 0.72f + 0.48f * dice(i, salt + 2);
        const Rgb c = times(dice(i, salt + 3) > 0.84f ? Rgb{130, 124, 68} : Rgb{78, 101, 44}, q);
        s.blade(x, y, soft(x, y, 6, seed + 5) * 8 + (dice(i, salt + 4) - 0.5f) * 2.2f, length * (0.45f + dice(i, salt + 5)), 1.1f, (dice(i, salt + 6) - 0.5f) * 1.2f, times(c, 0.45f), times(c, 1.1f, 1.07f, 1.f), 0.8f);
    };
    for (int i = 0; i < 9000; ++i) high_grass(i, seed + 60, 32);
    for (int j = 0; j < kTufts; ++j) {
        const float z = static_cast<float>(j) / kTufts, X = dice(j, seed + 20) * N, Y = dice(j, seed + 21) * N, R = 13 + std::pow(dice(j, seed + 22), 1.8f) * 34;
        const float tone = 0.70f + 0.30f * z + (dice(j, seed + 23) - 0.5f) * 0.30f, warm = (dice(j, seed + 24) - 0.4f) * 0.8f;
        const int w = static_cast<int>(R * 1.25f);
        for (int y = -w; y <= w; ++y) // its shade
            for (int x = -w; x <= w; ++x)
                if (const float d = std::sqrt(static_cast<float>(x * x + y * y)) / (R * 1.25f); d < 1) {
                    Rgb& q = s.at(static_cast<int>(X) + x + 3, static_cast<int>(Y) + y + 4);
                    q = times(q, 1 - 0.50f * (1 - d * d));
                }
        const int leaves = static_cast<int>(330 * R * R / 900);
        for (int i = 0; i < leaves; ++i) { // from its rim to its middle: that lies on top, in the light
            const std::int64_t u = static_cast<std::int64_t>(i) * 977 + j;
            const float t = 1 - static_cast<float>(i) / static_cast<float>(leaves), a = dice(u, seed + 30) * kTurn;
            const float lobe = 1 + 0.22f * std::sin(a * 3 + static_cast<float>(j)) + 0.16f * std::sin(a * 5 + static_cast<float>(j) * 2.3f);
            const float d = R * lobe * std::sqrt(dice(u, seed + 31)) * (0.45f + 0.55f * t), dx = std::cos(a) * d, dy = std::sin(a) * d;
            const float q = tone * (0.62f + 0.30f * (1 - t) - 0.30f * (dx * 0.6f + dy * 0.8f) / R) * (0.66f + 0.68f * dice(u, seed + 32));
            const Rgb c{(78 + 20 * warm) * q, (100 + 4 * warm) * q, (44 - 9 * warm) * q};
            s.blade(X + dx, Y + dy, dice(u, seed + 33) * kTurn, 3.5f + dice(u, seed + 34) * 5, 2.6f, (dice(u, seed + 35) - 0.5f) * 0.9f, times(c, 0.8f), times(c, 1.12f, 1.12f, 1.05f), 0.92f);
        }
        if (j % 3 == 0)
            for (int i = 0; i < 26; ++i) high_grass(j * 131 + i, seed + 40, 30);
    }
}

// What a river leaves behind, or a slope sheds: stones from a fist's size down to gravel, each with its light and its shade.
void stones(Sheet& s) {
    constexpr int seed = 51, kStones = 5200;
    s.base({104, 96, 82}, 32, 128, 0.35f, 0.4f, seed);
    for (int j = 0; j < kStones; ++j) {
        const float z = static_cast<float>(j) / kStones, R = 2.2f + 22 * std::pow(1 - z, 5.f) + 2.5f * dice(j, seed + 22), flat = 0.62f + 0.34f * dice(j, seed + 23);
        const float X = dice(j, seed + 20) * N, Y = dice(j, seed + 21) * N, an = dice(j, seed + 24) * kTurn * 0.5f, ca = std::cos(an), sa = std::sin(an), k = dice(j, seed + 26);
        const Rgb c = times(k < 0.6f ? Rgb{132, 128, 120} : k < 0.85f ? Rgb{146, 132, 112} : Rgb{112, 112, 112}, 0.80f + 0.42f * dice(j, seed + 25));
        const auto off = [&](float x, float y) { return Rgb{(x * ca + y * sa) / R, (-x * sa + y * ca) / (R * flat), 0}; };
        const int w = static_cast<int>(R * 1.5f) + 2;
        for (int y = -w; y <= w; ++y)
            for (int x = -w; x <= w; ++x) {
                const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                const Rgb o = off(fx, fy), t = off(fx - R * 0.22f, fy - R * 0.28f);
                const float turn = std::atan2(o.g, o.r), rim = 1 + 0.10f * std::sin(turn * 3 + static_cast<float>(j)) + 0.07f * std::sin(turn * 5 + static_cast<float>(j) * 1.7f);
                const float d = std::sqrt(o.r * o.r + o.g * o.g) / rim, shade = std::sqrt(t.r * t.r + t.g * t.g);
                const int px = static_cast<int>(X) + x, py = static_cast<int>(Y) + y;
                if (d >= 1) {
                    if (shade < 1.12f) s.at(px, py) = times(s.at(px, py), 1 - 0.42f * (std::min)(1.f, (1.12f - shade) * 4));
                    continue;
                }
                const float up = std::sqrt((std::max)(0.f, 1 - d * d * 0.85f)), lit = 0.62f + 0.42f * up - 0.24f * (fx + 1.2f * fy) / (R * 1.6f) * (0.4f + 0.6f * d);
                const float q = lit * (1 + soft(static_cast<float>(round_(px)), static_cast<float>(round_(py)), 96, seed + 7) * 0.35f + (dice(static_cast<std::int64_t>(round_(py)) * N + round_(px), seed + 8) - 0.5f) * 0.16f);
                s.lay(px, py, times(c, q), (std::min)(1.f, (1 - d) * R * 0.9f));
            }
    }
}

// The wide patches taken out: the mean over some 1.2 m, three passes of a box each way, is made the same everywhere.
void even_out(Sheet& s) {
    constexpr int kR = 24;
    std::vector<float> a(s.p.size()), b(s.p.size());
    double whole = 0;
    for (std::size_t i = 0; i < a.size(); ++i) a[i] = (s.p[i].r + s.p[i].g + s.p[i].b) / 3.f, whole += a[i];
    whole /= static_cast<double>(a.size());
    for (int pass = 0; pass < 6; ++pass) {
        const bool rows = pass % 2 == 0;
        for (int l = 0; l < N; ++l) {
            const auto id = [&](int k) { return rows ? static_cast<std::size_t>(l) * N + static_cast<std::size_t>(round_(k)) : static_cast<std::size_t>(round_(k)) * N + static_cast<std::size_t>(l); };
            double sum = 0;
            for (int k = -kR; k <= kR; ++k) sum += a[id(k)];
            for (int k = 0; k < N; ++k) {
                b[id(k)] = static_cast<float>(sum / (2 * kR + 1));
                sum += a[id(k + kR + 1)] - a[id(k - kR)];
            }
        }
        a.swap(b);
    }
    for (std::size_t i = 0; i < a.size(); ++i) s.p[i] = times(s.p[i], 1 - 0.85f * (1 - static_cast<float>(whole) / (std::max)(a[i], 1.f)));
}

} // namespace

Image ground_picture(Cover what, Rgb mean) {
    Sheet s;
    what == Cover::lawn ? lawn(s) : what == Cover::brush ? brush(s) : stones(s);
    even_out(s);
    double sum[3] = {};
    for (const auto& c : s.p) sum[0] += c.r, sum[1] += c.g, sum[2] += c.b;
    const auto k = [&](int i, float to) { return static_cast<float>(to * static_cast<double>(s.p.size()) / (std::max)(sum[i], 1.0)); };
    const float r = k(0, mean.r), g = k(1, mean.g), b = k(2, mean.b);
    Image im;
    im.w = im.h = N;
    im.bgr.resize(s.p.size() * 3);
    const auto byte = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v + 0.5f, 0.f, 255.f)); };
    for (std::size_t i = 0; i < s.p.size(); ++i) im.bgr[i * 3] = byte(s.p[i].b * b), im.bgr[i * 3 + 1] = byte(s.p[i].g * g), im.bgr[i * 3 + 2] = byte(s.p[i].r * r);
    return im;
}

bool save_ground_picture(const std::filesystem::path& bmp, Cover what, Rgb mean) {
    const Image im = ground_picture(what, mean);
    constexpr std::uint32_t kLine = N * 3, kSize = kLine * N;
    std::uint8_t h[54] = {'B', 'M'};
    const auto put32 = [&](int at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) h[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    put32(2, 54 + kSize), put32(10, 54), put32(14, 40), put32(18, N), put32(22, N), put32(34, kSize);
    h[26] = 1, h[28] = 24;
    std::error_code ec;
    std::filesystem::create_directories(bmp.parent_path(), ec);
    std::ofstream out(bmp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(h), sizeof(h));
    for (int y = N - 1; y >= 0; --y) out.write(reinterpret_cast<const char*>(&im.bgr[static_cast<std::size_t>(y) * kLine]), kLine); // (its last row first)
    return static_cast<bool>(out);
}

} // namespace omsi::routegen
