#include "routegen/volumes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <mutex>
#include <string>
#include <system_error>

#include "routegen/fronts.hpp"
#include "routegen/house_shapes.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
constexpr double kPi_ = 3.14159265358979323846;

struct P3 {
    double x = 0, y = 0, z = 0;
};
struct Uv {
    double u = 0, v = 0;
};
P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot3(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
P3 cross3(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
P3 unit3(P3 a) {
    const double l = std::sqrt(dot3(a, a));
    return l > 1e-12 ? a * (1 / l) : P3{0, 0, 1};
}
P3 up(V2d p, double z) { return {p.x, p.y, z}; }

double roll(unsigned seed, unsigned salt) { // 0..1, the same every time
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 12400u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}

// a flat face, counter-clockwise as one looks at it; n: its corners' normals, if they are not the face's own
void face(o3d::WritableMesh& m, const std::vector<P3>& p, const std::vector<Uv>& uv, int mat, const std::vector<P3>* n = nullptr) {
    P3 all{};
    for (std::size_t i = 1; i + 1 < p.size(); ++i) all = all + cross3(p[i] - p[0], p[i + 1] - p[0]);
    if (p.size() < 3 || dot3(all, all) < 1e-10) return;
    all = unit3(all);
    const auto id = static_cast<std::uint32_t>(m.vertices.size());
    for (std::size_t i = 0; i < p.size(); ++i) {
        const P3 q = n ? (*n)[i] : all;
        o3d::Vertex x{};
        x.position[0] = static_cast<float>(p[i].x), x.position[1] = static_cast<float>(p[i].y), x.position[2] = static_cast<float>(p[i].z);
        x.normal[0] = static_cast<float>(q.x), x.normal[1] = static_cast<float>(q.y), x.normal[2] = static_cast<float>(q.z);
        x.uv[0] = static_cast<float>(uv[i].u), x.uv[1] = static_cast<float>(uv[i].v);
        m.vertices.push_back(x);
    }
    for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(p.size()); ++i) m.triangles.push_back({id, id + i, id + i + 1, static_cast<std::uint16_t>(mat)});
}

// ---- the plain colours, each a patch of 32 x 32 with a little life in it: sixteen shades of light by sixty-three hues,
// close together where they are nearly grey (as walls are, and where a wrong hue shows) ----
constexpr int kPatch = 32, kPlainSide = 1024, kShades = 16;
constexpr float kReds[9] = {-70, -40, -20, -8, 0, 8, 20, 42, 90}, kBlues[7] = {-80, -47, -27, -12, 0, 14, 40}; // red and blue over the light
float light_of(Rgb c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }
template <std::size_t N> int nearest_in(const float (&k)[N], float v) {
    int best = 0;
    for (int i = 1; i < static_cast<int>(N); ++i)
        if (std::fabs(k[i] - v) < std::fabs(k[best] - v)) best = i;
    return best;
}
Rgb patch_tone(int cell) {
    const int hue = (std::min)(cell % 64, 62);
    const float y = 15.f + 15.f * static_cast<float>(cell / 64), v = kReds[hue / 7], u = kBlues[hue % 7];
    return {y + v, y - (0.299f * v + 0.114f * u) / 0.587f, y + u};
}
Rgb tame(Rgb c) { // (the map's colours are often a name's: pure red, pure white)
    const float hi = (std::max)({c.r, c.g, c.b}), lo = (std::min)({c.r, c.g, c.b}), mid = (c.r + c.g + c.b) / 3;
    const float k = hi - lo > 0.62f * hi && hi > 0 ? 0.62f * hi / (hi - lo) : 1.f;
    const auto one = [&](float v) { return (std::clamp)(mid + (v - mid) * k, 30.f, 240.f); };
    return {one(c.r), one(c.g), one(c.b)};
}
struct Paint {
    int mat = 0, cell = 0;
    [[nodiscard]] Uv at(double a, double b) const { // 0..1 each way over the patch
        return {(cell % kPatch * kPatch + 5 + 22 * (std::clamp)(a, 0.0, 1.0)) / kPlainSide, (cell / kPatch * kPatch + 5 + 22 * (std::clamp)(b, 0.0, 1.0)) / kPlainSide};
    }
};
Paint paint_of(o3d::WritableMesh& m, Rgb c) {
    c = tame(c);
    const float y = light_of(c);
    const int shade = (std::clamp)(static_cast<int>(std::lround((y - 15.f) / 15.f)), 0, kShades - 1);
    return {material_of(m, kPlainTexture), shade * 64 + nearest_in(kReds, c.r - y) * 7 + nearest_in(kBlues, c.b - y)};
}
void plain(o3d::WritableMesh& m, const Paint& c, const std::vector<P3>& p, const std::vector<P3>* n = nullptr) {
    static constexpr double q[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    std::vector<Uv> uv;
    for (std::size_t i = 0; i < p.size(); ++i) uv.push_back(c.at(q[i % 4][0], q[i % 4][1]));
    face(m, p, uv, c.mat, n);
}
// a block along d: its six faces, or those the mask names (1 front to the right of d, 2 back, 4 the end at d, 8 the other, 16 top, 32 under)
void block(o3d::WritableMesh& m, const Paint& c, V2d mid, V2d d, double hl, double hw, double z0, double z1, int faces = 63) {
    const V2d r = right_of(d);
    const V2d q[4] = {mid - d * hl + r * hw, mid + d * hl + r * hw, mid + d * hl - r * hw, mid - d * hl - r * hw}; // counter-clockwise from above
    const int bit[4] = {1, 4, 2, 8};
    for (int i = 0; i < 4; ++i)
        if (faces & bit[i]) plain(m, c, {up(q[i], z0), up(q[(i + 1) % 4], z0), up(q[(i + 1) % 4], z1), up(q[i], z1)});
    if (faces & 16) plain(m, c, {up(q[0], z1), up(q[1], z1), up(q[2], z1), up(q[3], z1)});
    if (faces & 32) plain(m, c, {up(q[3], z0), up(q[2], z0), up(q[1], z0), up(q[0], z0)});
}

// ---- outlines cut up ----
bool convex(const std::vector<V2d>& p) {
    for (std::size_t i = 0; i < p.size(); ++i)
        if (cross(norm(p[(i + 1) % p.size()] - p[i]), norm(p[(i + 2) % p.size()] - p[(i + 1) % p.size()])) < -0.02) return false;
    return true;
}
std::vector<std::vector<V2d>> ears(std::vector<V2d> r) { // triangles; the widest ear there is first, so there are no slivers
    std::vector<std::vector<V2d>> out;
    for (int guard = 0; r.size() > 3 && guard < 600; ++guard) {
        std::size_t best = r.size();
        double most = -1;
        for (std::size_t i = 0; i < r.size(); ++i) {
            const V2d a = r[(i + r.size() - 1) % r.size()], b = r[i], c = r[(i + 1) % r.size()];
            const double turn = cross(b - a, c - b), size = dot(b - a, b - a) + dot(c - b, c - b) + dot(a - c, a - c);
            if (turn < -1e-9 * size) continue;
            bool in = false;
            for (const V2d q : r)
                if (len(q - a) > 1e-9 && len(q - b) > 1e-9 && len(q - c) > 1e-9 && cross(b - a, q - a) >= 0 && cross(c - b, q - b) >= 0 && cross(a - c, q - c) >= 0) in = true;
            if (const double worth = turn / (std::max)(size, 1e-12); !in && worth > most) most = worth, best = i;
        }
        if (best == r.size()) return out;
        if (most > 1e-9) out.push_back({r[(best + r.size() - 1) % r.size()], r[best], r[(best + 1) % r.size()]});
        r.erase(r.begin() + static_cast<std::ptrdiff_t>(best));
    }
    if (r.size() == 3) out.push_back(r);
    return out;
}
struct Slope { // a plane: metres over the eaves = c + g.p
    double c = 0;
    V2d g;
    [[nodiscard]] double at(V2d p) const { return c + dot(g, p); }
};
std::vector<V2d> cut(const std::vector<V2d>& p, const Slope& keep) { // the part of a convex outline where keep >= 0
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double za = keep.at(a), zb = keep.at(b);
        if (za >= -1e-9) o.push_back(a);
        if ((za > 1e-9 && zb < -1e-9) || (za < -1e-9 && zb > 1e-9)) o.push_back(a + (b - a) * (za / (za - zb)));
    }
    return o;
}
std::vector<V2d> drawn_out(const std::vector<V2d>& p, double by) {
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d n0 = right_of(norm(p[i] - p[(i + p.size() - 1) % p.size()])), n1 = right_of(norm(p[(i + 1) % p.size()] - p[i]));
        o.push_back(p[i] + (n0 + n1) * (by / (std::max)(0.4, 1 + dot(n0, n1))));
    }
    return o;
}
void flat(o3d::WritableMesh& m, const Paint& c, const std::vector<V2d>& p, double z, bool down = false) {
    V2d lo = p[0], hi = p[0];
    for (const V2d q : p) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
    const double k = 1 / (std::max)({hi.x - lo.x, hi.y - lo.y, 1.0});
    for (auto& t : convex(p) ? std::vector<std::vector<V2d>>{p} : ears(p)) {
        if (down) std::reverse(t.begin(), t.end());
        std::vector<P3> v;
        std::vector<Uv> uv;
        for (const V2d q : t) v.push_back(up(q, z)), uv.push_back(c.at((q.x - lo.x) * k, (q.y - lo.y) * k));
        face(m, v, uv, c.mat);
    }
}

