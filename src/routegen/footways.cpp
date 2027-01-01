#include "routegen/footways.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>

namespace omsi::routegen::walks {
using foot::Face;
using foot::Floor;
using foot::Ink;
using foot::P3;
using foot::Pen;
using foot::StepPart;

namespace {
P3 up(V2d p, double z) { return {p.x, p.y, z}; }
P3 lifted(P3 p, double z) { return {p.x, p.y, p.z + z}; }
unsigned stir(unsigned h) {
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u;
    return h ^ (h >> 15);
}
double length_of(const std::vector<V2d>& p) {
    double l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}
V2d along(const std::vector<V2d>& p, double s, V2d* d = nullptr) {
    for (std::size_t i = 1; i < p.size(); ++i) {
        const double l = len(p[i] - p[i - 1]);
        if (s <= l || i + 1 == p.size()) {
            if (d) *d = norm(p[i] - p[i - 1]);
            return p[i - 1] + (p[i] - p[i - 1]) * (l > 1e-9 ? s / l : 0.0);
        }
        s -= l;
    }
    return p.empty() ? V2d{} : p.back();
}
} // namespace

bool way_of(const OWay& w, const OsmData& d, const Frame& fr, Way& o) {
    const auto& t = w.tags;
    const std::string &h = tag(t, "highway"), &f = tag(t, "footway"), &tu = tag(t, "tunnel"), &in = tag(t, "indoor"), &br = tag(t, "bridge"), &co = tag(t, "covered");
    if (h != "footway" && h != "path" && h != "steps" && h != "pedestrian" && h != "cycleway" && h != "corridor") return false;
    if (f == "sidewalk" || f == "crossing" || tag(t, "area") == "yes" || tag(t, "conveying") == "yes") return false;
    o = {};
    o.id = w.id;
    for (const auto n : w.nodes)
        if (const auto it = d.nodes.find(n); it != d.nodes.end())
            if (const V2d p = fr.to_plane(it->second.lat, it->second.lon); o.p.empty() || len(p - o.p.back()) > 0.02) o.n.push_back(n), o.p.push_back(p);
    if (o.p.size() < 2) return false;
    o.wide = std::atof(tag(t, "width").c_str()), o.count = std::atoi(tag(t, "step_count").c_str()), o.layer = std::atoi(tag(t, "layer").c_str());
    o.steps = h == "steps";
    const auto yes = [](const std::string& v) { return !v.empty() && v != "no"; };
    o.over = yes(br), o.covered = yes(co);
    o.inside = yes(in) || h == "corridor" || tu == "building_passage" || br == "building_passage";
    o.under = (yes(tu) && tu != "building_passage") || (!o.over && o.layer < 0 && !o.inside && (!yes(co) || o.layer < 0));
    return true;
}

// ---- pavings ----
Floor floor_of(const Tags& t, const std::string& cc, unsigned seed, bool street) {
    const std::string& s = tag(t, "surface");
    const auto is = [&](std::initializer_list<const char*> v) { return std::any_of(v.begin(), v.end(), [&](const char* q) { return s == q; }); };
    if (is({"asphalt", "chipseal", "bitmac"})) return Floor::asphalt;
    if (is({"concrete", "concrete:plates", "concrete:lanes", "cement"})) return Floor::concrete;
    if (is({"sett", "cobblestone", "unhewn_cobblestone", "cobblestone:flattened"})) return Floor::setts;
    if (is({"bricks", "brick"})) return Floor::bricks;
    if (is({"wood", "metal", "metal_grid"})) return Floor::boards;
    if (is({"clay", "tennis", "tartan"})) return Floor::clay;
    if (is({"gravel", "fine_gravel", "compacted", "pebblestone", "sand", "crushed_limestone"})) return Floor::gravel;
    if (is({"ground", "dirt", "earth", "grass", "mud", "unpaved", "woodchips", "grass_paver"})) return s == "unpaved" && !street ? Floor::gravel : Floor::none;
    const auto in = [&](std::initializer_list<const char*> v) { return std::any_of(v.begin(), v.end(), [&](const char* q) { return cc == q; }); };
    const unsigned h = stir(seed) % 100;
    if (is({"paving_stones", "tiles"})) return in({"NL", "BE", "DK"}) ? Floor::bricks : h < 60 ? Floor::tiles : Floor::slabs;
    // "paved", or nothing: as they usually are
    if (street) {
        if (in({"AR", "UY"})) return h < 45 ? Floor::tiles : h < 75 ? Floor::setts : Floor::slabs;
        if (in({"NL", "BE", "DK"})) return Floor::bricks;
        if (in({"DE", "AT", "CZ", "PL", "SK", "HU", "PT", "IT", "FR", "CH"})) return h < 60 ? Floor::setts : Floor::slabs;
        return h < 60 ? Floor::slabs : Floor::tiles;
    }
    if (in({"AR", "UY"})) return s.empty() ? (h < 45 ? Floor::clay : h < 80 ? Floor::tiles : Floor::concrete) : h < 70 ? Floor::tiles : Floor::vanilla; // (ground brick, or the squares' tiles)
    if (in({"ES", "PT", "IT", "GR", "BR", "CL", "MX", "CO", "PE"})) return h < 50 && s.empty() ? Floor::gravel : Floor::tiles;
    if (in({"GB", "IE", "US", "CA", "AU", "NZ", "NO", "SE", "FI", "DK"})) return h < 75 ? Floor::asphalt : Floor::concrete;
    if (in({"CN", "JP", "KR", "TW", "HK", "SG", "VN", "TH"})) return h < 60 ? Floor::slabs : Floor::bricks;
    return s.empty() ? (h < 60 ? Floor::gravel : Floor::asphalt) : h < 50 ? Floor::asphalt : Floor::slabs;
}
double wide_of(double mapped, double usual, double lo, double hi) { return (std::clamp)(mapped > 0.4 ? mapped : usual, lo, hi); }

std::vector<Cut> cuts_of(const std::vector<V2d>& line, double step) {
    std::vector<V2d> p;
    for (const V2d q : line)
        if (p.empty() || len(q - p.back()) > 0.3) p.push_back(q);
    if (p.size() == 1 && line.size() > 1) p.push_back(line.back());
    std::vector<Cut> out;
    if (p.size() < 2 || len(p[1] - p[0]) < 1e-6) return out;
    const auto across = [&](std::size_t i) { // at a point of the line: along the middle of its bend
        const V2d a = norm(p[i == 0 ? 1 : i] - p[i == 0 ? 0 : i - 1]), b = norm(p[i + 1 < p.size() ? i + 1 : i] - p[i + 1 < p.size() ? i : i - 1]);
        const V2d m = len(a + b) < 0.2 ? a : norm(a + b);
        return right_of(m) * (1 / (std::max)(0.55, dot(m, a)));
    };
    double s = 0;
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        const V2d v = p[i + 1] - p[i], r = right_of(norm(v));
        const double l = len(v);
        const int n = (std::max)(1, static_cast<int>(std::ceil(l / step - 1e-6)));
        for (int k = 0; k < n; ++k) out.push_back({p[i] + v * (static_cast<double>(k) / n), k ? r : across(i), s + l * k / n});
        s += l;
    }
    out.push_back({p.back(), across(p.size() - 1), s});
    return out;
}

