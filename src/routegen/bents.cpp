#include "routegen/bents.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace omsi::routegen {
namespace {

constexpr double kFree = 2.0, kFreeBeam = 1.0; // m from the ground to a deck's underside, from where on it stands on piers
constexpr double kPad = 0.2;        // from a pier's head up to the deck: what it lies on
constexpr double kHeadroom = 4.6;   // under a head that reaches over a road
constexpr double kKerb = 0.45;      // from a column to the asphalt
constexpr double kWidest = 32, kReach = 12; // of what one pier carries; how far outside of it a frame's feet may stand

std::pair<int, int> cell_of(V2d p) { return {static_cast<int>(std::floor(p.x / 16)), static_cast<int>(std::floor(p.y / 16))}; }

struct Part { // a deck where the line across the pier meets it
    int deck = 0, at = 0;
    double x = 0, x0 = 0, x1 = 0, under = 0;
};
struct Group {
    bool ok = false;
    V2d p, d; // (p: the middle of its parts)
    double lo = 0, hi = 0, top = 0;
    std::vector<Part> parts;
};

} // namespace

double bent_span(Carry k) { return k == Carry::beam ? 20 : k == Carry::rail ? 25 : 26; }

std::vector<Bent> shared_bents(const std::vector<CarriedDeck>& decks, const BentSite& site, BentCount* count) {
    std::vector<Bent> out;
    BentCount told;
    // --- where each deck has to be carried
    std::vector<std::vector<char>> todo(decks.size()); // 0 it lies on something, 1 to be carried, 2 is carried already
    std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> grid;
    for (std::size_t k = 0; k < decks.size(); ++k)
        for (std::size_t i = 0; i < decks[k].at.size(); ++i) {
            const auto& q = decks[k].at[i];
            todo[k].push_back(q.open && q.z - decks[k].deep - site.ground(q.p) > (decks[k].kind == Carry::beam ? kFreeBeam : kFree));
            if (todo[k].back()) grid[cell_of(q.p)].push_back({static_cast<int>(k), static_cast<int>(i)});
        }
    const auto deck_of = [&](int k) -> const CarriedDeck& { return decks[static_cast<std::size_t>(k)]; };
    const auto inset = [](Carry k) { return k == Carry::beam ? -0.35 : k == Carry::rail ? 0.1 : 0.5; };
    // what lies side by side at the place i of a deck
    const auto group_at = [&](int k, int i) {
        Group g;
        const CarriedDeck& own = deck_of(k);
        const auto& c = own.at[static_cast<std::size_t>(i)];
        const V2d r = right_of(c.d);
        std::map<int, Part> best;
        std::map<int, double> off;
        const auto at = cell_of(c.p);
        for (int a = -2; a <= 2; ++a)
            for (int b = -2; b <= 2; ++b)
                if (const auto it = grid.find({at.first + a, at.second + b}); it != grid.end())
                    for (const auto& [o, j] : it->second) {
                        if (o == k || todo[static_cast<std::size_t>(o)][static_cast<std::size_t>(j)] != 1) continue;
                        const CarriedDeck& e = deck_of(o);
                        const auto& q = e.at[static_cast<std::size_t>(j)];
                        const double turn = dot(q.d, c.d), along = dot(q.p - c.p, c.d);
                        if (std::fabs(turn) < 0.96 || std::fabs(along) > e.step) continue;
                        const double t = -along / turn, x = dot(q.p + q.d * t - c.p, r);
                        if (std::fabs(x) > 28) continue;
                        if (const auto was = off.find(o); was != off.end() && was->second <= std::fabs(along)) continue;
                        off[o] = std::fabs(along);
                        const auto& n = e.at[static_cast<std::size_t>((std::clamp)(j + (t < 0 ? -1 : 1), 0, static_cast<int>(e.at.size()) - 1))];
                        const double z = q.z + (n.z - q.z) * (std::min)(1.0, std::fabs(t) / e.step);
                        best[o] = {o, j, x, x + (turn > 0 ? e.lo : -e.hi), x + (turn > 0 ? e.hi : -e.lo), z - e.deep};
                    }
        std::vector<Part> v;
        for (const auto& [o, p] : best) v.push_back(p);
        std::stable_sort(v.begin(), v.end(), [](const Part& p, const Part& q) { return p.x < q.x; });
        g.parts.push_back({k, i, 0, own.lo, own.hi, c.z - own.deep});
        double lo = own.lo, hi = own.hi, low = c.z - own.deep, high = low;
        const auto take = [&](const Part& p, int side) {
            const Carry last = deck_of(side < 0 ? g.parts.front().deck : g.parts.back().deck).kind;
            const double gap = side < 0 ? lo - p.x1 : p.x0 - hi;
            // (two beams have a lane's room between them; any other decks as near as that are one viaduct)
            if (gap > (last == Carry::beam && deck_of(p.deck).kind == Carry::beam ? 6.5 : 3.6)) return false;
            if ((std::max)(high, p.under) - (std::min)(low, p.under) > 1.2 || (std::max)(hi, p.x1) - (std::min)(lo, p.x0) > kWidest) return false;
            lo = (std::min)(lo, p.x0), hi = (std::max)(hi, p.x1), low = (std::min)(low, p.under), high = (std::max)(high, p.under);
            g.parts.insert(side < 0 ? g.parts.begin() : g.parts.end(), p);
            return true;
        };
        const auto mid = std::stable_partition(v.begin(), v.end(), [](const Part& p) { return p.x < 0; });
        for (auto q = mid; q != v.begin();)
            if (!take(*--q, -1)) break;
        for (auto q = mid; q != v.end(); ++q)
            if (!take(*q, 1)) break;
        lo = 1e9, hi = -1e9;
        for (const auto& p : g.parts) lo = (std::min)(lo, p.x0 + inset(deck_of(p.deck).kind)), hi = (std::max)(hi, p.x1 - inset(deck_of(p.deck).kind));
        const double m = (lo + hi) / 2;
        for (auto& p : g.parts) p.x -= m, p.x0 -= m, p.x1 -= m;
        g.p = c.p + r * m, g.d = c.d, g.lo = lo - m, g.hi = hi - m, g.top = low - kPad, g.ok = true;
        return g;
    };
    // a column at x: does it stand clear of the roads there? walk: on a sidewalk
    const auto foot_at = [&](const Group& g, double x, double a, BentFoot& f, bool& walk) {
        const V2d r = right_of(g.d), c = g.p + r * x;
        double high = g.top - site.ground(c);
        if (high < 0.6) return false;
        f.x = x, f.a = a + 0.006 * high, f.b = (std::clamp)(0.6 + 0.012 * high, 0.6, 1.1);
        f.z = -1e9, f.z1 = 1e9;
        for (const auto& [u, v] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{1, 1}, std::pair{-1, 1}, std::pair{0, 0}}) {
            const V2d q = c + r * (u * f.a) + g.d * (v * f.b);
            const Beneath n = site.beneath(q, g.top);
            if (n.kept || n.asphalt < kKerb) return false;
            walk = walk || n.paved < 0.1;
            const double z = site.ground(q);
            f.z = (std::max)(f.z, z), f.z1 = (std::min)(f.z1, z);
        }
        return g.top - f.z > 0.6;
    };
    // its head: does it leave the roads under it their headroom?
    const auto head_ok = [&](const Bent& b) {
        const double w0 = b.feet.front().x - b.feet.front().a - 0.25, w1 = b.feet.back().x + b.feet.back().a + 0.25;
        for (double x = b.lo;; x += 1.0) {
            const double q = (std::min)(x, b.hi);
            const double t = q < w0 ? (q - b.lo) / (std::max)(0.1, w0 - b.lo) : q > w1 ? (b.hi - q) / (std::max)(0.1, b.hi - w1) : 1.0;
            const double road = site.beneath(b.p + right_of(b.d) * q, b.top).road;
            if (road > -1e8 && b.top - (b.tip + (b.deep - b.tip) * t) - road < kHeadroom) return false;
            if (x >= b.hi) return true;
        }
    };
    const auto bent_of = [&](const Group& g) {
        Bent b;
        b.p = g.p, b.d = g.d, b.lo = g.lo, b.hi = g.hi, b.top = g.top;
        for (const auto& p : g.parts) b.seats.push_back({p.x0, p.x1, p.under, deck_of(p.deck).kind});
        return b;
    };
    const auto finish = [](Bent& b) {
        double most = 0;
        for (const auto& f : b.feet) most = (std::max)(most, f.b);
        b.along = most + 0.12;
        b.lo = (std::min)(b.lo, b.feet.front().x - b.feet.front().a - 0.2), b.hi = (std::max)(b.hi, b.feet.back().x + b.feet.back().a + 0.2);
    };
    const auto column = [](double wide, double high) { return (std::clamp)(0.46 + 0.03 * wide + 0.004 * high, 0.5, 0.95); }; // (half of it)
    const auto tee = [&](const Group& g, double aside, Bent& b, double& cost) { // columns under what it carries
        const double w = g.hi - g.lo, high = g.top - site.ground(g.p);
        const int n = w <= 12.5 ? 1 : w <= 24 ? 2 : 3;
        const double a = column(n == 1 ? w : w / n, high);
        b = bent_of(g);
        bool walk = false;
        for (int i = 0; i < n; ++i) {
            BentFoot f;
            if (!foot_at(g, (n == 1 ? 0.0 : n == 2 ? (i ? 0.29 : -0.29) : (i - 1) * 0.36) * w + aside, a, f, walk)) return false;
            b.feet.push_back(f);
        }
        finish(b);
        const double arm = (std::max)(b.feet.front().x - b.feet.front().a - b.lo, b.hi - b.feet.back().x - b.feet.back().a);
        b.deep = (std::min)((std::clamp)(0.65 + 0.32 * arm, 0.8, 2.3), (std::max)(0.6, 0.42 * high));
        b.tip = (std::max)(0.45, b.deep * 0.5);
        cost += walk ? 4 : 0;
        return head_ok(b);
    };
    const auto frame = [&](const Group& g, Bent& b, double& cost) { // its feet beside the road under it
        const double w = g.hi - g.lo, high = g.top - site.ground(g.p), a = column((std::min)(w, 12.0), high);
        BentFoot f[2];
        bool walk = false;
        for (const int s : {0, 1}) {
            bool found = false;
            for (double x = (std::max)(1.2, w * 0.25); x < w / 2 + kReach && !found; x += 0.5) {
                bool on = false;
                found = foot_at(g, s ? x : -x, a, f[s], on);
                if (found) walk = walk || on;
            }
            if (!found) return false;
        }
        b = bent_of(g);
        b.feet = {f[0], f[1]}, b.frame = true;
        finish(b);
        const double span = f[1].x - f[0].x;
        b.deep = b.tip = (std::min)((std::clamp)(0.55 + 0.075 * span, 0.9, 2.4), (std::max)(0.7, 0.42 * high));
        cost += (walk ? 2 : 0) + 0.3 * (std::max)(0.0, span - w);
        return head_ok(b);
    };
    // --- the longest stretch first, and with it what lies beside; then what is left over
    for (;;) {
        int k = -1, i0 = 0, i1 = 0;
        double most = 0;
        for (std::size_t q = 0; q < decks.size(); ++q)
            for (int i = 0, n = static_cast<int>(todo[q].size()); i < n; ++i) {
                if (todo[q][static_cast<std::size_t>(i)] != 1) continue;
                int j = i;
                while (j + 1 < n && todo[q][static_cast<std::size_t>(j + 1)] == 1) ++j;
                if (const double l = (j - i + 1) * decks[q].step; l > most + 1e-9) most = l, k = static_cast<int>(q), i0 = i, i1 = j;
                i = j;
            }
        if (k < 0) break;
        const CarriedDeck& own = deck_of(k);
        auto& mine = todo[static_cast<std::size_t>(k)];
        const int n = static_cast<int>(own.at.size());
        const double span = bent_span(own.kind);
        // (it lies on something at an end: the ground, a wall. Else another deck goes on there, or a pier is half as far on.)
        const auto held = [&](int i) { return i >= 0 && i < n && mine[static_cast<std::size_t>(i)] == 0; };
        const double s0 = i0 * own.step, s1 = i1 * own.step, from = s0 - (held(i0 - 1) ? own.step : span / 2), to = s1 + (held(i1 + 1) ? own.step : span / 2);
        const int spans = (std::max)(1, static_cast<int>(std::lround((to - from) / span)));
        const double each = (to - from) / spans;
        std::vector<Bent> made;
        std::vector<std::pair<int, int>> lies; // (deck, place) carried from here
        for (int q = 1; q < spans; ++q) {
            const int i = static_cast<int>(std::lround((from + each * q) / own.step));
            if (i < i0 || i > i1) continue;
            struct Try {
                double cost;
                int move;
                double aside;
                bool frame;
            };
            std::vector<Try> tries;
            std::map<int, Group> groups;
            const int far_ = static_cast<int>(each * 0.42 / own.step);
            for (int move = -far_; move <= far_; ++move) {
                if (i + move < i0 || i + move > i1) continue;
                const double c = std::abs(move) * own.step + (move < 0 ? 0.1 : 0.0);
                const auto& g = groups[move] = group_at(k, i + move);
                const double w = g.hi - g.lo;
                for (const double x : {0.0, 0.1, -0.1, 0.2, -0.2}) tries.push_back({c + std::fabs(x) * w * 2, move, x * w, false});
                tries.push_back({c + 9, move, 0, true});
            }
            std::stable_sort(tries.begin(), tries.end(), [](const Try& p, const Try& r) { return p.cost < r.cost; });
            Bent best;
            double least = 1e9;
            int where = 0;
            for (const auto& t : tries) {
                if (t.cost >= least) break;
                Bent b;
                double c = t.cost;
                if ((t.frame ? frame(groups[t.move], b, c) : tee(groups[t.move], t.aside, b, c)) && c < least) least = c, best = std::move(b), where = t.move;
            }
            if (least > 1e8) {
                ++told.none;
                continue;
            }
            ++(best.frame ? told.frame : best.feet.size() > 1 ? told.more : told.tee);
            made.push_back(best);
            for (const auto& p : groups[where].parts)
                if (p.deck != k) lies.push_back({p.deck, p.at});
        }
        for (int i = i0; i <= i1; ++i) mine[static_cast<std::size_t>(i)] = 2;
        for (const auto& [o, at] : lies) {
            auto& t = todo[static_cast<std::size_t>(o)];
            const int r = static_cast<int>(std::ceil(each * 0.55 / deck_of(o).step));
            for (const int way : {-1, 1})
                for (int i = at; std::abs(i - at) <= r && i >= 0 && i < static_cast<int>(t.size()) && t[static_cast<std::size_t>(i)]; i += way) t[static_cast<std::size_t>(i)] = 2;
        }
        out.insert(out.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
    }
    if (count) *count = told;
    return out;
}

