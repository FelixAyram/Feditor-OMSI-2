#pragma once
// Where no house may stand: on what cars drive on, in the yard of a bus station (route_map_gen_houses.inc.cpp), in its own
// courtyard (route_map_gen_green.inc.cpp).
#include "routegen/graph.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace omsi::routegen::ground {

// How far a wall, walked from a to b, comes into a carriageway: p a point of its middle line, d along it, half its asphalt,
// reach how far up and down the street that point stands for. (0: not at all.)
inline double into(V2d a, V2d b, V2d p, V2d d, double half, double reach) {
    const int n = (std::max)(1, static_cast<int>(std::ceil(len(b - a) / 0.5)));
    double deep = 0;
    for (int k = 0; k <= n; ++k) {
        const V2d q = a + (b - a) * (static_cast<double>(k) / n) - p;
        if (std::fabs(dot(d, q)) <= reach) deep = (std::max)(deep, half - std::fabs(cross(d, q)));
    }
    return deep;
}

// A bus station's ground (not its building), one of trams, a building site: what the map leaves open there is open.
inline bool open_ground(const Tags& t) {
    if (const auto& b = tag(t, "building"); !b.empty() && b != "no") return false;
    const auto &am = tag(t, "amenity"), &pt = tag(t, "public_transport"), &l = tag(t, "landuse");
    return am == "bus_station" || (pt == "station" && tag(t, "bus") == "yes") || l == "construction" || l == "brownfield" || l == "railway";
}

using Ring = std::vector<V2d>;
struct Strip { // a stretch of carriageway: `reach` up and down the street from p
    V2d p, d;
    double half = 0, reach = 0;
};
// The outline without what of it stands on those: only the walls in the way go back, as far as the kerb, and the rest stays
// as it is. (For a wall that does not come past the middle of the street.)
inline Ring bitten(const Ring& r, const std::vector<Strip>& on, double free = 0.1) {
    Ring v;
    for (std::size_t i = 0; i < r.size(); ++i) { // a point every half metre, for the wall to bend at
        const V2d a = r[i], d = r[(i + 1) % r.size()] - a;
        const int n = (std::clamp)(static_cast<int>(std::ceil(len(d) / 0.5)), 1, 1000);
        for (int k = 0; k < n; ++k) v.push_back(a + d * (static_cast<double>(k) / n));
    }
    bool any = false;
    for (V2d& p : v)
        for (int n = 0; n < 3; ++n) { // (out of one street into the next)
            const Strip* in = nullptr;
            double deep = 0;
            for (const Strip& s : on)
                if (const double t = s.half + free - std::fabs(cross(s.d, p - s.p)); std::fabs(dot(s.d, p - s.p)) <= s.reach && t > deep + 1e-6) deep = t, in = &s;
            if (!in) break;
            p = p + right_of(in->d) * (dot(p - in->p, right_of(in->d)) >= 0 ? deep : -deep), any = true;
        }
    if (!any) return r;
    for (bool more = true; more && v.size() > 3;) { // what lies on a straight wall is no corner
        more = false;
        for (std::size_t i = 0; i < v.size() && v.size() > 3;) {
            const V2d a = v[(i + v.size() - 1) % v.size()], b = v[(i + 1) % v.size()], d = b - a;
            const double l = len(d), off = l > 1e-9 ? std::fabs(cross(d, v[i] - a)) / l : 0;
            if (off < 0.04 && (l < 1e-9 || dot(d, v[i] - a) >= 0)) v.erase(v.begin() + static_cast<std::ptrdiff_t>(i)), more = true;
            else ++i;
        }
    }
    return v;
}
inline double signed_area(const Ring& r) {
    double a = 0;
    for (std::size_t i = 0; i < r.size(); ++i) a += cross(r[i] - r[0], r[(i + 1) % r.size()] - r[0]);
    return a * 0.5;
}
inline bool ring_holds(const Ring& r, V2d p) {
    bool in = false;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x) in = !in;
    return in;
}

