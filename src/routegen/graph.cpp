#include "routegen/graph.hpp"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <queue>
#include <tuple>

namespace omsi::routegen {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kN = 65536.0;
constexpr double kTileEq = 2.0 * kPi * 6378137.0 / kN;

double lat_of_row(double yt) { return std::atan(std::sinh(kPi * (1.0 - 2.0 * yt / kN))); }

struct Uf {
    std::vector<int> p;
    explicit Uf(int n) : p(static_cast<std::size_t>(n)) { std::iota(p.begin(), p.end(), 0); }
    int find(int x) {
        while (p[static_cast<std::size_t>(x)] != x)
            x = p[static_cast<std::size_t>(x)] = p[static_cast<std::size_t>(p[static_cast<std::size_t>(x)])];
        return x;
    }
    bool join(int a, int b) {
        a = find(a);
        b = find(b);
        if (a == b) return false;
        p[static_cast<std::size_t>((std::max)(a, b))] = (std::min)(a, b);
        return true;
    }
};

double line_len(const std::vector<V2d>& p) {
    double l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}

int rank_of(const std::string& h) {
    if (h == "motorway" || h == "motorway_link" || h == "trunk" || h == "trunk_link") return 3;
    if (h == "primary" || h == "primary_link" || h == "secondary" || h == "secondary_link") return 2;
    if (h == "tertiary" || h == "tertiary_link") return 1;
    return 0;
}

// What a street is on the ground, where the map's own word says something else: bus lanes with their own kerbs
// (a Metrobus) are mapped as service ways only buses may use, and 9 de Julio - lights, zebras, 60 km/h - as a trunk road.
std::string kind_of(const Tags& t) {
    const std::string& h = tag(t, "highway");
    if (h == "service") {
        const auto yes = [&](const char* k) { return tag(t, k) == "designated" || tag(t, k) == "yes"; };
        const bool shut = tag(t, "access") == "no" || tag(t, "motor_vehicle") == "no";
        if (tag(t, "bus") == "designated" || tag(t, "psv") == "designated" || (shut && (yes("bus") || yes("psv")))) return "busway";
    }
    if (h == "trunk" || h == "trunk_link") {
        const int v = std::atoi(tag(t, "maxspeed").c_str());
        if (v > 0 && v <= 70 && tag(t, "motorroad") != "yes") return h == "trunk" ? "primary" : "primary_link";
    }
    return h;
}

RoadClass classify(const Edge& e, bool left_hand) {
    RoadClass c;
    c.rank = rank_of(e.highway);
    const bool link = e.highway.size() > 5 && e.highway.compare(e.highway.size() - 5, 5, "_link") == 0;
    int lanes = std::atoi(tag(e.tags, "lanes").c_str());
    double width = std::atof(tag(e.tags, "width").c_str());
    if (width < 4 || width > 40) width = 0;
    if (width == 0 && e.measured > 0) width = e.measured;
    const double lw = c.rank >= 3 || e.highway == "busway" ? 3.5 : c.rank == 2 ? 3.2 : 3.0;
    if (lanes <= 0 || lanes > 10) {
        if (e.oneway) lanes = c.rank == 3 ? (link ? 1 : 3) : c.rank == 2 ? (link ? 1 : 3) : c.rank == 1 ? 2 : 1;
        else lanes = c.rank == 2 && !link ? 4 : 2; // (an avenue)
        if (e.highway == "service" || e.highway == "living_street") lanes = e.oneway ? 1 : 2;
        // the aerial says how wide the asphalt is: what is over the parking strips are lanes
        if (width > 0 && c.rank < 3 && !link) {
            const double usable = width - (c.rank <= 1 ? 2.0 : 0.0);
            const int seen = (std::clamp)(static_cast<int>(usable / lw + 0.15), 1, e.oneway ? 5 : 8);
            lanes = e.oneway ? seen : (std::max)(2, seen / 2 * 2);
        }
        // the arrows painted at its end are one per lane
        if (const std::string& tl = tag(e.tags, "turn:lanes"); e.oneway && !tl.empty())
            lanes = (std::max)(lanes, (std::min)(6, 1 + static_cast<int>(std::count(tl.begin(), tl.end(), '|'))));
    }
    if (e.oneway) {
        c.fwd = (std::clamp)(lanes, 1, 6);
        c.back = 0;
    } else {
        const int lf = std::atoi(tag(e.tags, "lanes:forward").c_str()), lb = std::atoi(tag(e.tags, "lanes:backward").c_str());
        if (lf > 0 && lb > 0 && lf < 6 && lb < 6) c.fwd = lf, c.back = lb;
        else c.fwd = (std::clamp)((lanes + 1) / 2, 1, 5), c.back = (std::clamp)(lanes / 2, 1, 5);
    }
    c.lane_dm = static_cast<int>(lw * 10 + 0.5);
    // parking: where the asphalt is wider than its lanes, else on quiet streets as they usually have
    const double lane_sum = (c.fwd + c.back) * lw;
    const bool can_park = c.rank < 3 && !link && e.highway != "service" && !e.roundabout;
    if (can_park) {
        const double spare = width > 0 ? width - lane_sum : (c.rank <= 1 ? 4.0 : 0.0);
        if (spare >= 3.6) c.park_l_dm = c.park_r_dm = 20;
        else if (spare >= 1.6) (left_hand ? c.park_r_dm : c.park_l_dm) = 20;
    }
    if (c.rank == 3 && !link && e.oneway) { // a hard shoulder on the slow side, a narrow one on the other
        c.park_l_dm = left_hand ? 25 : 8;
        c.park_r_dm = left_hand ? 8 : 25;
    }
    const std::string& sw = tag(e.tags, "sidewalk");
    c.side_dm = c.rank == 3 || sw == "no" || sw == "none" ? 0 : c.rank == 2 ? 35 : 30;
    if (link && sw.empty()) c.side_dm = 0;
    if (e.highway == "service") c.side_dm = 0;
    c.bus_lane = e.highway == "busway" || e.highway == "bus_guideway"; // (its lanes: no cars, see inst())
    if (c.bus_lane) c.park_l_dm = c.park_r_dm = c.side_dm = 0;
    return c;
}

} // namespace

