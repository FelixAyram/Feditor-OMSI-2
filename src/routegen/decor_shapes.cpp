#include "routegen/decor_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <tuple>

namespace omsi::routegen::decor {
namespace fs = std::filesystem;
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr const char* kFiles[kPictures] = {"f4_deco.bmp", "f4_lejos.bmp", "f4_copa.bmp", "f4_pasto.bmp", "f4_campo.bmp", "f4_barrio.bmp", "f4_arena.bmp", "f4_mar.bmp", "f4_tejas.bmp"};
constexpr const char* kNight = "f4_lejos_n.bmp";

V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
V3 crossed(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double long_of(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
V3 up(V3 p, double z) { return {p.x, p.y, p.z + z}; }
V3 aside(V3 p, V2d d, double k) { return {p.x + d.x * k, p.y + d.y * k, p.z}; }

struct Uv {
    double u, v;
};
void face(o3d::WritableMesh& m, const V3 (&p)[4], const Uv (&t)[4], int material) {
    V3 n = crossed(p[2] - p[0], p[3] - p[1]);
    const double l = long_of(n);
    if (l < 1e-9) return;
    n = n * (1 / l);
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (int i = 0; i < 4; ++i) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(p[i].x), v.position[1] = static_cast<float>(p[i].y), v.position[2] = static_cast<float>(p[i].z);
        v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
        v.uv[0] = static_cast<float>(t[i].u), v.uv[1] = static_cast<float>(t[i].v);
        m.vertices.push_back(v);
    }
    const auto mt = static_cast<std::uint16_t>(material);
    if (long_of(p[1] - p[0]) > 1e-6 && long_of(p[2] - p[1]) > 1e-6) m.triangles.push_back({at, at + 1, at + 2, mt});
    if (long_of(p[3] - p[2]) > 1e-6 && long_of(p[0] - p[3]) > 1e-6) m.triangles.push_back({at, at + 2, at + 3, mt});
}

struct Picture8 {
    int w, h;
    std::vector<std::uint8_t> px; // bgr, from the top
    Picture8(int W, int H) : w(W), h(H), px(static_cast<std::size_t>(W * H * 3)) {}
    void set(int x, int y, double r, double g, double b) {
        auto* p = &px[static_cast<std::size_t>((y * w + x) * 3)];
        const auto c = [](double v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.0, 255.0)); };
        p[0] = c(b), p[1] = c(g), p[2] = c(r);
    }
    bool save(const fs::path& f) const {
        std::ofstream o(f, std::ios::binary | std::ios::trunc);
        const int row = (w * 3 + 3) & ~3;
        std::uint8_t hd[54] = {'B', 'M'};
        const auto put = [&](int at, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) hd[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
        };
        put(2, static_cast<std::uint32_t>(54 + row * h)), put(10, 54), put(14, 40), put(18, static_cast<std::uint32_t>(w)), put(22, static_cast<std::uint32_t>(h));
        hd[26] = 1, hd[28] = 24;
        put(34, static_cast<std::uint32_t>(row * h));
        o.write(reinterpret_cast<const char*>(hd), 54);
        std::vector<char> line(static_cast<std::size_t>(row), 0);
        for (int y = h - 1; y >= 0; --y) {
            std::copy_n(&px[static_cast<std::size_t>(y * w * 3)], w * 3, line.begin());
            o.write(line.data(), row);
        }
        return static_cast<bool>(o);
    }
};
double noise(int x, int y, int seed) { // -1..1
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + static_cast<std::uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xffff) / 32767.5 - 1.0;
}
double soft(int x, int y, int step, int size, int seed) { // noise that repeats every `size`
    const int n = size / step, x0 = x / step, y0 = y / step;
    const double fx = static_cast<double>(x % step) / step, fy = static_cast<double>(y % step) / step;
    const auto q = [&](int a, int b) { return noise((x0 + a) % n, (y0 + b) % n, seed); };
    return (q(0, 0) * (1 - fx) + q(1, 0) * fx) * (1 - fy) + (q(0, 1) * (1 - fx) + q(1, 1) * fx) * fy;
}

constexpr double kColour[kPaints][3] = {{142, 148, 152}, {70, 76, 80}, {232, 232, 226}, {186, 40, 34}, {192, 74, 46}, {88, 116, 96}, {176, 173, 165}, {196, 184, 160},
                                        {142, 78, 60},   {104, 150, 132}, {226, 178, 40}, {104, 134, 152}, {122, 92, 64}, {52, 88, 140}, {206, 188, 148}, {34, 36, 38}};

bool pictures(const fs::path& dir) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    if (fs::exists(dir / kFiles[kTiles], ec) && fs::exists(dir / kNight, ec)) return true;
    fs::create_directories(dir, ec);
    Picture8 plain(32, 16 * kPaints);
    for (int y = 0; y < plain.h; ++y)
        for (int x = 0; x < plain.w; ++x) {
            const double* c = kColour[y / 16];
            const double n = noise(x, y, 1) * 5;
            plain.set(x, y, c[0] + n, c[1] + n, c[2] + n);
        }
    // windows: four kinds of wall side by side in rows of 64, each 8 windows by 4 storeys
    Picture8 day(256, 256), night(256, 256);
    constexpr double wall[4][3] = {{188, 176, 156}, {150, 92, 74}, {204, 204, 200}, {112, 128, 142}};
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            const int k = y / 64, wx = x % 32, wy = y % 16, cx = x / 32, cy = y / 16;
            const bool in = k == 3 ? wx > 1 && wy > 2 : wx > 9 && wx < 23 && wy > 3 && wy < 13;
            const double n = noise(x, y, 2) * 5, g = noise(cx, cy, 3) * 16, s = 0.5 + 0.5 * noise(cx, cy, 4);
            if (in) day.set(x, y, 62 + g, 74 + g, 86 + g);
            else day.set(x, y, wall[k][0] + n, wall[k][1] + n, wall[k][2] + n);
            if (in && s > 0.55) night.set(x, y, 250 * s, 206 * s, 130 * s);
            else night.set(x, y, 0, 0, 0);
        }
    const auto spread = [&](const char* name, int size, const double (&c)[3], double fine, double broad, int seed) {
        Picture8 p(size, size);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                const double n = noise(x, y, seed) * fine + (soft(x, y, 32, size, seed + 1) + 0.6 * soft(x, y, 16, size, seed + 2)) * broad;
                p.set(x, y, c[0] + n, c[1] + n, c[2] + n * 0.7);
            }
        return p.save(dir / name);
    };
    Picture8 crown(128, 128), tiles(64, 64), town(128, 128);
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x) {
            // tufts of leaves, light on top and dark between: 8 x 8 of them, each somewhere in its square; it repeats
            double least = 1e9, tuft = 0;
            for (int j = y / 16 - 1; j <= y / 16 + 1; ++j)
                for (int i = x / 16 - 1; i <= x / 16 + 1; ++i) {
                    const int a = (i + 8) % 8, b = (j + 8) % 8;
                    const double dx = i * 16 + 8 + noise(a, b, 16) * 7 - x, dy = j * 16 + 8 + noise(a, b, 17) * 7 - y, d = dx * dx + dy * dy;
                    if (d < least) least = d, tuft = noise(a, b, 18);
                }
            const double n = 21 - (std::min)(least, 120.0) * 0.42 + tuft * 8 + noise(x / 2, y / 2, 11) * 15 + soft(x, y, 8, 128, 12) * 14;
            crown.set(x, y, 63 + n * 0.95, 87 + n, 43 + n * 0.62);
            const double t = noise(x, y, 14) * 7 + soft(x, y, 32, 128, 15) * 20;
            town.set(x, y, 124 + t, 130 + t, 104 + t);
        }
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const double n = noise(x / 4, y / 8, 21) * 12 - (y % 8 == 0 ? 26 : 0);
            if (x < 32) tiles.set(x, y, 150 + n, 82 + n, 62 + n);
            else tiles.set(x, y, 98 + n, 98 + n, 102 + n);
        }
    return plain.save(dir / kFiles[kPlain]) && day.save(dir / kFiles[kWindows]) && night.save(dir / kNight) && crown.save(dir / kFiles[kCrown]) && spread(kFiles[kGrass], 128, {104, 120, 70}, 7, 14, 5) &&
           spread(kFiles[kField], 128, {158, 148, 96}, 6, 16, 6) && town.save(dir / kFiles[kTown]) && spread(kFiles[kBeach], 64, {212, 194, 154}, 6, 8, 7) &&
           spread(kFiles[kSea], 128, {44, 72, 88}, 3, 8, 8) && tiles.save(dir / kFiles[kTiles]);
}

