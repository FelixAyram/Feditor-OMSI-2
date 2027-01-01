// See route_signs.hpp.
#include "routegen/route_signs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <tuple>

#include "routegen/art.hpp"
#include "routegen/name_plates.hpp"
#include "routegen/signs.hpp"
#include "routegen/street_look.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
constexpr double kPi = 3.14159265358979323846;
bool one_of(const std::string& cc, std::initializer_list<const char*> l) {
    return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; });
}
const Edge& edge(const Network& n, int i) { return n.edges[static_cast<std::size_t>(i)]; }

struct Arm { // a street's end at a crossing
    int e = -1;
    bool b = false;
    V2d m, out;     // the middle of its mouth, the way out
    double z = 0;
    int kind = 0;
    int in = 0, away = 0; // lanes that come, that leave
};
std::vector<Arm> arms_of(const Network& n, int ci) {
    std::vector<Arm> v;
    std::set<int> seen;
    for (const int i : n.clusters[static_cast<std::size_t>(ci)].edges) {
        const Edge& e = edge(n, i);
        if (!seen.insert(i).second || e.inner || e.pieces.empty() || e.cls.bike || e.cls.foot) continue;
        for (const bool b : {false, true}) {
            if ((b ? e.b : e.a) != ci) continue;
            const OnStreet s = on_street(e, b ? e.length : 0.0);
            v.push_back({i, b, s.p, s.d * (b ? -1.0 : 1.0), s.z, s.kind, b ? e.cls.fwd : e.cls.back, b ? e.cls.back : e.cls.fwd});
        }
    }
    std::sort(v.begin(), v.end(), [&](const Arm& x, const Arm& y) { return std::tuple{heading_of(x.out), x.e, x.b} < std::tuple{heading_of(y.out), y.e, y.b}; });
    return v;
}
bool real_crossing(const Cluster& c) { return !c.joint && !c.old && (c.edges.size() >= 3 || (c.round && !c.edges.empty())); }
std::vector<int> in_order(const Network& n) { // the crossings by their nodes: the network may have been built in another order
    std::vector<std::pair<std::int64_t, int>> v;
    for (std::size_t i = 0; i < n.clusters.size(); ++i)
        if (const auto& c = n.clusters[i]; real_crossing(c)) v.push_back({c.nodes.empty() ? static_cast<std::int64_t>(i) : *std::min_element(c.nodes.begin(), c.nodes.end()), static_cast<int>(i)});
    std::sort(v.begin(), v.end());
    std::vector<int> o;
    for (const auto& [id, i] : v) o.push_back(i);
    return o;
}
bool is_link(const Edge& e) { return e.highway.size() > 5 && e.highway.compare(e.highway.size() - 5, 5, "_link") == 0; }
double walk_dm(const Edge& e, int side) { return side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm; }

// The foot of a sign: on the driving side of who reads it, or (a street of one way) on the other one where only that has room.
bool stand(const Network& n, SignAt& s, bool left_hand) {
    const Edge& e = edge(n, s.edge);
    if (e.old || s.s < 0.3 || s.s > e.length - 0.3) return false;
    const OnStreet at = on_street(e, s.s);
    if (at.kind != 0) return false;
    s.side = (left_hand ? -1 : 1) * (s.back ? -1 : 1), s.verge = false;
    if (walk_dm(e, s.side) < 8) {
        if (e.oneway && walk_dm(e, -s.side) >= 8) s.side = -s.side;
        else if (walk_dm(e, s.side) < 1 && walk_dm(e, -s.side) < 1) s.verge = true; // (a road without sidewalks; not a narrow median)
        else return false;
    }
    s.p = at.p + right_of(at.d) * (s.side * (e.cls.road_half() + (s.verge ? kSignVerge : kSignOff)));
    s.heading = heading_of(at.d) + (s.back ? 180 : 0), s.route = e.on_route;
    return true;
}

// The two carriageways of one street, each of one way: is there the other one beside it, driven against it?
struct Twins {
    std::map<std::string, std::vector<int>> by;
    explicit Twins(const Network& n) {
        for (std::size_t i = 0; i < n.edges.size(); ++i)
            if (const auto& e = n.edges[i]; e.oneway && !e.inner && !e.name.empty() && !e.pieces.empty()) by[e.name].push_back(static_cast<int>(i));
    }
    [[nodiscard]] bool has(const Network& n, int ei, V2d p, V2d way) const { // way: as it is driven there
        const auto it = by.find(edge(n, ei).name);
        if (it == by.end()) return false;
        for (const int i : it->second) {
            if (i == ei) continue;
            const Edge& e = edge(n, i);
            if (len(e.pts.front() - p) > e.length + 80) continue;
            for (double q = 0;; q += 8) {
                const OnStreet s = on_street(e, (std::min)(q, e.length));
                const V2d v = s.p - p;
                if (std::fabs(cross(way, v)) < 32 && std::fabs(dot(way, v)) < 22 && dot(s.d, way) < -0.7) return true;
                if (q >= e.length) break;
            }
        }
        return false;
    }
};

struct Grid { // points by 40 m
    std::map<std::pair<int, int>, std::vector<int>> at;
    static std::pair<int, int> cell(V2d p) { return {static_cast<int>(std::floor(p.x / 40)), static_cast<int>(std::floor(p.y / 40))}; }
    void add(V2d p, int i) { at[cell(p)].push_back(i); }
    template <class F> void near_(V2d p, F&& f) const {
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = at.find({c.first + a, c.second + b}); it != at.end())
                    for (const int i : it->second) f(i);
    }
};
} // namespace

OnStreet on_street(const Edge& e, double q) {
    const Piece* pc = &e.pieces.front();
    for (const auto& k : e.pieces)
        if (k.s0 <= q) pc = &k;
    OnStreet o;
    const double x = q - pc->s0, L = pc->length, t = L > 0 ? (std::clamp)(x / L, 0.0, 1.0) : 0.0;
    o.d = dir_of_heading(pc->heading), o.p = pc->p + o.d * x;
    if (pc->radius != 0) {
        const V2d c = pc->p + right_of(o.d) * pc->radius, u = pc->p - c;
        const double a = -x / pc->radius, ca = std::cos(a), sa = std::sin(a);
        o.p = c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
        o.d = {o.d.x * ca - o.d.y * sa, o.d.x * sa + o.d.y * ca};
    }
    const double m0 = pc->g0 * L, m1 = pc->g1 * L, dz = pc->z1 - pc->z;
    o.z = pc->z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
    o.kind = pc->kind;
    return o;
}

