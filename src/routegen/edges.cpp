#include "routegen/edges.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <numeric>
#include <system_error>

#include "routegen/edges_sheet.hpp"

namespace omsi::routegen::edges {

namespace fs = std::filesystem;

unsigned mix(std::int64_t a, std::int64_t b) {
    std::uint64_t x = static_cast<std::uint64_t>(a) * 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(b) + 0x7F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31;
    x *= 0x94D049BB133111EBull;
    return static_cast<unsigned>(x ^ (x >> 29));
}
double part(unsigned seed, unsigned salt) { return static_cast<double>(mix(seed, static_cast<std::int64_t>(salt) + 100) & 0xffffff) / 16777216.0; }

// ---- what a part of the world does ----

Realm realm_of(double la, double lo) {
    // (coarse boxes: what is wanted is a habit of building, not a border)
    if (lo < -30) {
        if (lo > -34 && la > 30) return Realm::europe;
        static constexpr double kRio[][2] = {{-125, 32.53}, {-117.12, 32.53}, {-114.8, 32.6}, {-111.1, 31.33}, {-108.21, 31.33}, {-108.2, 31.78}, {-106.5, 31.76}, {-104.5, 29.6}, {-103.1, 28.98},
                                             {-102.3, 29.88}, {-101.4, 29.77}, {-100.3, 28.3}, {-99.5, 27.5}, {-99.1, 26.4}, {-97.15, 25.95}, {-97.1, 24.4}, {-79.5, 24.4}, {-79.4, 28.0}, {-30, 34.0}};
        if (lo < -125) return la < 15 ? Realm::oceania : Realm::north_america;
        double north = 34;
        for (std::size_t i = 1; i < std::size(kRio); ++i)
            if (lo >= kRio[i - 1][0] && lo <= kRio[i][0]) north = kRio[i - 1][1] + (kRio[i][1] - kRio[i - 1][1]) * (lo - kRio[i - 1][0]) / (kRio[i][0] - kRio[i - 1][0]);
        return la >= north ? Realm::north_america : la < -17.5 && lo < (la > -27 ? -57.0 : -52.9) ? Realm::southern_cone : Realm::latin_america;
    }
    if ((la > 50.5 && la < 61.5 && lo < 1.4 && lo > -11) || (la > 51.3 && la < 56 && lo >= 1.4 && lo < 1.9) || (la > 49.8 && la <= 50.5 && lo < -2.5 && lo > -7)) return Realm::britain;
    if (la < -10.5 && lo > 110) return Realm::oceania;
    if (la < 14 && lo > 141) return Realm::oceania;
    if (lo < 63 && la < 39.5) {
        const bool canaries = la > 27 && la < 33.6 && lo < -13.2;
        const bool africa = lo < 11.5 ? la < 35.95 || (la < 37.4 && lo > -2.2) : lo < 34.2 ? la < 33.2 : la < 12.0 ? lo < 52 : lo < 35.0 + (28.0 - la) * 0.57;
        if (africa && !canaries) return Realm::africa;
        if (lo >= 34.2 && la < 36.4 && !(la > 34.4 && lo < 34.8)) return Realm::gulf;
        if (lo >= 44.5) return Realm::gulf;
    }
    if (lo >= 60.9 && lo < 92.7 && la < (lo < 73.5 ? 37.2 : lo < 80 ? 35.5 : 27.9)) return Realm::south_asia;
    if (lo >= 92.7 && lo < 141 && la < 28.5) {
        const bool china = (la > 18 && la < 20.3 && lo > 108.5 && lo < 111.2) || (la > 21.5 && lo > 98.5) || (la > 20.0 && lo > 108.0 && lo < 118.5) || (la > 21.8 && lo > 118.5);
        return china ? Realm::east_asia : Realm::south_east_asia;
    }
    if (la > 18 && la < 54 && lo >= 73) return Realm::east_asia;
    if (lo > 14.1 && la > (lo < 20 ? 47.0 : lo < 26 ? 41.5 : 42.0)) return la > 54.6 && lo < 24.0 ? Realm::europe : Realm::east_europe; // (not the Nordic countries)
    return Realm::europe;
}
Habits habits_of(Realm r) {
    Habits h;
    switch (r) {
    case Realm::latin_america: h.plot_walls = 0.45, h.bare_blocks = 0.40, h.median_rail = 0.35, h.stone = false; break;
    case Realm::southern_cone: h.plot_walls = 0.20, h.wall_hi = 2.3, h.bare_blocks = 0.35, h.median_rail = 0.35, h.stone = false; break;
    case Realm::africa: h.plot_walls = 0.85, h.wall_lo = 2.1, h.wall_hi = 2.7, h.bare_blocks = 0.35, h.median_rail = 0.35, h.stone = false, h.dry = true; break;
    case Realm::gulf: h.plot_walls = 0.92, h.wall_lo = 2.3, h.wall_hi = 3.0, h.bare_blocks = 0.06, h.median_rail = 0.45, h.white_rail = true, h.stone = false, h.dry = true; break;
    case Realm::south_asia: h.plot_walls = 0.80, h.wall_lo = 1.9, h.wall_hi = 2.5, h.bare_blocks = 0.25, h.median_rail = 0.65, h.white_rail = true, h.stone = false; break;
    case Realm::south_east_asia: h.plot_walls = 0.50, h.wall_lo = 1.7, h.wall_hi = 2.2, h.bare_blocks = 0.25, h.median_rail = 0.45, h.white_rail = true, h.stone = false; break;
    case Realm::east_asia: h.median_rail = 0.90, h.white_rail = true, h.stone = false; break;
    case Realm::britain: h.median_rail = 0.55, h.boards = 0.65; break;
    case Realm::north_america: h.median_rail = 0.15, h.stone = false, h.boards = 0.55; break;
    case Realm::oceania: h.median_rail = 0.20, h.stone = false, h.boards = 0.65; break;
    case Realm::east_europe: h.median_rail = 0.45, h.stone = false; break;
    case Realm::europe: break;
    }
    return h;
}

// ---- medians ----

MedianRun::What median_kind(double wide, int rank, bool bus, unsigned seed, const Habits& h) {
    if (wide < 0.35) return MedianRun::bare;
    if (rank >= 3) return wide > 9 ? MedianRun::trees : wide > 3.2 || part(seed, 1) < 0.4 ? MedianRun::beam : wide < 0.7 ? MedianRun::bare : MedianRun::barrier;
    if (bus && wide < 1.8) return MedianRun::bare; // (a bus road's: its own stations and kerbs are there)
    if (wide < 1.5) {
        if (rank == 0) return MedianRun::bare;
        return part(seed, 2) < h.median_rail * (rank == 1 ? 0.6 : 1.0) ? MedianRun::railing : MedianRun::bare;
    }
    return wide < 4.0 ? MedianRun::shrubs : MedianRun::trees;
}

std::vector<MedianRun> find_medians(const std::vector<Strip>& s, const std::vector<int>& mine, const Lie& lie, const Habits& h) {
    std::vector<MedianRun> out;
    constexpr double kGrid = 24, kWidest = 40;
    const auto cell = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / kGrid)), static_cast<int>(std::floor(p.y / kGrid))}; };
    std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> grid;
    for (const int i : mine)
        for (std::size_t k = 0; k < s[static_cast<std::size_t>(i)].at.size(); ++k) grid[cell(s[static_cast<std::size_t>(i)].at[k].p)].push_back({i, static_cast<int>(k)});
    for (const int i : mine) {
        const Strip& a = s[static_cast<std::size_t>(i)];
        if (!a.oneway || a.round) continue;
        for (const int side : {-1, 1}) {
            struct Found {
                Median m;
                int with = -1;
            };
            std::vector<Found> v(a.at.size());
            for (std::size_t k = 0; k < a.at.size(); ++k) {
                const Place& p = a.at[k];
                if (!p.level || p.cross) continue;
                const V2d r = right_of(p.d) * static_cast<double>(side);
                double best = 1e9;
                int with = -1;
                const Place* there = nullptr;
                const auto c = cell(p.p);
                for (int x = -2; x <= 2; ++x)
                    for (int y = -2; y <= 2; ++y)
                        if (const auto it = grid.find({c.first + x, c.second + y}); it != grid.end())
                            for (const auto& [j, n] : it->second) {
                                if (j == i) continue;
                                const Place& q = s[static_cast<std::size_t>(j)].at[static_cast<std::size_t>(n)];
                                const V2d to = q.p - p.p;
                                if (std::fabs(dot(to, p.d)) > 4.5 || dot(to, r) <= 0 || std::fabs(dot(p.d, q.d)) < 0.94) continue;
                                const double across = cross(to, q.d) / cross(r, q.d); // (straight across to its middle line)
                                const double wide = across - p.road - q.road;
                                if (wide > -1.0 && (wide < best - 0.01 || (wide < best + 0.01 && there && std::fabs(dot(to, p.d)) < std::fabs(dot(there->p - p.p, p.d))))) best = wide, with = j, there = &q; // (and of its places the one straight across)
                            }
                // the nearest beside it must be the other half: one way too, on the ground, of one height with it
                if (with < 0 || best < 0.35 || best > kWidest || with < i) continue;
                const Strip& b = s[static_cast<std::size_t>(with)];
                if (!b.oneway || b.round || !there->level || there->cross || std::fabs(there->z - p.z) > (std::max)(0.4, best * 0.25)) continue;
                Found& f = v[k];
                f.with = with;
                f.m.d = p.d, f.m.p = p.p + r * (p.road + best * 0.5), f.m.wide = best;
                f.m.z = (p.z + there->z) * 0.5, f.m.tilt = (there->z - p.z) * side;
                const double walks[2] = {side < 0 ? p.left : p.right, dot(there->d, p.d) * side > 0 ? there->left : there->right};
                f.m.kerb = (std::min)(walks[0], walks[1]);
                if (!lie.open(f.m.p, (std::min)(1.2, best * 0.4)) || lie.street(f.m.p).side < best * 0.5 - 0.7) f.with = -1; // (a street crosses there)
            }
            for (std::size_t k = 0; k < v.size();) {
                if (v[k].with < 0) {
                    ++k;
                    continue;
                }
                std::size_t e = k + 1;
                while (e < v.size() && v[e].with >= 0 && std::fabs(v[e].m.wide - v[e - 1].m.wide) < 1.4) ++e;
                // (the last place at either end stays bare: one sees round it there)
                const std::size_t from = k + 1, to = e > 0 ? e - 1 : e;
                k = e;
                if (to < from + 3) continue;
                const Strip& b = s[static_cast<std::size_t>(v[from].with)];
                const unsigned seed = (std::min)(a.seed, b.seed);
                const int rank = (std::max)(a.rank, b.rank);
                std::vector<MedianRun::What> kind;
                for (std::size_t q = from; q < to; ++q) {
                    double w = 0, n = 0;
                    for (std::size_t x = q >= from + 2 ? q - 2 : from; x < (std::min)(to, q + 3); ++x) w += v[x].m.wide, n += 1;
                    kind.push_back(median_kind(w / n, rank, a.bus || b.bus, seed, h));
                }
                for (std::size_t q = 0; q < kind.size();) {
                    std::size_t z = q + 1;
                    while (z < kind.size() && kind[z] == kind[q]) ++z;
                    if (z - q < 3 && q > 0) { // (a pinch: as what comes before it, unless that needs the room)
                        if (kind[q] > kind[q - 1]) kind[q] = kind[q - 1];
                        z = q + 1;
                    }
                    q = z;
                }
                for (std::size_t q = 0; q < kind.size();) {
                    std::size_t z = q + 1;
                    while (z < kind.size() && kind[z] == kind[q]) ++z;
                    if (z - q >= 3 && kind[q] != MedianRun::bare) {
                        MedianRun r;
                        r.what = kind[q], r.seed = seed;
                        for (std::size_t x = q; x < z; ++x) r.at.push_back(v[from + x].m);
                        out.push_back(std::move(r));
                    }
                    q = z;
                }
            }
        }
    }
    return out;
}