namespace {
// a strip of paving from x0 to x1 of each cut (parts of lo..hi), its texture's v0..v1 across it, in turns of the sheet's length
struct Lane {
    double a0, a1, b0, b1; // from, to: at the first cut, at the second
};
void strip(Pen& q, const Cut& a, const Cut& b, const Lane& l, Floor f, double v0, double v1, const Height& ground, double lift) {
    const auto at = [&](const Cut& c, double x) { const V2d p = c.p + c.r * x; return up(p, ground(p) + lift); };
    q.face(at(a, l.a1), at(b, l.b1), at(b, l.b0), at(a, l.a0), foot::on_floor(f, a.s, v1), foot::on_floor(f, b.s, v1), foot::on_floor(f, b.s, v0), foot::on_floor(f, a.s, v0));
}
void skirt(Pen& q, V2d a, V2d b, double za, double zb, double down, Ink i) { // seen from its right as one goes from a to b
    q.plain(up(a, za - down), up(b, zb - down), up(b, zb), up(a, za), i);
}
} // namespace

void draw_path(Pen& q, const std::vector<Cut>& c, Floor f, const Height& ground, double lift) {
    if (f == Floor::none) return;
    const auto top = [&](V2d p) { return ground(p) + lift; };
    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        const Cut &a = c[i], &b = c[i + 1];
        if (!a.ok || !b.ok) continue;
        const V2d al = a.p + a.r * a.lo, ar = a.p + a.r * a.hi, bl = b.p + b.r * b.lo, br = b.p + b.r * b.hi;
        if (b.hi - b.lo > 3.4) { // (a wide one: its border, its middle twice over, its border)
            const double e = 0.24;
            strip(q, a, b, {a.lo, a.lo + e, b.lo, b.lo + e}, f, 0, 0.1, ground, lift);
            const int n = (std::max)(1, static_cast<int>(std::lround((b.hi - b.lo) / 2.0)));
            for (int k = 0; k < n; ++k) {
                const double t0 = static_cast<double>(k) / n, t1 = static_cast<double>(k + 1) / n, wa = a.hi - a.lo - 2 * e, wb = b.hi - b.lo - 2 * e;
                strip(q, a, b, {a.lo + e + wa * t0, a.lo + e + wa * t1, b.lo + e + wb * t0, b.lo + e + wb * t1}, f, k & 1 ? 0.895 : 0.105, k & 1 ? 0.105 : 0.895, ground, lift);
            }
            strip(q, a, b, {a.hi - e, a.hi, b.hi - e, b.hi}, f, 0.9, 1, ground, lift);
        } else strip(q, a, b, {a.lo, a.hi, b.lo, b.hi}, f, 0, 1, ground, lift);
        skirt(q, ar, br, top(ar), top(br), lift + 0.10, Ink::grey), skirt(q, bl, al, top(bl), top(al), lift + 0.10, Ink::grey);
        if (i == 0 || !c[i - 1].ok) skirt(q, al, ar, top(al), top(ar), lift + 0.10, Ink::grey);
        if (i + 2 == c.size() || !c[i + 2].ok) skirt(q, br, bl, top(br), top(bl), lift + 0.10, Ink::grey);
    }
}

void draw_street(Pen& q, const std::vector<Cut>& c, Floor mid, Floor side, const Height& ground, double lift) {
    const auto top = [&](V2d p) { return ground(p) + lift; };
    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        const Cut &a = c[i], &b = c[i + 1];
        if (!a.ok || !b.ok) continue;
        const auto part = [&](double t0, double t1, Floor f, double v0, double v1, double up_) {
            strip(q, a, b, {a.lo + (a.hi - a.lo) * t0, a.lo + (a.hi - a.lo) * t1, b.lo + (b.hi - b.lo) * t0, b.lo + (b.hi - b.lo) * t1}, f, v0, v1, ground, lift + up_);
        };
        const double w = (std::min)(a.hi - a.lo, b.hi - b.lo);
        const auto fill = [&](double t0, double t1, Floor f) { // lanes of some 2 m of it
            const int n = (std::max)(1, static_cast<int>(std::lround(w * (t1 - t0) / 2.0)));
            for (int k = 0; k < n; ++k) part(t0 + (t1 - t0) * k / n, t0 + (t1 - t0) * (k + 1) / n, f, k & 1 ? 0.895 : 0.105, k & 1 ? 0.105 : 0.895, 0);
        };
        if (w < 4.5) fill(0, 1, mid);
        else {
            const double e = (std::clamp)(1.6 / w, 0.16, 0.30), g = 0.26 / w; // along the houses, the drain
            fill(0, e, side), part(e, e + g, Floor::concrete, 0.0, 0.095, 0), fill(e + g, 1 - e - g, mid), part(1 - e - g, 1 - e, Floor::concrete, 0.095, 0.0, 0), fill(1 - e, 1, side);
        }
        const V2d al = a.p + a.r * a.lo, ar = a.p + a.r * a.hi, bl = b.p + b.r * b.lo, br = b.p + b.r * b.hi;
        skirt(q, ar, br, top(ar), top(br), lift + 0.12, Ink::grey), skirt(q, bl, al, top(bl), top(al), lift + 0.12, Ink::grey);
        if (i == 0 || !c[i - 1].ok) skirt(q, al, ar, top(al), top(ar), lift + 0.12, Ink::grey);
        if (i + 2 == c.size() || !c[i + 2].ok) skirt(q, br, bl, top(br), top(bl), lift + 0.12, Ink::grey);
    }
}

std::vector<Thing> furnish(double length, double half, unsigned seed) {
    std::vector<Thing> v;
    if (length < 14 || half < 1.9) return v; // (nothing where two could not pass each other beside it)
    // those who walk there go along its middle, the houses have their doors: a row on either side between the two, in a narrow one
    // only lamps by the wall
    const bool wide = half >= 3.2;
    const double off = wide ? half - 1.65 : half - 0.45;
    int i = 0;
    for (double s = 7; s <= length - 6; s += wide ? 6.5 : 26.0, ++i) {
        const double x = ((i + static_cast<int>(seed & 1)) & 1 ? 1 : -1) * off;
        const Thing::What w = !wide || i % 4 == 1 ? Thing::lamp : i % 4 == 3 ? Thing::bench : Thing::planter;
        const double turn = w != Thing::bench ? 0 : x > 0 ? -90 : 90; // (it looks into the street)
        v.push_back({w, s, x, turn});
    }
    return v;
}
std::vector<double> bollards(double lo, double hi) {
    std::vector<double> v;
    const double a = lo + 0.45, b = hi - 0.45;
    if (b - a < 0.8) return {(lo + hi) * 0.5};
    const int n = (std::max)(1, static_cast<int>(std::ceil((b - a) / 1.55)));
    for (int i = 0; i <= n; ++i) v.push_back(a + (b - a) * i / n);
    return v;
}
void draw_bench(Pen& q, V2d p, V2d out, double z) {
    const V2d l = right_of(out);
    for (const double s : {-0.62, 0.62}) {
        q.block(p + l * s, l, 0.035, 0.24, z, z + 0.40, Ink::black, Ink::black);
        q.bar(up(p + l * s - out * 0.20, z + 0.38), up(p + l * s - out * 0.31, z + 0.84), 0.05, Ink::black);
    }
    for (const double w : {-0.155, 0.0, 0.155}) q.block(p + out * w, l, 0.85, 0.065, z + 0.40, z + 0.44, Ink::rust, Ink::rust);
    for (const double h : {0.56, 0.72}) q.block(p - out * (0.20 + 0.25 * (h - 0.4)), l, 0.85, 0.018, z + h, z + h + 0.12, Ink::rust, Ink::rust);
}
void draw_planter(Pen& q, V2d p, V2d d, double z, unsigned seed) {
    const unsigned h = stir(seed);
    const double hl = h & 1 ? 0.60 : 0.45, hw = 0.45;
    q.block(p, d, hl, hw, z - 0.1, z + 0.52, Ink::stone, Ink::stone);
    q.block(p, d, hl + 0.03, hw + 0.03, z + 0.45, z + 0.55, Ink::stone, Ink::stone);
    q.block(p, d, hl - 0.07, hw - 0.07, z + 0.545, z + 0.56, Ink::earth, Ink::earth);
    const int n = h & 1 ? 3 : 2;
    for (int i = 0; i < n; ++i) { // round shrubs
        const unsigned k = stir(h + static_cast<unsigned>(i) * 77u);
        const double r = 0.24 + 0.001 * (k % 90), zt = 0.42 + 0.002 * (k / 97 % 120);
        const V2d c = p + d * ((i - (n - 1) * 0.5) * (2 * hl - 0.5) / (std::max)(1, n - 1)) + right_of(d) * (0.0015 * (static_cast<double>(k / 7 % 100) - 50));
        q.pipe(c, r * 0.72, r, z + 0.52, z + 0.55 + zt * 0.42, 7, Ink::leaf, false), q.pipe(c, r, r * 0.42, z + 0.55 + zt * 0.42, z + 0.55 + zt, 7, Ink::leaf);
    }
}
void draw_bollard(Pen& q, V2d p, double z, bool iron) {
    if (iron) q.pipe(p, 0.075, 0.055, z - 0.1, z + 0.72, 8, Ink::black), q.pipe(p, 0.075, 0.075, z + 0.72, z + 0.76, 8, Ink::black), q.pipe(p, 0.06, 0.02, z + 0.76, z + 0.86, 8, Ink::black);
    else q.pipe(p, 0.13, 0.11, z - 0.1, z + 0.62, 8, Ink::stone, false), q.pipe(p, 0.11, 0.04, z + 0.62, z + 0.70, 8, Ink::stone);
}

