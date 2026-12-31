// Heights of the street network where streets pass over each other: bridges and viaducts rise with their ramps,
// underpasses sink, and what lies between two banks runs straight from one to the other; and the profile every street
// has on the ground (graph.hpp).
#include "routegen/graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <utility>

namespace omsi::routegen {
namespace {

constexpr double kClear = 6.0;  // from the lower road's surface to the upper one's: 5 m free and the deck
constexpr double kTrack = 2.7;  // half of a track's deck
constexpr double kUnderRail = 5.0; // from the street's surface up to a track's: 3.9 m free and its deck
constexpr double kRoofed = 6.3; // from a tunnel's surface up to the ground over it: 5.4 m free and its roof
constexpr double kLeast = 4.7;  // and never less than that, however steep it gets: 3.8 m free
constexpr double kSpare = 0.15; // (what a laid spline may stray from the heights worked out here)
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
using Over = Pass;

} // namespace

double Edge::base_at(double s, const std::function<double(V2d)>& ground) const {
    if (grade.size() >= 2) {
        const double x = (std::clamp)(s / (std::max)(line_len(pts), 1e-6), 0.0, 1.0) * static_cast<double>(grade.size() - 1);
        const auto i = (std::min)(static_cast<std::size_t>(x), grade.size() - 2);
        return grade[i] + (grade[i + 1] - grade[i]) * (x - static_cast<double>(i));
    }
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

bool Edge::drops(double s0, double s1) const {
    if (drop.size() < 2) return false;
    const double k = static_cast<double>(drop.size() - 1) / (std::max)(line_len(pts), 1e-6);
    const int from = (std::max)(0, static_cast<int>(std::floor(s0 * k))), to = (std::min)(static_cast<int>(drop.size()) - 1, static_cast<int>(std::ceil(s1 * k)));
    for (int i = from; i <= to; ++i)
        if (drop[static_cast<std::size_t>(i)]) return true;
    return false;
}

// ---- the streets' own profile: what the ground gives, as a road is built on it ----
namespace {

double steepest(const RoadClass& c) { return c.rank >= 3 ? 0.06 : c.rank == 2 ? 0.07 : c.rank == 1 ? 0.09 : 0.12; }
struct Plane {
    V2d c, g; // z at c, rising by g
    double z = 0;
    [[nodiscard]] double at(V2d p) const { return z + dot(g, p - c); }
};
Plane plane_of(const std::vector<std::size_t>& in, const std::vector<V2d>& p, const std::vector<double>& z) {
    Plane o;
    const double w = static_cast<double>(in.size());
    for (const auto i : in) o.c = o.c + p[i] * (1 / w), o.z += z[i] / w;
    double xx = 4 * w, yy = 4 * w, xy = 0, xz = 0, yz = 0; // (streets that leave it all one way say nothing of the other)
    for (const auto i : in) {
        const V2d d = p[i] - o.c;
        const double dz = z[i] - o.z;
        xx += d.x * d.x, yy += d.y * d.y, xy += d.x * d.y, xz += d.x * dz, yz += d.y * dz;
    }
    const double det = xx * yy - xy * xy;
    o.g = {(xz * yy - yz * xy) / det, (yz * xx - xz * xy) / det};
    return o;
}
constexpr double kOff = 15.0; // a street leaves the ground it was given by so much at most (a cutting or a bank on a hillside)
constexpr double kBeside = 12.0; // carriageways with no more than this between them are at one height

// Every street gets a line of heights (Edge::grade) that is smooth along it, no steeper than its kind is built, flat
// across every crossing (all its mouths on one plane) and level with the carriageway beside it: all of it one problem of
// least squares, in it the crossings' planes instead of the heights of their mouths. Put right little by little, one rule
// after the other, a hillside never came to rest: streets of 50 % and a kink every few metres. Where streets pass over
// each other the heights come no closer than worked out above.
void solve_grade(Network& n, const std::function<double(V2d)>& ground) {
    const std::size_t E = n.edges.size();
    struct Line {
        int at = -1, k = 0; // its first node, its steps
        double len = 0;
    };
    std::vector<Line> ln(E);
    std::vector<double> want, h, lift;
    std::vector<double> lo, hi; // as far as each may go
    std::vector<V2d> at;
    for (std::size_t i = 0; i < E; ++i) {
        const auto& e = n.edges[i];
        if (e.inner || e.pts.size() < 2) continue;
        auto& l = ln[i];
        l.len = line_len(e.pts);
        l.k = (std::max)(2, static_cast<int>(std::ceil(l.len / (l.len < 40 ? 2.5 : 5.0))));
        l.at = static_cast<int>(want.size());
        for (int k = 0; k <= l.k; ++k) {
            const double s = l.len * k / l.k;
            at.push_back(point_at(e.pts, s));
            lift.push_back(e.lift_at(s));
            want.push_back(e.base_at(s, ground) + lift.back());
        }
    }
    h = want;
    for (const double z : want) lo.push_back(z - kOff), hi.push_back(z + kOff);
    // (a tunnel through a hill goes deeper than a street is cut into one: over the top the way down to the bridge after it
    // was three times as steep as a motorway may be)
    for (std::size_t i = 0; i < E; ++i)
        if (n.edges[i].tunnel && ln[i].at >= 0)
            for (int k = 0; k <= ln[i].k; ++k) lo[static_cast<std::size_t>(ln[i].at + k)] -= kOff * 3;
    // (what passes over another street may go up from there, never down, and the other one down only)
    const auto hold = [&](int e, double s, double half, std::vector<double>& to) {
        const auto& l = ln[static_cast<std::size_t>(e)];
        if (l.at < 0) return;
        for (int k = 0; k <= l.k; ++k)
            if (std::fabs(l.len * k / l.k - s) <= half + 5.0) to[static_cast<std::size_t>(l.at + k)] = want[static_cast<std::size_t>(l.at + k)];
    };
    for (const auto& o : n.passes) {
        hold(o.up, o.su, o.wu, lo);
        if (o.low >= 0) hold(o.low, o.sl, o.wl, hi);
    }
    for (std::size_t i = 0; i < E; ++i)
        for (const double s : n.edges[i].rail_over) hold(static_cast<int>(i), s, kTrack, hi);
    // the streets beside each other
    struct Pair {
        std::size_t a, b0, b1;
        double w, most; // b: between b0 and b1; how much they may differ
        bool one = false; // the two halves of one road: a kerb between them shows
    };
    std::vector<Pair> pairs, close; // (close: whatever their heights, for the walls)
    {
        constexpr double cs = 30;
        std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> grid; // (edge, step)
        const auto cell = [&](double v) { return static_cast<int>(std::floor(v / cs)); };
        for (std::size_t i = 0; i < E; ++i)
            for (int k = 0; k < ln[i].k && ln[i].at >= 0; ++k) {
                const V2d a = at[static_cast<std::size_t>(ln[i].at + k)], b = at[static_cast<std::size_t>(ln[i].at + k + 1)];
                grid[{cell((a.x + b.x) * 0.5), cell((a.y + b.y) * 0.5)}].push_back({static_cast<int>(i), k});
            }
        for (std::size_t i = 0; i < E; ++i) {
            const auto& e = n.edges[i];
            if (ln[i].at < 0) continue;
            for (int k = 0; k <= ln[i].k; ++k) {
                const auto a = static_cast<std::size_t>(ln[i].at + k);
                const V2d p = at[a], d = norm(at[static_cast<std::size_t>(ln[i].at + (std::min)(k + 1, ln[i].k))] - at[static_cast<std::size_t>(ln[i].at + (std::max)(k - 1, 0))]);
                struct Hit {
                    double g = 1e9, t = 0;
                    int k = 0;
                };
                std::map<int, Hit> hit;
                for (int x = cell(p.x) - 2; x <= cell(p.x) + 2; ++x)
                    for (int y = cell(p.y) - 2; y <= cell(p.y) + 2; ++y) {
                        const auto it = grid.find({x, y});
                        if (it == grid.end()) continue;
                        for (const auto& [j, q] : it->second) {
                            if (j == static_cast<int>(i)) continue;
                            double t = 0;
                            const auto b = static_cast<std::size_t>(ln[static_cast<std::size_t>(j)].at + q);
                            const double g = seg_dist(p, at[b], at[b + 1], &t);
                            if (auto& o = hit[j]; g < o.g) o = {g, t, q};
                        }
                    }
                for (const auto& [j, o] : hit) {
                    const auto& f = n.edges[static_cast<std::size_t>(j)];
                    const double gap = o.g - e.cls.road_half() - f.cls.road_half();
                    if (gap > kBeside) continue;
                    const auto b = static_cast<std::size_t>(ln[static_cast<std::size_t>(j)].at + o.k);
                    const V2d u = norm(at[b + 1] - at[b]), q = at[b] + (at[b + 1] - at[b]) * o.t;
                    if (std::fabs(dot(d, u)) < 0.85 || std::fabs(dot(p - q, u)) > 3.0) continue; // (across it, or past its end)
                    Pair r{a, b, b + 1, o.t, 0};
                    if (e.bridge || f.bridge || e.tunnel || f.tunnel) continue;
                    if (gap < 6.0) close.push_back(r);
                    if (static_cast<int>(i) > j || e.layer != f.layer || std::fabs(lift[a] - lift[b] * (1 - o.t) - lift[b + 1] * o.t) > 1.5) continue; // (a ramp and the street at its foot)
                    const bool one = e.cls.bus_lane || f.cls.bus_lane || (e.oneway && f.oneway && e.name == f.name && !e.name.empty());
                    r.most = 0.03 + (std::max)(0.0, gap) * (one ? 0.01 : 0.04), r.one = one || gap < 0; // (one on the other's asphalt: any step shows)
                    pairs.push_back(r);
                }
            }
        }
    }
    // the crossings: every node from a mouth inwards, and a little of the street before it
    struct Plate {
        std::vector<std::size_t> in;
        double tilt = 0.06;
    };
    std::vector<Plate> plates(n.clusters.size());
    for (std::size_t c = 0; c < plates.size(); ++c) plates[c].tilt = n.clusters[c].round ? 0.03 : 0.06;
    for (std::size_t i = 0; i < E; ++i) {
        const auto& e = n.edges[i];
        const auto& l = ln[i];
        if (l.at < 0) continue;
        const double mid = (e.cut_a + l.len - e.cut_b) * 0.5;
        for (int k = 0; k <= l.k; ++k) {
            const double s = l.len * k / l.k;
            const bool to_a = s <= mid;
            const int c = to_a ? e.a : e.b;
            if (c >= 0 && (to_a ? s - e.cut_a : l.len - e.cut_b - s) < 10.0) plates[static_cast<std::size_t>(c)].in.push_back(static_cast<std::size_t>(l.at + k));
        }
    }
    std::erase_if(plates, [](const Plate& p) { return p.in.size() < 3; });
    for (auto& p : plates) { // (on a hillside a crossing leans with the hill)
        const Plane q = plane_of(p.in, at, want);
        p.tilt = (std::max)(p.tilt, (std::min)(p.tilt + 0.04, len(q.g) * 0.85));
    }
    // ---- the unknowns: every crossing's plane (its height, its two slopes times its reach), the other points' heights ----
    struct In { // the height of a point: the sum of its (up to three) unknowns times these
        int n = 0;
        std::array<int, 3> at{};
        std::array<double, 3> k{};
    };
    struct Flat {
        int at = 0; // its first unknown
        double reach = 1, tilt = 0.06, points = 0;
    };
    const std::size_t N = want.size();
    std::vector<In> in(N);
    std::vector<Flat> flats;
    std::vector<double> x;
    for (const auto& p : plates) {
        Flat f;
        f.at = static_cast<int>(x.size()), f.tilt = p.tilt, f.points = static_cast<double>(p.in.size());
        V2d c;
        double z = 0;
        for (const auto i : p.in) c = c + at[i] * (1 / f.points), z += want[i] / f.points;
        for (const auto i : p.in) f.reach = (std::max)(f.reach, len(at[i] - c));
        for (const auto i : p.in) in[i] = {3, {f.at, f.at + 1, f.at + 2}, {1.0, (at[i].x - c.x) / f.reach, (at[i].y - c.y) / f.reach}};
        x.insert(x.end(), {z, 0.0, 0.0});
        flats.push_back(f);
    }
    struct Run { // the free points of a street: unknowns one after another
        int from = 0, n = 0;
    };
    std::vector<Run> own;
    std::vector<double> metres(N, 1.0); // of street each point stands for
    for (std::size_t i = 0; i < E; ++i) {
        const auto& l = ln[i];
        if (l.at < 0) continue;
        Run r{static_cast<int>(x.size()), 0};
        for (int k = 0; k <= l.k; ++k) {
            const auto q = static_cast<std::size_t>(l.at + k);
            metres[q] = (std::max)(l.len / l.k, 0.05);
            if (in[q].n) continue;
            in[q] = {1, {static_cast<int>(x.size()), 0, 0}, {1.0, 0.0, 0.0}};
            x.push_back(want[q]), ++r.n;
        }
        if (r.n) own.push_back(r);
    }
    // ---- what is asked: w * (the sum of k * height of those points - to)^2, all of it as small as can be ----
    struct Ask {
        std::array<std::size_t, 3> p{};
        std::array<double, 3> k{};
        double w = 0, to = 0;
    };
    constexpr double kBend = 3e5, kSteep = 2e5, kLevel = 1e3, kNear = 30, kFar = 100, kHeld = 1e4; // (to be on the ground: 1)
    std::vector<Ask> asks;
    std::vector<double> firm(N, 1.0); // (a tunnel has the hill over it, not under it: its slope counts, not the hill's top)
    for (std::size_t i = 0; i < E; ++i)
        if (n.edges[i].tunnel && ln[i].at >= 0) std::fill_n(firm.begin() + ln[i].at, ln[i].k + 1, 0.12);
    for (std::size_t q = 0; q < N; ++q) asks.push_back({{q, q, q}, {1.0, 0.0, 0.0}, metres[q] * firm[q], want[q]});
    for (std::size_t i = 0; i < E; ++i)
        for (int k = 1; k < ln[i].k && ln[i].at >= 0; ++k) {
            const auto q = static_cast<std::size_t>(ln[i].at + k);
            const double d = metres[q], c = 1 / (d * d);
            asks.push_back({{q - 1, q, q + 1}, {c, -2 * c, c}, kBend * d, 0.0});
        }
    const std::size_t always = asks.size();
    const auto heights = [&](const std::vector<double>& v, std::vector<double>& out) {
        out.resize(N);
        for (std::size_t q = 0; q < N; ++q) {
            double z = 0;
            for (int j = 0; j < in[q].n; ++j) z += in[q].k[static_cast<std::size_t>(j)] * v[static_cast<std::size_t>(in[q].at[static_cast<std::size_t>(j)])];
            out[q] = z;
        }
    };
    const std::size_t X = x.size(), F = flats.size();
    std::vector<double> hp(N), back(N), tilt_w(F, 0.0), rhs(X), res(X), dir(X), z(X), adir(X);
    const auto gather = [&](std::vector<double>& out) { // back (one number a point) -> the unknowns
        std::fill(out.begin(), out.end(), 0.0);
        for (std::size_t q = 0; q < N; ++q)
            for (int j = 0; j < in[q].n; ++j) out[static_cast<std::size_t>(in[q].at[static_cast<std::size_t>(j)])] += in[q].k[static_cast<std::size_t>(j)] * back[q];
    };
    const auto apply = [&](const std::vector<double>& v, std::vector<double>& out) {
        heights(v, hp);
        std::fill(back.begin(), back.end(), 0.0);
        for (const auto& a : asks) {
            const double r = a.w * (a.k[0] * hp[a.p[0]] + a.k[1] * hp[a.p[1]] + a.k[2] * hp[a.p[2]]);
            for (std::size_t j = 0; j < 3; ++j) back[a.p[j]] += a.k[j] * r;
        }
        gather(out);
        for (std::size_t f = 0; f < F; ++f)
            for (std::size_t j = 1; j < 3; ++j) {
                const auto q = static_cast<std::size_t>(flats[f].at) + j;
                out[q] += (0.05 * flats[f].points + tilt_w[f]) * v[q]; // (streets that leave it all one way say nothing of the other)
            }
    };
    // Solved with each street and each crossing by itself as the first guess of the whole: a street's own part is a band two
    // wide (L D L'), a crossing's three by three.
    std::vector<std::array<double, 3>> band(X); // d, and what couples it to the next one and the one after
    std::vector<std::array<double, 6>> block(F);
    std::vector<int> flat_of(X, -1), run_of(X, -1);
    for (std::size_t f = 0; f < F; ++f)
        for (int j = 0; j < 3; ++j) flat_of[static_cast<std::size_t>(flats[f].at + j)] = static_cast<int>(f);
    for (std::size_t r = 0; r < own.size(); ++r)
        for (int j = 0; j < own[r].n; ++j) run_of[static_cast<std::size_t>(own[r].from + j)] = static_cast<int>(r);
    constexpr std::size_t kAt[3][3] = {{0, 1, 2}, {1, 3, 4}, {2, 4, 5}};
    const auto prepare = [&] {
        for (auto& b : band) b = {};
        for (auto& b : block) b = {};
        for (const auto& a : asks) {
            std::array<std::pair<int, double>, 9> c;
            std::size_t n = 0;
            for (std::size_t j = 0; j < 3; ++j) {
                if (a.k[j] == 0) continue;
                const In& i = in[a.p[j]];
                for (int q = 0; q < i.n; ++q) c[n++] = {i.at[static_cast<std::size_t>(q)], i.k[static_cast<std::size_t>(q)] * a.k[j]};
            }
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t j = 0; j < n; ++j) {
                    const int p = c[i].first, q = c[j].first;
                    if (q < p) continue;
                    const double v = a.w * c[i].second * c[j].second;
                    const auto up = static_cast<std::size_t>(p);
                    if (const int f = flat_of[up]; f >= 0) {
                        if (flat_of[static_cast<std::size_t>(q)] == f) block[static_cast<std::size_t>(f)][kAt[p - flats[static_cast<std::size_t>(f)].at][q - flats[static_cast<std::size_t>(f)].at]] += v;
                    } else if (q - p < 3 && run_of[static_cast<std::size_t>(q)] == run_of[up]) band[up][static_cast<std::size_t>(q - p)] += v;
                }
        }
        for (std::size_t f = 0; f < F; ++f) {
            auto& b = block[f];
            b[3] += 0.05 * flats[f].points + tilt_w[f], b[5] += 0.05 * flats[f].points + tilt_w[f];
            // (b becomes its inverse)
            const double A = b[3] * b[5] - b[4] * b[4], B = b[2] * b[4] - b[1] * b[5], C = b[1] * b[4] - b[2] * b[3];
            const double det = b[0] * A + b[1] * B + b[2] * C;
            b = {A / det, B / det, C / det, (b[0] * b[5] - b[2] * b[2]) / det, (b[1] * b[2] - b[0] * b[4]) / det, (b[0] * b[3] - b[1] * b[1]) / det};
        }
        for (const auto& r : own)
            for (int j = 0; j < r.n; ++j) {
                const auto q = static_cast<std::size_t>(r.from + j);
                auto& b = band[q];
                if (j > 0) b[0] -= band[q - 1][1] * band[q - 1][1] * band[q - 1][0], b[1] -= j + 1 < r.n ? band[q - 1][1] * band[q - 1][2] * band[q - 1][0] : 0.0;
                if (j > 1) b[0] -= band[q - 2][2] * band[q - 2][2] * band[q - 2][0];
                b[1] /= b[0], b[2] /= b[0];
            }
    };
    const auto guess = [&](const std::vector<double>& r, std::vector<double>& out) {
        for (std::size_t f = 0; f < F; ++f) {
            const auto q = static_cast<std::size_t>(flats[f].at);
            const auto& b = block[f];
            out[q] = b[0] * r[q] + b[1] * r[q + 1] + b[2] * r[q + 2];
            out[q + 1] = b[1] * r[q] + b[3] * r[q + 1] + b[4] * r[q + 2];
            out[q + 2] = b[2] * r[q] + b[4] * r[q + 1] + b[5] * r[q + 2];
        }
        for (const auto& u : own) {
            for (int j = 0; j < u.n; ++j) {
                const auto q = static_cast<std::size_t>(u.from + j);
                out[q] = r[q] - (j > 0 ? band[q - 1][1] * out[q - 1] : 0.0) - (j > 1 ? band[q - 2][2] * out[q - 2] : 0.0);
            }
            for (int j = u.n; j-- > 0;) {
                const auto q = static_cast<std::size_t>(u.from + j);
                out[q] = out[q] / band[q][0] - (j + 1 < u.n ? band[q][1] * out[q + 1] : 0.0) - (j + 2 < u.n ? band[q][2] * out[q + 2] : 0.0);
            }
        }
    };
    const auto times = [](const std::vector<double>& a, const std::vector<double>& b) {
        double s = 0;
        for (std::size_t i = 0; i < a.size(); ++i) s += a[i] * b[i];
        return s;
    };
    constexpr int kRounds = 14, kSteps = 60;
    std::vector<double> tilt_to(X, 0.0), was;
    for (int it = 0; it < kRounds && X > 0; ++it) {
        // what goes past what it may, as things stand, is asked to come back to there
        was = h;
        heights(x, h);
        double moved = 0;
        for (std::size_t q = 0; q < N; ++q) moved = (std::max)(moved, std::fabs(h[q] - was[q]));
        if (it > 1 && moved < 0.003) break;
        asks.resize(always);
        std::fill(tilt_w.begin(), tilt_w.end(), 0.0);
        std::fill(tilt_to.begin(), tilt_to.end(), 0.0);
        if (it > 0) {
            for (std::size_t i = 0; i < E; ++i) {
                const auto& l = ln[i];
                if (l.at < 0) continue;
                const double most = steepest(n.edges[i].cls);
                for (int k = 0; k < l.k; ++k) {
                    const auto q = static_cast<std::size_t>(l.at + k);
                    const double d = metres[q], g = (h[q + 1] - h[q]) / d;
                    if (std::fabs(g) > most) asks.push_back({{q, q + 1, q}, {-1 / d, 1 / d, 0.0}, kSteep * d, g > 0 ? most : -most});
                }
            }
            for (const auto& p : pairs) {
                const double by = h[p.a] - h[p.b0] * (1 - p.w) - h[p.b1] * p.w;
                if (std::fabs(by) > p.most) asks.push_back({{p.a, p.b0, p.b1}, {1.0, p.w - 1, -p.w}, (p.one ? kLevel : kNear) * metres[p.a], by > 0 ? p.most : -p.most});
            }
            for (std::size_t q = 0; q < N; ++q) {
                if (h[q] < lo[q]) asks.push_back({{q, q, q}, {1.0, 0.0, 0.0}, (lo[q] == want[q] ? kHeld : kFar) * metres[q], lo[q]});
                if (h[q] > hi[q]) asks.push_back({{q, q, q}, {1.0, 0.0, 0.0}, (hi[q] == want[q] ? kHeld : kFar) * metres[q], hi[q]});
            }
            for (std::size_t f = 0; f < F; ++f) {
                const auto q = static_cast<std::size_t>(flats[f].at);
                const double g = std::hypot(x[q + 1], x[q + 2]) / flats[f].reach;
                if (g <= flats[f].tilt) continue;
                tilt_w[f] = 10 * kSteep * flats[f].points / (flats[f].reach * flats[f].reach);
                for (std::size_t j = 1; j < 3; ++j) tilt_to[q + j] = tilt_w[f] * x[q + j] * flats[f].tilt / g;
            }
            if (asks.size() == always && times(tilt_to, tilt_to) == 0) break; // (flat land: nothing is)
        }
        std::fill(back.begin(), back.end(), 0.0);
        for (const auto& a : asks)
            for (std::size_t j = 0; j < 3; ++j) back[a.p[j]] += a.k[j] * a.w * a.to;
        gather(rhs);
        for (std::size_t q = 0; q < X; ++q) rhs[q] += tilt_to[q];
        prepare();
        apply(x, res);
        for (std::size_t q = 0; q < X; ++q) res[q] = rhs[q] - res[q];
        guess(res, z);
        dir = z;
        double rz = times(res, z);
        const double enough = rz * 1e-10;
        for (int step = 0; step < kSteps && rz > enough && rz > 1e-9; ++step) {
            apply(dir, adir);
            const double da = times(dir, adir);
            if (!(da > 0)) break;
            const double k = rz / da;
            for (std::size_t q = 0; q < X; ++q) x[q] += k * dir[q], res[q] -= k * adir[q];
            guess(res, z);
            const double now = times(res, z), g = now / rz;
            for (std::size_t q = 0; q < X; ++q) dir[q] = z[q] + g * dir[q];
            rz = now;
        }
    }
    if (X > 0) heights(x, h);
    // (the free height under a bridge is not a wish: whatever is left there of a millimetre or two)
    for (std::size_t q = 0; q < N; ++q) {
        if (!std::isfinite(h[q])) h[q] = want[q];
        if (lo[q] == want[q]) h[q] = (std::max)(h[q], lo[q]);
        if (hi[q] == want[q]) h[q] = (std::min)(h[q], hi[q]);
    }
    std::vector<char> low(h.size(), 0);
    for (const auto& p : close) {
        const double by = h[p.a] - h[p.b0] * (1 - p.w) - h[p.b1] * p.w;
        if (by > 0.7) low[p.a] = 1;
    }
    for (std::size_t i = 0; i < E; ++i) {
        auto& e = n.edges[i];
        const auto& l = ln[i];
        if (l.at < 0) continue;
        e.grade.clear(), e.drop.clear();
        for (int k = 0; k <= l.k; ++k) {
            const auto q = static_cast<std::size_t>(l.at + k);
            e.grade.push_back(h[q] - lift[q]);
            e.drop.push_back(low[q]);
        }
    }
}

} // namespace

LevelReport level_report(const Network& n) {
    LevelReport r;
    struct At {
        V2d p, d;
        double z, g, half;
        int e;
    };
    std::vector<At> v;
    std::map<std::pair<int, int>, std::vector<std::size_t>> grid;
    const auto cell = [](double x) { return static_cast<int>(std::floor(x / 30.0)); };
    const auto name = [](const Edge& e) { return e.name.empty() ? e.highway + " " + std::to_string(e.way) : e.name; };
    struct Mouth {
        V2d p;
        double z;
    };
    std::map<int, std::vector<Mouth>> mouths;
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const auto& e = n.edges[i];
        if (e.inner || e.pieces.empty()) continue;
        for (const auto& pc : e.pieces) {
            const int k = (std::max)(1, static_cast<int>(std::ceil(pc.length / 5.0)));
            const double L = pc.length, m0 = pc.g0 * L, m1 = pc.g1 * L, dz = pc.z1 - pc.z;
            if (pc.kind == 2) r.walled += L;
            for (int q = 0; q <= k; ++q) {
                const double t = static_cast<double>(q) / k, x = t * L;
                At a;
                a.d = dir_of_heading(pc.heading);
                a.p = pc.p + a.d * x;
                if (pc.radius != 0) {
                    const V2d c = pc.p + right_of(a.d) * pc.radius, u = pc.p - c;
                    const double w = -x / pc.radius, ca = std::cos(w), sa = std::sin(w);
                    a.p = c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
                    a.d = {a.d.x * ca - a.d.y * sa, a.d.x * sa + a.d.y * ca};
                }
                a.z = pc.z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
                a.g = L > 0 ? (m0 + 2 * (3 * dz - 2 * m0 - m1) * t + 3 * (m0 + m1 - 2 * dz) * t * t) / L : 0.0;
                a.half = e.cls.road_half();
                a.e = static_cast<int>(i);
                if (&pc == &e.pieces.front() && q == 0) mouths[e.a].push_back({a.p, a.z});
                if (&pc == &e.pieces.back() && q == k) mouths[e.b].push_back({a.p, a.z});
                if (const double g = std::fabs(a.g); g > r.slope) r.slope = g, r.slope_at = a.p, r.slope_of = name(e);
                if (std::fabs(a.g) > steepest(e.cls) + 0.01) r.steep += L / (k + 1);
                if (pc.kind != 0) continue;
                grid[{cell(a.p.x), cell(a.p.y)}].push_back(v.size());
                v.push_back(a);
            }
        }
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        const auto& a = v[i];
        std::map<int, std::pair<double, std::size_t>> hit;
        for (int x = cell(a.p.x) - 1; x <= cell(a.p.x) + 1; ++x)
            for (int y = cell(a.p.y) - 1; y <= cell(a.p.y) + 1; ++y)
                if (const auto it = grid.find({x, y}); it != grid.end())
                    for (const auto j : it->second) {
                        if (v[j].e <= a.e) continue;
                        const double g = len(v[j].p - a.p);
                        if (const auto [o, fresh] = hit.try_emplace(v[j].e, g, j); !fresh && g < o->second.first) o->second = {g, j};
                    }
        for (const auto& [e, o] : hit) {
            const auto& b = v[o.second];
            if (n.edges[static_cast<std::size_t>(a.e)].layer != n.edges[static_cast<std::size_t>(e)].layer) continue; // (mapped one over the other)
            const double on = dot(a.p - b.p, b.d), gap = std::fabs(cross(b.d, a.p - b.p)) - a.half - b.half;
            if (std::fabs(on) > 3.5 || gap > kBeside || std::fabs(dot(a.d, b.d)) < 0.85) continue;
            const double z = std::fabs(a.z - b.z - on * b.g);
            r.steps += z > 0.3;
            ++r.beside;
            if (z > r.step) r.step = z, r.step_at = a.p, r.step_of = name(n.edges[static_cast<std::size_t>(a.e)]) + " / " + name(n.edges[static_cast<std::size_t>(e)]);
        }
    }
    for (const auto& [c, m] : mouths) {
        if (c < 0 || m.size() < 3) continue;
        ++r.crossings;
        double x = 0, y = 0, z = 0;
        for (const auto& q : m) x += q.p.x, y += q.p.y, z += q.z;
        const double k = static_cast<double>(m.size());
        x /= k, y /= k, z /= k;
        double xx = 1, yy = 1, xy = 0, xz = 0, yz = 0;
        for (const auto& q : m) {
            const double dx = q.p.x - x, dy = q.p.y - y, dz = q.z - z;
            xx += dx * dx, yy += dy * dy, xy += dx * dy, xz += dx * dz, yz += dy * dz;
        }
        const double det = xx * yy - xy * xy, gx = (xz * yy - yz * xy) / det, gy = (yz * xx - xz * xy) / det;
        double worst = 0;
        for (const auto& q : m) worst = (std::max)(worst, std::fabs(q.z - z - gx * (q.p.x - x) - gy * (q.p.y - y)));
        r.jumps += worst > 0.15;
        if (worst <= r.mouth) continue;
        r.mouth = worst, r.mouth_at = {x, y}, r.mouth_of.clear();
        std::set<std::string> names;
        for (const int ei : n.clusters[static_cast<std::size_t>(c)].edges) names.insert(name(n.edges[static_cast<std::size_t>(ei)]));
        for (const auto& s : names) r.mouth_of += (r.mouth_of.empty() ? "" : " / ") + s;
    }
    return r;
}

