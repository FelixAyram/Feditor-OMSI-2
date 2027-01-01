#include "routegen/crossing_fit.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <utility>

#include "routegen/graph.hpp"
#include "editor/post_share.hpp"

namespace omsi::routegen {

namespace {

using editor::JunctionParams;
using editor::JunctionResult;

enum Built : std::uint8_t { kNone, kRoad, kWalk, kLawn };
// How well what is built goes with what the photo shows there (by Ground: unknown and shadow never count).
constexpr float kGoes[4][7] = {
    //  -   asphalt sidewalk green  roof  water  -
    {0.f, 0.00f, 0.60f, 1.00f, 1.0f, 1.0f, 0.f}, // nothing: the ground beside the crossing
    {0.f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, 0.f}, // road
    {0.f, 0.00f, 1.00f, 0.55f, 0.5f, 0.0f, 0.f}, // sidewalk, kerb, a paved island
    {0.f, 0.00f, 0.50f, 1.00f, 0.3f, 0.0f, 0.f}, // grass
};
constexpr bool solid(Ground g) { return g == Ground::sidewalk || g == Ground::green || g == Ground::roof || g == Ground::water; }
constexpr float kSeen = 0.05f; // (surer than this counts)

V2d mouth_of(const editor::JunctionArmInfo& a) { return {a.mouth_x, a.mouth_y}; }
V2d way_out(const editor::JunctionArmInfo& a) { return {a.dir_x, a.dir_y}; }

// anticlockwise, no point twice
std::vector<V2d> hull_of(std::vector<V2d> p) {
    std::sort(p.begin(), p.end(), [](V2d a, V2d b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    p.erase(std::unique(p.begin(), p.end(), [](V2d a, V2d b) { return a.x == b.x && a.y == b.y; }), p.end());
    if (p.size() < 3) return {};
    std::vector<V2d> h(p.size() * 2);
    std::size_t k = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && cross(h[k - 1] - h[k - 2], p[i] - h[k - 2]) <= 0) --k;
        h[k++] = p[i];
    }
    for (std::size_t i = p.size() - 1, t = k + 1; i-- > 0;) {
        while (k >= t && cross(h[k - 1] - h[k - 2], p[i] - h[k - 2]) <= 0) --k;
        h[k++] = p[i];
    }
    h.resize(k > 1 ? k - 1 : 0);
    if (h.size() < 3) h.clear();
    return h;
}

// The piece of the photo a crossing is judged on: between its roads' mouths, sidewalks and all, each cell with its
// weight (how sure it is, and more beside a kerb: that is where one crossing differs from another).
class Field {
public:
    Field(const JunctionResult& r, const CrossSeen& seen) : s_(seen) {
        const auto n = static_cast<std::size_t>((std::max)(0, seen.n));
        if (n < 8 || seen.cell <= 0 || seen.ground.size() < n * n || seen.ground_sure.size() < n * n) return;
        std::vector<V2d> rim;
        for (const auto& a : r.arms) {
            const V2d m = mouth_of(a), q = right_of(way_out(a));
            rim.push_back(m + q * (std::min)(a.side_l, a.u_l));
            rim.push_back(m + q * (std::max)(a.side_r, a.u_r));
        }
        if (r.ring_radius_used > 0.f) {
            V2d c{r.cx, r.cy};
            if (r.src && r.src->prm.ring_at) c = {r.src->prm.ring_x + r.src->prm.ring_dx, r.src->prm.ring_y + r.src->prm.ring_dy};
            for (int i = 0; i < 24; ++i) rim.push_back(c + dir_of_heading(i * 15.0) * (r.ring_radius_used + 3.0));
        }
        rim_ = hull_of(rim);
        const auto& h = rim_;
        if (h.empty()) return;
        V2d lo = h[0], hi = h[0];
        for (const V2d q : h) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        const auto at = [&](double v, double o) { return (std::clamp)(static_cast<int>(std::floor((v - o) / seen.cell)), 0, seen.n - 1); };
        x0_ = at(lo.x - 2, seen.lo.x), y0_ = at(lo.y - 2, seen.lo.y);
        w_ = at(hi.x + 2, seen.lo.x) - x0_ + 1, h_ = at(hi.y + 2, seen.lo.y) - y0_ + 1;
        const auto all = size();
        ground_.resize(all, Ground::unknown);
        std::vector<float> sure(all, 0.f), off(all, 1e6f); // (off: cells from the nearest kerb seen)
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                const auto k = static_cast<std::size_t>(y0_ + y) * n + static_cast<std::size_t>(x0_ + x);
                ground_[id(x, y)] = seen.ground[k];
                sure[id(x, y)] = seen.ground_sure[k];
            }
        const auto kerb_between = [&](std::size_t a, std::size_t b) {
            if (sure[a] < 0.3f || sure[b] < 0.3f) return;
            if ((ground_[a] == Ground::asphalt && solid(ground_[b])) || (ground_[b] == Ground::asphalt && solid(ground_[a]))) off[a] = off[b] = 0.f;
        };
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                if (x + 1 < w_) kerb_between(id(x, y), id(x + 1, y));
                if (y + 1 < h_) kerb_between(id(x, y), id(x, y + 1));
            }
        const auto line = [&](const std::vector<V2d>& v, bool closed) {
            for (std::size_t i = closed ? 0 : 1; i < v.size(); ++i) {
                const V2d a = v[i ? i - 1 : v.size() - 1], b = v[i];
                const int m = (std::min)(2000, 1 + static_cast<int>(len(b - a) / seen.cell));
                for (int k = 0; k <= m; ++k) {
                    int x = 0, y = 0;
                    if (cell_of(a + (b - a) * (static_cast<double>(k) / m), x, y)) off[id(x, y)] = 0.f;
                }
            }
        };
        for (const auto& c : seen.corners)
            if (c.sure >= 0.3f && c.kerb.size() >= 2) line(c.kerb, false);
        for (const auto& i : seen.islands)
            if (i.sure >= 0.3f && i.rim.size() >= 3) line(i.rim, true);
        const auto pass = [&](int x, int y, int dx, int dy, float step) {
            if (x + dx < 0 || x + dx >= w_ || y + dy < 0 || y + dy >= h_) return;
            off[id(x, y)] = (std::min)(off[id(x, y)], off[id(x + dx, y + dy)] + step);
        };
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) pass(x, y, -1, 0, 1.f), pass(x, y, 0, -1, 1.f), pass(x, y, -1, -1, 1.414f), pass(x, y, 1, -1, 1.414f);
        for (int y = h_; y-- > 0;)
            for (int x = w_; x-- > 0;) pass(x, y, 1, 0, 1.f), pass(x, y, 0, 1, 1.f), pass(x, y, 1, 1, 1.414f), pass(x, y, -1, 1, 1.414f);
        weight_.assign(all, 0.f);
        double in = 0;
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                const V2d q = middle(x, y);
                bool inside = true;
                for (std::size_t i = 0; i < h.size() && inside; ++i) inside = cross(h[(i + 1) % h.size()] - h[i], q - h[i]) >= 0;
                if (!inside) continue;
                ++in;
                const auto k = id(x, y);
                if (ground_[k] == Ground::unknown || ground_[k] == Ground::shadow || !(sure[k] > kSeen)) continue;
                const float d = off[k] * static_cast<float>(seen.cell) / 1.5f;
                weight_[k] = (std::min)(1.f, sure[k]) * (1.f + 3.f * std::exp(-d * d));
                all_ += weight_[k];
                told_ += (std::min)(1.f, sure[k]);
            }
        told_ = in > 0 ? told_ / in : 0;
    }
    // how far inside its rim, metres (< 0: outside)
    [[nodiscard]] double inside(V2d q) const {
        double d = rim_.empty() ? -1.0 : 1e9;
        for (std::size_t i = 0; i < rim_.size(); ++i) d = (std::min)(d, cross(norm(rim_[(i + 1) % rim_.size()] - rim_[i]), q - rim_[i]));
        return d;
    }
    [[nodiscard]] Ground ground(int x, int y) const { return ground_[id(x, y)]; }
    // how much of it the photo tells, 0..1
    [[nodiscard]] double told() const { return told_; }
    [[nodiscard]] int width() const { return w_; }
    [[nodiscard]] int height() const { return h_; }
    [[nodiscard]] std::size_t size() const { return static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_); }
    [[nodiscard]] std::size_t id(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x); }
    [[nodiscard]] V2d middle(int x, int y) const { return s_.lo + V2d{(x0_ + x + 0.5) * s_.cell, (y0_ + y + 0.5) * s_.cell}; }
    [[nodiscard]] bool cell_of(V2d q, int& x, int& y) const {
        x = static_cast<int>(std::floor((q.x - s_.lo.x) / s_.cell)) - x0_, y = static_cast<int>(std::floor((q.y - s_.lo.y) / s_.cell)) - y0_;
        return x >= 0 && y >= 0 && x < w_ && y < h_;
    }
    // what a result has in each cell, seen from above
    [[nodiscard]] std::vector<std::uint8_t> draw(const JunctionResult& r) const {
        std::vector<std::uint8_t> top(size(), kNone);
        if (top.empty()) return top;
        std::vector<std::uint8_t> what;
        for (std::size_t i = 0; i < r.materials.size(); ++i) {
            const auto& m = r.materials[i];
            const bool paint = m.generated.empty() ? i == 3 && m.token.empty() && m.file.empty() : m.generated != "kerbyellow"; // (3 with no texture: a painted dome)
            what.push_back(i == 0 ? kRoad : m.generated == "grass" ? kLawn : paint ? kRoad : kWalk);
        }
        std::vector<float> z(size(), -1e9f);
        const double ox = r.cx - s_.lo.x - x0_ * s_.cell, oy = r.cy - s_.lo.y - y0_ * s_.cell, c = s_.cell;
        const auto& vs = r.mesh.vertices;
        for (const auto& t : r.mesh.triangles) {
            if (t.i0 >= vs.size() || t.i1 >= vs.size() || t.i2 >= vs.size() || t.material >= what.size()) continue;
            const auto &A = vs[t.i0].position, &B = vs[t.i1].position, &D = vs[t.i2].position;
            const double ax = (A[0] + ox) / c, ay = (A[1] + oy) / c, bx = (B[0] + ox) / c, by = (B[1] + oy) / c, dx = (D[0] + ox) / c, dy = (D[1] + oy) / c;
            const double ar = (bx - ax) * (dy - ay) - (by - ay) * (dx - ax);
            if (ar < 1e-5) continue; // (upright, or its back)
            const auto from = [](double v) { return static_cast<int>(std::ceil((std::clamp)(v - 0.5, -1.0, 1e6))); };
            const auto to = [](double v) { return static_cast<int>(std::floor((std::clamp)(v - 0.5, -1.0, 1e6))); };
            const int xa = (std::max)(0, from((std::min)({ax, bx, dx}))), xb = (std::min)(w_ - 1, to((std::max)({ax, bx, dx})));
            const int ya = (std::max)(0, from((std::min)({ay, by, dy}))), yb = (std::min)(h_ - 1, to((std::max)({ay, by, dy})));
            for (int y = ya; y <= yb; ++y)
                for (int x = xa; x <= xb; ++x) {
                    const double px = x + 0.5, py = y + 0.5;
                    const double u = ((bx - px) * (dy - py) - (by - py) * (dx - px)) / ar, v = ((dx - px) * (ay - py) - (dy - py) * (ax - px)) / ar, w = 1 - u - v;
                    if (u < -1e-6 || v < -1e-6 || w < -1e-6) continue;
                    const float zz = static_cast<float>(u * A[2] + v * B[2] + w * D[2]);
                    const auto k = id(x, y);
                    if (zz > z[k]) z[k] = zz, top[k] = what[t.material];
                }
        }
        return top;
    }
    // what each cell adds to the likeness
    [[nodiscard]] std::vector<float> points(const std::vector<std::uint8_t>& built) const {
        std::vector<float> v(size(), 0.f);
        for (std::size_t k = 0; k < v.size(); ++k)
            if (weight_[k] > 0.f) v[k] = weight_[k] * kGoes[built[k] & 3][static_cast<std::size_t>(ground_[k]) % 7];
        return v;
    }
    [[nodiscard]] double like(const std::vector<float>& of) const {
        double s = 0;
        for (const float p : of) s += p;
        return all_ > 0 ? s / all_ : 0;
    }
    [[nodiscard]] double all() const { return all_; }

