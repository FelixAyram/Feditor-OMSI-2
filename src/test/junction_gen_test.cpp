// Junction generator check (not shipped): builds a 4-way crossing, a T of two road widths and a roundabout
// from real .sli files and verifies the [path] network: every link starts on an incoming lane's mouth (or the
// end of another junction path), ends on an outgoing lane's mouth (or the start of another), never on its own
// arm, and the .sco it writes reads back with the same paths.
#include "omsi/junction_gen.hpp"
#include "omsi/map_tile_layout.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/x_mesh.hpp"

#include <cctype>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <functional>
#include <map>
#include <unordered_map>
#include <set>
#include <tuple>
#include <optional>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace omsi;

namespace {

map::SplineInst road(const std::filesystem::path& sli, float x, float y, float heading_deg, float len, bool mirror,
                     std::int32_t id) {
    map::SplineInst s{};
    s.sli_path = sli;
    s.id = id;
    s.position = {x, y, 0.f, 0.f};
    s.heading_deg = heading_deg;
    s.length = len;
    s.mirror = mirror;
    return s;
}

struct End {
    float x, y, z;
};

End path_end(const editor::JunctionPath& p, float cx, float cy, float cz) {
    sco::ScoPath sp{};
    sp.x = p.x;
    sp.y = p.y;
    sp.z = p.z;
    sp.heading_deg = p.heading_deg;
    sp.radius = p.radius;
    sp.length = p.length;
    sp.grad_start = p.grad_start;
    sp.grad_end = p.grad_end;
    auto mini = sco::sco_path_to_spline_inst(sp);
    const auto e = spline::evaluate_spline(mini, mini.length);
    return {e.x + cx, e.y + cy, e.z + cz};
}

// lane mouths of the arms: (x, y, z, spline id)
struct Mouth {
    float x, y, z;
    std::int32_t id;
    int typ;
};

bool g_slope_checks = false;
// the last junction made by check(): its centre (in the splines' frame), for the original's picture beside it
float g_last_cx = 0.f, g_last_cy = 0.f;
bool g_last_ok = false;
float g_bend_max = 8.f; // (roads 4 m apart in height over 28 m: the twist off a flat mouth needs a little more)

// The road plate (material 0) under (x, y) local: the highest triangle there.
std::optional<float> plate_z(const editor::JunctionResult& r, float x, float y) {
    std::optional<float> best;
    for (const auto& t : r.mesh.triangles) {
        if (t.material != 0) continue;
        const auto& a = r.mesh.vertices[t.i0].position;
        const auto& b = r.mesh.vertices[t.i1].position;
        const auto& c = r.mesh.vertices[t.i2].position;
        const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
        if (std::fabs(d) < 1e-9f) continue;
        const float l0 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / d;
        const float l1 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / d;
        const float l2 = 1.f - l0 - l1;
        if (l0 < -1e-4f || l1 < -1e-4f || l2 < -1e-4f) continue;
        const float z = l0 * a[2] + l1 * b[2] + l2 * c[2];
        if (!best || z > *best) best = z;
    }
    return best;
}

// Near each mouth, traffic leaving that road and traffic arriving on it keep apart (their lanes' widths don't
// overlap): the worst overlap in metres (< 0 = apart by that much) and where.
float g_sep_x = 0.f, g_sep_y = 0.f;
float mouth_overlap(const editor::JunctionResult& r) {
    struct Pt {
        float x, y, hw;
        std::int32_t other;
        bool mouth; // (the lane's own end at the mouth: the road's own spacing there)
    };
    auto inst = [&](const editor::JunctionPath& p) {
        sco::ScoPath sp{};
        sp.x = p.x;
        sp.y = p.y;
        sp.z = p.z;
        sp.heading_deg = p.heading_deg;
        sp.radius = p.radius;
        sp.length = p.length;
        return sco::sco_path_to_spline_inst(sp);
    };
    // roads whose two directions share one lane (a narrow street: one path each way on the same line): traffic to
    // and from them meets on it by the spline's own design
    std::set<std::int32_t> shared;
    for (const auto& a : r.arms) {
        std::vector<std::array<float, 2>> lv_end, ar_start;
        for (const auto& p : r.paths) {
            if (p.typ != 0) continue;
            const bool lv = p.from_spline == a.spline_id, ar = p.to_spline == a.spline_id;
            if (lv == ar) continue;
            const auto m = inst(p);
            const auto e = spline::evaluate_spline(m, lv ? 0.f : p.length);
            (lv ? lv_end : ar_start).push_back({e.x, e.y});
        }
        for (const auto& l : lv_end)
            for (const auto& q : ar_start)
                if (std::hypot(l[0] - q[0], l[1] - q[1]) < 0.3f) shared.insert(a.spline_id);
    }
    float worst = -1e9f;
    for (const auto& a : r.arms) {
        if (shared.count(a.spline_id)) continue;
        std::vector<Pt> leave, arrive;
        // (the mouth's own zone: in the middle, turning traffic crosses by design)
        const float zone = (std::clamp)(0.35f * std::hypot(a.mouth_x - r.cx, a.mouth_y - r.cy), 2.f, 5.f);
        for (const auto& p : r.paths) {
            if (p.typ != 0) continue;
            const bool lv = p.from_spline == a.spline_id, ar = p.to_spline == a.spline_id;
            if (lv == ar) continue; // (neither / a U-turn)
            const auto m = inst(p);
            for (int i = 0; i <= 10; ++i) {
                const auto e = spline::evaluate_spline(m, p.length * static_cast<float>(i) / 10.f);
                const float wx = e.x + r.cx, wy = e.y + r.cy;
                if (std::hypot(wx - a.mouth_x, wy - a.mouth_y) > zone) continue;
                (lv ? leave : arrive).push_back({wx, wy, 0.5f * p.width, lv ? p.to_spline : p.from_spline, lv ? i == 0 : i == 10});
            }
        }
        // (lanes drawn wider than they lie apart on the road itself overlap at the mouth already: only more than
        // that counts)
        float base = 0.f;
        for (const auto& l : leave)
            for (const auto& q : arrive)
                if (l.mouth && q.mouth) base = (std::max)(base, l.hw + q.hw - std::hypot(l.x - q.x, l.y - q.y));
        for (const auto& l : leave)
            for (const auto& q : arrive) {
                if (l.other == q.other && shared.count(l.other)) continue;
                const float ov = l.hw + q.hw - std::hypot(l.x - q.x, l.y - q.y) - base;
                if (ov > worst) {
                    worst = ov;
                    g_sep_x = l.x;
                    g_sep_y = l.y;
                }
            }
    }
    return worst;
}

// The plate's worst bend: the largest angle between the normals of two road triangles sharing an edge (degrees).
float g_bend_x = 0.f, g_bend_y = 0.f;
float plate_max_bend(const editor::JunctionResult& r) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::array<float, 3>>> edges;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::array<float, 2>> where;
    auto key = [&](std::uint32_t i, std::uint32_t j) {
        // (by position: the mesh repeats vertices for uv seams)
        auto q = [&](std::uint32_t k) {
            const auto& p = r.mesh.vertices[k].position;
            return static_cast<std::uint32_t>(std::lround(p[0] * 200.f) * 73856093 ^ std::lround(p[1] * 200.f) * 19349663);
        };
        const std::uint32_t a = q(i), b = q(j);
        return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
    };
    for (const auto& t : r.mesh.triangles) {
        if (t.material != 0) continue;
        const auto& a = r.mesh.vertices[t.i0].position;
        const auto& b = r.mesh.vertices[t.i1].position;
        const auto& c = r.mesh.vertices[t.i2].position;
        const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
        const float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        std::array<float, 3> n{uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-6f) continue;
        for (auto& v : n) v /= l;
        if (n[2] < 0.f)
            for (auto& v : n) v = -v;
        edges[key(t.i0, t.i1)].push_back(n);
        edges[key(t.i1, t.i2)].push_back(n);
        edges[key(t.i2, t.i0)].push_back(n);
        where[key(t.i0, t.i1)] = {(a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f};
        where[key(t.i1, t.i2)] = {(b[0] + c[0]) * 0.5f, (b[1] + c[1]) * 0.5f};
        where[key(t.i2, t.i0)] = {(c[0] + a[0]) * 0.5f, (c[1] + a[1]) * 0.5f};
    }
    float worst = 0.f;
    for (const auto& [k, ns] : edges)
        for (std::size_t i = 1; i < ns.size(); ++i) {
            const float d = (std::clamp)(ns[0][0] * ns[i][0] + ns[0][1] * ns[i][1] + ns[0][2] * ns[i][2], -1.f, 1.f);
            const float ang = std::acos(d) * 57.29578f;
            if (ang > worst) {
                worst = ang;
                g_bend_x = where[k][0];
                g_bend_y = where[k][1];
            }
        }
    return worst;
}

std::vector<Mouth> mouths(const std::vector<map::SplineInst>& sps) {
    std::vector<Mouth> out;
    for (const auto& s : sps) {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def) continue;
        for (float along : {0.f, s.length})
            for (const auto& p : def->paths) {
                const auto e = spline::evaluate_spline(s, along, p.lateral, p.height);
                out.push_back({e.x, e.y, e.z, s.id, p.typ});
            }
    }
    return out;
}

// What a vehicle / walker would meet on the junction, the painted marks, how the lanes are used. Each problem
// found is printed once (its first place) and counted.
int g_extra_detail = 0;
int extra_checks(const editor::JunctionResult& r, const editor::JunctionParams& prm) {
    struct Tri {
        float x[3], y[3], z[3];
        float umin, umax;
        int mat;
        std::string kind;
    };
    std::vector<Tri> tris;
    tris.reserve(r.mesh.triangles.size());
    for (const auto& t : r.mesh.triangles) {
        Tri q{};
        const std::uint32_t id[3] = {t.i0, t.i1, t.i2};
        q.umin = 1e9f;
        q.umax = -1e9f;
        for (int k = 0; k < 3; ++k) {
            const auto& v = r.mesh.vertices[id[k]];
            q.x[k] = v.position[0];
            q.y[k] = v.position[1];
            q.z[k] = v.position[2];
            q.umin = (std::min)(q.umin, v.uv[0]);
            q.umax = (std::max)(q.umax, v.uv[0]);
        }
        q.mat = t.material;
        q.kind = t.material < r.materials.size() ? r.materials[t.material].generated : std::string{};
        tris.push_back(q);
    }
    // a 2 m grid of the triangles
    constexpr float kG = 2.f;
    std::map<std::pair<int, int>, std::vector<int>> grid;
    for (std::size_t i = 0; i < tris.size(); ++i) {
        const auto& q = tris[i];
        const float x0 = (std::min)({q.x[0], q.x[1], q.x[2]}), x1 = (std::max)({q.x[0], q.x[1], q.x[2]});
        const float y0 = (std::min)({q.y[0], q.y[1], q.y[2]}), y1 = (std::max)({q.y[0], q.y[1], q.y[2]});
        if (x1 - x0 > 400.f || y1 - y0 > 400.f) continue;
        for (int gx = static_cast<int>(std::floor(x0 / kG)); gx <= static_cast<int>(std::floor(x1 / kG)); ++gx)
            for (int gy = static_cast<int>(std::floor(y0 / kG)); gy <= static_cast<int>(std::floor(y1 / kG)); ++gy)
                grid[{gx, gy}].push_back(static_cast<int>(i));
    }
    // barycentric z of q's triangle at (x, y), if it covers it (shrunk by eps: edges shared with a neighbour)
    auto at = [&](const Tri& q, float x, float y, float eps, float& z) {
        const float d = (q.y[1] - q.y[2]) * (q.x[0] - q.x[2]) + (q.x[2] - q.x[1]) * (q.y[0] - q.y[2]);
        if (std::fabs(d) < 1e-7f) return false;
        const float l0 = ((q.y[1] - q.y[2]) * (x - q.x[2]) + (q.x[2] - q.x[1]) * (y - q.y[2])) / d;
        const float l1 = ((q.y[2] - q.y[0]) * (x - q.x[2]) + (q.x[0] - q.x[2]) * (y - q.y[2])) / d;
        const float l2 = 1.f - l0 - l1;
        if (l0 < eps || l1 < eps || l2 < eps) return false;
        z = l0 * q.z[0] + l1 * q.z[1] + l2 * q.z[2];
        return true;
    };
    auto covering = [&](float x, float y, float eps, std::vector<std::pair<const Tri*, float>>& out) {
        out.clear();
        const auto it = grid.find({static_cast<int>(std::floor(x / kG)), static_cast<int>(std::floor(y / kG))});
        if (it == grid.end()) return;
        for (const int i : it->second) {
            float z = 0.f;
            if (at(tris[static_cast<std::size_t>(i)], x, y, eps, z)) out.push_back({&tris[static_cast<std::size_t>(i)], z});
        }
    };
    auto seg_dist = [](float px, float py, float ax, float ay, float bx, float by) {
        const float vx = bx - ax, vy = by - ay;
        const float l2 = vx * vx + vy * vy;
        const float t = l2 > 1e-9f ? (std::clamp)(((px - ax) * vx + (py - ay) * vy) / l2, 0.f, 1.f) : 0.f;
        return std::hypot(px - (ax + vx * t), py - (ay + vy * t));
    };
    auto near_kind = [&](float x, float y, float rad, auto pred) {
        for (int gx = static_cast<int>(std::floor((x - rad) / kG)); gx <= static_cast<int>(std::floor((x + rad) / kG)); ++gx)
            for (int gy = static_cast<int>(std::floor((y - rad) / kG)); gy <= static_cast<int>(std::floor((y + rad) / kG)); ++gy) {
                const auto it = grid.find({gx, gy});
                if (it == grid.end()) continue;
                for (const int i : it->second) {
                    const auto& q = tris[static_cast<std::size_t>(i)];
                    if (!pred(q)) continue;
                    float z = 0.f;
                    if (at(q, x, y, -1e-4f, z)) return true;
                    for (int k = 0; k < 3; ++k)
                        if (seg_dist(x, y, q.x[k], q.y[k], q.x[(k + 1) % 3], q.y[(k + 1) % 3]) < rad) return true;
                }
            }
        return false;
    };
    auto mini_of = [](const editor::JunctionPath& p) {
        sco::ScoPath sp{};
        sp.x = p.x;
        sp.y = p.y;
        sp.z = p.z;
        sp.heading_deg = p.heading_deg;
        sp.radius = p.radius;
        sp.length = p.length;
        sp.grad_start = p.grad_start;
        sp.grad_end = p.grad_end;
        return sco::sco_path_to_spline_inst(sp);
    };
    const bool ring = prm.kind == 1;
    int bad = 0;
    std::vector<std::pair<const Tri*, float>> cov;
    // 1. car paths: never over a painted island (nor a roundabout's island), never under / far over the road's top
    int on_paint = 0, on_island = 0;
    float dip = 0.f, lift = 0.f, wx = 0.f, wy = 0.f, px_ = 0.f, py_ = 0.f, ix = 0.f, iy = 0.f, lx_ = 0.f, ly_ = 0.f;
    for (const auto& p : r.paths) {
        if (p.typ != 0) continue;
        const auto m = mini_of(p);
        const float hw = (std::max)(0.2f, 0.5f * p.width - 0.4f);
        const int ns = (std::max)(2, static_cast<int>(p.length / 0.3f));
        for (int i = 0; i <= ns; ++i) {
            const float s = p.length * static_cast<float>(i) / static_cast<float>(ns);
            const auto e = spline::evaluate_spline(m, s);
            const auto e2 = spline::evaluate_spline(m, (std::min)(p.length, s + 0.05f));
            const auto e1 = spline::evaluate_spline(m, (std::max)(0.f, s - 0.05f));
            float dx = e2.x - e1.x, dy = e2.y - e1.y;
            const float dl = std::hypot(dx, dy);
            if (dl < 1e-6f) continue;
            dx /= dl;
            dy /= dl;
            for (const float off : {-hw, 0.f, hw}) {
                const float x = e.x + dy * off, y = e.y - dx * off;
                covering(x, y, 0.02f, cov);
                for (const auto& [q, z] : cov) {
                    if (q->kind == "hatch") {
                        if (!on_paint++) { px_ = x; py_ = y; }
                    }
                    if (ring && !prm.dome && q->mat == 3 && z > e.z + 0.05f && off == 0.f) {
                        if (!on_island++) { ix = x; iy = y; }
                    }
                }
            }
            // the top of the road under the centre line (edges included: the table's rows)
            covering(e.x, e.y, -0.002f, cov);
            float top = -1e9f;
            for (const auto& [q, z] : cov)
                if (q->mat == 0) top = (std::max)(top, z);
            if (top < -1e8f || i == 0 || i == ns) continue;
            if (top - e.z > dip) { dip = top - e.z; wx = e.x; wy = e.y; }
            if (e.z - top > lift) { lift = e.z - top; lx_ = e.x; ly_ = e.y; }
        }
    }
    std::printf("  X car over painted island %d%s  car over ring island %d%s  under road %.3f at (%.1f,%.1f)  over road %.3f at (%.1f,%.1f)\n", on_paint,
                on_paint ? (" at (" + std::to_string(px_) + "," + std::to_string(py_) + ")").c_str() : "", on_island,
                on_island ? (" at (" + std::to_string(ix) + "," + std::to_string(iy) + ")").c_str() : "", dip, wx, wy, lift, lx_, ly_);
    if (on_paint) ++bad;
    if (on_island) ++bad;
    // (a road's own lane lies a little under its crown at the mouth - the .sli's: 7.5 cm with the usual ones)
    if (dip > 0.1f) { ++bad; std::printf("  BAD car path under the road\n"); }
    if (lift > 0.3f) { ++bad; std::printf("  BAD car path floating over the road\n"); }
    // 2. walkers: on a sidewalk / island / kerb, or on a zebra - never on the bare road
    {
        int off = 0;
        float ox = 0.f, oy = 0.f;
        std::size_t opi = 0;
        auto zebra_tri = [](const Tri& q) { return q.kind == "zebra" && q.umax - q.umin > 0.05f; };
        for (std::size_t pi = 0; pi < r.paths.size(); ++pi) {
            const auto& p = r.paths[pi];
            if (p.typ != 1) continue;
            const auto m = mini_of(p);
            const int ns = (std::max)(2, static_cast<int>(p.length / 0.3f));
            for (int i = 0; i <= ns; ++i) {
                const auto e = spline::evaluate_spline(m, p.length * static_cast<float>(i) / static_cast<float>(ns));
                covering(e.x, e.y, 0.f, cov);
                bool road = false, walk = false;
                for (const auto& [q, z] : cov) {
                    if (q->mat == 0) road = true;
                    if (q->mat == 1 || q->mat == 2 || q->mat == 3 || q->kind == "grass") walk = true;
                }
                if (!road || walk) continue;
                if (near_kind(e.x, e.y, 0.45f, zebra_tri)) continue;
                if (!off++) { ox = e.x; oy = e.y; opi = pi; }
            }
        }
        std::printf("  X walkers on the bare road (no zebra): %d sample(s)%s\n", off,
                    off ? (" first at (" + std::to_string(ox) + "," + std::to_string(oy) + ") path " + std::to_string(opi)).c_str() : "");
        if (off) ++bad;
    }
    // 3. painted marks: never under a sidewalk / kerb / island (hidden, or painted over the sidewalk)
    {
        int hidden = 0;
        float hx = 0.f, hy = 0.f;
        std::string hk;
        for (const auto& q : tris) {
            if (q.kind.empty() || q.kind == "grass") continue; // (grass: an island's own top)
            const float cx = (q.x[0] + q.x[1] + q.x[2]) / 3.f, cy = (q.y[0] + q.y[1] + q.y[2]) / 3.f, cz = (q.z[0] + q.z[1] + q.z[2]) / 3.f;
            covering(cx, cy, 0.02f, cov);
            for (const auto& [o, z] : cov)
                if ((o->mat == 1 || o->mat == 2 || (o->mat == 3 && !(ring && prm.dome))) && z > cz - 0.01f) {
                    if (!hidden++) { hx = cx; hy = cy; hk = q.kind; } if (std::getenv("HIDDBG")) std::printf("HID %.3f\n", z - cz);
                    break;
                }
        }
        int over_zebra = 0;
        for (const auto& q : tris) {
            if (q.kind.empty() || q.kind == "zebra" || q.kind == "grass") continue;
            const float cx = (q.x[0] + q.x[1] + q.x[2]) / 3.f, cy = (q.y[0] + q.y[1] + q.y[2]) / 3.f;
            covering(cx, cy, 0.02f, cov);
            for (const auto& [o, z] : cov)
                if (o->kind == "zebra" && o->umax - o->umin > 0.05f) {
                    if (!over_zebra++) std::printf("    first mark over a zebra: %s at (%.2f,%.2f)\n", q.kind.c_str(), cx, cy);
                    break;
                }
        }
        std::printf("  X marks over zebra stripes: %d\n", over_zebra);
        if (over_zebra) ++bad;
        std::printf("  X marks under a sidewalk / island: %d%s\n", hidden,
                    hidden ? (" first " + hk + " at (" + std::to_string(hx) + "," + std::to_string(hy) + ")").c_str() : "");
        if (hidden) ++bad;
    }
    // 4. lanes: every lane in used, every lane out reached, no link twice, no two lanes of one road crossing
    if (!ring) {
        int unused_in = 0, unused_out = 0, twice = 0;
        bool any_in = false;
        for (const auto& a : r.arms) any_in |= !a.in_sli.empty();
        for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
            const auto& a = r.arms[ai];
            for (std::size_t li = 0; li < a.in_sli.size(); ++li) {
                const bool none_rule = li < a.moves.size() && a.moves[li] == 0;
                bool used = false;
                for (const auto& l : a.links) used |= l.from_sli == a.in_sli[li];
                if (!used && !none_rule) {
                    ++unused_in;
                    std::printf("  lane in without links: road %d path %d\n", a.spline_id, a.in_sli[li]);
                }
            }
            std::set<std::tuple<int, int, int>> seen;
            for (const auto& l : a.links)
                if (!seen.insert({l.from_sli, l.to_arm, l.to_sli}).second) ++twice;
            if (!any_in) continue;
            for (const auto& ln : a.lanes) {
                if (ln.typ != 0 || !ln.out) continue;
                bool reached = false;
                for (const auto& b : r.arms)
                    for (const auto& l : b.links) reached |= l.to_arm == static_cast<int>(ai) && l.to_sli == ln.sli;
                // (a road with no other road able to turn into it: nobody can reach it)
                bool reachable = false;
                for (std::size_t bi = 0; bi < r.arms.size(); ++bi)
                    if (bi != ai && !r.arms[bi].in_sli.empty()) reachable = true;
                // (fewer lanes turning in than lanes out - a side street into an avenue: a lane only reached with
                // an S-bend over the kerb is left to fill up further on)
                std::set<std::pair<int, int>> feeders;
                for (std::size_t bi = 0; bi < r.arms.size(); ++bi)
                    for (const auto& l : r.arms[bi].links)
                        if (l.to_arm == static_cast<int>(ai)) feeders.insert({static_cast<int>(bi), l.from_sli});
                int nout = 0;
                for (const auto& l2 : a.lanes) nout += l2.typ == 0 && l2.out;
                if (!reached && reachable && static_cast<int>(feeders.size()) < nout) {
                    std::printf("  (lane out not reached, %zu lane(s) in for %d out): road %d path %d\n", feeders.size(), nout,
                                a.spline_id, ln.sli);
                    continue;
                }
                if (!reached && reachable && ln.closed) continue; // (its place taken by an extra lane in: no links by design)
                if (!reached && reachable) {
                    ++unused_out;
                    std::printf("  lane out never reached: road %d path %d\n", a.spline_id, ln.sli);
                }
            }
        }
        // links as polylines (a link: its first piece and the ones after it)
        struct LinkPl {
            int arm;
            int from_sli;
            std::int32_t to_spline;
            int to_sli;
            std::vector<std::array<float, 2>> pts;
        };
        std::vector<LinkPl> links;
        for (std::size_t i = 0; i < r.paths.size(); ++i) {
            const auto& p = r.paths[i];
            if (p.typ != 0) continue;
            if (p.first || links.empty()) links.push_back({p.from_arm, p.from_sli, p.to_spline, p.to_sli, {}});
            const auto m = mini_of(p);
            const int ns = (std::max)(2, static_cast<int>(p.length / 0.5f));
            for (int k = 0; k <= ns; ++k) {
                const auto e = spline::evaluate_spline(m, p.length * static_cast<float>(k) / static_cast<float>(ns));
                links.back().pts.push_back({e.x, e.y});
            }
        }
        auto trim = [](const std::vector<std::array<float, 2>>& v, float cut) {
            // drop the first / last `cut` metres
            std::vector<float> acc(v.size(), 0.f);
            for (std::size_t k = 1; k < v.size(); ++k) acc[k] = acc[k - 1] + std::hypot(v[k][0] - v[k - 1][0], v[k][1] - v[k - 1][1]);
            std::vector<std::array<float, 2>> out;
            for (std::size_t k = 0; k < v.size(); ++k)
                if (acc[k] >= cut && acc[k] <= acc.back() - cut) out.push_back(v[k]);
            return out;
        };
        auto cross_pl = [](const std::vector<std::array<float, 2>>& a, const std::vector<std::array<float, 2>>& b, float& x, float& y) {
            for (std::size_t i = 1; i < a.size(); ++i)
                for (std::size_t j = 1; j < b.size(); ++j) {
                    const float p0x = a[i - 1][0], p0y = a[i - 1][1], p1x = a[i][0], p1y = a[i][1];
                    const float q0x = b[j - 1][0], q0y = b[j - 1][1], q1x = b[j][0], q1y = b[j][1];
                    const float d = (p1x - p0x) * (q1y - q0y) - (p1y - p0y) * (q1x - q0x);
                    if (std::fabs(d) < 1e-9f) continue;
                    const float t = ((q0x - p0x) * (q1y - q0y) - (q0y - p0y) * (q1x - q0x)) / d;
                    const float u = ((q0x - p0x) * (p1y - p0y) - (q0y - p0y) * (p1x - p0x)) / d;
                    if (t >= 0.f && t <= 1.f && u >= 0.f && u <= 1.f) {
                        x = p0x + (p1x - p0x) * t;
                        y = p0y + (p1y - p0y) * t;
                        return true;
                    }
                }
            return false;
        };
        int conflicts = 0;
        for (std::size_t i = 0; i < links.size(); ++i)
            for (std::size_t j = i + 1; j < links.size(); ++j) {
                const auto& A = links[i];
                const auto& B = links[j];
                if (A.arm != B.arm || A.arm < 0 || A.from_sli == B.from_sli) continue;
                // (two lanes into the same lane out merge there: not a crossing)
                if (A.to_spline == B.to_spline && A.to_sli == B.to_sli) continue;
                float x = 0.f, y = 0.f;
                if (cross_pl(trim(A.pts, 1.5f), trim(B.pts, 1.5f), x, y)) {
                    if (conflicts++ < 3)
                        std::printf("  lanes of one road cross: road arm %d path %d -> %d/%d and path %d -> %d/%d at (%.1f,%.1f)\n", A.arm,
                                    A.from_sli, A.to_spline, A.to_sli, B.from_sli, B.to_spline, B.to_sli, x, y);
                }
            }
        std::printf("  X lanes in unused %d  lanes out unreached %d  links twice %d  same-road crossings %d\n", unused_in, unused_out,
                    twice, conflicts);
        bad += unused_in + unused_out + twice + conflicts;
    }
    // 4b. roundabout with lanes: nobody leaves from an inner lane across the outer one (only into a lane of its own)
    if (ring && prm.ring_lanes > 1 && r.ring_radius_used > 0.f) {
        const int NL = (std::clamp)(prm.ring_lanes, 1, 3);
        const float Ro = r.ring_radius_used, lw = prm.ring_width / static_cast<float>(NL);
        int across = 0, shifts = 0;
        auto lane_at = [&](float rr) {
            for (int k = 0; k < NL; ++k)
                if (std::fabs(rr - (Ro - lw * (static_cast<float>(k) + 0.5f))) < 0.3f) return k;
            return -1;
        };
        for (std::size_t pi = 0; pi < r.paths.size(); ++pi) {
            const auto& p = r.paths[pi];
            if (p.typ != 0) continue;
            const float r0 = std::hypot(p.x, p.y);
            const int k0 = lane_at(r0);
            if (k0 < 0) continue;
            // (the link leaving the ring lane here: this piece and the ones after it, joined end to start, until it
            // is on a ring lane again or off the ring)
            std::size_t last = pi;
            End e = path_end(p, 0.f, 0.f, 0.f);
            if (lane_at(std::hypot(e.x, e.y)) == k0) continue; // (a stretch round the ring)
            while (lane_at(std::hypot(e.x, e.y)) < 0 && std::hypot(e.x, e.y) < Ro + 0.3f && last + 1 < r.paths.size()) {
                const auto& q = r.paths[last + 1];
                if (q.typ != 0 || std::fabs(q.x - e.x) > 0.03f || std::fabs(q.y - e.y) > 0.03f) break;
                ++last;
                e = path_end(q, 0.f, 0.f, 0.f);
            }
            const float r1 = std::hypot(e.x, e.y);
            const int k1 = lane_at(r1);
            if (k0 >= 1 && k1 == k0 - 1) ++shifts;
            if (k0 < 1 || r1 < Ro + 0.3f) continue; // (an exit: from the ring out past its edge)
            int nouts = 0;
            for (const auto& a : r.arms)
                if (a.spline_id == r.paths[last].to_spline) nouts = a.lanes_out;
            if (NL > nouts && k0 >= nouts) {
                if (!across++) std::printf("    exit from ring lane %d into road %d (%d lane(s) out) at (%.1f,%.1f)\n", k0, p.to_spline, nouts, p.x, p.y);
            }
        }
        std::printf("  X ring: exits across the outer lane %d  lane changes before exits %d\n", across, shifts);
        if (across) ++bad;
    }
    // 5. traffic lights: every car link held at its first piece
    if (!ring && prm.signals.enabled && !r.signals.lights.empty()) {
        int unlit = 0;
        for (const auto& p : r.paths)
            if (p.typ == 0 && p.first && p.tl < 0) ++unlit;
        std::printf("  X car links without a light %d\n", unlit);
        if (unlit) ++bad;
    }
    return bad;
}