std::vector<std::vector<LampSpot>> lamps_by_street(const Network& n, const std::vector<V2d>& lamps) {
    std::vector<std::vector<LampSpot>> out(n.edges.size());
    Grid g;
    for (std::size_t i = 0; i < lamps.size(); ++i) g.add(lamps[i], static_cast<int>(i));
    struct Near {
        int edge;
        double s, gap;
        int side;
    };
    std::vector<std::vector<Near>> of(lamps.size());
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const Edge& e = n.edges[i];
        if (e.inner || e.pieces.empty() || e.cls.side_dm() == 0) continue;
        std::map<int, Near> best;
        for (double s = 0; s <= e.length; s += 2) {
            const OnStreet at = on_street(e, s);
            if (at.kind != 0) continue;
            g.near_(at.p, [&](int l) {
                const V2d v = lamps[static_cast<std::size_t>(l)] - at.p;
                const double on = dot(v, at.d), off = dot(v, right_of(at.d)), gap = std::fabs(off) - e.cls.road_half();
                if (std::fabs(on) > 1.01 || gap < -1.5 || gap > 7) return;
                if (const auto it = best.find(l); it == best.end() || gap < it->second.gap) best[l] = {static_cast<int>(i), (std::clamp)(s + on, 0.5, e.length - 0.5), gap, off < 0 ? -1 : 1};
            });
        }
        for (const auto& [l, q] : best) of[static_cast<std::size_t>(l)].push_back(q);
    }
    for (const auto& v : of) {
        const auto it = std::min_element(v.begin(), v.end(), [](const Near& a, const Near& b) { return a.gap < b.gap; });
        for (const auto& q : v) {
            const Edge& e = edge(n, q.edge);
            const double most = walk_dm(e, q.side) * 0.1 - 0.35; // (on its sidewalk: that is where the street's height is known)
            if (&q == &*it && most < 0.45) continue;
            out[static_cast<std::size_t>(q.edge)].push_back({q.s, q.side, (std::clamp)(q.gap, 0.45, (std::max)(0.45, most)), &q == &*it, false, static_cast<int>(&v - of.data())});
        }
    }
    for (auto& v : out) {
        std::sort(v.begin(), v.end(), [](const LampSpot& a, const LampSpot& b) { return std::pair{a.s, a.side} < std::pair{b.s, b.side}; });
        // (two of one post, a double one mapped twice)
        v.erase(std::unique(v.begin(), v.end(), [](const LampSpot& a, const LampSpot& b) { return a.side == b.side && b.s - a.s < 2.5 && std::fabs(a.out - b.out) < 1.5; }), v.end());
    }
    return out;
}

std::string likely_country(const std::string& cc, double lat, double lon) {
    if (!cc.empty() || lon > -30) return cc;
    return lat > 24.5 ? "US" : lat > 14.5 ? "MX" : "AR";
}

SignForms sign_forms(const std::string& cc) {
    SignForms f;
    f.cc = cc, f.word = stop_word(cc);
    const auto set = [&](Board b, int what) { f.face[static_cast<int>(b)] = what; };
    set(Board::stop, cc == "JP" ? board_stop_point : board_stop);
    set(Board::give_way, one_of(cc, {"PL", "SE", "FI", "IS", "GR", "MK"}) ? board_give_yellow : board_give_way);
    set(Board::ring, board_ring), set(Board::no_entry, board_no_entry), set(Board::way, board_way_up), set(Board::walk, board_walk), set(Board::keep, board_keep_right), set(Board::bend, board_chevrons);
    const bool north = one_of(cc, {"US", "CA", "PR"});
    const bool latin = one_of(cc, {"MX", "GT", "HN", "SV", "NI", "CR", "PA", "CU", "DO", "CO", "VE", "EC", "PE", "BO", "PY", "UY", "AR", "CL", "BR"});
    if (north) set(Board::no_entry, board_no_entry_plate), set(Board::keep, board_keep_plate), f.give_words = cc == "CA" ? "" : "YIELD";
    if (cc == "BR") set(Board::no_entry, board_no_entry_arrow), set(Board::way, board_way_disc);
    if (north || latin || one_of(cc, {"AU", "NZ", "IE", "TH", "MY"})) set(Board::walk, board_walk_diamond);
    if (one_of(cc, {"JP", "KR"})) set(Board::walk, board_walk_house);
    if (one_of(cc, {"ZA", "NA", "BW", "ZW", "ZM", "MZ", "LS", "SZ", "IN", "PK", "BD", "LK", "NP"})) set(Board::walk, board_people);
    if (one_of(cc, {"GB", "IM", "JE", "GG", "AU", "NZ"})) f.give_words = "GIVE/WAY";
    if (cc == "IE") f.give_words = "YIELD";
    if (cc == "MX") f.give_words = "CEDA/EL/PASO";
    // Who comes out of a side street: in the Americas, Japan and the south of Africa he stops; elsewhere he gives way.
    f.stops = north || latin || one_of(cc, {"JP", "ZA", "NA", "BW", "ZW", "PH"});
    // (where few corners have any: only at the main roads)
    if (one_of(cc, {"AR", "UY", "PY", "BO", "PE", "EC", "VE", "CU", "NI", "HN", "SV", "GT", "CN", "MO", "IN", "PK", "BD", "NP", "LK", "ID", "PH", "VN", "KH", "LA", "MM", "EG", "SD", "NG", "GH", "KE", "UG", "TZ", "ET", "SN", "CM", "CI"})) f.top = 2;
    f.across = north || (latin && cc != "BR") || one_of(cc, {"AU", "NZ", "PH"});
    if (one_of(cc, {"US", "PR", "AU", "NZ", "PH"})) f.way_word = "ONE WAY";
    f.way_white = one_of(cc, {"AU", "NZ"});
    f.bend = one_of(cc, {"FR", "BE", "LU", "ES", "PT", "CN"}) ? 'B' : one_of(cc, {"DE", "AT", "CH", "PL", "CZ", "SK", "NL", "DK"}) ? 'R' : 'K';
    f.bollard = one_of(cc, {"GB", "IM", "JE", "GG", "HK"});
    return f;
}

