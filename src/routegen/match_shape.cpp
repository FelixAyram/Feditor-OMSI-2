// A GTFS line's drawn way put onto the streets: which street, in which direction, it runs along at every moment.
// The whole way is judged at once (Viterbi over the places it may be at every ~35 m), so a parallel carriageway, a
// street crossed or one that is close by does not take it away. A Metrobus along the avenue does: the drawn ways are
// older or coarser than its lanes.
#include "routegen/graph.hpp"
#include "routegen/own_line.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

namespace omsi::routegen {
namespace {

struct Seg { // a stretch of street, the way it is driven
    std::int64_t a = 0, b = 0;
    V2d pa, pb;
    double l = 0;
    double dear = 0; // what being on it costs from the start
    double toll = 0; // metres more when it is only passed through
    bool bus = false; // a road of the buses' own
};
struct Place {
    int seg = -1;
    double s = 0;    // how away along it
    double cost = 0; // of being there
    double away = 0, along = 0; // metres off the drawn way; how far they head the same way (1: just so)
};
struct Link {
    int seg;
    double w;
};

// may a bus go against a one-way street?
bool against(const Tags& t) {
    if (tag(t, "oneway:bus") == "no" || tag(t, "oneway:psv") == "no") return true;
    for (const char* k : {"busway", "busway:left", "busway:right", "busway:both"})
        if (tag(t, k).rfind("opposite", 0) == 0) return true;
    return false;
}

// a road of the buses' own (as kind_of in graph.cpp has it)
bool bus_road(const Tags& t) {
    const std::string& h = tag(t, "highway");
    if (h == "busway" || h == "bus_guideway") return true;
    const auto set = [&](const char* k) { return tag(t, k) == "designated"; };
    const auto may = [&](const char* k) { return set(k) || tag(t, k) == "yes"; };
    const bool shut = tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no";
    if (h == "service") return set("bus") || set("psv") || (shut && (may("bus") || may("psv")));
    return (shut || tag(t, "motorcar") == "no") && (may("bus") || may("psv"));
}

// which ways along its nodes a bus may drive a street
struct Dirs {
    bool fwd = true, back = true;
};
Dirs dirs_of(const Tags& t) {
    const std::string &ow = tag(t, "oneway"), &j = tag(t, "junction");
    const bool ring = j == "roundabout" || j == "circular", bus = against(t);
    const bool one = ow == "yes" || ow == "1" || ow == "true" || ring || (tag(t, "highway") == "motorway" && ow != "no");
    return {ow != "-1" || bus, !one || ow == "-1" || (bus && !ring)};
}

std::string number_of(const std::string& ref) { // "34B", "34-B": the 34; "T1" is itself
    std::size_t n = 0;
    while (n < ref.size() && ref[n] >= '0' && ref[n] <= '9') ++n;
    return n ? ref.substr(0, n) : ref;
}

} // namespace

std::vector<std::int64_t> street_by(const OsmData& d, const Frame& fr, double lat, double lon) {
    const V2d c = fr.to_plane(lat, lon);
    double best = 1e18;
    const OWay* way = nullptr;
    std::size_t at = 0;
    for (const auto& [id, w] : d.ways) {
        const auto& hw = tag(w.tags, "highway");
        if (!drivable(w.tags) || hw.rfind("motorway", 0) == 0 || hw.rfind("trunk", 0) == 0 || !tag(w.tags, "tunnel").empty()) continue;
        const double dear = hw == "service" || hw == "track" ? 60 : 0;
        V2d a{};
        bool had = false;
        for (std::size_t i = 0; i < w.nodes.size(); ++i) {
            const auto n = d.nodes.find(w.nodes[i]);
            if (n == d.nodes.end()) {
                had = false;
                continue;
            }
            const V2d b = fr.to_plane(n->second.lat, n->second.lon);
            if (had) {
                const V2d s = b - a;
                const double l2 = s.x * s.x + s.y * s.y;
                const double t = l2 > 0 ? (std::clamp)(((c.x - a.x) * s.x + (c.y - a.y) * s.y) / l2, 0.0, 1.0) : 0.0;
                if (const double q = len(c - (a + s * t)) + dear; q < best || (q == best && way && w.id < way->id)) best = q, way = &w, at = i;
            }
            a = b, had = true;
        }
    }
    if (!way) return {};
    const auto away = [&](std::size_t i) {
        const auto n = d.nodes.find(way->nodes[i]);
        return n == d.nodes.end() || len(fr.to_plane(n->second.lat, n->second.lon) - c) > 150;
    };
    std::size_t lo = at - 1, hi = at;
    while (lo > 0 && !away(lo) && d.nodes.count(way->nodes[lo - 1])) --lo;
    while (hi + 1 < way->nodes.size() && !away(hi) && d.nodes.count(way->nodes[hi + 1])) ++hi;
    std::vector<std::int64_t> out(way->nodes.begin() + static_cast<std::ptrdiff_t>(lo), way->nodes.begin() + static_cast<std::ptrdiff_t>(hi) + 1);
    if (tag(way->tags, "oneway") == "-1") std::reverse(out.begin(), out.end());
    return out;
}

std::vector<std::pair<int, int>> tiles_round(const Frame& fr, V2d p, double r) {
    std::int32_t x = 0, y = 0;
    fr.tile_of(p, x, y);
    const double span = fr.tile_span();
    const int m = static_cast<int>(std::ceil(r / span));
    std::vector<std::pair<double, std::pair<int, int>>> v;
    for (int a = -m; a <= m; ++a)
        for (int b = -m; b <= m; ++b) {
            const V2d o = fr.tile_origin(x + a, y + b);
            const double dx = (std::max)({o.x - p.x, 0.0, p.x - o.x - span}), dy = (std::max)({o.y - p.y, 0.0, p.y - o.y - span});
            if (const double q = std::hypot(dx, dy); q < r) v.push_back({q, {x + a, y + b}});
        }
    std::sort(v.begin(), v.end());
    std::vector<std::pair<int, int>> out;
    for (const auto& q : v) out.push_back(q.second);
    return out;
}

int open_to_buses(OsmData& d, const Frame& fr, const std::vector<const std::vector<std::pair<double, double>>*>& shapes) {
    constexpr double kCell = 50;
    const auto cell = [](double v) { return static_cast<int>(std::floor(v / kCell)); };
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> drawn; // their stretches
    for (const auto* s : shapes)
        for (std::size_t i = 1; s && i < s->size(); ++i) {
            const V2d a = fr.to_plane((*s)[i - 1].first, (*s)[i - 1].second), b = fr.to_plane((*s)[i].first, (*s)[i].second);
            for (int x = cell((std::min)(a.x, b.x) - 12); x <= cell((std::max)(a.x, b.x) + 12); ++x)
                for (int y = cell((std::min)(a.y, b.y) - 12); y <= cell((std::max)(a.y, b.y) + 12); ++y) drawn[{x, y}].push_back({a, b});
        }
    const auto along = [&](V2d p, V2d u, double r) { // one of them passes there, the same way or the other
        const auto c = drawn.find({cell(p.x), cell(p.y)});
        if (c == drawn.end()) return false;
        for (const auto& [a, b] : c->second) {
            const V2d e = b - a;
            const double n = e.x * e.x + e.y * e.y;
            if (n < 0.01) continue;
            const double t = (std::clamp)(((p.x - a.x) * e.x + (p.y - a.y) * e.y) / n, 0.0, 1.0);
            if (len(p - (a + e * t)) < r && std::fabs(e.x * u.x + e.y * u.y) > 0.9 * std::sqrt(n)) return true;
        }
        return false;
    };
    int opened = 0;
    for (auto& [id, w] : d.ways) {
        if (tag(w.tags, "highway") != "pedestrian" || tag(w.tags, "area") == "yes" || w.nodes.size() < 2) continue;
        const auto buses = [&](const char* k) { const auto& v = tag(w.tags, k); return v == "yes" || v == "designated" || v == "permissive"; };
        const double r = buses("bus") || buses("psv") ? 10 : 3; // (the others only where the line is drawn right on them)
        double on = 0, all = 0;
        for (std::size_t i = 1; i < w.nodes.size(); ++i) {
            const auto a = d.nodes.find(w.nodes[i - 1]), b = d.nodes.find(w.nodes[i]);
            if (a == d.nodes.end() || b == d.nodes.end()) continue;
            const V2d p = fr.to_plane(a->second.lat, a->second.lon), q = fr.to_plane(b->second.lat, b->second.lon);
            const double l = len(q - p);
            all += l;
            if (l > 0.1 && along((p + q) * 0.5, norm(q - p), r)) on += l;
        }
        if (r > 5 && on < 0.5 * all && on < 15) continue; // (drawn right on it, a few metres count: the corner of a square)
        if (on < 1) continue;
        for (auto& [k, v] : w.tags)
            if (k == "highway") v = "living_street";
        std::erase_if(w.tags, [](const auto& t) { return t.first == "access" || t.first == "motor_vehicle" || t.first == "vehicle"; });
        ++opened;
    }
    return opened;
}

std::vector<std::int64_t> match_shape(const OsmData& d, const Frame& fr, const std::vector<std::pair<double, double>>& shape, const std::string& ref) {
    std::vector<V2d> sp;
    for (const auto& s : shape) {
        const V2d p = fr.to_plane(s.first, s.second);
        if (sp.empty() || len(p - sp.back()) > 0.5) sp.push_back(p);
    }
    if (sp.size() < 2) return {};
    // where it is every ~35 m, and which way it heads there
    struct At {
        V2d p, d;
        double s = 0;
    };
    std::vector<At> at;
    {
        double all = 0;
        for (std::size_t i = 0; i + 1 < sp.size(); ++i) all += len(sp[i + 1] - sp[i]);
        const int n = (std::max)(1, static_cast<int>(std::lround(all / 35)));
        std::size_t i = 0;
        double before = 0;
        for (int k = 0; k <= n; ++k) {
            const double s = all * k / n;
            while (i + 2 < sp.size() && before + len(sp[i + 1] - sp[i]) < s) before += len(sp[i + 1] - sp[i]), ++i;
            const V2d u = norm(sp[i + 1] - sp[i]);
            at.push_back({sp[i] + u * (s - before), u, s});
        }
    }
    constexpr double kCell = 80;
    const auto cell = [](V2d p) { return std::pair<int, int>(static_cast<int>(std::floor(p.x / kCell)), static_cast<int>(std::floor(p.y / kCell))); };
    std::map<std::pair<int, int>, std::vector<int>> by_cell; // its places
    std::map<std::pair<int, int>, bool> close;               // the streets worth knowing: within ~250 m
    for (std::size_t i = 0; i < at.size(); ++i) {
        const auto c = cell(at[i].p);
        by_cell[c].push_back(static_cast<int>(i));
        for (int a = -3; a <= 3; ++a)
            for (int b = -3; b <= 3; ++b) close[{c.first + a, c.second + b}] = true;
    }
    std::vector<Seg> segs;
    std::unordered_map<std::int64_t, std::vector<int>> out_of; // node -> stretches leaving it
    std::set<std::int64_t> here, bus_here; // the ways round it, those of the buses' own among them
    std::vector<const OWay*> ways;
    for (const auto& [id, w] : d.ways)
        if (drivable(w.tags)) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    for (const OWay* w : ways) {
        const bool own = bus_road(w->tags);
        const auto [fwd, back] = dirs_of(w->tags);
        const std::string &hw = tag(w->tags, "highway"), &ac = tag(w->tags, "access");
        double dear_way = hw == "service" ? 3.0 : hw == "living_street" ? 1.0 : 0.0;
        if ((ac == "no" || ac == "private") && tag(w->tags, "bus").empty() && tag(w->tags, "psv").empty()) dear_way += 6.0;
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
            const auto a = d.nodes.find(w->nodes[i]), b = d.nodes.find(w->nodes[i + 1]);
            if (a == d.nodes.end() || b == d.nodes.end()) continue;
            const V2d pa = fr.to_plane(a->second.lat, a->second.lon), pb = fr.to_plane(b->second.lat, b->second.lon);
            if (!close.count(cell(pa)) && !close.count(cell(pb))) continue;
            const double l = len(pb - pa);
            if (l < 1e-6) continue;
            here.insert(w->id);
            if (own) bus_here.insert(w->id);
            // (where the line begins or ends, a lane of the buses' own is a terminal's bay and no back way: with a service road's
            // price on it, lines that leave from three of Lucca's rows were all put in the street beside them)
            const bool bay = own && hw == "service" && (std::min)(seg_dist(sp.front(), pa, pb), seg_dist(sp.back(), pa, pb)) < 120;
            const double dear = bay ? 0.0 : dear_way;
            if (fwd) out_of[w->nodes[i]].push_back(static_cast<int>(segs.size())), segs.push_back({w->nodes[i], w->nodes[i + 1], pa, pb, l, dear, dear * 4, own});
            if (back) out_of[w->nodes[i + 1]].push_back(static_cast<int>(segs.size())), segs.push_back({w->nodes[i + 1], w->nodes[i], pb, pa, l, dear, dear * 4, own});
        }
    }
    if (segs.empty()) return {};
    // where it may be at each of its places
    constexpr double kFar = 45;
    std::vector<std::vector<Place>> may(at.size());
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const Seg& g = segs[i];
        const V2d u = (g.pb - g.pa) * (1 / g.l);
        const auto lo = cell({(std::min)(g.pa.x, g.pb.x) - kFar, (std::min)(g.pa.y, g.pb.y) - kFar});
        const auto hi = cell({(std::max)(g.pa.x, g.pb.x) + kFar, (std::max)(g.pa.y, g.pb.y) + kFar});
        for (int cx = lo.first; cx <= hi.first; ++cx)
            for (int cy = lo.second; cy <= hi.second; ++cy) {
                const auto it = by_cell.find({cx, cy});
                if (it == by_cell.end()) continue;
                for (const int k : it->second) {
                    const At& q = at[static_cast<std::size_t>(k)];
                    const double s = std::clamp(dot(q.p - g.pa, u), 0.0, g.l), away = len(q.p - (g.pa + u * s));
                    if (away > kFar) continue;
                    may[static_cast<std::size_t>(k)].push_back({static_cast<int>(i), s, away * away / 128.0 + (1 - dot(u, q.d)) * 3.0 + g.dear, away, dot(u, q.d)});
                }
            }
    }
    // Along a Metrobus the line is on it, whichever carriageway its way was drawn over, and stays on it for as long as the
    // two run together: judged by the stretch as a whole, not block by block. What the map says of the line's number goes
    // first: where it knows the line here and not on those lanes, it stays in the street.
    if (!bus_here.empty()) {
        bool known = false, uses = false;
        if (const std::string no = number_of(ref); !no.empty())
            for (const auto& [id, r] : d.rels) {
                const std::string& kind = tag(r.tags, "route");
                if ((kind != "bus" && kind != "trolleybus" && kind != "minibus") || number_of(tag(r.tags, "ref")) != no) continue;
                for (const auto& m : r.members)
                    if (m.type == 'w') known |= here.count(m.ref) > 0, uses |= bus_here.count(m.ref) > 0;
            }
        if (uses || !known) {
            constexpr double kBeside = 25;
            const auto on = [&](const Place& p) { return segs[static_cast<std::size_t>(p.seg)].bus && p.away <= kBeside && p.along > 0.9; };
            std::vector<char> has(at.size(), 0);
            std::vector<std::pair<std::size_t, std::size_t>> runs;
            for (std::size_t i = 0; i < at.size(); ++i) {
                has[i] = std::any_of(may[i].begin(), may[i].end(), on);
                if (!has[i]) continue;
                if (!runs.empty() && i - runs.back().second <= 4) runs.back().second = i; // (a big crossing, a break in its lanes)
                else runs.push_back({i, i});
            }
            // (somebody else's, passed for a few blocks: not this line's)
            std::erase_if(runs, [&](const auto& r) { return at[r.second].s - at[r.first].s < (uses ? 150.0 : 400.0); });
            for (const auto& [a, b] : runs)
                for (std::size_t i = a; i <= b; ++i)
                    for (auto& p : may[i]) {
                        if (on(p)) p.cost = (1 - p.along) * 3.0;
                        else if (has[i] && p.along > 0.7) p.cost += 4.0;
                    }
            if (!runs.empty())
                for (auto& g : segs)
                    if (g.bus) g.toll = 0;
        }
    }
    for (auto& m : may) {
        std::sort(m.begin(), m.end(), [](const Place& a, const Place& b) { return a.cost < b.cost; });
        if (m.size() > 14) m.resize(14);
    }
    // the ways from a stretch's end to all others within reach: node -> (metres, the stretch it was reached by)
    using Reach = std::unordered_map<std::int64_t, std::pair<double, int>>;
    const auto reach = [&](int from, double most) {
        Reach r;
        std::vector<std::pair<double, std::int64_t>> h;
        const auto up = std::greater<std::pair<double, std::int64_t>>();
        const std::int64_t n0 = segs[static_cast<std::size_t>(from)].b;
        r[n0] = {0, from};
        h.push_back({0, n0});
        while (!h.empty()) {
            std::pop_heap(h.begin(), h.end(), up);
            const auto [c, n] = h.back();
            h.pop_back();
            const auto got = r[n];
            if (c > got.first) continue;
            const auto o = out_of.find(n);
            if (o == out_of.end()) continue;
            for (const int g : o->second) {
                const Seg& s = segs[static_cast<std::size_t>(g)];
                if (s.b == segs[static_cast<std::size_t>(got.second)].a) continue; // (no turning round on the spot)
                const double t = c + s.l + s.toll;
                if (t > most) continue;
                const auto it = r.find(s.b);
                if (it != r.end() && it->second.first <= t) continue;
                r[s.b] = {t, g};
                h.push_back({t, s.b});
                std::push_heap(h.begin(), h.end(), up);
            }
        }
        return r;
    };
    struct State {
        double cost = 1e18;
        int from = -1;       // the place before
        std::vector<int> by; // the stretches between, the last one the place's own
    };
    std::vector<std::vector<State>> st(at.size());
    std::vector<int> prev(at.size(), -1); // the sample before that has places
    int last = -1;
    std::vector<int> whole; // the result's stretches, parts already settled
    const auto settle = [&](int i) {
        if (i < 0) return;
        std::vector<std::vector<int>> parts;
        std::size_t k = 0;
        for (std::size_t j = 1; j < st[static_cast<std::size_t>(i)].size(); ++j)
            if (st[static_cast<std::size_t>(i)][j].cost < st[static_cast<std::size_t>(i)][k].cost) k = j;
        while (i >= 0) {
            const State& s = st[static_cast<std::size_t>(i)][k];
            if (s.from < 0) {
                parts.push_back({may[static_cast<std::size_t>(i)][k].seg});
                break;
            }
            parts.push_back(s.by);
            k = static_cast<std::size_t>(s.from);
            i = prev[static_cast<std::size_t>(i)];
        }
        for (auto it = parts.rbegin(); it != parts.rend(); ++it)
            for (const int g : *it)
                if (whole.empty() || whole.back() != g) whole.push_back(g);
    };
    for (std::size_t i = 0; i < at.size(); ++i) {
        const auto& m = may[i];
        if (m.empty()) continue;
        std::vector<State> now(m.size());
        bool any = false;
        const double want = last >= 0 ? at[i].s - at[static_cast<std::size_t>(last)].s : 0;
        for (const double past : {250.0, 1200.0}) { // (no way on close by: further round)
            if (last < 0 || any) break;
            const auto& lm = may[static_cast<std::size_t>(last)];
            const auto& ls = st[static_cast<std::size_t>(last)];
            std::unordered_map<int, Reach> known;
            for (std::size_t a = 0; a < lm.size(); ++a) {
                if (ls[a].cost > 1e17) continue;
                const Seg& ga = segs[static_cast<std::size_t>(lm[a].seg)];
                auto kn = known.find(lm[a].seg);
                if (kn == known.end()) kn = known.emplace(lm[a].seg, reach(lm[a].seg, want * 3 + past)).first;
                for (std::size_t b = 0; b < m.size(); ++b) {
                    double go = 0;
                    const bool same = m[b].seg == lm[a].seg && m[b].s >= lm[a].s - 8;
                    const Seg& gb = segs[static_cast<std::size_t>(m[b].seg)];
                    if (same) {
                        go = (std::max)(0.0, m[b].s - lm[a].s);
                    } else {
                        const auto r = kn->second.find(gb.a);
                        if (r == kn->second.end()) continue;
                        if (segs[static_cast<std::size_t>(r->second.second)].a == gb.b) continue; // (turning round)
                        go = ga.l - lm[a].s + r->second.first + m[b].s;
                    }
                    const double c = ls[a].cost + m[b].cost + std::fabs(go - want) / 10;
                    if (c >= now[b].cost) continue;
                    now[b].cost = c;
                    now[b].from = static_cast<int>(a);
                    now[b].by = {m[b].seg};
                    if (!same) {
                        std::int64_t n = gb.a;
                        while (n != ga.b) {
                            const int g = kn->second.at(n).second;
                            now[b].by.push_back(g);
                            n = segs[static_cast<std::size_t>(g)].a;
                        }
                        std::reverse(now[b].by.begin(), now[b].by.end());
                    }
                    any = true;
                }
            }
        }
        // Drawn over a street a bus may not drive that way (a diversion, a direction changed since): on from where the two
        // meet again, by the streets that lead there. Without this all that came after was lost.
        if (last >= 0) {
            const auto least = [](const std::vector<State>& v) {
                double c = 1e18;
                for (const auto& s : v) c = (std::min)(c, s.cost);
                return c;
            };
            const bool end = i + 1 == at.size();
            if (end ? !any : want < 1800 && (!any || least(now) - least(st[static_cast<std::size_t>(last)]) > 60 + want * 0.15)) continue;
        }
        if (!any) { // no way on from there: what is known so away is settled, and it starts again here
            settle(last);
            for (std::size_t b = 0; b < m.size(); ++b) now[b].cost = m[b].cost, now[b].from = -1;
        }
        prev[i] = any ? last : -1;
        st[i] = std::move(now);
        last = static_cast<int>(i);
    }
    settle(last);
    // its nodes; parts that do not meet are joined by the shortest way
    std::vector<std::int64_t> out;
    int on = -1;
    for (const int g : whole) {
        const Seg& s = segs[static_cast<std::size_t>(g)];
        if (out.empty()) out.push_back(s.a);
        if (out.back() != s.a) {
            const Reach r = reach(on, 5000);
            std::vector<std::int64_t> leg;
            if (const auto it = r.find(s.a); it != r.end())
                for (std::int64_t n = s.a; n != out.back(); n = segs[static_cast<std::size_t>(r.at(n).second)].a) leg.push_back(n);
            if (leg.empty()) { // (it turns round where nobody may, in the middle of a street: on foot, so to say)
                std::unordered_map<std::int64_t, std::vector<std::pair<std::int64_t, double>>> any_way;
                for (const auto& [n, v] : out_of)
                    for (const int k : v) {
                        const Seg& e = segs[static_cast<std::size_t>(k)];
                        any_way[e.a].emplace_back(e.b, e.l), any_way[e.b].emplace_back(e.a, e.l * 3);
                    }
                std::unordered_map<std::int64_t, std::pair<double, std::int64_t>> got{{out.back(), {0.0, 0}}};
                std::set<std::pair<double, std::int64_t>> todo{{0.0, out.back()}};
                while (!todo.empty()) {
                    const auto [c, n] = *todo.begin();
                    todo.erase(todo.begin());
                    if (n == s.a || c > 6000) break;
                    for (const auto& [to, l] : any_way[n]) {
                        const auto had = got.find(to);
                        if (had != got.end() && had->second.first <= c + l) continue;
                        if (had != got.end()) todo.erase({had->second.first, to});
                        got[to] = {c + l, n};
                        todo.insert({c + l, to});
                    }
                }
                if (got.count(s.a))
                    for (std::int64_t n = s.a; n != out.back(); n = got.at(n).second) leg.push_back(n);
            }
            if (leg.empty()) leg.push_back(s.a); // (no way at all: a gap there, and what follows stays)
            out.insert(out.end(), leg.rbegin(), leg.rend());
        }
        out.push_back(s.b);
        on = g;
    }
    return out;
}