int check(const char* name, const std::vector<map::SplineInst>& sps, const std::filesystem::path& root,
          editor::JunctionParams prm, const std::filesystem::path& out_dir) {
    const auto r = editor::build_junction(sps, root, prm);
    std::printf("== %s\n", name);
    g_last_ok = r.error.empty();
    if (!r.error.empty()) {
        std::printf("  ERROR %s\n", r.error.c_str());
        return 1;
    }
    g_last_cx = r.cx;
    g_last_cy = r.cy;
    for (const auto& w : r.warnings) std::printf("  warn: %s\n", w.c_str());
    if (std::getenv("JDBG") && std::strstr(name, std::getenv("JDBG"))) {
        for (float y = -16.f; y <= 4.f; y += 1.f) {
            std::printf("  y%6.1f:", y);
            for (float x = -16.f; x <= 16.f; x += 2.f) {
                const auto z = plate_z(r, x, y);
                if (z) std::printf(" %6.2f", *z); else std::printf("      .");
            }
            std::printf("\n");
        }
    }
    std::printf("  arms %zu  car links %d  ped corners %d  paths %zu  tris %zu  rh=%d  Rcorner %.2f  Rring %.2f\n",
                r.arms.size(), r.car_links, r.ped_links, r.paths.size(), r.mesh.triangles.size(), r.right_hand ? 1 : 0,
                r.corner_radius_used, r.ring_radius_used);
    for (const auto& a : r.arms)
        std::printf("    arm %d %s in %d out %d ped %d road %.2f sw %.2f/%.2f  mouth (%.1f,%.1f) dir %.0f\n", a.spline_id, a.sli_name.c_str(),
                    a.lanes_in, a.lanes_out, a.peds, a.road_width, a.sidewalk_left, a.sidewalk_right, a.mouth_x - r.cx, a.mouth_y - r.cy,
                    std::atan2(a.dir_x, a.dir_y) * 57.2958f);
    const auto ms = mouths(sps);
    int bad = 0;
    auto near_pt = [](float ax, float ay, float az, float bx, float by, float bz, float tol) {
        return std::fabs(ax - bx) < tol && std::fabs(ay - by) < tol && std::fabs(az - bz) < 0.05f;
    };
    const float tol = 0.03f;
    for (std::size_t i = 0; i < r.paths.size(); ++i) {
        const auto& p = r.paths[i];
        const float sx = p.x + r.cx, sy = p.y + r.cy, sz = p.z + r.cz;
        const End e = path_end(p, r.cx, r.cy, r.cz);
        int start_mouth = -1, end_mouth = -1;
        for (const auto& m : ms) {
            if (m.typ != p.typ) continue;
            if (near_pt(sx, sy, sz, m.x, m.y, m.z, tol)) start_mouth = m.id;
            if (near_pt(e.x, e.y, e.z, m.x, m.y, m.z, tol)) end_mouth = m.id;
        }
        bool start_chain = false, end_chain = false;
        for (std::size_t j = 0; j < r.paths.size(); ++j) {
            if (j == i) continue;
            const auto& q = r.paths[j];
            const End qe = path_end(q, r.cx, r.cy, r.cz);
            if (near_pt(sx, sy, sz, qe.x, qe.y, qe.z, tol)) start_chain = true;
            if (near_pt(e.x, e.y, e.z, q.x + r.cx, q.y + r.cy, q.z + r.cz, tol)) end_chain = true;
        }
        const bool ok_s = start_mouth >= 0 || start_chain;
        const bool ok_e = end_mouth >= 0 || end_chain;
        const bool same_arm = start_mouth >= 0 && end_mouth >= 0 && start_mouth == end_mouth && p.typ == 0;
        if (!ok_s || !ok_e || same_arm || !std::isfinite(p.length) || p.length <= 0.f) {
            ++bad;
            std::printf("  BAD path %zu typ %d start(%.2f,%.2f,%.2f)%s end(%.2f,%.2f,%.2f)%s%s R %.2f L %.2f\n", i, p.typ, sx, sy, sz,
                        ok_s ? "" : " [loose]", e.x, e.y, e.z, ok_e ? "" : " [loose]", same_arm ? " SAME ARM" : "", p.radius,
                        p.length);
        }
    }
    {
        // a metrobus: no car joins a bus lane, the bus lanes only go straight on
        std::map<std::pair<std::int32_t, int>, bool> bus_of;
        int nbus_lanes = 0;
        for (const auto& a : r.arms)
            for (const auto& l : a.lanes) {
                bus_of[{a.spline_id, l.sli}] = l.bus;
                nbus_lanes += l.bus ? 1 : 0;
            }
        if (nbus_lanes > 0) {
            int links = 0, cars_in = 0, turning = 0;
            for (const auto& p : r.paths) {
                if (p.typ != 0 || !p.first) continue;
                const bool fb = bus_of[{p.from_spline, p.from_sli}], tb = bus_of[{p.to_spline, p.to_sli}];
                if (fb) ++links;
                if (!fb && tb) ++cars_in;
                if (fb && tb && p.move != 0) {
                    ++turning; // (metrobus to metrobus: straight on; a metrobus ending may turn)
                    std::printf("    bus turn: %d/%d -> %d/%d move %d\n", p.from_spline, p.from_sli, p.to_spline, p.to_sli, p.move);
                }
            }
            const bool ok = cars_in == 0 && turning == 0;
            std::printf("  metrobus: %d bus lanes, bus links %d, cars into it %d, buses turning %d  %s\n", nbus_lanes, links, cars_in, turning,
                        ok ? "OK" : "BAD");
            if (!ok) ++bad;
        }
    }
    std::printf("  off-road car links %d%s\n", r.off_road_paths, r.off_road_paths && g_slope_checks ? "  BAD" : "");
    if (r.off_road_paths && g_slope_checks) ++bad; // (on a real map: every car link on the asphalt)
    {
        // How each car link meets its road's lane at the mouth: the same heading, the same grade, no step
        // sideways - a car must roll from the road onto the link without a kink.
        float worst_h = 0.f, worst_g = 0.f, worst_dz = 0.f;
        float hx = 0.f, hy = 0.f, gx = 0.f, gy = 0.f;
        for (const auto& s : sps) {
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def) continue;
            // (only the end the junction was made at: the one at its arm's mouth)
            float used = -1.f;
            for (const auto& ai : r.arms)
                if (ai.spline_id == s.id || std::find(ai.member_ids.begin(), ai.member_ids.end(), s.id) != ai.member_ids.end()) {
                    const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                    used = std::hypot(e0.x - ai.mouth_x, e0.y - ai.mouth_y) <= std::hypot(e1.x - ai.mouth_x, e1.y - ai.mouth_y) ? 0.f : s.length;
                }
            if (used < 0.f) continue;
            for (const float along : {used})
                for (const auto& lp : def->paths) {
                    if (lp.typ != 0) continue;
                    const auto m0 = spline::evaluate_spline(s, along, lp.lateral, lp.height);
                    const float da = along > 0.f ? -0.5f : 0.5f;
                    const auto m1 = spline::evaluate_spline(s, along + da, lp.lateral, lp.height);
                    float tx = m1.x - m0.x, ty = m1.y - m0.y;
                    const float tl = std::hypot(tx, ty);
                    if (tl < 1e-4f) continue;
                    tx /= tl;
                    ty /= tl;
                    const float sg = (m1.z - m0.z) / tl; // grade going into the road from the mouth
                    for (const auto& p : r.paths) {
                        if (p.typ != 0) continue;
                        const float sx = p.x + r.cx, sy = p.y + r.cy;
                        const End e = path_end(p, r.cx, r.cy, r.cz);
                        for (int end = 0; end < 2; ++end) {
                            const float px = end ? e.x : sx, py = end ? e.y : sy, pz = end ? e.z : p.z + r.cz;
                            if (std::hypot(px - m0.x, py - m0.y) > 0.05f) continue;
                            // the path's own direction there (and its grade, along it)
                            float h = p.heading_deg;
                            if (end && std::fabs(p.radius) > 1e-3f) h += p.length / p.radius * 57.29578f;
                            const float hr = h * 0.01745329f;
                            const float dx = std::sin(hr), dy = std::cos(hr);
                            const float g = end ? p.grad_end : p.grad_start;
                            // (into the road = the path's direction at its end, against it at its start)
                            const float into = end ? 1.f : -1.f;
                            const float c = (std::clamp)((dx * tx + dy * ty) * into, -1.f, 1.f);
                            const float ang = std::acos(c) * 57.29578f;
                            const float gd = std::fabs(g * into - sg);
                            if (ang > worst_h) {
                                worst_h = ang;
                                hx = px;
                                hy = py;
                            }
                            if (gd > worst_g) {
                                worst_g = gd;
                                gx = px;
                                gy = py;
                            }
                            worst_dz = (std::max)(worst_dz, std::fabs(pz - m0.z));
                        }
                    }
                }
        }
        const bool ok = worst_h < 2.5f && worst_g < 0.015f && worst_dz < 0.03f;
        std::printf("  links meet the lanes: heading %.2f deg at (%.1f,%.1f)  grade %.2f %% at (%.1f,%.1f)  height %.3f  %s\n", worst_h,
                    hx, hy, worst_g * 100.f, gx, gy, worst_dz, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    {
        const float ov = mouth_overlap(r);
        const bool ok = ov < 0.35f;
        std::printf("  in/out lanes near the mouths: worst overlap %.2f m at (%.2f,%.2f)  %s\n", ov, g_sep_x, g_sep_y,
                    ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    {
        // car paths against the plate: never under it, never floating
        float dip = 0.f, lift = 0.f, dip_mouth = 0.f; // (a road's own paths can lie under its crown: the .sli's)
        int dbg = 0;
        for (const auto& p : r.paths) {
            if (p.typ != 0) continue;
            if (false && dbg++ < 3) {
                std::printf("    path xy (%.2f,%.2f) z %.3f h %.1f R %.2f L %.2f g %.4f/%.4f\n", p.x, p.y, p.z, p.heading_deg,
                            p.radius, p.length, p.grad_start, p.grad_end);
                sco::ScoPath sq{};
                sq.x = p.x; sq.y = p.y; sq.z = p.z; sq.heading_deg = p.heading_deg; sq.radius = p.radius;
                sq.length = p.length; sq.grad_start = p.grad_start; sq.grad_end = p.grad_end;
                const auto mq = sco::sco_path_to_spline_inst(sq);
                for (int i = 0; i <= 8; ++i) {
                    const auto e = spline::evaluate_spline(mq, mq.length * static_cast<float>(i) / 8.f);
                    const auto z = plate_z(r, e.x, e.y);
                    std::printf("      (%.2f,%.2f) path %.3f plate %.3f\n", e.x, e.y, e.z, z ? *z : -99.f);
                }
            }
            sco::ScoPath sp{};
            sp.x = p.x;
            sp.y = p.y;
            sp.z = p.z;
            sp.heading_deg = p.heading_deg;
            sp.radius = p.radius;
            sp.length = p.length;
            sp.grad_start = p.grad_start;
            sp.grad_end = p.grad_end;
            const auto mini = sco::sco_path_to_spline_inst(sp);
            for (int i = 0; i <= 20; ++i) {
                const auto e = spline::evaluate_spline(mini, mini.length * static_cast<float>(i) / 20.f);
                const auto z = plate_z(r, e.x, e.y);
                if (!z) continue;
                if (i == 0) dip_mouth = (std::max)(dip_mouth, *z - e.z);
                dip = (std::max)(dip, *z - e.z);
                lift = (std::max)(lift, e.z - *z);
            }
        }
        const float bend = plate_max_bend(r);
        const bool ok = !g_slope_checks || (dip - dip_mouth < 0.03f && lift < 0.08f && bend < g_bend_max);
        std::printf("  paths vs plate: under %.3f  above %.3f   plate worst bend %.2f deg at (%.2f,%.2f)  %s\n", dip, lift,
                    bend, g_bend_x, g_bend_y, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    for (std::size_t i = 0; i < r.materials.size(); ++i)
        std::printf("    mat %zu: %s %s\n", i, r.materials[i].file.empty() ? r.materials[i].token.c_str() : r.materials[i].file.string().c_str(),
                    r.materials[i].generated.c_str());
    for (const auto& a : r.arms)
        if (!a.moves.empty()) {
            std::printf("    arm %d moves (kerb side first):", a.spline_id);
            for (auto m : a.moves) std::printf(" %s%s%s", (m & editor::kMoveKerb) ? "K" : "", (m & editor::kMoveStraight) ? "S" : "",
                                               (m & editor::kMoveAcross) ? "A" : "");
            std::printf("\n");
        }
    if (r.off_road_paths > 0) ++bad;
    if (prm.kind == 1) {
        // round the ring: from every entry, every other road's exit comes before its own (no lap for a turn)
        const std::size_t np = r.paths.size();
        std::vector<End> ends(np);
        for (std::size_t i = 0; i < np; ++i) ends[i] = path_end(r.paths[i], r.cx, r.cy, r.cz);
        auto mouth_at = [&](float x, float y, float z) {
            for (const auto& m : ms)
                if (m.typ == 0 && near_pt(x, y, z, m.x, m.y, m.z, tol)) return m.id;
            return -1;
        };
        std::vector<std::vector<std::size_t>> next(np);
        for (std::size_t i = 0; i < np; ++i)
            for (std::size_t j = 0; j < np; ++j)
                if (i != j && r.paths[i].typ == 0 && r.paths[j].typ == 0 &&
                    near_pt(ends[i].x, ends[i].y, ends[i].z, r.paths[j].x + r.cx, r.paths[j].y + r.cy, r.paths[j].z + r.cz, tol))
                    next[i].push_back(j);
        int laps = 0;
        // per road in: the shortest way from any of its lanes to each road out (on a roundabout with lanes, an inner
        // lane in is for the later exits: the first one is taken from the outer lane, as the rules say)
        std::map<int, std::map<int, float>> road_best;
        for (std::size_t i = 0; i < np; ++i) {
            const auto& p = r.paths[i];
            if (p.typ != 0) continue;
            const int sm = mouth_at(p.x + r.cx, p.y + r.cy, p.z + r.cz);
            if (sm < 0) continue;
            {
                // (a lane shared by both directions: its exits end where its entries start - no lap to judge)
                bool sh = false;
                for (std::size_t k = 0; k < np && !sh; ++k)
                    sh = r.paths[k].typ == 0 && near_pt(ends[k].x, ends[k].y, ends[k].z, p.x + r.cx, p.y + r.cy, p.z + r.cz, 0.3f);
                if (sh) continue;
            }
            std::vector<float> dist(np, 1e30f);
            std::vector<char> done(np, 0);
            dist[i] = p.length;
            for (;;) {
                std::size_t u = np;
                for (std::size_t k = 0; k < np; ++k)
                    if (!done[k] && dist[k] < 1e29f && (u == np || dist[k] < dist[u])) u = k;
                if (u == np) break;
                done[u] = 1;
                for (auto v : next[u])
                    if (dist[u] + r.paths[v].length < dist[v]) dist[v] = dist[u] + r.paths[v].length;
            }
            std::map<int, float> best;
            for (std::size_t k = 0; k < np; ++k) {
                if (dist[k] > 1e29f) continue;
                const int em = mouth_at(ends[k].x, ends[k].y, ends[k].z);
                if (em < 0) continue;
                auto it = best.find(em);
                if (it == best.end() || dist[k] < it->second) best[em] = dist[k];
            }
            auto& rb = road_best[sm];
            for (const auto& [arm, d] : best)
                if (!rb.count(arm) || d < rb[arm]) rb[arm] = d;
        }
        for (auto& [sm, best] : road_best) {
            const float own = best.count(sm) ? best[sm] : 1e30f;
            for (const auto& [arm, d] : best)
                if (arm != sm && d >= own) {
                    ++laps;
                    std::printf("  LAP: from road %d to road %d takes %.1f m, its own U-turn %.1f m\n", sm, arm, d, own);
                }
        }
        if (laps) bad += laps;
    }
    {
        // no sidewalk, kerb or refuge island over a lane: each car path's centre line, and 0.8 m to each side,
        // must stay off every raised triangle (sidewalk 1, kerb 2, island 3 off the roundabout's own centre)
        std::vector<std::array<float, 2>> pts;
        for (const auto& p : r.paths) {
            if (p.typ != 0) continue;
            float x = p.x, y = p.y, h = p.heading_deg * 3.14159265f / 180.f;
            const int steps = (std::max)(1, static_cast<int>(p.length / 0.25f));
            const float ds = p.length / static_cast<float>(steps);
            for (int k = 0; k <= steps; ++k) {
                if (k > 0 && k < steps) // (the ends sit on the mouths, where the road's own kerb starts)
                    for (const float off : {-0.8f, 0.f, 0.8f})
                        pts.push_back({x + std::cos(h) * off, y - std::sin(h) * off});
                x += std::sin(h) * ds;
                y += std::cos(h) * ds;
                if (std::fabs(p.radius) > 1e-3f) h += ds / p.radius;
            }
        }
        int over = 0, refuge_over = 0;
        for (const auto& t : r.mesh.triangles) {
            const bool yk = t.material < r.materials.size() && r.materials[t.material].generated == "kerbyellow";
            if (!yk && (t.material < 1 || t.material > 3)) continue;
            const auto& a = r.mesh.vertices[t.i0];
            const auto& b = r.mesh.vertices[t.i1];
            const auto& c = r.mesh.vertices[t.i2];
            if (t.material == 3 && r.ring_radius_used > 0.f) continue;
            const float ax = a.position[0], ay = a.position[1], bx = b.position[0], by = b.position[1], cx = c.position[0], cy = c.position[1];
            const float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            if (std::fabs(area) < 1e-4f) continue;
            for (const auto& q : pts) {
                const float w0 = ((bx - q[0]) * (cy - q[1]) - (by - q[1]) * (cx - q[0])) / area;
                const float w1 = ((cx - q[0]) * (ay - q[1]) - (cy - q[1]) * (ax - q[0])) / area;
                const float w2 = 1.f - w0 - w1;
                if (w0 > 0.02f && w1 > 0.02f && w2 > 0.02f) {
                    if (!over)
                        std::printf("    first raised over a lane: material %d%s at (%.2f,%.2f)\n", t.material, yk ? " (island kerb)" : "", q[0], q[1]);
                    ++over;
                    if (t.material == 3) ++refuge_over;
                    break;
                }
            }
        }
        std::printf("  stop lines %d  refuges %d  painted %d  raised zebras %d  bike links %d  arrows %d  box %d  raised triangles over a lane: %d (islands %d)  %s\n",
                    r.stop_lines, r.refuges, r.painted_islands, r.raised_crossings, r.bike_links, r.arrows, r.yellow_box ? 1 : 0,
                    over, refuge_over, over ? "BAD" : "OK");
        if (over) ++bad;
    }
    bad += extra_checks(r, prm);
    if (r.ring_radius_used > 0.f) {
        // a roundabout: no sidewalk over the ring (it was laid over the whole roundabout on small rings)
        int over = 0;
        for (const auto& t : r.mesh.triangles) {
            if (t.material != 1) continue;
            const auto& a = r.mesh.vertices[t.i0];
            const auto& b = r.mesh.vertices[t.i1];
            const auto& c = r.mesh.vertices[t.i2];
            const float mx = (a.position[0] + b.position[0] + c.position[0]) / 3.f;
            const float my = (a.position[1] + b.position[1] + c.position[1]) / 3.f;
            if (std::sqrt(mx * mx + my * my) < r.ring_radius_used - 0.5f) ++over;
        }
        std::printf("  sidewalk triangles inside the ring: %d  %s\n", over, over ? "BAD" : "OK");
        if (over) ++bad;
    }
    {
        // top-view dump for a plot: triangles (material, 3 x/y) and path polylines
        std::filesystem::create_directories(out_dir);
        FILE* f = std::fopen((out_dir / (std::string(name) + "_dump.txt")).string().c_str(), "w");
        if (f) {
            for (std::size_t mi = 0; mi < r.materials.size(); ++mi)
                std::fprintf(f, "K %zu %s\n", mi, r.materials[mi].generated.empty() ? "-" : r.materials[mi].generated.c_str());
            for (const auto& t : r.mesh.triangles) {
                const auto& a = r.mesh.vertices[t.i0];
                const auto& b = r.mesh.vertices[t.i1];
                const auto& c = r.mesh.vertices[t.i2];
                std::fprintf(f, "T %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", t.material, a.position[0], a.position[1],
                             b.position[0], b.position[1], c.position[0], c.position[1], a.normal[2], a.position[2], b.position[2],
                             c.position[2]);
                std::fprintf(f, "U %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", t.material, a.position[0], a.position[1],
                             a.uv[0], b.position[0], b.position[1], b.uv[0], c.position[0], c.position[1], c.uv[0], a.position[2],
                             (a.position[2] + b.position[2] + c.position[2]) / 3.f);
            }
            // the splines' own profile lines (lateral offsets of each profile point), raised ones marked
            for (const auto& s : sps) {
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def) continue;
                for (const auto& prof : def->profiles)
                    for (const auto& pp : prof) {
                        std::fprintf(f, "G %d", pp.z > 0.05f ? 1 : 0);
                        for (int k = 0; k <= 16; ++k) {
                            const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / 16.f, pp.x);
                            std::fprintf(f, " %.3f %.3f", e.x - r.cx, e.y - r.cy);
                        }
                        std::fprintf(f, "\n");
                    }
            }
            for (const auto& p : r.paths) {
                sco::ScoPath sp{};
                sp.x = p.x;
                sp.y = p.y;
                sp.z = p.z;
                sp.heading_deg = p.heading_deg;
                sp.radius = p.radius;
                sp.length = p.length;
                auto mini = sco::sco_path_to_spline_inst(sp);
                std::fprintf(f, "P %d %d", p.typ, p.blinker);
                for (int k = 0; k <= 12; ++k) {
                    const auto e = spline::evaluate_spline(mini, mini.length * static_cast<float>(k) / 12.f);
                    std::fprintf(f, " %.3f %.3f", e.x, e.y);
                }
                std::fprintf(f, "\n");
            }
            for (const auto& pl : r.signals.poles)
                std::fprintf(f, "L %d %.3f %.3f %.3f\n", pl.kind, pl.x - r.cx, pl.y - r.cy, pl.heading_deg);
            for (const auto& s : sps) {
                std::fprintf(f, "S");
                for (int k = 0; k <= 12; ++k) {
                    const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / 12.f);
                    std::fprintf(f, " %.3f %.3f", e.x - r.cx, e.y - r.cy);
                }
                std::fprintf(f, "\n");
            }
            std::fclose(f);
        }
    }
    // lane tags: every car link's first piece knows the lane it starts from (crossing) / one end (ring)
    {
        int untagged = 0, tagged = 0;
        for (const auto& p : r.paths) {
            if (p.typ != 0 || !p.first) continue;
            ++tagged;
            if (p.from_spline == 0 || p.from_sli < 0) ++untagged;
        }
        int ends_tagged = 0;
        for (const auto& p : r.paths)
            if (p.typ == 0 && (p.from_spline != 0 || p.to_spline != 0)) ++ends_tagged;
        if (untagged || ends_tagged == 0) {
            std::printf("  TAGS FAIL untagged %d of %d first pieces, %d tagged\n", untagged, tagged, ends_tagged);
            ++bad;
        }
        // width options: a link from / to an optioned lane has the average of the option and the other end
        for (const auto& o : prm.lane_opts) {
            if (o.width <= 0.f) continue;
            int seen = 0, wrong = 0;
            for (const auto& p : r.paths) {
                const bool f = p.from_spline == o.spline_id && p.from_sli == o.sli_path;
                const bool t = p.to_spline == o.spline_id && p.to_sli == o.sli_path;
                if (!f && !t) continue;
                ++seen;
                if (std::fabs(p.width - o.width) > 0.5f * std::fabs(o.width - 3.f) + 1.6f) ++wrong;
                if (f && t && std::fabs(p.width - o.width) > 0.01f) ++wrong;
            }
            std::printf("  lane opt %d/%d width %.2f: %d paths, %d wrong\n", o.spline_id, o.sli_path, o.width, seen, wrong);
            if (!seen || wrong) ++bad;
        }
    }
    // traffic lights: stages over their minimum, phases cover the cycle, every stop has a light, pedestrians never
    // green while their road's cars move
    if (prm.signals.enabled && r.ring_radius_used <= 0.f) {
        const auto& sg = r.signals;
        std::printf("  signals: %zu stages, %zu lights, %zu poles, cycle %.1f%s\n", sg.stages.size(), sg.lights.size(),
                    sg.poles.size(), sg.cycle, sg.cycle_grew ? " (grew)" : "");
        for (const auto& s : sg.stages) std::printf("    stage %-40s green %5.1f  start %5.1f\n", s.name.c_str(), s.green, s.start);
        int sbad = 0;
        if (sg.stages.size() < 2) ++sbad;
        float sum = 0.f;
        for (const auto& s : sg.stages) {
            sum += s.green + prm.signals.red_yellow + prm.signals.yellow + prm.signals.all_red;
            if (s.green < s.min_green - 0.01f) ++sbad;
        }
        if (std::fabs(sum - sg.cycle) > 0.3f) ++sbad;
        if (!sg.cycle_grew && sg.cycle > prm.signals.cycle_max + 0.3f) ++sbad;
        auto phase_at = [](const editor::JunctionSignalLight& l, float t) {
            float acc = 0.f;
            for (const auto& [ph, d] : l.phases) {
                acc += d;
                if (t < acc) return ph;
            }
            return l.phases.empty() ? 0 : l.phases.back().first;
        };
        for (const auto& l : sg.lights) {
            float tot = 0.f;
            for (const auto& q : l.phases) tot += q.second;
            std::printf("    light %-8s green %5.1f phases", l.name.c_str(), l.green);
            for (const auto& q : l.phases) std::printf(" %d:%.1f", q.first, q.second);
            std::printf("\n");
            if (std::fabs(tot - sg.cycle) > 0.3f) {
                std::printf("    LIGHT %s covers %.1f of %.1f\n", l.name.c_str(), tot, sg.cycle);
                ++sbad;
            }
            if (l.kind == 2) {
                for (float t = 0.f; t < sg.cycle; t += 0.25f) {
                    if (phase_at(l, t) != 6) continue;
                    for (const auto& c : sg.lights)
                        if ((c.arm == l.arm && c.kind != 2) || c.kind == 1)
                            if (phase_at(c, t) != 0) {
                                std::printf("    PED %s green at %.2f while %s is %d\n", l.name.c_str(), t, c.name.c_str(), phase_at(c, t));
                                ++sbad;
                                t = 1e9f;
                                break;
                            }
                }
            }
        }
        // two road lights green together only when their roads share a stage (opposite)
        for (float t = 0.f; t < sg.cycle; t += 0.25f) {
            int on = 0;
            for (const auto& l : sg.lights)
                if (l.kind != 2 && phase_at(l, t) == 6) ++on;
            if (on > 2) {
                std::printf("    %d road lights green at %.2f\n", on, t);
                ++sbad;
                break;
            }
        }
        int stops = 0, nolight = 0;
        for (const auto& p : r.paths)
            if (p.typ == 0 && p.first) {
                ++stops;
                if (p.tl < 0 || p.tl >= static_cast<int>(sg.lights.size())) ++nolight;
            }
        if (nolight) {
            std::printf("    %d of %d stops without a light\n", nolight, stops);
            ++sbad;
        }
        if (prm.signals.poles) {
            // every light on some pole (a turn arrow at the tip of a whip beam), every guest head on a mast of its own
            std::vector<int> shown(sg.lights.size(), 0);
            for (const auto& po : sg.poles) {
                if (po.light >= 0 && po.light < static_cast<int>(shown.size())) ++shown[static_cast<std::size_t>(po.light)];
                if (po.over_light >= 0 && po.over_light < static_cast<int>(shown.size())) ++shown[static_cast<std::size_t>(po.over_light)];
                if (po.host >= 0 && (po.host >= static_cast<int>(sg.poles.size()) || sg.poles[static_cast<std::size_t>(po.host)].host >= 0))
                    ++sbad;
            }
            for (int v : shown) sbad += v == 0 ? 1 : 0;
        }
        for (const auto& po : sg.poles)
            std::printf("    pole kind %d light %d over %d host %d h %.2f at %.2f %.2f %.2f hdg %.1f\n", po.kind, po.light, po.over_light,
                        po.host, po.head_h, po.x - r.cx, po.y - r.cy, po.z - r.cz, po.heading_deg);
        if (sbad) {
            std::printf("  SIGNALS FAIL %d\n", sbad);
            ++bad;
        }
    }
    std::string err;
    const auto sco_path = editor::write_junction_sco(r, out_dir, name, root, err);
    if (sco_path.empty()) {
        std::printf("  write failed: %s\n", err.c_str());
        return 1;
    }
    sco::invalidate_sco_cache(sco_path);
    const auto* sco = sco::load_sco(sco_path);
    const std::size_t nread = sco ? sco->paths.size() : 0;
    if (!r.signals.lights.empty()) {
        const std::size_t nl = sco && sco->traffic_lights_group ? sco->traffic_lights_group->lights.size() : 0;
        int used = 0;
        if (sco)
            for (const auto& p : sco->paths) used += p.has_use_traffic_light ? 1 : 0;
        std::printf("  read back %zu lights, %d paths with a light\n", nl, used);
        if (nl != r.signals.lights.size() || used == 0) ++bad;
    }
    std::printf("  wrote %s (%zu paths read back)  bad %d\n", sco_path.string().c_str(), nread, bad);
    return (bad == 0 && nread == r.paths.size()) ? 0 : 1;
}

} // namespace

// the user's Grundorf: roads 8845 (tile 1/1), 8846 and 8847 (tile 1/2) round a gap, read from the .map; the
// first one swapped for other roads, as a crossing and as a roundabout, with lights
// Ground truth for lane directions: hand-made crossings (.sco) of a stock map whose car paths begin / end on a spline's
// lane at its end. A .sco path leaving that point (dir 0) means the spline's lane brings traffic in.
int direction_check(const std::filesystem::path& root, const char* mapname) {
    int agree = 0, disagree = 0;
    for (const auto& ent : std::filesystem::directory_iterator(root / "maps" / mapname)) {
        const auto fn = ent.path().filename().string();
        if (fn.rfind("tile_", 0) != 0 || ent.path().extension() != ".map") continue;
        const auto td = map::load_map_tile(ent.path(), root);
        if (!td) continue;
        struct LP { float x, y; bool in; int sid; float lat; int dir; bool mir; };
        std::vector<LP> lps;
        for (const auto& sp : td->splines) {
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || sp.length < 0.5f) continue;
            for (const auto& p : def->paths) {
                if (p.typ != 0 || p.direction == 2) continue;
                for (int end = 0; end < 2; ++end) {
                    const bool at_start = end == 0;
                    const auto e = spline::evaluate_spline(sp, at_start ? 0.f : sp.length, p.lateral, p.height);
                    int dir = p.direction;
                    if (sp.mirror) dir = dir == 0 ? 1 : 0;
                    const bool outward = (dir == 0) == at_start;
                    lps.push_back({e.x, e.y, !outward, sp.id, p.lateral, p.direction, sp.mirror});
                }
            }
        }
        for (const auto& o : td->objects) {
            const auto* sco = sco::load_sco(o.sco_path);
            if (!sco) continue;
            const float h = o.rotation_deg.x * 3.14159265f / 180.f;
            const float cx = std::cos(h), sx = std::sin(h);
            for (const auto& p : sco->paths) {
                if (p.type != 0 || p.direction == 2) continue;
                sco::ScoPath sp = p;
                auto m = sco::sco_path_to_spline_inst(sp);
                const auto a = spline::evaluate_spline(m, 0.f), b = spline::evaluate_spline(m, p.length);
                for (int end = 0; end < 2; ++end) {
                    const float lx = end ? b.x : a.x, ly = end ? b.y : a.y;
                    const float wx = o.position.x + lx * cx + ly * sx, wy = o.position.y - lx * sx + ly * cx;
                    // traffic leaves this point along the .sco path: dir 0 at its start, dir 1 at its end
                    const bool leaves = (p.direction == 0) == (end == 0);
                    for (const auto& l : lps)
                        if (std::hypot(l.x - wx, l.y - wy) < 0.2f) {
                            if (l.in == leaves) ++agree;
                            else {
                                ++disagree;
                                if (disagree <= 8)
                                    std::printf("  DIS %s spline %d lat %.2f dir %d mirror %d  sco %s\n", fn.c_str(), l.sid, l.lat,
                                                l.dir, l.mir ? 1 : 0, o.sco_path.filename().string().c_str());
                            }
                        }
                }
            }
        }
    }
    std::printf("direction check %s: agree %d disagree %d\n", mapname, agree, disagree);
    return disagree > agree / 20 ? 1 : 0;
}

