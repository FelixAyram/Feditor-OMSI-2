// The walls of ramps, decks and cuttings, and a motorway's barriers, where another street comes in beside: two carriageways
// of one bridge, a slip road that joins, a bus lane that leaves the street. A wall there stood across the other one's lanes
// (Tubwell Row in Darlington). Each side of each such piece is looked at against every other street's carriageway, a metre
// at a time, and the stretch in the way goes without (graph.hpp, Piece::open).
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "routegen/graph.hpp"

namespace omsi::routegen {
namespace {

constexpr double kCell = 16.0, kStep = 1.0;
constexpr double kBelow = 1.2, kAbove = 0.9; // the other one so much lower or higher at most: below that the wall keeps its cars from falling
constexpr double kLeast = 2.0;               // no shorter stretch, with a wall or without

struct Lane {
    V2d p, d;
    double z, l, r; // l, r: how far its carriageway reaches to its left and its right
    int edge;
};

std::uint64_t cell_of(V2d p, int dx = 0, int dy = 0) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<int>(std::floor(p.x / kCell)) + dx)) << 32 |
           static_cast<std::uint32_t>(static_cast<int>(std::floor(p.y / kCell)) + dy);
}

bool walled(const Edge& e, const Piece& p) { return p.kind == 0 ? e.cls.rank >= 3 && e.cls.side_dm() == 0 : p.kind < 100; }

// x metres along a piece: where, which way, how high
struct At {
    V2d p, d;
    double z, g;
};
At at(const Piece& pc, double x) {
    At o;
    const V2d d = dir_of_heading(pc.heading);
    o.p = pc.p + d * x;
    o.d = d;
    if (pc.radius != 0) {
        const V2d c = pc.p + right_of(d) * pc.radius, u = pc.p - c;
        const double a = -x / pc.radius, ca = std::cos(a), sa = std::sin(a);
        o.p = c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
        o.d = {d.x * ca - d.y * sa, d.x * sa + d.y * ca};
    }
    // (the same cubic the game bends the street with)
    const double L = pc.length, t = L > 0 ? x / L : 0, m0 = pc.g0 * L, m1 = pc.g1 * L, dz = pc.z1 - pc.z;
    o.z = pc.z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
    o.g = L > 0 ? (m0 + 2 * (3 * dz - 2 * m0 - m1) * t + 3 * (m0 + m1 - 2 * dz) * t * t) / L : pc.g0;
    return o;
}

} // namespace