SignAt moved(const Network& n, SignAt s, double by) {
    if (s.edge < 0 || by == 0) return s;
    const Edge& e = edge(n, s.edge);
    s.s += e.b == s.cluster && (e.a != s.cluster || s.s > e.length / 2) ? -by : by;
    if (s.s < 0.3 || s.s > e.length - 0.3) return s.edge = -1, s;
    const OnStreet at = on_street(e, s.s);
    if (at.kind != 0) return s.edge = -1, s;
    s.p = at.p + right_of(at.d) * (s.side * (e.cls.road_half() + (s.verge ? kSignVerge : kSignOff)));
    s.heading = heading_of(at.d) + (s.back ? 180 : 0);
    return s;
}

std::vector<SignAt> plan_signs(const Network& n, const SignForms& f, const std::vector<SignNote>& notes, const std::vector<V2d>& walks, bool left_hand, bool british) {
    std::vector<SignAt> out;
    const Twins twins(n);
    Grid told;
    for (std::size_t i = 0; i < notes.size(); ++i) told.add(notes[i].p, static_cast<int>(i));
    const auto put = [&](Board what, Board under, int ci, int e, double s, bool back) {
        SignAt q;
        q.what = what, q.under = under, q.cluster = ci, q.edge = e, q.s = s, q.back = back;
        if (!stand(n, q, left_hand)) return false;
        out.push_back(q);
        return true;
    };
    for (const int ci : in_order(n)) {
        const Cluster& c = n.clusters[static_cast<std::size_t>(ci)];
        const auto arms = arms_of(n, ci);
        if (arms.empty()) continue;
        int top = 0;
        bool ring = c.round || c.roundabout;
        for (const Arm& a : arms) top = (std::max)(top, edge(n, a.e).cls.rank), ring = ring || edge(n, a.e).roundabout;
        const auto from_end = [&](const Arm& a, double q) { return a.b ? edge(n, a.e).length - q : q; };
        // ---- who has to wait ----
        int all = -1; // what is mapped on the crossing itself
        bool everybody = false;
        told.near_(c.c, [&](int i) {
            const auto& q = notes[static_cast<std::size_t>(i)];
            const bool on = len(q.p - c.c) < 4 || std::any_of(arms.begin(), arms.end(), [&](const Arm& a) { return len(q.p - a.m) < 1.5 && len(a.m - c.c) < 6; });
            if (on && (all < 0 || q.what < all)) all = q.what, everybody = q.all;
        });
        int waits = 0;
        for (const Arm& a : arms) {
            const Edge& e = edge(n, a.e);
            if (c.signals || waits >= 4) break;
            if (!a.in || a.kind != 0 || e.length < 12 || e.cls.bus_lane || e.cls.rank >= 3 || e.roundabout) continue;
            int says = -1;
            const double far_ = (std::min)(30.0, e.length * 0.5);
            told.near_(a.m, [&](int i) {
                const auto& q = notes[static_cast<std::size_t>(i)];
                for (double s = 0; s <= far_ && says != 0; s += 1.5)
                    if (len(on_street(e, from_end(a, s)).p - q.p) < 3.0 + (std::min)(e.cls.road_half(), 5.0) * 0.5 && len(q.p - c.c) >= 4) says = says < 0 ? q.what : (std::min)(says, q.what);
            });
            const bool has = british && e.cls.rank < top && top >= 1 && e.cls.side_dm() >= 14; // (Britain's: the give way there is)
            if (ring) {
                if ((c.round || !has) && put(Board::give_way, Board::ring, ci, a.e, from_end(a, 1.6), !a.b)) ++waits;
                continue;
            }
            const bool lesser = e.cls.rank < top;
            if (says < 0 && all >= 0 && (everybody || lesser || top == 0)) says = all;
            if (says < 0 && lesser && top >= f.top && e.highway != "service" && e.cls.surf != 3) says = f.stops ? 0 : 1;
            if (says < 0 || has) continue;
            if (put(says == 0 ? Board::stop : Board::give_way, Board::count, ci, a.e, from_end(a, 2.0), !a.b)) ++waits;
        }
        if (ring && c.round && !c.mini && c.ring_r - c.ring_w / 2 > 4.0) { // round its island, before each street that comes
            const double r = c.ring_r - c.ring_w / 2 - 1.5;
            int bends = 0;
            for (const Arm& a : arms) {
                if (!a.in || a.kind != 0 || len(a.m - c.c) < r || bends >= 5) continue;
                SignAt q;
                q.what = Board::bend, q.cluster = ci, q.p = c.c + norm(a.m - c.c) * r, q.heading = heading_of(norm(c.c - a.m)), q.route = edge(n, a.e).on_route;
                out.push_back(q), ++bends;
            }
        }
        if (ring) continue;
        // ---- the streets of one way: not into the one that comes, and where one begins ----
        int shut = 0, open = 0;
        for (const Arm& a : arms) {
            const Edge& e = edge(n, a.e);
            if (a.kind != 0 || (a.in && a.away) || (!a.in && !a.away) || is_link(e) || e.highway == "service" || e.cls.rank >= 3 || e.cls.bus_lane || e.length < 25 || e.cls.surf == 3) continue;
            const V2d way = a.in ? a.out * -1.0 : a.out;
            // (the two halves of an avenue: nobody is told there)
            if (twins.has(n, a.e, a.m, way) || std::any_of(arms.begin(), arms.end(), [&](const Arm& o) { return &o != &a && dot(o.out, a.out) > 0.8 && (a.in ? o.away > 0 : o.in > 0); })) continue;
            if (a.in) {
                // somebody may drive into it: out of a street of both ways
                const bool may = std::any_of(arms.begin(), arms.end(), [&](const Arm& o) { return &o != &a && o.in && o.away && edge(n, o.e).highway != "service" && !edge(n, o.e).cls.bus_lane; });
                if (may && shut < 2 && put(Board::no_entry, Board::count, ci, a.e, from_end(a, 1.6), a.b)) ++shut;
            } else if (!f.across && open < 2) {
                const bool may = std::any_of(arms.begin(), arms.end(), [&](const Arm& o) { return &o != &a && o.in && !(!o.away && dot(o.out, a.out) < -0.8); });
                if (may && put(Board::way, Board::count, ci, a.e, from_end(a, 1.6), a.b)) ++open;
            }
        }
    }
    // ---- where people cross in the middle of a block ----
    if (!walks.empty() && !british) {
        struct At {
            int e;
            double s;
            V2d p;
        };
        std::vector<At> v;
        Grid g;
        for (std::size_t i = 0; i < n.edges.size(); ++i) {
            const Edge& e = n.edges[i];
            if (e.old || e.inner || e.pieces.empty() || e.cls.bike || e.cls.bus_lane || e.cls.rank < 1 || e.cls.rank >= 3 || e.cls.surf == 3 || e.roundabout || e.length < 14) continue;
            for (double s = 3; s < e.length - 3; s += 1) v.push_back({static_cast<int>(i), s, on_street(e, s).p}), g.add(v.back().p, static_cast<int>(v.size()) - 1);
        }
        std::map<int, std::vector<double>> had;
        for (const V2d w : walks) {
            const At* best = nullptr;
            double d = 3.0;
            g.near_(w, [&](int i) {
                if (const auto& q = v[static_cast<std::size_t>(i)]; len(q.p - w) < d) d = len(q.p - w), best = &q;
            });
            if (!best) continue;
            const Edge& e = edge(n, best->e);
            const auto at_crossing = [&](int ci, double from) { // (that one has painted it at its mouth, or its own signs are there)
                if (ci < 0) return false;
                const Cluster& c = n.clusters[static_cast<std::size_t>(ci)];
                return !c.joint && c.edges.size() >= 2 && from < 18.5;
            };
            if (at_crossing(e.a, best->s) || at_crossing(e.b, e.length - best->s)) continue;
            auto& near_ = had[best->e];
            if (std::any_of(near_.begin(), near_.end(), [&](double s) { return std::fabs(s - best->s) < 40; })) continue;
            near_.push_back(best->s);
            if (e.cls.fwd && best->s > 4) put(Board::walk, Board::count, -1, best->e, best->s - 3, false);
            if (e.cls.back && best->s < e.length - 4) put(Board::walk, Board::count, -1, best->e, best->s + 3, true);
        }
    }
    return out;
}

