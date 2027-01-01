#include "routegen/lamp_looks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string_view>

#include "routegen/route_signs.hpp"

namespace omsi::routegen {
namespace {

using F = LampForm;

struct Habit { // what a country's streets are lit with; three numbers: of a quiet street, a collector, an avenue
    const char* cc;
    F quiet, other;    // `others` in a hundred quiet streets have the other one
    int others;
    F busy, park;      // an avenue's; a park's
    int high[3], arm[3], step[3]; // dm, dm, m
    int sodium, warm;  // of a hundred streets; the rest: white LEDs
    bool median;       // an avenue's lamps stand between its halves
    bool europe;       // the old lantern in its old quarters and squares
};
// (what one sees there on the usual street pictures; how many of each kind is a guess, no count was found)
constexpr Habit kHabits[] = {
    {"AR UY PY", F::concrete, F::timber, 45, F::bent, F::globe, {75, 85, 100}, {15, 20, 25}, {32, 32, 36}, 40, 0, true, false},
    {"CL BO PE EC CO VE BR MX GT HN SV NI CR PA CU DO", F::concrete, F::timber, 20, F::bent, F::globe, {75, 85, 100}, {15, 20, 25}, {32, 32, 36}, 45, 0, true, false},
    {"IN PK BD LK NP", F::concrete, F::bent, 15, F::mast, F::globe, {70, 80, 95}, {15, 18, 25}, {30, 30, 34}, 35, 0, true, false},
    {"EG MA DZ TN LY SD NG GH KE UG TZ ET SN CM CI AO MZ ZM ZW CD RW MG ML BF IR IQ SY YE AF", F::concrete, F::timber, 30, F::bent, F::globe, {75, 80, 100}, {15, 18, 25}, {34, 34, 38}, 50, 0, true, false},
    {"ZA NA BW LS SZ", F::timber, F::concrete, 25, F::mast, F::globe, {75, 85, 105}, {15, 20, 25}, {38, 36, 40}, 50, 0, true, false},
    {"ES PT IT GR MT CY AL AD SM VA", F::bent, F::straight, 25, F::bent, F::classic, {70, 85, 100}, {12, 18, 25}, {28, 30, 34}, 30, 35, true, true},
    {"TR IL LB JO", F::bent, F::straight, 20, F::bent, F::globe, {75, 85, 105}, {15, 18, 25}, {30, 32, 36}, 35, 15, true, false},
    {"FR MC PL CZ SK HU SI HR RO BG RS BA MK ME XK LT LV EE", F::straight, F::bent, 20, F::straight, F::classic, {65, 80, 100}, {8, 10, 15}, {30, 32, 35}, 35, 30, true, true},
    {"DE AT CH LI LU NL BE DK SE NO FI IS", F::straight, F::straight, 0, F::straight, F::disc, {55, 75, 100}, {5, 8, 15}, {28, 30, 34}, 12, 40, false, true},
    {"RU UA BY MD KZ KG TJ TM UZ GE AM AZ MN", F::concrete, F::straight, 25, F::straight, F::globe, {80, 85, 100}, {15, 15, 20}, {34, 34, 36}, 40, 0, true, false},
    {"GB IE IM JE GG GI", F::collar, F::collar, 0, F::collar, F::classic, {55, 80, 100}, {5, 8, 12}, {30, 33, 36}, 20, 30, true, true},
    {"US CA PR", F::cobra, F::mast, 25, F::mast, F::acorn, {75, 80, 100}, {20, 25, 30}, {45, 42, 44}, 40, 15, false, false},
    {"AU NZ", F::cobra, F::mast, 25, F::mast, F::disc, {70, 80, 105}, {18, 22, 30}, {45, 42, 44}, 35, 10, true, false},
    {"JP KR TW", F::grid, F::bent, 15, F::bent, F::disc, {56, 60, 100}, {8, 10, 20}, {32, 32, 36}, 0, 10, false, false},
    {"TH VN PH MY ID KH LA MM BN TL", F::grid, F::bent, 15, F::mast, F::globe, {65, 75, 100}, {12, 15, 25}, {34, 34, 36}, 30, 0, true, false},
    {"HK MO SG", F::straight, F::bent, 25, F::straight, F::disc, {75, 85, 100}, {8, 10, 15}, {30, 32, 34}, 25, 20, true, false},
    {"CN", F::straight, F::bent, 25, F::ornate, F::disc, {70, 80, 105}, {10, 12, 22}, {30, 32, 36}, 10, 15, true, false},
    {"AE QA SA KW BH OM", F::bent, F::straight, 20, F::ornate, F::globe, {80, 90, 110}, {15, 18, 25}, {32, 34, 38}, 20, 10, true, false},
};
const Habit& habit_of(const std::string& cc) {
    if (cc.size() == 2)
        for (const auto& h : kHabits)
            if (std::string_view(h.cc).find(cc) != std::string_view::npos) return h;
    return habit_of("DE"); // (nobody told the country: somewhere in Europe, as for the signs)
}

int near5(double dm) { return static_cast<int>(std::lround(dm / 5)) * 5; }
bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

LampLight light_of(const Habit& h, unsigned seed) {
    const int x = static_cast<int>((seed >> 9) % 100);
    return x < h.sodium ? LampLight::sodium : x < h.sodium + h.warm ? LampLight::warm : LampLight::white;
}
unsigned stir(unsigned long long x) {
    x ^= x >> 33, x *= 0xff51afd7ed558ccdull, x ^= x >> 33, x *= 0xc4ceb9fe1a85ec53ull, x ^= x >> 33;
    return static_cast<unsigned>(x);
}

constexpr double kReach = 5.2;  // m: an arm lower than this would hang over the asphalt too low for a lorry
constexpr double kKerb = 0.6, kKerbNarrow = 0.45; // its foot past the asphalt; where the sidewalk is a strip

struct Cells { // points by 24 m
    std::map<std::pair<int, int>, std::vector<int>> at;
    static std::pair<int, int> cell(V2d p) { return {static_cast<int>(std::floor(p.x / 24)), static_cast<int>(std::floor(p.y / 24))}; }
    void add(V2d p, int i) {
        auto& v = at[cell(p)];
        if (v.empty() || v.back() != i) v.push_back(i);
    }
    template <class G> bool any(V2d p, G&& g) const {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = at.find({c.first + a, c.second + b}); it != at.end())
                    for (const int i : it->second)
                        if (g(i)) return true;
        return false;
    }
};
} // namespace