double seg_dist(V2d p, V2d a, V2d b, double* t) {
    const V2d d = b - a;
    const double l2 = dot(d, d);
    const double k = l2 > 1e-12 ? (std::clamp)(dot(p - a, d) / l2, 0.0, 1.0) : 0.0;
    if (t) *t = k;
    return len(p - (a + d * k));
}

void Frame::set_origin(double lat, double lon) {
    const double r = lat * kPi / 180.0;
    xt0_ = std::floor((lon + 180.0) / 360.0 * kN);
    yt0_ = std::floor((1.0 - std::asinh(std::tan(r)) / kPi) / 2.0 * kN);
    s0_ = kTileEq * std::cos(lat_of_row(yt0_ + 0.5));
}
V2d Frame::to_plane(double lat, double lon) const {
    const double r = lat * kPi / 180.0;
    const double xt = (lon + 180.0) / 360.0 * kN, yt = (1.0 - std::asinh(std::tan(r)) / kPi) / 2.0 * kN;
    return {(xt - xt0_) * s0_, (yt0_ + 1.0 - yt) * s0_};
}
void Frame::to_latlon(V2d p, double& lat, double& lon) const {
    lon = (p.x / s0_ + xt0_) / kN * 360.0 - 180.0;
    lat = lat_of_row(yt0_ + 1.0 - p.y / s0_) * 180.0 / kPi;
}
void Frame::tile_of(V2d p, std::int32_t& gx, std::int32_t& gy, double* lx, double* ly) const {
    const double fx = std::floor(p.x / s0_), fy = std::floor(p.y / s0_);
    gx = static_cast<std::int32_t>(fx + xt0_ - 32768.0);
    gy = static_cast<std::int32_t>(fy + 32767.0 - yt0_);
    const double k = scale(gy);
    if (lx) *lx = (p.x - fx * s0_) * k;
    if (ly) *ly = (p.y - fy * s0_) * k;
}
V2d Frame::tile_origin(std::int32_t gx, std::int32_t gy) const {
    return {(gx + 32768.0 - xt0_) * s0_, (gy - 32767.0 + yt0_) * s0_};
}
double Frame::scale(std::int32_t gy) const { return kTileEq * std::cos(lat_of_row(32767.0 - gy + 0.5)) / s0_; }

bool RoadClass::operator<(const RoadClass& o) const {
    return std::tie(fwd, back, lane_dm, park_l_dm, park_r_dm, side_dm, rank, bus_lane) <
           std::tie(o.fwd, o.back, o.lane_dm, o.park_l_dm, o.park_r_dm, o.side_dm, o.rank, o.bus_lane);
}
std::string RoadClass::stem() const {
    return "calle_" + std::to_string(fwd) + "_" + std::to_string(back) + "_w" + std::to_string(lane_dm) + "_e" +
           std::to_string(park_l_dm) + "_" + std::to_string(park_r_dm) + "_v" + std::to_string(side_dm) + "_t" +
           std::to_string(rank) + (bus_lane ? "_b" : "");
}

bool drivable(const Tags& t) {
    static const std::set<std::string> kOk = {"motorway", "motorway_link", "trunk", "trunk_link", "primary", "primary_link",
                                              "secondary", "secondary_link", "tertiary", "tertiary_link", "unclassified",
                                              "residential", "living_street", "service", "busway", "road", "bus_guideway"};
    return kOk.count(tag(t, "highway")) > 0 && tag(t, "area") != "yes";
}

std::vector<std::int64_t> route_nodes(const OsmData& d, const ORelation& r) {
    std::vector<const OWay*> ways;
    for (const auto& m : r.members) {
        if (m.type != 'w' || m.role.rfind("platform", 0) == 0 || m.role.rfind("stop", 0) == 0) continue;
        const auto it = d.ways.find(m.ref);
        if (it == d.ways.end() || it->second.nodes.size() < 2 || !drivable(it->second.tags)) continue;
        ways.push_back(&it->second);
    }
    std::vector<std::int64_t> out;
    auto touches = [](const OWay* w, std::int64_t n) { return std::find(w->nodes.begin(), w->nodes.end(), n) != w->nodes.end(); };
    for (std::size_t i = 0; i < ways.size(); ++i) {
        std::vector<std::int64_t> n = ways[i]->nodes;
        const bool loop = n.front() == n.back();
        const std::string& ow = tag(ways[i]->tags, "oneway");
        const bool one = ow == "yes" || ow == "1" || tag(ways[i]->tags, "junction") == "roundabout";
        if (loop) {
            // a roundabout as one closed way: from where the route comes in to where it goes out
            std::size_t in = 0;
            if (!out.empty()) {
                const auto it = std::find(n.begin(), n.end(), out.back());
                if (it != n.end()) in = static_cast<std::size_t>(it - n.begin());
            }
            n.pop_back();
            std::rotate(n.begin(), n.begin() + static_cast<std::ptrdiff_t>(in % n.size()), n.end());
            if (i + 1 < ways.size())
                for (std::size_t k = 1; k < n.size(); ++k)
                    if (ways[i + 1]->nodes.front() == n[k] || ways[i + 1]->nodes.back() == n[k]) {
                        n.resize(k + 1);
                        break;
                    }
        } else if (!out.empty()) {
            if (n.back() == out.back()) std::reverse(n.begin(), n.end());
            else if (n.front() != out.back() && !one && i + 1 < ways.size() && touches(ways[i + 1], n.front()))
                std::reverse(n.begin(), n.end());
            else if (n.front() != out.back()) {
                // it joins in the middle of the way (a roundabout split elsewhere)
                const auto it = std::find(n.begin(), n.end(), out.back());
                if (it != n.end()) n.erase(n.begin(), it);
            }
        } else if (i + 1 < ways.size() && !touches(ways[i + 1], n.back()) && touches(ways[i + 1], n.front())) {
            std::reverse(n.begin(), n.end());
        }
        if (!out.empty() && !n.empty() && n.front() != out.back()) {
            // the last way may have run past the point where this one leaves it
            for (std::size_t k = out.size(); k-- > 1 && out.size() - k < 60;)
                if (out[k] == n.front()) {
                    out.resize(k + 1);
                    break;
                }
        }
        for (const auto id : n)
            if (out.empty() || out.back() != id) out.push_back(id);
    }
    return out;
}

