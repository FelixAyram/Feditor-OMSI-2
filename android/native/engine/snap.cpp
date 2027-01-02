// Where streets and crossings meet: the ends of the lanes ([path]) of the .sli and the .sco round a place, a street laid
// from one to another, the gap between two closed.
#include "engine/editor.hpp"

#include "omsi/crossing_height_deform.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>

namespace feditor {
namespace osco = omsi::sco;
namespace ospl = omsi::spline;
namespace {
V3 ahead(float h) { return {std::sin(h * k_deg), std::cos(h * k_deg), 0}; }
V3 right(float h) { return {std::cos(h * k_deg), -std::sin(h * k_deg), 0}; }
float turn(float a) { return std::remainder(a, 360.f); }
// the middle of the lanes of a street: what it carries (0 cars, 2.. rails; -1 nothing) and how far to its right
struct Lanes {
    int type = -1;
    float mid = 0;
};
Lanes lanes_of(const fs::path& sli, bool mirror) {
    Lanes o;
    const auto def = sli.empty() ? nullptr : ospl::load_sli_shared(sli);
    if (!def) return o;
    for (const auto& p : def->paths)
        if (p.typ != 1 && (o.type < 0 || p.typ < o.type)) o.type = p.typ;
    float lo = 1e9f, hi = -1e9f;
    for (const auto& p : def->paths)
        if (p.typ == o.type) lo = std::min(lo, p.lateral), hi = std::max(hi, p.lateral);
    if (o.type >= 0) o.mid = (lo + hi) * (mirror ? -0.5f : 0.5f);
    return o;
}
// The mouths of an object: where its lanes come to its edge. In its own metres.
struct Mouth {
    V3 at;
    float out = 0;
    int type = 0;
};
std::vector<Mouth> mouths_of(const osco::SceneryObject& s) {
    struct End {
        V3 p;
        float out;
        int type;
        bool start, used = false;
    };
    std::vector<End> v;
    for (const auto& r : s.paths) {
        if (r.type == 1 || !(std::fabs(r.length) > 0.05f)) continue;
        auto m = osco::sco_path_to_spline_inst(r);
        if (const float rad = std::fabs(r.radius), len = std::fabs(r.length); rad > 0.001f && len <= 360.f && len / rad > 3.2f) m.length = rad * len * k_deg; // (some files give degrees)
        const auto e = ospl::evaluate_spline(m, m.length);
        v.push_back({{r.x, r.y, r.z}, turn(r.heading_deg + 180.f), r.type, true}), v.push_back({{e.x, e.y, e.z}, turn(e.heading_rad / k_deg), r.type, false});
    }
    // (an end another lane goes on from is inside)
    std::vector<End> edge;
    for (const auto& a : v)
        if (std::none_of(v.begin(), v.end(), [&](const End& b) { return b.start != a.start && b.type == a.type && std::hypot(a.p.x - b.p.x, a.p.y - b.p.y) < 0.4f && std::fabs(turn(a.out - b.out)) > 120.f; }))
            edge.push_back(a);
    std::vector<Mouth> out;
    for (auto& a : edge) {
        if (a.used) continue;
        const V3 r = right(a.out), f = ahead(a.out);
        float lo = 0, hi = 0, z = 0;
        int n = 0;
        for (auto& b : edge) {
            const V3 d = b.p - a.p;
            const float u = d.x * r.x + d.y * r.y, w = d.x * f.x + d.y * f.y;
            if (b.used || b.type != a.type || std::fabs(turn(b.out - a.out)) > 12.f || std::fabs(w) > 2.5f || std::fabs(u) > 16.f) continue;
            b.used = true, lo = std::min(lo, u), hi = std::max(hi, u), z += b.p.z, ++n;
        }
        V3 m = a.p + r * ((lo + hi) * 0.5f);
        m.z = z / static_cast<float>(std::max(n, 1));
        out.push_back({m, a.out, a.type});
    }
    return out;
}
const Instance* shown(const TileBuild& b, std::int32_t id) {
    for (const auto& i : b.instances)
        if (i.id == id && i.kind != Kind::spline) return &i;
    return nullptr;
}
} // namespace

std::vector<Editor::Joint> Editor::joints(float x, float y, float reach, std::int32_t but) const {
    std::vector<Joint> v;
    const auto add = [&](const Joint& j) {
        if (std::hypot(j.at.x - x, j.at.y - y) < reach) v.push_back(j);
    };
    for (const auto& [k, g] : e_.renderer().tiles()) {
        const auto now = e_.scene().data(k); // (the picture of what was just drawn may come later)
        if (!now) continue;
        const float ox = g.b->ox, oy = g.b->oy;
        for (const auto& s : now->splines) {
            if (s.id == but || s.set_collapsed) continue;
            const float sx = ox + s.position.x - x, sy = oy + s.position.y - y;
            if (std::hypot(sx, sy) > reach + s.length) continue;
            const auto l = lanes_of(s.sli_path, s.mirror);
            if (!s.next_id) {
                const auto e = ospl::evaluate_spline(s, s.length);
                add({{ox + e.x, oy + e.y, e.z}, e.heading_rad / k_deg, l.mid, l.type, s.id, false});
            }
            if (!s.prev_id) add({{ox + s.position.x, oy + s.position.y, s.position.z}, turn(s.heading_deg + 180.f), -l.mid, l.type, s.id, true});
        }
        for (const auto& o : now->objects) {
            if (o.id == but || std::hypot(ox + o.position.x - x, oy + o.position.y - y) > reach + 60.f) continue;
            const auto* s = osco::load_sco(o.sco_path);
            if (!s || s->paths.empty()) continue;
            const auto* i = shown(*g.b, o.id);
            if (!i) continue;
            for (const auto& m : mouths_of(*s)) add({V3{ox, oy, 0} + move(m.at, i->at), turn(m.out + o.rotation_deg.x), 0, m.type, 0, false});
        }
    }
    // (two things that already meet there: no free end)
    std::vector<Joint> free;
    for (const auto& a : v)
        if (std::none_of(v.begin(), v.end(), [&](const Joint& b) { return &a != &b && std::hypot(a.at.x - b.at.x, a.at.y - b.at.y) < 0.5f && std::fabs(turn(a.out - b.out)) > 150.f; })) free.push_back(a);
    return free;
}
V3 Editor::street_from(const Joint& j, const fs::path& sli, bool arrives) const { // its line's place there, lane on lane
    const auto l = lanes_of(sli, false);
    if (l.type < 0 || l.type != j.type) return j.at;
    return j.at + right(j.out) * (j.mid - (arrives ? -l.mid : l.mid));
}
bool Editor::joint_near(float x, float y, float reach, Joint& out, std::int32_t but) const {
    float best = reach;
    for (const auto& j : joints(x, y, reach, but))
        if (const float d = std::hypot(j.at.x - x, j.at.y - y); d < best) best = d, out = j;
    return best < reach;
}
bool Editor::street_near(float x, float y, float reach, V3& at, float& heading, std::int32_t but) const { // on the line of a street
    float best = reach;
    for (const auto& [k, g] : e_.renderer().tiles()) {
        const auto now = e_.scene().data(k); // (the picture of what was just drawn may come later)
        if (!now) continue;
        for (const auto& s : now->splines) {
            if (s.id == but || s.set_collapsed || std::hypot(g.b->ox + s.position.x - x, g.b->oy + s.position.y - y) > reach + s.length) continue;
            const int n = std::max(1, static_cast<int>(s.length));
            for (int i = 0; i <= n; ++i) {
                const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n));
                const float d = std::hypot(g.b->ox + e.x - x, g.b->oy + e.y - y);
                if (d < best) best = d, at = {g.b->ox + e.x, g.b->oy + e.y, e.z}, heading = e.heading_rad / k_deg;
            }
        }
    }
    return best < reach;
}
bool Editor::path_near(float x, float y, float reach, V3& at, float& heading, std::int32_t but) const { // on a lane, a sidewalk's way or a rail
    float best = reach;
    const auto along = [&](const om::SplineInst& s, float side, float up, auto put) {
        const int n = std::max(2, static_cast<int>(s.length));
        V3 last;
        for (int i = 0; i <= n; ++i) {
            const auto e = ospl::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n), side, up);
            const V3 p = put(V3{e.x, e.y, e.z});
            if (i) {
                const V3 d = p - last;
                const float l2 = d.x * d.x + d.y * d.y, t = l2 > 0 ? std::clamp(((x - last.x) * d.x + (y - last.y) * d.y) / l2, 0.f, 1.f) : 0;
                const V3 q = last + d * t;
                if (const float r = std::hypot(q.x - x, q.y - y); r < best) best = r, at = q, heading = std::atan2(d.x, d.y) / k_deg;
            }
            last = p;
        }
    };
    for (const auto& [k, g] : e_.renderer().tiles()) {
        const auto now = e_.scene().data(k); // (the picture of what was just drawn may come later)
        if (!now) continue;
        const V3 o{g.b->ox, g.b->oy, 0};
        for (const auto& s : now->splines) {
            if (s.id == but || s.set_collapsed || std::hypot(o.x + s.position.x - x, o.y + s.position.y - y) > 30.f + s.length) continue;
            if (const auto def = ospl::load_sli_shared(s.sli_path))
                for (const auto& p : def->paths) along(s, p.lateral, p.height, [&](V3 q) { return o + q; });
        }
        for (const auto& b : now->objects) {
            if (b.id == but || std::hypot(o.x + b.position.x - x, o.y + b.position.y - y) > 60.f) continue;
            const auto* s = osco::load_sco(b.sco_path);
            const auto* i = s && !s->paths.empty() ? shown(*g.b, b.id) : nullptr;
            if (!i) continue;
            for (const auto& p : s->paths) along(osco::sco_path_to_spline_inst(p), 0, 0, [&](V3 q) { return o + move(q, i->at); });
        }
    }
    return best < reach;
}
bool Editor::snap_object(const fs::path& sco, std::int32_t id, V3& at, float& yaw, bool fresh) {
    const auto* s = osco::load_sco(sco);
    if (!s) return false;
    // a crossing: one of its mouths to the end of a street (or of another crossing)
    if (!s->paths.empty()) {
        float best = 6.f;
        V3 to;
        float its = yaw;
        for (const auto& m : mouths_of(*s)) {
            const V3 p = at + ahead(yaw) * m.at.y + right(yaw) * m.at.x;
            for (const auto& j : joints(p.x, p.y, best, id)) {
                if (j.type != m.type) continue;
                const float d = std::hypot(j.at.x - p.x, j.at.y - p.y), h = turn(j.out + 180.f - m.out);
                if (d >= best || (!fresh && std::fabs(turn(h - yaw)) > 60.f)) continue;
                const V3 w = j.at + right(j.out) * j.mid;
                best = d, its = h, to = w - ahead(h) * m.at.y - right(h) * m.at.x, to.z = osco::skip_terrain_add(*s) ? w.z - m.at.z : at.z;
            }
        }
        if (best < 6.f) return at = to, yaw = its, true;
    }
    V3 p;
    float h;
    if (!path_near(at.x, at.y, fresh ? 1.5f : 1.f, p, h, id)) return false;
    at.x = p.x, at.y = p.y;
    if (fresh) yaw = h;
    else
        for (const float q : {0.f, 90.f, 180.f, 270.f}) // (as it stands, but square to the lane)
            if (std::fabs(turn(h + q - yaw)) < 20.f) {
                yaw = h + q;
                break;
            }
    return true;
}

