#include "beamng_convert/lanes.hpp"

#include "beamng/bng_assets.hpp"

#include "gfx/dx12/dx12_texture.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/locked_size.hpp"
#include "omsi/map_tile_layout.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/x_mesh.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::beamng_map {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

double Tile::ground(double x, double y) const {
    if (h.size() < 3721) return 0;
    const double u = (std::clamp)(x / size * 60, 0.0, 60.0), v = (std::clamp)(y / size * 60, 0.0, 60.0);
    const int i = (std::min)(59, static_cast<int>(u)), j = (std::min)(59, static_cast<int>(v));
    const double a = u - i, b = v - j;
    const auto q = [&](int c, int r) { return static_cast<double>(h[static_cast<std::size_t>(r * 61 + c)]); };
    return (q(i, j) * (1 - a) + q(i + 1, j) * a) * (1 - b) + (q(i, j + 1) * (1 - a) + q(i + 1, j + 1) * a) * b;
}
V3 Tile::place(const map::MapObjectInst& o) const {
    const auto* sc = sco::load_sco(o.sco_path);
    const double g = sc && sco::skip_terrain_add(*sc) ? 0.0 : ground(o.position.x, o.position.y);
    return {ox + o.position.x, oy + o.position.y, g + o.position.z};
}

std::vector<Tile> read_map(const fs::path& omsi_root, const fs::path& map_dir, map::GlobalMap& global, Report& rep) {
    auto g = map::load_global_map(map_dir / "global.cfg");
    if (!g) throw std::runtime_error(tr_lit("No se pudo leer el mapa."));
    global = std::move(*g);
    const auto layout = map::build_map_tile_layout(global);
    std::vector<Tile> tiles;
    for (const auto& r : global.tiles) {
        rep.check();
        auto d = map::load_map_tile(r.tile_path, omsi_root);
        if (!d) {
            rep.lost(tr_lit("Tiles"), path_utf8(r.tile_path.filename()), tr_lit("No se pudo leer."));
            continue;
        }
        Tile t;
        t.d = std::move(*d);
        t.d.grid_x = r.grid_x, t.d.grid_y = r.grid_y;
        t.ox = r.grid_x * 300.0, t.oy = r.grid_y * 300.0;
        if (global.world_coordinates) {
            if (t.d.fit_s == 0) map::fit_tile_to_grid(t.d, global);
            const auto [ox, oy] = map::tile_origin_xy(layout, r.grid_x, r.grid_y);
            t.ox = ox, t.oy = oy;
            t.size = map::tile_size_meters_at_grid(global, layout, r.grid_x, r.grid_y);
        }
        std::ifstream f(fs::path(r.tile_path).concat(".terrain"), std::ios::binary);
        t.h.assign(3721, 0.f);
        f.seekg(4);
        f.read(reinterpret_cast<char*>(t.h.data()), 3721 * 4);
        if (f.gcount() != 3721 * 4) t.h.assign(3721, 0.f);
        for (float& z : t.h)
            if (!std::isfinite(z)) z = 0;
        t.file = r.tile_path;
        tiles.push_back(std::move(t));
    }
    return tiles;
}

namespace {
struct Raw {
    std::vector<o3d::Vertex> v;
    std::vector<std::array<std::uint32_t, 3>> t;
    bool mirrored = false; // its axes were swapped on reading: its faces with them
};
void put_part(Model& m, ModelPart p, const Raw& r) {
    std::unordered_map<std::uint32_t, std::uint32_t> have;
    Part& s = p.shape;
    for (auto t : r.t) {
        if (t[0] >= r.v.size() || t[1] >= r.v.size() || t[2] >= r.v.size()) continue;
        for (auto& i : t) {
            const auto [at, now] = have.try_emplace(i, static_cast<std::uint32_t>(s.v.size()));
            if (now) {
                const auto& v = r.v[i];
                s.v.push_back({v.position[0], v.position[1], v.position[2]});
                s.n.push_back({v.normal[0], v.normal[1], v.normal[2]});
                s.uv.push_back({v.uv[0], v.uv[1]});
            }
            i = at->second;
        }
        s.t.push_back(t);
    }
    // (files of either hand are about: their normals say which way their faces look, one answer for the whole part)
    double same = 0;
    const auto at = [&](std::uint32_t i) { return V3{s.v[i][0], s.v[i][1], s.v[i][2]}; };
    for (const auto& t : s.t) {
        const V3 x = cross(at(t[1]) - at(t[0]), at(t[2]) - at(t[0]));
        same += dot(x, {s.n[t[0]][0], s.n[t[0]][1], s.n[t[0]][2]}) > 0 ? 1 : -1;
    }
    const bool turned = std::fabs(same) < 0.3 * static_cast<double>(s.t.size()) ? !r.mirrored : same < 0;
    if (turned)
        for (auto& t : s.t) std::swap(t[1], t[2]);
    if (!s.t.empty()) m.parts.push_back(std::move(p));
}
} // namespace