std::string LampLook::stem() const {
    static constexpr const char* kNames[] = {"hormigon", "madera", "curvo", "recto", "collar", "cobra", "alto", "red", "adorno", "antiguo", "globo", "bellota", "disco"};
    static constexpr const char* kLights[] = {"", "_b", "_c", "_s"};
    return std::string("farol_") + kNames[static_cast<int>(form)] + (twin ? "_doble" : "") + "_" + std::to_string(high_dm) + "_" + std::to_string(arm_dm) + kLights[static_cast<int>(light)];
}

LampTold lamp_told(const Tags& t) {
    LampTold o;
    if (const std::string& h = tag(t, "height"); !h.empty()) {
        double m = std::atof(h.c_str());
        if (has(h, "'") || has(h, "ft") || has(h, "feet")) m *= 0.3048;
        if (m >= 2.5 && m <= 16) o.high_dm = near5(m * 10);
    }
    const std::string &mount = tag(t, "lamp_mount"), &on = tag(t, "support"), &type = tag(t, "lamp_type"), &how = tag(t, "light:method"), &c = tag(t, "light:colour");
    if (has(mount, "bent") || has(mount, "curved")) o.mast = 'b';
    else if (has(mount, "straight")) o.mast = 's';
    if (has(on, "power") || has(on, "utility") || has(on, "electric") || has(mount, "power_pole") || has(mount, "utility")) o.mast = 'p';
    for (const std::string* k : {&type, &how}) {
        if (has(*k, "gas")) o.old = true, o.light = LampLight::warm;
        else if (has(*k, "sodium")) o.light = LampLight::sodium;
        else if (o.light == LampLight::none && (has(*k, "LED") || has(*k, "led") || has(*k, "metal") || has(*k, "mercury") || has(*k, "fluorescent"))) o.light = LampLight::white;
    }
    if (c == "orange" || c == "yellow" || c == "amber") o.light = LampLight::sodium;
    else if (has(c, "warm")) o.light = LampLight::warm;
    else if (has(c, "white")) o.light = LampLight::white;
    else if (c.size() == 7 && c[0] == '#') {
        const long v = std::strtol(c.c_str() + 1, nullptr, 16);
        const int blue = static_cast<int>(v & 255);
        o.light = blue < 110 ? LampLight::sodium : blue < 205 ? LampLight::warm : LampLight::white;
    } else if (const int k = std::atoi(c.c_str()); k >= 1500 && k <= 9000) o.light = k < 2400 ? LampLight::sodium : k < 3500 ? LampLight::warm : LampLight::white;
    return o;
}

