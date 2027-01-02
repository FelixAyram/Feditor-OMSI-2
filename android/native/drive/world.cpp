#include "drive/world.hpp"

#include "editor/editor_ground.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <strings.h>
#include <unordered_map>

namespace feditor {
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
namespace {
constexpr float k_cell = 4.f;
bool same(const std::string& a, const char* b) { return strcasecmp(a.c_str(), b) == 0; }

struct Path { // one of a street or a crossing
    std::int64_t owner;
    bool object;
    int index, dir, type, turn = 0;
    float width, offset = 0;
    std::int64_t light = -1;
    int light_index = -1;
    std::vector<V3> p;
};
void add_path(TileWorld& w, const Path& p, const std::vector<om::PathRuleEntry>& rules) {
    if (p.p.size() < 2 || p.type < 0 || p.type > 2) return;
    OoLaneDesc d{};
    d.kind = p.type, d.width = p.width, d.turn = p.turn, d.offset = p.offset;
    d.density = p.type == 2 ? 0.f : 1.f; // (trains come by a timetable alone)
    d.priority = -1.f, d.source = p.object ? 2 : 1, d.id = p.owner, d.path = p.index;
    d.light_object = p.light, d.light_index = p.light_index;
    d.group_first = static_cast<std::int32_t>(w.groups.size() / 2);
    float first = -1.f, most = 0.f;
    for (const auto& r : rules) {
        if (r.path_index != p.index || r.kill) continue;
        if (same(r.keyword, "trafficdensity")) {
            if (r.extra == 0) first = r.value;
            most = std::max(most, r.value);
            w.groups.push_back(static_cast<float>(std::max(0, static_cast<int>(r.extra)))), w.groups.push_back(r.value);
            d.density = -1.f;
        } else if (same(r.keyword, "no_cars")) d.no_cars = 1;
        else if (same(r.keyword, "bus") || same(r.keyword, "buses")) d.rule_bus = 1;
        else if (same(r.keyword, "trucks")) d.rule_trucks = 1;
        else if (same(r.keyword, "overtaking_prohib")) d.no_overtaking = 1;
        else if (same(r.keyword, "priority")) d.priority = r.value;
        else if (same(r.keyword, "speedlimit")) d.speed_limit_kmh = r.value;
    }
    if (d.density < 0.f) d.density = std::max(first >= 0.f ? first : 1.f, most);
    d.n_groups = static_cast<std::int32_t>(w.groups.size() / 2) - d.group_first;
    d.n_points = static_cast<std::int32_t>(p.p.size());
    for (const int rev : {0, 1}) {
        if (p.type == 1 ? rev : (p.dir == 0 && rev) || (p.dir == 1 && !rev)) continue; // (a pavement is walked both ways)
        d.reversed = rev;
        for (std::size_t i = 0; i < p.p.size(); ++i) {
            const auto& q = p.p[rev ? p.p.size() - 1 - i : i];
            w.points.insert(w.points.end(), {q.x, q.y, q.z});
        }
        w.lanes.push_back(d);
    }
}
float number(const std::vector<std::string>& s, std::size_t k, float none) {
    if (k >= s.size()) return none;
    char* e = nullptr;
    const float v = std::strtof(s[k].c_str(), &e);
    return e != s[k].c_str() && std::isfinite(v) ? v : none;
}
} // namespace

template <class F> void TileWorld::each_face(float x, float y, F&& take) const {
    if (first.empty()) return;
    const int n = static_cast<int>(size / k_cell) + 1;
    const int cx = std::clamp(static_cast<int>(std::floor(x / k_cell)), 0, n - 1), cy = std::clamp(static_cast<int>(std::floor(y / k_cell)), 0, n - 1);
    const auto c = static_cast<std::size_t>(cy * n + cx); // (what reaches over the border is in the squares along it)
    for (std::uint32_t i = first[c]; i < first[c + 1]; ++i) {
        const float* f = &faces[which[i] * 9u];
        const float ax = f[3] - f[0], ay = f[4] - f[1], bx = f[6] - f[0], by = f[7] - f[1], det = ax * by - ay * bx;
        const float px = x - f[0], py = y - f[1], u = (px * by - py * bx) / det, v = (ax * py - ay * px) / det;
        if (u < -1e-4f || v < -1e-4f || u + v > 1.0002f) continue;
        take(f[2] + u * (f[5] - f[2]) + v * (f[8] - f[2]));
    }
}

std::shared_ptr<const TileWorld> make_world(Scene& scene, const TileBuild& b) {
    auto out = std::make_shared<TileWorld>();
    auto& w = *out;
    w.ox = b.ox, w.oy = b.oy, w.size = b.size, w.version = b.version, w.heights = b.heights;
    if (!b.data) return out;
    const auto& d = *b.data;
    const V3 corner{b.ox, b.oy, 0};
    const auto face = [&](const V3& p, const V3& q, const V3& r) {
        const V3 n = (q - p).cross(r - p);
        if (std::fabs(n.z) < 0.25f * n.len() || std::fabs(n.z) < 1e-6f) return; // (a kerb's side, a wall)
        w.faces.insert(w.faces.end(), {p.x, p.y, p.z, q.x, q.y, q.z, r.x, r.y, r.z});
    };
    {
        TileBuild roads;
        for (const auto& s : d.splines)
            if (const auto def = ospl::load_sli_shared(s.sli_path); def && !def->only_editor) scene.spline_faces(s, 0, 0, roads);
        const auto at = [&](std::uint32_t i) { return V3{roads.roads.v[i].p[0], roads.roads.v[i].p[1], roads.roads.v[i].p[2]}; };
        for (std::size_t i = 0; i + 2 < roads.roads.i.size(); i += 3) face(at(roads.roads.i[i]), at(roads.roads.i[i + 1]), at(roads.roads.i[i + 2]));
    }
    for (const auto& i : b.instances)
        for (std::size_t k = 0; i.model && k + 8 < i.model->walk.size(); k += 9) {
            const float* f = &i.model->walk[k];
            face(move({f[0], f[1], f[2]}, i.at), move({f[3], f[4], f[5]}, i.at), move({f[6], f[7], f[8]}, i.at));
        }
    { // by squares
        const int n = static_cast<int>(b.size / k_cell) + 1;
        std::vector<std::vector<std::uint32_t>> cell(static_cast<std::size_t>(n * n));
        for (std::uint32_t i = 0; i < w.faces.size() / 9; ++i) {
            const float* f = &w.faces[i * 9u];
            const auto lim = [&](float v) { return std::clamp(static_cast<int>(std::floor(v / k_cell)), 0, n - 1); };
            const int x0 = lim(std::min({f[0], f[3], f[6]})), x1 = lim(std::max({f[0], f[3], f[6]})), y0 = lim(std::min({f[1], f[4], f[7]})), y1 = lim(std::max({f[1], f[4], f[7]}));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) cell[static_cast<std::size_t>(y * n + x)].push_back(i);
        }
        w.first.push_back(0);
        for (const auto& c : cell) w.which.insert(w.which.end(), c.begin(), c.end()), w.first.push_back(static_cast<std::uint32_t>(w.which.size()));
    }

