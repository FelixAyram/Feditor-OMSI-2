// See omsi/street_tools.hpp: the objects that take the place of a stretch of street, and models of our own.
// The level crossing (its lights' program, the barriers' script, the bell) follows OpenAgus src/level_crossing.rs (AGPL-3.0).
#include "omsi/path_utf8.hpp"
#include "omsi/street_tools.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>

#include "editor/street_paint.hpp"
#include "omsi/o3d_writer.hpp"
#include "omsi/sco_types.hpp"
#include "routegen/art.hpp"
#include "ui/i18n.hpp"

namespace omsi::street {
namespace {
using ui::i18n::tr_lit;
constexpr float kPi = 3.14159265f, kDeg = 57.2957795f;
using P3 = std::array<float, 3>;

float smooth(float t) {
    t = (std::clamp)(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

std::uint16_t material(editor::JunctionResult& r, const fs::path& sli, const std::string& token, int alpha) {
    for (std::size_t i = 0; i < r.materials.size(); ++i)
        if (r.materials[i].token == token && r.materials[i].sli == sli) return static_cast<std::uint16_t>(i);
    editor::JunctionMaterial m;
    m.sli = sli, m.token = token, m.alpha = alpha;
    r.materials.push_back(m);
    return static_cast<std::uint16_t>(r.materials.size() - 1);
}
std::uint16_t own(editor::JunctionResult& r, int k) { return material(r, {}, kPaint[k].name, kPaint[k].alpha ? 1 : 0); }

// a flat face, counter-clockwise from where it is seen
void face(o3d::WritableMesh& m, const std::vector<P3>& p, const std::vector<std::array<float, 2>>& uv, std::uint16_t mat, bool both = false) {
    P3 n{};
    for (std::size_t i = 0; i < p.size(); ++i) { // (Newell: right for thin and bent ones too)
        const auto &a = p[i], &b = p[(i + 1) % p.size()];
        n[0] += (a[1] - b[1]) * (a[2] + b[2]), n[1] += (a[2] - b[2]) * (a[0] + b[0]), n[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-7f) return;
    for (const bool back : {false, true}) {
        if (back && !both) break;
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        for (std::size_t i = 0; i < p.size(); ++i) {
            o3d::Vertex v{};
            for (int j = 0; j < 3; ++j) v.position[j] = p[i][static_cast<std::size_t>(j)], v.normal[j] = (back ? -1.f : 1.f) * n[static_cast<std::size_t>(j)] / l;
            v.uv[0] = uv[i][0], v.uv[1] = uv[i][1];
            m.vertices.push_back(v);
        }
        for (std::uint32_t i = 2; i < p.size(); ++i)
            m.triangles.push_back(back ? o3d::TriangleU32{at, at + i, at + i - 1, mat} : o3d::TriangleU32{at, at + i - 1, at + i, mat});
    }
}

// The [path]s of a line of points with the way it looks at each: an arc from one to the next, through both.
struct Way {
    std::vector<P3> p;       // local
    std::vector<float> head; // degrees, clockwise from +y
};
void add_way(editor::JunctionResult& r, const Way& w, const editor::JunctionPath& like) {
    for (std::size_t i = 1; i < w.p.size(); ++i) {
        const auto &a = w.p[i - 1], &b = w.p[i];
        const float dx = b[0] - a[0], dy = b[1] - a[1], chord = std::hypot(dx, dy);
        if (chord < 1e-3f) continue;
        const float turn = std::remainder(w.head[i] - w.head[i - 1], 360.f);
        editor::JunctionPath p = like;
        p.x = a[0], p.y = a[1], p.z = a[2];
        p.heading_deg = std::atan2(dx, dy) * kDeg - turn * 0.5f;
        const float half = turn * 0.5f / kDeg;
        p.length = std::fabs(half) < 1e-4f ? chord : chord * half / std::sin(half);
        p.radius = std::fabs(turn) < 0.02f ? 0.f : p.length / (turn / kDeg);
        p.grad_start = p.grad_end = (b[2] - a[2]) / p.length;
        p.first = i == 1;
        r.paths.push_back(p);
    }
}

const spline::ProfilePoint* strip_at(const Def& d, float x, float z) { // the strip that covers x nearest to z
    const spline::ProfilePoint* best = nullptr;
    float bd = 1e9f;
    for (const auto& s : d.profiles)
        for (std::size_t i = 1; i < s.size(); ++i)
            if (s[i].x - s[i - 1].x > 0.05f && x >= s[i - 1].x && x <= s[i].x && std::fabs(s[i - 1].z - z) < bd) bd = std::fabs(s[i - 1].z - z), best = &s[0];
    return best;
}
std::uint16_t like_strip(editor::JunctionResult& r, const Def& d, const fs::path& sli, float x, float z, int spare) {
    const auto* s = strip_at(d, x, z);
    if (!s || s->material_id < 0 || static_cast<std::size_t>(s->material_id) >= d.textures.size()) return own(r, spare);
    const auto& t = d.textures[static_cast<std::size_t>(s->material_id)];
    return is_paint(t) ? material(r, {}, t, 0) : material(r, sli, t, 0);
}
} // namespace

void start_at(editor::JunctionResult& r, float x, float y, float z) {
    r.cx = x, r.cy = y, r.cz = z;
    r.mesh.z_up = true;
}

void add_loft(editor::JunctionResult& r, const Loft& l) {
    const float L = l.s.length;
    const int n = (std::max)(1, static_cast<int>(std::ceil(L / l.step)));
    std::vector<Def> d;
    for (int i = 0; i <= n; ++i) d.push_back(l.at(static_cast<float>(i) / static_cast<float>(n)));
    const auto at = [&](int i, float x, float z) -> P3 {
        const float s = L * static_cast<float>(i) / static_cast<float>(n);
        const auto e = spline::evaluate_spline(l.s, s, x, z);
        return {e.x - r.cx, e.y - r.cy, e.z - r.cz + (l.lift ? l.lift(s, x, z) : 0.f)};
    };
    const auto& d0 = d.front();
    for (std::size_t k = 0; k < d0.profiles.size(); ++k) {
        const int mi = d0.profiles[k].empty() ? -1 : d0.profiles[k][0].material_id;
        if (mi < 0 || static_cast<std::size_t>(mi) >= d0.textures.size()) continue;
        const auto& tex = d0.textures[static_cast<std::size_t>(mi)];
        const int alpha = static_cast<std::size_t>(mi) < d0.texture_alpha.size() ? d0.texture_alpha[static_cast<std::size_t>(mi)] : 0;
        const auto mat = is_paint(tex) ? material(r, {}, tex, alpha) : material(r, l.s.sli_path, tex, alpha);
        for (int i = 0; i < n; ++i) {
            const auto &a = d[static_cast<std::size_t>(i)].profiles, &b = d[static_cast<std::size_t>(i) + 1].profiles;
            if (k >= a.size() || k >= b.size() || a[k].size() != b[k].size()) continue;
            const float s0 = L * static_cast<float>(i) / static_cast<float>(n), s1 = L * static_cast<float>(i + 1) / static_cast<float>(n);
            for (std::size_t j = 1; j < a[k].size(); ++j) {
                const auto &p = a[k][j - 1], &q = a[k][j], &u = b[k][j], &v = b[k][j - 1];
                int paint = -1;
                if (l.paint) paint = l.paint((s0 + s1) * 0.5f, (p.x + q.x) * 0.5f, (p.z + q.z) * 0.5f);
                std::vector<P3> c{at(i, p.x, p.z), at(i, q.x, q.z), at(i + 1, u.x, u.z), at(i + 1, v.x, v.z)};
                std::vector<std::array<float, 2>> uv{{p.uv_x, s0 * p.y_tiling}, {q.uv_x, s0 * q.y_tiling}, {u.uv_x, s1 * u.y_tiling}, {v.uv_x, s1 * v.y_tiling}};
                if (paint >= 0) uv = {{p.x * 0.5f, s0 * 0.5f}, {q.x * 0.5f, s0 * 0.5f}, {u.x * 0.5f, s1 * 0.5f}, {v.x * 0.5f, s1 * 0.5f}};
                if (l.s.mirror) std::reverse(c.begin(), c.end()), std::reverse(uv.begin(), uv.end());
                face(r.mesh, c, uv, paint >= 0 ? own(r, paint) : mat);
            }
        }
    }
    // the lanes: in as many arcs as their bends and heights ask for
    const int m = (std::clamp)(static_cast<int>(std::ceil(L / (l.lift ? 1.f : 4.f))), 1, 40);
    for (std::size_t k = 0; k < d0.paths.size(); ++k) {
        const auto lane = [&](float t) {
            const float f = t * static_cast<float>(n);
            const int i = (std::clamp)(static_cast<int>(f), 0, n - 1);
            const auto &a = d[static_cast<std::size_t>(i)].paths[k], &b = d[static_cast<std::size_t>(i) + 1].paths[k];
            const float g = f - static_cast<float>(i);
            const float x = a.lateral + (b.lateral - a.lateral) * g, z = a.height + (b.height - a.height) * g;
            const auto e = spline::evaluate_spline(l.s, L * t, x, z);
            return P3{e.x - r.cx, e.y - r.cy, e.z - r.cz + (l.lift ? l.lift(L * t, x, z) : 0.f)};
        };
        Way w;
        for (int i = 0; i <= m; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(m);
            const auto p = lane((std::max)(0.f, t - 0.002f)), q = lane((std::min)(1.f, t + 0.002f));
            w.p.push_back(lane(t));
            w.head.push_back(std::atan2(q[0] - p[0], q[1] - p[1]) * kDeg);
        }
        const auto& like = d0.paths[k];
        bool against = like.direction == 1;
        if (l.s.mirror && like.direction != 2) against = !against;
        if (against) {
            std::reverse(w.p.begin(), w.p.end()), std::reverse(w.head.begin(), w.head.end());
            for (auto& h : w.head) h += 180.f;
        }
        editor::JunctionPath p;
        p.typ = like.typ;
        p.width = like.width;
        p.direction = like.direction == 2 ? 2 : 0;
        p.tl = like.typ == 0 ? l.light : like.typ == 2 ? l.rail_light : -1;
        const auto from = r.paths.size();
        add_way(r, w, p);
        if (p.tl >= 0) // (the light is where they come in: nobody stops for it half way)
            for (auto i = from + 1; i < r.paths.size(); ++i)
                if (p.direction != 2 || i + 1 < r.paths.size()) r.paths[i].tl = -1;
        if (like.typ == 0) ++r.car_links;
        if (l.marks && like.typ == 0) {
            const auto line = [&](bool end) {
                const float s0 = end ? L - 0.75f : 0.3f, s1 = s0 + 0.45f, hw = (std::min)(static_cast<float>(like.width), 3.6f) * 0.5f - 0.1f;
                const auto q = [&](float s, float x) {
                    const auto e = spline::evaluate_spline(l.s, s, x, like.height);
                    return P3{e.x - r.cx, e.y - r.cy, e.z - r.cz + 0.012f + (l.lift ? l.lift(s, x, like.height) : 0.f)};
                };
                std::vector<P3> c{q(s0, like.lateral - hw), q(s0, like.lateral + hw), q(s1, like.lateral + hw), q(s1, like.lateral - hw)};
                if (l.s.mirror) std::reverse(c.begin(), c.end());
                face(r.mesh, c, {{0, 0}, {1, 0}, {1, 0.2f}, {0, 0.2f}}, own(r, paint_white));
            };
            if (like.direction != 1) line(l.s.mirror);
            if (like.direction != 0) line(!l.s.mirror);
        }
    }
}

namespace {
editor::JunctionResult begun(const SplineInst& s) {
    editor::JunctionResult r;
    const auto e = spline::evaluate_spline(s, 0.f);
    start_at(r, e.x, e.y, e.z);
    return r;
}
editor::JunctionResult no_street() {
    editor::JunctionResult r;
    r.error = tr_lit("Esa calle no tiene carriles para autos.");
    return r;
}
} // namespace

editor::JunctionResult make_bump(const SplineInst& s, int kind, float high) {
    const auto def = spline::load_sli_shared(s.sli_path);
    const auto c = def ? carriageway(*def) : Carriage{};
    if (!c.ok) return no_street();
    auto r = begun(s);
    Loft l;
    l.s = s;
    l.at = [def](float) { return *def; };
    l.step = 0.25f;
    const float mid = s.length * 0.5f;
    const auto shape = [=](float a) { // 0..1
        const float d = std::fabs(a - mid);
        if (kind == 1) return smooth((2.9f - d) / 1.1f);
        return d < 2.f ? 0.5f + 0.5f * std::cos(kPi * d / 2.f) : 0.f;
    };
    const auto on_road = [c](float x, float z) { return x > c.l - 0.02f && x < c.r + 0.02f && z < c.z + 0.06f; };
    l.lift = [=](float a, float x, float z) { return on_road(x, z) ? (kind == 2 ? -high : high) * shape(a) : 0.f; };
    l.paint = [=](float a, float x, float z) {
        if (!on_road(x, z) || x < c.l + 0.05f || x > c.r - 0.05f || shape(a) < 0.03f) return -1;
        return kind == 0 ? static_cast<int>(paint_bump) : kind == 1 ? (shape(a) > 0.98f ? static_cast<int>(paint_table) : static_cast<int>(paint_slab)) : static_cast<int>(paint_slab);
    };
    add_loft(r, l);
    return r;
}

editor::JunctionResult make_widening(const SplineInst& s, int side, bool grows) {
    const auto def = spline::load_sli_shared(s.sli_path);
    const float full = def ? lane_width(*def, side) : 0.f;
    if (full <= 0.f) return no_street();
    auto r = begun(s);
    Loft l;
    l.s = s;
    l.at = [=](float t) { return *with_lane(*def, side, (std::max)(0.02f, full * smooth(grows ? t : 1.f - t))); };
    add_loft(r, l);
    return r;
}

Bay make_bay(const SplineInst& s, int side, float depth, float a, float b) {
    Bay o;
    const auto def = spline::load_sli_shared(s.sli_path);
    if (!def || !with_bay(*def, side, depth, depth)) {
        o.r = no_street();
        return o;
    }
    o.r = begun(s);
    Loft l;
    l.s = s;
    const float L = s.length;
    l.at = [=](float t) {
        const float x = t * L, k = (std::min)(a > 0.f ? smooth(x / a) : 1.f, b > 0.f ? smooth((L - x) / b) : 1.f);
        return *with_bay(*def, side, depth * k, depth);
    };
    add_loft(o.r, l);
    // (its way is the last one)
    int i = static_cast<int>(o.r.paths.size()) - 1;
    while (i > 0 && !o.r.paths[static_cast<std::size_t>(i)].first) --i;
    for (; i >= 0 && i < static_cast<int>(o.r.paths.size()); ++i) o.bus.push_back(i);
    return o;
}

editor::JunctionResult make_median(const SplineInst& across, bool turn) {
    const auto def = spline::load_sli_shared(across.sli_path);
    float lo = 0.f, hi = 0.f, top = 0.f;
    const auto d = def ? median_strips(*def, turn, lo, hi, top) : std::nullopt;
    if (!d) {
        editor::JunctionResult r;
        r.error = tr_lit("Hace falta una avenida de doble mano.");
        return r;
    }
    auto r = begun(across);
    Loft l;
    l.s = across;
    l.at = [def = *d](float) { return def; };
    l.lift = [](float, float, float) { return 0.012f; }; // (over the crossing's own surface)
    add_loft(r, l);
    for (const float t : {0.f, static_cast<float>(across.length)}) { // its ends
        const auto at = [&](float x, float z) {
            const auto q = spline::evaluate_spline(across, t, x, z);
            return P3{q.x - r.cx, q.y - r.cy, q.z - r.cz};
        };
        face(r.mesh, {at(lo, top - 0.25f), at(hi, top - 0.25f), at(hi, top + 0.012f), at(lo, top + 0.012f)},
             {{0, 0.1f}, {(hi - lo) * 0.25f, 0.1f}, {(hi - lo) * 0.25f, 0}, {0, 0}}, own(r, paint_concrete), true);
    }
    return r;
}

editor::JunctionResult make_busway_end(const SplineInst& s, const Def& plain, float plat_l, float plat_r, bool opens) {
    std::vector<int> bus;
    if (!with_busway(plain, plat_l, plat_r, bus)) return no_street();
    auto r = begun(s);
    Loft l;
    l.s = s;
    l.at = [=](float t) {
        const float k = smooth(opens ? t : 1.f - t);
        std::vector<int> b;
        return *with_busway(plain, plat_l > 0.f ? (std::max)(0.02f, plat_l * k) : 0.f, plat_r > 0.f ? (std::max)(0.02f, plat_r * k) : 0.f, b);
    };
    add_loft(r, l);
    return r;
}

editor::JunctionResult make_dead_end(const SplineInst& s, bool at_start, float radius) {
    const auto def = spline::load_sli_shared(s.sli_path);
    const auto c = def ? carriageway(*def) : Carriage{};
    if (!c.ok) return no_street();
    const auto ed = edges(*def);
    const auto o = spline::evaluate_spline(s, at_start ? 0.f : static_cast<float>(s.length));
    editor::JunctionResult r;
    start_at(r, o.x, o.y, o.z);
    const float H = o.heading_rad + (at_start ? kPi : 0.f), ch = std::cos(H), sh = std::sin(H);
    // the street as one sees it leaving by that end: x to the right, y ahead
    const float f = (at_start ? -1.f : 1.f) * (s.mirror ? -1.f : 1.f);
    const float xa = c.l * f, xb = c.r * f, ea = ed.l * f, eb = ed.r * f;
    const float L = (std::min)(xa, xb), R = (std::max)(xa, xb), EL = (std::min)(ea, eb), ER = (std::max)(ea, eb);
    const float walk = (std::max)({L - EL, ER - R, 1.2f}), W = (std::min)(walk, 4.f), zr = c.z, zs = (std::max)({ed.zl, ed.zr, c.z + 0.12f});
    const auto road = like_strip(r, *def, s.sli_path, (c.l + c.r) * 0.5f, c.z, paint_concrete);
    const auto side = like_strip(r, *def, s.sli_path, ed.r - c.r > c.l - ed.l ? (c.r + ed.r) * 0.5f + 0.1f : (c.l + ed.l) * 0.5f - 0.1f, zs, paint_slab);
    const auto kerb = own(r, paint_concrete);
    const auto P = [&](float x, float y, float z) { return P3{x * ch + y * sh, y * ch - x * sh, z}; };
    const auto quad = [&](std::array<std::array<float, 3>, 4> q, std::uint16_t mat, bool up) {
        std::vector<P3> p;
        std::vector<std::array<float, 2>> uv;
        for (const auto& a : q) p.push_back(P(a[0], a[1], a[2])), uv.push_back(up ? std::array{a[0] * 0.3f, a[1] * 0.3f} : std::array{(a[0] + a[1]) * 0.25f, a[2] * 0.25f});
        face(r.mesh, p, uv, mat);
    };
    if (radius <= 0.f) {
        quad({{{L, 0, zr}, {R, 0, zr}, {R, 0, zs}, {L, 0, zs}}}, kerb, false);
        quad({{{L, 0, zs}, {R, 0, zs}, {R, 0.15f, zs}, {L, 0.15f, zs}}}, kerb, true);
        quad({{{L, 0.15f, zs}, {R, 0.15f, zs}, {R, W, zs}, {L, W, zs}}}, side, true);
        if (EL < L - 0.05f) quad({{{EL, 0, zs}, {L, 0, zs}, {L, W, zs}, {EL, W, zs}}}, side, true);
        if (ER > R + 0.05f) quad({{{R, 0, zs}, {ER, 0, zs}, {ER, W, zs}, {R, W, zs}}}, side, true);
        quad({{{ER, W, zs - 0.6f}, {EL, W, zs - 0.6f}, {EL, W, zs}, {ER, W, zs}}}, kerb, false);
        return r;
    }
    const float hw = (R - L) * 0.5f, m = (L + R) * 0.5f, rad = (std::max)(radius, hw + 0.5f);
    // the lanes: in by the kerb, round the circle and out
    int in = -1, out = -1;
    const auto xo = [&](const spline::SliPath& p) { return p.lateral * f; };
    const auto leaves = [&](const spline::SliPath& p) { // towards this end
        bool a = p.direction != 1;
        if (s.mirror && p.direction != 2) a = !a;
        return at_start ? !a : a;
    };
    const bool left = drives_left(*def);
    const float kside = left ? -1.f : 1.f; // the side they come by
    for (std::size_t i = 0; i < def->paths.size(); ++i) {
        const auto& p = def->paths[i];
        if (p.typ != 0) continue;
        const int k = static_cast<int>(i);
        if (p.direction == 2 || leaves(p))
            if (in < 0 || xo(p) * kside > xo(def->paths[static_cast<std::size_t>(in)]) * kside) in = k;
        if (p.direction == 2 || !leaves(p))
            if (out < 0 || xo(p) * kside < xo(def->paths[static_cast<std::size_t>(out)]) * kside) out = k;
    }
    const float turn = (std::max)(rad - 2.3f, 2.f), F = 7.f;
    // (the sidewalk along the street meets the one round the circle past the mouth)
    float d = std::sqrt((std::max)(rad * rad - hw * hw, (rad + W) * (rad + W) - (hw + W) * (hw + W))) + 0.05f;
    float a = 0.f, b = 0.f;
    const bool lanes = in >= 0 && out >= 0;
    if (lanes) {
        a = (std::clamp)((xo(def->paths[static_cast<std::size_t>(in)]) - m) * kside, -turn + 0.5f, turn - 0.2f);
        b = (std::clamp)((m - xo(def->paths[static_cast<std::size_t>(out)])) * kside, -turn + 0.5f, turn - 0.2f);
        for (const float q : {a, b}) d = (std::max)(d, std::sqrt((std::max)(0.f, (turn + F) * (turn + F) - (q + F) * (q + F))) + 0.5f);
    }
    // the outline from the right corner of the mouth round to the left one
    struct Pt {
        float x, y, nx, ny;
    };
    std::vector<Pt> ring{{R, 0, 1, 0}};
    const float a0 = -std::acos((std::min)(1.f, hw / rad)), a1 = kPi - a0;
    constexpr int N = 48;
    for (int i = 0; i <= N; ++i) {
        const float t = a0 + (a1 - a0) * static_cast<float>(i) / N;
        ring.push_back({m + rad * std::cos(t), d + rad * std::sin(t), std::cos(t), std::sin(t)});
    }
    ring.push_back({L, 0, -1, 0});
    ring[1].nx = 1, ring[1].ny = 0;
    ring[ring.size() - 2].nx = -1, ring[ring.size() - 2].ny = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto &p = ring[i], &q = ring[(i + 1) % ring.size()];
        face(r.mesh, {P(m, d, zr), P(p.x, p.y, zr), P(q.x, q.y, zr)}, {{m * 0.2f, d * 0.2f}, {p.x * 0.2f, p.y * 0.2f}, {q.x * 0.2f, q.y * 0.2f}}, road);
        if (i + 1 == ring.size()) break;
        const auto off = [&](const Pt& t, float w) { // the outline w further out: its two parts cut each other there
            const float y = d - std::sqrt((std::max)(0.f, (rad + w) * (rad + w) - (hw + w) * (hw + w)));
            if (t.y > 0.f && t.y < d && (t.y + t.ny * w < y || std::fabs(t.x + t.nx * w - m) < hw + w || t.ny == 0.f))
                return std::array<float, 2>{m + (t.x < m ? -1.f : 1.f) * (hw + w), y};
            return std::array<float, 2>{t.x + t.nx * w, t.y + t.ny * w};
        };
        const auto p1 = off(p, 0.15f), q1 = off(q, 0.15f), p2 = off(p, W), q2 = off(q, W);
        quad({{{q.x, q.y, zr}, {p.x, p.y, zr}, {p.x, p.y, zs}, {q.x, q.y, zs}}}, kerb, false);
        quad({{{p.x, p.y, zs}, {p1[0], p1[1], zs}, {q1[0], q1[1], zs}, {q.x, q.y, zs}}}, kerb, true);
        quad({{{p1[0], p1[1], zs}, {p2[0], p2[1], zs}, {q2[0], q2[1], zs}, {q1[0], q1[1], zs}}}, side, true);
        quad({{{p2[0], p2[1], zs - 0.6f}, {q2[0], q2[1], zs - 0.6f}, {q2[0], q2[1], zs}, {p2[0], p2[1], zs}}}, kerb, false);
    }
    if (!lanes) return r;
    const float ya = d - std::sqrt((turn + F) * (turn + F) - (a + F) * (a + F)), yb = d - std::sqrt((turn + F) * (turn + F) - (b + F) * (b + F));
    const float fa = std::atan2(d - ya, a + F), fb = std::atan2(d - yb, b + F); // how far each bends out
    float x = a, y = 0.f, h = 0.f; // (as if they drove on the right)
    const auto go = [&](float len, float rr) { // rr > 0 to the right
        if (len < 0.01f) return;
        editor::JunctionPath p;
        const auto q = P(m + x * kside, y, zr);
        p.x = q[0], p.y = q[1], p.z = zr;
        p.heading_deg = H * kDeg + h * kDeg * kside;
        p.radius = rr * kside, p.length = len, p.width = 3.f;
        r.paths.push_back(p);
        if (rr == 0.f) x += std::sin(h) * len, y += std::cos(h) * len;
        else {
            const float g = h + len / rr;
            x += rr * (std::cos(h) - std::cos(g)), y += rr * (std::sin(g) - std::sin(h));
            h = g;
        }
    };
    go(ya, 0.f);
    go(F * fa, F);
    go(turn * (kPi + fa + fb), -turn);
    go(F * fb, F);
    go(yb, 0.f);
    ++r.car_links;
    return r;
}

editor::JunctionResult make_driveway(const SplineInst& s, float along, int side, float wide) {
    const auto def = spline::load_sli_shared(s.sli_path);
    const auto c = def ? carriageway(*def) : Carriage{};
    if (!c.ok) return no_street();
    const auto ed = edges(*def);
    const bool hi = (side > 0) != static_cast<bool>(s.mirror); // the .sli's own right
    const float k = hi ? c.r : c.l, e = hi ? ed.r : ed.l, zt = hi ? ed.zr : ed.zl, g = hi ? 1.f : -1.f;
    editor::JunctionResult bad;
    if ((e - k) * g < 0.6f || zt - c.z < 0.03f) {
        bad.error = tr_lit("De ese lado la calle no tiene vereda.");
        return bad;
    }
    const float a = (std::clamp)(along - wide * 0.5f, 0.f, (std::max)(0.f, static_cast<float>(s.length) - wide));
    Loft l;
    l.s = piece(s, a, a + wide);
    auto r = begun(l.s);
    Def d;
    d.textures = {kPaint[paint_slab].name};
    d.texture_alpha = {0};
    const spline::ProfilePoint p[4] = {{k - g * 0.5f, c.z + 0.006f, 0.f, 0.4f, 0}, {k + g * 0.16f, zt + 0.012f, 0.25f, 0.4f, 0}, {e - g * 0.02f, zt + 0.012f, 1.f, 0.4f, 0}, {}};
    if (hi) d.profiles = {{p[0], p[1]}, {p[1], p[2]}};
    else d.profiles = {{p[2], p[1]}, {p[1], p[0]}};
    l.at = [d](float) { return d; };
    l.step = 1.f;
    add_loft(r, l);
    for (const float t : {0.f, static_cast<float>(l.s.length)}) { // its cheeks
        const auto at = [&](float x, float z) {
            const auto q = spline::evaluate_spline(l.s, t, x, z);
            return P3{q.x - r.cx, q.y - r.cy, q.z - r.cz};
        };
        face(r.mesh, {at(p[0].x, p[0].z), at(p[1].x, p[1].z), at(p[1].x, c.z)}, {{0, 0}, {0.3f, 0.1f}, {0.3f, 0}}, own(r, paint_slab), true);
    }
    return r;
}

// ---- level crossing ----
namespace {
constexpr float kArmUp = 7.f, kArmDown = 8.f;
struct Times {
    float down, rest, open, end;
};
Times times(int kind, float warn) {
    const bool arms = kind < 2;
    Times t{};
    t.down = 2.f + (std::max)(warn, 3.f) + (arms ? kArmDown : 3.f);
    t.rest = t.down + 2.f;
    t.open = t.rest + 5.f;
    t.end = t.open + (arms ? kArmUp : 1.f);
    return t;
}
std::string lights_program(int kind, float ask, float warn) {
    const auto t = times(kind, warn);
    warn = (std::max)(warn, 3.f);
    std::ostringstream o;
    o << "\n[traffic_lights_group]\n" << t.end << "\n\n";
    const auto light = [&](const char* name, std::vector<std::pair<int, float>> ph, float near_) {
        o << "[traffic_light]\n" << name << "\n\n";
        for (const auto& [p, s] : ph) o << "[phase]\n" << p << "\n" << s << "\n\n";
        o << "[approachdist]\n" << near_ << "\n\n";
    };
    light("Calle", {{6, 2.f}, {9, 3.f}, {0, t.end - 5.f}}, 0.f);
    light("Tren", {{0, t.down}, {6, t.open - t.down}, {0, t.end - t.open}}, ask);
    light("Barrera", {{6, 2.f}, {9, warn}, {0, t.open + 0.2f - 2.f - warn}, {3, t.end - t.open - 0.2f}}, 0.f);
    // open until a train asks, shut while one is there, and shut again for one that comes in the seconds after it
    o << "[traffic_light_stop]\n1\n1\n1\n\n[traffic_light_stop]\n1\n" << t.rest << "\n0\n\n[traffic_light_jump]\n1\n" << t.open << "\n0\n" << t.rest
      << "\n\n[traffic_light_stop]\n1\n" << t.open << "\n0\n\n";
    return o.str();
}
} // namespace

LevelCrossing make_level_crossing(const SplineInst& street, const std::vector<SplineInst>& tracks, float along, int kind, float ask, float warn) {
    LevelCrossing x;
    auto& r = x.r;
    const auto def = spline::load_sli_shared(street.sli_path);
    const auto c = def ? carriageway(*def) : Carriage{};
    if (!c.ok || tracks.empty()) return r = no_street(), x;
    const auto ed = edges(*def);
    const float wide = (std::max)(std::fabs(ed.l), std::fabs(ed.r));
    struct On {
        float s = 0, a = 0, sn = 1, cs = 0, z = 0; // along the track, along the street, the angle between, the rails' height
        std::shared_ptr<const Def> def;
    };
    std::vector<On> on;
    float lo = 1e9f, hi = -1e9f, reach = 0.f, step = 0.f;
    for (const auto& t : tracks) {
        On q;
        q.a = along;
        q.def = spline::load_sli_shared(t.sli_path);
        for (int it = 0; it < 20; ++it) { // where they meet: from one to the other and back
            const auto e = spline::evaluate_spline(street, q.a);
            const auto f = spline::evaluate_spline(t, q.s);
            const float h = f.heading_rad;
            q.s = (std::clamp)(q.s + (e.x - f.x) * std::sin(h) + (e.y - f.y) * std::cos(h), 0.f, static_cast<float>(t.length));
            const auto g = spline::evaluate_spline(t, q.s);
            const float sn = std::sin(e.heading_rad - g.heading_rad);
            if (std::fabs(sn) < 0.3f) break;
            const float dx = g.x - e.x, dy = g.y - e.y;
            // (the track's line cut by the street's)
            const float u = (dx * std::cos(g.heading_rad) - dy * std::sin(g.heading_rad)) / sn;
            q.a = (std::clamp)(q.a + (std::clamp)(u, -20.f, 20.f), 0.f, static_cast<float>(street.length));
        }
        const auto e = spline::evaluate_spline(street, q.a), g = spline::evaluate_spline(t, q.s);
        const float sn = std::sin(e.heading_rad - g.heading_rad);
        q.sn = std::fabs(sn), q.cs = std::cos(e.heading_rad - g.heading_rad) * (sn < 0.f ? -1.f : 1.f);
        if (!q.def || std::hypot(e.x - g.x, e.y - g.y) > 1.f || q.sn < 0.5f) {
            r.error = q.sn < 0.5f ? tr_lit("La vía corta la calle muy en diagonal (menos de 30 grados).") : tr_lit("Ahí no se cruzan la calle y la vía.");
            return x;
        }
        float top = 0.f;
        for (const auto& p : q.def->paths)
            if (p.typ == 2) top = (std::max)(top, static_cast<float>(p.height));
        q.z = g.z + top;
        lo = (std::min)(lo, q.a), hi = (std::max)(hi, q.a);
        reach = (std::max)(reach, (wide * std::fabs(q.cs) + 2.2f) / q.sn);
        step = (std::max)(step, std::fabs(q.z - e.z - c.z));
        on.push_back(q);
    }
    const float gap = reach + 5.f + (std::min)(step, 1.5f) * 10.f;
    x.street_a = lo - gap, x.street_b = hi + gap;
    if (x.street_a < 1.f || x.street_b > street.length - 1.f) {
        r.error = tr_lit("No entra: hace falta más calle a cada lado de la vía, sin un cruce pegado.");
        return x;
    }
    Loft l;
    l.s = piece(street, x.street_a, x.street_b);
    r = begun(l.s);
    l.at = [def](float) { return *def; };
    l.step = 0.75f;
    l.light = 0;
    l.marks = true;
    const float base = x.street_a;
    // level with the rails between the tracks and 2.2 m either side, the kerbs and sidewalks too
    const auto near_ = [=](float a, float lat) {
        float k = 0.f, z = 0.f;
        for (std::size_t i = 0; i < on.size(); ++i) {
            const auto& q = on[i];
            const float skew = (street.mirror ? -lat : lat) * q.cs / q.sn, d = std::fabs(a + base - q.a + skew) * q.sn;
            const float w = 1.f - smooth((d - 2.2f) / (std::max)(2.f, (gap - reach - 0.5f) * q.sn));
            if (w > k) k = w, z = q.z;
        }
        return std::pair{k, z};
    };
    const SplineInst cut = l.s;
    l.lift = [=](float a, float lat, float z) {
        const auto [k, rail] = near_(a, lat);
        if (k <= 0.f) return 0.f;
        const float now = spline::evaluate_spline(cut, a).z + z;
        const float paint = z > c.z && z < c.z + 0.03f ? z - c.z : 0.f; // (lines stay just over the road)
        return (rail - 0.018f + paint - now) * k;
    };
    l.paint = [=](float a, float lat, float) { return near_(a, lat).first > 0.995f ? static_cast<int>(paint_slab) : -1; };
    add_loft(r, l);
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto& t = tracks[i];
        const float h = (wide + 2.5f * on[i].cs * on[i].cs) / on[i].sn + 2.5f;
        const float a = (std::max)(0.f, on[i].s - h), b = (std::min)(static_cast<float>(t.length), on[i].s + h);
        x.track.emplace_back(a, b);
        Loft k;
        k.s = piece(t, a, b);
        k.at = [d = on[i].def](float) { return *d; };
        k.step = std::fabs(t.radius) > 0.1f ? 2.f : 100.f;
        k.rail_light = 1;
        add_loft(r, k);
    }
    r.paths.erase(std::remove_if(r.paths.begin(), r.paths.end(), [](const auto& p) { return p.length < 0.01f; }), r.paths.end());
    if (kind == 3)
        for (auto& p : r.paths) p.tl = -1; // (no lights)
    else x.program = lights_program(kind, ask, warn);
    // a post where each way comes in, on its right
    const bool left = drives_left(*def);
    for (const bool back : {false, true}) {
        bool any = false, both = false;
        for (const auto& p : def->paths) {
            if (p.typ != 0) continue;
            const bool against = (p.direction == 1) != static_cast<bool>(street.mirror);
            (p.direction == 2 || against == back ? any : both) = true;
            if (p.direction == 2) both = true;
        }
        if (!any && kind != 1) continue;
        LevelCrossing::Post p;
        const float a = back ? x.street_b - 1.4f : x.street_a + 1.4f;
        const bool hi_side = (!back) != static_cast<bool>(street.mirror);
        const auto e = spline::evaluate_spline(street, a, hi_side ? c.r + 0.75f : c.l - 0.75f, hi_side ? ed.zr : ed.zl);
        p.x = e.x, p.y = e.y, p.z = e.z;
        p.heading = std::fmod(e.heading_rad * kDeg + (back ? 180.f : 0.f) + 720.f, 360.f);
        const float road = c.r - c.l;
        const float arm = 0.6f + ((kind == 0 && both && !left) ? road * 0.5f - 0.3f : road - 0.2f);
        p.reach = kind < 2 ? (std::clamp)(static_cast<int>(arm * 2.f), 4, 28) : 0;
        x.posts.push_back(p);
    }
    return x;
}

fs::path write_object(const editor::JunctionResult& r0, const fs::path& dir, const std::string& stem, const fs::path& omsi, const std::string& extra, std::string& err) {
    if (!r0.error.empty()) {
        err = r0.error;
        return {};
    }
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    if (!write_paint(dir / "texture")) {
        err = tr_lit("no se pudo crear la carpeta");
        return {};
    }
    auto r = r0;
    for (auto& m : r.materials)
        if (is_paint(m.token)) m.file = dir / "texture" / text_path(m.token);
    const auto sco = editor::write_junction_sco(r, dir, stem, omsi, err);
    if (sco.empty() || extra.empty()) return sco;
    std::ofstream o(sco, std::ios::app);
    o << extra;
    return sco;
}

// ---- models ----
fs::path models_dir(const fs::path& omsi) { return omsi / "Sceneryobjects" / "f4_calles"; }

namespace {
struct Model {
    o3d::WritableMesh m;
    std::string file;  // "" the .sco's own mesh
    std::string after; // lines that belong to it ([visible], [newanim]...)
    Model() {
        m.z_up = true;
        for (const int k : {static_cast<int>(paint_colours), static_cast<int>(paint_sign), static_cast<int>(paint_barrier), static_cast<int>(paint_concrete)}) {
            o3d::Material mt{};
            for (float& d : mt.fixed.diffuse) d = 1.f;
            mt.fixed.power = 5.f;
            mt.texture = kPaint[k].name;
            m.materials.push_back(mt);
        }
    }
    using Uv = std::array<float, 4>; // u0 v0 u1 v1
    static Uv band(int b) { return {0.05f, (static_cast<float>(b) + 0.12f) / 8.f, 0.95f, (static_cast<float>(b) + 0.88f) / 8.f}; }
    static Uv sign(float x0, float y0, float x1, float y1) { return {(x0 + 0.02f) / 4.f, (y0 + 0.02f) / 4.f, (x1 - 0.02f) / 4.f, (y1 - 0.02f) / 4.f}; }
    // a box; its faces to -y and +y may have their own picture
    void box(P3 a, P3 b, std::uint16_t mat, Uv t, const Uv* front = nullptr, std::uint16_t front_mat = 1) {
        const P3 c[8] = {{a[0], a[1], a[2]}, {b[0], a[1], a[2]}, {b[0], b[1], a[2]}, {a[0], b[1], a[2]}, {a[0], a[1], b[2]}, {b[0], a[1], b[2]}, {b[0], b[1], b[2]}, {a[0], b[1], b[2]}};
        static const int f[6][4] = {{0, 1, 5, 4}, {2, 3, 7, 6}, {1, 2, 6, 5}, {3, 0, 4, 7}, {4, 5, 6, 7}, {3, 2, 1, 0}};
        for (int k = 0; k < 6; ++k) {
            const Uv& q = front && k < 2 ? *front : t;
            face(m, {c[f[k][0]], c[f[k][1]], c[f[k][2]], c[f[k][3]]}, {{q[0], q[3]}, {q[2], q[3]}, {q[2], q[1]}, {q[0], q[1]}}, front && k < 2 ? front_mat : mat);
        }
    }
    // a round bar from a to b
    void rod(P3 a, P3 b, float r0, float r1, std::uint16_t mat, Uv t, bool cap = true, int N = 10) {
        P3 d{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        for (auto& v : d) v /= l;
        const P3 up = std::fabs(d[2]) > 0.9f ? P3{1, 0, 0} : P3{0, 0, 1};
        P3 x{up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0]};
        const float lx = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        for (auto& v : x) v /= lx;
        const P3 y{d[1] * x[2] - d[2] * x[1], d[2] * x[0] - d[0] * x[2], d[0] * x[1] - d[1] * x[0]};
        const auto at = [&](const P3& o, float r, int i) {
            const float w = 2.f * kPi * static_cast<float>(i) / static_cast<float>(N);
            return P3{o[0] + (x[0] * std::cos(w) + y[0] * std::sin(w)) * r, o[1] + (x[1] * std::cos(w) + y[1] * std::sin(w)) * r, o[2] + (x[2] * std::cos(w) + y[2] * std::sin(w)) * r};
        };
        std::vector<P3> e0, e1;
        for (int i = 0; i < N; ++i) {
            const float u0 = t[0] + (t[2] - t[0]) * static_cast<float>(i) / static_cast<float>(N), u1 = t[0] + (t[2] - t[0]) * static_cast<float>(i + 1) / static_cast<float>(N);
            face(m, {at(a, r0, i), at(a, r0, i + 1), at(b, r1, i + 1), at(b, r1, i)}, {{u0, t[3]}, {u1, t[3]}, {u1, t[1]}, {u0, t[1]}}, mat);
            e1.push_back(at(b, r1, i)), e0.insert(e0.begin(), at(a, r0, i));
        }
        const std::vector<std::array<float, 2>> uv(static_cast<std::size_t>(N), {(t[0] + t[2]) * 0.5f, (t[1] + t[3]) * 0.5f});
        if (cap) face(m, e1, uv, mat), face(m, e0, uv, mat);
    }
};

std::string box_line(float w, float l, float h, float x, float y, float z) {
    std::ostringstream o;
    o << "[boundingbox]\n" << w << "\n" << l << "\n" << h << "\n" << x << "\n" << y << "\n" << z << "\n\n";
    return o.str();
}

// a model of several parts; "" when it could not be written
fs::path write_model(const fs::path& dir, const std::string& stem, std::vector<Model>& parts, const std::string& name, const std::string& extra) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    const auto sco = dir / (stem + ".sco");
    std::error_code ec;
    if (fs::exists(sco, ec) && fs::exists(dir / "model" / (stem + ".o3d"), ec)) return sco;
    fs::create_directories(dir / "model", ec);
    if (!write_paint(dir / "texture")) return {};
    std::ostringstream o;
    o << "[friendlyname]\n" << name << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
    for (auto& p : parts) {
        const std::string f = stem + (p.file.empty() ? "" : "_" + p.file) + ".o3d";
        // only the materials it uses
        std::vector<int> map(p.m.materials.size(), -1);
        std::vector<o3d::Material> used;
        for (auto& t : p.m.triangles) {
            if (map[t.material] < 0) map[t.material] = static_cast<int>(used.size()), used.push_back(p.m.materials[t.material]);
            t.material = static_cast<std::uint16_t>(map[t.material]);
        }
        p.m.materials = std::move(used);
        if (!o3d::write_o3d_file(dir / "model" / f, p.m)) return {};
        o << "[mesh]\n" << f << "\n\n" << p.after;
    }
    o << "[fixed]\n\n[absheight]\n\n" << extra;
    std::ofstream s(sco, std::ios::trunc);
    s << o.str();
    s.close();
    if (!s) return {};
    sco::invalidate_sco_cache(sco);
    return sco;
}

std::string street_light(float x, float y, float z) {
    std::ostringstream o;
    o << "[light_enh_2]\n" << x << "\n" << y << "\n" << z << "\n0\n0\n-1\n1\n0\n0\n0\n0\n255\n214\n160\n1.3\n120\n200\nNightlightA\n0.8\n0.4\n1\n1\n0.2\n\n"
      << "[maplight]\n" << x << "\n" << y << "\n" << z - 0.3f << "\n1\n0.84\n0.62\n5\n\n";
    return o.str();
}
} // namespace

fs::path lamp_sco(const fs::path& omsi, int kind) { // its arm over -x: the street on its left, as everything that stands by it
    std::vector<Model> p(1);
    auto& m = p[0];
    const auto grey = Model::band(0), dark = Model::band(1), wood = Model::band(2), white = Model::band(3);
    if (kind == 2) {
        m.rod({0, 0, -0.6f}, {0, 0, 8.f}, 0.15f, 0.11f, 0, wood);
        for (const float z : {7.55f, 6.9f}) {
            m.box({-0.9f, -0.05f, z - 0.12f}, {0.9f, 0.05f, z}, 0, wood);
            for (const float x : {-0.78f, -0.3f, 0.3f, 0.78f}) m.rod({x, 0, z}, {x, 0, z + 0.13f}, 0.035f, 0.045f, 0, white, true, 6);
        }
        m.rod({0, 0, 6.2f}, {-1.5f, 0, 6.7f}, 0.03f, 0.03f, 0, grey);
        m.box({-2.05f, -0.12f, 6.62f}, {-1.4f, 0.12f, 6.76f}, 0, dark);
        return write_model(models_dir(omsi), "poste_madera_cables", p, "Poste de madera con cables", street_light(-1.75f, 0, 6.6f) + box_line(0.3f, 0.3f, 7.f, 0, 0, 3.5f));
    }
    m.box({-0.2f, -0.2f, -0.5f}, {0.2f, 0.2f, 0.05f}, 3, {0, 0, 0.2f, 0.2f});
    m.rod({0, 0, 0}, {0, 0, 1.1f}, 0.12f, 0.12f, 0, grey);
    m.rod({0, 0, 1.1f}, {0, 0, 8.6f}, 0.085f, 0.06f, 0, grey);
    std::string lights;
    for (const float s : {-1.f, 1.f}) {
        if (s > 0 && kind == 0) break;
        P3 last{0, 0, 8.4f};
        for (int i = 1; i <= 5; ++i) { // the arm bends over
            const float t = static_cast<float>(i) / 5.f;
            const P3 q{s * 2.1f * t, 0, 8.4f + 0.75f * std::sin(t * kPi * 0.5f)};
            m.rod(last, q, 0.045f, 0.045f, 0, grey, false, 8);
            last = q;
        }
        m.box({(std::min)(s * 2.05f, s * 2.85f), -0.15f, 9.06f}, {(std::max)(s * 2.05f, s * 2.85f), 0.15f, 9.22f}, 0, dark);
        m.box({(std::min)(s * 2.2f, s * 2.75f), -0.11f, 9.03f}, {(std::max)(s * 2.2f, s * 2.75f), 0.11f, 9.06f}, 0, white);
        lights += street_light(s * 2.45f, 0, 8.95f);
    }
    return write_model(models_dir(omsi), kind ? "farola_doble" : "farola_simple", p, kind ? "Farola de dos brazos" : "Farola de un brazo", lights + box_line(0.25f, 0.25f, 8.f, 0, 0, 4.f));
}

fs::path stop_sco(const fs::path& omsi, int kind, int colour) { // y: the way the buses go; the street on its left (-x)
    static const int bands[5] = {4, 5, 6, 7, 3};
    if (kind == 3) return omsi / "Sceneryobjects" / "Generic" / "bus_stop.sco";
    colour = (std::clamp)(colour, 0, 4);
    std::vector<Model> p(1);
    auto& m = p[0];
    const auto col = Model::band(bands[colour]), grey = Model::band(0), dark = Model::band(1), wood = Model::band(2);
    const auto words = Model::sign(0, 0, 2, 1), bus = Model::sign(2, 0, 3, 1), plan = Model::sign(0, 1, 1, 2), glass = Model::sign(1, 1, 2, 2), advert = Model::sign(2, 1, 3, 2);
    std::string extra = "[busstop]\n\n", stem;
    if (kind == 0) {
        m.rod({0, 0, -0.4f}, {0, 0, 2.95f}, 0.035f, 0.035f, 0, col);
        m.box({-0.03f + 0.03f, -0.02f, 2.35f}, {0.5f, 0.02f, 2.9f}, 0, col, &bus);
        m.box({0.f, -0.02f, 2.12f}, {0.5f, 0.02f, 2.33f}, 0, col, &words);
        m.box({0.02f, -0.02f, 1.2f}, {0.36f, 0.02f, 1.75f}, 0, grey, &plan);
        extra += box_line(0.15f, 0.15f, 2.9f, 0, 0, 1.45f);
        stem = "parada_poste";
    } else {
        // the roof on posts at the back, glass, a seat; open to the street
        const float L = kind == 1 ? 2.f : 6.f, front = kind == 1 ? -0.75f : -0.85f, back = kind == 1 ? 0.7f : 0.75f;
        const float step = kind == 1 ? L : L / 3.f * 2.f / 1.f;
        m.box({front - 0.25f, -L - 0.15f, 2.5f}, {back + 0.12f, L + 0.15f, 2.62f}, 0, col);
        for (float y = -L; y <= L + 0.01f; y += step) {
            m.box({back - 0.06f, y - 0.04f, -0.3f}, {back + 0.02f, y + 0.04f, 2.5f}, 0, dark);
            if (kind == 2) m.box({front + 0.1f, y - 0.03f, 2.38f}, {back, y + 0.03f, 2.5f}, 0, dark);
        }
        for (float y = -L; y < L - 0.01f; y += step) {
            m.box({back - 0.03f, y + 0.08f, 0.35f}, {back - 0.01f, y + step - 0.08f, 2.2f}, 1, glass);
            m.box({back - 0.5f, y + 0.35f, 0.44f}, {back - 0.12f, y + step - 0.35f, 0.5f}, 0, wood);
            for (const float q : {y + 0.5f, y + step - 0.55f}) m.box({back - 0.34f, q, 0.f}, {back - 0.28f, q + 0.05f, 0.44f}, 0, dark);
        }
        m.box({front + 0.05f, L - 0.03f, 0.3f}, {back - 0.08f, L + 0.03f, 2.2f}, 0, dark, &advert); // the panel at its far end
        m.box({front - 0.27f, -L * 0.6f, 2.62f}, {front - 0.21f, L * 0.6f, 2.95f}, 0, col);
        for (const float y : {-L - 0.16f, L + 0.16f}) m.box({front, y - 0.02f, 2.55f}, {front + 1.2f, y + 0.02f, 2.95f}, 0, col, &words);
        extra += box_line(back - front, 2.f * L + 0.3f, 2.9f, (front + back) * 0.5f, 0, 1.45f);
        stem = kind == 1 ? "parada_refugio" : "parada_anden";
    }
    static const char* names[5] = {"amarillo", "azul", "rojo", "verde", "blanco"};
    stem += std::string("_") + names[colour];
    return write_model(models_dir(omsi), stem, p, stem, extra);
}

fs::path pillar_sco(const fs::path& omsi) {
    std::vector<Model> p(1);
    auto& m = p[0];
    const Model::Uv t{0, 0, 1.2f, 3.f};
    m.box({-1.9f, -0.55f, -1.1f}, {1.9f, 0.55f, 0.f}, 3, {0, 0, 1, 0.3f});
    m.rod({0, 0, -14.f}, {0, 0, -1.1f}, 0.55f, 0.55f, 3, t, false, 14);
    return write_model(models_dir(omsi), "columna_puente", p, "Columna de puente", box_line(1.1f, 1.1f, 13.f, 0, 0, -7.5f));
}

namespace {
void write_bell(const fs::path& f) { // two strokes a second
    constexpr int rate = 22050;
    std::vector<std::int16_t> s(static_cast<std::size_t>(rate));
    static constexpr float part[6][3] = {{1046, 0.9f, 7}, {2093, 0.5f, 9}, {2489, 0.45f, 11}, {3136, 0.3f, 14}, {4186, 0.22f, 20}, {5587, 0.12f, 30}};
    for (int i = 0; i < rate; ++i) {
        const float t = static_cast<float>(i % (rate / 2)) / static_cast<float>(rate);
        float v = 0.f;
        for (const auto& p : part) v += p[1] * std::exp(-p[2] * t) * std::sin(2.f * kPi * p[0] * t);
        v *= (std::min)(t / 0.0015f, 1.f) * (std::clamp)((0.5f - t) / 0.02f, 0.f, 1.f);
        s[static_cast<std::size_t>(i)] = static_cast<std::int16_t>((std::clamp)(v * 0.34f * 32767.f, -32767.f, 32767.f));
    }
    std::ofstream o(f, std::ios::binary | std::ios::trunc);
    const auto u32 = [&](std::uint32_t v) { o.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&](std::uint16_t v) { o.write(reinterpret_cast<const char*>(&v), 2); };
    const std::uint32_t n = static_cast<std::uint32_t>(s.size() * 2);
    o.write("RIFF", 4), u32(36 + n), o.write("WAVEfmt ", 8), u32(16), u16(1), u16(1), u32(rate), u32(rate * 2), u16(2), u16(16), o.write("data", 4), u32(n);
    o.write(reinterpret_cast<const char*>(s.data()), n);
}
} // namespace

fs::path barrier_sco(const fs::path& omsi, int reach, int kind) {
    const auto dir = models_dir(omsi);
    const bool lit = kind != 3;
    std::vector<Model> p;
    p.emplace_back();
    const Model::Uv red{0, 0.02f, 1, 0.23f}, black{0.05f, 0.28f, 0.95f, 0.48f}, grey{0.05f, 0.53f, 0.95f, 0.73f}, lamp{0.05f, 0.78f, 0.95f, 0.98f};
    const float top = lit ? 3.35f : 2.9f;
    p[0].box({-0.21f, -0.21f, -0.4f}, {0.21f, 0.21f, 0.1f}, 3, {0, 0, 0.2f, 0.2f});
    p[0].rod({0, 0, 0}, {0, 0, top}, 0.055f, 0.055f, 2, grey);
    for (const float g : {38.f, -38.f}) { // the warning cross
        const float c = std::cos(g / kDeg), s = std::sin(g / kDeg), z = top - 0.42f, y = g > 0 ? -0.075f : -0.095f;
        const auto q = [&](float a, float b) { return P3{a * c - b * s, y, z + a * s + b * c}; };
        face(p[0].m, {q(-0.62f, -0.085f), q(0.62f, -0.085f), q(0.62f, 0.085f), q(-0.62f, 0.085f)}, {{0, 0.2f}, {1, 0.2f}, {1, 0.05f}, {0, 0.05f}}, 2, true);
    }
    std::string extra = box_line(0.4f, 0.8f, 3.f, 0, 0.2f, 1.5f), stem = "cruz_ferroviaria";
    if (lit) {
        const float z = 2.2f;
        p[0].box({-0.43f, -0.11f, z - 0.21f}, {0.43f, -0.07f, z + 0.21f}, 2, black);
        const char* names[2] = {"RedA", "RedB"};
        for (int i = 0; i < 2; ++i) {
            const float x = i ? 0.22f : -0.22f;
            p[0].rod({x, -0.11f, z}, {x, -0.17f, z}, 0.13f, 0.13f, 2, black, true, 14);
            p[0].box({x - 0.13f, -0.35f, z + 0.12f}, {x + 0.13f, -0.15f, z + 0.13f}, 2, black);
            Model l;
            l.file = names[i];
            l.rod({x, -0.17f, z}, {x, -0.182f, z}, 0.113f, 0.113f, 2, lamp, true, 14);
            for (auto& mt : l.m.materials) mt.fixed.emission[0] = mt.fixed.emission[1] = mt.fixed.emission[2] = 1.f;
            l.after = std::string("[visible]\n") + names[i] + "\n1\n\n";
            p.push_back(std::move(l));
            std::ostringstream g;
            g << "[light_enh_2]\n" << x << "\n-0.2\n" << z << "\n0\n-1\n0\n0\n0\n1\n0\n0\n255\n40\n25\n0.45\n40\n80\n" << names[i] << "\n1\n0.05\n1\n1\n0.1\n\n";
            extra += g.str();
        }
        p[0].rod({0, 0, top}, {0, 0, top + 0.05f}, 0.03f, 0.15f, 2, grey);
        p[0].rod({0, 0, top + 0.05f}, {0, 0, top + 0.17f}, 0.15f, 0.05f, 2, grey);
        stem = "barrera_luces";
        if (reach > 0) {
            const float y = 0.36f, piv = 1.05f, e = static_cast<float>(reach) * 0.5f;
            p[0].box({-0.23f, y + 0.1f, -0.15f}, {0.23f, y + 0.5f, 1.15f}, 2, grey);
            Model a;
            a.file = "brazo";
            for (float x = 0.25f; x < e - 0.01f; x += 1.f) { // its stripes by the metre
                const float x1 = (std::min)(x + 1.f, e);
                const bool on = static_cast<int>(x + 0.8f) % 2 == 1;
                a.box({-x1, y - 0.022f, piv - 0.058f}, {-x, y + 0.022f, piv + 0.058f}, 2, on ? Model::Uv{0.05f, 0.03f, 0.45f, 0.2f} : Model::Uv{0.55f, 0.03f, 0.95f, 0.2f});
            }
            a.box({-0.28f, y - 0.03f, piv - 0.07f}, {0.67f, y + 0.03f, piv + 0.07f}, 2, grey);
            a.box({0.44f, y - 0.08f, piv - 0.21f}, {0.76f, y + 0.08f, piv + 0.13f}, 2, black);
            std::ostringstream g; // (a turn is about the x axis of its own frame: laid along the object's y)
            g << "[newanim]\norigin_trans\n0\n" << y << "\n" << piv << "\norigin_rot_z\n90\nanim_rot\nArmUp\n87\n\n";
            a.after = g.str();
            p.push_back(std::move(a));
            char b[24];
            std::snprintf(b, sizeof b, "barrera_%02d", reach);
            stem = b;
        }
        std::error_code ec;
        fs::create_directories(dir / "script", ec);
        fs::create_directories(dir / "sound", ec);
        if (!fs::exists(dir / "sound" / "f4_campana.wav", ec)) write_bell(dir / "sound" / "f4_campana.wav");
        if (!fs::exists(dir / "sound" / "f4_campana.cfg", ec))
            std::ofstream(dir / "sound" / "f4_campana.cfg") << "[sound]\nf4_campana.wav\n1\n\n[conditionSingle]\nBell\n1\n1\n\n[3d]\n0\n0\n3.4\n18\n\n";
        if (!fs::exists(dir / "script" / "barrera_varlist.txt", ec)) std::ofstream(dir / "script" / "barrera_varlist.txt") << "ArmUp\nFlash\nShut\nRedA\nRedB\nBell\n";
        if (!fs::exists(dir / "script" / "barrera.osc", ec))
            std::ofstream(dir / "script" / "barrera.osc")
                << "' A level crossing's barrier (after OpenAgus / openMapper, AGPL-3.0): it follows the light \"Barrera\" of the\n"
                   "' crossing it is linked to (6..8 open, 9..11 warning, 0..2 shut, 3..5 opening).\n\n"
                   "{init}\n\t1 (S.L.ArmUp)\n{end}\n\n{frame}\n\t(L.L.TrafficLightPhase) s0\n\tl0 6 >= l0 8 <= && ! (S.L.Shut)\n\n"
                   "\t(L.L.Flash) (L.S.Timegap) + (S.L.Flash)\n\t(L.L.Flash) 1 >\n\t{if}\n\t\t0 (S.L.Flash)\n\t{endif}\n\n"
                   "\t(L.L.Flash) 0.5 < (L.L.Shut) && (S.L.RedA)\n\t(L.L.Flash) 0.5 >= (L.L.Shut) && (S.L.RedB)\n\n"
                   "\tl0 3 < l0 8 > || (S.L.Bell)\n\n\tl0 2 >\n\t{if}\n\t\t(L.L.ArmUp) (L.S.Timegap) 7 / + 1 min (S.L.ArmUp)\n"
                   "\t{else}\n\t\t(L.L.ArmUp) (L.S.Timegap) 8 / - 0 max (S.L.ArmUp)\n\t{endif}\n{end}\n";
        extra += "[trafficlight]\n\n[script]\n1\nscript\\barrera.osc\n\n[varnamelist]\n1\nscript\\barrera_varlist.txt\n\n[sound]\nsound\\f4_campana.cfg\n\n";
    }
    return write_model(dir, stem, p, stem, extra);
}

fs::path bus_signal_sco(const fs::path& omsi) {
    const auto dir = models_dir(omsi);
    const auto grey = Model::band(0), dark = Model::band(1), white = Model::band(3);
    std::vector<Model> p(1);
    p[0].rod({0, 0, -0.5f}, {0, 0, 2.95f}, 0.05f, 0.05f, 0, grey);
    p[0].box({-0.17f, 0.05f, 2.f}, {0.17f, 0.2f, 2.9f}, 0, dark);
    const auto lens = [&](const char* var, float w, float h, float z) {
        Model l;
        l.file = var;
        l.box({-w * 0.5f, 0.2f, z - h * 0.5f}, {w * 0.5f, 0.212f, z + h * 0.5f}, 0, white);
        for (auto& mt : l.m.materials) mt.fixed.emission[0] = mt.fixed.emission[1] = mt.fixed.emission[2] = 1.f;
        l.after = std::string("[visible]\n") + var + "\n1\n\n";
        p.push_back(std::move(l));
    };
    lens("BusStop", 0.22f, 0.05f, 2.74f);
    lens("BusEye", 0.07f, 0.07f, 2.45f);
    lens("BusGo", 0.05f, 0.22f, 2.18f);
    std::error_code ec;
    fs::create_directories(dir / "script", ec);
    if (!fs::exists(dir / "script" / "semaforo_bus_varlist.txt", ec)) std::ofstream(dir / "script" / "semaforo_bus_varlist.txt") << "BusStop\nBusEye\nBusGo\n";
    if (!fs::exists(dir / "script" / "semaforo_bus.osc", ec))
        std::ofstream(dir / "script" / "semaforo_bus.osc")
            << "' A bus' own signal: it follows the light of the crossing it is linked to (0..2 red, 3..5 red and yellow,\n"
               "' 6..8 green, 9..11 yellow).\n\n"
               "{frame}\n\t(L.L.TrafficLightPhase) s0\n\n\tl0 6 < (S.L.BusStop)\n\tl0 6 >= l0 8 <= && (S.L.BusGo)\n"
               "\tl0 9 >= l0 3 >= l0 5 <= && || (S.L.BusEye)\n{end}\n";
    return write_model(dir, "semaforo_bus", p, "Semaforo para colectivos",
                       box_line(0.3f, 0.3f, 3.f, 0, 0, 1.5f) + "[trafficlight]\n\n[script]\n1\nscript\\semaforo_bus.osc\n\n[varnamelist]\n1\nscript\\semaforo_bus_varlist.txt\n\n");
}

fs::path cables_sco(const fs::path& omsi, const std::vector<P3>& pts, float sag, std::string& err) {
    if (pts.size() < 2) return {};
    std::vector<Model> p(1);
    auto& m = p[0];
    const auto t = Model::band(1);
    unsigned h = 2166136261u;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        const auto &a = pts[i - 1], &b = pts[i];
        const float dx = b[0] - a[0], dy = b[1] - a[1], l = std::hypot(dx, dy);
        if (l < 1.f || l > 120.f) continue; // (no cable goes that far: the row ends and starts again)
        const float nx = dy / l, ny = -dx / l;
        for (const float off : {-0.78f, -0.3f, 0.3f, 0.78f}) {
            const auto at = [&](float k) {
                return P3{a[0] - pts[0][0] + dx * k + nx * off, a[1] - pts[0][1] + dy * k + ny * off, a[2] - pts[0][2] + (b[2] - a[2]) * k - sag * l / 30.f * 4.f * k * (1.f - k)};
            };
            for (int k = 0; k < 6; ++k) m.rod(at(static_cast<float>(k) / 6.f), at(static_cast<float>(k + 1) / 6.f), 0.012f, 0.012f, 0, t, false, 3);
        }
    }
    if (m.m.triangles.empty()) return {};
    for (const auto& v : m.m.vertices)
        for (const float c : v.position) h = (h ^ static_cast<unsigned>(std::lround(c * 100.f))) * 16777619u;
    char stem[32];
    std::snprintf(stem, sizeof stem, "cables_%08x", h);
    const auto f = write_model(models_dir(omsi) , stem, p, "Cables", "[nocollision]\n\n");
    if (f.empty()) err = tr_lit("no se pudo escribir o3d");
    return f;
}

} // namespace omsi::street