// How big a thing is whose model is locked: what its .sco says, its collision where that is open, or by its name.
static void size_of_locked(Model& m, const sco::SceneryObject& sc) {
    if (sc.has_boundingbox && sc.bbox_w > 0.01f && sc.bbox_l > 0.01f && sc.bbox_h > 0.01f && sc.bbox_w < 500 && sc.bbox_l < 500 && sc.bbox_h < 300) {
        const V3 c{sc.bbox_off_x, sc.bbox_off_y, sc.bbox_off_z}, r{sc.bbox_w / 2.0, sc.bbox_l / 2.0, sc.bbox_h / 2.0};
        m.lo = c - r, m.hi = c + r;
        return;
    }
    if (!sc.collision_mesh.empty() && lower(sc.collision_mesh).ends_with(".o3d")) {
        const auto o = o3d::load_mapped_shared(sco::resolve_sco_o3d(sc.sco_path.parent_path(), sc.collision_mesh));
        if (o && o->valid() && !o->mesh().encrypted && !o->mesh().vertex_span().empty()) {
            const auto turn = o3d::o3d_mesh_draw_matrix(o->mesh());
            m.lo = {1e9, 1e9, 1e9}, m.hi = {-1e9, -1e9, -1e9};
            for (const auto& raw : o->mesh().vertex_span()) {
                const auto v = o3d::transform_vertex_with_ma4(raw, turn);
                const V3 p{v.position[0], v.position[1], v.position[2]};
                m.lo = {(std::min)(m.lo.x, p.x), (std::min)(m.lo.y, p.y), (std::min)(m.lo.z, p.z)};
                m.hi = {(std::max)(m.hi.x, p.x), (std::max)(m.hi.y, p.y), (std::max)(m.hi.z, p.z)};
            }
            return;
        }
    }
    const auto q = size_by_name(lower(path_utf8(sc.sco_path)));
    m.lo = {-q[0] / 2, -q[1] / 2, 0}, m.hi = {q[0] / 2, q[1] / 2, q[2]};
}