void open_sides(Network& n) {
    std::unordered_map<std::uint64_t, std::vector<Lane>> near_;
    for (const auto& e : n.edges) // (where there is a wall at all)
        for (const auto& pc : e.pieces)
            if (walled(e, pc))
                for (double x = 0;; x += kCell / 2) {
                    const V2d p = at(pc, (std::min)(x, pc.length)).p;
                    for (int a = -1; a <= 1; ++a)
                        for (int b = -1; b <= 1; ++b) near_.try_emplace(cell_of(p, a, b));
                    if (x >= pc.length) break;
                }
    if (near_.empty()) return;
    const auto put = [&](const Lane& l) {
        if (const auto it = near_.find(cell_of(l.p)); it != near_.end()) it->second.push_back(l);
    };
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const auto& e = n.edges[i];
        if (e.pieces.empty()) continue;
        // (a parapet at the back of the other one's sidewalk is in nobody's way)
        const auto reach = [&](int side_dm) { return e.cls.road_half() + (std::max)(0.5, 0.1 * side_dm - 0.4); };
        const double l = reach(e.cls.side_l_dm), r = reach(e.cls.side_r_dm);
        for (const auto& pc : e.pieces)
            for (double x = 0; x < pc.length; x += kStep) {
                const At q = at(pc, x);
                put({q.p, q.d, q.z, l, r, static_cast<int>(i)});
            }
        // on through its crossings, as far as their middle
        const At from = at(e.pieces.front(), 0), to = at(e.pieces.back(), e.pieces.back().length);
        for (const auto& [end, c] : {std::pair{from, e.a}, std::pair{to, e.b}}) {
            if (c < 0) continue;
            const auto& cl = n.clusters[static_cast<std::size_t>(c)];
            const double far_ = len(cl.c - end.p);
            if (cl.joint || cl.ring_r > 0 || far_ < kStep) continue;
            const V2d d = norm(cl.c - end.p);
            for (double x = 0; x < far_; x += kStep) put({end.p + d * x, d, end.z, e.cls.road_half(), e.cls.road_half(), static_cast<int>(i)});
        }
    }
    // and the turns from one street into the next
    for (std::size_t c = 0; c < n.clusters.size(); ++c) {
        const auto& cl = n.clusters[c];
        if (cl.joint || cl.ring_r > 0) continue;
        std::vector<At> mouths;
        for (const int ei : cl.edges) {
            const auto& e = n.edges[static_cast<std::size_t>(ei)];
            if (e.pieces.empty()) continue;
            if (e.a == static_cast<int>(c)) mouths.push_back(at(e.pieces.front(), 0));
            if (e.b == static_cast<int>(c)) mouths.push_back(at(e.pieces.back(), e.pieces.back().length));
        }
        for (std::size_t i = 0; i < mouths.size(); ++i)
            for (std::size_t j = i + 1; j < mouths.size(); ++j) {
                const V2d v = mouths[j].p - mouths[i].p;
                const double l = len(v);
                for (double x = kStep; x < l; x += kStep) put({mouths[i].p + v * (x / l), v * (1 / l), mouths[i].z + (mouths[j].z - mouths[i].z) * x / l, 1.9, 1.9, -1});
            }
    }
    const auto lane_at = [&](V2d p, double z, int mine) {
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = near_.find(cell_of(p, a, b)); it != near_.end())
                    for (const auto& l : it->second) {
                        if (l.edge == mine || l.z < z - kBelow || l.z > z + kAbove) continue;
                        const V2d v = p - l.p;
                        const double side = dot(v, right_of(l.d));
                        if (std::fabs(dot(v, l.d)) <= kStep * 0.75 && side > -l.l && side < l.r) return true;
                    }
        return false;
    };
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        auto& e = n.edges[i];
        if (e.old) continue; // (it lies in the map as it is)
        std::vector<Piece> out;
        for (const auto& pc : e.pieces) {
            if (!walled(e, pc) || pc.length < 0.1) {
                out.push_back(pc);
                continue;
            }
            const double edge = pc.kind == 0 ? 0.25 : 0.11, own = e.cls.road_half();
            const double wl = own + (pc.kind != 0 && e.cls.side_l_dm > 0 ? 0.1 * e.cls.side_l_dm : pc.kind != 0 ? 0.35 : 0.0) + edge;
            const double wr = own + (pc.kind != 0 && e.cls.side_r_dm > 0 ? 0.1 * e.cls.side_r_dm : pc.kind != 0 ? 0.35 : 0.0) + edge;
            const int k = (std::max)(1, static_cast<int>(std::ceil(pc.length / kStep)));
            std::vector<int> open(static_cast<std::size_t>(k), 0);
            for (int q = 0; q <= k; ++q) {
                const At s = at(pc, pc.length * q / k);
                const int v = (lane_at(s.p - right_of(s.d) * wl, s.z, static_cast<int>(i)) ? 1 : 0) | (lane_at(s.p + right_of(s.d) * wr, s.z, static_cast<int>(i)) ? 2 : 0);
                // (a metre to either side of it too: a car is that wide)
                for (int a = (std::max)(0, q - 2); a < (std::min)(k, q + 2); ++a) open[static_cast<std::size_t>(a)] |= v;
            }
            // what is left of a wall between two gaps, or beside one at the piece's end: gone as well
            const int least = (std::max)(1, static_cast<int>(std::lround(kLeast * k / pc.length)));
            for (const int bit : {1, 2})
                for (int a = 0; a < k;) {
                    int b = a;
                    while (b < k && !(open[static_cast<std::size_t>(b)] & bit)) ++b;
                    if (b > a && b - a < least && (a > 0 || b < k))
                        for (int q = a; q < b; ++q) open[static_cast<std::size_t>(q)] |= bit;
                    a = (std::max)(b, a + 1);
                }
            for (int a = 0; a < k;) {
                int b = a + 1;
                while (b < k && open[static_cast<std::size_t>(b)] == open[static_cast<std::size_t>(a)]) ++b;
                if (b < k && b - a < least) { // (too short for a spline of its own)
                    for (int q = a; q < b; ++q) open[static_cast<std::size_t>(b)] |= open[static_cast<std::size_t>(q)];
                    while (b < k && b - a < least) open[static_cast<std::size_t>(b)] |= open[static_cast<std::size_t>(b - 1)], ++b;
                    for (int q = a; q < b; ++q) open[static_cast<std::size_t>(q)] = open[static_cast<std::size_t>(b - 1)];
                }
                if (k - b < least) { // (nor is what would be left)
                    for (int q = b; q < k; ++q) open[static_cast<std::size_t>(a)] |= open[static_cast<std::size_t>(q)];
                    b = k;
                }
                const double x0 = pc.length * a / k, x1 = pc.length * b / k;
                Piece s = pc;
                if (a > 0 || b < k) {
                    const At p = at(pc, x0), q = at(pc, x1);
                    s.p = p.p, s.heading = heading_of(p.d), s.z = p.z, s.g0 = p.g, s.z1 = q.z, s.g1 = q.g, s.s0 = pc.s0 + x0, s.length = x1 - x0;
                }
                s.open = open[static_cast<std::size_t>(a)];
                out.push_back(s);
                a = b;
            }
        }
        e.pieces = std::move(out);
    }
}

} // namespace omsi::routegen
