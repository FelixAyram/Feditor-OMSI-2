#pragma once
// The game's own route arrows (Sceneryobjects\Generic\routearrow_*.sco, [helparrow]): where a line's signs hang and what
// they say. The map generator puts them by these rules (Gen::add_arrows), and the editor on any map with routes
// (mod_route_arrows.inc.cpp). Measured on Grundorf, Berlin-Spandau and Hamburg: they are signs 6 m up that look at whoever
// comes along their heading, their place on the ground. Where a line turns, one hangs PAST the crossing, a little to the
// side it turns to; where it goes straight on and another line turns, one that points down hangs over its lane on the
// other side; and the street ahead of a turn has the one that says "not this way" when no line goes in there.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace omsi::routegen::arrows {

enum Kind : int { kLeft, kRight, kDown, kEnd };
inline constexpr int kKinds = 4;
inline constexpr const char* kFile[kKinds] = {"routearrow_L.sco", "routearrow_R.sco", "routearrow_dn.sco", "routearrows_deadend.sco"};

inline constexpr double kTurn = 35;   // degrees: from here on it is a turn
inline constexpr double kPast = 10;   // m on from where the two streets meet
inline constexpr double kSide = 3.5;  // m to the side it turns to
inline constexpr double kNext = 5;    // m from one sign to another beside it
inline constexpr double kDownIn = 14; // m into the street, over its lane
inline constexpr double kEndIn = 20;  // m into the street no line takes

// How far past the crossing's middle: 10 m, or as far as the houses across where no street goes on
// (half: from the other street's middle to the end of its sidewalk).
inline double past(bool ahead, double half) { return ahead ? kPast : (std::clamp)(half - 1.0, 3.0, kPast); }

struct Says {
    std::string ref, to; // the line's number, where it goes
};

// A sign's text: where to, as Grundorf's; the line's number over it where the map has several; '@' is the next row, '/' one
// more of them. Four rows of some 12 letters are what the sign has room for.
inline std::string text_of(const std::vector<Says>& says, bool with_lines) {
    std::vector<std::string> refs, tos;
    for (const auto& q : says) {
        if (!q.ref.empty() && std::find(refs.begin(), refs.end(), q.ref) == refs.end()) refs.push_back(q.ref);
        if (!q.to.empty() && std::find(tos.begin(), tos.end(), q.to) == tos.end()) tos.push_back(q.to);
    }
    const auto letters = [](const std::string& s) { // (UTF-8)
        return static_cast<std::size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u; }));
    };
    const auto rows_of = [&](const std::vector<std::string>& words, std::size_t most) {
        std::vector<std::string> rows;
        for (const auto& w : words) {
            if (!rows.empty() && letters(rows.back()) + letters(w) < 12) rows.back() += " " + w;
            else rows.push_back(w);
        }
        if (rows.size() > most) rows.resize(most);
        return rows;
    };
    std::vector<std::string> rows;
    if (with_lines || tos.empty()) rows = rows_of(refs, tos.empty() ? 4 : 2);
    for (std::size_t i = 0; i < tos.size() && rows.size() < 4; ++i) {
        std::vector<std::string> words;
        std::istringstream in(tos[i]);
        for (std::string w; in >> w;) words.push_back(w);
        auto more = rows_of(words, tos.size() > 1 ? 1 : 2);
        if (more.empty()) continue;
        if (i + 1 < tos.size() && rows.size() + more.size() < 4) more.back() += "/";
        rows.insert(rows.end(), more.begin(), more.end());
    }
    if (rows.size() > 4) rows.resize(4);
    std::string out;
    for (const auto& w : rows) out += (out.empty() ? "" : "@") + w;
    return out;
}

// ---- the signs of a map that is there already, from its paths and its timetable -------------------------------------------
// Nothing but numbers in and out: it runs on a worker.

struct Lane { // a car [path] of a street or a crossing, in the world
    std::int32_t id = 0; // of the spline or object
    int path = 0;        // which [path] of it
    bool object = false; // a crossing's
    int way = 0;         // driven 0 as it is laid, 1 against that, 2 both
    double ax = 0, ay = 0, az = 0, adx = 0, ady = 1; // its beginning, and the way it runs there
    double bx = 0, by = 0, bz = 0, bdx = 0, bdy = 1; // its end
    double len = 0;
    double mx0 = 0, my0 = 0, mx1 = 0, my1 = 0; // of a street: its middle at both ends...
    double left = 0, right = 0;                // ...and how far it reaches from there, sidewalks and all
};
struct Route { // one way of a line, as its trips drive it
    std::string line, to, name;
    std::vector<std::pair<std::int32_t, std::int32_t>> way; // (spline or object, its [path])
    std::vector<float> len;                                 // of each, m
    std::vector<std::int32_t> tile;                         // of each: which of the map's list; -1 not told
};
struct Spot { // a sign to hang
    int kind = 0;
    double x = 0, y = 0, z = 0; // z: the road's
    double yaw = 0;             // degrees, the way its reader drives
    double out = 0;             // ...and the way they leave
    std::vector<int> routes;
};