private:
    const CrossSeen& s_;
    std::vector<V2d> rim_; // anticlockwise
    int x0_ = 0, y0_ = 0, w_ = 0, h_ = 0;
    std::vector<Ground> ground_;
    std::vector<float> weight_;
    double all_ = 0, told_ = 0;
};

// The streets and lanes a crossing joins: a better looking one that loses any of them is no better.
struct Joins {
    std::vector<std::int32_t> roads; // in the result's order
    std::set<std::pair<std::int32_t, std::int32_t>> ways;
    std::set<std::pair<std::int32_t, int>> from, to;
    int off = 0;
    explicit Joins(const JunctionResult& r) : off(r.off_road_paths) {
        for (const auto& a : r.arms) roads.push_back(a.spline_id);
        for (const auto& a : r.arms)
            for (const auto& l : a.links) {
                from.insert({a.spline_id, l.from_sli});
                if (l.to_arm < 0 || l.to_arm >= static_cast<int>(roads.size())) continue;
                const auto b = roads[static_cast<std::size_t>(l.to_arm)];
                ways.insert({a.spline_id, b});
                to.insert({b, l.to_sli});
            }
        for (const auto& p : r.paths) {
            if (p.typ != 0) continue;
            if (p.from_spline && p.from_sli >= 0) from.insert({p.from_spline, p.from_sli});
            if (p.to_spline && p.to_sli >= 0) to.insert({p.to_spline, p.to_sli});
        }
    }
    [[nodiscard]] bool kept_in(const Joins& o) const {
        return o.roads == roads && o.off <= off && std::includes(o.ways.begin(), o.ways.end(), ways.begin(), ways.end()) &&
               std::includes(o.from.begin(), o.from.end(), from.begin(), from.end()) && std::includes(o.to.begin(), o.to.end(), to.begin(), to.end());
    }
};