    // ---- the lanes of the streets ----
    for (const auto& s : d.splines) {
        const auto def = ospl::load_sli_shared(s.sli_path);
        if (!def || def->only_editor || s.set_collapsed) continue;
        for (std::size_t i = 0; i < def->paths.size(); ++i) {
            const auto& q = def->paths[i];
            Path p{s.id, false, static_cast<int>(i), q.direction, q.typ};
            if (s.mirror && p.dir != 2) p.dir = p.dir == 1 ? 0 : 1; // (a mirrored street is driven the other way)
            p.width = q.width > 0.1f ? q.width : 3.f, p.offset = s.mirror ? -q.lateral : q.lateral;
            const int n = std::max(2, static_cast<int>(s.length) + 1);
            for (int k = 0; k < n; ++k) {
                const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(k) / static_cast<float>(n - 1), q.lateral, q.height);
                p.p.push_back(corner + V3{e.x, e.y, e.z});
            }
            add_path(w, p, s.path_rules);
        }
    }
    // ---- the objects: crossings, stops, what stands in the way ----
    std::unordered_map<std::int32_t, const Instance*> shown;
    for (const auto& i : b.instances)
        if (i.kind != Kind::spline) shown[i.id] = &i;
    struct Obj {
        std::int32_t id;
        const fs::path* file;
        const om::MapObjectInst* o;
    };
    std::vector<Obj> all;
    for (const auto& o : d.objects) all.push_back({o.id, &o.sco_path, &o});
    for (const auto& o : d.attachments) all.push_back({o.child_id, &o.sco_path, nullptr});
    for (const auto& o : d.spline_attachments) all.push_back({o.instance_id, &o.sco_path, nullptr});
    static const std::vector<om::PathRuleEntry> none;
    for (const auto& q : all) {
        const auto* s = osco::load_sco(*q.file);
        if (!s) continue;
        Mat at;
        if (q.o) {
            at = object_rotation(q.o->rotation_deg.x, q.o->rotation_deg.y, q.o->rotation_deg.z);
            set_origin(at, {q.o->position.x, q.o->position.y, osco::world_height(*s, q.o->position.z, omsi::editor::sample_terrain_height(b.heights, b.size, q.o->position.x, q.o->position.y))});
        } else if (const auto i = shown.find(q.id); i != shown.end()) at = i->second->at;
        else continue;
        const V3 o = corner + origin_of(at);
        float yaw, pitch, bank;
        angles_of(at, yaw, pitch, bank);
        bool lit = false;
        for (std::size_t i = 0; i < s->paths.size(); ++i) {
            const auto& r = s->paths[i];
            Path p{q.id, true, static_cast<int>(i), r.direction, r.type};
            p.turn = r.blinker == 2 ? 1 : r.blinker == 3 ? 2 : 0, p.width = r.width > 0.1f ? r.width : 3.f;
            if (r.has_use_traffic_light && r.use_traffic_light >= 0) {
                lit = true;
                p.light = q.id, p.light_index = r.use_traffic_light;
                if (!s->traffic_lights_group && q.o && q.o->varparent_id) p.light = q.o->varparent_id; // (its parent runs the lights)
            }
            auto mini = osco::sco_path_to_spline_inst(r);
            float len = std::fabs(r.length);
            if (const float rad = std::fabs(r.radius); rad > 0.001f && len <= 360.f && len / rad > 3.2f) len = rad * len * k_deg; // (some files give degrees)
            mini.length = std::max(0.05f, len);
            const int n = std::max(2, static_cast<int>(mini.length) + 1);
            for (int k = 0; k < n; ++k) {
                const auto e = ospl::evaluate_spline(mini, mini.length * static_cast<float>(k) / static_cast<float>(n - 1));
                p.p.push_back(corner + move({e.x, e.y, e.z}, at));
            }
            add_path(w, p, q.o ? q.o->path_rules : none);
        }
        if (lit || s->traffic_lights_group) w.lights.push_back({q.id, omsi::path_utf8(*q.file)});
        static const std::vector<std::string> no_text;
        const auto& text = q.o ? q.o->strings : no_text;
        if (s->special == osco::ScoSpecial::Busstop) {
            TileWorld::Stop t;
            t.name = text.empty() ? std::string() : text[0];
            t.s.id = q.id, t.s.x = o.x, t.s.y = o.y, t.s.z = o.z, t.s.heading = yaw;
            t.s.enter_max = number(text, 1, 1.f), t.s.enter_min = number(text, 2, 0.f), t.s.exit_weight = number(text, 3, 0.5f * (t.s.enter_max + t.s.enter_min));
            t.s.length = number(text, 4, 30.f), t.s.side = number(text, 5, 0.f);
            w.stops.push_back(std::move(t));
        } else if (s->special == osco::ScoSpecial::EntryPoint) w.starts.push_back({text.empty() ? std::string() : text[0], o.x, o.y, o.z, yaw});
        else {
            TileWorld::Thing t;
            t.o.id = q.id, t.o.x = o.x, t.o.y = o.y, t.o.z = o.z, t.o.heading = yaw, t.sco = omsi::path_utf8(*q.file);
            w.things.push_back(std::move(t));
        }
        // what a bus runs into: its [boundingbox], unless it is flat, or so big that the street goes through it
        if (!s->fixed || s->no_collision || s->surface || s->only_editor_mesh || s->tree.valid) continue;
        if (!s->collision_mesh.empty()) {
            if (auto shape = omsi::vehicle::load_collision_shape(osco::resolve_sco_o3d(q.file->parent_path(), s->collision_mesh))) w.walls.emplace_back(std::move(shape), omsi::vehicle::Vec3d{o.x, o.y, o.z}, yaw, q.id);
            continue;
        }
        if (s->has_boundingbox && s->bbox_h > 0.4f && s->bbox_off_z + s->bbox_h * 0.5f > 0.3f && s->bbox_w > 0.05f && s->bbox_l > 0.05f && s->bbox_w < 60.f && s->bbox_l < 60.f) {
            const float h = yaw * k_deg, sn = std::sin(h), cs = std::cos(h);
            OoBox x{};
            x.cx = o.x + cs * s->bbox_off_x + sn * s->bbox_off_y, x.cy = o.y - sn * s->bbox_off_x + cs * s->bbox_off_y;
            x.half_x = s->bbox_w * 0.5f, x.half_y = s->bbox_l * 0.5f, x.heading = h;
            x.z0 = o.z + s->bbox_off_z - s->bbox_h * 0.5f, x.z1 = o.z + s->bbox_off_z + s->bbox_h * 0.5f;
            x.id = q.id;
            if (s->crash_pole) x.pole_mass_t = s->crash_pole_mass_t, x.pole_load_kn = s->crash_pole_load_kn;
            bool through = false;
            if (s->bbox_w > 3.f || s->bbox_l > 3.f)
                for (std::size_t i = 0, k = 0; i < w.lanes.size() && !through; ++i)
                    for (int j = 0; j < w.lanes[i].n_points; ++j, k += 3) {
                        const float dx = w.points[k] - static_cast<float>(x.cx), dy = w.points[k + 1] - static_cast<float>(x.cy);
                        if (w.lanes[i].kind == 0 && std::fabs(dx * cs - dy * sn) < x.half_x && std::fabs(dx * sn + dy * cs) < x.half_y && w.points[k + 2] > x.z0 - 1.0 && w.points[k + 2] < x.z1 - 0.5) through = true;
                    }
            if (!through) w.boxes.push_back(x);
        }
    }
    { // (and the squares round it: a car's wheels are beside the middle of its lane)
        const int n = static_cast<int>(b.size / k_cell) + 1;
        w.lane_top.assign(static_cast<std::size_t>(n * n), -1e9f);
        std::size_t k = 0;
        for (const auto& l : w.lanes)
            for (int j = 0; j < l.n_points; ++j, k += 3) {
                if (l.kind != 0) continue;
                const int cx = static_cast<int>(std::floor((w.points[k] - b.ox) / k_cell)), cy = static_cast<int>(std::floor((w.points[k + 1] - b.oy) / k_cell));
                for (int y = std::max(0, cy - 1); y <= std::min(n - 1, cy + 1); ++y)
                    for (int x = std::max(0, cx - 1); x <= std::min(n - 1, cx + 1); ++x) {
                        auto& h = w.lane_top[static_cast<std::size_t>(y * n + x)];
                        h = std::max(h, w.points[k + 2]);
                    }
            }
    }
    return out;
}

