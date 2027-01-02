// The lanes of a finished map, one against the next, and the walls that stand across them (lane_check.hpp).
#include "routegen/lane_check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>
#include <unordered_map>

#include "omsi/map_tile_layout.hpp"
#include "omsi/map_types.hpp"
#include "omsi/o3d_format.hpp"
#include "omsi/o3d_prepared_cache.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"

namespace fs = std::filesystem;

namespace omsi::routegen {
namespace {

constexpr double kDeg = 57.29577951308232;

// things by the square they lie in
template <class T> class Squares {
public:
    explicit Squares(double side) : side_(side) {}
    void put(V2d p, const T& t) { at_[key(cell(p.x), cell(p.y))].push_back(t); }
    template <class F> void round(V2d p, double r, F&& f) const {
        for (int x = cell(p.x - r); x <= cell(p.x + r); ++x)
            for (int y = cell(p.y - r); y <= cell(p.y + r); ++y)
                if (const auto i = at_.find(key(x, y)); i != at_.end())
                    for (const auto& t : i->second) f(t);
    }

private:
    [[nodiscard]] int cell(double v) const { return static_cast<int>(std::floor(v / side_)); }
    [[nodiscard]] static std::uint64_t key(int x, int y) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(y); }
    double side_;
    std::unordered_map<std::uint64_t, std::vector<T>> at_;
};

double bend_of(V2d a, V2d b) { return std::fabs(std::atan2(cross(a, b), dot(a, b))) * kDeg; }

struct LanePoint {
    V2d p;
    double z;
    std::size_t run;
};
struct TileAt {
    std::int32_t x, y;
};
struct WallPoint { // a wall at a place: from where up to where
    V2d p;
    double lo, hi;
    std::size_t of;
};

} // namespace

std::vector<LaneGap> lane_gaps(const std::vector<LaneRun>& v, const LaneLimits& lim) {
    Squares<std::size_t> starts(8), ends(8);
    for (std::size_t i = 0; i < v.size(); ++i) {
        starts.put(v[i].from.p, i);
        ends.put(v[i].to.p, i);
    }
    const auto off = [](const LaneEnd& a, const LaneEnd& b) { return len(b.p - a.p); };
    const auto meets = [&](const LaneEnd& a, const LaneEnd& b) { return off(a, b) <= lim.aside && std::fabs(a.z - b.z) <= lim.step && bend_of(a.d, b.d) <= lim.bend; };
    // met[0]: a start with an end on it; met[1]: an end with a start on it
    std::array<std::vector<char>, 2> met{std::vector<char>(v.size(), 0), std::vector<char>(v.size(), 0)};
    for (std::size_t i = 0; i < v.size(); ++i)
        starts.round(v[i].to.p, lim.aside, [&](std::size_t j) {
            if (i != j && v[i].typ == v[j].typ && meets(v[i].to, v[j].from)) met[0][j] = met[1][i] = 1;
        });
    std::vector<LaneGap> out;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].typ == 0 && v[i].radius > 0 && v[i].radius < lim.tight) {
            LaneGap g;
            g.what = LaneGap::tight, g.run = g.next = i, g.by = v[i].radius;
            out.push_back(g);
        }
    for (const bool at_end : {true, false}) {
        const auto& mine = met[at_end ? 1 : 0];
        const auto& theirs = met[at_end ? 0 : 1];
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (mine[i]) continue;
            const LaneEnd& a = at_end ? v[i].to : v[i].from;
            LaneGap g;
            g.run = g.next = i;
            g.at_end = at_end;
            double best = 1e9;
            (at_end ? starts : ends).round(a.p, lim.near_, [&](std::size_t j) {
                if (i == j || v[i].typ != v[j].typ) return;
                const LaneEnd& b = at_end ? v[j].from : v[j].to;
                const double d = off(a, b), t = bend_of(a.d, b.d), dz = std::fabs(a.z - b.z);
                // (the other way's lane, the one a level below, the one beside it that has its own to meet: not meant)
                if (d > lim.near_ || t > 60 || dz > 2.5 || (theirs[j] && d > 1.5)) return;
                const double bad = d + t / 30 + dz;
                if (bad >= best) return;
                best = bad;
                g.next = j;
                g.what = d > lim.aside ? LaneGap::aside : dz > lim.step ? LaneGap::step : LaneGap::bend;
                g.by = g.what == LaneGap::aside ? d : g.what == LaneGap::step ? dz : t;
            });
            if (g.what == LaneGap::none) {
                if (v[i].typ != 0) continue;
                bool beside = false; // the lane at its side, that ends there too and goes on
                (at_end ? ends : starts).round(a.p, lim.near_, [&](std::size_t j) {
                    if (i == j || beside || v[j].typ != 0 || !mine[j]) return;
                    const LaneEnd& b = at_end ? v[j].to : v[j].from;
                    beside = off(a, b) <= lim.near_ && bend_of(a.d, b.d) < 20 && std::fabs(dot(b.p - a.p, a.d)) < 1.0 && std::fabs(a.z - b.z) < 0.5;
                    if (beside) g.next = j, g.by = off(a, b);
                });
                if (!beside) continue;
            }
            out.push_back(g);
        }
    }
    return out;
}