int grundorf_cases(const std::filesystem::path& root, const std::filesystem::path& out) {
    int fails = 0;
    const auto dir = root / "maps" / "Grundorf_actual";
    std::vector<map::SplineInst> s;
    for (const auto& [tile, dy] : {std::pair{"tile_1_2.map", 0.f}, std::pair{"tile_1_1.map", -300.f}}) {
        if (!std::filesystem::exists(dir / tile)) continue;
        if (const auto td = map::load_map_tile(dir / tile, root))
            for (auto sp : td->splines)
                if ((sp.id == 8845 && dy != 0.f) || ((sp.id == 8846 || sp.id == 8847) && dy == 0.f)) {
                    sp.position.y += dy;
                    s.push_back(sp);
                }
    }
    // the user's union of two roads: calle san martin (13 m, crowned) into a sedan street (8 m)
    {
        std::vector<map::SplineInst> un;
        for (const auto& [tile, dy] : {std::pair{"tile_1_1.map", -300.f}, std::pair{"tile_1_2.map", 0.f}})
            if (const auto td = map::load_map_tile(dir / tile, root))
                for (auto sp : td->splines)
                    if (sp.id == 8854 || sp.id == 8855) {
                        sp.position.y += dy;
                        un.push_back(sp);
                    }
        const char* only = std::getenv("JCASE");
        if (un.size() == 2 && (!only || std::string("union").find(only) != std::string::npos)) {
            editor::JunctionParams p{};
            fails += check("union", un, root, p, out);
            p.crossings = true;
            fails += check("union_z", un, root, p, out);
        }
    }
    // the user's own crossing: calle san martin (2 lanes each way) with the two sedan roads
    {
        std::vector<map::SplineInst> sm;
        if (const auto td = map::load_map_tile(dir / "tile_1_2.map", root))
            for (const auto& sp : td->splines)
                if (sp.id == 8846 || sp.id == 8847 || sp.id == 8848) sm.push_back(sp);
        const char* only = std::getenv("JCASE");
        if (sm.size() == 3)
            for (int kind = 0; kind < 2; ++kind) {
                editor::JunctionParams p{};
                p.crossings = true;
                p.kind = kind;
                p.signals.enabled = kind == 0;
                const std::string name = std::string("sanmartin") + (kind ? "_ring" : "_x");
                if (only && name.find(only) == std::string::npos) continue;
                fails += check(name.c_str(), sm, root, p, out);
            }
    }
    std::printf("grundorf splines %zu\n", s.size());
    for (const auto& sp : s)
        std::printf("  spline %d %s at %.1f %.1f %.2f hdg %.1f len %.1f mirror %d\n", sp.id, sp.sli_path.filename().string().c_str(),
                    sp.position.x, sp.position.y, sp.position.z, sp.heading_deg, sp.length, sp.mirror ? 1 : 0);
    if (s.size() != 3) return 0;
    const std::filesystem::path swaps[] = {
        {},
        root / "Splines" / "Felix linea 53" / "calles vuelta 9 de julio.sli",
        root / "Splines" / "HamburgLi20" / "SGW_grossetheaterstr.sli",
        root / "Splines" / "Marcel" / "str_2spur_8m_sedan1.sli",
        root / "Splines" / "ADDON_SimpleStreets" / "RQ_20_4_spur_15m_Sidewalk.sli",
        root / "Splines" / "Marcel" / "str_2spur_11m_SeeburgerStr1.sli",
        root / "Splines" / "Aachen" / "Maastrichterlaan1.sli",
        root / "Splines" / "Aachen" / "Halifaxstr.sli",
        root / "Splines" / "Aachen" / "Pariser_Ring.sli",
    };
    const char* only = std::getenv("JCASE");
    int k = 0;
    for (const auto& sw : swaps) {
        ++k;
        if (!sw.empty() && !std::filesystem::exists(sw)) continue;
        auto t = s;
        for (auto& sp : t)
            if (sp.id == 8845 && !sw.empty()) sp.sli_path = sw;
        for (int kind = 0; kind < 2; ++kind) {
            editor::JunctionParams p{};
            p.crossings = true;
            p.kind = kind;
            p.signals.enabled = kind == 0;
            const std::string name = "gdf" + std::to_string(k) + (kind ? "_ring" : "_x");
            if (only && name.find(only) == std::string::npos) continue;
            fails += check(name.c_str(), t, root, p, out);
        }
    }
    // an avenue with a median through a crossing: the median closed by a nose, pedestrians wait on it
    const auto av = root / "Splines" / "Aachen" / "Maastrichterlaan1.sli";
    const auto nar = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    if (std::filesystem::exists(av) && std::filesystem::exists(nar) && (!only || std::string("avenue").find(only) != std::string::npos)) {
        std::vector<map::SplineInst> a;
        a.push_back(road(av, 16.f, 0.f, 90.f, 40.f, false, 301));
        a.push_back(road(nar, 0.f, 14.f, 0.f, 40.f, false, 302));
        a.push_back(road(av, -56.f, 0.f, 90.f, 40.f, false, 303));
        a.push_back(road(nar, 0.f, -14.f, 180.f, 40.f, false, 304));
        editor::JunctionParams p{};
        p.crossings = true;
        p.signals.enabled = true;
        fails += check("avenue_x", a, root, p, out);
        // the same, every lane of the first road only coming back to it (all out), and one lane with no turn
        for (int li = 0; li < 4; ++li) {
            editor::JunctionLaneOpt o{};
            o.spline_id = 301;
            o.sli_path = li;
            o.flow = 2;
            p.lane_opts.push_back(o);
        }
        p.lane_rules.push_back({302, {editor::kMoveNone}});
        fails += check("avenue_flow", a, root, p, out);
    }
    return fails;
}

