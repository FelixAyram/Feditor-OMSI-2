#include "routegen/places.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <numbers>

namespace omsi::routegen::places {
namespace fs = std::filesystem;
namespace {

constexpr const char* kDay = "f4_lugares.dds";
constexpr const char* kNight = "f4_lugares_n.dds";
constexpr const char* kGlass = "f4_lugares_v.dds";
enum Tile { kStone, kSmooth, kBrick, kZinc, kIron, kRed, kWhite, kCement, kWindow }; // (tools/places/base.py)

struct Part {
    std::vector<o3d::Vertex> v;
    std::vector<std::uint16_t> i;
    std::uint32_t opaque = 0; // triangles; the rest are glass
};
using Kit = std::map<std::string, std::array<Part, kLevels>>;

fs::path assets() {
    static const fs::path dir = [] {
        wchar_t b[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
        if (n == 0 || n >= std::size(b)) return fs::path{};
        std::error_code ec;
        for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
            if (fs::exists(d / "assets" / "places" / "lugares.kit", ec)) return d / "assets" / "places";
            if (d == d.parent_path()) break;
        }
        return fs::path{};
    }();
    return dir;
}

const Kit& kit() {
    static const Kit all = [] {
        Kit k;
        if (assets().empty()) return k;
        std::ifstream in(assets() / "lugares.kit", std::ios::binary);
        char id[4]{};
        std::uint32_t n = 0;
        in.read(id, 4), in.read(reinterpret_cast<char*>(&n), 4);
        if (!in || std::memcmp(id, "F4K1", 4) != 0 || n > 1000) return k;
        std::map<std::string, int> level;
        while (n--) {
            char name[17]{};
            std::uint32_t c[3]{};
            in.read(name, 16), in.read(reinterpret_cast<char*>(c), 12);
            if (!in || c[0] > 65535 || c[1] > 200000 || c[2] > 200000) return Kit{};
            Part p;
            p.v.resize(c[0]), p.i.resize((static_cast<std::size_t>(c[1]) + c[2]) * 3), p.opaque = c[1];
            in.read(reinterpret_cast<char*>(p.v.data()), static_cast<std::streamsize>(p.v.size() * sizeof(o3d::Vertex)));
            in.read(reinterpret_cast<char*>(p.i.data()), static_cast<std::streamsize>(p.i.size() * 2));
            const int l = level[name]++;
            if (!in || l >= kLevels || std::any_of(p.i.begin(), p.i.end(), [&](std::uint16_t i) { return i >= p.v.size(); })) return Kit{};
            k[name][static_cast<std::size_t>(l)] = std::move(p);
        }
        return k;
    }();
    return all;
}

void begin(o3d::WritableMesh& m) {
    if (!m.materials.empty()) return;
    for (const char* t : {kDay, kGlass}) {
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = t;
        m.materials.push_back(mt);
    }
}

V2d right(V2d d) { return {d.y, -d.x}; }

bool inside(const std::vector<V2d>& r, V2d p) {
    bool in = false;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x) in = !in;
    return in;
}

// The outline along its own length: s along d, v to the right of it
struct Frame {
    V2d d{1, 0}, r{0, -1};
    std::vector<V2d> q; // the outline in s, v
    double s0 = 0, s1 = 0, v0 = 0, v1 = 0;
    [[nodiscard]] V2d at(double s, double v) const { return d * s + r * v; }
};
Frame frame_of(const std::vector<V2d>& ring) {
    Frame best;
    double most = -1;
    for (std::size_t i = 0; i < ring.size(); ++i) { // the direction most of its walls have, or are square to
        const V2d e = ring[(i + 1) % ring.size()] - ring[i];
        if (len(e) < 0.5) continue;
        const V2d d = norm(e);
        double sum = 0;
        for (std::size_t j = 0; j < ring.size(); ++j) {
            const V2d f = ring[(j + 1) % ring.size()] - ring[j];
            if (const double a = std::fabs(dot(f, d)), b = std::fabs(cross(f, d)); (std::min)(a, b) < 0.06 * (std::max)(a, b)) sum += len(f);
        }
        if (sum > most + 0.01) most = sum, best.d = d;
    }
    for (int turn = 0; turn < 2; ++turn) {
        best.r = right(best.d), best.q.clear();
        best.s0 = best.v0 = 1e9, best.s1 = best.v1 = -1e9;
        for (const V2d p : ring) {
            const V2d q{dot(p, best.d), dot(p, best.r)};
            best.q.push_back(q);
            best.s0 = (std::min)(best.s0, q.x), best.s1 = (std::max)(best.s1, q.x), best.v0 = (std::min)(best.v0, q.y), best.v1 = (std::max)(best.v1, q.y);
        }
        if (best.s1 - best.s0 >= best.v1 - best.v0) break;
        best.d = best.r;
    }
    return best;
}

// Where the line s = const is inside the outline: v from, to, from, to
std::vector<double> cut(const std::vector<V2d>& q, double s) {
    std::vector<double> v;
    for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++)
        if ((q[i].x > s) != (q[j].x > s)) v.push_back(q[j].y + (q[i].y - q[j].y) * (s - q[j].x) / (q[i].x - q[j].x));
    std::sort(v.begin(), v.end());
    return v;
}