LampStreet lamp_street(const Edge& e, const std::string& cc) {
    LampStreet s;
    s.cc = cc, s.rank = e.cls.rank, s.road = 2 * e.cls.road_half(), s.foot = e.highway == "pedestrian";
    const std::string& paved = tag(e.tags, "surface");
    const auto starts = [&](const char* k) { return paved.rfind(k, 0) == 0; };
    s.old = e.cls.rank <= 1 && (e.highway == "pedestrian" || starts("sett") || starts("cobblestone") || starts("unhewn_cobblestone"));
    s.rural = !s.old && e.cls.rank <= 1 && (e.highway == "track" || (e.highway == "unclassified" && e.cls.surf == 3) || std::atoi(tag(e.tags, "maxspeed").c_str()) >= 70);
    unsigned long long h = 1469598103934665603ull; // (one kind all along it, though it is cut in two at every crossing)
    if (e.name.empty()) h ^= static_cast<unsigned long long>(e.way) * 0x9E3779B97F4A7C15ull;
    for (const char c : e.name) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    s.seed = stir(h);
    return s;
}

LampLook lamp_look(const LampStreet& s, const LampTold& told) {
    const Habit& h = habit_of(s.cc);
    LampLook l;
    if (told.old || (s.old && h.europe && s.rank < 2 && told.high_dm < 65)) {
        l.form = h.europe || told.old ? F::classic : h.park;
        l.high_dm = told.high_dm ? (std::clamp)(told.high_dm, 30, 60) : 40;
        l.light = told.light != LampLight::none && told.light != LampLight::sodium ? told.light : LampLight::warm;
        return l;
    }
    if (s.foot && !h.europe && !told.high_dm && !told.mast) { // (a "peatonal" has its squares' lamps, no arms over a road)
        l = square_lamp(s.cc, false);
        if (told.light != LampLight::none) l.light = told.light;
        return l;
    }
    // (a street as broad as a collector is lit like one)
    const int k = (std::clamp)(s.rank == 0 && s.road > 11.5 ? 1 : s.rank, 0, 2);
    const bool other = static_cast<int>(s.seed % 100) < h.others;
    l.form = k == 2 ? h.busy : other ? h.other : h.quiet;
    l.high_dm = h.high[k], l.arm_dm = h.arm[k];
    l.light = told.light != LampLight::none ? told.light : s.rural && h.sodium >= 35 ? LampLight::sodium : light_of(h, s.seed);
    if (s.rural && l.form == F::concrete && h.other == F::timber) l.form = F::timber;
    const auto thinnest = [&] { // (a bend needs an arm)
        l.arm_dm = (std::max)(l.arm_dm, l.form == F::bent || l.form == F::mast ? 12 : l.form == F::cobra ? 15 : 0);
    };
    if (told.mast == 'b') l.form = F::bent;
    if (told.mast == 's' && l.form == F::bent) l.form = F::straight, l.arm_dm = (std::min)(l.arm_dm, 10);
    if (told.mast == 'p' && l.form != F::timber) l.form = h.quiet == F::cobra || h.quiet == F::grid ? h.quiet : F::concrete;
    thinnest();
    if (told.high_dm) {
        l.high_dm = (std::clamp)(told.high_dm, 30, 140);
        if (l.high_dm < kReach * 10) l.form = h.park == F::classic ? F::disc : h.park, l.arm_dm = 0; // (nothing of it over the road; an old lantern only where it is old)
        else if (l.high_dm < 65) l.arm_dm = (std::min)(l.arm_dm, 12), thinnest();
    }
    return l;
}

bool usual_median(const std::string& cc) { return habit_of(cc).median; }

LampLook median_look(const LampStreet& s, double half, const LampTold& told) {
    const Habit& h = habit_of(s.cc);
    LampStreet big = s;
    big.rank = 2, big.old = big.rural = big.foot = false;
    LampLook l = lamp_look(big, {told.high_dm < 70 ? 0 : told.high_dm, told.light, told.mast == 'p' ? '\0' : told.mast, false}); // (no wires' pole there)
    if (s.rank < 2 && !told.high_dm) l.high_dm = (std::min)(l.high_dm, h.high[1] + 5);
    l.twin = true;
    l.arm_dm = (std::clamp)((std::max)(near5(half * 10 + 7), l.arm_dm), 15, 45); // (its light over the asphalt of both)
    return l;
}