std::vector<Stem> median_trees(const MedianRun& r) {
    std::vector<Stem> out;
    if (r.what != MedianRun::trees || r.at.size() < 3) return out;
    const double step = 8.0 + 3.0 * part(r.seed, 11);
    double left = 3.0, all = 0, s = 0;
    for (std::size_t i = 1; i < r.at.size(); ++i) all += len(r.at[i].p - r.at[i - 1].p);
    int n = 0;
    for (std::size_t i = 0; i + 1 < r.at.size(); ++i) {
        const Median &a = r.at[i], &b = r.at[i + 1];
        const double l = len(b.p - a.p);
        for (; left < l; left += step, ++n) {
            const double t = left / l, w = a.wide + (b.wide - a.wide) * t;
            if (s + left > all - 3) break;
            const unsigned h = mix(static_cast<std::int64_t>(r.seed) * 31 + n, static_cast<std::int64_t>(std::llround(a.p.x)));
            const V2d side = right_of(a.d);
            const double z = a.z + (b.z - a.z) * t + 0.30;
            const V2d p = a.p + (b.p - a.p) * t + a.d * ((part(h, 1) - 0.5) * 1.4);
            if (w < 11) out.push_back({p + side * ((part(h, 2) - 0.5) * 0.3), z, h}); // one row, two in a wide one
            else out.push_back({p + side * ((n % 2 ? 1 : -1) * w * 0.24), z, h});
        }
        left -= l, s += l;
    }
    return out;
}

// ---- a street's outer side ----

std::vector<Side> measure_side(const Strip& s, bool right, const Lie& lie) {
    std::vector<Side> v(s.at.size());
    double run = 0;
    for (std::size_t i = 0; i < s.at.size(); ++i) {
        const Place& p = s.at[i];
        Side& o = v[i];
        if (i) run += len(p.p - s.at[i - 1].p);
        const double w = right ? p.right : p.left;
        o.s = run, o.walk = w > 0;
        o.out = right_of(p.d) * (right ? 1.0 : -1.0);
        o.foot = p.p + o.out * (p.road + (w > 0 ? w : 0.9)), o.z = p.z + (w > 0 ? 0.25 : 0.05);
        if (!p.level) continue;
        o.near_rise = lie.hill(o.foot + o.out * 7.0) - o.z;
        const double far_ = lie.ground(o.foot + o.out * 10.0) - o.z;
        if (o.near_rise < 1.2 && far_ < 1.0 && o.near_rise > -1.5) continue; // (flat: nothing to do, and nothing to ask)
        if (const Near n = lie.street(o.foot + o.out * 0.5); n.gap < (w > 0 ? 0.25 : 0.6)) continue; // another one's asphalt
        int g = 1;
        for (; g <= kDeep; ++g) {
            const V2d q = o.foot + o.out * static_cast<double>(g);
            if (!lie.open(q, 0.7) || (g >= 2 && lie.street(q).gap < 0.8)) break;
            o.rise.push_back(static_cast<float>(lie.ground(q) - o.z));
        }
        o.open = g - 1;
        int yes = 0, no = 0, leaves = 0;
        for (double q = 1.5; q <= (std::min)(o.open, 7.5); q += 2) {
            const int k = lie.grows(o.foot + o.out * q);
            yes += k > 0, no += k == 0, leaves += k == 2;
        }
        o.green = yes + no == 0 ? -1 : yes >= no, o.wild = leaves * 2 >= (std::max)(1, yes);
    }
    return v;
}

void shape_side(std::vector<Side>& v) {
    const std::size_t n = v.size();
    const auto at = [](const Side& q, double g) { // the ground g metres out, over the sidewalk
        if (q.rise.empty()) return 0.0;
        const int k = (std::clamp)(static_cast<int>(std::lround(g)) - 1, 0, static_cast<int>(q.rise.size()) - 1);
        return static_cast<double>(q.rise[static_cast<std::size_t>(k)]);
    };
    for (Side& q : v) q.deep = q.open >= 3 ? (std::min)(q.open - 0.3, static_cast<double>(kDeep)) : 0;
    for (int pass = 0; pass < 6; ++pass) { // even along the street, and not over itself inside a bend
        for (std::size_t i = 1; i < n; ++i) v[i].deep = (std::min)(v[i].deep, v[i - 1].deep > 0 ? v[i - 1].deep + 3.0 : 99.0);
        for (std::size_t i = n; i-- > 1;) v[i - 1].deep = (std::min)(v[i - 1].deep, v[i].deep > 0 ? v[i].deep + 3.0 : 99.0);
        for (std::size_t i = 1; i < n; ++i) {
            Side &a = v[i - 1], &b = v[i];
            if (a.deep <= 0 || b.deep <= 0) continue;
            const V2d d = b.foot - a.foot, e = d + b.out * b.deep - a.out * a.deep;
            if (dot(d, e) < 0.35 * dot(d, d)) a.deep *= 0.75, b.deep *= 0.75;
        }
    }
    std::vector<double> want(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        Side& q = v[i];
        q.back = (std::max)(0.0, at(q, q.deep));
        q.guard = q.near_rise <= -1.8 && q.open >= 3.5 && at(q, (std::min)(q.open, 11.0)) <= -0.7;
        if (q.deep < 3 || !(q.near_rise >= 1.5 || (q.deep <= 12 && q.back >= 1.8))) continue;
        double h = (std::clamp)(q.back - (q.green == 1 ? 0.35 : 0.15) * q.deep, 0.0, 4.0);
        if ((q.back - h) / q.deep > 0.9) h = (std::min)(q.back - 0.9 * q.deep, 6.5);
        want[i] = h;
    }
    for (std::size_t i = 0; i < n; ++i) { // the mean of what is round it: a wall is not up and down with every metre of the ground
        if (v[i].deep < 3) continue;
        double sum = 0, k = 0;
        for (std::size_t j = i >= 3 ? i - 3 : 0; j < (std::min)(n, i + 4); ++j)
            if (v[j].deep >= 3) sum += want[j], k += 1;
        const double h = k > 0 ? sum / k : 0;
        v[i].high = h >= 0.7 ? (std::min)(h, v[i].back + 0.2) : 0;
        if (v[i].high < 0.7) v[i].high = 0;
    }
    const auto drop_short = [&](auto&& on, auto&& off, double least) {
        for (std::size_t i = 0; i < n;) {
            if (!on(v[i])) {
                ++i;
                continue;
            }
            std::size_t e = i + 1;
            while (e < n && on(v[e])) ++e;
            if (v[e - 1].s - v[i].s < least)
                for (std::size_t j = i; j < e; ++j) off(v[j]);
            i = e;
        }
    };
    drop_short([](const Side& q) { return q.high > 0; }, [](Side& q) { q.high = 0; }, 8);
    for (std::size_t i = 0; i < n; ++i) { // it comes down towards its ends
        if (v[i].high <= 0) continue;
        if (i == 0 || v[i - 1].high <= 0) v[i].high = (std::min)(v[i].high, 1.0);
        else v[i].high = (std::min)(v[i].high, v[i - 1].high + 0.18 * (v[i].s - v[i - 1].s));
    }
    for (std::size_t i = n; i-- > 0;) {
        if (v[i].high <= 0) continue;
        if (i + 1 == n || v[i + 1].high <= 0) v[i].high = (std::min)(v[i].high, 1.0);
        else v[i].high = (std::min)(v[i].high, v[i + 1].high + 0.18 * (v[i + 1].s - v[i].s));
    }
    drop_short([](const Side& q) { return q.guard; }, [](Side& q) { q.guard = false; }, 10);
}

// ---- a line of something ----

std::vector<Piece2> perimeter(const std::vector<V2d>& ring, double step, const std::function<bool(V2d)>& keep, bool closed) {
    std::vector<Piece2> out;
    double run = 0;
    for (std::size_t i = 0; i + (closed ? 0 : 1) < ring.size(); ++i) {
        const V2d a = ring[i], b = ring[(i + 1) % ring.size()];
        const double l = len(b - a);
        if (l < 0.05) continue;
        const int n = (std::max)(1, static_cast<int>(std::ceil(l / step - 0.2)));
        const V2d d = (b - a) * (1.0 / n);
        for (int k = 0; k < n; ++k) {
            const V2d p = a + d * static_cast<double>(k), q = p + d;
            if (keep(p + d * 0.04) && keep(p + d * 0.5) && keep(p + d * 0.96)) out.push_back({p, q, run + l * k / n});
        }
        run += l;
    }
    return out;
}

Fence fence_of(const Tags& t, double area, bool grass_park) {
    Fence f;
    const std::string &e = tag(t, "leisure"), &am = tag(t, "amenity");
    if (tag(t, "indoor") == "yes" || tag(t, "covered") == "yes" || !tag(t, "building").empty()) return f;
    if (e == "playground") {
        if (area > 40 && area < 6000) f.look = Fence::town, f.high = 1.0;
        return f;
    }
    if (am == "school" || am == "kindergarten" || e == "schoolyard") {
        if (area > 250) f.look = Fence::iron, f.high = 1.9;
        return f;
    }
    if (e != "pitch" || area < 60) return f;
    const std::string &sp = tag(t, "sport"), &su = tag(t, "surface");
    const auto has = [&](const char* w) { return sp.find(w) != std::string::npos; };
    const bool lawn = su == "grass" || su == "dirt" || su == "ground" || su == "sand" || su == "earth";
    if (has("tennis") || has("padel")) return f.look = Fence::link, f.high = 3.0, f;
    if (has("basketball") || has("multi") || has("futsal") || has("handball") || has("volleyball") || has("five_a") || has("five-a")) {
        if (!lawn && area < 3000) f.look = Fence::link, f.high = has("volleyball") ? 3.0 : 4.0;
        return f;
    }
    if (has("soccer")) {
        if (area < 1900 && !(lawn && grass_park)) f.look = Fence::link, f.high = 4.0;
        else if (area < 4500 && !grass_park) f.look = Fence::link, f.high = 4.0, f.ends_only = true;
        return f;
    }
    if (sp.empty() && !lawn && !su.empty() && area < 1900) f.look = Fence::link, f.high = 3.0; // (of asphalt, of plastic grass)
    return f;
}