// ---- a line whose agency gives its stops and not the way between them ----

namespace {

// The streets as a bus drives them, from stretch to stretch: with the turns forbidden, and what each kind of street costs.
struct Drive {
    struct G {
        std::int64_t a = 0, b = 0, way = 0;
        V2d pa, u;
        double l = 0, cost = 0;
    };
    std::vector<G> g;
    std::unordered_map<std::int64_t, std::vector<int>> out;
    std::map<std::pair<std::int64_t, std::int64_t>, std::set<std::int64_t>> no, only; // at a node, out of a way: into these ways
    // of the last search: each stretch's cost up to its end, and the one before it
    std::vector<double> cost;
    std::vector<int> before, seen, done;
    int turn = 0;

    static double price(const std::string& h) {
        static const std::map<std::string, double> k = {{"motorway", 0.8}, {"motorway_link", 0.9}, {"trunk", 0.9}, {"trunk_link", 1.0}, {"primary", 1.0},
                                                        {"primary_link", 1.05}, {"secondary", 1.0}, {"secondary_link", 1.05}, {"tertiary", 1.08}, {"tertiary_link", 1.12},
                                                        {"unclassified", 1.25}, {"residential", 1.4}, {"living_street", 2.2}, {"service", 2.6}};
        const auto i = k.find(h);
        return i == k.end() ? 1.4 : i->second;
    }

