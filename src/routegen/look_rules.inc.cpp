// Part of city_look.cpp: look_rules.hpp
namespace omsi::routegen {

namespace {
constexpr double kPi = 3.14159265358979323846;

unsigned mixed(unsigned x) { // (the storeys, the colour and the picture must not all follow from the same bits)
    x = (x ^ x >> 16) * 0x45d9f3bu;
    x = (x ^ x >> 16) * 0x45d9f3bu;
    return x ^ x >> 16;
}
} // namespace

Use use_of(const std::string& kind, double area) {
    static const std::set<std::string> kWorks{"industrial", "warehouse", "factory", "hangar", "manufacture", "depot", "works", "barn", "garage", "garages", "shed", "roof", "carport", "kiosk", "hut", "service", "parking", "greenhouse",
                                              "farm_auxiliary", "stable", "cowshed", "supermarket"},
        kHomes{"house", "detached", "bungalow", "semidetached_house", "terrace", "cabin", "farm", "villa"}, kFlats{"apartments", "dormitory", "hotel", "office"};
    return kWorks.count(kind) ? Use::works : kHomes.count(kind) ? Use::house : kFlats.count(kind) || (kind == "residential" && area > 300) ? Use::flats : Use::plain;
}

int usual_storeys(const CityLook& l, double area, Use use, unsigned seed) {
    if (l.low_m2 <= 0) return 0;
    const unsigned r = seed >> 4;
    const auto of = [r](int lo, int hi) { return lo + static_cast<int>(r % static_cast<unsigned>((std::max)(1, hi - lo + 1))); };
    if (use == Use::works || area < 30) return 1; // (no shed eight storeys high)
    if (use == Use::flats) {
        const int lo = l.flats_lo, span = l.flats_hi - lo;
        if (area < 250) return of((std::max)(2, (std::min)(l.storeys_lo, 4)), (std::max)(3, (std::min)(l.storeys_hi, 7)));
        if (l.flats_hi <= 14) return of(lo, l.flats_hi);
        // (an estate has blocks of three heights: without a second lift, with it, and towers)
        const unsigned k = r % 10;
        return k < 5 ? lo : k < 8 ? lo + span / 3 : l.flats_hi - static_cast<int>(r / 10 % static_cast<unsigned>(span / 4 + 1));
    }
    if (area < l.low_m2) return of(1, (std::min)(3, l.storeys_lo));
    if (use == Use::house) return of((std::min)(l.storeys_lo, 2), (std::min)(l.storeys_hi, 3));
    return area <= 900 ? of(l.storeys_lo, l.storeys_hi) : (std::clamp)(l.storeys_lo, 2, 3);
}

Rgb usual_wall(const CityLook& l, unsigned seed) { return l.walls.empty() ? Rgb{-1, -1, -1} : l.walls[mixed(seed) % l.walls.size()]; }

Twin twin_of(const std::vector<V2d>& ring) {
    Twin o;
    if (ring.size() < 3) return o;
    double two = 0;
    V2d m{};
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d a = ring[i] - ring[0], b = ring[(i + 1) % ring.size()] - ring[0];
        two += cross(a, b), m = m + (a + b) * cross(a, b);
    }
    o.area = std::fabs(two) * 0.5;
    o.c = std::fabs(two) > 1e-6 ? ring[0] + m * (1 / (3 * two)) : ring[0];
    double least = 1e18;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d d = ring[(i + 1) % ring.size()] - ring[i];
        if (len(d) < 0.5) continue;
        const V2d u = norm(d), n = right_of(u);
        double s0 = 1e18, s1 = -1e18, t0 = 1e18, t1 = -1e18;
        for (const V2d p : ring) s0 = (std::min)(s0, dot(p, u)), s1 = (std::max)(s1, dot(p, u)), t0 = (std::min)(t0, dot(p, n)), t1 = (std::max)(t1, dot(p, n));
        const double a = s1 - s0, b = t1 - t0;
        if (a * b >= least - 1e-6) continue;
        least = a * b;
        const V2d w = a >= b ? u : n;
        o.wide = (std::max)(a, b), o.deep = (std::min)(a, b);
        o.turn = std::atan2(w.y, w.x);
        if (o.turn < 0) o.turn += kPi;
        if (o.turn >= kPi) o.turn -= kPi;
    }
    return o;
}

bool built_in_series(const CityLook& l) { return !l.row && l.id != "paris"; }