// ---- roofs ----
// the sheet of trims (house_shapes.cpp): bands 8 m along, these are 4 m high
struct Cover {
    Paint paint;     // band < 0: this colour
    int band = -1;   // its first row
    double tall = 4; // metres
    int rows = 192;
};
constexpr int kTiles = 0, kTilesDark = 192, kSlates = 384, kZinc = 576, kHedge = 1344, kLawn = 1472, kSheetRows = 2048, kPad = 4;
Cover cover_of(o3d::WritableMesh& m, const House& h) {
    Cover o;
    const Rgb c = h.cover;
    if (h.covering == 1 || h.covering == 2 || (h.covering == 0 && c.r < 0)) {
        o.paint.mat = material_of(m, kPiecesTexture);
        o.band = h.covering == 2 ? kSlates : c.r >= 0 ? (c.r + c.g + c.b < 330 ? kTilesDark : kTiles) : h.covering == 0 && h.roof != 4 && h.roof != 7 && h.roof >= 0 ? kTilesDark : kTiles;
        return o;
    }
    if (c.r < 0) { // (metal of a colour nobody has said)
        o.paint.mat = material_of(m, kPiecesTexture), o.band = kZinc;
        return o;
    }
    o.paint = paint_of(m, c);
    return o;
}
// A flat piece of a roof, counter-clockwise from above: its covering runs up the slope, in courses as high as the picture is
void slope(o3d::WritableMesh& m, const Cover& c, const std::vector<P3>& p) {
    P3 n{};
    for (std::size_t i = 1; i + 1 < p.size(); ++i) n = n + cross3(p[i] - p[0], p[i + 1] - p[0]);
    n = unit3(n);
    if (c.band < 0) {
        double lo = 1e18, hi = -1e18;
        for (const P3& q : p) lo = (std::min)(lo, q.z), hi = (std::max)(hi, q.z);
        std::vector<Uv> uv;
        for (const P3& q : p) uv.push_back(c.paint.at(std::fabs(std::fmod(q.x + q.y, 16.0)) / 16, 1 - (q.z - lo) / (std::max)(hi - lo, 0.5)));
        return face(m, p, uv, c.paint.mat);
    }
    const double flat_ = std::sqrt(n.x * n.x + n.y * n.y);
    const P3 run = flat_ > 1e-4 ? P3{-n.y / flat_, n.x / flat_, 0} : P3{1, 0, 0}, rise = cross3(n, run); // along the eaves, up the slope
    double s0 = 1e18, t0 = 1e18, t1 = -1e18;
    for (const P3& q : p) s0 = (std::min)(s0, dot3(q, run)), t0 = (std::min)(t0, dot3(q, rise)), t1 = (std::max)(t1, dot3(q, rise));
    const int courses = (std::max)(1, static_cast<int>(std::ceil((t1 - t0) / c.tall - 0.05)));
    const double each = courses > 1 ? c.tall : (std::max)(c.tall, t1 - t0);
    for (int k = 0; k < courses; ++k) {
        std::vector<P3> q = p;
        for (const int side : {0, 1}) { // (between its lower and its upper edge)
            if (side == 0 ? k == 0 : k + 1 == courses) continue;
            std::vector<P3> o;
            const double edge = t0 + each * (k + side);
            for (std::size_t i = 0; i < q.size(); ++i) {
                const P3 a = q[i], b = q[(i + 1) % q.size()];
                const double za = (dot3(a, rise) - edge) * (side ? -1 : 1), zb = (dot3(b, rise) - edge) * (side ? -1 : 1);
                if (za >= -1e-9) o.push_back(a);
                if ((za > 1e-9 && zb < -1e-9) || (za < -1e-9 && zb > 1e-9)) o.push_back(a + (b - a) * (za / (za - zb)));
            }
            q = std::move(o);
        }
        if (q.size() < 3) continue;
        std::vector<Uv> uv;
        for (const P3& w : q) {
            const double t = (std::clamp)((dot3(w, rise) - t0 - each * k) / (std::max)(each, 0.01), 0.0, 1.0);
            uv.push_back({(dot3(w, run) - s0) / 8.0, (c.band + c.rows - kPad - (c.rows - 2 * kPad) * t) / kSheetRows});
        }
        face(m, q, uv, c.paint.mat);
    }
}
bool straight(signed char top) { return top == kGabled || top == kHipped || top == kSkillion || top == kRound || top == kGambrel || top == kMansard; }
// Every roof of straight slopes is the lowest of a few planes
std::vector<Slope> slopes_of(const House& h) {
    std::vector<Slope> f;
    const auto& p = h.poly;
    const double rise = h.rise;
    const V2d u = dir_of_heading(h.way < 0 ? heading_of(box_round(p).d) : static_cast<double>(h.way)), r = right_of(u);
    double s0 = 1e18, s1 = -1e18, t0 = 1e18, t1 = -1e18;
    for (const V2d q : p) s0 = (std::min)(s0, dot(q, u)), s1 = (std::max)(s1, dot(q, u)), t0 = (std::min)(t0, dot(q, r)), t1 = (std::max)(t1, dot(q, r));
    // from the line n.p = at down to 0, `high` over `over` metres inwards
    const auto from = [&](V2d n, double at, double high, double over, double z = 0) { f.push_back({z + at * high / over, n * (-high / over)}); };
    const V2d back = r * -1.0, end = u * -1.0;
    const double half = (std::max)(0.3, (t1 - t0) / 2), length = (std::max)(0.6, s1 - s0);
    if (h.top == kSkillion) return from(u, s1, rise, length), f;
    if (h.top == kRound) {
        for (const double a : {-1.28, -0.77, -0.26, 0.26, 0.77, 1.28}) { // (the tangents of the vault)
            const double t = std::sin(a), z = std::cos(a), k = -t / z;
            f.push_back({rise * (z - k * t - k * (t0 + t1) / 2 / half), r * (rise * k / half)});
        }
        return f;
    }
    if (h.top == kGambrel || h.top == kMansard) {
        const double foot = (std::min)(half * 0.3, rise * 0.4), low = rise * 0.68;
        from(r, t1, low, foot), from(back, -t0, low, foot);
        from(r, t1 - foot, rise - low, half - foot, low), from(back, -t0 - foot, rise - low, half - foot, low);
        if (h.top == kMansard) from(u, s1, low, foot), from(end, -s0, low, foot), from(u, s1 - foot, rise - low, half - foot, low), from(end, -s0 - foot, rise - low, half - foot, low);
        return f;
    }
    from(r, t1, rise, half), from(back, -t0, rise, half);
    if (h.top == kHipped) {
        const double over = (std::min)(half, length * 0.45);
        from(u, s1, rise, over), from(end, -s0, rise, over);
    }
    if (h.piece == kChurch || h.top == kHipped) // a choir's end of three or five walls has a slope over each
        for (std::size_t i = 0; i < p.size(); ++i) {
            const auto askew = [&](std::size_t k) {
                const V2d e = p[(k + 1) % p.size()] - p[k % p.size()];
                const double c = std::fabs(dot(norm(e), u));
                return len(e) > 0.8 && c > 0.2 && c < 0.9;
            };
            const V2d a = p[i], e = p[(i + 1) % p.size()] - a, n = right_of(norm(e));
            const bool end_ = std::fabs(dot(norm(e), u)) <= 0.2 && askew(i + 1) && askew(i + p.size() - 1);
            if (!(askew(i) || end_) || std::any_of(p.begin(), p.end(), [&](V2d q) { return dot(q - a, n) > 0.4; })) continue;
            from(n, dot(a, n), rise, half);
        }
    return f;
}
double lowest_at(const std::vector<Slope>& f, V2d p) {
    double z = 1e18;
    for (const auto& q : f) z = (std::min)(z, q.at(p));
    return (std::max)(0.0, z);
}
struct Peak { // what a wall meets of the roof
    double t = 0, z = 0; // how far along it (0..1), metres over the eaves
};
std::vector<Peak> peaks_of(const std::vector<Slope>& f, V2d a, V2d b) {
    std::vector<double> t{0, 1};
    for (std::size_t i = 0; i < f.size(); ++i)
        for (std::size_t j = i + 1; j < f.size(); ++j)
            if (const double za = f[i].at(a) - f[j].at(a), zb = f[i].at(b) - f[j].at(b); (za > 1e-9 && zb < -1e-9) || (za < -1e-9 && zb > 1e-9)) {
                const double x = za / (za - zb);
                if (f[i].at(a + (b - a) * x) < lowest_at(f, a + (b - a) * x) + 1e-6) t.push_back(x);
            }
    std::sort(t.begin(), t.end());
    std::vector<Peak> o;
    for (const double x : t)
        if (o.empty() || x - o.back().t > 1e-4) o.push_back({x, lowest_at(f, a + (b - a) * x)});
    return o;
}
// A shape turned out of an outline: the outline made smaller (k) as it goes up (z). Round ones are smooth all round.
void turned(o3d::WritableMesh& m, const Cover& c, const std::vector<V2d>& p, double z0, const std::vector<std::pair<double, double>>& to) {
    V2d mid{};
    for (const V2d q : p) mid = mid + q * (1.0 / static_cast<double>(p.size()));
    const bool round_ = is_round(p);
    double all = 0, radius = 0;
    for (std::size_t j = 1; j < to.size(); ++j) all += std::hypot(to[j].first - to[j - 1].first, (to[j].second - to[j - 1].second) / 5);
    for (const V2d q : p) radius += len(q - mid) / static_cast<double>(p.size());
    const auto n = p.size();
    const auto tilt = [&](std::size_t j) { // of the skin at a step, outwards and up
        const auto &a = to[j > 0 ? j - 1 : 0], &b = to[(std::min)(j + 1, to.size() - 1)];
        const double out = (b.second - a.second), in = (a.first - b.first) * radius, l = std::hypot(out, in);
        return l > 1e-9 ? std::pair{out / l, in / l} : std::pair{1.0, 0.0};
    };
    for (std::size_t i = 0; i < n; ++i) {
        const V2d a = p[i], b = p[(i + 1) % n], side = right_of(norm(b - a));
        const V2d na = round_ ? norm(a - mid) : side, nb = round_ ? norm(b - mid) : side;
        double gone = 0;
        for (std::size_t j = 1; j < to.size(); ++j) {
            const auto [k0, h0] = to[j - 1];
            const auto [k1, h1] = to[j];
            const double step = std::hypot(k1 - k0, (h1 - h0) / 5) / (std::max)(all, 1e-9);
            const auto at = [&](V2d q, double k, double h) { return up(mid + (q - mid) * k, z0 + h); };
            std::vector<P3> v{at(a, k0, h0), at(b, k0, h0), at(b, k1, h1), at(a, k1, h1)}, nn;
            const auto [o0, u0] = tilt(j - 1);
            const auto [o1, u1] = tilt(j);
            for (const auto& [d, o, u] : {std::tuple{na, o0, u0}, std::tuple{nb, o0, u0}, std::tuple{nb, o1, u1}, std::tuple{na, o1, u1}}) nn.push_back({d.x * o, d.y * o, u});
            const double x0 = static_cast<double>(i) / static_cast<double>(n), x1 = static_cast<double>(i + 1) / static_cast<double>(n);
            std::vector<Uv> uv;
            if (c.band < 0) uv = {c.paint.at(x0, 1 - gone), c.paint.at(x1, 1 - gone), c.paint.at(x1, 1 - gone - step), c.paint.at(x0, 1 - gone - step)};
            else {
                const double l = len(b - a) / 8, vb = (c.band + c.rows - kPad) / static_cast<double>(kSheetRows), vt = vb - (c.rows - 2 * kPad) * (std::min)(1.0, std::hypot((k0 - k1) * radius, h1 - h0) / c.tall) / kSheetRows;
                uv = {{0, vb}, {l, vb}, {l, vt}, {0, vt}};
            }
            gone += step;
            if (k1 < 1e-4) v.pop_back(), uv.pop_back(), nn.pop_back();
            else if (k0 < 1e-4) v.erase(v.begin()), uv.erase(uv.begin()), nn.erase(nn.begin());
            if (v.size() > 2 && len({v[0].x - v[1].x, v[0].y - v[1].y}) + len({v[1].x - v[2].x, v[1].y - v[2].y}) > 1e-6) face(m, v, uv, c.paint.mat, &nn);
        }
    }
}
// a small square needle over an eaves a little wider than its tower: eight sides out of four
void spire(o3d::WritableMesh& m, const Cover& c, const std::vector<V2d>& ring, double z, double rise) {
    const auto q = drawn_out(ring, 0.22);
    V2d mid{};
    for (const V2d v : q) mid = mid + v * 0.25;
    const double low = rise * 0.2;
    std::array<V2d, 8> e;
    for (std::size_t i = 0; i < 4; ++i) { // (over each side, its middle 41 hundredths, drawn in)
        const V2d a = q[i], b = q[(i + 1) % 4];
        e[i * 2] = mid + (a + (b - a) * 0.293 - mid) * 0.72, e[i * 2 + 1] = mid + (a + (b - a) * 0.707 - mid) * 0.72;
    }
    const P3 tip = up(mid, z + rise);
    for (std::size_t i = 0; i < 4; ++i) {
        const P3 a = up(q[i], z), b = up(q[(i + 1) % 4], z), x = up(e[i * 2], z + low), y = up(e[i * 2 + 1], z + low), w = up(e[(i * 2 + 2) % 8], z + low);
        slope(m, c, {a, b, y, x}), slope(m, c, {b, w, y});
        slope(m, c, {x, y, tip}), slope(m, c, {y, w, tip});
    }
}
void cross_on(o3d::WritableMesh& m, V2d p, V2d d, double z, double high) {
    const Paint c = paint_of(m, {70, 66, 58});
    block(m, c, p, d, 0.06, 0.06, z - 0.3, z + high, 31);
    block(m, c, p, d, high * 0.27, 0.06, z + high * 0.6, z + high * 0.6 + 0.12);
}

