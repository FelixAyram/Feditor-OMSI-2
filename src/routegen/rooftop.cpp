#include "routegen/rooftop.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <set>

namespace omsi::routegen {

namespace {
double roll(unsigned seed, unsigned salt) { // 0..1, the same every time (as house_shapes.cpp's)
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 7000u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}

constexpr Habits kHabits[] = {
    // id, panels, dishes, aerials, windows in the slope, clothes lines, walked on
    {"ba_9dejulio", 0.02f, 0.25f, 0.35f, 0.f, 0.1f, true},
    {"ba", 0.04f, 0.3f, 0.45f, 0.f, 0.3f, true},
    {"brazil", 0.12f, 0.45f, 0.4f, 0.f, 0.25f, true},
    {"mexico", 0.08f, 0.4f, 0.3f, 0.f, 0.45f, true},
    {"usa", 0.12f, 0.15f, 0.05f, 0.12f, 0.f, false},
    {"london", 0.08f, 0.35f, 0.55f, 0.3f, 0.f, false},
    {"england", 0.14f, 0.4f, 0.6f, 0.2f, 0.f, false},
    {"ireland", 0.12f, 0.4f, 0.45f, 0.2f, 0.f, false},
    {"paris", 0.02f, 0.1f, 0.25f, 0.45f, 0.f, false},
    {"france", 0.08f, 0.35f, 0.55f, 0.35f, 0.f, false},
    {"netherlands", 0.3f, 0.12f, 0.1f, 0.4f, 0.f, false},
    {"poland", 0.14f, 0.4f, 0.35f, 0.3f, 0.f, false},
    {"hungary", 0.14f, 0.4f, 0.35f, 0.3f, 0.f, false},
    {"germany", 0.3f, 0.4f, 0.15f, 0.45f, 0.f, false},
    {"italy", 0.18f, 0.5f, 0.6f, 0.12f, 0.25f, true},
    {"spain", 0.14f, 0.35f, 0.6f, 0.05f, 0.35f, true},
    {"portugal", 0.14f, 0.4f, 0.5f, 0.1f, 0.25f, true},
    // (looks there may be one day)
    {"china", 0.25f, 0.05f, 0.1f, 0.f, 0.25f, true},
    {"japan", 0.12f, 0.35f, 0.35f, 0.05f, 0.2f, true},
    {"korea", 0.12f, 0.2f, 0.15f, 0.f, 0.15f, true},
    {"seasia", 0.06f, 0.4f, 0.4f, 0.f, 0.35f, true},
    {"south_asia", 0.08f, 0.5f, 0.3f, 0.f, 0.5f, true},
    {"gulf", 0.05f, 0.6f, 0.1f, 0.f, 0.15f, true},
    {"africa", 0.06f, 0.45f, 0.3f, 0.f, 0.3f, true},
    {"", 0.08f, 0.3f, 0.35f, 0.05f, 0.1f, false},
};

double number(const std::string& s) { // "3.5", "3,5 m"; 0: none
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    const double v = std::strtod(t.c_str(), nullptr);
    return std::isfinite(v) && v > 0 ? v : 0.0;
}
} // namespace

RoofTold roof_told(const TagOf& tag) {
    RoofTold r;
    std::string s = tag("roof:shape");
    std::replace(s.begin(), s.end(), '_', '-');
    static const std::pair<const char*, RoofTold::Shape> kShapes[] = {
        {"flat", RoofTold::flat},         {"gabled", RoofTold::gable},     {"saltbox", RoofTold::gable},   {"gambrel", RoofTold::gable},      {"half-hipped", RoofTold::half_hip},
        {"hipped", RoofTold::hip},        {"side-hipped", RoofTold::hip},  {"pyramidal", RoofTold::pyramid}, {"cone", RoofTold::pyramid},     {"skillion", RoofTold::skillion},
        {"lean-to", RoofTold::skillion},  {"mansard", RoofTold::mansard},  {"dome", RoofTold::dome},       {"onion", RoofTold::dome},         {"spherical", RoofTold::dome}};
    for (const auto& [name, shape] : kShapes)
        if (s == name) r.shape = shape;
    if (r.shape == RoofTold::unknown || r.shape == RoofTold::flat) return r;
    r.height = static_cast<float>((std::min)(number(tag("roof:height")), 40.0));
    if (const double n = number(tag("roof:levels")); r.height <= 0 && n > 0) r.height = static_cast<float>((std::min)(n, 6.0) * 2.7);
    const std::string &way = tag("roof:direction"), &lies = tag("roof:orientation");
    static const char* const kRose[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    if (!way.empty() && way[0] >= '0' && way[0] <= '9') r.direction = static_cast<float>(std::fmod(std::strtod(way.c_str(), nullptr), 360.0));
    for (int i = 0; i < 16; ++i)
        if (way == kRose[i]) r.direction = 22.5f * static_cast<float>(i);
    if (!lies.empty()) r.across = lies == "across" ? 1 : 0;
    return r;
}

double eaves_of(double height, double floors, const RoofTold& r) {
    if (height <= 2 || (!r.pitched() && r.shape != RoofTold::dome)) return height;
    const double roof = r.height > 0 ? static_cast<double>(r.height) : r.shape == RoofTold::skillion ? 1.2 : 2.6;
    // (some give it without the roof: storeys of less than two and a half metres say so)
    return (std::min)(height, (std::max)(height - roof, (std::max)(floors, 1.0) * 2.5));
}

char use_of(const TagOf& tag) {
    static const std::set<std::string> kApart{"church", "cathedral", "chapel", "mosque", "synagogue", "temple", "shrine", "monastery", "stadium", "grandstand", "silo", "storage_tank", "ruins", "castle", "greenhouse", "train_station",
                                              "bridge", "gasometer", "water_tower", "pavilion", "roof", "carport", "religious", "construction", "bunker", "tent"},
        kHomes{"apartments", "residential", "house", "detached", "terrace", "semidetached_house", "dormitory", "bungalow", "static_caravan", "cabin", "farm"},
        kOffices{"office", "government", "public", "civic", "hospital", "school", "university", "college", "kindergarten", "commercial", "education", "medical", "bank", "townhall"},
        kHalls{"retail", "supermarket", "industrial", "warehouse", "factory", "hangar", "garage", "garages", "parking", "depot", "works", "manufacture", "kiosk", "shop", "store", "service", "barn", "agricultural", "transportation", "sports_hall", "sports_centre", "shed"};
    if (tag("amenity") == "place_of_worship" || tag("building") == "tower") return 'x';
    if (tag("tourism") == "hotel" || tag("tourism") == "hostel") return 'h';
    for (const std::string* s : {&tag("building:use"), &tag("building"), &tag("overture")}) {
        if (s->empty() || *s == "yes") continue;
        if (*s == "hotel") return 'h';
        if (kApart.count(*s)) return 'x';
        if (kHomes.count(*s)) return 'a';
        if (kOffices.count(*s)) return 'o';
        if (kHalls.count(*s)) return 's';
    }
    return tag("office").empty() ? 0 : 'o';
}

const Habits& habits_of(const CityLook& l) {
    for (const Habits& h : kHabits)
        if (l.id.rfind(h.id, 0) == 0) return h;
    return kHabits[std::size(kHabits) - 1];
}

int trim_budget(int floors, double round) {
    if (floors < 5) return 150;
    return static_cast<int>((std::clamp)(150 + 12.0 * floors * (std::max)(1.0, round / 70), 150.0, 500.0));
}
int roof_budget(double area, int floors, double gap) {
    if (area < kLeastRoof || (gap > 160 && floors < 5)) return 0;
    const double most = (std::clamp)(60 + area * 0.1, 60.0, 240.0);
    return static_cast<int>(gap > 60 && floors < 5 ? most * 0.5 : most);
}

int triangles_of(const RoofThing& t) {
    switch (t.kind) {
    case RoofThing::hut: return 22;                          // four walls, the slab over them, a door, a grille
    case RoofThing::drum: return t.look & 4 ? 30 : 22;       // eight sides and its lid (4: on a stand)
    case RoofThing::cube: return t.look & 4 ? 18 : 10;
    case RoofThing::lattice: case RoofThing::cell: case RoofThing::bush: return 8; // two pictures crossed, each from both sides
    case RoofThing::aerial: case RoofThing::dish: case RoofThing::solar: case RoofThing::laundry: return 4;
    case RoofThing::strip: return 6;
    case RoofThing::lawn: return 2 * (std::max)(1, static_cast<int>(std::ceil(t.d / 2.9)));
    case RoofThing::pergola: return 12;
    default: return 10;
    }
}

namespace {
// The roof in its own frame: s along the longest wall, t in from it.
struct Deck {
    struct Rect {
        double s0 = 0, s1 = 0, t0 = 0, t1 = 0;
    };
    const RoofAsk& q;
    V2d o, u, v;
    std::vector<V2d> r;
    double s0 = 1e18, s1 = -1e18, t0 = 1e18, t1 = -1e18, area = 0;
    std::vector<Rect> used;

    explicit Deck(const RoofAsk& ask) : q(ask) {
        double most = -1;
        for (std::size_t i = 0; i < q.ring.size(); ++i) {
            const V2d a = q.ring[i], b = q.ring[(i + 1) % q.ring.size()];
            area += cross(a, b) * 0.5;
            if (const double l = len(b - a); l > most) most = l, o = a, u = norm(b - a);
        }
        v = right_of(u) * -1.0;
        for (const V2d p : q.ring) {
            const V2d w{dot(p - o, u), dot(p - o, v)};
            r.push_back(w);
            s0 = (std::min)(s0, w.x), s1 = (std::max)(s1, w.x), t0 = (std::min)(t0, w.y), t1 = (std::max)(t1, w.y);
        }
    }
    [[nodiscard]] V2d world(double s, double t) const { return o + u * s + v * t; }
    [[nodiscard]] bool on(double x, double y) const {
        bool in = false;
        for (std::size_t k = 0, i = r.size() - 1; k < r.size(); i = k++)
            if ((r[k].y > y) != (r[i].y > y) && x < (r[i].x - r[k].x) * (y - r[k].y) / (r[i].y - r[k].y) + r[k].x) in = !in;
        return in;
    }
    // no wall of the outline comes within `edge` of it, nothing that stands there within `gap`
    [[nodiscard]] bool fits(const Rect& a, double edge, double gap) const {
        if (!on((a.s0 + a.s1) * 0.5, (a.t0 + a.t1) * 0.5)) return false;
        for (const Rect& b : used)
            if (a.s0 < b.s1 + gap && a.s1 > b.s0 - gap && a.t0 < b.t1 + gap && a.t1 > b.t0 - gap) return false;
        const double x0 = a.s0 - edge, x1 = a.s1 + edge, y0 = a.t0 - edge, y1 = a.t1 + edge;
        for (std::size_t i = 0; i < r.size(); ++i) { // (each wall cut to that rectangle: is any of it left?)
            const V2d p = r[i], d = r[(i + 1) % r.size()] - p;
            double lo = 0, hi = 1;
            for (const auto& [at, by, from, to] : {std::array<double, 4>{p.x, d.x, x0, x1}, std::array<double, 4>{p.y, d.y, y0, y1}}) {
                if (std::fabs(by) < 1e-12) {
                    if (at <= from || at >= to) hi = -1;
                    continue;
                }
                const double a0 = (from - at) / by, a1 = (to - at) / by;
                lo = (std::max)(lo, (std::min)(a0, a1)), hi = (std::min)(hi, (std::max)(a0, a1));
            }
            if (hi > lo) return false;
        }
        if (q.taken) {
            const int n = 1 + static_cast<int>((a.s1 - a.s0) / 3), m = 1 + static_cast<int>((a.t1 - a.t0) / 3);
            for (int i = 0; i <= n; ++i)
                for (int j = 0; j <= m; ++j)
                    if (q.taken(world(a.s0 - 1 + (a.s1 - a.s0 + 2) * i / n, a.t0 - 1 + (a.t1 - a.t0 + 2) * j / m))) return false;
        }
        return true;
    }
    // The free place nearest to s, t for something w by d, no farther than `reach`
    [[nodiscard]] std::optional<Rect> settle(double s, double t, double w, double d, double gap = 0.7, double reach = 6) const {
        const int n = static_cast<int>(reach);
        for (int k = 0; k <= n; ++k)
            for (int i = -k; i <= k; ++i)
                for (int j = -k; j <= k; j += i == -k || i == k || k == 0 ? 1 : 2 * k)
                    if (const Rect a{s + i - w * 0.5, s + i + w * 0.5, t + j - d * 0.5, t + j + d * 0.5}; fits(a, kRoofEdge, gap)) return a;
        return std::nullopt;
    }
    [[nodiscard]] V2d middle(const Rect& a) const { return world((a.s0 + a.s1) * 0.5, (a.t0 + a.t1) * 0.5); }
};
} // namespace

std::vector<RoofThing> plan_rooftop(const RoofAsk& q) {
    std::vector<RoofThing> out;
    if (q.ring.size() < 3 || q.use == 'x') return out;
    Deck d(q);
    if (d.area < kLeastRoof) return out;
    const double L = d.s1 - d.s0, D = d.t1 - d.t0, sm = (d.s0 + d.s1) * 0.5, tm = (d.t0 + d.t1) * 0.5;
    if ((std::min)(L, D) < 3.5) return out;
    int left = q.most;
    const auto put = [&](const RoofThing& t) {
        const int n = triangles_of(t);
        if (n > left) return false;
        left -= n;
        out.push_back(t);
        return true;
    };
    const auto chance = [&](unsigned salt) { return roll(q.seed, salt); };
    const bool hall = q.use == 's' || (q.floors <= 2 && d.area > 700), office = !hall && (q.use == 'o' || q.use == 'h'), flats = !hall && !office;
    const bool tall = q.floors >= 5;

    // ---- where the aerial is green: a garden, or grass all over ----
    bool garden = false;
    if (q.green) {
        int n = 0, plants = 0;
        const double step = (std::max)(1.5, std::sqrt(d.area / 40));
        for (double s = d.s0 + step * 0.5; s < d.s1; s += step)
            for (double t = d.t0 + step * 0.5; t < d.t1; t += step)
                if (const double e = 1.2; d.fits({s - 0.1, s + 0.1, t - 0.1, t + 0.1}, e, 0)) ++n, plants += q.green(d.world(s, t));
        // (a high roof leans away from where the map has it: only what is green all over)
        if (n >= 6 && plants > n * (q.floors > 8 ? 0.7 : q.floors < 4 ? 0.55 : 0.35))
            for (const double part : {0.92, 0.8, 0.65, 0.5, 0.38}) {
                const double w = L * part - 2 * kRoofEdge * part, h = (D * part - 2 * kRoofEdge * part) * (plants > n * 0.7 ? 1.0 : 0.6);
                const auto a = w < 3 || h < 2.2 ? std::nullopt : d.settle(sm, tm, w, h, 0.5, (std::min)(8.0, D * 0.3));
                if (!a) continue;
                const RoofThing lawn{RoofThing::lawn, d.middle(*a), d.u, w, h, 0.12, 0, 0};
                if (triangles_of(lawn) > left / 2 || !put(lawn)) break;
                garden = true;
                d.used.push_back(*a);
                const double hedge = (std::min)(w, 14.0);
                put({RoofThing::hedge, d.world((a->s0 + a->s1) * 0.5, a->t0 + 0.4), d.u, hedge, 0.6, 0.75, 0.05, 0});
                const int bushes = (std::clamp)(static_cast<int>(w * h / 22), 2, 5);
                for (int i = 0; i < bushes; ++i) {
                    const unsigned k = 140u + static_cast<unsigned>(i) * 3;
                    const double tall_ = 1.2 + 1.4 * chance(k + 2);
                    put({RoofThing::bush, d.world(a->s0 + w * (i + 0.25 + 0.5 * chance(k)) / bushes, a->t0 + h * (0.35 + 0.5 * chance(k + 1))), d.u, tall_ * 0.95, tall_ * 0.95, tall_, 0.05, i % 2});
                }
                break;
            }
    }

    // ---- over the stairs and the lifts ----
    std::vector<RoofThing> huts;
    if (!hall && (tall || (q.habits.walked && q.floors >= 2 && chance(100) < 0.6))) {
        const int n = !tall ? 1 : (std::clamp)(static_cast<int>(std::lround((std::max)(d.area / 520, L / 27))), 1, office ? 2 : 4);
        const bool twin = tall && q.floors >= 9 && D > 12;
        for (int i = 0; i < n; ++i) {
            const double w = !tall ? 2.6 : office ? (std::min)(L * 0.3, 7.5) : twin ? 5.4 : 4.0, h = !tall ? 2.35 : 2.75 + 0.5 * chance(101), deep = (std::min)(!tall ? 3.0 : office || twin ? 4.4 : 3.4, D - 2.4);
            const double s = !tall ? d.s0 + L * (chance(102) < 0.5 ? 0.25 : 0.75) : d.s0 + L * (i + 0.5) / n, t = tm + (D > 11 ? (chance(103) - 0.5) * 2 : 0.0);
            for (const double k : {1.0, 0.7}) {
                const auto a = deep * k < 1.8 ? std::nullopt : d.settle(s, t, w * k, deep * k, 0.7, 7);
                if (!a) continue;
                const RoofThing hut{RoofThing::hut, d.middle(*a), chance(104) < 0.5 ? d.u : d.u * -1.0, w * k, deep * k, h, 0, i};
                if (!put(hut)) break;
                d.used.push_back(*a), huts.push_back(hut);
                break;
            }
        }
    }

    // ---- water tanks: on the hut of a tall building, else on the roof ----
    if (q.tank && !hall && q.floors >= 2) {
        const bool round = q.tank == 'r';
        const int n = round ? (std::clamp)(static_cast<int>(q.floors * d.area / 1100) + 1, 1, 4) : (std::max)(1, static_cast<int>(huts.size()));
        int done = 0;
        for (const RoofThing& hut : huts) {
            if (done >= n) break;
            if (round && tall) {
                const double r = (std::min)({1.05, hut.d * 0.5 - 0.35, hut.w * 0.25 - 0.1});
                for (const double side : {-1.0, 1.0})
                    if (r > 0.45 && done < n && put({RoofThing::drum, hut.c + hut.u * (side * (r + 0.12)), d.u, 2 * r, 2 * r, r * 1.75, hut.h + 0.14, static_cast<int>(chance(110) * 4)})) ++done;
            } else if (!round && tall) {
                const double w = (std::min)(hut.w - 0.5, 4.2), deep = (std::min)(hut.d - 0.5, 3.0);
                if (w > 1.2 && deep > 1.2 && put({RoofThing::cube, hut.c, hut.u, w, deep, 1.7 + 0.5 * chance(111), hut.h + 0.14, 0})) ++done;
            }
        }
        const double r = 0.6 + 0.12 * chance(112);
        const double s = d.s0 + L * (0.15 + 0.7 * chance(113)), t = d.t0 + D * (0.55 + 0.3 * chance(114));
        for (int i = done; i < (round && !tall ? (std::min)(n, 2) : n) && (round || !tall); ++i) {
            const double w = round ? 2 * r : 1.5, deep = round ? 2 * r : 1.5;
            const auto a = d.settle(s + i * (w + 0.35), t, w, deep, 0.25, 5);
            if (!a || !put({round ? RoofThing::drum : RoofThing::cube, d.middle(*a), d.u, w, deep, round ? 1.25 : 1.2, 0.55, static_cast<int>(chance(110) * 4) | 4})) break;
            d.used.push_back(*a);
        }
    }

    // ---- cooling and air: rows of units, a duct along them ----
    {
        const bool cooled = hall || office || q.ac > 0.25f;
        const double size = hall || office ? 1.0 : 0.42;
        const int n = !cooled ? 0 : hall ? (std::clamp)(static_cast<int>(d.area / 380) + 1, 1, 5) : office ? (std::clamp)(static_cast<int>(d.area / 260) + 1, 2, 5) : tall ? 1 + static_cast<int>(q.ac * 4 * chance(120)) : chance(121) < q.ac ? 1 : 0;
        const double w = 2.4 * size + (size < 1 ? -0.1 : 0), deep = size < 1 ? 0.4 : 1.4, h = size < 1 ? 0.72 : 1.35 + 0.4 * chance(122), by = w + (size < 1 ? 0.5 : 1.0);
        for (int m = n; m > 0; m = m > 1 ? m / 2 : 0) {
            const double all = by * m - (by - w);
            const auto a = d.settle(d.s0 + L * (chance(123) < 0.5 ? 0.3 : 0.7), d.t0 + D * (chance(124) < 0.5 ? 0.32 : 0.68), all, deep, 0.9, 7);
            if (!a) continue;
            const double t = (a->t0 + a->t1) * 0.5;
            for (int i = 0; i < m; ++i) put({size < 1 ? RoofThing::split : RoofThing::plant, d.world(a->s0 + by * i + w * 0.5, t), d.u, w, deep, h, size < 1 ? 0.12 : 0.2, i});
            d.used.push_back(*a);
            if (size == 1 && all > 5)
                if (const auto b = d.settle((a->s0 + a->s1) * 0.5, t + 1.6, all, 0.6, 0.2, 2); b && put({RoofThing::duct, d.middle(*b), d.u, all, 0.6, 0.5, 0.35, 0})) d.used.push_back(*b);
            break;
        }
    }

    // ---- skylights of a hall: in rows, as its beams go ----
    if (hall && d.area > 260 && !garden) {
        const bool domes = chance(130) < 0.55;
        const int rows = D > 22 ? 2 : 1, n = (std::clamp)(static_cast<int>(L / (domes ? 9 : 14)), 1, domes ? 6 : 5);
        for (int j = 0; j < rows; ++j)
            for (int i = 0; i < n; ++i) {
                const double w = domes ? 1.5 : 1.9, deep = domes ? 1.5 : (std::min)(8.0, D / rows - 4);
                if (deep < 1.4) continue;
                // (the long ones lie across)
                const auto a = d.settle(d.s0 + L * (i + 0.5) / n, d.t0 + D * (j + 0.5) / rows, w, deep, 0.9, 2);
                if (!a || !put(domes ? RoofThing{RoofThing::dome, d.middle(*a), d.u, w, deep, 0.45, 0, 0} : RoofThing{RoofThing::strip, d.middle(*a), d.v, deep, w, 0.75, 0, 0})) continue;
                d.used.push_back(*a);
            }
    } else if (tall && chance(131) < 0.5) {
        if (const auto a = d.settle(sm + L * (chance(132) - 0.5) * 0.6, tm, 1.2, 1.2, 0.8, 5); a && put({RoofThing::dome, d.middle(*a), d.u, 1.2, 1.2, 0.4, 0, 0})) d.used.push_back(*a);
    }

    // ---- masts ----
    const auto on_hut = [&](double w) { // (on the first hut's corner, or on the roof)
        std::pair<V2d, double> at{{}, -1};
        if (!huts.empty()) return std::pair{huts[0].c + huts[0].u * (huts[0].w * 0.5 - 0.35), huts[0].h + 0.14};
        if (const auto a = d.settle(sm + L * (chance(150) - 0.5) * 0.6, tm + D * (chance(151) - 0.5) * 0.4, w, w, 0.5, 5)) d.used.push_back(*a), at = {d.middle(*a), 0.0};
        return at;
    };
    if (!hall && q.floors >= 9 && chance(152) < 0.35) {
        if (const auto [c, z] = on_hut(0.6); z >= 0) put({RoofThing::lattice, c, d.u, 0.6, 0.6, 5.5 + 4 * chance(153), z, 0});
    } else if (!office && !hall && chance(154) < q.habits.aerial) {
        if (const auto [c, z] = on_hut(0.5); z >= 0) put({RoofThing::aerial, c, norm(V2d{std::cos(chance(155) * 6.28), std::sin(chance(155) * 6.28)}), 1.8, 0.1, 3.4 + chance(156), z, 0});
    }
    if (q.floors >= 6 && chance(157) < 0.16) // (a telephone company's: at the corners)
        for (const V2d at : {V2d{d.s0 + 1.6, d.t0 + 1.6}, V2d{d.s1 - 1.6, d.t1 - 1.6}})
            if (const auto a = d.settle(at.x, at.y, 1.0, 1.0, 0.4, 4); a && put({RoofThing::cell, d.middle(*a), d.u, 1.3, 1.3, 4.2, 0, 0})) d.used.push_back(*a);

    // ---- panels: in rows along the building, to the side the sun is on ----
    const V2d sun{0, q.lat >= 0 ? -1.0 : 1.0};
    if (!garden && chance(160) < q.habits.solar * (hall ? 1.3 : 1.0)) {
        V2d f = d.u;
        for (const V2d x : {d.u * -1.0, d.v, d.v * -1.0})
            if (dot(x, sun) > dot(f, sun)) f = x;
        const V2d row{-f.y, f.x};                          // (right_of(row) is f)
        const bool along = std::fabs(dot(row, d.u)) > 0.7; // the rows lie along the building
        constexpr double kPiece = 4.2, kDeep = 1.55, kEach = 2.3;
        for (int size = hall ? 4 : 3; size > 0; --size) {
            const int pieces = size, rows = (std::max)(1, (std::min)(size, left / (4 * pieces)));
            const double w = kPiece * pieces, deep = kEach * rows - (kEach - kDeep);
            if (left < 4 * pieces) continue;
            const auto a = d.settle(d.s0 + L * (0.3 + 0.4 * chance(161)), tm, along ? w : deep, along ? deep : w, 0.8, 9);
            if (!a) continue;
            const V2d c = d.middle(*a);
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < pieces; ++i) put({RoofThing::solar, c + row * (kPiece * (i + 0.5) - w * 0.5) + f * (kEach * j + kDeep * 0.5 - deep * 0.5), row, kPiece - 0.05, kDeep, 0.75, 0.15, 0});
            d.used.push_back(*a);
            break;
        }
    }

    // ---- a roof that is lived on ----
    if (flats && q.habits.walked && q.floors <= 12) {
        if (chance(170) < q.habits.laundry)
            if (const auto a = d.settle(sm + L * (chance(171) - 0.5) * 0.7, tm + D * (chance(172) - 0.5) * 0.4, 4.0, 0.8, 0.5, 6); a && put({RoofThing::laundry, d.middle(*a), d.u, 4.0, 0.1, 2.0, 0, 0})) d.used.push_back(*a);
        if (chance(173) < 0.14)
            if (const auto a = d.settle(d.s0 + L * 0.25, d.t0 + D * 0.3, 4.4, 3.2, 0.6, 6); a && put({RoofThing::pergola, d.middle(*a), d.u, 4.4, 3.2, 2.4, 0, 0})) d.used.push_back(*a);
        if (!garden && chance(174) < 0.35)
            for (int i = 0; i < 2; ++i)
                if (const auto a = d.settle(d.s0 + L * (0.2 + 0.6 * chance(175u + static_cast<unsigned>(i))), i ? d.t1 - 1.6 : d.t0 + 1.6, 1.2, 1.2, 0.3, 3); a && put({RoofThing::bush, d.middle(*a), d.u, 1.3, 1.3, 1.4, 0, i})) d.used.push_back(*a);
    }

    // ---- dishes at the edge, chimneys of the kitchens and baths ----
    if (!hall && !office)
        for (int i = 0; i < 2; ++i)
            if (chance(180u + static_cast<unsigned>(i)) < q.habits.dish * 0.7)
                if (const auto a = d.settle(d.s0 + L * chance(182u + static_cast<unsigned>(i)), sun.y * d.v.y > 0 ? d.t1 - 1.5 : d.t0 + 1.5, 0.9, 0.9, 0.3, 4); a && put({RoofThing::dish, d.middle(*a), V2d{-sun.y, 0}, 0.85, 0.1, 1.1, 0.25, 0}))
                    d.used.push_back(*a);
    if (tall && flats && !q.habits.walked && D > 7) { // (the kitchens' shafts: a wall of them between every two flats)
        const int n = (std::clamp)(static_cast<int>(L / 9), 1, 6);
        const double off = (chance(186) < 0.5 ? -1 : 1) * (std::min)(D * 0.22, 3.2);
        for (int i = 0; i < n; ++i)
            if (const auto a = d.settle(d.s0 + L * (i + 0.5) / n, tm + off, 1.9, 0.62, 0.5, 2); a && put({RoofThing::stack, d.middle(*a), d.u, 1.9, 0.62, 1.15, 0, 0})) d.used.push_back(*a);
    }
    const int vents = (std::clamp)(static_cast<int>(d.area / 160) + 1, 1, 4);
    for (int i = 0; i < vents; ++i) {
        const unsigned k = 190u + static_cast<unsigned>(i) * 3;
        const double w = 0.45 + 0.25 * chance(k);
        const auto a = d.settle(d.s0 + L * (i + 0.2 + 0.6 * chance(k + 1)) / vents, tm + D * (chance(k + 2) - 0.5) * 0.5, w, w, 0.5, 3);
        if (a && put({RoofThing::vent, d.middle(*a), d.u, w, w, 0.7 + 0.4 * chance(k + 1), 0, 0})) d.used.push_back(*a);
    }
    return out;
}

std::vector<BalconyRow> balcony_rows(double len, Balconies how, unsigned seed) {
    std::vector<BalconyRow> out;
    const int n = bays_of(len);
    if (len < 4.5) return out;
    const double w = len / n, gap = 0.16;
    const auto add = [&](int bay, int bays) { out.push_back({w * bay + gap, w * (bay + bays) - gap, bays}); };
    if (how == Balconies::along && n >= 3) {
        const int in = n >= 6 && roll(seed, 200) < 0.6 ? 1 : 0;
        add(in, n - 2 * in);
    } else if (how == Balconies::pairs && n >= 4) { // a flat's wall, two balconies, a wall...: the same from both ends
        const int each = n >= 7 && roll(seed, 201) < 0.5 ? 5 : 4, k = (std::max)(1, n / each), over = n - k * each;
        for (int i = 0; i < k; ++i) add(over / 2 + i * each + (each - 2) / 2 + (over % 2 && i * 2 >= k ? 1 : 0), 2);
    } else {
        if (n < 3) add(roll(seed, 202) < 0.5 ? 0 : n - 1, 1);
        else {
            const int each = n >= 5 && roll(seed, 203) < 0.4 ? 3 : 2;
            for (int i = 0; i * 2 < n; ++i)
                if (i % each == 1 || (n == 3 && i == 1)) {
                    add(i, 1);
                    if (n - 1 - i != i) add(n - 1 - i, 1);
                }
        }
    }
    std::sort(out.begin(), out.end(), [](const BalconyRow& a, const BalconyRow& b) { return a.s0 < b.s0; });
    return out;
}

} // namespace omsi::routegen
