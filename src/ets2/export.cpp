// An OMSI map as a mod of Euro Truck Simulator 2: a map of its own in real size. Streets become the game's own streets (so its
// traffic and its GPS know them) laid along OMSI's splines, and the ground its terrain, both written as the map editor does.
#include "ets2/archive.hpp"
#include "ets2/goods.hpp"
#include "ets2/job.hpp"
#include "ets2/omsi_io.hpp"
#include "ets2/sector.hpp"
#include "omsi/export_papers.hpp"
#include "omsi/path_utf8.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace {
namespace fs = std::filesystem;

constexpr double kDeg = 180.0 / kPi;
constexpr double kHalf = 27.0;     // a strip of ground: 1, 1, 1, 2, 6, 6 and 10 m of rows to each side, as long as a tile
constexpr double kShoulder = 11.0; // ground a street brings with it at each side: 1, 1, 1, 2 and 6 m

struct Out {
    const ExportOptions& opt;
    Job job;
    om::Map m;
    std::string name;
    fs::path dir, made_zip;
    bool made = false;
    double ox = 0, oy = 0; // taken off OMSI's metres, so that the map is round the middle of the game's
    std::vector<Item> items;
    std::unordered_map<u64, Node> nodes;
    u64 next = 0;
    double metres = 0;
    int n_roads = 0, one_way = 0, wide = 0, n_objects = 0, n_trees = 0, n_cross = 0;
    std::optional<Goods> goods;
    fs::path models_dir;
    bool made_models = false;
    export_papers::Papers papers;

    Out(const ExportOptions& o, Progress& p) : opt(o), job(p) {}

    [[nodiscard]] V3 to_game(const V3& p) const { return {p.x - ox, p.z, -(p.y - oy)}; }
    [[nodiscard]] double ground(double gx, double gz, bool* there = nullptr) const { // at a place of the game
        double z = 0;
        const double x = gx + ox, y = oy - gz;
        const bool ok = m.ground(x, y, z);
        if (!ok) { // just out of the map: as high as its edge there
            const auto k = m.key_at(x, y);
            double near = 1e18;
            for (int i = -1; i <= 1; ++i)
                for (int j = -1; j <= 1; ++j) {
                    const om::Key o{k.first + i, k.second + j};
                    if (!m.tiles.count(o)) continue;
                    const double cx = std::clamp(x, o.first * m.tile_m + 1e-6, (o.first + 1) * m.tile_m - 1e-6), cy = std::clamp(y, o.second * m.tile_m + 1e-6, (o.second + 1) * m.tile_m - 1e-6);
                    if (const double d = std::hypot(cx - x, cy - y); d < near) near = d, (void)m.ground(cx, cy, z);
                }
        }
        if (there) *there = ok;
        return z;
    }
    u64 uid() { return ++next; }

    // the box round an item, in the game's five directions
    static void bound(Item& it, const std::vector<V3>& pts, double pad) {
        for (int i = 0; i < 5; ++i) it.lo[i] = 1e9f, it.hi[i] = -1e9f;
        for (const V3& p : pts) {
            const double v[5] = {p.x, p.y, p.z, (p.x + p.z) * std::sqrt(0.5), (p.x - p.z) * std::sqrt(0.5)};
            for (int i = 0; i < 5; ++i) {
                it.lo[i] = std::min(it.lo[i], static_cast<float>(v[i] - pad));
                it.hi[i] = std::max(it.hi[i], static_cast<float>(v[i] + pad));
            }
        }
    }
    u64 node(const V3& p, const V3& d) {
        Node n;
        n.uid = uid();
        n.pos = {std::round(p.x * 256) / 256, std::round(p.y * 256) / 256, std::round(p.z * 256) / 256};
        n.rot = quat_along(d);
        nodes[n.uid] = n;
        return n.uid;
    }

    // ---- streets

    struct Piece {
        const om::Spline* s;
        double from; // metres of the chain before it
    };
    struct Chain {
        std::vector<Piece> p;
        double len = 0;
        double half = 4; // of what is drawn
        double shift = 0;
        bool turned = false;      // gone along from its end
        u64 ends[2]{};            // the nodes of the crossings at its start and its end
        [[nodiscard]] V3 at(double s) const {
            if (turned) s = len - s;
            const Piece& q = piece(s);
            return q.s->at(s - q.from, shift);
        }
        [[nodiscard]] V3 dir(double s) const {
            if (turned) s = len - s;
            const Piece& q = piece(s);
            const double h = q.s->heading_at(s - q.from) / kDeg;
            return unit(V3{std::sin(h), std::cos(h), q.s->slope_at(s - q.from)}) * (turned ? -1.0 : 1.0);
        }
        [[nodiscard]] const Piece& piece(double s) const {
            std::size_t i = 0;
            while (i + 1 < p.size() && p[i + 1].from <= s + 1e-9) ++i;
            return p[i];
        }
    };
    std::vector<Chain> chains;
    std::map<std::string, om::Profile> slis;