editor::JunctionArmOpt& opt_of(JunctionParams& p, std::int32_t id) {
    for (auto& o : p.arm_opts)
        if (o.spline_id == id) return o;
    editor::JunctionArmOpt o{};
    o.spline_id = id;
    p.arm_opts.push_back(o);
    return p.arm_opts.back();
}

// What of the photo the crossing tool can take in as it is (each only if JunctionParams has room for it: false, it has not).
template <class P> bool put_kerb(P& q, std::size_t n, std::size_t k, const std::vector<V2d>& line) { // no line: a round corner
    if constexpr (requires { q.corner_kerbs; }) {
        if (line.empty() && q.corner_kerbs.empty()) return true;
        if (q.corner_kerbs.size() != n) q.corner_kerbs.assign(n, {});
        q.corner_kerbs[k].clear();
        for (const V2d p : line) q.corner_kerbs[k].push_back({static_cast<float>(p.x), static_cast<float>(p.y)});
        return true;
    } else {
        return false;
    }
}
template <class P> bool put_island(P& q, const CrossSeen::Island& a) {
    if constexpr (requires { q.real_islands; }) {
        typename decltype(q.real_islands)::value_type r{};
        for (const V2d p : a.rim) r.x.push_back(static_cast<float>(p.x)), r.y.push_back(static_cast<float>(p.y));
        r.raised = a.raised, r.green = a.green;
        q.real_islands.push_back(std::move(r));
        return true;
    } else {
        return false;
    }
}
template <class O> bool put_mouth(O& o, float l, float r, float deep) {
    if constexpr (requires { o.in_l, o.in_r, o.in_len; }) {
        o.in_l = l, o.in_r = r, o.in_len = deep;
        return true;
    } else {
        return false;
    }
}
template <class O> bool put_zebra(O& o, float turn, float wide) {
    if constexpr (requires { o.zebra_turn, o.zebra_wide; }) {
        o.zebra_turn = turn, o.zebra_wide = wide;
        return true;
    } else {
        return false;
    }
}
template <class O> bool put_stop(O& o, float deep) {
    if constexpr (requires { o.stop_dep; }) {
        o.stop_dep = deep;
        return true;
    } else {
        return false;
    }
}

struct Search {
    const std::vector<map::SplineInst>& arms;
    const std::filesystem::path& root;
    const std::function<double(const JunctionResult&, const JunctionParams&)>& worse;
    int most;
    Field field;
    Joins joins;
    double flaws;
    int tried = 0;
    bool any = false;

    struct State {
        JunctionParams p;
        JunctionResult r;
        std::vector<std::uint8_t> built;
        std::vector<float> points;
        double like = 0;
    };
    State best;
    std::vector<editor::JunctionResult::TightLink> tight; // what the last one that was not taken ran over

    Search(const std::vector<map::SplineInst>& a, const std::filesystem::path& o, const JunctionParams& p, const JunctionResult& m, const CrossSeen& s,
           const std::function<double(const JunctionResult&, const JunctionParams&)>& w, int most_)
        : arms(a), root(o), worse(w), most(most_), field(m, s), joins(m), flaws(w ? w(m, p) : 0.0) {
        best.p = p;
        best.built = field.draw(m);
        best.points = field.points(best.built);
        best.like = field.like(best.points);
    }
    [[nodiscard]] bool room(int n = 1) const { return tried + n <= most; }

    // links: it may change which lane goes where (looked at first, with no mesh)
    bool make(const JunctionParams& q, State& s, bool links = false) {
        tight.clear();
        if (links) {
            JunctionParams t = q;
            t.quiet = t.links_only = true;
            const auto r = editor::build_junction(arms, root, t);
            if (!r.error.empty() || !joins.kept_in(Joins(r))) {
                tight = r.tight;
                return false;
            }
        }
        ++tried;
        s.p = q;
        s.p.quiet = true;
        s.p.links_only = false;
        s.r = editor::build_junction(arms, root, s.p);
        if (!s.r.error.empty() || !joins.kept_in(Joins(s.r))) {
            tight = s.r.tight;
            return false;
        }
        s.built = field.draw(s.r);
        s.points = field.points(s.built);
        s.like = field.like(s.points);
        return true;
    }
    bool take(State& s, double gain) {
        if (s.like < best.like + gain) return false;
        if (worse && worse(s.r, s.p) > flaws + 1.0) { // (a square metre: the grain it is measured with)
            tight = s.r.tight;
            return false;
        }
        best = std::move(s);
        any = true;
        return true;
    }
    bool attempt(const JunctionParams& q, double gain, bool links = false) {
        State s;
        return room() && make(q, s, links) && take(s, gain);
    }
};

// Several places of a crossing that do not touch each other (its corners, its islands...), each with values to try: one
// crossing tries a value at every place at once, and each place keeps the one that did best round it.
struct Places {
    Search& f;
    std::vector<int> region;                                // by cell: the place it speaks for, -1 none
    std::vector<double> gain;                               // by place: what its value adds to the likeness
    std::vector<int> pick;                                  // by place: its best value, -1 as it is
    std::vector<int> ends;                                  // by place: the road it lies after (-1: none), to know who ran over what
    std::function<void(JunctionParams&, int, int)> set;     // (params, place, value)
    std::vector<std::vector<int>> taken;                    // (for the log: place, value)

    Places(Search& s, std::size_t n) : f(s), region(s.field.size(), -1), gain(n, 0.0), pick(n, -1), ends(n, -1) {}