std::vector<om::SplineInst> Editor::lay(V3 a, float heading, bool any_heading, V3 b, const Joint* to) {
    std::vector<om::SplineInst> v;
    om::SplineInst s;
    s.position = {a.x, a.y, a.z, 1.f}, s.heading_deg = heading;
    const auto single = [&] {
        ospl::fit_spline_to_xy(a.x, a.y, s.heading_deg, b.x, b.y, s.length, s.radius);
        if (std::fabs(s.radius) > 3000.f) s.radius = 0;
        v.push_back(s);
        return v;
    };
    const float dx = b.x - a.x, dy = b.y - a.y, c = dx * dx + dy * dy, way = std::atan2(dx, dy) / k_deg;
    if (any_heading) { // one arc that arrives as the other street leaves
        s.heading_deg = to ? 2.f * way - (to->out + 180.f) : way;
        if (to && std::fabs(turn(s.heading_deg - way)) > 100.f) s.heading_deg = way;
        return single();
    }
    if (!to) return single();
    // two arcs, each as long a start as the other (a biarc)
    const V3 t0 = ahead(heading), t1 = ahead(to->out + 180.f);
    const float vt = dx * (t0.x + t1.x) + dy * (t0.y + t1.y), q = 2.f * (1.f - (t0.x * t1.x + t0.y * t1.y));
    float d = -1;
    if (q > 1e-4f) d = (-vt + std::sqrt(std::max(0.f, vt * vt + q * c))) / q;
    else if (const float l = dx * t1.x + dy * t1.y; l > 0.1f) d = c / (4.f * l);
    if (!(d > 0.05f) || d * d > c * 4.f) return single();
    const float mx = (a.x + b.x + d * (t0.x - t1.x)) * 0.5f, my = (a.y + b.y + d * (t0.y - t1.y)) * 0.5f;
    ospl::fit_spline_to_xy(a.x, a.y, heading, mx, my, s.length, s.radius);
    if (std::fabs(s.radius) > 3000.f) s.radius = 0;
    const auto e = ospl::evaluate_spline(s, s.length);
    om::SplineInst n;
    n.position = {e.x, e.y, a.z, 1.f}, n.heading_deg = e.heading_rad / k_deg;
    ospl::fit_spline_to_xy(e.x, e.y, n.heading_deg, b.x, b.y, n.length, n.radius);
    if (std::fabs(n.radius) > 3000.f) n.radius = 0;
    const float all = s.length + n.length;
    if (!(all < 4.f * std::sqrt(c) + 10.f) || (s.radius != 0 && std::fabs(s.radius) < 3.f) || (n.radius != 0 && std::fabs(n.radius) < 3.f)) return single();
    n.position.z = a.z + (b.z - a.z) * s.length / all;
    if (s.radius == 0 && n.radius == 0 && std::fabs(turn(n.heading_deg - heading)) < 0.05f) { // straight on: one
        s.length = all, v.push_back(s);
        return v;
    }
    if (s.length > 0.3f) v.push_back(s);
    if (n.length > 0.3f) v.push_back(n);
    return v;
}
bool Editor::put_streets(const std::string& file, std::vector<om::SplineInst> v, float end_z, std::int32_t prev, std::int32_t next) {
    auto& sc = e_.scene();
    const auto p = sc.omsi() / omsi::text_path(file);
    if (v.empty() || !ospl::load_sli_shared(p)) return false;
    TileKey k = sc.tile_at(v[0].position.x, v[0].position.y), other = k;
    if (!sc.has(k)) return false;
    for (const auto& s : v)
        if (!(s.length > 0.25f) || s.length > 2000.f) return false;
    const auto there = [&](std::int32_t id, TileKey& q) {
        for (const auto& [t, g] : e_.renderer().tiles())
            if (const auto now = id ? e_.scene().data(t) : nullptr)
                for (const auto& s : now->splines)
                    if (s.id == id) return q = t, true;
        return false;
    };
    if (!there(prev, k)) prev = 0; // (joined to one of another tile: it stays in that tile's file)
    if (!there(next, other) || !(other == k)) next = 0;
    Change c(*this);
    auto& t = c.tile(k);
    float ox, oy, size;
    sc.corner(k, ox, oy, size);
    const auto find = [&](std::int32_t id) { return std::find_if(t.splines.begin(), t.splines.end(), [&](const auto& s) { return s.id == id; }); };
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto& s = v[i];
        const float z = i + 1 < v.size() ? v[i + 1].position.z : end_z, grad = (z - s.position.z) / s.length * 100.f;
        s.sli_path = p, s.id = new_id(), s.position.x -= ox, s.position.y -= oy, s.heading_deg = std::fmod(s.heading_deg + 720.f, 360.f);
        s.start_grad = s.end_grad = std::fabs(grad) < 0.02f ? 0.f : std::clamp(grad, -25.f, 25.f);
        s.terrain_align = 1, s.prev_id = prev;
        if (prev) find(prev)->next_id = s.id;
        prev = s.id;
        if (i + 1 == v.size() && next) s.next_id = next, find(next)->prev_id = s.id;
        t.splines.push_back(s);
    }
    sel_ = {};
    sel_.kind = Kind::spline, sel_.id = v[0].id, sel_.tile = k;
    c.commit();
    refresh();
    undo_.back().sel_after = sel_;
    return true;
}
// AA, as on the PC: one end of a street or of a crossing, then another, and the street between them makes itself.
std::vector<Editor::Joint>& Editor::ends() {
    const V3 c = e_.orbit.at;
    if (ends_edit_ != edits_ || std::hypot(c.x - ends_at_.x, c.y - ends_at_.y) > 60.f || ++ends_age_ > 90) ends_ = joints(c.x, c.y, 300.f, 0), ends_edit_ = edits_, ends_at_ = c, ends_age_ = 0;
    return ends_;
}
void Editor::join_from_selected() {
    join = {};
    if (sel_.kind != Kind::spline) return;
    ends_edit_ = ~0ull;
    for (const auto& j : ends())
        if (j.id == sel_.id && (!join.from || !j.start)) join.from = true, join_a_ = j;
}
void Editor::join_at(float x, float y) {
    auto& r = e_.renderer();
    const float reach = static_cast<float>(std::min(r.width(), r.height())) * 0.08f;
    float best = reach;
    const Joint* to = nullptr;
    ends_edit_ = ~0ull;
    for (const auto& j : ends()) {
        for (const V3 p : {j.at, j.at + right(j.out) * j.mid}) {
            float sx, sy;
            if (!r.project(e_.camera, p, sx, sy)) continue;
            if (const float d = std::hypot(sx - x, sy - y); d < best) best = d, to = &j;
        }
    }
    join.why.clear();
    if (!to) return void(join.from = false); // (a tap on nothing leaves it, as there)
    const Joint b = *to;
    const auto same = [](const Joint& p, const Joint& q) { return p.id == q.id && p.start == q.start && std::hypot(p.at.x - q.at.x, p.at.y - q.at.y) < 0.1f; };
    if (!join.from || same(b, join_a_)) {
        join.from = !join.from, join_a_ = b;
        return;
    }
    if (b.type != join_a_.type) return void(join.why = "type");
    // as the street it leaves; from a crossing, as the one it reaches, or the one chosen for drawing
    std::string file = place_file;
    for (const auto& [k, g] : e_.renderer().tiles())
        if (const auto d = e_.scene().data(k))
            for (const auto& s : d->splines)
                if (s.id == (join_a_.id ? join_a_.id : b.id) && s.id) file = relative(s.sli_path);
    if (file.empty()) return void(join.why = "street");
    const auto sli = e_.scene().omsi() / omsi::text_path(file);
    const V3 p = street_from(join_a_, sli, false), q = street_from(b, sli, true);
    auto v = lay(p, join_a_.out, false, q, &b);
    if (v.empty()) return void(join.why = "tight");
    const auto e = ospl::evaluate_spline(v.back(), v.back().length);
    if (std::hypot(e.x - q.x, e.y - q.y) > 0.2f || std::fabs(turn(e.heading_rad / k_deg - b.out - 180.f)) > 3.f) return void(join.why = "tight"); // (no kinks)
    if (!put_streets(file, std::move(v), q.z, join_a_.start ? 0 : join_a_.id, b.start ? b.id : 0)) return void(join.why = "tight");
    join.from = false, ++join.n;
}
bool Editor::fill() { // from the free end of the street picked to the nearest one ahead of it
    if (sel_.kind != Kind::spline) return false;
    const auto d = e_.scene().data(sel_.tile);
    if (!d) return false;
    float ox, oy, size;
    e_.scene().corner(sel_.tile, ox, oy, size);
    const auto s = std::find_if(d->splines.begin(), d->splines.end(), [&](const auto& q) { return q.id == sel_.id; });
    if (s == d->splines.end()) return false;
    const auto file = s->sli_path;
    const auto at = s->position;
    std::vector<Joint> mine;
    for (const auto& j : joints(ox + at.x, oy + at.y, s->length + 1.f, 0))
        if (j.id == sel_.id) mine.push_back(j);
    float best = 250.f;
    Joint from, to;
    for (const auto& a : mine)
        for (const auto& b : joints(a.at.x, a.at.y, best, sel_.id)) {
            const V3 w = b.at - a.at;
            const float l = std::hypot(w.x, w.y), h = std::atan2(w.x, w.y) / k_deg;
            if (l < 0.5f || l >= best || std::fabs(turn(h - a.out)) > 75.f || std::fabs(turn(h + 180.f - b.out)) > 75.f || std::fabs(w.z) > 3.f + l * 0.2f) continue;
            if (b.type != a.type) continue;
            best = l, from = a, to = b;
        }
    if (best >= 250.f) return false;
    const V3 a = street_from(from, file, false), b = street_from(to, file, true);
    return put_streets(relative(file), lay(a, from.out, false, b, &to), b.z, from.start ? 0 : from.id, to.start ? to.id : 0);
}
} // namespace feditor