std::vector<SignAt> island_signs(const Network& n, int ci, const std::vector<std::vector<V2d>>& raised, bool left_hand) {
    std::vector<SignAt> out;
    if (raised.empty() || !real_crossing(n.clusters[static_cast<std::size_t>(ci)])) return out;
    const auto within = [](const std::vector<V2d>& r, V2d p) { // how far inside its rim (< 0: outside)
        bool in = false;
        double d = 1e9;
        for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
            if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x) in = !in;
            d = (std::min)(d, seg_dist(p, r[j], r[i]));
        }
        return in ? d : -d;
    };
    for (const Arm& a : arms_of(n, ci)) {
        const Edge& e = edge(n, a.e);
        if (!a.in || !a.away || a.kind != 0 || e.cls.bus_lane || e.old || out.size() >= 4) continue;
        // where its two ways part, from its middle to the right of the edge
        const double part = -e.cls.road_half() + 0.1 * (e.cls.cyc_l_dm + e.cls.park_l_dm + (left_hand ? e.cls.fwd : e.cls.back) * e.cls.lane_dm);
        const V2d in = a.out * -1.0, axis = right_of(on_street(e, a.b ? e.length : 0.0).d);
        SignAt best;
        double least = 1e9;
        for (const auto& r : raised)
            for (const double o : {0.0, -0.4, 0.4, -0.8, 0.8}) {
                double t = -1; // the first place on it with room all round (who comes from across sees its other end)
                while (t < 16 && within(r, a.m + axis * (part + o) + in * t) < 0.42) t += 0.2;
                if (t >= 16 || t + std::fabs(o) >= least) continue;
                least = t + std::fabs(o), best.p = a.m + axis * (part + o) + in * t;
            }
        if (least > 1e8) continue;
        best.what = Board::keep, best.cluster = ci, best.heading = heading_of(in), best.route = e.on_route;
        if (std::none_of(out.begin(), out.end(), [&](const SignAt& q) { return len(q.p - best.p) < 1.5; })) out.push_back(best);
    }
    return out;
}

std::vector<SignAt> at_most(std::vector<SignAt> v, std::size_t most) {
    if (v.size() <= most) return v;
    static constexpr int kWorth[] = {0, 1, 1, 2, 5, 4, 3, 2}; // (as Board)
    std::vector<std::size_t> by(v.size());
    for (std::size_t i = 0; i < by.size(); ++i) by[i] = i;
    std::stable_sort(by.begin(), by.end(), [&](std::size_t a, std::size_t b) { return std::pair{!v[a].route, kWorth[static_cast<int>(v[a].what)]} < std::pair{!v[b].route, kWorth[static_cast<int>(v[b].what)]}; });
    by.resize(most);
    std::sort(by.begin(), by.end());
    std::vector<SignAt> o;
    for (const std::size_t i : by) o.push_back(v[i]);
    return o;
}

// ---- the corners ----

