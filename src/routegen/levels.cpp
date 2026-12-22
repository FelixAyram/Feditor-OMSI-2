// Heights of the street network where streets pass over each other: bridges and viaducts rise with their ramps,
// underpasses sink, and what lies between two banks runs straight from one to the other (graph.hpp).
#include "routegen/graph.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace omsi::routegen {
namespace {

constexpr double kClear = 6.0;  // from the lower road's surface to the upper one's: 5 m free and the deck
constexpr double kStep = 10.0;  // a height every so many metres

double line_len(const std::vector<V2d>& p) {
    double l = 0;
    for (std::size_t i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}
V2d point_at(const std::vector<V2d>& p, double s) {
    for (std::size_t i = 1; i < p.size(); ++i) {
        const double l = len(p[i] - p[i - 1]);
        if (s <= l || i + 1 == p.size()) return p[i - 1] + (p[i] - p[i - 1]) * (l > 0 ? (std::min)(1.0, s / l) : 0.0);
        s -= l;
    }
    return p.back();
}

struct Seg {
    int e; // edge, or -1 - rail
    V2d a, b;
    double s;
};
struct Over { // the edge `up` passes over `low` (-1: a railway)
    int up, low;
    double su, sl;
};

} // namespace

double Edge::base_at(double s, const std::function<double(V2d)>& ground) const {
    if (!span) return ground(point_at(pts, s));
    const double L = line_len(pts);
    return base_a + (base_b - base_a) * (L > 0 ? (std::clamp)(s / L, 0.0, 1.0) : 0.0);
}
double Edge::lift_at(double s) const {
    if (lift.size() < 2) return 0;
    const double L = line_len(pts), x = (std::clamp)(s / (std::max)(L, 1e-6), 0.0, 1.0) * static_cast<double>(lift.size() - 1);
    const auto i = (std::min)(static_cast<std::size_t>(x), lift.size() - 2);
    return lift[i] + (lift[i + 1] - lift[i]) * (x - static_cast<double>(i));
}

void solve_levels(Network& n, const std::function<double(V2d)>& ground, const std::vector<std::vector<V2d>>& rails) {
    const int E = static_cast<int>(n.edges.size()), C = static_cast<int>(n.clusters.size());
    // ---- who passes over whom ----
    std::map<std::pair<int, int>, std::vector<Seg>> grid;
    const double cs = 60;
    auto lay = [&](int id, const std::vector<V2d>& p) {
        double s = 0;
        for (std::size_t i = 1; i < p.size(); ++i) {
            const Seg g{id, p[i - 1], p[i], s};
            const int x0 = static_cast<int>(std::floor((std::min)(g.a.x, g.b.x) / cs)), x1 = static_cast<int>(std::floor((std::max)(g.a.x, g.b.x) / cs));
            const int y0 = static_cast<int>(std::floor((std::min)(g.a.y, g.b.y) / cs)), y1 = static_cast<int>(std::floor((std::max)(g.a.y, g.b.y) / cs));
            for (int x = x0; x <= x1; ++x)
                for (int y = y0; y <= y1; ++y) grid[{x, y}].push_back(g);
            s += len(g.b - g.a);
        }
    };
    bool any = false;
    for (int i = 0; i < E; ++i) {
        const auto& e = n.edges[static_cast<std::size_t>(i)];
        any |= e.layer != 0;
        if (!e.inner) lay(i, e.pts);
    }
    if (!any) return;
    for (std::size_t i = 0; i < rails.size(); ++i) lay(-1 - static_cast<int>(i), rails[i]);
    std::vector<Over> overs;
    std::set<std::tuple<int, int, int>> seen;
    for (const auto& [c, v] : grid)
        for (std::size_t i = 0; i < v.size(); ++i)
            for (std::size_t j = i + 1; j < v.size(); ++j) {
                const Seg &a = v[i], &b = v[j];
                if (a.e == b.e || (a.e < 0 && b.e < 0)) continue;
                const int la = a.e < 0 ? 0 : n.edges[static_cast<std::size_t>(a.e)].layer, lb = b.e < 0 ? 0 : n.edges[static_cast<std::size_t>(b.e)].layer;
                if (la == lb) continue;
                const V2d da = a.b - a.a, db = b.b - b.a, w = b.a - a.a;
                const double den = cross(da, db);
                if (std::fabs(den) < 1e-9) continue;
                const double t = cross(w, db) / den, u = cross(w, da) / den;
                if (t < 0 || t > 1 || u < 0 || u > 1) continue;
                Over o{a.e, b.e, a.s + t * len(da), b.s + u * len(db)};
                if (la < lb) std::swap(o.up, o.low), std::swap(o.su, o.sl);
                if (o.up < 0) continue; // (a railway bridge: the street stays where it is)
                if (seen.insert({o.up, o.low, static_cast<int>(o.su / 5)}).second) overs.push_back(o);
            }

    // ---- the ground a bridge starts from: straight between its two ends, whatever is under it ----
    std::vector<double> zb(static_cast<std::size_t>(C));
    std::vector<char> hangs(static_cast<std::size_t>(C), 0); // only bridges meet there
    for (int c = 0; c < C; ++c) {
        zb[static_cast<std::size_t>(c)] = ground(n.clusters[static_cast<std::size_t>(c)].c);
        const auto& es = n.clusters[static_cast<std::size_t>(c)].edges;
        hangs[static_cast<std::size_t>(c)] = es.size() >= 2;
        for (const int e : es)
            if (!n.edges[static_cast<std::size_t>(e)].bridge) hangs[static_cast<std::size_t>(c)] = 0;
    }
    for (int it = 0; it < 300; ++it)
        for (int c = 0; c < C; ++c) {
            if (!hangs[static_cast<std::size_t>(c)]) continue;
            double s = 0, w = 0;
            for (const int ei : n.clusters[static_cast<std::size_t>(c)].edges) {
                const auto& e = n.edges[static_cast<std::size_t>(ei)];
                const int o = e.a == c ? e.b : e.a;
                const double k = 1.0 / (std::max)(1.0, e.length);
                s += k * zb[static_cast<std::size_t>(o)];
                w += k;
            }
            if (w > 0) zb[static_cast<std::size_t>(c)] = s / w;
        }
    for (auto& e : n.edges)
        if (e.bridge && !e.inner && e.a >= 0 && e.b >= 0) {
            e.span = true;
            e.base_a = zb[static_cast<std::size_t>(e.a)];
            e.base_b = zb[static_cast<std::size_t>(e.b)];
        }

    // ---- heights as a graph: the crossings, and every street's points between them ----
    std::vector<int> first(static_cast<std::size_t>(E), -1), cnt(static_cast<std::size_t>(E), 0);
    int N = C;
    for (int i = 0; i < E; ++i) {
        auto& e = n.edges[static_cast<std::size_t>(i)];
        if (e.inner) continue;
        const int k = (std::max)(1, static_cast<int>(std::ceil(line_len(e.pts) / kStep)));
        cnt[static_cast<std::size_t>(i)] = k;
        first[static_cast<std::size_t>(i)] = N;
        N += k - 1;
    }
    auto id_of = [&](int e, int k) {
        const auto& ed = n.edges[static_cast<std::size_t>(e)];
        return k <= 0 ? ed.a : k >= cnt[static_cast<std::size_t>(e)] ? ed.b : first[static_cast<std::size_t>(e)] + k - 1;
    };
    struct Link {
        int to;
        double fall;
    };
    std::vector<std::vector<Link>> adj(static_cast<std::size_t>(N));
    for (int i = 0; i < E; ++i) {
        const auto& e = n.edges[static_cast<std::size_t>(i)];
        if (e.inner) continue;
        const int k = cnt[static_cast<std::size_t>(i)];
        const double d = line_len(e.pts) / k, f = d * (e.cls.rank >= 3 ? 0.05 : 0.065);
        for (int j = 0; j < k; ++j) {
            const int a = id_of(i, j), b = id_of(i, j + 1);
            adj[static_cast<std::size_t>(a)].push_back({b, f});
            adj[static_cast<std::size_t>(b)].push_back({a, f});
        }
    }
    auto spread = [&](std::vector<double>& v) { // every point at least its neighbour's height less the slope between
        std::priority_queue<std::pair<double, int>> q;
        for (int i = 0; i < N; ++i)
            if (v[static_cast<std::size_t>(i)] > 0) q.push({v[static_cast<std::size_t>(i)], i});
        while (!q.empty()) {
            const auto [z, i] = q.top();
            q.pop();
            if (z < v[static_cast<std::size_t>(i)]) continue;
            for (const auto& l : adj[static_cast<std::size_t>(i)])
                if (const double w = z - l.fall; w > v[static_cast<std::size_t>(l.to)] + 1e-6) v[static_cast<std::size_t>(l.to)] = w, q.push({w, l.to});
        }
    };
    auto index_at = [&](int e, double s) {
        const double L = line_len(n.edges[static_cast<std::size_t>(e)].pts);
        return static_cast<int>(std::lround(s / (std::max)(L, 1e-6) * cnt[static_cast<std::size_t>(e)]));
    };
    auto fill = [&](const std::vector<double>& v) {
        for (int i = 0; i < E; ++i) {
            auto& e = n.edges[static_cast<std::size_t>(i)];
            if (e.inner) continue;
            e.lift.clear();
            for (int k = 0; k <= cnt[static_cast<std::size_t>(i)]; ++k) e.lift.push_back(v[static_cast<std::size_t>(id_of(i, k))]);
        }
    };
    // underpasses: sunk under a street that stays on the ground
    std::vector<double> down(static_cast<std::size_t>(N), 0.0), keep(static_cast<std::size_t>(N), 0.0);
    for (const auto& o : overs) {
        if (o.low < 0) continue;
        auto &u = n.edges[static_cast<std::size_t>(o.up)], &l = n.edges[static_cast<std::size_t>(o.low)];
        if (l.layer >= 0 || u.layer > 0) continue;
        const int k = index_at(o.low, o.sl);
        for (int j = k - 1; j <= k + 1; ++j)
            if (j > 0 && j < cnt[static_cast<std::size_t>(o.low)]) down[static_cast<std::size_t>(id_of(o.low, j))] = kClear;
        if (cnt[static_cast<std::size_t>(o.low)] < 2) continue;
        u.over.push_back({o.su, l.cls.half() + 9.0});
        l.under.push_back({o.sl, u.cls.half() + 2.0});
    }
    spread(down);
    // bridges, from the lowest layer up (three rounds: one over another over another)
    std::vector<double> up(static_cast<std::size_t>(N), 0.0), v(static_cast<std::size_t>(N), 0.0);
    // viaducts: bridges that follow each other share one height between their first and last crossing
    std::vector<char> joined_a(static_cast<std::size_t>(E), 0), joined_b(static_cast<std::size_t>(E), 0);
    std::vector<int> chain(static_cast<std::size_t>(E));
    for (int i = 0; i < E; ++i) chain[static_cast<std::size_t>(i)] = i;
    auto root = [&](int i) {
        while (chain[static_cast<std::size_t>(i)] != i) i = chain[static_cast<std::size_t>(i)];
        return i;
    };
    for (int c = 0; c < C; ++c) {
        std::vector<int> br;
        for (const int e : n.clusters[static_cast<std::size_t>(c)].edges)
            if (n.edges[static_cast<std::size_t>(e)].bridge && n.edges[static_cast<std::size_t>(e)].layer > 0) br.push_back(e);
        if (br.size() < 2) continue;
        for (const int e : br) {
            chain[static_cast<std::size_t>(root(e))] = root(br[0]);
            (n.edges[static_cast<std::size_t>(e)].a == c ? joined_a : joined_b)[static_cast<std::size_t>(e)] = 1;
        }
    }
    std::set<int> carries;
    for (const auto& o : overs)
        if (n.edges[static_cast<std::size_t>(o.up)].layer > 0) carries.insert(root(o.up));
    for (int round = 0; round < 3; ++round) {
        std::fill(up.begin(), up.end(), 0.0);
        std::map<int, std::vector<std::pair<int, double>>> marks;
        for (const auto& o : overs) {
            const auto& u = n.edges[static_cast<std::size_t>(o.up)];
            if (u.layer <= 0) continue;
            const V2d p = point_at(u.pts, o.su);
            double low = ground(p) + 0.5; // (a railway: its wires need the half metre more)
            if (o.low >= 0) {
                const auto& l = n.edges[static_cast<std::size_t>(o.low)];
                low = l.base_at(o.sl, ground) + l.lift_at(o.sl);
            }
            const double need = low + kClear - u.base_at(o.su, ground);
            if (need > 0.3) marks[o.up].push_back({index_at(o.up, o.su), need});
        }
        for (int i = 0; i < E; ++i) {
            const auto& e = n.edges[static_cast<std::size_t>(i)];
            if (!e.bridge || e.inner || e.layer <= 0 || !carries.count(root(i))) continue;
            auto& m = marks[i];
            const auto high = [&](double s) { return (std::max)(0.0, ground(point_at(e.pts, s)) + kClear - e.base_at(s, ground)); };
            const double L = line_len(e.pts);
            if (joined_a[static_cast<std::size_t>(i)] && (!m.empty() || joined_b[static_cast<std::size_t>(i)])) m.push_back({0, high(0)});
            if (joined_b[static_cast<std::size_t>(i)] && (!m.empty() || joined_a[static_cast<std::size_t>(i)])) m.push_back({cnt[static_cast<std::size_t>(i)], high(L)});
        }
        for (auto& [e, m] : marks) {
            std::sort(m.begin(), m.end());
            auto set = [&](int k, double z) {
                double& q = up[static_cast<std::size_t>(id_of(e, k))];
                q = (std::max)(q, z);
            };
            for (std::size_t i = 0; i < m.size(); ++i) {
                set(m[i].first, m[i].second);
                // a level deck a little to each side of what it passes over
                set((std::min)(m[i].first + 1, cnt[static_cast<std::size_t>(e)]), m[i].second);
                set((std::max)(m[i].first - 1, 0), m[i].second);
                if (i + 1 < m.size())
                    for (int k = m[i].first + 1; k < m[i + 1].first; ++k)
                        set(k, m[i].second + (m[i + 1].second - m[i].second) * (k - m[i].first) / (m[i + 1].first - m[i].first));
            }
        }
        spread(up);
        // what is passed over stays down, and what leads to it comes down in time (steeper than a ramp is built: only
        // where there is no other way)
        std::vector<double> cap(static_cast<std::size_t>(N), 1e9);
        std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> q;
        for (const auto& o : overs) {
            if (o.low < 0 || n.edges[static_cast<std::size_t>(o.low)].layer > 0) continue;
            const int id = id_of(o.low, index_at(o.low, o.sl));
            cap[static_cast<std::size_t>(id)] = 0;
            q.push({0, id});
        }
        while (!q.empty()) {
            const auto [z, i] = q.top();
            q.pop();
            if (z > cap[static_cast<std::size_t>(i)]) continue;
            for (const auto& l : adj[static_cast<std::size_t>(i)])
                if (const double w = z + l.fall * 1.9; w < cap[static_cast<std::size_t>(l.to)] - 1e-6) cap[static_cast<std::size_t>(l.to)] = w, q.push({w, l.to});
        }
        for (int i = 0; i < N; ++i) {
            const auto k = static_cast<std::size_t>(i);
            v[k] = (std::min)(up[k], cap[k]) - (up[k] > 0.05 ? 0.0 : down[k]);
        }
        fill(v);
    }
    for (int c = 0; c < C; ++c) n.clusters[static_cast<std::size_t>(c)].lift = v[static_cast<std::size_t>(c)];
}

} // namespace omsi::routegen