// ---- walls ----
struct Wall_ {
    V2d a, u, n; // from a along u, out along n
    double l = 0;
};
Wall_ wall_at(const std::vector<V2d>& p, std::size_t i) {
    const V2d a = p[i], b = p[(i + 1) % p.size()];
    return {a, norm(b - a), right_of(norm(b - a)), len(b - a)};
}
// an upright rectangle on a wall, d out of it: from s0 to s1, z0 to z1 with a picture's u0..u1, v0 (its foot)..v1
void panel(o3d::WritableMesh& m, const Wall_& w, double s0, double s1, double z0, double z1, double d, int mat, double u0, double u1, double v0, double v1) {
    if (s1 - s0 < 0.01 || z1 - z0 < 0.01) return;
    const V2d a = w.a + w.u * s0 + w.n * d, b = w.a + w.u * s1 + w.n * d;
    face(m, {up(a, z0), up(b, z0), up(b, z1), up(a, z1)}, {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}, mat);
}
double hidden_to(const House& h, std::size_t i) { return i < h.hidden.size() ? static_cast<double>(h.hidden[i]) : 0.0; }
// a band round an outline: out over it, from z0 to z1
void ledge(o3d::WritableMesh& m, const Paint& c, const std::vector<V2d>& p, double out, double z0, double z1, bool under = true, const House* seen = nullptr) {
    const auto o = drawn_out(p, out);
    for (std::size_t i = 0; i < p.size(); ++i) {
        const std::size_t j = (i + 1) % p.size();
        if (len(p[j] - p[i]) < 0.05 || (seen && seen->base + hidden_to(*seen, i) > z0)) continue;
        plain(m, c, {up(o[i], z0), up(o[j], z0), up(o[j], z1), up(o[i], z1)});
        plain(m, c, {up(o[i], z1), up(o[j], z1), up(p[j], z1), up(p[i], z1)});
        if (under) plain(m, c, {up(p[i], z0), up(p[j], z0), up(o[j], z0), up(o[i], z0)});
    }
}
Rgb church_tone(int wall) {
    static constexpr Rgb k[4] = {{236, 233, 224}, {226, 205, 164}, {176, 169, 154}, {156, 92, 70}};
    return k[(std::clamp)(wall, 0, 3)];
}
std::string bare_church(int wall) { return "f4_iglesia_muro_" + std::to_string((std::clamp)(wall, 0, 3) + 1) + ".dds"; }

// the triangle or the slope a wall goes on with up to the roof, in a picture that repeats every 4 m
void under_roof(o3d::WritableMesh& m, const House& h, const std::vector<Slope>& f, const std::function<void(const std::vector<P3>&, const std::vector<Uv>&)>& put) {
    const double z = h.base + h.height;
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        const V2d a = h.poly[i], b = h.poly[(i + 1) % h.poly.size()];
        const auto top = peaks_of(f, a, b);
        double most = 0;
        for (const auto& q : top) most = (std::max)(most, q.z);
        if (most < 0.03) continue;
        std::vector<P3> p{up(a, z), up(b, z)};
        std::vector<Uv> uv{{0, 0}, {len(b - a) / 4, 0}};
        for (auto it = top.rbegin(); it != top.rend(); ++it)
            if (it->z > 1e-3) p.push_back(up(a + (b - a) * it->t, z + it->z)), uv.push_back({len(b - a) * it->t / 4, -it->z / 4});
        put(p, uv);
    }
}

void roof(o3d::WritableMesh& m, const House& h) {
    const double z = h.base + h.height;
    const auto& p = h.poly;
    const Cover c = cover_of(m, h);
    if (h.top == kSpire && p.size() == 4) {
        spire(m, c, p, z, h.rise);
    } else if (h.top == kDome || h.top == kOnion || ((h.top == kPyramid || h.top == kSpire) && is_round(p))) {
        std::vector<std::pair<double, double>> to;
        if (h.top == kDome)
            for (int i = 0; i <= 7; ++i) to.push_back({i == 7 ? 0.0 : std::cos(kPi_ / 2 * i / 7), h.rise * std::sin(kPi_ / 2 * i / 7)});
        else if (h.top == kOnion)
            for (const auto& [k, y] : {std::pair{1.02, 0.0}, {1.16, 0.08}, {1.24, 0.19}, {1.19, 0.30}, {0.98, 0.42}, {0.64, 0.53}, {0.34, 0.64}, {0.17, 0.76}, {0.08, 0.88}, {0.0, 1.0}}) to.push_back({k, y * h.rise});
        else to = {{1.0, 0.0}, {0.5, h.rise * 0.5}, {0.0, h.rise}};
        turned(m, c, p, z, to);
    } else if (h.top == kPyramid || h.top == kSpire) {
        V2d mid{};
        const auto q = h.piece == kChurch && h.height > 1 ? drawn_out(p, 0.25) : p;
        for (const V2d v : q) mid = mid + v * (1.0 / static_cast<double>(q.size()));
        for (std::size_t i = 0; i < q.size(); ++i) slope(m, c, {up(q[i], z), up(q[(i + 1) % q.size()], z), up(mid, z + h.rise)});
    } else {
        const auto f = slopes_of(h);
        for (const auto& bit : convex(p) ? std::vector<std::vector<V2d>>{p} : ears(p))
            for (std::size_t i = 0; i < f.size(); ++i) {
                std::vector<V2d> q = bit;
                for (std::size_t j = 0; j < f.size() && q.size() > 2; ++j)
                    if (j != i) q = cut(q, {f[j].c - f[i].c, f[j].g - f[i].g});
                if (q.size() < 3 || ring_area(q) < 0.01) continue;
                std::vector<P3> v;
                for (const V2d w : q) v.push_back(up(w, z + (std::max)(0.0, f[i].at(w))));
                slope(m, c, v);
            }
    }
}

void smooth(o3d::WritableMesh& m, const House& h) {
    const Rgb tone = h.paint.r >= 0 ? h.paint : h.wall >= 0 ? church_tone(h.wall) : h.tint.r >= 0 ? h.tint : Rgb{196, 192, 184};
    Cover c;
    c.paint = paint_of(m, tone);
    const auto& p = h.poly;
    const bool round_ = is_round(p);
    const double across_ = 2 * std::sqrt(std::fabs(ring_area(p)) / kPi_);
    if (h.top == kBall) {
        std::vector<std::pair<double, double>> to;
        for (int i = 0; i <= 10; ++i) to.push_back({i == 0 || i == 10 ? 0.0 : std::sin(kPi_ * i / 10), h.height * (0.5 - 0.5 * std::cos(kPi_ * i / 10))});
        return turned(m, c, p, h.base, to);
    }
    double top = 1;
    const double foot = h.street ? -h.deep : 0;
    if (round_ && h.street && h.height > 50 && h.height > 9 * across_) { // (every such tower is thicker at its foot)
        const std::vector<std::pair<double, double>> to{{1.5, foot}, {1.32, h.height * 0.06}, {1.14, h.height * 0.2}, {1.0, h.height * 0.45}, {top = 0.86, h.height}};
        turned(m, c, p, h.base, to);
    } else if (h.height > 0.02) {
        V2d mid{};
        for (const V2d q : p) mid = mid + q * (1.0 / static_cast<double>(p.size()));
        for (std::size_t i = 0; i < p.size(); ++i) {
            const double from = hidden_to(h, i);
            if (from >= h.height) continue;
            const V2d a = p[i], b = p[(i + 1) % p.size()];
            const double lo = h.base + (from > 0 ? from : foot), hi = h.base + h.height;
            const auto dir = [&](V2d q) { const V2d d = norm(q - mid); return P3{d.x, d.y, 0}; };
            const std::vector<P3> n{dir(a), dir(b), dir(b), dir(a)};
            plain(m, c.paint, {up(a, lo), up(b, lo), up(b, hi), up(a, hi)}, round_ ? &n : nullptr);
        }
    }
    if (h.top == kFlat) {
        auto q = p;
        if (top != 1) {
            V2d mid{};
            for (const V2d v : p) mid = mid + v * (1.0 / static_cast<double>(p.size()));
            for (V2d& v : q) v = mid + (v - mid) * top;
        }
        return flat(m, h.cover.r >= 0 ? paint_of(m, h.cover) : c.paint, q, h.base + h.height);
    }
    roof(m, h);
    if (straight(h.top))
        under_roof(m, h, slopes_of(h), [&](const std::vector<P3>& v, const std::vector<Uv>&) { plain(m, c.paint, v); });
}