std::vector<NameCorner> plan_corners(const Network& n) {
    std::vector<NameCorner> out;
    std::map<std::pair<int, int>, std::vector<std::size_t>> near_; // (an avenue's two halves have the same corners twice)
    const auto cell = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 30)), static_cast<int>(std::floor(p.y / 30))}; };
    const auto name = [&](const CornerSide& s) { return s.named ? edge(n, s.edge).name : std::string(); };
    for (const int ci : in_order(n)) {
        const Cluster& c = n.clusters[static_cast<std::size_t>(ci)];
        const auto arms = arms_of(n, ci);
        if (arms.size() < 2) continue;
        std::vector<NameCorner> v;
        std::set<std::string> names;
        for (std::size_t i = 0; i < arms.size(); ++i) { // each one and the next to its right
            const Arm &x = arms[i], &y = arms[(i + 1) % arms.size()];
            if (x.e == y.e && x.b == y.b) continue;
            double gap = heading_of(y.out) - heading_of(x.out);
            if (gap <= 0) gap += 360;
            if (gap < 28 || gap > 168) continue;
            const auto side = [&](const Arm& a, bool right) {
                const Edge& e = edge(n, a.e);
                CornerSide s;
                s.edge = a.e, s.b = a.b, s.m = a.m, s.out = a.out, s.z = a.z, s.side = right == a.b ? -1 : 1, s.in = right_of(a.out) * (right ? 1.0 : -1.0);
                s.flow = a.in && a.away ? 0 : a.away ? 1 : -1;
                s.named = !e.name.empty() && a.kind == 0 && !e.cls.bus_lane && !e.tunnel && !e.roundabout && !is_link(e) && e.cls.rank < 3 && e.length > 5;
                return s;
            };
            NameCorner q;
            q.cluster = ci, q.a = side(x, true), q.b = side(y, false);
            if (!q.a.named && !q.b.named) continue;
            if (name(q.a) == name(q.b)) continue; // (the street goes on round the corner)
            if ((edge(n, q.a.edge).old && edge(n, q.b.edge).old) || (walk_dm(edge(n, q.a.edge), q.a.side) < 12 && walk_dm(edge(n, q.b.edge), q.b.side) < 12)) continue;
            for (const auto* s : {&q.a, &q.b})
                if (s->named) names.insert(edge(n, s->edge).name);
            v.push_back(q);
        }
        // one at a crossing of three streets, two at a larger one, a third where there are more names
        const std::size_t most = arms.size() < 4 ? 1 : names.size() > 3 ? 3 : 2;
        std::set<std::string> told;
        std::vector<V2d> here;
        for (std::size_t k = 0; k < most && !v.empty(); ++k) {
            double best = -1e9;
            std::size_t at = 0;
            for (std::size_t i = 0; i < v.size(); ++i) {
                const V2d p = (v[i].a.m + v[i].b.m) * 0.5;
                double w = 0;
                for (const auto* s : {&v[i].a, &v[i].b}) w += s->named && !told.count(edge(n, s->edge).name) ? 100 : 0;
                w -= (len(v[i].a.m - c.c) + len(v[i].b.m - c.c)) * 0.3; // (close to where they meet)
                w += (std::min)(20.0, 0.1 * (walk_dm(edge(n, v[i].a.edge), v[i].a.side) + walk_dm(edge(n, v[i].b.edge), v[i].b.side)));
                double away = 40;
                for (const V2d q : here) away = (std::min)(away, len(q - p));
                w += away * 1.5;
                if (w > best) best = w, at = i;
            }
            const NameCorner q = v[at];
            v.erase(v.begin() + static_cast<std::ptrdiff_t>(at));
            const V2d p = (q.a.m + q.b.m) * 0.5;
            const bool news = (q.a.named && !told.count(name(q.a))) || (q.b.named && !told.count(name(q.b)));
            if (k == 2 && !news) break;
            bool twice = false;
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                    if (const auto it = near_.find({cell(p).first + a, cell(p).second + b}); it != near_.end())
                        for (const std::size_t i : it->second) {
                            const auto& o = out[i];
                            if (len((o.a.m + o.b.m) * 0.5 - p) > (o.cluster == ci ? 7 : 24)) continue;
                            std::set<std::string> have{name(o.a), name(o.b)};
                            twice = twice || (have.count(name(q.a)) && have.count(name(q.b))) || o.cluster == ci;
                        }
            told.insert(name(q.a)), told.insert(name(q.b));
            if (twice) continue;
            here.push_back(p);
            near_[cell(p)].push_back(out.size());
            out.push_back(q);
        }
    }
    return out;
}

std::vector<Foot> corner_feet(const Network& n, const NameCorner& c, double off) {
    std::vector<std::pair<double, Foot>> v;
    const V2d mid = n.clusters[static_cast<std::size_t>(c.cluster)].c;
    for (const CornerSide* s : {&c.a, &c.b}) {
        const Edge& e = edge(n, s->edge);
        if (walk_dm(e, s->side) < 12 || e.old) continue;
        for (const double q : {0.8, 1.8, 3.0, 4.4}) {
            if (q > e.length - 0.5) break;
            const OnStreet at = on_street(e, s->b ? e.length - q : q);
            if (at.kind != 0) break;
            const V2d p = at.p + right_of(at.d) * (s->side * (e.cls.road_half() + (std::min)(off, 0.1 * walk_dm(e, s->side) - 0.4)));
            v.push_back({len(p - mid) + q, {p, at.z + 0.25}}); // (the nearer to the corner the better)
        }
    }
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Foot> o;
    for (const auto& [w, f] : v) o.push_back(f);
    return o;
}

WallSpot wall_spot(const Network& n, const CornerSide& c, const std::vector<FrontWall>& walls, double wide) {
    WallSpot best;
    if (c.edge < 0) return best;
    const Edge& e = edge(n, c.edge);
    const double lo = e.cls.road_half() + 0.5, hi = e.cls.half_at(c.side) + 1.6;
    double least = 1e9;
    for (const auto& w : walls) {
        const double l = len(w.to - w.from);
        if (l < wide + 0.5 || w.high < 3.0) continue;
        const V2d d = (w.to - w.from) * (1 / l), out = right_of(d); // (it looks that way)
        if (dot(out, c.in) > -0.95) continue;
        // its end by the corner, and the plate a little on from there
        const bool first = dot(w.from - c.m, c.out) < dot(w.to - c.m, c.out);
        const V2d end = first ? w.from : w.to, on = first ? d : d * -1.0;
        const double t = dot(end - c.m, c.out), x = dot(end - c.m, c.in);
        if (t < -14 || t > 9 || x < lo || x > hi) continue;
        const V2d p = end + on * ((std::min)(0.45, (l - wide) * 0.5) + wide * 0.5);
        if (dot(p - c.m, c.out) < -8) continue; // (in the middle of the crossing)
        if (const double g = std::fabs(t) + (x - lo) * 2; g < least) least = g, best = {p + out * 0.035, d, w.foot + (std::min)(2.75, w.high - 0.4), true};
    }
    // (who stands before the wall reads along `from` to `to`: the outline goes round against the clock)
    return best;
}