std::vector<std::int64_t> match_shape(const OsmData& d, const Frame& fr, const std::vector<std::pair<double, double>>& shape) {
    std::vector<V2d> sp;
    for (const auto& s : shape) sp.push_back(fr.to_plane(s.first, s.second));
    // the streets' nodes near the shape, and the arcs between them
    std::unordered_map<std::int64_t, V2d> pos;
    std::unordered_map<std::int64_t, std::vector<std::pair<std::int64_t, double>>> adj;
    std::map<std::pair<int, int>, std::vector<std::size_t>> grid;
    auto cell = [](V2d p) { return std::pair<int, int>(static_cast<int>(std::floor(p.x / 60)), static_cast<int>(std::floor(p.y / 60))); };
    for (std::size_t i = 0; i + 1 < sp.size(); ++i) {
        const double l = len(sp[i + 1] - sp[i]);
        for (double s = 0; s <= l; s += 30) {
            const auto c = cell(sp[i] + (sp[i + 1] - sp[i]) * (l > 0 ? s / l : 0));
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b) {
                    auto& g = grid[{c.first + a, c.second + b}];
                    if (g.empty() || g.back() != i) g.push_back(i);
                }
        }
    }
    auto dist = [&](V2d p) {
        const auto it = grid.find(cell(p));
        double best = 1e9;
        if (it != grid.end())
            for (const auto i : it->second) best = (std::min)(best, seg_dist(p, sp[i], sp[i + 1]));
        return best;
    };
    for (const auto& [id, w] : d.ways) {
        if (!drivable(w.tags)) continue;
        const std::string& ow = tag(w.tags, "oneway");
        const bool fwd = ow != "-1", back = !(ow == "yes" || ow == "1" || tag(w.tags, "junction") == "roundabout");
        for (std::size_t i = 0; i + 1 < w.nodes.size(); ++i) {
            const auto a = d.nodes.find(w.nodes[i]), b = d.nodes.find(w.nodes[i + 1]);
            if (a == d.nodes.end() || b == d.nodes.end()) continue;
            const V2d pa = fr.to_plane(a->second.lat, a->second.lon), pb = fr.to_plane(b->second.lat, b->second.lon);
            const double dm = dist((pa + pb) * 0.5);
            if (dm > 60) continue;
            const double c = len(pb - pa) * (1.0 + dm * dm / 60.0);
            pos[w.nodes[i]] = pa;
            pos[w.nodes[i + 1]] = pb;
            if (fwd) adj[w.nodes[i]].push_back({w.nodes[i + 1], c});
            if (back) adj[w.nodes[i + 1]].push_back({w.nodes[i], c});
        }
    }
    if (pos.empty()) return {};
    auto nearest = [&](V2d p) {
        std::int64_t best = 0;
        double bd = 1e18;
        for (const auto& [id, q] : pos)
            if (const double k = len(q - p); k < bd && adj.count(id)) bd = k, best = id;
        return best;
    };
    // legs of ~250 m along the shape, so a route that passes a street twice keeps both passes
    std::vector<V2d> way;
    double acc = 1e9;
    for (std::size_t i = 0; i < sp.size(); ++i) {
        if (i) acc += len(sp[i] - sp[i - 1]);
        if (acc >= 250 || i + 1 == sp.size()) way.push_back(sp[i]), acc = 0;
    }
    std::vector<std::int64_t> out;
    std::int64_t from = nearest(way.front());
    out.push_back(from);
    for (std::size_t k = 1; k < way.size(); ++k) {
        const std::int64_t to = nearest(way[k]);
        if (to == from) continue;
        std::unordered_map<std::int64_t, std::pair<double, std::int64_t>> best;
        using Q = std::pair<double, std::int64_t>;
        std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
        q.push({0, from});
        best[from] = {0, 0};
        bool ok = false;
        while (!q.empty()) {
            const auto [c, n] = q.top();
            q.pop();
            if (n == to) {
                ok = true;
                break;
            }
            if (c > best[n].first || c > 6000) continue;
            for (const auto& [m, w] : adj[n]) {
                const auto it = best.find(m);
                if (it == best.end() || c + w < it->second.first) best[m] = {c + w, n}, q.push({c + w, m});
            }
        }
        if (!ok) continue; // (the next leg tries from the same place)
        std::vector<std::int64_t> leg;
        for (std::int64_t n = to; n != from; n = best[n].second) leg.push_back(n);
        std::reverse(leg.begin(), leg.end());
        // a waypoint a few metres past a turn made it go there and back: undo it
        for (const auto n : leg) {
            if (out.size() >= 2 && out[out.size() - 2] == n) out.pop_back();
            else out.push_back(n);
        }
        from = to;
    }
    return out;
}