// ---- under ground ----
std::vector<Mouth> mouths(const std::vector<Way>& v) {
    std::map<std::int64_t, std::vector<std::size_t>> at; // node -> the ways that begin or end there
    for (std::size_t i = 0; i < v.size(); ++i) at[v[i].n.front()].push_back(i), at[v[i].n.back()].push_back(i);
    std::vector<Mouth> out;
    std::vector<std::size_t> order(v.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return v[a].id < v[b].id; });
    const auto from = [](const Way& w, bool back) { // its points from that end on
        std::vector<V2d> p = w.p;
        if (back) std::reverse(p.begin(), p.end());
        return p;
    };
    const auto put = [&](const std::vector<V2d>& p, const Way& w, bool ramp, std::int64_t id) { // p: from the open down
        const double l = length_of(p);
        Mouth m;
        m.id = id, m.ramp = ramp, m.top = p.front();
        const V2d q = along(p, (std::min)(l, ramp ? 9.0 : 5.0));
        if (len(q - m.top) < 0.5) return;
        m.d = norm(q - m.top), m.wide = wide_of(w.wide, 2.2, 1.6, 4.2);
        if (ramp) m.run = 12.5, m.deep = 2.85;
        else {
            const double high = w.count >= 8 && w.count < 60 ? (std::clamp)(w.count * 0.165, 2.75, 3.6) : 3.0;
            m.deep = high, m.run = (std::clamp)(l, high / 0.165 * 0.28 + 0.9, 9.0);
        }
        for (const auto& o : out)
            if (len(o.top - m.top) < 2.0) return; // (two flights side by side)
        out.push_back(m);
    };
    for (const std::size_t i : order) {
        const Way& w = v[i];
        if (!w.under || w.inside) continue;
        for (const bool back : {false, true}) {
            const auto n = back ? w.n.back() : w.n.front();
            bool on = false, stairs = false;
            for (const std::size_t j : at[n]) {
                const Way& o = v[j];
                if (j == i) continue;
                if (o.under) on = true; // (it goes on under ground)
                else if (o.steps && !o.inside && !o.over) stairs = true, put(from(o, o.n.back() != n), o, false, o.id);
            }
            if (!on && !stairs) put(from(w, back), w, !w.steps, w.id * 2 + back);
        }
    }
    return out;
}
bool entrance(const Tags& t) {
    const std::string& r = tag(t, "railway");
    return r == "subway_entrance" || (r == "train_station_entrance" && tag(t, "subway") == "yes");
}
bool leads_to(const Mouth& m, const std::vector<V2d>& entrances) {
    return std::any_of(entrances.begin(), entrances.end(), [&](V2d p) { // (it is mapped at the top of the stairs, or at their foot)
        const double s = (std::clamp)(dot(p - m.top, m.d), 0.0, m.run);
        return len(p - (m.top + m.d * s)) < 4;
    });
}
std::vector<V2d> corners(const Mouth& m, double more) {
    const V2d r = right_of(m.d) * (m.wide * 0.5 + more), e = m.top + m.d * (m.run + more);
    return {m.top + r, e + r, e - r, m.top - r};
}