struct Hole {
    double s0 = 1, s1 = 0, v0 = 0, v1 = 0;
};
// The outline (less a rectangle) in strips across: each four corners, s and v
template <class F> void strips(const Frame& f, const Hole& h, F&& each) {
    const auto& q = f.q;
    std::vector<double> at;
    for (const V2d p : q) at.push_back(p.x);
    if (h.s1 > h.s0) {
        at.push_back(h.s0), at.push_back(h.s1);
        for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++)
            for (const double v : {h.v0, h.v1})
                if ((q[i].y > v) != (q[j].y > v)) at.push_back(q[j].x + (q[i].x - q[j].x) * (v - q[j].y) / (q[i].y - q[j].y));
    }
    std::sort(at.begin(), at.end());
    for (std::size_t k = 0; k + 1 < at.size(); ++k) {
        const double a = at[k], b = at[k + 1];
        if (b - a < 0.02) continue;
        const auto lo = cut(q, a + (b - a) * 1e-4), hi = cut(q, b - (b - a) * 1e-4);
        if (lo.size() != hi.size()) continue;
        const bool holed = h.s1 > h.s0 && (a + b) / 2 > h.s0 && (a + b) / 2 < h.s1;
        const auto give = [&](double a0, double a1, double b0, double b1) {
            if (a1 - a0 > 0.02 || b1 - b0 > 0.02) each(V2d{a, a0}, V2d{a, a1}, V2d{b, b1}, V2d{b, b0});
        };
        for (std::size_t i = 0; i + 1 < lo.size(); i += 2) {
            if (!holed || (lo[i + 1] + hi[i + 1]) / 2 <= h.v0 || (lo[i] + hi[i]) / 2 >= h.v1) {
                give(lo[i], lo[i + 1], hi[i], hi[i + 1]);
                continue;
            }
            give(lo[i], (std::max)(lo[i], h.v0), hi[i], (std::max)(hi[i], h.v0));
            give((std::min)(lo[i + 1], h.v1), lo[i + 1], (std::min)(hi[i + 1], h.v1), hi[i + 1]);
        }
    }
}

} // namespace

double area_of(const std::vector<V2d>& ring) {
    double a = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) a += cross(ring[i], ring[(i + 1) % ring.size()]);
    return a / 2;
}

bool ready() { return !kit().empty(); }

