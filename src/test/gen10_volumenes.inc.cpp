// Checks of what buildings are made of: massing.hpp (bases with towers, mapped parts, churches), what footprints.cpp reads
// of parts, and that volumes.hpp draws them where they are said to be. Called with route_map_gen_test.cpp's check().
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "routegen/footprints.hpp"
#include "routegen/fronts.hpp"
#include "routegen/massing.hpp"
#include "routegen/volumes.hpp"

namespace volumenes_test {
namespace o3d = omsi::o3d;
using namespace omsi::routegen;
using Ring_ = std::vector<V2d>;

inline Ring_ rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }
inline Ring_ round_(V2d c, double r, int n) {
    Ring_ o;
    for (int i = 0; i < n; ++i) o.push_back(c + V2d{std::cos(6.283185307 * i / n), std::sin(6.283185307 * i / n)} * r);
    return o;
}
// every corner and the middle of every wall of the towers `gap` inside, and the towers `apart`
inline bool stand_inside(const Ring_& ring, const std::vector<Volume>& v, double gap, double apart) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        const auto& p = v[i].p;
        for (std::size_t k = 0; k < p.size(); ++k)
            if (edge_gap(ring, p[k]) < gap - 0.01 || edge_gap(ring, (p[k] + p[(k + 1) % p.size()]) * 0.5) < gap - 0.01) return false;
        for (std::size_t j = 0; j < v.size(); ++j)
            if (j != i && v[j].z0 < v[i].z1 - 0.01 && v[i].z0 < v[j].z1 - 0.01)
                for (const V2d q : p)
                    if (-edge_gap(v[j].p, q) < apart - 0.01) return false;
    }
    return true;
}
inline MappedPart part(std::uint64_t key, Ring_ p, double low, double height, Top top = kFlat, double rise = 0) {
    MappedPart o;
    o.key = key, o.p = std::move(p), o.low = low, o.height = height, o.top = top, o.top_told = top != kFlat, o.rise = rise;
    return o;
}
inline double highest(const std::vector<House>& v) {
    double z = 0;
    for (const auto& h : v) z = (std::max)(z, h.base + h.height + h.rise);
    return z;
}
// ---- a tile written by hand ----
struct Bytes_ {
    std::vector<std::uint8_t> b;
    void num(std::uint64_t v) {
        for (; v > 127; v >>= 7) b.push_back(static_cast<std::uint8_t>(v | 128));
        b.push_back(static_cast<std::uint8_t>(v));
    }
    void text(int field, const std::string& s) { num(static_cast<std::uint64_t>(field) << 3 | 2), num(s.size()), b.insert(b.end(), s.begin(), s.end()); }
    void in(int field, const Bytes_& o) { num(static_cast<std::uint64_t>(field) << 3 | 2), num(o.b.size()), b.insert(b.end(), o.b.begin(), o.b.end()); }
    void whole(int field, std::uint64_t v) { num(static_cast<std::uint64_t>(field) << 3), num(v); }
    void real(int field, double v) {
        num(static_cast<std::uint64_t>(field) << 3 | 1);
        std::uint8_t q[8];
        std::memcpy(q, &v, 8), b.insert(b.end(), q, q + 8);
    }
};
struct Said {
    std::string key, text;
    double n = 0;
};
inline Bytes_ layer(const std::string& name, const std::vector<Said>& said, int x0, int y0, int x1, int y1) { // one box of it
    Bytes_ l, f, tags, geo;
    const auto zig = [](int v) { return static_cast<std::uint64_t>(v < 0 ? -2 * v - 1 : 2 * v); };
    for (std::size_t i = 0; i < said.size(); ++i) tags.num(i), tags.num(i);
    geo.num(9), geo.num(zig(x0)), geo.num(zig(y0)), geo.num(3 << 3 | 2);
    for (const auto& [x, y] : {std::pair{x1 - x0, 0}, {0, y1 - y0}, {x0 - x1, 0}}) geo.num(zig(x)), geo.num(zig(y));
    geo.num(15);
    f.in(2, tags), f.whole(3, 3), f.in(4, geo);
    l.whole(15, 2), l.text(1, name), l.in(2, f);
    for (const auto& s : said) l.text(3, s.key);
    for (const auto& s : said) {
        Bytes_ v;
        if (s.text.empty()) v.real(3, s.n);
        else v.text(1, s.text);
        l.in(4, v);
    }
    l.whole(5, 4096);
    Bytes_ o;
    o.in(3, l);
    return o;
}
} // namespace volumenes_test