Network build_network(const OsmData& d, const Frame& fr, const std::vector<std::vector<std::int64_t>>& routes, double corridor,
                      bool left_hand, const std::function<double(const Edge&)>& measure,
                      const std::set<std::pair<std::int64_t, std::int64_t>>& apart) {
    Network net;
    net.left_hand = left_hand;
    std::set<std::pair<std::int64_t, std::int64_t>> on_route;
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> grid;
    const double cs = (std::max)(60.0, corridor);
    auto cell = [&](V2d p) { return std::pair<int, int>(static_cast<int>(std::floor(p.x / cs)), static_cast<int>(std::floor(p.y / cs))); };
    auto pos = [&](std::int64_t id, V2d& p) {
        const auto it = d.nodes.find(id);
        if (it == d.nodes.end()) return false;
        p = fr.to_plane(it->second.lat, it->second.lon);
        return true;
    };
    for (const auto& r : routes)
        for (std::size_t i = 0; i + 1 < r.size(); ++i) {
            on_route.insert({(std::min)(r[i], r[i + 1]), (std::max)(r[i], r[i + 1])});
            V2d a, b;
            if (!pos(r[i], a) || !pos(r[i + 1], b)) continue;
            const double l = len(b - a);
            std::pair<int, int> last{1 << 30, 0};
            for (double s = 0; s <= l + 1; s += cs * 0.5) {
                const auto c = cell(a + (b - a) * (l > 0 ? (std::min)(1.0, s / l) : 0));
                if (c != last) grid[c].push_back({a, b}), last = c;
            }
        }
    // (an avenue a block wide - 9 de Julio - is several ways side by side: all of it, not the half by the route)
    auto near_route = [&](V2d p, double corridor) {
        const auto c = cell(p);
        const int m = static_cast<int>(std::ceil(corridor / cs));
        for (int a = -m; a <= m; ++a)
            for (int b = -m; b <= m; ++b) {
                const auto it = grid.find({c.first + a, c.second + b});
                if (it == grid.end()) continue;
                for (const auto& s : it->second)
                    if (seg_dist(p, s.first, s.second) <= corridor) return true;
            }
        return false;
    };
    // the segments kept, per way as runs of nodes
    struct Run {
        const OWay* w;
        std::vector<std::int64_t> n;
        std::vector<V2d> p;
        bool route = false;
    };
    std::vector<Run> runs;
    std::unordered_map<std::int64_t, int> uses;
    std::vector<const OWay*> ways;
    for (const auto& [id, w] : d.ways) ways.push_back(&w);
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    for (const OWay* w : ways) {
        if (!drivable(w->tags) || w->nodes.size() < 2) continue;
        const bool minor = kind_of(w->tags) == "service"; // (driveways and car parks only when the bus uses them)
        if (tag(w->tags, "tunnel") == "yes") {
            bool any = false;
            for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i)
                any |= on_route.count({(std::min)(w->nodes[i], w->nodes[i + 1]), (std::max)(w->nodes[i], w->nodes[i + 1])}) > 0;
            if (!any) continue;
        }
        const double reach = rank_of(kind_of(w->tags)) >= 2 || kind_of(w->tags) == "busway" ? (std::max)(corridor * 1.5, corridor + 80.0) : corridor;
        Run cur{w, {}, {}, false};
        auto flush = [&]() {
            if (cur.n.size() >= 2) runs.push_back(cur);
            cur.n.clear();
            cur.p.clear();
            cur.route = false;
        };
        for (std::size_t i = 0; i + 1 < w->nodes.size(); ++i) {
            V2d a, b;
            const bool ok = pos(w->nodes[i], a) && pos(w->nodes[i + 1], b);
            const bool rt = on_route.count({(std::min)(w->nodes[i], w->nodes[i + 1]), (std::max)(w->nodes[i], w->nodes[i + 1])}) > 0;
            const bool keep = ok && (rt || (!minor && near_route((a + b) * 0.5, reach) && (near_route(a, reach) || near_route(b, reach))));
            if (!keep || (!cur.n.empty() && rt != cur.route)) flush();
            if (!keep) continue;
            if (cur.n.empty()) cur.n.push_back(w->nodes[i]), cur.p.push_back(a), cur.route = rt;
            cur.n.push_back(w->nodes[i + 1]);
            cur.p.push_back(b);
        }
        flush();
    }
    // how many pieces of street meet at each node
    for (const auto& r : runs) {
        for (std::size_t i = 0; i < r.n.size(); ++i) uses[r.n[i]] += i == 0 || i + 1 == r.n.size() ? 1 : 2;
    }
    // edges: runs cut at the nodes where streets meet (3 or more ends); ends of 2 runs are joined further down
    std::vector<Edge> raw;
    for (const auto& r : runs) {
        std::size_t s = 0;
        for (std::size_t i = 1; i < r.n.size(); ++i) {
            if (i + 1 < r.n.size() && uses[r.n[i]] <= 2) continue;
            Edge e;
            e.osm.assign(r.n.begin() + static_cast<std::ptrdiff_t>(s), r.n.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            e.pts.assign(r.p.begin() + static_cast<std::ptrdiff_t>(s), r.p.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            e.tags = r.w->tags;
            e.way = e.way_a = e.way_b = r.w->id;
            e.name = tag(e.tags, "name");
            e.highway = kind_of(e.tags);
            e.on_route = r.route;
            e.bridge = !tag(e.tags, "bridge").empty() && tag(e.tags, "bridge") != "no";
            e.tunnel = !tag(e.tags, "tunnel").empty() && tag(e.tags, "tunnel") != "no" && tag(e.tags, "tunnel") != "building_passage";
            e.layer = (std::clamp)(std::atoi(tag(e.tags, "layer").c_str()), -3, 5);
            if (e.bridge && e.layer <= 0) e.layer = 1;
            if (e.tunnel && e.layer >= 0) e.layer = -1;
            const std::string& ow = tag(e.tags, "oneway");
            e.roundabout = tag(e.tags, "junction") == "roundabout" || tag(e.tags, "junction") == "circular";
            e.oneway = ow == "yes" || ow == "1" || ow == "true" || ow == "-1" || e.roundabout ||
                       (e.highway == "motorway" && ow != "no");
            if (ow == "-1") {
                std::reverse(e.osm.begin(), e.osm.end());
                std::reverse(e.pts.begin(), e.pts.end());
            }
            raw.push_back(std::move(e));
            s = i;
        }
    }
    // join two edges that only meet each other and are the same kind of street
    std::unordered_map<std::int64_t, std::vector<int>> at;
    for (int i = 0; i < static_cast<int>(raw.size()); ++i) {
        at[raw[static_cast<std::size_t>(i)].osm.front()].push_back(i);
        at[raw[static_cast<std::size_t>(i)].osm.back()].push_back(i);
    }
    std::vector<bool> dead(raw.size(), false);
    for (auto& [n, v] : at) {
        if (v.size() != 2 || v[0] == v[1]) continue;
        Edge& a = raw[static_cast<std::size_t>(v[0])];
        Edge& b = raw[static_cast<std::size_t>(v[1])];
        if (a.oneway != b.oneway || a.roundabout != b.roundabout || a.on_route != b.on_route || a.highway != b.highway ||
            a.layer != b.layer || a.bridge != b.bridge || a.tunnel != b.tunnel ||
            tag(a.tags, "lanes") != tag(b.tags, "lanes") || tag(a.tags, "turn:lanes") != tag(b.tags, "turn:lanes") ||
            tag(a.tags, "turn:lanes:forward") != tag(b.tags, "turn:lanes:forward") ||
            tag(a.tags, "turn:lanes:backward") != tag(b.tags, "turn:lanes:backward"))
            continue;
        if (len(a.pts.front() - a.pts.back()) < 1e-6 || len(b.pts.front() - b.pts.back()) < 1e-6) continue;
        auto flip = [](Edge& e) {
            std::reverse(e.osm.begin(), e.osm.end());
            std::reverse(e.pts.begin(), e.pts.end());
            std::swap(e.way_a, e.way_b);
            for (auto& [k, v] : e.tags) { // (its lanes were told apart by the direction it was drawn in)
                if (const auto p = k.find(":forward"); p != std::string::npos) k.replace(p, 8, ":backward");
                else if (const auto q = k.find(":backward"); q != std::string::npos) k.replace(q, 9, ":forward");
            }
        };
        Edge ne = a;
        Edge nb = b;
        if (a.oneway) {
            if (a.osm.back() != n && b.osm.back() == n) std::swap(ne, nb);
            if (ne.osm.back() != n || nb.osm.front() != n) continue; // (two one-ways against each other)
        } else {
            if (ne.osm.back() != n) flip(ne);
            if (nb.osm.front() != n) flip(nb);
        }
        if (ne.osm.front() == nb.osm.back()) continue; // (a closed ring stays two halves)
        if (ne.name.empty()) ne.name = nb.name;
        ne.way_b = nb.way_b;
        ne.osm.insert(ne.osm.end(), nb.osm.begin() + 1, nb.osm.end());
        ne.pts.insert(ne.pts.end(), nb.pts.begin() + 1, nb.pts.end());
        const int ia = v[0], ib = v[1];
        for (const auto end : {nb.osm.back(), ne.osm.front()})
            for (int& k : at[end])
                if (k == ib) k = ia;
        raw[static_cast<std::size_t>(ia)] = std::move(ne);
        dead[static_cast<std::size_t>(ib)] = true;
        v.clear();
    }
    for (std::size_t i = 0; i < raw.size(); ++i)
        if (!dead[i] && line_len(raw[i].pts) > 0.5) net.edges.push_back(std::move(raw[i]));
    for (auto& e : net.edges) {
        const std::string& lt = tag(e.tags, "lanes");
        if (lt.empty() && tag(e.tags, "width").empty() && measure) e.measured = measure(e);
        e.cls = classify(e, left_hand);
        e.length = line_len(e.pts);
    }

    // crossings: end nodes, the near ones made one
    std::unordered_map<std::int64_t, int> idx;
    std::vector<std::int64_t> ids;
    std::vector<V2d> np;
    std::vector<int> deg;
    auto node = [&](std::int64_t id, V2d p) {
        const auto [it, fresh] = idx.try_emplace(id, static_cast<int>(ids.size()));
        if (fresh) ids.push_back(id), np.push_back(p), deg.push_back(0);
        ++deg[static_cast<std::size_t>(it->second)];
        return it->second;
    };
    for (auto& e : net.edges) e.a = node(e.osm.front(), e.pts.front()), e.b = node(e.osm.back(), e.pts.back());
    const int N = static_cast<int>(ids.size());
    Uf uf(N);
    std::vector<bool> ring(static_cast<std::size_t>(N), false);
    std::vector<double> ring_r(static_cast<std::size_t>(N), 0.0);
    // small roundabouts: every node of the ring one crossing
    std::map<int, std::vector<const Edge*>> rings; // by a union of touching roundabout edges
    {
        Uf ru(N);
        for (const auto& e : net.edges)
            if (e.roundabout) ru.join(e.a, e.b);
        for (const auto& e : net.edges)
            if (e.roundabout) rings[ru.find(e.a)].push_back(&e);
        for (const auto& [root, es] : rings) {
            V2d c{};
            double w = 0;
            for (const auto* e : es)
                for (const auto& p : e->pts) c = c + p, w += 1;
            c = c * (1.0 / w);
            double r = 0;
            for (const auto* e : es)
                for (const auto& p : e->pts) r = (std::max)(r, len(p - c));
            if (r > 26) continue; // (a large one: its ring is laid as streets)
            for (const auto* e : es) {
                uf.join(e->a, e->b);
                ring[static_cast<std::size_t>(e->a)] = ring[static_cast<std::size_t>(e->b)] = true;
                ring_r[static_cast<std::size_t>(e->a)] = ring_r[static_cast<std::size_t>(e->b)] = r;
            }
        }
    }
    auto trim_at = [&](const std::vector<std::vector<std::pair<int, V2d>>>& arms, int c, const Edge& e, V2d dir) {
        // how far from the middle this street must stop so that its kerbs meet its neighbours' with a round corner
        const double w = e.cls.half();
        double t = 6.0;
        for (const auto& [oi, od] : arms[static_cast<std::size_t>(c)]) {
            const auto& o = net.edges[static_cast<std::size_t>(oi)];
            if (&o == &e && len(od - dir) < 1e-6) continue;
            const double ca = dot(od, dir), sa = std::fabs(cross(od, dir));
            if (ca < -0.94) continue; // (straight on)
            const double k = sa > 0.2 ? (o.cls.half() + w * ca) / sa : 24.0;
            t = (std::max)(t, k + 4.0);
        }
        return (std::min)(t, 30.0);
    };
    std::vector<std::vector<std::pair<int, V2d>>> arms;
    std::vector<V2d> cen(static_cast<std::size_t>(N));
    std::vector<double> crad(static_cast<std::size_t>(N));
    auto refresh = [&]() {
        std::vector<int> cnt(static_cast<std::size_t>(N), 0);
        std::fill(cen.begin(), cen.end(), V2d{});
        std::fill(crad.begin(), crad.end(), 0.0);
        for (int i = 0; i < N; ++i) {
            const auto r = static_cast<std::size_t>(uf.find(i));
            cen[r] = cen[r] + np[static_cast<std::size_t>(i)];
            ++cnt[r];
        }
        for (int i = 0; i < N; ++i)
            if (cnt[static_cast<std::size_t>(i)]) cen[static_cast<std::size_t>(i)] = cen[static_cast<std::size_t>(i)] * (1.0 / cnt[static_cast<std::size_t>(i)]);
        for (int i = 0; i < N; ++i) {
            const auto r = static_cast<std::size_t>(uf.find(i));
            crad[r] = (std::max)(crad[r], len(np[static_cast<std::size_t>(i)] - cen[r]));
        }
        arms.assign(static_cast<std::size_t>(N), {});
        for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
            auto& e = net.edges[static_cast<std::size_t>(i)];
            const int ca = uf.find(e.a), cb = uf.find(e.b);
            e.inner = ca == cb && (e.length < 60 || ring[static_cast<std::size_t>(e.a)]);
            if (e.inner) continue;
            arms[static_cast<std::size_t>(ca)].push_back({i, norm(e.pts[1] - e.pts[0])});
            arms[static_cast<std::size_t>(cb)].push_back({i, norm(e.pts[e.pts.size() - 2] - e.pts.back())});
        }
    };
    for (int it = 0; it < 6; ++it) {
        refresh();
        bool changed = false;
        for (auto& e : net.edges) {
            const int ca = uf.find(e.a), cb = uf.find(e.b);
            if (ca == cb || e.bridge || e.tunnel) continue;
            const bool ja = arms[static_cast<std::size_t>(ca)].size() >= 3, jb = arms[static_cast<std::size_t>(cb)].size() >= 3;
            if (!ja || !jb) continue;
            if (!apart.empty() && apart.count({(std::min)(e.osm.front(), e.osm.back()), (std::max)(e.osm.front(), e.osm.back())})) continue;
            const double ta = trim_at(arms, ca, e, norm(e.pts[1] - e.pts[0])) + crad[static_cast<std::size_t>(ca)] * 0.5;
            const double tb = trim_at(arms, cb, e, norm(e.pts[e.pts.size() - 2] - e.pts.back())) + crad[static_cast<std::size_t>(cb)] * 0.5;
            // too short to be a street between two crossings
            if (e.length > ta + tb + 3.0 || e.length > 45.0) continue;
            if (len(cen[static_cast<std::size_t>(ca)] - cen[static_cast<std::size_t>(cb)]) * 0.5 +
                    (std::max)(crad[static_cast<std::size_t>(ca)], crad[static_cast<std::size_t>(cb)]) > 26.0)
                continue; // (it would swallow a whole block)
            uf.join(ca, cb);
            changed = true;
        }
        if (!changed) break;
    }
    refresh();
    std::map<int, int> cid;
    for (int i = 0; i < N; ++i) {
        const int r = uf.find(i);
        const auto [it, fresh] = cid.try_emplace(r, static_cast<int>(net.clusters.size()));
        if (fresh) {
            net.clusters.emplace_back();
            net.clusters.back().c = cen[static_cast<std::size_t>(r)];
        }
        auto& c = net.clusters[static_cast<std::size_t>(it->second)];
        c.nodes.push_back(ids[static_cast<std::size_t>(i)]);
        if (ring[static_cast<std::size_t>(i)]) c.roundabout = true, c.ring_r = (std::max)(c.ring_r, ring_r[static_cast<std::size_t>(i)]);
        net.node_cluster[ids[static_cast<std::size_t>(i)]] = it->second;
    }
    for (int i = 0; i < static_cast<int>(net.edges.size()); ++i) {
        auto& e = net.edges[static_cast<std::size_t>(i)];
        e.a = cid[uf.find(e.a)];
        e.b = cid[uf.find(e.b)];
        for (std::size_t k = 0; k + 1 < e.osm.size(); ++k) {
            net.seg_edge[{e.osm[k], e.osm[k + 1]}] = i * 2;
            net.seg_edge[{e.osm[k + 1], e.osm[k]}] = i * 2 + 1;
        }
        if (e.inner) continue;
        net.clusters[static_cast<std::size_t>(e.a)].edges.push_back(i);
        net.clusters[static_cast<std::size_t>(e.b)].edges.push_back(i);
    }
    const auto lit = [](const Tags& t) {
        return tag(t, "highway") == "traffic_signals" || tag(t, "crossing") == "traffic_signals" || tag(t, "crossing:signals") == "yes";
    };
    for (auto& c : net.clusters) {
        bool taper = false;
        if (c.edges.size() == 2 && c.nodes.size() == 1 && c.edges[0] != c.edges[1]) {
            // one street that runs on: with other lanes or another width, a short piece takes it from one to the other
            const auto &p = net.edges[static_cast<std::size_t>(c.edges[0])], &q = net.edges[static_cast<std::size_t>(c.edges[1])];
            const int me = static_cast<int>(&c - net.clusters.data());
            const bool flip = (p.b == me) == (q.b == me); // drawn against each other
            const auto& B = q.cls;
            const int f = flip ? B.back : B.fwd, k = flip ? B.fwd : B.back;
            const int pl = flip ? B.park_r_dm : B.park_l_dm;
            const double shift = (p.cls.road_half() - 0.1 * p.cls.park_l_dm) - (B.road_half() - 0.1 * pl); // of its lanes, sideways
            taper = (p.cls.fwd != f || p.cls.back != k || std::fabs(shift) > 0.45 || std::fabs(p.cls.half() - B.half()) > 0.6) && !p.cls.bus_lane && !B.bus_lane;
            c.joint = !taper;
        }
        const auto c_rank = [&](const Cluster& k) {
            int r = 0;
            for (const int x : k.edges) r = (std::max)(r, net.edges[static_cast<std::size_t>(x)].cls.rank);
            return r;
        };
        // the cuts, and the traffic lights (mapped on the crossing's node, or on each way just before it)
        for (const int ei : c.edges) {
            auto& e = net.edges[static_cast<std::size_t>(ei)];
            const int ci = static_cast<int>(&c - net.clusters.data());
            for (int side = 0; side < 2; ++side) {
                if ((side == 0 ? e.a : e.b) != ci) continue;
                std::vector<V2d> p = e.pts;
                if (side) std::reverse(p.begin(), p.end());
                double cut = 0;
                if (c.edges.size() >= 2 && !c.joint) {
                    std::vector<std::vector<std::pair<int, V2d>>> one(1);
                    for (const int oi : c.edges) {
                        const auto& o = net.edges[static_cast<std::size_t>(oi)];
                        if (o.a == ci) one[0].push_back({oi, norm(o.pts[1] - o.pts[0])});
                        if (o.b == ci) one[0].push_back({oi, norm(o.pts[o.pts.size() - 2] - o.pts.back())});
                    }
                    double want = trim_at(one, 0, e, norm(p[1] - p[0]));
                    if (c.roundabout) want = (std::max)(want, c.ring_r + 10.0);
                    if (taper) {
                        const auto &x = net.edges[static_cast<std::size_t>(c.edges[0])].cls, &y = net.edges[static_cast<std::size_t>(c.edges[1])].cls;
                        want = (std::clamp)(4.0 + 3.0 * std::fabs(x.road_half() - y.road_half()), 6.0, 16.0) * (e.cls.rank >= 2 ? 1.5 : 1.0);
                    }
                    // counted from the crossing's middle, along the street
                    double s = 0, l = line_len(p);
                    while (s < l && [&] {
                        double k = s;
                        for (std::size_t i = 1; i < p.size(); ++i) {
                            const double sl = len(p[i] - p[i - 1]);
                            if (k <= sl) return len(p[i - 1] + (p[i] - p[i - 1]) * (sl > 0 ? k / sl : 0) - c.c) < want;
                            k -= sl;
                        }
                        return false;
                    }())
                        s += 0.5;
                    // not cut inside another street's own ground: of an avenue's two halves (and its bus lanes) the far one
                    // is off the crossing's middle, and a side street cut short there pinched the avenue's kerb
                    if (!c.roundabout && !taper && c.nodes.size() > 1) {
                        const double round = c_rank(c) >= 2 ? 6.0 : 4.0;
                        for (const int oi : c.edges) {
                            if (oi == ei) continue;
                            const auto& o = net.edges[static_cast<std::size_t>(oi)];
                            for (int os = 0; os < 2; ++os) {
                                if ((os == 0 ? o.a : o.b) != ci) continue;
                                const V2d o0 = os ? o.pts.back() : o.pts.front(), od = norm((os ? o.pts[o.pts.size() - 2] : o.pts[1]) - o0);
                                const V2d ed = norm(p[1] - p[0]);
                                if (std::fabs(cross(od, ed)) < 0.6) continue;
                                const double need = o.cls.road_half() + e.cls.road_half() * std::fabs(dot(od, ed)) + round, top = (std::min)(45.0, l * 0.42);
                                double at = 0, clear = -1;
                                std::size_t i = 1;
                                for (double k = 0; k < top; k += 1) {
                                    while (i + 1 < p.size() && k - at > len(p[i] - p[i - 1])) at += len(p[i] - p[i - 1]), ++i;
                                    const V2d x = p[i - 1] + norm(p[i] - p[i - 1]) * (k - at);
                                    const double along = dot(x - o0, od), off = std::fabs(cross(od, x - o0));
                                    if (off < need && along > -30 && along < 30) clear = k + 1;
                                }
                                if (clear > s && clear < top) s = clear;
                            }
                        }
                    }
                    // a slip road, a fork: the two go side by side for a long way before each has its own ground
                    if (!c.roundabout && !taper)
                        for (const int oi : c.edges) {
                            if (oi == ei) continue;
                            const auto& o = net.edges[static_cast<std::size_t>(oi)];
                            for (int os = 0; os < 2; ++os) {
                                if ((os == 0 ? o.a : o.b) != ci) continue;
                                std::vector<V2d> op = o.pts;
                                if (os) std::reverse(op.begin(), op.end());
                                if (len(op[0] - p[0]) > 3.0 || dot(norm(op[1] - op[0]), norm(p[1] - p[0])) < 0.75) continue;
                                const double need = o.cls.half() + e.cls.half() + 0.5, top = (std::min)(130.0, l * 0.42);
                                double at = 0, clear = -1;
                                std::size_t i = 1;
                                for (double k = 2; k < top; k += 2) {
                                    while (i + 1 < p.size() && k - at > len(p[i] - p[i - 1])) at += len(p[i] - p[i - 1]), ++i;
                                    const V2d x = p[i - 1] + norm(p[i] - p[i - 1]) * (k - at);
                                    double g = 1e9, run = 0;
                                    for (std::size_t j = 1; j < op.size() && run < 220; ++j) g = (std::min)(g, seg_dist(x, op[j - 1], op[j])), run += len(op[j] - op[j - 1]);
                                    if (g >= need) {
                                        clear = k;
                                        break;
                                    }
                                }
                                if (clear > s) s = clear;
                            }
                        }
                    cut = (std::min)(s, l * 0.42);
                }
                (side ? e.cut_b : e.cut_a) = cut;
                double s = 0;
                const auto& on = e.osm;
                for (std::size_t i = 0; i < on.size() && s < 32; ++i) {
                    const std::size_t k = side ? on.size() - 1 - i : i;
                    if (i) s += len(p[i] - p[i - 1]);
                    const auto it = d.nodes.find(on[k]);
                    if (it != d.nodes.end() && lit(it->second.tags)) c.signals = true;
                }
            }
        }
        for (const auto n : c.nodes) {
            const auto it = d.nodes.find(n);
            if (it != d.nodes.end() && lit(it->second.tags)) c.signals = true;
        }
        // two avenues that meet have lights, also where nobody mapped them
        std::set<std::string> big;
        for (const int ei : c.edges) {
            const auto& e = net.edges[static_cast<std::size_t>(ei)];
            if (e.cls.rank == 2 && !e.name.empty()) big.insert(e.name);
        }
        if (big.size() >= 2) c.signals = true;
        if (c.edges.size() < 3 || c.roundabout) c.signals = false;
    }
    return net;
}