// ---- churches ----
struct Shown_ { // a picture on their sheet: columns and rows of a thousand and twenty-four
    double u0, u1, v0, v1; // v0: its foot
};
constexpr Shown_ kBells{2 / 1024., 254 / 1024., 1022 / 1024., 514 / 1024.}, kDoor{258 / 1024., 510 / 1024., 1022 / 1024., 514 / 1024.}, kClock{514 / 1024., 766 / 1024., 766 / 1024., 514 / 1024.},
    kRose{514 / 1024., 766 / 1024., 1022 / 1024., 770 / 1024.}, kLancet{770 / 1024., 1022 / 1024., 1022 / 1024., 514 / 1024.};

void church(o3d::WritableMesh& m, const House& h) {
    const int w = h.wall >= 0 ? h.wall : h.paint.r >= 0 ? nearest_church(h.paint) : 0;
    const int sheet = material_of(m, church_texture(w)), wall = material_of(m, bare_church(w));
    const auto& p = h.poly;
    const double z0 = h.base, H = h.height, foot = h.street ? h.deep : 0.0;
    const TurnedBox b = box_round(p);
    const bool round_ = is_round(p), tower = !round_ && b.l < b.w * 1.6 && b.l < 16 && H > 1.7 * b.l;
    const Paint trim = paint_of(m, w == 3 ? Rgb{186, 128, 100} : w == 2 ? Rgb{198, 192, 178} : Rgb{246, 243, 236});
    const auto show = [&](const Wall_& at, const Shown_& q, double s, double wide, double lo, double tall, double out = 0.03) { panel(m, at, s - wide / 2, s + wide / 2, z0 + lo, z0 + lo + tall, out, sheet, q.u0, q.u1, q.v0, q.v1); };
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Wall_ at = wall_at(p, i);
        const double from = hidden_to(h, i);
        if (from >= H - 0.02 || at.l < 0.02) continue;
        const double lo = from > 0 ? from : 0.0, high = H - lo;
        const bool door = at.l > 2.6 && i < 31 && (h.plain_mask >> i & 1) && from <= 0 && h.street; // (a church's mask: where its door is)
        const auto bare = [&](double a, double c, double from_, double to) { panel(m, at, a, c, z0 + from_, z0 + to, 0, wall, a / 4, c / 4, -from_ / 4, -to / 4); };
        if (from <= 0 && foot > 0) bare(0, at.l, -foot, 0);
        if (tower) {
            bare(0, at.l, lo, H);
            const double wide = (std::min)(at.l * 0.62, 4.6), tall = (std::min)(wide * 1.7, H * 0.26), sill = H - tall - (std::max)(0.7, at.l * 0.16);
            if (sill > lo) show(at, kBells, at.l / 2, wide, sill, tall);
            const double face_ = (std::min)(at.l * 0.42, 3.0);
            if (sill - face_ - 1.0 > lo && H > 16 && h.street) show(at, kClock, at.l / 2, face_, sill - face_ - 0.8, face_);
            for (double z = sill - face_ - 7.5; z > (std::max)(lo, 3.0) + 1; z -= 7) show(at, kLancet, at.l / 2, (std::min)(1.5, at.l * 0.35), z, (std::min)(3.0, at.l * 0.7));
        } else if (round_) {
            bare(0, at.l, lo, H);
            if (i % 2 == 0 && high > 2.4 && at.l > 0.5) show(at, kLancet, at.l / 2, (std::min)(at.l * 0.95, high * 0.42), lo + high * 0.1, high * 0.8);
        } else if (at.l < 2.4 || high < 2.2) bare(0, at.l, lo, H);
        else { // bays as wide as they suit its height
            const double bay = (std::clamp)(high / 2.1, 2.8, 8.0);
            int n = (std::max)(1, static_cast<int>(std::lround(at.l / bay)));
            if (door && n % 2 == 0) n += at.l / (n + 1) > 2.4 ? 1 : -1; // (it has the bay in the middle to itself, under a round window)
            if (!door) panel(m, at, 0, at.l, z0 + lo, z0 + H, 0, sheet, 0, n * 0.25, 0.4985, 0.0015);
            else {
                const double each = at.l / n, x0 = at.l / 2 - each / 2, x1 = at.l / 2 + each / 2, rose = (std::min)({each * 0.62, (H - 5.4) * 0.6, 5.0});
                panel(m, at, 0, x0, z0 + lo, z0 + H, 0, sheet, 0, n / 2 * 0.25, 0.4985, 0.0015), panel(m, at, x1, at.l, z0 + lo, z0 + H, 0, sheet, 0, n / 2 * 0.25, 0.4985, 0.0015);
                bare(x0, x1, lo, H);
                if (rose > 1.2) show(at, kRose, at.l / 2, rose, 5.3 + (H - 5.4) * 0.5 - rose / 2, rose);
            }
            if (w >= 2 && !h.slim && from <= 0 && h.street && high > 4) // buttresses of stone or brick between them
                for (int k = 1; k < n; ++k) {
                    const double s = at.l * k / n, out = (std::clamp)(high * 0.09, 0.45, 1.3), hw = (std::clamp)(high * 0.03, 0.22, 0.5), stop = high * 0.8;
                    const auto P = [&](double x, double d, double z) { return up(at.a + at.u * (s + x) + at.n * d, z0 + z); };
                    const auto put = [&](const std::vector<P3>& v, double l, double t) { face(m, v, {{0, 0}, {l / 4, 0}, {l / 4, -t / 4}, {0, -t / 4}}, wall); };
                    put({P(-hw, out, -foot), P(hw, out, -foot), P(hw, out, stop - out), P(-hw, out, stop - out)}, hw * 2, stop + foot);
                    put({P(hw, out, -foot), P(hw, 0, -foot), P(hw, 0, stop), P(hw, out, stop - out)}, out, stop + foot);
                    put({P(-hw, 0, -foot), P(-hw, out, -foot), P(-hw, out, stop - out), P(-hw, 0, stop)}, out, stop + foot);
                    plain(m, trim, {P(-hw, out, stop - out), P(hw, out, stop - out), P(hw, 0, stop), P(-hw, 0, stop)});
                }
        }
        if (door)
            show(at, kDoor, at.l / 2, (std::min)({at.l * 0.7, 3.2, H * 0.5}), 0, (std::min)(5.2, H * 0.8), 0.06);
    }
    if (tower) {
        const double e = (std::clamp)(b.l * 0.045, 0.16, 0.34);
        ledge(m, trim, p, e, z0 + H - 0.45, z0 + H + (h.top == kFlat ? 0.0 : 0.02), true, &h);
        if (H > 14) ledge(m, trim, p, e * 0.7, z0 + H * 0.68, z0 + H * 0.68 + 0.28, true, &h);
        if (h.top == kFlat) { // battlements
            flat(m, paint_of(m, {120, 118, 112}), p, z0 + H);
            for (std::size_t i = 0; i < p.size(); ++i) {
                const Wall_ at = wall_at(p, i);
                const int n = (std::max)(2, static_cast<int>(at.l / 1.5));
                for (int k = 0; k < n; ++k) block(m, trim, at.a + at.u * (at.l * (k + 0.5) / n) - at.n * 0.2, at.u, at.l / n * 0.29, 0.22, z0 + H, z0 + H + 1.0, 31);
            }
            return;
        }
    } else if (h.top != kFlat && H > 2) ledge(m, trim, p, 0.16, z0 + H - 0.3, z0 + H, false, &h);
    if (h.top == kFlat) return flat(m, h.cover.r >= 0 ? paint_of(m, h.cover) : paint_of(m, {140, 140, 138}), p, z0 + H);
    roof(m, h);
    if (straight(h.top))
        under_roof(m, h, slopes_of(h), [&](const std::vector<P3>& v, const std::vector<Uv>& uv) { face(m, v, uv, wall); });
    V2d mid{};
    for (const V2d q : p) mid = mid + q * (1.0 / static_cast<double>(p.size()));
    if ((h.top == kSpire || h.top == kOnion || h.top == kPyramid || h.top == kDome) && b.l < 14 && (tower || round_)) cross_on(m, mid, b.d, z0 + H + h.rise, (std::clamp)(b.l * 0.3, 0.8, 2.2));
}