Model read_model(const sco::SceneryObject& sc, const fs::path& omsi_root) {
    Model m;
    const auto grow = [&](const o3d::Vertex& v) {
        m.lo = {(std::min)(m.lo.x, static_cast<double>(v.position[0])), (std::min)(m.lo.y, static_cast<double>(v.position[1])), (std::min)(m.lo.z, static_cast<double>(v.position[2]))};
        m.hi = {(std::max)(m.hi.x, static_cast<double>(v.position[0])), (std::max)(m.hi.y, static_cast<double>(v.position[1])), (std::max)(m.hi.z, static_cast<double>(v.position[2]))};
    };
    for (std::size_t mi = 0; mi < sc.meshes.size(); ++mi) {
        const auto& ref = sc.meshes[mi];
        if (ref.lod_index != sc.meshes[0].lod_index) continue; // (the nearest one)
        if (sc.special == sco::ScoSpecial::TrafficLight && std::any_of(sc.visible_links.begin(), sc.visible_links.end(), [&](const auto& q) { return q.mesh_index == static_cast<int>(mi) && q.value != 0; })) continue; // (what is there only when it is lit: lamps_of)
        const auto paint = [&](const std::string& texture, const fs::path& mesh) {
            ModelPart p;
            std::string tex = texture;
            for (const auto& q : sc.materials) {
                if (lower(q.diffuse_texture) != lower(tex) || (q.mesh_index >= 0 && q.mesh_index != static_cast<int>(mi))) continue;
                if (q.alpha_mode != model_cfg::MatlAlphaMode::opaque) p.alpha = true;
                if (q.use_text_texture) tex.clear(); // (letters the game draws)
            }
            if (!tex.empty())
                if (const auto f = gfx::dx12::resolve_texture_path_day(mesh, tex, omsi_root)) p.texture = path_utf8(*f);
            return p;
        };
        if (!ref.is_o3d) {
            const auto x = xfile::load_x_file(ref.mesh_file);
            if (!x || x->parts.empty()) {
                ++m.unread;
                continue;
            }
            for (const auto& q : x->parts) {
                Raw r;
                r.v = q.vertices, r.mirrored = true;
                for (std::size_t i = 0; i + 2 < q.indices.size(); i += 3) r.t.push_back({q.indices[i], q.indices[i + 1], q.indices[i + 2]});
                for (const auto& v : r.v) grow(v);
                put_part(m, paint(q.texture_filename, ref.mesh_file), r);
            }
            continue;
        }
        const auto file = sco::resolve_sco_o3d(sc.sco_path.parent_path(), path_utf8(ref.mesh_file));
        const auto o = o3d::load_mapped_shared(file);
        if (!o || !o->valid()) {
            ++m.unread;
            continue;
        }
        const auto& n = o->mesh();
        if (n.encrypted) { // (left alone, its size too)
            ++m.locked;
            continue;
        }
        const auto turn = o3d::o3d_mesh_draw_matrix(n);
        Raw all;
        all.mirrored = o3d::o3d_draw_matrix_flips_winding(n);
        for (const auto& v : n.vertex_span()) all.v.push_back(o3d::transform_vertex_with_ma4(v, turn)), grow(all.v.back());
        std::map<int, std::vector<std::array<std::uint32_t, 3>>> by;
        if (n.long_triangle_indices)
            for (const auto& t : n.triangle_u32_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
        else
            for (const auto& t : n.triangle_u16_span()) by[t.material].push_back({t.i0, t.i1, t.i2});
        const auto mats = n.parse_materials();
        for (auto& [k, ts] : by) {
            all.t = std::move(ts);
            put_part(m, paint(k >= 0 && static_cast<std::size_t>(k) < mats.size() ? mats[static_cast<std::size_t>(k)].texture : std::string(), file), all);
        }
    }
    if (m.locked) size_of_locked(m, sc);
    return m;
}

// ---- lanes ----
namespace {
double step_of(double radius) { return std::fabs(radius) > 0.01 ? (std::clamp)(std::fabs(radius) * 0.12, 0.8, 8.0) : 10.0; }
std::vector<V3> points(const map::SplineInst& s, double lateral, double up) {
    const bool level = s.start_grad == 0 && s.end_grad == 0 && s.delta_height == 0;
    const int n = (std::max)(1, static_cast<int>(std::ceil(s.length / (level ? step_of(s.radius) : (std::min)(step_of(s.radius), 5.0)))));
    std::vector<V3> v;
    for (int i = 0; i <= n; ++i) {
        const auto q = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n), static_cast<float>(lateral), static_cast<float>(up));
        v.push_back({q.x, q.y, q.z});
    }
    return v;
}
bool closed(const std::vector<map::PathRuleEntry>& rules, std::size_t path) {
    return std::any_of(rules.begin(), rules.end(), [&](const auto& q) { return q.path_index == static_cast<int>(path) && !q.kill && q.keyword == "no_cars"; });
}
std::vector<V3> path_line(const Tile& t, const map::MapObjectInst& o, const sco::ScoPath& p) {
    const auto m = bng::editor_euler_to_mat3(o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z);
    const V3 at = t.place(o);
    auto v = points(sco::sco_path_to_spline_inst(p), 0, 0);
    for (auto& q : v) q = V3{m[0] * q.x + m[1] * q.y + m[2] * q.z, m[3] * q.x + m[4] * q.y + m[5] * q.z, m[6] * q.x + m[7] * q.y + m[8] * q.z} + at;
    return v;
}
} // namespace
std::vector<LitWay> lit_ways(const std::vector<Tile>& tiles) {
    std::vector<LitWay> r;
    for (const auto& t : tiles)
        for (const auto& o : t.d.objects) {
            const auto* sc = sco::load_sco(o.sco_path);
            if (!sc || !sc->traffic_lights_group) continue;
            const int n = static_cast<int>(sc->traffic_lights_group->lights.size());
            for (std::size_t i = 0; i < sc->paths.size(); ++i) {
                const auto& p = sc->paths[i];
                if (p.type != 0 || !p.has_use_traffic_light || p.use_traffic_light < 0 || p.use_traffic_light >= n || closed(o.path_rules, i)) continue;
                auto v = path_line(t, o, p);
                if (v.size() < 2 || flat(v.front(), v.back()) < 0.05) continue;
                if (p.direction != 1) r.push_back({&o, p.use_traffic_light, v});
                if (p.direction == 0) continue;
                std::reverse(v.begin(), v.end());
                r.push_back({&o, p.use_traffic_light, std::move(v)});
            }
        }
    return r;
}
std::vector<Lane> car_lanes(const std::vector<Tile>& tiles, bool rails) {
    std::vector<Lane> r;
    const int kind = rails ? 2 : 0;
    const auto add = [&](std::vector<V3> v, double width, int direction) {
        if (v.size() < 2 || flat(v.front(), v.back()) < 0.05) return;
        Lane l;
        l.width = (std::clamp)(width > 0.5 ? width : 3.0, 2.0, 6.0), l.both = direction == 2;
        if (direction == 1) std::reverse(v.begin(), v.end());
        l.line = std::move(v);
        r.push_back(std::move(l));
    };
    for (const auto& t : tiles) {
        for (const auto& s : t.d.splines) {
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def) continue;
            for (std::size_t i = 0; i < def->paths.size(); ++i) {
                const auto& p = def->paths[i];
                if (p.typ != kind || closed(s.path_rules, i)) continue;
                auto v = points(s, p.lateral, p.height);
                for (auto& q : v) q = {q.x + t.ox, q.y + t.oy, q.z};
                add(std::move(v), p.width, p.direction);
            }
        }
        for (const auto& o : t.d.objects) {
            const auto* sc = sco::load_sco(o.sco_path);
            if (!sc || sc->paths.empty()) continue;
            for (std::size_t i = 0; i < sc->paths.size(); ++i) {
                const auto& p = sc->paths[i];
                if (p.type != kind || closed(o.path_rules, i)) continue;
                add(path_line(t, o, p), p.width, p.direction);
            }
        }
    }
    return r;
}