double v_of(Paint p) { return (p + 0.5) / kPaints; }
unsigned mixed(unsigned s) {
    s = (s ^ (s >> 15)) * 2246822519u;
    s = (s ^ (s >> 13)) * 3266489917u;
    return s ^ (s >> 16);
}
double part_of(unsigned s, int i) { return static_cast<double>(mixed(s + static_cast<unsigned>(i) * 7919u) % 1000u) / 1000.0; }

} // namespace

void begin(o3d::WritableMesh& m) {
    if (!m.materials.empty()) return;
    for (const char* f : kFiles) {
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = f;
        m.materials.push_back(mt);
    }
}

void quad(o3d::WritableMesh& m, V3 a, V3 b, V3 c, V3 d, Paint paint) {
    const double v = v_of(paint), w = 0.3 / kPaints, l = long_of(b - a) * 0.2;
    face(m, {a, b, c, d}, {{0, v + w}, {l, v + w}, {l, v - w}, {0, v - w}}, kPlain);
}

void bar(o3d::WritableMesh& m, V3 a, V3 b, double wide, Paint paint) {
    const V3 d = b - a;
    const double l = long_of(d);
    if (l < 1e-6) return;
    const double flat = std::sqrt(d.x * d.x + d.y * d.y);
    const V3 u = flat > 1e-3 * l ? V3{-d.y / flat, d.x / flat, 0} : V3{0, 1, 0};
    const V3 w = crossed(d * (1 / l), u);
    const double r = wide * 0.5;
    const V3 c[4] = {(u + w) * -r, (u - w) * r, (u + w) * r, (u - w) * -r};
    for (int i = 0; i < 4; ++i) {
        const V3 p = c[i], q = c[(i + 1) % 4];
        quad(m, a + p, a + q, b + q, b + p, paint);
    }
}

void block(o3d::WritableMesh& m, V3 c, V2d d, double hl, double hw, double z1, Paint paint) {
    const V2d n{-d.y, d.x};
    const auto at = [&](int a, int b, double z) { return V3{c.x + d.x * hl * a + n.x * hw * b, c.y + d.y * hl * a + n.y * hw * b, z}; };
    constexpr int k[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; ++i) {
        const int *p = k[i], *q = k[(i + 1) % 4];
        quad(m, at(p[0], p[1], c.z), at(q[0], q[1], c.z), at(q[0], q[1], z1), at(p[0], p[1], z1), paint);
    }
    quad(m, at(-1, -1, z1), at(1, -1, z1), at(1, 1, z1), at(-1, 1, z1), paint);
    if (c.z > 0.5 || z1 < c.z + 3) quad(m, at(-1, 1, c.z), at(1, 1, c.z), at(1, -1, c.z), at(-1, -1, c.z), paint);
}

void round(o3d::WritableMesh& m, V3 c, double r0, double r1, double z1, int sides, Paint paint, bool lid) {
    const auto at = [&](int i, double r, double z) {
        const double a = 2 * kPi * i / sides;
        return V3{c.x + std::cos(a) * r, c.y + std::sin(a) * r, z};
    };
    for (int i = 0; i < sides; ++i) {
        quad(m, at(i, r0, c.z), at(i + 1, r0, c.z), at(i + 1, r1, z1), at(i, r1, z1), paint);
        if (lid && r1 > 0.05) quad(m, {c.x, c.y, z1}, at(i, r1, z1), at(i + 1, r1, z1), {c.x, c.y, z1}, paint);
    }
}

void ground(o3d::WritableMesh& m, V3 a, V3 b, V3 c, V3 d, Picture what) {
    const auto t = [](V3 p) { return Uv{p.x / 40, p.y / 40}; };
    face(m, {a, b, c, d}, {t(a), t(b), t(c), t(d)}, what);
}

void house(o3d::WritableMesh& m, V3 c, V2d d, double hl, double hw, double high, bool pitched, unsigned seed) {
    const V2d n{-d.y, d.x};
    const auto at = [&](double a, double b, double z) { return V3{c.x + d.x * hl * a + n.x * hw * b, c.y + d.y * hl * a + n.y * hw * b, c.z + z}; };
    const int kind = high > 24 ? static_cast<int>(mixed(seed) % 4) : static_cast<int>(mixed(seed) % 3);
    const double u0 = (mixed(seed + 5) % 8) / 8.0, storeys = (std::max)(1.0, std::round(high / 3.1));
    constexpr double k[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; ++i) {
        const double *p = k[i], *q = k[(i + 1) % 4], l = (i % 2 ? hw : hl) * 2, u1 = u0 + (std::max)(1.0, std::round(l / 4.0)) / 8;
        for (double s = 0; s < storeys; s += 4) { // (its kind of wall is four storeys of the picture)
            const double e = (std::min)(storeys, s + 4), v1 = (kind + 1) * 0.25, v0 = v1 - (e - s) / 16;
            const double z0 = s == 0 ? -3 : high * s / storeys, z1 = high * e / storeys;
            face(m, {at(p[0], p[1], z0), at(q[0], q[1], z0), at(q[0], q[1], z1), at(p[0], p[1], z1)}, {{u0, v1 - 0.002}, {u1, v1 - 0.002}, {u1, v0}, {u0, v0}}, kWindows);
        }
    }
    const double su = mixed(seed + 9) % 3 ? 0.02 : 0.52;
    const auto roof = [&](V3 a, V3 b, V3 e, V3 f) { face(m, {a, b, e, f}, {{su, 1}, {su + 0.46, 1}, {su + 0.46, 0}, {su, 0}}, kTiles); };
    if (!pitched) {
        quad(m, at(-1, -1, high), at(1, -1, high), at(1, 1, high), at(-1, 1, high), kConcrete);
        return;
    }
    const double z = high + (std::min)(hw * 0.8, 6.0), in = (std::max)(0.0, 1 - hw / hl * 0.8);
    roof(at(-1.03, -1.06, high), at(1.03, -1.06, high), at(in, 0, z), at(-in, 0, z));
    roof(at(1.03, 1.06, high), at(-1.03, 1.06, high), at(-in, 0, z), at(in, 0, z));
    roof(at(1.03, -1.06, high), at(1.03, 1.06, high), at(in, 0, z), at(in, 0, z));
    roof(at(-1.03, 1.06, high), at(-1.03, -1.06, high), at(-in, 0, z), at(-in, 0, z));
}