std::vector<DeckWall> deck_walls(const std::vector<CarriedDeck>& decks, const BentSite& site) {
    std::vector<DeckWall> out;
    for (const auto& e : decks) {
        if (e.kind != Carry::rail) continue; // (a street has its ramps' own walls, a beam is never that low)
        const int n = static_cast<int>(e.at.size());
        const auto side = [&](int i, int s, double& g) { // the deck's edge there, the ground under it
            const auto& q = e.at[static_cast<std::size_t>(i)];
            const V2d p = q.p + right_of(q.d) * (s < 0 ? e.lo + 0.05 : e.hi - 0.05);
            g = site.ground(p);
            return p;
        };
        const auto low = [&](int i) { // it hangs over the ground there, too low for a pier
            const auto& q = e.at[static_cast<std::size_t>(i)];
            const double under = q.z - e.deep;
            if (!q.open || under - site.ground(q.p) > kFree || site.beneath(q.p, q.z).asphalt < 0.3) return false;
            double l = 0, r = 0;
            (void)side(i, -1, l), (void)side(i, 1, r);
            return under - (std::min)(l, r) > -0.1;
        };
        std::vector<char> is;
        for (int i = 0; i < n; ++i) is.push_back(low(i));
        const auto end = [&](int i, int way) { // its brow, where the piers begin
            if (i + way < 0 || i + way >= n || !e.at[static_cast<std::size_t>(i + way)].open || e.at[static_cast<std::size_t>(i + way)].z - e.deep - site.ground(e.at[static_cast<std::size_t>(i + way)].p) <= kFree) return;
            double gl = 0, gr = 0;
            const V2d l = side(i, -1, gl), r = side(i, 1, gr);
            const double z = e.at[static_cast<std::size_t>(i)].z - e.deep + 0.02;
            if (way > 0) out.push_back({r, l, z, z, gr - 0.6, gl - 0.6});
            else out.push_back({l, r, z, z, gl - 0.6, gr - 0.6});
        };
        for (int i = 0; i < n;) {
            if (!is[static_cast<std::size_t>(i)]) {
                ++i;
                continue;
            }
            int j = i;
            while (j + 1 < n && is[static_cast<std::size_t>(j + 1)]) ++j;
            end(i, -1), end(j, 1);
            const int by = (std::max)(1, static_cast<int>(std::lround(4 / e.step)));
            for (int a = i; a < j; a += by) {
                const int b = (std::min)(j, a + by);
                const double za = e.at[static_cast<std::size_t>(a)].z - e.deep + 0.02, zb = e.at[static_cast<std::size_t>(b)].z - e.deep + 0.02;
                for (const int s : {-1, 1}) {
                    double ga = 0, gb = 0;
                    const V2d p = side(a, s, ga), q = side(b, s, gb);
                    if ((std::min)(ga, gb) > (std::max)(za, zb)) continue; // (the ground covers it on that side)
                    if (s < 0) out.push_back({q, p, zb, za, gb - 0.6, ga - 0.6});
                    else out.push_back({p, q, za, zb, ga - 0.6, gb - 0.6});
                }
            }
            i = j + 1;
        }
    }
    return out;
}