// 60 junctions: 12 layouts (3 to 6 roads, square / skewed / acute, narrow / wide / mixed, roads starting or ending
// at the junction, mirrored ones) times 5 setups (zebras; raised zebras + arrows + yellow box; bike lanes + painted
// islands; traffic lights; a roundabout). Every one through check() and its strict extras.
int scenarios60(const std::filesystem::path& root, const std::filesystem::path& out) {
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    const auto narrow = ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto wide = ss / "RQ_20_4_spur_15m_Sidewalk.sli";
    const auto mid = ss / "RQ_15,5_2spur_11,5m_Sidewalk.sli";
    struct Layout {
        const char* name;
        std::vector<float> ang;        // headings out of the junction, degrees
        std::vector<int> w;            // 0 narrow, 1 mid, 2 wide
    };
    const std::vector<Layout> lays = {
        {"x4n", {0.f, 90.f, 180.f, 270.f}, {0, 0, 0, 0}},
        {"x4w", {0.f, 90.f, 180.f, 270.f}, {2, 2, 2, 2}},
        {"x4mix", {0.f, 90.f, 180.f, 270.f}, {2, 0, 2, 0}},
        {"t3n", {0.f, 90.f, 270.f}, {0, 0, 0}},
        {"t3wn", {0.f, 90.f, 270.f}, {0, 2, 2}},
        {"y3", {0.f, 120.f, 240.f}, {0, 1, 0}},
        {"skew4", {10.f, 80.f, 190.f, 250.f}, {1, 0, 1, 0}},
        {"star5", {0.f, 72.f, 144.f, 216.f, 288.f}, {0, 0, 0, 0, 0}},
        {"plaza5", {0.f, 60.f, 150.f, 205.f, 290.f}, {2, 0, 1, 0, 2}},
        {"star6", {0.f, 60.f, 120.f, 180.f, 240.f, 300.f}, {0, 0, 0, 0, 0, 0}},
        {"acute3", {0.f, 40.f, 180.f}, {0, 0, 1}},
        {"x4far", {0.f, 95.f, 180.f, 265.f}, {1, 1, 1, 1}},
    };
    const char* setups[5] = {"zebra", "raised", "bike", "lights", "ring"};
    const float half_w[3] = {5.25f, 7.75f, 10.f};
    int fails = 0, idx = 0;
    std::vector<std::string> failed;
    for (std::size_t li = 0; li < lays.size(); ++li) {
        const auto& L = lays[li];
        const std::size_t n = L.ang.size();
        // the mouths far enough out that neighbouring roads (with their sidewalks) keep apart
        float d = 0.f;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t j = (i + 1) % n;
            float g = L.ang[j] - L.ang[i];
            while (g <= 0.f) g += 360.f;
            const float need = (half_w[L.w[i]] + half_w[L.w[j]] + 2.f) / (2.f * std::sin(0.5f * g * 3.14159265f / 180.f));
            d = (std::max)(d, need);
        }
        d = (std::max)(d, 10.f);
        if (std::string(L.name) == "x4far") d += 10.f;
        for (int su = 0; su < 5; ++su) {
            ++idx;
            const bool ring = su == 4;
            float dd = d;
            editor::JunctionParams prm{};
            prm.crossings = true;
            if (ring) {
                const int maxw = *std::max_element(L.w.begin(), L.w.end());
                prm.kind = 1;
                prm.ring_lanes = maxw == 2 ? 2 : 1;
                prm.ring_width = prm.ring_lanes == 2 ? 9.f : 7.f;
                prm.ring_radius = (std::max)(12.f, 0.5f * d + 4.f);
                if (n >= 5) prm.ring_radius += 4.f;
                dd = (std::max)(d, prm.ring_radius + 8.f);
            }
            std::vector<map::SplineInst> sps;
            for (std::size_t i = 0; i < n; ++i) {
                const auto& sli = L.w[i] == 0 ? narrow : L.w[i] == 1 ? mid : wide;
                const float a = L.ang[i] * 3.14159265f / 180.f;
                const float dx = std::sin(a), dy = std::cos(a);
                const std::int32_t id = static_cast<std::int32_t>(100 * idx + static_cast<int>(i) + 1);
                const bool reversed = (i + li) % 3 == 1; // a road that ends at the junction
                const bool mirror = (i + li) % 4 == 3;
                const float len = 40.f;
                if (!reversed) {
                    sps.push_back(road(sli, dx * dd, dy * dd, L.ang[i], len, mirror, id));
                } else {
                    float h = L.ang[i] + 180.f;
                    if (h >= 360.f) h -= 360.f;
                    sps.push_back(road(sli, dx * (dd + len), dy * (dd + len), h, len, mirror, id));
                }
            }
            if (su == 1) {
                prm.yellow_kerbs = true;
                prm.raised_crossings = true;
                prm.lane_arrows = true;
                prm.yellow_box = true;
            } else if (su == 2) {
                prm.island_style = 2;
                prm.yellow_kerbs = true;
                for (const auto& sp : sps)
                    for (int k = 0; k < 4; ++k) {
                        editor::JunctionLaneOpt o;
                        o.spline_id = sp.id;
                        o.sli_path = k;
                        o.bike = k == 1;
                        prm.lane_opts.push_back(o);
                    }
            } else if (su == 3) {
                prm.signals.enabled = true;
                prm.signals.poles = true;
            }
            char name[96];
            std::snprintf(name, sizeof name, "s%02d_%s_%s", idx, L.name, setups[su]);
            const int f = check(name, sps, root, prm, out);
            fails += f;
            if (f) failed.push_back(name);
        }
    }
    std::printf("60 junctions: %d failed\n", static_cast<int>(failed.size()));
    for (const auto& s : failed) std::printf("  failed: %s\n", s.c_str());
    return fails;
}

// Junctions like the reference photos: roads far apart (room for slip lanes and their islands), wide avenues,
// zebras over raised tables, bike crossings beside the zebras, yellow kerbs, a yellow box, signals.
int scenarios_photos(const std::filesystem::path& root, const std::filesystem::path& out) {
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    const auto narrow = ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto wide = ss / "RQ_20_4_spur_15m_Sidewalk.sli";
    const auto mid = ss / "RQ_15,5_2spur_11,5m_Sidewalk.sli";
    struct Photo {
        const char* name;
        std::vector<float> ang;
        std::vector<int> w; // 0 narrow, 1 mid, 2 wide
        float extra;        // metres further out than the roads need (far apart)
        int setup;          // 0 slip + raised islands, 1 + bike, 2 + raised zebras + box + lights, 3 painted, 4 turn pockets
    };
    const std::vector<Photo> ph = {
        {"x4mid_slip", {0.f, 90.f, 180.f, 270.f}, {1, 1, 1, 1}, 14.f, 0},
        {"x4wide_slip", {0.f, 90.f, 180.f, 270.f}, {2, 2, 2, 2}, 12.f, 0},
        {"x4wide_bike", {0.f, 90.f, 180.f, 270.f}, {2, 2, 2, 2}, 12.f, 1},
        {"x4wide_box", {0.f, 90.f, 180.f, 270.f}, {2, 2, 2, 2}, 10.f, 2},
        {"t3wide_slip", {0.f, 90.f, 270.f}, {2, 2, 2}, 12.f, 0},
        {"skew_slip", {8.f, 84.f, 188.f, 262.f}, {2, 1, 2, 1}, 12.f, 0},
        {"y3_slip", {0.f, 120.f, 240.f}, {2, 2, 2}, 10.f, 3},
        {"mix_bike", {0.f, 90.f, 180.f, 270.f}, {2, 1, 2, 1}, 12.f, 1},
        {"x4wide_pocket", {0.f, 90.f, 180.f, 270.f}, {2, 2, 2, 2}, 16.f, 4},
    };
    const float half_w[3] = {5.25f, 7.75f, 10.f};
    int fails = 0, idx = 0;
    std::vector<std::string> failed;
    for (const auto& P : ph) {
        ++idx;
        const std::size_t n = P.ang.size();
        float d = 10.f;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t j = (i + 1) % n;
            float g = P.ang[j] - P.ang[i];
            while (g <= 0.f) g += 360.f;
            d = (std::max)(d, (half_w[P.w[i]] + half_w[P.w[j]] + 2.f) / (2.f * std::sin(0.5f * g * 3.14159265f / 180.f)));
        }
        d += P.extra;
        editor::JunctionParams prm{};
        prm.crossings = true;
        prm.slip_lanes = true;
        prm.refuges = true;
        prm.turn_islands = true;
        prm.yellow_kerbs = true;
        prm.island_style = P.setup == 3 ? 2 : P.setup == 0 ? 1 : 0; // ("add details": raised)
        prm.island_frames = P.setup == 0;
        prm.turn_guides = P.setup != 3;
        prm.edge_lines = P.setup != 3;
        prm.bike_red = idx == 8;
        prm.lane_arrows = true;
        prm.centre_yellow = (idx % 2) == 1;
        prm.grass = (idx % 3) == 0;
        prm.zebra_islands = P.setup == 0;
        prm.corner_zigzag = idx == 2 || idx == 6;
        prm.edge_yellow = idx == 6;
        std::vector<map::SplineInst> sps;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& sli = P.w[i] == 0 ? narrow : P.w[i] == 1 ? mid : wide;
            const float a = P.ang[i] * 3.14159265f / 180.f;
            const float dx = std::sin(a), dy = std::cos(a);
            const std::int32_t id = static_cast<std::int32_t>(9000 + 10 * idx + static_cast<int>(i) + 1);
            const bool reversed = (i + static_cast<std::size_t>(idx)) % 3 == 1;
            const float len = 40.f;
            if (!reversed) sps.push_back(road(sli, dx * d, dy * d, P.ang[i], len, false, id));
            else {
                float h = P.ang[i] + 180.f;
                if (h >= 360.f) h -= 360.f;
                sps.push_back(road(sli, dx * (d + len), dy * (d + len), h, len, false, id));
            }
        }
        if (P.setup == 4)
            for (const auto& sp : sps) { // (an extra lane to turn across on every road: 2 + 2 -> 1 out + 3 in)
                editor::JunctionArmOpt o{sp.id};
                o.pocket = 1;
                prm.arm_opts.push_back(o);
            }
        if (P.setup == 1)
            for (const auto& sp : sps)
                for (int k = 0; k < 4; ++k) {
                    editor::JunctionLaneOpt o;
                    o.spline_id = sp.id;
                    o.sli_path = k;
                    o.bike = k == 1;
                    prm.lane_opts.push_back(o);
                }
        if (P.setup == 2) {
            prm.raised_crossings = true;
            prm.yellow_box = true;
            prm.lane_arrows = true;
            prm.signals.enabled = true;
            prm.signals.poles = true;
        }
        if (P.setup == 0) prm.raised_crossings = (idx % 2) == 0;
        char name[96];
        std::snprintf(name, sizeof name, "p%02d_%s", idx, P.name);
        const int f = check(name, sps, root, prm, out);
        fails += f;
        if (f) failed.push_back(name);
    }
    std::printf("photo junctions: %d failed\n", static_cast<int>(failed.size()));
    for (const auto& s : failed) std::printf("  failed: %s\n", s.c_str());
    return fails;
}

// Every distinct hand-made crossing of a stock map (Berlin-Spandau): a .sco whose car paths meet the lanes of 3 or
// more splines, each .sco once - those splines through our generator (crossing; a roundabout too where asked), with
// all the details on, through check() and its strict extras.

// The piece s0..s1 of a spline as a spline of its own (what cutting it there in the editor gives): same arc,
// its grade and cant where the piece starts and ends.
map::SplineInst spline_piece(const map::SplineInst& s, float s0, float s1, std::int32_t id) {
    map::SplineInst p = s;
    const auto e0 = spline::evaluate_spline(s, s0);
    p.id = id;
    p.position.x = e0.x;
    p.position.y = e0.y;
    p.position.z = e0.z;
    p.heading_deg = e0.heading_rad * 57.2957795f;
    p.length = s1 - s0;
    auto grade_at = [&](float a) {
        const float d = 0.25f;
        const float a0 = (std::max)(0.f, a - d), a1 = (std::min)(s.length, a + d);
        return (spline::evaluate_spline(s, a1).z - spline::evaluate_spline(s, a0).z) / (std::max)(1e-3f, a1 - a0) * 100.f;
    };
    p.use_delta_height = false;
    p.start_grad = grade_at(s0);
    p.end_grad = grade_at(s1);
    const float L = (std::max)(1e-3f, s.length);
    p.cant_start = s.cant_start + (s.cant_end - s.cant_start) * (s0 / L);
    p.cant_end = s.cant_start + (s.cant_end - s.cant_start) * (s1 / L);
    p.skew_start = s0 > 1e-3f ? 0.f : s.skew_start;
    p.skew_end = s1 < s.length - 1e-3f ? 0.f : s.skew_end;
    p.local_length = 0.f;
    return p;
}

// The map's own junction as it is, drawn like the generated one (same frame, centred on its centre): the drawn
// roads' profiles as strips, every lane's path, the objects' meshes (a hand-made crossing .sco) and their paths.
struct OrigObj {
    std::filesystem::path sco;
    float x, y, h_deg; // in the splines' frame
};
void write_orig_dump(const std::filesystem::path& out_dir, const std::string& name, const std::vector<map::SplineInst>& sps,
                     const std::vector<OrigObj>& objs, float cx, float cy, float radius) {
    std::filesystem::create_directories(out_dir);
    FILE* f = std::fopen((out_dir / (name + "_dump.txt")).string().c_str(), "w");
    if (!f) return;
    std::fprintf(f, "K 0 -\n");
    auto in_r = [&](float x, float y) { return std::hypot(x - cx, y - cy) < radius; };
    auto tri = [&](float ax, float ay, float az, float bx, float by, float bz, float qx, float qy, float qz) {
        if (!in_r((ax + bx + qx) / 3.f, (ay + by + qy) / 3.f)) return;
        std::fprintf(f, "U 0 %.3f %.3f 0 %.3f %.3f 0 %.3f %.3f 0 %.3f %.3f\n", ax - cx, ay - cy, bx - cx, by - cy, qx - cx, qy - cy, az,
                     (az + bz + qz) / 3.f);
    };
    for (const auto& s : sps) {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def || s.length < 0.05f) continue;
        const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
        if (!in_r(e0.x, e0.y) && !in_r(e1.x, e1.y) && std::hypot(0.5f * (e0.x + e1.x) - cx, 0.5f * (e0.y + e1.y) - cy) > radius) continue;
        const int ns = (std::max)(2, static_cast<int>(s.length / 1.5f));
        if (!def->only_editor)
            for (const auto& prof : def->profiles)
                for (std::size_t j = 0; j + 1 < prof.size(); ++j)
                    for (int k = 0; k < ns; ++k) {
                        const float a0 = s.length * static_cast<float>(k) / static_cast<float>(ns);
                        const float a1 = s.length * static_cast<float>(k + 1) / static_cast<float>(ns);
                        const auto p00 = spline::evaluate_spline(s, a0, prof[j].x, prof[j].z);
                        const auto p01 = spline::evaluate_spline(s, a0, prof[j + 1].x, prof[j + 1].z);
                        const auto p10 = spline::evaluate_spline(s, a1, prof[j].x, prof[j].z);
                        const auto p11 = spline::evaluate_spline(s, a1, prof[j + 1].x, prof[j + 1].z);
                        tri(p00.x, p00.y, p00.z, p01.x, p01.y, p01.z, p11.x, p11.y, p11.z);
                        tri(p00.x, p00.y, p00.z, p11.x, p11.y, p11.z, p10.x, p10.y, p10.z);
                    }
        for (const auto& pa : def->paths) {
            std::fprintf(f, "P %d 0", pa.typ == 0 ? 0 : 1);
            bool any = false;
            for (int k = 0; k <= ns; ++k) {
                const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / static_cast<float>(ns), pa.lateral, pa.height);
                if (!in_r(e.x, e.y)) continue;
                std::fprintf(f, " %.3f %.3f", e.x - cx, e.y - cy);
                any = true;
            }
            if (!any) std::fprintf(f, " %.3f %.3f", 1e4f, 1e4f);
            std::fprintf(f, "\n");
        }
    }
    for (const auto& o : objs) {
        const auto* sc = sco::load_sco(o.sco);
        if (!sc) continue;
        const float h = o.h_deg * 3.14159265f / 180.f, ch = std::cos(h), sh = std::sin(h);
        auto W = [&](float lx, float ly, float& wx, float& wy) {
            wx = o.x + lx * ch + ly * sh;
            wy = o.y - lx * sh + ly * ch;
        };
        for (const auto& m : sc->meshes) {
            auto mf = m.mesh_file;
            if (!mf.is_absolute()) mf = o.sco.parent_path() / "model" / mf;
            std::vector<std::array<float, 3>> vs;
            std::vector<std::uint32_t> ix;
            if (m.is_o3d) {
                if (const auto b = omsi::sco::load_crossing_height_base(mf)) {
                    vs = b->vertices;
                    ix = b->triangle_indices;
                }
            } else if (const auto xf = omsi::xfile::load_x_file(mf)) {
                for (const auto& pt : xf->parts) {
                    const auto base = static_cast<std::uint32_t>(vs.size());
                    for (const auto& v : pt.vertices) vs.push_back({v.position[0], v.position[1], v.position[2]});
                    for (const auto i : pt.indices) ix.push_back(base + i);
                }
            }
            if (vs.empty() || ix.size() < 3) continue;
            // (the up axis: the flattest one of y / z - DirectX meshes stand y up)
            float lo1 = 1e9f, hi1 = -1e9f, lo2 = 1e9f, hi2 = -1e9f;
            for (const auto& v : vs) {
                lo1 = (std::min)(lo1, v[1]);
                hi1 = (std::max)(hi1, v[1]);
                lo2 = (std::min)(lo2, v[2]);
                hi2 = (std::max)(hi2, v[2]);
            }
            const bool y_up = (hi1 - lo1) < (hi2 - lo2);
            for (std::size_t k = 0; k + 2 < ix.size(); k += 3) {
                float P[3][3];
                for (int c = 0; c < 3; ++c) {
                    const auto& v = vs[ix[k + static_cast<std::size_t>(c)]];
                    const float lx = v[0], ly = y_up ? v[2] : v[1], lz = y_up ? v[1] : v[2];
                    W(lx, ly, P[c][0], P[c][1]);
                    P[c][2] = lz;
                }
                tri(P[0][0], P[0][1], P[0][2], P[1][0], P[1][1], P[1][2], P[2][0], P[2][1], P[2][2]);
            }
        }
        for (const auto& pth : sc->paths) {
            sco::ScoPath sp = pth;
            const auto mi = sco::sco_path_to_spline_inst(sp);
            std::fprintf(f, "P %d 0", pth.type == 0 ? 0 : 1);
            for (int k = 0; k <= 12; ++k) {
                const auto e = spline::evaluate_spline(mi, pth.length * static_cast<float>(k) / 12.f);
                float wx = 0.f, wy = 0.f;
                W(e.x, e.y, wx, wy);
                std::fprintf(f, " %.3f %.3f", wx - cx, wy - cy);
            }
            std::fprintf(f, "\n");
        }
    }
    std::fclose(f);
}