// A building around its courtyards, as plain outlines that together leave the courtyards open: cut in two across each of
// them, where it is thinnest on one side and on the side opposite. A yard smaller than `least` m2, or one no cut is found
// for, is built over.
inline std::vector<Ring> around_courts(Ring outer, const std::vector<Ring>& courts, double least = 40) {
    std::vector<Ring> whole{std::move(outer)};
    if (whole[0].size() < 3) return whole;
    if (signed_area(whole[0]) < 0) std::reverse(whole[0].begin(), whole[0].end());
    for (Ring h : courts) {
        if (h.size() < 3 || std::fabs(signed_area(h)) < least) continue;
        if (signed_area(h) < 0) std::reverse(h.begin(), h.end());
        for (std::size_t w = 0; w < whole.size(); ++w) {
            const Ring o = whole[w];
            if (!std::all_of(h.begin(), h.end(), [&](V2d p) { return ring_holds(o, p); })) continue;
            struct Cut { // from a corner of the yard to a place of the wall outside
                std::size_t yard, wall;
                V2d to;
                double at, l;
            };
            const auto crosses = [](V2d a, V2d b, V2d c, V2d d) {
                const double e = 1e-9;
                return cross(b - a, c - a) * cross(b - a, d - a) < -e && cross(d - c, a - c) * cross(d - c, b - c) < -e;
            };
            std::vector<Cut> cuts;
            for (std::size_t i = 0; i < h.size(); ++i) {
                Cut c{i, 0, {}, 0, 1e18};
                for (std::size_t k = 0; k < o.size(); ++k) {
                    const V2d a = o[k], v = o[(k + 1) % o.size()] - a;
                    const double l2 = dot(v, v), t = l2 > 0 ? (std::clamp)(dot(h[i] - a, v) / l2, 0.0, 1.0) : 0.0;
                    if (const double l = len(a + v * t - h[i]); l < c.l) c = {i, k, a + v * t, t, l};
                }
                bool free = c.l > 0.05;
                for (std::size_t k = 0; free && k < h.size(); ++k)
                    if (k != i && (k + 1) % h.size() != i) free = !crosses(h[i], c.to, h[k], h[(k + 1) % h.size()]);
                // (nor does it start into the yard itself)
                if (free && !ring_holds(h, h[i] + (c.to - h[i]) * (0.02 / c.l))) cuts.push_back(c);
            }
            const Cut *one = nullptr, *two = nullptr;
            double best = 0;
            for (const Cut& a : cuts)
                for (const Cut& b : cuts) {
                    if (a.yard >= b.yard || len(a.to - b.to) < 1 || crosses(h[a.yard], a.to, h[b.yard], b.to)) continue;
                    if (const double v = len(h[a.yard] - h[b.yard]) / (4 + a.l + b.l); v > best) best = v, one = &a, two = &b;
                }
            if (!one) break;
            // along the wall from one cut to the other, and back along the yard the other way round
            const auto half = [&](const Cut& a, const Cut& b) {
                Ring r{a.to};
                const auto put = [&](V2d p) {
                    if (len(p - r.back()) > 0.02) r.push_back(p);
                };
                if (a.wall != b.wall || b.at <= a.at)
                    for (std::size_t k = (a.wall + 1) % o.size();; k = (k + 1) % o.size()) {
                        put(o[k]);
                        if (k == b.wall) break;
                    }
                put(b.to);
                for (std::size_t k = b.yard;; k = (k + h.size() - 1) % h.size()) {
                    put(h[k]);
                    if (k == a.yard) break;
                }
                return r;
            };
            Ring p = half(*one, *two), q = half(*two, *one);
            const double rest = signed_area(o) - signed_area(h);
            if (signed_area(p) < 1 || signed_area(q) < 1 || std::fabs(signed_area(p) + signed_area(q) - rest) > 0.01 * rest + 0.1) break; // (never a crooked one)
            whole[w] = std::move(p);
            whole.push_back(std::move(q));
            break;
        }
    }
    return whole;
}

// Where people wait for a bus, mapped for what it is: the islands of a bus station, its sawtooth kerbs
inline bool bus_platform(const Tags& t) {
    if (const auto& b = tag(t, "building"); !b.empty() && b != "no") return false;
    if (const auto& l = tag(t, "level"); !l.empty() && l != "0") return false;
    if (!tag(t, "railway").empty() || tag(t, "train") == "yes" || tag(t, "subway") == "yes" || tag(t, "tram") == "yes" || tag(t, "light_rail") == "yes" || tag(t, "ferry") == "yes") return false;
    if (tag(t, "tunnel") == "yes" || tag(t, "bridge") == "yes") return false;
    return tag(t, "highway") == "platform" || (tag(t, "public_transport") == "platform" && tag(t, "bus") == "yes");
}
// How far inside it a place is (negative: outside). shut: an outline; else a line, 2.5 m wide
inline double platform_in(V2d p, const std::vector<V2d>& v, bool shut) {
    double off = 1e18;
    for (std::size_t i = 0; i + (shut ? 0 : 1) < v.size(); ++i) {
        const V2d a = v[i], d = v[(i + 1) % v.size()] - a;
        const double l2 = dot(d, d), t = l2 > 0 ? (std::clamp)(dot(p - a, d) / l2, 0.0, 1.0) : 0.0;
        off = (std::min)(off, len(a + d * t - p));
    }
    return shut ? (ring_holds(v, p) ? off : -off) : 1.25 - off;
}

} // namespace omsi::routegen::ground