static void checks_volumenes(const std::function<void(const char*, bool)>& check) {
    using namespace volumenes_test;
    const auto homes = [](double h, int n, unsigned seed) { return MassAsk{h, n, seed, MassUse::home, true}; };

    // ---- a base and its towers ----
    const Ring_ block = rect(0, 0, 60, 48);
    bool shape = true, same = true, inside = true;
    for (unsigned seed = 1; seed < 200; ++seed) {
        const Mass m = mass(block, homes(57.4, 19, seed)), again = mass(block, homes(57.4, 19, seed));
        double top = 0, area = 0;
        for (const auto& v : m.more) top = (std::max)(top, v.z1), area += ring_area(v.p);
        shape &= m.more.size() >= 1 && m.more.size() <= 6 && m.base > 5 && m.base < 24 && m.floors >= 2 && std::fabs(top - 57.4) < 0.01 && area > 0.16 * 2880 && area < 0.7 * 2880;
        inside &= stand_inside(block, m.more, 3, 10);
        same &= m.more.size() == again.more.size() && m.base == again.base;
        for (std::size_t i = 0; same && i < m.more.size(); ++i) same = m.more[i].z1 == again.more[i].z1 && len(m.more[i].p[0] - again.more[i].p[0]) == 0;
    }
    check("volumes: a base and one to six towers up to the block's height", shape);
    check("volumes: towers 3 m from the edge and 10 m from each other", inside);
    check("volumes: the same towers every time", same);
    check("volumes: a narrow block stays as it is", mass(rect(0, 0, 90, 21), homes(57, 19, 3)).more.empty());
    check("volumes: a small one stays as it is", mass(rect(0, 0, 34, 34), homes(57, 19, 3)).more.empty());
    check("volumes: a low one stays as it is", mass(block, homes(27, 9, 3)).more.empty());
    check("volumes: homes in Europe stay as they are", mass(block, {57, 19, 3, MassUse::home, false}).more.empty());
    check("volumes: a hospital stays as it is", mass(block, {57, 19, 3, MassUse::never, true}).more.empty());
    check("volumes: a hotel in Europe has its base", !mass(block, {57, 19, 3, MassUse::trade, false}).more.empty());
    const Ring_ bent{{0, 0}, {80, 0}, {80, 30}, {40, 30}, {40, 70}, {0, 70}}, court{{0, 0}, {90, 0}, {90, 70}, {60, 70}, {60, 28}, {30, 28}, {30, 70}, {0, 70}};
    bool concave = true;
    int built = 0;
    for (unsigned seed = 1; seed < 120; ++seed)
        for (const Ring_* p : {&bent, &court}) {
            const Mass m = mass(*p, homes(84, 28, seed));
            concave &= stand_inside(*p, m.more, 3, 10), built += !m.more.empty();
        }
    check("volumes: in a bent outline towers never stand outside", concave && built > 60);
    Ring_ back = block;
    std::reverse(back.begin(), back.end());
    check("volumes: an outline the other way round is the same to it", mass(back, homes(57.4, 19, 5)).more.size() == mass(block, homes(57.4, 19, 5)).more.size());
    const Mass office = mass(rect(0, 0, 40, 38), {128, 32, 9, MassUse::office, false});
    check("volumes: a high office block steps in at its top", office.more.size() >= 1 && std::fabs(office.more.back().z1 - 128) < 0.01 && ring_area(office.more.back().p) < 40 * 38 * 0.9 && stand_inside(rect(0, 0, 40, 38), office.more, 2.4, 0));
    const Ring_ liziba{{-47.0, -37.7}, {-42.1, -41.7}, {-44.3, -44.3}, {-43.4, -45.1}, {-39.5, -48.3}, {-32.5, -54.1}, {6.4, -7.3}, {9.1, -9.5}, {26.2, 11.0}, {30.4, 7.5}, {36.5, 14.8}, {45.4, 25.6}, {39.3, 30.6}, {42.2, 34.0}, {40.0, 35.8}, {44.1, 40.8}, {38.2, 45.8}, {34.2, 49.1}, {28.8, 53.6}, {-9.8, 7.0}};
    const auto on = towers_on(liziba, 34, 67, 11, 481835399u, MassUse::home);
    check("volumes: Liziba has three towers on its base", on.size() == 3 && stand_inside(liziba, on, 3, 10));
    check("volumes: who builds estates", estates_at(29.55, 106.53) && estates_at(22.3, 114.2) && estates_at(25.2, 55.3) && estates_at(1.3, 103.8) && !estates_at(52.5, 13.4) && !estates_at(-34.6, -58.4) && !estates_at(40.7, -74) && !estates_at(43.1, 131.9));
    check("volumes: what a use is", mass_use("hospital", "", "", "", 20) == MassUse::never && mass_use("yes", "", "hotel", "", 20) == MassUse::trade && mass_use("commercial", "", "", "", 40) == MassUse::office && mass_use("apartments", "", "", "residential", 20) == MassUse::home &&
                                              mass_use("yes", "", "", "medical", 20) == MassUse::never && mass_use("", "office", "", "", 12) == MassUse::office);

    // ---- mapped parts ----
    PartsAsk ask;
    ask.height = 60, ask.floors = 18, ask.usual = 60;
    const Ring_ whole = rect(0, 0, 50, 40);
    auto a = arrange(whole, {part(1, rect(0, 0, 50, 40), 0, 15), part(2, rect(10, 10, 30, 30), 15, 60)}, ask);
    check("volumes: parts that are all of it take its outline's place", !a.base && a.more.size() == 2 && std::fabs(highest(a.more) - 60) < 0.01);
    a = arrange(whole, {part(2, rect(10, 10, 30, 30), 15, 60)}, ask);
    check("volumes: a tower alone stands on the outline, that is as high as it begins", a.base && std::fabs(a.base_height - 15) < 0.01 && a.more.size() == 1 && std::fabs(a.more[0].base - 15) < 0.01 && !a.more[0].street && a.more[0].deep == 0);
    a = arrange(whole, {part(3, rect(5, 5, 6.5, 6.5), 0, 20)}, ask);
    check("volumes: nothing of less than 4 m2", a.more.empty());
    std::vector<MappedPart> many;
    for (int i = 0; i < 150; ++i) many.push_back(part(500 - static_cast<std::uint64_t>(i), rect(i % 15 * 3.3, i / 15 * 3.9, i % 15 * 3.3 + 3, i / 15 * 3.9 + 3.6), 0, 12 + i % 7));
    PartsAsk low_;
    low_.height = low_.usual = 10, low_.floors = 3;
    a = arrange(whole, many, low_);
    std::reverse(many.begin(), many.end());
    const auto turned_ = arrange(whole, many, low_);
    bool alike = a.more.size() == turned_.more.size();
    for (std::size_t i = 0; alike && i < a.more.size(); ++i) alike = a.more[i].seed == turned_.more[i].seed;
    check("volumes: sixty parts at most, the same whatever their order", !a.more.empty() && a.more.size() <= static_cast<std::size_t>(kMostParts) && alike);
    a = arrange(whole, {part(1, whole, 0, 20), part(2, rect(10, 10, 20, 20), 40, 50)}, ask);
    const auto floating = std::find_if(a.more.begin(), a.more.end(), [](const House& h) { return h.base > 30; });
    check("volumes: a part in the air begins there, shut from below", floating != a.more.end() && floating->soffit && !floating->street && std::fabs(floating->base - 40) < 0.01);
    a = arrange(whole, {part(1, whole, 0, 20, kGabled, 8)}, ask);
    check("volumes: the height of a part is its roof's", a.more.size() == 1 && std::fabs(a.more[0].height - 12) < 0.01 && std::fabs(a.more[0].rise - 8) < 0.01 && a.more[0].top == kGabled);
    PartsAsk holy;
    holy.height = 40, holy.usual = 12, holy.church = true;
    a = arrange(rect(0, 0, 40, 14), {part(1, rect(6, 0, 40, 14), 0, 18, kGabled, 8), part(2, rect(0, 4, 6, 10), 0, 40, kPyramid, 12)}, holy);
    int doors = 0;
    for (const auto& h : a.more) doors += h.piece == kChurch && h.plain_mask != 0 ? (h.poly[0].x < 1 ? 1 : 10) : 0;
    check("volumes: a mapped church has one door, at its west end", a.more.size() == 2 && doors == 1);
    // Berlin's television tower, as Overture has it (metres)
    const Ring_ foot = round_({0, 0}, 15, 24);
    std::vector<MappedPart> tv{part(1, round_({0, 0}, 5.5, 16), 0, 205), part(2, round_({0, 0}, 15, 24), 205, 235), part(3, round_({0, 0}, 7, 16), 235, 256), part(4, round_({0, 0}, 2.8, 12), 256, 264), part(5, round_({0, 0}, 1.5, 8), 264, 284.7), part(6, round_({0, 0}, 1.2, 8), 284.7, 307)};
    PartsAsk high;
    high.height = high.usual = 368, high.smooth = sending_tower("communications_tower", "communication", "entertainment", 368, 706);
    a = arrange(foot, tv, high);
    const auto count = [&](const std::function<bool(const House&)>& f) { return std::count_if(a.more.begin(), a.more.end(), f); };
    check("volumes: a television tower is told from a building", high.smooth && !sending_tower("tower", "bell_tower", "", 60, 40) && !sending_tower("", "", "residential", 150, 900) && !sending_tower("communications_tower", "", "", 60, 1500));
    check("volumes: a television tower: no windows, no block round it", !a.base && a.more.size() >= 6 && count([](const House& h) { return h.piece == kSmooth; }) == static_cast<int>(a.more.size()));
    check("volumes: a television tower: a thin shaft, one ball, a mast to the top", count([](const House& h) { return h.street && std::fabs(ring_area(h.poly)) < 100 && h.height > 200; }) == 1 && count([](const House& h) { return h.top == kBall; }) == 1 && std::fabs(highest(a.more) - 368) < 0.01);
    const std::vector<const Ring_*> near_{&whole, &foot, &block};
    check("volumes: a part belongs to the smallest outline round it", stands_in(round_({0, 0}, 5.5, 16), near_) == 1 && stands_in(rect(30, 20, 40, 30), near_) == 0 && stands_in(rect(300, 0, 310, 10), near_) == -1 && stands_in(round_({0, 0}, 0.4, 6), near_) == 1);
    const std::vector<Wall> street{Wall::front, Wall::party, Wall::back, Wall::party};
    const auto sides = sides_from(rect(0, 0, 20, 40), whole, street, Wall::back, true);
    check("volumes: a part has doors where the whole faces the street", sides.size() == 4 && sides[0] == Wall::front && sides[1] == Wall::back && sides[3] == Wall::party && sides_from(whole, whole, street, Wall::back, false)[0] == Wall::back);
    check("volumes: colours as they are written", colour_written("#EFE7DD").r == 239 && colour_written("#fff").b == 255 && colour_written("Light Grey").r > 190 && colour_written("no colour").r < 0 && colour_written("").r < 0 && colour_written("#12345g").r < 0);

    // ---- what a tile says of them ----
    Bytes_ t = layer("building", {{"id", "one"}, {"height", "", 40}, {"has_parts", "yes"}}, 1000, 1000, 1060, 1050);
    const Bytes_ p = layer("building_part", {{"id", "two"}, {"building_id", "one"}, {"height", "", 40}, {"min_height", "", 12.5}, {"roof_shape", "pyramidal"}, {"roof_height", "", 6}, {"facade_color", "#D9D4D1"}, {"roof_orientation", "across"}}, 1010, 1010, 1030, 1030);
    t.b.insert(t.b.end(), p.b.begin(), p.b.end());
    std::vector<Footprint> whole_, parts;
    footprints_of_tile(t.b, 8802, 5373, whole_, parts);
    check("volumes: a tile's parts are no buildings", whole_.size() == 1 && parts.size() == 1 && !whole_[0].part && parts[0].part && parts[0].parent == whole_[0].key);
    check("volumes: a tile's part has what is said of it", parts.size() == 1 && parts[0].low == 12.5 && parts[0].height == 40 && parts[0].roof == "pyramidal" && parts[0].roof_high == 6 && parts[0].roof_across && parts[0].wall_colour == "#D9D4D1");
    if (parts.size() == 1) {
        const MappedPart q = mapped_part(parts[0], rect(0, 0, 8, 8));
        check("volumes: and so it is put", q.top == kPyramid && q.top_told && q.rise == 6 && q.low == 12.5 && q.wall.r == 217);
    }
    std::vector<Footprint> broken, broken_parts;
    for (std::size_t n = 0; n < t.b.size(); n += 7) footprints_of_tile({t.b.begin(), t.b.begin() + static_cast<std::ptrdiff_t>(n)}, 8802, 5373, broken, broken_parts); // (cut short anywhere)
    check("volumes: a tile cut short does no harm", broken.size() <= t.b.size());

    // ---- churches ----
    ChurchAsk c;
    c.lat = 47.56, c.lon = 13.65, c.seed = 5, c.height = 40;
    const Ring_ nave = rect(0, 0, 28, 12);
    auto v = church_of(nave, c);
    bool within = true;
    for (const auto& h : v)
        for (const V2d q : h.poly) within &= edge_gap(nave, q) > -0.7;
    check("volumes: a church is a nave with a roof and a tower as high as it is mapped", v.size() == 2 && v[0].top == kGabled && v[0].height + v[0].rise < 20 && v[0].plain_mask != 0 && std::fabs(highest(v) - 40) < 0.01 && within);
    c.tower_apart = true, c.height = 22;
    v = church_of(nave, c);
    check("volumes: no second tower where one stands beside it", v.size() == 1 && std::fabs(highest(v) - 22) < 0.5);
    c.tower_apart = false, c.height = 0;
    bool sound = true;
    for (const auto& [la, lo] : {std::pair{52.0, 0.0}, {53.0, 10.0}, {60.0, 10.0}, {48.0, 11.0}, {47.0, 2.0}, {41.0, 12.0}, {-34.6, -58.4}, {40.7, -74.0}, {55.7, 37.6}, {0.0, 30.0}})
        for (const auto& [l, w] : {std::pair{9.0, 6.0}, {25.0, 11.0}, {45.0, 20.0}, {110.0, 40.0}, {14.0, 14.0}, {4.0, 3.0}}) {
            c.lat = la, c.lon = lo, ++c.seed, c.cathedral = l > 100, c.eastern = lo > 30;
            const auto q = church_of(rect(0, 0, l, w), c);
            sound &= l < 5 ? q.empty() : !q.empty() && highest(q) < 120 && highest(q) > 5;
            for (const auto& h : q) sound &= h.piece == kChurch || h.piece == kSmooth;
        }
    check("volumes: churches of every land and size", sound);
    v = bell_tower(rect(0, 0, 6, 6.4), 35, c);
    check("volumes: a bell tower by itself", v.size() == 1 && std::fabs(highest(v) - 35) < 0.01 && bell_tower(rect(0, 0, 30, 8), 35, c).empty());
    v = plain_tower(round_({0, 0}, 14, 20), 190, 5);
    check("volumes: a television tower nobody mapped the parts of", v.size() > 4 && std::fabs(highest(v) - 190) < 0.01 && plain_tower(rect(0, 0, 60, 60), 120, 5).empty());

    // ---- as they are drawn ----
    const auto drawn = [&](const std::vector<House>& of) {
        o3d::WritableMesh m;
        house_materials(m);
        for (const auto& h : of) add_volume(m, h);
        return m;
    };
    const auto bounds = [](const o3d::WritableMesh& m) {
        double lo = 1e9, hi = -1e9;
        bool ok = !m.triangles.empty() && m.vertices.size() < 65536;
        for (const auto& q : m.vertices) {
            lo = (std::min)(lo, static_cast<double>(q.position[2])), hi = (std::max)(hi, static_cast<double>(q.position[2]));
            for (const float f : {q.position[0], q.position[1], q.position[2], q.normal[0], q.normal[1], q.normal[2], q.uv[0], q.uv[1]}) ok &= std::isfinite(f);
        }
        return std::tuple{lo, hi, ok};
    };
    a = arrange(foot, tv, high);
    const auto [lo0, hi0, ok0] = bounds(drawn(a.more));
    check("volumes: the television tower as a model", ok0 && lo0 > -2 && std::fabs(hi0 - 368) < 0.5);
    House up;
    up.poly = rect(0, 0, 12, 10), up.base = 20, up.height = 15, up.floors = 5, up.street = false, up.deep = 0, up.piece = kTower, up.kind = Built::drawn;
    const auto [lo1, hi1, ok1] = bounds(drawn({up}));
    check("volumes: nothing of a tower below its base", ok1 && lo1 > 19.9 && hi1 > 35 && hi1 < 42);
    c = {}, c.seed = 3, c.lat = 53, c.lon = 10;
    const auto [lo2, hi2, ok2] = bounds(drawn(church_of(rect(0, 0, 46, 20), c)));
    check("volumes: a church as a model", ok2 && lo2 > -1.5 && hi2 > 25);
    House z;
    z.poly = liziba, z.kind = Built::drawn, z.seed = 7;
    o3d::WritableMesh m;
    house_materials(m);
    Opening w;
    w.o = {-0.4, -1.0}, w.d = norm(V2d{77.7, 94.1}), w.lo = -6.2, w.hi = 2.6, w.floor = 26, w.ceil = 32.6;
    add_pierced_house(m, z, w, {0, 8, 11, MassUse::home});
    bool clear = true; // a train's way through: no triangle across it
    for (double s = -40; s <= 40 && clear; s += 1.5)
        for (const double x : {-4.5, -1.8, 1.0})
            for (const double h : {27.0, 29.0, 31.5}) {
                const V2d q = w.o + w.d * s + right_of(w.d) * x;
                for (const auto& tr : m.triangles) {
                    const auto P = [&](std::uint32_t k) { const auto& g = m.vertices[k].position; return V2d{dot(V2d{g[0], g[1]} - q, right_of(w.d)), g[2] - h}; };
                    const auto S = [&](std::uint32_t k) { const auto& g = m.vertices[k].position; return dot(V2d{g[0], g[1]} - q, w.d); };
                    const V2d A = P(tr.i0), B = P(tr.i1), C = P(tr.i2);
                    const double u = cross(A, B), v2 = cross(B, C), y = cross(C, A), sum = u + v2 + y;
                    if (std::fabs(sum) < 1e-6 || (u > 0) != (v2 > 0) || (u > 0) != (y > 0)) continue;
                    if (std::fabs((v2 * S(tr.i0) + y * S(tr.i1) + u * S(tr.i2)) / sum) < 0.75) clear = false;
                }
            }
    const auto [lo3, hi3, ok3] = bounds(m);
    check("volumes: nothing in the way of the train through a building", clear);
    check("volumes: a building with a way through, its towers on its roof", ok3 && lo3 > -2 && hi3 > 66 && hi3 < 75);
    check("volumes: the base's picture has its night", front_night(kGlassTexture) == "f4_ventanal_noche.dds" && front_night(kPlainTexture).empty());
}