std::vector<PlateAt> corner_plates(const Network& n, const NameCorner& c, PlateSheet& sheet, const SignForms& f, const PlateGround& g) {
    std::vector<PlateAt> v;
    const PlateLook& look = sheet.look();
    struct Named {
        const CornerSide* s;
        std::vector<std::string> lines;
        int front = -1, behind = -1;
    };
    std::vector<Named> names;
    for (const CornerSide* s : {&c.a, &c.b})
        if (s->named)
            if (auto l = plate_lines(edge(n, s->edge).tags, edge(n, s->edge).name, look); !l.empty()) names.push_back({s, std::move(l)});
    if (names.empty()) return v;
    const auto cells = [&](Named& q) {
        const int w = !look.flow ? 0 : q.s->flow ? q.s->flow : 2;
        q.front = sheet.add(q.lines, w), q.behind = w == 1 || w == -1 ? sheet.add(q.lines, -w) : q.front;
        return q.front >= 0;
    };
    if (look.how == PlateLook::low) { // each beside its own street, at the back of the sidewalk, facing it
        for (auto& q : names) {
            const Edge& e = edge(n, q.s->edge);
            const double side = walk_dm(e, q.s->side) * 0.1, wide = (std::clamp)(text_wide(q.lines[0], look.cap, look.face) + look.cap * 1.5, static_cast<double>(look.least), static_cast<double>(look.most));
            for (const double from : {0.8, 2.0, 3.4}) {
                const double at = from + wide / 2;
                if (side < 1.4 || at + wide / 2 > e.length - 1) break;
                const OnStreet s = on_street(e, q.s->b ? e.length - at : at);
                if (s.kind != 0) break;
                const V2d in = right_of(s.d) * static_cast<double>(q.s->side), p = s.p + in * (e.cls.road_half() + side - 0.22);
                if (!g.mine(p) || !g.room(p, 1.0)) continue;
                if (!cells(q)) break;
                const V2d d = dot(right_of(s.d), in) < 0 ? s.d : s.d * -1.0; // (its front to the street)
                const double w = sheet.wide(q.front), z = s.z + 0.25;
                v.push_back({p, d, z + 0.72, q.front, -1, p, {p - d * (w * 0.36) - right_of(d) * 0.04, p + d * (w * 0.36) - right_of(d) * 0.04}, z, z + 0.72 + sheet.tall(q.front) / 2});
                break;
            }
        }
        return v;
    }
    const auto feet = corner_feet(n, c, 0.6);
    if (!g.mine(feet.empty() ? (c.a.m + c.b.m) * 0.5 : feet.front().p)) return v;
    if (look.how == PlateLook::wall && g.walls) {
        const auto walls = g.walls((c.a.m + c.b.m) * 0.5);
        for (auto& q : names) {
            const int i = walls.empty() ? -1 : sheet.add(q.lines, 0);
            if (i < 0) continue;
            if (const WallSpot s = wall_spot(n, *q.s, walls, sheet.wide(i)); s.ok) v.push_back({s.p, s.d, s.z, i, -1, s.p, {}, 0, 0});
        }
        if (!v.empty()) return v;
    }
    const auto at = std::find_if(feet.begin(), feet.end(), [&](const Foot& q) { return g.mine(q.p) && g.room(q.p, 1.0); });
    if (at == feet.end()) return v;
    std::erase_if(names, [&](Named& q) { return !cells(q); });
    if (names.empty()) return v;
    const bool alike = names.size() > 1 && std::fabs(cross(names[0].s->out, names[1].s->out)) < 0.6; // (nearly the same way: one under the other)
    double z = at->z + look.top, low = z;
    for (std::size_t q = 0; q < names.size(); ++q) {
        const V2d d = names[q].s->out;
        const double w = sheet.wide(names[q].front), h = sheet.tall(names[q].front);
        PlateAt p{at->p, d, z + h / 2, names[q].front, names[q].behind, at->p, {}, at->z, 0};
        if (look.across) { // one over the other on its top
            z += h + 0.02;
        } else {
            p.c = at->p + d * (0.036 + w / 2), p.z = (q && alike ? low - 0.03 : z - 0.03) - h / 2;
            low = (std::min)(low, p.z - h / 2);
        }
        if (!q) p.legs = {at->p}, p.top = at->z + look.top;
        v.push_back(std::move(p));
    }
    if (!f.across || look.flow) return v;
    // where the streets are of one way, their arrows under it
    double under = low - 0.04 - 0.15;
    for (const auto& q : names) {
        const Edge& e = edge(n, q.s->edge);
        if (!q.s->flow || !e.oneway || e.cls.rank >= 3 || under < at->z + 1.95) continue;
        const int r = sheet.add_way(false, f.way_word, f.way_white), l = sheet.add_way(true, f.way_word, f.way_white);
        for (const double way : {1.0, -1.0}) // (one on either side of the post: it would stand before the letters)
            v.push_back({at->p + right_of(q.s->out) * (way * 0.043), q.s->out * way, under, (q.s->flow > 0) == (way > 0) ? r : l, -1, at->p, {}, at->z, 0});
        under -= 0.32;
    }
    return v;
}

o3d::WritableMesh plates_mesh(const PlateSheet& sheet, const std::vector<const PlateAt*>& v, V2d o, double z0, double k) {
    PlateMesh m;
    m.sheet = &sheet;
    for (const PlateAt* q : v) {
        m.plate((q->c - o) * k, q->z - z0, q->d, q->front, q->behind);
        for (const V2d l : q->legs) m.post((l - o) * k, q->z0 - z0 - 0.5, q->top - z0, sheet.look().how == PlateLook::low ? 0.026 : 0.032);
    }
    return std::move(m.m);
}

// ---- the models ----