    [[nodiscard]] std::vector<double> sums(const std::vector<float>& a, const std::vector<float>& b) const {
        std::vector<double> v(gain.size(), 0.0);
        for (std::size_t k = 0; k < region.size(); ++k)
            if (region[k] >= 0) v[static_cast<std::size_t>(region[k])] += static_cast<double>(a[k]) - b[k];
        for (auto& x : v) x = f.field.all() > 0 ? x / f.field.all() : 0;
        return v;
    }
    // value[i] for each place (-1: left as it is); more: by how much it has to beat the best so far. False: nothing to
    // try, or it cannot be made at all.
    bool look(const std::vector<int>& value, double more = 0) {
        if (!f.room(2) || std::all_of(value.begin(), value.end(), [](int v) { return v < 0; })) return false;
        JunctionParams q = f.best.p;
        for (std::size_t i = 0; i < value.size(); ++i)
            if (value[i] >= 0) set(q, static_cast<int>(i), value[i]);
        Search::State s;
        auto now = value;
        if (!f.make(q, s)) {
            // (one of them does not go: once more without those beside what ran over a kerb)
            if (!drop(now) || !f.room(2)) return false;
            q = f.best.p;
            for (std::size_t i = 0; i < now.size(); ++i)
                if (now[i] >= 0) set(q, static_cast<int>(i), now[i]);
            if (!f.make(q, s)) return false;
        }
        const auto d = sums(s.points, f.best.points);
        for (std::size_t i = 0; i < now.size(); ++i)
            if (now[i] >= 0 && d[i] > gain[i] + more) gain[i] = d[i], pick[i] = now[i];
        return true;
    }
    // takes out the places beside the links that ran over a kerb; false: none, or all of them
    bool drop(std::vector<int>& value) const {
        const int n = static_cast<int>(f.joins.roads.size());
        int left = 0, out = 0;
        auto v = value;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (v[i] < 0) continue;
            bool hit = false;
            for (const auto& t : f.tight)
                for (const int a : {t.from_arm, t.to_arm}) hit |= n > 0 && a >= 0 && ends[i] >= 0 && (ends[i] == a || (ends[i] + 1) % n == a);
            if (hit) v[i] = -1, ++out;
            else ++left;
        }
        if (out == 0 || left == 0) return false;
        value = std::move(v);
        return true;
    }
    // all that did better, together. Where that does not go: without the ones to blame, else without the half that adds least.
    int put(double least) {
        std::vector<int> v = pick;
        for (std::size_t i = 0; i < v.size(); ++i)
            if (gain[i] < least) v[i] = -1;
        for (int round = 0; round < 4 && f.room(); ++round) {
            std::vector<std::size_t> in;
            double sum = 0;
            for (std::size_t i = 0; i < v.size(); ++i)
                if (v[i] >= 0) in.push_back(i), sum += gain[i];
            if (in.empty()) return 0;
            JunctionParams q = f.best.p;
            for (const auto i : in) set(q, static_cast<int>(i), v[i]);
            if (f.attempt(q, (std::min)(least, sum * 0.4))) {
                for (const auto i : in) taken.push_back({static_cast<int>(i), v[i]});
                return static_cast<int>(in.size());
            }
            if (drop(v)) continue;
            if (in.size() == 1) return 0;
            std::sort(in.begin(), in.end(), [&](std::size_t a, std::size_t b) { return gain[a] < gain[b]; });
            for (std::size_t k = 0; k < (in.size() + 1) / 2; ++k) v[in[k]] = -1;
        }
        return 0;
    }
};

constexpr double kLeast = 0.0008;  // (under this it is the picture's grain)
constexpr double kKerb = 0.003;    // a kerb's own line over a round one
constexpr double kIsland = 0.002;  // an island seen as one
constexpr double kMore = 0.004;    // something new that nobody saw as such has to show

// The kerb seen between road a and the next one, b, as a plate can have it: from a's edge to b's, nothing of it out past
// their mouths. Empty: too short, or it doubles back, crosses itself or wanders off - a car, a wall, a shadow.
std::vector<V2d> clean_kerb(const std::vector<V2d>& seen, const editor::JunctionArmInfo& a, const editor::JunctionArmInfo& b, V2d apex, const Field& f) {
    const V2d ma = mouth_of(a), mb = mouth_of(b), da = way_out(a), db = way_out(b), Pa = ma + right_of(da) * a.u_l, Pb = mb + right_of(db) * b.u_r;
    std::size_t lo = 0, hi = seen.size();
    while (lo < hi && dot(seen[lo] - ma, da) > -0.4) ++lo;
    while (hi > lo && dot(seen[hi - 1] - mb, db) > -0.4) --hi;
    if (hi - lo < 3) return {};
    // a road wider than the map has it: over to its kerb little by little (farther off it is a yard's, or a house)
    for (const bool end : {false, true}) {
        const V2d p = end ? Pb : Pa, d = end ? db : da;
        const auto at = [&] { return seen[end ? hi - 1 : lo] - p; };
        const double off = dot(at(), right_of(d));
        if (std::fabs(off) > 3.6) return {};
        while (hi - lo > 3 && std::fabs(dot(at(), right_of(d)) - off) < 0.4 && -dot(at(), d) < (std::min)(6.0, 2 * std::fabs(off))) {
            if (end) --hi;
            else ++lo;
        }
    }
    std::vector<V2d> k{Pa};
    for (std::size_t i = lo; i < hi; ++i)
        if (len(seen[i] - k.back()) >= 0.75) k.push_back(seen[i]);
    if (k.size() > 1 && len(k.back() - Pb) < 0.75) k.pop_back();
    k.push_back(Pb);
    if (k.size() < 4) return {};
    // the waves of cars and leaves over it taken out; one that winds about all the same is no kerb
    for (int round = 0; round < 6; ++round) {
        const auto was = k;
        for (std::size_t i = 1; i + 1 < k.size(); ++i) k[i] = (was[i - 1] + was[i] * 2.0 + was[i + 1]) * 0.25;
    }
    const auto turn = [](V2d u, V2d v) { return std::fabs(std::atan2(cross(u, v), dot(u, v))); };
    double bend = 0;
    V2d last = da * -1.0;
    for (std::size_t i = 1; i < k.size(); ++i) bend += turn(last, k[i] - k[i - 1]), last = k[i] - k[i - 1];
    if (bend + turn(last, db) > turn(da * -1.0, db) + 1.4) return {};
    double run = 0;
    for (std::size_t i = 1; i < k.size(); ++i) run += len(k[i] - k[i - 1]);
    if (run > 1.25 * (len(apex - Pa) + len(apex - Pb)) + 2) return {};
    for (const V2d q : k)
        if (f.inside(q) < -1) return {};
    for (std::size_t i = 1; i + 1 < k.size(); ++i)
        if (dot(norm(k[i] - k[i - 1]), norm(k[i + 1] - k[i])) < 0.17) return {}; // (80 degrees at once)
    for (std::size_t i = 0; i + 1 < k.size(); ++i)
        for (std::size_t j = i + 2; j + 1 < k.size(); ++j) {
            const V2d p = k[i], q = k[i + 1], u = k[j], v = k[j + 1];
            if (cross(q - p, u - p) * cross(q - p, v - p) < 0 && cross(v - u, p - u) * cross(v - u, q - u) < 0) return {};
        }
    return k;
}