// Junctions found by their traffic lights: maps whose crossings are no object but invisible lane splines and drawn
// roads without paths (London's Pimlico, Buenos Aires' capital). The lights standing within 30 m of each other make
// one junction; every spline with an end within 35 m of its middle that runs away from it is one of its roads
// (lane splines, drawn roads: the generator joins the ones that make one road).
int signal_cases(const std::filesystem::path& root, const std::filesystem::path& out, const char* mapname) {
    const auto dir = root / "maps" / mapname;
    if (!std::filesystem::exists(dir)) return 0;
    const int max_cases = std::getenv("JMAX") ? std::atoi(std::getenv("JMAX")) : 40;
    const char* only = std::getenv("JCASE");
    g_slope_checks = true;
    g_bend_max = 30.f;
    std::vector<map::SplineInst> world;
    struct Light {
        double x, y;
        std::int32_t id, parent; // (heads of one junction hang on one controller: [varparent])
    };
    // each .sco looked at once: 1 a traffic light, 2 a road-like object with a mesh (for the original's picture)
    std::unordered_map<std::string, int> kind_of;
    std::vector<Light> lights;
    struct WObj {
        std::filesystem::path sco;
        double x, y;
        float h;
    };
    std::vector<WObj> wobjs; // (objects with meshes and paths, or roads: for the original's picture)
    std::set<std::tuple<std::int32_t, long long, long long>> seen_spl;
    int ntiles = 0;
    for (const auto& ent : std::filesystem::directory_iterator(dir)) {
        const auto fn = ent.path().filename().string();
        int tx = 0, ty = 0;
        if (fn.rfind("tile_", 0) != 0 || ent.path().extension() != ".map") continue;
        if (std::sscanf(fn.c_str(), "tile_%d_%d.map", &tx, &ty) != 2) continue;
        const auto td = map::load_map_tile(ent.path(), root);
        if (!td) continue;
        ++ntiles;
        const double ox = 300.0 * tx, oy = 300.0 * ty;
        for (auto s : td->splines) {
            s.position.x = static_cast<float>(s.position.x + ox); // (re-based below, near each junction)
            s.position.y = static_cast<float>(s.position.y + oy);
            // (a spline crossing a tile edge is listed by both tiles: one copy)
            const auto key = std::make_tuple(s.id, static_cast<long long>(std::lround(s.position.x * 4.0)),
                                             static_cast<long long>(std::lround(s.position.y * 4.0)));
            if (!seen_spl.insert(key).second) continue;
            world.push_back(std::move(s));
        }
        for (const auto& o : td->objects) {
            const std::string key = o.sco_path.string();
            auto it = kind_of.find(key);
            if (it == kind_of.end()) {
                int k = 0;
                if (const auto* sc = sco::load_sco(o.sco_path)) {
                    std::string low = o.sco_path.filename().string();
                    for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    const bool light = sc->special == sco::ScoSpecial::TrafficLight || sc->traffic_lights_group.has_value() ||
                                       low.find("ampel") != std::string::npos || low.find("semaf") != std::string::npos ||
                                       low.find("trafficlight") != std::string::npos || low.find("traffic_light") != std::string::npos ||
                                       low.find("traffic light") != std::string::npos;
                    const bool roadish = !sc->paths.empty() || low.find("road") != std::string::npos || low.find("street") != std::string::npos ||
                                         low.find("kreuz") != std::string::npos || low.find("junction") != std::string::npos ||
                                         low.find("cross") != std::string::npos || low.find("asph") != std::string::npos ||
                                         low.find("strasse") != std::string::npos || low.find("calle") != std::string::npos;
                    k = (light ? 1 : 0) | (roadish && !sc->meshes.empty() ? 2 : 0);
                }
                it = kind_of.emplace(key, k).first;
            }
            if (it->second & 1) lights.push_back({o.position.x + ox, o.position.y + oy, o.id, o.varparent_id});
            if (it->second & 2) wobjs.push_back({o.sco_path, o.position.x + ox, o.position.y + oy, o.rotation_deg.x});
        }
    }
    // the lights in groups: within 30 m of each other (single link)
    const std::size_t nl = lights.size();
    std::vector<int> grp(nl);
    for (std::size_t i = 0; i < nl; ++i) grp[i] = static_cast<int>(i);
    std::function<int(int)> rootf = [&](int x) { return grp[static_cast<std::size_t>(x)] == x ? x : grp[static_cast<std::size_t>(x)] = rootf(grp[static_cast<std::size_t>(x)]); };
    for (std::size_t i = 0; i < nl; ++i)
        for (std::size_t j = i + 1; j < nl; ++j) {
            // (one controller's heads - [varparent] - or a head on another light: one junction, wherever they stand)
            const bool kin = (lights[i].parent != 0 && (lights[i].parent == lights[j].parent || lights[i].parent == lights[j].id)) ||
                             (lights[j].parent != 0 && lights[j].parent == lights[i].id);
            if (kin || std::hypot(lights[i].x - lights[j].x, lights[i].y - lights[j].y) < 30.0) {
                const int a = rootf(static_cast<int>(i)), b = rootf(static_cast<int>(j));
                if (a != b) grp[static_cast<std::size_t>((std::max)(a, b))] = (std::min)(a, b);
            }
        }
    std::map<int, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < nl; ++i) groups[rootf(static_cast<int>(i))].push_back(i);
    // a group spanning two corners (lights of the next junction within 30 m): split round its two farthest lights
    // until each is one junction's (22 m across at most)
    std::map<int, std::vector<std::size_t>> clusters;
    int next_key = 0;
    std::function<void(const std::vector<std::size_t>&, int)> split = [&](const std::vector<std::size_t>& m, int depth) {
        std::size_t ia = m.front(), ib = m.front();
        double far = 0.0;
        for (const auto i : m)
            for (const auto j : m) {
                const double d = std::hypot(lights[i].x - lights[j].x, lights[i].y - lights[j].y);
                if (d > far) {
                    far = d;
                    ia = i;
                    ib = j;
                }
            }
        if (far <= 44.0 || depth >= 3 || m.size() < 4) {
            clusters[next_key++] = m;
            return;
        }
        std::vector<std::size_t> a, b;
        for (const auto i : m)
            (std::hypot(lights[i].x - lights[ia].x, lights[i].y - lights[ia].y) <= std::hypot(lights[i].x - lights[ib].x, lights[i].y - lights[ib].y) ? a : b)
                .push_back(i);
        split(a, depth + 1);
        split(b, depth + 1);
    };
    for (const auto& [k, m] : groups) split(m, 0);
    std::printf("map %s: %d tiles, %zu splines, %zu traffic lights in %zu groups\n", mapname, ntiles, world.size(), nl, clusters.size());
    int fails = 0, idx = 0;
    std::vector<std::string> failed;
    std::vector<std::pair<double, double>> done_centres;
    for (const auto& [rid, mem] : clusters) {
        if (idx >= max_cases) break;
        double mx = 0.0, my = 0.0;
        for (const auto i : mem) {
            mx += lights[i].x;
            my += lights[i].y;
        }
        mx /= static_cast<double>(mem.size());
        my /= static_cast<double>(mem.size());
        double spread = 0.0;
        for (const auto i : mem) spread = (std::max)(spread, std::hypot(lights[i].x - mx, lights[i].y - my));
        if (spread > 45.0) continue; // (a chain of junctions: no single one)
        bool dup = false;
        for (const auto& c : done_centres) dup |= std::hypot(c.first - mx, c.second - my) < 20.0;
        if (dup) continue;
        // its frame: the tile it lies in (metres from that tile's corner: floats keep their precision)
        const double bx = 300.0 * std::floor(mx / 300.0), by = 300.0 * std::floor(my / 300.0);
        const float cx = static_cast<float>(mx - bx), cy = static_cast<float>(my - by);
        const float R = 35.f;
        std::vector<map::SplineInst> sps, near_all;
        for (const auto& w : world) {
            if (std::hypot(w.position.x - mx, w.position.y - my) > 600.0) continue;
            map::SplineInst s = w;
            s.position.x = static_cast<float>(w.position.x - bx);
            s.position.y = static_cast<float>(w.position.y - by);
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def || s.length < 0.5f) continue;
            const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
            const float d0 = std::hypot(e0.x - cx, e0.y - cy), d1 = std::hypot(e1.x - cx, e1.y - cy);
            const float dn = (std::min)(d0, d1), df = (std::max)(d0, d1);
            if (std::getenv("JSIGDBG") && dn < R + 15.f)
                std::printf("  cand %d %s L %.1f near %.1f far %.1f paths %zu car %d prof %zu onlyed %d\n", s.id, s.sli_path.filename().string().c_str(),
                            s.length, dn, df, def->paths.size(),
                            static_cast<int>(std::count_if(def->paths.begin(), def->paths.end(), [](const spline::SliPath& pa) { return pa.typ == 0; })),
                            def->profiles.size(), def->only_editor ? 1 : 0);
            if (dn < R + 20.f || std::hypot(0.5f * (e0.x + e1.x) - cx, 0.5f * (e0.y + e1.y) - cy) < R + 20.f) near_all.push_back(s);
            {
                // a road passing through the junction (nearer the middle somewhere along it than at its ends - a lane
                // spline running from one mouth across to the far side, a road not cut there): cut 9 m either side of
                // where it passes nearest - what the editor's cut gives - the pieces running out are its roads
                float best = 1e9f, sc = 0.f;
                for (float a = 0.f; a <= s.length; a += 0.5f) {
                    const auto q = spline::evaluate_spline(s, a);
                    const float dd = std::hypot(q.x - cx, q.y - cy);
                    if (dd < best) {
                        best = dd;
                        sc = a;
                    }
                }
                const bool cars = std::any_of(def->paths.begin(), def->paths.end(), [](const spline::SliPath& pa) { return pa.typ == 0; });
                if (cars && best < 12.f && best < dn - 4.f) {
                    if (sc - 9.f > 4.f) sps.push_back(spline_piece(s, 0.f, sc - 9.f, s.id));
                    if (s.length - (sc + 9.f) > 4.f) sps.push_back(spline_piece(s, sc + 9.f, s.length, s.id + 50000000));
                    continue;
                }
            }
            if (dn > R) continue;
            // (a lane spline without a mesh starting in the middle of the junction: one of its own lanes, no road)
            if (dn < 5.f && (def->profiles.empty() || def->only_editor)) continue;
            if (df < dn + 8.f) continue; // (a piece inside the junction: a turn of its own)
            const bool cars = std::any_of(def->paths.begin(), def->paths.end(), [](const spline::SliPath& pa) { return pa.typ == 0; });
            const bool drawn = !def->profiles.empty() && !def->only_editor;
            if (!cars && !drawn) continue; // (a footway only)
            // (it runs away from the junction from its near end)
            const bool st = d0 <= d1;
            const auto in = spline::evaluate_spline(s, st ? (std::min)(3.f, s.length) : (std::max)(0.f, s.length - 3.f));
            const auto& ne = st ? e0 : e1;
            if ((in.x - ne.x) * (ne.x - cx) + (in.y - ne.y) * (ne.y - cy) < 0.f && dn > 6.f) continue;
            sps.push_back(s);
        }
        {
            // a road made of short pieces end to end (10 m splines): only the piece at the junction - a piece whose
            // near end is another one's far end lies further out on the same road
            std::vector<std::array<float, 4>> ne(sps.size()); // near x, y, far x, y
            for (std::size_t i = 0; i < sps.size(); ++i) {
                const auto e0 = spline::evaluate_spline(sps[i], 0.f), e1 = spline::evaluate_spline(sps[i], sps[i].length);
                const bool st = std::hypot(e0.x - cx, e0.y - cy) <= std::hypot(e1.x - cx, e1.y - cy);
                ne[i] = st ? std::array<float, 4>{e0.x, e0.y, e1.x, e1.y} : std::array<float, 4>{e1.x, e1.y, e0.x, e0.y};
            }
            std::vector<map::SplineInst> keep;
            for (std::size_t i = 0; i < sps.size(); ++i) {
                bool outer = false;
                for (std::size_t j = 0; j < sps.size() && !outer; ++j)
                    outer = j != i && std::hypot(ne[i][0] - ne[j][2], ne[i][1] - ne[j][3]) < 1.f;
                if (!outer) keep.push_back(sps[i]);
            }
            sps.swap(keep);
        }
        if (const char* flt = std::getenv("JSIGFILTER")) {
            // (only the junctions of one road: a spline of it among the roads, by its .sli's name)
            std::string want = flt;
            for (auto& c : want) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            bool has = false;
            for (const auto& s : sps) {
                std::string nm = s.sli_path.filename().string();
                for (auto& c : nm) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                has |= nm.find(want) != std::string::npos;
            }
            if (!has) continue;
        }
        if (sps.size() < 3) continue;
        {
            // at least three ways out (a light at a zebra halfway along a straight road: no junction)
            std::vector<float> angs;
            for (const auto& s : sps) {
                // (roads only: a curb, a footway or a drawn strip beside a road is no way out)
                const auto dd0 = spline::load_sli_shared(s.sli_path);
                if (!dd0 || std::none_of(dd0->paths.begin(), dd0->paths.end(), [](const spline::SliPath& pa) { return pa.typ == 0; }))
                    continue;
                const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                const bool st = std::hypot(e0.x - cx, e0.y - cy) <= std::hypot(e1.x - cx, e1.y - cy);
                const auto& ne = st ? e0 : e1;
                const auto& fe = st ? e1 : e0;
                const float a = std::atan2(fe.y - ne.y, fe.x - ne.x);
                bool same = false;
                for (const float b : angs) {
                    float dd = std::fabs(a - b);
                    if (dd > 3.14159265f) dd = 6.2831853f - dd;
                    same |= dd < 0.45f;
                }
                if (!same) angs.push_back(a);
            }
            if (angs.size() < 3) continue;
            if (angs.size() > 8) continue; // (an interchange: many ramps and roads, no single junction)
            // (roads meeting more than 6 m apart in height: ramps and bridges of an interchange, not one junction)
            float zlo = 1e9f, zhi = -1e9f;
            for (const auto& s : sps) {
                const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                const auto& ne = std::hypot(e0.x - cx, e0.y - cy) <= std::hypot(e1.x - cx, e1.y - cy) ? e0 : e1;
                zlo = (std::min)(zlo, ne.z);
                zhi = (std::max)(zhi, ne.z);
            }
            if (zhi - zlo > 6.f) continue;
        }
        done_centres.push_back({mx, my});
        ++idx;
        std::string base = "t" + std::string(idx < 10 ? "0" : "") + std::to_string(idx) + "_" + std::to_string(static_cast<int>(bx / 300.0)) + "_" +
                           std::to_string(static_cast<int>(by / 300.0)) + "_" + std::to_string(static_cast<int>(cx)) + "_" + std::to_string(static_cast<int>(cy));
        for (auto& c : base)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') c = '_';
        if (only && base.find(only) == std::string::npos) continue;
        std::printf("signal case %s: %zu lights, %zu splines\n", base.c_str(), mem.size(), sps.size());
        editor::JunctionParams prm{};
        prm.crossings = true;
        prm.slip_lanes = true;
        prm.island_style = 1;
        prm.island_frames = true;
        prm.lane_arrows = true;
        prm.turn_guides = true;
        prm.edge_lines = true;
        prm.yellow_kerbs = true;
        prm.zebra_islands = true;
        prm.signals.enabled = true;
        prm.bus_paint = true;
        if (const char* pk = std::getenv("JPOCKET")) // (an extra lane in on every road: 1 turn pockets, 2 metrobus exits)
            for (const auto& s : sps) {
                editor::JunctionArmOpt o{s.id};
                o.pocket = std::atoi(pk);
                prm.arm_opts.push_back(o);
            }
        const int f = check(base.c_str(), sps, root, prm, out);
        fails += f;
        if (f) failed.push_back(base);
        std::vector<OrigObj> oo;
        for (const auto& w : wobjs)
            if (std::hypot(w.x - mx, w.y - my) < 80.0) oo.push_back({w.sco, static_cast<float>(w.x - bx), static_cast<float>(w.y - by), w.h});
        write_orig_dump(out, base + "_orig", near_all, oo, g_last_ok ? g_last_cx : cx, g_last_ok ? g_last_cy : cy, 45.f);
    }
    g_slope_checks = false;
    g_bend_max = 8.f;
    std::printf("map %s junctions: %d, failed %d\n", mapname, idx, static_cast<int>(failed.size()));
    for (const auto& s : failed) std::printf("  failed: %s\n", s.c_str());
    return fails;
}

int map_cases(const std::filesystem::path& root, const std::filesystem::path& out, const char* mapname) {
    const auto dir = root / "maps" / mapname;
    if (!std::filesystem::exists(dir)) return 0;
    std::vector<std::filesystem::path> tiles;
    for (const auto& ent : std::filesystem::directory_iterator(dir)) {
        const auto fn = ent.path().filename().string();
        if (fn.rfind("tile_", 0) == 0 && ent.path().extension() == ".map") tiles.push_back(ent.path());
    }
    std::sort(tiles.begin(), tiles.end());
    const int max_cases = std::getenv("JMAX") ? std::atoi(std::getenv("JMAX")) : 40;
    const std::size_t min_roads = std::getenv("JMIN") ? static_cast<std::size_t>(std::atoi(std::getenv("JMIN"))) : 3;
    const char* only = std::getenv("JCASE");
    // (how near a crossing object's path must end to a road's lane: some maps leave a gap of a few metres)
    const float touch_tol = std::getenv("JTOL") ? static_cast<float>(std::atof(std::getenv("JTOL"))) : 0.35f;
    std::set<std::string> seen;
    int fails = 0, idx = 0;
    std::vector<std::string> failed;
    g_slope_checks = true; // (paths on the plate: never under it, never floating)
    g_bend_max = 30.f;
    // the splines of every tile (a junction at a tile's edge meets roads of the tile beside it: 300 m apart)
    std::map<std::pair<int, int>, std::vector<map::SplineInst>> spl_cache;
    auto tile_xy = [](const std::filesystem::path& tp, int& x, int& y) {
        return std::sscanf(tp.filename().string().c_str(), "tile_%d_%d.map", &x, &y) == 2;
    };
    auto splines_of = [&](int x, int y) -> const std::vector<map::SplineInst>& {
        const auto key = std::make_pair(x, y);
        auto it = spl_cache.find(key);
        if (it != spl_cache.end()) return it->second;
        std::vector<map::SplineInst> v;
        const auto tp = dir / ("tile_" + std::to_string(x) + "_" + std::to_string(y) + ".map");
        if (std::filesystem::exists(tp))
            if (const auto td = map::load_map_tile(tp, root)) v = td->splines;
        return spl_cache.emplace(key, std::move(v)).first->second;
    };
    for (const auto& tp : tiles) {
        if (idx >= max_cases) break;
        int tx = 0, ty = 0;
        if (!tile_xy(tp, tx, ty)) continue;
        const auto td = map::load_map_tile(tp, root);
        if (!td) continue;
        bool any_paths = false; // (a tile without a crossing object: nothing to do)
        for (const auto& o : td->objects)
            if (const auto* sc = sco::load_sco(o.sco_path); sc && !sc->paths.empty() && !seen.count(o.sco_path.stem().string())) {
                any_paths = true;
                break;
            }
        if (!any_paths) continue;
        spl_cache[{tx, ty}] = td->splines;
        // the splines of this tile and the ones around it, in this tile's coordinates
        std::vector<map::SplineInst> pool;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                for (auto sp : splines_of(tx + dx, ty + dy)) {
                    sp.position.x += 300.f * static_cast<float>(dx);
                    sp.position.y += 300.f * static_cast<float>(dy);
                    // (a spline crossing a tile edge is listed by both tiles: one copy)
                    bool dup = false;
                    for (const auto& q : pool)
                        if (q.id == sp.id && std::fabs(q.position.x - sp.position.x) < 0.3f && std::fabs(q.position.y - sp.position.y) < 0.3f) {
                            dup = true;
                            break;
                        }
                    if (!dup) pool.push_back(std::move(sp));
                }
        // each spline end: its car lanes' end points
        struct End {
            float x, y;
            std::size_t si;
        };
        std::vector<End> ends;
        for (std::size_t si = 0; si < pool.size(); ++si) {
            const auto& sp = pool[si];
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || sp.length < 0.5f) continue;
            for (const auto& pth : def->paths) {
                if (pth.typ != 0) continue;
                for (int e = 0; e < 2; ++e) {
                    const auto q = spline::evaluate_spline(sp, e ? sp.length : 0.f, pth.lateral, pth.height);
                    ends.push_back({q.x, q.y, si});
                }
            }
        }
        for (const auto& o : td->objects) {
            if (idx >= max_cases) break;
            const auto* sco = sco::load_sco(o.sco_path);
            if (!sco) continue;
            const std::string stem = o.sco_path.stem().string();
            if (seen.count(stem)) continue;
            const float h = o.rotation_deg.x * 3.14159265f / 180.f;
            const float cx = std::cos(h), sx = std::sin(h);
            std::set<std::size_t> touched;
            std::map<std::size_t, std::array<float, 2>> touch_at; // (where each road is touched)
            float near_best = 1e9f;
            int car_ends = 0;
            for (const auto& p : sco->paths) {
                if (p.type != 0) continue;
                sco::ScoPath spth = p;
                auto m = sco::sco_path_to_spline_inst(spth);
                const auto a = spline::evaluate_spline(m, 0.f), b = spline::evaluate_spline(m, p.length);
                for (int end = 0; end < 2; ++end) {
                    const float lx = end ? b.x : a.x, ly = end ? b.y : a.y;
                    const float wx = o.position.x + lx * cx + ly * sx, wy = o.position.y - lx * sx + ly * cx;
                    ++car_ends;
                    for (const auto& e : ends) {
                        const float dd = std::hypot(e.x - wx, e.y - wy);
                        near_best = (std::min)(near_best, dd);
                        if (dd < touch_tol) {
                            touched.insert(e.si);
                            touch_at[e.si] = {e.x, e.y};
                        }
                    }
                }
            }
            if (std::getenv("JDIAG") && car_ends > 0 && seen.size() < 30 && !seen.count(stem))
                std::printf("diag %s: car path ends %d, nearest lane end %.2f m, roads touched %zu\n", stem.c_str(), car_ends, near_best,
                            touched.size());
            if (touched.size() < min_roads) continue;
            // one junction only: every road touched within 35 m of their middle (a big object spanning several
            // junctions - a station forecourt, an interchange - is no single crossing)
            {
                float mx = 0.f, my = 0.f;
                for (const auto& [si, q] : touch_at) {
                    mx += q[0];
                    my += q[1];
                }
                mx /= static_cast<float>(touch_at.size());
                my /= static_cast<float>(touch_at.size());
                float spread = 0.f;
                for (const auto& [si, q] : touch_at) spread = (std::max)(spread, std::hypot(q[0] - mx, q[1] - my));
                if (spread > 35.f) {
                    seen.insert(stem);
                    continue;
                }
            }
            seen.insert(stem);
            ++idx;
            std::vector<map::SplineInst> sps;
            for (const auto si : touched) sps.push_back(pool[si]);
            if (const char* flt = std::getenv("JSIGFILTER")) {
                // (only the crossings of one road: a spline of it among the ones touched, by its .sli's name)
                std::string want = flt;
                for (auto& c : want) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                std::string ost = stem;
                for (auto& c : ost) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                bool has = ost.find(want) != std::string::npos; // (the crossing object's own name)
                for (const auto& s : sps) {
                    std::string nm = s.sli_path.filename().string();
                    for (auto& c : nm) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    has |= nm.find(want) != std::string::npos;
                }
                if (!has) {
                    --idx; // (not one of them: does not count)
                    continue;
                }
            }
            std::string base = "m" + std::string(idx < 10 ? "0" : "") + std::to_string(idx) + "_" + stem;
            for (auto& c : base)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') c = '_';
            if (only && base.find(only) == std::string::npos) continue;
            std::printf("map case %s: %s tile %s, %zu splines\n", base.c_str(), o.sco_path.filename().string().c_str(),
                        tp.filename().string().c_str(), sps.size());
            editor::JunctionParams prm{};
            prm.crossings = true;
            prm.slip_lanes = true;
            prm.island_style = 1;
            prm.island_frames = true;
            prm.lane_arrows = true;
            prm.turn_guides = true;
            prm.edge_lines = true;
            prm.yellow_kerbs = true;
            prm.zebra_islands = true;
            prm.bus_paint = true;
            if (const char* pk = std::getenv("JPOCKET"))
                for (const auto& s : sps) {
                    editor::JunctionArmOpt o{s.id};
                    o.pocket = std::atoi(pk);
                    prm.arm_opts.push_back(o);
                }
            // a roundabout of the map (by its object's name): made as one
            std::string low = stem;
            for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const bool is_ring = low.find("kreisel") != std::string::npos || low.find("kreisverkehr") != std::string::npos ||
                                 low.find("roundabout") != std::string::npos || low.find("rotary") != std::string::npos ||
                                 low.find("kreis_") != std::string::npos || low.find("kv_") != std::string::npos ||
                                 low.find("rondo") != std::string::npos;
            if (is_ring) {
                prm.kind = 1;
                prm.splitters = true;
                base += "_RING";
            }
            const int f = check(base.c_str(), sps, root, prm, out);
            fails += f;
            if (f) failed.push_back(base);
            {
                std::vector<OrigObj> oo{{o.sco_path, o.position.x, o.position.y, o.rotation_deg.x}};
                float mx = 0.f, my = 0.f;
                for (const auto& [si, q] : touch_at) {
                    mx += q[0];
                    my += q[1];
                }
                mx /= static_cast<float>(touch_at.empty() ? 1 : touch_at.size());
                my /= static_cast<float>(touch_at.empty() ? 1 : touch_at.size());
                write_orig_dump(out, base + "_orig", sps, oo, g_last_ok ? g_last_cx : mx, g_last_ok ? g_last_cy : my, 45.f);
            }
            if (std::getenv("JRING") && !is_ring && sps.size() >= 4) {
                editor::JunctionParams rp = prm;
                rp.kind = 1;
                const int f2 = check((base + "_ring").c_str(), sps, root, rp, out);
                fails += f2;
                if (f2) failed.push_back(base + "_ring");
            }
        }
    }
    g_slope_checks = false;
    g_bend_max = 8.f;
    std::printf("map %s junctions: %d, failed %d\n", mapname, idx, static_cast<int>(failed.size()));
    for (const auto& s : failed) std::printf("  failed: %s\n", s.c_str());
    return fails;
}