void draw_mouth(Pen& q, const Mouth& m, const MouthLook& l, const Height& ground, bool open) {
    const double hw = m.wide * 0.5, L = m.run, z = ground(m.top) + 0.05;
    const V2d r = right_of(m.d);
    const auto at = [&](double s, double x, double h) { return up(m.top + m.d * s + r * x, h); };
    const auto low = [&](double s, double x) { return (std::min)(z, ground(m.top + m.d * s + r * x)) - 0.35; };
    // the paving before it
    {
        const double x = hw + kWall + 0.15, s = 1.5;
        q.face(at(-s, x, z), at(0, x, z), at(0, -x, z), at(-s, -x, z), foot::on_floor(l.floor, 0, 0.9), foot::on_floor(l.floor, s, 0.9), foot::on_floor(l.floor, s, 0.1), foot::on_floor(l.floor, 0, 0.1));
        q.plain(at(-s, -x, low(-s, -x)), at(-s, x, low(-s, x)), at(-s, x, z), at(-s, -x, z), Ink::grey);
        q.plain(at(-s, x, low(-s, x)), at(0, x, low(0, x)), at(0, x, z), at(-s, x, z), Ink::grey), q.plain(at(0, -x, low(0, -x)), at(-s, -x, low(-s, -x)), at(-s, -x, z), at(0, -x, z), Ink::grey);
        for (int i = 0; i < 2; ++i) q.plain(at(-0.42 + 0.2 * i, hw, z + 0.006), at(-0.30 + 0.2 * i, hw, z + 0.006), at(-0.30 + 0.2 * i, -hw, z + 0.006), at(-0.42 + 0.2 * i, -hw, z + 0.006), Ink::yellow); // (felt with a stick)
    }
    const auto wall = [&](double s0, double s1, double x, double top, bool sheet_) { // along it, at x its inner face: from under the ground up to `top`
        const double o = x > 0 ? x + kWall : x - kWall, b0 = low(s0, o), b1 = low(s1, o);
        const V2d e = r * (x > 0 ? 1.0 : -1.0);
        (void)e;
        const auto tiled = [&](P3 a, P3 b, P3 c, P3 d, double u) { sheet_ ? q.face(a, b, c, d, foot::on_tiles(0, 1), foot::on_tiles(u, 1), foot::on_tiles(u, 0), foot::on_tiles(0, 0)) : q.plain(a, b, c, d, Ink::stone); };
        if (x > 0) {
            tiled(at(s0, o, b0), at(s1, o, b1), at(s1, o, top), at(s0, o, top), s1 - s0);           // outside
            tiled(at(s1, x, z), at(s0, x, z), at(s0, x, top), at(s1, x, top), s1 - s0);             // inside
            q.plain(at(s0, o, top), at(s1, o, top), at(s1, x, top), at(s0, x, top), Ink::grey);     // on top
            q.plain(at(s0, x, z - 0.1), at(s0, o, b0), at(s0, o, top), at(s0, x, top), Ink::stone); // its end
        } else {
            tiled(at(s1, o, b1), at(s0, o, b0), at(s0, o, top), at(s1, o, top), s1 - s0);
            tiled(at(s0, x, z), at(s1, x, z), at(s1, x, top), at(s0, x, top), s1 - s0);
            q.plain(at(s1, o, top), at(s0, o, top), at(s0, x, top), at(s1, x, top), Ink::grey);
            q.plain(at(s0, o, b0), at(s0, x, z - 0.1), at(s0, x, top), at(s0, o, top), Ink::stone);
        }
    };
    const auto back = [&](double top, double foot_in, bool sheet_) { // the wall at its far end
        const double x = hw + kWall, e = L + kWall, b0 = low(e, -x), b1 = low(e, x);
        const auto tiled = [&](P3 a, P3 b, P3 c, P3 d) { sheet_ ? q.face(a, b, c, d, foot::on_tiles(0, 1), foot::on_tiles(2 * x, 1), foot::on_tiles(2 * x, 0), foot::on_tiles(0, 0)) : q.plain(a, b, c, d, Ink::stone); };
        tiled(at(e, x, b1), at(e, -x, b0), at(e, -x, top), at(e, x, top));
        q.face(at(L, -hw, foot_in), at(L, hw, foot_in), at(L, hw, top), at(L, -hw, top), foot::on_tiles(0, 0.6), foot::on_tiles(m.wide, 0.6), foot::on_tiles(m.wide, 0.05), foot::on_tiles(0, 0.05));
        q.plain(at(L, -x, top), at(L, x, top), at(e, x, top), at(e, -x, top), Ink::grey);
        for (const double s : {-1.0, 1.0}) // the corners' own ends
            if (s > 0) q.plain(at(L, x, b1), at(e, x, b1), at(e, x, top), at(L, x, top), Ink::stone);
            else q.plain(at(e, -x, b0), at(L, -x, b0), at(L, -x, top), at(e, -x, top), Ink::stone);
    };
    const int steps = m.ramp ? 0 : (std::max)(6, static_cast<int>(std::lround(m.deep / 0.165)));
    const double going = steps ? (L - 0.9) / steps : 0;
    double roof = 0;
    if (open) {
        const double floor = z - m.deep, lintel = floor + 2.25;
        // the way down: each step darker than the one above it, the last ones hardly seen
        const auto dark = [&](double t) { return (std::clamp)((t - 0.25) * 0.55, 0.0, 0.4); };
        for (int i = 0; i < steps; ++i) {
            const double s0 = going * i, s1 = i + 1 == steps ? L : going * (i + 1), h1 = z - m.deep * (i + 1) / steps, h0 = z - m.deep * i / steps, t = static_cast<double>(i) / steps;
            if (t < 0.25) {
                q.face(at(s0, hw, h1), at(s1, hw, h1), at(s1, -hw, h1), at(s0, -hw, h1), foot::on_step(StepPart::tread, 0, 0.9), foot::on_step(StepPart::tread, 0, 0.0), foot::on_step(StepPart::tread, m.wide, 0.0), foot::on_step(StepPart::tread, m.wide, 0.9));
            } else {
                const double g = (std::max)(s0, s1 - 0.06);
                q.face(at(s0, hw, h1), at(g, hw, h1), at(g, -hw, h1), at(s0, -hw, h1), foot::on_shade(0, dark(t)), foot::on_shade(0, dark(t) + 0.02), foot::on_shade(m.wide, dark(t) + 0.02), foot::on_shade(m.wide, dark(t)));
                q.face(at(g, hw, h1), at(s1, hw, h1), at(s1, -hw, h1), at(g, -hw, h1), foot::on_shade(0, dark(t) * 0.4), foot::on_shade(0, dark(t) * 0.4), foot::on_shade(m.wide, dark(t) * 0.4), foot::on_shade(m.wide, dark(t) * 0.4)); // (its worn edge)
            }
            q.face(at(s0, hw, h1), at(s0, -hw, h1), at(s0, -hw, h0), at(s0, hw, h0), foot::on_shade(0, 0.45), foot::on_shade(m.wide, 0.45), foot::on_shade(m.wide, 0.35), foot::on_shade(0, 0.35)); // (the risers are seen from below only)
        }
        if (m.ramp)
            for (int i = 0; i < 6; ++i) {
                const double s0 = L * i / 6, s1 = L * (i + 1) / 6, h0 = z - m.deep * i / 6, h1 = z - m.deep * (i + 1) / 6, d0 = 0.5 * i / 6, d1 = 0.5 * (i + 1) / 6;
                q.face(at(s0, hw, h0), at(s1, hw, h1), at(s1, -hw, h1), at(s0, -hw, h0), foot::on_shade(0, d0), foot::on_shade(0, d1), foot::on_shade(m.wide, d1), foot::on_shade(m.wide, d0));
            }
        // its sides, tiled down to its floor
        const int n = (std::max)(2, static_cast<int>(std::ceil(L / 2)));
        for (int i = 0; i < n; ++i) {
            const double s0 = L * i / n, s1 = L * (i + 1) / n;
            q.face(at(s1, hw, floor), at(s0, hw, floor), at(s0, hw, z), at(s1, hw, z), foot::on_tiles(s1, 1), foot::on_tiles(s0, 1), foot::on_tiles(s0, 0.06), foot::on_tiles(s1, 0.06));
            q.face(at(s0, -hw, floor), at(s1, -hw, floor), at(s1, -hw, z), at(s0, -hw, z), foot::on_tiles(s0, 1), foot::on_tiles(s1, 1), foot::on_tiles(s1, 0.06), foot::on_tiles(s0, 0.06));
        }
        // the passage it goes on into: 4 m of it, into the dark
        const double e = L + 4.0;
        const auto into = [&](P3 a, P3 b, P3 c, P3 d, double wide) { q.face(a, b, c, d, foot::on_shade(0, 0.30), foot::on_shade(0, 1), foot::on_shade(wide, 1), foot::on_shade(wide, 0.30)); }; // a, d at its mouth
        into(at(L, hw, floor), at(e, hw, floor), at(e, -hw, floor), at(L, -hw, floor), m.wide);
        into(at(L, hw, lintel), at(e, hw, lintel), at(e, hw, floor), at(L, hw, floor), 2.2);
        into(at(L, -hw, floor), at(e, -hw, floor), at(e, -hw, lintel), at(L, -hw, lintel), 2.2);
        into(at(L, -hw, lintel), at(e, -hw, lintel), at(e, hw, lintel), at(L, hw, lintel), m.wide);
        q.plain(at(e, -hw, floor), at(e, hw, floor), at(e, hw, lintel), at(e, -hw, lintel), Ink::night);
        // round it: a low wall with a railing on it
        const double top = z + 0.38;
        wall(0, L, hw, top, false), wall(0, L, -hw, top, false), back(top, lintel, false);
        const double x = hw + kWall * 0.5;
        q.rail(at(0.05, x, top), at(L + kWall * 0.5, x, top), 0.70, false, 0), q.rail(at(0.05, -x, top), at(L + kWall * 0.5, -x, top), 0.70, false, 0), q.rail(at(L + kWall * 0.5, -x, top), at(L + kWall * 0.5, x, top), 0.70, false, 0);
        for (const double s : {-1.0, 1.0}) { // the hand rails down its sides
            const double y = s * (hw - 0.07);
            q.bar(at(0.1, y, z + 0.86), at(steps ? going * steps : L, y, floor + 0.9), 0.045, Ink::galva);
        }
        if (l.roof) roof = z + 2.55;
    } else { // a small house over it: tiles to the shoulder, glass above, dark inside
        const double sill = z + 1.05, high = z + 2.35, l_ = (std::min)(L, 4.6);
        const auto side = [&](double x) {
            wall(0, l_, x, sill, true);
            const double o = x > 0 ? x + kWall * 0.5 : x - kWall * 0.5;
            const int n = 3;
            for (int i = 0; i < n; ++i) {
                const double s0 = l_ * i / n + 0.04, s1 = l_ * (i + 1) / n - 0.04;
                q.plain(at(x > 0 ? s0 : s1, o + (x > 0 ? 0.01 : -0.01), sill), at(x > 0 ? s1 : s0, o + (x > 0 ? 0.01 : -0.01), sill), at(x > 0 ? s1 : s0, o + (x > 0 ? 0.01 : -0.01), high), at(x > 0 ? s0 : s1, o + (x > 0 ? 0.01 : -0.01), high), Ink::glass);
                const double t = static_cast<double>(i) / n;
                q.face(at(x > 0 ? s1 : s0, o, sill), at(x > 0 ? s0 : s1, o, sill), at(x > 0 ? s0 : s1, o, high), at(x > 0 ? s1 : s0, o, high), foot::on_shade(0, 0.25 + 0.4 * t), foot::on_shade(1.4, 0.25 + 0.4 * t), foot::on_shade(1.4, 0.2 + 0.4 * t), foot::on_shade(0, 0.2 + 0.4 * t));
            }
            for (int i = 0; i <= n; ++i) q.bar(at(l_ * i / n, o, sill), at(l_ * i / n, o, high), 0.07, Ink::dark);
        };
        side(hw), side(-hw);
        const double x = hw + kWall, e = l_ + kWall, b0 = low(e, -x), b1 = low(e, x);
        q.face(at(e, x, b1), at(e, -x, b0), at(e, -x, high), at(e, x, high), foot::on_tiles(0, 1), foot::on_tiles(2 * x, 1), foot::on_tiles(2 * x, 0), foot::on_tiles(0, 0));
        q.plain(at(l_, -hw, z), at(l_, hw, z), at(l_, hw, high), at(l_, -hw, high), Ink::night);
        for (int i = 0; i < 9; ++i) { // the first steps, as they look from its door: each darker, and nearer to the next
            const double s0 = l_ * (1 - std::pow(0.80, i)) * 1.0, s1 = i == 8 ? l_ : l_ * (1 - std::pow(0.80, i + 1)), d = 0.10 * i, g = s1 - (s1 - s0) * 0.16;
            q.face(at(s0, hw, z + 0.004), at(g, hw, z + 0.004), at(g, -hw, z + 0.004), at(s0, -hw, z + 0.004), foot::on_shade(0, d), foot::on_shade(0, d + 0.04), foot::on_shade(m.wide, d + 0.04), foot::on_shade(m.wide, d));
            q.plain(at(g, hw, z + 0.004), at(s1, hw, z + 0.004), at(s1, -hw, z + 0.004), at(g, -hw, z + 0.004), Ink::night);
        }
        roof = high;
    }
    if (roof > 0) { // a sheet over it, rising to the front
        const double x = hw + kWall + 0.30, s0 = -0.95, s1 = (open ? L : (std::min)(L, 4.6)) + 0.35, h0 = roof + (open ? 0.42 : 0.16), h1 = roof;
        if (open)
            for (const double s : {0.06, L * 0.5, L + kWall * 0.5})
                for (const double y : {-hw - kWall * 0.5, hw + kWall * 0.5}) q.bar(at(s, y, z + 0.38), at(s, y, h0 + (h1 - h0) * (s - s0) / (s1 - s0)), 0.09, Ink::green);
        q.face(at(s0, x, h0 + 0.05), at(s1, x, h1 + 0.05), at(s1, -x, h1 + 0.05), at(s0, -x, h0 + 0.05), foot::on_sheet(0, 0), foot::on_sheet(0, 1), foot::on_sheet(2 * x, 1), foot::on_sheet(2 * x, 0));
        q.face(at(s1, x, h1 - 0.03), at(s0, x, h0 - 0.03), at(s0, -x, h0 - 0.03), at(s1, -x, h1 - 0.03), foot::on_sheet(0, 1), foot::on_sheet(0, 0), foot::on_sheet(2 * x, 0), foot::on_sheet(2 * x, 1));
        q.plain(at(s0, -x, h0 - 0.14), at(s0, x, h0 - 0.14), at(s0, x, h0 + 0.05), at(s0, -x, h0 + 0.05), Ink::green), q.plain(at(s1, x, h1 - 0.10), at(s1, -x, h1 - 0.10), at(s1, -x, h1 + 0.05), at(s1, x, h1 + 0.05), Ink::green);
        q.plain(at(s0, x, h0 - 0.10), at(s1, x, h1 - 0.10), at(s1, x, h1 + 0.05), at(s0, x, h0 + 0.05), Ink::green), q.plain(at(s1, -x, h1 - 0.10), at(s0, -x, h0 - 0.10), at(s0, -x, h0 + 0.05), at(s1, -x, h1 + 0.05), Ink::green);
        q.sign(at(s0 - 0.03, 0, h0 + 0.32), m.d * -1.0, 0.62, 0.62, Face::down, 4);
    } else if (l.sign) {
        const V2d p = m.top + r * (l.sign * (hw + kWall + 0.28)) - m.d * 0.25;
        const double g = ground(p);
        q.pipe(p, 0.03, 0.03, g - 0.3, g + 2.75, 6, Ink::galva);
        q.sign(up(p - m.d * 0.045, g + 2.42), m.d * -1.0, 0.58, 0.58, Face::down, 4);
    }
}