bool ground(const Tiles& t, double x, double y, double top, double& z) {
    const TileWorld* in = nullptr;
    for (const auto& [k, w] : t)
        if (x >= w->ox && y >= w->oy && x < w->ox + w->size && y < w->oy + w->size) in = w.get();
    if (!in) return false;
    const float soil = omsi::editor::sample_terrain_height(in->heights, in->size, static_cast<float>(x - in->ox), static_cast<float>(y - in->oy));
    float below = 0, above = 0;
    int got = 0;
    bool street = false; // (the soil under a street is not met, even where it comes a little through)
    const auto take = [&](float h) {
        if (h <= top) below = got & 1 ? std::max(below, h) : h, got |= 1;
        else above = got & 2 ? std::min(above, h) : h, got |= 2;
    };
    for (const auto& [k, w] : t) {
        const float lx = static_cast<float>(x - w->ox), ly = static_cast<float>(y - w->oy);
        if (lx < -40.f || ly < -40.f || lx > w->size + 40.f || ly > w->size + 40.f) continue;
        w->each_face(lx, ly, [&](float h) { street |= std::fabs(h - soil) < 1.5f, take(h); });
    }
    if (!street) take(soil);
    z = got & 1 ? below : above;
    return true;
}
double street_top(const Tiles& t, double x, double y) {
    for (const auto& [k, w] : t) {
        if (x < w->ox || y < w->oy || x >= w->ox + w->size || y >= w->oy + w->size) continue;
        const int n = static_cast<int>(w->size / k_cell) + 1;
        const auto c = static_cast<std::size_t>(static_cast<int>((y - w->oy) / k_cell) * n + static_cast<int>((x - w->ox) / k_cell));
        const float soil = omsi::editor::sample_terrain_height(w->heights, w->size, static_cast<float>(x - w->ox), static_cast<float>(y - w->oy));
        return (c < w->lane_top.size() && w->lane_top[c] > -1e8f ? w->lane_top[c] : soil) + 1.5;
    }
    return 1e9;
}
bool nearest_lane(const Tiles& t, float x, float y, float reach, V3& at, float& heading) {
    float best = reach * reach;
    bool got = false;
    for (const auto& [k, w] : t) {
        std::size_t p = 0;
        for (const auto& l : w->lanes) {
            // (well inside a street of some length: a bus takes room)
            if (l.kind == 0 && l.source == 1 && !l.no_cars && l.n_points > 24)
                for (int i = 12; i + 12 < l.n_points; ++i) {
                    const float* q = &w->points[p + static_cast<std::size_t>(i) * 3];
                    const float dx = q[0] - x, dy = q[1] - y, d2 = dx * dx + dy * dy;
                    if (d2 < best) best = d2, got = true, at = {q[0], q[1], q[2]}, heading = std::atan2(q[3] - q[0], q[4] - q[1]) / k_deg;
                }
            p += static_cast<std::size_t>(l.n_points) * 3;
        }
    }
    return got;
}
bool lane_along(const Tiles& t, float x, float y, float reach, float heading, V3& at, float& its) {
    float best = reach * reach;
    bool got = false;
    for (const auto& [k, w] : t) {
        std::size_t p = 0;
        for (const auto& l : w->lanes) {
            if (l.kind == 0)
                for (int i = 0; i + 1 < l.n_points; ++i) {
                    const float* q = &w->points[p + static_cast<std::size_t>(i) * 3];
                    const float dx = q[0] - x, dy = q[1] - y, d2 = dx * dx + dy * dy;
                    if (d2 >= best) continue;
                    const float h = std::atan2(q[3] - q[0], q[4] - q[1]) / k_deg;
                    if (std::fabs(std::remainder(h - heading, 360.f)) < 45.f) best = d2, got = true, at = {q[0], q[1], q[2]}, its = h;
                }
            p += static_cast<std::size_t>(l.n_points) * 3;
        }
    }
    return got;
}
} // namespace feditor