void wood(o3d::WritableMesh& m, V3 c, double r, double high, unsigned seed) {
    constexpr int n = 6;
    const double turn = part_of(seed, 0) * kPi, u = part_of(seed, 1);
    const double rr[4] = {r * 0.55, r, r * 0.72, r * 0.12}, zz[4] = {-1, high * 0.38, high * 0.78, high};
    const auto at = [&](int i, int k) {
        const double a = turn + 2 * kPi * (i % n) / n, q = rr[k] * (0.8 + 0.4 * part_of(seed, i % n + k * 7));
        return V3{c.x + std::cos(a) * q, c.y + std::sin(a) * q, c.z + zz[k] * (k == 0 ? 1 : 0.9 + 0.2 * part_of(seed, i % n + k * 13))};
    };
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < n; ++i) {
            const double a = u + i * 0.33, b = a + 0.33, v0 = 1 - k * 0.33, v1 = v0 - 0.33;
            face(m, {at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1)}, {{a, v0}, {b, v0}, {b, v1}, {a, v1}}, kCrown);
            for (std::size_t j = m.vertices.size() >= 4 ? m.vertices.size() - 4 : 0; j < m.vertices.size(); ++j) { // (lit as something round)
                auto& v = m.vertices[j];
                const V3 o{v.position[0] - c.x, v.position[1] - c.y, (v.position[2] - c.z - high * 0.4) * (r / (high * 0.5))};
                const double l = (std::max)(1e-6, long_of(o));
                v.normal[0] = static_cast<float>(o.x / l), v.normal[1] = static_cast<float>(o.y / l), v.normal[2] = static_cast<float>(o.z / l);
            }
        }
}

// ---- landmarks ----

bool Mark::operator<(const Mark& o) const { return std::tie(kind, high, size, size2, paint) < std::tie(o.kind, o.high, o.size, o.size2, o.paint); }
std::string Mark::stem() const {
    const auto n = [](double v) { return std::to_string(static_cast<int>(std::lround(v * 2))); };
    return "deco_" + kind + "_" + n(high) + "_" + n(size) + "_" + n(size2) + (paint >= 0 ? "_" + std::to_string(paint) : std::string());
}