    Drive(const OsmData& d, const Frame& fr, const std::string& ref) {
        std::set<std::int64_t> mine; // the streets OpenStreetMap has for a line of that number: they settle what the stops leave open
        for (const auto& [id, r] : d.rels) {
            if (tag(r.tags, "type") == "route") {
                if (!ref.empty() && tag(r.tags, "ref") == ref)
                    for (const auto& m : r.members)
                        if (m.type == 'w') mine.insert(m.ref);
                continue;
            }
            const std::string& own = tag(r.tags, "restriction:bus");
            const std::string &k = own.empty() ? tag(r.tags, "restriction") : own, &ex = tag(r.tags, "except");
            const bool o = k.rfind("only_", 0) == 0;
            if ((!o && k.rfind("no_", 0) != 0) || ex.find("psv") != std::string::npos || ex.find("bus") != std::string::npos) continue;
            for (const auto& v : r.members)
                for (const auto& f : r.members)
                    for (const auto& t : r.members)
                        if (v.type == 'n' && v.role == "via" && f.type == 'w' && f.role == "from" && t.type == 'w' && t.role == "to") (o ? only : no)[{v.ref, f.ref}].insert(t.ref);
        }
        std::vector<const OWay*> ways;
        for (const auto& [id, w] : d.ways)
            if (drivable(w.tags)) ways.push_back(&w);
        std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
        for (const OWay* w : ways) {
            const auto [fwd, back] = dirs_of(w->tags);
            const std::string &ac = tag(w->tags, "access"), &bus = tag(w->tags, "bus"), &psv = tag(w->tags, "psv");
            const bool own = mine.count(w->id) > 0;
            double k = price(tag(w->tags, "highway"));
            if (bus_road(w->tags)) k = 0.7;
            else if (!own && (ac == "no" || ac == "private") && bus.empty() && psv.empty()) k *= 2;
            if ((bus == "no" && psv != "yes") || psv == "no") k *= 4;
            if (own) k *= 0.45;
            for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
                const auto a = d.nodes.find(w->nodes[i]), b = d.nodes.find(w->nodes[i + 1]);
                if (a == d.nodes.end() || b == d.nodes.end()) continue;
                const V2d pa = fr.to_plane(a->second.lat, a->second.lon), pb = fr.to_plane(b->second.lat, b->second.lon);
                const double l = len(pb - pa);
                if (l < 1e-6) continue;
                const V2d u = (pb - pa) * (1 / l);
                if (fwd) out[w->nodes[i]].push_back(static_cast<int>(g.size())), g.push_back({w->nodes[i], w->nodes[i + 1], w->id, pa, u, l, l * k});
                if (back) out[w->nodes[i + 1]].push_back(static_cast<int>(g.size())), g.push_back({w->nodes[i + 1], w->nodes[i], w->id, pb, u * -1.0, l, l * k});
            }
        }
        cost.resize(g.size()), before.resize(g.size()), seen.resize(g.size()), done.resize(g.size());
    }
    const G& at(int i) const { return g[static_cast<std::size_t>(i)]; }
    [[nodiscard]] bool banned(const G& a, const G& b) const {
        if (a.way == b.way) return false;
        const std::pair k(a.b, a.way);
        if (const auto i = no.find(k); i != no.end() && i->second.count(b.way)) return true;
        const auto i = only.find(k);
        return i != only.end() && !i->second.count(b.way);
    }
    [[nodiscard]] bool got(int i) const { return seen[static_cast<std::size_t>(i)] == turn; }
    // From the end of a stretch on, until all of `want` are reached or it costs over `most`.
    void search(int from, double most, const std::set<int>& want) {
        ++turn;
        std::vector<std::pair<double, int>> h{{0.0, from}};
        const auto up = std::greater<std::pair<double, int>>();
        cost[static_cast<std::size_t>(from)] = 0, before[static_cast<std::size_t>(from)] = -1, seen[static_cast<std::size_t>(from)] = turn;
        std::size_t left = want.size() - want.count(from);
        while (!h.empty() && left > 0) {
            std::pop_heap(h.begin(), h.end(), up);
            const auto [c, i] = h.back();
            h.pop_back();
            auto& over = done[static_cast<std::size_t>(i)];
            if (over == turn) continue;
            over = turn;
            if (i != from && want.count(i)) --left;
            const G& a = at(i);
            const auto o = out.find(a.b);
            if (o == out.end()) continue;
            for (const int j : o->second) {
                const G& b = at(j);
                double t = c + b.cost;
                if (b.b == a.a) {
                    if (o->second.size() > 1) continue;
                    t += 150; // (the end of a dead end: it turns round there)
                } else {
                    const double q = dot(a.u, b.u);
                    t += q > 0.7 ? 0 : q > -0.5 ? 12 : 60;
                }
                const auto k = static_cast<std::size_t>(j);
                if (t > most || (seen[k] == turn && cost[k] <= t) || banned(a, b)) continue;
                seen[k] = turn, cost[k] = t, before[k] = i;
                h.push_back({t, j});
                std::push_heap(h.begin(), h.end(), up);
            }
        }
    }
};