void Model::add(const char* part, P3 at, V2d out, P3 by) {
    const auto it = kit().find(part);
    if (it == kit().end()) return;
    const V2d side = right(out);
    const bool flip = by.x * by.y * by.z < 0;
    for (int l = 0; l < kLevels; ++l) {
        const Part& p = it->second[static_cast<std::size_t>(l)];
        auto& to = m[l];
        begin(to);
        const auto first = static_cast<std::uint32_t>(to.vertices.size());
        for (o3d::Vertex v : p.v) {
            const double x = v.position[0] * by.x, y = v.position[1] * by.y, nx = v.normal[0] / by.x, ny = v.normal[1] / by.y, nz = v.normal[2] / by.z;
            const double n = (std::max)(1e-9, std::sqrt(nx * nx + ny * ny + nz * nz));
            const V2d q = side * x + out * y, w = side * (nx / n) + out * (ny / n);
            v.position[0] = static_cast<float>(at.x + q.x), v.position[1] = static_cast<float>(at.y + q.y), v.position[2] = static_cast<float>(at.z + v.position[2] * by.z);
            v.normal[0] = static_cast<float>(w.x), v.normal[1] = static_cast<float>(w.y), v.normal[2] = static_cast<float>(nz / n);
            to.vertices.push_back(v);
        }
        for (std::size_t i = 0; i + 2 < p.i.size(); i += 3)
            to.triangles.push_back({first + p.i[i], first + p.i[i + (flip ? 2 : 1)], first + p.i[i + (flip ? 1 : 2)], static_cast<std::uint16_t>(i / 3 >= p.opaque)});
    }
}

void Model::face(P3 a, P3 b, P3 c, P3 d, int tile, double every, int last_level) {
    const auto mix = [](P3 p, P3 q, double t) { return P3{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t}; };
    const auto span = [](P3 p, P3 q) { return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z)); };
    const P3 u{c.x - a.x, c.y - a.y, c.z - a.z}, w{d.x - b.x, d.y - b.y, d.z - b.z};
    P3 n{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
    const double l = span(n, {});
    if (l < 1e-6) return;
    for (int k = 0; k <= last_level; ++k) {
        const double step = every * (k == 0 ? 1 : k == 1 ? 3 : 1000);
        const int nu = (std::max)(1, static_cast<int>(std::ceil((std::max)(span(a, b), span(d, c)) / step))), nv = (std::max)(1, static_cast<int>(std::ceil((std::max)(span(a, d), span(b, c)) / step)));
        begin(m[k]);
        for (int i = 0; i < nu; ++i)
            for (int j = 0; j < nv; ++j) {
                const auto at = [&](int x, int y) { return mix(mix(a, b, static_cast<double>(x) / nu), mix(d, c, static_cast<double>(x) / nu), static_cast<double>(y) / nv); };
                const auto first = static_cast<std::uint32_t>(m[k].vertices.size());
                static constexpr int kc[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
                for (const auto& e : kc) {
                    const P3 p = at(i + e[0], j + e[1]);
                    o3d::Vertex v{};
                    v.position[0] = static_cast<float>(p.x), v.position[1] = static_cast<float>(p.y), v.position[2] = static_cast<float>(p.z);
                    v.normal[0] = static_cast<float>(n.x / l), v.normal[1] = static_cast<float>(n.y / l), v.normal[2] = static_cast<float>(n.z / l);
                    v.uv[0] = static_cast<float>((tile % 4 + 0.01 + 0.98 * e[0]) / 4), v.uv[1] = static_cast<float>((tile / 4 + 0.99 - 0.98 * e[1]) / 4);
                    m[k].vertices.push_back(v);
                }
                m[k].triangles.push_back({first, first + 1, first + 2, 0}), m[k].triangles.push_back({first, first + 2, first + 3, 0});
            }
    }
}

namespace {
// The walls all along an outline, open where a track goes through, none behind the front (`half` to either side of `door`)
void walls(Model& m, const Site& site, const std::vector<V2d>& ring, double wall, V2d door, V2d out, double half) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d a = ring[i], b = ring[(i + 1) % ring.size()];
        const double l = len(b - a);
        if (l < 0.05) continue;
        const V2d d = norm(b - a), o = right(d);
        const int n = (std::max)(1, static_cast<int>(std::lround(l / (wall * 0.5))));
        for (int k = 0; k < n; ++k) {
            const V2d c = a + d * (l * (k + 0.5) / n), p = a + d * (l * k / n), q = a + d * (l * (k + 1) / n);
            if (dot(o, out) > 0.9 && std::fabs(cross(c - door, out)) < half - l / n * 0.4 && std::fabs(dot(c - door, out)) < 4) continue;
            if (site.rail(c, 2.4) || site.rail(p, 1.8) || site.rail(q, 1.8)) {
                const double z0 = (std::min)(6.6, wall - 1);
                m.face({p.x, p.y, z0}, {q.x, q.y, z0}, {q.x, q.y, wall}, {p.x, p.y, wall}, kStone, 6);
                m.face({q.x, q.y, z0}, {p.x, p.y, z0}, {p.x, p.y, wall}, {q.x, q.y, wall}, kStone, 6);
            } else if (l / n < wall * 0.2) m.face({p.x, p.y, -2}, {q.x, q.y, -2}, {q.x, q.y, wall}, {p.x, p.y, wall}, kStone, 6);
            else m.add("muro", {c.x, c.y, 0}, o, {l / n / 6, 1, wall / 12});
        }
    }
}