namespace {
struct Cut { // a board: its shape's corners as seen from the front, against the clock, metres from its middle; what fills the picture round it
    std::vector<V2d> p;
    double wide = 0.6, tall = 0.6;
    Rgb rim{232, 232, 226};
};
Cut cut_of(int what) {
    Cut c;
    const Rgb red{192, 24, 32}, white{232, 232, 226}, yellow{246, 196, 28}, black{22, 22, 24};
    const auto box = [&](double w, double t, Rgb rim) { c.wide = w, c.tall = t, c.rim = rim, c.p = {{-w / 2, -t / 2}, {w / 2, -t / 2}, {w / 2, t / 2}, {-w / 2, t / 2}}; };
    const auto round = [&](double w, int k, double turn, Rgb rim) {
        c.wide = c.tall = w, c.rim = rim;
        const double r = k == 8 ? w / 2 / std::cos(kPi / 8) : w / 2;
        for (int i = 0; i < k; ++i) c.p.push_back({r * std::cos((i + turn) * 2 * kPi / k), r * std::sin((i + turn) * 2 * kPi / k)});
    };
    switch (what) {
    case board_stop: round(0.75, 8, 0.5, white); break;
    case board_stop_point: c.wide = 0.85, c.tall = 0.75, c.rim = red, c.p = {{0, -0.375}, {0.425, 0.375}, {-0.425, 0.375}}; break;
    case board_give_way:
    case board_give_yellow: c.wide = 0.88, c.tall = 0.77, c.rim = red, c.p = {{0, -0.385}, {0.44, 0.385}, {-0.44, 0.385}}; break;
    case board_people: c.wide = 0.88, c.tall = 0.77, c.rim = red, c.p = {{-0.44, -0.385}, {0.44, -0.385}, {0, 0.385}}; break;
    case board_no_entry_plate: box(0.75, 0.75, white); break;
    case board_keep_plate: box(0.6, 0.75, black); break;
    case board_walk_diamond: c.wide = c.tall = 0.98, c.rim = yellow, c.p = {{0, -0.49}, {0.49, 0}, {0, 0.49}, {-0.49, 0}}; break;
    case board_walk_house: c.wide = 0.7, c.tall = 0.66, c.p = {{-0.35, -0.33}, {0.35, -0.33}, {0.35, 0.033}, {0, 0.33}, {-0.35, 0.033}}; break;
    case board_walk:
    case board_way_up: box(0.62, 0.62, white); break;
    case board_chevrons: box(1.2, 0.42, white); break;
    case board_no_entry:
    case board_no_entry_arrow:
    case board_way_disc: round(0.62, 24, 0.5, red); break;
    default: round(0.62, 24, 0.5, white); break;
    }
    return c;
}
constexpr const char* kSigns = "f4_senales.dds";
constexpr int kCell = 256, kPad = 4; // (eight of them: 1024 x 512)
double px_of(const Cut& c) { return (kCell - 2 * kPad) / (std::max)(c.wide, c.tall); }

bool write_sheet(const fs::path& dir, const SignForms& f, bool left_hand) {
    std::error_code ec;
    if (fs::exists(dir / "texture" / kSigns, ec)) return true;
    fs::create_directories(dir / "texture", ec);
    Image im;
    im.w = kCell * 4, im.h = kCell * 2, im.bgr.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 3, 0);
    const auto rect = [&](int x0, int y0, int x1, int y1, Rgb c) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
                p[0] = static_cast<std::uint8_t>(c.b), p[1] = static_cast<std::uint8_t>(c.g), p[2] = static_cast<std::uint8_t>(c.r);
            }
    };
    const Rgb white{236, 236, 230}, black{22, 22, 24}, red{192, 24, 32};
    for (int i = 0; i < static_cast<int>(Board::count); ++i) {
        const auto b = static_cast<Board>(i);
        int what = f.face[i];
        const Cut c = cut_of(what);
        if (what == board_keep_right && left_hand) what = board_keep_left;
        const int x = i % 4 * kCell, y = i / 4 * kCell, w = static_cast<int>(std::lround(c.wide * px_of(c))), h = static_cast<int>(std::lround(c.tall * px_of(c))), px = x + (kCell - w) / 2, py = y + (kCell - h) / 2;
        rect(x, y, x + kCell, y + kCell, c.rim);
        std::string text = b == Board::bend ? std::string(1, f.bend) : b == Board::stop || what == board_no_entry_plate || what == board_keep_plate ? " " : std::string();
        if (!paint_board(im, px, py, w, h, what, text, c.wide, c.tall, (b == Board::ring || b == Board::bend) && left_hand)) return false;
        const auto line = [&](const std::string& t, double u0, double u1, double mid, double tall, Rgb ink) { // of the picture, from the left and the top
            return fit_text(im, px + static_cast<int>(w * u0), py + static_cast<int>(h * (mid - tall / 2)), static_cast<int>(w * (u1 - u0)), static_cast<int>(h * tall), t, ink, Letters::bold, 0, f.cc);
        };
        if (what == board_stop && !line(f.word, 0.12, 0.88, 0.5, 0.3, white)) line("STOP", 0.12, 0.88, 0.5, 0.3, white);
        if (what == board_stop_point && !line(f.word, 0.26, 0.74, 0.25, 0.16, white)) line("STOP", 0.26, 0.74, 0.25, 0.16, white);
        if (what == board_no_entry_plate) line("DO NOT", 0.2, 0.8, 0.3, 0.13, white), line("ENTER", 0.2, 0.8, 0.7, 0.13, white);
        if (what == board_keep_plate) line("KEEP", 0.14, 0.86, 0.17, 0.13, black), line("RIGHT", 0.14, 0.86, 0.36, 0.13, black);
        if (b == Board::give_way && !f.give_words.empty()) {
            std::vector<std::string> v{""};
            for (const char q : f.give_words) {
                if (q == '/') v.emplace_back();
                else v.back() += q;
            }
            const double tall = v.size() > 1 ? 0.085 : 0.12;
            for (std::size_t k = 0; k < v.size(); ++k) {
                const double mid = (v.size() > 2 ? 0.215 : 0.27) + 0.135 * static_cast<double>(k), half = (0.80 - mid) * 0.40;
                line(v[k], 0.5 - half, 0.5 + half, mid, tall, v[0] == "YIELD" ? red : black);
            }
        }
    }
    // under the chevrons' picture: the steel, a board's back, white, a bollard's foot
    const int x = 3 * kCell, y = 2 * kCell - 24;
    rect(x, y - 6, x + 64, y + 24, {146, 150, 153}), rect(x + 64, y - 6, x + 128, y + 24, {122, 126, 130}), rect(x + 128, y - 6, x + 192, y + 24, {226, 226, 220}), rect(x + 192, y - 6, x + 256, y + 24, {40, 41, 44});
    const fs::path to = dir / "texture" / kSigns;
    fs::path part = to;
    part += ".part";
    if (save_dds(part, im)) fs::rename(part, to, ec);
    else ec = std::make_error_code(std::errc::io_error);
    if (!ec) return true;
    std::error_code e;
    fs::remove(part, e); // (half a picture would be taken for a whole one)
    return false;
}
V2d plain_uv(int k) { return {(3 * kCell + 32 + 64 * k) / (4.0 * kCell), (2 * kCell - 9) / (2.0 * kCell)}; }