// ---- what the map says stands there ----

Barrier barrier_of(const Tags& t, unsigned seed, const Habits& h) {
    Barrier b;
    const std::string &k = tag(t, "barrier"), &of = tag(t, "material");
    const auto off = [&](const char* n) { return !tag(t, n).empty() && tag(t, n) != "no" && tag(t, n) != "0"; };
    if (off("indoor") || off("tunnel") || off("bridge") || off("layer") || off("level") || tag(t, "location") == "underground" || tag(t, "area") == "yes") return b;
    const auto metres = [&](const char* n, double usual, double lo, double hi, bool* said = nullptr) {
        const std::string& s = tag(t, n);
        const double v = s.find_first_of("'f") == std::string::npos ? std::atof(s.c_str()) : 0; // (feet: not read)
        if (v <= 0.05) return usual;
        if (said) *said = true;
        return (std::clamp)(v, lo, hi);
    };
    const auto is = [](const std::string& s, std::initializer_list<const char*> of_) { return std::any_of(of_.begin(), of_.end(), [&](const char* w) { return s.find(w) != std::string::npos; }); };
    if (k == "wall" || k == "city_wall" || k == "retaining_wall") {
        const std::string& w = tag(t, "wall");
        const bool hold = k == "retaining_wall" || w == "retaining";
        const double u = part(seed, 60);
        b.what = hold ? Barrier::hold : Barrier::wall;
        if (is(w, {"dry_stone", "stone", "gabion"}) || is(of, {"stone", "granite", "limestone"}) || k == "city_wall") b.skin = sStone;
        else if (w == "brick" || of == "brick") b.skin = sBrick;
        else if (w == "noise_barrier" || is(w, {"concrete", "jersey"}) || is(of, {"concrete", "cement"})) b.skin = sConcrete;
        else if (hold) b.skin = u < (h.stone ? 0.7 : 0.25) ? sStone : sConcrete;
        else b.skin = u < h.bare_blocks ? sBlocks : h.stone && u > 0.65 ? sStone : u < 0.5 ? sCream : sWhite;
        b.high = metres("height", hold ? 0 : w == "noise_barrier" ? 3.0 : w == "dry_stone" ? 1.1 : k == "city_wall" ? 5.0 : 1.5 + 0.5 * part(seed, 61), 0.3, 7.0, &b.said), b.wide = k == "city_wall" ? 1.4 : hold || b.skin == sStone ? 0.36 : 0.22;
        return b;
    }
    if (k == "hedge") return b.what = Barrier::hedge, b.high = metres("height", 1.2 + 0.6 * part(seed, 61), 0.4, 4.0, &b.said), b.wide = metres("width", 0.8, 0.4, 2.5), b;
    if (k == "guard_rail") return b.what = Barrier::beam, b.high = 0.76, b;
    if (k != "fence") return b;
    const std::string& f = tag(t, "fence_type");
    const double u = part(seed, 60);
    if (is(f, {"wood", "board", "panel", "picket", "plank", "close"}) || of == "wood") b.what = Barrier::boards, b.high = f == "picket" ? 1.0 : 1.7;
    else if (is(f, {"split_rail", "pole", "electric", "temporary", "slate"})) return b;
    else if (is(f, {"railing", "bars", "metal", "iron", "steel"}) || is(of, {"metal", "steel", "iron"})) b.what = Barrier::iron, b.high = 1.5;
    else if (is(f, {"chain", "mesh", "wire"})) b.what = Barrier::link, b.high = f == "barbed_wire" ? 1.2 : 1.8;
    else if (f.empty() && of.empty() && tag(t, "leisure") == "pitch") b.what = Barrier::link, b.high = 3.0; // (the field's own outline)
    else if (f == "concrete" || of == "concrete") b.what = Barrier::wall, b.skin = sConcrete, b.high = 2.0, b.wide = 0.14;
    else b.what = u < h.boards ? Barrier::boards : u < h.boards + (1 - h.boards) * 0.55 ? Barrier::link : Barrier::iron, b.high = b.what == Barrier::iron ? 1.4 : 1.7;
    b.high = metres("height", b.high, 0.5, 5.0, &b.said);
    if (b.what == Barrier::iron && b.high < 1.25) b.what = Barrier::town;
    return b;
}
double way_through(const Tags& n) {
    const std::string& k = tag(n, "barrier");
    if (k == "gate" || k == "lift_gate" || k == "swing_gate" || k == "sliding_gate" || k == "cattle_grid" || k == "entrance" || k == "opening" || k == "hampshire_gate")
        return tag(n, "motor_vehicle") == "no" || tag(n, "foot") == "designated" ? 1.4 : 3.4;
    if (k == "kissing_gate" || k == "wicket_gate" || k == "stile" || k == "turnstile" || k == "full-height_turnstile" || k == "sally_port") return 1.4;
    return tag(n, "entrance").empty() && tag(n, "highway").empty() ? 0 : 1.4;
}

// ---- stairs ----

std::vector<std::pair<std::size_t, std::size_t>> climbs(const std::vector<double>& z) {
    std::vector<std::pair<std::size_t, std::size_t>> out;
    if (z.size() < 2) return out;
    std::vector<std::pair<std::size_t, std::size_t>> todo{{0, z.size() - 1}};
    while (!todo.empty()) {
        const auto [a, b] = todo.back();
        todo.pop_back();
        const double hi = (std::max)(z[a], z[b]), lo = (std::min)(z[a], z[b]);
        std::size_t top = a, low = a;
        for (std::size_t i = a; i <= b; ++i) {
            if (z[i] > z[top]) top = i;
            if (z[i] < z[low]) low = i;
        }
        const std::size_t at = z[top] - hi > 0.8 ? top : lo - z[low] > 0.8 ? low : a; // (over a rise, through a dip)
        if (at > a && at < b) todo.push_back({at, b}), todo.push_back({a, at});
        else out.push_back({a, b});
    }
    return out;
}

bool plan_flight(const std::vector<double>& ground, double step, int count, Flight& f) {
    f = {};
    const std::size_t n = ground.size();
    if (n < 3 || step <= 0) return false;
    const double L = step * static_cast<double>(n - 1), za = ground.front(), zb = ground.back(), H = zb - za;
    if (H < 0.3 || H / L > 1.25) return false; // (no stairs, or a cliff the ground does not know better)
    int steps = (std::max)(2, static_cast<int>(std::lround(H / 0.16)));
    if (count >= 2 && H / count > 0.10 && H / count < 0.22) steps = count;
    double going = 0.29;
    if (steps * going > L * 0.96) steps = (std::max)(2, static_cast<int>(std::floor((std::min)(static_cast<double>(steps), (std::max)(H / 0.20, L * 0.96 / 0.26))))), going = (std::min)(0.29, L * 0.96 / steps);
    const double rise = H / steps, most = rise / going; // how steep it can be
    // as the ground runs, only upwards, begun in time where that is steeper than stairs are
    std::vector<double>& h = f.line;
    h = ground;
    for (std::size_t i = 1; i < n; ++i) h[i] = (std::min)(zb, (std::max)(h[i], h[i - 1]));
    for (std::size_t i = n - 1; i-- > 0;) h[i] = (std::max)(h[i], h[i + 1] - most * step);
    if (h.front() > za + 1e-6) { // (it does not fit so: as steep as its length asks for, all along)
        for (std::size_t i = 0; i < n; ++i) h[i] = (std::min)(h[i], za + most * 1.02 * step * static_cast<double>(i));
        h.back() = zb;
        for (std::size_t i = n - 1; i-- > 0;) h[i] = (std::min)(h[i], h[i + 1]);
    }
    for (std::size_t i = 0; i < n; ++i)
        if (h[i] - ground[i] > 2.6 || ground[i] - h[i] > 1.3) return false;
    f.rise = rise;
    std::size_t i = 0;
    double was = -1;
    for (int k = 0; k < steps; ++k) { // the k-th riser stands where the line has come up to its foot
        const double z = za + k * rise;
        while (i + 1 < n && h[i + 1] <= z + 1e-9) ++i;
        double s = i + 1 < n && h[i + 1] > h[i] ? step * (static_cast<double>(i) + (std::clamp)((z - h[i]) / (h[i + 1] - h[i]), 0.0, 1.0)) : step * static_cast<double>(i);
        s = (std::max)(s, was + going * 0.92);
        s = (std::min)(s, L - (steps - k) * going * 0.90);
        s = (std::max)(s, was + 0.12);
        if (!f.treads.empty()) f.treads.back().s1 = s;
        f.treads.push_back({(std::max)(0.0, s), L, z + rise});
        was = s;
    }
    return true;
}

// ---- drawing ----