// One beside its tracks, too narrow for a hall: its front in the middle of the long side on the street
bool long_station(Model& m, const Site& site, const std::vector<V2d>& ring, const Frame& f) {
    const double l = f.s1 - f.s0, w = f.v1 - f.v0;
    if (l < 30 || w < 10) return false;
    std::size_t best = 0;
    double most = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d a = ring[i], b = ring[(i + 1) % ring.size()], c = (a + b) * 0.5, o = right(norm(b - a));
        double good = len(b - a) / (1 + (std::max)(0.0, site.street(c)) * 0.03);
        for (const double q : {3.0, 8.0, 14.0})
            if (site.rail(c + o * q, 3)) good *= 0.2;
        if (good > most) most = good, best = i;
    }
    const V2d a = ring[best], b = ring[(best + 1) % ring.size()], door = (a + b) * 0.5, out = right(norm(b - a));
    if (len(b - a) < 14) return false;
    const double half = (std::min)(len(b - a) * 0.2 + 3, 15.0), high = std::clamp(site.high > 8 ? site.high : half * 1.75, 12.0, 34.0), wall = std::clamp(high * 0.5, 6.5, 14.0);
    m.add("portico", {door.x, door.y, 0}, out, {half / 24, (std::min)(half / 24, w * 0.7 / 9.5), high / 43});
    walls(m, site, ring, wall, door, out, half);
    strips(f, {}, [&](V2d p, V2d q, V2d r, V2d t) {
        const auto up = [&](V2d x) { const V2d y = f.at(x.x, x.y); return P3{y.x, y.y, wall * 0.94}; };
        m.face(up(p), up(q), up(r), up(t), kZinc, 12);
    });
    return true;
}
} // namespace