MapCheck check_map(const fs::path& omsi_root, const fs::path& map_dir, const std::function<bool()>& stop, bool lanes_alone) {
    const auto global = map::load_global_map(map_dir / "global.cfg");
    if (!global) return {};
    const double side = global->world_coordinates ? map::world_grid_tile_m(*global) : 300.0;
    std::size_t at = 0;
    return check_tiles([&]() -> std::optional<std::pair<map::MapTileData, V2d>> {
        while (at < global->tiles.size()) {
            if (stop && stop()) break;
            const auto& ref = global->tiles[at++];
            auto tile = map::load_map_tile(ref.tile_path.is_absolute() ? ref.tile_path : map_dir / ref.tile_path, omsi_root);
            if (!tile) continue;
            tile->grid_x = ref.grid_x;
            tile->grid_y = ref.grid_y;
            map::fit_tile_to_grid(*tile, *global);
            return std::pair{std::move(*tile), V2d{ref.grid_x * side, ref.grid_y * side}};
        }
        return std::nullopt;
    }, lanes_alone);
}

MapCheck check_tiles(const std::function<std::optional<std::pair<map::MapTileData, V2d>>()>& next, bool lanes_alone) {
    MapCheck out;
    Squares<LanePoint> lanes(4);
    std::vector<WallPoint> walls;
    std::vector<std::string> wall_of;
    // one lane, as its points run; both ways: twice
    const auto lane = [&](const std::vector<std::array<double, 4>>& p, int typ, int dir, bool crossing, const std::string& of, std::int32_t id, int path, TileAt tile) {
        if (p.size() < 2) return;
        double l = 0;
        for (std::size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]);
        if (l < 0.02) return;
        const auto at = [&](std::size_t i) { return V2d{p[i][0], p[i][1]}; };
        const std::size_t n = p.size() - 1;
        LaneRun r;
        r.from = {at(0), dir_of_heading(p[0][3] * kDeg), p[0][2]};
        r.to = {at(n), dir_of_heading(p[n][3] * kDeg), p[n][2]};
        if (const double t = std::fabs(p[n][3] - p[0][3]); t > 0.35) r.radius = l / t;
        r.length = l;
        r.typ = typ;
        r.crossing = crossing;
        r.of = of;
        r.id = id, r.path = path, r.gx = tile.x, r.gy = tile.y;
        for (std::size_t i = 0; i <= n; ++i)
            if (i == 0 || i == n || (r.way.size() && len(at(i) - r.way.back()) > 4 && std::fabs(p[i][3] - p[0][3]) + std::fabs(p[n][3] - p[i][3]) > 0.02)) r.way.push_back(at(i));
        if (typ == 0)
            for (const auto& q : p) lanes.put({q[0], q[1]}, {{q[0], q[1]}, q[2], out.lanes.size()});
        if (dir != 1) out.lanes.push_back(r);
        if (dir == 0) return;
        std::swap(r.from, r.to);
        r.from.d = r.from.d * -1.0;
        r.to.d = r.to.d * -1.0;
        r.back = true;
        std::reverse(r.way.begin(), r.way.end());
        out.lanes.push_back(r);
    };
    const auto steps = [](double l) { return (std::max)(2, static_cast<int>(std::ceil(l / 0.5))); };
    while (const auto given = next()) {
        const auto* tile = &given->first;
        const double ox = given->second.x, oy = given->second.y;
        for (const auto& s : tile->splines) {
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def || s.length < 0.01f) continue;
            const std::string of = path_utf8(s.sli_path.stem()) + " #" + std::to_string(s.id);
            const int n = steps(s.length);
            const auto line = [&](float x, float z) {
                std::vector<std::array<double, 4>> v;
                for (int i = 0; i <= n; ++i) {
                    const auto q = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n), x, z);
                    v.push_back({q.x + ox, q.y + oy, q.z, static_cast<double>(q.heading_rad)});
                }
                return v;
            };
            int no = 0;
            for (const auto& p : def->paths) lane(line(p.lateral, p.height), p.typ, p.direction, false, of, s.id, no++, {tile->grid_x, tile->grid_y});
            bool any = false;
            for (const auto& pr : def->profiles)
                for (std::size_t i = 1; i < pr.size(); ++i) {
                    const auto &a = pr[i - 1], &b = pr[i];
                    const auto m = static_cast<std::size_t>(b.material_id);
                    if (std::fabs(a.z - b.z) < 0.4f || std::fabs(a.x - b.x) > 0.3f || m >= def->textures.size() || def->textures[m].find("hormigon") == std::string::npos) continue;
                    if (!any) wall_of.push_back(of);
                    any = true;
                    for (const auto& q : line((a.x + b.x) / 2, (std::min)(a.z, b.z))) walls.push_back({{q[0], q[1]}, q[2], q[2] + std::fabs(a.z - b.z), wall_of.size() - 1});
                }
        }
        for (const auto& o : tile->objects) {
            const auto* sc = sco::load_sco(o.sco_path);
            if (!sc || sc->paths.empty()) continue;
            const std::string of = path_utf8(o.sco_path.stem()) + " #" + std::to_string(o.id);
            const double h = o.rotation_deg.x / kDeg, ch = std::cos(h), sh = std::sin(h);
            const auto put = [&](double x, double y, double z) { return std::array<double, 3>{o.position.x + x * ch + y * sh + ox, o.position.y + y * ch - x * sh + oy, z + o.position.z}; };
            int no = 0;
            for (const auto& p : sc->paths) {
                const auto s = sco::sco_path_to_spline_inst(p);
                std::vector<std::array<double, 4>> v;
                const int n = steps(s.length);
                for (int i = 0; i <= n; ++i) {
                    const auto q = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n));
                    const auto w = put(q.x, q.y, q.z);
                    v.push_back({w[0], w[1], w[2], q.heading_rad + h});
                }
                lane(v, p.type, p.direction, true, of, o.id, no++, {tile->grid_x, tile->grid_y});
            }
            for (const auto& ref_mesh : sc->meshes) {
                if (!ref_mesh.is_o3d || lanes_alone) continue;
                const auto file = o3d::load_mapped_shared(ref_mesh.mesh_file);
                if (!file || !file->valid()) continue;
                const auto& mesh = file->mesh();
                const auto mats = mesh.parse_materials();
                const auto raw = o3d::decrypt_o3d_vertices(mesh);
                std::vector<std::array<double, 3>> at;
                at.reserve(raw.size());
                for (const auto& r : raw) {
                    const auto q = o3d::prepare_o3d_vertex_for_gpu(r, mesh);
                    at.push_back(put(q.position[0], q.position[1], q.position[2]));
                }
                bool any = false;
                const auto tri = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t m) {
                    if (a >= at.size() || b >= at.size() || c >= at.size() || m >= mats.size() || mats[m].texture.find("hormigon") == std::string::npos) return;
                    const auto &A = at[a], &B = at[b], &C = at[c];
                    const V2d u{B[0] - A[0], B[1] - A[1]}, w{C[0] - A[0], C[1] - A[1]};
                    const double flat = std::fabs(cross(u, w)), tall = (std::max)({A[2], B[2], C[2]}) - (std::min)({A[2], B[2], C[2]});
                    const double wide = (std::max)({len(u), len(w), len(w - u)});
                    if (tall < 0.4 || flat > 0.2 * wide * tall) return; // (not upright)
                    if (!any) wall_of.push_back(of);
                    any = true;
                    const int n = (std::max)(1, static_cast<int>(std::ceil(wide / 0.4)));
                    for (int i = 0; i <= n; ++i) // a stretch of it in plan, and how high it stands there
                        for (int j = 0; i + j <= n; ++j) {
                            const double s = static_cast<double>(i) / n, t = static_cast<double>(j) / n;
                            const V2d p{A[0] + u.x * s + w.x * t, A[1] + u.y * s + w.y * t};
                            const double z = A[2] + (B[2] - A[2]) * s + (C[2] - A[2]) * t;
                            walls.push_back({p, z, z, wall_of.size() - 1});
                        }
                };
                if (mesh.long_triangle_indices)
                    for (const auto& t : mesh.triangle_u32_span()) tri(t.i0, t.i1, t.i2, t.material);
                else
                    for (const auto& t : mesh.triangle_u16_span()) tri(t.i0, t.i1, t.i2, t.material);
            }
        }
    }
    if (lanes_alone) return out;
    out.gaps = lane_gaps(out.lanes);
    std::set<std::pair<std::size_t, std::size_t>> told_of;
    std::set<std::pair<int, int>> halves; // squares of half a metre
    for (const auto& w : walls)
        lanes.round(w.p, 0.8, [&](const LanePoint& l) { // (half a car and a little)
            if (len(l.p - w.p) > 0.8 || w.hi < l.z + 0.25 || w.lo > l.z + 2.5 || l.run >= out.lanes.size()) return;
            halves.insert({static_cast<int>(std::floor(w.p.x * 2)), static_cast<int>(std::floor(w.p.y * 2))});
            if (told_of.insert({w.of, l.run}).second) out.walls.push_back({w.p, l.z, wall_of[w.of], out.lanes[l.run].of});
        });
    out.wall_m = 0.5 * static_cast<double>(halves.size());
    return out;
}

