// How many lanes the pieces of a street have that nobody counted, or that differ from both their neighbours for a few metres:
// as the street has before and after them. A street mapped in ten ways had a narrowing wherever one of them lacks its
// lanes=* (Kelenföld and Újpalota in Budapest): each was given what is usual for its kind, whatever it ran on from.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen {
namespace {

constexpr double kShort = 35; // metres: a stretch no longer than that has no lanes of its own without a reason

struct Way {
    OWay* w = nullptr;
    int lanes = 0; // 0: not counted
    double length = 0;
    bool one = false, against = false, told = false, arrows = false;
};

bool starts(const std::string& k, const char* with) { return k.rfind(with, 0) == 0; }

} // namespace

int even_lanes(OsmData& d) {
    std::vector<Way> v;
    std::unordered_map<std::int64_t, std::vector<int>> at;
    for (auto& [id, w] : d.ways) {
        const std::string& h = tag(w.tags, "highway");
        if (w.nodes.size() < 2 || (h != "trunk" && h != "primary" && h != "secondary" && h != "tertiary" && h != "unclassified" && h != "residential")) continue;
        if (const auto& j = tag(w.tags, "junction"); j == "roundabout" || j == "circular") continue;
        if (!drivable(w.tags) || tag(w.tags, "access") == "no" || tag(w.tags, "motor_vehicle") == "no") continue;
        Way q;
        q.w = &w;
        const auto& ow = tag(w.tags, "oneway");
        q.against = ow == "-1";
        q.one = q.against || ow == "yes" || ow == "1" || ow == "true";
        const int n = std::atoi(tag(w.tags, "lanes").c_str());
        q.lanes = n > 0 && n <= 12 ? n : 0;
        q.told = q.lanes > 0;
        q.arrows = std::any_of(w.tags.begin(), w.tags.end(), [](const auto& t) { return starts(t.first, "turn:lanes"); });
        for (std::size_t i = 1; i < w.nodes.size(); ++i) {
            const auto a = d.nodes.find(w.nodes[i - 1]), b = d.nodes.find(w.nodes[i]);
            if (a == d.nodes.end() || b == d.nodes.end()) continue;
            const double k = std::cos(a->second.lat * 0.017453292519943295);
            q.length += std::hypot((b->second.lon - a->second.lon) * k, b->second.lat - a->second.lat) * 111195.0;
        }
        for (const auto n_ : {w.nodes.front(), w.nodes.back()}) at[n_].push_back(static_cast<int>(v.size()));
        v.push_back(q);
    }
    // the way the same street goes on by past that end: the only one there is
    const auto beyond = [&](int i, bool last) {
        const Way& q = v[static_cast<std::size_t>(i)];
        const auto n = last ? q.w->nodes.back() : q.w->nodes.front();
        int out = -1;
        for (const int j : at[n]) {
            const Way& o = v[static_cast<std::size_t>(j)];
            if (j == i || o.one != q.one || tag(o.w->tags, "highway") != tag(q.w->tags, "highway") || tag(o.w->tags, "name") != tag(q.w->tags, "name")) continue;
            if (q.one && ((o.w->nodes.front() == n) != o.against) != (last != q.against)) continue; // (one drives in where the other leaves)
            if (out >= 0) return -1;
            out = j;
        }
        if (out >= 0 && tag(q.w->tags, "name").empty() && at[n].size() > 2) return -1; // (nothing says it is the same one)
        return out;
    };
    std::vector<std::array<int, 2>> next(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) next[i] = {beyond(static_cast<int>(i), false), beyond(static_cast<int>(i), true)};
    int changed = 0;
    // a few metres with more or fewer than both their neighbours have
    const std::vector<Way> as_told = v;
    for (std::size_t i = 0; i < v.size(); ++i) {
        Way& q = v[i];
        if (!q.told || q.arrows || q.length > kShort || next[i][0] < 0 || next[i][1] < 0 || next[i][0] == next[i][1]) continue;
        const Way &a = as_told[static_cast<std::size_t>(next[i][0])], &b = as_told[static_cast<std::size_t>(next[i][1])];
        if (!a.told || a.lanes != b.lanes || a.lanes == q.lanes || a.arrows || b.arrows || a.length <= q.length || b.length <= q.length) continue;
        // (somebody who wrote down why meant it)
        if (std::any_of(q.w->tags.begin(), q.w->tags.end(), [](const auto& t) {
                return t.first == "traffic_calming" || t.first == "narrow" || t.first == "width" || t.first == "bridge" || t.first == "tunnel" || t.first == "covered" || starts(t.first, "lanes:") ||
                       starts(t.first, "placement") || starts(t.first, "bus:lanes") || starts(t.first, "psv:lanes") || starts(t.first, "busway");
            })) continue;
        q.lanes = a.lanes;
        for (auto& [k, s] : q.w->tags)
            if (k == "lanes") s = std::to_string(a.lanes);
        ++changed;
    }
    // not counted: as what it runs on from and into; where those two differ the fewer, and the change is where one of them begins
    std::vector<char> own(v.size(), 0);
    for (int round = 0; round < 12; ++round) {
        std::vector<std::pair<std::size_t, int>> got;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (v[i].lanes) continue;
            int n = 0;
            for (const int j : next[i])
                if (j >= 0)
                    if (const Way& o = v[static_cast<std::size_t>(j)]; o.lanes && !o.arrows) n = n ? (std::min)(n, o.lanes) : o.lanes; // (wider just before a crossing)
            if (n) got.push_back({i, n});
        }
        if (got.empty()) break;
        for (const auto& [i, n] : got) v[i].lanes = n, own[i] = 1;
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (!own[i]) continue;
        const std::string n = std::to_string(v[i].one ? v[i].lanes : (std::max)(2, v[i].lanes));
        bool had = false;
        for (auto& [k, s] : v[i].w->tags)
            if (k == "feditor:lanes") had = true, changed += s != n, s = n;
        if (!had) v[i].w->tags.emplace_back("feditor:lanes", n), ++changed;
    }
    return changed;
}