std::vector<int> series_of(const std::vector<Twin>& v) {
    constexpr double kFar = 80.0, kAlong = 160.0;
    constexpr std::size_t kNear = 10, kNearAlong = 4, kLeast = 4;
    const int n = static_cast<int>(v.size());
    std::vector<int> out(v.size(), -1);
    const auto same = [](double a, double b, double slack) { return std::fabs(a - b) <= (std::max)(0.08 * (std::max)(a, b), slack); };
    const auto alike = [&](const Twin& a, const Twin& b) { return same(a.area, b.area, 0) && same(a.wide, b.wide, 0.4) && same(a.deep, b.deep, 0.4); };
    const auto level = [](const Twin& a, const Twin& b) {
        const double whole = (std::max)(a.wide, b.wide) < 1.12 * (std::max)(0.1, (std::min)(a.deep, b.deep)) ? kPi / 2 : kPi; // (a square points four ways)
        return std::fabs(std::remainder(a.turn - b.turn, whole)) < 0.16;
    };
    const auto cell = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / kFar)), static_cast<int>(std::floor(p.y / kFar))}; };
    std::map<std::pair<int, int>, std::vector<int>> at;
    std::map<int, std::vector<int>> on;
    for (int i = 0; i < n; ++i) {
        const Twin& t = v[static_cast<std::size_t>(i)];
        at[cell(t.c)].push_back(i);
        if (t.street >= 0) on[t.street].push_back(i);
    }
    // the nearest houses of each: twins have a twin among them. (Two like outlines far apart in a town of all sizes are chance.)
    std::vector<std::vector<int>> beside(v.size());
    std::vector<std::pair<double, int>> d;
    for (int i = 0; i < n; ++i) {
        const Twin& t = v[static_cast<std::size_t>(i)];
        const auto take = [&](const std::vector<int>& from, double far_) {
            for (const int j : from) {
                const Twin& o = v[static_cast<std::size_t>(j)];
                if (const double q = len(o.c - t.c); j != i && q <= far_ && o.area > 0.4 * t.area) d.emplace_back(q, j); // (not the sheds between them)
            }
        };
        const auto keep = [&](std::size_t most) {
            std::sort(d.begin(), d.end(), [&](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : v[static_cast<std::size_t>(a.second)].id < v[static_cast<std::size_t>(b.second)].id; });
            for (std::size_t k = 0; k < d.size() && k < most; ++k)
                if (const Twin& o = v[static_cast<std::size_t>(d[k].second)]; same(t.area, o.area, 0.2 * t.area) && level(t, o)) beside[static_cast<std::size_t>(i)].push_back(d[k].second);
            d.clear();
        };
        const auto c = cell(t.c);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = at.find({c.first + x, c.second + y}); it != at.end()) take(it->second, kFar);
        keep(kNear);
        if (t.street >= 0) take(on[t.street], kAlong), keep(kNearAlong);
    }
    std::vector<int> order(v.size());
    for (int i = 0; i < n; ++i) order[static_cast<std::size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return v[static_cast<std::size_t>(a)].id < v[static_cast<std::size_t>(b)].id; });
    std::vector<int> seen(v.size(), -1);
    int round = 0, made = 0;
    const auto flood = [&](int first) { // (all are measured against the first one: a row does not change its size on the way)
        std::vector<int> all{first};
        seen[static_cast<std::size_t>(first)] = ++round;
        for (std::size_t k = 0; k < all.size(); ++k)
            for (const int j : beside[static_cast<std::size_t>(all[k])])
                if (seen[static_cast<std::size_t>(j)] != round && out[static_cast<std::size_t>(j)] < 0 && alike(v[static_cast<std::size_t>(first)], v[static_cast<std::size_t>(j)])) seen[static_cast<std::size_t>(j)] = round, all.push_back(j);
        return all;
    };
    for (const int i : order) {
        if (out[static_cast<std::size_t>(i)] >= 0) continue;
        auto all = flood(i);
        if (all.size() < 3) continue;
        // again from the one of middling size
        std::sort(all.begin(), all.end(), [&](int a, int b) { return std::pair{v[static_cast<std::size_t>(a)].area, v[static_cast<std::size_t>(a)].id} < std::pair{v[static_cast<std::size_t>(b)].area, v[static_cast<std::size_t>(b)].id}; });
        if (const int mid = all[all.size() / 2]; mid != i)
            if (auto more = flood(mid); more.size() >= all.size()) all = std::move(more);
        if (all.size() < kLeast) continue;
        for (const int j : all) out[static_cast<std::size_t>(j)] = made;
        ++made;
    }
    return out;
}

std::size_t same_front(const std::vector<double>& wide, double wall, unsigned seed) {
    if (wide.empty()) return 0;
    std::vector<std::size_t> ok;
    std::size_t best = 0;
    double least = 1e18;
    for (std::size_t i = 0; i < wide.size(); ++i) {
        const double w = (std::max)(0.5, wide[i]), n = (std::max)(1.0, std::round(wall / w)), off = std::fabs(std::log(wall / (w * n)));
        // (a house is one picture wide where there is one; only a long slab is made of whatever repeats)
        const bool whole = n < 1.5 && off < 0.22, had = wall < 26 && !ok.empty() && std::round(wall / (std::max)(0.5, wide[ok[0]])) < 1.5;
        if (whole && !had && wall < 26) ok.clear();
        if (whole || (off < 0.14 && !had)) ok.push_back(i);
        if (off < least) least = off, best = i;
    }
    return ok.empty() ? best : ok[mixed(seed) % ok.size()];
}

} // namespace omsi::routegen