bool terminal(Model& m, const Site& site) {
    if (!ready() || site.ring.size() < 4) return false;
    auto ring = site.ring;
    if (area_of(ring) < 0) std::reverse(ring.begin(), ring.end());
    const Frame f = frame_of(ring);
    const double wide = f.v1 - f.v0;
    // the hall: the widest, longest rectangle in it that leaves something on both sides
    double hw = 0, hv = 0, h0 = 0, h1 = 0, best = 0;
    for (double w = (std::min)(21.0, wide * 0.31); w >= 7; w -= 1)
        for (double v = f.v0 + w + 2; v <= f.v1 - w - 2; v += 1) {
            double from = 1e9;
            for (double s = f.s0 + 1; s <= f.s1 + 2; s += 2) {
                const auto c = cut(f.q, s);
                bool in = false;
                for (std::size_t i = 0; i + 1 < c.size(); i += 2) in = in || (c[i] < v - w - 1.5 && c[i + 1] > v + w + 1.5);
                if (in && from > 1e8) from = s;
                if (in || from > 1e8) continue;
                const double off = std::fabs(v - (f.v0 + f.v1) / 2), good = (s - 2 - from) * w * (1 - 0.6 * off / wide); // (in its middle, if it can be)
                if (s - 2 - from > w * 1.7 && good > best) best = good, hw = w, hv = v, h0 = from, h1 = s - 2;
                from = 1e9;
            }
        }
    if (best <= 0) return long_station(m, site, ring, f);
    // its front: the end no train comes in by, or that on a street
    const auto face_at = [&](double from, int dir) { // where the building ends in the middle of the hall
        double s = from;
        while (s > f.s0 - 1 && s < f.s1 + 1 && inside(ring, f.at(s, hv))) s += dir * 0.1;
        return s;
    };
    const double e0 = face_at(h0, -1), e1 = face_at(h1, 1);
    int r0 = 0, r1 = 0;
    for (double v = hv - hw; v <= hv + hw; v += 1.5) r0 += site.rail(f.at(e0 - 4, v), 2), r1 += site.rail(f.at(e1 + 4, v), 2);
    const bool low_end = r0 != r1 ? r0 < r1 : site.street(f.at(e0, hv)) <= site.street(f.at(e1, hv));
    const double front = low_end ? e0 : e1, away = low_end ? 1 : -1; // (away: from the front into it)
    const V2d out = f.d * -away;
    const double high = std::clamp(site.high > 8 ? site.high : hw * 2.05, 16.0, 60.0), wall = std::clamp(high * 0.42, 7.0, 20.0);
    // as wide as the hall, and no wider than the wall it stands on
    double lo = hv, hi = hv;
    while (lo > f.v0 && inside(ring, f.at(front + away * 1.5, lo))) lo -= 0.25;
    while (hi < f.v1 && inside(ring, f.at(front + away * 1.5, hi))) hi += 0.25;
    const double fw = (std::min)({hw * 1.16, hv - lo, hi - hv}), kx = fw / 24, kz = high / 43, ky = std::clamp((kx + kz) / 2, 0.45, 1.0);
    m.add("portico", {f.at(front, hv).x, f.at(front, hv).y, 0}, out, {kx, ky, kz});
    walls(m, site, ring, wall, f.at(front, hv), out, fw);
    // the hall behind the front, up to the other end
    const double from = front + away * 8.5 * ky, to = low_end ? e1 : e0, deep = std::fabs(to - from);
    const Hole hole{(std::min)(from, to), (std::max)(from, to), hv - hw, hv + hw};
    const double roof = wall * 0.94, arch = (high * 0.86 - wall) / 17.4;
    strips(f, hole, [&](V2d a, V2d b, V2d c, V2d d) {
        const auto up = [&](V2d q) { const V2d p = f.at(q.x, q.y); return P3{p.x, p.y, roof}; };
        m.face(up(a), up(b), up(c), up(d), kZinc, 12); // (v goes to the right of s: against the clock from above)
    });
    const int n = (std::max)(2, static_cast<int>(std::lround(deep / 6)));
    for (int k = 0; k < n; ++k) {
        const V2d c = f.at(from + (to - from) * (k + 0.5) / n, hv);
        m.add("nave", {c.x, c.y, wall}, out, {hw / 21, deep / n / 6, arch});
    }
    for (const double end : {from, to}) {
        const V2d c = f.at(end, hv);
        m.add("telon", {c.x, c.y, wall}, out, {hw / 21, 1, arch});
    }
    for (const int e : {-1, 1}) { // its walls inside
        const V2d a = f.at((std::min)(from, to) - (away > 0 ? 6 * ky : 0), hv + e * hw), b = f.at((std::max)(from, to) + (away < 0 ? 6 * ky : 0), hv + e * hw);
        const V2d p = e > 0 ? b : a, q = e > 0 ? a : b;
        // (d to the left of r: the one at +v faces -v when it goes against d)
        m.face({p.x, p.y, -1}, {q.x, q.y, -1}, {q.x, q.y, wall}, {p.x, p.y, wall}, kSmooth, 12, 1);
        const V2d along = norm(q - p), in = right(along) * 0.05;
        for (double x = 5; x + 5 < len(q - p); x += 6) { // (windows all along)
            const V2d u = p + along * (x - 1.3) + in, w = p + along * (x + 1.3) + in;
            m.face({u.x, u.y, wall * 0.2}, {w.x, w.y, wall * 0.2}, {w.x, w.y, wall * 0.7}, {u.x, u.y, wall * 0.7}, kWindow, 40, 1);
        }
    }
    return true;
}