namespace {
constexpr double kPi = 3.14159265358979323846;
struct P3 {
    double x = 0, y = 0, z = 0;
};
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
P3 cross3(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len3(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
P3 up_to(V2d p, double z) { return {p.x, p.y, z}; }
struct Uv {
    double u = 0, v = 0;
};
void corner(Pen& q, P3 p, P3 n, Uv t) {
    o3d::Vertex v{};
    v.position[0] = static_cast<float>((p.x - q.c.x) * q.k), v.position[1] = static_cast<float>((p.y - q.c.y) * q.k), v.position[2] = static_cast<float>(p.z - q.z0);
    v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
    v.uv[0] = static_cast<float>(t.u), v.uv[1] = static_cast<float>(t.v);
    q.m.vertices.push_back(v);
}
// four corners against the clock as one looks at it; n: their normals (null: the face's own)
void face(Pen& q, const P3 (&p)[4], const Uv (&t)[4], const P3* n = nullptr) {
    P3 f = cross3(p[2] - p[0], p[3] - p[1]);
    const double l = len3(f);
    if (l < 1e-7) return;
    f = f * (1 / l);
    const auto a = static_cast<std::uint32_t>(q.m.vertices.size());
    for (int i = 0; i < 4; ++i) corner(q, p[i], n ? n[i] : f, t[i]);
    if (len3(cross3(p[1] - p[0], p[2] - p[0])) > 1e-7) q.m.triangles.push_back({a, a + 1, a + 2, 0});
    if (len3(cross3(p[2] - p[0], p[3] - p[0])) > 1e-7) q.m.triangles.push_back({a, a + 2, a + 3, 0});
}
double row_of(const Band& b, double t) { // t metres up a band; a texel and a half stay clear of the next one
    return (b.y + b.h - 1.5 - (b.h - 3.0) * (std::clamp)(t / b.tall, 0.0, 1.0)) / kSheetH;
}
Uv in_cell(const Cell& c, double u, double v) { // 0..1 from its left and its foot
    return {(c.x + 1.0 + (c.w - 2.0) * u) / kSheetW, (c.y + c.h - 1.0 - (c.h - 2.0) * v) / kSheetH};
}
void on_band(Pen& q, P3 a, P3 b, P3 c, P3 d, BandId id, double from, double t0, double t1) { // a, b its foot from the left, c, d its top from the right
    const Band& k = kBands[id];
    const double u0 = from / k.wide, u1 = u0 + len3(b - a) / k.wide, v0 = row_of(k, t0), v1 = row_of(k, t1);
    face(q, {a, b, c, d}, {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}});
}
void on_cell(Pen& q, P3 a, P3 b, P3 c, P3 d, const Cell& k, double u0 = 0, double u1 = 1, double v0 = 0, double v1 = 1) {
    face(q, {a, b, c, d}, {in_cell(k, u0, v0), in_cell(k, u1, v0), in_cell(k, u1, v1), in_cell(k, u0, v1)});
}
// an upright box of one colour: p its foot's middle, d along hl
void post(Pen& q, V2d p, V2d d, double hl, double hw, double z0, double z1, int plain, bool lid = true) {
    const V2d r = right_of(d);
    const V2d c[4] = {p - d * hl + r * hw, p + d * hl + r * hw, p + d * hl - r * hw, p - d * hl - r * hw}; // (its right side first)
    const Cell k = plain_cell(plain);
    for (int i = 0; i < 4; ++i) {
        const V2d a = c[(i + 1) % 4], b = c[i];
        on_cell(q, up_to(a, z0), up_to(b, z0), up_to(b, z1), up_to(a, z1), k);
    }
    if (lid) on_cell(q, up_to(c[3], z1), up_to(c[2], z1), up_to(c[1], z1), up_to(c[0], z1), k);
}
void tube(Pen& q, P3 a, P3 b, double r, int plain) { // a rail: four sides, no ends
    const P3 d = b - a;
    const V2d s = right_of(norm({d.x, d.y})) * r;
    const P3 o[4] = {{s.x, s.y, 0}, {0, 0, r}, {-s.x, -s.y, 0}, {0, 0, -r}};
    const Cell k = plain_cell(plain);
    for (int i = 0; i < 4; ++i) {
        const P3 u = o[i], v = o[(i + 1) % 4];
        on_cell(q, a + u, b + u, b + v, a + v, k);
    }
}
// leaves on a face w by h metres: any piece of the thicket's picture as large
void leafy(Pen& q, const P3 (&p)[4], const P3 (&n)[4], double w, double h, unsigned seed) {
    const double uw = (std::min)(0.98, w / 4.0), vh = (std::min)(0.98, h / 2.0), u = part(seed, 1) * (1 - uw), v = part(seed, 2) * (1 - vh);
    const bool turned = part(seed, 3) < 0.5;
    const double u0 = turned ? u + uw : u, u1 = turned ? u : u + uw;
    face(q, p, {in_cell(kCanopy, u0, v), in_cell(kCanopy, u1, v), in_cell(kCanopy, u1, v + vh), in_cell(kCanopy, u0, v + vh)}, n);
}
// one upright picture of a bush, seen from both sides
void card(Pen& q, V2d p, V2d d, double z, double wide, double high, int kind, bool turned, V2d lean = {0, 0}) {
    const P3 a = up_to(p - d * (wide * 0.5), z), b = up_to(p + d * (wide * 0.5), z), t{lean.x, lean.y, high};
    const Cell& k = kLeaves[kind & 3];
    // (lit as what lies on the ground is: a card that turns its edge to the sun would be black beside its neighbour)
    const P3 up[4] = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    const double u0 = turned ? 1 : 0, u1 = 1 - u0;
    face(q, {a, b, b + t, a + t}, {in_cell(k, u0, 0), in_cell(k, u1, 0), in_cell(k, u1, 1), in_cell(k, u0, 1)}, up);
    face(q, {b, a, a + t, b + t}, {in_cell(k, u1, 0), in_cell(k, u0, 0), in_cell(k, u0, 1), in_cell(k, u1, 1)}, up);
}
const Cell* skin_cell(Skin s) {
    switch (s) {
    case sCream: return &kRender[0];
    case sWhite: return &kRender[1];
    case sOchre: return &kRender[2];
    case sBlue: return &kRender[3];
    case sBlocks: return &kBlock[0];
    case sBrick: return &kBlock[1];
    case sBoards: return &kBoards;
    default: return nullptr;
    }
}
// an upright face of a wall, a and b its foot from the left; its height at either
void wall_face(Pen& q, V2d a, V2d b, double za, double zb, double ha, double hb, Skin skin, double from) {
    const double l = len(b - a);
    if (l < 0.01) return;
    if (const Cell* c = skin_cell(skin)) { // (its picture is 4 m wide)
        for (double s = 0; s < l - 1e-6;) {
            const double u = std::fmod(from + s, 4.0) / 4.0, n = (std::min)(l - s, 4.0 * (1 - u) < 0.02 ? 4.0 : 4.0 * (1 - u)), t0 = s / l, t1 = (s + n) / l;
            const V2d p = a + (b - a) * t0, r = a + (b - a) * t1;
            const double z0 = za + (zb - za) * t0, z1 = za + (zb - za) * t1, h0 = ha + (hb - ha) * t0, h1 = ha + (hb - ha) * t1, u0 = 4.0 * (1 - u) < 0.02 ? 0 : u;
            const double top = (std::min)(1.0, (std::max)(h0, h1) / 2.4);
            on_cell(q, up_to(p, z0), up_to(r, z0 + (z1 - z0)), up_to(r, z1 + h1), up_to(p, z0 + h0), *c, u0, (std::min)(1.0, u0 + n / 4.0), 0, top);
            s += n;
        }
        return;
    }
    const BandId id = skin == sStone ? bStone : bConcrete;
    const double high = (std::max)(ha, hb);
    const int tiers = (std::max)(1, static_cast<int>(std::ceil(high / 2.0 - 0.02)));
    for (int i = 0; i < tiers; ++i) { // one two-metre course over the other, the last one cut
        const double f0 = static_cast<double>(i) * 2.0 / high, f1 = (std::min)(1.0, (i + 1) * 2.0 / high);
        on_band(q, up_to(a, za + ha * f0), up_to(b, zb + hb * f0), up_to(b, zb + hb * f1), up_to(a, za + ha * f1), id, from, 0, (f1 - f0) * high);
    }
}
} // namespace

void begin(o3d::WritableMesh& m) {
    if (!m.materials.empty()) return;
    o3d::Material t{};
    for (float& c : t.fixed.diffuse) c = 1.f;
    t.fixed.power = 5.f;
    t.texture = kSheetTexture;
    m.materials.push_back(std::move(t));
}

void fence(Pen& q, V2d a, V2d b, double za, double zb, Rail look, double high, double from, bool posts) {
    const BandId id = look == rLink ? bLink : look == rTown ? bTown : bIron;
    const Band& k = kBands[id];
    const int tiers = look == rLink ? (std::max)(1, static_cast<int>(std::lround(high / 2.0))) : 1; // (a high one is two nets, one over the other)
    const double u0 = from / k.wide, u1 = u0 + len(b - a) / k.wide, v0 = (k.y + k.h - 0.5) / kSheetH, v1 = (k.y + 0.5) / kSheetH;
    for (int i = 0; i < tiers; ++i) {
        const double h0 = high * i / tiers, h1 = high * (i + 1) / tiers;
        const P3 p0 = up_to(a, za + h0), p1 = up_to(b, zb + h0), p2 = up_to(b, zb + h1), p3 = up_to(a, za + h1);
        face(q, {p0, p1, p2, p3}, {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}});
        face(q, {p1, p0, p3, p2}, {{u1, v0}, {u0, v0}, {u0, v1}, {u1, v1}});
    }
    if (posts) post(q, a, norm(b - a), 0.035, 0.035, za - 0.3, za + high + 0.05, look == rTown ? pWhite : look == rIron ? pGreen : pSteel);
}

void wall(Pen& q, V2d a, V2d b, double za, double zb, double ha, double hb, double thick, Skin skin, double deep, bool coping, double from, int ends) {
    const V2d d = norm(b - a), r = right_of(d) * (thick * 0.5);
    const double l = len(b - a);
    wall_face(q, a + r, b + r, za - deep, zb - deep, ha + deep, hb + deep, skin, from);
    wall_face(q, b - r, a - r, zb - deep, za - deep, hb + deep, ha + deep, skin, 1000.0 - from - l);
    if (ends & 1) wall_face(q, a - r, a + r, za - deep, za - deep, ha + deep, ha + deep, skin, 0.3);
    if (ends & 2) wall_face(q, b + r, b - r, zb - deep, zb - deep, hb + deep, hb + deep, skin, 0.3);
    const double o = coping ? 0.045 : 0, t = coping ? 0.07 : 0;
    const V2d w = right_of(d) * (thick * 0.5 + o), e = d * o;
    const V2d p[4] = {a + w - (ends & 1 ? e : V2d{}), b + w + (ends & 2 ? e : V2d{}), b - w + (ends & 2 ? e : V2d{}), a - w - (ends & 1 ? e : V2d{})};
    const double z[4] = {za + ha, zb + hb, zb + hb, za + ha};
    on_band(q, up_to(p[0], z[0] + t), up_to(p[1], z[1] + t), up_to(p[2], z[2] + t), up_to(p[3], z[3] + t), bCap, from, 0, 0.25);
    if (!coping) return;
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        if ((i == 1 && !(ends & 2)) || (i == 3 && !(ends & 1))) continue;
        on_band(q, up_to(p[i], z[i] - 0.01), up_to(p[j], z[j] - 0.01), up_to(p[j], z[j] + t), up_to(p[i], z[i] + t), bCap, from, 0.14, 0.24);
    }
}