namespace {
void lattice(o3d::WritableMesh& m, V3 c, double r0, double r1, double z1, double leg, Paint paint, double field) {
    constexpr int k[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    const auto at = [&](int i, double z) {
        const double r = r0 + (r1 - r0) * (z - c.z) / (z1 - c.z);
        return V3{c.x + k[i % 4][0] * r, c.y + k[i % 4][1] * r, z};
    };
    for (int i = 0; i < 4; ++i) bar(m, at(i, c.z), at(i, z1), leg, paint);
    int side = 0;
    for (double z = c.z; z < z1 - 0.5; ++side) {
        const double e = (std::min)(z1, z + (std::max)(field, (r0 + (r1 - r0) * (z - c.z) / (z1 - c.z)) * 2.2));
        for (int i = 0; i < 4; ++i) bar(m, at(i + side % 2, z), at(i + 1 - side % 2, e), leg * 0.55, paint);
        z = e;
    }
}
} // namespace

void draw(o3d::WritableMesh& m, const Mark& k, V3 at, V2d d) {
    begin(m);
    const V2d r{d.y, -d.x};
    const auto P = [&](double x, double y, double z) { return V3{at.x + r.x * x + d.x * y, at.y + r.y * x + d.y * y, at.z + z}; };
    const double h = k.high;
    const auto col = [&](Paint p) { return k.paint >= 0 ? static_cast<Paint>(k.paint) : p; };
    if (k.kind == "turbine") {
        round(m, P(0, 0, -1), h * 0.026, h * 0.014, at.z + h, 10, kWhite);
        block(m, P(0, -h * 0.02, h - h * 0.012), d, h * 0.05, h * 0.018, at.z + h + h * 0.024, kWhite);
        const V3 hub = P(0, h * 0.04, h + h * 0.006);
        for (int i = 0; i < 3; ++i) {
            const double a = 0.35 + 2 * kPi * i / 3, l = h * 0.6;
            const V3 e = hub + V3{r.x * std::cos(a), r.y * std::cos(a), std::sin(a)} * l;
            bar(m, hub, hub + (e - hub) * 0.45, h * 0.022, kWhite), bar(m, hub + (e - hub) * 0.45, e, h * 0.011, kWhite);
        }
    } else if (k.kind == "lighthouse") {
        const double w = (std::max)(1.6, h * 0.11);
        for (int i = 0; i < 4; ++i)
            round(m, P(0, 0, i ? h * 0.82 * i / 4 : -2), w * (1 - 0.1 * i), w * (0.9 - 0.1 * i), at.z + h * 0.82 * (i + 1) / 4, 12, i % 2 && k.paint != kWhite ? kRed : kWhite, i == 3);
        round(m, P(0, 0, h * 0.82), w * 0.85, w * 0.85, at.z + h * 0.84, 12, kDark);
        round(m, P(0, 0, h * 0.84), w * 0.45, w * 0.45, at.z + h * 0.93, 8, kGlass);
        round(m, P(0, 0, h * 0.93), w * 0.55, 0.05, at.z + h, 8, kRed);
    } else if (k.kind == "chimney") {
        const double w = k.size > 0 ? k.size / 2 : (std::max)(0.8, h * 0.04);
        const Paint p = col(h > 70 ? kConcrete : kBrick);
        round(m, P(0, 0, -2), w * 1.25, w * 0.85, at.z + h * 0.86, 12, p, false);
        round(m, P(0, 0, h * 0.86), w * 0.85, w * 0.8, at.z + h, 12, h > 70 ? kRed : p);
    } else if (k.kind == "watertower") {
        const double w = (std::max)(3.0, h * 0.2);
        round(m, P(0, 0, -2), w * 0.42, w * 0.32, at.z + h * 0.62, 12, col(kConcrete), false);
        round(m, P(0, 0, h * 0.62), w * 0.32, w, at.z + h * 0.76, 12, col(kConcrete), false);
        round(m, P(0, 0, h * 0.76), w, w, at.z + h * 0.94, 12, col(kConcrete), false);
        round(m, P(0, 0, h * 0.94), w, 0.3, at.z + h, 12, kSteel);
    } else if (k.kind == "silo" || k.kind == "tank") {
        const double w = k.size > 0 ? k.size / 2 : h * 0.22;
        round(m, P(0, 0, -1), w, w, at.z + h * 0.92, 16, col(k.kind == "tank" ? kWhite : kConcrete), false);
        round(m, P(0, 0, h * 0.92), w, 0.2, at.z + h, 16, kSteel);
    } else if (k.kind == "cooling") { // the waist of a hyperboloid: on slanting legs, the air comes in between them
        const double w = k.size > 0 ? k.size / 2 : h * 0.4, top = w * (k.size2 > 0 ? (std::clamp)(k.size2 / 100, 0.4, 1.0) : 0.64), waist = (std::min)(top * 0.95, w * 0.6);
        const double legs = h * 0.06, zw = h * 0.76, bend = (zw - legs) / std::sqrt(w * w / (waist * waist) - 1);
        const double lift = (std::max)(1.0, std::sqrt(top * top / (waist * waist) - 1) * bend / (h - zw)); // (the mouth as wide as it is said)
        const auto at_ = [&](double z) { const double q = (z - zw) * (z > zw ? lift : 1.0) / bend; return waist * std::sqrt(1 + q * q); };
        constexpr int kRings = 12, kLegs = 24;
        const Paint p = col(kConcrete);
        for (int i = 0; i < kRings; ++i) {
            const double a = legs + (h - legs) * i / kRings, b = legs + (h - legs) * (i + 1) / kRings;
            round(m, P(0, 0, a), at_(a), at_(b), at.z + b, 24, p, false);
        }
        round(m, P(0, 0, h * 0.97), at_(h * 0.97) - 0.3, at_(h * 0.97) - 0.3, at.z + h * 0.98, 24, kDark); // (looked into from above)
        round(m, P(0, 0, -1), w * 0.9, w * 0.9, at.z + legs, 24, kDark, false);
        for (int i = 0; i < kLegs; ++i) {
            const double a = 2 * kPi * i / kLegs, b = a + (i % 2 ? -1 : 1) * 2 * kPi / kLegs;
            bar(m, P(w * 1.03 * std::cos(a), w * 1.03 * std::sin(a), -1), P(w * std::cos(b), w * std::sin(b), legs + 0.2), 0.7, p);
        }
    } else if (k.kind == "crane") { // a building site's
        lattice(m, P(0, 0, 0), 0.9, 0.9, at.z + h, 0.22, kYellow, 3);
        bar(m, P(0, 0, h), P(0, 0, h + 6), 0.5, kYellow);
        for (const double y : {-0.6, 0.6}) bar(m, P(y, -14, h + 0.5), P(y, h * 0.9, h + 0.5), 0.25, kYellow);
        for (double y = -12; y < h * 0.9; y += 3) bar(m, P(-0.6, y, h + 0.5), P(0.6, y + 1.5, h + 0.5), 0.12, kYellow);
        bar(m, P(0, 0, h + 6), P(0, h * 0.62, h + 0.6), 0.1, kDark), bar(m, P(0, 0, h + 6), P(0, -13, h + 0.6), 0.1, kDark);
        block(m, P(0, -12.5, h - 2.4), d, 1.6, 0.9, at.z + h + 0.4, kConcrete);
        block(m, P(1.3, 1, h - 1.8), d, 0.9, 0.7, at.z + h + 0.3, kWhite);
    } else if (k.kind == "portcrane") {
        const Paint p = col(kBlue);
        for (const int x : {-1, 1})
            for (const int y : {-1, 1}) block(m, P(x * 9, y * 13, -1), d, 0.7, 0.7, at.z + h * 0.6, p);
        for (const int x : {-1, 1}) bar(m, P(x * 9, -13, h * 0.6), P(x * 9, 13, h * 0.6), 1.4, p), bar(m, P(x * 9, -13, h * 0.3), P(x * 9, 13, h * 0.3), 0.8, p);
        for (const int y : {-1, 1}) bar(m, P(-9, y * 13, h * 0.6), P(9, y * 13, h * 0.6), 1.4, p);
        for (const int x : {-1, 1}) bar(m, P(x * 3, -28, h * 0.63), P(x * 3, h * 1.0, h * 0.63), 1.2, p), bar(m, P(x * 9, 13, h * 0.6), P(0, 10, h), 0.8, p), bar(m, P(x * 9, -13, h * 0.6), P(0, 10, h), 0.6, p);
        bar(m, P(0, 10, h), P(0, h * 0.95, h * 0.64), 0.3, p), bar(m, P(0, 10, h), P(0, -27, h * 0.64), 0.3, p);
        block(m, P(0, -10, h * 0.64), d, 5, 3, at.z + h * 0.74, kWhite);
    } else if (k.kind == "pylon") {
        const double w = h * 0.09;
        lattice(m, P(0, 0, -0.5), w, 0.5, at.z + h, 0.22, kSteel, 4);
        for (int i = 0; i < 3; ++i) {
            const double z = h * (0.68 + i * 0.12), l = h * (i == 1 ? 0.2 : 0.15);
            for (const int s : {-1, 1}) bar(m, P(0, 0, z + 0.9), P(s * l, 0, z), 0.18, kSteel), bar(m, P(0, 0, z - 0.3), P(s * l, 0, z), 0.18, kSteel);
        }
    } else if (k.kind == "wheel") {
        const double R = h * 0.46, z = h - R;
        for (const int s : {-1, 1}) {
            for (const int e : {-1, 1}) bar(m, P(e * R * 0.5, s * R * 0.16, -1), P(0, s * 1.6, z), (std::max)(0.4, h * 0.012), kWhite);
            for (int i = 0; i < 24; ++i) {
                const double a = 2 * kPi * i / 24, b = 2 * kPi * (i + 1) / 24;
                bar(m, P(std::cos(a) * R, s * 1.0, z + std::sin(a) * R), P(std::cos(b) * R, s * 1.0, z + std::sin(b) * R), 0.22, kWhite);
                if (i % 2 == 0) bar(m, P(0, s * 1.3, z), P(std::cos(a) * R, s * 1.0, z + std::sin(a) * R), 0.09, kSteel);
            }
        }
        bar(m, P(0, -2, z), P(0, 2, z), 1.2, kDark);
        for (int i = 0; i < 24; ++i) {
            const double a = 2 * kPi * i / 24;
            constexpr Paint kCab[4] = {kRed, kYellow, kBlue, kGreen};
            block(m, P(std::cos(a) * R, 0, z + std::sin(a) * R - 2.2), d, 0.85, 0.85, at.z + z + std::sin(a) * R - 0.2, kCab[i % 4]);
        }
    } else if (k.kind == "obelisk") {
        const double w = (std::max)(0.5, h * 0.05);
        block(m, P(0, 0, -1), d, w * 1.2, w * 1.2, at.z + h * 0.03, kStone), block(m, P(0, 0, h * 0.03), d, w * 1.1, w * 1.1, at.z + h * 0.08, kStone);
        const auto ring = [&](double a, double z0, double b, double z1) {
            constexpr int q[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
            for (int i = 0; i < 4; ++i) {
                const int *s = q[i], *t = q[(i + 1) % 4];
                quad(m, P(s[0] * a, s[1] * a, z0), P(t[0] * a, t[1] * a, z0), P(t[0] * b, t[1] * b, z1), P(s[0] * b, s[1] * b, z1), col(kStone));
            }
        };
        ring(w, h * 0.08, w * 0.7, h * 0.92), ring(w * 0.7, h * 0.92, 0.02, h);
    } else if (k.kind == "column") { // a figure on its column
        const double w = (std::max)(0.45, h * 0.045);
        block(m, P(0, 0, -1), d, w * 2.6, w * 2.6, at.z + h * 0.05, kStone), block(m, P(0, 0, h * 0.05), d, w * 1.7, w * 1.7, at.z + h * 0.2, kStone);
        round(m, P(0, 0, h * 0.2), w, w * 0.85, at.z + h * 0.82, 12, kStone, false);
        block(m, P(0, 0, h * 0.82), d, w * 1.4, w * 1.4, at.z + h * 0.86, kStone);
        round(m, P(0, 0, h * 0.86), w * 0.7, w * 0.45, at.z + h * 0.95, 8, kCopper), round(m, P(0, 0, h * 0.955), w * 0.28, w * 0.22, at.z + h, 6, kCopper);
    } else if (k.kind == "arch") { // a triumphal one
        const double w = k.size > 0 ? k.size / 2 : h * 0.45, t = w * 0.32;
        for (const int s : {-1, 1}) block(m, P(s * (w - t), 0, -1), d, h * 0.2, t, at.z + h * 0.66, kStone);
        block(m, P(0, 0, h * 0.66), d, h * 0.22, w * 1.03, at.z + h, kStone);
    } else if (k.kind == "floodlight") {
        round(m, P(0, 0, -0.5), 0.35, 0.18, at.z + h, 6, kSteel);
        for (int i = 0; i < 3; ++i) block(m, P(0, 0.2, h - 1.8 + i * 0.8), d, 0.12, 1.6, at.z + h - 1.25 + i * 0.8, kWhite);
    } else if (k.kind == "spire" || k.kind == "dome" || k.kind == "minaret") {
        const double w = k.size / 2;
        const Paint wall = col(k.kind == "minaret" ? kWhite : kStone);
        if (k.kind == "minaret") {
            round(m, P(0, 0, -2), w, w * 0.8, at.z + h * 0.72, 10, wall), round(m, P(0, 0, h * 0.72), w * 1.3, w * 1.3, at.z + h * 0.75, 10, wall);
            round(m, P(0, 0, h * 0.75), w * 0.6, w * 0.55, at.z + h * 0.88, 10, wall), round(m, P(0, 0, h * 0.88), w * 0.7, 0.03, at.z + h, 10, kCopper);
            return;
        }
        const double body = k.kind == "dome" ? h * 0.76 : h * 0.58;
        block(m, P(0, 0, -2), d, w, w, at.z + body, wall);
        block(m, P(0, 0, body), d, w * 1.08, w * 1.08, at.z + body + 0.4, wall);
        for (const double f : {0.84, 0.5}) // the bells' openings, and a clock's dark face lower down
            for (int i = 0; i < 4; ++i) {
                const V2d n = i == 0 ? d : i == 1 ? r : i == 2 ? V2d{-d.x, -d.y} : V2d{-r.x, -r.y};
                const V3 c = aside(P(0, 0, body * f), n, w);
                const double hw = f > 0.6 ? w * 0.34 : w * 0.24, hh = f > 0.6 ? body * 0.075 : w * 0.24;
                block(m, up(c, -hh), n, 0.06, hw, c.z + hh, kDark);
            }
        if (k.kind == "spire") {
            const auto q = [&](int i) { return P((i % 4 == 0 || i % 4 == 3) ? w : -w, (i % 4 < 2) ? -w : w, body + 0.4); };
            for (int i = 0; i < 4; ++i) quad(m, q(i + 1), q(i), P(0, 0, h), P(0, 0, h), k.paint == kBrick ? kDark : kCopper);
        } else {
            round(m, P(0, 0, body + 0.4), w * 0.85, w * 0.8, at.z + h * 0.82, 10, wall, false);
            for (int i = 0; i < 3; ++i) {
                const double a = kPi / 2 * i / 3, b = kPi / 2 * (i + 1) / 3;
                round(m, P(0, 0, h * 0.82 + std::sin(a) * h * 0.12), w * 0.9 * std::cos(a), w * 0.9 * std::cos(b) + 0.02, at.z + h * 0.82 + std::sin(b) * h * 0.12, 10, kCopper, false);
            }
        }
        bar(m, P(0, 0, h * 0.93), P(0, 0, h + 1.2), 0.12, kDark);
    } else if (k.kind == "canopy") { // a filling station's, a station's: on its four posts
        const double a = k.size / 2, b = k.size2 / 2;
        block(m, P(0, 0, h - 0.6), d, a, b, at.z + h, col(kWhite));
        for (const int x : {-1, 1})
            for (const int y : {-1, 1}) block(m, P(x * (b - 0.6), y * (a - 0.8), -1), d, 0.16, 0.16, at.z + h - 0.6, kSteel);
    } else if (k.kind == "truck") { // parked in a yard, 16 m
        const int type = static_cast<int>(k.size2);
        const auto axle = [&](double y) {
            for (const int s : {-1, 1}) block(m, P(s * 1.05, y, 0), d, 0.48, 0.16, at.z + 0.96, kBlack);
        };
        const double y1 = type == 2 ? 6.0 : 4.8;
        block(m, P(0, (y1 - 7.8) / 2, 1.05), d, (y1 + 7.8) / 2, 1.25, at.z + 3.9, type == 1 ? kWhite : col(kSteel));
        for (const double y : {-6.4, -5.1, -3.8}) axle(y);
        if (type == 2) {
            for (const int s : {-1, 1}) block(m, P(s * 0.9, 4.0, 0), d, 0.1, 0.1, at.z + 1.05, kDark); // (on its legs)
        } else {
            block(m, P(0, 5.0, 0.55), d, 2.6, 0.5, at.z + 1.05, kDark);
            block(m, P(0, 6.8, 0.6), d, 1.1, 1.22, at.z + 3.2, col(kBlue));
            block(m, P(0, 7.9, 1.8), d, 0.04, 1.1, at.z + 2.75, kGlass);
            axle(7.0), axle(3.4);
        }
    } else if (k.kind == "ambulance") {
        block(m, P(0, -0.7, 0.45), d, 2.2, 1.05, at.z + 2.7, kWhite);
        block(m, P(0, 2.0, 0.45), d, 0.9, 0.98, at.z + 1.3, kWhite), block(m, P(0, 1.7, 1.3), d, 0.55, 0.92, at.z + 2.1, kGlass);
        block(m, P(0, -0.7, 1.1), d, 2.21, 1.06, at.z + 1.4, col(kRed));
        block(m, P(0, 1.2, 2.7), d, 0.15, 0.7, at.z + 2.85, kBlue);
        for (const double y : {1.9, -1.8})
            for (const int s : {-1, 1}) block(m, P(s * 0.92, y, 0), d, 0.35, 0.12, at.z + 0.7, kBlack);
    } else if (k.kind == "tollbooth") { // its cabin, between two lanes
        block(m, P(0, 0, -0.5), d, 2.6, 0.75, at.z + 0.2, kConcrete);
        block(m, P(0, 0, 0.2), d, 1.1, 0.6, at.z + 1.1, col(kWhite)), block(m, P(0, 0, 1.1), d, 1.05, 0.56, at.z + 2.1, kGlass);
        block(m, P(0, 0, 2.1), d, 1.3, 0.75, at.z + 2.35, col(kWhite));
        block(m, P(0, 2.3, 0.2), d, 0.12, 0.5, at.z + 1.0, kYellow);
    } else if (k.kind == "ship") { // one being built: a hull on its blocks with the scaffolding round it
        const double l = k.size / 2, w = (std::min)(k.size * 0.11, 6.0), keel = 1.4, deck = keel + h * 0.5;
        const double ys[5] = {-l, -l * 0.4, l * 0.3, l * 0.75, l}, ws[5] = {w * 0.9, w, w, w * 0.6, w * 0.05};
        for (int i = 0; i < 4; ++i) {
            const double a = ws[i], b = ws[i + 1], za = i > 2 ? keel + h * 0.12 : keel, zb = i > 1 ? keel + h * (i > 2 ? 0.25 : 0.12) : keel;
            quad(m, P(a * 0.4, ys[i], za), P(b * 0.4, ys[i + 1], zb), P(b, ys[i + 1], deck), P(a, ys[i], deck), col(kWhite));
            quad(m, P(-b * 0.4, ys[i + 1], zb), P(-a * 0.4, ys[i], za), P(-a, ys[i], deck), P(-b, ys[i + 1], deck), col(kWhite));
            quad(m, P(-a * 0.4, ys[i], za), P(-b * 0.4, ys[i + 1], zb), P(b * 0.4, ys[i + 1], zb), P(a * 0.4, ys[i], za), kRed);
            quad(m, P(-a, ys[i], deck), P(a, ys[i], deck), P(b, ys[i + 1], deck), P(-b, ys[i + 1], deck), kSteel);
        }
        quad(m, P(-ws[0] * 0.4, -l, keel), P(ws[0] * 0.4, -l, keel), P(ws[0], -l, deck), P(-ws[0], -l, deck), col(kWhite));
        block(m, P(0, -l * 0.25, deck), d, l * 0.35, w * 0.65, at.z + deck + h * 0.25, col(kWhite));
        block(m, P(0, -l * 0.2, deck + h * 0.25), d, l * 0.2, w * 0.5, at.z + h, kSteel);
        for (int i = 0; i < 5; ++i) block(m, P(0, l * (-0.8 + 0.35 * i), -0.5), d, 0.5, w * 0.5, at.z + keel + 0.05, kWood);
        for (const int s : {-1, 1}) {
            for (int i = 0; i < 6; ++i) bar(m, P(s * (w + 1), l * (-0.9 + 0.3 * i), -0.5), P(s * (w + 1), l * (-0.9 + 0.3 * i), deck + 1), 0.1, kYellow);
            for (const double z : {deck * 0.5, deck}) bar(m, P(s * (w + 1), -l * 0.9, z), P(s * (w + 1), l * 0.6, z), 0.1, kYellow);
        }
    } else if (k.kind == "postbox") { // Britain's
        round(m, P(0, 0, 0), 0.27, 0.27, at.z + 0.2, 10, kBlack), round(m, P(0, 0, 0.2), 0.24, 0.24, at.z + 1.4, 10, kRed), round(m, P(0, 0, 1.4), 0.29, 0.08, at.z + 1.6, 10, kRed);
        block(m, P(0, -0.23, 1.2), d, 0.02, 0.13, at.z + 1.25, kBlack);
    } else if (k.kind == "phonebox") {
        block(m, P(0, 0, 0), d, 0.45, 0.45, at.z + 0.35, kRed), block(m, P(0, 0, 0.35), d, 0.4, 0.4, at.z + 2.05, kGlass), block(m, P(0, 0, 2.05), d, 0.46, 0.46, at.z + 2.4, kRed);
        for (const int x : {-1, 1})
            for (const int y : {-1, 1}) bar(m, P(x * 0.41, y * 0.41, 0.3), P(x * 0.41, y * 0.41, 2.1), 0.09, kRed);
        for (int i = 1; i < 6; ++i)
            for (const int s : {-1, 1}) bar(m, P(-0.41, s * 0.41, 0.35 + i * 0.29), P(0.41, s * 0.41, 0.35 + i * 0.29), 0.04, kRed), bar(m, P(s * 0.41, -0.41, 0.35 + i * 0.29), P(s * 0.41, 0.41, 0.35 + i * 0.29), 0.04, kRed);
    }
}

// ---- bridges ----

Bridge bridge_of(const std::string& s) {
    const auto has = [&](const char* w) { return s.find(w) != std::string::npos; };
    if (has("cable-stayed") || has("cable_stayed")) return Bridge::stayed;
    if (has("suspension")) return Bridge::suspension;
    if (has("truss") || has("cantilever")) return Bridge::truss;
    if (has("arch")) return Bridge::arch;
    return Bridge::none;
}

Paint paint_of(const std::string& c, Paint none) {
    static const std::pair<const char*, Paint> kNames[] = {{"orange", kOrange}, {"red", kRed}, {"green", kGreen}, {"white", kWhite}, {"blue", kBlue}, {"yellow", kYellow}, {"black", kBlack},
                                                           {"brown", kBrick}, {"grey", kSteel}, {"gray", kSteel}, {"silver", kSteel}, {"beige", kSand}};
    for (const auto& [n, p] : kNames)
        if (c.find(n) != std::string::npos) return p;
    if (c.size() == 7 && c[0] == '#') {
        const long v = std::strtol(c.c_str() + 1, nullptr, 16);
        const double q[3] = {static_cast<double>(v >> 16 & 255), static_cast<double>(v >> 8 & 255), static_cast<double>(v & 255)};
        double least = 1e18;
        for (int i = 0; i < kPaints; ++i) {
            double d = 0;
            for (int j = 0; j < 3; ++j) d += (q[j] - kColour[i][j]) * (q[j] - kColour[i][j]);
            if (d < least) least = d, none = static_cast<Paint>(i);
        }
    }
    return none;
}

void draw_bridge(const std::vector<Deck>& way, const BridgeLook& look, const Sink& into) {
    if (way.size() < 3) return;
    const double L = way.back().s;
    const auto at = [&](double s) {
        s = (std::clamp)(s, 0.0, L);
        std::size_t i = 1;
        while (i + 1 < way.size() && way[i].s < s) ++i;
        const Deck &a = way[i - 1], &b = way[i];
        const double t = b.s > a.s ? (s - a.s) / (b.s - a.s) : 0;
        Deck o = a;
        o.p = a.p + (b.p - a.p) * t, o.half = a.half + (b.half - a.half) * t, o.under = a.under + (b.under - a.under) * t, o.s = s;
        o.right = norm(V2d{a.right.x + (b.right.x - a.right.x) * t, a.right.y + (b.right.y - a.right.y) * t});
        return o;
    };
    const Paint paint = look.paint;
    // a bar and a block that go to the mesh of where they stand
    const auto beam = [&](V3 a, V3 b, double w, Paint p) {
        V3 c = (a + b) * 0.5;
        auto& m = into(c); // (c: that mesh's own middle now)
        begin(m), bar(m, a - c, b - c, w, p);
    };
    const auto leg = [&](V3 a, V2d d, double hl, double hw, double z1, Paint p) {
        V3 c = a;
        auto& m = into(c);
        begin(m), block(m, a - c, d, hl, hw, z1 - c.z, p);
    };
    const auto side = [&](const Deck& k, int s, double out, double z) { return V3{k.p.x + k.right.x * s * (k.half + out), k.p.y + k.right.y * s * (k.half + out), k.p.z + z}; };

    if (look.kind == Bridge::suspension || look.kind == Bridge::stayed) {
        std::vector<double> tw = look.towers;
        std::erase_if(tw, [&](double s) { return s < L * 0.06 || s > L * 0.94; });
        std::sort(tw.begin(), tw.end());
        for (std::size_t i = 1; i < tw.size();) // (one drawn by its two legs)
            if (tw[i] - tw[i - 1] < (std::max)(25.0, L * 0.06)) tw.erase(tw.begin() + static_cast<std::ptrdiff_t>(i));
            else ++i;
        if (tw.empty()) tw = look.kind == Bridge::stayed && L < 220 ? std::vector<double>{L * 0.4} : std::vector<double>{L * 0.22, L * 0.78};
        double span = 0;
        for (std::size_t i = 1; i < tw.size(); ++i) span = (std::max)(span, tw[i] - tw[i - 1]);
        if (span <= 0) span = (std::max)(tw[0], L - tw[0]) * 1.5;
        const double high = look.high > 0 ? look.high : (std::clamp)(span * (look.kind == Bridge::stayed ? 0.24 : 0.118), 9.0, 190.0);
        const double thick = (std::clamp)(high * 0.022, 0.45, 3.2), out = thick + 0.5;
        const auto top = [&](const Deck& k, int s) { return side(k, s, out - (look.kind == Bridge::stayed ? k.half * 0.25 : 0.0), high); };
        for (const double s : tw) {
            const Deck k = at(s);
            const V2d d{-k.right.y, k.right.x};
            for (const int q : {-1, 1}) {
                const V3 foot = side(k, q, out, 0), head = top(k, q);
                leg({foot.x, foot.y, k.under - 4}, d, thick * 1.5, thick * 1.2, k.p.z - 1.0, k.p.z - k.under > 8 ? kConcrete : paint);
                for (int i = 0; i < 4; ++i) { // (slimmer as it goes up)
                    const V3 a = foot + (head - foot) * (i / 4.0), b = foot + (head - foot) * ((i + 1) / 4.0);
                    leg({(a.x + b.x) / 2, (a.y + b.y) / 2, a.z - (i ? 0.0 : 1.2)}, d, thick * (1.2 - i * 0.14), thick * (1.0 - i * 0.1), b.z, paint);
                }
            }
            // (over what drives there: nothing lower than 7 m)
            for (int i = 0; i < 4; ++i) {
                const double z = (std::max)(7.5, high * (0.3 + 0.225 * i));
                if (z > high) break;
                const double f = z / high;
                const V3 a = side(k, -1, out, 0) + (top(k, -1) - side(k, -1, out, 0)) * f, b = side(k, 1, out, 0) + (top(k, 1) - side(k, 1, out, 0)) * f;
                beam(up(a, -thick * 0.6), up(b, -thick * 0.6), thick * 1.3, paint);
            }
        }
        if (look.kind == Bridge::stayed) {
            for (std::size_t i = 0; i < tw.size(); ++i) {
                const Deck k = at(tw[i]);
                for (const int dir : {-1, 1}) {
                    const std::size_t j = i + static_cast<std::size_t>(dir);
                    const double end = dir < 0 ? (i == 0 ? 0 : (tw[i - 1] + tw[i]) / 2) : (j >= tw.size() ? L : (tw[j] + tw[i]) / 2), reach = std::fabs(end - tw[i]);
                    const int n = (std::clamp)(static_cast<int>(reach / 12), 3, 16);
                    for (int c = 1; c <= n; ++c) {
                        const Deck e = at(tw[i] + dir * reach * (c - 0.2) / n);
                        for (const int q : {-1, 1}) {
                            const V3 a = up(top(k, q), -high * 0.4 * (1 - static_cast<double>(c) / n)), b = side(e, q, 0.35, 0.2);
                            for (int t = 0; t < 2; ++t) beam(a + (b - a) * (t / 2.0), a + (b - a) * ((t + 1) / 2.0), 0.18, kWhite);
                        }
                    }
                }
            }
            return;
        }
        // the main cables and what hangs from them
        const double wide = (std::clamp)(high * 0.007, 0.16, 0.95), hang = (std::max)(8.0, L / 150);
        std::vector<double> knots{0.0};
        knots.insert(knots.end(), tw.begin(), tw.end());
        knots.push_back(L);
        for (std::size_t i = 0; i + 1 < knots.size(); ++i) {
            const double s0 = knots[i], s1 = knots[i + 1], l = s1 - s0;
            const bool first = i == 0, last = i + 2 == knots.size();
            const auto cable = [&](double s) { // over the road
                const double t = (s - s0) / l, a = first ? 0.5 : high, b = last ? 0.5 : high, sag = first || last ? high * 0.16 : high - 2.5;
                return a + (b - a) * t - 4 * sag * t * (1 - t);
            };
            const int n = (std::max)(2, static_cast<int>(std::lround(l / hang)));
            for (int k = 0; k < n; ++k) {
                const double a = s0 + l * k / n, b = s0 + l * (k + 1) / n;
                const Deck p = at(a), q = at(b);
                for (const int e : {-1, 1}) {
                    beam(side(p, e, out, (std::max)(0.3, cable(a))), side(q, e, out, (std::max)(0.3, cable(b))), wide, paint);
                    if (k && cable(a) > 1.2) beam(side(p, e, out, -0.6), side(p, e, out, cable(a)), (std::max)(0.07, wide * 0.22), paint);
                }
            }
        }
        for (double s = 0; s + 1 < L; s += hang * 2) { // the stiff ribs beside the road
            const Deck p = at(s), q = at((std::min)(L, s + hang * 2));
            for (const int e : {-1, 1}) beam(side(p, e, 0.3, -0.75), side(q, e, 0.3, -0.75), 0.9, paint);
        }
        return;
    }
    if (look.kind == Bridge::truss) {
        const double high = (std::clamp)(L * 0.1, 7.2, 13.0), field = high * 0.95;
        const int n = (std::max)(3, static_cast<int>(std::lround(L / field)));
        for (int i = 0; i < n; ++i) {
            const Deck p = at(L * i / n), q = at(L * (i + 1) / n);
            const bool a = i > 0, b = i + 1 < n;
            for (const int e : {-1, 1}) {
                beam(side(p, e, 0.55, -0.4), side(q, e, 0.55, -0.4), 0.55, paint);
                if (a && b) beam(side(p, e, 0.55, high), side(q, e, 0.55, high), 0.5, paint);
                if (a) beam(side(p, e, 0.55, -0.4), side(p, e, 0.55, high), 0.32, paint);
                if (i % 2 == 0 && b) beam(side(p, e, 0.55, -0.4), side(q, e, 0.55, high), 0.42, paint);
                else if (a) beam(side(p, e, 0.55, high), side(q, e, 0.55, -0.4), 0.42, paint);
                else beam(side(p, e, 0.55, -0.4), side(q, e, 0.55, high), 0.42, paint);
            }
            if (a) beam(side(p, -1, 0.55, high), side(p, 1, 0.55, high), 0.4, paint);
            if (a && b) beam(side(p, -1, 0.55, high), side(q, 1, 0.55, high), 0.22, paint);
        }
        return;
    }
    // arches: under the road where there is room for them, over it where there is not
    double room = 0;
    for (const auto& k : way) room = (std::max)(room, k.p.z - k.under);
    if (L > 60 && room < L * 0.13 && room < 14) {
        const double rise = (std::clamp)(L * 0.17, 9.0, 60.0), w = (std::clamp)(L * 0.008, 0.6, 1.8);
        const int n = (std::clamp)(static_cast<int>(L / 9), 8, 40);
        const auto z = [&](double s) { return rise * 4 * (s / L) * (1 - s / L); };
        for (int i = 0; i < n; ++i) {
            const double a = L * i / n, b = L * (i + 1) / n;
            const Deck p = at(a), q = at(b);
            for (const int e : {-1, 1}) {
                beam(side(p, e, w, z(a) - 0.3), side(q, e, w, z(b) - 0.3), w, paint);
                if (i && z(a) > 1.5) beam(side(p, e, w, -0.5), side(p, e, w, z(a)), 0.16, paint);
            }
            if (i && z(a) > 7.5) beam(side(p, -1, w, z(a)), side(p, 1, w, z(a)), w * 0.6, paint);
        }
        return;
    }
    const int spans = room < 14 ? (std::max)(1, static_cast<int>(std::lround(L / (std::clamp)(room * 2.4, 9.0, 30.0)))) : (std::max)(1, static_cast<int>(std::lround(L / 160)));
    const bool stone = room < 14;
    const double l = L / spans, w = stone ? 0.9 : (std::clamp)(l * 0.012, 0.6, 2.2);
    for (int k = 0; k < spans; ++k) {
        const double s0 = l * k;
        const int n = stone ? 8 : 18;
        const auto z = [&](double t, const Deck& d) { // over its foot
            const double foot = (std::max)(d.under - 0.5, d.p.z - (stone ? l * 0.55 : l * 0.4) - 1.2);
            return foot + (d.p.z - 1.3 - foot) * (stone ? std::sqrt((std::max)(0.0, 1 - (2 * t - 1) * (2 * t - 1))) : 4 * t * (1 - t));
        };
        for (int i = 0; i < n; ++i) {
            const double a = static_cast<double>(i) / n, b = static_cast<double>(i + 1) / n;
            const Deck p = at(s0 + l * a), q = at(s0 + l * b);
            const double za = z(a, p), zb = z(b, q);
            for (const int e : {-1, 1}) {
                V3 A = side(p, e, 0.12, 0), B = side(q, e, 0.12, 0);
                if (stone) { // the wall over the arch, seen from outside
                    V3 c = (A + B) * 0.5;
                    auto& m = into(c);
                    begin(m);
                    const V3 a0{A.x - c.x, A.y - c.y, za - c.z}, b0{B.x - c.x, B.y - c.y, zb - c.z}, a1{A.x - c.x, A.y - c.y, p.p.z - 0.25 - c.z}, b1{B.x - c.x, B.y - c.y, q.p.z - 0.25 - c.z};
                    if (e > 0) quad(m, a0, b0, b1, a1, kStone);
                    else quad(m, b0, a0, a1, b1, kStone);
                    if (e < 0) { // the vault
                        const V3 A2 = side(p, 1, 0.12, 0), B2 = side(q, 1, 0.12, 0);
                        quad(m, a0, b0, {B2.x - c.x, B2.y - c.y, b0.z}, {A2.x - c.x, A2.y - c.y, a0.z}, kStone);
                    }
                } else {
                    A = side(p, e, -p.half * 0.35, 0), B = side(q, e, -q.half * 0.35, 0);
                    beam({A.x, A.y, za}, {B.x, B.y, zb}, w, paint);
                    if (i) beam({A.x, A.y, za}, {A.x, A.y, p.p.z - 1.0}, w * 0.4, paint);
                }
            }
        }
        if (stone && k > 0) {
            const Deck p = at(s0);
            leg({p.p.x, p.p.y, p.under - 3}, {-p.right.y, p.right.x}, 1.0, p.half + 0.5, z(0, p) + 0.8, kStone);
        }
    }
}

bool write(const fs::path& dir, const std::string& stem, o3d::WritableMesh mesh, bool abs) {
    if (mesh.triangles.empty() || !pictures(dir / "texture")) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    mesh.z_up = true;
    std::vector<int> to(mesh.materials.size(), -1);
    std::vector<o3d::Material> used;
    for (auto& t : mesh.triangles) {
        int& k = to[t.material];
        if (k < 0) k = static_cast<int>(used.size()), used.push_back(mesh.materials[t.material]);
        t.material = static_cast<std::uint16_t>(k);
    }
    mesh.materials = std::move(used);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), mesh)) return false;
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n[mesh]\n" << stem << ".o3d\n\n";
    for (const auto& t : mesh.materials)
        if (t.texture == kFiles[kWindows]) o << "[matl]\n" << t.texture << "\n0\n\n[matl_nightmap]\n" << kNight << "\n\n";
    o << "[fixed]\n\n[nocollision]\n\n" << (abs ? "[absheight]\n\n" : "");
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::decor