inline std::uint64_t lane_key(std::int32_t id, std::int32_t path) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(id)) << 32) | static_cast<std::uint32_t>(path);
}

// Where the signs of all these routes go. got: which pieces of each route are among the lanes (the rest is not loaded).
inline std::vector<Spot> plan(const std::vector<Lane>& lanes, const std::vector<Route>& routes, std::vector<std::vector<char>>& got) {
    constexpr double kDeg = 57.29577951308232;
    struct End {
        double x, y, z, dx, dy;
    };
    // a lane and which way it is driven: lane * 2, + 1 against the way it is laid
    const auto lane = [&](int n) -> const Lane& { return lanes[static_cast<std::size_t>(n >> 1)]; };
    const auto begin_of = [&](int n) {
        const Lane& l = lane(n);
        return (n & 1) ? End{l.bx, l.by, l.bz, -l.bdx, -l.bdy} : End{l.ax, l.ay, l.az, l.adx, l.ady};
    };
    const auto end_of = [&](int n) {
        const Lane& l = lane(n);
        return (n & 1) ? End{l.ax, l.ay, l.az, -l.adx, -l.ady} : End{l.bx, l.by, l.bz, l.bdx, l.bdy};
    };
    const auto angle = [&](const End& a, const End& b) { return std::atan2(a.dx * b.dy - a.dy * b.dx, a.dx * b.dx + a.dy * b.dy) * kDeg; }; // > 0 to the left
    const auto apart = [](double a, double b) { return std::fabs(std::remainder(a - b, 360.0)); };
    const auto joined = [&](int a, int b, double most) {
        const End e = end_of(a), f = begin_of(b);
        return std::hypot(e.x - f.x, e.y - f.y) < most;
    };
    const auto bend = [&](int n) { return angle(begin_of(n), end_of(n)); };

    // where the lanes begin, by squares of 8 m
    const auto square = [](double cx, double cy) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<std::int32_t>(cx))) << 32) | static_cast<std::uint32_t>(static_cast<std::int32_t>(cy));
    };
    std::unordered_map<std::uint64_t, std::vector<int>> grid;
    std::unordered_map<std::uint64_t, int> by_key;
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        by_key.emplace(lane_key(lanes[i].id, lanes[i].path), static_cast<int>(i));
        for (int against = 0; against < 2; ++against) {
            if (lanes[i].way == 1 - against) continue;
            const int n = static_cast<int>(i) * 2 + against;
            const End e = begin_of(n);
            grid[square(std::floor(e.x / 8), std::floor(e.y / 8))].push_back(n);
        }
    }
    // those that begin there and go the same way, the closest first
    const auto begin_by = [&](const End& e, double side, double along) {
        std::vector<int> out;
        if (!(std::fabs(e.x) < 1e7 && std::fabs(e.y) < 1e7)) return out; // (a broken map's: counting squares there would never end)
        std::vector<std::pair<double, int>> hit;
        const double r = (std::max)(side, along);
        for (double cx = std::floor((e.x - r) / 8); cx <= std::floor((e.x + r) / 8); ++cx)
            for (double cy = std::floor((e.y - r) / 8); cy <= std::floor((e.y + r) / 8); ++cy) {
                const auto it = grid.find(square(cx, cy));
                if (it == grid.end()) continue;
                for (const int n : it->second) {
                    const End b = begin_of(n);
                    const double x = b.x - e.x, y = b.y - e.y;
                    if (std::fabs(x * e.dx + y * e.dy) > along || std::fabs(x * e.dy - y * e.dx) > side || std::fabs(b.z - e.z) > 3) continue;
                    if (std::fabs(angle(e, b)) <= 25) hit.emplace_back(std::hypot(x, y), n);
                }
            }
        std::sort(hit.begin(), hit.end());
        for (const auto& h : hit) out.push_back(h.second);
        return out;
    };
    // the ways one could take where a lane begins, from the lanes beside it too
    std::unordered_map<int, std::vector<int>> ways;
    const auto ways_at = [&](int n) -> const std::vector<int>& {
        const auto [it, fresh] = ways.try_emplace(n);
        if (fresh) it->second = begin_by(begin_of(n), 8, 3);
        return it->second;
    };
    // a street and the way it is driven, whichever of its lanes; of a crossing the lane itself
    const auto way_key = [&](int n) {
        const Lane& l = lane(n);
        return lane_key(l.id, (l.object ? l.path + 1 : 0) * 2 + (n & 1));
    };

    struct Pass {
        double ang = 0;
        std::vector<int> routes;
    };
    std::map<std::array<int, 4>, Pass> passes; // (the street it comes from, first and last piece of the crossing, the street it leaves by)
    std::unordered_set<std::uint64_t> driven;
    got.assign(routes.size(), {});
    for (std::size_t r = 0; r < routes.size(); ++r) {
        const auto& way = routes[r].way;
        got[r].assign(way.size(), 0);
        std::vector<int> ps; // (-1: not loaded)
        for (std::size_t i = 0; i < way.size(); ++i) {
            const auto it = by_key.find(lane_key(way[i].first, way[i].second));
            if (it == by_key.end()) {
                if (ps.empty() || ps.back() >= 0) ps.push_back(-1);
                continue;
            }
            got[r][i] = 1;
            const Lane& l = lanes[static_cast<std::size_t>(it->second)];
            bool against = l.way == 1;
            if (l.way == 2) { // driven both ways: on from the last one, or towards the next
                if (!ps.empty() && ps.back() >= 0) {
                    const End e = end_of(ps.back());
                    against = std::hypot(e.x - l.bx, e.y - l.by) < std::hypot(e.x - l.ax, e.y - l.ay);
                } else if (i + 1 < way.size()) {
                    if (const auto nx = by_key.find(lane_key(way[i + 1].first, way[i + 1].second)); nx != by_key.end()) {
                        const Lane& m = lanes[static_cast<std::size_t>(nx->second)];
                        const auto to = [&](double x, double y) { return (std::min)(std::hypot(m.ax - x, m.ay - y), std::hypot(m.bx - x, m.by - y)); };
                        against = to(l.ax, l.ay) < to(l.bx, l.by);
                    }
                }
            }
            const int n = it->second * 2 + (against ? 1 : 0);
            if (!ps.empty() && ps.back() == n) continue;
            ps.push_back(n);
            driven.insert(way_key(n));
        }
        for (std::size_t k = 0; k < ps.size(); ++k) {
            if (ps[k] < 0) continue;
            std::size_t j = k;
            double ang = bend(ps[k]), l = lane(ps[k]).len;
            if (std::fabs(ang) >= 8) // (a turn laid in several pieces)
                while (j + 1 < ps.size() && ps[j + 1] >= 0 && joined(ps[j], ps[j + 1], 4)) {
                    const double b = bend(ps[j + 1]), m = lane(ps[j + 1]).len;
                    if (std::fabs(b) < 8 || b * ang <= 0 || l + m > 60) break;
                    ang += b, l += m, ++j;
                }
            // a crossing is where one could have gone somewhere else (a bend has nothing to choose)
            const End e = end_of(ps[j]);
            bool choice = false;
            for (std::size_t m = k; m <= j && !choice; ++m)
                for (const int q : ways_at(ps[m]))
                    if (std::fabs(angle(end_of(q), e)) >= kTurn) {
                        choice = true;
                        break;
                    }
            if (choice) {
                const int from = k > 0 && ps[k - 1] >= 0 && joined(ps[k - 1], ps[k], 15) ? ps[k - 1] : -1;
                const int to = j + 1 < ps.size() && ps[j + 1] >= 0 && joined(ps[j], ps[j + 1], 15) ? ps[j + 1] : -1;
                auto& p = passes[std::array<int, 4>{from, ps[k], ps[j], to}];
                p.ang = ang;
                if (p.routes.empty() || p.routes.back() != static_cast<int>(r)) p.routes.push_back(static_cast<int>(r));
            }
            k = j;
        }
    }

    std::vector<Spot> spots;
    const auto add_routes = [](Spot& s, const std::vector<int>& rs) {
        for (const int r : rs)
            if (std::find(s.routes.begin(), s.routes.end(), r) == s.routes.end()) s.routes.push_back(r);
    };
    const auto put = [&](int kind, double x, double y, double z, double dx, double dy, double out, const std::vector<int>& rs) {
        const double yaw = std::atan2(dx, dy) * kDeg;
        for (auto& s : spots)
            if (s.kind == kind && apart(s.yaw, yaw) < 30 && apart(s.out, out) < 30 && std::hypot(s.x - x, s.y - y) < 6) return add_routes(s, rs);
        // (into two streets on the same side: one sign beside the other)
        const double step = kind == kLeft ? -kNext : kNext;
        for (int n = 0; n < 3; ++n) {
            if (std::none_of(spots.begin(), spots.end(), [&](const Spot& s) { return s.kind == kind && std::hypot(s.x - x, s.y - y) < 3; })) break;
            x += dy * step, y -= dx * step;
        }
        spots.push_back({kind, x, y, z, yaw, out, rs});
    };
    // a street's middle where one of its lanes begins or ends
    const auto middle = [&](int n, bool at_end) {
        End e = at_end ? end_of(n) : begin_of(n);
        const Lane& l = lane(n);
        if (l.object) return e;
        const bool last = at_end != ((n & 1) != 0);
        e.x = last ? l.mx1 : l.mx0, e.y = last ? l.my1 : l.my0;
        return e;
    };
    struct Turned {
        double x, y;
        std::int32_t object;
    };
    std::vector<Turned> turned;
    std::unordered_map<std::uint64_t, std::size_t> closed; // streets no line goes into, and their sign
    for (const auto& [at, p] : passes) {
        if (std::fabs(p.ang) < kTurn) continue;
        const End a = at[0] >= 0 ? middle(at[0], true) : begin_of(at[1]), b = at[3] >= 0 ? middle(at[3], false) : end_of(at[2]);
        const bool left = p.ang > 0;
        std::vector<int> ahead;
        for (const int q : ways_at(at[1]))
            if (std::fabs(angle(a, end_of(q))) < kTurn) ahead.push_back(q);
        double half = 6;
        if (at[3] >= 0 && !lane(at[3]).object && lane(at[3]).left + lane(at[3]).right > 0.5) // (its far side, seen from where one comes)
            half = left == ((at[3] & 1) != 0) ? lane(at[3]).left : lane(at[3]).right;
        const double cr = a.dx * b.dy - a.dy * b.dx, wx = b.x - a.x, wy = b.y - a.y;
        const double meet = (std::clamp)(std::fabs(cr) > 0.4 ? (wx * b.dy - wy * b.dx) / cr : wx * a.dx + wy * a.dy, 2.0, 60.0);
        turned.push_back({a.x + a.dx * meet, a.y + a.dy * meet, lane(at[1]).object ? lane(at[1]).id : 0});
        const double on = meet + past(!ahead.empty(), half), side = left ? -kSide : kSide;
        put(left ? kLeft : kRight, a.x + a.dx * on + a.dy * side, a.y + a.dy * on - a.dx * side, end_of(at[2]).z, a.dx, a.dy, std::atan2(b.dx, b.dy) * kDeg, p.routes);
        for (int n : ahead) { // on to the street behind the crossing
            for (int hop = 0; hop < 4 && n >= 0; ++hop) {
                if (driven.count(way_key(n))) n = -1;
                else if (const auto o = begin_by(end_of(n), 1.5, 1.5); o.empty()) n = -1;
                else if (n = o.front(); !lane(n).object) break;
            }
            if (n < 0 || lane(n).object || driven.count(way_key(n))) continue;
            const auto [c, fresh] = closed.try_emplace(way_key(n), spots.size());
            if (!fresh) {
                add_routes(spots[c->second], p.routes);
                continue;
            }
            const End m = begin_of(n);
            const double in = (std::min)(kEndIn, lane(n).len * 0.6), yaw = std::atan2(m.dx, m.dy) * kDeg;
            spots.push_back({kEnd, m.x + m.dx * in, m.y + m.dy * in, m.z, yaw, yaw, p.routes});
        }
    }
    // straight on, where some line turns
    for (const auto& [at, p] : passes) {
        if (std::fabs(p.ang) >= kTurn) continue;
        const End a = begin_of(at[1]), e = end_of(at[2]);
        const double x = (a.x + e.x) * 0.5, y = (a.y + e.y) * 0.5;
        const std::int32_t object = lane(at[1]).object ? lane(at[1]).id : 0;
        if (std::none_of(turned.begin(), turned.end(), [&](const Turned& t) { return (object != 0 && t.object == object) || std::hypot(t.x - x, t.y - y) < 15; })) continue;
        const double in = at[3] >= 0 ? (std::min)(kDownIn, lane(at[3]).len * 0.5) : kDownIn, yaw = std::atan2(e.dx, e.dy) * kDeg;
        const double px = e.x + e.dx * in, py = e.y + e.dy * in;
        // (a crossing in two halves: one sign)
        const auto one = std::find_if(spots.begin(), spots.end(), [&](const Spot& s) { return s.kind == kDown && apart(s.yaw, yaw) < 30 && std::hypot(s.x - px, s.y - py) < 30; });
        if (one != spots.end()) add_routes(*one, p.routes);
        else spots.push_back({kDown, px, py, e.z, yaw, yaw, p.routes});
    }
    return spots;
}

} // namespace omsi::routegen::arrows