bool town_station(Model& m, const Site& site) {
    if (!ready() || site.ring.size() < 3) return false;
    const Frame f = frame_of(site.ring);
    const double l = f.s1 - f.s0, w = f.v1 - f.v0;
    if (l < 9 || l > 75 || w < 5 || w > 17 || std::fabs(area_of(site.ring)) < l * w * 0.72) return false;
    const double s = (f.s0 + f.s1) / 2, v = (f.v0 + f.v1) / 2;
    int side[2]{}; // on which side the tracks are, else the one away from the street
    for (double q = f.s0; q <= f.s1; q += 3)
        for (const double off : {3.0, 6.0, 10.0, 15.0, 21.0}) side[0] += site.rail(f.at(q, f.v0 - off), 2.5), side[1] += site.rail(f.at(q, f.v1 + off), 2.5);
    const bool plus = side[0] != side[1] ? side[0] > side[1] : site.street(f.at(s, f.v1)) < site.street(f.at(s, f.v0));
    const V2d out = f.r * (plus ? 1.0 : -1.0), along = right(out);
    const int n = (std::max)(3, static_cast<int>(std::lround(l / 3.6)));
    const double step = l / n, high = site.high > 5.5 ? std::clamp(site.high, 7.0, 16.0) / 9.9 : 1.0, ky = w / 9;
    const V2d mid = f.at(s, v);
    for (int k = 0; k < n; ++k) {
        const V2d c = mid + along * ((k - (n - 1) * 0.5) * step);
        const bool end = k == 0 || k == n - 1;
        m.add(end ? "pueblo_punta" : "pueblo", {c.x, c.y, 0}, out, {(k == 0 ? -1 : 1) * step / 3.6, ky, high});
        const V2d edge = c - out * (w / 2);
        if (!site.rail(edge - out * 4.4, 1.9) && !site.rail(edge - out * 2.5, 1.9) && site.street(edge - out * 3) > 0.5) m.add("pueblo_anden", {edge.x, edge.y, 0}, out, {step / 3.6, 1, 1});
    }
    if (n >= 5 && n % 2) m.add("pueblo_reloj", {mid.x, mid.y, 0}, out, {1, ky, high});
    return true;
}

bool is_bus_hall(const Tags& t) {
    const std::string& b = tag(t, "building");
    if (b.empty() || b == "no" || std::atoi(tag(t, "building:levels").c_str()) > 2 || std::atof(tag(t, "height").c_str()) > 14) return false;
    if (tag(t, "amenity") == "bus_station" || b == "bus_station") return true;
    if (b != "transportation" && b != "yes" && b != "public" && b != "civic") return false;
    std::string n = tag(t, "name");
    for (char& c : n) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    for (const char* w : {"bus station", "bus interchange", "coach station", "busbahnhof", "busstation", "gare routi", "terminal de \xC3\xB3mnibus", "terminal de omnibus", "estaci\xC3\xB3n de autobuses", "autostazione", "dworzec autobusowy", "autobusz"})
        if (n.find(w) != std::string::npos) return true;
    return false;
}