void gate(Pen& q, V2d a, V2d b, double z, double high, int colour, bool pillars) {
    const V2d d = norm(b - a), r = right_of(d);
    const double l = len(b - a);
    const Cell& c = kGates[colour & 3];
    V2d p0 = a, p1 = b;
    if (pillars) {
        for (const auto& [p, s] : {std::pair{a, 1.0}, std::pair{b, -1.0}}) {
            const V2d m = p + d * (s * 0.17);
            wall(q, m - d * 0.17, m + d * 0.17, z, z, high + 0.12, high + 0.12, 0.36, sCream, 0.4, true, 0.4);
        }
        p0 = a + d * 0.34, p1 = b - d * 0.34;
    }
    const double u1 = l < 1.9 ? 0.49 : 1.0; // (one leaf is a door)
    on_cell(q, up_to(p0 + r * 0.02, z + 0.05), up_to(p1 + r * 0.02, z + 0.05), up_to(p1 + r * 0.02, z + high), up_to(p0 + r * 0.02, z + high), c, 0, u1);
    on_cell(q, up_to(p1 - r * 0.02, z + 0.05), up_to(p0 - r * 0.02, z + 0.05), up_to(p0 - r * 0.02, z + high), up_to(p1 - r * 0.02, z + high), c, u1, 0);
}

void hedge(Pen& q, V2d a, V2d b, double za, double zb, double high, double wide, unsigned seed, int ends) {
    const double l = len(b - a);
    if (l < 0.1) return;
    const V2d d = (b - a) * (1 / l), r = right_of(d);
    constexpr int kP = 6;
    static constexpr double kX[kP] = {0.46, 0.52, 0.34, -0.34, -0.52, -0.46}, kZ[kP] = {-0.12, 0.72, 1.0, 1.0, 0.72, -0.12}, kNx[kP] = {1, 0.86, 0.35, -0.35, -0.86, -1}, kNz[kP] = {0, 0.5, 0.94, 0.94, 0.5, 0};
    const int n = (std::max)(1, static_cast<int>(std::lround(l / 1.3)));
    const auto at = [&](int i, int k) { // clipped by hand: nowhere quite even
        const unsigned h = mix(static_cast<std::int64_t>(seed) * 131 + i, k);
        const double t = static_cast<double>(i) / n, z = za + (zb - za) * t, w = wide * (1 + 0.10 * (part(h, 1) - 0.5)), top = high * (1 + (i == 0 || i == n ? 0.0 : 0.12) * (part(h, 2) - 0.5));
        return up_to(a + (b - a) * t + r * (kX[k] * w), z + top * kZ[k]);
    };
    const auto nn = [&](int k) { return P3{r.x * kNx[k], r.y * kNx[k], kNz[k]}; };
    for (int i = 0; i < n; ++i)
        for (int k = 0; k + 1 < kP; ++k) {
            const P3 p[4] = {at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1)};
            // (its leaves go on from face to face: the picture repeats, three lengths to one of it)
            const double u0 = (i % 3) / 3.0, u1 = u0 + 1.0 / 3, up[kP] = {0, 0.84 * high / 2, 0.84 * high / 2 + 0.14, 0.84 * high / 2 + 0.14, 0.84 * high / 2, 0}, t = k == 2 ? wide * 0.34 : 0;
            const double v0 = (std::min)(0.98, up[k]), v1 = (std::min)(0.98, up[k + 1] + t);
            const P3 lean[4] = {nn(k), nn(k), nn(k + 1), nn(k + 1)};
            const double s0 = k < 3 ? u0 : 1 - u0, s1 = k < 3 ? u1 : 1 - u1;
            face(q, p, {in_cell(kCanopy, s0, v0), in_cell(kCanopy, s1, v0), in_cell(kCanopy, s1, v1), in_cell(kCanopy, s0, v1)}, lean);
        }
    for (const int e : {0, 1}) {
        if (!(ends & (1 << e))) continue;
        const int i = e ? n : 0;
        const P3 o{d.x * (e ? 1 : -1), d.y * (e ? 1 : -1), 0.1};
        for (const auto& [x, y] : {std::pair{0, 5}, std::pair{1, 4}}) { // two faces across: from the ground to its shoulder, from there to its top
            const P3 p[4] = {at(i, e ? x : y), at(i, e ? y : x), at(i, e ? y - 1 : x + 1), at(i, e ? x + 1 : y - 1)};
            leafy(q, p, {o, o, o, o}, wide, high * 0.7, mix(seed, 900 + x + e));
        }
    }
}

void bush(Pen& q, Pen* leaves, V2d c, double z, double r, double high, unsigned seed) {
    constexpr int kN = 5;
    static constexpr double kR[3] = {0.62, 0.92, 0.56}, kZ[3] = {-0.10, 0.42, 0.80};
    const double turn = part(seed, 1) * kPi * 2;
    P3 p[3][kN], n[3][kN];
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < kN; ++i) {
            const double a = turn + i * kPi * 2 / kN + k * 0.35, w = r * kR[k] * (0.82 + 0.36 * part(seed, static_cast<unsigned>(10 + k * 8 + i)));
            p[k][i] = {c.x + std::cos(a) * w, c.y + std::sin(a) * w, z + high * kZ[k] * (0.92 + 0.16 * part(seed, static_cast<unsigned>(50 + k * 8 + i)))};
            const double up = k == 0 ? 0.0 : k == 1 ? 0.45 : 0.85, o = std::sqrt(1 - up * up);
            n[k][i] = {std::cos(a) * o, std::sin(a) * o, up};
        }
    const P3 top{c.x, c.y, z + high * 0.95};
    // its leaves go on from face to face: out along the picture and back again
    static constexpr double kAlong[kN] = {0, 0.5, 1.0, 0.74, 0.26}, kUp[3] = {0, 0.40, 0.72};
    const double across = (std::min)(0.9, r * 0.56), tall = (std::min)(0.9, high * 0.5 + r * 0.15), u0 = part(seed, 70) * (0.98 - across), v0 = part(seed, 71) * (0.98 - tall);
    const auto uv = [&](int k, int i) { return in_cell(kCanopy, u0 + across * kAlong[i], v0 + tall * kUp[k]); };
    for (int i = 0; i < kN; ++i) {
        const int j = (i + 1) % kN;
        for (int k = 0; k < 2; ++k) {
            const P3 nn[4] = {n[k][i], n[k][j], n[k + 1][j], n[k + 1][i]};
            face(q, {p[k][i], p[k][j], p[k + 1][j], p[k + 1][i]}, {uv(k, i), uv(k, j), uv(k + 1, j), uv(k + 1, i)}, nn);
        }
        const P3 nn[4] = {n[2][i], n[2][j], {0, 0, 1}, {0, 0, 1}};
        const Uv up = in_cell(kCanopy, u0 + across * 0.5, v0 + tall);
        face(q, {p[2][i], p[2][j], top, top}, {uv(2, i), uv(2, j), up, up}, nn);
    }
    if (!leaves) return;
    const int kind = part(seed, 5) < 0.45 ? 0 : part(seed, 6) < 0.72 ? 1 : 2;
    for (int i = 0; i < 2; ++i) {
        const double a = turn + i * kPi / 2 + part(seed, static_cast<unsigned>(30 + i)) * 0.6;
        card(*leaves, c, {std::cos(a), std::sin(a)}, z - 0.08, r * 2.5, high * 1.22, kind, part(seed, static_cast<unsigned>(33 + i)) < 0.5);
    }
}

void jersey(Pen& q, V2d a, V2d b, double za, double zb, int ends) { // the profile of a cast barrier, 81 cm
    static constexpr double kX[4] = {0.30, 0.28, 0.12, 0.08}, kZ[4] = {-0.05, 0.08, 0.33, 0.81};
    const V2d r = right_of(norm(b - a));
    double t = 0.3;
    for (int k = 0; k < 3; ++k) {
        const double h = std::hypot(kX[k + 1] - kX[k], kZ[k + 1] - kZ[k]);
        for (const int s : {1, -1}) {
            const V2d x0 = r * (kX[k] * s), x1 = r * (kX[k + 1] * s), p = s > 0 ? a : b, e = s > 0 ? b : a;
            const double zp = s > 0 ? za : zb, ze = s > 0 ? zb : za;
            on_band(q, up_to(p + x0, zp + kZ[k]), up_to(e + x0, ze + kZ[k]), up_to(e + x1, ze + kZ[k + 1]), up_to(p + x1, zp + kZ[k + 1]), bConcrete, 0.1, t, t + h);
        }
        t += h;
    }
    const V2d w = r * kX[3];
    on_band(q, up_to(a + w, za + 0.81), up_to(b + w, zb + 0.81), up_to(b - w, zb + 0.81), up_to(a - w, za + 0.81), bCap, 0, 0.05, 0.2);
    for (const int e : {0, 1}) {
        if (!(ends & (1 << e))) continue;
        const V2d p = e ? b : a, u = e ? r : r * -1.0;
        const double z = e ? zb : za;
        on_band(q, up_to(p + u * 0.30, z - 0.05), up_to(p - u * 0.30, z - 0.05), up_to(p - u * 0.12, z + 0.33), up_to(p + u * 0.12, z + 0.33), bConcrete, 0.4, 0.3, 0.7);
        on_band(q, up_to(p + u * 0.12, z + 0.33), up_to(p - u * 0.12, z + 0.33), up_to(p - u * 0.08, z + 0.81), up_to(p + u * 0.08, z + 0.81), bConcrete, 0.4, 0.7, 1.2);
    }
}

void beam(Pen& q, V2d a, V2d b, double za, double zb, V2d face_to, double from) {
    const V2d d = norm(b - a), r = right_of(d);
    const double l = len(b - a);
    const bool both = len(face_to) < 0.01;
    for (const double s : {1.0, -1.0}) {
        if (!both && dot(face_to, r) * s < 0) continue;
        const V2d o = r * (s * 0.10);
        const P3 p0 = up_to(a + o, za + 0.44), p1 = up_to(b + o, zb + 0.44), up{0, 0, 0.32};
        if (s > 0) on_band(q, p0, p1, p1 + up, p0 + up, bBeam, from, 0, 0.32), on_band(q, p1, p0, p0 + up, p1 + up, bBeam, from, 0, 0.32);
        else on_band(q, p1, p0, p0 + up, p1 + up, bBeam, from, 0, 0.32), on_band(q, p0, p1, p1 + up, p0 + up, bBeam, from, 0, 0.32);
    }
    for (double s = 2.0 - std::fmod(from + 1.0, 2.0); s < l + 1e-6; s += 2.0) post(q, a + d * s, d, 0.05, both ? 0.09 : 0.06, za + (zb - za) * s / l - 0.4, za + (zb - za) * s / l + 0.72, pSteel);
}