// ---- the meshes ----

void concrete_material(o3d::WritableMesh& m) {
    if (!m.materials.empty()) return;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f;
    mt.texture = "f4_hormigon.bmp"; // (4 m of it a side, as on the decks)
    m.materials.push_back(mt);
}

namespace {
using decor::V3;
// p: against the clock, as it is seen. u: where along the picture it begins, m; its height is the world's
void panel(o3d::WritableMesh& m, const V3 (&p)[4], double u = 0) {
    const V3 e{p[2].x - p[0].x, p[2].y - p[0].y, p[2].z - p[0].z}, f{p[3].x - p[1].x, p[3].y - p[1].y, p[3].z - p[1].z};
    V3 n{e.y * f.z - e.z * f.y, e.z * f.x - e.x * f.z, e.x * f.y - e.y * f.x};
    const double l = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (l < 1e-7) return;
    n = {n.x / l, n.y / l, n.z / l};
    const bool flat = std::fabs(n.z) > 0.8;
    const V3 w{p[1].x - p[0].x, p[1].y - p[0].y, flat ? p[1].z - p[0].z : 0.0}; // (on a wall its boards lie level)
    const double long_ = std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);
    const V3 a = long_ > 1e-6 ? V3{w.x / long_, w.y / long_, w.z / long_} : V3{1, 0, 0};
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (const V3& q : p) {
        o3d::Vertex v{};
        v.position[0] = static_cast<float>(q.x), v.position[1] = static_cast<float>(q.y), v.position[2] = static_cast<float>(q.z);
        v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
        const V3 k{q.x - p[0].x, q.y - p[0].y, q.z - p[0].z};
        const double s = k.x * a.x + k.y * a.y + k.z * a.z;
        const double t = flat ? std::sqrt((std::max)(0.0, k.x * k.x + k.y * k.y + k.z * k.z - s * s)) : -q.z;
        v.uv[0] = static_cast<float>((u + s) * 0.25), v.uv[1] = static_cast<float>(t * 0.25);
        m.vertices.push_back(v);
    }
    m.triangles.push_back({at, at + 1, at + 2, 0});
    m.triangles.push_back({at, at + 2, at + 3, 0});
}
} // namespace