// The stretches from the first stop to the last, all of it judged at once, and what it costs (in tens of metres).
std::vector<int> drive_by(Drive& s, const std::vector<V2d>& stops, bool left, double& total) {
    constexpr double kCell = 80, kSkip = 60;
    total = 1e18;
    std::map<std::pair<int, int>, std::vector<int>> cells;
    const auto c1 = [](double v) { return static_cast<int>(std::floor(v / kCell)); };
    for (std::size_t i = 0; i < s.g.size(); ++i) {
        const V2d p = s.g[i].pa, q = p + s.g[i].u * s.g[i].l;
        for (int x = c1((std::min)(p.x, q.x)); x <= c1((std::max)(p.x, q.x)); ++x)
            for (int y = c1((std::min)(p.y, q.y)); y <= c1((std::max)(p.y, q.y)); ++y) cells[{x, y}].push_back(static_cast<int>(i));
    }
    struct Spot {
        int seg = 0;
        double s = 0, cost = 0;
    };
    struct Best {
        double cost = 1e18;
        int k = -1, spot = -1; // the stop before, and where at it
        std::vector<int> by;
    };
    std::vector<std::vector<Spot>> at;
    std::vector<V2d> where;
    for (const V2d p : stops) {
        std::vector<Spot> v;
        for (const double r : {45.0, 130.0}) { // (some stand far off: a station's middle)
            if (!v.empty()) break;
            std::set<int> had;
            for (int x = c1(p.x - r); x <= c1(p.x + r); ++x)
                for (int y = c1(p.y - r); y <= c1(p.y + r); ++y) {
                    const auto c = cells.find({x, y});
                    if (c == cells.end()) continue;
                    for (const int i : c->second) {
                        if (!had.insert(i).second) continue;
                        const auto& g = s.at(i);
                        const double q = std::clamp(dot(p - g.pa, g.u), 0.0, g.l), away = len(p - (g.pa + g.u * q));
                        if (away > r) continue;
                        const bool wrong = away > 2 && away < 30 && (cross(g.u, p - g.pa) > 0) != left; // (its pole stands across the street)
                        v.push_back({i, q, away * away / 128 + (wrong ? 6.0 : 0.0) + (g.cost / g.l - 0.45) * 2});
                    }
                }
        }
        if (v.empty()) continue;
        std::sort(v.begin(), v.end(), [](const Spot& a, const Spot& b) { return std::tie(a.cost, a.seg) < std::tie(b.cost, b.seg); });
        if (v.size() > 16) v.resize(16);
        at.push_back(std::move(v));
        where.push_back(p);
    }
    const std::size_t n = at.size();
    if (n < 2) return {};
    std::vector<double> run(n, 0.0);
    for (std::size_t k = 1; k < n; ++k) run[k] = run[k - 1] + len(where[k] - where[k - 1]);
    std::vector<std::vector<Best>> best(n);
    for (std::size_t k = 0; k < n; ++k) {
        best[k].resize(at[k].size());
        if (k < 3) // (a stop in the wrong place may be left out, at a price)
            for (std::size_t b = 0; b < at[k].size(); ++b) best[k][b].cost = at[k][b].cost + kSkip * static_cast<double>(k) + run[k] * 0.4;
    }
    for (std::size_t k = 0; k + 1 < n; ++k) {
        const std::size_t to = (std::min)(n - 1, k + 3);
        std::set<int> want;
        for (std::size_t j = k + 1; j <= to; ++j)
            for (const auto& p : at[j]) want.insert(p.seg);
        double most = 0;
        for (std::size_t j = k + 1; j <= to; ++j) most = (std::max)(most, len(where[j] - where[k]) * 5.6 + 1500);
        for (std::size_t a = 0; a < at[k].size(); ++a) {
            const Spot from = at[k][a];
            const double base = best[k][a].cost;
            if (base > 1e17) continue;
            const auto& ga = s.at(from.seg);
            s.search(from.seg, most, want);
            for (std::size_t j = k + 1; j <= to; ++j)
                for (std::size_t b = 0; b < at[j].size(); ++b) {
                    const Spot& p = at[j][b];
                    const auto& gb = s.at(p.seg);
                    const bool same = p.seg == from.seg;
                    double go = 0;
                    if (same) {
                        if (p.s < from.s - 8) continue;
                        go = (std::max)(0.0, p.s - from.s) * ga.cost / ga.l;
                    } else {
                        if (!s.got(p.seg)) continue;
                        go = (ga.l - from.s) * ga.cost / ga.l + s.cost[static_cast<std::size_t>(p.seg)] - (gb.l - p.s) * gb.cost / gb.l;
                    }
                    const double c = base + kSkip * static_cast<double>(j - k - 1) + go / 10 + p.cost;
                    auto& o = best[j][b];
                    if (c >= o.cost) continue;
                    o.cost = c, o.k = static_cast<int>(k), o.spot = static_cast<int>(a);
                    o.by.clear();
                    if (same) o.by.push_back(p.seg);
                    else
                        for (int x = p.seg; x >= 0; x = s.before[static_cast<std::size_t>(x)]) o.by.push_back(x);
                    std::reverse(o.by.begin(), o.by.end());
                }
        }
    }
    int k = -1, b = -1;
    for (std::size_t j = n > 3 ? n - 3 : 0; j < n; ++j)
        for (std::size_t i = 0; i < best[j].size(); ++i)
            if (const double c = best[j][i].cost + kSkip * static_cast<double>(n - 1 - j) + (run[n - 1] - run[j]) * 0.4; c < total) total = c, k = static_cast<int>(j), b = static_cast<int>(i);
    std::vector<const std::vector<int>*> parts;
    while (k >= 0) {
        const auto& o = best[static_cast<std::size_t>(k)][static_cast<std::size_t>(b)];
        if (o.k < 0) break;
        parts.push_back(&o.by);
        k = o.k, b = o.spot;
    }
    std::vector<int> whole;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        for (const int g : **it)
            if (whole.empty() || whole.back() != g) whole.push_back(g);
    return whole;
}

} // namespace