// A road between two towns (Hungary's 6 and 56): nobody says that it has no sidewalk, for nobody would think it has.
bool country_road(const Tags& t) {
    const std::string& h = tag(t, "highway");
    if (h != "trunk" && h != "primary" && h != "secondary" && h != "tertiary" && h != "unclassified") return false;
    if (std::any_of(t.begin(), t.end(), [](const auto& q) { return starts(q.first, "sidewalk") || q.first == "footway"; })) return false;
    bool town = false, rural = false;
    for (const char* k : {"source:maxspeed", "maxspeed:type", "zone:maxspeed", "zone:traffic", "traffic:zone", "maxspeed"}) {
        const std::string& v = tag(t, k);
        rural |= v.find("rural") != std::string::npos || v == "nsl_single" || v == "GB:nsl_single" || v == "nsl_dual" || v == "GB:nsl_dual";
        town |= v.find("urban") != std::string::npos || v.find("nsl_restricted") != std::string::npos || v.find(":zone") != std::string::npos;
    }
    if (town) return false;
    if (rural) return true;
    const std::string& m = tag(t, "maxspeed");
    const double limit = std::atof(m.c_str()) * (m.find("mph") != std::string::npos ? 1.609344 : 1.0);
    if (limit >= 79) return true; // (70 and 50 mph's 80: avenues at the edge of a town have the first)
    // no name, only a number, no lamps, and no town's limit
    return limit <= 0 && h != "unclassified" && tag(t, "name").empty() && !tag(t, "ref").empty() && tag(t, "lit") != "yes";
}

int bare_country_roads(OsmData& d) {
    int n = 0;
    for (auto& [id, w] : d.ways)
        if (country_road(w.tags)) w.tags.emplace_back("sidewalk", "no"), ++n;
    return n;
}