    void find_chains() {
        std::unordered_map<int, const om::Spline*> by;
        std::vector<const om::Spline*> use;
        std::map<std::string, bool> missing;
        for (const auto& [k, t] : m.tiles)
            for (const auto& s : t.splines) {
                auto it = slis.find(s.sli);
                if (it == slis.end()) {
                    om::Profile p;
                    const fs::path f = om::find_file(opt.omsi_root, s.sli);
                    if (f.empty() || !om::read_sli(f, p)) missing[s.sli] = true;
                    it = slis.emplace(s.sli, p).first;
                }
                int cars = 0;
                for (const auto& l : it->second.lanes) cars += l.type == 0;
                if (!cars) {
                    if (missing.count(s.sli)) job.skip("Splines sin su archivo", "No está el .sli en tu OMSI.");
                    else job.skip("Veredas, vías, muros y otros splines", "No son calles para vehículos.");
                    continue;
                }
                by[s.id] = &s;
                use.push_back(&s);
            }
        const auto joins = [&](const om::Spline* a, const om::Spline* b) {
            if (a->sli != b->sli || a->mirror != b->mirror) return false;
            const V3 e = a->at(a->length);
            return std::hypot(e.x - b->x, e.y - b->y) < 0.1 && std::abs(e.z - b->z) < 0.1 && std::abs(std::remainder(a->heading_at(a->length) - b->heading, 360.0)) < 2;
        };
        std::unordered_map<int, bool> done;
        const auto next_of = [&](const om::Spline* a) -> const om::Spline* {
            const auto it = by.find(a->next);
            return it != by.end() && it->second != a && joins(a, it->second) ? it->second : nullptr;
        };
        const auto prev_of = [&](const om::Spline* a) -> const om::Spline* {
            const auto it = by.find(a->prev);
            return it != by.end() && it->second != a && joins(it->second, a) ? it->second : nullptr;
        };
        for (const om::Spline* s : use) {
            if (done[s->id]) continue;
            const om::Spline* a = s;
            for (std::size_t guard = 0; guard < use.size(); ++guard) {
                const auto* p = prev_of(a);
                if (!p || p == s || done[p->id]) break;
                a = p;
            }
            Chain c;
            for (const om::Spline* q = a; q && !done[q->id]; q = next_of(q)) {
                done[q->id] = true;
                c.p.push_back({q, c.len});
                c.len += q->length;
            }
            const om::Profile& p = slis[a->sli];
            double l = 1e9, r = -1e9;
            bool fwd = false, back = false;
            int lanes = 0;
            for (const auto& k : p.lanes) {
                if (k.type != 0) continue;
                l = std::min(l, k.at - k.width / 2);
                r = std::max(r, k.at + k.width / 2);
                fwd = fwd || k.dir != 1;
                back = back || k.dir != 0;
                ++lanes;
            }
            c.half = (r - l) / 2;
            c.shift = (r + l) / 2 * (a->mirror ? -1 : 1); // (on the middle of its lanes: a .sli's own middle can be a kerb)
            one_way += !(fwd && back);
            wide += lanes > 2;
            if (c.len > 1) chains.push_back(std::move(c));
        }
    }

    static std::vector<u32> none(std::size_t n) { return std::vector<u32>(n, 0); }
    Grid grid(int rows, int cols) const {
        Grid g;
        g.materials = {{token(opt.ground), 0}};
        g.colors = {0x00ffffff};
        g.rows = static_cast<u16>(rows);
        g.cols = static_cast<u16>(cols);
        g.quads = none(static_cast<std::size_t>(rows * cols));
        return g;
    }

    void road(const Chain& c, double a, double b, u64 na, u64 nb) {
        Item it;
        it.type = kRoad;
        it.uid = uid();
        it.name = token(opt.road_look);
        it.nodes = {na, nb};
        it.material = token("0");
        it.dist = 90;
        // no bumps in the ground, no sidewalk, more points along, and nothing unseen that stops who leaves the street
        it.flags = 0x0au | 0x0fu << 8 | (0x01u | 0x08u) << 24;
        const Node &n0 = nodes[na], &n1 = nodes[nb];
        it.length = way_length(n0.pos, n0.rot.rotate({0, 0, -1}), n1.pos, n1.rot.rotate({0, 0, -1}));
        Side& r = it.side[0]; // (a street that is one piece takes all of this from its right)
        r.variant = token(opt.road_variant);
        r.look = token(opt.road_color);
        r.edge_r = r.edge_l = token(opt.road_edge);
        const Way w(n0, n1, it.length);
        const int cols = (static_cast<int>(it.length / 15) + 1) * 3, rows = rows_for(kShoulder);
        std::vector<V3> pts;
        for (int k = 0; k < 2; ++k) {
            Side& s = it.side[k];
            s.profile = token("profile0");
            s.size = opt.terrain ? kShoulder : 0;
            s.grid = grid(opt.terrain ? rows : 0, opt.terrain ? cols : 0);
            if (!opt.terrain) continue;
            for (int q = 0; q <= cols; ++q) {
                const double t = static_cast<double>(q) / cols;
                const V3 p = w.at(t), d = unit({w.dir(t).x, 0, w.dir(t).z});
                const V3 out = V3{-d.z, 0, d.x} * (k ? -1.0 : 1.0); // to the right of the way, or the left
                double at = std::max(c.half, 5.0);
                for (int y = 1; y <= rows; ++y) {
                    at += row_width(static_cast<std::size_t>(y - 1));
                    const V3 e = p + out * at;
                    bool there = false;
                    const double g = ground(e.x, e.z, &there);
                    if (!there) continue;
                    double up = g - p.y;
                    if (std::abs(up) > 6) up = up > 0 ? 0.5 : -1.5; // a bridge or a tunnel: its edge only
                    else if (y == 1) up = std::clamp(up, -0.15, 0.1);
                    else if (y == rows) up -= 0.4; // under the big ground, where it ends
                    pts.push_back({e.x, p.y + up, e.z});
                    if (std::abs(up) > 0.01) s.grid.offsets.push_back({static_cast<u16>(y), static_cast<u16>(q), {0, up, 0}});
                }
            }
        }
        for (int q = 0; q <= 8; ++q) pts.push_back(w.at(q / 8.0));
        bound(it, pts, c.half + 2);
        nodes[na].fwd = it.uid;
        nodes[na].flags |= 1;
        nodes[nb].back = it.uid;
        metres += b - a;
        ++n_roads;
        items.push_back(std::move(it));
    }