void tri_fan(o3d::WritableMesh& m, const std::vector<std::array<double, 3>>& p, const std::vector<V2d>& uv, const std::array<double, 3>& nn) {
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (std::size_t i = 0; i < p.size(); ++i) {
        o3d::Vertex v{};
        for (std::size_t k = 0; k < 3; ++k) v.position[k] = static_cast<float>(p[i][k]), v.normal[k] = static_cast<float>(nn[k]);
        v.uv[0] = static_cast<float>(uv[i].x), v.uv[1] = static_cast<float>(uv[i].y);
        m.vertices.push_back(v);
    }
    for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.triangles.push_back({at, at + i, at + i + 1, 0});
}
void pole(o3d::WritableMesh& m, double y, double z0, double z1, double r, int colour) {
    constexpr int N = 6;
    const V2d uv = plain_uv(colour);
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (int i = 0; i < N; ++i)
        for (const double z : {z0, z1}) {
            o3d::Vertex v{};
            const double a = i * 2 * kPi / N;
            v.position[0] = static_cast<float>(std::cos(a) * r), v.position[1] = static_cast<float>(y + std::sin(a) * r), v.position[2] = static_cast<float>(z);
            v.normal[0] = static_cast<float>(std::cos(a)), v.normal[1] = static_cast<float>(std::sin(a)), v.uv[0] = static_cast<float>(uv.x), v.uv[1] = static_cast<float>(uv.y);
            m.vertices.push_back(v);
        }
    for (std::uint32_t i = 0; i < N; ++i) {
        const std::uint32_t a = at + i * 2, b = at + (i + 1) % N * 2;
        m.triangles.push_back({a, b, b + 1, 0}), m.triangles.push_back({a, b + 1, a + 1, 0});
    }
    std::vector<std::array<double, 3>> top;
    for (int i = 0; i < N; ++i) top.push_back({std::cos(i * 2 * kPi / N) * r, y + std::sin(i * 2 * kPi / N) * r, z1});
    tri_fan(m, top, std::vector<V2d>(N, uv), {0, 0, 1});
}
} // namespace

std::string sign_stem(Board what, Board under) {
    static constexpr const char* kNames[] = {"pare", "ceda", "rotonda", "contramano", "mano", "peatones", "paso", "curva"};
    return std::string("senal_") + kNames[static_cast<int>(what)] + (under == Board::count ? "" : std::string("_") + kNames[static_cast<int>(under)]);
}

o3d::WritableMesh sign_mesh(Board what, Board under, const SignForms& f) {
    o3d::WritableMesh m;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f, mt.texture = kSigns;
    m.materials.push_back(mt), m.z_up = true;
    // its picture towards -y (who drives towards +y reads it), its back: cut to its shape, so that nothing of it is see-through
    const auto board = [&](Board b, double zc) {
        const int i = static_cast<int>(b);
        const Cut c = cut_of(f.face[i]);
        const double k = px_of(c);
        std::vector<std::array<double, 3>> front, back;
        std::vector<V2d> uv;
        for (const V2d q : c.p) {
            front.push_back({q.x, -0.006, zc + q.y});
            uv.push_back({(i % 4 * kCell + kCell * 0.5 + q.x * k) / (4.0 * kCell), (i / 4 * kCell + kCell * 0.5 - q.y * k) / (2.0 * kCell)});
        }
        for (auto it = c.p.rbegin(); it != c.p.rend(); ++it) back.push_back({it->x, 0.006, zc + it->y});
        tri_fan(m, front, uv, {0, -1, 0}), tri_fan(m, back, std::vector<V2d>(back.size(), plain_uv(1)), {0, 1, 0});
        for (std::size_t q = 0; q < front.size(); ++q) { // (its edge)
            const V2d a = c.p[q], b2 = c.p[(q + 1) % c.p.size()], d = norm(b2 - a);
            tri_fan(m, {{a.x, -0.006, zc + a.y}, {a.x, 0.006, zc + a.y}, {b2.x, 0.006, zc + b2.y}, {b2.x, -0.006, zc + b2.y}}, std::vector<V2d>(4, plain_uv(1)), {d.y, 0, -d.x});
        }
        return c.tall / 2;
    };
    if (what == Board::bend) { // low, over the island's grass
        for (const double x : {-0.4, 0.4}) {
            const auto from = m.vertices.size();
            pole(m, 0.04, -0.6, 1.1, 0.028, 0);
            for (auto i = from; i < m.vertices.size(); ++i) m.vertices[i].position[0] += static_cast<float>(x);
        }
        board(what, 0.95);
    } else if (what == Board::keep && f.bollard) { // a white bollard with a dark foot
        const auto side = [&](double r, double z0, double z1, int colour) {
            const V2d q[4] = {{-r, -r * 0.55}, {r, -r * 0.55}, {r, r * 0.55}, {-r, r * 0.55}};
            for (int i = 0; i < 4; ++i) {
                const V2d a = q[i], b = q[(i + 1) % 4], nn = right_of(norm(b - a));
                tri_fan(m, {{a.x, a.y + 0.14, z0}, {b.x, b.y + 0.14, z0}, {b.x, b.y + 0.14, z1}, {a.x, a.y + 0.14, z1}}, std::vector<V2d>(4, plain_uv(colour)), {nn.x, nn.y, 0});
            }
            tri_fan(m, {{q[0].x, q[0].y + 0.14, z1}, {q[1].x, q[1].y + 0.14, z1}, {q[2].x, q[2].y + 0.14, z1}, {q[3].x, q[3].y + 0.14, z1}}, std::vector<V2d>(4, plain_uv(colour)), {0, 0, 1});
        };
        side(0.24, -0.3, 0.22, 3), side(0.2, 0.22, 1.12, 2);
        const auto from = m.vertices.size();
        board(what, 0.72);
        for (auto i = from; i < m.vertices.size(); ++i) { // (its disc is small)
            m.vertices[i].position[0] *= 0.6f, m.vertices[i].position[2] = 0.78f + (m.vertices[i].position[2] - 0.72f) * 0.6f;
        }
    } else {
        const double high = cut_of(f.face[static_cast<int>(what)]).tall / 2;
        double zc = what == Board::keep ? 1.05 + high : 2.12 + high; // (its lower edge over people's heads; on an island nobody walks under it)
        if (under != Board::count) zc = 2.72;
        pole(m, 0.04, -0.6, zc + high * 0.7, 0.032, 0);
        board(what, zc);
        if (under != Board::count) board(under, zc - high - 0.05 - cut_of(f.face[static_cast<int>(under)]).tall / 2);
    }
    return m;
}

bool write_sign_sco(const fs::path& dir, Board what, Board under, const SignForms& f, bool left_hand) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    const std::string stem = sign_stem(what, under);
    std::error_code ec;
    if (fs::exists(dir / (stem + ".sco"), ec)) return true;
    if (!write_sheet(dir, f, left_hand)) return false;
    fs::create_directories(dir / "model", ec);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), sign_mesh(what, under, f))) return false;
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[mesh]\n" << stem << ".o3d\n\n[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    s.close();
    if (s) return true;
    fs::remove(dir / (stem + ".sco"), ec);
    return false;
}

} // namespace omsi::routegen