void hut(Pen& q, V2d p, V2d d, double z) { // a guard's: two metres square, a window, a door, a roof that stands out
    const V2d r = right_of(d);
    const V2d c[4] = {p - d * 1.0 + r * 1.0, p - d * 1.0 - r * 1.0, p + d * 1.0 - r * 1.0, p + d * 1.0 + r * 1.0};
    for (int i = 0; i < 4; ++i) {
        const V2d a = c[(i + 1) % 4], b = c[i], u = norm(b - a), o = right_of(u) * 0.015;
        wall_face(q, a, b, z - 0.5, z - 0.5, 2.95, 2.95, sWhite, i * 1.1);
        const bool door = i == 1;
        const V2d m = (a + b) * 0.5 + o, w = u * (door ? 0.42 : 0.62);
        on_cell(q, up_to(m - w, z + (door ? 0.02 : 1.0)), up_to(m + w, z + (door ? 0.02 : 1.0)), up_to(m + w, z + 2.05), up_to(m - w, z + 2.05), door ? kGates[3] : plain_cell(pGlass), 0, door ? 0.49 : 1.0);
    }
    post(q, p, d, 1.25, 1.25, z + 2.45, z + 2.58, pStone);
    on_band(q, up_to(p - d * 1.25 - r * 1.25, z + 2.45), up_to(p + d * 1.25 - r * 1.25, z + 2.45), up_to(p + d * 1.25 + r * 1.25, z + 2.45), up_to(p - d * 1.25 + r * 1.25, z + 2.45), bCap, 0, 0, 0.25);
}

void rock(Pen& q, V2d c, double z, double w, double high, V2d down, unsigned seed) { // a ledge that comes out of the slope: broken faces, its top falling back into it
    constexpr int kN = 7;
    P3 low[kN], mid[kN], top[kN];
    const V2d s = right_of(down);
    for (int i = 0; i < kN; ++i) {
        const double a = kPi * (static_cast<double>(i) / (kN - 1)), u = std::cos(a) * w * (0.9 + 0.3 * part(seed, static_cast<unsigned>(i))), v = std::sin(a) * w * (0.55 + 0.25 * part(seed, static_cast<unsigned>(20 + i)));
        const V2d p = c + s * u + down * v;
        low[i] = up_to(p + down * (w * 0.15), z - high * 0.7 - w * 0.3);
        mid[i] = up_to(p, z + high * (0.25 + 0.25 * part(seed, static_cast<unsigned>(40 + i))));
        top[i] = up_to(c + s * (u * 0.62) + down * (v * 0.35 - w * 0.1), z + high * (0.75 + 0.35 * part(seed, static_cast<unsigned>(60 + i))));
    }
    const P3 back = up_to(c - down * (w * 0.9), z + high * 0.8);
    const auto piece = [&](P3 a, P3 b, P3 e, P3 f, unsigned k) {
        const double u = part(seed, k) * 0.6, v = part(seed, k + 1) * 0.5;
        on_cell(q, a, b, e, f, kRock, u, u + 0.32, v, v + 0.45);
    };
    for (int i = 0; i + 1 < kN; ++i) {
        piece(low[i], low[i + 1], mid[i + 1], mid[i], static_cast<unsigned>(80 + i));
        piece(mid[i], mid[i + 1], top[i + 1], top[i], static_cast<unsigned>(90 + i));
        piece(top[i], top[i + 1], back, back, static_cast<unsigned>(100 + i));
    }
}

void draw_median(Pen& big, Pen& fine, const MedianRun& r, std::size_t i, const Habits& h) {
    if (i + 1 >= r.at.size()) return;
    const Median &a = r.at[i], &b = r.at[i + 1];
    const double l = len(b.p - a.p), foot = a.kerb > 0.05 ? 0.25 : 0.05;
    const V2d ra = right_of(a.d), rb = right_of(b.d);
    double from = 0;
    for (std::size_t j = 0; j < i; ++j) from += len(r.at[j + 1].p - r.at[j].p);
    const bool first = i == 0, last = i + 2 == r.at.size();
    const int ends = (first ? 1 : 0) | (last ? 2 : 0);
    const auto side = [&](const Median& m, V2d rr, double x, double up) { return up_to(m.p + rr * x, m.z + m.tilt * (x / (std::max)(1.0, m.wide)) + foot + up); }; // x across, up over the kerb
    if (r.what == MedianRun::railing) return fence(fine, a.p, b.p, a.z + foot, b.z + foot, h.white_rail ? rTown : rIron, h.white_rail ? 1.1 : 1.0, from, true);
    if (r.what == MedianRun::barrier) return jersey(big, a.p, b.p, a.z + foot, b.z + foot, ends);
    if (r.what == MedianRun::beam) {
        const double wa = a.wide * 0.5 - 0.9, wb = b.wide * 0.5 - 0.9;
        if ((std::min)(wa, wb) < 1.2) return beam(fine, a.p, b.p, a.z + foot, b.z + foot, {0, 0}, from);
        for (const double s : {1.0, -1.0}) beam(fine, a.p + ra * (wa * s), b.p + rb * (wb * s), a.z + foot + a.tilt * 0.5 * s, b.z + foot + b.tilt * 0.5 * s, ra * s, from);
        return;
    }
    // a bed inside its own kerb: earth and grass, and what grows in it
    const bool trees = r.what == MedianRun::trees;
    const auto inset = [&](const Median& m) { return trees && m.kerb > 0.8 && m.wide > 5.2 ? m.kerb - 0.02 : m.kerb > 0.05 ? (std::min)(0.45, m.wide * 0.2) : 0.6; };
    const double xa = a.wide * 0.5 - inset(a), xb = b.wide * 0.5 - inset(b);
    if ((std::min)(xa, xb) < 0.3) return;
    constexpr double kUp = 0.14, kKerb = 0.13;
    for (const double s : {1.0, -1.0}) {
        const P3 a0 = side(a, ra, s * xa, -0.12), b0 = side(b, rb, s * xb, -0.12), a1 = side(a, ra, s * xa, kUp), b1 = side(b, rb, s * xb, kUp), a2 = side(a, ra, s * (xa - kKerb), kUp), b2 = side(b, rb, s * (xb - kKerb), kUp);
        if (s > 0) on_band(big, a0, b0, b1, a1, bCap, from, 0.02, 0.24), on_band(big, a1, b1, b2, a2, bCap, from, 0.1, 0.22);
        else on_band(big, b0, a0, a1, b1, bCap, from, 0.02, 0.24), on_band(big, b1, a1, a2, b2, bCap, from, 0.1, 0.22);
    }
    for (const bool e : {false, true}) { // its two noses
        if (e ? !last : !first) continue;
        const Median& m = e ? b : a;
        const V2d rr = (e ? rb : ra) * (e ? 1.0 : -1.0);
        const double x = e ? xb : xa;
        on_band(big, side(m, rr, x, -0.12), side(m, rr, -x, -0.12), side(m, rr, -x, kUp), side(m, rr, x, kUp), bCap, 0, 0.02, 0.24);
    }
    const double wide = (xa + xb) - 2 * kKerb;
    const int n = (std::max)(1, static_cast<int>(std::ceil(wide / 2.0)));
    const auto lawn = [&](const Median& m, V2d rr, double x, int k) { // a little higher in the middle
        const double t = static_cast<double>(k) / n * 2 - 1;
        return side(m, rr, t * (x - kKerb), kUp - 0.03 + (std::min)(0.25, wide * 0.03) * (1 - t * t));
    };
    for (int k = 0; k < n; ++k) {
        const double w = wide / n;
        const P3 p[4] = {lawn(a, ra, xa, k + 1), lawn(b, rb, xb, k + 1), lawn(b, rb, xb, k), lawn(a, ra, xa, k)}; // (seen from above)
        const Band& g = kBands[bLawn];
        const double u0 = from / g.wide + 0.37 * k, u1 = u0 + l / g.wide, v0 = row_of(g, 0), v1 = row_of(g, w);
        face(big, p, {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}});
    }
    // near its ends all is low: one has to see over it
    double to_end = 0;
    for (std::size_t j = i + 1; j + 1 < r.at.size(); ++j) to_end += len(r.at[j + 1].p - r.at[j].p);
    const double low = (std::clamp)((std::min)(from, to_end) / 10.0, 0.0, 1.0), z0a = a.z + foot + kUp, z0b = b.z + foot + kUp;
    const double way = part(r.seed, 20), w = (std::min)(xa, xb);
    const V2d d = norm(b.p - a.p);
    if (trees) { // under them: grass, a hedge along both sides of a wide one, bushes here and there
        if (wide > 5 && way < 0.30) {
            for (const double s : {1.0, -1.0}) hedge(big, a.p + ra * (s * (xa - 0.75)), b.p + rb * (s * (xb - 0.75)), z0a, z0b, 0.62, 0.8, mix(r.seed, static_cast<std::int64_t>(i) * 2 + (s > 0)), ends);
            return;
        }
        const unsigned e = mix(static_cast<std::int64_t>(r.seed) * 17 + static_cast<std::int64_t>(i), std::llround(a.p.x * 10));
        if (way < 0.72 && part(e, 1) < 0.6) {
            const double t = part(e, 2), x = (part(e, 3) * 2 - 1) * (w - 1.0);
            for (int k = 0; k < 2; ++k) bush(big, &fine, a.p + (b.p - a.p) * t + ra * x + d * (k * 1.1), z0a + (z0b - z0a) * t, 0.55 + 0.35 * part(e, static_cast<unsigned>(4 + k)), 0.7 + 0.3 * low, mix(e, k));
        }
        return;
    }
    if (way < 0.42) return hedge(big, a.p, b.p, z0a, z0b, 0.55 + 0.35 * low, (std::min)(1.3, w * 2 - 0.5), mix(r.seed, static_cast<std::int64_t>(i)), ends);
    const double step = 1.5; // bushes, one beside the other
    for (double s = std::ceil(from / step) * step - from; s < l; s += step) {
        const unsigned e = mix(r.seed, std::llround((from + s) / step) + 500);
        const double t = s / l, x = (part(e, 1) - 0.5) * (std::max)(0.0, w * 2 - 1.7);
        if (way > 0.8 && part(e, 2) < 0.25) continue;
        bush(big, &fine, a.p + (b.p - a.p) * t + ra * x, z0a + (z0b - z0a) * t, (std::min)(w, 0.70 + 0.30 * part(e, 3)), 0.55 + (0.35 + 0.35 * part(e, 4)) * low, e);
    }
}