// Roads 0..5 m apart in height (a junction on a steep hillside, roads coming down to it): the plate one smooth
// surface, no steps, nothing floating or sunk - as a crossing, a T, a roundabout, with all the details.
int steep_cases(const std::filesystem::path& root, const std::filesystem::path& out) {
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    const auto narrow = ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto wide = ss / "RQ_20_4_spur_15m_Sidewalk.sli";
    const auto mid = ss / "RQ_15,5_2spur_11,5m_Sidewalk.sli";
    auto graded = [](map::SplineInst s, float z, float g) {
        s.position.z = z;
        s.start_grad = s.end_grad = g;
        return s;
    };
    // a road leaving the junction at (x, y) heading h, its mouth at height z, climbing g % away from it
    auto arm = [&](const std::filesystem::path& sli, float d, float hdg, float z, float g, std::int32_t id, bool rev) {
        const float a = hdg * 3.14159265f / 180.f;
        const float dx = std::sin(a), dy = std::cos(a);
        if (!rev) return graded(road(sli, dx * d, dy * d, hdg, 40.f, false, id), z, g);
        float h = hdg + 180.f;
        if (h >= 360.f) h -= 360.f;
        return graded(road(sli, dx * (d + 40.f), dy * (d + 40.f), h, 40.f, false, id), z + g * 0.4f, -g);
    };
    g_slope_checks = true;
    g_bend_max = 30.f; // (roads 5 m apart meeting at one corner: that corner is steep, whatever the surface)
    int fails = 0;
    struct Case {
        const char* name;
        std::vector<float> ang, z, g;
        std::vector<int> w;
        float d;
        int kind;
    };
    const std::vector<Case> cs = {
        {"st_x4_5m", {0.f, 90.f, 180.f, 270.f}, {0.f, 2.5f, 5.f, 2.5f}, {-6.f, 0.f, 6.f, 0.f}, {1, 0, 1, 0}, 20.f, 0},
        {"st_x4_mix", {0.f, 90.f, 180.f, 270.f}, {0.f, 4.f, 1.f, 5.f}, {-3.f, 5.f, 2.f, 6.f}, {2, 1, 2, 1}, 26.f, 0},
        {"st_t3_4m", {0.f, 90.f, 270.f}, {4.f, 0.f, 1.5f}, {5.f, -6.f, 2.f}, {0, 2, 2}, 22.f, 0},
        {"st_y3_5m", {0.f, 120.f, 240.f}, {5.f, 0.f, 2.f}, {6.f, -4.f, 0.f}, {1, 1, 0}, 20.f, 0},
        {"st_ring_5m", {0.f, 90.f, 180.f, 270.f}, {0.f, 2.5f, 5.f, 2.5f}, {-5.f, 0.f, 5.f, 0.f}, {0, 0, 0, 0}, 30.f, 1},
        {"st_ring_mix", {0.f, 100.f, 200.f, 290.f}, {1.f, 4.f, 0.f, 3.f}, {2.f, 5.f, -3.f, 4.f}, {1, 0, 1, 0}, 32.f, 1},
    };
    const char* only = std::getenv("JCASE");
    int id = 7000;
    for (const auto& c : cs) {
        if (only && std::string(c.name).find(only) == std::string::npos) continue;
        std::vector<map::SplineInst> s;
        for (std::size_t i = 0; i < c.ang.size(); ++i) {
            const auto& sli = c.w[i] == 0 ? narrow : c.w[i] == 1 ? mid : wide;
            s.push_back(arm(sli, c.d, c.ang[i], c.z[i], c.g[i], ++id, i % 2 == 1));
        }
        editor::JunctionParams p{};
        p.crossings = true;
        p.kind = c.kind;
        p.slip_lanes = true;
        p.island_style = 1;
        p.island_frames = true;
        p.turn_guides = true;
        p.edge_lines = true;
        if (c.kind == 1) {
            p.ring_radius = 0.5f * c.d;
            p.ring_lanes = 1;
        }
        fails += check(c.name, s, root, p, out);
    }
    g_slope_checks = false;
    g_bend_max = 8.f;
    std::printf("steep junctions: %d failed\n", fails);
    return fails;
}

// Roads made of several splines: an invisible ([onlyeditor]) spline per lane, side by side (as Hamburg's
// invis_street lanes): the generator takes each road's lane splines as one road.
int lane_spline_cases(const std::filesystem::path& root, const std::filesystem::path& out) {
    const auto sli = root / "Splines" / "Buenos Aires - Splines" / "Marcel" / "invis_street.sli";
    if (!std::filesystem::exists(sli)) {
        std::printf("lane splines: %s missing, skipped\n", sli.string().c_str());
        return 0;
    }
    struct Case {
        const char* name;
        std::vector<float> ang;
        std::vector<int> lanes; // per way, each road
        float d;
    };
    const std::vector<Case> cs = {
        {"c01_lanes_x4", {0.f, 90.f, 180.f, 270.f}, {1, 1, 1, 1}, 14.f},
        {"c02_lanes_x4_wide", {0.f, 90.f, 180.f, 270.f}, {2, 1, 2, 1}, 18.f},
        {"c03_lanes_t3", {0.f, 90.f, 270.f}, {2, 1, 2}, 16.f},
    };
    const char* only = std::getenv("JCASE");
    int fails = 0, id = 8000;
    for (const auto& c : cs) {
        if (only && std::string(c.name).find(only) == std::string::npos) continue;
        std::vector<map::SplineInst> s;
        for (std::size_t i = 0; i < c.ang.size(); ++i) {
            const float a = c.ang[i] * 3.14159265f / 180.f;
            const float dx = std::sin(a), dy = std::cos(a), rx = std::cos(a), ry = -std::sin(a);
            const float len = 40.f;
            for (int k = 0; k < c.lanes[i]; ++k) {
                const float off = 1.6f + 3.2f * static_cast<float>(k);
                // out of the junction on the right (+r), in on the left (-r): one spline each, forward
                s.push_back(road(sli, dx * c.d + rx * off, dy * c.d + ry * off, c.ang[i], len, false, ++id));
                float h = c.ang[i] + 180.f;
                if (h >= 360.f) h -= 360.f;
                s.push_back(road(sli, dx * (c.d + len) - rx * off, dy * (c.d + len) - ry * off, h, len, false, ++id));
            }
        }
        editor::JunctionParams p{};
        p.crossings = false;
        p.stop_lines = true;
        p.lane_arrows = true;
        p.lane_lines = true;
        p.turn_guides = true;
        fails += check(c.name, s, root, p, out);
    }
    std::printf("lane spline junctions: %d failed\n", fails);
    return fails;
}