bool bus_roof(Model& m, const Site& site) {
    if (!ready() || site.ring.size() < 3) return false;
    auto ring = site.ring;
    if (area_of(ring) < 0) std::reverse(ring.begin(), ring.end());
    const Frame f = frame_of(ring);
    const double z = std::clamp(site.high > 3 ? site.high : 6.4, 4.8, 14.0), under = z - 0.9;
    strips(f, {}, [&](V2d a, V2d b, V2d c, V2d d) {
        const auto at = [&](V2d q, double h) { const V2d p = f.at(q.x, q.y); return P3{p.x, p.y, h}; };
        m.face(at(a, z - 0.1), at(b, z - 0.1), at(c, z - 0.1), at(d, z - 0.1), kZinc, 12);
        m.face(at(a, under), at(d, under), at(c, under), at(b, under), kWhite, 24);
    });
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d a = ring[i], b = ring[(i + 1) % ring.size()];
        m.face({a.x, a.y, under}, {b.x, b.y, under}, {b.x, b.y, z}, {a.x, a.y, z}, kIron, 24);
    }
    const auto edge = [&](V2d p) {
        double g = 1e9;
        for (std::size_t i = 0; i < ring.size(); ++i) g = (std::min)(g, seg_dist(p, ring[i], ring[(i + 1) % ring.size()]));
        return g;
    };
    const auto good = [&](V2d p) { return inside(ring, p) && edge(p) > 1.0 && site.street(p) > 0.6 && !site.rail(p, 2.2); };
    const double w = f.v1 - f.v0, l = f.s1 - f.s0;
    const int nv = (std::max)(1, static_cast<int>(std::lround(w / 11))), ns = (std::max)(2, static_cast<int>(std::lround(l / 11)));
    for (int i = 0; i < ns; ++i)
        for (int j = 0; j < nv; ++j) {
            const V2d c = f.at(f.s0 + (i + 0.5) * l / ns, f.v0 + (j + 0.5) * w / nv);
            for (const V2d o : {V2d{0, 0}, V2d{2, 0}, V2d{-2, 0}, V2d{0, 2}, V2d{0, -2}, V2d{4, 0}, V2d{-4, 0}, V2d{0, 4}, V2d{0, -4}}) // (beside a bay, not in it)
                if (const V2d p = c + f.d * o.x + f.r * o.y; good(p)) {
                    m.add("apoyo", {p.x, p.y, 0}, f.d, {1, 1, under / 6});
                    break;
                }
        }
    return true;
}

bool write(const fs::path& dir, const std::string& stem, Model&& model, bool solid) {
    static std::mutex mu;
    std::error_code ec;
    if (model.m[0].triangles.empty()) return false;
    fs::create_directories(dir / "model", ec), fs::create_directories(dir / "texture", ec);
    {
        std::lock_guard<std::mutex> lk(mu);
        for (const char* t : {kDay, kNight, kGlass})
            if (!fs::exists(dir / "texture" / t, ec) && !fs::copy_file(assets() / t, dir / "texture" / t, ec)) return false;
    }
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n";
    static constexpr const char* kSeen[kLevels] = {"0.25", "0.07", "0"}; // (of the picture's height)
    for (int l = 0; l < kLevels; ++l) {
        auto& m = model.m[l];
        const std::string file = stem + (l ? "_" + std::to_string(l) : std::string()) + ".o3d";
        m.z_up = true;
        const bool glass = std::any_of(m.triangles.begin(), m.triangles.end(), [](const auto& t) { return t.material == 1; });
        if (!glass) m.materials.resize(1);
        if (!o3d::write_o3d_file(dir / "model" / file, m)) return false;
        o << "[LOD]\n" << kSeen[l] << "\n\n[mesh]\n" << file << "\n\n[matl]\n" << kDay << "\n0\n\n[matl_nightmap]\n" << kNight << "\n\n";
        if (glass) o << "[matl]\n" << kGlass << "\n0\n\n[matl_alpha]\n2\n\n";
    }
    if (solid) { // (the walls alone: openOMSI lays flat faces along their diagonal, out over the street)
        o3d::WritableMesh w = model.m[2];
        w.materials.resize(1);
        std::erase_if(w.triangles, [&](const o3d::TriangleU32& t) { return t.material != 0 || std::fabs(w.vertices[t.i0].normal[2]) > 0.5f; });
        for (auto& t : w.triangles) t.material = 0;
        if (!w.triangles.empty() && o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), w)) o << "[collision_mesh]\n" << stem << "_c.o3d\n\n";
    } else o << "[nocollision]\n\n";
    o << "[fixed]\n\n";
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::places