void draw_barrier(Pen& big, Pen& fine, const Barrier& b, V2d p, V2d q, double zp, double zq, V2d cars, double from, unsigned seed, int ends) {
    switch (b.what) {
    case Barrier::none: return;
    case Barrier::wall:
    case Barrier::hold: return wall(big, p, q, zp, zq, b.high, b.high, b.wide, b.skin, 0.6, b.skin != sBlocks, from, ends);
    case Barrier::hedge: return hedge(big, p, q, zp, zq, b.high, b.wide, mix(seed, std::llround(from * 10)), ends);
    case Barrier::boards: return wall(big, p, q, zp, zq, b.high, b.high, 0.05, sBoards, 0.25, false, from, ends);
    case Barrier::beam: return beam(fine, p, q, zp, zq, cars, from);
    case Barrier::link: return fence(fine, p, q, zp, zq, rLink, b.high, from, true);
    case Barrier::iron: return fence(fine, p, q, zp, zq, rIron, b.high, from, true);
    case Barrier::town: return fence(fine, p, q, zp, zq, rTown, b.high, from, true);
    }
}

namespace {
constexpr int kRows = 7;
constexpr double kThick = 0.36, kFirst = 0.05 + 0.36; // the wall, and where what it holds begins
double row_at(double deep, int k) { return kFirst + (deep - kFirst) * std::pow(static_cast<double>(k) / kRows, 1.15); }
double line_at(const Side& q, double g) { // how high the held ground is over the sidewalk, g metres out
    return q.high + ((std::max)(q.back, q.high) - q.high) * (std::clamp)((g - kFirst) / (std::max)(0.5, q.deep - kFirst), 0.0, 1.0);
}
} // namespace

double raised(const Side& a, const Side& b, V2d p, const Lie& lie) {
    if (a.high <= 0 || b.high <= 0) return 0;
    const V2d d = b.foot - a.foot;
    const double l2 = dot(d, d);
    if (l2 < 0.01) return 0;
    const double t = dot(p - a.foot, d) / l2;
    if (t < -0.05 || t > 1.05) return 0;
    const double u = (std::clamp)(t, 0.0, 1.0);
    Side m = a;
    m.foot = a.foot + d * u, m.out = norm(a.out * (1 - u) + b.out * u), m.z = a.z + (b.z - a.z) * u;
    m.high = a.high + (b.high - a.high) * u, m.deep = a.deep + (b.deep - a.deep) * u, m.back = a.back + (b.back - a.back) * u;
    const double g = dot(p - m.foot, m.out);
    if (g < kFirst || g > m.deep) return 0;
    return (std::max)(0.0, m.z + line_at(m, g) - lie.ground(p));
}

void draw_side(Pen& big, Pen& fine, const std::vector<Side>& v, std::size_t i, const Slope& look, const Lie& lie) {
    if (i + 1 >= v.size() || v[i].high <= 0 || v[i + 1].high <= 0) return;
    const Side &a = v[i], &b = v[i + 1];
    const bool first = i == 0 || v[i - 1].high <= 0, last = i + 2 >= v.size() || v[i + 2].high <= 0;
    // the wall, its face to the street, its foot under the sidewalk
    {
        const V2d fa = a.foot + a.out * (0.05 + kThick * 0.5), fb = b.foot + b.out * (0.05 + kThick * 0.5);
        const bool turned = dot(right_of(b.foot - a.foot), a.out) > 0;
        const int ends = (first ? 1 : 0) | (last ? 2 : 0);
        if (turned) wall(big, fb, fa, b.z, a.z, b.high, a.high, kThick, look.skin, 0.45, true, 1000 - b.s, (ends & 1 ? 2 : 0) | (ends & 2 ? 1 : 0));
        else wall(big, fa, fb, a.z, b.z, a.high, b.high, kThick, look.skin, 0.45, true, a.s, ends);
    }
    // What it holds: a sheet from its top back to the ground, closed towards both ends. Two columns a piece; a point is the
    // same for the pieces on both sides of it.
    constexpr int kCols = 2;
    const auto lie_at = [&](long long col, int row) -> P3 {
        long long at = col >= 0 ? col / kCols : 0;
        int sub = static_cast<int>(col >= 0 ? col % kCols : 0);
        const auto ok = [&](long long j) { return j >= 0 && j < static_cast<long long>(v.size()) && v[static_cast<std::size_t>(j)].high > 0; };
        if (!ok(at)) at = static_cast<long long>(at < static_cast<long long>(i) ? i : i + 1), sub = 0; // (past an end: the end itself)
        if (sub && !ok(at + 1)) sub = 0;
        const Side &p = v[static_cast<std::size_t>(at)], &r = v[static_cast<std::size_t>(sub ? at + 1 : at)];
        const double t = static_cast<double>(sub) / kCols, g0 = row_at(p.deep, row), g1 = row_at(r.deep, row);
        const V2d at_ = (p.foot + p.out * g0) * (1 - t) + (r.foot + r.out * g1) * t;
        double z = (p.z + line_at(p, g0)) * (1 - t) + (r.z + line_at(r, g1)) * t;
        z = (std::max)(z, lie.ground(at_) + 0.04);
        const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 65537 + at * kCols + sub, row);
        const double in = row == 0 || row == kRows ? 0.0 : 1.0; // (it begins right at the wall's top: one sees along it, not under it)
        if (row == kRows) z -= 0.12;
        else if (look.cover == Slope::shrubs) z += in * (0.25 + 1.15 * part(h, 1));
        else if (look.cover == Slope::stones) z += in * 0.7 * (part(h, 1) - 0.25);
        return up_to(at_, z);
    };
    const auto lean = [&](long long c, int r) { // the way it faces there
        const P3 n = cross3(lie_at(c + 1, r) - lie_at(c - 1, r), lie_at(c, (std::min)(kRows, r + 1)) - lie_at(c, (std::max)(0, r - 1)));
        const double l = len3(n);
        return l < 1e-9 ? P3{0, 0, 1} : n * ((n.z < 0 ? -1 : 1) / l);
    };
    const bool ccw = cross(b.foot - a.foot, a.out) > 0;
    for (int c = 0; c < kCols; ++c)
        for (int r = 0; r < kRows; ++r) {
            const long long c0 = static_cast<long long>(i) * kCols + c, c1 = c0 + 1;
            const auto pt = [&](long long x, int y) { return lie_at(x, y); };
            P3 p[4] = {pt(c0, r), pt(c1, r), pt(c1, r + 1), pt(c0, r + 1)}, n[4] = {lean(c0, r), lean(c1, r), lean(c1, r + 1), lean(c0, r + 1)};
            if (!ccw) std::swap(p[0], p[1]), std::swap(p[2], p[3]), std::swap(n[0], n[1]), std::swap(n[2], n[3]);
            const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 257 + c0, 40 + r);
            const double w = len3(p[1] - p[0]), t = len3(p[3] - p[0]);
            if (look.cover == Slope::shrubs) leafy(big, p, n, w, t, h);
            else if (look.cover == Slope::stones) on_cell(big, p[0], p[1], p[2], p[3], kRock, 0.4 * part(h, 1), 0.4 * part(h, 1) + 0.55, 0, 1);
            else {
                const Band& g = kBands[bLawn];
                const double u = part(h, 1), v0 = row_of(g, 0), v1 = row_of(g, t);
                face(big, p, {{u, v0}, {u + w / g.wide, v0}, {u + w / g.wide, v1}, {u, v1}}, n);
            }
        }
    for (const bool e : {false, true}) { // where it ends it is seen from the side
        if (e ? !last : !first) continue;
        const Side& q = e ? b : a;
        const bool flip = (dot(right_of(q.out), b.foot - a.foot) > 0) == e;
        for (int r = 0; r < kRows; ++r) {
            const double g0 = row_at(q.deep, r), g1 = row_at(q.deep, r + 1);
            const V2d p0 = q.foot + q.out * g0, p1 = q.foot + q.out * g1;
            const double t0 = (std::max)(q.z + line_at(q, g0), lie.ground(p0)), t1 = (std::max)(q.z + line_at(q, g1), lie.ground(p1)), f0 = (std::min)(lie.ground(p0), q.z) - 0.4, f1 = (std::min)(lie.ground(p1), t1) - 0.4;
            if (t0 - f0 < 0.45 && t1 - f1 < 0.45) continue;
            if (flip) wall_face(big, p0, p1, f0, f1, t0 - f0, t1 - f1, look.skin, g0);
            else wall_face(big, p1, p0, f1, f0, t1 - f1, t0 - f0, look.skin, 100 - g1);
        }
    }
    // leaves that stand out of it, and some over the wall's edge
    if (look.cover == Slope::shrubs) {
        const V2d d = norm(b.foot - a.foot);
        const double l = len(b.foot - a.foot);
        for (int k = 0; k < 5; ++k) {
            const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 991 + static_cast<std::int64_t>(i), 700 + k);
            const int r = 1 + static_cast<int>(part(h, 1) * (kRows - 2));
            const P3 p = lie_at(static_cast<long long>(i) * kCols + static_cast<long long>(part(h, 2) * 2), r);
            const double a0 = part(h, 3) * kPi, wide = 1.7 + 1.0 * part(h, 4);
            card(fine, {p.x, p.y}, {std::cos(a0), std::sin(a0)}, p.z - 0.5, wide, wide * 0.72, part(h, 5) < 0.5 ? 0 : part(h, 6) < 0.8 ? 1 : 2, part(h, 7) < 0.5);
        }
        for (int k = 0; k < 2; ++k) {
            const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 733 + static_cast<std::int64_t>(i), 800 + k);
            if (part(h, 1) < 0.35) continue;
            const double t = (k + 0.2 + 0.6 * part(h, 2)) / 2, z = a.z + a.high + (b.z + b.high - a.z - a.high) * t, wide = 1.5 + 0.8 * part(h, 3), drop = 0.25 + 0.45 * part(h, 4);
            const V2d f = a.foot + (b.foot - a.foot) * t - a.out * 0.06;
            card(fine, f + a.out * 0.25, d, z - 0.05, (std::min)(wide, l), 0.75 + 0.3 * part(h, 5), part(h, 6) < 0.6 ? 0 : 1, part(h, 7) < 0.5);
            card(fine, f, d, z + 0.16, (std::min)(wide, l) * 0.9, -drop - 0.16, part(h, 6) < 0.6 ? 0 : 1, part(h, 8) < 0.5); // (hanging: upside down)
        }
    } else if (look.cover == Slope::stones) { // (in its cracks something always grows)
        for (int k = 0; k < 3; ++k) {
            const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 991 + static_cast<std::int64_t>(i), 740 + k);
            if (part(h, 1) < 0.35) continue;
            const P3 p = lie_at(static_cast<long long>(i) * kCols + static_cast<long long>(part(h, 2) * 2), static_cast<int>(part(h, 3) * (kRows - 1)));
            const double a0 = part(h, 4) * kPi, wide = 0.9 + 0.9 * part(h, 5);
            card(fine, {p.x, p.y}, {std::cos(a0), std::sin(a0)}, p.z - 0.15, wide, wide * 0.66, part(h, 6) < 0.6 ? 3 : 1, part(h, 7) < 0.5);
        }
    } else if (look.cover == Slope::lawn) {
        const unsigned h = mix(static_cast<std::int64_t>(look.seed) * 991 + static_cast<std::int64_t>(i), 720);
        if (part(h, 1) < 0.55) {
            const P3 p = lie_at(static_cast<long long>(i) * kCols, 1 + static_cast<int>(part(h, 2) * (kRows - 2)));
            bush(big, &fine, {p.x, p.y}, p.z, 0.7 + 0.5 * part(h, 3), 0.8 + 0.6 * part(h, 4), h);
        }
    }
}