// ---- stairs ----
bool plan_flight(const std::vector<double>& ground, double step, int count, std::vector<Tread>& out) {
    out.clear();
    const std::size_t n = ground.size();
    if (n < 3 || step <= 0) return false;
    const double L = step * static_cast<double>(n - 1), za = ground.front(), H = ground.back() - za;
    if (H < 0.35 || H > L * 0.95) return false; // (no stairs; or a cliff the ground does not know better)
    std::vector<double> h = ground; // only upwards
    for (std::size_t i = 1; i < n; ++i) h[i] = (std::clamp)(h[i], h[i - 1], za + H);
    const auto height = [&](double s) {
        const double x = (std::clamp)(s / step, 0.0, static_cast<double>(n - 1) - 1e-9);
        const auto i = static_cast<std::size_t>(x);
        return h[i] + (h[i + 1] - h[i]) * (x - static_cast<double>(i));
    };
    // each riser where the ground comes up to the tread before it: a tread is never under the grass. Where that is steeper than
    // steps can be they begin earlier, at the foot. How deep the grass lies on the worst of them
    const auto lay = [&](int k, double going, std::vector<Tread>& o) {
        o.clear();
        const double rise = H / k;
        going = (std::min)(going, L / k * 0.98);
        std::vector<double> at(static_cast<std::size_t>(k));
        std::size_t j = 0;
        for (int i = 0; i < k; ++i) {
            const double z = za + (i - 0.05) * rise;
            while (j + 1 < n && h[j + 1] < z) ++j;
            double s = i ? step * static_cast<double>(j) : 0.0;
            if (i && j + 1 < n && h[j + 1] > h[j]) s += step * (std::clamp)((z - h[j]) / (h[j + 1] - h[j]), 0.0, 1.0);
            at[static_cast<std::size_t>(i)] = s;
        }
        at.back() = (std::min)(at.back(), L - going);
        for (std::size_t i = at.size() - 1; i-- > 0;) at[i] = (std::min)(at[i], at[i + 1] - going);
        at.front() = (std::max)(at.front(), 0.0);
        for (std::size_t i = 1; i < at.size(); ++i) at[i] = (std::max)(at[i], at[i - 1] + going);
        double under = 0;
        for (int i = 0; i < k; ++i) {
            if (i) o.back().s1 = at[static_cast<std::size_t>(i)];
            o.push_back({at[static_cast<std::size_t>(i)], L, za + (i + 1) * rise});
        }
        for (const Tread& t : o) under = (std::max)(under, height(t.s1) - t.z);
        return under;
    };
    // easy steps first; the steeper ones only where the slope asks for them
    constexpr double kGo[][2] = {{0.16, 0.32}, {0.16, 0.285}, {0.17, 0.27}, {0.18, 0.255}, {0.195, 0.25}, {0.21, 0.245}, {0.23, 0.24}};
    std::vector<Tread> one;
    double least = 1e9;
    for (const auto& [rise, going] : kGo) {
        int k = (std::max)(2, static_cast<int>(std::lround(H / rise)));
        if (count >= 2 && H / count > 0.09 && H / count < 0.24) k = count;
        if (k * 0.24 > L) continue;
        if (const double under = lay(k, going, one); under < least - 0.01) least = under, out = one;
        if (least < 0.02) break;
    }
    if (least > 0.20) out.clear(); // (steeper than any stairs: the grass would lie on them)
    return !out.empty();
}