// A roundabout's island is drawn in many places (its grass, its garden): the carriageway reaches as far as that, instead of
// the width its lanes usually have.
int ring_widths(OsmData& d, bool left_hand) {
    struct P {
        double x = 0, y = 0;
    };
    const auto at = [&](std::int64_t n, double k, P& p) {
        const auto it = d.nodes.find(n);
        if (it == d.nodes.end()) return false;
        p = {it->second.lon * 111195.0 * k, it->second.lat * 111195.0};
        return true;
    };
    // the ways of each ring
    std::vector<OWay*> ways;
    for (auto& [id, w] : d.ways)
        if (const auto& j = tag(w.tags, "junction"); (j == "roundabout" || j == "circular") && w.nodes.size() > 1 && drivable(w.tags)) ways.push_back(&w);
    if (ways.empty()) return 0;
    std::sort(ways.begin(), ways.end(), [](const OWay* a, const OWay* b) { return a->id < b->id; });
    std::vector<int> of(ways.size(), -1);
    std::unordered_map<std::int64_t, std::vector<std::size_t>> on;
    for (std::size_t i = 0; i < ways.size(); ++i)
        for (const auto n : ways[i]->nodes) on[n].push_back(i);
    std::vector<const OWay*> green;
    for (const auto& [id, w] : d.ways) {
        if (w.nodes.size() < 4 || w.nodes.front() != w.nodes.back()) continue;
        const std::string &l = tag(w.tags, "landuse"), &n = tag(w.tags, "natural"), &e = tag(w.tags, "leisure");
        if (l == "grass" || l == "flowerbed" || l == "village_green" || n == "grassland" || n == "shrubbery" || n == "scrub" || e == "garden" || tag(w.tags, "landcover") == "grass" ||
            tag(w.tags, "area:highway") == "traffic_island" || tag(w.tags, "traffic_calming") == "island")
            green.push_back(&w);
    }
    int changed = 0;
    for (std::size_t i = 0; i < ways.size(); ++i) {
        if (of[i] >= 0) continue;
        std::vector<std::size_t> ring{i};
        of[i] = static_cast<int>(i);
        for (std::size_t q = 0; q < ring.size(); ++q)
            for (const auto n : ways[ring[q]]->nodes)
                for (const auto j : on[n])
                    if (of[j] < 0) of[j] = static_cast<int>(i), ring.push_back(j);
        const auto first = d.nodes.find(ways[i]->nodes.front());
        if (first == d.nodes.end()) continue;
        const double k = std::cos(first->second.lat * 0.017453292519943295);
        std::vector<P> v;
        P m{}, p;
        for (const auto j : ring)
            for (const auto n : ways[j]->nodes)
                if (at(n, k, p)) v.push_back(p), m.x += p.x, m.y += p.y;
        if (v.size() < 5) continue;
        m.x /= static_cast<double>(v.size()), m.y /= static_cast<double>(v.size());
        double far_ = 0;
        for (const P& q : v) far_ = (std::max)(far_, std::hypot(q.x - m.x, q.y - m.y));
        // the island: the largest green shape round its middle that lies all inside
        std::vector<P> isle;
        double most = 0;
        for (const OWay* g : green) {
            std::vector<P> r;
            bool in = true, mid = false;
            for (const auto n : g->nodes) {
                if (!at(n, k, p) || std::hypot(p.x - m.x, p.y - m.y) > far_) { in = false; break; }
                r.push_back(p);
            }
            if (!in) continue;
            double area = 0;
            for (std::size_t a = 0, b = r.size() - 1; a < r.size(); b = a++) {
                area += (r[b].x - m.x) * (r[a].y - m.y) - (r[a].x - m.x) * (r[b].y - m.y);
                if ((r[a].y > m.y) != (r[b].y > m.y) && m.x < (r[b].x - r[a].x) * (m.y - r[a].y) / (r[b].y - r[a].y) + r[a].x) mid = !mid;
            }
            if (mid && std::fabs(area) > most) most = std::fabs(area), isle = std::move(r);
        }
        if (isle.empty()) continue;
        // how far from the line drawn for the carriageway: as far as in the middle of all its places (a corner cut for a path is not it)
        std::vector<double> gap;
        for (const P& q : v) {
            double best = 1e9;
            for (std::size_t a = 1; a < isle.size(); ++a) {
                const double dx = isle[a].x - isle[a - 1].x, dy = isle[a].y - isle[a - 1].y, l2 = dx * dx + dy * dy;
                const double t = l2 > 0 ? (std::clamp)(((q.x - isle[a - 1].x) * dx + (q.y - isle[a - 1].y) * dy) / l2, 0.0, 1.0) : 0.0;
                best = (std::min)(best, std::hypot(q.x - isle[a - 1].x - dx * t, q.y - isle[a - 1].y - dy * t));
            }
            gap.push_back(best);
        }
        std::nth_element(gap.begin(), gap.begin() + static_cast<std::ptrdiff_t>(gap.size() / 2), gap.end());
        const double side = gap[gap.size() / 2] - 0.15; // (its kerb)
        for (const auto j : ring) {
            Tags& t = ways[j]->tags;
            if (std::atof(tag(t, "width").c_str()) > 0) continue;
            const RoadClass c = classify_way(t, left_hand);
            const double wide = 2 * c.road_half(); // (metres, as it would be)
            const double inner = left_hand ? c.fwd - lane_drawn(t, c.fwd) : lane_drawn(t, c.fwd); // lanes between the line and the island
            if (inner < 0.4) continue;
            const double w = side / inner * c.fwd;
            if (w < 0.7 * wide || w > 1.45 * wide || w < 4) continue; // (a hedge in its middle, a verge: not its kerb)
            t.emplace_back("width", std::to_string(w).substr(0, 5));
            ++changed;
        }
    }
    return changed;
}

double lane_drawn(const Tags& t, int lanes) {
    const std::string& v = tag(t, "placement");
    const auto c = v.find(':');
    const int n = c == std::string::npos ? 0 : std::atoi(v.c_str() + c + 1);
    const std::string w = v.substr(0, c);
    const double x = n < 1 ? -1 : w == "left_of" ? n - 1.0 : w == "middle_of" ? n - 0.5 : w == "right_of" ? n : -1.0;
    return x < 0 || x > lanes ? lanes * 0.5 : x;
}

} // namespace omsi::routegen