// ---- a base of glass between piers ----
Rgb pier_tone(unsigned seed) {
    static constexpr Rgb k[] = {{190, 138, 106}, {206, 202, 194}, {186, 170, 148}, {150, 152, 156}, {214, 204, 180}};
    return k[static_cast<std::size_t>(roll(seed, 1) * 4.999)];
}
void glass_base(o3d::WritableMesh& m, const House& h, Rgb pier) {
    const int glass = material_of(m, kGlassTexture);
    const Paint stone = paint_of(m, pier), pale = paint_of(m, {214, 211, 203});
    const auto& p = h.poly;
    const int n = (std::max)(1, h.floors);
    const double fh = h.height / n, z0 = h.base;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Wall_ at = wall_at(p, i);
        const double from = hidden_to(h, i);
        if (from >= h.height - 0.05 || at.l < 0.02) continue;
        if (at.l < 2.2) {
            plain(m, stone, {up(at.a, z0 - (from > 0 ? 0 : h.deep)), up(at.a + at.u * at.l, z0 - (from > 0 ? 0 : h.deep)), up(at.a + at.u * at.l, z0 + h.height), up(at.a, z0 + h.height)});
            continue;
        }
        if (from <= 0 && h.deep > 0) plain(m, stone, {up(at.a, z0 - h.deep), up(at.a + at.u * at.l, z0 - h.deep), up(at.a + at.u * at.l, z0), up(at.a, z0)});
        const int bays = (std::max)(1, static_cast<int>(std::lround(at.l / 4.2)));
        const double u0 = static_cast<int>(roll(h.seed, 20 + static_cast<unsigned>(i)) * 4) * 0.25, u1 = u0 + bays * 0.25;
        int k = static_cast<int>(from / fh); // (from the storey it is seen from)
        if (k == 0) {
            if (h.street) panel(m, at, 0, at.l, z0, z0 + fh, 0, glass, u0, u1, 0.7485, 0.5015);
            else panel(m, at, 0, at.l, z0, z0 + fh, 0, glass, u0, u1, 0.4985, 0.25);
            k = 1;
        }
        for (; k < n; k += 2) {
            const int two = (std::min)(2, n - k);
            panel(m, at, 0, at.l, z0 + fh * k, z0 + fh * (k + two), 0, glass, u0, u1, 0.4985, two == 2 ? 0.0015 : 0.25);
        }
        const double low = (std::max)(from, h.street ? (std::max)(3.4, fh * 0.92) : 0.0);
        for (int q = 0; q <= bays; q += q + 2 > bays && q < bays ? bays - q : 2) { // (every other bay, over the heads of who walks there)
            const double s = (std::clamp)(at.l * q / bays, 0.45, at.l - 0.45);
            block(m, stone, at.a + at.u * s + at.n * (h.slim ? 0.05 : 0.22), at.u, 0.42, h.slim ? 0.07 : 0.24, z0 + low, z0 + h.height, 1 | 4 | 8 | (low > 0 ? 32 : 0));
            if (bays < 2) break;
        }
    }
    if (h.street && h.height > 6 && !h.slim) ledge(m, pale, p, 0.75, z0 + (std::max)(3.4, fh * 0.92) - 0.35, z0 + (std::max)(3.4, fh * 0.92), true, &h);
    ledge(m, pale, p, h.slim ? 0.12 : 0.6, z0 + h.height - 0.75, z0 + h.height + 0.05, true, &h);
}

// a tower's, a plain flat roof's top: a parapet all round and the room its lifts end in
void roof_top(o3d::WritableMesh& m, const House& h) {
    const Rgb tone = h.paint.r >= 0 ? h.paint : h.tint.r >= 0 ? h.tint : Rgb{204, 200, 190};
    const Paint c = paint_of(m, tone);
    const auto& p = h.poly;
    const double z = h.base + h.height, wall = 0.25;
    const auto in = drawn_in(p, wall);
    if (in.size() != p.size()) return;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const std::size_t j = (i + 1) % p.size();
        plain(m, c, {up(p[i], z), up(p[j], z), up(p[j], z + 1.0), up(p[i], z + 1.0)});
        plain(m, c, {up(p[i], z + 1.0), up(p[j], z + 1.0), up(in[j], z + 1.0), up(in[i], z + 1.0)});
        plain(m, c, {up(in[j], z), up(in[i], z), up(in[i], z + 1.0), up(in[j], z + 1.0)});
    }
    const TurnedBox b = box_round(p);
    if (b.w < 9 || edge_gap(p, b.c) < 4) return;
    const double l = (std::min)(b.l * 0.17, 4.0), w = (std::min)(b.w * 0.2, 3.0);
    block(m, c, b.c, b.d, l, w, z, z + 3.4, 31);
    block(m, paint_of(m, {150, 148, 142}), b.c + b.d * (l * 0.35), b.d, l * 0.4, w * 0.6, z + 3.4, z + 5.2, 31);
}
} // namespace