std::vector<Lane> join_lanes(std::vector<Lane> in) {
    // ends that meet, by half metres
    const auto key = [](const V3& p, int dx, int dy) { return (static_cast<std::int64_t>(std::floor(p.x / 0.5)) + dx) * 4000037 + static_cast<std::int64_t>(std::floor(p.y / 0.5)) + dy; };
    std::unordered_map<std::int64_t, std::vector<int>> starts, ends;
    for (std::size_t i = 0; i < in.size(); ++i) starts[key(in[i].line.front(), 0, 0)].push_back(static_cast<int>(i)), ends[key(in[i].line.back(), 0, 0)].push_back(static_cast<int>(i));
    const auto near_at = [&](const std::unordered_map<std::int64_t, std::vector<int>>& m, const V3& p, bool front) {
        std::vector<int> r;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                if (const auto it = m.find(key(p, x, y)); it != m.end())
                    for (const int i : it->second) {
                        const V3& q = front ? in[static_cast<std::size_t>(i)].line.front() : in[static_cast<std::size_t>(i)].line.back();
                        if (length(q - p) < 0.5) r.push_back(i);
                    }
        return r;
    };
    std::vector<int> next(in.size(), -1);
    std::vector<bool> has_prev(in.size(), false);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto& l = in[i];
        const auto s = near_at(starts, l.line.back(), true), e = near_at(ends, l.line.back(), false);
        if (s.size() != 1 || e.size() != 1 || s[0] == static_cast<int>(i)) continue; // (where ways part or meet, each stays its own)
        const auto& o = in[static_cast<std::size_t>(s[0])];
        if (o.both != l.both || std::fabs(o.width - l.width) > 0.3) continue;
        if (std::fabs(wrap(heading(l.line[l.line.size() - 2], l.line.back()) - heading(o.line[0], o.line[1]))) > 25) continue;
        next[i] = s[0], has_prev[static_cast<std::size_t>(s[0])] = true;
    }
    std::vector<Lane> r;
    std::vector<bool> used(in.size(), false);
    const auto walk = [&](std::size_t i) {
        Lane l = in[i];
        used[i] = true;
        double len = 0;
        for (int k = next[i]; k >= 0 && !used[static_cast<std::size_t>(k)] && len < 2000; k = next[static_cast<std::size_t>(k)]) {
            used[static_cast<std::size_t>(k)] = true;
            const auto& o = in[static_cast<std::size_t>(k)].line;
            l.line.insert(l.line.end(), o.begin() + 1, o.end());
            len += flat(o.front(), o.back());
        }
        // what a straight says with its two ends, in pieces of 25 m at most
        std::vector<V3> v{l.line.front()};
        for (std::size_t a = 0; a + 1 < l.line.size();) {
            std::size_t b = a + 1;
            for (std::size_t j = a + 2; j < l.line.size() && flat(l.line[a], l.line[j]) <= 25; ++j) {
                const V3 d = l.line[j] - l.line[a];
                const double dd = dot(d, d);
                bool straight = dd > 1e-9;
                for (std::size_t q = a + 1; q < j && straight; ++q) {
                    const V3 w = l.line[q] - l.line[a];
                    straight = length(w - d * (dot(w, d) / dd)) < 0.02;
                }
                if (!straight) break;
                b = j;
            }
            if (flat(v.back(), l.line[b]) > 0.5 || b + 1 == l.line.size()) v.push_back(l.line[b]);
            a = b;
        }
        if (v.size() > 2 && flat(v[v.size() - 2], v.back()) < 0.5) v.erase(v.end() - 2);
        l.line = std::move(v);
        if (l.line.size() >= 2) r.push_back(std::move(l));
    };
    for (std::size_t i = 0; i < in.size(); ++i)
        if (!has_prev[i] && !used[i]) walk(i);
    for (std::size_t i = 0; i < in.size(); ++i)
        if (!used[i]) walk(i); // (a ring)
    return r;
}

} // namespace omsi::beamng_map