std::vector<std::pair<double, double>> way_by_stops(const OsmData& d, const std::vector<std::pair<double, double>>& stops, int left_hand, const std::string& ref) {
    if (stops.size() < 2) return {};
    Frame fr;
    fr.set_origin(stops[stops.size() / 2].first, stops[stops.size() / 2].second);
    std::vector<V2d> at;
    for (const auto& s : stops) at.push_back(fr.to_plane(s.first, s.second));
    Drive s(d, fr, ref);
    if (s.g.empty()) return {};
    double c = 0, c2 = 0;
    auto v = drive_by(s, at, left_hand > 0, c);
    if (left_hand < 0) // (not known: the side its stops say)
        if (auto w = drive_by(s, at, true, c2); c2 < c) v = std::move(w);
    std::vector<std::pair<double, double>> out;
    const auto put = [&](std::int64_t id) {
        const auto& n = d.nodes.at(id);
        if (out.empty() || out.back() != std::pair(n.lat, n.lon)) out.emplace_back(n.lat, n.lon);
    };
    for (const int g : v) put(s.at(g).a), put(s.at(g).b);
    return out;
}

// ---- a line drawn by hand (own_line.hpp) ----

int one_way_of(const Tags& t) {
    const auto [fwd, back] = dirs_of(t);
    return fwd && back ? 0 : fwd ? 1 : -1;
}