LampLook square_lamp(const std::string& cc, bool plaza) {
    const Habit& h = habit_of(cc);
    LampLook l;
    l.form = plaza && h.europe ? F::classic : h.park;
    l.high_dm = l.form == F::classic ? 40 : l.form == F::acorn ? 40 : l.form == F::globe ? 35 : 40;
    l.light = l.form == F::classic || l.form == F::acorn || (l.form == F::disc && h.europe) ? LampLight::warm : LampLight::white;
    return l;
}

LampRow lamp_row(const LampStreet& s, const LampLook& l) {
    const Habit& h = habit_of(s.cc);
    LampRow r;
    if (post_top(l.form)) return {22, s.road < 6.5};
    r.step = h.step[(std::clamp)(s.rank == 0 && s.road > 11.5 ? 1 : s.rank, 0, 2)];
    if (s.rural) r.step *= 1.4;
    // the wires' poles go along one side; a narrow street needs no more than one row
    r.one_side = s.road < 9 || ((l.form == F::grid || l.form == F::cobra || l.form == F::timber) && s.road < 14);
    return r;
}

std::vector<std::vector<float>> median_halves(const Network& n) {
    std::vector<std::vector<float>> out(n.edges.size());
    const auto half = [](const Edge& e) { return e.oneway && !e.inner && !e.roundabout && !e.pieces.empty() && e.cls.rank >= 1 && !e.cls.bus_lane && !e.tunnel; };
    struct At {
        int edge;
        V2d p, d;
        double road;
    };
    std::vector<At> at;
    Cells g;
    for (std::size_t i = 0; i < n.edges.size(); ++i) { // (whatever lies between the two halves counts: a busway, a side road)
        const Edge& e = n.edges[i];
        if (e.inner || e.pieces.empty()) continue;
        for (double s = 0; s <= e.length; s += 2) {
            const OnStreet o = on_street(e, s);
            if (o.kind != 0) continue;
            g.add(o.p, static_cast<int>(at.size()));
            at.push_back({static_cast<int>(i), o.p, o.d, e.cls.road_half()});
        }
    }
    const double in = n.left_hand ? 1.0 : -1.0; // the side the other half is on: the driver's
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const Edge& e = n.edges[i];
        if (!half(e)) continue;
        std::vector<float> v;
        bool some = false;
        for (double s = 0; s <= e.length; s += 2) {
            const OnStreet o = on_street(e, s);
            v.push_back(0);
            if (o.kind != 0) continue;
            const At* by = nullptr;
            double free = 1e9;
            (void)g.any(o.p, [&](int k) {
                const At& q = at[static_cast<std::size_t>(k)];
                const V2d w = q.p - o.p;
                const double x = dot(w, right_of(o.d)) * in;
                if (q.edge != static_cast<int>(i) && x > 0 && std::fabs(dot(w, o.d)) < 1.5)
                    if (const double f = x - e.cls.road_half() - q.road; f < free) free = f, by = &q;
                return false;
            });
            if (!by || free < 2 * kMedianLeast || free > 2 * kMedianMost || dot(by->d, o.d) > -0.96) continue;
            const Edge& b = n.edges[static_cast<std::size_t>(by->edge)];
            if (!half(b)) continue;
            // (whose lamps they are: the same answer from both sides)
            const bool mine = std::pair{e.way, static_cast<int>(i)} < std::pair{b.way, by->edge};
            v.back() = static_cast<float>(mine ? free / 2 : -free / 2), some = true;
        }
        if (some) out[i] = std::move(v);
    }
    return out;
}