void draw_flight(Pen& q, const std::vector<V2d>& line, double wide, const std::vector<Tread>& t, const Height& ground, bool rails) {
    if (t.empty() || line.size() < 2) return;
    const double hw = wide * 0.5, rise = t.size() > 1 ? t[1].z - t[0].z : 0.16;
    const auto at = [&](double s, double x, double z) {
        V2d d;
        const V2d p = along(line, s, &d);
        return up(p + right_of(d) * x, z);
    };
    for (const Tread& k : t) {
        const double u = 0.37 * std::fmod(k.z * 31.0, 7.0);
        q.face(at(k.s0, -hw, k.z - rise - 0.02), at(k.s0, hw, k.z - rise - 0.02), at(k.s0, hw, k.z), at(k.s0, -hw, k.z), foot::on_step(StepPart::riser, u, 0), foot::on_step(StepPart::riser, u + wide, 0), foot::on_step(StepPart::riser, u + wide, 1), foot::on_step(StepPart::riser, u, 1));
        const int n = (std::max)(1, static_cast<int>(std::ceil((k.s1 - k.s0) / 2.5)));
        for (int i = 0; i < n; ++i) {
            const double a = k.s0 + (k.s1 - k.s0) * i / n, b = k.s0 + (k.s1 - k.s0) * (i + 1) / n, v0 = i ? 0.35 : 0.0, v1 = n > 1 ? 0.6 : 0.95;
            q.face(at(a, hw, k.z), at(b, hw, k.z), at(b, -hw, k.z), at(a, -hw, k.z), foot::on_step(StepPart::tread, u + wide, v0), foot::on_step(StepPart::tread, u + wide, v1), foot::on_step(StepPart::tread, u, v1), foot::on_step(StepPart::tread, u, v0));
        }
    }
    // cheeks along both sides, from under the ground up over the steps, and a railing on each
    const double L = t.back().s1;
    std::vector<std::pair<double, double>> edge{{0, t.front().z - rise + 0.12}}; // s, its top
    for (const Tread& k : t)
        if (edge.back().first + 1.6 < k.s0 || &k == &t.back()) edge.push_back({k.s0, k.z + 0.10});
    edge.push_back({L, t.back().z + 0.10});
    for (const double side : {-1.0, 1.0}) {
        const double x0 = side * hw, x1 = side * (hw + 0.18);
        double run = 0;
        for (std::size_t i = 0; i + 1 < edge.size(); ++i) {
            const auto [sa, za] = edge[i];
            const auto [sb, zb] = edge[i + 1];
            if (sb - sa < 0.02) continue;
            const auto deep = [&](double s, double z) { const P3 p = at(s, x1, z); return (std::min)(ground({p.x, p.y}), z) - 0.35; };
            const P3 a0 = at(sa, x0, za), a1 = at(sa, x1, za), b0 = at(sb, x0, zb), b1 = at(sb, x1, zb);
            const P3 a2 = at(sa, x1, deep(sa, za)), b2 = at(sb, x1, deep(sb, zb)), a3 = at(sa, x0, za - 0.55), b3 = at(sb, x0, zb - 0.55);
            if (side > 0) q.plain(a1, b1, b0, a0, Ink::stone), q.plain(a2, b2, b1, a1, Ink::stone), q.plain(b3, a3, a0, b0, Ink::stone);
            else q.plain(b1, a1, a0, b0, Ink::stone), q.plain(b2, a2, a1, b1, Ink::stone), q.plain(a3, b3, b0, a0, Ink::stone);
            if (i == 0) side > 0 ? q.plain(a3, a2, a1, a0, Ink::stone) : q.plain(a2, a3, a0, a1, Ink::stone);
            if (rails) {
                const double x = side * (hw + 0.09);
                q.bar(at(sa, x, za + 0.82), at(sb, x, zb + 0.82), 0.05, Ink::black), q.bar(at(sa, x, za + 0.45), at(sb, x, zb + 0.45), 0.03, Ink::black);
                q.bar(at(sa, x, za), at(sa, x, za + 0.82), 0.045, Ink::black);
                if (i + 2 == edge.size()) q.bar(at(sb, x, zb), at(sb, x, zb + 0.82), 0.045, Ink::black);
            }
            run += sb - sa;
        }
        const P3 e0 = at(L, x0, t.back().z + 0.10), e1 = at(L, x1, t.back().z + 0.10);
        const double g = (std::min)(ground({e1.x, e1.y}), t.back().z) - 0.35;
        side > 0 ? q.plain({e1.x, e1.y, g}, {e0.x, e0.y, g}, e0, e1, Ink::stone) : q.plain({e0.x, e0.y, g}, {e1.x, e1.y, g}, e1, e0, Ink::stone);
    }
}

// ---- over a street ----
std::vector<Span> spans(const std::vector<Way>& v) {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].over && !v[i].inside && !v[i].steps) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return v[a].id < v[b].id; });
    std::map<std::int64_t, std::vector<std::size_t>> at, any; // the decks' ends, every way's
    for (const std::size_t i : order) at[v[i].n.front()].push_back(i), at[v[i].n.back()].push_back(i);
    for (std::size_t i = 0; i < v.size(); ++i) any[v[i].n.front()].push_back(i), any[v[i].n.back()].push_back(i);
    std::set<std::size_t> done;
    std::vector<Span> out;
    for (const std::size_t i : order) {
        if (!done.insert(i).second) continue;
        Span s;
        s.id = v[i].id, s.p = v[i].p, s.covered = v[i].covered, s.wide = v[i].wide;
        std::int64_t end[2] = {v[i].n.front(), v[i].n.back()};
        for (const int side : {0, 1})
            for (bool more = true; more;) {
                more = false;
                const auto& q = at[end[side]];
                if (q.size() != 2) break; // (where three meet each is a deck of its own)
                for (const std::size_t j : q)
                    if (!done.count(j)) {
                        const Way& o = v[j];
                        std::vector<V2d> p = o.p;
                        const bool turned = side ? o.n.back() == end[1] : o.n.front() == end[0];
                        if (turned) std::reverse(p.begin(), p.end());
                        end[side] = end[side] == o.n.back() ? o.n.front() : o.n.back();
                        if (side) s.p.insert(s.p.end(), p.begin() + 1, p.end());
                        else s.p.insert(s.p.begin(), p.begin(), p.end() - 1);
                        s.wide = (std::max)(s.wide, o.wide), s.covered = s.covered || o.covered;
                        done.insert(j), more = true;
                        break;
                    }
            }
        s.wide = wide_of(s.wide, 2.4, 1.8, 6.0);
        for (const int side : {0, 1})
            for (const std::size_t j : any[end[side]]) {
                const Way& o = v[j];
                if (o.steps) {
                    if (!s.stairs[side].empty()) continue;
                    s.stairs[side] = o.p;
                    if (o.n.back() == end[side]) std::reverse(s.stairs[side].begin(), s.stairs[side].end());
                } else if (!o.over) s.goes_on[side] = true;
                else if (at[end[side]].size() > 2) s.goes_on[side] = true;
            }
        out.push_back(std::move(s));
    }
    return out;
}