void solve_levels(Network& n, const std::function<double(V2d)>& ground, const std::vector<std::vector<V2d>>& rails) {
    const int E = static_cast<int>(n.edges.size()), C = static_cast<int>(n.clusters.size());
    n.passes.clear();
    std::vector<double> span_of; // every street's length
    for (auto& e : n.edges) e.over.clear(), e.under.clear(), e.rail_over.clear(), e.grade.clear(), e.drop.clear(), span_of.push_back(line_len(e.pts));
    const auto edge = [&](int i) -> Edge& { return n.edges[static_cast<std::size_t>(i)]; };
    const auto long_of = [&](int i) { return span_of[static_cast<std::size_t>(i)]; };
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
    if (!any) return solve_grade(n, ground);
    for (std::size_t i = 0; i < rails.size(); ++i) lay(-1 - static_cast<int>(i), rails[i]);
    // the way by street from a place on one to a place on another, as far as it matters: where two part from a crossing
    // or run into it, they are at one height there, whatever their layers say
    constexpr double kMeet = 40.0, kPart = 120.0, kSlip = 500.0;
    std::map<int, std::map<int, double>> reach; // crossing -> the ones within kPart of it
    const auto around = [&](int c) -> const std::map<int, double>& {
        const auto [it, fresh] = reach.try_emplace(c);
        auto& r = it->second;
        if (!fresh) return r;
        std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> q;
        r[c] = 0;
        q.push({0.0, c});
        while (!q.empty()) {
            const std::pair<double, int> t = q.top();
            q.pop();
            if (t.first > r[t.second]) continue;
            for (const int ei : n.clusters[static_cast<std::size_t>(t.second)].edges) {
                const int o = edge(ei).a == t.second ? edge(ei).b : edge(ei).a;
                const double d = t.first + long_of(ei);
                if (o < 0 || d > kPart) continue;
                if (const auto was = r.find(o); was != r.end() && was->second <= d) continue;
                r[o] = d;
                q.push({d, o});
            }
        }
        return r;
    };
    const auto way = [&](int e, double s, int f, double t) {
        double best = 1e9;
        for (const auto& [c, d] : {std::pair{edge(e).a, s}, std::pair{edge(e).b, long_of(e) - s}}) {
            if (c < 0 || d > kPart) continue;
            const auto& r = around(c);
            for (const auto& [k, g] : {std::pair{edge(f).a, t}, std::pair{edge(f).b, long_of(f) - t}})
                if (const auto it = r.find(k); it != r.end()) best = (std::min)(best, d + it->second + g);
        }
        return best;
    };
    // on one level by the map: a bridge over what is none, a tunnel under it; else the bigger road, or the longer one,
    // keeps its level and the other goes over
    const auto above = [&](int a, int b) {
        const auto &ea = edge(a), &eb = edge(b);
        const int ka = ea.layer * 4 + (ea.bridge ? 1 : 0) - (ea.tunnel ? 1 : 0), kb = eb.layer * 4 + (eb.bridge ? 1 : 0) - (eb.tunnel ? 1 : 0);
        if (ka != kb) return ka > kb;
        return std::make_tuple(ea.cls.rank, long_of(a), a) < std::make_tuple(eb.cls.rank, long_of(b), b);
    };
    std::vector<Over> overs;
    std::set<std::tuple<int, int, int>> seen;
    const auto note = [&](Over o) {
        if (seen.insert({o.up, o.low, static_cast<int>(o.su / 5)}).second) overs.push_back(o);
    };
    for (const auto& [c, v] : grid)
        for (std::size_t i = 0; i < v.size(); ++i)
            for (std::size_t j = i + 1; j < v.size(); ++j) {
                const Seg &a = v[i], &b = v[j];
                if (a.e == b.e || (a.e < 0 && b.e < 0)) continue;
                const int la = a.e < 0 ? 0 : edge(a.e).layer, lb = b.e < 0 ? 0 : edge(b.e).layer;
                // (both on layer 0: neither is a bridge or a tunnel, those have a layer: a crossing drawn without its node)
                if (la == lb && (la == 0 || a.e < 0 || b.e < 0)) continue;
                const V2d da = a.b - a.a, db = b.b - b.a, w = b.a - a.a;
                const double den = cross(da, db);
                if (std::fabs(den) < 1e-9) continue;
                const double t = cross(w, db) / den, u = cross(w, da) / den;
                if (t < 0 || t > 1 || u < 0 || u > 1) continue;
                Over o{a.e, b.e, a.s + t * len(da), b.s + u * len(db)};
                const bool rail = a.e < 0 || b.e < 0;
                if (rail ? la < lb : !above(a.e, b.e)) std::swap(o.up, o.low), std::swap(o.su, o.sl);
                if (o.up < 0) { // (a railway bridge: the street stays where it is; in a tunnel it goes down under the track)
                    if (-1 - o.up < n.rails_laid && edge(o.low).tunnel) edge(o.low).rail_over.push_back(o.sl);
                    continue;
                }
                if (!rail && way(o.up, o.su, o.low, o.sl) < kMeet) continue;
                o.wu = rail ? 5.0 : edge(o.low).cls.half() + 2.0;
                o.wl = rail ? 0.0 : edge(o.up).cls.half() + 2.0;
                note(o);
            }
    // one along the other, or over its side only: their carriageways lie on each other and the middle lines never cross
    for (int i = 0; i < E; ++i) {
        const auto& e = edge(i);
        if (e.inner || e.layer == 0) continue;
        const double L = long_of(i), he = e.cls.road_half(), R = he + 15.0;
        const int k = (std::max)(1, static_cast<int>(std::ceil(L / 5.0)));
        for (int q = 0; q <= k; ++q) {
            const double s = L * q / k;
            const V2d p = point_at(e.pts, s), d = norm(point_at(e.pts, (std::min)(L, s + 1)) - point_at(e.pts, (std::max)(0.0, s - 1)));
            struct Hit {
                double g = 1e9, s = 0;
                V2d d;
            };
            std::map<int, Hit> hit;
            for (int x = static_cast<int>(std::floor((p.x - R) / cs)); x <= static_cast<int>(std::floor((p.x + R) / cs)); ++x)
                for (int y = static_cast<int>(std::floor((p.y - R) / cs)); y <= static_cast<int>(std::floor((p.y + R) / cs)); ++y) {
                    const auto cell = grid.find({x, y});
                    if (cell == grid.end()) continue;
                    for (const auto& g : cell->second) {
                        if (g.e < 0 || g.e == i) continue;
                        const auto& f = edge(g.e);
                        if (f.layer == e.layer && f.bridge == e.bridge && f.tunnel == e.tunnel) continue;
                        if (f.layer != 0 && g.e < i) continue; // (seen from the other one)
                        double t = 0;
                        const double z = seg_dist(p, g.a, g.b, &t);
                        auto& h = hit[g.e];
                        if (z < h.g) h.g = z, h.s = g.s + t * len(g.b - g.a), h.d = norm(g.b - g.a);
                    }
                }
            for (const auto& [f, h] : hit) {
                const double hf = edge(f).cls.road_half();
                double most = he + hf - 1.0;
                // an avenue's two halves are drawn close, their widths are guesses: one has to lie on the other's middle
                if (e.oneway && edge(f).oneway && std::fabs(dot(d, h.d)) > 0.8) most = (std::max)(he, hf);
                if (h.s < 0.01 || h.s > long_of(f) - 0.01) most = (std::min)(most, he); // (past its end)
                if (h.g >= most || way(i, s, f, h.s) < kPart) continue;
                // a motorway's slip road drawn beside the bridge it runs into (or leaves): its carriageway lies on the bridge's
                // for as long as they draw together, which is no passing under it
                const auto slip = [](const Edge& q) { return q.highway.ends_with("_link"); };
                if (e.oneway && edge(f).oneway && slip(e) != slip(edge(f)) && dot(d, h.d) > 0.93 && h.g > 1.5 && way(i, s, f, h.s) < kSlip) continue;
                Over o{i, f, s, h.s};
                if (!above(i, f)) std::swap(o.up, o.low), std::swap(o.su, o.sl);
                o.wu = o.wl = 5.0; // (the next one is that far on)
                note(o);
            }
        }
    }
    std::sort(overs.begin(), overs.end(), [](const Over& a, const Over& b) { return std::tie(a.up, a.low, a.su, a.sl) < std::tie(b.up, b.low, b.su, b.sl); });
    for (std::size_t i = 1; i < overs.size(); ++i) {
        const auto& p = overs[i - 1];
        overs[i].place = p.place + (p.up != overs[i].up || p.low != overs[i].low || overs[i].su - p.su > 40);
    }

    // ---- the ground a bridge starts from: straight between its two ends, whatever is under it ----
    // (and a tunnel, whatever hill is over it)
    std::vector<double> zb(static_cast<std::size_t>(C));
    std::vector<char> hangs(static_cast<std::size_t>(C), 0); // only bridges, or only tunnels, meet there
    for (int c = 0; c < C; ++c) {
        zb[static_cast<std::size_t>(c)] = ground(n.clusters[static_cast<std::size_t>(c)].c);
        const auto& es = n.clusters[static_cast<std::size_t>(c)].edges;
        hangs[static_cast<std::size_t>(c)] = es.size() >= 2 && (std::all_of(es.begin(), es.end(), [&](int e) { return edge(e).bridge; }) ||
                                                                std::all_of(es.begin(), es.end(), [&](int e) { return edge(e).tunnel; }));
    }
    for (int it = 0; it < 300; ++it)
        for (int c = 0; c < C; ++c) {
            if (!hangs[static_cast<std::size_t>(c)]) continue;
            double s = 0, w = 0;
            for (const int ei : n.clusters[static_cast<std::size_t>(c)].edges) {
                const auto& e = n.edges[static_cast<std::size_t>(ei)];
                const int o = e.a == c ? e.b : e.a;
                const double k = 1.0 / (std::max)(1.0, long_of(ei));
                s += k * zb[static_cast<std::size_t>(o)];
                w += k;
            }
            if (w > 0) zb[static_cast<std::size_t>(c)] = s / w;
        }
    for (auto& e : n.edges)
        if ((e.bridge || e.tunnel) && !e.inner && e.a >= 0 && e.b >= 0) {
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
    auto spread = [&](std::vector<double>& v, double steep) { // every point at least its neighbour's height less the slope between
        std::priority_queue<std::pair<double, int>> q;
        for (int i = 0; i < N; ++i)
            if (v[static_cast<std::size_t>(i)] > 0) q.push({v[static_cast<std::size_t>(i)], i});
        while (!q.empty()) {
            const auto [z, i] = q.top();
            q.pop();
            if (z < v[static_cast<std::size_t>(i)]) continue;
            for (const auto& l : adj[static_cast<std::size_t>(i)])
                if (const double w = z - l.fall * steep; w > v[static_cast<std::size_t>(l.to)] + 1e-6) v[static_cast<std::size_t>(l.to)] = w, q.push({w, l.to});
        }
    };
    auto limit = [&](std::vector<double>& v, double steep) { // and at most that and the slope between (1e9: free)
        std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> q;
        for (int i = 0; i < N; ++i)
            if (v[static_cast<std::size_t>(i)] < 1e8) q.push({v[static_cast<std::size_t>(i)], i});
        while (!q.empty()) {
            const auto [z, i] = q.top();
            q.pop();
            if (z > v[static_cast<std::size_t>(i)]) continue;
            for (const auto& l : adj[static_cast<std::size_t>(i)])
                if (const double w = z + l.fall * steep; w < v[static_cast<std::size_t>(l.to)] - 1e-6) v[static_cast<std::size_t>(l.to)] = w, q.push({w, l.to});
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
    // underpasses: sunk under a street that stays on the ground, and deeper under one that is sunk itself
    std::vector<double> down(static_cast<std::size_t>(N), 0.0);
    // under a railway: its ramps are short and steep, the crossings before them stay where they are as far as that goes
    std::vector<double> dip(static_cast<std::size_t>(N), 0.0);
    for (int i = 0; i < E; ++i) {
        auto& at = edge(i).rail_over;
        std::sort(at.begin(), at.end());
        at.erase(std::unique(at.begin(), at.end(), [](double a, double b) { return b - a < 0.5; }), at.end()); // (seen from two squares of the grid)
        for (const double s : at) {
            const double L = (std::max)(long_of(i), 1e-6), m = cnt[static_cast<std::size_t>(i)];
            for (int k = (std::max)(0, static_cast<int>(std::floor((s - kTrack) / L * m))); k <= (std::min)(static_cast<int>(m), static_cast<int>(std::ceil((s + kTrack) / L * m))); ++k)
                dip[static_cast<std::size_t>(id_of(i, k))] = kUnderRail;
        }
    }
    // a tunnel lies under the ground from mouth to mouth, whatever is generated over it: where no hill covers it, it
    // goes down as far as a roof needs
    {
        std::vector<int> part(static_cast<std::size_t>(E));
        for (int i = 0; i < E; ++i) part[static_cast<std::size_t>(i)] = i;
        const auto top = [&](int i) {
            while (part[static_cast<std::size_t>(i)] != i) i = part[static_cast<std::size_t>(i)];
            return i;
        };
        const auto is = [&](int i) { return edge(i).tunnel && !edge(i).inner && edge(i).layer < 0; };
        for (const auto& c : n.clusters) {
            int one = -1;
            for (const int e : c.edges)
                if (is(e)) one < 0 ? void(one = e) : void(part[static_cast<std::size_t>(top(e))] = top(one));
        }
        std::map<int, std::pair<double, double>> whole; // its length, the most ground there is over it
        const auto cover = [&](int i, int k) {
            const double s = long_of(i) * k / (std::max)(1, cnt[static_cast<std::size_t>(i)]);
            return ground(point_at(edge(i).pts, s)) - edge(i).base_at(s, ground);
        };
        for (int i = 0; i < E; ++i) {
            if (!is(i)) continue;
            auto& w = whole.try_emplace(top(i), 0.0, 0.0).first->second;
            w.first += long_of(i);
            for (int k = 0; k <= cnt[static_cast<std::size_t>(i)]; ++k) w.second = (std::max)(w.second, cover(i, k));
        }
        for (int i = 0; i < E; ++i) {
            if (!is(i)) continue;
            const auto [l, most] = whole[top(i)];
            if (l < 12 || most > kRoofed) continue; // (through a hill: its mouths are where the hill begins)
            const double want = l < 60 ? 5.6 : kRoofed;
            for (int k = 0; k <= cnt[static_cast<std::size_t>(i)]; ++k) {
                double& q = dip[static_cast<std::size_t>(id_of(i, k))];
                q = (std::max)(q, want - cover(i, k));
            }
        }
    }
    spread(dip, 1.4);
    for (int round = 0; round < 3; ++round) {
        for (const auto& o : overs) {
            if (o.low < 0) continue;
            const auto &u = edge(o.up), &l = edge(o.low);
            if (l.layer >= 0 || u.layer > 0) continue;
            const double z = kClear + (u.layer < 0 ? down[static_cast<std::size_t>(id_of(o.up, index_at(o.up, o.su)))] : 0.0) -
                             (l.span ? u.base_at(o.su, ground) - l.base_at(o.sl, ground) : 0.0);
            const int k = index_at(o.low, o.sl);
            for (int j = k - 1; j <= k + 1; ++j)
                if (j > 0 && j < cnt[static_cast<std::size_t>(o.low)]) {
                    double& q = down[static_cast<std::size_t>(id_of(o.low, j))];
                    q = (std::max)(q, z);
                }
        }
        spread(down, 1.0);
        for (std::size_t i = 0; i < down.size(); ++i) down[i] = (std::max)(down[i], dip[i]);
        // (and the street on the ground does not go down with the ramps beside it)
        std::vector<double> cap(static_cast<std::size_t>(N), 1e9);
        for (const auto& o : overs)
            if (o.low >= 0 && edge(o.low).layer < 0 && edge(o.up).layer == 0) cap[static_cast<std::size_t>(id_of(o.up, index_at(o.up, o.su)))] = 0;
        limit(cap, 1.9);
        for (std::size_t i = 0; i < down.size(); ++i) down[i] = (std::min)(down[i], cap[i]);
    }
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
    // a viaduct is one with nothing generated under it too (streets out of the map's reach, a yard, a car park): a
    // motorway's or its slip road's, or a long one. A street's bridge over a stream stays level with its banks.
    std::set<int> alone;
    {
        std::map<int, std::pair<double, bool>> whole; // its length, whether it is a big road's
        for (int i = 0; i < E; ++i) {
            const auto& e = edge(i);
            if (!e.bridge || e.inner || e.layer <= 0) continue;
            auto& w = whole.try_emplace(root(i), 0.0, false).first->second;
            const auto t = std::find_if(e.tags.begin(), e.tags.end(), [](const auto& q) { return q.first == "bridge"; });
            w.first += long_of(i);
            w.second |= e.cls.rank >= 3 || e.highway.ends_with("_link") || e.layer >= 2 || (t != e.tags.end() && t->second == "viaduct");
        }
        for (const auto& [i, w] : whole)
            if (!carries.count(i) && w.first >= (w.second ? 40.0 : 150.0)) carries.insert(i), alone.insert(i);
    }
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
            if (m.empty() && alone.count(root(i)) && high(L * 0.5) > 0.3) m.push_back({cnt[static_cast<std::size_t>(i)] / 2, high(L * 0.5)});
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
        spread(up, 1.0);
        // what is passed over stays down, and what leads to it comes down in time (steeper than a ramp is built: only
        // where there is no other way)
        std::vector<double> cap(static_cast<std::size_t>(N), 1e9);
        for (const auto& o : overs)
            if (o.low >= 0 && edge(o.low).layer <= 0) cap[static_cast<std::size_t>(id_of(o.low, index_at(o.low, o.sl)))] = 0;
        limit(cap, 1.9);
        for (std::size_t k = 0; k < v.size(); ++k) {
            const double z = (std::min)(up[k], cap[k]);
            v[k] = z - (std::max)(0.0, down[k] - z); // (from a ramp into an underpass without a step)
        }
        fill(v);
    }
    // ---- where a ramp was too short for all that: steeper, but the free height is there ----
    // Every turn moves the upper streets up or the lower ones down, never both, and holds the other street of every
    // overlap: no turn takes height from any of them.
    {
        std::vector<double> give(static_cast<std::size_t>(N)), hold(static_cast<std::size_t>(N));
        const auto each = [&](int e, double at, double half, const auto& f) { // the points of a street round a place
            const double L = (std::max)(long_of(e), 1e-6), m = cnt[static_cast<std::size_t>(e)];
            const int k0 = static_cast<int>(std::floor((at - half) / L * m)), k1 = static_cast<int>(std::ceil((at + half) / L * m));
            for (int k = (std::max)(k0, 0); k <= (std::min)(k1, static_cast<int>(m)); ++k) f(static_cast<std::size_t>(id_of(e, k)));
        };
        const auto lack_of = [&](const Over& o) { // both over the width of the other
            const auto& u = edge(o.up);
            double top = -1e9, bottom = 1e9;
            for (int k = -4; k <= 4; ++k) {
                const double a = (std::clamp)(o.su + k * 0.25 * o.wu, 0.0, long_of(o.up));
                bottom = (std::min)(bottom, u.base_at(a, ground) + u.lift_at(a));
                if (o.low < 0) continue;
                const auto& l = edge(o.low);
                const double b = (std::clamp)(o.sl + k * 0.25 * o.wl, 0.0, long_of(o.low));
                top = (std::max)(top, l.base_at(b, ground) + l.lift_at(b));
            }
            if (o.low < 0) top = ground(point_at(u.pts, o.su)) + 0.5;
            return kLeast + kSpare - (bottom - top);
        };
        int idle = 0;
        for (int turn = 0; turn < 12 && idle < 2; ++turn) {
            const bool raise = turn % 2 == 0;
            std::fill(give.begin(), give.end(), 0.0);
            std::fill(hold.begin(), hold.end(), 1e9);
            bool short_of = false;
            for (const auto& o : overs) {
                if (!raise) each(o.up, o.su, o.wu, [&](std::size_t i) { hold[i] = 0; });
                else if (o.low >= 0) each(o.low, o.sl, o.wl, [&](std::size_t i) { hold[i] = 0; });
                const double lack = lack_of(o);
                if (lack <= 0.02) continue;
                short_of = true;
                // first each the way it is built: a bridge goes up, an underpass goes down
                if (turn < 2 && (edge(o.up).layer > 0) != raise) continue;
                if (raise) each(o.up, o.su, o.wu, [&](std::size_t i) { give[i] = (std::max)(give[i], lack); });
                else if (o.low >= 0) each(o.low, o.sl, o.wl, [&](std::size_t i) { give[i] = (std::max)(give[i], lack); });
            }
            if (!short_of) break;
            // spread out with the slope it may have, and nothing where the other one passes
            spread(give, 1.2);
            limit(hold, 1.6);
            double moved = 0;
            for (std::size_t i = 0; i < v.size(); ++i) {
                const double z = (std::min)(give[i], hold[i]);
                moved = (std::max)(moved, z);
                v[i] += raise ? z : -z;
            }
            if (turn >= 2) idle = moved > 0.01 ? 0 : idle + 1;
            fill(v);
        }
    }
    // decks and cuttings, from the heights as they came out: whatever is over a street is a deck, never a walled ramp;
    // what was sunk for it has its walls end below that
    for (const auto& o : overs) {
        auto& u = edge(o.up);
        const bool sunk = o.low >= 0 && edge(o.low).lift_at(o.sl) < -0.5;
        if (!sunk && u.lift_at(o.su) <= 0.5) continue;
        u.over.push_back({o.su, o.wu + (sunk ? 7.0 : 0.0)});
        if (sunk) edge(o.low).under.push_back({o.sl, o.wl});
    }
    for (auto& e : n.edges)
        for (const double s : e.rail_over) e.under.push_back({s, kTrack});
    for (int c = 0; c < C; ++c) n.clusters[static_cast<std::size_t>(c)].lift = v[static_cast<std::size_t>(c)];
    n.passes = std::move(overs);
    solve_grade(n, ground);
}

} // namespace omsi::routegen