// JIDS=a,b,c JMAP=<map>: a junction from those splines of the map (world positions from the tile layout), and how
// far the plate leaves the straight line between the two widest facing mouths ("belly") at each lateral offset.
// A crossing on its streets' own ground (JunctionParams::ways): a wide street that ends at a narrow one stops at its far
// kerb (its round end stood out past it), and has its whole width up to it.
int ground_case(const std::filesystem::path& root) {
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    std::vector<map::SplineInst> s;
    s.push_back(road(ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli", 16.f, 0.f, 90.f, 40.f, false, 801));
    s.push_back(road(ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli", -16.f, 0.f, 270.f, 40.f, false, 802));
    s.push_back(road(ss / "RQ_20_4_spur_15m_Sidewalk.sli", 0.f, 20.f, 0.f, 40.f, false, 803));
    editor::JunctionParams p{};
    p.quiet = true;
    p.ways_first = true;
    p.ways.push_back({{0.f, 17.f}, {0.f, 0.f}, 3.75f});
    p.ways.push_back({{0.f, -17.f}, {0.f, 0.f}, 3.75f});
    p.ways.push_back({{0.f, 0.f}, {0.f, 21.f}, 8.5f});
    const auto r = editor::build_junction(s, root, p);
    const auto on = [&](float x, float y) { return plate_z(r, x - r.cx, y - r.cy).has_value(); };
    const bool past = on(0.f, -5.5f) || on(3.f, -5.f), full = on(0.f, -3.f) && on(8.f, 5.f) && on(-8.f, 5.f) && on(0.f, 15.f);
    const bool ok = r.error.empty() && r.from_ways && !past && full && r.off_road_paths == 0;
    std::printf("ground crossing: from its streets %d (%s)  past the far kerb %d  whole width %d  off-road %d  %s\n", r.from_ways ? 1 : 0, r.ways_note.c_str(),
                past ? 1 : 0, full ? 1 : 0, r.off_road_paths, ok ? "OK" : "BAD");
    // two of the map's nodes taken for one: the street from the north ends 12 m short of the others, only the ways through go on
    auto q = p;
    q.ways[2] = {{0.f, 0.f}, {12.f, 21.f}, 3.75f};
    s[2] = road(ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli", 0.f, 20.f, 0.f, 40.f, false, 803);
    for (const float sg : {1.f, -1.f}) {
        editor::JunctionRoute t;
        t.from_spline = 803, t.to_spline = sg > 0.f ? 801 : 802;
        t.x = {0.f, 0.f, 0.f, sg * 17.f}, t.y = {21.f, 12.f, 0.f, 0.f};
        t.half = {3.75f, 3.75f, 3.75f}, t.oneway = {0, 0, 0};
        q.routes.push_back(t);
    }
    // (and a street beside it that does not meet it, along the south: no sidewalk on it)
    q.beside.push_back({{-30.f, 30.f}, {-7.5f, -7.5f}, 3.f});
    const auto j = editor::build_junction(s, root, q);
    const bool joined = plate_z(j, -j.cx, 6.f - j.cy).has_value() && plate_z(j, -j.cx, 15.f - j.cy).has_value();
    bool over = false;
    for (const auto& t : j.mesh.triangles) {
        const auto &a = j.mesh.vertices[t.i0].position, &b = j.mesh.vertices[t.i1].position, &c = j.mesh.vertices[t.i2].position;
        const float x = (a[0] + b[0] + c[0]) / 3.f + j.cx, y = (a[1] + b[1] + c[1]) / 3.f + j.cy;
        const float area = std::fabs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
        over |= t.material == 1 && area > 0.02f && std::fabs(x) < 14.f && y < -4.7f && y > -10.f;
    }
    const bool ok2 = j.error.empty() && j.from_ways && joined && !over && j.off_road_paths == 0;
    std::printf("ground in two pieces: from its streets %d (%s)  joined %d  sidewalk over the street beside %d  off-road %d  %s\n", j.from_ways ? 1 : 0,
                j.ways_note.c_str(), joined ? 1 : 0, over ? 1 : 0, j.off_road_paths, ok2 ? "OK" : "BAD");
    return (ok ? 0 : 1) + (ok2 ? 0 : 1);
}

// What a crossing is told of the real one: a corner's kerb as a line, an island, the zebra off square, the stop line's place.
int real_case(const std::filesystem::path& root) {
    const auto sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    std::vector<map::SplineInst> s;
    s.push_back(road(sli, 18.f, 0.f, 90.f, 40.f, false, 821));
    s.push_back(road(sli, 0.f, 18.f, 0.f, 40.f, false, 822));
    s.push_back(road(sli, -18.f, 0.f, 270.f, 40.f, false, 823));
    s.push_back(road(sli, 0.f, -18.f, 180.f, 40.f, false, 824));
    int bad = 0;
    for (const bool ground : {false, true}) {
        editor::JunctionParams p{};
        p.quiet = true;
        p.crossings = true;
        p.corner_radius = 4.f;
        p.refuges = p.turn_islands = false;
        if (ground) {
            p.ways_first = true;
            p.ways.push_back({{0.f, 19.f}, {0.f, 0.f}, 3.75f});
            p.ways.push_back({{0.f, 0.f}, {0.f, 19.f}, 3.75f});
            p.ways.push_back({{0.f, -19.f}, {0.f, 0.f}, 3.75f});
            p.ways.push_back({{0.f, 0.f}, {0.f, -19.f}, 3.75f});
        }
        const auto was = editor::build_junction(s, root, p);
        // the corner between the road to the east and the one to the north cut off at a slant (its round one stays inside x + y = 13)
        int ci = -1;
        const int n = static_cast<int>(was.arms.size());
        for (int i = 0; i < n; ++i)
            if (was.arms[static_cast<std::size_t>(i)].spline_id == 821 && was.arms[static_cast<std::size_t>((i + 1) % n)].spline_id == 822) ci = i;
        auto q = p;
        if (ci >= 0) {
            q.corner_kerbs.resize(static_cast<std::size_t>(n));
            q.corner_kerbs[static_cast<std::size_t>(ci)] = {{18.f, 3.75f}, {14.f, 3.75f}, {3.75f, 14.f}, {3.75f, 18.f}};
        }
        // a big island over the south-west corner's asphalt and the lanes: only what no car uses may be left of it
        editor::RealIsland isl;
        isl.x = {-3.f, 3.f, 3.f, -3.f}, isl.y = {-3.f, -3.f, 3.f, 3.f};
        q.real_islands.push_back(isl);
        editor::JunctionArmOpt o{};
        o.spline_id = 823, o.zebra_dep = 6.f, o.zebra_turn = 20.f, o.zebra_wide = 4.f, o.stop_dep = 2.f;
        q.arm_opts.push_back(o);
        const auto r = editor::build_junction(s, root, q);
        const auto on = [&](const editor::JunctionResult& j, float x, float y) { return plate_z(j, x - j.cx, y - j.cy).has_value(); };
        const bool cut_was = on(was, 8.f, 8.f), cut_now = on(r, 8.f, 8.f), behind = on(r, 10.f, 10.f), others = on(r, -8.f, 8.f);
        float dep = 0.f, skew = 0.f;
        for (const auto& a : r.arms)
            if (a.spline_id == 823) dep = a.zebra_dep, skew = a.zebra_dl - a.zebra_dr;
        // (no car over what is left of the island)
        int over = 0;
        for (const auto& i : r.islands)
            for (const auto& c : r.paths) {
                if (c.typ != 0 || i.x.size() < 3) continue;
                bool in = false;
                const float x = c.x + r.cx, y = c.y + r.cy;
                for (std::size_t k = 0, j = i.x.size() - 1; k < i.x.size(); j = k++)
                    if ((i.y[k] > y) != (i.y[j] > y) && x < (i.x[j] - i.x[k]) * (y - i.y[k]) / (i.y[j] - i.y[k]) + i.x[k]) in = !in;
                over += in ? 1 : 0;
            }
        const bool ok = r.error.empty() && ci >= 0 && r.from_ways == ground && !cut_was && cut_now && !behind && !others && over == 0 && r.off_road_paths <= was.off_road_paths &&
                        std::fabs(dep - 6.f) < 0.3f && std::fabs(skew - 7.5f * std::tan(20.f * 3.14159265f / 180.f)) < 0.05f;
        std::printf("real crossing (%s): corner %d %d behind it %d, others as they were %d, cars over the island %d, zebra %.2f m in, ends %.2f m apart  %s\n",
                    ground ? "ground" : "plain", cut_was ? 1 : 0, cut_now ? 1 : 0, behind ? 1 : 0, others ? 0 : 1, over, dep, skew, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    return bad;
}

// A light in the middle of a block: two roads that go on into each other, one zebra between them, the cars' time and the walkers'.
int midblock_case(const std::filesystem::path& root) {
    const auto sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    int bad = 0;
    for (const bool zebra : {true, false}) {
        std::vector<map::SplineInst> s{road(sli, 3.6f, 0.f, 90.f, 40.f, false, 831), road(sli, -3.6f, 0.f, 270.f, 40.f, false, 832)};
        editor::JunctionParams p{};
        p.quiet = true;
        p.crossings = zebra;
        p.signals.enabled = p.signals.by_axis = p.signals.clear_poles = true;
        p.signals.min_green = 15.f;
        p.signals.axes = {{1.f, 0.f, 1.f, 15.f}, {0.f, 1.f, 0.3f, 15.f}};
        editor::JunctionArmOpt a{}, b{};
        a.spline_id = 831, a.zebra_dep = 3.6f, b.spline_id = 832, b.zebra_dep = -1.f;
        p.arm_opts = {a, b};
        const auto r = editor::build_junction(s, root, p);
        int cars = 0, walkers = 0, poles[3] = {};
        float both = 0.f, walk = 0.f;
        for (const auto& l : r.signals.lights) {
            (l.kind == 2 ? walkers : cars) += 1;
            if (l.kind != 2) continue;
            walk = l.green;
            for (const auto& c : r.signals.lights)
                if (c.kind == 0)
                    for (const auto& [s0, l0] : editor::junction_greens(l, r.signals.cycle))
                        for (const auto& [s1, l1] : editor::junction_greens(c, r.signals.cycle)) both += (std::max)(0.f, (std::min)(s0 + l0, s1 + l1) - (std::max)(s0, s1));
        }
        for (const auto& q : r.signals.poles)
            if (q.kind < 3) ++poles[q.kind];
        const bool ok = r.error.empty() && r.off_road_paths == 0 && r.stop_lines == 2 && cars == 2 && walkers == (zebra ? 1 : 0) && poles[0] >= 2 && poles[2] == (zebra ? 2 : 0) &&
                        both < 0.01f && (!zebra || walk >= 4.f) && std::fabs(r.signals.cycle - 90.f) < 0.6f;
        std::printf("light in a block (%s): %s lights %d cars %d walkers, poles %d %d, stop lines %d, walkers' green %.1f s (with the cars' %.1f), cycle %.1f, off %d  %s\n", zebra ? "zebra" : "tramway", r.error.c_str(), cars,
                    walkers, poles[0], poles[2], r.stop_lines, walk, both, r.signals.cycle, r.off_road_paths, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    { // on a bend: the kerbs go on as the street does, no wider than it anywhere
        const float d = 14.f * 3.14159265f / 180.f, R = 3.6f / std::tan(d * 0.5f);
        std::vector<map::SplineInst> s{road(sli, 3.6f * std::cos(d), -3.6f * std::sin(d), 104.f, 40.f, false, 833), road(sli, -3.6f, 0.f, 270.f, 40.f, false, 834)};
        editor::JunctionParams p{};
        p.quiet = true;
        p.signals.enabled = p.signals.by_axis = true;
        p.signals.axes = {{1.f, 0.f, 1.f, 15.f}, {0.f, 1.f, 0.3f, 15.f}};
        const auto r = editor::build_junction(s, root, p);
        float out = 0.f; // (how far from the bend's middle line any asphalt or sidewalk lies)
        for (const auto& v : r.mesh.vertices) out = (std::max)(out, std::fabs(std::hypot(v.position[0] + r.cx + 3.6f, v.position[1] + r.cy + R) - R));
        float street = 0.f;
        for (const auto& a : r.arms) street = (std::max)({street, std::fabs(a.side_l), std::fabs(a.side_r), std::fabs(a.u_l), std::fabs(a.u_r)});
        const bool ok = r.error.empty() && r.off_road_paths == 0 && out < street + 0.35f;
        std::printf("light in a block, on a bend: %.2f m wide each way, the street %.2f, off %d %s  %s\n", out, street, r.off_road_paths, r.error.c_str(), ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    { // streets with a kerb of 0.3 m and no sidewalk: it goes on through the piece, but not across a street that runs beside it
        const auto bare = std::filesystem::temp_directory_path() / "f4_bare_kerb.sli";
        {
            std::ofstream f(bare, std::ios::binary | std::ios::trunc);
            f << "[heightprofile]\r\n-3.8\r\n-3.5\r\n0.25\r\n0.25\r\n\r\n[heightprofile]\r\n-3.5\r\n3.5\r\n0.1\r\n0.1\r\n\r\n[heightprofile]\r\n3.5\r\n3.8\r\n0.25\r\n0.25\r\n\r\n"
                 "[texture]\r\nroad.bmp\r\n\r\n[texture]\r\nkerb.bmp\r\n\r\n";
            const auto strip = [&](int tex, double u0, double z0, double u1, double z1) {
                f << "[profile]\r\n" << tex << "\r\n\r\n[profilepnt]\r\n" << u0 << "\r\n" << z0 << "\r\n0\r\n0.3\r\n\r\n[profilepnt]\r\n" << u1 << "\r\n" << z1 << "\r\n1\r\n0.3\r\n\r\n";
            };
            strip(1, -3.8, 0.25, -3.5, 0.25), strip(1, -3.5, 0.25, -3.5, 0.1), strip(0, -3.5, 0.1, 3.5, 0.1), strip(1, 3.5, 0.1, 3.5, 0.25), strip(1, 3.5, 0.25, 3.8, 0.25);
            f << "[path]\r\n0\r\n1.75\r\n0.1\r\n3.5\r\n0\r\n\r\n[path]\r\n0\r\n-1.75\r\n0.1\r\n3.5\r\n1\r\n\r\n";
        }
        int kerbs[2] = {}, across = 0;
        for (const bool street : {false, true}) {
            std::vector<map::SplineInst> s{road(bare, 6.f, 0.f, 90.f, 40.f, false, 835), road(bare, -6.f, 0.f, 270.f, 40.f, false, 836)};
            editor::JunctionParams p{};
            p.quiet = true;
            if (street) p.beside.push_back({{0.f, 0.f}, {0.f, 40.f}, 3.f}); // (over the kerb on that side, in the middle)
            const auto r = editor::build_junction(s, root, p);
            float high = -9.f, low = 9.f;
            for (const auto& v : r.mesh.vertices) high = (std::max)(high, v.position[2]);
            for (const auto& t : r.mesh.triangles)
                if (t.material == 0)
                    for (const auto k : {t.i0, t.i1, t.i2}) low = (std::min)(low, r.mesh.vertices[k].position[2]);
            for (const auto& t : r.mesh.triangles) {
                float top = -9.f, x = 0.f, y = 0.f;
                for (const auto k : {t.i0, t.i1, t.i2}) {
                    const auto& q = r.mesh.vertices[k].position;
                    top = (std::max)(top, q[2]), x += (q[0] + r.cx) / 3.f, y += (q[1] + r.cy) / 3.f;
                }
                if (high - low < 0.1f || top < high - 0.02f) continue;
                ++kerbs[street];
                if (street && y > 2.f && std::fabs(x) < 2.5f) ++across;
            }
            if (!r.error.empty()) ++bad, std::printf("bare kerb: %s\n", r.error.c_str());
        }
        std::error_code ec;
        std::filesystem::remove(bare, ec);
        const bool ok = kerbs[0] > 0 && kerbs[1] > 0 && kerbs[1] < kerbs[0] && across == 0;
        std::printf("bare kerb: %d triangles through the piece, %d with a street beside it, %d across that  %s\n", kerbs[0], kerbs[1], across, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    return bad;
}

// The posts where they stand in reality (JunctionSignalParams::Place): past the stop line and off the zebra, one past the crossing or on the
// back of the opposite road's; not asked for: as always, and nothing of it in the note.
int posts_case(const std::filesystem::path& root) {
    const auto sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    int bad = 0;
    for (const int far_ : {-1, 0, 1, 2}) { // (-1: not asked for)
        std::vector<map::SplineInst> s{road(sli, 12.f, 0.f, 90.f, 40.f, false, 841), road(sli, -12.f, 0.f, 270.f, 40.f, false, 842), road(sli, 0.f, 12.f, 0.f, 40.f, false, 843), road(sli, 0.f, -12.f, 180.f, 40.f, false, 844)};
        editor::JunctionParams p{};
        p.quiet = p.crossings = true;
        p.signals.enabled = p.signals.by_axis = true;
        p.signals.place.real = far_ >= 0;
        p.signals.place.beyond = (std::max)(far_, 0);
        p.signals.place.gap = 1.3f;
        const auto r = editor::build_junction(s, root, p);
        int at_line = 0, past = 0, shared = 0, before = 0, on_zebra = 0;
        for (const auto& q : r.signals.poles) {
            const auto& a = r.arms[static_cast<std::size_t>(q.arm)];
            const float dep = -((q.x - a.mouth_x) * a.dir_x + (q.y - a.mouth_y) * a.dir_y);
            if (q.kind == 0) at_line += dep < 6.f, past += dep >= 6.f, shared += q.place == 4 && q.host >= 0, before += dep < 6.f && dep < a.stop_dep + 0.35f;
            if (q.kind == 2) on_zebra += q.host < 0 && std::fabs(dep - a.zebra_dep) < a.zebra_half - 0.3f;
        }
        const bool noted = r.src && editor::junction_note_text(*r.src, 0.f, 0.f, 0.f, root).find("sig.place") != std::string::npos;
        const bool ok = r.error.empty() && r.signals.dark == 0 && at_line == 4 && noted == (far_ >= 0) &&
                        (far_ < 0 ? before == 4 && past == 0 : before == 0 && on_zebra == 0 && past == (far_ > 0 ? 4 : 0) && shared == (far_ == 2 ? 4 : 0));
        std::printf("posts (%d): %s at the line %d (before it %d), past the crossing %d (shared %d), walkers' on the zebra %d, noted %d  %s\n", far_, r.error.c_str(), at_line, before, past, shared, on_zebra, noted, ok ? "OK" : "BAD");
        if (!ok) ++bad;
    }
    return bad;
}

// A metrobus down the middle of an avenue, its lanes a road of their own beside the avenue's: a light of its own, and
// the cars that turn over it never green with it.
int metrobus_case(const std::filesystem::path& root) {
    const auto sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    std::vector<map::SplineInst> s;
    s.push_back(road(sli, 18.f, 0.f, 90.f, 40.f, false, 811)); // the metrobus
    s.push_back(road(sli, -18.f, 0.f, 270.f, 40.f, false, 812));
    s.push_back(road(sli, 18.f, 14.f, 90.f, 40.f, false, 813)); // the avenue
    s.push_back(road(sli, -18.f, 14.f, 270.f, 40.f, false, 814));
    s.push_back(road(sli, 0.f, 30.f, 0.f, 40.f, false, 815)); // the street across
    s.push_back(road(sli, 0.f, -16.f, 180.f, 40.f, false, 816));
    editor::JunctionParams p{};
    p.quiet = true;
    p.crossings = true;
    p.bus_no_across = false;
    p.signals.enabled = true;
    p.signals.by_axis = true;
    p.signals.turn_arrows = false;
    p.signals.bus_own = true;
    for (const std::int32_t id : {811, 812})
        for (int k = 0; k < 4; ++k) {
            editor::JunctionLaneOpt o;
            o.spline_id = id;
            o.sli_path = k;
            o.bus = true;
            p.lane_opts.push_back(o);
        }
    const auto r = editor::build_junction(s, root, p);
    int buses = 0, turns = 0, posts = 0;
    float both = 0.f;
    const float cycle = r.signals.cycle;
    for (const auto& a : r.signals.lights) {
        turns += a.kind == 1 ? 1 : 0;
        if (a.kind != 3) continue;
        ++buses;
        for (const auto& b : r.signals.lights) {
            if (b.kind != 1) continue;
            for (const auto& [s0, l0] : editor::junction_greens(a, cycle))
                for (const auto& [s1, l1] : editor::junction_greens(b, cycle))
                    for (const float o : {-cycle, 0.f, cycle}) both += (std::max)(0.f, (std::min)(s0 + l0, s1 + l1 + o) - (std::max)(s0, s1 + o));
        }
    }
    for (const auto& q : r.signals.poles) posts += q.kind == 3 ? 1 : 0;
    // every turn off the avenue that crosses the metrobus waits for the arrow, and the buses for their own light
    int loose = 0;
    const int n = static_cast<int>(r.arms.size());
    for (const auto& q : r.paths) {
        if (q.typ != 0 || !q.first || q.from_arm < 0) continue;
        const bool bus = q.from_spline == 811 || q.from_spline == 812, avenue = q.from_spline == 813 || q.from_spline == 814;
        const int kind = q.tl >= 0 && q.tl < static_cast<int>(r.signals.lights.size()) ? r.signals.lights[static_cast<std::size_t>(q.tl)].kind : -1;
        if (bus && kind != 3) ++loose;
        bool over = false;
        for (int b = 0; b < n && avenue && q.move > 0; ++b)
            if (r.arms[static_cast<std::size_t>(b)].spline_id == 811 || r.arms[static_cast<std::size_t>(b)].spline_id == 812)
                over |= r.move_cross[static_cast<std::size_t>((q.from_arm * 3 + q.move) * n * 3 + b * 3)] != 0;
        if (over && kind != 1) ++loose;
    }
    const bool ok = r.error.empty() && buses == 2 && posts == 2 && turns > 0 && both < 0.05f && loose == 0;
    std::printf("metrobus: %d lights and %d posts of its own, %d turn lights, green together %.1f s, links on the wrong light %d, %zu stages, cycle %.0f  %s\n",
                buses, posts, turns, both, loose, r.signals.stages.size(), cycle, ok ? "OK" : "BAD");
    return ok ? 0 : 1;
}

int ids_case(const std::filesystem::path& root, const std::filesystem::path& out, const char* mapname, const char* ids) {
    std::set<std::int32_t> want;
    for (const char* p = ids; *p;) {
        want.insert(std::atoi(p));
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    const auto gm = map::load_global_map(root / "maps" / mapname / "global.cfg");
    if (!gm) return 1;
    const auto lay = map::build_map_tile_layout(*gm);
    std::vector<map::SplineInst> sps;
    for (const auto& te : lay.catalog) {
        if (sps.size() >= want.size()) break;
        const auto td = map::load_map_tile(te.tile_path, root);
        if (!td) continue;
        for (auto sp : td->splines)
            if (want.count(sp.id) && std::none_of(sps.begin(), sps.end(), [&](const auto& q) { return q.id == sp.id; })) {
                sp.position.x += te.origin_x;
                sp.position.y += te.origin_y;
                sps.push_back(sp);
            }
    }
    std::printf("found %zu of %zu splines\n", sps.size(), want.size());
    editor::JunctionParams prm{};
    if (const char* mr = std::getenv("JMAIN"))
        for (const char* p = mr; *p;) {
            prm.main_roads.push_back(std::atoi(p));
            while (*p && *p != ',') ++p;
            if (*p) ++p;
        }
    const int f = check("ids", sps, root, prm, out);
    const auto r = editor::build_junction(sps, root, prm);
    if (!r.error.empty()) return 1;
    int ia = -1, ib = -1;
    float best = 0.f;
    for (std::size_t i = 0; i < r.arms.size(); ++i)
        for (std::size_t j = i + 1; j < r.arms.size(); ++j) {
            const auto &A = r.arms[i], &B = r.arms[j];
            if (A.dir_x * B.dir_x + A.dir_y * B.dir_y > -0.8f) continue;
            const float w = (std::min)(A.u_r - A.u_l, B.u_r - B.u_l);
            if (w > best) {
                best = w;
                ia = static_cast<int>(i);
                ib = static_cast<int>(j);
            }
        }
    if (ia < 0) return f;
    const auto &A = r.arms[static_cast<std::size_t>(ia)], &B = r.arms[static_cast<std::size_t>(ib)];
    const float rx = A.dir_y, ry = -A.dir_x; // A's right
    float worst = 0.f;
    for (float u = A.u_l + 0.3f; u <= A.u_r - 0.3f; u += 1.f) {
        const float ax = A.mouth_x + rx * u - A.dir_x * 0.3f - r.cx, ay = A.mouth_y + ry * u - A.dir_y * 0.3f - r.cy;
        // B's mouth at the same line (A's lateral u)
        const float bt = ((B.mouth_x - A.mouth_x) * -A.dir_x + (B.mouth_y - A.mouth_y) * -A.dir_y) - 0.6f;
        const float bx = ax - A.dir_x * bt, by = ay - A.dir_y * bt;
        const auto za = plate_z(r, ax, ay), zb = plate_z(r, bx, by);
        if (!za || !zb) continue;
        std::printf("  u %+6.1f:", u);
        for (int k = 1; k < 10; ++k) {
            const float t = k / 10.f;
            const auto z = plate_z(r, ax + (bx - ax) * t, ay + (by - ay) * t);
            if (!z) {
                std::printf("     .");
                continue;
            }
            const float dev = *z - (*za + (*zb - *za) * t);
            worst = (std::max)(worst, std::fabs(dev));
            std::printf(" %+5.0f", dev * 100.f);
        }
        std::printf("  (cm off the straight line A-B)\n");
    }
    std::printf("through road %d-%d: worst belly %.0f cm\n", A.spline_id, B.spline_id, worst * 100.f);
    return f;
}

// Lanes whose turns are forbidden (join_loose_lanes): a T whose street may only turn to its kerb side. First on numbers alone,
// both sides of traffic, then a real one laid with what came out.
int loose_lanes_case(const std::filesystem::path& root, const std::filesystem::path& out) {
    std::printf("== loose_lanes\n");
    int bad = 0;
    using Links = std::vector<std::vector<editor::JunctionArmInfo::Link>>;
    // arm 0 comes in from the south, arm 1 goes out to the kerb side, arm 2 to the other; lane k in is path k, out 10 + k
    const auto tee = [](int nin, int nout, bool left_hand) {
        std::vector<editor::JunctionArmInfo> a(3);
        const float side = left_hand ? -1.f : 1.f;
        const float dirs[3][2] = {{0.f, -1.f}, {side, 0.f}, {-side, 0.f}};
        for (int i = 0; i < 3; ++i) {
            a[static_cast<std::size_t>(i)].spline_id = 900 + i;
            a[static_cast<std::size_t>(i)].dir_x = dirs[i][0], a[static_cast<std::size_t>(i)].dir_y = dirs[i][1];
            a[static_cast<std::size_t>(i)].in_side = left_hand ? 1.f : -1.f;
        }
        for (int k = 0; k < nin; ++k) a[0].in_sli.push_back(k);
        for (int k = 0; k < nout; ++k) a[1].out_sli.push_back(10 + k), a[2].out_sli.push_back(10 + k);
        return a;
    };
    const auto expect = [&](const char* what, const Links& l, int nin, const std::vector<int>& to, int to_arm) {
        std::vector<int> got(static_cast<std::size_t>(nin), -1);
        bool ok = static_cast<int>(l[0].size()) == nin;
        for (const auto& q : l[0]) {
            ok &= q.to_arm == to_arm && got[static_cast<std::size_t>(q.from_sli)] < 0;
            got[static_cast<std::size_t>(q.from_sli)] = q.to_sli - 10;
        }
        ok &= got == to;
        std::printf("  %s:", what);
        for (const int g : got) std::printf(" %d", g);
        std::printf("  %s\n", ok ? "OK" : "BAD");
        bad += !ok;
    };
    const auto kerb_only = [](int, int, int b, int) { return b == 1; };
    for (const bool lh : {false, true}) {
        const struct {
            int in, out;
            std::vector<int> to;
        } cases[] = {{3, 6, {0, 1, 2}}, {3, 3, {0, 1, 2}}, {3, 2, {0, 0, 1}}, {4, 2, {0, 0, 1, 1}}, {3, 1, {0, 0, 0}}};
        for (const auto& c : cases) {
            Links l(3);
            l[0].push_back({0, 1, 10, 1, false}); // (what is left once the forbidden turns are out: the kerb lane's)
            const auto got = editor::join_loose_lanes(tee(c.in, c.out, lh), {}, kerb_only, l);
            expect((std::string(lh ? "left hand, " : "right hand, ") + std::to_string(c.in) + " into " + std::to_string(c.out)).c_str(), l, c.in, c.to, 1);
            if (got[0] != c.in - 1) ++bad, std::printf("  counted %d  BAD\n", got[0]);
        }
        // only across: into the lanes by the middle
        Links l(3);
        l[0].push_back({2, 2, 13, 2, false});
        (void)editor::join_loose_lanes(tee(3, 4, lh), {}, [](int, int, int b, int) { return b == 2; }, l);
        expect(lh ? "left hand, across" : "right hand, across", l, 3, {1, 2, 3}, 2);
    }
    {
        // the arrows: the middle lane's says across, that is where it goes although the other street is emptier
        Links l(3);
        l[0] = {{0, 1, 10, 1, false}, {2, 2, 11, 2, false}};
        std::vector<editor::JunctionLaneRule> arrows;
        arrows.push_back({900, {editor::kMoveKerb, editor::kMoveAcross, editor::kMoveAcross}});
        (void)editor::join_loose_lanes(tee(3, 2, false), arrows, [](int, int, int, int) { return true; }, l);
        const bool ok = std::any_of(l[0].begin(), l[0].end(), [](const auto& q) { return q.from_sli == 1 && q.to_arm == 2 && q.to_sli == 10; }) && l[0].size() == 3;
        // nothing to do: nothing changes. Nothing allowed: it stays without
        Links same(3), shut(3);
        same[0] = {{0, 1, 10, 1, false}, {1, 2, 11, 2, false}};
        const auto g1 = editor::join_loose_lanes(tee(2, 2, false), {}, [](int, int, int, int) { return true; }, same);
        const auto g2 = editor::join_loose_lanes(tee(2, 2, false), {}, [](int, int, int, int) { return false; }, shut);
        const bool ok2 = g1[0] == 0 && same[0].size() == 2 && !same[0][0].picked && g2[0] == 0 && shut[0].empty();
        std::printf("  arrows %s  untouched %s\n", ok ? "OK" : "BAD", ok2 ? "OK" : "BAD");
        bad += !ok + !ok2;
    }
    // laid: three lanes each way (two where that road is not installed), no turn across from the side road
    const auto riv = root / "Splines" / "Felix linea 53" / "RIVADAVIA.sli";
    const bool three = std::filesystem::exists(riv);
    const auto sli = three ? riv : root / "Splines" / "ADDON_SimpleStreets" / "RQ_20_4_spur_15m_Sidewalk.sli";
    if (!std::filesystem::exists(sli)) return bad;
    const float gap = three ? 30.f : 20.f;
    std::vector<map::SplineInst> s;
    s.push_back(road(sli, gap, 0.f, 90.f, 60.f, false, 911));
    s.push_back(road(sli, -gap, 0.f, 270.f, 60.f, false, 912));
    s.push_back(road(sli, 0.f, -gap, 180.f, 60.f, false, 913));
    editor::JunctionParams p;
    const auto r = editor::build_junction(s, root, p);
    if (!r.error.empty()) return std::printf("  ERROR %s\n", r.error.c_str()), bad + 1;
    Links l;
    int side = -1, shut = -1;
    for (std::size_t i = 0; i < r.arms.size(); ++i) {
        l.push_back(r.arms[i].links);
        if (r.arms[i].spline_id == 913) side = static_cast<int>(i);
        if (r.arms[i].spline_id == (r.right_hand ? 912 : 911)) shut = static_cast<int>(i);
    }
    if (side < 0 || shut < 0) return std::printf("  roads not found  BAD\n"), bad + 1;
    auto& mine = l[static_cast<std::size_t>(side)];
    std::erase_if(mine, [&](const auto& q) { return q.to_arm == shut; });
    const auto got = editor::join_loose_lanes(r.arms, {}, [&](int a, int, int b, int) { return a != side || b != shut; }, l);
    const auto& S = r.arms[static_cast<std::size_t>(side)];
    std::printf("  side road: %zu lanes in, %d of them had no way on\n", S.in_sli.size(), got[static_cast<std::size_t>(side)]);
    if (got[static_cast<std::size_t>(side)] == 0) ++bad, std::printf("  none given a way  BAD\n");
    for (const int from : S.in_sli)
        for (std::size_t b = 0; b < r.arms.size(); ++b) {
            if (static_cast<int>(b) == side) continue;
            editor::JunctionLinkPick k;
            k.from_spline = 913, k.from_sli = from, k.to_spline = r.arms[b].spline_id;
            for (const auto& q : mine)
                if (q.from_sli == from && q.to_arm == static_cast<int>(b)) k.to_sli.push_back(q.to_sli);
            p.link_picks.push_back(std::move(k));
        }
    return bad + check(three ? "tee_loose3" : "tee_loose2", s, root, p, out);
}

// Two roads side by side on one side of a crossing (a terminal's loop): none leads into the other by itself, one does where
// it is asked for.
int turn_back_case(const std::filesystem::path& root) {
    std::printf("== turn_back\n");
    const auto sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_20_4_spur_15m_Sidewalk.sli";
    if (!std::filesystem::exists(sli)) return 0;
    std::vector<map::SplineInst> s;
    s.push_back(road(sli, 24.f, -12.f, 90.f, 60.f, false, 921));
    s.push_back(road(sli, 24.f, 12.f, 90.f, 60.f, false, 922));
    s.push_back(road(sli, -24.f, 0.f, 270.f, 60.f, false, 923));
    editor::JunctionParams p;
    const auto r = editor::build_junction(s, root, p);
    if (!r.error.empty()) return std::printf("  ERROR %s\n", r.error.c_str()), 1;
    const editor::JunctionArmInfo *a = nullptr, *b = nullptr;
    for (const auto& q : r.arms) {
        if (q.spline_id == 921) a = &q;
        if (q.spline_id == 922) b = &q;
    }
    if (!a || !b || a->in_sli.empty() || b->out_sli.empty()) return std::printf("  roads not found  BAD\n"), 1;
    const auto ways = [](const editor::JunctionResult& q) {
        return std::count_if(q.paths.begin(), q.paths.end(), [](const auto& w) { return w.first && w.typ == 0 && w.from_spline == 921 && w.to_spline == 922; });
    };
    p.link_picks.push_back({921, a->in_sli.back(), 922, {b->out_sli.back()}});
    const auto r2 = editor::build_junction(s, root, p);
    const auto by_itself = ways(r), asked = ways(r2);
    const bool ok = r2.error.empty() && by_itself == 0 && asked == 1;
    std::printf("  by itself %d, asked for %d  %s\n", static_cast<int>(by_itself), static_cast<int>(asked), ok ? "OK" : "BAD");
    return ok ? 0 : 1;
}

// Four one-way streets: none tells where they drive. The lights stand on the side drive_side says, the drivers' own kerb.
int one_way_lights_case(const std::filesystem::path& root) {
    std::printf("== one_way_lights\n");
    const auto from = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    if (!std::filesystem::exists(from)) return 0;
    const auto dir = std::filesystem::temp_directory_path() / "f4_one_way";
    std::filesystem::create_directories(dir);
    // the same street with all its lanes one way (0 along it, 1 against)
    const auto one_way = [&](int way) {
        const auto to = dir / ("way" + std::to_string(way) + ".sli");
        std::ifstream f(from, std::ios::binary);
        std::ofstream g(to, std::ios::binary | std::ios::trunc);
        std::string l;
        bool car = false;
        for (int at = 99; std::getline(f, l); ++at) { // [path]: kind, across, height, width, way
            while (!l.empty() && l.back() == '\r') l.pop_back();
            if (l == "[path]") at = 0;
            if (at == 1) car = l == "0";
            g << (at == 5 && car ? std::to_string(way) : l) << "\r\n";
        }
        return to;
    };
    const auto out = one_way(0), in = one_way(1);
    std::vector<map::SplineInst> s;
    s.push_back(road(in, -18.f, 0.f, 270.f, 40.f, false, 931));
    s.push_back(road(out, 18.f, 0.f, 90.f, 40.f, false, 932));
    s.push_back(road(in, 0.f, -18.f, 180.f, 40.f, false, 933));
    s.push_back(road(out, 0.f, 18.f, 0.f, 40.f, false, 934));
    int bad = 0;
    for (const int side : {0, 1, 2}) {
        editor::JunctionParams p{};
        p.quiet = true;
        p.drive_side = side;
        p.signals.enabled = p.signals.poles = p.signals.by_axis = true;
        const auto r = editor::build_junction(s, root, p);
        int lights = 0, wrong = 0;
        for (const auto& q : r.signals.poles) {
            if (q.kind != 0 || q.arm < 0) continue;
            const auto& a = r.arms[static_cast<std::size_t>(q.arm)];
            const float u = (q.x - a.mouth_x) * a.dir_y - (q.y - a.mouth_y) * a.dir_x; // + the left of who comes in
            ++lights, wrong += (u > 0.f) != (side == 1);
        }
        const bool ok = r.error.empty() && lights == 2 && wrong == 0 && r.right_hand == (side != 1);
        std::printf("  side %d: %d lights, %d on the wrong side  %s\n", side, lights, wrong, ok ? "OK" : "BAD");
        bad += !ok;
    }
    return bad;
}

int main(int argc, char** argv) {
    const std::filesystem::path root = argc > 1 ? argv[1] : "F:/SteamLibrary/steamapps/common/OMSI 2";
    const std::filesystem::path out = argc > 2 ? argv[2] : std::filesystem::temp_directory_path() / "f4_junction_test";
    if (const char* xd = std::getenv("XDUMP")) { // diagnostics: each part's bounds of a .x, as the editor loads it
        const auto xf = omsi::xfile::load_x_file(xd);
        if (!xf) return 1;
        for (const auto& pt : xf->parts) {
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            for (const auto& v : pt.vertices)
                for (int k = 0; k < 3; ++k) {
                    lo[k] = (std::min)(lo[k], v.position[k]);
                    hi[k] = (std::max)(hi[k], v.position[k]);
                }
            std::printf("x %6.2f..%6.2f  y %6.2f..%6.2f  z %6.2f..%6.2f  %s|\n", lo[0], hi[0], lo[1], hi[1], lo[2], hi[2],
                        pt.texture_filename.c_str());
        }
        return 0;
    }
    if (std::getenv("JGRUNDORF")) {
        if (std::getenv("JDIR")) return direction_check(root, std::getenv("JDIR"));
        const int f = grundorf_cases(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    const auto narrow = ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto wide = ss / "RQ_20_4_spur_15m_Sidewalk.sli";
    int fails = 0;
    if (std::getenv("JSTEEP")) {
        const int f = steep_cases(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (const char* mp = std::getenv("JSIGMAP")) {
        const int f = signal_cases(root, out, mp);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (const char* ids = std::getenv("JIDS"); ids && std::getenv("JMAP")) return ids_case(root, out, std::getenv("JMAP"), ids);
    if (const char* mp = std::getenv("JMAP")) {
        const int f = map_cases(root, out, mp);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (std::getenv("JLOOSE")) {
        const int f = loose_lanes_case(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (std::getenv("JLANES")) {
        const int f = lane_spline_cases(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (std::getenv("JPH")) {
        const int f = scenarios_photos(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    if (std::getenv("J60")) {
        const int f = scenarios60(root, out);
        std::printf(f ? "FAILED %d\n" : "ALL OK\n", f);
        return f ? 1 : 0;
    }
    editor::JunctionParams prm{};
    // 4-way: east and north start at the gap, west ends there (reversed), south is mirrored
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(narrow, 12.f, 0.f, 90.f, 40.f, false, 1));
        s.push_back(road(narrow, 0.f, 12.f, 0.f, 40.f, false, 2));
        s.push_back(road(narrow, -52.f, 0.f, 90.f, 40.f, false, 3));
        s.push_back(road(narrow, 0.f, -12.f, 180.f, 40.f, true, 4));
        fails += check("cross4", s, root, prm, out);
    }
    // T: a wide avenue through, a narrow road from the south
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(wide, 16.f, 0.f, 90.f, 40.f, false, 11));
        s.push_back(road(wide, -16.f, 0.f, 270.f, 40.f, false, 12));
        s.push_back(road(narrow, 0.f, -14.f, 180.f, 40.f, false, 13));
        fails += check("tee", s, root, prm, out);
        // a lane's target picked by hand: the narrow road's lane into the avenue goes to one lane only
        const auto r0 = editor::build_junction(s, root, prm);
        int arm13 = -1;
        for (std::size_t i = 0; i < r0.arms.size(); ++i)
            if (r0.arms[i].spline_id == 13) arm13 = static_cast<int>(i);
        bool ok = false;
        if (arm13 >= 0) {
            const auto& a = r0.arms[static_cast<std::size_t>(arm13)];
            // the lane with the most links into one arm
            int best_sli = -1, best_arm = -1;
            std::vector<int> best_to;
            for (const int sli : a.in_sli)
                for (std::size_t to = 0; to < r0.arms.size(); ++to) {
                    std::vector<int> tos;
                    for (const auto& l : a.links)
                        if (l.from_sli == sli && l.to_arm == static_cast<int>(to)) tos.push_back(l.to_sli);
                    if (tos.size() > best_to.size()) {
                        best_to = tos;
                        best_sli = sli;
                        best_arm = static_cast<int>(to);
                    }
                }
            if (best_arm >= 0) {
                const int to_spline = r0.arms[static_cast<std::size_t>(best_arm)].spline_id;
                const int keep = best_to.back();
                editor::JunctionParams pp = prm;
                pp.link_picks.push_back({13, best_sli, to_spline, {keep}});
                const auto r1 = editor::build_junction(s, root, pp);
                int n = 0, wrong = 0, first_paths = 0;
                for (const auto& l : r1.arms[static_cast<std::size_t>(arm13)].links)
                    if (l.from_sli == best_sli && l.to_arm == best_arm) {
                        ++n;
                        if (l.to_sli != keep || !l.picked) ++wrong;
                    }
                for (const auto& p : r1.paths)
                    if (p.first && p.typ == 0 && p.from_spline == 13 && p.from_sli == best_sli && p.to_spline == to_spline) ++first_paths;
                std::printf("  pick: lane %d -> road %d had %zu links, picked lane %d: %d link(s), %d wrong, %d path(s)\n", best_sli,
                            to_spline, best_to.size(), keep, n, wrong, first_paths);
                ok = n == 1 && wrong == 0 && first_paths == 1;
            }
        }
        std::printf("  link pick %s\n", ok ? "OK" : "BAD");
        if (!ok) ++fails;
    }
    // roundabout, 4 arms at 30 m
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(narrow, 30.f, 0.f, 90.f, 40.f, false, 21));
        s.push_back(road(narrow, 0.f, 30.f, 0.f, 40.f, false, 22));
        s.push_back(road(narrow, -30.f, 0.f, 270.f, 40.f, false, 23));
        s.push_back(road(narrow, 0.f, -70.f, 0.f, 40.f, false, 24));
        editor::JunctionParams rp = prm;
        rp.kind = 1;
        rp.ring_radius = 18.f;
        fails += check("ring4", s, root, rp, out);
    }
    // the editor's own case: Hamburg-style roads with sidewalks, a 3-arm roundabout and a 4-way crossing
    {
        const auto seeb = root / "Splines" / "Marcel" / "str_2spur_11m_SeeburgerStr1.sli";
        const auto alt = root / "Splines" / "Marcel" / "str_2spur_8m_altonaer1.sli";
        if (std::filesystem::exists(seeb) && std::filesystem::exists(alt)) {
            std::vector<map::SplineInst> s;
            s.push_back(road(seeb, 32.f, 0.f, 90.f, 40.f, false, 31));
            s.push_back(road(seeb, -16.f, 28.f, -30.f, 40.f, false, 32));
            s.push_back(road(seeb, -16.f, -28.f, 210.f, 40.f, false, 33));
            editor::JunctionParams rp = prm;
            rp.kind = 1;
            rp.ring_radius = 16.f;
            fails += check("ring3", s, root, rp, out);
            std::vector<map::SplineInst> c;
            c.push_back(road(seeb, 14.f, 0.f, 90.f, 40.f, false, 41));
            c.push_back(road(alt, 0.f, 13.f, 0.f, 40.f, false, 42));
            c.push_back(road(seeb, -14.f, 0.f, 270.f, 40.f, false, 43));
            c.push_back(road(alt, 0.f, -13.f, 180.f, 40.f, false, 44));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            fails += check("cross4h", c, root, cp, out);
            rp.crossings = true;
            fails += check("ring3z", s, root, rp, out);
        }
    }
    // wide roads close together (the editor case that needed a whole lap for the first exit), 1 and 2 ring lanes
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(wide, 34.f, 0.f, 90.f, 40.f, false, 51));
        s.push_back(road(wide, -17.f, 30.f, -30.f, 40.f, false, 52));
        s.push_back(road(wide, -17.f, -30.f, 210.f, 40.f, false, 53));
        editor::JunctionParams rp = prm;
        rp.kind = 1;
        rp.ring_radius = 45.f;
        rp.ring_width = 14.f;
        fails += check("ringwide", s, root, rp, out);
        rp.ring_lanes = 2;
        fails += check("ringwide2", s, root, rp, out);
        rp.ring_lanes = 3;
        rp.crossings = true;
        fails += check("ringwide3", s, root, rp, out);
        // a T of wide roads round a tight ring: entry and the next exit used to swap places on the ring
        std::vector<map::SplineInst> t;
        t.push_back(road(wide, 30.f, 0.f, 90.f, 40.f, false, 61));
        t.push_back(road(wide, 0.f, 30.f, 0.f, 40.f, false, 62));
        t.push_back(road(wide, -30.f, 0.f, 270.f, 40.f, false, 63));
        editor::JunctionParams tp = prm;
        tp.kind = 1;
        tp.ring_radius = 16.f;
        tp.ring_width = 12.f;
        fails += check("ringtee", t, root, tp, out);
        tp.ring_lanes = 2;
        fails += check("ringtee2", t, root, tp, out);
        // the same roads as a crossing: every right turn round its kerb, rules per lane
        editor::JunctionParams cp = prm;
        cp.crossings = true;
        fails += check("crosswide", s, root, cp, out);
        {
            // every extra: raised zebras, arrows, a yellow box, painted islands, bike lanes (each road's path 1)
            editor::JunctionParams ap = cp;
            ap.raised_crossings = true;
            ap.lane_arrows = true;
            ap.yellow_box = true;
            for (const auto& sp : s)
                for (int k = 0; k < 4; ++k) {
                    editor::JunctionLaneOpt o;
                    o.spline_id = sp.id;
                    o.sli_path = k;
                    o.bike = k == 1;
                    ap.lane_opts.push_back(o);
                }
            fails += check("crosswide_all", s, root, ap, out);
            ap.island_style = 2;
            fails += check("crosswide_paint", s, root, ap, out);
        }
        cp.lane_rules.push_back({51, {editor::kMoveKerb, editor::kMoveKerb | editor::kMoveAcross, editor::kMoveAcross}});
        fails += check("crosswide_rule", s, root, cp, out);
    }
    // the user's own road (25 m, 3 + 3 lanes, sidewalks): a T round a ring of 3 lanes, and a Y crossing
    {
        const auto riv = root / "Splines" / "Felix linea 53" / "RIVADAVIA.sli";
        if (std::filesystem::exists(riv)) {
            std::vector<map::SplineInst> t;
            t.push_back(road(riv, 40.f, 0.f, 90.f, 60.f, false, 71));
            t.push_back(road(riv, 0.f, 26.f, 0.f, 60.f, false, 72));
            t.push_back(road(riv, -40.f, 0.f, 270.f, 60.f, false, 73));
            editor::JunctionParams tp = prm;
            tp.kind = 1;
            tp.ring_radius = 45.f;
            tp.ring_width = 14.f;
            tp.flare = 6.3f;
            tp.crossings = true;
            fails += check("riv_ring1", t, root, tp, out);
            tp.ring_lanes = 3;
            fails += check("riv_ring3", t, root, tp, out);
            std::vector<map::SplineInst> y;
            y.push_back(road(riv, 36.f, 0.f, 90.f, 60.f, false, 81));
            y.push_back(road(riv, -18.f, 31.f, -30.f, 60.f, false, 82));
            y.push_back(road(riv, -18.f, -31.f, 210.f, 60.f, false, 83));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            cp.corner_radius = 16.5f;
            fails += check("riv_y", y, root, cp, out);
        }
    }
    // two roads, a wide one-way avenue into a narrow street (the user's case): curved kerbs, not straight edges
    {
        const auto nueve = root / "Splines" / "Felix linea 53" / "calles 9 de julio.sli";
        const auto sanm = root / "Splines" / "Felix linea 53" / "calle san martin.sli";
        if (std::filesystem::exists(nueve) && std::filesystem::exists(sanm)) {
            std::vector<map::SplineInst> s;
            s.push_back(road(nueve, 0.f, 28.f, 0.f, 60.f, false, 91));
            s.push_back(road(sanm, 12.f, -26.f, 160.f, 60.f, false, 92));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            cp.corner_radius = 30.f;
            fails += check("two_roads", s, root, cp, out);
            std::vector<map::SplineInst> b;
            b.push_back(road(nueve, 0.f, 28.f, 0.f, 60.f, false, 93));
            b.push_back(road(sanm, 30.f, -10.f, 90.f, 60.f, false, 94));
            fails += check("two_bend", b, root, cp, out);
        }
    }
    // the user's map: Solano, tile -11/-11, the 4-way round spline 3661 (real splines read from the .map)
    {
        const auto tile = root / "maps" / "Solano pruebas" / "tile_-11_-11.map";
        if (std::filesystem::exists(tile)) {
            if (const auto td = map::load_map_tile(tile, root)) {
                std::vector<map::SplineInst> s;
                for (const auto& sp : td->splines)
                    if (sp.id == 3661 || sp.id == 980 || sp.id == 1575 || sp.id == 3469) s.push_back(sp);
                std::printf("solano splines %zu\n", s.size());
                for (const auto& sp : s)
                    std::printf("  spline %d skew %.2f/%.2f mirror %d len %.2f\n", sp.id, sp.skew_start, sp.skew_end, sp.mirror ? 1 : 0,
                                sp.length);
                editor::JunctionParams cp = prm;
                cp.crossings = true;
                cp.corner_radius = 8.f;
                if (s.size() == 4) fails += check("solano4", s, root, cp, out);
            }
        }
    }
    // the user's map: Buenos Aires, tile -10652/-6721, five one-way roads (11391 11393 11395 11397 10066)
    {
        const auto tile = root / "maps" / "Buenos Aires" / "tile_-10652_-6721.map";
        if (std::filesystem::exists(tile)) {
            if (const auto td = map::load_map_tile(tile, root)) {
                std::vector<map::SplineInst> s;
                for (const auto& sp : td->splines)
                    if (sp.id == 11391 || sp.id == 11393 || sp.id == 11395 || sp.id == 11397 || sp.id == 10066) s.push_back(sp);
                std::printf("baires splines %zu\n", s.size());
                for (const auto& sp : s)
                    std::printf("  spline %d at (%.2f %.2f %.2f) hdg %.1f len %.2f r %.2f skew %.2f/%.2f mirror %d %s\n", sp.id,
                                sp.position.x, sp.position.y, sp.position.z, sp.heading_deg, sp.length, sp.radius, sp.skew_start,
                                sp.skew_end, sp.mirror ? 1 : 0, sp.sli_path.filename().string().c_str());
                editor::JunctionParams cp = prm;
                cp.crossings = true;
                cp.corner_radius = 8.f;
                if (s.size() == 5) fails += check("baires5", s, root, cp, out);
                if (s.size() == 5) {
                    editor::JunctionParams ap = cp;
                    ap.raised_crossings = true;
                    ap.lane_arrows = true;
                    ap.yellow_box = true;
                    fails += check("baires5_all", s, root, ap, out);
                }
                // the same roads as a roundabout: the sidewalk round the outside, never over the ring
                editor::JunctionParams rp = cp;
                rp.kind = 1;
                rp.ring_radius = 14.f;
                if (s.size() == 5) fails += check("baires5_ring", s, root, rp, out);
                // Buenos Aires streets (5 m sidewalks) round a small ring, one each way
                const auto cl8 = root / "Splines" / "Buenos Aires - Splines" / "Avenidas" / "Cl_8m_1C_Normal_1W.sli";
                const auto cl11 = root / "Splines" / "Buenos Aires - Splines" / "Avenidas" / "Cl_11m_1W_v2.sli";
                if (std::filesystem::exists(cl8) && std::filesystem::exists(cl11)) {
                    for (const float rr : {6.f, 10.f, 16.f}) {
                        std::vector<map::SplineInst> q;
                        q.push_back(road(cl11, 22.f, 0.f, 90.f, 40.f, false, 501));
                        q.push_back(road(cl8, 0.f, 22.f, 0.f, 40.f, true, 502));
                        q.push_back(road(cl11, -62.f, 0.f, 90.f, 40.f, false, 503));
                        q.push_back(road(cl8, 0.f, -22.f, 180.f, 40.f, false, 504));
                        editor::JunctionParams qp = rp;
                        qp.ring_radius = rr;
                        fails += check(("baires_ring" + std::to_string(static_cast<int>(rr))).c_str(), q, root, qp, out);
                    }
                }
            }
        }
        if (std::getenv("JBAIRES")) {
            std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
            return fails ? 1 : 0;
        }
    }
    // on a hill: a smooth ramp, paths on it
    g_slope_checks = true;
    {
        auto graded = [](map::SplineInst s, float z, float g) {
            s.position.z = z;
            s.start_grad = s.end_grad = g;
            return s;
        };
        // T: the avenue climbs 7 % to the east, the side road falls 4 % to the south
        std::vector<map::SplineInst> s;
        s.push_back(graded(road(wide, 16.f, 0.f, 90.f, 40.f, false, 111), 1.12f, 7.f));
        s.push_back(graded(road(wide, -16.f, 0.f, 270.f, 40.f, false, 112), -1.12f, -7.f));
        s.push_back(graded(road(narrow, 0.f, -14.f, 180.f, 40.f, false, 113), -0.2f, -4.f));
        fails += check("tee_hill", s, root, prm, out);
        // 4-way on a tilted plane z = 0.05 x + 0.08 y
        std::vector<map::SplineInst> c;
        c.push_back(graded(road(narrow, 12.f, 0.f, 90.f, 40.f, false, 121), 0.6f, 5.f));
        c.push_back(graded(road(narrow, 0.f, 12.f, 0.f, 40.f, false, 122), 0.96f, 8.f));
        c.push_back(graded(road(narrow, -52.f, 0.f, 90.f, 40.f, false, 123), -2.6f, 5.f));
        c.push_back(graded(road(narrow, 0.f, -12.f, 180.f, 40.f, true, 124), -0.96f, -8.f));
        editor::JunctionParams cp = prm;
        cp.crossings = true;
        fails += check("cross4_hill", c, root, cp, out);
        // a ring on a 6 % hill to the north
        std::vector<map::SplineInst> g;
        g.push_back(graded(road(narrow, 30.f, 0.f, 90.f, 40.f, false, 131), 0.f, 0.f));
        g.push_back(graded(road(narrow, 0.f, 30.f, 0.f, 40.f, false, 132), 1.8f, 6.f));
        g.push_back(graded(road(narrow, -30.f, 0.f, 270.f, 40.f, false, 133), 0.f, 0.f));
        g.push_back(graded(road(narrow, 0.f, -70.f, 0.f, 40.f, false, 134), -4.2f, 6.f));
        editor::JunctionParams rp = prm;
        rp.kind = 1;
        rp.ring_radius = 18.f;
        fails += check("ring4_hill", g, root, rp, out);
        // a level crossing: a road over a double track (the plate flush with the rail heads)
        const auto rail = root / "Splines" / "1942ertan_Spline" / "Rail" / "railx2.sli";
        if (std::filesystem::exists(rail)) {
            std::vector<map::SplineInst> lc;
            lc.push_back(road(narrow, 10.f, 0.f, 90.f, 40.f, false, 151));
            lc.push_back(road(narrow, -10.f, 0.f, 270.f, 40.f, false, 152));
            lc.push_back(road(rail, 0.f, 10.f, 0.f, 60.f, false, 153));
            lc.push_back(road(rail, 0.f, -10.f, 180.f, 60.f, false, 154));
            editor::JunctionParams lp = prm;
            const auto rr = editor::build_junction(lc, root, lp);
            if (rr.error.empty()) {
                // the plate where the tracks enter: as high as the rails' paths
                float worst = 0.f;
                for (const auto& p : rr.paths) {
                    if (p.typ < 2 || !p.first) continue;
                    const auto z = plate_z(rr, p.x + rr.cx, p.y + rr.cy);
                    if (z) worst = (std::max)(worst, std::fabs(*z - (p.z + rr.cz)));
                }
                std::printf("== level_crossing\n  rail paths vs plate at the mouths: %.3f m  %s\n", worst,
                            worst < 0.08f ? "OK" : "BAD");
                if (worst >= 0.08f) ++fails;
            }
            fails += check("level_crossing", lc, root, lp, out);
        }
        // 8 m roads at very different heights (str_2spur_8m_sedan1): one smooth ramp, no steps
        const auto sedan = root / "Splines" / "ADDON_PalmaDeMallorca_AERO" / "str_2spur_8m_sedan1.sli";
        if (std::filesystem::exists(sedan)) {
            g_bend_max = 13.f;
            std::vector<map::SplineInst> t;
            t.push_back(graded(road(sedan, 14.f, 0.f, 90.f, 40.f, false, 141), 2.5f, 6.f));
            t.push_back(graded(road(sedan, -14.f, 0.f, 270.f, 40.f, false, 142), -1.5f, -3.f));
            t.push_back(graded(road(sedan, 2.f, -15.f, 170.f, 40.f, false, 143), 0.6f, -5.f));
            fails += check("tee_steep_sedan", t, root, prm, out);
            editor::JunctionParams cp2 = prm;
            cp2.crossings = true;
            std::vector<map::SplineInst> u = t;
            u.push_back(graded(road(sedan, -1.f, 15.f, 5.f, 40.f, false, 144), 1.4f, 4.f));
            fails += check("cross4_steep_sedan", u, root, cp2, out);
            editor::JunctionParams rp2 = prm;
            rp2.kind = 1;
            rp2.ring_radius = 10.f;
            fails += check("ring4_steep_sedan", u, root, rp2, out);
            g_bend_max = 8.f;
        }
    }
    // lane options and traffic lights
    g_slope_checks = false;
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(narrow, 12.f, 0.f, 90.f, 40.f, false, 201));
        s.push_back(road(narrow, 0.f, 12.f, 0.f, 40.f, false, 202));
        s.push_back(road(narrow, -52.f, 0.f, 90.f, 40.f, false, 203));
        s.push_back(road(narrow, 0.f, -12.f, 180.f, 40.f, true, 204));
        editor::JunctionParams cp = prm;
        cp.crossings = true;
        cp.signals.enabled = true;
        for (int li = 0; li < 6; ++li) cp.lane_opts.push_back({201, li, 0.f, -1, 0, 0.f});
        cp.lane_opts[0].width = 4.5f;
        cp.lane_opts[1].width = 2.2f;
        fails += check("cross4_tl", s, root, cp, out);
        cp.signals.pair_opposite = false;
        cp.signals.cycle_max = 60.f; // 4 stages x 20 s do not fit: the cycle grows
        fails += check("cross4_tl_seq", s, root, cp, out);
        std::vector<map::SplineInst> t;
        t.push_back(road(wide, 16.f, 0.f, 90.f, 40.f, false, 211));
        t.push_back(road(wide, -16.f, 0.f, 270.f, 40.f, false, 212));
        t.push_back(road(narrow, 0.f, -14.f, 180.f, 40.f, false, 213));
        editor::JunctionParams tp = prm;
        tp.crossings = true;
        tp.signals.enabled = true;
        tp.signals.shares = {0.6f, 0.2f, 0.2f};
        fails += check("tee_tl", t, root, tp, out);
        tp.signals.turn_arrows = false;
        tp.signals.shares = {0.6f, 0.4f};
        fails += check("tee_tl_noarrow", t, root, tp, out);
    }
    fails += scenarios60(root, out);
    fails += scenarios_photos(root, out);
    fails += steep_cases(root, out);
    fails += lane_spline_cases(root, out);
    fails += loose_lanes_case(root, out);
    fails += turn_back_case(root);
    fails += one_way_lights_case(root);
    fails += ground_case(root);
    fails += real_case(root);
    fails += metrobus_case(root);
    fails += midblock_case(root);
    fails += posts_case(root);
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