// ---- pictures ----
namespace {
float grain(int x, int y, unsigned s) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float cloud(float x, float y, int px, int py, unsigned s) { // soft noise that repeats every px, py cells
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const auto w = [](int a, int p) { return ((a % p) + p) % p; };
    const float a = grain(w(x0, px), w(y0, py), s), b = grain(w(x0 + 1, px), w(y0, py), s), c = grain(w(x0, px), w(y0 + 1, py), s), d = grain(w(x0 + 1, px), w(y0 + 1, py), s);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
struct Sheet { // a picture on the way
    int w, h;
    std::vector<float> px;
    Sheet(int W, int H, Rgb c) : w(W), h(H), px(static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 3) {
        for (std::size_t i = 0; i < px.size(); i += 3) px[i] = c.r, px[i + 1] = c.g, px[i + 2] = c.b;
    }
    float* at(int x, int y) { return &px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3]; }
    void mix(int x, int y, Rgb c, float a = 1.f) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        float* p = at(x, y);
        p[0] += (c.r - p[0]) * a, p[1] += (c.g - p[1]) * a, p[2] += (c.b - p[2]) * a;
    }
    void add(int x, int y, float v) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        float* p = at(x, y);
        p[0] += v, p[1] += v, p[2] += v;
    }
    void rect(int x0, int y0, int x1, int y1, Rgb c, float a = 1.f) {
        for (int y = (std::max)(0, y0); y < (std::min)(h, y1); ++y)
            for (int x = (std::max)(0, x0); x < (std::min)(w, x1); ++x) mix(x, y, c, a);
    }
    [[nodiscard]] Image image() const {
        Image o;
        o.w = w, o.h = h, o.bgr.resize(px.size());
        for (std::size_t i = 0; i < px.size(); i += 3)
            for (std::size_t k = 0; k < 3; ++k) o.bgr[i + k] = static_cast<std::uint8_t>((std::clamp)(px[i + 2 - k], 0.f, 255.f));
        return o;
    }
};
// a church's bare wall, m texels a metre, at a place of a picture that repeats every `per` texels
Rgb wall_dot(int wall, int x, int y, float per_m, int px, int py, unsigned s) {
    const Rgb c = church_tone(wall);
    const float X = static_cast<float>(x) / per_m, Y = static_cast<float>(y) / per_m;
    const int cx = (std::max)(1, static_cast<int>(static_cast<float>(px) / per_m)), cy = (std::max)(1, static_cast<int>(static_cast<float>(py) / per_m));
    float n = (cloud(X, Y, cx, cy, s) - 0.5f) * 15.f + (cloud(X * 4, Y * 4, cx * 4, cy * 4, s + 1) - 0.5f) * 9.f + (grain(x, y, s + 2) - 0.5f) * 8.f;
    Rgb o = c;
    if (wall >= 2) { // courses: ashlar of 0.4 m, bricks of 7.7 cm (drawn twice as large: finer than the picture)
        const float high = per_m * (wall == 2 ? 0.4f : 0.125f), wide = high * (wall == 2 ? 2.f : 3.2f);
        const int row = static_cast<int>(static_cast<float>(y) / high), rows = (std::max)(1, static_cast<int>(static_cast<float>(py) / high + 0.5f));
        const float along = static_cast<float>(x) / wide + (row & 1 ? 0.5f : 0.f);
        const int cols = (std::max)(1, static_cast<int>(static_cast<float>(px) / wide + 0.5f)), col = static_cast<int>(along) % cols;
        n += (grain(col, row % rows, s + 7) - 0.5f) * (wall == 2 ? 30.f : 38.f);
        const float fy = static_cast<float>(y) - static_cast<float>(row) * high, fx = (along - std::floor(along)) * wide;
        if (fy < 1.3f || fx < 1.3f) n += wall == 2 ? -26.f : 30.f;
        if (wall == 2) o.r += (grain(col, row % rows, s + 8) - 0.5f) * 14.f;
    }
    return {o.r + n, o.g + n, o.b + n};
}
Sheet church_sheet(int wall) {
    constexpr int S = 1024, half = 512, B = 256; // four bays of 4 m by 8 over its bells, door, clock, rose and small window
    Sheet t(S, S, church_tone(wall));
    const unsigned s = 300u + static_cast<unsigned>(wall) * 17u;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) t.mix(x, y, wall_dot(wall, x, y, 64.f, S, half, s));
    const Rgb c = church_tone(wall), lite = wall == 3 ? Rgb{204, 188, 166} : wall == 2 ? Rgb{206, 200, 186} : Rgb{250, 248, 243}, dark{c.r * 0.7f, c.g * 0.7f, c.b * 0.7f};
    const bool pointed = wall >= 2;
    // is a place inside an arched opening: cx its middle, hw half its width, from its springing up; e: this much larger
    const auto inside = [&](float x, float y, float cx, float hw, float spring, float foot, float e) {
        const float dx = std::fabs(x - cx);
        if (y > foot + e) return false;
        if (y >= spring) return dx < hw + e;
        const float up_ = spring - y;
        if (!pointed) return dx * dx + up_ * up_ < (hw + e) * (hw + e);
        const float R = hw * 2 + e, q = dx + hw; // (two arcs, each struck from the other's foot)
        return q * q + up_ * up_ < R * R;
    };
    const auto window = [&](float cx, float hw, float spring, float foot, bool louvres, int frame) {
        for (int y = static_cast<int>(spring - hw * 2 - 24); y < static_cast<int>(foot + 26); ++y)
            for (int x = static_cast<int>(cx - hw - 24); x < static_cast<int>(cx + hw + 24); ++x) {
                const auto X = static_cast<float>(x) + 0.5f, Y = static_cast<float>(y) + 0.5f;
                if (!inside(X, Y, cx, hw, spring, foot, static_cast<float>(frame))) continue;
                if (!inside(X, Y, cx, hw, spring, foot, 0)) {
                    const bool lit = X < cx ? Y > spring : false;
                    t.mix(x, y, lite), t.add(x, y, (grain(x, y, s + 20) - 0.5f) * 10.f - (lit ? 14.f : 0.f));
                    continue;
                }
                if (louvres) {
                    const int k = y % 15;
                    t.mix(x, y, k < 3 ? Rgb{30, 28, 27} : k < 5 ? Rgb{124, 112, 98} : Rgb{86, 76, 66});
                } else { // leaded glass, seen from outside: dark, a little of the sky, a hint of its colours
                    const int gx = (x + y) / 11, gy = (x - y + 4096) / 11;
                    const float sky = 26.f * (cloud(X / 40, Y / 40, 64, 64, s + 30)), tint = grain(gx, gy, s + 31);
                    Rgb g{44 + sky + (tint > 0.8f ? 18.f : 0.f), 54 + sky, 66 + sky * 1.1f + (tint < 0.2f ? 18.f : 0.f)};
                    if ((x + y) % 11 == 0 || (x - y + 4096) % 11 == 0) g = {28, 30, 34};
                    if (std::fabs(X - cx) < 2.4f && hw > 20) g = {150, 144, 132};
                    if (static_cast<int>(foot - Y) % 74 < 3) g = {74, 74, 72};
                    t.mix(x, y, g);
                }
                if (inside(X, Y + 9, cx, hw, spring, foot, 0) && !inside(X, Y - 9, cx, hw, spring, foot, 0)) t.mix(x, y, {14, 14, 18}, 0.55f); // (the shade under its arch)
                if (!inside(X - 7, Y, cx, hw, spring, foot, 0)) t.mix(x, y, {14, 14, 18}, 0.4f);
            }
        t.rect(static_cast<int>(cx - hw - 14), static_cast<int>(foot), static_cast<int>(cx + hw + 14), static_cast<int>(foot) + 11, lite);
        t.rect(static_cast<int>(cx - hw - 14), static_cast<int>(foot) + 11, static_cast<int>(cx + hw + 14), static_cast<int>(foot) + 16, dark, 0.7f);
    };
    for (int b = 0; b < 4; ++b) {
        const float cx = static_cast<float>(b * B) + 128.f;
        if (wall < 2) // plaster: a flat pilaster at the edge of each bay
            for (int y = 24; y < 470; ++y)
                for (int x = b * B - 20; x < b * B + 20; ++x) {
                    const int q = (x + S) % S, d = x - b * B;
                    t.add(q, y, d > -18 && d < 18 ? 9.f : d < 0 ? 5.f : -26.f);
                }
        window(cx, 41, pointed ? 176.f : 158.f, 366, false, 11);
    }
    t.rect(0, 0, S, 20, lite), t.rect(0, 20, S, 27, dark, 0.6f);
    for (int x = 0; x < S; ++x)
        for (int y = 0; y < 20; ++y) t.add(x, y, (y % 7 < 2 ? -16.f : 0.f) + (grain(x, y, s + 9) - 0.5f) * 7.f);
    t.rect(0, 474, S, half, wall == 3 ? Rgb{150, 142, 128} : Rgb{150, 146, 138}, 0.85f), t.rect(0, 470, S, 474, lite);
    for (int x = 0; x < S; ++x)
        for (int y = 440; y < half; ++y) t.add(x, y, -13.f * static_cast<float>(y - 440) / 72.f + (grain(x / 3, y / 3, s + 10) - 0.5f) * 8.f);
    // the bells' openings: two arches side by side under a larger one
    const auto ring = [&](int x0, int y0, int x1, int y1) {
        for (int x = x0; x < x1; ++x) t.mix(x, y0, dark, 0.35f), t.mix(x, y1 - 1, dark, 0.35f);
    };
    window(76, 40, 690, 960, true, 11), window(180, 40, 690, 960, true, 11);
    for (int y = 690; y < 960; ++y)
        for (int x = 121; x < 135; ++x) t.mix(x, y, lite), t.add(x, y, x < 125 ? -20.f : x > 131 ? 10.f : 0.f);
    for (int a = 0; a < 720; ++a) { // (a small round one over the two)
        const float q = static_cast<float>(a) * 0.008727f;
        for (int k = 0; k < 26; ++k) t.mix(static_cast<int>(128 + std::cos(q) * static_cast<float>(k)), static_cast<int>(574 + std::sin(q) * static_cast<float>(k)), k > 18 ? lite : Rgb{40, 38, 38});
    }
    ring(4, 514, 252, 1020);
    { // a door of oak in its stepped arch
        const float cx = 384;
        for (int k = 3; k >= 0; --k)
            for (int y = 540; y < 1024; ++y)
                for (int x = 262; x < 506; ++x)
                    if (inside(static_cast<float>(x), static_cast<float>(y), cx, 62, 740, 1030, static_cast<float>(k * 14 + 6)))
                        t.mix(x, y, k % 2 ? lite : Rgb{lite.r * 0.82f, lite.g * 0.82f, lite.b * 0.82f}), t.add(x, y, (grain(x, y, s + 40) - 0.5f) * 8.f);
        for (int y = 600; y < 1024; ++y)
            for (int x = 318; x < 450; ++x)
                if (inside(static_cast<float>(x), static_cast<float>(y), cx, 62, 740, 1030, 0)) {
                    const int plank = (x - 322) / 15;
                    float n = (grain(plank, 1, s + 41) - 0.5f) * 20.f + (cloud(static_cast<float>(x) / 3, static_cast<float>(y) / 40, 400, 64, s + 42) - 0.5f) * 22.f;
                    if ((x - 322) % 15 == 0 || std::abs(x - 384) < 2) n -= 34;
                    t.mix(x, y, y < 742 ? Rgb{lite.r * 0.9f + n * 0.3f, lite.g * 0.9f + n * 0.3f, lite.b * 0.9f + n * 0.3f} : Rgb{92 + n, 62 + n, 40 + n});
                    if (y > 742 && (std::abs(y - 800) < 4 || std::abs(y - 960) < 4) && std::abs(x - 384) > 8) t.mix(x, y, {34, 32, 32});
                    if (y >= 736 && y < 746) t.mix(x, y, dark);
                }
    }
    const auto disc = [&](int cx, int cy, const std::function<bool(float, float, Rgb&)>& of) {
        for (int y = cy - 126; y < cy + 126; ++y)
            for (int x = cx - 126; x < cx + 126; ++x) {
                const float dx = static_cast<float>(x - cx) + 0.5f, dy = static_cast<float>(y - cy) + 0.5f;
                if (Rgb q; of(std::hypot(dx, dy), std::atan2(dx, -dy), q)) t.mix(x, y, q);
            }
    };
    disc(640, 640, [&](float r, float a, Rgb& q) { // a clock at twenty past ten: gilt strokes on black
        if (r > 116) return false;
        q = r > 106 ? Rgb{198, 160, 74} : Rgb{34, 36, 42};
        const float h = a < 0 ? a + 6.2832f : a, tick = std::fabs(std::fmod(h + 0.2618f, 0.5236f) - 0.2618f) * r;
        if (r > 80 && r < 100 && tick < 4.2f) q = {206, 170, 84};
        const auto hand = [&](float at, float l, float w) { const float d = std::fabs(std::remainder(h - at, 6.2832f)); return r < l && d < 1.2f && std::sin(d) * r < w; };
        if (hand(5.41f, 62, 5) || hand(2.09f, 92, 3.6f)) q = {214, 178, 92};
        return true;
    });
    disc(640, 896, [&](float r, float a, Rgb& q) { // a rose window: twelve petals of glass
        if (r > 120) return false;
        const float petal = std::fabs(std::remainder(a, 0.5236f)) * r;
        const bool glass = (r < 100 && r > 34 && petal < r * 0.2f) || r < 22;
        const int k = static_cast<int>((a + 3.1416f) / 0.5236f);
        q = glass ? (k % 3 == 0 ? Rgb{84, 48, 52} : k % 3 == 1 ? Rgb{44, 60, 96} : Rgb{52, 78, 70}) : Rgb{lite.r - (r > 108 ? 0.f : 22.f), lite.g - (r > 108 ? 0.f : 22.f), lite.b - (r > 108 ? 0.f : 22.f)};
        return true;
    });
    window(896, 38, 680, 950, false, 14);
    return t;
}
// A base's walls, by day or what is lit of them at night: two storeys of glass between piers over the shops
Sheet glass_sheet(bool night) {
    constexpr int S = 1024, F = 256;
    Sheet t(S, S, night ? Rgb{0, 0, 0} : Rgb{208, 204, 196});
    const auto stone = [&](int x0, int y0, int x1, int y1, Rgb c) {
        if (night) return;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) t.mix(x, y, c), t.add(x, y, (cloud(static_cast<float>(x) / 32, static_cast<float>(y) / 32, 32, 32, 501) - 0.5f) * 12.f + (grain(x, y, 502) - 0.5f) * 7.f);
    };
    stone(0, 0, S, S, {208, 204, 196});
    const auto pane = [&](int x0, int y0, int x1, int y1, int id, bool shop) {
        const float on = grain(id, shop ? 5 : 3, 511);
        const bool lit = shop ? on < 0.8f : on < 0.34f;
        const Rgb warm = on < 0.12f ? Rgb{255, 214, 150} : on < 0.24f ? Rgb{236, 236, 220} : Rgb{246, 196, 120};
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const float v = static_cast<float>(y - y0) / static_cast<float>(y1 - y0), n = cloud(static_cast<float>(x) / 22, static_cast<float>(y) / 30, 47, 35, 520u + static_cast<unsigned>(id));
                if (night) {
                    if (lit) t.mix(x, y, warm, (shop ? 0.72f : 0.6f) * (0.62f + 0.38f * n) * (v < 0.12f ? 0.75f : 1.f));
                    continue;
                }
                // the sky in the upper part, what is behind it lower down, a slanting gleam
                const float gleam = ((x + y * 2 + id * 61) % 260) < 46 ? 13.f : 0.f, g = 74.f - 30.f * v + 20.f * (n - 0.5f) + gleam;
                t.mix(x, y, {g * 0.86f, g * 1.06f, g * 1.2f});
                if (v > 0.62f && cloud(static_cast<float>(x) / 9, 3.f, 114, 8, 540u + static_cast<unsigned>(id)) > 0.55f) t.mix(x, y, {52, 50, 50}, 0.6f); // (shelves, desks)
                if (lit && !shop) t.mix(x, y, {168, 150, 116}, 0.22f);
                if (shop) t.mix(x, y, lit ? Rgb{150, 132, 104} : Rgb{60, 62, 66}, 0.42f);
            }
        if (!night && on > 0.86f) t.rect(x0, y0, x1, y0 + (y1 - y0) * 5 / 9, {198, 194, 184}, 0.8f); // (a blind)
    };
    const Rgb frame{92, 94, 98};
    for (int f = 0; f < 2; ++f)
        for (int b = 0; b < 4; ++b) { // the upper storeys: from pier to pier, four panes and a row of small ones over them
            const int x = b * F, y = f * F, id = f * 40 + b * 8;
            stone(x, y, x + F, y + 14, {222, 219, 211}), stone(x, y + 14, x + F, y + 20, {150, 146, 140});
            if (!night) t.rect(x + 20, y + 26, x + F - 20, y + 206, frame);
            for (int k = 0; k < 4; ++k) {
                const int a = x + 25 + k * 52, c = a + 48;
                pane(a, y + 31, c, y + 68, id + k, false), pane(a, y + 73, c, y + 201, id + k, false);
            }
            if (!night) t.rect(x + 20, y + 26, x + F - 20, y + 34, {20, 20, 24}, 0.45f), t.rect(x + 14, y + 206, x + F - 14, y + 214, {226, 223, 216}), t.rect(x + 14, y + 214, x + F - 14, y + 218, {140, 136, 130});
            if (!night) // (the wall below, in panels)
                for (int q = 0; q < 4; ++q) t.rect(x + 24 + q * 52, y + 224, x + 26 + q * 52, y + 250, {172, 168, 160});
        }
    static constexpr Rgb kSign[4] = {{38, 74, 112}, {150, 48, 42}, {44, 104, 76}, {196, 150, 60}};
    for (int b = 0; b < 4; ++b) { // the shops: a fascia with nothing written on it, glass to the ground, a door
        const int x = b * F, y = 512;
        stone(x, y, x + F, y + F, {186, 182, 174});
        if (!night) t.rect(x + 16, y + 22, x + F - 16, y + 62, kSign[b]), t.rect(x + 16, y + 56, x + F - 16, y + 62, {20, 20, 22}, 0.3f), t.rect(x + 16, y + 66, x + F - 16, y + 250, frame);
        else t.rect(x + 16, y + 24, x + F - 16, y + 60, {kSign[b].r * 0.8f, kSign[b].g * 0.8f, kSign[b].b * 0.8f});
        for (int k = 0; k < 3; ++k) pane(x + 21 + k * 73, y + 71, x + 89 + k * 73, y + (k == b % 3 ? 250 : 236), 200 + b * 4 + k, true);
        if (!night) {
            const int d = x + 21 + (b % 3) * 73;
            t.rect(d + 32, y + 100, d + 36, y + 250, frame), t.rect(d, y + 98, d + 68, y + 103, frame);
            t.rect(d + 26, y + 160, d + 29, y + 196, {212, 210, 204}), t.rect(d + 39, y + 160, d + 42, y + 196, {212, 210, 204});
            t.rect(x, y + 250, x + F, y + F, {108, 104, 98});
        }
    }
    return t;
}
} // namespace