struct StreetRouter::Impl {
    static constexpr double kCell = 80;
    Drive s;
    std::map<std::pair<int, int>, std::vector<int>> cells;
    static int at(double v) { return static_cast<int>(std::floor(v / kCell)); }
    Impl(const OsmData& d, const Frame& fr) : s(d, fr, {}) {
        for (std::size_t i = 0; i < s.g.size(); ++i) {
            const V2d p = s.g[i].pa, q = p + s.g[i].u * s.g[i].l;
            for (int x = at((std::min)(p.x, q.x)); x <= at((std::max)(p.x, q.x)); ++x)
                for (int y = at((std::min)(p.y, q.y)); y <= at((std::max)(p.y, q.y)); ++y) cells[{x, y}].push_back(static_cast<int>(i));
        }
    }
};
StreetRouter::StreetRouter(const OsmData& d, const Frame& fr) : p_(std::make_unique<Impl>(d, fr)) {}
StreetRouter::~StreetRouter() = default;

std::vector<StreetRouter::Leg> StreetRouter::through(const std::vector<V2d>& points, bool loose) {
    auto& s = p_->s;
    const std::size_t n = points.size();
    std::vector<Leg> out;
    if (n < 2) return out;
    out.resize(n - 1);
    struct Spot {
        int seg = 0;
        double s = 0, cost = 0;
        int spot = -1; // where at the point before
        double all = 1e18;
        std::vector<int> by;
    };
    std::vector<std::vector<Spot>> at(n);
    for (std::size_t k = 0; k < n; ++k) {
        const V2d p = points[k];
        for (const double r : {loose ? 180.0 : 40.0, 180.0}) {
            if (!at[k].empty()) break;
            std::set<int> had;
            std::map<std::pair<std::int64_t, bool>, Spot> by_way; // (the best place of each street, one for each way it is driven)
            std::map<std::int64_t, V2d> dir;
            for (int x = Impl::at(p.x - r); x <= Impl::at(p.x + r); ++x)
                for (int y = Impl::at(p.y - r); y <= Impl::at(p.y + r); ++y) {
                    const auto c = p_->cells.find({x, y});
                    if (c == p_->cells.end()) continue;
                    for (const int i : c->second) {
                        if (!had.insert(i).second) continue;
                        const auto& g = s.at(i);
                        const double q = std::clamp(dot(p - g.pa, g.u), 0.0, g.l), away = len(p - (g.pa + g.u * q));
                        if (away > r) continue;
                        const double cost = away / (loose ? 8 : 2) + (g.cost / g.l - 0.7) * 3;
                        auto& o = by_way[{g.way, dot(dir.emplace(g.way, g.u).first->second, g.u) > 0}];
                        if (o.cost == 0 || cost < o.cost) o.seg = i, o.s = q, o.cost = (std::max)(1e-6, cost);
                    }
                }
            for (const auto& [w, o] : by_way) at[k].push_back(o);
        }
        std::sort(at[k].begin(), at[k].end(), [](const Spot& a, const Spot& b) { return std::tie(a.cost, a.seg) < std::tie(b.cost, b.seg); });
        if (at[k].size() > (loose ? 14u : 10u)) at[k].resize(loose ? 14 : 10);
    }
    for (auto& a : at[0]) a.all = a.cost;
    for (std::size_t k = 0; k + 1 < n; ++k) {
        std::set<int> want;
        for (const auto& b : at[k + 1]) want.insert(b.seg);
        const double gap = len(points[k + 1] - points[k]), most = gap * 5.6 + 2500;
        bool any = false;
        if (gap < 60000)
            for (std::size_t i = 0; i < at[k].size() && !want.empty(); ++i) {
                const Spot& a = at[k][i];
                if (a.all > 1e17) continue;
                const auto& ga = s.at(a.seg);
                s.search(a.seg, most, want);
                for (auto& b : at[k + 1]) {
                    const auto& gb = s.at(b.seg);
                    const bool same = b.seg == a.seg;
                    double go = 0;
                    if (same) {
                        if (b.s < a.s - 1) continue;
                        go = (std::max)(0.0, b.s - a.s) * ga.cost / ga.l;
                    } else {
                        if (!s.got(b.seg)) continue;
                        go = (ga.l - a.s) * ga.cost / ga.l + s.cost[static_cast<std::size_t>(b.seg)] - (gb.l - b.s) * gb.cost / gb.l;
                    }
                    const double c = a.all + go / 10 + b.cost;
                    if (c >= b.all) continue;
                    any = true;
                    b.all = c, b.spot = static_cast<int>(i);
                    b.by.clear();
                    if (same) b.by.push_back(b.seg);
                    else
                        for (int x = b.seg; x >= 0; x = s.before[static_cast<std::size_t>(x)]) b.by.push_back(x);
                    std::reverse(b.by.begin(), b.by.end());
                }
            }
        if (!any) // (nothing joins them: it begins again there)
            for (auto& b : at[k + 1]) b.all = b.cost;
    }
    std::vector<int> on(n, -1);
    for (std::size_t k = n; k-- > 0;) {
        if (on[k] < 0) {
            double best = 1e17;
            for (std::size_t i = 0; i < at[k].size(); ++i)
                if (at[k][i].all < best) best = at[k][i].all, on[k] = static_cast<int>(i);
        }
        if (k > 0 && on[k] >= 0) on[k - 1] = at[k][static_cast<std::size_t>(on[k])].spot;
    }
    const auto place = [&](std::size_t k) {
        if (on[k] < 0) return points[k];
        const auto& a = at[k][static_cast<std::size_t>(on[k])];
        return s.at(a.seg).pa + s.at(a.seg).u * a.s;
    };
    for (std::size_t k = 0; k + 1 < n; ++k) {
        auto& l = out[k];
        l.pts.push_back(place(k));
        if (on[k + 1] >= 0) {
            const auto& b = at[k + 1][static_cast<std::size_t>(on[k + 1])];
            l.ok = !b.by.empty();
            for (std::size_t i = 1; i < b.by.size(); ++i) l.pts.push_back(s.at(b.by[i]).pa);
        }
        l.pts.push_back(place(k + 1));
    }
    return out;
}

} // namespace omsi::routegen