void draw_flight(Pen& big, Pen& fine, const Way& w, const Flight& f, const Lie& lie) {
    if (w.p.size() < 2 || f.treads.empty()) return;
    std::vector<double> run{0};
    for (std::size_t i = 1; i < w.p.size(); ++i) run.push_back(run.back() + len(w.p[i] - w.p[i - 1]));
    const double L = run.back();
    const auto spot = [&](double s, V2d& r) { // a place on it and what is to its right (turning evenly where it bends)
        s = (std::clamp)(s, 0.0, L);
        std::size_t k = 1;
        while (k + 1 < run.size() && run[k] < s) ++k;
        const V2d a = w.p[k - 1], b = w.p[k];
        const double l = run[k] - run[k - 1], t = l > 1e-6 ? (s - run[k - 1]) / l : 0;
        V2d d = norm(b - a);
        const double ease = (std::min)(0.8, l * 0.5), in = t * l, out = l - in;
        if (in < ease && k >= 2) d = norm(d * (0.5 + 0.5 * in / ease) + norm(a - w.p[k - 2]) * (0.5 - 0.5 * in / ease));
        else if (out < ease && k + 1 < w.p.size()) d = norm(d * (0.5 + 0.5 * out / ease) + norm(w.p[k + 1] - b) * (0.5 - 0.5 * out / ease));
        r = right_of(d);
        return a + (b - a) * t;
    };
    const double half = w.wide * 0.5, step = L / static_cast<double>((std::max)(std::size_t{1}, f.line.size() - 1));
    const Band& k = kBands[bStep];
    const double around = 0.37 * std::fmod(std::fabs(w.p[0].x), 7.0);
    double was = f.treads.front().z - f.rise;
    for (const Tread& t : f.treads) {
        V2d r0, r1;
        const V2d a = spot(t.s0, r0);
        const P3 l0 = up_to(a - r0 * half, was - 0.03), q0 = up_to(a + r0 * half, was - 0.03), l1 = up_to(a - r0 * half, t.z), q1 = up_to(a + r0 * half, t.z);
        const double u0 = around + 0.31 * t.z, u1 = u0 + w.wide / k.wide;
        face(big, {l0, q0, q1, l1}, {{u0, row_of(k, 0.0)}, {u1, row_of(k, 0.0)}, {u1, row_of(k, 0.165)}, {u0, row_of(k, 0.165)}}); // (seen from below, where one comes from)
        for (double s = t.s0; s < t.s1 - 1e-6;) { // the tread, a landing in pieces along the way's bends
            const double e = t.s1 - s < 2.6 ? t.s1 : s + 2.0;
            const V2d p0 = spot(s, r0), p1 = spot(e, r1);
            const double d = e - s, v0 = s == t.s0 ? 0.175 : 0.27, v1 = d < 0.6 ? 0.48 : 0.42;
            face(big, {up_to(p0 - r0 * half, t.z), up_to(p0 + r0 * half, t.z), up_to(p1 + r1 * half, t.z), up_to(p1 - r1 * half, t.z)},
                 {{u0, row_of(k, v0)}, {u1, row_of(k, v0)}, {u1, row_of(k, v1)}, {u0, row_of(k, v1)}});
            s = e;
        }
        was = t.z;
    }
    // low walls along both sides, from under the ground up to a hand over the steps
    constexpr double kWide = 0.24;
    const auto high = [&](double s) {
        const double q = (std::clamp)(s / step, 0.0, static_cast<double>(f.line.size() - 1));
        const auto i = static_cast<std::size_t>(q);
        const double z = i + 1 < f.line.size() ? f.line[i] + (f.line[i + 1] - f.line[i]) * (q - static_cast<double>(i)) : f.line.back();
        return z + f.rise + 0.16;
    };
    const int n = (std::max)(1, static_cast<int>(std::ceil(L / 1.8)));
    const double climb = f.line.back() - f.line.front();
    const bool rails = w.rails && climb > 0.9;
    for (const double s : {1.0, -1.0})
        for (int i = 0; i < n; ++i) {
            const double s0 = L * i / n, s1 = L * (i + 1) / n;
            V2d r0, r1;
            const V2d a = spot(s0, r0), b = spot(s1, r1);
            const V2d in0 = a + r0 * (s * half), in1 = b + r1 * (s * half), o0 = a + r0 * (s * (half + kWide)), o1 = b + r1 * (s * (half + kWide));
            const double z0 = high(s0), z1 = high(s1), f0 = (std::min)(lie.ground(o0), z0 - 0.3) - 0.35, f1 = (std::min)(lie.ground(o1), z1 - 0.3) - 0.35;
            const auto up = [&](V2d p, V2d q, double za, double zb, double ha, double hb, double from) { wall_face(big, p, q, za, zb, ha, hb, sConcrete, from); };
            if (s > 0) {
                up(o0, o1, f0, f1, z0 - f0, z1 - f1, s0), up(in1, in0, z1 - f.rise - 0.5, z0 - f.rise - 0.5, f.rise + 0.5, f.rise + 0.5, 100 - s1);
                on_band(big, up_to(o0, z0), up_to(o1, z1), up_to(in1, z1), up_to(in0, z0), bCap, s0, 0, 0.24);
                if (i == 0) up(in0, o0, f0, f0, z0 - f0, z0 - f0, 0.2);
                if (i + 1 == n) up(o1, in1, f1, f1, z1 - f1, z1 - f1, 0.2);
            } else {
                up(o1, o0, f1, f0, z1 - f1, z0 - f0, 100 - s1), up(in0, in1, z0 - f.rise - 0.5, z1 - f.rise - 0.5, f.rise + 0.5, f.rise + 0.5, s0);
                on_band(big, up_to(in0, z0), up_to(in1, z1), up_to(o1, z1), up_to(o0, z0), bCap, s0, 0, 0.24);
                if (i == 0) up(o0, in0, f0, f0, z0 - f0, z0 - f0, 0.2);
                if (i + 1 == n) up(in1, o1, f1, f1, z1 - f1, z1 - f1, 0.2);
            }
            if (!rails) continue;
            const V2d m0 = (in0 + o0) * 0.5, m1 = (in1 + o1) * 0.5;
            tube(fine, up_to(m0, z0 + 0.82), up_to(m1, z1 + 0.82), 0.028, pSteel);
            tube(fine, up_to(m0, z0 + 0.42), up_to(m1, z1 + 0.42), 0.014, pSteel);
            post(fine, m0, norm(m1 - m0), 0.02, 0.02, z0 - 0.02, z0 + 0.82, pSteel, false);
            if (i + 1 == n) post(fine, m1, norm(m1 - m0), 0.02, 0.02, z1 - 0.02, z1 + 0.82, pSteel, false);
        }
    if (rails && w.wide > 4.5) // a wide one has one along its middle too
        for (int i = 0; i < n; ++i) {
            V2d r0, r1;
            const double s0 = L * i / n, s1 = L * (i + 1) / n;
            const V2d a = spot(s0, r0), b = spot(s1, r1);
            tube(fine, up_to(a, high(s0) + 0.72), up_to(b, high(s1) + 0.72), 0.028, pSteel);
            post(fine, a, norm(b - a), 0.022, 0.022, high(s0) - 0.5, high(s0) + 0.72, pSteel, false);
        }
}

// ---- the file ----

bool write(const fs::path& dir, const std::string& stem, o3d::WritableMesh big, o3d::WritableMesh fine, double metres) {
    if (big.triangles.empty() && fine.triangles.empty()) return false;
    if (!write_sheet(dir / "texture")) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    begin(big), begin(fine);
    big.z_up = fine.z_up = true;
    // how large it is on the screen from so far, as the game reckons it: across its whole box over the height of the view (60 degrees)
    double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
    for (const auto* m : {&big, &fine})
        for (const auto& v : m->vertices)
            for (int i = 0; i < 3; ++i) lo[i] = (std::min)(lo[i], static_cast<double>(v.position[i])), hi[i] = (std::max)(hi[i], static_cast<double>(v.position[i]));
    double r = 0, off = 0;
    for (int i = 0; i < 3; ++i) r += (hi[i] - lo[i]) * (hi[i] - lo[i]) * 0.25, off += (hi[i] + lo[i]) * (hi[i] + lo[i]) * 0.25;
    const double seen = 2 * (std::sqrt(r) + std::sqrt(off)) / (metres * 1.047);
    std::string far_ = stem + ".o3d";
    if (big.triangles.empty()) { // (from far there is nothing: one triangle nobody sees)
        far_ = "bordes_nada.o3d";
        static std::mutex one;
        std::lock_guard<std::mutex> lk(one);
        if (!fs::exists(dir / "model" / far_, ec)) {
            o3d::WritableMesh none;
            begin(none);
            for (const auto& [x, y] : {std::pair{0.f, 0.f}, std::pair{0.01f, 0.f}, std::pair{0.f, 0.01f}}) {
                o3d::Vertex v{};
                v.position[0] = x, v.position[1] = y, v.normal[2] = 1;
                none.vertices.push_back(v);
            }
            none.triangles.push_back({0, 1, 2, 0});
            none.z_up = true;
            if (!o3d::write_o3d_file(dir / "model" / far_, none)) return false;
        }
    } else if (!o3d::write_o3d_file(dir / "model" / far_, big)) return false;
    const bool two = !fine.triangles.empty();
    if (two && !o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), fine)) return false;
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    const std::string paint = std::string("[matl]\n") + kSheetTexture + "\n0\n\n[matl_alpha]\n1\n\n";
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n";
    if (two) {
        char t[32];
        std::snprintf(t, sizeof(t), "%.3f", seen);
        o << "[LOD]\n" << t << "\n\n";
        if (!big.triangles.empty()) o << "[mesh]\n" << far_ << "\n\n" << paint;
        o << "[mesh]\n" << stem << "_c.o3d\n\n" << paint << "[LOD]\n0\n\n";
    }
    o << "[mesh]\n" << far_ << "\n\n" << paint << "[fixed]\n\n[nocollision]\n\n[absheight]\n\n";
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::edges