bool write_volume_textures(const fs::path& dir) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    const auto make = [&](const std::string& name, const std::function<Sheet()>& draw) { // (whole or not at all)
        if (fs::exists(dir / name, ec)) return;
        const fs::path part = dir / (name + ".part");
        std::error_code e2;
        if (save_dds(part, draw().image())) fs::rename(part, dir / name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (e2) ok = false, fs::remove(part, e2);
    };
    make(kPlainTexture, [] {
        Sheet t(kPlainSide, kPlainSide, {128, 128, 128});
        for (int y = 0; y < kPlainSide; ++y)
            for (int x = 0; x < kPlainSide; ++x) {
                const Rgb c = patch_tone(y / kPatch * kPatch + x / kPatch);
                const float n = (cloud(static_cast<float>(x) / 9, static_cast<float>(y) / 14, 114, 74, 71) - 0.5f) * 11.f + (cloud(static_cast<float>(x) / 3, static_cast<float>(y) / 30, 342, 35, 72) - 0.5f) * 8.f;
                t.mix(x, y, {c.r + n, c.g + n, c.b + n});
            }
        return t;
    });
    make(kGlassTexture, [] { return glass_sheet(false); });
    make(front_night(kGlassTexture), [] { return glass_sheet(true); });
    for (int w = 0; w < 4; ++w) {
        make(church_texture(w), [w] { return church_sheet(w); });
        make(bare_church(w), [w] {
            Sheet t(256, 256, church_tone(w));
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 256; ++x) t.mix(x, y, wall_dot(w, x, y, 64.f, 256, 256, 300u + static_cast<unsigned>(w) * 17u));
            return t;
        });
    }
    return ok;
}

std::string church_texture(int wall) { return "f4_iglesia_" + std::to_string((std::clamp)(wall, 0, 3) + 1) + ".dds"; }

int nearest_church(Rgb c) { // (its hue more than its lightness)
    int best = 0;
    float least = 1e18f;
    for (int i = 0; i < 4; ++i) {
        const Rgb w = church_tone(i);
        const float a = (c.r + c.g + c.b) / 3, b = (w.r + w.g + w.b) / 3;
        const float d = std::fabs((c.r - a) - (w.r - b)) + std::fabs((c.g - a) - (w.g - b)) + std::fabs((c.b - a) - (w.b - b)) + 0.5f * std::fabs(a - b);
        if (d < least) least = d, best = i;
    }
    return best;
}

int nearest_facade(Rgb c) {
    static constexpr Rgb kWall[kFacades] = {{222, 214, 196}, {198, 186, 162}, {176, 104, 78}, {214, 212, 208}, {204, 174, 138}, {166, 162, 156}, {226, 204, 160}, {186, 196, 200}}; // (as art.cpp paints them)
    int best = 0;
    float least = 1e18f;
    for (int i = 0; i < kFacades; ++i)
        if (const float r = c.r - kWall[i].r, g = c.g - kWall[i].g, b = c.b - kWall[i].b, d = r * r + g * g + b * b; d < least) least = d, best = i;
    return best;
}

void add_volume(o3d::WritableMesh& m, const House& in) {
    House h = in;
    if (h.poly.size() < 3 || std::fabs(ring_area(h.poly)) < 0.02) return;
    if (ring_area(h.poly) < 0) std::reverse(h.poly.begin(), h.poly.end()), h.hidden.clear(), h.sides.clear();
    if (h.soffit && h.top != kBall) flat(m, paint_of(m, h.piece == kSmooth && h.paint.r >= 0 ? h.paint : Rgb{150, 148, 144}), h.poly, h.base, true);
    if (h.piece == kSmooth) return smooth(m, h);
    if (h.piece == kChurch) return church(m, h);
    if (h.piece == kBase && h.tall < 0) { // (a front of tall_fronts.hpp is drawn as such)
        glass_base(m, h, h.paint.r >= 0 ? h.paint : pier_tone(h.seed));
        if (!h.street) flat(m, paint_of(m, {150, 148, 142}), h.poly, h.base + h.height), roof_top(m, h);
        return;
    }
    // walls as add_house() makes them, under a roof of our own if it is no flat one
    House w = h;
    w.roofed = h.roofed && h.top == kFlat && !(h.piece == kBase && h.street), w.gable = h.top != kFlat || h.piece == kTower;
    if (h.paint.r >= 0) w.facade = nearest_facade(h.paint);
    if (h.cover.r >= 0 && h.top == kFlat) w.roof = nearest_roof(h.cover);
    if (w.roofed) w.gable = h.piece == kTower && w.poly.size() != 4; // (a gable of four corners is add_house()'s own roof)
    if (h.height > 0.05) add_house(m, w);
    if (!h.roofed) return;
    if (h.top == kFlat) {
        if (h.piece == kTower || (h.piece == kBase && !h.street)) roof_top(m, h);
        return;
    }
    roof(m, h);
    if (straight(h.top)) {
        static constexpr Rgb kWall[kFacades] = {{222, 214, 196}, {198, 186, 162}, {176, 104, 78}, {214, 212, 208}, {204, 174, 138}, {166, 162, 156}, {226, 204, 160}, {186, 196, 200}};
        const Paint c = paint_of(m, h.paint.r >= 0 ? h.paint : h.tint.r >= 0 ? h.tint : h.kind == Built::drawn ? kWall[(std::clamp)(w.facade, 0, kFacades - 1)] : Rgb{206, 200, 188});
        under_roof(m, h, slopes_of(h), [&](const std::vector<P3>& v, const std::vector<Uv>&) { plain(m, c, v); });
    }
}