std::vector<double> plan_deck(double length, double step, double za, double zb, const std::vector<Need>& need) {
    constexpr double kClimb = 0.10;
    const int n = (std::max)(1, static_cast<int>(std::ceil(length / step - 1e-6)));
    std::vector<double> z;
    for (int i = 0; i <= n; ++i) {
        const double s = length * i / n;
        double h = za + (zb - za) * s / length;
        for (const Need& q : need) h = (std::max)(h, q.z - kClimb * (std::max)(0.0, std::fabs(s - q.s) - step * 0.5));
        z.push_back(h);
    }
    return z;
}

int Stair::steps() const { return (std::max)(2, static_cast<int>(std::lround(high / 0.165))); }
double Stair::run() const { return folded ? ((steps() + 1) / 2) * 0.29 + wide : steps() * 0.29; }
std::vector<V2d> Stair::spots() const {
    std::vector<V2d> v;
    const double l = run();
    for (double s = 0.5; s <= l; s += 1) {
        v.push_back(top + d * s);
        if (folded) v.push_back(top + d * s + right_of(d) * (side * (wide + 0.25)));
    }
    return v;
}
bool plan_stair(V2d end, V2d out, double high, double wide, double half, const std::vector<V2d>& mapped, const Height& ground, const std::function<bool(V2d, double)>& free, Stair& s) {
    const double top = ground(end) + high;
    const auto fits = [&](V2d from, V2d d, bool folded, int side) {
        Stair q;
        q.top = from, q.d = d, q.high = high, q.wide = wide, q.folded = folded, q.side = side;
        for (int i = 0; i < 2; ++i) { // (down to the ground where it ends)
            const V2d foot_ = folded ? from + right_of(d) * (side * (wide + 0.25)) : from + d * q.run();
            q.high = top - ground(foot_);
        }
        if (q.high < 0.3) return false;
        for (const V2d p : q.spots())
            if (!free(p, wide * 0.5 + 0.15)) return false;
        s = q;
        return true;
    };
    const V2d r = right_of(out);
    if (mapped.size() >= 2) {
        const V2d d = norm(along(mapped, (std::min)(4.0, length_of(mapped))) - mapped.front());
        for (const bool folded : {false, true})
            for (const int side : {1, -1})
                if (fits(end, d, folded, side)) return true;
    }
    const double off = wide * 0.5;
    for (const bool folded : {false, true}) {
        for (const int side : {1, -1})
            if (fits(end, out, folded, side)) return true;
        for (const double t : {1.0, -1.0}) // (from the side of the deck's last metres)
            for (const int side : {1, -1})
                if (fits(end - out * off + r * (t * (half + 0.14)), r * t, folded, side)) return true;
    }
    return false;
}