    void streets() {
        std::size_t done = 0;
        for (const Chain& c : chains) {
            job.stage("Haciendo las calles", 0.15f + 0.3f * static_cast<float>(done++) / static_cast<float>(chains.size()));
            const auto fits = [&](double a, double b) {
                const V3 p0 = c.at(a), p1 = c.at(b), d0 = c.dir(a), d1 = c.dir(b);
                if (dot(d0, d1) < 0.5) return false;
                Node n0, n1;
                n0.pos = p0;
                n1.pos = p1;
                const double len = way_length(p0, d0, p1, d1);
                Way w(n0, n1, len);
                w.t0 = d0 * len;
                w.t1 = d1 * len;
                const int n = std::max(8, static_cast<int>((b - a) / 5));
                for (int k = 1; k < n; ++k) {
                    const V3 q = c.at(a + (b - a) * k / n), d = c.dir(a + (b - a) * k / n);
                    double near = 1e18; // from the street to the cubic, along neither
                    for (int j = -3; j <= 3; ++j) {
                        const V3 e = w.at(std::clamp((k + j * 0.15) / n, 0.0, 1.0)) - q;
                        near = std::min(near, length(e - d * dot(e, d)));
                    }
                    if (near > 0.08) return false;
                }
                return true;
            };
            double a = 0;
            u64 na = c.ends[0] ? c.ends[0] : node(to_game(c.at(0)), to_dir(c.dir(0)));
            while (a < c.len - 0.01) {
                const double most = std::min(c.len, a + 150);
                double b = most;
                if (!fits(a, most)) {
                    double lo = std::min(c.len, a + 2), hi = most;
                    for (int k = 0; k < 9; ++k) {
                        const double mid = (lo + hi) / 2;
                        (fits(a, mid) ? lo : hi) = mid;
                    }
                    b = lo;
                }
                if (c.len - b < 2) b = c.len; // (no crumb at the end)
                const u64 nb = b == c.len && c.ends[1] ? c.ends[1] : node(to_game(c.at(b)), to_dir(c.dir(b)));
                road(c, a, b, na, nb);
                na = nb;
                a = b;
            }
        }
    }
    static V3 to_dir(const V3& d) { return {d.x, d.z, -d.y}; }

    // ---- crossings: an OMSI object with ways for cars that streets end at, as a prefab of its own

    static constexpr double kLane = 2.25; // from the middle of the chosen street to that of its lane
    struct Arm {
        std::size_t chain = 0;
        bool end = false; // the chain ends here; else it starts here
        V3 pos, dir;      // OMSI's axes; dir: into the crossing
    };
    struct Joint {
        const om::Object* ob = nullptr;
        Good* good = nullptr;
        double z = 0;
        std::vector<Arm> arms;
        std::vector<std::array<int, 3>> routes; // from, to, light
        std::size_t origin = 0;
    };
    [[nodiscard]] double height_of(const om::Object& o, const om::Sco& s) const {
        double g = 0;
        if (!s.absheight) (void)m.ground(o.x, o.y, g);
        return o.z + g;
    }
    std::vector<Joint> joints;
    std::unordered_map<const om::Object*, bool> as_joint;

    void find_crossings() {
        std::unordered_multimap<u64, std::pair<std::size_t, bool>> ends; // by squares of 20 m
        const auto square = [](double x, double y) { return static_cast<u64>(static_cast<u32>(static_cast<i32>(std::floor(x / 20)))) << 32 | static_cast<u32>(static_cast<i32>(std::floor(y / 20))); };
        for (std::size_t i = 0; i < chains.size(); ++i)
            for (const bool e : {false, true}) {
                const V3 p = chains[i].at(e ? chains[i].len : 0);
                ends.emplace(square(p.x, p.y), std::pair{i, e});
            }
        std::map<std::pair<std::size_t, bool>, bool> taken;
        for (const auto& [key, t] : m.tiles)
            for (const om::Object& o : t.objects) {
                job.check();
                Good& g = goods->object(o.sco);
                if (g.kind != Good::Crossing) continue;
                Joint j;
                j.ob = &o;
                j.good = &g;
                j.z = height_of(o, g.sco);
                struct Leg {
                    V3 a, b;
                    int light;
                };
                std::vector<Leg> legs;
                const double c = std::cos(-o.rot / kDeg), s = std::sin(-o.rot / kDeg);
                const auto world = [&](const V3& p) { return V3{o.x + p.x * c - p.y * s, o.y + p.x * s + p.y * c, j.z + p.z}; };
                for (const auto& p : g.sco.paths) {
                    if (p.type != 0 || !(p.length > 0.01)) continue;
                    const om::Spline l = p.line();
                    const V3 a = world(l.at(0)), b = world(l.at(l.length));
                    if (p.dir != 1) legs.push_back({a, b, p.light});
                    if (p.dir != 0) legs.push_back({b, a, p.light});
                }
                const auto at_arm = [&](const Arm& a, const V3& p) {
                    const V3 d = p - a.pos;
                    return std::abs(d.x * a.dir.x + d.y * a.dir.y) < 2 && std::abs(d.x * a.dir.y - d.y * a.dir.x) < chains[a.chain].half + 1 && std::abs(d.z) < 1.5;
                };
                for (const Leg& l : legs)
                    for (const V3& p : {l.a, l.b})
                        for (int i = -1; i <= 1; ++i)
                            for (int k = -1; k <= 1; ++k) {
                                const auto [from, to] = ends.equal_range(square(p.x + 20 * i, p.y + 20 * k));
                                for (auto e = from; e != to; ++e) {
                                    if (taken.count(e->second)) continue;
                                    const Chain& q = chains[e->second.first];
                                    Arm a{e->second.first, e->second.second, q.at(e->second.second ? q.len : 0), q.dir(e->second.second ? q.len : 0) * (e->second.second ? 1.0 : -1.0)};
                                    if (!at_arm(a, p)) continue;
                                    taken[e->second] = true;
                                    j.arms.push_back(a);
                                }
                            }
                // from each end to which others its ways lead
                for (std::size_t from = 0; from < j.arms.size(); ++from) {
                    std::vector<int> light(legs.size(), -2);
                    std::vector<std::size_t> todo;
                    for (std::size_t i = 0; i < legs.size(); ++i)
                        if (at_arm(j.arms[from], legs[i].a)) light[i] = legs[i].light, todo.push_back(i);
                    std::map<int, int> to;
                    for (std::size_t q = 0; q < todo.size(); ++q) {
                        const Leg& l = legs[todo[q]];
                        bool out = false;
                        for (std::size_t a = 0; a < j.arms.size(); ++a)
                            if (at_arm(j.arms[a], l.b)) {
                                out = true;
                                if (a != from) to.emplace(static_cast<int>(a), light[todo[q]]);
                            }
                        if (out) continue;
                        for (std::size_t i = 0; i < legs.size(); ++i)
                            if (light[i] == -2 && length(legs[i].a - l.b) < 0.6) light[i] = light[todo[q]] >= 0 ? light[todo[q]] : legs[i].light, todo.push_back(i);
                    }
                    for (const auto& [a, l] : to) j.routes.push_back({static_cast<int>(from), a, l});
                }
                if (j.arms.size() < 2 || j.arms.size() > 5 || j.routes.empty()) {
                    for (const Arm& a : j.arms) taken.erase({a.chain, a.end});
                    if (j.arms.size() > 5) job.skip("Cruces de más de cinco calles", "Se puede manejar encima, pero el tránsito no los cruza.");
                    else job.skip("Cruces sin calles que lleguen a sus carriles", "Se puede manejar encima, pero el tránsito no los cruza.");
                    continue;
                }
                as_joint[&o] = true;
                joints.push_back(std::move(j));
            }
        // the game wants the first end of a prefab to be one a street arrives at
        std::map<std::size_t, bool> fixed; // streets that may not be turned any more
        for (const bool second : {false, true})
            for (Joint& j : joints) {
                std::size_t k = 0;
                while (k < j.arms.size() && !j.arms[k].end) ++k;
                if (!second) {
                    if (k < j.arms.size()) fixed[j.arms[k].chain] = true;
                    continue;
                }
                if (k == j.arms.size()) { // all of them leave it: one is gone along the other way
                    k = 0;
                    while (k + 1 < j.arms.size() && fixed.count(j.arms[k].chain)) ++k;
                    const std::size_t c = j.arms[k].chain;
                    fixed[c] = true;
                    chains[c].turned = !chains[c].turned;
                    for (Joint& q : joints)
                        for (Arm& a : q.arms)
                            if (a.chain == c) a.end = !a.end;
                }
                j.origin = k;
            }
        for (Joint& j : joints) { // (one may have been turned since)
            if (j.arms[j.origin].end) continue;
            for (std::size_t k = 0; k < j.arms.size(); ++k)
                if (j.arms[k].end) j.origin = k;
        }
    }

