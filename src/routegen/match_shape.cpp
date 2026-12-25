// A GTFS line's drawn way put onto the streets: which street, in which direction, it runs along at every moment.
// The whole way is judged at once (Viterbi over the places it may be at every ~35 m), so a parallel carriageway, a
// street crossed or one that is close by does not take it away. A Metrobus along the avenue does: the drawn ways are
// older or coarser than its lanes.
#include "routegen/graph.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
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
        const std::string& ow = tag(w->tags, "oneway");
        const bool one = ow == "yes" || ow == "1" || tag(w->tags, "junction") == "roundabout" || tag(w->tags, "highway") == "motorway";
        const bool bus = against(w->tags), own = bus_road(w->tags);
        const bool fwd = ow != "-1" || bus, back = !one || bus;
        const std::string &hw = tag(w->tags, "highway"), &ac = tag(w->tags, "access");
        double dear = hw == "service" ? 3.0 : hw == "living_street" ? 1.0 : 0.0;
        if ((ac == "no" || ac == "private") && tag(w->tags, "bus").empty() && tag(w->tags, "psv").empty()) dear += 6.0;
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
            const auto a = d.nodes.find(w->nodes[i]), b = d.nodes.find(w->nodes[i + 1]);
            if (a == d.nodes.end() || b == d.nodes.end()) continue;
            const V2d pa = fr.to_plane(a->second.lat, a->second.lon), pb = fr.to_plane(b->second.lat, b->second.lon);
            if (!close.count(cell(pa)) && !close.count(cell(pb))) continue;
            const double l = len(pb - pa);
            if (l < 1e-6) continue;
            here.insert(w->id);
            if (own) bus_here.insert(w->id);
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
        if (last >= 0) {
            const auto& lm = may[static_cast<std::size_t>(last)];
            const auto& ls = st[static_cast<std::size_t>(last)];
            const double want = at[i].s - at[static_cast<std::size_t>(last)].s;
            std::unordered_map<int, Reach> known;
            for (std::size_t a = 0; a < lm.size(); ++a) {
                if (ls[a].cost > 1e17) continue;
                const Seg& ga = segs[static_cast<std::size_t>(lm[a].seg)];
                auto kn = known.find(lm[a].seg);
                if (kn == known.end()) kn = known.emplace(lm[a].seg, reach(lm[a].seg, want * 3 + 250)).first;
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
            if (leg.empty()) continue;
            out.insert(out.end(), leg.rbegin(), leg.rend());
        }
        out.push_back(s.b);
        on = g;
    }
    return out;
}

} // namespace omsi::routegen