namespace {

std::vector<V2d> cut_line(const std::vector<V2d>& p, double from, double to) {
    std::vector<V2d> o;
    double s = 0;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const double l = len(p[i] - p[i - 1]);
        if (l < 1e-9) continue;
        if (s + l > from && s < to) {
            if (o.empty()) o.push_back(p[i - 1] + (p[i] - p[i - 1]) * ((std::max)(0.0, from - s) / l));
            o.push_back(p[i - 1] + (p[i] - p[i - 1]) * ((std::min)(l, to - s) / l));
        }
        s += l;
    }
    return o;
}

void simplify(const std::vector<V2d>& p, std::size_t a, std::size_t b, double tol, std::vector<V2d>& out) {
    double best = tol;
    std::size_t k = 0;
    for (std::size_t i = a + 1; i < b; ++i)
        if (const double d = seg_dist(p[i], p[a], p[b]); d > best) best = d, k = i;
    if (k) {
        simplify(p, a, k, tol, out);
        simplify(p, k, b, tol, out);
    } else {
        out.push_back(p[b]);
    }
}

} // namespace

void lay_pieces(Network& n, const std::function<double(V2d)>& height) {
    for (auto& c : n.clusters) c.z = height(c.c);
    for (auto& e : n.edges) {
        e.pieces.clear();
        if (e.inner) continue;
        e.line = cut_line(e.pts, e.cut_a, line_len(e.pts) - e.cut_b);
        if (e.line.size() < 2) continue;
        std::vector<V2d> v{e.line.front()};
        simplify(e.line, 0, e.line.size() - 1, 0.35, v);
        // corners become arcs that touch both sides (never further than ~1.2 m from the corner)
        struct Raw {
            V2d p, d;
            double len, r;
        };
        std::vector<Raw> raw;
        V2d at = v.front();
        double used = 0; // of the current side
        for (std::size_t i = 0; i + 1 < v.size(); ++i) {
            const V2d d = norm(v[i + 1] - v[i]);
            const double sl = len(v[i + 1] - v[i]);
            double t = 0, r = 0, phi = 0;
            V2d d2{};
            if (i + 2 < v.size()) {
                d2 = norm(v[i + 2] - v[i + 1]);
                phi = std::atan2(cross(d, d2), dot(d, d2)); // (+ left)
                const double h = std::fabs(phi) * 0.5;
                if (h > 1e-4 && h < 1.45) {
                    const double room = (std::min)(sl, len(v[i + 2] - v[i + 1])) * 0.5;
                    r = (std::min)(room / std::tan(h), 1.2 / (1.0 / std::cos(h) - 1.0));
                    r = (std::min)(r, 4000.0);
                    t = r * std::tan(h);
                }
            }
            const double straight = sl - used - t;
            if (straight > 0.02) raw.push_back({at, d, straight, 0});
            at = at + d * (std::max)(0.0, straight);
            if (r > 0) {
                raw.push_back({at, d, r * std::fabs(phi), phi > 0 ? -r : r});
                at = v[i + 1] + d2 * t;
            }
            used = t;
        }
        double s = 0;
        const bool lifted = e.span || std::any_of(e.lift.begin(), e.lift.end(), [](double z) { return std::fabs(z) > 0.05; });
        const double pmax = lifted || !e.over.empty() ? 20.0 : 60.0;
        for (const auto& q : raw) {
            const int k = (std::max)(1, static_cast<int>(std::ceil(q.len / (std::min)(pmax, q.r != 0 ? 40.0 : 60.0))));
            const double l = q.len / k;
            V2d p = q.p, d = q.d;
            for (int i = 0; i < k; ++i) {
                Piece pc;
                pc.p = p;
                pc.heading = heading_of(d);
                pc.length = l;
                pc.radius = q.r;
                pc.s0 = s;
                e.pieces.push_back(pc);
                s += l;
                if (q.r == 0) p = p + d * l;
                else {
                    const V2d o = p + right_of(d) * q.r;
                    const double a = -l / q.r, ca = std::cos(a), sa = std::sin(a);
                    const V2d u = p - o;
                    p = o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                    d = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
                }
            }
        }
        e.length = s;
        // heights: the smoothed ground at every joint, its slope along the street there
        auto pt = [&](double q) {
            q = (std::clamp)(q, 0.0, s);
            for (const auto& pc : e.pieces)
                if (q <= pc.s0 + pc.length + 1e-6) {
                    const double x = q - pc.s0;
                    const V2d d = dir_of_heading(pc.heading);
                    if (pc.radius == 0) return pc.p + d * x;
                    const V2d o = pc.p + right_of(d) * pc.radius;
                    const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
                    const V2d u = pc.p - o;
                    return o + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                }
            return e.line.back();
        };
        const double full = line_len(e.pts), scale = s > 0 ? (full - e.cut_a - e.cut_b) / s : 1.0;
        auto along = [&](double q) { return e.cut_a + q * scale; }; // place on the laid line -> on the mapped one
        auto z_at = [&](double q) { return (e.span ? e.base_at(along(q), height) : height(pt(q))) + e.lift_at(along(q)); };
        auto slope = [&](double q) {
            const double a = (std::max)(0.0, q - 12), b = (std::min)(s, q + 12);
            return b - a > 1 ? (std::clamp)((z_at(b) - z_at(a)) / (b - a), -0.12, 0.12) : 0.0;
        };
        for (auto& pc : e.pieces) {
            pc.z = z_at(pc.s0);
            pc.z1 = z_at(pc.s0 + pc.length);
            const double mid = along(pc.s0 + pc.length * 0.5);
            pc.lift = e.lift_at(mid);
            pc.kind = e.bridge && pc.lift > -0.5 ? 1 : pc.lift > 0.5 ? 2 : 0;
            if (pc.lift < -0.5) {
                int n = static_cast<int>(std::lround(-pc.lift * 2.0));
                for (const auto& [at, half] : e.under)
                    if (n > 0 && std::fabs(at - mid) < half + pc.length * 0.5) n = -(std::max)(1, n - 3); // (its walls end below the deck)
                pc.kind = n > 0 ? 10 + n : 40 - n;
            }
            for (const auto& [at, half] : e.over)
                if (std::fabs(at - mid) < half + pc.length * 0.5) pc.kind = 1;
            pc.g0 = slope(pc.s0);
            pc.g1 = slope(pc.s0 + pc.length);
        }
    }
}

std::vector<Step> steps_of(const Network& n, const std::vector<std::int64_t>& route) {
    std::vector<Step> out;
    for (std::size_t i = 0; i + 1 < route.size(); ++i) {
        const auto it = n.seg_edge.find({route[i], route[i + 1]});
        if (it == n.seg_edge.end()) {
            if (!out.empty() && out.back().edge >= 0) out.push_back({-1, true}); // a gap
            continue;
        }
        const Step s{it->second / 2, (it->second & 1) == 0};
        if (n.edges[static_cast<std::size_t>(s.edge)].inner) continue;
        if (!out.empty() && out.back().edge == s.edge && out.back().fwd == s.fwd) continue;
        out.push_back(s);
    }
    while (!out.empty() && out.back().edge < 0) out.pop_back();
    return out;
}

} // namespace omsi::routegen