    void put_crossings() {
        for (Joint& j : joints) {
            job.check();
            // its ends in order round it, from the one that leads
            V3 mid;
            for (const Arm& a : j.arms) mid = mid + a.pos * (1.0 / static_cast<double>(j.arms.size()));
            std::vector<std::size_t> order(j.arms.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            const auto angle = [&](std::size_t i) { return std::atan2(j.arms[i].pos.x - mid.x, j.arms[i].pos.y - mid.y); };
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return angle(a) < angle(b); });
            std::rotate(order.begin(), std::find(order.begin(), order.end(), j.origin), order.end());
            std::vector<int> number(order.size());
            for (std::size_t i = 0; i < order.size(); ++i) number[order[i]] = static_cast<int>(i);

            const V3 zero = to_game({j.ob->x, j.ob->y, j.z});
            Crossing x;
            Item it;
            it.type = kPrefab;
            it.uid = uid();
            it.dist = 90;
            std::vector<V3> pts;
            for (const std::size_t i : order) {
                const Arm& a = j.arms[i];
                const V3 dir = unit(to_dir(a.dir));
                const u64 n = node(to_game(a.pos), a.end ? dir : dir * -1.0);
                (a.end ? nodes[n].fwd : nodes[n].back) = it.uid;
                if (a.end) nodes[n].flags |= 1;
                chains[a.chain].ends[a.end] = n;
                it.nodes.push_back(n);
                x.arms.push_back({nodes[n].pos - zero, dir});
                pts.push_back(nodes[n].pos);
            }
            const auto lane = [&](int arm, bool in, double ahead) {
                const auto& a = x.arms[static_cast<std::size_t>(arm)];
                const V3 f = unit({a.dir.x, 0, a.dir.z}), r{-f.z, 0, f.x};
                return a.pos + a.dir * ahead + r * (in ? kLane : -kLane);
            };
            const auto curve = [&](const V3& a, const V3& da, const V3& b, const V3& db) {
                Crossing::Curve c;
                c.a = a, c.b = b;
                c.ra = quat_along(da), c.rb = quat_along(db);
                c.length = way_length(a, da, b, db);
                return c;
            };
            std::map<int, int> in, out;
            double near = 1e9;
            for (const auto& a : x.arms)
                for (const auto& b : x.arms)
                    if (&a != &b) near = std::min(near, length(a.pos - b.pos));
            const double lead = std::clamp(near / 8, 0.3, 2.0);
            for (const auto& r : j.routes)
                for (const bool enter : {true, false}) {
                    const int a = number[static_cast<std::size_t>(r[enter ? 0 : 1])];
                    if ((enter ? in : out).count(a)) continue;
                    (enter ? in : out)[a] = static_cast<int>(x.curves.size());
                    const V3 d = x.arms[static_cast<std::size_t>(a)].dir;
                    auto c = enter ? curve(lane(a, true, 0), d, lane(a, true, lead), d) : curve(lane(a, false, lead), d * -1.0, lane(a, false, 0), d * -1.0);
                    (enter ? c.from : c.to) = a;
                    x.curves.push_back(c);
                }
            std::map<int, int> lights; // OMSI's number -> the prefab's
            for (const auto& r : j.routes) {
                const int a = number[static_cast<std::size_t>(r[0])], b = number[static_cast<std::size_t>(r[1])], k = static_cast<int>(x.curves.size());
                const V3 da = x.arms[static_cast<std::size_t>(a)].dir, db = x.arms[static_cast<std::size_t>(b)].dir * -1.0;
                auto c = curve(lane(a, true, lead), da, lane(b, false, lead), db);
                const double side = da.x * db.z - da.z * db.x; // > 0: to the right
                c.blinker = dot(da, db) > 0.85 ? 0 : side > 0 ? 8 : 16;
                c.prev = {in[a]};
                c.next = {out[b]};
                x.curves[static_cast<std::size_t>(in[a])].next.push_back(k);
                x.curves[static_cast<std::size_t>(out[b])].prev.push_back(k);
                if (r[2] >= 0) c.light = light(j.good->sco, r[2], x, a, lights);
                x.curves.push_back(c);
            }
            it.name = goods->crossing(x, j.good->copied ? turned(j, zero) : nullptr);
            it.variant = token("default");
            const Mesh ground_of = j.good->copied ? *turned(j, zero) : asphalt_mesh(x);
            sink_under(ground_of, zero, {});
            for (const auto& p : ground_of.points) pts.push_back(zero + V3{p.p[0], p.p[1], p.p[2]});
            bound(it, pts, 2);
            items.push_back(std::move(it));
            ++n_cross;
        }
    }
    Mesh turned_mesh; // the crossing's own model as it lies on the map
    const Mesh* turned(const Joint& j, const V3&) {
        turned_mesh = j.good->mesh;
        const Quat q = quat_yaw_pitch(-j.ob->rot / kDeg, 0);
        for (auto& p : turned_mesh.points)
            for (float* v : {p.p, p.n}) {
                const V3 r = q.rotate({v[0], v[1], v[2]});
                v[0] = static_cast<float>(r.x), v[1] = static_cast<float>(r.y), v[2] = static_cast<float>(r.z);
            }
        return &turned_mesh;
    }
    int light(const om::Sco& s, int n, Crossing& x, int arm, std::map<int, int>& known) {
        if (const auto i = known.find(n); i != known.end()) return i->second;
        if (static_cast<std::size_t>(n) >= s.lights.size()) return known[n] = -1;
        Crossing::Light l;
        double sum = 0, green = -1, last = 0;
        int before = -1;
        const auto& ph = s.lights[static_cast<std::size_t>(n)].phases;
        for (auto q = ph.rbegin(); q != ph.rend() && before < 0; ++q)
            if (q->second > 0) before = q->first;
        for (const auto& [p, d] : ph) {
            if (!(d > 0)) continue;
            if (p == 6 && before != 6) green = sum;
            l.times[p == 6 ? 0 : p == 9 ? 1 : p == 3 ? 3 : 2] += d;
            sum += last = d;
            before = p;
        }
        if (green < 0 || l.times[0] <= 0 || l.times[2] <= 0) {
            job.skip("Semáforos con un programa especial", "No tienen verde y rojo fijos: el cruce queda sin esas luces.");
            return known[n] = -1;
        }
        l.offset = std::fmod(sum - green, sum);
        l.type = 2;
        l.id = static_cast<u32>(x.lights.size());
        const auto& a = x.arms[static_cast<std::size_t>(arm)];
        const V3 f = unit({a.dir.x, 0, a.dir.z});
        l.pos = a.pos + V3{-f.z, 0, f.x} * 6.3;
        l.rot = quat_along(f);
        x.lights.push_back(l);
        return known[n] = static_cast<int>(l.id);
    }

    // ---- the other objects

    void objects() {
        const auto hung = om::read_attached(opt.omsi_root, opt.map_dir, m);
        std::vector<std::pair<const om::Object*, bool>> all; // whether its height is of the map
        for (const auto& [key, t] : m.tiles)
            for (const om::Object& o : t.objects) all.emplace_back(&o, false);
        for (const om::Object& o : hung) all.emplace_back(&o, true);
        for (const auto& [each, set] : all) {
                const om::Object& o = *each;
                job.check();
                if (as_joint.count(&o)) {
                    if (const Good& g = goods->object(o.sco); g.locked) job.replace(o.sco, "Está protegido: va algo simple del mismo tamaño o parecido.");
                    continue;
                }
                Good& g = goods->object(o.sco);
                job.skip("Faroles", "En Euro Truck no se puede poner su luz: quedan apagados.", g.sco.lamps > 0 ? 1 : 0);
                u64 name = g.token;
                // (a tree says its picture, its height and how wide it is: enough even where its .sco is not there)
                const bool tree = g.kind == Good::Tree || (g.missing && o.labels.size() >= 3 && std::atof(o.labels[1].c_str()) > 0.5 && std::atof(o.labels[2].c_str()) > 0);
                if (g.sco.stop) {
                    const V3 q = to_game({o.x, o.y, set ? o.z : height_of(o, g.sco)});
                    papers.stops.push_back({o.labels.empty() ? std::string() : o.labels[0], q.x, q.y, q.z});
                }
                if (g.kind == Good::None && !tree && !g.sco.stop) {
                    if (g.missing) job.replace(o.sco, "No está el .sco en tu OMSI.");
                    if (g.missing) job.skip("Objetos sin su archivo", "No está el .sco en tu OMSI.");
                    else if (!g.sco.editor_only) job.skip("Objetos sin modelo", "Sonidos, luces y otros que el juego no tiene, o que no se pudieron leer.");
                    continue;
                }
                if (g.sco.stop) name = goods->stop();
                else if (tree) {
                    const auto num = [&](std::size_t i, double other) {
                        const double v = i < o.labels.size() ? std::atof(o.labels[i].c_str()) : 0;
                        return v > 0 ? v : other;
                    };
                    const std::string p = lower(o.sco + "|" + g.sco.tree);
                    const bool needles = p.find("fir") != std::string::npos || p.find("pine") != std::string::npos || p.find("tanne") != std::string::npos || p.find("fichte") != std::string::npos || p.find("kiefer") != std::string::npos;
                    name = goods->tree(num(1, 9), num(2, 0.8), needles);
                    job.skip("Árboles", "Van con un árbol simple de Feditor de la misma altura.");
                    ++n_trees;
                } else if (g.kind == Good::Crossing) { // (one no street reaches: only its shape)
                    name = g.token = g.token ? g.token : goods->floor(g);
                    if (!name) continue;
                }
                if (g.locked) job.replace(o.sco, "Está protegido: va algo simple del mismo tamaño o parecido.");
                else if (!tree && !g.copied && !g.sco.stop)
                    job.skip("Objetos de otros autores", "No se copian sin su permiso: queda una caja o un piso liso del mismo tamaño.");
                const V3 at = to_game({o.x, o.y, set ? o.z : height_of(o, g.sco)});
                Item it;
                it.type = kModel;
                it.uid = uid();
                it.name = name;
                it.look = it.variant = token("default");
                it.dist = g.floor ? 90 : 50;
                const u64 n = node(at, {0, 0, -1});
                nodes[n].rot = quat_yaw_pitch(-o.rot / kDeg, -o.pitch / kDeg) * Quat{std::cos(o.bank / kDeg / 2), 0, 0, std::sin(o.bank / kDeg / 2)};
                nodes[n].fwd = it.uid;
                nodes[n].flags |= 1;
                it.nodes = {n};
                std::vector<V3> pts{at};
                const double r = tree ? 15 : g.sco.stop ? 3 : 0;
                if (!tree && !g.sco.stop)
                    for (int i = 0; i < 8; ++i) pts.push_back(at + nodes[n].rot.rotate({i & 1 ? g.lo.x : g.hi.x, i & 2 ? g.lo.y : g.hi.y, i & 4 ? g.lo.z : g.hi.z}));
                bound(it, pts, 1 + r);
                if (g.floor) sink_under(g.mesh, at, nodes[n].rot);
                items.push_back(std::move(it));
                ++n_objects;
            }
    }
    // the ground keeps under what one drives on
    void sink_under(const Mesh& me, const V3& at, const Quat& rot) {
        for (const auto& f : me.faces) {
            V3 p[3];
            const u32 c[3] = {f.a, f.b, f.c};
            for (int i = 0; i < 3; ++i) p[i] = at + rot.rotate({me.points[c[i]].p[0], me.points[c[i]].p[1], me.points[c[i]].p[2]});
            const V3 n = cross(p[2] - p[0], p[1] - p[0]);
            if (length(n) < 1e-6 || unit(n).y < 0.7) continue;
            const auto [x0, x1] = std::minmax({p[0].x, p[1].x, p[2].x});
            const auto [z0, z1] = std::minmax({p[0].z, p[1].z, p[2].z});
            if ((x1 - x0) * (z1 - z0) > 1e6) continue;
            const double d = (p[1].x - p[0].x) * (p[2].z - p[0].z) - (p[2].x - p[0].x) * (p[1].z - p[0].z);
            if (std::abs(d) < 1e-9) continue;
            for (double x = std::floor(x0); x <= x1 + 1; x += 1)
                for (double z = std::floor(z0); z <= z1 + 1; z += 1) {
                    const double px = x - p[0].x, pz = z - p[0].z;
                    const double u = (px * (p[2].z - p[0].z) - (p[2].x - p[0].x) * pz) / d, v = ((p[1].x - p[0].x) * pz - px * (p[1].z - p[0].z)) / d;
                    if (u < -0.02 || v < -0.02 || u + v > 1.02) continue;
                    const double y = p[0].y + u * (p[1].y - p[0].y) + v * (p[2].y - p[0].y);
                    if (std::abs(ground(x, z) - y) > 6) continue;
                    for (const auto& [ox2, oz2] : {std::pair{0, 0}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}}) {
                        const auto [it, fresh] = sunk.emplace(cell(x + ox2, z + oz2), static_cast<float>(y));
                        if (!fresh) it->second = std::min(it->second, static_cast<float>(y));
                    }
                }
        }
    }

    // ---- the ground

    std::unordered_map<u64, float> sunk; // by the metre: how high the ground may be where a street goes over it
    static u64 cell(double x, double z) { return static_cast<u64>(static_cast<u32>(static_cast<i32>(std::floor(x / 2)))) << 32 | static_cast<u32>(static_cast<i32>(std::floor(z / 2))); }
    void sink() {
        for (const Chain& c : chains)
            for (double s = 0; s <= c.len; s += 1.0) {
                const V3 p = to_game(c.at(s)), d = to_dir(c.dir(s));
                const double f = std::max(1e-9, std::hypot(d.x, d.z)), r = c.half + 3;
                if (std::abs(ground(p.x, p.z) - p.y) > 6) continue; // over a bridge, or under a hill
                for (double o = -r; o <= r; o += 1.0) {
                    const auto [it, fresh] = sunk.emplace(cell(p.x - d.z / f * o, p.z + d.x / f * o), static_cast<float>(p.y));
                    if (!fresh) it->second = std::min(it->second, static_cast<float>(p.y));
                }
            }
    }
    [[nodiscard]] double soil(double x, double z) const {
        double g = ground(x, z);
        if (const auto it = sunk.find(cell(x, z)); it != sunk.end()) g = std::min(g, static_cast<double>(it->second) - 0.4);
        return g;
    }
    void terrain() {
        sink();
        double x0 = 1e18, x1 = -1e18, z0 = 1e18, z1 = -1e18;
        for (const auto& t : m.tiles) {
            x0 = std::min(x0, t.first.first * m.tile_m - ox);
            x1 = std::max(x1, (t.first.first + 1) * m.tile_m - ox);
            z0 = std::min(z0, oy - (t.first.second + 1) * m.tile_m);
            z1 = std::max(z1, oy - t.first.second * m.tile_m);
        }
        const double kLong = m.tile_m;
        const int rows = rows_for(kHalf), cols = static_cast<int>(std::ceil(kLong / 4 - 1e-6));
        const int nx = static_cast<int>(std::ceil((x1 - x0) / kLong - 1e-6)), nz = static_cast<int>(std::ceil((z1 - z0) / (2 * kHalf)));
        for (int j = 0; j < nz; ++j) {
            job.stage("Haciendo el terreno", 0.45f + 0.35f * static_cast<float>(j) / static_cast<float>(nz));
            for (int i = 0; i < nx; ++i) {
                const double a = x0 + i * kLong, mid = z0 + (2 * j + 1) * kHalf;
                bool any = false; // (a map is seldom a rectangle)
                for (double u = 2; u < kLong && !any; u += 28)
                    for (const double v : {-25.0, 0.0, 25.0}) {
                        bool there = false;
                        (void)ground(a + u, mid + v, &there);
                        any = any || there;
                    }
                if (!any) continue;
                Item it;
                it.type = kTerrain;
                it.uid = uid();
                it.dist = 140;
                // no bumps, columns of 4 m, nothing unseen that stops who drives on it
                it.flags = 0x02u | 0x04u << 8 | 0xa0u << 16 | 0x02u << 24;
                const double h0 = soil(a, mid), h1 = soil(a + kLong, mid);
                const V3 d = V3{kLong, h1 - h0, 0};
                it.nodes = {node({a, h0, mid}, d), node({a + kLong, h1, mid}, d)};
                const Node &n0 = nodes[it.nodes[0]], &n1 = nodes[it.nodes[1]];
                it.length = length(n1.pos - n0.pos);
                const int real = static_cast<int>(std::ceil(it.length / 4 - 1e-4)); // (on a slope it is a little longer)
                const int nc = std::max(cols, real);
                std::vector<V3> pts;
                for (int k = 0; k < 2; ++k) {
                    Side& s = it.side[k];
                    s.size = kHalf;
                    s.profile = token("profile0");
                    s.grid = grid(rows, nc);
                    for (int q = 0; q <= nc; ++q) {
                        const V3 p = n0.pos + (n1.pos - n0.pos) * (static_cast<double>(q) / nc);
                        double at = 0;
                        for (int y = 0; y <= rows; ++y) {
                            const double z = mid + (k ? -at : at); // it looks to the east: its right is the south
                            const double h = soil(p.x, z), up = h - p.y;
                            pts.push_back({p.x, h, z});
                            if (std::abs(up) > 0.01) s.grid.offsets.push_back({static_cast<u16>(y), static_cast<u16>(q), {0, up, 0}});
                            if (y < rows) at += row_width(static_cast<std::size_t>(y));
                        }
                    }
                }
                bound(it, pts, 1);
                nodes[it.nodes[0]].fwd = it.uid;
                nodes[it.nodes[0]].flags = 1;
                nodes[it.nodes[1]].back = it.uid;
                items.push_back(std::move(it));
            }
        }
    }

    // ---- the mod

    static std::string quoted(const std::string& s) {
        std::string o = "\"";
        for (const char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (static_cast<u8>(c) >= 32) o += c;
        }
        return o + "\"";
    }
    void save() {
        job.stage("Escribiendo el mod", 0.85f);
        const auto put = [](const fs::path& p, const std::string& s) {
            if (!write_disk(p, s)) throw std::runtime_error("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.");
        };
        const std::string title = opt.title.empty() ? m.name : opt.title;
        put(dir / "manifest.sii", "SiiNunit\n{\nmod_package : .package_name\n{\n\tpackage_version: \"1.0\"\n\tdisplay_name: " + quoted(title) + "\n\tauthor: " + quoted(opt.author.empty() ? "Feditor" : opt.author) +
                                      "\n\tcategory[]: \"map\"\n\tdescription_file: \"mod_description.txt\"\n}\n}\n");
        put(dir / "mod_description.txt", title + "\n\nMade with Feditor, the free editor for OMSI 2, from an OMSI map. Its rights are its author's.\n");
        if (goods) {
            put(dir / "def" / "world" / ("model." + name + ".sii"), goods->models_sii());
            put(dir / "def" / "world" / ("prefab." + name + ".sii"), goods->prefabs_sii());
        }
        std::map<std::pair<int, int>, std::pair<std::vector<const Item*>, std::vector<const Item*>>> by;
        for (const Item& it : items) {
            V3 c;
            for (const u64 n : it.nodes) c = c + nodes.at(n).pos * (1.0 / static_cast<double>(it.nodes.size()));
            auto& s = by[{sector_at(c.x), sector_at(c.z)}];
            (it.type == kRoad || it.type == kPrefab ? s.first : s.second).push_back(&it);
        }
        for (const auto& [k, s] : by) {
            job.check();
            const fs::path stem = dir / "map" / name / sector_name(k.first, k.second);
            put(fs::path(stem).concat(".base"), write_items(s.first, nodes));
            put(fs::path(stem).concat(".aux"), write_items(s.second, nodes));
            put(fs::path(stem).concat(".snd"), write_items({}, nodes));
            put(fs::path(stem).concat(".data"), write_data(s.first));
            put(fs::path(stem).concat(".desc"), write_desc());
        }
        MapHeader h;
        h.id = next;
        if (!m.entries.empty()) {
            const auto& e = m.entries[0];
            h.start = to_game({e.x, e.y, e.z});
            h.start.y += 3;
            h.start_rot = quat_yaw_pitch(-e.heading / kDeg, 0);
        } else if (!items.empty()) {
            h.start = nodes.at(items[0].nodes[0]).pos + V3{0, 3, 0};
        }
        put(dir / "map" / (name + ".mbd"), write_mbd(h));
        put(dir / "LEEME.txt", "\xEF\xBB\xBF" + export_papers::readme(title));
        if (!opt.scs) return;
        job.stage("Armando el .scs", 0.95f);
        mz_zip_archive z{};
        if (!mz_zip_writer_init_heap(&z, 0, 1 << 20)) throw std::runtime_error("No se pudo armar el .scs.");
        bool ok = true;
        std::error_code ec;
        for (const auto& e : fs::recursive_directory_iterator(dir, ec)) {
            std::string s;
            if (!e.is_regular_file() || !read_disk(e.path(), s)) continue;
            std::string n = path_utf8(e.path().lexically_relative(dir));
            std::replace(n.begin(), n.end(), '\\', '/');
            ok = ok && mz_zip_writer_add_mem(&z, n.c_str(), s.data(), s.size(), MZ_BEST_SPEED);
        }
        void* p = nullptr;
        size_t n = 0;
        ok = ok && mz_zip_writer_finalize_heap_archive(&z, &p, &n);
        if (ok) {
            made_zip = fs::path(dir).concat(".scs");
            ok = write_disk(made_zip, std::string(static_cast<const char*>(p), n));
        }
        mz_free(p);
        mz_zip_writer_end(&z);
        if (!ok) throw std::runtime_error("No se pudo armar el .scs.");
    }

    void run() {
        std::error_code ec;
        job.stage("Leyendo el mapa de OMSI", 0.02f);
        name = opt.name;
        if (name.empty() || name.size() > 12 || name != clean_name(name)) throw std::runtime_error("El nombre del mapa va con letras de la a a la z, números y _, hasta 12.");
        for (const auto& t : {opt.road_look, opt.road_variant, opt.road_color, opt.road_edge, opt.ground}) {
            try {
                (void)token(t);
            } catch (const std::exception&) {
                throw std::runtime_error("El nombre de la calle o del suelo no es uno del juego.");
            }
        }
        dir = opt.mods_dir / name;
        if (opt.mods_dir.empty() || fs::exists(dir, ec) || (opt.scs && fs::exists(fs::path(dir).concat(".scs"), ec))) throw std::runtime_error("Ya hay un mod con ese nombre en esa carpeta.");
        std::string why;
        if (!om::read_map(opt.map_dir, m, why)) throw std::runtime_error(why);
        if (m.tiles.empty()) throw std::runtime_error("El mapa no tiene tiles.");
        // far from the middle the game's numbers lose their fine part: a map drawn on the globe's net comes back to it
        double cx = 0, cy = 0;
        for (const auto& t : m.tiles) cx += t.first.first + 0.5, cy += t.first.second + 0.5;
        cx /= static_cast<double>(m.tiles.size());
        cy /= static_cast<double>(m.tiles.size());
        if (std::hypot(cx, cy) * m.tile_m > 15000) ox = std::floor(cx) * m.tile_m, oy = std::floor(cy) * m.tile_m;
        // numbers of its own for its items and nodes, the same each time it is made
        next = (city_hash64(name.data(), name.size()) & 0x0fffffffff000000ull) | 0x2000000000000000ull;
        made = true;
        job.stage("Buscando las calles", 0.08f);
        find_chains();
        if (opt.objects) {
            models_dir = opt.models_dir.empty() ? opt.mods_dir.parent_path() / "feditor_modelos" / name : opt.models_dir / name;
            if (fs::exists(models_dir, ec)) throw std::runtime_error("Ya hay modelos con ese nombre: borrá su carpeta o poné otro nombre.");
            made_models = true;
            goods.emplace(job, opt.omsi_root, models_dir, name, opt.others);
            job.stage("Haciendo los cruces", 0.1f);
            find_crossings();
            put_crossings();
        }
        streets();
        if (opt.objects) {
            job.stage("Haciendo los objetos", 0.4f);
            objects();
        }
        if (opt.terrain) terrain();
        if (items.empty()) throw std::runtime_error("El mapa no tiene calles ni terreno.");
        if (!opt.objects) {
            int n = 0;
            for (const auto& t : m.tiles) n += static_cast<int>(t.second.objects.size());
            job.skip("Casas, árboles, cruces y objetos", "No se pidieron.", n);
        }
        job.skip("Calles de una sola mano", "Salen con la calle elegida, que es de dos manos.", one_way);
        job.skip("Calles de más de dos carriles", "Salen con la calle elegida, que tiene uno por mano.", wide);
        save();
        job.check();
        char b[240];
        std::snprintf(b, sizeof b, tr_lit("%.1f km de calles en %d partes, %d pedazos de terreno."), metres / 1000, n_roads, static_cast<int>(items.size()) - n_roads - n_objects - n_cross);
        job.note(b);
        if (goods) {
            std::snprintf(b, sizeof b, tr_lit("%d objetos (%d son árboles) y %d cruces con carriles."), n_objects, n_trees, n_cross);
            job.note(b);
            if (goods->wrote()) job.note(tr_lit("Los modelos están aparte: pasalos por las Conversion Tools de SCS antes de abrir el mapa, o el juego no los encuentra."));
        }
        job.note(tr_lit("Abrilo una vez en el editor del juego y usá Map > Recompute map y guardalo: así rehace sus cuentas antes de jugar."));
        if (!papers.stops.empty()) {
            std::snprintf(b, sizeof b, tr_lit("%d paradas, marcadas con un poste."), static_cast<int>(papers.stops.size()));
            job.note(b);
        }
        job.finish();
        std::lock_guard<std::mutex> lk(job.pr.mu);
        if (!opt.papers_dir.empty()) {
            for (const auto& s : job.pr.skipped) papers.lost[{s.what, {}, s.why}] += s.count;
            for (const auto& [k, n] : job.replaced) papers.lost[{tr_lit("Objetos"), k.first, tr_lit(k.second.c_str())}] += n;
            if (!export_papers::write(opt.papers_dir, opt.title.empty() ? m.name : opt.title, papers)) throw std::runtime_error("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.");
        }
        job.pr.out = dir;
        job.pr.zip = made_zip;
        if (goods && goods->wrote()) job.pr.models = models_dir;
    }
    void undo() const {
        std::error_code ec;
        if (made) fs::remove_all(dir, ec);
        if (made_models) fs::remove_all(models_dir, ec);
        if (!made_zip.empty()) fs::remove(made_zip, ec);
    }
};

} // namespace

void run_export(const ExportOptions& opt, Progress& pr) {
    Out o{opt, pr};
    try {
        o.run();
        pr.ok = true;
    } catch (const Stopped&) {
        o.undo();
    } catch (const std::exception& e) {
        o.undo();
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.error = tr_lit(e.what());
    }
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::ets2