void draw_bent(o3d::WritableMesh& m, const Bent& b, const BentMap& to) {
    concrete_material(m);
    const V2d r = right_of(b.d);
    const auto P = [&](double x, double y, double z) { return to(b.p + r * x + b.d * y, z); };
    // a box between two heights: hx and hy half its sides below, kx and ky above
    const auto box = [&](double x, double y, double hx, double hy, double z0, double z1, bool lid) {
        constexpr int k[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
        for (int i = 0; i < 4; ++i) {
            const int *p = k[i], *q = k[(i + 1) % 4];
            panel(m, {P(x + p[0] * hx, y + p[1] * hy, z0), P(x + q[0] * hx, y + q[1] * hy, z0), P(x + q[0] * hx, y + q[1] * hy, z1), P(x + p[0] * hx, y + p[1] * hy, z1)});
        }
        if (lid) panel(m, {P(x - hx, y - hy, z1), P(x + hx, y - hy, z1), P(x + hx, y + hy, z1), P(x - hx, y + hy, z1)});
    };
    const double top = b.top, w0 = (std::max)(b.lo + 0.02, b.feet.front().x - b.feet.front().a - 0.25), w1 = (std::min)(b.hi - 0.02, b.feet.back().x + b.feet.back().a + 0.25);
    // --- its columns, their corners cut, a little thicker below, on a footing that shows
    for (const auto& f : b.feet) {
        const double high = top - b.deep - f.z, more = 0.005 * (std::max)(0.0, high), cut = 0.13;
        const auto corner = [&](int i, double add, double z) {
            const double x = f.a + add, y = f.b + add;
            const double c[8][2] = {{x, -y + cut}, {x, y - cut}, {x - cut, y}, {-x + cut, y}, {-x, y - cut}, {-x, -y + cut}, {-x + cut, -y}, {x - cut, -y}};
            return P(f.x + c[i % 8][0], c[i % 8][1], z);
        };
        for (int i = 0; i < 8; ++i) panel(m, {corner(i, more, f.z1 - 1.0), corner(i + 1, more, f.z1 - 1.0), corner(i + 1, 0, top - b.deep + 0.02), corner(i, 0, top - b.deep + 0.02)}, i % 2 ? 0.2 : 0.0);
        box(f.x, 0, f.a + more + 0.3, f.b + more + 0.3, f.z1 - 1.0, f.z + 0.12, true);
    }
    // --- its head: level above, thinner towards its ends
    const double xs[4] = {b.lo, w0, w1, b.hi}, zs[4] = {top - b.tip, top - b.deep, top - b.deep, top - b.tip}, h = b.along;
    for (int i = 0; i < 3; ++i) {
        if (xs[i + 1] - xs[i] < 0.01) continue;
        const double p = xs[i], q = xs[i + 1];
        panel(m, {P(p, -h, zs[i]), P(q, -h, zs[i + 1]), P(q, -h, top), P(p, -h, top)}, p);
        panel(m, {P(q, h, zs[i + 1]), P(p, h, zs[i]), P(p, h, top), P(q, h, top)}, -q);
        panel(m, {P(p, h, zs[i]), P(q, h, zs[i + 1]), P(q, -h, zs[i + 1]), P(p, -h, zs[i])}, p); // (from below)
    }
    panel(m, {P(b.hi, -h, top - b.tip), P(b.hi, h, top - b.tip), P(b.hi, h, top), P(b.hi, -h, top)});
    panel(m, {P(b.lo, h, top - b.tip), P(b.lo, -h, top - b.tip), P(b.lo, -h, top), P(b.lo, h, top)});
    panel(m, {P(b.lo, -h, top), P(b.hi, -h, top), P(b.hi, h, top), P(b.lo, h, top)});
    // --- what the decks lie on
    for (const auto& s : b.seats) {
        const double w = s.x1 - s.x0, c = (s.x0 + s.x1) / 2, high = s.z - top;
        const double by = high > 0.5 ? 0.5 : 0.3;
        if (s.kind == Carry::beam) {
            box(c, 0, w / 2 + 0.06, (std::min)(h - 0.1, 0.5), top, s.z + 0.03, true);
            continue;
        }
        const int n = s.kind == Carry::rail ? 2 : (std::max)(2, static_cast<int>(std::lround(w / 3.4)));
        for (int i = 0; i < n; ++i) box(c + w * ((i + 0.5) / n - 0.5) * (n == 2 ? 1.1 : 1.0), 0, by, (std::min)(h - 0.1, by + 0.1), top, s.z + 0.03, false);
    }
}

void draw_wall(o3d::WritableMesh& m, const DeckWall& w, const BentMap& to) {
    concrete_material(m);
    panel(m, {to(w.a, w.ga), to(w.b, w.gb), to(w.b, w.zb), to(w.a, w.za)});
}

void draw_rim_post(o3d::WritableMesh& m, V2d p, V2d d, double z, const BentMap& to) {
    concrete_material(m);
    const V2d r = right_of(d);
    constexpr int k[4][2] = {{1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
    const auto at = [&](int i, double h) { return to(p + r * (k[i % 4][0] * 0.17) + d * (k[i % 4][1] * 0.25), h); };
    for (int i = 0; i < 4; ++i) panel(m, {at(i, z - 0.32), at(i + 1, z - 0.32), at(i + 1, z + 1.2), at(i, z + 1.2)});
    panel(m, {at(3, z + 1.2), at(0, z + 1.2), at(1, z + 1.2), at(2, z + 1.2)});
}

} // namespace omsi::routegen