std::string count_of(int n, const char* what) { return n > 0 ? std::to_string(n) + " " + what + ", " : std::string(); }

} // namespace

double likeness(const JunctionResult& r, const CrossSeen& seen) {
    if (!r.error.empty()) return 0;
    const Field f(r, seen);
    return f.like(f.points(f.draw(r)));
}

CrossFit fit_crossing(const std::vector<map::SplineInst>& arms, const std::filesystem::path& omsi_root, const JunctionParams& plain, const JunctionResult& plain_made,
                      const CrossSeen& seen, const std::function<double(const JunctionResult&, const JunctionParams&)>& worse, int most_tries) {
    CrossFit out;
    out.prm = plain;
    if (!plain_made.error.empty() || plain_made.arms.empty()) return out;
    // (a big one takes a good part of a second to make once)
    const int most = (std::max)(2, plain_made.mesh.vertices.size() > 8000 ? most_tries / 2 : most_tries);
    Search f(arms, omsi_root, plain, plain_made, seen, worse, most);
    out.like_before = out.like = f.best.like;
    if (f.field.told() < 0.12) {
        out.why = "the photo does not tell";
        return out;
    }
    const auto& A = plain_made.arms;
    const std::size_t n = A.size();
    const bool ring = plain.kind == 1;
    std::string why;

    // ---- the corners ----
    if (!ring && n >= 3 && plain_made.corners.size() == n) {
        struct Value {
            float radius = 0.f;
            bool kerb = false; // the very line seen
        };
        std::vector<std::vector<Value>> values(n);
        std::vector<std::vector<V2d>> kerb(n);
        std::vector<float> now(n);
        Places c(f, n);
        std::vector<char> bends(n, 0);
        std::vector<V2d> mid(n);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& k = plain_made.corners[i];
            const V2d da = way_out(A[i]), db = way_out(A[(i + 1) % n]);
            const double ang = std::atan2(cross(da, db), dot(da, db));
            bends[i] = ang > 0.35 && ang < 2.8;
            c.ends[i] = static_cast<int>(i);
            mid[i] = {k.x, k.y};
            if (const V2d apex{k.ax, k.ay}; bends[i] && len(apex - mid[i]) < 15) mid[i] = apex;
            now[i] = i < plain.corner_radii.size() && plain.corner_radii[i] > 0.f ? plain.corner_radii[i] : plain.corner_radius;
        }
        for (int y = 0; y < f.field.height(); ++y)
            for (int x = 0; x < f.field.width(); ++x) {
                const V2d q = f.field.middle(x, y);
                double least = 20;
                for (std::size_t i = 0; i < n; ++i)
                    if (const double d = len(q - mid[i]); d < least) least = d, c.region[f.field.id(x, y)] = bends[i] ? static_cast<int>(i) : -1;
            }
        c.set = [&](JunctionParams& q, int i, int v) {
            const auto k = static_cast<std::size_t>(i);
            const Value& a = values[k][static_cast<std::size_t>(v)];
            if (a.kerb) {
                put_kerb(q, n, k, kerb[k]);
                return;
            }
            put_kerb(q, n, k, {});
            if (q.corner_radii.size() != n) q.corner_radii.resize(n, 0.f);
            q.corner_radii[k] = a.radius;
        };
        // one value for every corner that has another to try; -1 where it would be much the same as one tried already
        const auto all = [&](const auto& of) {
            std::vector<int> v(n, -1);
            for (std::size_t i = 0; i < n; ++i) {
                if (!bends[i]) continue;
                Value a;
                if (!of(i, a)) continue;
                if (!a.kerb) {
                    a.radius = (std::clamp)(a.radius, 0.8f, 40.f);
                    bool had = std::fabs(a.radius - now[i]) < 0.3f + 0.04f * now[i];
                    for (const auto& b : values[i]) had |= !b.kerb && std::fabs(a.radius - b.radius) < 0.25f + 0.04f * b.radius;
                    if (had) continue;
                }
                values[i].push_back(a);
                v[i] = static_cast<int>(values[i].size()) - 1;
            }
            return v;
        };
        const bool told = seen.corners.size() == n;
        const auto read = [&](std::size_t i) { return told && seen.corners[i].sure >= 0.25f && seen.corners[i].radius > 0.5f ? seen.corners[i].radius : now[i]; };
        c.look(all([&](std::size_t i, Value& a) { return a.radius = read(i), true; }));
        c.look(all([&](std::size_t i, Value& a) { return a.radius = read(i) * 1.45f + 0.5f, true; }));
        c.look(all([&](std::size_t i, Value& a) { return a.radius = read(i) * 0.65f, true; }));
        // the smallest or the widest so far did best: on that way
        for (int k = 0; k < 2 && f.room(6); ++k) { // (some left for the kerbs' own lines and the islands)
            const auto on = all([&](std::size_t i, Value& a) {
                if (c.pick[i] < 0) return false;
                const float r = values[i][static_cast<std::size_t>(c.pick[i])].radius;
                const auto [lo, hi] = std::minmax_element(values[i].begin(), values[i].end(), [](const Value& x, const Value& y) { return x.radius < y.radius; });
                if (r > lo->radius && r < hi->radius) return false;
                a.radius = r < now[i] ? r * 0.6f : r * 1.5f;
                return true;
            });
            if (!c.look(on)) break;
        }
        // finer round the best, for as long as that helps
        for (const float k : {0.22f, 0.10f}) {
            if (!f.room(7)) break;
            const auto had = c.gain;
            const auto at = [&](std::size_t i, float m, Value& a) {
                a.radius = (c.pick[i] >= 0 ? values[i][static_cast<std::size_t>(c.pick[i])].radius : now[i]) * m;
                return true;
            };
            const auto up = all([&](std::size_t i, Value& a) { return at(i, 1.f + k, a); }), down = all([&](std::size_t i, Value& a) { return at(i, 1.f - k, a); });
            c.look(up), c.look(down);
            double more = 0;
            for (std::size_t i = 0; i < n; ++i) more += c.gain[i] - had[i];
            if (more < kLeast) break;
        }
        // the very line of the kerb, where it says clearly more than a round corner
        if (JunctionParams can; told && put_kerb(can, n, 0, {})) {
            for (std::size_t i = 0; i < n; ++i)
                if (bends[i] && seen.corners[i].sure >= 0.4f) {
                    kerb[i] = clean_kerb(seen.corners[i].kerb, A[i], A[(i + 1) % n], {plain_made.corners[i].ax, plain_made.corners[i].ay}, f.field);
                    // (far from any kerb there is: that of a car park or a yard as grey as the road)
                    const int r = static_cast<int>(4.5 / seen.cell);
                    const auto by_edge = [&](V2d q) {
                        int cx = 0, cy = 0;
                        if (!f.field.cell_of(q, cx, cy)) return true;
                        bool road = false, other = false;
                        for (int y = (std::max)(0, cy - r); y <= (std::min)(f.field.height() - 1, cy + r); y += 2)
                            for (int x = (std::max)(0, cx - r); x <= (std::min)(f.field.width() - 1, cx + r); x += 2) {
                                if ((x - cx) * (x - cx) + (y - cy) * (y - cy) > r * r) continue;
                                (f.best.built[f.field.id(x, y)] == kRoad ? road : other) = true;
                                if (road && other) return true;
                            }
                        return false;
                    };
                    if (!std::all_of(kerb[i].begin(), kerb[i].end(), by_edge)) kerb[i].clear();
                }
            c.look(all([&](std::size_t i, Value& a) { return a.kerb = !kerb[i].empty(); }), kKerb);
        }
        const int put = c.put(kLeast);
        int kerbs = 0;
        for (const auto& t : c.taken) kerbs += values[static_cast<std::size_t>(t[0])][static_cast<std::size_t>(t[1])].kerb;
        why += count_of(put - kerbs, "corners") + count_of(kerbs, "kerbs as seen");
    }

    // ---- the mouths: how wide each road comes in, and how far to one side ----
    if (!ring && n >= 2 && seen.arms.size() == n && f.room(2)) {
        Places c(f, n);
        std::vector<std::pair<float, float>> edge(n);
        std::vector<int> v(n, -1);
        constexpr float kIn = 6.f;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& a = A[i];
            const auto& s = seen.arms[i];
            c.ends[i] = static_cast<int>(i);
            const float mid = 0.5f * (a.u_l + a.u_r) + s.offset, half = 0.5f * s.width, was = 0.5f * (a.u_r - a.u_l);
            // (narrower than the map has it is as a rule its parked cars; the narrow ones of the map, 3 m, are 6 to 9)
            if (s.width_sure < 0.45f || half < 0.85f * was || half > 1.6f * was + 2.2f || std::fabs(s.offset) > 0.6f * was + 0.6f) continue;
            if (std::fabs(mid - half - a.u_l) < 0.35f && std::fabs(mid + half - a.u_r) < 0.35f) continue; // (as it is)
            edge[i] = {mid - half, mid + half};
            v[i] = 0;
        }
        for (int y = 0; y < f.field.height(); ++y)
            for (int x = 0; x < f.field.width(); ++x) {
                const V2d q = f.field.middle(x, y);
                double least = 14;
                for (std::size_t i = 0; i < n; ++i) {
                    const V2d d = way_out(A[i]), e = q - mouth_of(A[i]);
                    const double in = -dot(e, d), u = dot(e, right_of(d));
                    if (in > -0.5 && in < least && u > A[i].u_l - 6 && u < A[i].u_r + 6) least = in, c.region[f.field.id(x, y)] = static_cast<int>(i);
                }
            }
        c.set = [&](JunctionParams& q, int i, int) {
            const auto k = static_cast<std::size_t>(i);
            put_mouth(opt_of(q, A[k].spline_id), edge[k].first, edge[k].second, kIn);
        };
        if (editor::JunctionArmOpt can{}; put_mouth(can, 0.f, 0.f, 0.f) && c.look(v)) why += count_of(c.put(kLeast), "mouths");
    }

    // ---- the islands seen ----
    if (!ring && n >= 3 && f.room(2)) {
        std::vector<const CrossSeen::Island*> is;
        JunctionParams can;
        for (const auto& i : seen.islands) {
            if (i.sure < 0.5f || i.rim.size() < 3) continue;
            std::size_t on = 0; // (one at the road's edge is a piece of sidewalk: the corners' business)
            for (const V2d q : i.rim) {
                int x = 0, y = 0;
                on += f.field.cell_of(q, x, y) && f.best.built[f.field.id(x, y)] == kRoad;
            }
            if (on * 100 < i.rim.size() * 85) continue;
            int in = 0, roof = 0; // (a red bike lane, a kiosk)
            for (int y = 0; y < f.field.height(); ++y)
                for (int x = 0; x < f.field.width(); ++x) {
                    if (f.field.ground(x, y) == Ground::unknown) continue;
                    const V2d q = f.field.middle(x, y);
                    bool inside = false;
                    for (std::size_t a = 0, b = i.rim.size() - 1; a < i.rim.size(); b = a++) {
                        const V2d u = i.rim[a], w = i.rim[b];
                        if ((u.y > q.y) != (w.y > q.y) && q.x < (w.x - u.x) * (q.y - u.y) / (w.y - u.y) + u.x) inside = !inside;
                    }
                    in += inside, roof += inside && f.field.ground(x, y) == Ground::roof;
                }
            if (roof * 10 < in * 3 && put_island(can, i)) is.push_back(&i);
        }
        if (!is.empty() && is.size() <= 24) {
            Places c(f, is.size());
            for (std::size_t i = 0; i < is.size(); ++i) {
                V2d lo = is[i]->rim[0], hi = lo;
                for (const V2d q : is[i]->rim) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
                for (int y = 0; y < f.field.height(); ++y)
                    for (int x = 0; x < f.field.width(); ++x)
                        if (const V2d q = f.field.middle(x, y); q.x > lo.x - 1 && q.y > lo.y - 1 && q.x < hi.x + 1 && q.y < hi.y + 1) c.region[f.field.id(x, y)] = static_cast<int>(i);
            }
            c.set = [&](JunctionParams& q, int i, int) {
                put_island(q, *is[static_cast<std::size_t>(i)]);
            };
            if (c.look(std::vector<int>(is.size(), 0))) why += count_of(c.put(kIsland), "islands");
        }
    }

    // ---- what the crossing tool may add or leave out: one at a time, each kept only if it shows ----
    if (!ring && n >= 3) {
        const double least = seen.islands.empty() ? kMore : kLeast * 2;
        const auto flip = [&](const char* name, double gain, const auto& change) {
            JunctionParams q = f.best.p;
            if (!f.room() || !change(q)) return false;
            if (!f.attempt(q, gain, true)) return false;
            why += std::string(name) + ", ";
            return true;
        };
        const auto on_ground = [&] { return f.any ? f.best.r.from_ways : plain_made.from_ways; };
        if (on_ground()) { // (its islands are what lies between its streets: the tool's own only on one plate)
            flip("one plate", kMore, [](JunctionParams& q) { return q.ways_first = false, true; }) ||
                flip("one plate with islands", kMore, [](JunctionParams& q) {
                    const bool had = q.refuges && q.turn_islands;
                    q.ways_first = false, q.refuges = q.turn_islands = true;
                    return !had;
                });
        } else if (!f.best.p.ways.empty() && !f.best.p.ways_first) {
            flip("its streets' ground", kMore, [](JunctionParams& q) { return q.ways_first = true; });
        }
        if (!on_ground()) {
            flip(f.best.p.refuges ? "no islands" : "islands", least, [](JunctionParams& q) { return q.refuges = !q.refuges, true; });
            if (f.best.p.refuges) {
                flip(f.best.p.turn_islands ? "no turn islands" : "turn islands", least, [](JunctionParams& q) { return q.turn_islands = !q.turn_islands, true; });
                flip("painted islands", least, [](JunctionParams& q) { return q.island_style = 2, true; }) ||
                    flip("raised islands", least, [](JunctionParams& q) { return q.island_style = 1, true; });
            }
            if (std::any_of(A.begin(), A.end(), [](const auto& a) { return a.median; }))
                flip(f.best.p.median_ext ? "short median" : "long median", kLeast * 2, [](JunctionParams& q) { return q.median_ext = !q.median_ext, true; });
            if (std::any_of(A.begin(), A.end(), [](const auto& a) { return a.lanes_in >= 2; }))
                flip("slip lanes", kMore, [](JunctionParams& q) {
                    q.slip_lanes = q.refuges = q.turn_islands = true;
                    return true;
                });
        }
        // the road that runs through and bends: its kerbs run on from mouth to mouth
        if (n == 3 && f.best.p.main_roads.empty()) {
            std::size_t a = 0, b = 1;
            double far_ = 2;
            for (std::size_t i = 0; i < 3; ++i)
                if (const double d = dot(way_out(A[i]), way_out(A[(i + 1) % 3])); d < far_) far_ = d, a = i, b = (i + 1) % 3;
            const std::size_t side = 3 - a - b;
            const auto width = [&](std::size_t i) { return A[i].u_r - A[i].u_l; };
            if (far_ > -0.985 && far_ < -0.3 && (std::min)(width(a), width(b)) > width(side) - 0.5f)
                flip("main road", kMore, [&](JunctionParams& q) {
                    q.main_roads = {A[a].spline_id, A[b].spline_id};
                    return true;
                });
        }
    }

    // ---- a roundabout: its ring, a step this way or that ----
    if (ring && plain.ring_radius > 0.f) {
        const JunctionParams was = f.best.p;
        const auto keep = [&](JunctionParams& q) {
            return q.ring_width >= 0.75f * was.ring_width && q.ring_width >= 3.5f && q.ring_width <= 1.6f * was.ring_width && q.ring_radius - q.ring_width >= 0.8f &&
                   std::fabs(q.ring_radius - was.ring_radius) <= 5.f && std::hypot(q.ring_dx, q.ring_dy) <= 5.f;
        };
        using Step = void (*)(JunctionParams&, float);
        const Step kSteps[] = {
            // (smaller first: on 11 rings measured by hand the island came out 0.6 to 3.5 m too wide, never too small)
            [](JunctionParams& q, float d) { q.ring_radius -= d; },                    // the outer kerb (the island with it)
            [](JunctionParams& q, float d) { q.ring_width += d; },                     // the island alone
            [](JunctionParams& q, float d) { q.ring_radius += d, q.ring_width += d; }, // the outer kerb alone
            [](JunctionParams& q, float d) { q.ring_dx += d; },
            [](JunctionParams& q, float d) { q.ring_dy += d; },
            [](JunctionParams& q, float d) { q.flare = (std::max)(1.f, q.flare + 2 * d); },
        };
        int steps = 0;
        for (const float size_ : {1.5f, 0.75f}) {
            const int had = steps;
            for (const auto step : kSteps)
                for (const float sign : {1.f, -1.f}) {
                    bool better = false;
                    for (int k = 0; k < 3 && f.room(); ++k) {
                        JunctionParams q = f.best.p;
                        step(q, sign * size_);
                        if (!keep(q) || !f.attempt(q, kLeast)) break;
                        better = true, ++steps;
                    }
                    if (better) break;
                }
            if (steps == had) break;
        }
        if (steps) why += "ring " + std::to_string(steps) + " steps, ";
        JunctionParams q = f.best.p;
        q.splitters = !q.splitters;
        if (!q.dome && f.attempt(q, kMore)) why += q.splitters ? "splitters, " : "no splitters, ";
    }

    // ---- what is painted: where it is seen (the ground stays as it is) ----
    if (seen.arms.size() == n) {
        f.most = (std::max)(f.most, f.tried + 3); // (these are read, not searched for)
        const auto depth = [&](std::size_t i, float at) { return static_cast<float>(dot(mouth_of(A[i]), way_out(A[i]))) - at; };
        int zebras = 0, stops = 0, lanes = 0;
        const auto zebra = [&](JunctionParams& q) {
            zebras = stops = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const auto& s = seen.arms[i];
                editor::JunctionArmOpt o{};
                o.spline_id = A[i].spline_id;
                for (const auto& k : q.arm_opts)
                    if (k.spline_id == o.spline_id) o = k;
                const auto had = o.zebra_dep;
                bool change = false;
                float dep = A[i].zebra_dep, wide = 3.f;
                if (q.crossings && s.zebra && s.zebra_sure >= (had < 0.f ? 0.7f : 0.5f)) {
                    const float d = depth(i, s.zebra_at);
                    if (d > -5.f && d < 29.f) { // (the crossing tool goes 28.5 m in)
                        dep = (std::clamp)(d, 2.4f, 28.f);
                        o.zebra_dep = dep;
                        const float turn = std::fabs(s.zebra_turn) > 3.f && std::fabs(s.zebra_turn) < 40.f ? s.zebra_turn : 0.f;
                        const float band = s.zebra_wide > 1.8f && s.zebra_wide < 9.f && std::fabs(s.zebra_wide - wide) > 0.4f ? s.zebra_wide : 0.f;
                        const bool put = put_zebra(o, turn, band);
                        if (put && band > 0.f) wide = band;
                        change = std::fabs(dep - A[i].zebra_dep) > 0.4f || (put && (turn != 0.f || band > 0.f));
                    }
                } else if (q.crossings && !s.zebra && s.zebra_sure >= 0.7f && dep > 0.f) { // (of 97 this takes off the crossings marked by hand, 87 are not there; one the map has is never this sure)
                    o.zebra_dep = -1.f, dep = 0.f;
                    change = true;
                }
                zebras += change;
                if (q.stop_lines && s.stop_sure >= 0.5f) {
                    const float d = depth(i, s.stop_at);
                    if (d > 0.3f && d < 28.f && (dep <= 0.f || d < dep - 0.5f * wide - 0.4f) && put_stop(o, d)) ++stops, change = true;
                }
                if (change) opt_of(q, A[i].spline_id) = o;
            }
            return zebras + stops > 0;
        };
        const auto arrows = [&](JunctionParams& q) { // (they are painted on the streets already: here, where each lane may go)
            lanes = 0;
            const bool right = plain_made.right_hand;
            for (std::size_t i = 0; i < n && !ring && n >= 3; ++i) {
                const auto& s = seen.arms[i];
                const auto& a = A[i];
                if (s.lanes.empty() || s.lanes.size() != a.in_sli.size()) continue;
                if (std::any_of(s.lanes.begin(), s.lanes.end(), [](const auto& l) { return l.sure < 0.6f || !(l.left || l.ahead || l.right); })) continue;
                if (std::any_of(q.lane_rules.begin(), q.lane_rules.end(), [&](const auto& r) { return r.spline_id == a.spline_id; })) continue; // (the map has them)
                ++lanes;
                editor::JunctionLaneRule rule{a.spline_id, {}};
                for (const auto& l : s.lanes) {
                    int m = (l.ahead ? editor::kMoveStraight : 0) | ((right ? l.right : l.left) ? editor::kMoveKerb : 0) | ((right ? l.left : l.right) ? editor::kMoveAcross : 0);
                    rule.moves.push_back(static_cast<std::uint8_t>(m & a.moves_possible)); // (0: as the crossing tool has it)
                }
                q.lane_rules.push_back(std::move(rule));
            }
            return lanes > 0;
        };
        JunctionParams q = f.best.p;
        const bool z = zebra(q), l = arrows(q);
        if (z || l) {
            bool ok = f.attempt(q, -0.004, l);
            if (!ok && z && l) {
                q = f.best.p;
                (void)zebra(q);
                lanes = 0;
                ok = f.attempt(q, -0.004);
                if (!ok) {
                    q = f.best.p;
                    (void)arrows(q);
                    zebras = stops = 0;
                    ok = f.attempt(q, -0.004, true);
                }
            }
            if (ok) why += count_of(zebras, "zebras") + count_of(stops, "stop lines") + count_of(lanes, "roads' arrows");
        }
    }

    // ---- its lights stand where the photo has them ----
    const JunctionResult& now = f.any ? f.best.r : plain_made;
    if (!seen.lights.empty() && !now.signals.poles.empty()) {
        struct Pair {
            double d;
            std::size_t pole, light;
        };
        std::vector<Pair> v;
        for (std::size_t i = 0; i < now.signals.poles.size(); ++i) {
            const auto& p = now.signals.poles[i];
            if (p.host >= 0 || p.kind == 3) continue;
            for (std::size_t k = 0; k < seen.lights.size(); ++k) {
                int x = 0, y = 0;
                const double d = len(seen.lights[k] - V2d{p.x, p.y});
                if (d > (p.place ? 3 : 6) || !f.field.cell_of(seen.lights[k], x, y) || f.best.built[f.field.id(x, y)] == kRoad) continue; // (never on the road)
                v.push_back({d, i, k});
            }
        }
        std::sort(v.begin(), v.end(), [](const Pair& a, const Pair& b) { return a.d < b.d; });
        std::set<std::size_t> used, moved;
        auto poles = now.signals.poles;
        std::vector<JunctionParams::PoleOpt> po(poles.size());
        for (const auto& m : v) {
            if (used.count(m.light) || moved.count(m.pole)) continue;
            bool close = false; // (never onto another post)
            for (std::size_t i = 0; i < poles.size(); ++i) close |= i != m.pole && poles[i].host < 0 && len(seen.lights[m.light] - V2d{poles[i].x, poles[i].y}) < 1.0;
            if (close) continue;
            used.insert(m.light), moved.insert(m.pole);
            if (m.d < 0.3) continue;
            const float dx = static_cast<float>(seen.lights[m.light].x) - poles[m.pole].x, dy = static_cast<float>(seen.lights[m.light].y) - poles[m.pole].y;
            for (std::size_t i = 0; i < poles.size(); ++i)
                if (i == m.pole || poles[i].host == static_cast<int>(m.pole)) poles[i].x += dx, poles[i].y += dy; // (what hangs on it goes along)
            if (auto& q = poles[m.pole]; !q.over.empty()) { // (the heads on its arm stay over their lanes)
                const double h = q.heading_deg * 3.14159265358979 / 180.0, right = dx * std::cos(h) - dy * std::sin(h);
                for (float& o : q.over) o = (std::max)(1.4f, o - static_cast<float>(q.beam_left ? -right : right));
            }
            po[m.pole] = {true, poles[m.pole].x, poles[m.pole].y, poles[m.pole].z, 0};
        }
        editor::keep_apart(poles, now.signals.poles, po);
        const auto n_moved = std::count_if(po.begin(), po.end(), [](const auto& o) { return o.moved; });
        if (n_moved) {
            if (!f.any) f.best.r = plain_made, f.any = true;
            f.best.r.signals.poles = std::move(poles);
            if (f.best.r.src) { // (the crossing's own note says so too, for the editor)
                auto note = std::make_shared<editor::JunctionNote>(*f.best.r.src);
                note->prm.pole_opts = std::move(po);
                f.best.r.src = std::move(note);
            }
            why += count_of(static_cast<int>(n_moved), "lights");
        }
    }

    out.tried = f.tried;
    if (f.any) {
        out.better = true;
        out.like = f.best.like;
        out.prm = std::move(f.best.p);
        out.made = std::move(f.best.r);
    }
    if (why.size() > 2) why.resize(why.size() - 2);
    out.why = std::move(why);
    return out;
}

} // namespace omsi::routegen