std::string told(const MapCheck& c, std::size_t most) {
    std::array<std::size_t, 5> n{};
    std::vector<const LaneGap*> cars;
    std::size_t other = 0, runs = 0;
    for (const auto& r : c.lanes) runs += r.typ == 0;
    for (const auto& g : c.gaps) {
        if (c.lanes[g.run].typ != 0) {
            ++other;
            continue;
        }
        ++n[static_cast<std::size_t>(g.what)];
        cars.push_back(&g);
    }
    std::string s = "lanes: " + std::to_string(runs) + ", do not join the next: " + std::to_string(cars.size()) + " (" + std::to_string(n[0]) + " in place, " +
                    std::to_string(n[1]) + " in height, " + std::to_string(n[2]) + " in direction, " + std::to_string(n[3]) + " go nowhere, " + std::to_string(n[4]) + " turn on the spot); on foot and rails " +
                    std::to_string(other) + "; walls across a lane: " + std::to_string(c.walls.size()) + " (" + std::to_string(static_cast<int>(std::lround(c.wall_m))) + " m)";
    // the worst first: a step stops a car sooner than a bend does
    std::stable_sort(cars.begin(), cars.end(), [](const LaneGap* a, const LaneGap* b) {
        const auto bad = [](const LaneGap& g) { return g.what == LaneGap::aside ? g.by : g.what == LaneGap::step ? g.by * 4 : g.what == LaneGap::bend ? g.by / 15 : 3.0; };
        return bad(*a) > bad(*b);
    });
    static constexpr const char* kWhat[] = {"m aside", "m of step", "degrees of bend", "m to the lane that goes on", "m of radius"};
    for (std::size_t i = 0; i < cars.size() && i < most; ++i) {
        const auto& g = *cars[i];
        const auto& a = c.lanes[g.run];
        const auto& e = g.at_end ? a.to : a.from;
        char b[64];
        std::snprintf(b, sizeof b, "\n  %.1f %.1f: %.2f ", e.p.x, e.p.y, g.by);
        s += b + std::string(kWhat[g.what]) + ", " + (g.at_end ? "end of " : "start of ") + a.of + " / " + c.lanes[g.next].of;
    }
    for (std::size_t i = 0; i < c.walls.size() && i < most; ++i) {
        const auto& w = c.walls[i];
        char b[64];
        std::snprintf(b, sizeof b, "\n  %.1f %.1f: ", w.p.x, w.p.y);
        s += b + std::string("wall of ") + w.wall + " across " + w.lane;
    }
    return s;
}

} // namespace omsi::routegen