void add_roof_garden(o3d::WritableMesh& m, const std::vector<V2d>& in, double z, const std::vector<House>& on, unsigned seed, bool planted) {
    auto ring = in;
    if (ring_area(ring) < 0) std::reverse(ring.begin(), ring.end());
    const Paint pale = paint_of(m, {214, 211, 203});
    flat(m, paint_of(m, {168, 160, 148}), ring, z);
    // its parapet, of glass and concrete, as high as a railing
    const auto lip = drawn_in(ring, 0.35);
    if (lip.size() == ring.size())
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const std::size_t j = (i + 1) % ring.size();
            plain(m, pale, {up(ring[i], z), up(ring[j], z), up(ring[j], z + 1.1), up(ring[i], z + 1.1)});
            plain(m, pale, {up(lip[j], z), up(lip[i], z), up(lip[i], z + 1.1), up(lip[j], z + 1.1)});
            plain(m, pale, {up(ring[i], z + 1.1), up(ring[j], z + 1.1), up(lip[j], z + 1.1), up(lip[i], z + 1.1)});
        }
    if (!planted) return;
    const int trim = material_of(m, kPiecesTexture);
    const TurnedBox b = box_round(ring);
    const V2d r = right_of(b.d);
    const auto room = [&](V2d p, double least) {
        return edge_gap(ring, p) > least && std::none_of(on.begin(), on.end(), [&](const House& h) { return h.base < z + 1 && edge_gap(h.poly, p) > -least; });
    };
    const auto row = [&](int band, int rows, double t) { return (band + rows - kPad - (rows - 2 * kPad) * (std::clamp)(t, 0.0, 1.0)) / kSheetRows; };
    // beds of lawn in a grid along it, each with its hedge or its shrubs
    const double side = 5.4, bed = 2.05;
    int left = 90;
    for (double y = -b.w / 2 + side / 2; y < b.w / 2 && left > 0; y += side)
        for (double x = -b.l / 2 + side / 2; x < b.l / 2 && left > 0; x += side) {
            const V2d c = b.c + b.d * x + r * y;
            if (!room(c, 0.9 + bed)) continue;
            const unsigned salt = static_cast<unsigned>(static_cast<int>((x + b.l) * 7) * 131 + static_cast<int>((y + b.w) * 7));
            const double pick = roll(seed, salt);
            if (pick < 0.14) continue; // (paved)
            --left;
            const V2d q[4] = {c - b.d * bed + r * bed, c + b.d * bed + r * bed, c + b.d * bed - r * bed, c - b.d * bed - r * bed};
            block(m, pale, c, b.d, bed, bed, z, z + 0.45, 15);
            face(m, {up(q[0], z + 0.45), up(q[1], z + 0.45), up(q[2], z + 0.45), up(q[3], z + 0.45)}, {{0, row(kLawn, 128, 0)}, {bed / 4, row(kLawn, 128, 0)}, {bed / 4, row(kLawn, 128, 1)}, {0, row(kLawn, 128, 1)}}, trim);
            const int shrubs = pick < 0.35 ? 0 : 1 + static_cast<int>(roll(seed, salt + 1) * 2.6);
            for (int k = 0; k < shrubs; ++k) { // a shrub: six sides, leaning in to a flat crown
                const double rad = 0.55 + 0.75 * roll(seed, salt + 11 + static_cast<unsigned>(k)), high = rad * (1.3 + 1.2 * roll(seed, salt + 21 + static_cast<unsigned>(k)));
                const V2d s = c + b.d * ((roll(seed, salt + 31 + static_cast<unsigned>(k)) - 0.5) * 2 * (bed - 0.7)) + r * ((roll(seed, salt + 41 + static_cast<unsigned>(k)) - 0.5) * 2 * (bed - 0.7));
                const auto at = [&](int i, double w) { return s + V2d{std::cos(i * kPi_ / 3), std::sin(i * kPi_ / 3)} * w; };
                for (int i = 0; i < 6; ++i) {
                    const V2d e0 = at(i, 1), e1 = at(i + 1, 1);
                    const V2d n0 = e0 - s, n1 = e1 - s;
                    const double v0 = row(kHedge, 128, 0.02), v1 = row(kHedge, 128, 0.62), v2 = row(kHedge, 128, 0.98), u = i * 0.12;
                    const std::vector<P3> low{{n0.x, n0.y, 0.1}, {n1.x, n1.y, 0.1}, {n1.x * 0.75, n1.y * 0.75, 0.65}, {n0.x * 0.75, n0.y * 0.75, 0.65}}, top{{n0.x * 0.75, n0.y * 0.75, 0.65}, {n1.x * 0.75, n1.y * 0.75, 0.65}, {0, 0, 1}};
                    face(m, {up(at(i, rad * 0.7), z + 0.45), up(at(i + 1, rad * 0.7), z + 0.45), up(at(i + 1, rad), z + 0.45 + high * 0.6), up(at(i, rad), z + 0.45 + high * 0.6)}, {{u, v0}, {u + 0.12, v0}, {u + 0.12, v1}, {u, v1}}, trim, &low);
                    face(m, {up(at(i, rad), z + 0.45 + high * 0.6), up(at(i + 1, rad), z + 0.45 + high * 0.6), up(s, z + 0.45 + high)}, {{u, v1}, {u + 0.12, v1}, {u + 0.06, v2}}, trim, &top);
                }
            }
        }
}

void add_pierced_house(o3d::WritableMesh& m, const House& h, const Opening& w, const Pierced& q) {
    auto ring = h.poly;
    if (ring_area(ring) < 0) std::reverse(ring.begin(), ring.end());
    const V2d r = right_of(w.d);
    const auto part_of = [&](V2d on, V2d in) { // (as arrange() cuts: what of it lies there)
        std::vector<V2d> o;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const V2d a = ring[i], b = ring[(i + 1) % ring.size()];
            const double da = dot(a - on, in), db = dot(b - on, in);
            if (da >= 0) o.push_back(a);
            if ((da >= 0) != (db >= 0)) o.push_back(a + (b - a) * (da / (da - db)));
        }
        std::vector<V2d> c;
        for (const V2d v : o)
            if (c.empty() || len(v - c.back()) > 0.05) c.push_back(v);
        while (c.size() > 1 && len(c.front() - c.back()) < 0.05) c.pop_back();
        return c;
    };
    const double top = w.ceil + 1.9, H = top - q.base;
    const int n = q.base_floors > 0 && H / q.base_floors > 3.0 && H / q.base_floors < 6.5 ? q.base_floors : (std::max)(1, static_cast<int>(std::lround(H / 4.2)));
    const double fh = H / n;
    const Rgb pier{190, 138, 106}, frame{226, 224, 216}, inside{132, 130, 126};
    const Paint white = paint_of(m, frame), dim = paint_of(m, inside);
    House part = h;
    part.piece = kBase, part.tall = -1, part.top = kFlat, part.paint = pier, part.base = q.base, part.deep = 1.5, part.street = true, part.hidden.clear(), part.sides.clear();
    // the two halves beside the way through, whole from the ground to the roof
    const auto on_cut = [&](const std::vector<V2d>& p, std::size_t i, double at) {
        return std::fabs(dot(p[i] - w.o, r) - at) < 0.06 && std::fabs(dot(p[(i + 1) % p.size()] - w.o, r) - at) < 0.06;
    };
    for (const int side : {-1, 1}) {
        const double at = side < 0 ? w.lo : w.hi;
        part.poly = part_of(w.o + r * at, r * static_cast<double>(side));
        if (part.poly.size() < 3 || ring_area(part.poly) < 2) continue;
        part.height = H, part.floors = n;
        part.hidden.assign(part.poly.size(), 0.f);
        for (std::size_t i = 0; i < part.poly.size(); ++i)
            if (on_cut(part.poly, i, at)) {
                part.hidden[i] = 1e9f;
                const V2d a = part.poly[i], b = part.poly[(i + 1) % part.poly.size()];
                plain(m, dim, {up(a, w.floor), up(b, w.floor), up(b, w.ceil), up(a, w.ceil)});
            }
        glass_base(m, part, pier);
    }
    std::vector<V2d> mid;
    {
        const auto keep = ring;
        ring = part_of(w.o + r * w.lo, r);
        mid = part_of(w.o + r * w.hi, r * -1.0);
        ring = keep;
    }
    if (mid.size() >= 3) {
        const int under = (std::max)(1, static_cast<int>((w.floor - q.base) / fh + 0.02));
        part.poly = mid, part.floors = under, part.height = (std::min)(under * fh, w.floor - q.base);
        part.hidden.assign(mid.size(), 0.f);
        for (std::size_t i = 0; i < mid.size(); ++i) {
            if (on_cut(mid, i, w.lo) || on_cut(mid, i, w.hi)) {
                part.hidden[i] = 1e9f;
                continue;
            }
            const V2d a = mid[i], b = mid[(i + 1) % mid.size()];
            plain(m, white, {up(a, q.base + part.height), up(b, q.base + part.height), up(b, w.floor), up(a, w.floor)});
            plain(m, white, {up(a, w.ceil), up(b, w.ceil), up(b, top), up(a, top)});
        }
        glass_base(m, part, pier);
        flat(m, dim, mid, w.floor), flat(m, dim, mid, w.ceil, true);
        // the lights under its ceiling, and the frame where the tracks come out of it
        double s0 = 1e18, s1 = -1e18;
        for (const V2d v : mid) s0 = (std::min)(s0, dot(v - w.o, w.d)), s1 = (std::max)(s1, dot(v - w.o, w.d));
        const Paint light = paint_of(m, {240, 234, 214});
        const double c = (w.lo + w.hi) / 2;
        for (double s = s0 + 5; s < s1 - 4; s += 7.5)
            for (const double x : {c - (w.hi - w.lo) * 0.27, c + (w.hi - w.lo) * 0.27})
                if (const V2d v = w.o + w.d * s + r * x; edge_gap(ring, v) > 2) block(m, light, v, w.d, 1.7, 0.2, w.ceil - 0.12, w.ceil, 47);
        for (const int end : {-1, 1}) {
            const V2d out = w.d * static_cast<double>(end);
            double least = 1e18, most = -1e18; // how far out the wall there is, over the frame's width
            for (int k = 0; k <= 12; ++k) {
                const V2d from = w.o + r * (w.lo - 1.3 + (w.hi - w.lo + 2.6) * k / 12);
                double at = -1e18;
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const V2d a = ring[i] - from, b = ring[(i + 1) % ring.size()] - from;
                    const double ra = dot(a, r), rb = dot(b, r);
                    if ((ra > 0) != (rb > 0)) at = (std::max)(at, dot(a + (b - a) * (ra / (ra - rb)), out));
                }
                if (at > -1e17) least = (std::min)(least, at), most = (std::max)(most, at);
            }
            if (most < -1e17 || most - least > 9) continue;
            const double deep = (most - least + 1.7) / 2, at = (least - 0.6 + most + 1.1) / 2, jamb = 1.3, foot = w.floor - 1.3, head = top + 1.3;
            const auto bar = [&](double x0, double x1, double z0, double z1, int faces) { block(m, white, w.o + out * at + r * ((x0 + x1) / 2), r, (x1 - x0) / 2, deep, z0, z1, faces); };
            bar(w.lo - jamb, w.lo + 0.03, foot, head, 63), bar(w.hi - 0.03, w.hi + jamb, foot, head, 63); // (before the tunnel's own walls)
            bar(w.lo, w.hi, w.ceil + 0.03, head, 1 | 2 | 16 | 32), bar(w.lo, w.hi, foot, w.floor - 0.03, 1 | 2 | 16 | 32);
        }
    }
    // over it the towers, back from the edge on a planted roof; where there is no room for them the outline goes on up
    std::vector<House> on;
    if (q.above > 0) {
        House t = h;
        t.piece = kTower, t.top = kFlat, t.street = false, t.deep = 0, t.roofed = true, t.gable = false, t.hidden.clear(), t.plain_mask = 0, t.tall_base = 0;
        if (t.tint.r < 0) t.tint = {188, 204, 180};
        t.paint = t.tint;
        const auto put = [&](std::vector<V2d> p, double z0, double z1, int floors) {
            t.poly = std::move(p), t.base = z0, t.height = z1 - z0, t.floors = floors, t.sides.assign(t.poly.size(), Wall::front);
            on.push_back(t);
        };
        for (auto& v : towers_on(ring, top, top + q.above * 3.0, q.above, h.seed, q.use)) put(std::move(v.p), v.z0, v.z1, v.floors);
        if (on.empty()) put(ring, top, top + q.above * 3.0, q.above);
    }
    if (on.size() == 1 && on[0].poly.size() == ring.size()) flat(m, dim, ring, top);
    else add_roof_garden(m, ring, top, on, h.seed, q.planted);
    for (const auto& t : on) add_volume(m, t);
}

} // namespace omsi::routegen