void draw_bridge(Pen& q, const std::vector<Cut>& c, const std::vector<double>& z, const std::vector<char>& tall, const BridgeLook& l) {
    constexpr double kDeep = 0.62, kThick = 0.22, kLip = 0.04;
    for (std::size_t i = 0; i + 1 < c.size() && i + 1 < z.size(); ++i) {
        const Cut &a = c[i], &b = c[i + 1];
        const auto pa = [&](double x, double h) { return up(a.p + a.r * x, z[i] + h); };
        const auto pb = [&](double x, double h) { return up(b.p + b.r * x, z[i + 1] + h); };
        q.face(pa(a.hi, 0), pb(b.hi, 0), pb(b.lo, 0), pa(a.lo, 0), foot::on_floor(l.floor, a.s, 0.88), foot::on_floor(l.floor, b.s, 0.88), foot::on_floor(l.floor, b.s, 0.12), foot::on_floor(l.floor, a.s, 0.12));
        q.plain(pa(a.lo, -kThick), pb(b.lo, -kThick), pb(b.hi, -kThick), pa(a.hi, -kThick), Ink::grey); // from below
        for (const double s : {-1.0, 1.0}) { // the beams along its sides, and the railing
            const double xa = s > 0 ? a.hi : a.lo, xb = s > 0 ? b.hi : b.lo, t = 0.14 * s;
            const P3 a0 = pa(xa + t, -kDeep), b0 = pb(xb + t, -kDeep), a1 = pa(xa + t, kLip), b1 = pb(xb + t, kLip), a2 = pa(xa, kLip), b2 = pb(xb, kLip), a3 = pa(xa, -kDeep), b3 = pb(xb, -kDeep);
            if (s > 0) q.plain(a0, b0, b1, a1, l.iron), q.plain(a1, b1, b2, a2, l.iron), q.plain(b3, a3, a2, b2, l.iron), q.plain(b0, a0, a3, b3, l.iron);
            else q.plain(b0, a0, a1, b1, l.iron), q.plain(b1, a1, a2, b2, l.iron), q.plain(a3, b3, b2, a2, l.iron), q.plain(a0, b0, b3, a3, l.iron);
            const bool high = i < tall.size() && tall[i];
            // the railing, but where a stair leaves by this side
            const double run = (std::max)(1e-6, b.s - a.s), whole = c.back().s;
            const double from = l.end[0] == s ? l.gate[0] + 0.05 : 0.0, to = l.end[1] == s ? whole - l.gate[1] - 0.05 : whole;
            const double f0 = (std::clamp)((from - a.s) / run, 0.0, 1.0), f1 = (std::clamp)((to - a.s) / run, 0.0, 1.0);
            const P3 ra = pa(xa + t * 0.5, kLip), rb = pb(xb + t * 0.5, kLip);
            const auto on = [&](double f) { return P3{ra.x + (rb.x - ra.x) * f, ra.y + (rb.y - ra.y) * f, ra.z + (rb.z - ra.z) * f}; };
            const auto post = [&](double f, double h) { q.bar(on(f), lifted(on(f), h), 0.07, l.iron); };
            const double tall_ = high ? 1.93 : 1.16;
            if (f1 > f0 + 1e-6) {
                q.rail(on(f0), on(f1), high ? 1.93 : 1.16, high, a.s + run * f0);
                post(f0, l.roof && f0 == 0 ? 2.46 : tall_);
                if (f1 < 1 || i + 2 == c.size()) post(f1, l.roof && f1 == 1 ? 2.46 : tall_);
            }
            if (l.roof && (f0 > 0 || f1 <= f0) && i == 0) post(0, 2.46);
            if (l.roof && f1 < 1 && i + 2 == c.size()) post(1, 2.46);
            if (l.roof) q.bar(pa(xa + t * 0.5, 2.5), pb(xb + t * 0.5, 2.5), 0.10, l.iron);
        }
        for (const int e : {0, 1}) { // what closes its ends
            if (e ? i + 2 != c.size() : i != 0) continue;
            const Cut& k = e ? b : a;
            const auto pe = [&](double x) { return e ? pb(x, kLip) : pa(x, kLip); };
            if (l.end[e] != 0) q.rail(pe(k.lo - 0.07), pe(k.hi + 0.07), 1.16, false, 0);
            else if (const double g = l.gate[e] * 0.5; g + 0.3 < k.hi) q.rail(pe(k.lo - 0.07), pe(-g), 1.16, false, 0), q.rail(pe(g), pe(k.hi + 0.07), 1.16, false, 0), q.bar(pe(-g), lifted(pe(-g), 1.16), 0.07, l.iron), q.bar(pe(g), lifted(pe(g), 1.16), 0.07, l.iron);
        }
        if (i == 0) q.plain(pa(a.lo - 0.14, -kDeep), pa(a.hi + 0.14, -kDeep), pa(a.hi + 0.14, 0), pa(a.lo - 0.14, 0), Ink::grey);
        if (i + 2 == c.size()) q.plain(pb(b.hi + 0.14, -kDeep), pb(b.lo - 0.14, -kDeep), pb(b.lo - 0.14, 0), pb(b.hi + 0.14, 0), Ink::grey);
        if (l.roof) {
            q.face(pa(a.hi + 0.45, 2.55), pb(b.hi + 0.45, 2.55), pb(0, 2.95), pa(0, 2.95), foot::on_sheet(a.s, 1), foot::on_sheet(b.s, 1), foot::on_sheet(b.s, 0), foot::on_sheet(a.s, 0));
            q.face(pb(b.lo - 0.45, 2.55), pa(a.lo - 0.45, 2.55), pa(0, 2.95), pb(0, 2.95), foot::on_sheet(b.s, 1), foot::on_sheet(a.s, 1), foot::on_sheet(a.s, 0), foot::on_sheet(b.s, 0));
            q.face(pa(a.lo - 0.45, 2.52), pb(b.lo - 0.45, 2.52), pb(b.hi + 0.45, 2.52), pa(a.hi + 0.45, 2.52), foot::on_sheet(a.s, 0), foot::on_sheet(b.s, 0), foot::on_sheet(b.s, 1), foot::on_sheet(a.s, 1));
        }
    }
}
void draw_post(Pen& q, V2d p, V2d d, double wide, double foot_, double top) { // top: the deck's under side
    if (top - foot_ < 1.2) return;
    const V2d r = right_of(d);
    q.block(p, d, 0.45, 0.45, foot_ - 0.5, foot_ + 0.18, Ink::grey, Ink::grey);
    q.pipe(p, 0.27, 0.27, foot_, top - 0.42, 10, Ink::grey, false);
    q.block(p, r, wide * 0.5 + 0.1, 0.24, top - 0.45, top, Ink::grey, Ink::grey);
}
void draw_stair(Pen& q, const Stair& s, double top, const BridgeLook& l) {
    const int n = s.steps();
    const double rise = s.high / n, hw = s.wide * 0.5;
    const auto flight = [&](V2d o, V2d d, double z, int k) { // k steps down from the edge o
        const V2d r = right_of(d);
        const auto at = [&](double a, double x, double h) { return up(o + d * a + r * x, h); };
        for (int i = 0; i < k; ++i) {
            const double a = 0.29 * i, b = 0.29 * (i + 1), h = z - rise * (i + 1);
            q.face(at(a, hw, h), at(b, hw, h), at(b, -hw, h), at(a, -hw, h), foot::on_step(StepPart::tread, 0, 0.9), foot::on_step(StepPart::tread, 0, 0), foot::on_step(StepPart::tread, s.wide, 0), foot::on_step(StepPart::tread, s.wide, 0.9));
            q.face(at(a, hw, h), at(a, -hw, h), at(a, -hw, h + rise), at(a, hw, h + rise), foot::on_step(StepPart::riser, 0, 0), foot::on_step(StepPart::riser, s.wide, 0), foot::on_step(StepPart::riser, s.wide, 1), foot::on_step(StepPart::riser, 0, 1)); // (seen by who comes up)
        }
        const double e = 0.29 * k, h1 = z - rise * k;
        q.plain(at(0, -hw, z - 0.32), at(e, -hw, h1 - 0.20), at(e, hw, h1 - 0.20), at(0, hw, z - 0.32), Ink::grey); // from below
        for (const double x : {-hw, hw}) { // the beams that hold it, with their railing
            const double w = x > 0 ? 0.12 : -0.12;
            const P3 a0 = at(0, x + w, z - 0.42), b0 = at(e, x + w, h1 - 0.30), a1 = at(0, x + w, z + 0.12), b1 = at(e, x + w, h1 + 0.22), a2 = at(0, x, z + 0.12), b2 = at(e, x, h1 + 0.22), a3 = at(0, x, z - 0.42), b3 = at(e, x, h1 - 0.30);
            if (x > 0) q.plain(a0, b0, b1, a1, l.iron), q.plain(a1, b1, b2, a2, l.iron), q.plain(b3, a3, a2, b2, l.iron), q.plain(b0, a0, a3, b3, l.iron), q.plain(b0, b3, b2, b1, l.iron);
            else q.plain(b0, a0, a1, b1, l.iron), q.plain(b1, a1, a2, b2, l.iron), q.plain(a3, b3, b2, a2, l.iron), q.plain(a0, b0, b3, a3, l.iron), q.plain(b3, b0, b1, b2, l.iron);
            q.rail(at(0, x + w * 0.5, z + 0.12), at(e, x + w * 0.5, h1 + 0.22), 0.98, false, 0);
            q.bar(at(e, x + w * 0.5, h1 - 0.2), at(e, x + w * 0.5, h1 + 1.2), 0.07, l.iron);
        }
    };
    const V2d r = right_of(s.d);
    if (!s.folded) {
        flight(s.top, s.d, top, n);
        if (n > 16) draw_post(q, s.top + s.d * (0.29 * n * 0.5), s.d, s.wide, top - s.high, top - s.high * 0.5 - 0.35);
        return;
    }
    const int k = (n + 1) / 2;
    const double z = top - rise * k, e = 0.29 * k, x1 = s.side * (s.wide + 0.25);
    flight(s.top, s.d, top, k);
    // the landing, then back
    const V2d m = s.top + s.d * (e + hw) + r * (x1 * 0.5);
    const double hl = s.wide * 0.5 + 0.02, wide = s.wide + 0.125;
    const auto at = [&](double a, double x, double h) { return up(m + s.d * a + r * x, h); };
    q.face(at(-hl, wide, z), at(hl, wide, z), at(hl, -wide, z), at(-hl, -wide, z), foot::on_floor(l.floor, 0, 0.88), foot::on_floor(l.floor, s.wide, 0.88), foot::on_floor(l.floor, s.wide, 0.12), foot::on_floor(l.floor, 0, 0.12));
    q.block(m, s.d, hl + 0.12, wide + 0.12, z - 0.42, z - 0.01, l.iron, l.iron);
    q.plain(at(-hl, -wide, z - 0.425), at(hl, -wide, z - 0.425), at(hl, wide, z - 0.425), at(-hl, wide, z - 0.425), Ink::grey);
    q.rail(at(hl, -wide, z), at(hl, wide, z), 1.10, false, 0), q.rail(at(-hl, -wide, z), at(hl, -wide, z), 1.10, false, 0), q.rail(at(-hl, wide, z), at(hl, wide, z), 1.10, false, 0);
    draw_post(q, m, s.d, 2 * wide, top - s.high, z - 0.42);
    flight(s.top + s.d * e + r * x1, s.d * -1.0, z, n - k);
}

} // namespace omsi::routegen::walks