std::vector<std::vector<LampSpot>> plan_lamps(const Network& n, const std::string& cc, const std::vector<std::vector<LampSpot>>& told, const std::vector<LampKeep>& keep, bool ours) {
    std::vector<std::vector<LampSpot>> out(n.edges.size());
    const auto told_of = [&](std::size_t i) { return i < told.size() ? told[i] : std::vector<LampSpot>{}; };
    if (!ours) {
        for (std::size_t i = 0; i < n.edges.size(); ++i) out[i] = lamp_spots(n.edges[i], told_of(i));
        return out;
    }
    const bool from_middle = usual_median(cc);
    const auto halves = median_halves(n);
    const int inner = n.left_hand ? 1 : -1;
    Cells kept, doubles;
    for (std::size_t i = 0; i < keep.size(); ++i) kept.add(keep[i].p, static_cast<int>(i));
    std::vector<V2d> twins;
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const Edge& e = n.edges[i];
        if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0) continue;
        const double rh = e.cls.road_half();
        const auto half_at = [&](double s) { // of the ground between it and the other half; 0: there is none
            const auto& v = halves[i];
            const auto k = static_cast<std::size_t>((std::max)(0.0, s / 2 + 0.5));
            return k < v.size() ? static_cast<double>(v[k]) : 0.0;
        };
        const auto foot = [&](const LampSpot& l) {
            const OnStreet at = on_street(e, l.s);
            return std::pair{at.p + right_of(at.d) * (l.side * (rh + l.out)), at.d};
        };
        const auto twin = [&](LampSpot l, double half) { // in the middle, one for both
            l.side = inner, l.out = half, l.twin = true;
            const V2d p = foot(l).first;
            if (doubles.any(p, [&](int k) { return len(twins[static_cast<std::size_t>(k)] - p) < 5; })) return; // (mapped once for each half)
            doubles.add(p, static_cast<int>(twins.size())), twins.push_back(p);
            out[i].push_back(l);
        };
        const auto mapped = told_of(i);
        if (enough_lamps(e, mapped)) {
            for (const auto& l : mapped)
                if (const double w = std::fabs(half_at(l.s)); l.mine && l.side == inner && w > 0 && w < 1.6) twin(l, w); // (no room there but for one in the middle)
                else if (l.mine) out[i].push_back(l);
            continue;
        }
        if (unlit(e.tags)) continue;
        const LampStreet st = lamp_street(e, cc);
        const LampRow row = lamp_row(st, lamp_look(st));
        const auto free_at = [&](const LampSpot& l) {
            const auto [p, d] = foot(l);
            return !kept.any(p, [&, p = p, d = d](int k) {
                const LampKeep& q = keep[static_cast<std::size_t>(k)];
                const V2d w = p - q.p;
                return q.across ? std::fabs(dot(w, d)) < q.r && std::fabs(cross(w, d)) < rh + 4 : len(w) < q.r;
            });
        };
        const double last = e.length - 4;
        const auto settle = [&](LampSpot& l) { // a little farther on, or back, where something else is
            const double s = l.s;
            for (const double by : {0.0, 2.0, -2.0, 4.0, -4.0, 6.0, -6.0, 8.0, -8.0})
                if (l.s = s + by; l.s >= 4 && l.s <= last && free_at(l)) return true;
            return false;
        };
        // One row: on that side of it whose outside looks to the north-east, so that it goes on along the same side past the next crossing
        // (whichever way that stretch was drawn); of an avenue's half, on the outside.
        const auto wide = [&](int side) { return side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm; };
        const V2d r = right_of(norm(e.pts.size() > 1 ? e.pts.back() - e.pts.front() : on_street(e, 0).d));
        int near_ = r.x * 0.6 + r.y * 0.8 > 0 ? 1 : -1;
        const bool is_half = !halves[i].empty();
        if (is_half) near_ = -inner;
        int k = 0;
        for (double s = 9; s <= last; s += row.step) {
            const double w = from_middle ? half_at(s) : 0.0;
            if (w != 0) {
                LampSpot l{s, inner, std::fabs(w), true, true};
                const bool room = settle(l); // (a tramway there: both halves find it taken, and have theirs at the kerbs)
                if (w > 0 && room) twin(l, std::fabs(half_at(l.s)) > 0 ? std::fabs(half_at(l.s)) : std::fabs(w));
                if (rh < 6 && room) { ++k; continue; } // (four lanes and more: its sidewalk has its own too)
            }
            int side = row.one_side || is_half ? near_ : (k & 1) ? 1 : -1;
            ++k;
            if (wide(side) < 10) side = -side; // (not on a median with no room for it)
            if (wide(side) < 10) continue;
            LampSpot l{s, side, wide(side) >= 16 ? kKerb : kKerbNarrow};
            if (settle(l)) out[i].push_back(l);
        }
        std::stable_sort(out[i].begin(), out[i].end(), [](const LampSpot& a, const LampSpot& b) { return a.s < b.s; });
    }
    return out;
}

LampLook look_of_spot(const Edge& e, const std::string& cc, const LampSpot& l, const std::vector<LampTold>& told) {
    const LampStreet s = lamp_street(e, cc);
    const LampTold t = l.told >= 0 && l.told < static_cast<int>(told.size()) ? told[static_cast<std::size_t>(l.told)] : LampTold{};
    return l.twin ? median_look(s, l.out, t) : lamp_look(s, t);
}

} // namespace omsi::routegen
