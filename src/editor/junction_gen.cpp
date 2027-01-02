#include "omsi/junction_gen.hpp"
#include "omsi/utf8_win32.hpp"
#include "editor/junction_plate.hpp"
#include "editor/junction_posts.hpp"

#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "editor/post_share.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

// Geometry frame: the editor's (x east, y north, z up). OMSI headings: 0 = +y, clockwise; a positive radius
// turns right; a spline's lateral offset is to the right of its direction (evaluate_spline).

namespace omsi::editor {
namespace {

constexpr float kPi = 3.14159265358979f;

struct V2 {
    float x = 0.f, y = 0.f;
};
V2 operator+(V2 a, V2 b) { return {a.x + b.x, a.y + b.y}; }
V2 operator-(V2 a, V2 b) { return {a.x - b.x, a.y - b.y}; }
V2 operator*(V2 a, float s) { return {a.x * s, a.y * s}; }
float dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
float cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }
float vlen(V2 a) { return std::sqrt(dot(a, a)); }
V2 unit(V2 a) {
    const float l = vlen(a);
    return l > 1e-9f ? a * (1.f / l) : V2{0.f, 1.f};
}
V2 right_of(V2 d) { return {d.y, -d.x}; }
V2 dir_of(float h_rad) { return {std::sin(h_rad), std::cos(h_rad)}; }
float heading_of(V2 d) { return std::atan2(d.x, d.y); }
V2 polar(float a) { return {std::cos(a), std::sin(a)}; }
float ang_of(V2 v) { return std::atan2(v.y, v.x); }
float wrap_pi(float a) {
    while (a > kPi) a -= 2.f * kPi;
    while (a < -kPi) a += 2.f * kPi;
    return a;
}
float wrap_2pi(float a) {
    while (a < 0.f) a += 2.f * kPi;
    while (a >= 2.f * kPi) a -= 2.f * kPi;
    return a;
}

struct LaneDesc {
    float u = 0.f, h = 0.f, width = 3.f;
    int typ = 0;
    bool in = false, out = false;
    float lat_raw = 0.f; // the .sli's lateral (what evaluate_spline takes)
    int sli = -1;        // index of the path in the .sli (a lane of another spline of the same road: a key >= 1000)
    // a lane of another spline that makes one road with this arm's (an invisible / [onlyeditor] lane spline, a
    // road's other half): that spline, its own lane there (lateral, height, .sli path), its end at the junction
    const map::SplineInst* src = nullptr;
    float src_lat = 0.f, src_h = 0.f, src_along = 0.f;
    int src_sli = -1;
    V2 src_d{};
    bool bus = false; // a bus lane (a metrobus): the map keeps cars off it
    // an extra lane made on the plate (a turn pocket, a metrobus' exit): it leaves lane pocket_src (index in the
    // arm's lanes) just past the mouth and runs where the road's lane `closed` came in; that lane gets no links
    int pocket_src = -1;
    bool closed = false;
};

struct Strip {
    float u0 = 0.f, u1 = 0.f, zmin = 0.f, zmax = 0.f;
    int mat = -1;
    float su = 0.25f, sv = 0.25f;
    float uv_lo = 0.f, uv_hi = 1.f; // the texture's u at u0 / at u1 (what the spline's mesh puts there)
    float uv_zlo = 0.f, uv_zhi = 1.f; // the texture's u at the lowest / highest point (a kerb face: foot / top)
};

struct Arm {
    const map::SplineInst* sp = nullptr;
    std::shared_ptr<const spline::SplineDefinition> def;
    bool at_start = true;
    float along = 0.f;
    float k = 1.f; // world u (right of the outward direction) = k * spline lateral
    V2 E, d, r;
    float ang = 0.f;
    float zr = 0.f;
    float road_l = -3.f, road_r = 3.f, side_l = -3.f, side_r = 3.f;
    float kerb_l = 0.f, kerb_r = 0.f;
    // a raised strip between the carriageways of one spline (an avenue's median, grass or sidewalk): its edges
    // across (u) and how high it stands over the road
    bool median = false;
    float med_l = 0.f, med_r = 0.f, med_h = 0.15f;
    bool profiled = false;
    std::vector<LaneDesc> lanes;
    int mat_road = -1, mat_side = -1;
    float road_su = 0.25f, road_sv = 0.1f, side_su = 0.5f, side_sv = 0.5f;
    // the sidewalk strip's texture across, as the spline maps it: u at its kerb-side edge, at its outer edge
    float side_uvk = 0.f, side_uvo = 1.f, side_w = 1.f;
    // the kerb face as the spline textures it: material, u at its foot / top, v per metre along
    int mat_kerb = -1;
    float kerb_uv0 = 0.f, kerb_uv1 = 1.f, kerb_sv = 0.25f;

    bool mesh_only = false;               // a drawn road without paths of its own (its lanes from other splines)
    bool mixed_bus = false;               // bus lanes beside lanes for everybody (a metrobus in an avenue)
    bool bus_inner = false;               // ... the bus lanes in the middle (crossed by the turns across)
    float pocket_t = 0.f;                 // an extra lane: where it is apart (m in from the mouth, past its taper)
    std::vector<std::int32_t> members;    // the splines that make this one road (this one first)
    float skew = 0.f; // mitre of the spline's end at the junction (the end edge is slanted like the spline's mesh)
    // the carriageway's top surface across the mouth (u, z above the spline axis), from the profile: follows a
    // crowned / cambered road ("panza") instead of one flat height
    std::vector<std::pair<float, float>> surf;

    float along_at(float u) const {
        const float lat = u * k;
        return along + skew * (sp->mirror ? -lat : lat);
    }
    float surf_z(float u) const {
        if (surf.empty()) return zr;
        if (u <= surf.front().first) return surf.front().second;
        if (u >= surf.back().first) return surf.back().second;
        for (std::size_t i = 1; i < surf.size(); ++i)
            if (u <= surf[i].first) {
                const float du = surf[i].first - surf[i - 1].first;
                const float t = du > 1e-5f ? (u - surf[i - 1].first) / du : 0.f;
                return surf[i - 1].second + (surf[i].second - surf[i - 1].second) * t;
            }
        return surf.back().second;
    }
    float zat(float u, float h) const { return spline::evaluate_spline(*sp, along_at(u), u * k, h).z; }
    // the road surface height of the spline at u across the mouth (what its mesh shows there)
    float zsurf(float u) const { return zat(u, surf_z(u)); }
    // how the road surface climbs going out of the junction along this road at u (rise per metre)
    float zslope_out(float u) const {
        const float ds = (std::min)(1.f, (std::max)(0.05f, sp->length * 0.25f));
        const float a0 = along_at(u);
        const float a1 = (std::clamp)(a0 + (at_start ? ds : -ds), 0.f, sp->length);
        if (std::fabs(a1 - a0) < 1e-3f) return 0.f;
        const float z1 = spline::evaluate_spline(*sp, a1, u * k, surf_z(u)).z;
        return (z1 - zsurf(u)) / std::fabs(a1 - a0);
    }
    V2 xy(float u) const {
        if (skew == 0.f) return E + r * u;
        const auto s = spline::evaluate_spline(*sp, along_at(u), u * k, 0.f);
        return {s.x, s.y};
    }
};

// A raised strip between the carriageways (an avenue's median, a grass verge with or without kerbs): its top is no
// road. Read as road (a flat strip over the lanes' range), the junction's surface was held at the strip's height
// across that part of every mouth and the middle of the crossing came out raised for nothing - a grass median a
// few decimetres up lifted the whole plate. The road surface runs across at the carriageways' level instead (the
// median itself is laid by the junction at road + med_h). Gaps: the median as read / set by hand, and any 1 m+
// between car lanes.
void level_surf_between_lanes(Arm& a) {
    if (a.surf.size() < 2) return;
    static const bool s_off = [] { // (A/B: OMSI_JUNC_KEEP_MEDIAN_TOP=1 reads the strip's top as road, as before)
        const char* e = std::getenv("OMSI_JUNC_KEEP_MEDIAN_TOP");
        return e && *e && *e != '0';
    }();
    if (s_off) return;
    std::vector<std::pair<float, float>> ce;
    for (const auto& ln : a.lanes)
        if (ln.typ == 0) ce.push_back({ln.u - 0.5f * ln.width, ln.u + 0.5f * ln.width});
    std::sort(ce.begin(), ce.end());
    std::vector<std::pair<float, float>> merged;
    for (const auto& iv : ce) {
        if (!merged.empty() && iv.first <= merged.back().second) merged.back().second = (std::max)(merged.back().second, iv.second);
        else merged.push_back(iv);
    }
    // (a gap between lanes is a raised strip only where it stands well over the lanes: a crowned road between two
    // wide-apart lanes rises a few centimetres and stays road - 8 cm; a median read as such, 3 cm)
    struct Gap {
        float lo, hi, rise;
    };
    std::vector<Gap> gaps;
    for (std::size_t i = 1; i < merged.size(); ++i)
        if (merged[i].first - merged[i - 1].second >= 1.f) gaps.push_back({merged[i - 1].second, merged[i].first, 0.08f});
    if (a.median && a.med_r - a.med_l > 0.3f) gaps.push_back({a.med_l, a.med_r, 0.03f});
    if (gaps.empty()) return;
    std::vector<std::pair<float, float>> keep;
    keep.reserve(a.surf.size());
    for (const auto& q : a.surf) {
        bool drop = false;
        for (const auto& g : gaps) {
            if (q.first <= g.lo + 0.01f || q.first >= g.hi - 0.01f) continue;
            // the road's level either side (a little into the lanes: past a kerb's foot)
            const float zl = a.surf_z(g.lo - 0.25f), zr = a.surf_z(g.hi + 0.25f);
            const float zi = zl + (zr - zl) * (q.first - g.lo) / (std::max)(g.hi - g.lo, 1e-3f);
            if (q.second > zi + g.rise) drop = true;
        }
        if (!drop) keep.push_back(q);
    }
    if (keep.size() >= 2 && keep.size() < a.surf.size()) a.surf.swap(keep);
}

struct Corner {
    std::vector<V2> a, c, b; // straight along A, curve, straight along B (A -> B)
    bool fillet = false;
    float radius = 0.f;
};

// Kerb corner between A's left edge line (through Pa, along dA) and B's right edge line (Pb, dB):
// a fillet of radius <= R when the lines meet inward of both mouths, else a straight edge.
Corner corner_fillet(V2 Pa, V2 dA, V2 Pb, V2 dB, float R_user, bool curve_fallback = true) {
    Corner out;
    const float cr = cross(dA, dB);
    float phi = std::atan2(cr, dot(dA, dB));
    if (phi < 0.f) phi += 2.f * kPi;
    if (phi > 0.12f && phi < kPi - 0.12f && std::fabs(cr) > 1e-4f) {
        const V2 D = Pb - Pa;
        const float t = cross(D, dB) / cr;
        const float s = cross(D, dA) / cr;
        const V2 X = Pa + dA * t;
        const float tA = -t, tB = -s;
        if (tA > 0.05f && tB > 0.05f) {
            const float th = std::tan(phi * 0.5f);
            const float R = (std::min)(R_user, (std::min)(tA, tB) * th * 0.98f);
            if (R > 0.2f) {
                const float T = R / th;
                const V2 Ta = X + dA * T, Tb = X + dB * T;
                const V2 O = X + unit(dA + dB) * (R / std::sin(phi * 0.5f));
                out.a = {Pa, Ta};
                const V2 va = Ta - O, vb = Tb - O;
                const float a0 = ang_of(va);
                const float sweep = std::atan2(cross(va, vb), dot(va, vb));
                const int n = (std::max)(6, static_cast<int>(std::fabs(sweep) / (kPi / 36.f)) + 1);
                for (int i = 0; i <= n; ++i)
                    out.c.push_back(O + polar(a0 + sweep * static_cast<float>(i) / static_cast<float>(n)) * R);
                out.b = {Tb, Pb};
                out.fillet = true;
                out.radius = R;
                return out;
            }
        }
    }
    // the edges do not meet in front of both mouths (two roads in line, a narrowing, a sharp angle): a smooth
    // curve leaving A along the road and entering B along it, instead of a straight edge across
    out.a = {Pa, Pa};
    out.b = {Pb, Pb};
    if (!curve_fallback) {
        out.c = {Pa, Pb};
        return out;
    }
    const float k = 0.42f * vlen(Pb - Pa);
    const V2 c1 = Pa - dA * k, c2 = Pb - dB * k;
    for (int i = 0; i <= 24; ++i) {
        const float t = static_cast<float>(i) / 24.f, s = 1.f - t;
        out.c.push_back(Pa * (s * s * s) + c1 * (3.f * s * s * t) + c2 * (3.f * s * t * t) + Pb * (t * t * t));
    }
    return out;
}

// Pa -> Pb along two edge lines that meet in a sharp corner (no curve): the outer edge of a sidewalk or a
// pedestrian walk round a corner too tight for a fillet. When the corner point lies over one of the roads
// (beyond its mouth), the other edge stops at that mouth's line.
// With an apex (the kerb's own corner) and a reach, a miter limit: two roads at a sharp angle put the meeting
// point of the outer edges far out (a long thin wedge of sidewalk between them); past `reach` beyond the apex the
// corner is cut square across instead.
std::vector<V2> corner_sharp_raw(V2 Pa, V2 dA, V2 Pb, V2 dB) {
    const float cr = cross(dA, dB);
    if (std::fabs(cr) < 1e-4f) return {Pa, Pb};
    const V2 D = Pb - Pa;
    const float t = cross(D, dB) / cr; // X = Pa + dA t
    const float s = cross(D, dA) / cr; // X = Pb + dB s
    if (t <= 0.f && s <= 0.f && -t < 40.f && -s < 40.f) return {Pa, Pa + dA * t, Pb};
    if (t > 0.f && s <= 0.f) {
        const V2 rA = right_of(dA);
        const float c2 = cross(dB, rA);
        if (std::fabs(c2) > 1e-4f) {
            const float u = cross(Pa - Pb, rA) / c2;
            if (u <= 0.f && u > -40.f) return {Pa, Pb + dB * u, Pb};
        }
    }
    if (s > 0.f && t <= 0.f) {
        const V2 rB = right_of(dB);
        const float c2 = cross(dA, rB);
        if (std::fabs(c2) > 1e-4f) {
            const float u = cross(Pb - Pa, rB) / c2;
            if (u <= 0.f && u > -40.f) return {Pa, Pa + dA * u, Pb};
        }
    }
    return {Pa, Pb};
}

// With an apex (the kerb's own corner) and a reach, a miter limit: two roads at a sharp angle put the meeting
// point of the outer edges far out (a long thin wedge of sidewalk between them); past `reach` beyond the apex the
// corner is cut square across instead.
std::vector<V2> corner_sharp(V2 Pa, V2 dA, V2 Pb, V2 dB, const V2* apex = nullptr, float reach = 0.f) {
    auto pl = corner_sharp_raw(Pa, dA, Pb, dB);
    if (!apex || reach <= 0.f || pl.size() != 3) return pl;
    const V2 M = pl[1];
    if (vlen(M - *apex) <= reach * 1.6f) return pl;
    const V2 nrm = unit(M - *apex);
    const float lim = (std::max)(reach, (std::max)(dot(Pa - *apex, nrm), dot(Pb - *apex, nrm)));
    // where P -> M crosses the cut line (P itself when it is already beyond it)
    auto cut = [&](V2 P) {
        const float dp = dot(P - *apex, nrm), dm = dot(M - *apex, nrm);
        if (dm - dp < 1e-4f) return P;
        const float f = std::clamp((lim - dp) / (dm - dp), 0.f, 1.f);
        return P + (M - P) * f;
    };
    const V2 ca = cut(Pa), cb = cut(Pb);
    std::vector<V2> out{Pa};
    if (vlen(ca - Pa) > 0.05f) out.push_back(ca);
    if (vlen(cb - ca) > 0.05f) out.push_back(cb);
    if (vlen(Pb - out.back()) > 0.05f) out.push_back(Pb);
    if (out.size() < 2) out.push_back(Pb);
    return out;
}

V2 bezier(V2 a, V2 k, V2 b, float t) {
    const float s = 1.f - t;
    return a * (s * s) + k * (2.f * s * t) + b * (t * t);
}

// Roundabout kerb between A's left edge and B's right edge: straight in, flare onto the ring of radius Ro,
// along the ring (anticlockwise, the order the corners are walked in) and flare out into B.
Corner corner_ring(V2 Pa, V2 dA, V2 Pb, V2 dB, V2 C, float Ro, float flare) {
    Corner out;
    auto hit = [&](V2 P, V2 d, float& t) {
        const V2 q = P - C;
        const float b = dot(q, d);
        const float c = dot(q, q) - Ro * Ro;
        const float disc = b * b - c;
        t = disc >= 0.f ? b - std::sqrt(disc) : b;
        t = (std::max)(t, 0.f);
        return P - d * t;
    };
    float ta = 0.f, tb = 0.f;
    const V2 Ia = hit(Pa, dA, ta), Ib = hit(Pb, dB, tb);
    const float th_a = ang_of(Ia - C), th_b = ang_of(Ib - C);
    const float span = wrap_2pi(th_b - th_a);
    // a small ring between wide streets: A's and B's edges cross before either reaches the ring, so the ring has
    // no kerb of its own between them (walking it anticlockwise from Ia to Ib went nearly all the way round, and
    // the sidewalk was laid over the whole roundabout). The two edges meet in an ordinary corner instead.
    {
        const float cr = cross(dA, dB);
        bool edges_meet_first = false;
        if (std::fabs(cr) > 1e-4f) {
            const V2 D = Pb - Pa;
            const float tA = -cross(D, dB) / cr, tB = -cross(D, dA) / cr; // X = Pa - dA tA = Pb - dB tB
            edges_meet_first = tA > 0.05f && tB > 0.05f && (tA <= ta + 0.05f || tB <= tb + 0.05f);
        }
        if (edges_meet_first || span > 1.5f * kPi) return corner_fillet(Pa, dA, Pb, dB, (std::max)(0.5f, flare));
    }
    const float fa = (std::min)(flare, ta), fb = (std::min)(flare, tb);
    const float ga = (std::min)(flare / Ro, span * 0.4f), gb = (std::min)(flare / Ro, span * 0.4f);
    const V2 Sa = Pa - dA * (ta - fa), Sb = Pb - dB * (tb - fb);
    const V2 Ka = C + unit(Ia - C) * Ro, Kb = C + unit(Ib - C) * Ro;
    const V2 Ea = C + polar(th_a + ga) * Ro, Eb = C + polar(th_b - gb) * Ro;
    out.a = {Pa, Sa};
    for (int i = 0; i <= 8; ++i) out.c.push_back(bezier(Sa, Ka, Ea, static_cast<float>(i) / 8.f));
    const float arc = span - ga - gb;
    if (arc > 1e-3f) {
        const int n = (std::max)(2, static_cast<int>(arc / (kPi / 48.f)) + 1);
        for (int i = 1; i < n; ++i)
            out.c.push_back(C + polar(th_a + ga + arc * static_cast<float>(i) / static_cast<float>(n)) * Ro);
    }
    for (int i = 0; i <= 8; ++i) out.c.push_back(bezier(Eb, Kb, Sb, static_cast<float>(i) / 8.f));
    out.b = {Sb, Pb};
    out.fillet = true;
    out.radius = Ro;
    return out;
}

std::vector<V2> resample(const std::vector<V2>& pl, int n) {
    std::vector<V2> out;
    if (pl.empty()) return out;
    std::vector<float> acc(pl.size(), 0.f);
    for (std::size_t i = 1; i < pl.size(); ++i) acc[i] = acc[i - 1] + vlen(pl[i] - pl[i - 1]);
    const float L = acc.back();
    for (int i = 0; i < n; ++i) {
        const float s = n > 1 ? L * static_cast<float>(i) / static_cast<float>(n - 1) : 0.f;
        std::size_t j = 1;
        while (j < pl.size() && acc[j] < s) ++j;
        if (j >= pl.size() || L < 1e-5f) {
            out.push_back(L < 1e-5f ? pl.front() : pl.back());
            continue;
        }
        const float seg = acc[j] - acc[j - 1];
        const float t = seg > 1e-6f ? (s - acc[j - 1]) / seg : 0.f;
        out.push_back(pl[j - 1] + (pl[j] - pl[j - 1]) * t);
    }
    return out;
}

// corner pieces resampled with fixed counts (a sidewalk strip pairs the kerb and the outer edge point by point)
std::vector<V2> corner_points(const Corner& c, int na, int nc, int nb) {
    std::vector<V2> out;
    auto add = [&](const std::vector<V2>& v) {
        for (const auto& p : v) out.push_back(p);
    };
    auto a = resample(c.a, na), cc = resample(c.c, nc), b = resample(c.b, nb);
    add(a);
    if (!cc.empty()) cc.erase(cc.begin());
    add(cc);
    if (!b.empty()) b.erase(b.begin());
    add(b);
    return out;
}

// the line `wA` (start) .. `wB` (end) to the right of a polyline walked A -> B round the plate (the sidewalk side):
// the outer edge of a roundabout's sidewalk / its pedestrian lane, parallel to the kerb. (Built as a second ring
// of the same shape, it bulged and pinched between the arms.) A step that would fold back stays put.
std::vector<V2> offset_right(const std::vector<V2>& pl, float wA, float wB) {
    const std::size_t m = pl.size();
    std::vector<V2> out(pl);
    if (m < 2) return out;
    std::vector<float> s(m, 0.f);
    for (std::size_t j = 1; j < m; ++j) s[j] = s[j - 1] + vlen(pl[j] - pl[j - 1]);
    const float total = (std::max)(s.back(), 1e-3f);
    V2 t_prev = unit(pl[1] - pl[0]);
    for (std::size_t j = 0; j < m; ++j) {
        const V2 dv = pl[(std::min)(j + 1, m - 1)] - pl[j > 0 ? j - 1 : 0];
        const V2 t = vlen(dv) > 1e-5f ? unit(dv) : t_prev;
        t_prev = t;
        out[j] = pl[j] + right_of(t) * (wA + (wB - wA) * (s[j] / total));
    }
    for (std::size_t j = 1; j < m; ++j)
        if (dot(out[j] - out[j - 1], pl[j] - pl[j - 1]) < 0.f) out[j] = out[j - 1];
    // an offset wider than the kerb's bend (a small roundabout's flares, two arms close together) folds back over
    // itself: the strip then swept over the ring and the island. Every loop collapses to the point where the edge
    // crosses itself (the farthest crossing first), so the outer edge never doubles back over the carriageway.
    auto hit = [](V2 p0, V2 p1, V2 q0, V2 q1, V2& X) {
        const V2 r = p1 - p0, s = q1 - q0;
        const float den = cross(r, s);
        if (std::fabs(den) < 1e-7f) return false;
        const float t = cross(q0 - p0, s) / den, u = cross(q0 - p0, r) / den;
        if (t < 0.f || t > 1.f || u < 0.f || u > 1.f) return false;
        X = p0 + r * t;
        return true;
    };
    for (std::size_t i = 0; i + 2 < m; ++i) {
        for (std::size_t j = m - 2; j > i + 1; --j) {
            V2 X{};
            if (vlen(out[i + 1] - out[i]) < 1e-5f || vlen(out[j + 1] - out[j]) < 1e-5f) continue;
            if (!hit(out[i], out[i + 1], out[j], out[j + 1], X)) continue;
            for (std::size_t k = i + 1; k <= j; ++k) out[k] = X;
            i = j - 1;
            break;
        }
    }
    return out;
}

std::vector<V2> polyline_of(const Corner& c) {
    std::vector<V2> out;
    auto add = [&](const std::vector<V2>& v) {
        for (const auto& p : v)
            if (out.empty() || vlen(p - out.back()) > 0.02f) out.push_back(p);
    };
    add(c.a);
    add(c.c);
    add(c.b);
    return out;
}

// --- biarc between two poses: up to two [path] arcs, joined exactly ---
struct Pose {
    V2 p;
    V2 t; // unit tangent
    float z = 0.f;
};

void arc_path(V2 P, V2 T, V2 Q, JunctionPath& out) {
    const V2 c = Q - P;
    const float cl = vlen(c);
    const float cr = cross(T, c);
    out.x = P.x;
    out.y = P.y;
    out.heading_deg = heading_of(T) * (180.f / kPi);
    if (std::fabs(cr) < 1e-4f * (std::max)(cl, 1.f) || cl < 1e-4f) {
        out.radius = 0.f;
        out.length = (std::max)(cl, 0.01f);
        // a straight that has to start along the chord
        out.heading_deg = heading_of(unit(c)) * (180.f / kPi);
        return;
    }
    const float R_math = (cl * cl) / (2.f * cr); // > 0 turns left (anticlockwise)
    const float half = std::atan2(std::fabs(cr), dot(T, c));
    out.radius = -R_math;
    out.length = std::fabs(R_math) * 2.f * half;
}

// points along paths laid by arc_path / biarc (every ~0.5 m)
std::vector<V2> sample_paths(const std::vector<JunctionPath>& ps) {
    std::vector<V2> out;
    for (const auto& p : ps) {
        const float h = p.heading_deg * (kPi / 180.f);
        const V2 P{p.x, p.y}, T{std::sin(h), std::cos(h)};
        const int n = (std::max)(2, static_cast<int>(std::ceil(p.length / 0.5f)));
        for (int i = out.empty() ? 0 : 1; i <= n; ++i) {
            const float s = p.length * static_cast<float>(i) / static_cast<float>(n);
            if (std::fabs(p.radius) < 1e-3f) {
                out.push_back(P + T * s);
            } else {
                const float Rm = -p.radius; // > 0 turns left
                const V2 L{-T.y, T.x};
                const V2 O = P + L * Rm;
                const float a = s / Rm;
                const V2 q = P - O;
                out.push_back(O + V2{q.x * std::cos(a) - q.y * std::sin(a), q.x * std::sin(a) + q.y * std::cos(a)});
            }
        }
    }
    return out;
}

std::vector<JunctionPath> biarc(const Pose& a, const Pose& b, int typ, float width, int direction) {
    std::vector<JunctionPath> out;
    const V2 v = b.p - a.p;
    const V2 t = a.t + b.t;
    const float tt = dot(a.t, b.t);
    float dd = -1.f;
    const float denom = 2.f * (1.f - tt);
    if (std::fabs(denom) > 1e-5f) {
        const float vt = dot(v, t);
        const float disc = vt * vt + denom * dot(v, v);
        if (disc >= 0.f) dd = (-vt + std::sqrt(disc)) / denom;
    } else {
        const float vt1 = dot(v, b.t);
        if (vt1 > 1e-4f) dd = dot(v, v) / (4.f * vt1);
    }
    JunctionPath base{};
    base.typ = typ;
    base.width = width;
    base.direction = direction;
    if (!(dd > 1e-3f) || !std::isfinite(dd)) {
        JunctionPath p = base;
        arc_path(a.p, unit(v), b.p, p);
        p.z = a.z;
        const float g = (b.z - a.z) / (std::max)(p.length, 0.01f);
        p.grad_start = p.grad_end = g;
        out.push_back(p);
        return out;
    }
    const V2 J = (a.p + b.p) * 0.5f + (a.t - b.t) * (dd * 0.5f);
    JunctionPath p1 = base, p2 = base;
    arc_path(a.p, a.t, J, p1);
    const V2 Tm = unit((b.p - b.t * dd) - (a.p + a.t * dd));
    arc_path(J, Tm, b.p, p2);
    const float L = p1.length + p2.length;
    const float g = (b.z - a.z) / (std::max)(L, 0.01f);
    p1.z = a.z;
    p2.z = a.z + g * p1.length;
    p1.grad_start = p1.grad_end = p2.grad_start = p2.grad_end = g;
    if (p1.length > 0.02f) out.push_back(p1);
    if (p2.length > 0.02f) out.push_back(p2);
    if (out.empty()) out.push_back(p1);
    return out;
}

// A curve at each end joined by a straight (radius Ra at a, Rb at b, each to the left (+1) or the right (-1)): the second
// way of laying a link, when one curve runs over a kerb. Empty: those two circles have no such straight.
std::vector<JunctionPath> curve_line_curve(const Pose& a, const Pose& b, float Ra, float sa, float Rb, float sb, int typ, float width) {
    const auto left = [](V2 t) { return V2{-t.y, t.x}; };
    const V2 Ca = a.p + left(a.t) * (sa * Ra), Cb = b.p + left(b.t) * (sb * Rb);
    const V2 D = Cb - Ca;
    const float k = sb * Rb - sa * Ra, l2 = dot(D, D) - k * k;
    if (l2 < 0.25f) return {};
    const float L = std::sqrt(l2);
    // (D = u L + left(u) k)
    const V2 u = unit(D * L - left(D) * k);
    auto turn = [](V2 from, V2 to, float s) {
        const float w = wrap_2pi(s * (ang_of(to) - ang_of(from)));
        return w > 2.f * kPi - 0.01f ? 0.f : w;
    };
    const float wa = turn(a.t, u, sa), wb = turn(u, b.t, sb);
    if (wa > 2.3f || wb > 2.3f) return {}; // (no loops)
    const V2 P1 = Ca - left(u) * (sa * Ra), P2 = Cb - left(u) * (sb * Rb);
    const float len = wa * Ra + L + wb * Rb, g = (b.z - a.z) / (std::max)(len, 0.01f);
    std::vector<JunctionPath> out;
    float z = a.z;
    auto put = [&](V2 from, V2 t, V2 to, float l) {
        if (l < 0.05f) return;
        JunctionPath p{};
        arc_path(from, t, to, p);
        p.typ = typ;
        p.width = width;
        p.z = z;
        p.grad_start = p.grad_end = g;
        z += g * l;
        out.push_back(p);
    };
    put(a.p, a.t, P1, wa * Ra);
    put(P1, u, P2, L);
    put(P2, u, b.p, wb * Rb);
    return out;
}

// --- arms ---
bool build_arm(Arm& a, const std::vector<LaneDesc>* extra = nullptr) {
    const auto& sp = *a.sp;
    a.along = a.at_start ? 0.f : sp.length;
    a.skew = (std::clamp)(a.at_start ? sp.skew_start : sp.skew_end, -32.f, 32.f);
    const auto s = spline::evaluate_spline(sp, a.along, 0.f, 0.f);
    const V2 sd = dir_of(s.heading_rad);
    a.d = a.at_start ? sd : sd * -1.f;
    a.r = right_of(a.d);
    a.E = {s.x, s.y};
    a.k = (a.at_start ? 1.f : -1.f) * (sp.mirror ? -1.f : 1.f);
    a.ang = ang_of(a.d);
    const auto& def = *a.def;
    for (const auto& p : def.paths) {
        LaneDesc ln;
        ln.sli = static_cast<int>(&p - def.paths.data());
        ln.lat_raw = p.lateral;
        ln.u = p.lateral * a.k;
        ln.h = p.height;
        ln.width = p.width > 0.1f ? p.width : 3.f;
        ln.typ = p.typ;
        // the direction as the AI traffic reads it (mod_omsi_bus / openOMSI lanes.rs): 0 forward along the spline,
        // 1 backward, 2 both ways; a mirrored spline turns its cross-section over - each lane on the other side,
        // running the other way
        int dir = p.direction;
        if (sp.mirror && dir != 2) dir = dir == 1 ? 0 : 1;
        if (dir == 2) {
            ln.in = ln.out = true;
        } else {
            const bool outward = (dir == 0) == a.at_start;
            ln.out = outward;
            ln.in = !outward;
        }
        a.lanes.push_back(ln);
    }
    if (extra) a.lanes.insert(a.lanes.end(), extra->begin(), extra->end());
    // carriageway from the car / tram lanes, kerbs and sidewalks from the profile
    float cmin = 1e9f, cmax = -1e9f;
    for (const auto& ln : a.lanes)
        if (ln.typ != 1) {
            cmin = (std::min)(cmin, ln.u - ln.width * 0.5f);
            cmax = (std::max)(cmax, ln.u + ln.width * 0.5f);
        }
    if (cmin > cmax)
        for (const auto& ln : a.lanes) {
            cmin = (std::min)(cmin, ln.u - ln.width * 0.5f);
            cmax = (std::max)(cmax, ln.u + ln.width * 0.5f);
        }
    if (cmin > cmax) {
        cmin = -1.5f;
        cmax = 1.5f;
    }
    struct PP {
        float u, z;
    };
    std::vector<PP> pts;
    std::vector<Strip> strips;
    for (const auto& prof : def.profiles) {
        if (prof.size() < 2) continue;
        Strip st;
        st.u0 = 1e9f;
        st.u1 = -1e9f;
        st.zmin = 1e9f;
        st.zmax = -1e9f;
        for (const auto& pp : prof) {
            const float u = pp.x * a.k;
            pts.push_back({u, pp.z});
            if (u < st.u0) st.uv_lo = pp.uv_x;
            if (u > st.u1) st.uv_hi = pp.uv_x;
            if (pp.z < st.zmin) st.uv_zlo = pp.uv_x;
            if (pp.z > st.zmax) st.uv_zhi = pp.uv_x;
            st.u0 = (std::min)(st.u0, u);
            st.u1 = (std::max)(st.u1, u);
            st.zmin = (std::min)(st.zmin, pp.z);
            st.zmax = (std::max)(st.zmax, pp.z);
        }
        st.mat = prof.front().material_id;
        const float dx = std::fabs(prof.back().x - prof.front().x);
        const float duv = std::fabs(prof.back().uv_x - prof.front().uv_x);
        if (dx > 0.05f && duv > 1e-4f) st.su = duv / dx;
        st.sv = std::fabs(prof.front().y_tiling) > 1e-5f ? std::fabs(prof.front().y_tiling) : st.su;
        strips.push_back(st);
    }
    a.profiled = !pts.empty();
    if (!a.profiled) {
        a.road_l = cmin;
        a.road_r = cmax;
        a.side_l = cmin;
        a.side_r = cmax;
        for (const auto& ln : a.lanes)
            if (ln.typ == 1) {
                a.side_l = (std::min)(a.side_l, ln.u - ln.width * 0.5f);
                a.side_r = (std::max)(a.side_r, ln.u + ln.width * 0.5f);
            }
        return true;
    }
    a.zr = 1e9f;
    for (const auto& p : pts)
        if (p.u >= cmin - 0.05f && p.u <= cmax + 0.05f) a.zr = (std::min)(a.zr, p.z);
    if (a.zr > 1e8f) a.zr = 0.f;
    // carriageway surface: the profile strips lying over the lanes that are not steep (kerb faces are);
    // a crowned / cambered road keeps its shape instead of being read as "raised" (no road, no texture)
    auto road_strip = [&](const Strip& st) {
        const float ov = (std::min)(st.u1, cmax) - (std::max)(st.u0, cmin);
        const float w = st.u1 - st.u0;
        return w > 0.05f && ov > (std::min)(0.3f, 0.5f * w) && (st.zmax - st.zmin) < 0.25f * w + 0.05f;
    };
    {
        std::vector<std::pair<float, float>> sv;
        std::size_t si = 0;
        for (const auto& prof : def.profiles) {
            if (prof.size() < 2) continue;
            const Strip& st = strips[si++];
            if (!road_strip(st)) continue;
            for (const auto& pp : prof) sv.push_back({pp.x * a.k, pp.z});
        }
        std::sort(sv.begin(), sv.end());
        // one height per u: the top one (a strip edge shared by two strips appears twice); at the foot of a kerb the foot
        // (a median's edge read as road made the lanes beside it climb 15 cm towards it)
        for (const auto& q : sv) {
            if (!a.surf.empty() && std::fabs(q.first - a.surf.back().first) < 0.01f)
                a.surf.back().second = std::fabs(a.surf.back().second - q.second) > 0.06f ? (std::min)(a.surf.back().second, q.second)
                                                                                         : (std::max)(a.surf.back().second, q.second);
            else
                a.surf.push_back(q);
        }
    }
    const float edge_zr = a.surf_z(cmax), edge_zl = a.surf_z(cmin);
    const float thr_r = edge_zr + 0.06f, thr_l = edge_zl + 0.06f;
    const float thr = (std::min)(thr_l, thr_r);
    std::sort(pts.begin(), pts.end(), [](const PP& x, const PP& y) { return x.u < y.u || (x.u == y.u && x.z < y.z); });
    // walking out from the lanes, the carriageway ends at the first kerb face: a steep step up. A crowned road
    // ("panza") stands as high in the middle as the sidewalks do, so a plain height threshold from the lanes'
    // edge would read the gutter, the kerb and the sidewalk all as road.
    auto kerb_step = [](const PP& prev, const PP& p) {
        const float dz = p.z - prev.z, du = std::fabs(p.u - prev.u);
        return dz > 0.06f && du < (std::max)(0.3f, 2.f * dz);
    };
    a.road_r = cmax;
    float zedge_r = edge_zr;
    {
        const PP* prev = nullptr;
        for (const auto& p : pts) {
            if (p.u < cmax - 0.05f) continue;
            if (p.z <= thr_r && p.z >= edge_zr - 0.3f && !(prev && kerb_step(*prev, p))) {
                if (p.u >= a.road_r) {
                    a.road_r = p.u;
                    zedge_r = p.z;
                }
            } else
                break;
            prev = &p;
        }
    }
    std::vector<PP> rev = pts;
    std::sort(rev.begin(), rev.end(), [](const PP& x, const PP& y) { return x.u > y.u || (x.u == y.u && x.z < y.z); });
    a.road_l = cmin;
    float zedge_l = edge_zl;
    {
        const PP* prev = nullptr;
        for (const auto& p : rev) {
            if (p.u > cmin + 0.05f) continue;
            if (p.z <= thr_l && p.z >= edge_zl - 0.3f && !(prev && kerb_step(*prev, p))) {
                if (p.u <= a.road_l) {
                    a.road_l = p.u;
                    zedge_l = p.z;
                }
            } else
                break;
            prev = &p;
        }
    }
    const float sthr_r = (std::min)(thr_r, zedge_r + 0.06f), sthr_l = (std::min)(thr_l, zedge_l + 0.06f);
    a.side_r = a.road_r;
    a.side_l = a.road_l;
    float top_r = -1e9f, top_l = -1e9f;
    for (const auto& p : pts) {
        if (p.u > a.road_r + 0.02f && p.z > sthr_r) {
            a.side_r = (std::max)(a.side_r, p.u);
            top_r = (std::max)(top_r, p.z);
        } else if (p.u < a.road_l - 0.02f && p.z > sthr_l) {
            a.side_l = (std::min)(a.side_l, p.u);
            top_l = (std::max)(top_l, p.z);
        }
    }
    a.kerb_r = top_r > -1e8f ? (std::clamp)(top_r - (std::min)(zedge_r, a.surf_z(a.road_r)), 0.f, 0.35f) : 0.f;
    a.kerb_l = top_l > -1e8f ? (std::clamp)(top_l - (std::min)(zedge_l, a.surf_z(a.road_l)), 0.f, 0.35f) : 0.f;
    // textures: the asphalt strip under the first car lane, the widest raised flat strip for the sidewalks
    float lane_u = 0.5f * (cmin + cmax);
    for (const auto& ln : a.lanes)
        if (ln.typ == 0) {
            lane_u = ln.u;
            break;
        }
    float best_road = 1e9f, best_side = 0.f;
    for (const auto& st : strips) {
        if (road_strip(st) && st.u1 - st.u0 > 0.3f) {
            const float dist = (lane_u >= st.u0 && lane_u <= st.u1) ? 0.f
                                                                      : (std::min)(std::fabs(lane_u - st.u0), std::fabs(lane_u - st.u1));
            if (dist < best_road) {
                best_road = dist;
                a.mat_road = st.mat;
                a.road_su = st.su;
                a.road_sv = st.sv;
            }
        } else if (st.zmin > thr && st.zmax - st.zmin < 0.08f && st.u1 - st.u0 > best_side) {
            best_side = st.u1 - st.u0;
            a.mat_side = st.mat;
            a.side_su = st.su;
            a.side_sv = st.sv;
            a.side_w = st.u1 - st.u0;
            const bool left = 0.5f * (st.u0 + st.u1) < 0.5f * (cmin + cmax);
            a.side_uvk = left ? st.uv_hi : st.uv_lo; // (the edge nearer the road)
            a.side_uvo = left ? st.uv_lo : st.uv_hi;
        }
    }
    // the kerb: a steep strip standing at an edge of the carriageway
    for (const auto& st : strips) {
        const float w = st.u1 - st.u0, dz = st.zmax - st.zmin;
        if (dz < 0.04f || dz < 0.5f * w) continue;
        const float er = (std::min)(std::fabs(st.u0 - a.road_r), std::fabs(st.u1 - a.road_r));
        const float el = (std::min)(std::fabs(st.u0 - a.road_l), std::fabs(st.u1 - a.road_l));
        if ((std::min)(er, el) > 0.3f) continue;
        a.mat_kerb = st.mat;
        a.kerb_uv0 = st.uv_zlo;
        a.kerb_uv1 = st.uv_zhi;
        a.kerb_sv = st.sv;
        break;
    }
    // a median: two car lanes far apart with the profile raised between them (kerb faces at both sides)
    {
        std::vector<const LaneDesc*> cl;
        for (const auto& ln : a.lanes)
            if (ln.typ == 0) cl.push_back(&ln);
        std::sort(cl.begin(), cl.end(), [](const LaneDesc* x, const LaneDesc* y) { return x->u < y->u; });
        float best = 0.f;
        for (std::size_t i = 1; i < cl.size(); ++i) {
            // between the two lanes' middles (their .sli widths often overlap the median): raised points with a
            // kerb (a steep step) - a crowned road rises smoothly and is no median
            const float g0 = cl[i - 1]->u + 0.6f, g1 = cl[i]->u - 0.6f;
            if (g1 - g0 < 1.f) continue;
            float lo = 1e9f, hi = -1e9f, top = -1e9f;
            const float base = (std::min)(a.surf_z(cl[i - 1]->u), a.surf_z(cl[i]->u));
            bool step = false;
            const PP* prev = nullptr;
            for (const auto& p : pts) {
                if (p.u > g0 && p.u < g1) {
                    if (p.z > base + 0.06f) {
                        lo = (std::min)(lo, p.u);
                        hi = (std::max)(hi, p.u);
                        top = (std::max)(top, p.z);
                    }
                    if (prev && std::fabs(p.u - prev->u) < 0.25f && std::fabs(p.z - prev->z) > 0.06f) step = true;
                }
                prev = &p;
            }
            if (step && hi - lo > 0.5f && hi - lo > best) {
                best = hi - lo;
                a.median = true;
                a.med_l = lo;
                a.med_r = hi;
                a.med_h = (std::clamp)(top - base, 0.05f, 0.35f);
            }
        }
    }
    level_surf_between_lanes(a); // (a median's / grass strip's top is no road: the plate keeps the road's level)
    if (def.only_editor) a.mat_road = a.mat_side = a.mat_kerb = -1; // (its textures: the editor's helper strips)
    // a track (rails only, no car lanes): its profile is ballast, sleepers and rail heads - the "road" read off it
    // was the ballast's top, under the rails, its edges the ballast's foot. The plate meets the rails flush (a
    // level crossing) over the tracks' own width.
    bool rails = false, cars = false;
    for (const auto& ln : a.lanes) {
        if (ln.typ >= 2) rails = true;
        if (ln.typ == 0) cars = true;
    }
    if (rails && !cars) {
        float hmax = -1e9f, lo = 1e9f, hi = -1e9f;
        for (const auto& ln : a.lanes)
            if (ln.typ >= 2) {
                hmax = (std::max)(hmax, ln.h);
                lo = (std::min)(lo, ln.u - ln.width * 0.5f);
                hi = (std::max)(hi, ln.u + ln.width * 0.5f);
            }
        a.surf.clear();
        a.surf.push_back({lo, hmax});
        a.surf.push_back({hi, hmax});
        a.zr = hmax;
        a.road_l = (std::min)(a.road_l, lo);
        a.road_r = (std::max)(a.road_r, hi);
        if (a.road_l < lo - 1.5f) a.road_l = lo; // (not the ballast's foot)
        if (a.road_r > hi + 1.5f) a.road_r = hi;
        a.side_l = (std::min)(a.side_l, a.road_l);
        a.side_r = (std::max)(a.side_r, a.road_r);
    }
    return true;
}

// --- mesh building ---
struct MeshOut {
    o3d::WritableMesh* m = nullptr;
    float cx = 0.f, cy = 0.f, cz = 0.f;

    std::uint32_t vert(float x, float y, float z, float u, float v) {
        o3d::Vertex vx{};
        vx.position[0] = x - cx;
        vx.position[1] = y - cy;
        vx.position[2] = z - cz;
        vx.normal[2] = 1.f;
        vx.uv[0] = u;
        vx.uv[1] = v;
        m->vertices.push_back(vx);
        return static_cast<std::uint32_t>(m->vertices.size() - 1);
    }
    // anticlockwise seen from the side the face shows (front faces are anticlockwise)
    void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c, int mat) {
        auto& A = m->vertices[a];
        auto& B = m->vertices[b];
        auto& C = m->vertices[c];
        const float e1[3] = {B.position[0] - A.position[0], B.position[1] - A.position[1], B.position[2] - A.position[2]};
        const float e2[3] = {C.position[0] - A.position[0], C.position[1] - A.position[1], C.position[2] - A.position[2]};
        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-7f) return; // degenerate
        for (float& q : n) q /= l;
        for (auto* V : {&A, &B, &C})
            for (int i = 0; i < 3; ++i) V->normal[i] = n[i];
        o3d::TriangleU32 t{};
        t.i0 = a;
        t.i1 = b;
        t.i2 = c;
        t.material = static_cast<std::uint16_t>(mat);
        m->triangles.push_back(t);
    }
};

struct V3 {
    V2 p;
    float z = 0.f;
};

// ear clipping of an anticlockwise simple polygon (fallback when it is not star-shaped from the centre)
std::vector<std::array<int, 3>> ear_clip(const std::vector<V2>& poly) {
    std::vector<std::array<int, 3>> tris;
    std::vector<int> idx(poly.size());
    for (std::size_t i = 0; i < poly.size(); ++i) idx[i] = static_cast<int>(i);
    int guard = 0;
    while (idx.size() > 3 && guard++ < 20000) {
        bool cut = false;
        const int n = static_cast<int>(idx.size());
        for (int i = 0; i < n; ++i) {
            const int i0 = idx[static_cast<std::size_t>((i + n - 1) % n)], i1 = idx[static_cast<std::size_t>(i)],
                      i2 = idx[static_cast<std::size_t>((i + 1) % n)];
            const V2 a = poly[static_cast<std::size_t>(i0)], b = poly[static_cast<std::size_t>(i1)],
                     c = poly[static_cast<std::size_t>(i2)];
            if (cross(b - a, c - b) <= 1e-6f) continue;
            bool inside = false;
            for (int j : idx) {
                if (j == i0 || j == i1 || j == i2) continue;
                const V2 p = poly[static_cast<std::size_t>(j)];
                if (cross(b - a, p - a) > 0.f && cross(c - b, p - b) > 0.f && cross(a - c, p - c) > 0.f) {
                    inside = true;
                    break;
                }
            }
            if (inside) continue;
            tris.push_back({i0, i1, i2});
            idx.erase(idx.begin() + i);
            cut = true;
            break;
        }
        if (!cut) break;
    }
    if (idx.size() == 3) tris.push_back({idx[0], idx[1], idx[2]});
    return tris;
}

// An anticlockwise simple polygon in convex pieces no wider than `step`, cut along a grid (the pieces on either side
// of an edge are cut at the same places, so no gap opens between them).
template <class F>
void for_cells(const std::vector<V2>& poly, float step, F f) {
    const auto cut = [](const std::vector<V2>& in, bool y, float at, bool above) {
        std::vector<V2> out;
        const auto v = [&](V2 q) { return ((y ? q.y : q.x) - at) * (above ? 1.f : -1.f); };
        for (std::size_t i = 0; i < in.size(); ++i) {
            const V2 a = in[i], b = in[(i + 1) % in.size()];
            const float va = v(a), vb = v(b);
            if (va >= 0.f) out.push_back(a);
            if ((va > 0.f && vb < 0.f) || (va < 0.f && vb > 0.f)) {
                // (from the same end whichever way the edge is walked)
                const bool turn = a.x > b.x || (a.x == b.x && a.y > b.y);
                const V2 p = turn ? b : a, q = turn ? a : b;
                const float vp = turn ? vb : va, vq = turn ? va : vb;
                V2 x = p + (q - p) * (vp / (vp - vq));
                (y ? x.y : x.x) = at;
                out.push_back(x);
            }
        }
        return out;
    };
    for (const auto& t : ear_clip(poly)) {
        const std::vector<V2> tri{poly[static_cast<std::size_t>(t[0])], poly[static_cast<std::size_t>(t[1])], poly[static_cast<std::size_t>(t[2])]};
        const auto [y0, y1] = std::minmax({tri[0].y, tri[1].y, tri[2].y});
        for (int j = static_cast<int>(std::floor(y0 / step)); static_cast<float>(j) * step < y1; ++j) {
            auto row = cut(cut(tri, true, static_cast<float>(j) * step, true), true, static_cast<float>(j + 1) * step, false);
            if (row.size() < 3) continue;
            float x0 = 1e9f, x1 = -1e9f;
            for (const auto& q : row) x0 = (std::min)(x0, q.x), x1 = (std::max)(x1, q.x);
            for (int i = static_cast<int>(std::floor(x0 / step)); static_cast<float>(i) * step < x1; ++i) {
                const auto c = cut(cut(row, false, static_cast<float>(i) * step, true), false, static_cast<float>(i + 1) * step, false);
                if (c.size() >= 3) f(c);
            }
        }
    }
}

// The road plate's triangles made as round as its points allow: edges turned until no two that share one have their far
// corners looking at it from more than 180 degrees together (Delaunay). Laid as spokes to the middle, or cut from long ears, they
// were slivers a few centimetres wide, and on a slope each one stood at its own angle: the road looked creased and was
// lit in stripes. The points stay where they are, those at the same place become one, normals smooth over the plate.
void round_plate(o3d::WritableMesh& m, int mat) {
    struct Tri {
        std::uint32_t v[3];
        int n[3]; // the triangle across the edge v[k] - v[k + 1]
    };
    const auto X = [&](std::uint32_t i) { return static_cast<double>(m.vertices[i].position[0]); };
    const auto Y = [&](std::uint32_t i) { return static_cast<double>(m.vertices[i].position[1]); };
    const auto area2 = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) { return (X(b) - X(a)) * (Y(c) - Y(a)) - (Y(b) - Y(a)) * (X(c) - X(a)); };
    std::vector<std::uint32_t> rep(m.vertices.size());
    {
        std::unordered_map<std::uint64_t, std::uint32_t> at;
        at.reserve(m.vertices.size() * 2);
        for (std::uint32_t i = 0; i < m.vertices.size(); ++i) rep[i] = i;
        for (const auto& t : m.triangles)
            if (t.material == mat)
                for (const std::uint32_t i : {t.i0, t.i1, t.i2}) {
                    const auto kx = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(X(i) * 1000.0)));
                    const auto ky = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(Y(i) * 1000.0)));
                    rep[i] = at.try_emplace(static_cast<std::uint64_t>(kx) << 32 | ky, i).first->second;
                }
    }
    std::vector<Tri> q;
    std::vector<o3d::TriangleU32> keep; // (the others: an island's, and what faces down where the outline folds)
    for (auto t : m.triangles) {
        if (t.material == mat) {
            t.i0 = rep[t.i0], t.i1 = rep[t.i1], t.i2 = rep[t.i2];
            if (t.i0 == t.i1 || t.i1 == t.i2 || t.i2 == t.i0) continue;
            if (area2(t.i0, t.i1, t.i2) > 0.0) {
                q.push_back({{t.i0, t.i1, t.i2}, {-1, -1, -1}});
                continue;
            }
        }
        keep.push_back(t);
    }
    {
        std::unordered_map<std::uint64_t, int> edge; // (from, to) -> triangle * 3 + k; -1: more than one has it
        edge.reserve(q.size() * 4);
        const auto key = [](std::uint32_t a, std::uint32_t b) { return static_cast<std::uint64_t>(a) << 32 | b; };
        for (std::size_t t = 0; t < q.size(); ++t)
            for (int k = 0; k < 3; ++k)
                if (const auto [it, fresh] = edge.try_emplace(key(q[t].v[k], q[t].v[(k + 1) % 3]), static_cast<int>(t) * 3 + k); !fresh) it->second = -1;
        for (std::size_t t = 0; t < q.size(); ++t)
            for (int k = 0; k < 3; ++k) {
                if (edge.at(key(q[t].v[k], q[t].v[(k + 1) % 3])) < 0) continue;
                const auto it = edge.find(key(q[t].v[(k + 1) % 3], q[t].v[k]));
                if (it != edge.end() && it->second >= 0) q[t].n[k] = it->second / 3;
            }
    }
    std::vector<std::pair<int, int>> todo;
    for (std::size_t t = 0; t < q.size(); ++t)
        for (int k = 0; k < 3; ++k)
            if (q[t].n[k] > static_cast<int>(t)) todo.push_back({static_cast<int>(t), k});
    std::size_t left = q.size() * 60;
    while (!todo.empty() && left > 0) {
        const auto [t, k] = todo.back();
        todo.pop_back();
        const int u = q[static_cast<std::size_t>(t)].n[k];
        if (u < 0) continue;
        Tri &T = q[static_cast<std::size_t>(t)], &U = q[static_cast<std::size_t>(u)];
        const std::uint32_t a = T.v[k], b = T.v[(k + 1) % 3], c = T.v[(k + 2) % 3];
        int ku = -1;
        for (int j = 0; j < 3; ++j)
            if (U.v[j] == b && U.v[(j + 1) % 3] == a) ku = j;
        if (ku < 0) continue;
        const std::uint32_t d = U.v[(ku + 2) % 3];
        if (area2(d, b, c) <= 1e-6 || area2(c, a, d) <= 1e-6) continue; // (no convex quad)
        const auto dots = [&](std::uint32_t o) { return (X(a) - X(o)) * (X(b) - X(o)) + (Y(a) - Y(o)) * (Y(b) - Y(o)); };
        const double cc = dots(c), cd = dots(d), sc = area2(a, b, c), sd = area2(b, a, d); // (sin and cos of the angles at c and d)
        if (sc * cd + cc * sd >= -1e-6 * (std::hypot(sc, cc) * std::hypot(sd, cd))) continue;
        const int bc = T.n[(k + 1) % 3], ca = T.n[(k + 2) % 3], ad = U.n[(ku + 1) % 3], db = U.n[(ku + 2) % 3];
        T = {{a, d, c}, {ad, u, ca}};
        U = {{d, b, c}, {db, bc, t}};
        const auto told = [&](int w, std::uint32_t from, std::uint32_t to, int now) {
            if (w < 0) return;
            for (int j = 0; j < 3; ++j)
                if (auto& W = q[static_cast<std::size_t>(w)]; W.v[j] == from && W.v[(j + 1) % 3] == to) W.n[j] = now;
        };
        told(ad, d, a, t);
        told(bc, c, b, u);
        todo.push_back({t, 0});
        todo.push_back({t, 2});
        todo.push_back({u, 0});
        todo.push_back({u, 1});
        --left;
    }
    m.triangles.swap(keep);
    std::vector<std::array<double, 3>> nr(m.vertices.size(), {0.0, 0.0, 0.0});
    for (const auto& t : q) {
        o3d::TriangleU32 o{};
        o.i0 = t.v[0];
        o.i1 = t.v[1];
        o.i2 = t.v[2];
        o.material = static_cast<std::uint16_t>(mat);
        m.triangles.push_back(o);
        const auto Z = [&](int k) { return static_cast<double>(m.vertices[t.v[k]].position[2]); };
        const double ax = X(t.v[1]) - X(t.v[0]), ay = Y(t.v[1]) - Y(t.v[0]), az = Z(1) - Z(0);
        const double bx = X(t.v[2]) - X(t.v[0]), by = Y(t.v[2]) - Y(t.v[0]), bz = Z(2) - Z(0);
        for (const auto i : t.v) nr[i][0] += ay * bz - az * by, nr[i][1] += az * bx - ax * bz, nr[i][2] += ax * by - ay * bx;
    }
    // (only the points still used)
    std::vector<std::uint32_t> to(m.vertices.size(), 0xffffffffu);
    std::vector<o3d::Vertex> vs;
    for (auto& t : m.triangles)
        for (std::uint32_t k = 0; k < 3; ++k) {
            const std::uint32_t i = k == 0 ? t.i0 : k == 1 ? t.i1 : t.i2;
            if (to[i] == 0xffffffffu) {
                to[i] = static_cast<std::uint32_t>(vs.size());
                vs.push_back(m.vertices[i]);
                if (const double l = std::sqrt(nr[i][0] * nr[i][0] + nr[i][1] * nr[i][1] + nr[i][2] * nr[i][2]); l > 1e-12)
                    for (int j = 0; j < 3; ++j) vs.back().normal[j] = static_cast<float>(nr[i][static_cast<std::size_t>(j)] / l);
            }
            (k == 0 ? t.i0 : k == 1 ? t.i1 : t.i2) = to[i];
        }
    m.vertices.swap(vs);
}

} // namespace

JunctionResult build_junction_once(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                   const JunctionParams& prm_in);

// Walkers' crossings over the islands: made once with the zebras at the mouths, then each road's zebra moved in to
// where its line across meets the islands beside it (the plazoletas / channelizing islands of the corners) - when
// only that road's own traffic crosses there - and made again: the islands open where the zebra runs through them
// (walkers wait in the gap, the island either side), the zebra reaching the kerbs round the corners.
static JunctionResult build_on_ground(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                      const JunctionParams& prm);
static JunctionResult build_junction_any(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                         const JunctionParams& prm);

JunctionResult build_junction(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                              const JunctionParams& prm) {
    JunctionResult r = build_junction_any(splines, omsi_root, prm);
    if (!r.error.empty() || prm.links_only) return r;
    auto n = std::make_shared<JunctionNote>();
    n->prm = prm;
    if (prm.green_at) n->prm.lawns = r.lawns;
    n->prm.green_at = {}; // (it may look at what is gone by then)
    n->streets = splines;
    for (const auto& a : r.arms) n->arm_ang.push_back(std::atan2(a.dir_y, a.dir_x));
    r.src = std::move(n);
    return r;
}

static JunctionResult build_junction_any(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                         const JunctionParams& prm) {
    if (prm.kind == 0 && !prm.ways.empty()) return build_on_ground(splines, omsi_root, prm);
    if (prm.kind == 1 && prm.ring_at && !prm.dome && !prm.ways.empty()) {
        // a real roundabout: its own ground, with room where a way in or out still runs over a kerb (not over its island)
        JunctionParams q = prm;
        JunctionResult r = build_junction_once(splines, omsi_root, q);
        for (int round = 0; round < 2 && r.error.empty() && r.off_road_paths > 0; ++round) {
            const std::size_t had = q.ways.size();
            for (const auto& w : r.off_lines) {
                bool out = true;
                for (std::size_t i = 0; i < w.x.size(); ++i)
                    out &= std::hypot(w.x[i] - q.ring_x, w.y[i] - q.ring_y) > q.ring_radius - q.ring_width + 1.4f;
                if (out) q.ways.push_back(w);
            }
            if (q.ways.size() == had) break;
            JunctionResult r2 = build_junction_once(splines, omsi_root, q);
            if (!r2.error.empty() || r2.off_road_paths >= r.off_road_paths) break;
            r = std::move(r2);
        }
        return r;
    }
    JunctionResult r1 = build_junction_once(splines, omsi_root, prm);
    if (!prm.zebra_islands || !prm.crossings || prm.kind != 0 || !r1.error.empty()) return r1;
    JunctionParams p2 = prm;
    bool moved = false;
    const int n = static_cast<int>(r1.arms.size());
    for (int i = 0; i < n; ++i) {
        const auto& a = r1.arms[static_cast<std::size_t>(i)];
        if (a.zebra_dep <= 0.f || a.median) continue;
        bool by_hand = false;
        for (const auto& o : prm.arm_opts) by_hand |= o.spline_id == a.spline_id && o.zebra_dep != 0.f;
        if (by_hand) continue;
        const V2 E{a.mouth_x, a.mouth_y}, d{a.dir_x, a.dir_y}, rr = right_of(d);
        const float ulo = a.u_l - 9.f, uhi = a.u_r + 9.f;
        float best_d = 0.f, best_s = 0.f;
        for (float D = a.zebra_dep + 2.f; D <= 14.f; D += 0.5f) {
            const V2 P0 = E + rr * ulo - d * D, P1 = E + rr * uhi - d * D;
            auto u_of = [&](V2 q) { return dot(q - E, rr); };
            // the islands the line goes over (raised ones: walkers stand on their ends), each span along it
            float cover = 0.f;
            int spans = 0;
            for (const auto& is : r1.islands) {
                if (!is.raised || is.x.size() < 3) continue;
                std::vector<float> hits;
                const std::size_t m = is.x.size();
                for (std::size_t k = 0; k < m; ++k) {
                    const V2 a0{is.x[k], is.y[k]}, a1{is.x[(k + 1) % m], is.y[(k + 1) % m]};
                    const V2 e = a1 - a0, dl = P1 - P0;
                    const float den = cross(dl, e);
                    if (std::fabs(den) < 1e-8f) continue;
                    const float tt = cross(a0 - P0, e) / den, ss = cross(a0 - P0, dl) / den;
                    if (ss < 0.f || ss > 1.f || tt < 0.f || tt > 1.f) continue;
                    hits.push_back(u_of(P0 + dl * tt));
                }
                std::sort(hits.begin(), hits.end());
                for (std::size_t k = 0; k + 1 < hits.size(); k += 2) {
                    const float w = hits[k + 1] - hits[k];
                    if (w < 1.2f) continue;
                    cover += w;
                    ++spans;
                }
            }
            if (spans == 0 || cover <= best_s + 0.25f) continue;
            // only this road's own traffic crosses the line (in or out of it): no turn of the others over the zebra
            bool foreign = false;
            for (const auto& p : r1.paths) {
                if (p.typ != 0 || foreign) continue;
                if (p.from_arm == i || p.to_spline == a.spline_id) continue;
                const V2 dd = dir_of(p.heading_deg * (kPi / 180.f));
                const V2 S{p.x + r1.cx, p.y + r1.cy};
                const int ms = (std::max)(2, static_cast<int>(p.length / 0.5f) + 1);
                for (int k = 0; k <= ms; ++k) {
                    const float sl = p.length * static_cast<float>(k) / static_cast<float>(ms);
                    V2 q = S + dd * sl;
                    if (p.radius != 0.f) {
                        const V2 O = S + right_of(dd) * p.radius, v = S - O;
                        const float an = -sl / p.radius, ca = std::cos(an), sa = std::sin(an);
                        q = O + V2{v.x * ca - v.y * sa, v.x * sa + v.y * ca};
                    }
                    const float dep = -dot(q - E, d) - D, u = u_of(q);
                    if (std::fabs(dep) < 1.8f + 0.5f * p.width && u > ulo && u < uhi) {
                        foreign = true;
                        break;
                    }
                }
            }
            if (foreign) continue;
            best_s = cover;
            best_d = D;
        }
        if (best_d <= 0.f) continue;
        JunctionArmOpt* o = nullptr;
        for (auto& q : p2.arm_opts)
            if (q.spline_id == a.spline_id) o = &q;
        if (!o) {
            p2.arm_opts.push_back(JunctionArmOpt{a.spline_id});
            o = &p2.arm_opts.back();
        }
        o->zebra_dep = best_d;
        moved = true;
    }
    if (!moved) return r1;
    JunctionResult r2 = build_junction_once(splines, omsi_root, p2);
    if (!r2.error.empty() || r2.off_road_paths > r1.off_road_paths) return r1;
    return r2;
}

// The streets' ground the crossing leaves without asphalt (m2): inside it, not past its mouths.
static float lost_street(const JunctionResult& r, const std::vector<JunctionWay>& ways) {
    struct Box {
        float x0, y0, x1, y1;
        std::array<V2, 3> p;
    };
    std::vector<Box> road;
    for (const auto& t : r.mesh.triangles) {
        if (t.material != 0) continue;
        Box b{1e9f, 1e9f, -1e9f, -1e9f, {}};
        std::size_t k = 0;
        for (const std::uint32_t i : {t.i0, t.i1, t.i2}) {
            const auto& q = r.mesh.vertices[i].position;
            const V2 p{q[0] + r.cx, q[1] + r.cy};
            b.p[k++] = p;
            b.x0 = (std::min)(b.x0, p.x), b.y0 = (std::min)(b.y0, p.y), b.x1 = (std::max)(b.x1, p.x), b.y1 = (std::max)(b.y1, p.y);
        }
        road.push_back(b);
    }
    float lost = 0.f;
    for (const auto& w : ways) {
        if (w.loose) continue;
        for (std::size_t i = 1; i < w.x.size(); ++i) {
            const V2 a{w.x[i - 1], w.y[i - 1]}, e = V2{w.x[i], w.y[i]} - a;
            const float l = vlen(e);
            if (l < 0.05f) continue;
            const V2 nr = right_of(e * (1.f / l));
            const int ns = (std::max)(1, static_cast<int>(std::ceil(l)));
            for (int s = 0; s < ns; ++s)
                for (int o = -2; o <= 2; ++o) {
                    const V2 q = a + e * ((static_cast<float>(s) + 0.5f) / static_cast<float>(ns)) + nr * (0.4f * static_cast<float>(o) * (std::max)(0.5f, w.half - 0.3f));
                    bool there = false;
                    for (const auto& m : r.arms) { // (past a mouth it is the street's own)
                        const V2 v = q - V2{m.mouth_x, m.mouth_y}, d{m.dir_x, m.dir_y};
                        const float u = dot(v, right_of(d));
                        there |= dot(v, d) > -0.3f && u > m.u_l - 1.f && u < m.u_r + 1.f;
                    }
                    for (std::size_t k = 0; k < road.size() && !there; ++k) {
                        const auto& b = road[k];
                        if (q.x < b.x0 || q.x > b.x1 || q.y < b.y0 || q.y > b.y1) continue;
                        const float c0 = cross(b.p[1] - b.p[0], q - b.p[0]), c1 = cross(b.p[2] - b.p[1], q - b.p[1]), c2 = cross(b.p[0] - b.p[2], q - b.p[2]);
                        there = c0 >= -1e-4f && c1 >= -1e-4f && c2 >= -1e-4f;
                    }
                    if (!there) lost += l / static_cast<float>(ns) * 0.4f * (std::max)(0.5f, w.half - 0.3f);
                }
        }
    }
    return lost;
}

// A crossing whose streets are known (JunctionParams::ways): its asphalt where they run, the medians between them left
// standing, and room added wherever a link still needs it - so no lane ends up on a sidewalk.
static JunctionResult build_on_ground(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                      const JunctionParams& prm) {
    JunctionParams q = prm;
    JunctionResult best;
    bool have = false;
    if (!prm.ways_first) {
        q.ways.clear();
        best = build_junction_once(splines, omsi_root, q);
        if (best.error.empty() && best.off_road_paths == 0) {
            // (a street that bends or widens between two mouths: joined by the plain curve it was left without asphalt)
            if (prm.links_only || lost_street(best, prm.ways) < 6.f) return best;
            JunctionParams g = prm;
            JunctionResult r = build_junction_once(splines, omsi_root, g);
            return r.error.empty() && r.from_ways && r.off_road_paths == 0 && r.car_links >= best.car_links ? r : best;
        }
        have = best.error.empty();
        q.ways = prm.ways;
        q.ways.insert(q.ways.end(), best.off_lines.begin(), best.off_lines.end());
    }
    if (!have) {
        best = build_junction_once(splines, omsi_root, q);
        have = best.error.empty();
        if (have && best.off_road_paths == 0) return best;
    }
    // (only the lanes until there is room for all of them, then the surface)
    if (have) {
        JunctionParams t = q;
        t.links_only = true;
        int off = best.off_road_paths;
        bool better = false;
        if (prm.ways_first) t.ways.insert(t.ways.end(), best.off_lines.begin(), best.off_lines.end());
        for (int round = 0; round < 3; ++round) {
            JunctionResult r = build_junction_once(splines, omsi_root, t);
            if (!r.error.empty()) break;
            const int now = r.off_road_paths;
            const auto more = r.off_lines;
            if (now < off) {
                off = now, q.ways = t.ways, better = true;
                if (prm.links_only) best = std::move(r);
            }
            if (now == 0) break;
            t.ways.insert(t.ways.end(), more.begin(), more.end());
        }
        if (better && !prm.links_only)
            if (JunctionResult r = build_junction_once(splines, omsi_root, q); r.error.empty()) best = std::move(r);
        return best;
    }
    q.ways.clear();
    return build_junction_once(splines, omsi_root, q);
}

JunctionResult build_junction_once(const std::vector<map::SplineInst>& splines, const std::filesystem::path& omsi_root,
                                   const JunctionParams& prm_in) {
    namespace i18n = omsi::ui::i18n;
    (void)omsi_root;
    JunctionResult res{};
    JunctionParams prm = prm_in;
    // Regenerate: another kerb radius / ring size each time
    static const float kVar[] = {1.f, 0.7f, 1.35f, 0.5f, 1.7f};
    const float vf = kVar[((prm.variant % 5) + 5) % 5];
    prm.corner_radius *= vf;
    prm.ring_radius *= (prm.variant % 5 == 0) ? 1.f : (0.85f + 0.1f * static_cast<float>(prm.variant % 5));

    auto arm_opt = [&](std::int32_t id) -> const JunctionArmOpt* {
        for (const auto& o : prm.arm_opts)
            if (o.spline_id == id) return &o;
        return nullptr;
    };
    std::vector<Arm> arms;
    for (const auto& sp : splines) {
        if (sp.length < 0.05f) continue;
        if (const auto* o = arm_opt(sp.id); o && o->kind == 3) continue; // (left out by hand)
        auto def = spline::load_sli_shared(sp.sli_path);
        if (!def) continue;
        if (def->paths.empty() && def->profiles.empty()) {
            res.warnings.push_back(i18n::tr_lit("sin paths: ") + omsi::path_utf8(sp.sli_path.filename()));
            continue;
        }
        Arm a;
        a.sp = &sp;
        a.def = def;
        a.mesh_only = def->paths.empty();
        arms.push_back(std::move(a));
    }
    const std::size_t least = prm.kind == 1 && prm.ring_at ? 1 : 2; // (a street's end where one turns round)
    if (arms.size() < least) {
        res.error = i18n::tr_lit("Hacen falta al menos 2 splines con paths.");
        return res;
    }
    // the end of each spline that faces the junction: the one nearer the others
    V2 C{};
    for (const auto& a : arms) {
        const auto s0 = spline::evaluate_spline(*a.sp, 0.f), s1 = spline::evaluate_spline(*a.sp, a.sp->length);
        C = C + V2{s0.x + s1.x, s0.y + s1.y};
    }
    C = C * (0.5f / static_cast<float>(arms.size()));
    for (int it = 0; it < 5; ++it) {
        V2 acc{};
        for (auto& a : arms) {
            const auto s0 = spline::evaluate_spline(*a.sp, 0.f), s1 = spline::evaluate_spline(*a.sp, a.sp->length);
            const float d0 = vlen(V2{s0.x, s0.y} - C), d1 = vlen(V2{s1.x, s1.y} - C);
            a.at_start = d0 <= d1;
            acc = acc + (a.at_start ? V2{s0.x, s0.y} : V2{s1.x, s1.y});
        }
        C = acc * (1.f / static_cast<float>(arms.size()));
        if (prm.kind == 1 && prm.ring_at) C = {prm.ring_x, prm.ring_y};
    }
    // (where the streets in the crossing are known, the end they lead to: a short last piece that bends round has its
    // far end nearer the middle)
    for (auto& a : arms) {
        const auto s0 = spline::evaluate_spline(*a.sp, 0.f), s1 = spline::evaluate_spline(*a.sp, a.sp->length);
        for (const auto& r : prm.routes) {
            if (r.x.empty() || (r.from_spline != a.sp->id && r.to_spline != a.sp->id)) continue;
            const V2 q = r.from_spline == a.sp->id ? V2{r.x.front(), r.y.front()} : V2{r.x.back(), r.y.back()};
            const float d0 = vlen(V2{s0.x, s0.y} - q), d1 = vlen(V2{s1.x, s1.y} - q);
            if (std::fabs(d0 - d1) > 0.3f) a.at_start = d0 < d1;
            break;
        }
    }
    for (auto& a : arms) {
        build_arm(a);
        a.members.assign(1, a.sp->id);
    }
    // Several splines that make one road: an invisible / [onlyeditor] spline per lane (Hamburg's invis_street), a
    // road drawn as a mesh spline without paths with its lanes' splines laid over it, a road's two halves drawn side
    // by side. Splines whose ends at the junction lie side by side, running the same way, touching or overlapping
    // across, become one arm: the drawn one (the widest mesh) gives the cross-section, every member its lanes. (Two
    // drawn carriageways with a gap between them stay two arms: an avenue's median, see twin below.)
    {
        const std::size_t na = arms.size();
        // (drawn: a mesh the game shows - an [onlyeditor] / invisible spline's profile is only the editor's helper)
        auto drawn = [](const Arm& a) { return a.profiled && !(a.def && a.def->only_editor); };
        // (a footway of its own: only pedestrian lanes - a road's sidewalk drawn as a spline beside it, Pimlico)
        auto peds_only = [](const Arm& a) {
            bool ped = false, other = false;
            for (const auto& ln : a.lanes) (ln.typ == 1 ? ped : other) = true;
            return ped && !other;
        };
        auto has_cars = [](const Arm& a) {
            for (const auto& ln : a.lanes)
                if (ln.typ == 0 || ln.typ >= 2) return true;
            return false;
        };
        std::vector<int> grp(na);
        for (std::size_t i = 0; i < na; ++i) grp[i] = static_cast<int>(i);
        auto root = [&](int x) {
            while (grp[static_cast<std::size_t>(x)] != x) x = grp[static_cast<std::size_t>(x)] = grp[static_cast<std::size_t>(grp[static_cast<std::size_t>(x)])];
            return x;
        };
        auto lanes_span = [](const Arm& a, float& lo, float& hi) {
            lo = 1e9f;
            hi = -1e9f;
            for (const auto& ln : a.lanes)
                if (ln.typ != 1) {
                    lo = (std::min)(lo, ln.u - 0.5f * ln.width);
                    hi = (std::max)(hi, ln.u + 0.5f * ln.width);
                }
            return lo < hi;
        };
        bool any = false;
        for (std::size_t i = 0; i < na; ++i)
            for (std::size_t j = i + 1; j < na; ++j) {
                const Arm& A = arms[i];
                const Arm& B = arms[j];
                if (dot(A.d, B.d) < 0.966f || !prm.ways.empty()) continue; // (15 degrees; streets of a map are told apart already)
                const V2 dE = B.E - A.E;
                if (std::fabs(dot(dE, A.d)) > 8.f) continue;
                const float off = dot(dE, A.r);
                bool join = false;
                if (peds_only(A) != peds_only(B) && (peds_only(A) ? has_cars(B) : has_cars(A))) {
                    // a sidewalk spline along a road: beside its edge (or over its sidewalk), not over its lanes
                    const Arm& Pv = peds_only(A) ? A : B;
                    const Arm& Rd = peds_only(A) ? B : A;
                    const float o = &Pv == &B ? off : -off;
                    const float lo = o + (std::min)(Pv.side_l, Pv.road_l), hi = o + (std::max)(Pv.side_r, Pv.road_r);
                    const float gap = (std::max)(lo - Rd.side_r, Rd.side_l - hi);
                    float cl = 0.f, ch = 0.f;
                    const bool over_lanes = lanes_span(Rd, cl, ch) && hi > cl + 0.3f && lo < ch - 0.3f;
                    join = gap < 1.2f && !over_lanes;
                } else if (peds_only(A) || peds_only(B)) {
                    join = false; // (two footways, or a footway and a drawn road without lanes: nothing to join)
                } else if (drawn(A) && drawn(B) && !A.mesh_only && !B.mesh_only) {
                    // two drawn roads with lanes: one road only where their carriageways touch / overlap
                    const float gap = (std::max)(B.road_l + off - A.road_r, A.road_l - (B.road_r + off));
                    join = gap < 0.15f;
                } else if (drawn(A) != drawn(B) || A.mesh_only || B.mesh_only) {
                    // a lane spline over a drawn road: its lanes inside the road's sidewalks
                    const Arm& D = (drawn(A) && (A.mesh_only || !drawn(B))) ? A : B;
                    const Arm& L = &D == &A ? B : A;
                    const float o = &D == &A ? off : -off;
                    float lo = 0.f, hi = 0.f;
                    if (!L.mesh_only && lanes_span(L, lo, hi)) {
                        const float l0 = lo + o, l1 = hi + o;
                        const float ov = (std::min)(l1, D.side_r) - (std::max)(l0, D.side_l);
                        join = ov > 0.5f * (l1 - l0);
                    }
                } else {
                    // lane splines (no mesh): side by side
                    float al = 0.f, ah = 0.f, bl = 0.f, bh = 0.f;
                    if (lanes_span(A, al, ah) && lanes_span(B, bl, bh)) {
                        const float gap = (std::max)(bl + off - ah, al - (bh + off));
                        join = gap < 0.5f;
                    }
                }
                if (!join) continue;
                const int ri = root(static_cast<int>(i)), rj = root(static_cast<int>(j));
                if (ri != rj) {
                    grp[static_cast<std::size_t>((std::max)(ri, rj))] = (std::min)(ri, rj);
                    any = true;
                }
            }
        if (any) {
            std::vector<Arm> out;
            std::vector<bool> done(na, false);
            for (std::size_t i = 0; i < na; ++i) {
                const int r0 = root(static_cast<int>(i));
                if (done[static_cast<std::size_t>(r0)]) continue;
                done[static_cast<std::size_t>(r0)] = true;
                std::vector<std::size_t> mem;
                for (std::size_t j = 0; j < na; ++j)
                    if (root(static_cast<int>(j)) == r0) mem.push_back(j);
                if (mem.size() == 1) {
                    out.push_back(arms[mem[0]]);
                    continue;
                }
                // the base: a drawn road (the widest), else the lane spline in the middle; ties by id (stable keys)
                std::size_t bi = mem[0];
                auto score = [&](const Arm& a) { return (has_cars(a) ? 2000.f : 0.f) + (drawn(a) ? 1000.f : 0.f) + (a.side_r - a.side_l); };
                if (std::none_of(mem.begin(), mem.end(), [&](std::size_t j) { return drawn(arms[j]) || peds_only(arms[j]); })) {
                    V2 mid{};
                    for (const auto j : mem) mid = mid + arms[j].E;
                    mid = mid * (1.f / static_cast<float>(mem.size()));
                    float best = 1e9f;
                    for (const auto j : mem) {
                        const float dd = vlen(arms[j].E - mid) + 1e-4f * static_cast<float>(arms[j].sp->id % 1000);
                        if (dd < best) {
                            best = dd;
                            bi = j;
                        }
                    }
                } else {
                    for (const auto j : mem) {
                        const float sj = score(arms[j]), sb = score(arms[bi]);
                        if (sj > sb + 0.01f || (std::fabs(sj - sb) <= 0.01f && arms[j].sp->id < arms[bi].sp->id)) bi = j;
                    }
                }
                const Arm& B0 = arms[bi];
                std::vector<LaneDesc> extra;
                int key = 1;
                std::vector<std::int32_t> ids{B0.sp->id};
                std::vector<const Arm*> others, walks;
                for (const auto j : mem) {
                    if (j == bi) continue;
                    const Arm& M = arms[j];
                    ids.push_back(M.sp->id);
                    if (drawn(M) && !M.mesh_only && !peds_only(M)) others.push_back(&M);
                    if (peds_only(M)) walks.push_back(&M);
                    const float off = dot(M.E - B0.E, B0.r);
                    for (const auto& ln : M.lanes) {
                        LaneDesc e = ln;
                        e.src = M.sp;
                        e.src_lat = ln.lat_raw;
                        e.src_h = ln.h;
                        e.src_along = M.along;
                        e.src_sli = ln.sli;
                        e.src_d = M.d;
                        e.sli = key * 1000 + ln.sli;
                        e.u = off + ln.u;
                        e.lat_raw = e.u * B0.k;
                        const float zend = spline::evaluate_spline(*M.sp, M.along, ln.lat_raw, ln.h).z;
                        e.h = zend - spline::evaluate_spline(*B0.sp, B0.along_at(e.u), e.lat_raw, 0.f).z;
                        // (a lane already there - the same road drawn twice, a lane spline over a road's own lane: once)
                        auto same = [&](const LaneDesc& q) {
                            return q.typ == e.typ && q.in == e.in && q.out == e.out && std::fabs(q.u - e.u) < 0.5f * (std::min)(q.width, e.width);
                        };
                        if (std::any_of(B0.lanes.begin(), B0.lanes.end(), same) || std::any_of(extra.begin(), extra.end(), same)) continue;
                        extra.push_back(e);
                    }
                    ++key;
                }
                Arm nb;
                nb.sp = B0.sp;
                nb.def = B0.def;
                nb.at_start = B0.at_start;
                nb.mesh_only = false;
                build_arm(nb, &extra);
                nb.members = ids;
                nb.mesh_only = std::none_of(nb.lanes.begin(), nb.lanes.end(), [](const LaneDesc& l) { return l.typ != 1; });
                // the other drawn halves: their kerbs and sidewalks too
                for (const Arm* M : others) {
                    const float off = dot(M->E - B0.E, B0.r);
                    if (M->road_l + off < nb.road_l) {
                        nb.road_l = M->road_l + off;
                        nb.kerb_l = M->kerb_l;
                    }
                    if (M->road_r + off > nb.road_r) {
                        nb.road_r = M->road_r + off;
                        nb.kerb_r = M->kerb_r;
                    }
                    nb.side_l = (std::min)(nb.side_l, M->side_l + off);
                    nb.side_r = (std::max)(nb.side_r, M->side_r + off);
                    if (nb.mat_side < 0 && M->mat_side >= 0 && M->def == nb.def) nb.mat_side = M->mat_side;
                }
                // the sidewalk splines: the road's sidewalks out to their far edge, a kerb where they stand higher
                for (const Arm* M : walks) {
                    const float off = dot(M->E - B0.E, B0.r);
                    const float lo = off + (std::min)(M->side_l, M->road_l), hi = off + (std::max)(M->side_r, M->road_r);
                    const bool right = 0.5f * (lo + hi) > 0.5f * (nb.road_l + nb.road_r);
                    const float zp = spline::evaluate_spline(*M->sp, M->along, 0.f, M->zr).z;
                    const float zroad = nb.zsurf(right ? nb.road_r : nb.road_l);
                    const float kh = (std::clamp)(zp - zroad, 0.f, 0.3f);
                    if (right) {
                        nb.side_r = (std::max)(nb.side_r, hi);
                        if (nb.kerb_r < 0.02f && kh > 0.04f) nb.kerb_r = kh;
                    } else {
                        nb.side_l = (std::min)(nb.side_l, lo);
                        if (nb.kerb_l < 0.02f && kh > 0.04f) nb.kerb_l = kh;
                    }
                }
                nb.side_l = (std::min)(nb.side_l, nb.road_l);
                nb.side_r = (std::max)(nb.side_r, nb.road_r);
                out.push_back(std::move(nb));
            }
            arms.swap(out);
        }
        // a drawn road no lane spline lies on: nothing to join
        for (std::size_t i = arms.size(); i-- > 0;)
            if (arms[i].mesh_only) {
                res.warnings.push_back(i18n::tr_lit("sin paths: ") + omsi::path_utf8(arms[i].sp->sli_path.filename()));
                arms.erase(arms.begin() + static_cast<std::ptrdiff_t>(i));
            }
        // a road that runs on into the junction from its end (a lane spline from one mouth across to the far side, a
        // road not cut at the crossing): no road of it - named, to be cut there. (A map's streets are cut where they should be:
        // one that starts past the middle of a long crossing is a street of it.)
        const bool mapped = !prm.ways.empty() || !prm.routes.empty(); // (the plain crossing tried first is told only the routes)
        for (std::size_t i = mapped ? 0 : arms.size(); i-- > 0;) {
            const V2 v = C - arms[i].E;
            const float dl = vlen(v);
            if (dl > 3.f && dot(arms[i].d, v) / dl > 0.7f && arms.size() > 2) {
                res.warnings.push_back(i18n::tr_lit("Una calle pasa de largo por el cruce (cortala ahí): ") +
                                       omsi::path_utf8(arms[i].sp->sli_path.filename()) + " id " + std::to_string(arms[i].sp->id));
                arms.erase(arms.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        // a piece of a road further out than another arm on the same road (a road made of short splines end to end,
        // two of them picked): only the one at the junction. (A map's streets are told apart already: there it is another
        // way in, that starts further from the ring behind its neighbour.)
        for (std::size_t i = mapped ? 0 : arms.size(); i-- > 0;) {
            bool behind = false;
            for (std::size_t j = 0; j < arms.size() && !behind; ++j) {
                if (j == i || dot(arms[i].d, arms[j].d) < 0.9f) continue;
                const V2 dv = arms[i].E - arms[j].E;
                const float along = dot(dv, arms[j].d), across = dot(dv, arms[j].r);
                behind = along > 3.f && across > arms[j].road_l - 0.5f && across < arms[j].road_r + 0.5f;
            }
            if (behind && arms.size() > 2) {
                res.warnings.push_back(i18n::tr_lit("Se dejó afuera un tramo más lejano de una calle ya elegida: ") +
                                       omsi::path_utf8(arms[i].sp->sli_path.filename()) + " id " + std::to_string(arms[i].sp->id));
                arms.erase(arms.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        // a footway spline left over (no road beside it): not a road of the junction while there are two roads
        {
            auto footway = [](const Arm& a) {
                bool ped = false, other = false;
                for (const auto& ln : a.lanes) (ln.typ == 1 ? ped : other) = true;
                return ped && !other;
            };
            const auto roads = std::count_if(arms.begin(), arms.end(), [&](const Arm& a) { return !footway(a); });
            if (roads >= 2)
                arms.erase(std::remove_if(arms.begin(), arms.end(), footway), arms.end());
        }
        if (arms.size() < least) {
            res.error = i18n::tr_lit("Hacen falta al menos 2 calles con paths (o splines de carriles sobre ellas).");
            return res;
        }
    }
    // the user's corrections of a road's cross-section (u: right of the outward direction)
    for (auto& a : arms) {
        const auto* o = arm_opt(a.sp->id);
        if (!o) continue;
        if (o->road_l < 0.f) a.road_l = o->road_l;
        if (o->road_r > 0.f) a.road_r = o->road_r;
        if (o->side_l < 0.f) a.side_l = (std::min)(o->side_l, a.road_l);
        if (o->side_r > 0.f) a.side_r = (std::max)(o->side_r, a.road_r);
        a.side_l = (std::min)(a.side_l, a.road_l);
        a.side_r = (std::max)(a.side_r, a.road_r);
        if (o->median == 1) a.median = false;
        if (o->median == 2 && o->med_r > o->med_l) {
            a.median = true;
            a.med_l = o->med_l;
            a.med_r = o->med_r;
            if (a.med_h < 0.05f) a.med_h = 0.15f;
            level_surf_between_lanes(a); // (the median set by hand: its top is no road either)
        }
    }
    // the panel's direction per lane (a one-way road placed the other way round, lanes only to come back by...)
    for (auto& a : arms)
        for (auto& ln : a.lanes)
            for (const auto& o : prm.lane_opts)
                if (o.spline_id == a.sp->id && o.sli_path == ln.sli && o.flow > 0) {
                    ln.in = o.flow == 1 || o.flow == 3;
                    ln.out = o.flow == 2 || o.flow == 3;
                }
    // Bus lanes (a metrobus in the middle of an avenue or drawn as a spline of its own, a bus lane at the kerb): a lane the map keeps cars off - a
    // [rule] trafficdensity 0 for the first AI group (the cars), or no_cars. Its links only go on straight into a bus
    // lane (or, with none there, the road's inner lane); no car link joins it; cars do not turn across it.
    {
        auto ieq = [](const std::string& a, const char* b) {
            std::size_t i = 0;
            for (; i < a.size() && b[i]; ++i)
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
            return i == a.size() && !b[i];
        };
        for (auto& a : arms) {
            bool bus = false, other = false;
            for (auto& ln : a.lanes) {
                if (ln.typ != 0) continue;
                const map::SplineInst* s = ln.src ? ln.src : a.sp;
                const int pi = ln.src ? ln.src_sli : ln.sli;
                for (const auto& r : s->path_rules) {
                    if (r.kill || r.path_index != pi) continue;
                    if ((ieq(r.keyword, "trafficdensity") && r.value <= 1e-6f && r.extra == 0) || ieq(r.keyword, "no_cars")) ln.bus = true; // (0.001: a quiet lane, no bus lane)
                }
                for (const auto& o : prm.lane_opts)
                    if (o.spline_id == a.sp->id && o.sli_path == ln.sli && o.bus) ln.bus = true;
                (ln.bus ? bus : other) = true;
            }
            a.mixed_bus = bus;
            if (a.mixed_bus && other) {
                // (in the middle: every bus lane nearer the road's middle line than every other car lane)
                float um = 0.f;
                int nl = 0;
                for (const auto& ln : a.lanes)
                    if (ln.typ == 0) {
                        um += ln.u;
                        ++nl;
                    }
                um /= static_cast<float>((std::max)(1, nl));
                float bmax = 0.f, cmin = 1e9f;
                for (const auto& ln : a.lanes) {
                    if (ln.typ != 0) continue;
                    if (ln.bus) bmax = (std::max)(bmax, std::fabs(ln.u - um));
                    else cmin = (std::min)(cmin, std::fabs(ln.u - um));
                }
                a.bus_inner = bmax < cmin;
            }
        }
        // An extra lane at the mouth (the panel's per road setting): "2 + 2 lanes -> 1 out + 3 in", the lane next to the
        // middle splitting into one going on and one only turning across (a turn pocket) where the inner lane out
        // came in; or a metrobus' "1 + 1 -> 1 + 2": the bus lane splitting into the metrobus going on and an exit
        // for the buses that turn off it, where the bus lane out came in. That lane out gets no links here.
        for (auto& a : arms) {
            const auto* o = arm_opt(a.sp->id);
            if (!o || o->pocket == 0) continue;
            const bool busx = o->pocket == 2;
            int si = -1, ci = -1;
            float best = 1e9f;
            for (std::size_t i = 0; i < a.lanes.size(); ++i) {
                const auto& li = a.lanes[i];
                if (li.typ != 0 || !li.in || li.out || li.bus != busx) continue;
                for (std::size_t j = 0; j < a.lanes.size(); ++j) {
                    const auto& lo = a.lanes[j];
                    if (lo.typ != 0 || !lo.out || lo.in || lo.bus != busx || lo.closed) continue;
                    const float dd = std::fabs(lo.u - li.u);
                    if (dd < best) {
                        best = dd;
                        si = static_cast<int>(i);
                        ci = static_cast<int>(j);
                    }
                }
            }
            if (si < 0 || ci < 0 || best > 6.f) {
                res.warnings.push_back(i18n::tr_lit("No hay carril al lado para el carril extra: ") + omsi::path_utf8(a.sp->sli_path.filename()));
                continue;
            }
            LaneDesc pk = a.lanes[static_cast<std::size_t>(si)];
            const LaneDesc& cl = a.lanes[static_cast<std::size_t>(ci)];
            pk.u = cl.u;
            pk.lat_raw = cl.lat_raw;
            pk.width = cl.width;
            pk.h = cl.h;
            pk.src = cl.src;
            pk.src_lat = cl.src_lat;
            pk.src_h = cl.src_h;
            pk.src_along = cl.src_along;
            pk.src_d = cl.src_d;
            pk.sli = 100000 + a.lanes[static_cast<std::size_t>(si)].sli; // (its own key, apart from every lane's)
            pk.src_sli = cl.src_sli;
            pk.in = true;
            pk.out = false;
            pk.bus = false; // (its links turn: off the metrobus' straight lanes)
            pk.pocket_src = si;
            a.lanes[static_cast<std::size_t>(ci)].closed = true;
            a.lanes.push_back(pk);
        }
        // (only apart while there are lanes for everybody: a junction of bus roads only is an ordinary one)
        bool general = false;
        for (const auto& a : arms)
            for (const auto& ln : a.lanes) general |= ln.typ == 0 && !ln.bus;
        if (!general)
            for (auto& a : arms) a.mixed_bus = a.bus_inner = false;
        // a carriageway beside a metrobus drawn as a spline of its own (the bus road running alongside, same way out):
        // its turns across would cross the metrobus too
        for (auto& a : arms) {
            if (a.mixed_bus || !general) continue;
            for (const auto& m : arms) {
                if (&m == &a || !m.mixed_bus || dot(a.d, m.d) < 0.9f) continue;
                bool all_bus = true;
                for (const auto& ln : m.lanes) all_bus &= ln.typ != 0 || ln.bus;
                if (all_bus && std::fabs(dot(m.E - a.E, a.r)) < 30.f && std::fabs(dot(m.E - a.E, a.d)) < 20.f) a.bus_inner = true;
            }
        }
    }
    std::sort(arms.begin(), arms.end(), [](const Arm& x, const Arm& y) { return x.ang < y.ang; });
    // Roads nearly parallel (an avenue's two carriageways drawn as two one-way splines): by their direction alone
    // their order round the junction could come out the wrong way round (the one lying to the right after the one
    // to the left), and the "corner" between them ran from one's far edge to the other's over both roads. Among
    // such neighbours the one further left (anticlockwise) goes after.
    for (int pass = 0; pass < 3; ++pass)
        for (std::size_t k = 0; k + 1 < arms.size(); ++k) {
            Arm& A = arms[k];
            Arm& B = arms[k + 1];
            if (dot(A.d, B.d) < 0.94f) continue;
            const V2 ma = A.xy(0.5f * (A.road_l + A.road_r)), mb = B.xy(0.5f * (B.road_l + B.road_r));
            if (dot(mb - ma, A.r) > 0.f) std::swap(A, B); // (B to A's right: B goes first)
        }
    const int n = static_cast<int>(arms.size());
    // the main road picked in the panel: its two roads (by any spline of each)
    std::vector<char> is_main(static_cast<std::size_t>(n), 0);
    int main_a = -1, main_b = -1;
    if (prm.kind == 0 && !prm.main_roads.empty()) {
        for (int i = 0; i < n; ++i) {
            const Arm& a = arms[static_cast<std::size_t>(i)];
            bool hit = std::find(prm.main_roads.begin(), prm.main_roads.end(), a.sp->id) != prm.main_roads.end();
            for (const auto m : a.members) hit = hit || std::find(prm.main_roads.begin(), prm.main_roads.end(), m) != prm.main_roads.end();
            if (!hit) continue;
            if (main_a < 0) main_a = i;
            else if (main_b < 0) main_b = i;
        }
        if (main_a >= 0 && main_b >= 0) {
            is_main[static_cast<std::size_t>(main_a)] = is_main[static_cast<std::size_t>(main_b)] = 1;
        } else {
            main_a = main_b = -1; // (one road alone is no main road)
            res.warnings.push_back(i18n::tr_lit("Calle principal: elegí dos calles del cruce (se ignoró)."));
        }
    }
    const bool mains_on = main_a >= 0;
    // centre: where the arms' axes meet (least squares), else the mean of the mouths
    {
        float a11 = 0.f, a12 = 0.f, a22 = 0.f, b1 = 0.f, b2 = 0.f;
        V2 mean{};
        for (const auto& a : arms) {
            const float m11 = 1.f - a.d.x * a.d.x, m12 = -a.d.x * a.d.y, m22 = 1.f - a.d.y * a.d.y;
            a11 += m11;
            a12 += m12;
            a22 += m22;
            b1 += m11 * a.E.x + m12 * a.E.y;
            b2 += m12 * a.E.x + m22 * a.E.y;
            mean = mean + a.E;
        }
        mean = mean * (1.f / static_cast<float>(n));
        float spread = 0.f;
        for (const auto& a : arms) spread = (std::max)(spread, vlen(a.E - mean));
        const float det = a11 * a22 - a12 * a12;
        C = mean;
        if (std::fabs(det) > 0.05f * static_cast<float>(n)) {
            const V2 X{(a22 * b1 - a12 * b2) / det, (a11 * b2 - a12 * b1) / det};
            if (vlen(X - mean) < spread * 1.2f + 1.f) C = X;
        }
        if (prm.kind == 1 && prm.ring_at) C = {prm.ring_x, prm.ring_y};
        if (prm.kind == 1) C = C + V2{prm.ring_dx, prm.ring_dy}; // (dragged by its handle)
        for (const auto& a : arms)
            if (vlen(a.E - C) > 250.f) {
                res.error = i18n::tr_lit("Las splines tienen que terminar cerca del cruce (todas a menos de 250 m).");
                return res;
            }
    }
    // The asphalt as the streets inside the crossing have it (see junction_plate.hpp); the roads put in the order its
    // outline meets them.
    // (a real roundabout: how each road's ways in and out run from its mouth to the ring's middle line)
    struct Approach {
        std::vector<V2> p; // from the mouth to the ring
        float half = 0.f;  // of the last stretch
        bool oneway = false;
    };
    std::map<std::pair<std::int32_t, bool>, Approach> approach; // (spline, coming in)
    float ring_turn = 0.f; // > 0: anticlockwise
    if (prm.kind == 1 && prm.ring_at) {
        const float Rm = prm.ring_radius - 0.5f * prm.ring_width;
        for (const auto& r : prm.routes) {
            const std::size_t m = r.x.size();
            if (m < 2) continue;
            std::vector<V2> v;
            for (std::size_t i = 0; i < m; ++i) v.push_back({r.x[i], r.y[i]});
            const auto on = [&](std::size_t i) { return vlen(v[i] - C) < Rm + 0.6f; };
            for (std::size_t i = 1; i < m; ++i)
                if (on(i - 1) && on(i)) ring_turn += cross(v[i - 1] - C, v[i] - C);
            for (const bool in : {true, false}) {
                Approach a;
                std::size_t i = in ? 0 : m - 1;
                for (;; in ? ++i : --i) {
                    a.p.push_back(v[i]);
                    if (on(i) || i == (in ? m - 1 : 0)) break;
                }
                if (a.p.size() < 2 || !on(i)) continue;
                const std::size_t s = in ? i - 1 : i;
                a.half = r.half[s];
                a.oneway = r.oneway[s] != 0;
                approach.try_emplace({in ? r.from_spline : r.to_spline, in}, std::move(a));
            }
        }
    }
    // The corner where a road's left (else right) edge goes on from its mouth as it is further in (JunctionArmOpt::in_l...).
    auto edge_in = [&](const Arm& a, bool left, V2& p) {
        const auto* o = arm_opt(a.sp->id);
        p = a.xy(left ? a.road_l : a.road_r);
        if (!o || o->in_len < 0.5f || o->in_r - o->in_l < 2.f) return false;
        p = a.xy(left ? o->in_l : o->in_r) - a.d * o->in_len;
        return true;
    };
    // The kerb of corner i where it is known better than as a round corner: the line given (JunctionParams::corner_kerbs), or
    // round between the edges the two roads have further in. Empty: neither.
    auto corner_line = [&](int i, bool curve) {
        std::vector<V2> v;
        if (prm.kind != 0) return v;
        const Arm &A = arms[static_cast<std::size_t>(i)], &B = arms[static_cast<std::size_t>((i + 1) % n)];
        const V2 Pa = A.xy(A.road_l), Pb = B.xy(B.road_r);
        const auto put = [&](V2 q) {
            if (v.empty() || vlen(q - v.back()) > 0.05f) v.push_back(q);
        };
        put(Pa);
        if (static_cast<std::size_t>(i) < prm.corner_kerbs.size() && prm.corner_kerbs[static_cast<std::size_t>(i)].size() >= 2) {
            const auto& k = prm.corner_kerbs[static_cast<std::size_t>(i)];
            if (vlen(V2{k.front().first, k.front().second} - Pa) < 1.5f && vlen(V2{k.back().first, k.back().second} - Pb) < 1.5f)
                for (const auto& [x, y] : k) put({x, y});
        }
        if (v.size() < 2) {
            V2 ia{}, ib{};
            const bool da = edge_in(A, true, ia), db = edge_in(B, false, ib);
            if (!da && !db) return std::vector<V2>{};
            const float rc = static_cast<std::size_t>(i) < prm.corner_radii.size() && prm.corner_radii[static_cast<std::size_t>(i)] > 0.f
                                 ? prm.corner_radii[static_cast<std::size_t>(i)]
                                 : prm.corner_radius;
            const Corner c = corner_fillet(ia, A.d, ib, B.d, (std::max)(0.5f, rc), curve);
            if (!c.fillet && !curve) return std::vector<V2>{};
            for (const auto& q : polyline_of(c)) put(q);
        }
        while (v.size() > 1 && vlen(v.back() - Pb) <= 0.05f) v.pop_back();
        v.push_back(Pb);
        return v;
    };
    PlateShape plate;
    if ((prm.kind == 0 || (prm.kind == 1 && prm.ring_at && !prm.dome)) && !prm.ways.empty() && !mains_on && n >= (prm.kind == 1 ? 1 : 2)) {
        std::vector<PlateStrip> strips;
        for (const auto& w : prm.ways) {
            PlateStrip s;
            s.half = w.half;
            s.over = w.loose;
            for (std::size_t i = 0; i < w.x.size(); ++i) s.p.push_back({w.x[i], w.y[i]});
            if (s.p.size() >= 2) strips.push_back(std::move(s));
        }
        // (where two of the map's nodes are taken for one, the ways through go from one to the other and no street is drawn
        // between them: the ground came out in two pieces, a road of the crossing on the other one)
        for (const auto& r : prm.routes)
            for (std::size_t i = 0; i + 1 < r.x.size() && i < r.half.size(); ++i) {
                const V2 a{r.x[i], r.y[i]}, b{r.x[i + 1], r.y[i + 1]}, m = (a + b) * 0.5f;
                if (vlen(b - a) < 0.5f) continue;
                bool drawn = false;
                for (const auto& s : strips)
                    for (std::size_t j = 1; j < s.p.size() && !drawn; ++j) {
                        const V2 p{s.p[j - 1].x, s.p[j - 1].y}, e = V2{s.p[j].x, s.p[j].y} - p;
                        const float l2 = dot(e, e), t = l2 > 1e-8f ? (std::clamp)(dot(m - p, e) / l2, 0.f, 1.f) : 0.f;
                        drawn = vlen(m - p - e * t) < 0.6f;
                    }
                if (drawn) continue;
                PlateStrip s;
                s.half = r.half[i];
                s.p.push_back({a.x, a.y});
                s.p.push_back({b.x, b.y});
                strips.push_back(std::move(s));
            }
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<PlateMouth> ms;
            for (const auto& a : arms) ms.push_back({a.E.x, a.E.y, a.d.x, a.d.y, a.road_l, a.road_r});
            std::vector<std::vector<PlatePt>> fills;
            // a roundabout's roads flare out into the ring (round an island between the way in and the way out only a little)
            for (const auto& [key, a] : approach) {
                const V2 K = a.p.back();
                V2 q = K;
                float run = 0.f, all = 0.f;
                for (std::size_t j = a.p.size() - 1; j-- > 0;) {
                    const float l = vlen(a.p[j] - a.p[j + 1]);
                    if (run < 12.f) q = a.p[j];
                    run += l;
                    all += l;
                }
                const V2 d = unit(q - K), r = right_of(d);
                const float Ro_ = prm.ring_radius;
                // (coming in: its kerb side is on the left looking out, where they keep right)
                const float kerb = (ring_turn >= 0.f) == key.second ? -1.f : 1.f;
                for (const float sg : {-1.f, 1.f}) {
                    if (!a.oneway && sg != kerb) continue;
                    const V2 e = K + r * (sg * a.half) - C;
                    const auto far_t = [&](V2 o, float R) { // where the line o + d t leaves the circle R round the centre
                        const float b = dot(o, d), c = dot(o, o) - R * R, D = b * b - c;
                        return D < 0.f ? -1.f : -b + std::sqrt(D);
                    };
                    const float tx = far_t(e, Ro_);
                    if (tx < 0.f) continue;
                    for (float rf = sg == kerb ? 14.f : 2.f; rf > 0.9f; rf -= 1.f) {
                        const V2 o = e + r * (sg * rf);
                        const float t = far_t(o, Ro_ + rf);
                        if (t <= tx || t > all - 0.5f) continue;
                        const V2 P = C + o + d * t, T1 = C + e + d * t, T2 = C + unit(P - C) * Ro_, X = C + e + d * tx;
                        const V2 Xi = X - unit(P - X) * 0.6f, i1 = T1 - r * (sg * 0.5f), i2 = C + unit(P - C) * (Ro_ - 0.5f);
                        std::vector<PlatePt> f{{Xi.x, Xi.y}, {i1.x, i1.y}};
                        const V2 a0 = T1 - P, a1 = T2 - P;
                        const float sw = std::atan2(cross(a0, a1), dot(a0, a1));
                        for (int k = 0; k <= 12; ++k) {
                            const float an = sw * static_cast<float>(k) / 12.f, ca = std::cos(an), sa = std::sin(an);
                            f.push_back({P.x + a0.x * ca - a0.y * sa, P.y + a0.x * sa + a0.y * ca});
                        }
                        f.push_back({i2.x, i2.y});
                        fills.push_back(std::move(f));
                        break;
                    }
                }
            }
            std::vector<std::vector<PlatePt>> cuts; // (ground behind a kerb that is known: no asphalt, whatever width the street is drawn with)
            for (const auto& a : arms) {
                // the carriageway as it goes on past its mouth
                V2 l{}, r{};
                if (!edge_in(a, true, l) || !edge_in(a, false, r)) continue;
                const V2 L = a.xy(a.road_l), R = a.xy(a.road_r), back = a.d * arm_opt(a.sp->id)->in_len;
                fills.push_back({{L.x, L.y}, {l.x, l.y}, {r.x, r.y}, {R.x, R.y}});
                if (dot(l - L, a.r) > 0.1f) cuts.push_back({{L.x, L.y}, {l.x, l.y}, {L.x - back.x, L.y - back.y}});
                if (dot(r - R, a.r) < -0.1f) cuts.push_back({{R.x, R.y}, {r.x, r.y}, {R.x - back.x, R.y - back.y}});
            }
            for (int i = 0; i < n && prm.kind == 0; ++i) {
                const Arm &A = arms[static_cast<std::size_t>(i)], &B = arms[static_cast<std::size_t>((i + 1) % n)];
                if (const auto line = corner_line(i, false); line.size() >= 2) {
                    // asphalt from the streets out to the kerb, none for 2.5 m behind it
                    const V2 Pa = line.front(), Pb = line.back();
                    std::vector<PlatePt> f, c;
                    const auto put = [](std::vector<PlatePt>& to, V2 q) { to.push_back({q.x, q.y}); };
                    put(f, Pa + A.r * 0.4f);
                    for (const auto& q : line) put(f, q), put(c, q);
                    put(f, Pb - B.r * 0.4f);
                    if (const float cr = cross(A.d, B.d); std::fabs(cr) > 0.05f) {
                        const float ta = cross(Pb - Pa, B.d) / cr, tb = cross(Pb - Pa, A.d) / cr; // (X = Pa + A.d ta = Pb + B.d tb)
                        if (ta < -0.05f && tb < -0.05f && ta > -60.f && tb > -60.f) put(f, Pa + A.d * ta - unit(A.d + B.d) * 0.3f);
                    }
                    const auto behind = offset_right(line, 2.5f, 2.5f);
                    for (auto it = behind.rbegin(); it != behind.rend(); ++it) put(c, *it);
                    fills.push_back(std::move(f));
                    cuts.push_back(std::move(c));
                    continue;
                }
                if (n <= 2) continue;
                const float rc = static_cast<std::size_t>(i) < prm.corner_radii.size() && prm.corner_radii[static_cast<std::size_t>(i)] > 0.f
                                     ? prm.corner_radii[static_cast<std::size_t>(i)]
                                     : prm.corner_radius;
                const V2 Pa = A.xy(A.road_l), Pb = B.xy(B.road_r);
                const Corner c = corner_fillet(Pa, A.d, Pb, B.d, (std::max)(0.5f, rc), false);
                if (!c.fillet) continue;
                const float cr = cross(A.d, B.d);
                const V2 X = Pa + A.d * (cross(Pb - Pa, B.d) / cr);
                // (where the two do not really meet - there is a bend or a square between - it is no corner)
                float on = 1e9f;
                for (const auto& w : prm.ways)
                    for (std::size_t k = 1; k < w.x.size() && !w.loose; ++k) {
                        const V2 a{w.x[k - 1], w.y[k - 1]}, e = V2{w.x[k], w.y[k]} - a;
                        const float l2 = dot(e, e), t = l2 > 1e-8f ? (std::clamp)(dot(X - a, e) / l2, 0.f, 1.f) : 0.f;
                        on = (std::min)(on, vlen(X - a - e * t) - w.half);
                    }
                if (on > 1.5f) continue;
                // (a little over the roads themselves, so nothing is left open between)
                const V2 in = unit(A.d + B.d) * -0.3f;
                std::vector<PlatePt> f{{X.x + in.x, X.y + in.y}};
                f.push_back({c.c.front().x + in.x, c.c.front().y + in.y});
                for (const auto& q : c.c) f.push_back({q.x, q.y});
                f.push_back({c.c.back().x + in.x, c.c.back().y + in.y});
                fills.push_back(std::move(f));
            }
            plate = prm.kind == 1 ? plate_shape(ms, strips, fills, 1.2f, 8.f, {C.x, C.y, (std::max)(1.5f, prm.ring_radius - prm.ring_width)}, cuts)
                                  : plate_shape(ms, strips, fills, 0.6f, 8.f, {}, cuts);
            // a mapped island in the wedge between two roads that leave side by side, off the asphalt so far: the ground
            // under it and from there in to where the two part is the crossing's too
            for (int i = 0; i < n && plate.ok && prm.kind == 0 && n > 2; ++i) {
                const Arm &A = arms[static_cast<std::size_t>(i)], &B = arms[static_cast<std::size_t>((i + 1) % n)];
                const float cr = cross(A.d, B.d);
                if (dot(A.d, B.d) < 0.3f || std::fabs(cr) < 0.02f) continue;
                const V2 Pa = A.xy(A.road_l), Pb = B.xy(B.road_r);
                const float ta = cross(Pb - Pa, B.d) / cr, tb = cross(Pb - Pa, A.d) / cr;
                if (ta > -0.05f || tb > -0.05f || ta < -60.f || tb < -60.f) continue;
                const V2 X = Pa + A.d * ta;
                // what of it lies left of A's road and right of B's
                const auto wedge = [&](std::vector<V2> p) {
                    for (const auto& [o, r] : {std::pair{Pa - A.r * 0.3f, A.r * -1.f}, std::pair{Pb + B.r * 0.3f, B.r}}) {
                        std::vector<V2> w;
                        for (std::size_t k = 0; k < p.size(); ++k) {
                            const V2 a = p[k], b = p[(k + 1) % p.size()];
                            const float x = dot(a - o, r), y = dot(b - o, r);
                            if (x >= 0.f) w.push_back(a);
                            if ((x >= 0.f) != (y >= 0.f)) w.push_back(a + (b - a) * (x / (x - y)));
                        }
                        p = std::move(w);
                    }
                    return p;
                };
                const auto size = [](const std::vector<V2>& p) {
                    float s = 0.f;
                    for (std::size_t k = 0; k < p.size(); ++k) s += 0.5f * cross(p[k], p[(k + 1) % p.size()]);
                    return std::fabs(s);
                };
                for (const auto& ri : prm.real_islands) {
                    if (!ri.mapped || ri.x.size() < 3 || ri.x.size() != ri.y.size()) continue;
                    std::vector<V2> rim, pts{X};
                    V2 mid{};
                    float on = 0.f, out = 1e9f, wide = 0.f;
                    for (std::size_t k = 0; k < ri.x.size(); ++k) {
                        const V2 q{ri.x[k], ri.y[k]};
                        rim.push_back(q), mid = mid + q * (1.f / static_cast<float>(ri.x.size()));
                        wide = (std::max)(wide, vlen(q - rim[0]));
                        on += plate.at(q.x, q.y) < 0.f ? 1.f : 0.f;
                        out = (std::min)(out, (std::min)(dot(q - A.E, A.d), dot(q - B.E, B.d)));
                        for (const V2 g : {V2{1.2f, 0.f}, V2{-1.2f, 0.f}, V2{0.f, 1.2f}, V2{0.f, -1.2f}}) pts.push_back(q + g);
                    }
                    // (beside at least one of the two mouths' roads inside the crossing, small, and not on the asphalt yet)
                    if (wide > 20.f || out > 0.f || on > 0.5f * static_cast<float>(rim.size()) || plate.at(mid.x, mid.y) < 0.f) continue;
                    if (size(wedge(rim)) < 0.5f * size(rim)) continue;
                    // the smallest round all of it
                    std::sort(pts.begin(), pts.end(), [](V2 a, V2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
                    std::vector<V2> hull;
                    for (int side = 0; side < 2; ++side) {
                        const std::size_t from = hull.size();
                        for (const V2 q : pts) {
                            while (hull.size() >= from + 2 && cross(hull.back() - hull[hull.size() - 2], q - hull.back()) <= 0.f) hull.pop_back();
                            hull.push_back(q);
                        }
                        hull.pop_back();
                        std::reverse(pts.begin(), pts.end());
                    }
                    std::vector<PlatePt> f;
                    for (const V2 q : wedge(hull)) f.push_back({q.x, q.y});
                    if (f.size() < 3) continue;
                    auto more = fills;
                    more.push_back(std::move(f));
                    auto again = plate_shape(ms, strips, more, 0.6f, 8.f, {}, cuts);
                    if (!again.ok || again.order != plate.order || again.holes.size() != plate.holes.size()) continue;
                    plate = std::move(again), fills = std::move(more);
                }
            }
            // where an island is mapped, what the streets leave open right there is a guess at that one: paved but for what
            // is the mapped one's too (that stays open, so the lanes keep off it), and the rest of the mapped one is put on
            if (plate.ok && prm.kind == 0 && !plate.holes.empty()) {
                const auto in_loop = [](const auto& q, auto px, auto py, std::size_t m, float x, float y) {
                    bool in = false;
                    for (std::size_t i = 0, j = m - 1; i < m; j = i++)
                        if ((py(q, i) > y) != (py(q, j) > y) && x < (px(q, j) - px(q, i)) * (y - py(q, i)) / (py(q, j) - py(q, i)) + px(q, i)) in = !in;
                    return in;
                };
                auto more = fills;
                float least = 8.f;
                for (const auto& h : plate.holes) {
                    if (h.size() < 3) continue;
                    PlatePt lo = h[0], hi = h[0], mid{};
                    for (const auto& q : h) {
                        lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
                        mid.x += q.x / static_cast<float>(h.size()), mid.y += q.y / static_cast<float>(h.size());
                    }
                    for (const auto& ri : prm.real_islands) {
                        if (!ri.mapped || ri.x.size() < 3 || ri.x.size() != ri.y.size()) continue;
                        float size = 0.f;
                        for (std::size_t i = 0, j = ri.x.size() - 1; i < ri.x.size(); j = i++) size += 0.5f * (ri.x[j] * ri.y[i] - ri.x[i] * ri.y[j]);
                        int all = 0, both = 0;
                        for (float y = lo.y + 0.25f; y < hi.y; y += 0.5f)
                            for (float x = lo.x + 0.25f; x < hi.x; x += 0.5f) {
                                if (!in_loop(h, [](const auto& q, std::size_t i) { return q[i].x; }, [](const auto& q, std::size_t i) { return q[i].y; }, h.size(), x, y)) continue;
                                ++all;
                                both += in_loop(ri, [](const auto& q, std::size_t i) { return q.x[i]; }, [](const auto& q, std::size_t i) { return q.y[i]; }, ri.x.size(), x, y);
                            }
                        const float hole = 0.25f * static_cast<float>(all), on = 0.25f * static_cast<float>(both);
                        size = std::fabs(size);
                        if (hole > 4.f * size || on < 0.3f * (std::min)(hole, size)) continue;
                        std::vector<PlatePt> f;
                        for (const auto& q : h) {
                            const V2 out = unit(V2{q.x - mid.x, q.y - mid.y});
                            f.push_back({q.x + out.x * 0.6f, q.y + out.y * 0.6f});
                        }
                        const auto beyond = [&](float x, float y) { // (metres to the mapped one, under 0 on it)
                            const V2 p{x, y};
                            float d = 1e9f;
                            for (std::size_t i = 0, j = ri.x.size() - 1; i < ri.x.size(); j = i++) {
                                const V2 a{ri.x[j], ri.y[j]}, e = V2{ri.x[i], ri.y[i]} - a;
                                const float l2 = dot(e, e), t = l2 > 1e-8f ? (std::clamp)(dot(p - a, e) / l2, 0.f, 1.f) : 0.f;
                                d = (std::min)(d, vlen(p - a - e * t));
                            }
                            return in_loop(ri, [](const auto& q, std::size_t i) { return q.x[i]; }, [](const auto& q, std::size_t i) { return q.y[i]; }, ri.x.size(), x, y) ? -d : d;
                        };
                        for (auto& part : plate_carve(f, beyond, 0.5f)) more.push_back(std::move(part));
                        least = (std::min)(least, (std::max)(2.f, 0.5f * on));
                        break;
                    }
                }
                // (taken only where every island is still there: a sliver of one would be closed as a gap)
                if (more.size() > fills.size())
                    for (const float m : {8.f, least}) {
                        auto again = plate_shape(ms, strips, more, 0.6f, m, {}, cuts);
                        if (!again.ok || again.holes.size() != plate.holes.size()) continue;
                        plate = std::move(again);
                        break;
                    }
            }
            if (!plate.ok) {
                res.ways_note = std::string("no ground: ") + plate.why;
                if (plate.lost >= 0 && !prm.quiet) {
                    const Arm& a = arms[static_cast<std::size_t>(plate.lost)];
                    log::info("junction: " + res.ways_note + " " + std::to_string(a.sp->id) + " at " + std::to_string(a.E.x) + "," + std::to_string(a.E.y) + " dir " + std::to_string(a.d.x) + "," + std::to_string(a.d.y));
                }
                break;
            }
            const int first = static_cast<int>(std::find(plate.order.begin(), plate.order.end(), 0) - plate.order.begin());
            bool same = true;
            for (int i = 0; i < n; ++i) same &= plate.order[static_cast<std::size_t>((first + i) % n)] == i;
            if (same) {
                std::rotate(plate.corner.begin(), plate.corner.begin() + first, plate.corner.end());
                for (auto* v : {&plate.open, &plate.off_a, &plate.off_b}) std::rotate(v->begin(), v->begin() + first, v->end());
                break;
            }
            plate.ok = false;
            res.ways_note = "no ground: order";
            if (pass) break;
            std::vector<Arm> v;
            for (const int k : plate.order) v.push_back(arms[static_cast<std::size_t>(k)]);
            arms.swap(v);
        }
    }
    const bool ground = plate.ok;
    res.from_ways = ground;
    if (ground) res.ways_note = plate.floor.empty() ? "ground" : "ground, mouths crossed";
    if (ground) prm.refuges = prm.turn_islands = prm.median_ext = false; // (its islands are the real ones)
    // keep side, read from the splines: + = outgoing lanes lie on +u of the incoming ones (right-hand traffic)
    int vote = 0;
    for (const auto& a : arms) {
        float ui = 0.f, uo = 0.f;
        int ni = 0, no = 0;
        for (const auto& ln : a.lanes) {
            if (ln.typ == 1 || (ln.in && ln.out)) continue;
            if (ln.in) {
                ui += ln.u;
                ++ni;
            } else {
                uo += ln.u;
                ++no;
            }
        }
        if (ni && no) vote += (uo / static_cast<float>(no) > ui / static_cast<float>(ni)) ? 1 : -1;
    }
    const float sigma = vote > 0 || (vote == 0 && prm.drive_side != 1) ? 1.f : -1.f;
    res.right_hand = sigma > 0.f;

    // z of the road surface anywhere: each mouth carries its road on into the junction (its height across and how
    // it climbs, as a plane leaving the mouth), blended by distance. Exact on a mouth with the road's own slope, so
    // a junction on a hill is one smooth ramp: the plain distance blend of the mouths' heights made a flat terrace
    // in front of every mouth and a step at the cut.
    std::vector<std::vector<std::pair<float, float>>> arm_slope(arms.size());
    for (std::size_t ai = 0; ai < arms.size(); ++ai) {
        const auto& a = arms[ai];
        for (int i = 0; i <= 8; ++i) {
            const float u = a.side_l + (a.side_r - a.side_l) * static_cast<float>(i) / 8.f;
            arm_slope[ai].push_back({u, (std::clamp)(a.zslope_out(u), -0.3f, 0.3f)});
        }
    }
    auto slope_at = [&](std::size_t ai, float u) {
        const auto& v = arm_slope[ai];
        if (v.empty()) return 0.f;
        if (u <= v.front().first) return v.front().second;
        for (std::size_t i = 1; i < v.size(); ++i)
            if (u <= v[i].first) {
                const float du = v[i].first - v[i - 1].first;
                const float t = du > 1e-5f ? (u - v[i - 1].first) / du : 0.f;
                return v[i - 1].second + (v[i].second - v[i - 1].second) * t;
            }
        return v.back().second;
    };
    // The road that runs through (the main road picked in the panel, else two roads facing each other with the same
    // carriageway, clearly the widest pair): between its two mouths its own cross-section is carried from one
    // mouth to the other (each lateral offset a Hermite from A's height to B's, both grades kept) - its crown,
    // cant and kerbs stay where the splines have them. The membrane over the whole crossing averaged the roads
    // and left a "belly" in the middle that followed none of them. The other roads then meet this corridor.
    // OMSI_JUNC_NO_THROUGH=1 turns it off (A/B).
    int thr_a = -1, thr_b = -1;
    float thr_L = 0.f, thr_midA = 0.f, thr_midB = 0.f;
    V2 thr_PA{}, thr_dir{}, thr_nrm{};
    if (prm.kind == 0 && arms.size() >= 3 && !std::getenv("OMSI_JUNC_NO_THROUGH")) {
        auto width = [](const Arm& a) { return a.road_r - a.road_l; };
        if (mains_on) {
            if (dot(arms[static_cast<std::size_t>(main_a)].d, arms[static_cast<std::size_t>(main_b)].d) < -0.8f) {
                thr_a = main_a;
                thr_b = main_b;
            }
        } else {
            float best = 0.f, second = 0.f;
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    const Arm& A = arms[static_cast<std::size_t>(i)];
                    const Arm& B = arms[static_cast<std::size_t>(j)];
                    if (A.mesh_only || B.mesh_only || dot(A.d, B.d) > -0.92f) continue;
                    if (std::fabs(width(A) - width(B)) > 1.2f) continue;
                    const float w = (std::min)(width(A), width(B));
                    if (w > best) {
                        second = best;
                        best = w;
                        thr_a = i;
                        thr_b = j;
                    } else {
                        second = (std::max)(second, w);
                    }
                }
            // (two equal pairs - a crossing of two like roads: none goes through, the membrane as before)
            if (thr_a >= 0 && second > 0.f && best - second < 1.f) thr_a = thr_b = -1;
            // (the other roads must be clearly narrower too: a road as wide as the through one is no side road)
            if (thr_a >= 0)
                for (int i = 0; i < n; ++i)
                    if (i != thr_a && i != thr_b && width(arms[static_cast<std::size_t>(i)]) > best + 0.5f) thr_a = thr_b = -1;
        }
        if (thr_a >= 0) {
            const Arm& A = arms[static_cast<std::size_t>(thr_a)];
            const Arm& B = arms[static_cast<std::size_t>(thr_b)];
            thr_midA = 0.5f * (A.road_l + A.road_r);
            thr_midB = 0.5f * (B.road_l + B.road_r);
            thr_PA = A.xy(thr_midA);
            const V2 PB = B.xy(thr_midB);
            thr_L = vlen(PB - thr_PA);
            if (thr_L < 1.f || thr_L > 120.f) {
                thr_a = thr_b = -1;
            } else {
                thr_dir = (PB - thr_PA) * (1.f / thr_L);
                thr_nrm = A.r; // (A's right: B's left, its u runs the other way)
                if (!prm.quiet) log::info("junction: through road " + std::to_string(A.sp->id) + " - " + std::to_string(B.sp->id) +
                          (mains_on ? " (main road)" : " (auto)"));
            }
        }
    }
    bool thr_on = thr_a >= 0;
    // corridor height at p, and how much p belongs to it (1 on its carriageway, 0 at its sidewalks' outer edge)
    auto thr_z = [&](V2 p, float& w) {
        w = 0.f;
        if (!thr_on) return 0.f;
        const Arm& A = arms[static_cast<std::size_t>(thr_a)];
        const Arm& B = arms[static_cast<std::size_t>(thr_b)];
        const float t = dot(p - thr_PA, thr_dir) / thr_L;
        const float l = dot(p - thr_PA, thr_nrm);
        if (t < -0.05f || t > 1.05f) return 0.f;
        const float uA = thr_midA + l, uB = thr_midB - l;
        const float in_l = A.road_l - uA, in_r = uA - A.road_r; // > 0: outside the carriageway
        const float out = (std::max)(in_l, in_r);
        static const float kfade = std::getenv("OMSI_JUNC_FADE") ? static_cast<float>(std::atof(std::getenv("OMSI_JUNC_FADE"))) : 1.5f; // (A/B: how far past its kerb, in sidewalk widths, the through road gives way)
        const float fade = (std::max)(1.f, kfade * (out == in_l ? A.road_l - A.side_l : A.side_r - A.road_r));
        if (out >= fade) return 0.f;
        const float f = out <= 0.f ? 1.f : 1.f - out / fade;
        w = f * f * (3.f - 2.f * f);
        const float ua = (std::clamp)(uA, A.road_l, A.road_r), ub = (std::clamp)(uB, B.road_l, B.road_r);
        const float z0 = A.zsurf(ua), z1 = B.zsurf(ub);
        const float m0 = -slope_at(static_cast<std::size_t>(thr_a), ua) * thr_L;
        const float m1 = slope_at(static_cast<std::size_t>(thr_b), ub) * thr_L;
        const float tt = (std::clamp)(t, 0.f, 1.f), t2 = tt * tt, t3 = t2 * tt;
        return (2.f * t3 - 3.f * t2 + 1.f) * z0 + (t3 - 2.f * t2 + tt) * m0 + (-2.f * t3 + 3.f * t2) * z1 + (t3 - t2) * m1;
    };
    // (a side road far above / below the through road - a junction on a steep hill - would fold at the corridor's
    // edge: the through road then gives way to the membrane as before)
    if (thr_on) {
        const Arm& A = arms[static_cast<std::size_t>(thr_a)];
        for (int i = 0; i < n && thr_on; ++i) {
            if (i == thr_a || i == thr_b) continue;
            const Arm& S = arms[static_cast<std::size_t>(i)];
            const V2 q = S.xy(0.5f * (S.road_l + S.road_r));
            const float l = dot(q - thr_PA, thr_nrm);
            const float le = (std::clamp)(l, A.road_l - thr_midA, A.road_r - thr_midA);
            const V2 qe = q + thr_nrm * (le - l);
            float w = 0.f;
            const float ze = thr_z(qe, w);
            const float grade = std::fabs(S.zsurf(0.5f * (S.road_l + S.road_r)) - ze) / (std::max)(2.f, vlen(q - qe));
            if (w < 0.5f || grade > 0.06f) {
                if (!prm.quiet) log::info("junction: through road off (side road " + std::to_string(S.sp->id) + " grade " +
                          std::to_string(static_cast<int>(grade * 100.f)) + "%)");
                thr_on = false;
            }
        }
    }
    // A smooth surface over the whole junction (a cubic in x, y fitted to every mouth's heights and the way its
    // road climbs into the junction), each mouth's own plane blended in only near it (its crown / cant exact at
    // the cut). The distance blend alone made a terrace in front of every mouth and waves between roads at very
    // different heights.
    std::array<double, 10> zc_poly{};
    const float zs_scale = [&] {
        float m = 4.f;
        for (const auto& a : arms) m = (std::max)(m, vlen(a.E - C));
        return m;
    }();
    auto mono = [&](V2 p, std::array<double, 10>& m) {
        const double x = (p.x - C.x) / zs_scale, y = (p.y - C.y) / zs_scale;
        m = {1.0, x, y, x * x, x * y, y * y, x * x * x, x * x * y, x * y * y, y * y * y};
    };
    {
        std::array<std::array<double, 10>, 10> M{};
        std::array<double, 10> b{};
        std::array<double, 10> m{};
        for (std::size_t ai = 0; ai < arms.size(); ++ai) {
            const auto& a = arms[ai];
            for (int i = 0; i <= 8; ++i) {
                const float u = a.side_l + (a.side_r - a.side_l) * static_cast<float>(i) / 8.f;
                for (float t : {0.f, 2.f, 4.f}) {
                    const V2 p = a.xy(u) - a.d * t;
                    const double z = a.zsurf(u) - slope_at(ai, u) * t;
                    mono(p, m);
                    for (int r = 0; r < 10; ++r) {
                        b[r] += m[r] * z;
                        for (int c = 0; c < 10; ++c) M[r][c] += m[r] * m[c];
                    }
                }
            }
        }
        // (a pull towards a plane where the mouths say little: two arms in a line leave the cross direction free)
        for (int r = 3; r < 10; ++r) M[r][r] += r < 6 ? 0.02 : 0.05;
        for (int r = 0; r < 3; ++r) M[r][r] += 1e-9;
        // Gauss-Jordan
        std::array<int, 10> piv{};
        for (int c = 0; c < 10; ++c) piv[c] = c;
        bool ok = true;
        for (int c = 0; c < 10 && ok; ++c) {
            int best = c;
            for (int r = c + 1; r < 10; ++r)
                if (std::fabs(M[r][c]) > std::fabs(M[best][c])) best = r;
            if (std::fabs(M[best][c]) < 1e-12) {
                ok = false;
                break;
            }
            std::swap(M[best], M[c]);
            std::swap(b[best], b[c]);
            for (int r = 0; r < 10; ++r) {
                if (r == c) continue;
                const double f = M[r][c] / M[c][c];
                if (f == 0.0) continue;
                for (int k = c; k < 10; ++k) M[r][k] -= f * M[c][k];
                b[r] -= f * b[c];
            }
        }
        if (ok)
            for (int c = 0; c < 10; ++c) zc_poly[c] = b[c] / M[c][c];
        else {
            float zm = 0.f;
            for (const auto& a : arms) zm += a.zsurf(0.5f * (a.road_l + a.road_r));
            zc_poly[0] = zm / static_cast<float>(arms.size());
        }
    }
    auto z_poly = [&](V2 p) {
        std::array<double, 10> m{};
        mono(p, m);
        double z = 0.0;
        for (int k = 0; k < 10; ++k) z += zc_poly[k] * m[k];
        return static_cast<float>(z);
    };
    // The surface between the mouths: a membrane (each point the mean of its neighbours, a harmonic surface) held
    // by every road a few metres out past its mouth - its crown and the way it climbs. It never rises over the
    // highest road nor dips under the lowest: no humps, no waves, no terraces between roads metres apart in height,
    // and a tilted plane stays one. (The cubic fitted before overshot between roads at very different heights.)
    bool harm_on = false;
    float hx0 = 0.f, hy0 = 0.f, hcell = 1.f;
    int hnx = 0, hny = 0;
    std::vector<float> hz; // (counted from h_base: up in the hills a float's last digits kept it from ever settling)
    float h_base = 0.f;
    for (const auto& a : arms) h_base += a.zsurf(0.5f * (a.road_l + a.road_r)) / static_cast<float>(arms.size());
    {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& a : arms)
            for (const float u : {a.side_l, a.side_r})
                for (const float tt : {0.f, 7.f}) {
                    const V2 q = a.xy(u) + a.d * tt;
                    x0 = (std::min)(x0, q.x);
                    y0 = (std::min)(y0, q.y);
                    x1 = (std::max)(x1, q.x);
                    y1 = (std::max)(y1, q.y);
                }
        x0 -= 3.f;
        y0 -= 3.f;
        x1 += 3.f;
        y1 += 3.f;
        // (a map's worth of crossings: half as fine)
        hcell = (std::clamp)((std::max)(x1 - x0, y1 - y0) / (prm.quiet ? 60.f : 110.f), prm.quiet ? 0.6f : 0.35f, 1.5f);
        hnx = static_cast<int>((x1 - x0) / hcell) + 2;
        hny = static_cast<int>((y1 - y0) / hcell) + 2;
        hx0 = x0;
        hy0 = y0;
        if (arms.size() >= 2 && hnx * hny <= 200000 && !prm.links_only) {
            const std::size_t N = static_cast<std::size_t>(hnx) * static_cast<std::size_t>(hny);
            hz.assign(N, 0.f);
            std::vector<float> fsum(N, 0.f);
            std::vector<int> fcnt(N, 0);
            for (std::size_t ai = 0; ai < arms.size(); ++ai) {
                const auto& a = arms[ai];
                const float u0 = (std::min)(a.road_l, a.side_l + 0.01f), u1 = (std::max)(a.road_r, a.side_r - 0.01f);
                for (float u = u0; u <= u1 + 1e-3f; u += 0.5f * hcell)
                    for (float tt = 0.f; tt <= 6.f; tt += 0.5f * hcell) {
                        const float uc = (std::clamp)(u, a.road_l, a.road_r);
                        const V2 q = a.xy(u) + a.d * tt;
                        const int ix = static_cast<int>(std::lround((q.x - hx0) / hcell)), iy = static_cast<int>(std::lround((q.y - hy0) / hcell));
                        if (ix < 0 || iy < 0 || ix >= hnx || iy >= hny) continue;
                        const std::size_t c = static_cast<std::size_t>(iy) * static_cast<std::size_t>(hnx) + static_cast<std::size_t>(ix);
                        fsum[c] += a.zsurf(uc) - h_base + slope_at(ai, uc) * tt;
                        ++fcnt[c];
                    }
            }
            std::vector<char> fixed(N, 0);
            for (std::size_t c = 0; c < N; ++c) {
                if (thr_on) { // (the through road's carriageway holds the membrane at its own heights)
                    const int ix = static_cast<int>(c % static_cast<std::size_t>(hnx)), iy = static_cast<int>(c / static_cast<std::size_t>(hnx));
                    float w = 0.f;
                    const float zc = thr_z(V2{hx0 + hcell * static_cast<float>(ix), hy0 + hcell * static_cast<float>(iy)}, w);
                    if (w >= 0.999f) {
                        fixed[c] = 1;
                        hz[c] = zc - h_base;
                        continue;
                    }
                }
                if (fcnt[c]) {
                    fixed[c] = 1;
                    hz[c] = fsum[c] / static_cast<float>(fcnt[c]);
                } else {
                    const int ix = static_cast<int>(c % static_cast<std::size_t>(hnx)), iy = static_cast<int>(c / static_cast<std::size_t>(hnx));
                    hz[c] = z_poly(V2{hx0 + hcell * static_cast<float>(ix), hy0 + hcell * static_cast<float>(iy)}) - h_base;
                }
            }
            // relaxation (over-relaxed Gauss-Seidel); the grid's own edge free (no slope across it). The factor is
            // the optimum for the grid's size (2 / (1 + sin(pi / n))): 1.85 took about a thousand sweeps of a big
            // crossing's grid, on the editor's frame, to the same few millimetres.
            const float omega = 2.f / (1.f + std::sin(kPi / static_cast<float>((std::max)(8, (std::max)(hnx, hny)))));
            for (int it = 0; it < 4000; ++it) {
                float md = 0.f;
                for (int iy = 0; iy < hny; ++iy)
                    for (int ix = 0; ix < hnx; ++ix) {
                        const std::size_t c = static_cast<std::size_t>(iy) * static_cast<std::size_t>(hnx) + static_cast<std::size_t>(ix);
                        if (fixed[c]) continue;
                        float s = 0.f;
                        int k = 0;
                        if (ix > 0) { s += hz[c - 1]; ++k; }
                        if (ix + 1 < hnx) { s += hz[c + 1]; ++k; }
                        if (iy > 0) { s += hz[c - static_cast<std::size_t>(hnx)]; ++k; }
                        if (iy + 1 < hny) { s += hz[c + static_cast<std::size_t>(hnx)]; ++k; }
                        const float nv = hz[c] + omega * (s / static_cast<float>(k) - hz[c]);
                        md = (std::max)(md, std::fabs(nv - hz[c]));
                        hz[c] = nv;
                    }
                if (md < 1.5e-4f) break; // (left error ~ md / (1 - rate): a few mm, as the old 2e-5 at 1.85)
            }
            harm_on = true;
            {
                // (diagnostics: how far the surface's highest point stands over the highest lane at the mouths - a
                // raised median read as road held the middle up by its height)
                float lane_max = -1e9f;
                for (const auto& a : arms)
                    for (const auto& ln : a.lanes)
                        if (ln.typ == 0) lane_max = (std::max)(lane_max, a.zsurf(ln.u));
                const float peak = h_base + *std::max_element(hz.begin(), hz.end());
                if (lane_max > -1e8f)
                    if (!prm.quiet) log::info("junction: surface peak " + std::to_string(static_cast<int>(std::lround((peak - lane_max) * 100.f))) +
                              " cm over the highest lane");
            }
        }
    }
    auto z_base = [&](V2 p) {
        if (!harm_on) return z_poly(p);
        const float fx = (std::clamp)((p.x - hx0) / hcell, 0.f, static_cast<float>(hnx - 1) - 1e-3f);
        const float fy = (std::clamp)((p.y - hy0) / hcell, 0.f, static_cast<float>(hny - 1) - 1e-3f);
        const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
        const float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
        auto H = [&](int x, int y) { return hz[static_cast<std::size_t>(y) * static_cast<std::size_t>(hnx) + static_cast<std::size_t>(x)]; };
        const int ix1 = (std::min)(ix + 1, hnx - 1), iy1 = (std::min)(iy + 1, hny - 1);
        return h_base + (H(ix, iy) * (1.f - tx) + H(ix1, iy) * tx) * (1.f - ty) + (H(ix, iy1) * (1.f - tx) + H(ix1, iy1) * tx) * ty;
    };
    // Two roads joined (a union, no real crossing): the plate is a Coons patch - a structured quad grid between
    // the two mouths, the kerb lines its sides - and its height goes column by column from road A's profile to
    // road B's (a Hermite in the way along, each mouth's grade kept): the crown ("panza") stays and turns into
    // the other road's little by little. The surface of the whole crossing (rings to a centre, a cubic for the
    // heights) lost the crown and left a crease across the middle.
    bool two_on = false;
    int TS = 0, TT = 0;                              // columns / rows (cells)
    std::vector<V2> tg;                              // (TS+1) x (TT+1), row major by t
    std::vector<float> tzA, tzB, tmA, tmB, tL;       // per column: mouth heights, grades (along the way), length
    auto two_zst = [&](float s, float t) {
        const float fs = (std::clamp)(s, 0.f, 1.f) * static_cast<float>(TS);
        const int i0 = (std::min)(static_cast<int>(fs), TS - 1);
        const float f = fs - static_cast<float>(i0);
        auto lerp_c = [&](const std::vector<float>& v) {
            return v[static_cast<std::size_t>(i0)] * (1.f - f) + v[static_cast<std::size_t>(i0 + 1)] * f;
        };
        const float z0 = lerp_c(tzA), z1 = lerp_c(tzB), L = lerp_c(tL);
        const float m0 = lerp_c(tmA) * L, m1 = lerp_c(tmB) * L;
        const float tt = (std::clamp)(t, 0.f, 1.f), t2 = tt * tt, t3 = t2 * tt;
        return (2.f * t3 - 3.f * t2 + 1.f) * z0 + (t3 - 2.f * t2 + tt) * m0 + (-2.f * t3 + 3.f * t2) * z1 + (t3 - t2) * m1;
    };
    // (s, t) of a point: in a cell of the grid, else at the nearest point of the grid's outline
    auto two_st = [&](V2 p, float& s, float& t) {
        auto G = [&](int i, int j) { return tg[static_cast<std::size_t>(j) * static_cast<std::size_t>(TS + 1) + static_cast<std::size_t>(i)]; };
        const float dS = 1.f / static_cast<float>(TS), dT = 1.f / static_cast<float>(TT);
        for (int j = 0; j < TT; ++j)
            for (int i = 0; i < TS; ++i) {
                const V2 a = G(i, j), b = G(i + 1, j), c = G(i + 1, j + 1), d = G(i, j + 1);
                const float mnx = (std::min)((std::min)(a.x, b.x), (std::min)(c.x, d.x)) - 1e-3f;
                const float mxx = (std::max)((std::max)(a.x, b.x), (std::max)(c.x, d.x)) + 1e-3f;
                const float mny = (std::min)((std::min)(a.y, b.y), (std::min)(c.y, d.y)) - 1e-3f;
                const float mxy = (std::max)((std::max)(a.y, b.y), (std::max)(c.y, d.y)) + 1e-3f;
                if (p.x < mnx || p.x > mxx || p.y < mny || p.y > mxy) continue;
                // two triangles (a b c) / (a c d), barycentric
                const V2 tri[2][3] = {{a, b, c}, {a, c, d}};
                const float ts_[2][3][2] = {{{0, 0}, {1, 0}, {1, 1}}, {{0, 0}, {1, 1}, {0, 1}}};
                for (int k = 0; k < 2; ++k) {
                    const V2 A0 = tri[k][0], B0 = tri[k][1], C0 = tri[k][2];
                    const float den = cross(B0 - A0, C0 - A0);
                    if (std::fabs(den) < 1e-9f) continue;
                    const float l1 = cross(p - A0, C0 - A0) / den, l2 = cross(B0 - A0, p - A0) / den, l0 = 1.f - l1 - l2;
                    if (l0 < -1e-4f || l1 < -1e-4f || l2 < -1e-4f) continue;
                    s = (static_cast<float>(i) + l1 * ts_[k][1][0] + l2 * ts_[k][2][0]) * dS;
                    t = (static_cast<float>(j) + l1 * ts_[k][1][1] + l2 * ts_[k][2][1]) * dT;
                    return;
                }
            }
        float best = 1e30f;
        auto edge = [&](V2 a, V2 b, float sa, float ta, float sb, float tb) {
            const V2 ab = b - a;
            const float l2 = dot(ab, ab);
            const float f = l2 > 1e-9f ? (std::clamp)(dot(p - a, ab) / l2, 0.f, 1.f) : 0.f;
            const float dd = vlen(p - (a + ab * f));
            if (dd < best) {
                best = dd;
                s = sa + (sb - sa) * f;
                t = ta + (tb - ta) * f;
            }
        };
        for (int i = 0; i < TS; ++i) {
            edge(G(i, 0), G(i + 1, 0), i * dS, 0.f, (i + 1) * dS, 0.f);
            edge(G(i, TT), G(i + 1, TT), i * dS, 1.f, (i + 1) * dS, 1.f);
        }
        for (int j = 0; j < TT; ++j) {
            edge(G(0, j), G(0, j + 1), 0.f, j * dT, 0.f, (j + 1) * dT);
            edge(G(TS, j), G(TS, j + 1), 1.f, j * dT, 1.f, (j + 1) * dT);
        }
    };
    auto z_road = [&](V2 p) {
        if (two_on) {
            float s = 0.f, t = 0.f;
            two_st(p, s, t);
            return two_zst(s, t);
        }
        float zp = z_base(p);
        float thr_w = 0.f;
        if (thr_on) {
            const float zc = thr_z(p, thr_w);
            zp += (zc - zp) * thr_w; // (on the through road's carriageway: its own surface, exactly)
        }
        constexpr std::size_t kMaxArms = 16;
        std::array<float, kMaxArms> sv{}, rv{};
        const std::size_t na = (std::min)(arms.size(), kMaxArms);
        float smax = 0.f;
        for (std::size_t ai = 0; ai < na; ++ai) {
            const auto& a = arms[ai];
            const float u = (std::clamp)(dot(p - a.E, a.r), a.side_l, a.side_r);
            const V2 q = a.xy(u);
            const float dd = vlen(p - q);
            float D = (std::clamp)(0.9f * vlen(a.E - C), 4.f, 25.f);
            float keep = 1.f;
            if (thr_on && static_cast<int>(ai) != thr_a && static_cast<int>(ai) != thr_b) {
                // (a side road's own plane gives way all along the room it has up to the through road's kerb: held as far as
                // the kerb, the whole twist from one to the other was squeezed into the through road's sidewalk)
                const Arm& T = arms[static_cast<std::size_t>(thr_a)];
                const float l = dot(q - thr_PA, thr_nrm);
                const float room = (std::max)(l - (T.road_r - thr_midA), (T.road_l - thr_midA) - l);
                if (room > 1.f && std::fabs(dot(a.d, thr_nrm)) > 0.2f) D = (std::min)(D, room);
                else keep = 1.f - thr_w; // (alongside it, or right at its kerb)
            }
            if (dd >= D) continue;
            const float f = 1.f - dd / D;
            sv[ai] = f * f * (3.f - 2.f * f) * keep; // smoothstep: 1 at the mouth, 0 (flat) at D
            rv[ai] = a.zsurf(u) + slope_at(ai, u) * dot(p - q, a.d) - zp;
            smax = (std::max)(smax, sv[ai]);
        }
        if (smax <= 0.f) return zp;
        // each arm's weight goes to 0 on another arm's mouth (s * prod(1 - s_other)): on a mouth its own plane
        // wins outright - the cut meets the road exactly
        float corr = 0.f, wsum = 0.f;
        for (std::size_t ai = 0; ai < na; ++ai) {
            if (sv[ai] <= 0.f) continue;
            float w = sv[ai];
            for (std::size_t bj = 0; bj < na; ++bj)
                if (bj != ai) w *= 1.f - sv[bj];
            w += 1e-6f * sv[ai] * sv[ai];
            corr += w * rv[ai];
            wsum += w;
        }
        return zp + smax * corr / wsum;
    };
    for (const auto& a : arms) {
        if (vlen(a.E - C) < 2.5f)
            res.warnings.push_back(i18n::tr_lit("Una calle llega casi al centro: dejá un hueco entre las calles para el cruce."));
    }

    // materials: the chosen arm's asphalt and sidewalk
    auto has_cars = [](const Arm& a) {
        for (const auto& ln : a.lanes)
            if (ln.typ == 0) return true;
        return false;
    };
    int ta_i = (std::clamp)(prm.texture_arm, 0, n - 1);
    if (!has_cars(arms[static_cast<std::size_t>(ta_i)]))
        for (int i = 0; i < n; ++i)
            if (has_cars(arms[static_cast<std::size_t>(i)])) {
                ta_i = i; // (a track's ballast is no asphalt for a level crossing)
                break;
            }
    if (arms[static_cast<std::size_t>(ta_i)].mat_road < 0)
        for (int i = 0; i < n; ++i)
            if (has_cars(arms[static_cast<std::size_t>(i)]) && arms[static_cast<std::size_t>(i)].mat_road >= 0) {
                ta_i = i; // (a road whose asphalt shows: not an invisible lane spline's helper)
                break;
            }
    const Arm& ta = arms[static_cast<std::size_t>(ta_i)];
    auto mat_token = [&](const Arm& a, int mi) -> std::string {
        if (mi < 0 || static_cast<std::size_t>(mi) >= a.def->textures.size()) return {};
        return a.def->textures[static_cast<std::size_t>(mi)];
    };
    auto mat_alpha = [&](const Arm& a, int mi) -> int {
        if (mi < 0 || static_cast<std::size_t>(mi) >= a.def->texture_alpha.size()) return 0;
        return a.def->texture_alpha[static_cast<std::size_t>(mi)];
    };
    res.materials.push_back({ta.sp->sli_path, mat_token(ta, ta.mat_road), mat_alpha(ta, ta.mat_road)});
    if (!prm.tex_road.empty()) res.materials.back().file = prm.tex_road;
    const Arm* side_src = &ta;
    if (ta.mat_side < 0)
        for (const auto& a : arms)
            if (a.mat_side >= 0) {
                side_src = &a;
                break;
            }
    res.materials.push_back({side_src->sp->sli_path, mat_token(*side_src, side_src->mat_side),
                             mat_alpha(*side_src, side_src->mat_side)});
    if (!prm.tex_side.empty()) res.materials.back().file = prm.tex_side;
    // the kerb: the spline's own kerb texture (as its mesh lays it), else the sidewalk's; the island: the sidewalk's
    const Arm* kerb_src = ta.mat_kerb >= 0 ? &ta : nullptr;
    if (!kerb_src)
        for (const auto& a : arms)
            if (a.mat_kerb >= 0) {
                kerb_src = &a;
                break;
            }
    const JunctionMaterial side_mat = res.materials[1];
    if (kerb_src)
        res.materials.push_back({kerb_src->sp->sli_path, mat_token(*kerb_src, kerb_src->mat_kerb),
                                 mat_alpha(*kerb_src, kerb_src->mat_kerb)});
    else
        res.materials.push_back(side_mat);
    if (!prm.tex_kerb.empty()) res.materials.back().file = prm.tex_kerb;
    res.materials.push_back(side_mat);
    if (prm.dome) res.materials.back() = JunctionMaterial{side_mat.sli, {}, 0, {}, {}}; // painted white
    if (!prm.tex_island.empty()) res.materials.back().file = prm.tex_island;
    const float ts = prm.texture_scale > 0.05f ? 1.f / prm.texture_scale : 1.f;
    const bool own_size = prm.tex_road_m > 0.f && !prm.tex_road.empty(); // (a tile as many metres each way, not stretched over the street's width)
    const float rsu = own_size ? ts / prm.tex_road_m : ta.road_su * ts, rsv = own_size ? ts / prm.tex_road_m : ta.road_sv * ts;
    const float ssu = side_src->side_su * ts, ssv = side_src->side_sv * ts;
    const V2 tex_d = ta.d, tex_r = ta.r;
    constexpr int kMatRoad = 0, kMatSide = 1, kMatKerb = 2, kMatIsland = 3;
    // (an island's kerb - a refuge, a median's nose: the kerb's own, or painted yellow; settled at the end)
    constexpr int kMatIslandKerb = 999;
    // (the top of a median / the roundabout's island: grass if asked, else the island's own; settled at the end)
    constexpr int kMatGreen = 998;
    constexpr int kGrassTop = 997; // (grass whatever was asked: an island that is green in the photo)
    // kerb face uv: across = the spline's kerb strip from its foot (f 0) to its top (f 1), along = metres walked
    const bool kerb_own = kerb_src != nullptr && prm.tex_kerb.empty();
    auto kerb_uv = [&](float along_m, float f, float h, float& u, float& v) {
        if (kerb_own) {
            u = kerb_src->kerb_uv0 + (kerb_src->kerb_uv1 - kerb_src->kerb_uv0) * f;
            v = along_m * kerb_src->kerb_sv * ts;
        } else {
            u = along_m * side_src->side_sv * ts;
            v = h * f * side_src->side_su * ts;
        }
    };

    // --- outline of the road plate (anticlockwise) and the kerb corners ---
    const bool circ = prm.kind == 1;     // traffic goes round
    const bool ring = circ && !ground;   // and the plate is drawn as a ring (else as its streets are)
    float Ro = prm.ring_radius, Ri = 0.f;
    if (circ && ground) {
        Ri = (std::max)(1.5f, Ro - prm.ring_width);
        res.ring_radius_used = Ro;
        res.island_radius_used = Ri;
    }
    if (ring) {
        float dmin = 1e9f;
        for (const auto& a : arms) dmin = (std::min)(dmin, vlen(a.E - C));
        // (small roundabouts too: a mini one with a domed island is 4 m or so across)
        const float cap = dmin - 1.5f;
        if (cap < 3.5f) {
            res.error = i18n::tr_lit("No hay lugar para una rotonda: alejá las calles del centro (hueco de al menos 5 m).");
            return res;
        }
        if (Ro > cap) {
            Ro = cap;
            res.warnings.push_back(i18n::tr_lit("Radio de la rotonda reducido para que entre entre las calles."));
        }
        Ro = (std::max)(Ro, 3.5f);
        Ri = (std::max)(Ro < 7.f ? 0.8f : 1.5f, Ro - (std::max)(prm.ring_width, (std::min)(4.f, 0.7f * Ro)));
        res.ring_radius_used = Ro;
        res.island_radius_used = Ri;
    }
    // The two carriageways of one avenue drawn as two one-way splines side by side (Berlin's Hardenberg-,
    // Joachimstaler Strasse...): two arms next to each other, nearly parallel, a few metres apart. Between them is
    // no street corner but the avenue's median: closed by a short nose at the mouth, no U-turn from one to the
    // other. (A street corner there reached far into the junction and the turns ran over it.)
    auto twin = [&](int i, int j) {
        if (ring || i == j) return false;
        const Arm& A = arms[static_cast<std::size_t>(i)];
        const Arm& B = arms[static_cast<std::size_t>(j)];
        if (dot(A.d, B.d) < 0.9f) return false;
        if (j != (i + 1) % n && i != (j + 1) % n) return false;
        // (B's facing edge to A's left, a median's width away)
        const Arm& L = j == (i + 1) % n ? A : B;
        const Arm& R = j == (i + 1) % n ? B : A;
        const float gap = -dot(R.xy(R.road_r) - L.xy(L.road_l), L.r);
        const float ahead = std::fabs(dot(R.xy(R.road_r) - L.xy(L.road_l), L.d));
        return gap > 0.2f && gap < 25.f && ahead < 15.f;
    };
    std::vector<Corner> kerbs(static_cast<std::size_t>(n));
    std::vector<V2> bnd;
    auto push_b = [&](V2 p) {
        if (bnd.empty() || vlen(p - bnd.back()) > 0.03f) bnd.push_back(p);
    };
    // The main road picked in the panel: its kerb lines from one of its mouths to the other, a smooth curve along each
    // edge (its width kept all the way). [0]: from main_a's left edge round to main_b's right edge (anticlockwise, the
    // side of the roads between them), [1]: from main_b's left edge to main_a's right edge. Its interior lies left of
    // the way it is drawn. A corner on that side is kept outside it; the corner between the two (no side road there)
    // is that line itself.
    std::vector<V2> main_edge[2];
    if (mains_on && !ring) {
        auto edge = [&](const Arm& from, const Arm& to) {
            const Pose pa{from.xy(from.road_l), from.d * -1.f, 0.f}, pb{to.xy(to.road_r), to.d, 0.f};
            auto pts = sample_paths(biarc(pa, pb, 0, 0.1f, 0));
            if (pts.size() < 2) pts = {pa.p, pb.p};
            pts.front() = pa.p;
            pts.back() = pb.p;
            return pts;
        };
        main_edge[0] = edge(arms[static_cast<std::size_t>(main_a)], arms[static_cast<std::size_t>(main_b)]);
        main_edge[1] = edge(arms[static_cast<std::size_t>(main_b)], arms[static_cast<std::size_t>(main_a)]);
    }
    // the side of the main road corner i (between road i and i + 1) is on
    auto main_side = [&](int i) {
        for (int k = main_a; k != main_b; k = (k + 1) % n)
            if (k == i) return 0;
        return 1;
    };
    // points inside the main road (left of its kerb line, between its mouths) moved out onto that line
    auto keep_off_main = [&](std::vector<V2>& pts, const std::vector<V2>& E) {
        float L = 0.f;
        for (std::size_t j = 1; j < E.size(); ++j) L += vlen(E[j] - E[j - 1]);
        bool changed = false;
        for (auto& p : pts) {
            float best = 1e9f, s_at = 0.f, acc = 0.f;
            V2 q{}, t{1.f, 0.f};
            for (std::size_t j = 1; j < E.size(); ++j) {
                const V2 a = E[j - 1], ab = E[j] - E[j - 1];
                const float l2 = dot(ab, ab), l = std::sqrt(l2);
                const float tt = l2 > 1e-8f ? (std::clamp)(dot(p - a, ab) / l2, 0.f, 1.f) : 0.f;
                const V2 X = a + ab * tt;
                const float dd = vlen(p - X);
                if (dd < best) {
                    best = dd;
                    q = X;
                    t = l > 1e-6f ? ab * (1.f / l) : t;
                    s_at = acc + tt * l;
                }
                acc += l;
            }
            if (s_at < 0.3f || s_at > L - 0.3f || best > 40.f) continue; // (past its mouths: none of its business)
            if (cross(t, p - q) <= 0.f) continue;                        // (outside already)
            p = q - V2{-t.y, t.x} * 0.02f;
            changed = true;
        }
        return changed;
    };
    float rmin_used = 1e9f;
    for (int i = 0; i < n; ++i) {
        const Arm& A = arms[static_cast<std::size_t>(i)];
        const Arm& B = arms[static_cast<std::size_t>((i + 1) % n)];
        // A's mouth, right edge to left edge
        const float w = A.road_r - A.road_l;
        const int steps = (std::max)(1, static_cast<int>(std::ceil(w / 2.5f)));
        for (int s = 0; s <= steps; ++s)
            push_b(A.xy(A.road_r - w * static_cast<float>(s) / static_cast<float>(steps)));
        const V2 Pa = A.xy(A.road_l), Pb = B.xy(B.road_r);
        float rc = static_cast<std::size_t>(i) < prm.corner_radii.size() && prm.corner_radii[static_cast<std::size_t>(i)] > 0.f
                       ? prm.corner_radii[static_cast<std::size_t>(i)]
                       : prm.corner_radius;
        if (prm.slip_lanes && !ring && !(static_cast<std::size_t>(i) < prm.corner_radii.size() && prm.corner_radii[static_cast<std::size_t>(i)] > 0.f)) {
            // a slip lane round this corner (the kerb lane of a road with 2+ lanes in turning here on its own): a
            // wide sweep, as long as it fits - room between it and the crossing for the island that parts them
            auto count = [](const Arm& a, bool in) {
                int k = 0;
                for (const auto& ln : a.lanes)
                    if (ln.typ == 0 && (in ? (ln.in && !ln.out) : (ln.out && !ln.in))) ++k;
                return k;
            };
            const Arm& F = sigma > 0.f ? A : B; // the road turning here to its kerb side
            const Arm& T = sigma > 0.f ? B : A;
            if (count(F, true) >= 2 && count(T, false) >= 1) rc = (std::max)(rc, 22.f);
        }
        Corner c = ring ? corner_ring(Pa, A.d, Pb, B.d, C, Ro, prm.flare) : corner_fillet(Pa, A.d, Pb, B.d, (std::max)(0.5f, rc));
        const auto line = ring || ground ? std::vector<V2>{} : corner_line(i, true); // (as it is in reality)
        bool given = line.size() >= 2;
        if (!given && !ring && n == 2 && dot(A.d, B.d) < -0.85f) {
            // one street that runs on (a light in the middle of a block, another width): its kerb goes on too, turning no more
            // than the street does. (With room for a turning vehicle it stood out 3 m on a bend, like a bus bay.)
            auto pts = sample_paths(biarc({Pa, A.d * -1.f, 0.f}, {Pb, B.d, 0.f}, 0, 3.f, 0));
            float l = 0.f;
            for (std::size_t k = 1; k < pts.size(); ++k) l += vlen(pts[k] - pts[k - 1]);
            if (pts.size() < 2 || l > 1.25f * vlen(Pb - Pa)) pts = {Pa, (Pa + Pb) * 0.5f, Pb};
            pts.front() = Pa, pts.back() = Pb;
            c = Corner{};
            c.c = std::move(pts);
            c.a = {Pa, Pa};
            c.b = {Pb, Pb};
            given = true;
        } else if (given) {
            c = Corner{};
            c.c = line;
            c.a = {Pa, Pa};
            c.b = {Pb, Pb};
        }
        const bool twin_here = !given && twin(i, (i + 1) % n);
        if (twin_here) {
            // the median's nose: in A's frame (u across, depth into the junction), from A's left edge in past the
            // deeper of the two mouths by a metre, across with rounded corners, back out to B's right edge
            const float uPb = dot(Pb - A.E, A.r), uPa = dot(Pa - A.E, A.r);
            const float db = -dot(Pb - Pa, A.d);
            const float gap = uPa - uPb;
            // (each side ends 0.8 m past its own carriageway's mouth: where one carriageway reaches further in, the
            // nose runs across at a slant - along the other one's edge it covered the plate its turns use)
            const float dA = 0.8f, dB = db + 0.8f;
            const float rr = (std::min)({0.8f, 0.5f * gap});
            auto at = [&](float u, float dep) { return A.E + A.r * u - A.d * dep; };
            std::vector<V2> nose;
            nose.push_back(Pa);
            nose.push_back(at(uPa, dA - rr));
            nose.push_back(at(uPa - 0.3f * rr, dA - 0.3f * rr));
            nose.push_back(at(uPa - rr, dA));
            nose.push_back(at(uPb + rr, dB));
            nose.push_back(at(uPb + 0.3f * rr, dB - 0.3f * rr));
            nose.push_back(at(uPb, dB - rr));
            nose.push_back(Pb);
            c = Corner{};
            c.c = nose;
            c.a = {Pa, Pa};
            c.b = {Pb, Pb};
            c.fillet = false;
        }
        if (!ring && c.fillet) rmin_used = (std::min)(rmin_used, c.radius);
        if (!ring && !c.fillet && !twin_here && !given) {
            // a free corner (the edges never meet ahead of both mouths: a wide avenue at a slant, roads nearly in
            // line): the curve a vehicle takes between the two lanes nearest it, moved out to the kerb - the
            // plain curve from edge to edge cut inside it and the turn ran off the road
            const LaneDesc* la = nullptr;
            const LaneDesc* lb = nullptr;
            for (const auto& ln : A.lanes)
                if (ln.typ == 0 && (!la || ln.u < la->u)) la = &ln;
            for (const auto& ln : B.lanes)
                if (ln.typ == 0 && (!lb || ln.u > lb->u)) lb = &ln;
            if (la && lb) {
                auto pose = [&](const Arm& a, const LaneDesc& ln, bool incoming) {
                    Pose q;
                    q.p = a.xy(ln.u);
                    q.t = incoming ? a.d * -1.f : a.d;
                    return q;
                };
                const Pose pa = pose(A, *la, true), pb = pose(B, *lb, false);
                const float lead = (std::min)(3.5f, 0.22f * vlen(pb.p - pa.p));
                std::vector<JunctionPath> ps;
                if (lead > 0.5f) {
                    const Pose a2{pa.p + pa.t * lead, pa.t, 0.f}, b2{pb.p - pb.t * lead, pb.t, 0.f};
                    auto mid = biarc(a2, b2, 0, 3.f, 0);
                    if (!mid.empty()) {
                        JunctionPath s0{}, s1{};
                        arc_path(pa.p, pa.t, a2.p, s0);
                        arc_path(b2.p, pb.t, pb.p, s1);
                        ps.push_back(s0);
                        ps.insert(ps.end(), mid.begin(), mid.end());
                        ps.push_back(s1);
                    }
                }
                auto pts = sample_paths(ps);
                if (pts.size() >= 3) {
                    const float ma = la->u - A.road_l, mb = B.road_r - lb->u; // (exact at the mouths)
                    const float extra = 0.25f * (la->width + lb->width) + 0.3f; // (clear of the lane in between)
                    std::vector<V2> off;
                    float L = 0.f, acc = 0.f;
                    for (std::size_t k = 1; k < pts.size(); ++k) L += vlen(pts[k] - pts[k - 1]);
                    for (std::size_t k = 0; k < pts.size(); ++k) {
                        if (k) acc += vlen(pts[k] - pts[k - 1]);
                        const V2 tg = unit(pts[(std::min)(k + 1, pts.size() - 1)] - pts[k ? k - 1 : 0]);
                        const V2 nrm{-tg.y, tg.x}; // left of travel (flipped below if that is inwards)
                        const float t = L > 0.f ? acc / L : 0.f;
                        const float m = ma + (mb - ma) * t + extra * std::sin(kPi * t);
                        off.push_back(pts[k] + nrm * m);
                    }
                    // outward = away from the centre on the whole; flip if the left side went in
                    float side = 0.f;
                    for (std::size_t k = 0; k < pts.size(); ++k) side += dot(off[k] - pts[k], pts[k] - C);
                    if (side < 0.f)
                        for (std::size_t k = 0; k < pts.size(); ++k) off[k] = pts[k] * 2.f - off[k];
                    off.front() = Pa;
                    off.back() = Pb;
                    // only if it lies outside the plain curve (never pull the edge in)
                    float rin = 0.f, rout = 0.f;
                    for (const auto& q : polyline_of(c)) rin = (std::max)(rin, vlen(q - C));
                    for (const auto& q : off) rout = (std::max)(rout, vlen(q - C));
                    if (rout > rin + 0.3f && rout < rin + 25.f) {
                        c.c = off;
                        c.a = {Pa, Pa};
                        c.b = {Pb, Pb};
                    }
                }
            }
        }
        if (mains_on && !ring && !twin_here) {
            const int side = main_side(i);
            const auto& E = main_edge[side];
            if (is_main[static_cast<std::size_t>(i)] && is_main[static_cast<std::size_t>((i + 1) % n)]) {
                // the two main roads next to each other: the kerb between them is the main road's own edge
                c = Corner{};
                c.c = E;
                c.a = {Pa, Pa};
                c.b = {Pb, Pb};
                c.fillet = false;
            } else if (E.size() >= 2) {
                auto pl = polyline_of(c);
                if (keep_off_main(pl, E)) {
                    c.c = pl;
                    c.a = {Pa, Pa};
                    c.b = {Pb, Pb};
                    c.fillet = false;
                }
            }
        }
        for (const auto& p : polyline_of(c)) push_b(p);
        {
            // a handle for the panel: the kerb's middle, and where the two kerb lines meet
            JunctionCornerInfo ci;
            const auto pl = polyline_of(c);
            const V2 mid = pl.empty() ? (Pa + Pb) * 0.5f : pl[pl.size() / 2];
            ci.x = mid.x;
            ci.y = mid.y;
            const float cr = cross(A.d, B.d);
            V2 apex = (Pa + Pb) * 0.5f;
            if (std::fabs(cr) > 1e-3f) {
                const float t = cross(Pb - Pa, B.d) / cr;
                apex = Pa + A.d * t;
            }
            ci.ax = apex.x;
            ci.ay = apex.y;
            ci.radius = c.radius;
            ci.fillet = c.fillet;
            res.corners.push_back(ci);
        }
        kerbs[static_cast<std::size_t>(i)] = std::move(c);
    }
    std::vector<char> cut_a(static_cast<std::size_t>(n), 0), cut_b(static_cast<std::size_t>(n), 0); // corner i's kerb starts / ends out along that road's edge
    std::vector<std::vector<V2>> isles; // clockwise: medians and islands inside
    std::vector<char> gap_top(static_cast<std::size_t>(n), 0); // corner i is the median between an avenue's two halves
    if (ground) {
        bnd.clear();
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const Arm& B = arms[static_cast<std::size_t>((i + 1) % n)];
            const float w = A.road_r - A.road_l;
            const int steps = (std::max)(1, static_cast<int>(std::ceil(w / 2.5f)));
            for (int s = 0; s <= steps; ++s) push_b(A.xy(A.road_r - w * static_cast<float>(s) / static_cast<float>(steps)));
            std::vector<V2> pl;
            for (const auto& q : plate.corner[static_cast<std::size_t>(i)]) pl.push_back({q.x, q.y});
            // (the outline whole; the kerb without what runs along a road's own edge, past its mouth)
            const std::vector<V2> rim = pl;
            if (plate.off_a[static_cast<std::size_t>(i)] && pl.size() > 3) pl.erase(pl.begin()), cut_a[static_cast<std::size_t>(i)] = 1;
            if (plate.off_b[static_cast<std::size_t>(i)] && pl.size() > 2) pl.pop_back(), cut_b[static_cast<std::size_t>(i)] = 1;
            const bool cut = cut_a[static_cast<std::size_t>(i)] || cut_b[static_cast<std::size_t>(i)];
            Corner& c = kerbs[static_cast<std::size_t>(i)];
            const V2 Pa = A.xy(A.road_l), Pb = B.xy(B.road_r);
            // (the plain round corner where the ground is just that: it is the same line, smoother)
            const float rc = static_cast<std::size_t>(i) < prm.corner_radii.size() && prm.corner_radii[static_cast<std::size_t>(i)] > 0.f
                                 ? prm.corner_radii[static_cast<std::size_t>(i)]
                                 : prm.corner_radius;
            const Corner f = corner_fillet(Pa, A.d, Pb, B.d, (std::max)(0.5f, rc), false);
            bool plain = f.fillet && !cut;
            const auto far_from = [](const std::vector<V2>& a, const std::vector<V2>& b) {
                float worst = 0.f;
                for (const auto& p : a) {
                    float d = 1e9f;
                    for (std::size_t j = 1; j < b.size(); ++j) {
                        const V2 e = b[j] - b[j - 1];
                        const float l2 = dot(e, e), t = l2 > 1e-8f ? (std::clamp)(dot(p - b[j - 1], e) / l2, 0.f, 1.f) : 0.f;
                        d = (std::min)(d, vlen(p - (b[j - 1] + e * t)));
                    }
                    worst = (std::max)(worst, d);
                }
                return worst;
            };
            if (const auto line = corner_line(i, false); line.size() >= 2) {
                plain = false; // (the line it was cut along, where nothing took it elsewhere: smoother)
                if (!cut && far_from(line, pl) < 0.4f && far_from(pl, line) < 0.4f) pl = line;
            }
            if (plain) {
                const auto fl = polyline_of(f);
                plain = far_from(fl, pl) < 0.25f && far_from(pl, fl) < 0.25f;
            }
            if (plain) {
                c = f;
            } else {
                c = Corner{};
                c.c = pl;
                c.a = {pl.front(), pl.front()};
                c.b = {pl.back(), pl.back()};
            }
            const float w_gap = vlen(Pb - Pa);
            gap_top[static_cast<std::size_t>(i)] = !plain && !cut && pl.size() > 2 && dot(A.d, B.d) > 0.8f && w_gap > 0.6f && w_gap < 28.f &&
                                                   std::fabs(dot(Pb - Pa, A.d)) < 0.8f * w_gap + 6.f;
            if (cut)
                for (const auto& p : rim) push_b(p);
            else
                for (const auto& p : polyline_of(c)) push_b(p);
            auto& ci = res.corners[static_cast<std::size_t>(i)];
            const V2 mid = pl[pl.size() / 2];
            ci.x = mid.x;
            ci.y = mid.y;
            ci.radius = c.radius;
            ci.fillet = c.fillet;
        }
        for (const auto& h : plate.holes) {
            std::vector<V2> v;
            for (const auto& q : h) v.push_back({q.x, q.y});
            isles.push_back(std::move(v));
        }
    }
    if (bnd.size() > 2 && vlen(bnd.front() - bnd.back()) < 0.03f) bnd.pop_back();
    res.corner_radius_used = rmin_used < 1e8f ? rmin_used : 0.f;
    // finer outline: no edge over 3 m or 5 degrees seen from the centre
    {
        std::vector<V2> fine;
        for (std::size_t i = 0; i < bnd.size(); ++i) {
            const V2 a = bnd[i], b = bnd[(i + 1) % bnd.size()];
            const float da = std::fabs(wrap_pi(ang_of(b - C) - ang_of(a - C)));
            const int m = (std::max)(1, (std::max)(static_cast<int>(vlen(b - a) / 3.f),
                                                   static_cast<int>(da / (kPi / 36.f))));
            for (int k = 0; k < m; ++k) fine.push_back(a + (b - a) * (static_cast<float>(k) / static_cast<float>(m)));
        }
        bnd.swap(fine);
    }
    if (n == 2 && !ring && !ground && !arms[0].median && !arms[1].median) {
        const Arm& A = arms[0];
        const Arm& B = arms[1];
        // s across (0: left going from A to B), t along (0: A's mouth). A's u runs road_r -> road_l, B's road_l -> road_r
        auto uA = [&](float s) { return A.road_r + (A.road_l - A.road_r) * s; };
        auto uB = [&](float s) { return B.road_l + (B.road_r - B.road_l) * s; };
        // the sides: kerb line 1 (B's left edge to A's right edge) turned to run from A; kerb line 0 (A to B)
        auto side = [&](std::size_t ci, V2 from, V2 to) {
            std::vector<V2> pl = polyline_of(kerbs[ci]);
            if (pl.size() < 2) pl = {from, to};
            if (vlen(pl.front() - from) + vlen(pl.back() - to) > vlen(pl.back() - from) + vlen(pl.front() - to))
                std::reverse(pl.begin(), pl.end());
            pl.front() = from;
            pl.back() = to;
            return pl;
        };
        const V2 a0 = A.xy(uA(0.f)), a1 = A.xy(uA(1.f)), b0 = B.xy(uB(0.f)), b1 = B.xy(uB(1.f));
        const auto d0 = side(1, a0, b0), d1 = side(0, a1, b1);
        auto at_frac = [](const std::vector<V2>& pl, float f) {
            float tot = 0.f;
            for (std::size_t k = 1; k < pl.size(); ++k) tot += vlen(pl[k] - pl[k - 1]);
            float want = f * tot;
            for (std::size_t k = 1; k < pl.size(); ++k) {
                const float l = vlen(pl[k] - pl[k - 1]);
                if (want <= l || k + 1 == pl.size()) return pl[k - 1] + (pl[k] - pl[k - 1]) * (l > 1e-6f ? (std::min)(1.f, want / l) : 0.f);
                want -= l;
            }
            return pl.back();
        };
        float len_mid = vlen((a0 + a1) * 0.5f - (b0 + b1) * 0.5f);
        float plen0 = 0.f, plen1 = 0.f;
        for (std::size_t k = 1; k < d0.size(); ++k) plen0 += vlen(d0[k] - d0[k - 1]);
        for (std::size_t k = 1; k < d1.size(); ++k) plen1 += vlen(d1[k] - d1[k - 1]);
        const float wmax = (std::max)(vlen(a1 - a0), vlen(b1 - b0));
        TS = (std::clamp)(static_cast<int>(std::ceil(wmax / 0.5f)), 6, 48);
        TT = (std::clamp)(static_cast<int>(std::ceil((std::max)({len_mid, plen0, plen1}) / 0.75f)), 3, 96);
        tg.assign(static_cast<std::size_t>((TS + 1) * (TT + 1)), V2{});
        for (int j = 0; j <= TT; ++j) {
            const float t = static_cast<float>(j) / static_cast<float>(TT);
            const V2 e0 = at_frac(d0, t), e1 = at_frac(d1, t);
            for (int i = 0; i <= TS; ++i) {
                const float s = static_cast<float>(i) / static_cast<float>(TS);
                const V2 c0 = A.xy(uA(s)), c1 = B.xy(uB(s));
                const V2 P = c0 * (1.f - t) + c1 * t + e0 * (1.f - s) + e1 * s -
                             (a0 * ((1.f - s) * (1.f - t)) + a1 * (s * (1.f - t)) + b0 * ((1.f - s) * t) + b1 * (s * t));
                tg[static_cast<std::size_t>(j * (TS + 1) + i)] = P;
            }
        }
        // a fold (sides crossing each other, a hairpin) is no patch: the crossing's own plate then
        bool ok = true;
        for (int j = 0; j < TT && ok; ++j)
            for (int i = 0; i < TS && ok; ++i) {
                const V2 p00 = tg[static_cast<std::size_t>(j * (TS + 1) + i)], p10 = tg[static_cast<std::size_t>(j * (TS + 1) + i + 1)];
                const V2 p01 = tg[static_cast<std::size_t>((j + 1) * (TS + 1) + i)], p11 = tg[static_cast<std::size_t>((j + 1) * (TS + 1) + i + 1)];
                if (cross(p10 - p00, p01 - p00) <= 1e-5f || cross(p01 - p11, p10 - p11) <= 1e-5f) ok = false;
            }
        if (ok) {
            tzA.resize(static_cast<std::size_t>(TS + 1));
            tzB = tmA = tmB = tL = tzA;
            for (int i = 0; i <= TS; ++i) {
                const float s = static_cast<float>(i) / static_cast<float>(TS);
                const std::size_t k = static_cast<std::size_t>(i);
                tzA[k] = A.zsurf(uA(s));
                tzB[k] = B.zsurf(uB(s));
                tmA[k] = -slope_at(0, uA(s)); // (climbing into the junction from A, out along B)
                tmB[k] = slope_at(1, uB(s));
                float L = 0.f;
                for (int j = 1; j <= TT; ++j)
                    L += vlen(tg[static_cast<std::size_t>(j * (TS + 1) + i)] - tg[static_cast<std::size_t>((j - 1) * (TS + 1) + i)]);
                tL[k] = L;
            }
            two_on = true;
        }
    }
    float zsum = 0.f;
    for (const auto& a : arms) zsum += a.zsurf(0.5f * (a.road_l + a.road_r));
    const float zc = zsum / static_cast<float>(n);
    res.cx = C.x;
    res.cy = C.y;
    res.cz = zc;
    MeshOut mo;
    mo.m = &res.mesh;
    mo.cx = C.x;
    mo.cy = C.y;
    mo.cz = zc;
    auto ruv = [&](V2 p, float& u, float& v) {
        const V2 q = p - C;
        u = dot(q, tex_r) * rsu;
        v = dot(q, tex_d) * rsv;
    };
    auto road_vert = [&](V2 p, float z) {
        float u = 0.f, v = 0.f;
        ruv(p, u, v);
        return mo.vert(p.x, p.y, z, u, v);
    };
    // --- road plate ---
    const std::size_t nb = bnd.size();
    bool star = true;
    for (std::size_t i = 0; i < nb && star; ++i) {
        const V2 a = bnd[i], b = bnd[(i + 1) % nb];
        if (cross(b - a, C - a) <= 0.f) star = false;
    }
    if (prm.links_only) {
        // (a trial: no mesh)
    } else if (two_on) {
        std::vector<std::uint32_t> gv(tg.size());
        for (int j = 0; j <= TT; ++j)
            for (int i = 0; i <= TS; ++i) {
                const std::size_t k = static_cast<std::size_t>(j * (TS + 1) + i);
                gv[k] = road_vert(tg[k], two_zst(static_cast<float>(i) / static_cast<float>(TS), static_cast<float>(j) / static_cast<float>(TT)));
            }
        for (int j = 0; j < TT; ++j)
            for (int i = 0; i < TS; ++i) {
                const std::uint32_t v00 = gv[static_cast<std::size_t>(j * (TS + 1) + i)], v10 = gv[static_cast<std::size_t>(j * (TS + 1) + i + 1)];
                const std::uint32_t v01 = gv[static_cast<std::size_t>((j + 1) * (TS + 1) + i)], v11 = gv[static_cast<std::size_t>((j + 1) * (TS + 1) + i + 1)];
                mo.tri(v00, v10, v11, kMatRoad);
                mo.tri(v00, v11, v01, kMatRoad);
            }
    } else if (ring || star) {
        // rings towards the centre (heights follow the blend inside); the island edge for a roundabout. Fine enough
        // for a plate on a hill to stay smooth: the edge every metre at most (a mouth too: the road's crown / cant
        // exact at the cut), a ring every 1.5 m or so. (Three rings and the mouths as one straight edge made creases
        // and a step at every cut on a slope.)
        std::vector<V2> bd;
        for (std::size_t i = 0; i < nb; ++i) {
            const V2 a = bnd[i], b = bnd[(i + 1) % nb];
            bd.push_back(a);
            const int ns = (std::clamp)(static_cast<int>(std::ceil(vlen(b - a) / 1.f)), 1, 64);
            for (int k = 1; k < ns; ++k) bd.push_back(a + (b - a) * (static_cast<float>(k) / static_cast<float>(ns)));
        }
        const std::size_t nd = bd.size();
        float rmax = 0.f;
        for (const auto& p : bd) rmax = (std::max)(rmax, vlen(p - C) - (ring ? Ri : 0.f));
        const int nring = (std::clamp)(static_cast<int>(std::ceil(rmax / 1.5f)), 2, 24);
        const float f_in = ring ? 0.f : (std::min)(0.35f, 1.5f / (std::max)(rmax, 1.f));
        std::vector<V2> pi(nd);
        std::vector<std::uint32_t> vprev(nd), vcur(nd), vi(nd);
        for (std::size_t i = 0; i < nd; ++i) vprev[i] = road_vert(bd[i], z_road(bd[i]));
        for (std::size_t i = 0; i < nd; ++i) {
            const V2 dvec = bd[i] - C;
            pi[i] = ring ? C + unit(dvec) * Ri : C + dvec * f_in;
        }
        for (int k = 1; k <= nring; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(nring);
            for (std::size_t i = 0; i < nd; ++i) {
                const V2 p = bd[i] + (pi[i] - bd[i]) * t;
                vcur[i] = road_vert(p, z_road(p));
            }
            for (std::size_t i = 0; i < nd; ++i) {
                const std::size_t j = (i + 1) % nd;
                mo.tri(vcur[i], vprev[i], vprev[j], kMatRoad);
                mo.tri(vcur[i], vprev[j], vcur[j], kMatRoad);
            }
            vprev = vcur;
        }
        vi = vprev;
        const std::size_t nb = nd; // (the island and the centre fan below go round the fine ring)
        if (!ring) {
            const std::uint32_t vc = road_vert(C, z_road(C));
            for (std::size_t i = 0; i < nb; ++i) mo.tri(vc, vi[i], vi[(i + 1) % nb], kMatRoad);
        } else {
            // the island: raised, sidewalk texture, kerb round it
            const float kh = 0.15f;
            if (prm.dome) {
                // a mini roundabout (London): a low white dome, kerb high in the middle, flush at its edge -
                // cars may drive over it
                constexpr int kRings = 6;
                std::vector<std::vector<std::uint32_t>> rv(kRings);
                for (int k = 0; k < kRings; ++k) {
                    const float f = 1.f - static_cast<float>(k) / static_cast<float>(kRings); // 1 edge .. inner
                    const float hz = kh * (1.f - f * f);
                    rv[static_cast<std::size_t>(k)].resize(nb);
                    for (std::size_t i = 0; i < nb; ++i) {
                        const V2 q = C + (pi[i] - C) * f;
                        const V2 d = q - C;
                        rv[static_cast<std::size_t>(k)][i] =
                            mo.vert(q.x, q.y, z_road(q) + hz, dot(d, tex_r) * ssu, dot(d, tex_d) * ssv);
                    }
                }
                for (int k = 0; k + 1 < kRings; ++k)
                    for (std::size_t i = 0; i < nb; ++i) {
                        const std::size_t j = (i + 1) % nb;
                        const auto& o = rv[static_cast<std::size_t>(k)];
                        const auto& in = rv[static_cast<std::size_t>(k + 1)];
                        mo.tri(o[i], o[j], in[j], kMatIsland);
                        mo.tri(o[i], in[j], in[i], kMatIsland);
                    }
                const std::uint32_t vc = mo.vert(C.x, C.y, z_road(C) + kh, 0.f, 0.f);
                const auto& last = rv.back();
                for (std::size_t i = 0; i < nb; ++i) mo.tri(vc, last[i], last[(i + 1) % nb], kMatIsland);
            } else {
            std::vector<std::uint32_t> bot(nb), top(nb);
            float acc = 0.f;
            for (std::size_t i = 0; i < nb; ++i) {
                const float z = z_road(pi[i]);
                const V2 q = pi[i] - C;
                top[i] = mo.vert(pi[i].x, pi[i].y, z + kh, dot(q, tex_r) * ssu, dot(q, tex_d) * ssv);
                if (i) acc += vlen(pi[i] - pi[i - 1]);
                float ku = 0.f, kv = 0.f;
                kerb_uv(acc, 0.f, kh, ku, kv);
                bot[i] = mo.vert(pi[i].x, pi[i].y, z, ku, kv);
                kerb_uv(acc, 1.f, kh, ku, kv);
                mo.vert(pi[i].x, pi[i].y, z + kh, ku, kv); // bot[i] + 1: the kerb top (uv along)
            }
            const std::uint32_t vc = mo.vert(C.x, C.y, z_road(C) + kh, 0.f, 0.f);
            for (std::size_t i = 0; i < nb; ++i) mo.tri(vc, top[i], top[(i + 1) % nb], kMatGreen);
            // kerb: faces out (to the right walking anticlockwise round the island)
            for (std::size_t i = 0; i < nb; ++i) {
                const std::size_t j = (i + 1) % nb;
                const std::uint32_t tb_i = bot[i] + 1, tb_j = bot[j] + 1; // the kerb-top copies (uv along)
                mo.tri(bot[i], bot[j], tb_j, kMatKerb);
                mo.tri(bot[i], tb_j, tb_i, kMatKerb);
            }
            }
        }
    } else {
        // (cut up along a grid, so the plate follows the ground's height inside as well)
        std::vector<V2> floor;
        for (const auto& q : plate.floor) floor.push_back({q.x, q.y});
        for_cells(floor.empty() ? bnd : floor, 2.f, [&](const std::vector<V2>& c) {
            std::vector<std::uint32_t> v;
            for (const auto& q : c) v.push_back(road_vert(q, z_road(q)));
            for (std::size_t k = 1; k + 1 < v.size(); ++k) mo.tri(v[0], v[k], v[k + 1], kMatRoad);
        });
    }
    if (!prm.links_only && !two_on) round_plate(res.mesh, kMatRoad);
    // --- the islands and medians as they are: a kerb round them, grass or paving on top ---
    auto raise = [&](std::vector<V2> loop, const std::vector<char>& kerb, float kh, int lawn = -1) { // (clockwise: the road on its left; lawn: 0 paved, 1 grass)
        V2 cen{};
        float ar = 0.f;
        for (std::size_t i = 0; i < loop.size(); ++i) cen = cen + loop[i], ar -= 0.5f * cross(loop[i], loop[(i + 1) % loop.size()]);
        cen = cen * (1.f / static_cast<float>(loop.size()));
        // grass where most of it is green in the photo (else where it is big enough that nobody paved it)
        bool grass = prm.grass || ar > 60.f;
        if (prm.green_at) {
            int g = 0, all = 0;
            for_cells({loop.rbegin(), loop.rend()}, 1.5f, [&](const std::vector<V2>& c) {
                V2 m{};
                for (const auto& q : c) m = m + q;
                m = m * (1.f / static_cast<float>(c.size()));
                ++all;
                g += prm.green_at(m.x, m.y) ? 1 : 0;
            });
            grass = all > 0 && g * 5 >= all * 2;
            res.lawns.push_back({cen.x, cen.y, grass});
        } else {
            float best = 3.f; // (edited: an island still where it was keeps its top)
            for (const auto& l : prm.lawns)
                if (const float d = vlen(cen - V2{l.x, l.y}); d < best) best = d, grass = prm.grass || l.grass;
        }
        if (lawn >= 0) grass = lawn > 0;
        const int top = grass ? kGrassTop : kMatIsland;
        for_cells({loop.rbegin(), loop.rend()}, 3.f, [&](const std::vector<V2>& c) {
            std::vector<std::uint32_t> v;
            for (const auto& q : c) v.push_back(mo.vert(q.x, q.y, z_road(q) + kh, dot(q - C, tex_r) * ssu, dot(q - C, tex_d) * ssv));
            for (std::size_t k = 1; k + 1 < v.size(); ++k) mo.tri(v[0], v[k], v[k + 1], top);
        });
        float acc = 0.f;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const V2 a = loop[i], b = loop[(i + 1) % loop.size()];
            const float l = vlen(b - a);
            if (kerb[i] && l > 0.01f) {
                std::uint32_t v[4];
                for (int k = 0; k < 4; ++k) {
                    const V2 q = k == 0 || k == 3 ? a : b;
                    float ku = 0.f, kv = 0.f;
                    kerb_uv(acc + (k == 0 || k == 3 ? 0.f : l), k < 2 ? 0.f : 1.f, kh, ku, kv);
                    v[k] = mo.vert(q.x, q.y, z_road(q) + (k < 2 ? 0.f : kh), ku, kv);
                }
                mo.tri(v[0], v[2], v[1], kMatIslandKerb);
                mo.tri(v[0], v[3], v[2], kMatIslandKerb);
            }
            acc += l;
        }
    };
    if (!prm.links_only) {
        for (const auto& h : isles) {
            raise(h, std::vector<char>(h.size(), 1), 0.15f);
            ++res.refuges;
        }
        for (int i = 0; i < n; ++i) {
            if (!gap_top[static_cast<std::size_t>(i)]) continue;
            auto pl = polyline_of(kerbs[static_cast<std::size_t>(i)]);
            if (pl.size() < 3) continue;
            std::vector<char> k(pl.size(), 1);
            k.back() = 0; // (open towards the road, where the avenue's own median goes on)
            raise(pl, k, 0.15f);
        }
    }

    // over the carriageway: inside the road plate (clear of its edge) or on a road's carriageway beyond its mouth
    auto over_road = [&](V2 p) {
        bool in = false;
        float dmin = 1e9f;
        for (std::size_t i = 0, j = bnd.size() - 1; i < bnd.size(); j = i++) {
            const V2 a = bnd[i], b = bnd[j];
            if (((a.y > p.y) != (b.y > p.y)) && (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) in = !in;
            const V2 ab = b - a;
            const float L2 = dot(ab, ab);
            const float f = L2 > 1e-9f ? (std::clamp)(dot(p - a, ab) / L2, 0.f, 1.f) : 0.f;
            dmin = (std::min)(dmin, vlen(p - (a + ab * f)));
        }
        if (in && dmin > 0.08f) return true;
        for (const auto& A : arms) {
            const float al = dot(p - A.E, A.d), u = dot(p - A.E, A.r);
            if (al > 0.08f && al < 15.f && u > A.road_l + 0.08f && u < A.road_r - 0.08f) return true;
        }
        for (const auto& w : prm.beside)
            for (std::size_t i = 1; i < w.x.size(); ++i) {
                const V2 a{w.x[i - 1], w.y[i - 1]}, e = V2{w.x[i], w.y[i]} - a;
                const float l2 = dot(e, e), t = l2 > 1e-8f ? dot(p - a, e) / l2 : -1.f;
                if (t >= 0.f && t <= 1.f && vlen(p - a - e * t) < w.half - 0.08f) return true;
            }
        return false;
    };
    // the sidewalk's outer edge pulled back toward the kerb wherever it would lie over a carriageway (a road's
    // width is never covered: the sidewalk gives way)
    auto keep_off_road = [&](const std::vector<V2>& kp, std::vector<V2>& op) {
        const std::size_t m = (std::min)(kp.size(), op.size());
        for (std::size_t j = 0; j < m; ++j) {
            if (!over_road(op[j])) continue;
            float lo = 0.f, hi = 1.f;
            for (int it = 0; it < 14; ++it) {
                const float mid = 0.5f * (lo + hi);
                if (over_road(kp[j] + (op[j] - kp[j]) * mid)) hi = mid;
                else lo = mid;
            }
            op[j] = kp[j] + (op[j] - kp[j]) * lo;
        }
    };
    // --- sidewalk corners + kerb ---
    struct KerbRow { // a corner's kerb and the sidewalk's outer edge, point by point: brought down where people cross
        std::vector<V2> k, o;
        std::vector<std::uint32_t> top, face;
        float ha, hb;
    };
    std::vector<KerbRow> kerb_rows;
    if (prm.sidewalks && !prm.links_only) {
        for (int i = 0; i < n; ++i) {
            if (gap_top[static_cast<std::size_t>(i)] || (ground && plate.open[static_cast<std::size_t>(i)])) continue;
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const Arm& B = arms[static_cast<std::size_t>((i + 1) % n)];
            float wA = A.road_l - A.side_l, wB = B.side_r - B.road_r;
            float hA = A.kerb_l, hB = B.kerb_r;
            // (a bare kerb, 0.3 m, is one too: towards an avenue's median it broke off at every crossing)
            const bool okA = A.profiled && wA > 0.2f && hA > 0.02f, okB = B.profiled && wB > 0.2f && hB > 0.02f;
            if (!okA && !okB) continue;
            // a side of a road without sidewalk (a one-way street walked only on one side, a parking lane): the
            // corner's sidewalk narrows to nothing at that mouth instead of being laid over the carriageway
            const bool taper = !okA || !okB;
            if (!okA) {
                wA = 0.f;
                hA = hB;
            }
            if (!okB) {
                wB = 0.f;
                hB = hA;
            }
            const Corner& kc = kerbs[static_cast<std::size_t>(i)];
            const float wavg = 0.5f * (wA + wB);
            const V2 Pa_o = A.xy(A.road_l - wA), Pb_o = B.xy(B.road_r + wB);
            std::vector<V2> kp, op;
            float klen = 0.f;
            {
                const auto kpl = polyline_of(kc);
                for (std::size_t j = 1; j < kpl.size(); ++j) klen += vlen(kpl[j] - kpl[j - 1]);
            }
            const V2 Pa_k = A.xy(A.road_l), Pb_k = B.xy(B.road_r);
            // (between a sidewalk and a road with none, a kerb shorter than the sidewalk is wide: narrowed to nothing in that
            // little it was a spike standing out; the sidewalk ends square at its mouth instead, closed)
            if (ground && taper && klen < 1.5f * (std::max)(wA, wB)) {
                const V2 k0 = okA ? Pa_k : Pb_k, k1 = okA ? Pa_o : Pb_o;
                const float h = okA ? hA : hB, zk = z_road(k0), zo = z_road(k1), w = vlen(k1 - k0);
                const std::uint32_t v0 = mo.vert(k0.x, k0.y, zk - 0.05f, 0.f, 0.f), v1 = mo.vert(k1.x, k1.y, zo - 0.6f, w * ssu, 0.f);
                const std::uint32_t v2 = mo.vert(k1.x, k1.y, zo + h, w * ssu, h * ssv), v3 = mo.vert(k0.x, k0.y, zk + h, 0.f, h * ssv);
                mo.tri(v0, v1, v2, kMatSide);
                mo.tri(v0, v2, v3, kMatSide);
                mo.tri(v0, v2, v1, kMatSide);
                mo.tri(v0, v3, v2, kMatSide);
                continue;
            }
            bool tucked = false; // (its outer edge runs along the ends of the two roads' own sidewalks)
            if (!ring && taper && klen < 2.5f) {
                // the two road edges meet (almost) in a point and one side has no sidewalk: the other's sidewalk
                // runs on until it meets the bare road edge, a clean wedge instead of a fan round the point
                kp = resample(polyline_of(kc), 32);
                const V2 apex = kp[kp.size() / 2];
                op = resample(corner_sharp(Pa_o, A.d, Pb_o, B.d, &apex, 1.25f * (std::max)(wA, wB)), 32);
            } else if (ring || !kc.fillet || taper) {
                // round a roundabout / a free curve / narrowing to nothing: the outer edge is the kerb line moved out by the sidewalk's width
                kp = resample(polyline_of(kc), (std::clamp)(static_cast<int>(klen / 0.6f), 64, 200));
                op = offset_right(kp, wA, wB);
                if (!cut_a[static_cast<std::size_t>(i)]) op.front() = Pa_o;
                if (!cut_b[static_cast<std::size_t>(i)]) op.back() = Pb_o;
            } else {
                const Corner oc = corner_fillet(Pa_o, A.d, Pb_o, B.d, (std::max)(0.5f, kc.radius - wavg), false);
                // roads at a sharp angle: the outer fillet sits far beyond the kerb (a long thin wedge of
                // sidewalk between the two roads); cut it square at a little more than the sidewalk's width
                bool spike = false;
                if (oc.fillet && !kc.c.empty() && !oc.c.empty()) {
                    const V2 km = kc.c[kc.c.size() / 2], om = oc.c[oc.c.size() / 2];
                    spike = vlen(om - km) > 1.6f * 1.25f * (std::max)(wA, wB);
                }
                if (spike) {
                    kp = resample(polyline_of(kc), 32);
                    const V2 apex = kc.c[kc.c.size() / 2];
                    op = resample(corner_sharp(Pa_o, A.d, Pb_o, B.d, &apex, 1.25f * (std::max)(wA, wB)), 32);
                } else if (oc.fillet) {
                    kp = corner_points(kc, 3, 24, 3);
                    op = corner_points(oc, 3, 24, 3);
                } else {
                    // a corner too tight for the sidewalk's own fillet: a sharp outer corner, both edges walked evenly
                    kp = resample(polyline_of(kc), 32);
                    const V2 apex = kp[kp.size() / 2];
                    op = resample(corner_sharp(Pa_o, A.d, Pb_o, B.d, &apex, 1.25f * (std::max)(wA, wB)), 32);
                }
            }
            // two mouths so close that their own sidewalks run into each other: only the gap between the kerb and where they
            // meet is left to pave (to each one's outer corner it was folded over itself, a flag out of the ground)
            if (!ring && okA && okB && !cut_a[static_cast<std::size_t>(i)] && !cut_b[static_cast<std::size_t>(i)]) {
                const V2 ua = Pa_o - Pa_k, ub = Pb_o - Pb_k;
                if (const float den = cross(ua, ub); std::fabs(den) > 1e-3f) {
                    const float s = cross(Pb_k - Pa_k, ub) / den, t = cross(Pb_k - Pa_k, ua) / den;
                    if (s > 0.f && s < 1.f && t > 0.f && t < 1.f) {
                        op = resample({Pa_k, Pa_k + ua * s, Pb_k}, static_cast<int>(kp.size()));
                        tucked = true;
                    }
                }
            }
            keep_off_road(kp, op);
            if (kp.size() == op.size() && kp.size() > 1) { // (near the mouths close enough together to bring the kerb down there)
                std::vector<V2> k2{kp[0]}, o2{op[0]};
                for (std::size_t j = 1; j < kp.size(); ++j) {
                    const V2 mid = (kp[j] + kp[j - 1]) * 0.5f;
                    const float L = vlen(kp[j] - kp[j - 1]);
                    const int k = (std::min)(vlen(mid - Pa_k), vlen(mid - Pb_k)) < 12.f + 0.5f * L ? (std::clamp)(static_cast<int>(std::ceil(L / 0.45f)), 1, 24) : 1;
                    for (int q = 1; q <= k; ++q) {
                        const float f = static_cast<float>(q) / static_cast<float>(k);
                        k2.push_back(kp[j - 1] + (kp[j] - kp[j - 1]) * f), o2.push_back(op[j - 1] + (op[j] - op[j - 1]) * f);
                    }
                }
                kp.swap(k2), op.swap(o2);
            }
            const std::size_t m = (std::min)(kp.size(), op.size());
            if (m < 2) continue;
            // texture as the spline lays it: across = the sidewalk strip's own u from the kerb out, along = the
            // distance walked (starting where the spline's texture stands at A's mouth). Projected flat from one
            // arm, the tiles turned against the street's at every mouth.
            const float u_k = side_src->side_uvk;
            const float u_per_m = (side_src->side_uvo - side_src->side_uvk) / (std::max)(side_src->side_w, 0.05f) * ts;
            const float v0 = A.along * ssv, v_sgn = A.at_start ? -1.f : 1.f;
            std::vector<std::uint32_t> kb(m), kt(m), kt2(m), ot(m);
            float acc = 0.f, acc_mid = 0.f;
            for (std::size_t j = 0; j < m; ++j) {
                const float t = static_cast<float>(j) / static_cast<float>(m - 1);
                const float h = hA + (hB - hA) * t;
                const float zk = z_road(kp[j]);
                const float zo = z_road(op[j]);
                if (j) {
                    acc += vlen(kp[j] - kp[j - 1]);
                    acc_mid += vlen((kp[j] + op[j]) * 0.5f - (kp[j - 1] + op[j - 1]) * 0.5f);
                }
                const float v = v0 + v_sgn * acc_mid * ssv;
                kt[j] = mo.vert(kp[j].x, kp[j].y, zk + h, u_k, v);
                const float u_o = u_k + u_per_m * vlen(op[j] - kp[j]);
                ot[j] = mo.vert(op[j].x, op[j].y, zo + h, u_o, v);
                float ku = 0.f, kv = 0.f;
                kerb_uv(acc, 0.f, h, ku, kv);
                kb[j] = mo.vert(kp[j].x, kp[j].y, zk, ku, kv);
                kerb_uv(acc, 1.f, h, ku, kv);
                kt2[j] = mo.vert(kp[j].x, kp[j].y, zk + h, ku, kv);
            }
            if (!tucked) kerb_rows.push_back({kp, op, kt, kt2, hA, hB});
            bool edge_on = false; // (its outer edge goes on from the piece before)
            const bool bare = (okA && wA < 0.35f) || (okB && wB < 0.35f); // (a kerb alone, towards a median: none across another street that joins there)
            for (std::size_t j = 0; j + 1 < m; ++j) {
                if (bare && (over_road(kp[j]) || over_road(kp[j + 1]))) {
                    edge_on = false;
                    continue;
                }
                // top (anticlockwise from above: kerb -> outer is to the right of the walk)
                mo.tri(kt[j], ot[j], ot[j + 1], kMatSide);
                mo.tri(kt[j], ot[j + 1], kt[j + 1], kMatSide);
                // kerb face, towards the road (left of the walk)
                mo.tri(kb[j], kt2[j + 1], kb[j + 1], kMatKerb);
                mo.tri(kb[j], kt2[j], kt2[j + 1], kMatKerb);
                // its outer edge (none where it has narrowed to nothing)
                const bool edge = !tucked && (vlen(op[j] - kp[j]) >= 0.05f || vlen(op[j + 1] - kp[j + 1]) >= 0.05f);
                const auto keep = [&](std::uint32_t i) {
                    const auto& q = res.mesh.vertices[i];
                    res.outer.back().p.push_back({q.position[0], q.position[1], q.position[2], q.uv[0], q.uv[1]});
                };
                if (edge && !edge_on) res.outer.emplace_back(), res.outer.back().du = u_per_m, keep(ot[j]);
                if (edge) keep(ot[j + 1]);
                edge_on = edge;
            }
            // a deep notch between the sidewalks of two streets that run off side by side: paved, no hole in the pavement
            const V2 across = Pb_o - Pa_o;
            float deep = 0.f;
            for (const auto& q : op) deep = (std::max)(deep, std::fabs(cross(unit(across), q - Pa_o)));
            if (ground && !ring && okA && okB && !tucked && !cut_a[static_cast<std::size_t>(i)] && !cut_b[static_cast<std::size_t>(i)] && vlen(across) > 0.3f &&
                vlen(across) < 8.f && deep > 0.75f * vlen(across) && deep < 20.f && dot(A.d, B.d) > 0.3f) {
                std::vector<PlatePt> rim{{Pa_o.x, Pa_o.y}};
                for (const auto& q : kp) rim.push_back({q.x, q.y});
                rim.push_back({Pb_o.x, Pb_o.y});
                const auto left = plate_carve(rim, [&](float x, float y) {
                    const V2 p{x, y};
                    if (over_road(p)) return -1.f;
                    float d = 1e9f; // (0.3 m under the sidewalk's own strip)
                    for (std::size_t j = 0; j < m; ++j) d = (std::min)(d, vlen(p - kp[j]) - vlen(op[j] - kp[j]) + 0.3f);
                    return d;
                }, 0.5f);
                for (const auto& l : left) {
                    std::vector<V2> poly;
                    for (const auto& q : l) poly.push_back({q.x, q.y});
                    for_cells(poly, 3.f, [&](const std::vector<V2>& c) {
                        std::vector<std::uint32_t> v;
                        for (const auto& q : c) v.push_back(mo.vert(q.x, q.y, z_road(q) + 0.5f * (hA + hB) - 0.01f, dot(q - C, tex_r) * ssu, dot(q - C, tex_d) * ssv));
                        for (std::size_t k = 1; k + 1 < v.size(); ++k) mo.tri(v[0], v[k], v[k + 1], kMatIsland);
                    });
                }
                if (!left.empty()) {
                    res.outer.emplace_back(), res.outer.back().du = u_per_m;
                    for (const auto k : {ot[0], ot[m - 1]}) {
                        const auto& q = res.mesh.vertices[k];
                        res.outer.back().p.push_back({q.position[0], q.position[1], q.position[2], q.uv[0], q.uv[1]});
                    }
                }
            }
        }
    }
    // --- zebra crossings: a painted band over each mouth's carriageway, a little inside the junction ---
    constexpr float kZebraDepth = 2.5f, kZebraLen = 3.f; // centre from the mouth / length along the road
    // a raised crossing (speed table): the zebra a little further in, on a table at the kerb's height with a ramp
    // either side, so walkers cross level with the sidewalk and vehicles slow down
    const bool raised = prm.crossings && prm.raised_crossings && !ring;
    constexpr float kRampLen = 1.2f;
    struct ZebraArm {
        int arm;
        const LaneDesc* pl;
        const LaneDesc* pr;
    };
    std::vector<ZebraArm> zebras;
    if (prm.crossings) {
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const LaneDesc* pl = nullptr;
            const LaneDesc* pr = nullptr;
            for (const auto& ln : A.lanes) {
                if (ln.typ != 1) continue;
                if (ln.u <= A.road_l + 0.1f && (!pl || ln.u > pl->u)) pl = &ln;
                if (ln.u >= A.road_r - 0.1f && (!pr || ln.u < pr->u)) pr = &ln;
            }
            const auto* o = arm_opt(A.sp->id);
            if (o && o->zebra_dep < 0.f) continue; // (none on this road, by hand)
            // (one asked for where only one side has a sidewalk, to a median: painted, no way for the walkers there)
            if ((pl && pr) || (o && o->zebra_dep > 0.f && (pl || pr))) zebras.push_back({i, pl, pr});
        }
    }
    // Where the kerbs really are across each road at a depth into the junction: a big corner radius turns the kerb
    // away before the zebra, so the zebra, the walkers' legs and a raised table reach out to it there (walkers
    // stepped onto the bare road between the zebra's end and the kerb). Per 0.25 m of depth, 0..30 m.
    constexpr float kSpanStep = 0.25f;
    constexpr int kSpanN = 121; // (30 m: a real roundabout's zebras lie 26 m in from some mouths)
    constexpr float kThroat = 20.f; // (how far a road is taken to keep its kerbs, at most)
    std::vector<std::array<float, kSpanN>> span_l(static_cast<std::size_t>(n)), span_r(static_cast<std::size_t>(n));
    std::vector<std::array<char, kSpanN>> hit_l(static_cast<std::size_t>(n)), hit_r(static_cast<std::size_t>(n)); // (a kerb found there)
    // how far in each road keeps its kerbs either side (its "throat"; past it the junction's own space, where cars
    // turn across) and whether it has a kerb that side at all
    std::vector<float> throat(static_cast<std::size_t>(n), kThroat);
    std::vector<char> side_kerb_l(static_cast<std::size_t>(n), 0), side_kerb_r(static_cast<std::size_t>(n), 0);
    {
        std::vector<std::vector<V2>> kp;
        for (const auto& kc : kerbs) kp.push_back(polyline_of(kc));
        auto ray = [&](V2 o, V2 dir, const std::vector<V2>& pl) {
            float best = -1.f;
            for (std::size_t j = 1; j < pl.size(); ++j) {
                const V2 a = pl[j - 1], e = pl[j] - pl[j - 1];
                const float den = cross(dir, e);
                if (std::fabs(den) < 1e-8f) continue;
                const float tt = cross(a - o, e) / den, ss = cross(a - o, dir) / den;
                if (ss < -1e-4f || ss > 1.f + 1e-4f || tt < -0.05f || tt > 8.f) continue;
                if (best < 0.f || tt < best) best = tt;
            }
            return best; // (-1: no kerb that way)
        };
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const std::size_t cl = static_cast<std::size_t>(i), cr = static_cast<std::size_t>((i - 1 + n) % n);
            bool open_l = false, open_r = false; // (past the corner: the kerb gone, the junction's own space)
            for (int k = 0; k < kSpanN; ++k) {
                const float dep = kSpanStep * static_cast<float>(k);
                const float hl = cl < kp.size() ? ray(A.xy(A.road_l) - A.d * dep, A.r * -1.f, kp[cl]) : -1.f;
                const float hr = cr < kp.size() ? ray(A.xy(A.road_r) - A.d * dep, A.r, kp[cr]) : -1.f;
                if (k == 0) {
                    side_kerb_l[static_cast<std::size_t>(i)] = hl >= 0.f;
                    side_kerb_r[static_cast<std::size_t>(i)] = hr >= 0.f;
                }
                if (hl < 0.f && side_kerb_l[static_cast<std::size_t>(i)] && !open_l) {
                    open_l = true;
                    throat[static_cast<std::size_t>(i)] = (std::min)(throat[static_cast<std::size_t>(i)], dep);
                }
                if (hr < 0.f && side_kerb_r[static_cast<std::size_t>(i)] && !open_r) {
                    open_r = true;
                    throat[static_cast<std::size_t>(i)] = (std::min)(throat[static_cast<std::size_t>(i)], dep);
                }
                hit_l[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] = hl >= 0.f;
                hit_r[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] = hr >= 0.f;
                span_l[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] = A.road_l - (std::max)(0.f, hl);
                span_r[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] = A.road_r + (std::max)(0.f, hr);
            }
        }
    }
    auto kerb_u = [&](int i, float dep, bool left) {
        const auto& s = left ? span_l[static_cast<std::size_t>(i)] : span_r[static_cast<std::size_t>(i)];
        const float f = (std::clamp)(dep / kSpanStep, 0.f, static_cast<float>(kSpanN - 1));
        const int k0 = (std::min)(static_cast<int>(f), kSpanN - 2);
        const float w = f - static_cast<float>(k0);
        return s[static_cast<std::size_t>(k0)] * (1.f - w) + s[static_cast<std::size_t>(k0 + 1)] * w;
    };
    // Each zebra in its road's throat, between the corners (a zebra past them lay in the junction itself, where
    // the cross traffic turns): 2.5 m in, nearer the mouth where the corners are short. A raised one 1.1 m further
    // in, and only where its ramps fit in the throat (else a plain zebra on that road).
    std::vector<float> zdep(static_cast<std::size_t>(n), kZebraDepth);
    std::vector<char> zraised(static_cast<std::size_t>(n), 0);
    // (its band's width along the road, and how much nearer the mouth it lies per metre to the right where it is off square)
    std::vector<float> zlen(static_cast<std::size_t>(n), kZebraLen), zturn(static_cast<std::size_t>(n), 0.f);
    for (const auto& zb : zebras) {
        const std::size_t i = static_cast<std::size_t>(zb.arm);
        const auto* o = arm_opt(arms[i].sp->id);
        if (!o) continue;
        if (o->zebra_wide > 0.f) zlen[i] = (std::clamp)(o->zebra_wide, 1.5f, 8.f);
        const float most = 5.f / (std::max)(1.f, 0.5f * (arms[i].road_r - arms[i].road_l)); // (its ends 5 m apart from its middle at most)
        if (o->zebra_turn != 0.f) zturn[i] = (std::clamp)(std::tan((std::clamp)(o->zebra_turn, -60.f, 60.f) * (kPi / 180.f)), -most, most);
    }
    // half of what it takes along the road, end to end
    auto zhalf = [&](std::size_t i) { return 0.5f * zlen[i] + std::fabs(zturn[i]) * 0.5f * (arms[i].road_r - arms[i].road_l); };
    // how far in its middle line is at u across the road
    auto zmid = [&](std::size_t i, float u) { return zdep[i] - zturn[i] * (u - 0.5f * (arms[i].road_l + arms[i].road_r)); };
    for (const auto& zb : zebras) {
        const std::size_t i = static_cast<std::size_t>(zb.arm);
        const float th = throat[i], h = zhalf(i);
        const float room = prm.signals.enabled && prm.signals.place.real ? prm.signals.place.gap : 0.f; // (for the lights' post between them)
        zdep[i] = (std::clamp)(th - h - 0.3f, h + 0.9f, (std::max)(kZebraDepth, h + 0.9f) + room); // (past the stop line)
        const auto* o = arm_opt(arms[i].sp->id);
        const float asked = o && o->zebra_dep > 0.f ? o->zebra_dep : 0.f;
        if (raised && std::fabs(zturn[i]) < 0.27f) { // (a few degrees off square: a table is laid square)
            const float turn = std::exchange(zturn[i], 0.f), h = zhalf(i);
            const float want = asked > 0.f ? asked : kZebraDepth + 1.1f, lo = h + 0.2f + kRampLen; // (the ramp from the mouth)
            const float fit = th + 0.3f - (h + 0.2f + kRampLen);
            if (fit >= lo && asked < fit + 3.f) { // (one asked for much further in than its kerbs go along stays flat, there)
                zraised[i] = 1;
                zdep[i] = (std::clamp)(want, lo, fit);
            } else
                zturn[i] = turn;
        }
    }
    // a zebra put by hand this far in (the panel's per road setting, or over the islands): as deep as asked while
    // both kerbs are found across the whole band (round a corner they turn away), flat
    std::vector<char> zdeep(static_cast<std::size_t>(n), 0);
    for (const auto& zb : zebras) {
        const std::size_t i = static_cast<std::size_t>(zb.arm);
        const auto* o = arm_opt(arms[i].sp->id);
        if (!o || o->zebra_dep <= 0.f || zraised[i]) continue;
        const float h = zhalf(i);
        auto ok_at = [&](float dep) {
            for (float dd = dep - h; dd <= dep + h + 1e-3f; dd += kSpanStep) {
                const int k = (std::clamp)(static_cast<int>(dd / kSpanStep + 0.5f), 0, kSpanN - 1);
                if (side_kerb_l[i] && !hit_l[i][static_cast<std::size_t>(k)]) return false;
                if (side_kerb_r[i] && !hit_r[i][static_cast<std::size_t>(k)]) return false;
            }
            return true;
        };
        float want = (std::clamp)(o->zebra_dep, h + 0.9f, kSpanStep * static_cast<float>(kSpanN - 1) - h);
        while (want > h + 0.9f && !ok_at(want)) want -= kSpanStep;
        if (!ok_at(want)) continue;
        zdep[i] = want;
        zraised[i] = 0;
        zdeep[i] = 1;
    }
    // A mouth right beside another street: the zebra lay across that one's lanes, in the middle of the crossing. As near
    // the mouth as it goes, and left out where it is still in them.
    if (ground) {
        auto in_another = [&](std::size_t i, float dep) {
            const Arm& A = arms[i];
            const float um = 0.5f * (A.road_l + A.road_r), w = A.road_r - A.road_l;
            const V2 M = A.xy(um);
            int hits = 0;
            bool mid = false;
            for (int k = -2; k <= 2; ++k) {
                const float off = 0.2f * static_cast<float>(k) * w;
                const V2 q = A.xy(um + off) - A.d * (dep - zturn[i] * off);
                bool in = false;
                for (const auto& s : prm.ways) {
                    const std::size_t m = s.x.size();
                    if (s.loose || m < 2 || in) continue;
                    if (vlen(V2{s.x[0], s.y[0]} - M) < 2.5f || vlen(V2{s.x[m - 1], s.y[m - 1]} - M) < 2.5f) continue; // (its own street)
                    for (std::size_t j = 1; j < m && !in; ++j) {
                        const V2 a{s.x[j - 1], s.y[j - 1]}, e = V2{s.x[j], s.y[j]} - a;
                        const float l = vlen(e);
                        if (l < 0.05f || std::fabs(dot(e, A.d)) > 0.75f * l) continue; // (one that goes on the way this road does: it is walked across as well)
                        const float at = dot(q - a, e) / l;
                        in = at > -0.3f && at < l + 0.3f && std::fabs(cross(e, q - a)) / l < s.half - 0.5f;
                    }
                }
                hits += in ? 1 : 0;
                if (k == 0) mid = in;
            }
            return mid || hits >= 3;
        };
        std::erase_if(zebras, [&](const ZebraArm& z) {
            const auto i = static_cast<std::size_t>(z.arm);
            if (!in_another(i, zdep[i])) return false;
            zdep[i] = zhalf(i) + 0.15f;
            zraised[i] = 0;
            zdeep[i] = 0;
            return in_another(i, zdep[i]);
        });
    }
    // A small junction (the roads' mouths a few metres from each other): the zebras of two roads crossed each other
    // in the middle. Each band (its road's width, its length, raised with its ramps) kept off the others: first
    // nearer its mouth, flat; where it still does not fit, the narrower road's zebra left out (its walkers cross
    // at the other roads' zebras).
    {
        auto band = [&](int i, float d0, float d1, std::array<V2, 4>& q) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            q = {A.xy(A.road_l) - A.d * d0, A.xy(A.road_r) - A.d * d0, A.xy(A.road_r) - A.d * d1, A.xy(A.road_l) - A.d * d1};
        };
        auto extent = [&](int i, float& d0, float& d1) {
            const float h = zhalf(static_cast<std::size_t>(i)) + (zraised[static_cast<std::size_t>(i)] ? 0.2f + kRampLen : 0.f);
            d0 = zdep[static_cast<std::size_t>(i)] - h;
            d1 = zdep[static_cast<std::size_t>(i)] + h;
        };
        auto inside = [&](V2 q, int j) { // in road j's band
            const Arm& B = arms[static_cast<std::size_t>(j)];
            float d0 = 0.f, d1 = 0.f;
            extent(j, d0, d1);
            const float u = dot(q - B.E, B.r), dep = -dot(q - B.E, B.d);
            return u > B.road_l + 0.1f && u < B.road_r - 0.1f && dep > d0 + 0.1f && dep < d1 - 0.1f;
        };
        auto overlaps = [&](int i, int j) {
            float d0 = 0.f, d1 = 0.f;
            extent(i, d0, d1);
            std::array<V2, 4> q{};
            band(i, d0, d1, q);
            // (its corners and the middles of its sides)
            for (int k = 0; k < 4; ++k)
                if (inside(q[static_cast<std::size_t>(k)], j) || inside((q[static_cast<std::size_t>(k)] + q[static_cast<std::size_t>((k + 1) % 4)]) * 0.5f, j))
                    return true;
            return false;
        };
        for (int pass = 0; pass < 2; ++pass)
            for (std::size_t a = 0; a < zebras.size(); ++a)
                for (std::size_t b = 0; b < zebras.size(); ++b) {
                    if (a == b) continue;
                    const int i = zebras[a].arm, j = zebras[b].arm;
                    if (!overlaps(i, j) && !overlaps(j, i)) continue;
                    for (const int k : {i, j}) {
                        zraised[static_cast<std::size_t>(k)] = 0;
                        zdep[static_cast<std::size_t>(k)] = zhalf(static_cast<std::size_t>(k)) + 0.15f;
                    }
                }
        std::vector<char> drop(static_cast<std::size_t>(n), 0);
        for (std::size_t a = 0; a < zebras.size(); ++a)
            for (std::size_t b = a + 1; b < zebras.size(); ++b) {
                const int i = zebras[a].arm, j = zebras[b].arm;
                if (drop[static_cast<std::size_t>(i)] || drop[static_cast<std::size_t>(j)]) continue;
                if (!overlaps(i, j) && !overlaps(j, i)) continue;
                const float wi = arms[static_cast<std::size_t>(i)].road_r - arms[static_cast<std::size_t>(i)].road_l;
                const float wj = arms[static_cast<std::size_t>(j)].road_r - arms[static_cast<std::size_t>(j)].road_l;
                drop[static_cast<std::size_t>(wi < wj ? i : j)] = 1;
            }
        const std::size_t before = zebras.size();
        zebras.erase(std::remove_if(zebras.begin(), zebras.end(), [&](const ZebraArm& z) { return drop[static_cast<std::size_t>(z.arm)] != 0; }),
                     zebras.end());
        if (zebras.size() < before)
            res.warnings.push_back(i18n::tr_lit("Cruce chico: no entran todas las cebras sin pisarse; se sacaron las de las calles más angostas."));
    }
    auto zt0 = [&](int i) { return zdep[static_cast<std::size_t>(i)] - 0.5f * zlen[static_cast<std::size_t>(i)] - 0.2f; }; // the table's top
    auto zt1 = [&](int i) { return zdep[static_cast<std::size_t>(i)] + 0.5f * zlen[static_cast<std::size_t>(i)] + 0.2f; };
    // where a road's crossing ends, into the junction (its table's ramp, or the zebra)
    auto zone_end = [&](int i) {
        return zraised[static_cast<std::size_t>(i)] ? zt1(i) + kRampLen : zdep[static_cast<std::size_t>(i)] + zhalf(static_cast<std::size_t>(i));
    };
    // how far an avenue's median nose may reach into the junction (a roundabout's: short of the ring), and whether
    // it covers the zebra (its walkers wait on it) - else the zebra goes over the median's end too
    std::vector<float> nose_max(static_cast<std::size_t>(n), 0.f);
    std::vector<char> med_zebra(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i) {
        const Arm& A = arms[static_cast<std::size_t>(i)];
        if (!A.median) continue;
        float D = (std::min)(4.f, 0.4f * vlen(A.E - C));
        if (ring) {
            const V2 mc = A.xy(0.5f * (A.med_l + A.med_r));
            while (D > 0.f && vlen(mc - A.d * D - C) < Ro + 1.2f + 0.5f * (A.med_r - A.med_l)) D -= 0.25f;
        }
        nose_max[static_cast<std::size_t>(i)] = D;
        bool zeb = false;
        for (const auto& zb : zebras) zeb |= zb.arm == i;
        med_zebra[static_cast<std::size_t>(i)] = D >= 0.5f && (!ring || !zeb || D >= zone_end(i));
    }
    // each raised crossing's height: the kerb's (so the table meets the sidewalks), a low table on a road without kerbs
    std::vector<float> table_h(static_cast<std::size_t>(n), 0.f);
    for (const auto& zb : zebras) {
        if (!zraised[static_cast<std::size_t>(zb.arm)]) continue;
        const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
        const float kh = 0.5f * (A.kerb_l + A.kerb_r);
        table_h[static_cast<std::size_t>(zb.arm)] = kh > 0.05f ? (std::clamp)(kh, 0.06f, 0.16f) : 0.10f;
    }
    auto table_f = [&](int i, float dep) { // 0..1 up the ramps, 1 on the top
        const float tab0 = zt0(i), tab1 = zt1(i);
        if (dep <= tab0 - kRampLen || dep >= tab1 + kRampLen) return 0.f;
        if (dep < tab0) return (dep - (tab0 - kRampLen)) / kRampLen;
        if (dep > tab1) return ((tab1 + kRampLen) - dep) / kRampLen;
        return 1.f;
    };
    // how high the tables lift the road at p (0 off them)
    auto bump = [&](V2 p) {
        float b = 0.f;
        if (!raised) return b;
        for (const auto& zb : zebras) {
            const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
            const float u = dot(p - A.E, A.r), dep = -dot(p - A.E, A.d);
            if (u < kerb_u(zb.arm, dep, true) - 0.01f || u > kerb_u(zb.arm, dep, false) + 0.01f) continue;
            b = (std::max)(b, table_f(zb.arm, dep) * table_h[static_cast<std::size_t>(zb.arm)]);
        }
        return b;
    };
    auto z_top = [&](V2 p) { return z_road(p) + bump(p); };
    // the painted marks' materials (textures drawn by write_junction_sco): one of each kind
    auto gen_mat = [&](const char* kind) {
        for (std::size_t i = 0; i < res.materials.size(); ++i)
            if (res.materials[i].generated == kind) return static_cast<int>(i);
        JunctionMaterial zm;
        zm.alpha = 1;
        zm.generated = kind;
        res.materials.push_back(zm);
        return static_cast<int>(res.materials.size() - 1);
    };
    // a triangle facing up whichever way its corners came
    auto tri_up = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, int mat) {
        const auto& A = res.mesh.vertices[a].position;
        const auto& B = res.mesh.vertices[b].position;
        const auto& Cc = res.mesh.vertices[c].position;
        const float ar = (B[0] - A[0]) * (Cc[1] - A[1]) - (B[1] - A[1]) * (Cc[0] - A[0]);
        if (ar >= 0.f) mo.tri(a, b, c, mat);
        else mo.tri(a, c, b, mat);
    };
    // the thin lines painted so far (every 0.4 m): a line painted later keeps off them, so no two lines run over or
    // across each other (a guide stops short of a lane line, of another guide...)
    std::vector<V2> line_pts;
    // a painted strip along a polyline (half width hw, a little over the road): u runs in metres along it
    auto paint_strip = [&](const std::vector<V2>& pl, float hw, float lift, int mat, float u_fixed = -1.f, float u_scale = 1.f) {
        if (hw <= 0.12f)
            for (std::size_t j = 0; j + 1 < pl.size(); ++j) {
                const int ns = (std::max)(1, static_cast<int>(vlen(pl[j + 1] - pl[j]) / 0.4f));
                for (int k = 0; k < ns; ++k) line_pts.push_back(pl[j] + (pl[j + 1] - pl[j]) * (static_cast<float>(k) / static_cast<float>(ns)));
                if (j + 2 == pl.size()) line_pts.push_back(pl[j + 1]);
            }
        float acc = 0.f;
        for (std::size_t j = 0; j + 1 < pl.size(); ++j) {
            const V2 a = pl[j], b = pl[j + 1];
            const float L = vlen(b - a);
            if (L < 1e-3f) continue;
            const V2 nr = right_of((b - a) * (1.f / L)) * hw;
            const float ua = u_fixed >= 0.f ? u_fixed : acc * u_scale, ub = u_fixed >= 0.f ? u_fixed : (acc + L) * u_scale;
            const std::uint32_t v0 = mo.vert(a.x - nr.x, a.y - nr.y, z_top(a - nr) + lift, ua, 0.f);
            const std::uint32_t v1 = mo.vert(a.x + nr.x, a.y + nr.y, z_top(a + nr) + lift, ua, 1.f);
            const std::uint32_t v2 = mo.vert(b.x + nr.x, b.y + nr.y, z_top(b + nr) + lift, ub, 1.f);
            const std::uint32_t v3 = mo.vert(b.x - nr.x, b.y - nr.y, z_top(b - nr) + lift, ub, 0.f);
            tri_up(v0, v1, v2, mat);
            tri_up(v0, v2, v3, mat);
            acc += L;
        }
    };
    auto near_line = [&](V2 q, float m) {
        for (const auto& lp : line_pts)
            if (std::fabs(lp.x - q.x) < m && std::fabs(lp.y - q.y) < m && vlen(lp - q) < m) return true;
        return false;
    };
    // on a zebra's band (kerb to kerb, a margin either way along the road)? Other marks stop short of it: the
    // walkers' crossing is painted through, nothing over its stripes
    auto in_zebra = [&](V2 p, float margin, bool deep_too = true) {
        for (const auto& zb : zebras) {
            if (!deep_too && zdeep[static_cast<std::size_t>(zb.arm)]) continue;
            const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
            const float dep = -dot(p - A.E, A.d), u = dot(p - A.E, A.r);
            const float zd = zmid(static_cast<std::size_t>(zb.arm), u), h = 0.5f * zlen[static_cast<std::size_t>(zb.arm)];
            if (dep < zd - h - margin || dep > zd + h + margin) continue;
            if (u >= kerb_u(zb.arm, dep, true) - margin && u <= kerb_u(zb.arm, dep, false) + margin) return true;
        }
        return false;
    };
    // the painted stretches of a zebra across: from kerb to kerb at each depth, the median (the islands) left out
    struct ZRun {
        bool a_kerb; // a: 0.3 m in from the left kerb, else this fixed u
        float a;
        bool b_kerb; // b: 0.3 m in from the right kerb, else this fixed u
        float b;
    };
    auto paint_zebra = [&](const ZebraArm& zb, const std::vector<ZRun>& runs) {
            const bool hk = prm.hong_kong && prm.british;
            const int kMatZebra = gen_mat(hk && prm.signals.enabled ? "yellow" : "zebra");
            const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
            const float zeb_dep = zdep[static_cast<std::size_t>(zb.arm)], len = zlen[static_cast<std::size_t>(zb.arm)];
            const float d0 = zeb_dep - 0.5f * len, d1 = zeb_dep + 0.5f * len;
            const float off = zturn[static_cast<std::size_t>(zb.arm)], um = 0.5f * (A.road_l + A.road_r); // (off square: nearer the mouth to the right)
            auto P = [&](float u, float dep) { return A.xy(u) - A.d * dep; };
            // Hong Kong: LOOK RIGHT / LEFT where the walkers step off, the bars from there on
            const auto look_at = [&](float u, bool to_right) { // u: the edge they come from; to_right: they walk to +u
                float best = 3.5f;
                const LaneDesc* l = nullptr;
                for (const auto& q : A.lanes)
                    if (q.typ == 0 && !q.closed && q.in != q.out && (to_right ? q.u > u : q.u < u) && std::fabs(q.u - u) < best) best = std::fabs(q.u - u), l = &q;
                if (!l) return false;
                const V2 f = A.r * (to_right ? 1.f : -1.f), q = P(u + (to_right ? 0.5f : -0.5f), zeb_dep - off * (u - um));
                JunctionResult::Look o;
                o.x = q.x, o.y = q.y, o.z = z_top(q) + 0.024f, o.heading_deg = std::atan2(f.x, f.y) * (180.f / kPi), o.right = to_right == l->out;
                const V2 left{-f.y, f.x};
                o.slope = (z_top(q + left * 0.9f) - z_top(q - left * 0.9f)) / 1.8f;
                res.looks.push_back(o);
                return true;
            };
            constexpr float kLook = 1.f;
            std::vector<std::pair<float, float>> in(runs.size(), {0.f, 0.f});
            for (std::size_t k = 0; hk && k < runs.size(); ++k) {
                const float a = runs[k].a_kerb ? kerb_u(zb.arm, zeb_dep, true) + 0.15f : runs[k].a, b = runs[k].b_kerb ? kerb_u(zb.arm, zeb_dep, false) - 0.15f : runs[k].b;
                if (b - a < 3.8f || len < 1.9f) continue;
                if (look_at(a, true)) in[k].first = kLook;
                if (look_at(b, false)) in[k].second = kLook;
            }
            if (prm.british && prm.signals.enabled && !hk) { // studs either side of the way over, no stripes
                for (const float dep : {d0, d1})
                    for (const auto& run : runs) {
                        const float ua = run.a_kerb ? kerb_u(zb.arm, dep - off * (A.road_l - um), true) + 0.3f : run.a;
                        const float ub = run.b_kerb ? kerb_u(zb.arm, dep - off * (A.road_r - um), false) - 0.3f : run.b;
                        for (float u = ua; u <= ub; u += 0.5f) {
                            const V2 q = P(u, dep - off * (u - um));
                            const V2 r = A.r * 0.06f, l = A.d * 0.06f;
                            std::uint32_t v[4];
                            const V2 c4[4] = {q - r - l, q + r - l, q + r + l, q - r + l};
                            for (int k = 0; k < 4; ++k) v[k] = mo.vert(c4[k].x, c4[k].y, z_top(c4[k]) + 0.022f, 0.3f, 0.5f);
                            tri_up(v[0], v[1], v[2], kMatZebra);
                            tri_up(v[0], v[2], v[3], kMatZebra);
                        }
                    }
                return;
            }
            const float uref = A.road_l + 0.3f; // (texture u from here: the stripes stay parallel to the road)
            const float drow[3] = {d0, zeb_dep, d1};
            const float vrow[3] = {0.f, 0.5f, 1.f};
            for (const auto& run : runs) {
                const auto& less = in[static_cast<std::size_t>(&run - runs.data())];
                auto u_at = [&](int row, float f) {
                    const float dep = drow[row];
                    const float ua = (run.a_kerb ? kerb_u(zb.arm, dep - off * (A.road_l - um), true) + 0.3f : run.a) + less.first;
                    const float ub = (run.b_kerb ? kerb_u(zb.arm, dep - off * (A.road_r - um), false) - 0.3f : run.b) - less.second;
                    return ua + (ub - ua) * f;
                };
                const float wmax = u_at(0, 1.f) - u_at(0, 0.f);
                if (wmax < 0.5f) continue;
                const int nu = (std::max)(1, static_cast<int>(std::ceil(wmax / 0.5f)));
                std::vector<std::uint32_t> g;
                for (int row = 0; row < 3; ++row)
                    for (int s = 0; s <= nu; ++s) {
                        const float u = u_at(row, static_cast<float>(s) / static_cast<float>(nu));
                        const V2 q = P(u, drow[row] - off * (u - um));
                        g.push_back(mo.vert(q.x, q.y, z_top(q) + 0.02f, u - uref, vrow[row]));
                    }
                const std::size_t rw = static_cast<std::size_t>(nu + 1);
                for (std::size_t row = 0; row < 2; ++row)
                    for (std::size_t s = 0; s < static_cast<std::size_t>(nu); ++s) {
                        const std::uint32_t p00 = g[row * rw + s], p10 = g[row * rw + s + 1], p01 = g[(row + 1) * rw + s],
                                            p11 = g[(row + 1) * rw + s + 1];
                        // (u along r, depth along -d: that grid runs clockwise, so the anticlockwise faces go 00-11-10)
                        mo.tri(p00, p11, p10, kMatZebra);
                        mo.tri(p00, p01, p11, kMatZebra);
                    }
            }
    };
    std::vector<std::array<std::uint32_t, 4>> table_bars;
    if (!zebras.empty()) {
        for (const auto& zb : zebras) {
            const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
            auto P = [&](float u, float dep) { return A.xy(u) - A.d * dep; };
            std::vector<ZRun> runs;
            if (A.median && med_zebra[static_cast<std::size_t>(zb.arm)]) {
                runs.push_back({true, 0.f, false, A.med_l - 0.3f});
                runs.push_back({false, A.med_r + 0.3f, true, 0.f});
            } else {
                runs.push_back({true, 0.f, true, 0.f});
            }
            if (!zdeep[static_cast<std::size_t>(zb.arm)]) paint_zebra(zb, runs); // (a deep one: after the islands)
            ++res.crossings;
            if (!zraised[static_cast<std::size_t>(zb.arm)]) continue;
            const float tab0 = zt0(zb.arm), tab1 = zt1(zb.arm);
            // the table: road surface over the plate from kerb to kerb, its ramps, closed at the sides
            const float h = table_h[static_cast<std::size_t>(zb.arm)];
            std::vector<float> ds{tab0 - kRampLen, tab0 - 0.5f * kRampLen, tab0};
            const int nt = (std::max)(1, static_cast<int>(std::ceil((tab1 - tab0) / 1.f)));
            for (int k = 1; k <= nt; ++k) ds.push_back(tab0 + (tab1 - tab0) * static_cast<float>(k) / static_cast<float>(nt));
            ds.push_back(tab1 + 0.5f * kRampLen);
            ds.push_back(tab1 + kRampLen);
            float wmax = 0.f;
            for (const float dp : ds) wmax = (std::max)(wmax, kerb_u(zb.arm, dp, false) - kerb_u(zb.arm, dp, true));
            const int nuu = (std::max)(1, static_cast<int>(std::ceil(wmax / 1.f)));
            std::vector<std::uint32_t> g;
            for (const float dp : ds)
                for (int s = 0; s <= nuu; ++s) {
                    const float ul = kerb_u(zb.arm, dp, true), ur = kerb_u(zb.arm, dp, false);
                    const float u = ul + (ur - ul) * static_cast<float>(s) / static_cast<float>(nuu);
                    const V2 q = P(u, dp);
                    g.push_back(road_vert(q, z_road(q) + table_f(zb.arm, dp) * h + 0.004f));
                }
            const std::size_t row = static_cast<std::size_t>(nuu + 1);
            for (std::size_t k = 0; k + 1 < ds.size(); ++k)
                for (std::size_t s = 0; s < static_cast<std::size_t>(nuu); ++s) {
                    const std::uint32_t p00 = g[k * row + s], p10 = g[k * row + s + 1], p01 = g[(k + 1) * row + s],
                                        p11 = g[(k + 1) * row + s + 1];
                    mo.tri(p00, p11, p10, kMatRoad);
                    mo.tri(p00, p01, p11, kMatRoad);
                }
            if (!prm.british) { // yellow bars up its ramps
                const int bar = gen_mat("yellow");
                for (const auto& [far_, near_] : {std::pair{tab0 - kRampLen * 0.95f, tab0 - kRampLen * 0.08f}, std::pair{tab1 + kRampLen * 0.95f, tab1 + kRampLen * 0.08f}}) {
                    const float ul = (std::max)(kerb_u(zb.arm, far_, true), kerb_u(zb.arm, near_, true)) + 0.3f, ur = (std::min)(kerb_u(zb.arm, far_, false), kerb_u(zb.arm, near_, false)) - 0.3f;
                    for (float u = ul; u + 0.5f <= ur; u += 1.f) {
                        const V2 q[4] = {P(u, far_), P(u + 0.5f, far_), P(u + 0.5f, near_), P(u, near_)};
                        std::uint32_t v[4];
                        for (int i = 0; i < 4; ++i) v[i] = mo.vert(q[i].x, q[i].y, z_road(q[i]) + table_f(zb.arm, i < 2 ? far_ : near_) * h + 0.016f, 0.3f, 0.5f);
                        table_bars.push_back({v[0], v[1], v[2], static_cast<std::uint32_t>(bar)}); // (laid once the islands stand)
                        table_bars.push_back({v[0], v[2], v[3], static_cast<std::uint32_t>(bar)});
                    }
                }
            }
            // its sides (where a corner's kerb turns away from the table): faces both ways
            for (const bool left : {true, false})
                for (std::size_t k = 0; k + 1 < ds.size(); ++k) {
                    const V2 qa = P(kerb_u(zb.arm, ds[k], left), ds[k]), qb = P(kerb_u(zb.arm, ds[k + 1], left), ds[k + 1]);
                    const float ha = table_f(zb.arm, ds[k]) * h, hb = table_f(zb.arm, ds[k + 1]) * h;
                    if (ha < 0.01f && hb < 0.01f) continue;
                    const std::uint32_t a0 = mo.vert(qa.x, qa.y, z_road(qa), ds[k] * 0.25f, 0.f);
                    const std::uint32_t a1 = mo.vert(qa.x, qa.y, z_road(qa) + ha + 0.004f, ds[k] * 0.25f, 0.1f);
                    const std::uint32_t b0 = mo.vert(qb.x, qb.y, z_road(qb), ds[k + 1] * 0.25f, 0.f);
                    const std::uint32_t b1 = mo.vert(qb.x, qb.y, z_road(qb) + hb + 0.004f, ds[k + 1] * 0.25f, 0.1f);
                    mo.tri(a0, b0, b1, kMatKerb);
                    mo.tri(a0, b1, a1, kMatKerb);
                    mo.tri(a0, b1, b0, kMatKerb);
                    mo.tri(a0, a1, b1, kMatKerb);
                }
            ++res.raised_crossings;
        }
    }
    const auto lay = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, int g) { // (not where the sidewalk of the next corner lies over it)
        const auto& V = res.mesh.vertices;
        float q[3];
        for (int i = 0; i < 3; ++i) q[i] = (V[a].position[i] + V[b].position[i] + V[c].position[i]) / 3.f;
        for (const auto& t : res.mesh.triangles) {
            if (t.material != kMatSide && t.material != kMatKerb && t.material != kMatIsland && t.material != kMatGreen && t.material != kGrassTop) continue;
            const auto &A = V[t.i0].position, &B = V[t.i1].position, &C = V[t.i2].position;
            if ((std::max)({A[0], B[0], C[0]}) < q[0] || (std::min)({A[0], B[0], C[0]}) > q[0] || (std::max)({A[1], B[1], C[1]}) < q[1] || (std::min)({A[1], B[1], C[1]}) > q[1]) continue;
            const float d = (B[0] - A[0]) * (C[1] - A[1]) - (C[0] - A[0]) * (B[1] - A[1]);
            if (std::fabs(d) < 1e-6f) continue;
            const float u = ((q[0] - A[0]) * (C[1] - A[1]) - (C[0] - A[0]) * (q[1] - A[1])) / d, w = ((B[0] - A[0]) * (q[1] - A[1]) - (q[0] - A[0]) * (B[1] - A[1])) / d;
            if (u >= 0.f && w >= 0.f && u + w <= 1.f && A[2] + (B[2] - A[2]) * u + (C[2] - A[2]) * w > q[2] - 0.012f) return;
        }
        tri_up(a, b, c, g);
    };
    // --- dropped kerbs: where people cross, painted or not, the kerb comes down to 2 cm and the sidewalk slopes to it, with
    // blister paving behind it (Britain: red at a zebra or lights, buff elsewhere) ---
    if (n >= 3 && (prm.crossings || prm.british)) {
        struct Dip {
            int arm;
            float half;
            bool painted;
        };
        std::vector<Dip> dips;
        for (int i = 0; i < n; ++i) {
            const auto z = std::find_if(zebras.begin(), zebras.end(), [&](const ZebraArm& q) { return q.arm == i; });
            dips.push_back({i, z == zebras.end() ? 0.8f : prm.british ? (std::max)(0.7f, 0.5f * zlen[static_cast<std::size_t>(i)] - 0.3f) : (std::min)(0.9f, 0.5f * zlen[static_cast<std::size_t>(i)]), z != zebras.end()});
        }
        for (auto& row : kerb_rows) {
            const std::size_t m = row.k.size();
            for (const auto& dip : dips) {
                const auto ai = static_cast<std::size_t>(dip.arm);
                const Arm& A = arms[ai];
                const bool flush = zraised[ai] != 0; // (a table: its kerb is level with the road there already)
                std::vector<float> f(m, 0.f);
                for (std::size_t j = 0; j < m; ++j) {
                    const float dep = -dot(row.k[j] - A.E, A.d), u = dot(row.k[j] - A.E, A.r);
                    if (dep < 0.f || dep > 14.f || [&] { // (off either kerb; round a corner the way over stops a little short of it)
                        const float kl = kerb_u(dip.arm, dep, true) - u, kr = u - kerb_u(dip.arm, dep, false);
                        return !((kl > -0.3f && kl < 1.6f) || (kr > -0.3f && kr < 1.6f));
                    }()) continue;
                    if (vlen(row.o[j] - row.k[j]) < 1.f) continue;
                    f[j] = (std::clamp)((dip.half + 0.9f - std::fabs(dep - zmid(ai, u))) / 0.8f, 0.f, 1.f);
                }
                if (f.front() > 0.f) f.front() = 0.f; // (level with the street's own at its mouth)
                if (f.back() > 0.f) f.back() = 0.f;
                std::vector<float> low(m);
                for (std::size_t j = 0; j < m; ++j) {
                    const float h = row.ha + (row.hb - row.ha) * static_cast<float>(j) / static_cast<float>(m - 1);
                    low[j] = flush || h < 0.04f ? h : h + (0.02f - h) * f[j];
                    if (f[j] <= 0.f) continue;
                    for (const auto v : {row.top[j], row.face[j]}) res.mesh.vertices[v].position[2] = (std::min)(res.mesh.vertices[v].position[2], z_road(row.k[j]) + low[j] - mo.cz);
                }
                if (!prm.british && !dip.painted) continue; // (no zebra there: the kerb comes down, nothing is painted)
                if (!prm.british && !flush) { // grey plates on the ramp, yellow wings and a yellow strip along its top
                    const auto put = [&](std::size_t j, float a0, float a1, float b0, float b1, const char* kind, float at_j) {
                        const int g = gen_mat(kind);
                        std::uint32_t v[4];
                        int c = 0;
                        const float L = vlen(row.k[j + 1] - row.k[j]);
                        for (const std::size_t q : {j, j + 1})
                            for (const float at : {q == j ? a0 : b0, q == j ? a1 : b1}) {
                                const float w = vlen(row.o[q] - row.k[q]), t = (std::min)(at, w - 0.05f) / (std::max)(w, 0.1f);
                                const V2 p = row.k[q] + (row.o[q] - row.k[q]) * t;
                                const float h = row.ha + (row.hb - row.ha) * static_cast<float>(q) / static_cast<float>(m - 1);
                                const float zk = z_road(row.k[q]) + low[q], zo = z_road(row.o[q]) + h;
                                v[c++] = mo.vert(p.x, p.y, zk + (zo - zk) * t + 0.018f, (at_j + (q == j ? 0.f : L)) / 0.4f, at / 0.1f);
                            }
                        const auto z = [&](int i) { return res.mesh.vertices[v[i]].position[2]; };
                        if (z(0) + z(3) >= z(1) + z(2)) lay(v[0], v[1], v[3], g), lay(v[0], v[3], v[2], g); // folded upwards: the sidewalk under it is not flat there
                        else lay(v[0], v[1], v[2], g), lay(v[1], v[3], v[2], g);
                    };
                    float run = 0.f;
                    for (std::size_t j = 0; j + 1 < m; ++j) {
                        const float L = vlen(row.k[j + 1] - row.k[j]), fa = f[j], fb = f[j + 1];
                        if (fa >= 0.95f && fb >= 0.95f) put(j, 0.02f, 1.15f, 0.02f, 1.15f, "rampa", run), put(j, 1.15f, 1.55f, 1.15f, 1.55f, "tactile", run);
                        else if ((fa > 0.f || fb > 0.f) && L > 0.02f && (std::min)(vlen(row.o[j] - row.k[j]), vlen(row.o[j + 1] - row.k[j + 1])) > 1.f) put(j, 0.02f, 0.03f + 1.52f * (std::min)(1.f, fa / 0.95f), 0.02f, 0.03f + 1.52f * (std::min)(1.f, fb / 0.95f), "tactile", run);
                        run += L;
                    }
                    continue;
                }
                const int mat = gen_mat(!prm.british || prm.hong_kong ? "tactile" : dip.painted ? "tactilered" : "tactilebuff");
                float along = 0.f;
                for (std::size_t j = 0; j + 1 < m; ++j) {
                    if (f[j] < 0.95f || f[j + 1] < 0.95f) continue;
                    std::uint32_t v[4];
                    const float L = vlen(row.k[j + 1] - row.k[j]);
                    int c = 0;
                    for (const std::size_t q : {j, j + 1})
                        for (const float at : {0.12f, 0.92f}) {
                            const float w = vlen(row.o[q] - row.k[q]), t = (std::min)(at, w - 0.05f) / w;
                            const V2 p = row.k[q] + (row.o[q] - row.k[q]) * t;
                            const float h = row.ha + (row.hb - row.ha) * static_cast<float>(q) / static_cast<float>(m - 1);
                            const float zk = z_road(row.k[q]) + low[q], zo = z_road(row.o[q]) + h;
                            v[c++] = mo.vert(p.x, p.y, zk + (zo - zk) * t + 0.018f, (along + (q == j ? 0.f : L)) / 0.4f, at / 0.1f);
                        }
                    tri_up(v[0], v[1], v[3], mat);
                    tri_up(v[0], v[3], v[2], mat);
                    along += L;
                }
            }
        }
    }
    // --- stop lines: a white band across the lanes coming in, just inside the mouth (before a zebra), where the
    // vehicles stop; at a roundabout's entries a dashed give-way line ---
    // (Britain, without lights: 1 gives way, 2 the main street, which has no line of its own)
    std::vector<int> yields(static_cast<std::size_t>(n), 0);
    std::vector<float> stop_at(static_cast<std::size_t>(n), 0.f);
    if (prm.british && !circ && !prm.signals.enabled && n >= 3) {
        for (auto& y : yields) y = 1;
        const auto named = [&](const Arm& A) {
            const auto in = [&](std::int32_t id) { return std::find(prm.through.begin(), prm.through.end(), id) != prm.through.end() || std::find(prm.main_roads.begin(), prm.main_roads.end(), id) != prm.main_roads.end(); };
            return in(A.sp->id) || std::any_of(A.members.begin(), A.members.end(), in);
        };
        int said = 0;
        for (int i = 0; i < n; ++i)
            if (named(arms[static_cast<std::size_t>(i)])) yields[static_cast<std::size_t>(i)] = 2, ++said;
        if (!said) {
            float best = -1e9f;
            int a = 0, b = 1;
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    const Arm &A = arms[static_cast<std::size_t>(i)], &B = arms[static_cast<std::size_t>(j)];
                    const float s = (A.road_r - A.road_l) + (B.road_r - B.road_l) - 6.f * dot(A.d, B.d);
                    if (s > best) best = s, a = i, b = j;
                }
            yields[static_cast<std::size_t>(a)] = yields[static_cast<std::size_t>(b)] = 2;
        }
    }
    if (prm.stop_lines && (n >= 3 || circ || (prm.signals.enabled && !prm.signals.axes.empty())) && !(prm.british && circ && prm.give_way_marks)) {
        int mz = -1;
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            float u0 = 1e9f, u1 = -1e9f;
            for (const auto& ln : A.lanes) {
                if (ln.typ != 0 || !ln.in || ln.pocket_src >= 0) continue;
                u0 = (std::min)(u0, ln.u - 0.5f * ln.width);
                u1 = (std::max)(u1, ln.u + 0.5f * ln.width);
            }
            const auto* so = arm_opt(A.sp->id);
            const int yield = yields[static_cast<std::size_t>(i)];
            const bool crossed = std::any_of(zebras.begin(), zebras.end(), [&](const ZebraArm& zb) { return zb.arm == i; });
            if (u1 <= u0 || (yield == 0 && so && so->stop_dep < 0.f) || (yield == 2 && !crossed)) continue;
            // (up to the kerb where no lane is between: past the strip where cars park, it ended in the middle of the road)
            bool left_of = false, right_of_ = false;
            for (const auto& ln : A.lanes)
                if (ln.typ == 0 && ln.pocket_src < 0) left_of |= ln.u < u0 - 0.1f, right_of_ |= ln.u > u1 + 0.1f;
            u0 = left_of ? (std::max)(u0, A.road_l + 0.1f) : A.road_l + 0.1f;
            u1 = right_of_ ? (std::min)(u1, A.road_r - 0.1f) : A.road_r - 0.1f;
            if (u1 - u0 < 1.f) continue;
            if (mz < 0) mz = gen_mat("zebra");
            float mid = 0.45f; // (the zebra starts 1 m in)
            if (so && so->stop_dep > 0.f) {
                mid = so->stop_dep;
                for (const auto& zb : zebras)
                    if (zb.arm == i) mid = (std::min)(mid, zdep[static_cast<std::size_t>(i)] - zhalf(static_cast<std::size_t>(i)) - 0.4f); // (short of it)
                mid = (std::max)(mid, 0.45f);
            }
            if (yield != 0) {
                // 0.6 m of line, 0.3 m between, 0.2 m wide: two of them 0.3 m apart; before a zebra on the main street one
                for (const float at : {mid - 0.25f, mid + 0.25f}) {
                    if (yield == 2 && at < mid) continue;
                    const int marks = (std::max)(1, static_cast<int>(std::lround((u1 - u0 + 0.3f) / 0.9f)));
                    const float each = (u1 - u0 + 0.3f) / static_cast<float>(marks); // (from end to end)
                    for (int m = 0; m < marks; ++m) {
                        const float u = u0 + each * static_cast<float>(m);
                        paint_strip({A.xy(u) - A.d * at, A.xy(u + each - 0.3f) - A.d * at}, 0.1f, 0.02f, mz, 0.3f);
                    }
                }
                // the triangle on the way there, its point to who comes: 3.75 m long, 1.25 m wide
                const LaneDesc* ln = nullptr;
                for (const auto& l : A.lanes)
                    if (l.typ == 0 && l.in && l.pocket_src < 0 && (!ln || std::fabs(l.u) > std::fabs(ln->u))) ln = &l;
                if (yield == 1 && ln && A.sp->length > 9.f && ln->width > 2.4f) {
                    const float mouth = A.along_at(ln->u), out = A.at_start ? 1.f : -1.f, h = A.surf_z(ln->u) + 0.02f;
                    const auto tv = [&](float x, float y) {
                        const auto e = spline::evaluate_spline(*A.sp, mouth + out * y, ln->lat_raw + x, h);
                        return mo.vert(e.x, e.y, e.z, 0.3f, 0.5f);
                    };
                    const float y0 = 2.f, y1 = 5.75f, w = 0.625f, t = 0.15f;
                    const std::uint32_t o0 = tv(-w, y0), o1 = tv(w, y0), o2 = tv(0.f, y1), i0 = tv(-w + 1.9f * t, y0 + 1.6f * t), i1 = tv(w - 1.9f * t, y0 + 1.6f * t),
                                        i2 = tv(0.f, y1 - 5.f * t);
                    for (const auto& q : {std::array<std::uint32_t, 4>{o0, o1, i1, i0}, {o1, o2, i2, i1}, {o2, o0, i0, i2}}) {
                        tri_up(q[0], q[1], q[2], mz);
                        tri_up(q[0], q[2], q[3], mz);
                    }
                }
                ++res.stop_lines;
                continue;
            }
            const float d0 = mid - 0.2f, d1 = mid + 0.2f;
            stop_at[static_cast<std::size_t>(i)] = mid;
            const int nu = (std::max)(1, static_cast<int>(std::ceil((u1 - u0) / 0.5f)));
            auto vtx = [&](float u, float dep, float tv) {
                const V2 p = A.xy(u) - A.d * dep;
                // solid: u inside the texture's white half; give way: dashes of 0.5 m
                return mo.vert(p.x, p.y, z_road(p) + 0.02f, circ ? (u - u0) : 0.3f, tv);
            };
            for (int s = 0; s < nu; ++s) {
                const float ua = u0 + (u1 - u0) * static_cast<float>(s) / static_cast<float>(nu);
                const float ub = u0 + (u1 - u0) * static_cast<float>(s + 1) / static_cast<float>(nu);
                const std::uint32_t p00 = vtx(ua, d0, 0.f), p10 = vtx(ub, d0, 0.f), p11 = vtx(ub, d1, 1.f),
                                    p01 = vtx(ua, d1, 1.f);
                mo.tri(p00, p11, p10, mz);
                mo.tri(p00, p01, p11, mz);
            }
            ++res.stop_lines;
        }
    }
    // --- a ring of several lanes: dashed lines between them ---
    if (circ && prm.ring_lanes > 1) {
        const int NL = (std::clamp)(prm.ring_lanes, 1, 3);
        const float lw = (Ro - Ri) / static_cast<float>(NL);
        int mz = -1;
        for (std::size_t i = 0; i < res.materials.size(); ++i)
            if (res.materials[i].generated == "zebra") mz = static_cast<int>(i);
        if (mz < 0) {
            JunctionMaterial zm;
            zm.alpha = 1;
            zm.generated = "zebra";
            mz = static_cast<int>(res.materials.size());
            res.materials.push_back(zm);
        }
        for (int k = 1; k < NL; ++k) {
            const float r = Ro - lw * static_cast<float>(k);
            const float hw = 0.07f;
            const int m = (std::max)(24, static_cast<int>(2.f * kPi * r / 1.f));
            for (int j = 0; j < m; ++j) {
                const float t0 = 2.f * kPi * static_cast<float>(j) / static_cast<float>(m);
                const float t1 = 2.f * kPi * static_cast<float>(j + 1) / static_cast<float>(m);
                const float u0 = r * t0 / 3.f, u1 = r * t1 / 3.f; // 1.5 m dash, 1.5 m gap
                auto vx = [&](float th, float rr, float u, float v) {
                    const V2 p = C + polar(th) * rr;
                    return mo.vert(p.x, p.y, z_road(p) + 0.02f, u, v);
                };
                const std::uint32_t i0 = vx(t0, r - hw, u0, 0.f), o0 = vx(t0, r + hw, u0, 1.f),
                                    o1 = vx(t1, r + hw, u1, 1.f), i1 = vx(t1, r - hw, u1, 0.f);
                mo.tri(i0, o0, o1, mz);
                mo.tri(i0, o1, i1, mz);
            }
        }
    }
    std::stable_sort(res.mesh.triangles.begin(), res.mesh.triangles.end(),
                     [](const o3d::TriangleU32& x, const o3d::TriangleU32& y) { return x.material < y.material; });

    // --- paths ---
    // a lane's end at its road's mouth: on its own spline (a lane spline of a road made of several ends where
    // that spline ends, maybe a little before or past the road's first spline)
    auto lane_end = [&](const Arm& a, const LaneDesc& ln) {
        if (ln.src) return spline::evaluate_spline(*ln.src, ln.src_along, ln.src_lat, ln.src_h);
        return spline::evaluate_spline(*a.sp, a.along, ln.lat_raw, ln.h);
    };
    auto lane_pose = [&](const Arm& a, const LaneDesc& ln, bool incoming) {
        Pose p;
        if (ln.pocket_src >= 0) {
            const LaneDesc& s0 = a.lanes[static_cast<std::size_t>(ln.pocket_src)];
            const auto e = s0.src ? spline::evaluate_spline(*s0.src, s0.src_along, s0.src_lat, s0.src_h)
                                  : spline::evaluate_spline(*a.sp, a.along, s0.lat_raw, s0.h);
            const float off = e.z - z_road(V2{e.x, e.y}); // (the lane's height over the plate, as at its mouth)
            p.p = a.xy(ln.u) - a.d * a.pocket_t;
            p.z = z_road(p.p) + off;
            p.t = incoming ? a.d * -1.f : a.d;
            return p;
        }
        if (ln.src) {
            // (a lane of another spline of the same road: exactly where that spline ends, its own way)
            const auto s = spline::evaluate_spline(*ln.src, ln.src_along, ln.src_lat, ln.src_h);
            p.p = {s.x, s.y};
            p.z = s.z;
            p.t = incoming ? ln.src_d * -1.f : ln.src_d;
            return p;
        }
        const auto s = spline::evaluate_spline(*a.sp, a.along, ln.lat_raw, ln.h);
        p.p = {s.x, s.y};
        p.z = s.z;
        p.t = incoming ? a.d * -1.f : a.d;
        return p;
    };
    for (auto& a : arms)
        for (const auto& ln : a.lanes)
            if (ln.pocket_src >= 0) a.pocket_t = (std::clamp)(0.35f * vlen(a.E - C), 4.f, 12.f);
    // a car path's centre line keeps clear of the kerbs (sidewalk on their right, walked round the plate)
    // and of the island: a link that comes closer than its own ends do is counted (shown as a warning)
    std::vector<std::vector<V2>> kerb_pl;
    for (std::size_t i = 0; i < kerbs.size(); ++i) kerb_pl.push_back(ground && plate.open[i] ? std::vector<V2>{} : polyline_of(kerbs[i]));
    for (const auto& kp : kerb_pl)
        for (std::size_t j = 2; j + 1 < kp.size(); ++j) { // (a zigzag: two sharp turns against each other, close together)
            const V2 a = kp[j - 1] - kp[j - 2], b = kp[j] - kp[j - 1], c = kp[j + 1] - kp[j];
            const float l = vlen(b);
            if (l < 0.05f || l > 3.f || vlen(a) < 0.05f || vlen(c) < 0.05f) continue;
            const float t0 = std::atan2(cross(a, b), dot(a, b)), t1 = std::atan2(cross(b, c), dot(b, c));
            const float off = l * std::sin((std::min)((std::min)(std::fabs(t0), std::fabs(t1)), 1.5f));
            if (t0 * t1 < 0.f && off > 0.12f && (std::min)(std::fabs(t0), std::fabs(t1)) > 0.3f) res.kerb_jogs.push_back({kp[j].x - C.x, kp[j].y - C.y, off});
        }
    for (auto h : isles) {
        h.push_back(h.front());
        kerb_pl.push_back(std::move(h));
    }
    // (which stretches of kerb can be the nearest one from anywhere in a square metre: found the first time it is asked)
    std::vector<std::pair<V2, V2>> kerb_seg;
    V2 k_lo{1e9f, 1e9f}, k_hi{-1e9f, -1e9f};
    for (const auto& pl : kerb_pl)
        for (std::size_t j = 1; j < pl.size(); ++j) {
            kerb_seg.push_back({pl[j - 1], pl[j]});
            for (const V2 q : {pl[j - 1], pl[j]}) {
                k_lo = {(std::min)(k_lo.x, q.x - 12.f), (std::min)(k_lo.y, q.y - 12.f)};
                k_hi = {(std::max)(k_hi.x, q.x + 12.f), (std::max)(k_hi.y, q.y + 12.f)};
            }
        }
    const int k_w = kerb_seg.empty() ? 0 : static_cast<int>(k_hi.x - k_lo.x) + 1, k_h = kerb_seg.empty() ? 0 : static_cast<int>(k_hi.y - k_lo.y) + 1;
    std::vector<std::vector<int>> k_cell(static_cast<std::size_t>((std::min)(k_w, 1200)) * static_cast<std::size_t>((std::min)(k_h, 1200)));
    std::vector<int> k_all(kerb_seg.size());
    for (std::size_t j = 0; j < k_all.size(); ++j) k_all[j] = static_cast<int>(j);
    auto segs_near = [&](V2 p) -> const std::vector<int>& {
        const float fx = p.x - k_lo.x, fy = p.y - k_lo.y;
        if (k_w > 1200 || k_h > 1200 || !(fx >= 0.f && fy >= 0.f && fx < static_cast<float>(k_w) && fy < static_cast<float>(k_h))) return k_all;
        const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
        auto& c = k_cell[static_cast<std::size_t>(iy) * static_cast<std::size_t>(k_w) + static_cast<std::size_t>(ix)];
        if (!c.empty()) return c;
        const V2 m{k_lo.x + static_cast<float>(ix) + 0.5f, k_lo.y + static_cast<float>(iy) + 0.5f};
        std::vector<float> d(kerb_seg.size());
        float best = 1e9f;
        for (std::size_t j = 0; j < kerb_seg.size(); ++j) {
            const auto& [a, b] = kerb_seg[j];
            const V2 ab = b - a;
            const float l2 = dot(ab, ab), t = l2 > 1e-8f ? (std::clamp)(dot(m - a, ab) / l2, 0.f, 1.f) : 0.f;
            d[j] = vlen(m - (a + ab * t));
            best = (std::min)(best, d[j]);
        }
        for (std::size_t j = 0; j < d.size(); ++j)
            if (d[j] < best + 1.45f) c.push_back(static_cast<int>(j));
        return c;
    };
    auto clearance = [&](V2 p) {
        float best = 1e9f, sgn = 1.f, side = 0.f;
            for (const int j : segs_near(p)) {
                const auto& [a, b] = kerb_seg[static_cast<std::size_t>(j)];
                const V2 ab = b - a;
                const float l2 = dot(ab, ab);
                const float t = l2 > 1e-8f ? (std::clamp)(dot(p - a, ab) / l2, 0.f, 1.f) : 0.f;
                const float d = vlen(p - (a + ab * t));
                if (d > best + 1e-4f) continue;
                // (nearest to a corner of the line: the side it is on by the stretch that sees it more from the side)
                const float s = l2 > 1e-8f ? cross(ab, p - a) / std::sqrt(l2) : 0.f;
                if (d < best - 1e-4f || std::fabs(s) > std::fabs(side)) {
                    side = s;
                    sgn = s < 0.f ? -1.f : 1.f;
                }
                best = (std::min)(best, d);
            }
        if (ground)
            if (const float f = plate.at(p.x, p.y); std::fabs(f) > 0.2f) sgn = f < 0.f ? 1.f : -1.f; // (past the end of a kerb it has no side)
        float c = best * sgn;
        if (ring) c = (std::min)(c, vlen(p - C) - Ri);
        return c;
    };
    auto path_points = [&](const JunctionPath& p, std::vector<V2>& out) {
        const V2 d = dir_of(p.heading_deg * (kPi / 180.f));
        const V2 P0{p.x, p.y};
        const int m = (std::max)(2, static_cast<int>(p.length / 0.5f) + 1);
        for (int i = 0; i <= m; ++i) {
            const float sl = p.length * static_cast<float>(i) / static_cast<float>(m);
            if (p.radius == 0.f) {
                out.push_back(P0 + d * sl);
                continue;
            }
            const V2 O = P0 + right_of(d) * p.radius;
            const V2 v = P0 - O;
            const float an = -sl / p.radius;
            const float ca = std::cos(an), sa = std::sin(an);
            out.push_back(O + V2{v.x * ca - v.y * sa, v.x * sa + v.y * ca});
        }
    };
    float off_lack = 0.f; // (metres the last link judged lacked)
    auto off_road = [&](const std::vector<JunctionPath>& ps, bool say = true) {
        std::vector<V2> pts;
        for (const auto& p : ps) path_points(p, pts);
        if (pts.size() < 2) return false;
        const float c0 = clearance(pts.front()), c1 = clearance(pts.back());
        if (c0 < 0.3f || c1 < 0.3f) return false; // a mouth that already lies on a kerb: nothing to judge by
        const float need = (std::min)(0.9f, 0.85f * (std::min)(c0, c1));
        float worst = 1e9f;
        V2 wp{};
        for (const auto& q : pts) {
            const float c = clearance(q);
            if (c < worst) {
                worst = c;
                wp = q;
            }
        }
        off_lack = need - worst;
        if (worst < need - 0.05f) {
            if (!prm.quiet && say) log::info("junction: car link near the kerb: clearance " + std::to_string(worst) + " at (" +
                      std::to_string(wp.x - C.x) + "," + std::to_string(wp.y - C.y) + ") ends " + std::to_string(c0) + " / " +
                      std::to_string(c1) + " start (" + std::to_string(pts.front().x - C.x) + "," +
                      std::to_string(pts.front().y - C.y) + ")");
            return true;
        }
        return false;
    };
    // A path on the road plate follows the plate's height. Each end's height depends on where it is only (the plate
    // there + the lanes' height over it; a lane mouth keeps the road's own), so pieces sharing an end always meet;
    // in between, the sag the two gradients allow is fitted to the plate. A straight ramp from mouth to mouth went
    // under the plate where it bulges, or floated over it (a junction on a hill).
    // the lanes' height over the plate: each lane mouth's own, blended by distance like the plate (exact on a mouth)
    struct MouthPt {
        V2 p;
        float off;
    };
    std::vector<MouthPt> mouth_pts;
    for (const auto& a : arms)
        for (const auto& ln : a.lanes)
            if (ln.typ == 0) {
                if (ln.src) {
                    const auto s = spline::evaluate_spline(*ln.src, ln.src_along, ln.src_lat, ln.src_h);
                    mouth_pts.push_back({V2{s.x, s.y}, s.z - z_road(V2{s.x, s.y})});
                } else {
                    mouth_pts.push_back({a.xy(ln.u), a.zat(ln.u, ln.h) - a.zsurf(ln.u)});
                }
            }
    auto lane_off_at = [&](V2 p) {
        float ws = 0.f, os = 0.f;
        for (const auto& m : mouth_pts) {
            const float d = vlen(p - m.p);
            const float w = 1.f / (d * d * d + 1e-6f);
            ws += w;
            os += w * m.off;
        }
        return ws > 0.f ? os / ws : 0.f;
    };
    auto end_z = [&](V2 p) { return z_road(p) + bump(p) + lane_off_at(p); };
    // a piece [s0, s0 + len] of a path, as a path of its own (same arc)
    auto cut_path = [](const JunctionPath& p, float s0, float len) {
        sco::ScoPath sp{};
        sp.x = p.x;
        sp.y = p.y;
        sp.z = p.z;
        sp.heading_deg = p.heading_deg;
        sp.radius = p.radius;
        sp.length = p.length;
        const auto mini = sco::sco_path_to_spline_inst(sp);
        const auto e = spline::evaluate_spline(mini, s0);
        JunctionPath q = p;
        q.x = e.x;
        q.y = e.y;
        q.z = e.z;
        q.length = len;
        float h = p.heading_deg + (p.radius != 0.f ? s0 / p.radius * 57.2957795f : 0.f);
        while (h >= 360.f) h -= 360.f;
        while (h < 0.f) h += 360.f;
        q.heading_deg = h;
        return q;
    };
    // a car piece's height fitted to the plate: z(s) = z0 + g0 s + D s^2 / (2L) with both ends on the plate,
    // the sag D by least squares over the inside; returns the worst miss
    auto fit_piece = [&](JunctionPath& p) {
        sco::ScoPath sp{};
        sp.x = p.x;
        sp.y = p.y;
        sp.z = p.z;
        sp.heading_deg = p.heading_deg;
        sp.radius = p.radius;
        sp.length = p.length;
        sp.grad_start = p.grad_start;
        sp.grad_end = p.grad_end;
        const auto e_orig = spline::evaluate_spline(sco::sco_path_to_spline_inst(sp), p.length);
        const float z0 = end_z({p.x, p.y});
        const float z1 = end_z({e_orig.x, e_orig.y});
        const float L = p.length;
        const float m = (z1 - z0) / L; // the mean gradient: g0 + g1 = 2 m
        sp.z = z0;
        sp.grad_start = sp.grad_end = m;
        const auto mini = sco::sco_path_to_spline_inst(sp);
        double num = 0.0, den = 1e-9;
        float tg[16], ez[16], bs[16];
        for (int i = 1; i < 16; ++i) {
            const float s = L * static_cast<float>(i) / 16.f;
            const auto e = spline::evaluate_spline(mini, s);
            tg[i] = end_z({e.x, e.y});
            ez[i] = e.z;
            // d z / d D at s (D splits as g0 = m - D/2, g1 = m + D/2): -s/2 + s^2/(2L)
            bs[i] = static_cast<float>(-0.5 * s + 0.5 * static_cast<double>(s) * s / L);
            num += static_cast<double>(bs[i]) * (tg[i] - ez[i]);
            den += static_cast<double>(bs[i]) * bs[i];
        }
        const float D = (std::clamp)(static_cast<float>(num / den), -0.4f, 0.4f);
        p.z = z0;
        p.grad_start = m - 0.5f * D;
        p.grad_end = m + 0.5f * D;
        float worst = 0.f;
        for (int i = 1; i < 16; ++i) worst = (std::max)(worst, std::fabs(ez[i] + bs[i] * D - tg[i]));
        return worst;
    };
    auto drape_paths = [&](std::vector<JunctionPath>& ps_in) {
        // car links in pieces of 3 m at most (same arc, cut): a piece's height is a parabola, a long one could not
        // follow a plate that bends between the roads; a piece that still misses the plate (a raised crossing's
        // ramp, a crowned avenue) halved again, down to 0.4 m
        std::vector<JunctionPath> ps;
        std::function<void(const JunctionPath&, int)> lay = [&](const JunctionPath& p, int depth) {
            JunctionPath q = p;
            const float miss = fit_piece(q);
            if (miss > 0.025f && q.length > 0.8f && depth < 4) {
                const float h = 0.5f * p.length;
                lay(cut_path(p, 0.f, h), depth + 1);
                lay(cut_path(p, h, h), depth + 1);
                return;
            }
            ps.push_back(q);
        };
        for (const auto& p : ps_in) {
            if (p.typ != 0 || !(p.length > 0.05f)) {
                ps.push_back(p); // (pedestrians: kerb / crossing heights of their own)
                continue;
            }
            const float piece = 3.f;
            const int nseg = p.length > piece ? static_cast<int>(std::ceil(p.length / piece)) : p.length > 1.f ? 2 : 1;
            for (int k = 0; k < nseg; ++k) {
                const float L = p.length / static_cast<float>(nseg);
                lay(nseg == 1 ? p : cut_path(p, L * static_cast<float>(k), L), 0);
            }
        }
        // The pieces one after another smooth in height too (on a hill a car felt every joint as a little step):
        // at each joint the gradient both pieces share is the mean of their slopes, the heights carried on piece by
        // piece, what is left over at the far end spread over the joints between. Not over a kink of the plate (a
        // raised crossing's ramp keeps its own pieces' fit).
        auto piece_end = [&](const JunctionPath& q) {
            sco::ScoPath sp{};
            sp.x = q.x;
            sp.y = q.y;
            sp.z = q.z;
            sp.heading_deg = q.heading_deg;
            sp.radius = q.radius;
            sp.length = q.length;
            sp.grad_start = q.grad_start;
            sp.grad_end = q.grad_end;
            const auto e = spline::evaluate_spline(sco::sco_path_to_spline_inst(sp), q.length);
            return V2{e.x, e.y};
        };
        // the grade a car meets on the road where a piece starts / ends on a mouth (along `dir`): the lane's own,
        // so the link goes on from the road without a kink
        auto mouth_grade = [&](V2 q, V2 dir, float& g) {
            // a lane of another spline of the road ending here: that spline's own grade
            for (const auto& A : arms)
                for (const auto& ln : A.lanes) {
                    if (!ln.src || ln.typ != 0) continue;
                    const auto e0 = spline::evaluate_spline(*ln.src, ln.src_along, ln.src_lat, ln.src_h);
                    if (std::hypot(q.x - e0.x, q.y - e0.y) > 0.1f) continue;
                    const bool st = ln.src_along < 0.5f * ln.src->length;
                    const float ds = (std::min)(0.2f, 0.25f * ln.src->length);
                    const float a1 = (std::clamp)(ln.src_along + (st ? ds : -ds), 0.f, ln.src->length);
                    const auto e1 = spline::evaluate_spline(*ln.src, a1, ln.src_lat, ln.src_h);
                    const float hl = std::hypot(e1.x - e0.x, e1.y - e0.y);
                    if (hl < 1e-4f) return false;
                    g = (std::clamp)((e1.z - e0.z) / hl * dot(dir, ln.src_d), -0.35f, 0.35f);
                    return true;
                }
            for (const auto& A : arms) {
                const float dd = dot(q - A.E, A.d), u = dot(q - A.E, A.r);
                if (std::fabs(dd) > 0.1f || u < A.side_l - 0.3f || u > A.side_r + 0.3f) continue;
                const float ds = (std::min)(0.2f, 0.25f * A.sp->length);
                const float a0 = A.along_at(u);
                const float a1 = (std::clamp)(a0 + (A.at_start ? ds : -ds), 0.f, A.sp->length);
                if (std::fabs(a1 - a0) < 1e-3f) return false;
                const auto e0 = spline::evaluate_spline(*A.sp, a0, u * A.k, A.surf_z(u));
                const auto e1 = spline::evaluate_spline(*A.sp, a1, u * A.k, A.surf_z(u));
                const float hl = std::hypot(e1.x - e0.x, e1.y - e0.y);
                if (hl < 1e-4f) return false;
                const float g_out = (e1.z - e0.z) / hl;
                g = (std::clamp)(g_out * dot(dir, A.d), -0.35f, 0.35f);
                return true;
            }
            return false;
        };
        auto piece_dir = [&](const JunctionPath& q, bool at_end) {
            float h = q.heading_deg;
            if (at_end && std::fabs(q.radius) > 1e-3f) h += q.length / q.radius * 57.2957795f;
            return dir_of(h * (kPi / 180.f));
        };
        std::size_t i0 = 0;
        while (i0 < ps.size()) {
            if (ps[i0].typ != 0) {
                ++i0;
                continue;
            }
            // a chain: car pieces each starting where the one before ends, no kink between them
            std::size_t i1 = i0 + 1;
            while (i1 < ps.size() && ps[i1].typ == 0) {
                const V2 e = piece_end(ps[i1 - 1]);
                if (std::fabs(e.x - ps[i1].x) > 0.02f || std::fabs(e.y - ps[i1].y) > 0.02f) break;
                const float ma = ps[i1 - 1].length > 0.01f ? 0.5f * (ps[i1 - 1].grad_start + ps[i1 - 1].grad_end) : 0.f;
                const float mb = 0.5f * (ps[i1].grad_start + ps[i1].grad_end);
                if (std::fabs(mb - ma) > 0.05f) break;
                ++i1;
            }
            const std::size_t m = i1 - i0;
            float g_in = 0.f, g_out = 0.f;
            const bool at_in = mouth_grade(V2{ps[i0].x, ps[i0].y}, piece_dir(ps[i0], false), g_in);
            const bool at_out = mouth_grade(piece_end(ps[i1 - 1]), piece_dir(ps[i1 - 1], true), g_out);
            if (m == 1 && (at_in || at_out)) {
                // (one piece alone: the end on a mouth takes the lane's grade, the other end what keeps its height)
                auto& q = ps[i0];
                const float mean = 0.5f * (q.grad_start + q.grad_end);
                if (at_in) {
                    q.grad_start = g_in;
                    q.grad_end = 2.f * mean - g_in;
                } else {
                    q.grad_end = g_out;
                    q.grad_start = 2.f * mean - g_out;
                }
            }
            if (m >= 2) {
                std::vector<float> zj(m + 1), Lk(m), mk(m), gj(m + 1);
                for (std::size_t k = 0; k < m; ++k) {
                    zj[k] = ps[i0 + k].z;
                    Lk[k] = (std::max)(ps[i0 + k].length, 0.01f);
                }
                {
                    const auto& last = ps[i1 - 1];
                    zj[m] = last.z + 0.5f * last.length * (last.grad_start + last.grad_end);
                }
                for (std::size_t k = 0; k < m; ++k) mk[k] = (zj[k + 1] - zj[k]) / Lk[k];
                gj[0] = at_in ? g_in : ps[i0].grad_start;
                gj[m] = at_out ? g_out : ps[i1 - 1].grad_end;
                for (std::size_t k = 1; k < m; ++k) gj[k] = (mk[k - 1] * Lk[k] + mk[k] * Lk[k - 1]) / (Lk[k - 1] + Lk[k]);
                // the heights the gradients give; the far end's miss spread over the inner joints
                float run = zj[0];
                for (std::size_t k = 0; k < m; ++k) run += 0.5f * Lk[k] * (gj[k] + gj[k + 1]);
                float Lsum = 0.f;
                for (std::size_t k = 0; k < m; ++k) Lsum += Lk[k];
                const float wsum = Lsum - 0.5f * (Lk[0] + Lk[m - 1]);
                const float dg = wsum > 0.05f ? (zj[m] - run) / wsum : 0.f;
                for (std::size_t k = 1; k < m; ++k) gj[k] += dg;
                // (kept only if it follows the plate as well as the pieces did: else the pieces as fitted)
                auto worst_of = [&](const JunctionPath& q) {
                    sco::ScoPath sp{};
                    sp.x = q.x;
                    sp.y = q.y;
                    sp.z = q.z;
                    sp.heading_deg = q.heading_deg;
                    sp.radius = q.radius;
                    sp.length = q.length;
                    sp.grad_start = q.grad_start;
                    sp.grad_end = q.grad_end;
                    const auto mini = sco::sco_path_to_spline_inst(sp);
                    float w = 0.f;
                    for (int i = 0; i <= 8; ++i) {
                        const auto e = spline::evaluate_spline(mini, q.length * static_cast<float>(i) / 8.f);
                        w = (std::max)(w, std::fabs(e.z - end_z({e.x, e.y})));
                    }
                    return w;
                };
                float before = 0.f;
                for (std::size_t k = 0; k < m; ++k) before = (std::max)(before, worst_of(ps[i0 + k]));
                std::vector<JunctionPath> keep(ps.begin() + static_cast<std::ptrdiff_t>(i0), ps.begin() + static_cast<std::ptrdiff_t>(i1));
                float z = zj[0];
                for (std::size_t k = 0; k < m; ++k) {
                    auto& q = ps[i0 + k];
                    q.z = z;
                    q.grad_start = gj[k];
                    q.grad_end = gj[k + 1];
                    z += 0.5f * Lk[k] * (gj[k] + gj[k + 1]);
                }
                float after = 0.f;
                for (std::size_t k = 0; k < m; ++k) after = (std::max)(after, worst_of(ps[i0 + k]));
                // (the lanes' grades at the mouths matter more than a centimetre over the plate)
                if (after > (std::max)(before + ((at_in || at_out) ? 0.02f : 0.f), 0.015f)) {
                    for (std::size_t k = 0; k < m; ++k) ps[i0 + k] = keep[k];
                    // (kept as fitted: at least the pieces on a mouth take the lane's grade)
                    if (at_in) {
                        auto& q = ps[i0];
                        const float mean = 0.5f * (q.grad_start + q.grad_end);
                        q.grad_start = g_in;
                        q.grad_end = 2.f * mean - g_in;
                    }
                    if (at_out) {
                        auto& q = ps[i1 - 1];
                        const float mean = 0.5f * (q.grad_start + q.grad_end);
                        q.grad_end = g_out;
                        q.grad_start = 2.f * mean - g_out;
                    }
                }
            }
            i0 = i1;
        }
        // The pieces of one arc put together again where one parabola keeps to their heights: every piece is a lane of
        // its own for the game (it plans, looks ahead and counts its traffic by them), 3 m ones cost it dearly.
        ps_in.clear();
        for (std::size_t i = 0; i < ps.size();) {
            JunctionPath q = ps[i];
            std::size_t next = i + 1;
            if ((q.typ == 0 || q.typ == 1) && q.length > 0.01f) {
                // (a walker's feet may be further off the line than a car's wheels: nobody sees 5 cm on a kerb)
                const float tol = q.typ == 1 ? 0.05f : 0.012f, gap = q.typ == 1 ? 0.03f : 0.004f, steep = q.typ == 1 ? 0.08f : 0.008f;
                const float z0 = q.z, g0 = q.grad_start;
                std::vector<std::pair<float, float>> joints; // (along, height)
                float L = q.length, z1 = q.z + 0.5f * q.length * (q.grad_start + q.grad_end);
                for (std::size_t j = i + 1; j < ps.size(); ++j) {
                    const auto& a = ps[j - 1];
                    const auto& b = ps[j];
                    if (b.typ != q.typ || b.direction != q.direction || std::fabs(b.radius - q.radius) > 1e-3f || std::fabs(b.width - q.width) > 1e-3f) break;
                    if (L + b.length > 60.f || std::fabs(b.z - z1) > gap) break;
                    const V2 e = piece_end(a);
                    if (std::fabs(e.x - b.x) > 0.01f || std::fabs(e.y - b.y) > 0.01f) break;
                    if (dot(piece_dir(a, true), piece_dir(b, false)) < 0.99999f) break;
                    joints.push_back({L, b.z});
                    L += b.length;
                    z1 = b.z + 0.5f * b.length * (b.grad_start + b.grad_end);
                    const float g1 = 2.f * (z1 - z0) / L - g0;
                    bool ok = std::fabs(g1 - b.grad_end) < steep;
                    for (const auto& [s, z] : joints) ok = ok && std::fabs(z0 + g0 * s + (g1 - g0) * s * s / (2.f * L) - z) < tol;
                    if (!ok) continue; // (a longer one may fit again)
                    q.length = L;
                    q.grad_end = g1;
                    next = j + 1;
                }
            }
            ps_in.push_back(q);
            i = next;
        }
    };
    // the lane options of the panel (width / AI vehicles) of a road's lane
    auto lane_opt = [&](const Arm* a, const LaneDesc* l) -> const JunctionLaneOpt* {
        if (!a || !l) return nullptr;
        for (const auto& o : prm.lane_opts)
            if (o.spline_id == a->sp->id && o.sli_path == l->sli) return &o;
        return nullptr;
    };
    auto arm_index = [&](const Arm* a) { return a ? static_cast<int>(a - arms.data()) : -1; };
    struct LinkTag {
        const Arm* fa = nullptr;
        const LaneDesc* fl = nullptr;
        const Arm* ta = nullptr;
        const LaneDesc* tl = nullptr;
        int move = -1;
        int ped_arm = -1;
        bool stop = false; // a pedestrian leg where walkers wait (over the road)
    };
    auto add_paths = [&](std::vector<JunctionPath> ps, int blinker, LinkTag tg = {}) {
        if (!ps.empty() && ps.front().typ == 0 && tg.fa && tg.fl && tg.ta && tg.tl && tg.fa != tg.ta) {
            // (two lanes meeting end to end on the map: they run on into each other, no link between them)
            float L = 0.f;
            for (const auto& q : ps) L += q.length;
            const V2 s0{ps.front().x, ps.front().y};
            if (L < 0.3f && vlen(s0 - lane_pose(*tg.fa, *tg.fl, true).p) < 0.35f && vlen(s0 - lane_pose(*tg.ta, *tg.tl, false).p) < 0.35f)
                return;
        }
        if (!ps.empty() && ps.front().typ == 0 && off_road(ps)) {
            ++res.off_road_paths;
            res.tight.push_back({arm_index(tg.fa), tg.fl ? tg.fl->sli : -1, arm_index(tg.ta), tg.tl ? tg.tl->sli : -1, off_lack});
            std::vector<V2> pts;
            for (const auto& p : ps) path_points(p, pts);
            JunctionWay w;
            w.half = 1.75f;
            w.loose = true;
            for (std::size_t k = 0; k < pts.size(); k += 2) w.x.push_back(pts[k].x), w.y.push_back(pts[k].y);
            if (pts.size() % 2 == 0) w.x.push_back(pts.back().x), w.y.push_back(pts.back().y);
            res.off_lines.push_back(std::move(w));
        }
        drape_paths(ps);
        // the width the panel gave the lanes it joins (the other end keeps its own)
        const JunctionLaneOpt* of = lane_opt(tg.fa, tg.fl);
        const JunctionLaneOpt* ot = lane_opt(tg.ta, tg.tl);
        const bool wf = of && of->width > 0.05f, wt = ot && ot->width > 0.05f;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            JunctionPath p = ps[i];
            p.x -= C.x;
            p.y -= C.y;
            p.z -= zc;
            p.blinker = blinker;
            if (wf || wt) p.width = 0.5f * ((wf ? of->width : p.width) + (wt ? ot->width : p.width));
            if (tg.fa && tg.fl) {
                p.from_spline = tg.fa->sp->id;
                p.from_sli = tg.fl->sli;
                const LaneDesc* rl = tg.fl->pocket_src >= 0 ? &tg.fa->lanes[static_cast<std::size_t>(tg.fl->pocket_src)] : tg.fl;
                p.src_from_spline = rl->src ? rl->src->id : tg.fa->sp->id;
                p.src_from_sli = rl->src ? rl->src_sli : rl->sli;
            }
            if (tg.ta && tg.tl) {
                p.to_spline = tg.ta->sp->id;
                p.to_sli = tg.tl->sli;
                p.src_to_spline = tg.tl->src ? tg.tl->src->id : tg.ta->sp->id;
                p.src_to_sli = tg.tl->src ? tg.tl->src_sli : tg.tl->sli;
            }
            p.from_arm = arm_index(tg.fa);
            p.move = tg.move;
            p.ped_arm = tg.ped_arm;
            p.first = p.typ == 0 ? (i == 0 && tg.fa != nullptr) : tg.stop;
            res.paths.push_back(p);
        }
    };
    auto turn_blinker = [](V2 t0, V2 t1) {
        const float dh = wrap_pi(heading_of(t1) - heading_of(t0)); // clockwise +
        if (dh > 0.52f) return 3;
        if (dh < -0.52f) return 2;
        return 0;
    };
    // lanes of an arm, kerb side first: incoming lanes have the kerb on -sigma, outgoing on +sigma
    auto lanes_of = [&](const Arm& a, bool incoming, int typ_ped) {
        std::vector<const LaneDesc*> v;
        for (const auto& ln : a.lanes) {
            const bool ped = ln.typ == 1;
            if ((typ_ped != 0) != ped) continue;
            if (ln.typ >= 2) continue; // trains / trams: not joined here
            if (!ped && ln.bus && a.mixed_bus) continue; // (an avenue's bus lanes: joined apart, straight on)
            if (ln.closed) continue;                     // (its space taken by an extra lane in)
            if (incoming ? ln.in : ln.out) v.push_back(&ln);
        }
        std::sort(v.begin(), v.end(), [&](const LaneDesc* x, const LaneDesc* y) {
            return incoming ? (-sigma * x->u > -sigma * y->u) : (sigma * x->u > sigma * y->u);
        });
        return v;
    };
    // an avenue's bus lanes (kerb side first, as lanes_of)
    auto bus_lanes_of = [&](const Arm& a, bool incoming) {
        std::vector<const LaneDesc*> v;
        if (!a.mixed_bus) return v;
        for (const auto& ln : a.lanes)
            if (ln.typ == 0 && ln.bus && !ln.closed && (incoming ? ln.in : ln.out)) v.push_back(&ln);
        std::sort(v.begin(), v.end(), [&](const LaneDesc* x, const LaneDesc* y) {
            return incoming ? (-sigma * x->u > -sigma * y->u) : (sigma * x->u > sigma * y->u);
        });
        return v;
    };
    // where a bus lane goes on: the bus lanes out of the road ahead, else its inner lane (the one by the middle)
    auto bus_targets = [&](const Arm& b) {
        auto v = bus_lanes_of(b, false);
        if (!v.empty()) return v;
        const auto o = lanes_of(b, false, 0);
        if (!o.empty()) v.push_back(o.back());
        return v;
    };
    // which road a rule belongs to (by spline id), the moves each lane got (shown in the panel)
    std::vector<std::vector<std::uint8_t>> arm_moves(static_cast<std::size_t>(n));
    std::vector<std::uint8_t> arm_possible(static_cast<std::size_t>(n), 0);
    std::vector<std::vector<JunctionArmInfo::Link>> arm_links(static_cast<std::size_t>(n));
    std::vector<std::vector<int>> arm_in_sli(static_cast<std::size_t>(n));
    auto rule_of = [&](const Arm& a) -> const JunctionLaneRule* {
        for (const auto& r : prm.lane_rules)
            if (r.spline_id == a.sp->id) return &r;
        return nullptr;
    };
    // a turn round a kerb corner: straight along the lane, an arc concentric with the kerb, straight out
    // (a biarc between the mouths hugged the corner tighter than the kerb and ran over the sidewalk)
    auto kerb_turn = [&](const Pose& a, const Arm& A, const Pose& b, const Arm& B, int ia, int ib)
        -> std::vector<JunctionPath> {
        int ci = -1;
        bool rev = false;
        if (ib == (ia + 1) % n) ci = ia;                    // A's left edge -> B's right edge
        else if (ia == (ib + 1) % n) { ci = ib; rev = true; } // walked the other way
        if (ci < 0 || !kerbs[static_cast<std::size_t>(ci)].fillet) return {};
        const float Rk = kerbs[static_cast<std::size_t>(ci)].radius;
        const float oA = std::fabs(dot(a.p - A.E, A.r) - (rev ? A.road_r : A.road_l));
        const float oB = std::fabs(dot(b.p - B.E, B.r) - (rev ? B.road_l : B.road_r));
        const float R = Rk + 0.5f * (oA + oB);
        Corner c = rev ? corner_fillet(b.p, B.d, a.p, A.d, R) : corner_fillet(a.p, A.d, b.p, B.d, R);
        if (!c.fillet || c.c.size() < 2) return {};
        std::vector<V2> pts{c.a.front(), c.a.back(), c.c.back(), c.b.back()}; // Pa, Ta, Tb, Pb
        if (rev) std::reverse(pts.begin(), pts.end());
        const float l1 = vlen(pts[1] - pts[0]), l3 = vlen(pts[3] - pts[2]);
        JunctionPath arc{};
        arc_path(pts[1], a.t, pts[2], arc);
        const float L = l1 + arc.length + l3;
        const float g = (b.z - a.z) / (std::max)(L, 0.01f);
        std::vector<JunctionPath> out;
        JunctionPath base{};
        base.typ = 0;
        base.width = 3.f;
        base.grad_start = base.grad_end = g;
        float zacc = a.z;
        auto put = [&](JunctionPath p, float len) {
            p.typ = base.typ;
            p.grad_start = p.grad_end = g;
            p.z = zacc;
            zacc += g * len;
            if (len > 0.02f) out.push_back(p);
        };
        if (l1 > 0.02f) {
            JunctionPath p = base;
            arc_path(pts[0], unit(pts[1] - pts[0]), pts[1], p);
            put(p, l1);
        }
        put(arc, arc.length);
        if (l3 > 0.02f) {
            JunctionPath p = base;
            arc_path(pts[2], unit(pts[3] - pts[2]), pts[3], p);
            put(p, l3);
        }
        return out;
    };
    // a biarc with a straight lead at either end (la at a, lb at b): a vehicle stays in its lane a little way
    // past / before a mouth instead of cutting over the lanes of the other direction right there
    auto lead_biarc = [&](const Pose& a, const Pose& b, float la, float lb, int typ, float w) {
        const float d = vlen(b.p - a.p);
        la = (std::min)(la, 0.3f * d);
        lb = (std::min)(lb, 0.3f * d);
        if (la < 0.3f) la = 0.f;
        if (lb < 0.3f) lb = 0.f;
        const float gz = (b.z - a.z) / (std::max)(d, 0.01f);
        const Pose a2{a.p + a.t * la, a.t, a.z + gz * la};
        const Pose b2{b.p - b.t * lb, b.t, b.z - gz * lb};
        std::vector<JunctionPath> out;
        if (la > 0.f) {
            JunctionPath s0{};
            arc_path(a.p, a.t, a2.p, s0);
            s0.z = a.z;
            s0.grad_start = s0.grad_end = gz;
            s0.typ = typ;
            s0.width = w;
            out.push_back(s0);
        }
        auto mid = biarc(a2, b2, typ, w, 0);
        out.insert(out.end(), mid.begin(), mid.end());
        if (lb > 0.f) {
            JunctionPath s1{};
            arc_path(b2.p, b.t, b.p, s1);
            s1.z = b2.z;
            s1.grad_start = s1.grad_end = gz;
            s1.typ = typ;
            s1.width = w;
            out.push_back(s1);
        }
        return out;
    };
    // A turn the way a driver takes it: straight on in its own lane, one curve of a moderate radius once level
    // with the road it turns into, straight into its lane there - not a curve from mouth to mouth swept over the
    // whole plate (that leaves no room between the ways for islands, and every turn over every other).
    float fillet_lead = 2.5f; // (in its own lane at least this far past the mouth / before the other one)
    std::function<std::vector<JunctionPath>(const Pose&, const Pose&, float, int, float)> lane_fillet;
    lane_fillet = [&](const Pose& a, const Pose& b, float Rmax, int typ, float w) -> std::vector<JunctionPath> {
        const float cr = cross(a.t, b.t);
        if (std::fabs(cr) < 0.25f || dot(a.t, b.t) < -0.85f) return {};
        const V2 D = b.p - a.p;
        const float sa = cross(D, b.t) / cr;  // the in lane's line meets the out lane's at a.p + a.t * sa
        const float rb = -cross(D, a.t) / cr; // ... that is b.p - b.t * rb
        if (sa < 0.5f || rb < 0.5f) return {};
        const float th = std::atan2(std::fabs(cr), dot(a.t, b.t));
        if (th > 2.f) return {}; // (sharper than ~115 degrees: back near the mouths, over the other way's lanes)
        const float tn = std::tan(0.5f * th);
        if (tn < 1e-3f) return {};
        const float R = (std::min)(Rmax, 0.95f * ((std::min)(sa, rb) - fillet_lead) / tn);
        if (R < 4.f) return {};
        const float T = R * tn;
        const V2 X = a.p + a.t * sa;
        const V2 Ta = X - a.t * T, Tb = X + b.t * T;
        JunctionPath arc{};
        arc_path(Ta, a.t, Tb, arc);
        const float l1 = sa - T, l3 = rb - T;
        const float L = l1 + arc.length + l3;
        const float g = (b.z - a.z) / (std::max)(L, 0.01f);
        std::vector<JunctionPath> out;
        float zacc = a.z;
        auto put = [&](JunctionPath p, float len) {
            p.typ = typ;
            p.width = w;
            p.grad_start = p.grad_end = g;
            p.z = zacc;
            zacc += g * len;
            if (len > 0.02f) out.push_back(p);
        };
        if (l1 > 0.02f) {
            JunctionPath p{};
            arc_path(a.p, a.t, Ta, p);
            put(p, l1);
        }
        put(arc, arc.length);
        if (l3 > 0.02f) {
            JunctionPath p{};
            arc_path(Tb, b.t, b.p, p);
            put(p, l3);
        }
        // (clear of the kerbs: a wide turn in a small junction cut over the corner's sidewalk - a tighter one)
        {
            std::vector<V2> pts;
            for (const auto& q : out) path_points(q, pts);
            float worst = 1e9f;
            for (std::size_t k = 1; k + 1 < pts.size(); ++k) worst = (std::min)(worst, clearance(pts[k]));
            const float need = (std::min)(0.5f * w + 0.3f, 0.9f * (std::min)(clearance(a.p), clearance(b.p)));
            if (worst < need) return R > 5.f ? lane_fillet(a, b, 0.75f * R, typ, w) : std::vector<JunctionPath>{};
        }
        return out;
    };
    constexpr float kTurnR = 12.f; // (a city turn: about 20 km/h)
    // The way through the streets from one of them to another. Where the map has none - a turn only a line drives, out of a
    // busway into the avenue beside it - out along one of the first street's ways and over to one of those into the second,
    // where that is short, nearly straight on and on the asphalt. (Drawn straight from a mouth 60 m away it left a street that bends.)
    std::map<std::pair<std::int32_t, std::int32_t>, JunctionRoute> made_ways;
    bool make_way = false; // (only for one that leaves the asphalt: next to each other they need no such round)
    const auto way_of = [&](std::int32_t from, std::int32_t to) -> const JunctionRoute* {
        const JunctionRoute* known = nullptr;
        for (const auto& r : prm.routes)
            if (r.from_spline == from && r.to_spline == to) known = &r;
        if (known || !make_way) return known;
        const auto had = made_ways.find(std::make_pair(from, to));
        if (had != made_ways.end()) return had->second.x.empty() ? nullptr : &had->second;
        JunctionRoute& w = made_ways[std::make_pair(from, to)];
        const auto pt = [](const JunctionRoute& r, std::size_t i) { return V2{r.x[i], r.y[i]}; };
        const auto angle = [](V2 a, V2 b) { return std::atan2(std::fabs(cross(a, b)), dot(a, b)); };
        const JunctionRoute *A = nullptr, *B = nullptr;
        std::size_t ka = 0, kb = 0;
        float best = 1e9f;
        for (const auto& ra : prm.routes) {
            if (ra.from_spline != from || ra.x.size() < 2 || ra.half.size() + 1 < ra.x.size() || ra.oneway.size() + 1 < ra.x.size()) continue;
            for (const auto& rb : prm.routes) {
                if (rb.to_spline != to || rb.x.size() < 2 || rb.half.size() + 1 < rb.x.size() || rb.oneway.size() + 1 < rb.x.size()) continue;
                float whole = 0.f, out = 0.f;
                for (std::size_t j = 1; j < rb.x.size(); ++j) whole += vlen(pt(rb, j) - pt(rb, j - 1));
                for (std::size_t i = 0; i < ra.x.size(); ++i) {
                    if (i) out += vlen(pt(ra, i) - pt(ra, i - 1));
                    const V2 on = i ? pt(ra, i) - pt(ra, i - 1) : pt(ra, 1) - pt(ra, 0);
                    float in = whole;
                    for (std::size_t j = 0; j < rb.x.size(); ++j) {
                        if (j) in -= vlen(pt(rb, j) - pt(rb, j - 1));
                        const V2 d = pt(rb, j) - pt(ra, i);
                        const float gap = vlen(d);
                        float cost = out + in + 2.f * gap;
                        if (cost >= best) continue;
                        if (gap > 0.5f) cost += 12.f * (angle(on, d) + angle(d, j + 1 < rb.x.size() ? pt(rb, j + 1) - pt(rb, j) : pt(rb, j) - pt(rb, j - 1)));
                        if (cost >= best) continue;
                        if (gap > 1.f) {
                            float room = 1e9f;
                            const int m = static_cast<int>(gap) + 1;
                            for (int q = 0; q <= m; ++q) room = (std::min)(room, clearance(pt(ra, i) + d * (static_cast<float>(q) / static_cast<float>(m))));
                            cost += 20.f * (std::max)(0.f, 1.8f - room);
                        }
                        if (cost < best) best = cost, A = &ra, B = &rb, ka = i, kb = j;
                    }
                }
            }
        }
        if (!A || !B) return nullptr;
        w.from_spline = from, w.to_spline = to;
        for (std::size_t i = 0; i <= ka; ++i) {
            w.x.push_back(A->x[i]), w.y.push_back(A->y[i]);
            if (i < ka) w.half.push_back(A->half[i]), w.oneway.push_back(A->oneway[i]);
        }
        w.half.push_back((std::min)(A->half[ka ? ka - 1 : 0], B->half[(std::min)(kb, B->x.size() - 2)])), w.oneway.push_back(0); // (across)
        for (std::size_t j = kb; j < B->x.size(); ++j) {
            w.x.push_back(B->x[j]), w.y.push_back(B->y[j]);
            if (j + 1 < B->x.size()) w.half.push_back(B->half[j]), w.oneway.push_back(B->oneway[j]);
        }
        return &w;
    };
    // The way through the streets inside the crossing (JunctionParams::routes): along each one on its own side, a round
    // bend from one into the next - how a car crosses an avenue's median through its opening, or goes round a square.
    auto along_streets = [&](const Arm& A, const Pose& a, const LaneDesc& la, const Arm& B, const Pose& b, const LaneDesc& lb, int typ,
                             float w) -> std::vector<JunctionPath> {
        const std::int32_t ida = la.src ? la.src->id : A.sp->id, idb = lb.src ? lb.src->id : B.sp->id;
        const JunctionRoute* rt = way_of(ida, idb);
        if (!rt || rt->x.size() < 3) return {};
        struct Ln {
            V2 p, d;
            float len;
        };
        std::vector<Ln> ls{{a.p, a.t, 0.f}};
        const float oa = -(la.u - 0.5f * (A.road_l + A.road_r)) / (std::max)(1.f, 0.5f * (A.road_r - A.road_l));
        const float ob = (lb.u - 0.5f * (B.road_l + B.road_r)) / (std::max)(1.f, 0.5f * (B.road_r - B.road_l));
        const std::size_t m = rt->x.size();
        for (std::size_t i = 0; i + 1 < m;) {
            // (a stretch: the points that go on nearly straight)
            const V2 p0{rt->x[i], rt->y[i]};
            std::size_t j = i + 1;
            while (j + 1 < m && rt->half[j] == rt->half[i] && rt->oneway[j] == rt->oneway[i] &&
                   dot(unit(V2{rt->x[j], rt->y[j]} - p0), unit(V2{rt->x[j + 1], rt->y[j + 1]} - V2{rt->x[j], rt->y[j]})) > 0.985f)
                ++j;
            const V2 p1{rt->x[j], rt->y[j]};
            const float l = vlen(p1 - p0), h = rt->half[i];
            const V2 d = unit(p1 - p0);
            const float t = static_cast<float>(i) / static_cast<float>(m);
            const float off = rt->oneway[i] ? (oa + (ob - oa) * t) * h : sigma * (std::clamp)(0.5f * h, (std::min)(1.6f, 0.5f * h), 3.5f);
            i = j;
            if (l < 2.f) continue;
            ls.push_back({p0 + right_of(d) * off, d, l});
        }
        ls.push_back({b.p, b.t, 0.f});
        // the stretches that are the two lanes themselves, or run on into the one before
        for (std::size_t k = 1; k + 1 < ls.size();) {
            const bool as_a = dot(ls[k].d, a.t) > 0.97f && std::fabs(cross(a.t, ls[k].p - a.p)) < 2.5f;
            const bool as_b = dot(ls[k].d, b.t) > 0.97f && std::fabs(cross(b.t, ls[k].p - b.p)) < 2.5f;
            if (as_a || as_b || std::fabs(cross(ls[k - 1].d, ls[k].d)) < 0.17f) ls.erase(ls.begin() + static_cast<std::ptrdiff_t>(k));
            else ++k;
        }
        std::vector<V2> v;
        while (true) {
            if (ls.size() < 3) return {}; // (nothing inside to follow)
            v.assign(1, a.p);
            bool ok = true;
            for (std::size_t k = 0; k + 1 < ls.size() && ok; ++k) {
                const float cr = cross(ls[k].d, ls[k + 1].d);
                if (std::fabs(cr) < 0.1f) {
                    ok = false;
                    break;
                }
                const V2 X = ls[k].p + ls[k].d * (cross(ls[k + 1].p - ls[k].p, ls[k + 1].d) / cr);
                ok = dot(X - v.back(), ls[k].d) > 0.4f;
                v.push_back(X);
            }
            ok = ok && dot(b.p - v.back(), b.t) > 0.4f;
            if (ok) break;
            std::size_t s = 1;
            for (std::size_t k = 1; k + 1 < ls.size(); ++k)
                if (ls[k].len < ls[s].len) s = k;
            ls.erase(ls.begin() + static_cast<std::ptrdiff_t>(s));
        }
        v.push_back(b.p);
        std::vector<float> R(v.size(), 0.f), T(v.size(), 0.f);
        for (std::size_t k = 1; k + 1 < v.size(); ++k) {
            const V2 d0 = unit(v[k] - v[k - 1]), d1 = unit(v[k + 1] - v[k]);
            const float tn = std::tan(0.5f * std::atan2(std::fabs(cross(d0, d1)), dot(d0, d1)));
            const float r0 = vlen(v[k] - v[k - 1]) * (k == 1 ? 0.95f : 0.5f), r1 = vlen(v[k + 1] - v[k]) * (k + 2 == v.size() ? 0.95f : 0.5f);
            if (tn < 1e-3f) continue;
            R[k] = (std::min)(kTurnR, (std::min)(r0, r1) / tn);
            if (R[k] < 2.5f) return {};
            T[k] = R[k] * tn;
        }
        std::vector<JunctionPath> out;
        V2 at = a.p;
        for (std::size_t k = 1; k < v.size(); ++k) {
            const V2 d0 = unit(v[k] - v[k - 1]);
            const V2 e = v[k] - d0 * T[k];
            if (vlen(e - at) > 0.05f) {
                JunctionPath p{};
                arc_path(at, d0, e, p);
                out.push_back(p);
            }
            at = e;
            if (k + 1 < v.size() && T[k] > 0.f) {
                const V2 q = v[k] + unit(v[k + 1] - v[k]) * T[k];
                JunctionPath p{};
                arc_path(e, d0, q, p);
                out.push_back(p);
                at = q;
            }
        }
        float L = 0.f, acc = 0.f;
        for (const auto& p : out) L += p.length;
        const float g = (b.z - a.z) / (std::max)(L, 0.01f);
        for (auto& p : out) {
            p.typ = typ;
            p.width = w;
            p.z = a.z + g * acc;
            p.grad_start = p.grad_end = g;
            acc += p.length;
        }
        return out;
    };
    // The same way kept all along it: beside the streets' middle line, from the one lane's place across to the other's, a place
    // every so many metres - for a street that bends inside a long crossing, where the lane's own line, drawn on straight from
    // a mouth 60 m away, left the asphalt. The middle line is the mean of as many metres of it, so its corners are that wide
    // whatever short pieces the map draws them with.
    auto beside_streets = [&](const Arm& A, const Pose& a, const LaneDesc& la, const Arm& B, const Pose& b, const LaneDesc& lb,
                              float every) -> std::vector<Pose> {
        const std::int32_t ida = la.src ? la.src->id : A.sp->id, idb = lb.src ? lb.src->id : B.sp->id;
        const JunctionRoute* rt = way_of(ida, idb);
        if (!rt) return {};
        std::vector<V2> c;
        for (std::size_t i = 0; i < rt->x.size(); ++i)
            if (const V2 q{rt->x[i], rt->y[i]}; c.empty() || vlen(q - c.back()) > 0.05f) c.push_back(q);
        if (c.size() < 3) return {};
        std::vector<float> acc(c.size(), 0.f);
        for (std::size_t k = 1; k < c.size(); ++k) acc[k] = acc[k - 1] + vlen(c[k] - c[k - 1]);
        const float L = acc.back();
        const auto at = [&](float s) -> V2 {
            if (s <= 0.f) return c.front() + a.t * s;
            if (s >= L) return c.back() + b.t * (s - L);
            std::size_t k = 1;
            while (k + 1 < c.size() && acc[k] < s) ++k;
            return c[k - 1] + (c[k] - c[k - 1]) * ((s - acc[k - 1]) / (std::max)(acc[k] - acc[k - 1], 1e-4f));
        };
        const float oa = dot(a.p - c.front(), right_of(a.t)), ob = dot(b.p - c.back(), right_of(b.t));
        const int pieces = (std::max)(1, static_cast<int>(std::lround(L / every)));
        std::vector<Pose> ps{a};
        for (int i = 1; i < pieces; ++i) {
            const float f = static_cast<float>(i) / static_cast<float>(pieces);
            V2 q{0.f, 0.f};
            for (int j = 0; j < 9; ++j) q = q + at(L * f + every * (static_cast<float>(j) / 8.f - 0.5f)) * (1.f / 9.f);
            const V2 t = unit(at(L * f + 0.5f * every) - at(L * f - 0.5f * every));
            ps.push_back({q + right_of(t) * (oa + (ob - oa) * f), t, a.z + (b.z - a.z) * f});
        }
        ps.push_back(b);
        return ps;
    };
    // (those places joined; empty: it would turn back on itself)
    const auto chain_of = [](const std::vector<Pose>& ps, int typ, float w) {
        std::vector<JunctionPath> out;
        for (std::size_t k = 1; k < ps.size(); ++k) {
            const auto seg = biarc(ps[k - 1], ps[k], typ, w, 0);
            float l = 0.f;
            for (const auto& q : seg) l += q.length;
            if (l > 1.6f * vlen(ps[k].p - ps[k - 1].p) + 1.f) return std::vector<JunctionPath>{};
            out.insert(out.end(), seg.begin(), seg.end());
        }
        return out;
    };
    // (a hand's breadth of arc that turns hardly at all is no bend; one that turns on the spot is the worst there is)
    const auto is_bend = [](const JunctionPath& q) { return std::fabs(q.radius) > 1e-4f && (q.length > 0.8f || q.length > 0.2f * std::fabs(q.radius)); };
    // a way's tightest bend (under 5 m: none a bus makes)
    const auto bend_of = [&](const std::vector<JunctionPath>& ps) {
        float r = 1e9f;
        for (const auto& q : ps)
            if (is_bend(q)) r = (std::min)(r, std::fabs(q.radius));
        return r;
    };
    // (the same, close to the middle line as it is drawn, its corners hardly rounded: round the tip of an island a wider bend is over it)
    auto close_streets = [&](const Arm& A, const Pose& a, const LaneDesc& la, const Arm& B, const Pose& b, const LaneDesc& lb, int typ,
                             float w) -> std::vector<JunctionPath> {
        const std::int32_t ida = la.src ? la.src->id : A.sp->id, idb = lb.src ? lb.src->id : B.sp->id;
        const JunctionRoute* rt = way_of(ida, idb);
        if (!rt) return {};
        std::vector<V2> v;
        for (std::size_t i = 0; i < rt->x.size(); ++i)
            if (const V2 q{rt->x[i], rt->y[i]}; v.empty() || vlen(q - v.back()) > 0.3f) v.push_back(q);
        if (v.size() < 3) return {};
        // (its corners round)
        std::vector<V2> c{v.front()};
        for (std::size_t k = 1; k + 1 < v.size(); ++k) {
            const float l0 = vlen(v[k] - v[k - 1]), l1 = vlen(v[k + 1] - v[k]);
            const V2 d0 = (v[k] - v[k - 1]) * (1.f / l0), d1 = (v[k + 1] - v[k]) * (1.f / l1);
            const float th = std::atan2(std::fabs(cross(d0, d1)), dot(d0, d1));
            if (th < 0.12f) {
                c.push_back(v[k]);
                continue;
            }
            const float T = (std::min)(0.48f * (std::min)(l0, l1), th < 2.6f ? kTurnR * std::tan(0.5f * th) : 1e9f);
            for (int j = 0; j <= 6; ++j)
                if (const V2 q = bezier(v[k] - d0 * T, v[k], v[k] + d1 * T, static_cast<float>(j) / 6.f); vlen(q - c.back()) > 0.05f) c.push_back(q);
        }
        if (vlen(v.back() - c.back()) > 0.05f) c.push_back(v.back());
        if (c.size() < 3) return {};
        std::vector<float> acc(c.size(), 0.f);
        for (std::size_t k = 1; k < c.size(); ++k) acc[k] = acc[k - 1] + vlen(c[k] - c[k - 1]);
        const float L = acc.back();
        const auto at = [&](float s) {
            s = (std::clamp)(s, 0.f, L);
            std::size_t k = 1;
            while (k + 1 < c.size() && acc[k] < s) ++k;
            return c[k - 1] + (c[k] - c[k - 1]) * ((s - acc[k - 1]) / (std::max)(acc[k] - acc[k - 1], 1e-4f));
        };
        const float oa = dot(a.p - c.front(), right_of(a.t)), ob = dot(b.p - c.back(), right_of(b.t));
        std::vector<Pose> ps{a};
        float last = 0.f;
        for (float s = 1.f; s < L - 3.f; s += 1.f) {
            const V2 t = unit(at(s + 1.f) - at(s - 1.f));
            if (s - last < 8.f && dot(t, ps.back().t) > 0.9f) continue;
            ps.push_back({at(s) + right_of(t) * (oa + (ob - oa) * (s / L)), t, a.z + (b.z - a.z) * (s / L)});
            last = s;
        }
        if (ps.size() > 1 && L - last < 2.f) ps.pop_back();
        ps.push_back(b);
        std::vector<JunctionPath> out;
        for (std::size_t k = 1; k < ps.size(); ++k) {
            const auto seg = biarc(ps[k - 1], ps[k], typ, w, 0);
            float l = 0.f;
            for (const auto& q : seg) l += q.length;
            if (l > 1.6f * vlen(ps[k].p - ps[k - 1].p) + 1.f) return {}; // (it would turn back on itself)
            out.insert(out.end(), seg.begin(), seg.end());
        }
        return out;
    };
    std::vector<std::pair<int, int>> slip_pairs; // (road in, road its kerb lane turns to on its own)
    if (!circ) {
        // each road's links to each other road: worked out for all of them first (so the lanes out nobody reached
        // can be shared out below), then laid
        struct LinkPlan {
            int ia, b, cat;
            std::vector<std::pair<int, int>> pairs; // (lane in, lane out), kerb side first
            std::vector<bool> picked;
            std::vector<std::pair<int, int>> extra; // (the links added so every lane out is used)
            bool bus = false;                       // an avenue's bus lanes: their lanes from bus_lanes_of / bus_targets
        };
        std::vector<LinkPlan> plans;
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_of(A, true, 0);
            if (ins.empty()) continue;
            const V2 approach = A.d * -1.f;
            const V2 kerb_side = A.r * -sigma;
            struct Mv {
                int b;
                int cat; // 0 straight, 1 kerb-side turn, 2 across
                float psi;
            };
            static constexpr std::uint8_t kBit[3] = {kMoveStraight, kMoveKerb, kMoveAcross};
            std::vector<Mv> mv;
            std::uint8_t possible = 0;
            float psi_kerb = 9.f, psi_across = 9.f;
            for (int ib = 0; ib < n; ++ib) {
                if (ib == ia) continue; // never back into its own arm
                const Arm& B = arms[static_cast<std::size_t>(ib)];
                // (nor into its own avenue's other carriageway: a U-turn - but where one is asked for: a bus that turns
                // round at its terminal's loop lost its way there, and its trip was cut)
                if (twin(ia, ib) && std::none_of(prm.link_picks.begin(), prm.link_picks.end(), [&](const JunctionLinkPick& q) {
                        return q.from_spline == A.sp->id && q.to_spline == B.sp->id && !q.to_sli.empty();
                    })) continue;
                if (lanes_of(B, false, 0).empty()) continue;
                const float psi = std::atan2(cross(approach, B.d), dot(approach, B.d));
                int cat = 0;
                if (mains_on && is_main[static_cast<std::size_t>(ia)] && is_main[static_cast<std::size_t>(ib)])
                    cat = 0; // (the main road goes straight on, bend or not)
                else if (mains_on && is_main[static_cast<std::size_t>(ia)])
                    cat = dot(B.d, kerb_side) > 0.f ? 1 : 2; // (off the main road: a turn, however slight)
                else if (std::fabs(psi) > 0.6f)
                    cat = dot(B.d, kerb_side) > 0.f ? 1 : 2;
                possible |= kBit[cat];
                if (cat == 1) psi_kerb = (std::min)(psi_kerb, std::fabs(psi));
                if (cat == 2) psi_across = (std::min)(psi_across, std::fabs(psi));
                mv.push_back({ib, cat, psi});
            }
            const bool has_straight = (possible & kMoveStraight) != 0;
            const int nin = static_cast<int>(ins.size());
            // automatic: the kerb lane turns to the kerb side, the lane next to the oncoming traffic turns
            // across, the lanes between only go straight (or, with no straight on, the gentler turn)
            std::vector<std::uint8_t> moves(static_cast<std::size_t>(nin), 0);
            const JunctionLaneRule* rule = rule_of(A);
            // a wide road (an avenue, many lanes in): its lanes shared out in order among the ways on - kerb side,
            // straight, across - each as many as the lanes it leads to; all but the outer two only going straight
            // squeezed eight lanes into the one lane of a side street
            std::vector<std::uint8_t> share(static_cast<std::size_t>(nin), 0);
            if (nin >= 4) {
                const int order[3] = {1, 0, 2};
                float want[3] = {0.f, 0.f, 0.f}, tot = 0.f;
                for (const auto& m : mv) {
                    const float k = static_cast<float>(lanes_of(arms[static_cast<std::size_t>(m.b)], false, 0).size());
                    want[m.cat] += k;
                }
                for (float w : want) tot += w;
                if (tot > 0.f) {
                    int li = 0;
                    float acc = 0.f;
                    for (int oi = 0; oi < 3; ++oi) {
                        const int c = order[oi];
                        if (want[c] <= 0.f) continue;
                        acc += want[c];
                        int upto = static_cast<int>(std::lround(acc / tot * static_cast<float>(nin)));
                        upto = (std::clamp)(upto, li + 1, nin);
                        for (; li < upto; ++li) share[static_cast<std::size_t>(li)] = kBit[c];
                    }
                    for (; li < nin; ++li) share[static_cast<std::size_t>(li)] = share[static_cast<std::size_t>(li - 1)];
                }
            }
            // slip lanes: the kerb lane only turns to the kerb side (and the others never do), so it runs apart
            // from the rest - nobody turning waits behind the traffic going on, and the room between the turn and
            // the rest is left for an island
            const bool slip = prm.slip_lanes && nin >= 2 && (possible & kMoveKerb) && (possible & ~kMoveKerb);
            if (slip)
                for (const auto& m : mv)
                    if (m.cat == 1) slip_pairs.push_back({ia, m.b});
            for (int li = 0; li < nin; ++li) {
                std::uint8_t m = 0;
                if (slip) {
                    m = li == 0 ? kMoveKerb : static_cast<std::uint8_t>(possible & ~kMoveKerb);
                    if (li > 0 && li < nin - 1 && has_straight) m = kMoveStraight;
                    else if (li > 0 && nin > 2 && li == nin - 1) m = static_cast<std::uint8_t>(m & (kMoveAcross | (has_straight ? kMoveStraight : 0)));
                }
                else if (share[static_cast<std::size_t>(li)]) m = share[static_cast<std::size_t>(li)];
                else if (nin == 1) m = possible;
                else if (li == 0) m = kMoveKerb | (has_straight ? kMoveStraight : 0);
                else if (li == nin - 1) m = kMoveAcross | (has_straight ? kMoveStraight : 0);
                else if (has_straight) m = kMoveStraight;
                else m = psi_kerb <= psi_across ? kMoveKerb : kMoveAcross;
                m &= possible;
                if (!m) m = possible;
                {
                    const LaneDesc& lnd = *ins[static_cast<std::size_t>(li)];
                    bool src_of_pocket = false;
                    for (const auto& q : A.lanes)
                        src_of_pocket |= q.pocket_src >= 0 && &A.lanes[static_cast<std::size_t>(q.pocket_src)] == &lnd;
                    if (lnd.pocket_src >= 0) {
                        const bool busx = A.lanes[static_cast<std::size_t>(lnd.pocket_src)].bus;
                        const std::uint8_t want = busx ? static_cast<std::uint8_t>(kMoveKerb | kMoveAcross) : kMoveAcross;
                        m = (possible & want) ? static_cast<std::uint8_t>(possible & want) : static_cast<std::uint8_t>(possible & ~kMoveStraight);
                        if (!m) m = possible;
                    } else if (src_of_pocket && (m & ~kMoveAcross)) {
                        m = static_cast<std::uint8_t>(m & ~kMoveAcross);
                    }
                }
                const bool exit_lane = ins[static_cast<std::size_t>(li)]->pocket_src >= 0;
                if (A.bus_inner && prm.bus_no_across && !exit_lane && (m & ~kMoveAcross)) m = static_cast<std::uint8_t>(m & ~kMoveAcross);
                else if (A.bus_inner && prm.bus_no_across && !exit_lane && (possible & ~kMoveAcross)) m = static_cast<std::uint8_t>(possible & ~kMoveAcross);
                if (rule && static_cast<std::size_t>(li) < rule->moves.size() && rule->moves[static_cast<std::size_t>(li)] != 0) {
                    const std::uint8_t rm = rule->moves[static_cast<std::size_t>(li)];
                    const std::uint8_t u = rm & possible;
                    if (u) m = u;
                    else if (rm & kMoveNone) m = 0; // (the user left this lane without links)
                }
                moves[static_cast<std::size_t>(li)] = m;
            }
            arm_moves[static_cast<std::size_t>(ia)] = moves;
            for (const auto* l : ins) arm_in_sli[static_cast<std::size_t>(ia)].push_back(l->sli);
            arm_possible[static_cast<std::size_t>(ia)] = possible;
            for (const auto& m : mv) {
                const std::uint8_t bit = kBit[m.cat];
                std::vector<int> serving;
                for (int li = 0; li < nin; ++li)
                    if (moves[static_cast<std::size_t>(li)] & bit) serving.push_back(li);
                {
                    // several roads the same way (two both straight on, two to turn to): the lanes share them out,
                    // the kerb side ones to the roads more to the kerb side (every lane to every one of them crossed
                    // each other in the middle)
                    const float ks = cross(approach, kerb_side) > 0.f ? 1.f : -1.f;
                    std::vector<std::pair<float, int>> same;
                    for (const auto& m2 : mv)
                        if (m2.cat == m.cat) same.push_back({m2.psi * ks, m2.b});
                    std::sort(same.begin(), same.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
                    const int nt = static_cast<int>(same.size()), nsv = static_cast<int>(serving.size());
                    int ti = 0;
                    while (ti < nt && same[static_cast<std::size_t>(ti)].second != m.b) ++ti;
                    if (nt > 1 && nsv > 1 && ti < nt) {
                        std::vector<int> mine;
                        for (int k = 0; k < nsv; ++k) {
                            const int lo = k * nt / nsv, hi = (std::max)(lo, ((k + 1) * nt - 1) / nsv);
                            if (ti >= lo && ti <= hi) mine.push_back(serving[static_cast<std::size_t>(k)]);
                        }
                        if (!mine.empty()) serving.swap(mine);
                    }
                }
                const Arm& B = arms[static_cast<std::size_t>(m.b)];
                const auto outs = lanes_of(B, false, 0);
                const int nout = static_cast<int>(outs.size());
                const int ns = static_cast<int>(serving.size());
                // fewer lanes in than out: every lane out still gets a link (a one-lane street turning into a
                // two-lane one used only one of them), each from the lane in lying the same way across
                // (at most two lanes out for each in: kerb side ones for a kerb turn, middle ones for one across)
                // A turn goes into the nearest lane only (the kerb lane turning to the kerb side, the one by the
                // middle turning across), as the rules say - one link per lane, none fanned over the other lanes
                // (they crossed the next lane's links and filled the corner); lanes out left over get theirs below.
                const int nf = m.cat != 0 ? (std::min)(nout, ns) : (std::min)(nout, 2 * ns);
                const int nlink = (std::max)(ns, nf);
                std::vector<std::pair<int, int>> pairs; // (lane in, lane out)
                for (int j = 0; j < nlink; ++j) {
                    const int k = nf > ns ? j * ns / nf : j;
                    const int li = serving[static_cast<std::size_t>(k)];
                    int to = 0;
                    if (nf > ns) to = m.cat == 1 ? j : m.cat == 2 ? nout - nf + j : j * nout / nf; // fanned out
                    else if (m.cat == 1) to = (std::min)(k, nout - 1);                 // k-th from the kerb
                    else if (m.cat == 2) to = (std::max)(0, nout - ns + k);            // k-th from the middle
                    else to = (std::min)(k * nout / (std::max)(ns, 1), nout - 1);      // (spread evenly)
                    pairs.emplace_back(li, to);
                }
                // lanes joined by hand (the panel's "where to"): those lanes' links to this road as picked
                std::vector<bool> picked_lane(static_cast<std::size_t>(nin), false);
                // (a lane picked onto a road it had no move to gets that move too)
                for (int li = 0; li < nin; ++li) {
                    const int fsli = ins[static_cast<std::size_t>(li)]->sli;
                    const auto pk = std::find_if(prm.link_picks.begin(), prm.link_picks.end(), [&](const JunctionLinkPick& q) {
                        return q.from_spline == A.sp->id && q.from_sli == fsli && q.to_spline == B.sp->id;
                    });
                    if (pk == prm.link_picks.end()) continue;
                    picked_lane[static_cast<std::size_t>(li)] = true;
                    if (!pk->to_sli.empty()) {
                        auto& am = arm_moves[static_cast<std::size_t>(ia)][static_cast<std::size_t>(li)];
                        am = static_cast<std::uint8_t>((am & ~kMoveNone) | bit);
                    }
                    pairs.erase(std::remove_if(pairs.begin(), pairs.end(), [&](const auto& q) { return q.first == li; }),
                                pairs.end());
                    for (const int ts : pk->to_sli)
                        for (int o = 0; o < nout; ++o)
                            if (outs[static_cast<std::size_t>(o)]->sli == ts) pairs.emplace_back(li, o);
                }
                plans.push_back({ia, m.b, m.cat, std::move(pairs), std::move(picked_lane), {}});
            }
        }
        // Every lane out gets traffic: a lane out of a road nobody turned into (a two-lane street feeding a
        // four-lane avenue used two of its lanes, the others stayed empty past the junction) gets a link from the
        // lane in beside the nearest one used - in order, so no two links of one road cross. Lanes the user
        // joined by hand keep just their picks.
        for (int b = 0; b < n; ++b) {
            const int nout = static_cast<int>(lanes_of(arms[static_cast<std::size_t>(b)], false, 0).size());
            if (nout == 0) continue;
            for (int guard = 0; guard < 4 * nout; ++guard) {
                std::vector<int> hits(static_cast<std::size_t>(nout), 0);
                for (const auto& pl : plans)
                    if (pl.b == b)
                        for (const auto& pr : pl.pairs) ++hits[static_cast<std::size_t>(pr.second)];
                int o = -1;
                for (int k = 0; k < nout && o < 0; ++k)
                    if (!hits[static_cast<std::size_t>(k)]) o = k;
                if (o < 0) break;
                // the plan to extend: straight on first, then the kerb-side turn, then the one across; the one
                // whose links lie nearest the empty lane
                LinkPlan* best = nullptr;
                int best_li = -1, best_score = 1 << 30;
                for (auto& pl : plans) {
                    if (pl.b != b || pl.pairs.empty()) continue;
                    int li = -1, gap = 1 << 30;
                    for (const auto& [l, to] : pl.pairs) {
                        if (pl.picked[static_cast<std::size_t>(l)]) continue;
                        const int g = std::abs(to - o);
                        // (from the lane linked to the nearest lane out; on a tie the one on the empty lane's side)
                        if (g < gap || (g == gap && ((to < o && l > li) || (to > o && l < li)))) {
                            gap = g;
                            li = l;
                        }
                    }
                    if (li < 0) continue;
                    bool order_ok = true;
                    for (const auto& [l, to] : pl.pairs)
                        if ((l - li) * (to - o) < 0) order_ok = false;
                    if (!order_ok) continue;
                    const int score = (pl.cat == 0 ? 0 : pl.cat == 1 ? 100 : 200) + gap;
                    if (score < best_score) {
                        best_score = score;
                        best = &pl;
                        best_li = li;
                    }
                }
                if (!best) break;
                best->pairs.emplace_back(best_li, o);
                best->extra.emplace_back(best_li, o);
            }
        }
        // the bus lanes: straight on into the road ahead (the straightest), lane by lane in order
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto bins = bus_lanes_of(A, true);
            if (bins.empty()) continue;
            int best = -1;
            float bs = 0.7f;
            for (int ib = 0; ib < n; ++ib) {
                if (ib == ia || twin(ia, ib)) continue;
                const float s = -dot(A.d, arms[static_cast<std::size_t>(ib)].d);
                if (s > bs && !bus_targets(arms[static_cast<std::size_t>(ib)]).empty()) {
                    bs = s;
                    best = ib;
                }
            }
            const bool ahead = best >= 0; // (the metrobus going on, even round a bend: its straight on)
            if (best < 0) {
                // (no road straight ahead - the metrobus ends here: on into the straightest road there is, so the
                // buses are not left at a dead end)
                bs = -0.3f;
                for (int ib = 0; ib < n; ++ib) {
                    if (ib == ia || twin(ia, ib)) continue;
                    const float s = -dot(A.d, arms[static_cast<std::size_t>(ib)].d);
                    if (s > bs && !bus_targets(arms[static_cast<std::size_t>(ib)]).empty()) {
                        bs = s;
                        best = ib;
                    }
                }
            }
            if (best < 0) continue;
            const int nout = static_cast<int>(bus_targets(arms[static_cast<std::size_t>(best)]).size());
            const int nin = static_cast<int>(bins.size());
            std::vector<std::pair<int, int>> pairs;
            for (int k = 0; k < nin; ++k) pairs.emplace_back(k, (std::min)(nout - 1, k * nout / nin));
            {
                // (its kind of move: straight on, else the turn it is)
                const Arm& B = arms[static_cast<std::size_t>(best)];
                const V2 approach = A.d * -1.f;
                const float psi = std::atan2(cross(approach, B.d), dot(approach, B.d));
                const bool main_on = mains_on && is_main[static_cast<std::size_t>(ia)] && is_main[static_cast<std::size_t>(best)];
                const int cat = ahead || main_on || std::fabs(psi) <= 0.6f ? 0 : (dot(B.d, A.r * -sigma) > 0.f ? 1 : 2);
                plans.push_back({ia, best, cat, std::move(pairs), std::vector<bool>(static_cast<std::size_t>(nin), false), {}, true});
            }
        }
        for (const auto& pl : plans) {
            const int ia = pl.ia;
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const Arm& B = arms[static_cast<std::size_t>(pl.b)];
            const auto ins = pl.bus ? bus_lanes_of(A, true) : lanes_of(A, true, 0);
            const auto outs = pl.bus ? bus_targets(B) : lanes_of(B, false, 0);
            const auto& picked_lane = pl.picked;
            struct {
                int b, cat;
            } m{pl.b, pl.cat};
            {
                // links of one lane to this road: a lane fanned out to several lanes drops the ones that would
                // scrape a kerb (an S-bend over to the far lane), as long as it keeps one
                std::map<int, int> per_lane;
                for (const auto& pr : pl.pairs) ++per_lane[pr.first];
                for (const auto& [li, to] : pl.pairs) {
                    const bool extra = std::find(pl.extra.begin(), pl.extra.end(), std::make_pair(li, to)) != pl.extra.end() ||
                                       (per_lane[li] > 1 && !picked_lane[static_cast<std::size_t>(li)]);
                    // (laid only if it keeps clear of the kerbs: computed first, recorded below)
                    std::vector<JunctionPath> ps_try;
                    if (extra) {
                        const Pose a = lane_pose(A, *ins[static_cast<std::size_t>(li)], true),
                                   b = lane_pose(B, *outs[static_cast<std::size_t>(to)], false);
                        const float w = 0.5f * (ins[static_cast<std::size_t>(li)]->width + outs[static_cast<std::size_t>(to)]->width);
                        if (m.cat == 1) ps_try = kerb_turn(a, A, b, B, ia, m.b);
                        if (ps_try.empty() && m.cat != 0) ps_try = lane_fillet(a, b, kTurnR, ins[static_cast<std::size_t>(li)]->typ, w);
                        if (ps_try.empty()) ps_try = biarc(a, b, ins[static_cast<std::size_t>(li)]->typ, w, 0);
                        std::vector<V2> pts;
                        for (const auto& q : ps_try) path_points(q, pts);
                        if (pts.size() < 2) continue;
                        float worst = 1e9f;
                        for (const auto& q : pts) worst = (std::min)(worst, clearance(q));
                        const float need = (std::min)(1.4f, 0.9f * (std::min)(clearance(pts.front()), clearance(pts.back())));
                        if (worst < need && per_lane[li] > 1) {
                            --per_lane[li];
                            continue;
                        }
                    }
                    arm_links[static_cast<std::size_t>(ia)].push_back(
                        {ins[static_cast<std::size_t>(li)]->sli, m.b, outs[static_cast<std::size_t>(to)]->sli, m.cat,
                         static_cast<bool>(picked_lane[static_cast<std::size_t>(li)])});
                    const LaneDesc& li_d = *ins[static_cast<std::size_t>(li)];
                    const LaneDesc& lo_d = *outs[static_cast<std::size_t>(to)];
                    const Pose a = lane_pose(A, li_d, true), b = lane_pose(B, lo_d, false);
                    const float w = 0.5f * (li_d.width + lo_d.width);
                    std::vector<JunctionPath> ps;
                    if (m.cat == 1) ps = kerb_turn(a, A, b, B, ia, m.b);
                    if (ps.empty() && m.cat != 0) ps = lane_fillet(a, b, kTurnR, li_d.typ, w);
                    if (ps.empty() && m.cat == 2) {
                        // across: on in its own lane a little way past the mouth before it turns, and in the
                        // lane it goes to a little way before the other mouth - a biarc from mouth to mouth cut
                        // over the oncoming lanes right at the mouths (paths of both directions on each other)
                        const float lead = (std::min)(3.5f, 0.22f * vlen(b.p - a.p));
                        if (lead > 0.5f) {
                            const float gz = (b.z - a.z) / (std::max)(vlen(b.p - a.p), 0.01f);
                            const Pose a2{a.p + a.t * lead, a.t, a.z + gz * lead};
                            const Pose b2{b.p - b.t * lead, b.t, b.z - gz * lead};
                            auto mid = biarc(a2, b2, li_d.typ, w, 0);
                            if (!mid.empty()) {
                                JunctionPath s0{}, s1{};
                                arc_path(a.p, a.t, a2.p, s0);
                                s0.z = a.z;
                                s0.grad_start = s0.grad_end = gz;
                                arc_path(b2.p, b.t, b.p, s1);
                                s1.z = b2.z;
                                s1.grad_start = s1.grad_end = gz;
                                ps.push_back(s0);
                                ps.insert(ps.end(), mid.begin(), mid.end());
                                ps.push_back(s1);
                            }
                        }
                    }
                    if (ps.empty()) ps = biarc(a, b, li_d.typ, w, 0);
                    // A link whose car would ride over a kerb (its centre line under half a car's width and a margin
                    // from it): the other shapes tried - a tighter turn, a longer straight lead before it, a plain
                    // biarc - and the one keeping furthest off the kerbs kept. Where the streets are known, the roundest of those
                    // that keep clear (the furthest off alone was a chain of bends no bus makes), and a bend too tight is reason enough.
                    {
                        auto margin = [&](const std::vector<JunctionPath>& q) {
                            std::vector<V2> pts;
                            for (const auto& x : q) path_points(x, pts);
                            if (pts.size() < 3) return -1e9f;
                            const float c0 = clearance(pts.front()), c1 = clearance(pts.back());
                            const float need = (std::min)(0.5f * w + 0.3f, 0.9f * (std::min)(c0, c1));
                            float worst = 1e9f;
                            for (std::size_t k = 1; k + 1 < pts.size(); ++k) worst = (std::min)(worst, clearance(pts[k]));
                            return worst - need;
                        };
                        const auto worth = [&](const std::vector<JunctionPath>& q) { // (0.55 or more: clear of the kerbs, 5 m or more)
                            const float mg = margin(q), r = bend_of(q);
                            return (std::min)(mg, 0.f) + 0.1f * (std::min)(r, 5.f) + 0.01f * (std::min)(r, kTurnR) - (mg < 0.f && off_road(q, false) ? 1.f : 0.f);
                        };
                        // (every bend that is short of a little over 5 m, not only the tightest: with two as tight, one alone eased is a step too)
                        const auto step_of = [&](const std::vector<JunctionPath>& q, float all) {
                            for (const auto& x : q)
                                if (is_bend(x)) all -= 0.02f * (std::max)(0.f, 5.5f - std::fabs(x.radius));
                            return all;
                        };
                        float best = margin(ps);
                        if (best < 0.f || (ground && bend_of(ps) < 5.f)) {
                            std::vector<std::vector<JunctionPath>> cands;
                            std::vector<std::vector<Pose>> chains;
                            make_way = ground && off_road(ps, false);
                            if (m.cat == 1) cands.push_back(kerb_turn(a, A, b, B, ia, m.b));
                            for (const float R : {9.f, 7.f, ground ? 5.1f : 5.f})
                                if (m.cat != 0) cands.push_back(lane_fillet(a, b, R, li_d.typ, w));
                            cands.push_back(biarc(a, b, li_d.typ, w, 0));
                            if (ground) cands.push_back(along_streets(A, a, li_d, B, b, lo_d, li_d.typ, w));
                            if (ground) cands.push_back(close_streets(A, a, li_d, B, b, lo_d, li_d.typ, w));
                            const std::size_t plain_to = cands.size(); // (the chains come next, the leads after them)
                            if (ground)
                                for (const float every : {5.f, 8.f, 12.f, 17.f})
                                    if (auto c = beside_streets(A, a, li_d, B, b, lo_d, every); c.size() > 2) {
                                        cands.push_back(chain_of(c, li_d.typ, w));
                                        chains.push_back(std::move(c));
                                    }
                            const std::size_t chains_to = cands.size();
                            make_way = false;
                            const float gz = (b.z - a.z) / (std::max)(vlen(b.p - a.p), 0.01f);
                            for (const float lf : {0.12f, 0.22f, 0.32f}) {
                                const float lead = (std::min)(4.5f, lf * vlen(b.p - a.p));
                                if (lead < 0.4f) continue;
                                const Pose a2{a.p + a.t * lead, a.t, a.z + gz * lead};
                                const Pose b2{b.p - b.t * lead, b.t, b.z - gz * lead};
                                auto mid = biarc(a2, b2, li_d.typ, w, 0);
                                if (mid.empty()) continue;
                                std::vector<JunctionPath> c;
                                JunctionPath s0{}, s1{};
                                arc_path(a.p, a.t, a2.p, s0);
                                s0.z = a.z;
                                s0.grad_start = s0.grad_end = gz;
                                arc_path(b2.p, b.t, b.p, s1);
                                s1.z = b2.z;
                                s1.grad_start = s1.grad_end = gz;
                                c.push_back(s0);
                                c.insert(c.end(), mid.begin(), mid.end());
                                c.push_back(s1);
                                cands.push_back(std::move(c));
                            }
                            // (none keeps on the asphalt: the one furthest off the kerbs, the same each time, for room is made along it
                            // and the crossing made again)
                            std::vector<JunctionPath> far_off = ps;
                            float far_m = best;
                            if (ground)
                                for (std::size_t k = 0; k < cands.size(); ++k) {
                                    if (cands[k].empty() || (k >= plain_to && k < chains_to)) continue;
                                    if (const float mg = margin(cands[k]); mg > far_m + 0.05f) far_m = mg, far_off = cands[k];
                                }
                            float had = ground ? worth(ps) : 0.f;
                            for (auto& c : cands) {
                                if (c.empty()) continue;
                                const float mg = margin(c);
                                if (ground) {
                                    const float v = worth(c);
                                    if (v <= had + 0.02f) continue;
                                    had = v;
                                } else if (mg <= best + 0.05f) {
                                    continue;
                                }
                                best = mg;
                                ps = std::move(c);
                            }
                            // Still tight or near a kerb: the places of the way beside the streets moved across and turned a little,
                            // one after the other, as long as it helps.
                            if (ground && had < 0.55f) {
                                std::vector<JunctionPath> eased;
                                float top = had;
                                for (auto& c : chains) {
                                    if (top >= 0.55f) break;
                                    auto q = chain_of(c, li_d.typ, w);
                                    float good = q.empty() ? -1e9f : worth(q), v = step_of(q, good);
                                    for (const float step : {0.8f, 0.4f}) {
                                        bool moved = true;
                                        for (int round = 0; round < 3 && moved; ++round) {
                                            moved = false;
                                            for (std::size_t k = 1; k + 1 < c.size(); ++k)
                                                for (int way = 0; way < 4 && good < 0.55f; ++way) {
                                                    const Pose was = c[k];
                                                    const float by = (way & 1) != 0 ? -step : step;
                                                    if (way < 2) c[k].p = was.p + right_of(was.t) * by;
                                                    else c[k].t = unit(was.t + right_of(was.t) * (0.2f * by));
                                                    auto z = chain_of(c, li_d.typ, w);
                                                    const float good2 = z.empty() ? -1e9f : worth(z), v2 = step_of(z, good2);
                                                    if (v2 > v + 0.005f) {
                                                        v = v2;
                                                        good = good2;
                                                        q = std::move(z);
                                                        moved = true;
                                                    } else {
                                                        c[k] = was;
                                                    }
                                                }
                                        }
                                    }
                                    if (good > top + 0.002f) { // (4.9 m to 5 is little, and all it takes)
                                        top = good;
                                        eased = std::move(q);
                                    }
                                }
                                if (!eased.empty()) {
                                    ps = std::move(eased);
                                    best = margin(ps);
                                }
                            }
                            if (ground && off_road(ps, false)) {
                                ps = std::move(far_off);
                                best = far_m;
                            }
                            // Still off the asphalt: a curve at each end and a straight between them, several radii; the one
                            // furthest off the kerbs. Only what stays on is taken (else the link as it was, and it is told).
                            if (best < -0.05f && off_road(ps, false)) {
                                float len0 = 0.f;
                                for (const auto& q : ps) len0 += q.length;
                                std::vector<JunctionPath> two;
                                float two_m = -1e9f;
                                for (const float Ra : {6.f, 8.f, 11.f, 15.f, 21.f, 30.f})
                                    for (const float Rb : {6.f, 8.f, 11.f, 15.f, 21.f, 30.f})
                                        for (int s = 0; s < 4; ++s) {
                                            auto c = curve_line_curve(a, b, Ra, s & 1 ? 1.f : -1.f, Rb, s & 2 ? 1.f : -1.f, li_d.typ, w);
                                            float len = 0.f;
                                            for (const auto& q : c) len += q.length;
                                            if (c.empty() || len > 1.35f * len0 + 2.f) continue;
                                            const float mg = margin(c);
                                            if (mg <= two_m || off_road(c, false)) continue;
                                            two_m = mg;
                                            two = std::move(c);
                                        }
                                if (!two.empty()) {
                                    ps = std::move(two);
                                    ++res.two_curve_links;
                                    if (!prm.quiet) log::info("junction: link laid as curve + straight + curve, arms " + std::to_string(ia) + " -> " + std::to_string(m.b));
                                }
                            }
                        }
                        // A bend no bus makes, where the mouths are close: the widest round one there is between the two lanes, from
                        // the mouth itself, if it keeps as clear of the kerbs.
                        if (ground) {
                            if (const float had = bend_of(ps); had < 5.f) {
                                fillet_lead = 0.2f;
                                auto wide = lane_fillet(a, b, kTurnR, li_d.typ, w);
                                fillet_lead = 2.5f;
                                if (!wide.empty() && bend_of(wide) > had + 0.4f && margin(wide) > (std::min)(best, 0.f) - 0.05f && !off_road(wide, false)) ps = std::move(wide);
                            }
                        }
                    }
                    for (auto& p : ps) {
                        p.width = w;
                        p.typ = li_d.typ;
                    }
                    if (li_d.pocket_src >= 0 && !ps.empty()) {
                        // (out of the lane it leaves at the mouth, over into its own place)
                        const LaneDesc& s0 = A.lanes[static_cast<std::size_t>(li_d.pocket_src)];
                        const Pose a0 = lane_pose(A, s0, true);
                        auto taper = biarc(a0, a, li_d.typ, w, 0);
                        for (auto& q : taper) {
                            q.width = w;
                            q.typ = li_d.typ;
                        }
                        if (!taper.empty()) ps.insert(ps.begin(), taper.begin(), taper.end());
                    }
                    LinkTag tg;
                    tg.fa = &A;
                    tg.fl = &li_d;
                    tg.ta = &B;
                    tg.tl = &lo_d;
                    tg.move = m.cat;
                    add_paths(ps, turn_blinker(a.t, b.t), tg);
                    ++res.car_links;
                }
            }
        }
    } else {
        // ring lanes ("ring_lanes" of them) across the carriageway, circulating the way the traffic keeps
        const int NL = (std::clamp)(prm.ring_lanes, 1, 3);
        const float Rp = 0.5f * (Ri + Ro);
        const float lw = (Ro - Ri) / static_cast<float>(NL);
        auto lane_r = [&](int k) { return Ro - lw * (static_cast<float>(k) + 0.5f); }; // k = 0: outer lane
        const float s = sigma; // +1 anticlockwise
        std::vector<float> di(static_cast<std::size_t>(n), 0.f), dout(static_cast<std::size_t>(n), 0.f);
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            float ui = 0.f, uo = 0.f;
            for (const auto* l : lanes_of(A, true, 0)) ui = (std::max)(ui, std::fabs(l->u));
            for (const auto* l : lanes_of(A, false, 0)) uo = (std::max)(uo, std::fabs(l->u));
            di[static_cast<std::size_t>(ia)] = std::asin((std::min)(0.9f, (ui + 3.f) / Rp));
            dout[static_cast<std::size_t>(ia)] = std::asin((std::min)(0.9f, (uo + 3.f) / Rp));
        }
        // the next road's exit has to come AFTER this road's entry round the ring: with wide roads close
        // together it came before, and the first exit (the turn to the kerb side) needed a whole lap
        for (int ia = 0; ia < n; ++ia) {
            const int nb = s > 0.f ? (ia + 1) % n : (ia - 1 + n) % n;
            float gap = s > 0.f ? wrap_2pi(arms[static_cast<std::size_t>(nb)].ang - arms[static_cast<std::size_t>(ia)].ang)
                                : wrap_2pi(arms[static_cast<std::size_t>(ia)].ang - arms[static_cast<std::size_t>(nb)].ang);
            if (gap < 1e-3f) gap = 2.f * kPi;
            const float need = di[static_cast<std::size_t>(ia)] + dout[static_cast<std::size_t>(nb)];
            const float cap = 0.7f * gap;
            if (need > cap) {
                const float f = cap / need;
                di[static_cast<std::size_t>(ia)] *= f;
                dout[static_cast<std::size_t>(nb)] *= f;
            }
        }
        // A real roundabout: where a lane going straight on from its mouth (or from where the way in or out bends to the
        // ring) meets the ring, whatever way its road points; the next exit is the next road's that has one.
        auto way_via = [&](const Arm& A, bool in, int li, int nl, const LaneDesc& l, Pose& via) {
            const auto it = approach.find({l.src ? l.src->id : A.sp->id, in});
            if (it == approach.end()) return false;
            const auto& p = it->second.p;
            float all = 0.f;
            for (std::size_t j = 1; j < p.size(); ++j) all += vlen(p[j] - p[j - 1]);
            const float rim = all - 0.5f * (Ro - Ri);
            if (rim < 12.f) return false;
            const float want = rim - (std::clamp)(0.35f * rim, 3.f, 9.f);
            float s_ = 0.f;
            for (std::size_t j = 1; j < p.size(); ++j) {
                const float L = vlen(p[j] - p[j - 1]);
                if (s_ + L < want || L < 1e-4f) {
                    s_ += L;
                    continue;
                }
                const V2 out = unit(p[j - 1] - p[j]), t = in ? out * -1.f : out;
                const float h = it->second.half, w = (std::min)(l.width, 2.f * h / static_cast<float>(it->second.oneway ? nl : 2 * nl));
                const float off = it->second.oneway ? (0.5f * static_cast<float>(nl - 1) - static_cast<float>(li)) * w : h - (static_cast<float>(li) + 0.5f) * w;
                via.p = p[j - 1] - out * (want - s_) + right_of(t) * (sigma * off);
                via.t = t;
                via.z = z_road(via.p);
                return true;
            }
            return false;
        };
        // (a road whose ways do not touch the ring - a lane that goes by it - has no way in or out of it)
        auto lanes_round = [&](const Arm& A, bool in) {
            auto v = lanes_of(A, in, 0);
            if (prm.ring_at && !approach.empty() && !approach.count({A.sp->id, in})) v.clear();
            return v;
        };
        auto hit_angle = [&](const Arm& A, bool in, int li, int nl, const LaneDesc& l) {
            Pose a = lane_pose(A, l, in);
            if (Pose v; way_via(A, in, li, nl, l, v)) a = v;
            const V2 f = in ? a.t : a.t * -1.f, o = a.p - C;
            const float R = lane_r(0), b = dot(o, f), D = b * b - dot(o, o) + R * R;
            return ang_of(o + f * (D > 0.f ? -b - std::sqrt(D) : -b));
        };
        std::vector<float> h_in(static_cast<std::size_t>(n), -1.f), h_out(static_cast<std::size_t>(n), -1.f);
        const auto ahead = [&](float from, float to) { return s > 0.f ? wrap_2pi(to - from) : wrap_2pi(from - to); };
        std::vector<int> next_out(static_cast<std::size_t>(n)), prev_in(static_cast<std::size_t>(n));
        for (int ia = 0; ia < n; ++ia) {
            next_out[static_cast<std::size_t>(ia)] = s > 0.f ? (ia + 1) % n : (ia - 1 + n) % n;
            prev_in[static_cast<std::size_t>(ia)] = s > 0.f ? (ia - 1 + n) % n : (ia + 1) % n;
        }
        const bool real = prm.ring_at && !prm.dome;
        if (real) {
            const float ex = 3.f / Rp;
            for (int ia = 0; ia < n; ++ia) {
                const auto i = static_cast<std::size_t>(ia);
                const Arm& A = arms[i];
                const auto ins = lanes_round(A, true), outs = lanes_round(A, false);
                for (std::size_t li = 0; li < ins.size(); ++li) {
                    const float h = hit_angle(A, true, static_cast<int>(li), static_cast<int>(ins.size()), *ins[li]);
                    if (h_in[i] < 0.f || ahead(h_in[i], h) < kPi) h_in[i] = wrap_2pi(h);
                }
                for (std::size_t li = 0; li < outs.size(); ++li) {
                    const float h = hit_angle(A, false, static_cast<int>(li), static_cast<int>(outs.size()), *outs[li]);
                    if (h_out[i] < 0.f || ahead(h, h_out[i]) < kPi) h_out[i] = wrap_2pi(h);
                }
            }
            std::vector<float> xi(static_cast<std::size_t>(n), ex), xo(static_cast<std::size_t>(n), ex);
            for (int ia = 0; ia < n; ++ia) {
                const auto i = static_cast<std::size_t>(ia);
                float near_out = 1e9f, near_in = 1e9f;
                for (int k = 0; k < n; ++k) {
                    const auto j = static_cast<std::size_t>(k);
                    if (k == ia) continue;
                    if (h_in[i] >= 0.f && h_out[j] >= 0.f && ahead(h_in[i], h_out[j]) < near_out) near_out = ahead(h_in[i], h_out[j]), next_out[i] = k;
                    if (h_out[i] >= 0.f && h_in[j] >= 0.f && ahead(h_in[j], h_out[i]) < near_in) near_in = ahead(h_in[j], h_out[i]), prev_in[i] = k;
                }
                if (near_out < 1e8f && 2.f * ex > 0.7f * near_out) {
                    const float f = 0.35f * near_out;
                    xi[i] = (std::min)(xi[i], f);
                    auto& o = xo[static_cast<std::size_t>(next_out[i])];
                    o = (std::min)(o, f);
                }
            }
            for (int ia = 0; ia < n; ++ia) { // (counted from the road's own direction, as the others)
                const auto i = static_cast<std::size_t>(ia);
                di[i] = h_in[i] < 0.f ? 0.f : ahead(arms[i].ang, h_in[i]) + xi[i];
                dout[i] = h_out[i] < 0.f ? 0.f : ahead(h_out[i], arms[i].ang) + xo[i];
            }
        }
        auto ring_pose = [&](int k, float th) {
            Pose p;
            p.p = C + polar(th) * lane_r(k);
            p.t = polar(th + s * kPi * 0.5f);
            p.z = z_road(p.p);
            return p;
        };
        // ring lane k leaves at a road with `nouts` lanes out: the outer lane always; an inner one only into a lane
        // of its own (as many lanes out as round the ring, or more)
        auto exits_from = [&](int k, int nouts) { return k == 0 || NL <= nouts || k < nouts; };
        // where each road joins / leaves the ring: as far round as makes the gentlest curve (a vehicle merges in
        // like on a slip road instead of turning sharp at the ring's edge), short of the next road's exit / the
        // previous road's entry
        std::vector<float> thin(static_cast<std::size_t>(n)), thout(static_cast<std::size_t>(n));
        auto curve_score = [&](const std::vector<JunctionPath>& ps) {
            if (ps.empty()) return -1e9f;
            float rmin = 1e9f, len = 0.f;
            for (const auto& q : ps) {
                len += q.length;
                if (std::fabs(q.radius) > 0.01f) rmin = (std::min)(rmin, std::fabs(q.radius));
            }
            return (std::min)(rmin, 60.f) - 0.12f * len;
        };
        // Each lane keeps to its own when it turns: the kerb lane in to the outer ring lane, the next one in to the
        // next ring lane... (only the last lane in fans out over the ring lanes left inside it), and ring lane k
        // out to the k-th lane out (only the innermost ring lane fans over the lanes out left beside it) - so no
        // link crosses another one at the mouth.
        auto in_lanes = [&](int li, int nin, int& lo, int& hi) {
            lo = (std::min)(li, NL - 1);
            hi = li == nin - 1 ? NL - 1 : lo;
        };
        auto out_lanes = [&](int k, int nouts, int& lo, int& hi) {
            lo = (std::min)(k, nouts - 1);
            hi = k == NL - 1 ? nouts - 1 : lo;
        };
        // per arm and ring lane: where it joins / leaves the ring
        std::vector<std::vector<float>> thin_k(static_cast<std::size_t>(n), std::vector<float>(static_cast<std::size_t>(NL), 0.f)), thout_k(static_cast<std::size_t>(n), std::vector<float>(static_cast<std::size_t>(NL), 0.f));
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const int nx = next_out[static_cast<std::size_t>(ia)]; // the next road round the ring
            const int pv = prev_in[static_cast<std::size_t>(ia)];  // the previous one
            const float a0 = A.ang + s * di[static_cast<std::size_t>(ia)];
            const float nx_out = arms[static_cast<std::size_t>(nx)].ang - s * dout[static_cast<std::size_t>(nx)];
            float room_in = s > 0.f ? wrap_2pi(nx_out - a0) : wrap_2pi(a0 - nx_out);
            if (n == 1 || room_in > 2.f * kPi - 1e-3f) room_in = kPi;
            const float b0 = A.ang - s * dout[static_cast<std::size_t>(ia)];
            const float pv_in = arms[static_cast<std::size_t>(pv)].ang + s * di[static_cast<std::size_t>(pv)];
            float room_out = s > 0.f ? wrap_2pi(b0 - pv_in) : wrap_2pi(pv_in - b0);
            if (n == 1 || room_out > 2.f * kPi - 1e-3f) room_out = kPi;
            thin[static_cast<std::size_t>(ia)] = wrap_2pi(a0);
            thout[static_cast<std::size_t>(ia)] = wrap_2pi(b0);
            const auto ins = lanes_round(A, true), outs = lanes_round(A, false);
            const float lim_in = (std::min)(0.45f * room_in, 1.1f), lim_out = (std::min)(0.45f * room_out, 1.1f);
            if (!ins.empty()) {
                Pose a = lane_pose(A, *ins.front(), true);
                if (Pose v; real && way_via(A, true, 0, static_cast<int>(ins.size()), *ins.front(), v)) a = v;
                float best = -1e9f;
                for (float e = 0.f; e <= lim_in; e += 0.03f) {
                    const float sc = curve_score(lead_biarc(a, ring_pose(0, a0 + s * e), 2.5f, 0.f, 0, 3.f));
                    if (sc > best + 1e-3f) {
                        best = sc;
                        thin[static_cast<std::size_t>(ia)] = wrap_2pi(a0 + s * e);
                    }
                }
            }
            if (!outs.empty()) {
                Pose b = lane_pose(A, *outs.front(), false);
                if (Pose v; real && way_via(A, false, 0, static_cast<int>(outs.size()), *outs.front(), v)) b = v;
                float best = -1e9f;
                for (float e = 0.f; e <= lim_out; e += 0.03f) {
                    const float sc = curve_score(lead_biarc(ring_pose(0, b0 - s * e), b, 0.f, 2.5f, 0, 3.f));
                    if (sc > best + 1e-3f) {
                        best = sc;
                        thout[static_cast<std::size_t>(ia)] = wrap_2pi(b0 - s * e);
                    }
                }
            }
            // The outer lane merges in / out gently, far round (like a slip road). An inner lane crosses the outer
            // one(s) short and square, like a normal turn: it joins no later than the lane outside it (leaves no
            // earlier), nested inside its curve - not a long diagonal beside the outer lane.
            auto& tk_in = thin_k[static_cast<std::size_t>(ia)];
            auto& tk_out = thout_k[static_cast<std::size_t>(ia)];
            for (int k = 0; k < NL; ++k) {
                tk_in[static_cast<std::size_t>(k)] = thin[static_cast<std::size_t>(ia)];
                tk_out[static_cast<std::size_t>(k)] = thout[static_cast<std::size_t>(ia)];
            }
            auto short_score = [&](const std::vector<JunctionPath>& ps, float rcap) {
                if (ps.empty()) return -1e9f;
                float rmin = 1e9f, len = 0.f;
                for (const auto& q : ps) {
                    len += q.length;
                    if (std::fabs(q.radius) > 0.01f) rmin = (std::min)(rmin, std::fabs(q.radius));
                }
                return (std::min)(rmin, rcap) - 0.3f * len;
            };
            const int nin = static_cast<int>(ins.size()), nouts = static_cast<int>(outs.size());
            float e_prev = s > 0.f ? wrap_2pi(thin[static_cast<std::size_t>(ia)] - a0) : wrap_2pi(a0 - thin[static_cast<std::size_t>(ia)]);
            if (e_prev > kPi) e_prev = 0.f;
            for (int k = 1; k < NL && nin > 0; ++k) {
                const int li = (std::min)(k, nin - 1);
                Pose a = lane_pose(A, *ins[static_cast<std::size_t>(li)], true);
                if (Pose v; real && way_via(A, true, li, nin, *ins[static_cast<std::size_t>(li)], v)) a = v;
                const float rcap = (std::clamp)(0.45f * lane_r(k), 8.f, 18.f);
                float best = -1e9f, eb = e_prev;
                for (float e = 0.f; e <= e_prev + 1e-4f; e += 0.02f) {
                    const float sc = short_score(lead_biarc(a, ring_pose(k, a0 + s * e), 2.5f, 0.f, 0, 3.f), rcap);
                    if (sc > best + 1e-3f) {
                        best = sc;
                        eb = e;
                    }
                }
                tk_in[static_cast<std::size_t>(k)] = wrap_2pi(a0 + s * eb);
                e_prev = eb;
            }
            e_prev = s > 0.f ? wrap_2pi(b0 - thout[static_cast<std::size_t>(ia)]) : wrap_2pi(thout[static_cast<std::size_t>(ia)] - b0);
            if (e_prev > kPi) e_prev = 0.f;
            for (int k = 1; k < NL && k < nouts; ++k) {
                Pose b = lane_pose(A, *outs[static_cast<std::size_t>(k)], false);
                if (Pose v; real && way_via(A, false, k, nouts, *outs[static_cast<std::size_t>(k)], v)) b = v;
                const float rcap = (std::clamp)(0.45f * lane_r(k), 8.f, 18.f);
                float best = -1e9f, eb = e_prev;
                for (float e = 0.f; e <= e_prev + 1e-4f; e += 0.02f) {
                    const float sc = short_score(lead_biarc(ring_pose(k, b0 - s * e), b, 0.f, 2.5f, 0, 3.f), rcap);
                    if (sc > best + 1e-3f) {
                        best = sc;
                        eb = e;
                    }
                }
                tk_out[static_cast<std::size_t>(k)] = wrap_2pi(b0 - s * eb);
                e_prev = eb;
            }
        }
        struct Node {
            float th;
            int arm;
            bool entry;
        };
        std::vector<std::vector<Node>> nodes(static_cast<std::size_t>(NL));
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_round(A, true), outs = lanes_round(A, false);
            std::vector<char> used(static_cast<std::size_t>(NL), 0);
            for (int li = 0; li < static_cast<int>(ins.size()); ++li) {
                int lo = 0, hi = 0;
                in_lanes(li, static_cast<int>(ins.size()), lo, hi);
                for (int k = lo; k <= hi; ++k) used[static_cast<std::size_t>(k)] = 1;
            }
            for (int k = 0; k < NL; ++k) {
                if (used[static_cast<std::size_t>(k)])
                    nodes[static_cast<std::size_t>(k)].push_back({thin_k[static_cast<std::size_t>(ia)][static_cast<std::size_t>(k)], ia, true});
                if (!outs.empty() && exits_from(k, static_cast<int>(outs.size())))
                    nodes[static_cast<std::size_t>(k)].push_back({thout_k[static_cast<std::size_t>(ia)][static_cast<std::size_t>(k)], ia, false});
            }
        }
        // A lane that may not leave here moves out a lane before the exit (a spiral): leaving from an inner lane cut
        // across the outer one, in front of whoever went on round it. Each inner lane's move ends a little before
        // the next one out starts its own, all after the previous road's entry.
        struct Shift {
            int k;            // from ring lane k to k - 1
            float th0, th1;   // where it leaves lane k / joins lane k - 1
        };
        std::vector<Shift> shifts;
        for (int ia = 0; ia < n && NL > 1; ++ia) {
            const auto outs = lanes_round(arms[static_cast<std::size_t>(ia)], false);
            if (outs.empty()) continue;
            const int nouts = static_cast<int>(outs.size());
            const int pv = prev_in[static_cast<std::size_t>(ia)];
            // (the moves end before the exit of the innermost lane that may leave here)
            const float th_out = thout_k[static_cast<std::size_t>(ia)][static_cast<std::size_t>((std::max)(1, (std::min)(nouts, NL)) - 1)];
            int need = 0;
            for (int k = 1; k < NL; ++k)
                if (!exits_from(k, nouts)) ++need;
            if (!need) continue;
            // room back to the previous road's entry (so whoever comes in there may still leave here); where that
            // is too short for a gentle move (a big ring whose exits and entries run long), back to the previous
            // road's exit: once past the exit before one's own, move out - who came in there on an inner lane
            // is going further round
            auto back_to = [&](float th) {
                const float r_ = s > 0.f ? wrap_2pi(th_out - th) : wrap_2pi(th - th_out);
                return r_ < 1e-3f ? 2.f * kPi : r_;
            };
            const float want_len = (std::max)(6.f, 2.6f * lw);
            float room = back_to(thin[static_cast<std::size_t>(pv)]);
            if ((0.9f * room - 0.04f) / static_cast<float>(need) * lane_r(NL - 1) < 0.6f * want_len)
                room = (std::max)(room, back_to(thout[static_cast<std::size_t>(pv)]));
            // each move its own stretch of the room (the one nearest the exit for the lane next to the outer one),
            // as long as a gentle lane change wants (2.6 lane widths), shorter only where the roads are close
            const float lead = (std::min)(0.04f, 0.1f * room);
            const float win = (0.9f * room - lead) / static_cast<float>(need);
            int slot = 0;
            for (int k = 1; k < NL; ++k) {
                if (exits_from(k, nouts)) continue;
                const float want = want_len / lane_r(k);
                const float dl = (std::min)(0.9f * win, want);
                const float th1 = th_out - s * (lead + static_cast<float>(slot) * win);
                const float th0 = th1 - s * dl;
                shifts.push_back({k, wrap_2pi(th0), wrap_2pi(th1)});
                nodes[static_cast<std::size_t>(k)].push_back({wrap_2pi(th0), ia, false});
                nodes[static_cast<std::size_t>(k - 1)].push_back({wrap_2pi(th1), ia, true});
                ++slot;
            }
        }
        for (int k = 0; k < NL; ++k) {
            auto& nk = nodes[static_cast<std::size_t>(k)];
            if (nk.size() < 2) continue;
            std::sort(nk.begin(), nk.end(), [&](const Node& x, const Node& y) { return s > 0.f ? x.th < y.th : x.th > y.th; });
            const float Rk = lane_r(k);
            for (std::size_t i = 0; i < nk.size(); ++i) {
                const Node& a = nk[i];
                const Node& b = nk[(i + 1) % nk.size()];
                float dth = s > 0.f ? wrap_2pi(b.th - a.th) : wrap_2pi(a.th - b.th);
                if (dth < 1e-3f) dth = 2.f * kPi;
                const Pose pa = ring_pose(k, a.th), pb = ring_pose(k, b.th);
                JunctionPath p{};
                p.x = pa.p.x;
                p.y = pa.p.y;
                p.z = pa.z;
                p.heading_deg = heading_of(pa.t) * (180.f / kPi);
                p.radius = -s * Rk;
                p.length = Rk * dth;
                p.grad_start = p.grad_end = (pb.z - pa.z) / (std::max)(p.length, 0.01f);
                p.typ = 0;
                p.width = (std::max)(2.5f, lw - (NL > 1 ? 0.4f : 1.f));
                p.direction = 0;
                add_paths({p}, 0);
            }
        }
        // (a spiral: the radius eases from one lane to the next all along the stretch, in short arcs)
        for (const auto& sh : shifts) {
            const float dl = s > 0.f ? wrap_2pi(sh.th1 - sh.th0) : wrap_2pi(sh.th0 - sh.th1);
            const float r0 = lane_r(sh.k), dr = lane_r(sh.k - 1) - r0;
            const int ns = (std::clamp)(static_cast<int>(dl * r0 / 2.5f), 3, 12);
            auto pose_at = [&](float u) {
                const float th = sh.th0 + s * dl * u;
                const float sm = u * u * (3.f - 2.f * u), dsm = 6.f * u * (1.f - u);
                const float rr = r0 + dr * sm;
                Pose q;
                q.p = C + polar(th) * rr;
                q.t = unit(polar(th + kPi * 0.5f) * (rr * s * dl) + polar(th) * (dr * dsm));
                q.z = z_road(q.p);
                return q;
            };
            std::vector<JunctionPath> pcs;
            for (int i = 0; i < ns; ++i) {
                const auto seg = lead_biarc(pose_at(static_cast<float>(i) / ns), pose_at(static_cast<float>(i + 1) / ns), 0.f, 0.f, 0,
                                            (std::max)(2.5f, lw - 0.4f));
                pcs.insert(pcs.end(), seg.begin(), seg.end());
            }
            const Pose a = pose_at(0.f), b = pose_at(1.f);
            add_paths(pcs, turn_blinker(a.t, b.t));
        }
        // A flared mouth (splitters): past the zebra each way in / out bends a little to its own kerb side
        // before the ring, so the two ways part and leave room between them for a splitter island (and the way
        // in is bent off the straight - slower into the ring). Only where the mouth is long enough.
        auto flare_via = [&](const Arm& A, int ia, const Pose& p, bool in, float hw, Pose& via) {
            if (!prm.splitters) return false;
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == ia;
            const float dz = zeb ? zone_end(ia) + 0.5f : 1.5f;
            const float Lm = dz + 4.5f;
            const V2 fwd = in ? p.t : p.t * -1.f; // (towards the ring)
            float run = 0.f;
            while (run < 60.f && vlen(p.p + fwd * run - C) > Ro) run += 0.25f;
            if (run < Lm + 5.f) return false;
            const V2 away = in ? A.r * -sigma : A.r * sigma; // (the lane's kerb side)
            float off = 1.1f;
            while (off > 0.35f && clearance(p.p + fwd * Lm + away * off) < hw + 0.45f) off -= 0.1f;
            if (off < 0.45f) return false;
            via.p = p.p + fwd * Lm + away * off;
            via.t = p.t;
            via.z = z_road(via.p);
            return true;
        };
        // A way in / out whose curve from the mouth clips the flare of its kerb: straight on in its own lane further, the
        // curve nearer the ring; the first that keeps clear (none: as it was).
        auto off_flare = [&](std::vector<JunctionPath> ps, const Pose& lane, const Pose& rp, bool in, const LaneDesc& l) {
            if (!off_road(ps, false)) return ps;
            const V2 fwd = in ? lane.t : lane.t * -1.f;
            float run = 0.f;
            while (run < 60.f && vlen(lane.p + fwd * run - C) > Ro) run += 0.25f;
            for (const float f : {0.3f, 0.42f, 0.55f, 0.65f, 0.75f}) {
                if (run * f < 2.f) continue;
                Pose via{lane.p + fwd * (run * f), lane.t, 0.f};
                via.z = z_road(via.p);
                auto a = in ? lead_biarc(lane, via, 2.5f, 0.f, l.typ, l.width) : lead_biarc(rp, via, 0.f, 0.f, l.typ, l.width);
                const auto b = in ? lead_biarc(via, rp, 0.f, 0.f, l.typ, l.width) : lead_biarc(via, lane, 0.f, 2.5f, l.typ, l.width);
                a.insert(a.end(), b.begin(), b.end());
                if (!off_road(a, false)) return a;
            }
            return ps;
        };
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_round(A, true), outs = lanes_round(A, false);
            const auto& tk_in = thin_k[static_cast<std::size_t>(ia)];
            const auto& tk_out = thout_k[static_cast<std::size_t>(ia)];
            for (int li = 0; li < static_cast<int>(ins.size()); ++li) {
                int lo = 0, hi = 0;
                in_lanes(li, static_cast<int>(ins.size()), lo, hi);
                const LaneDesc* l = ins[static_cast<std::size_t>(li)];
                const Pose a = lane_pose(A, *l, true);
                for (int k = lo; k <= hi; ++k) {
                    LinkTag tg;
                    tg.fa = &A;
                    tg.fl = l;
                    Pose via;
                    if (real ? way_via(A, true, li, static_cast<int>(ins.size()), *l, via) : flare_via(A, ia, a, true, 0.5f * l->width, via)) {
                        auto ps = lead_biarc(a, via, 2.5f, 0.f, l->typ, l->width);
                        const auto p2 = lead_biarc(via, ring_pose(k, tk_in[static_cast<std::size_t>(k)]), 0.f, 0.f, l->typ, l->width);
                        ps.insert(ps.end(), p2.begin(), p2.end());
                        add_paths(off_flare(std::move(ps), a, ring_pose(k, tk_in[static_cast<std::size_t>(k)]), true, *l), 0, tg);
                    } else {
                        const Pose rp = ring_pose(k, tk_in[static_cast<std::size_t>(k)]);
                        add_paths(off_flare(lead_biarc(a, rp, 2.5f, 0.f, l->typ, l->width), a, rp, true, *l), 0, tg);
                    }
                    ++res.car_links;
                }
            }
            if (outs.empty()) continue;
            for (int k = 0; k < NL; ++k) {
                const int nouts = static_cast<int>(outs.size());
                if (!exits_from(k, nouts)) continue;
                int lo = 0, hi = 0;
                out_lanes(k, nouts, lo, hi);
                const Pose rp = ring_pose(k, tk_out[static_cast<std::size_t>(k)]);
                for (int o = lo; o <= hi; ++o) {
                    const LaneDesc* l = outs[static_cast<std::size_t>(o)];
                    const Pose b = lane_pose(A, *l, false);
                    LinkTag tg;
                    tg.ta = &A;
                    tg.tl = l;
                    Pose via;
                    if (real ? way_via(A, false, o, nouts, *l, via) : flare_via(A, ia, b, false, 0.5f * l->width, via)) {
                        auto ps = lead_biarc(rp, via, 0.f, 0.f, l->typ, l->width);
                        const auto p2 = lead_biarc(via, b, 0.f, 2.5f, l->typ, l->width);
                        ps.insert(ps.end(), p2.begin(), p2.end());
                        add_paths(off_flare(std::move(ps), b, rp, false, *l), turn_blinker(rp.t, b.t), tg);
                    } else {
                        add_paths(off_flare(lead_biarc(rp, b, 0.f, 2.5f, l->typ, l->width), b, rp, false, *l), turn_blinker(rp.t, b.t), tg);
                    }
                    ++res.car_links;
                }
            }
        }
        // the ways that do not go round: a lane of their own past the ring, two roads that meet before it
        for (const auto& r : prm.routes) {
            bool round = !real;
            for (std::size_t i = 0; i < r.x.size(); ++i) round |= vlen(V2{r.x[i], r.y[i]} - C) < 0.5f * (Ro + Ri) + 0.6f;
            if (round) continue;
            const Arm *A = nullptr, *B = nullptr;
            for (const auto& a : arms) {
                if (a.sp->id == r.from_spline) A = &a;
                if (a.sp->id == r.to_spline) B = &a;
            }
            if (!A || !B || A == B) continue;
            const auto ins = lanes_of(*A, true, 0), outs = lanes_of(*B, false, 0);
            const bool all = !approach.count({A->sp->id, true}); // (none of its lanes goes to the ring)
            for (std::size_t li = 0; li < ins.size() && !outs.empty() && (all || li == 0); ++li) {
                const LaneDesc &la = *ins[li], &lb = *outs[(std::min)(li, outs.size() - 1)];
                const Pose a = lane_pose(*A, la, true), b = lane_pose(*B, lb, false);
                auto ps = lead_biarc(a, b, 2.5f, 2.5f, la.typ, la.width);
                if (off_road(ps))
                    if (auto q = along_streets(*A, a, la, *B, b, lb, la.typ, la.width); !q.empty() && !off_road(q)) ps = std::move(q);
                LinkTag tg;
                tg.fa = A;
                tg.fl = &la;
                tg.ta = B;
                tg.tl = &lb;
                add_paths(ps, turn_blinker(a.t, b.t), tg);
                ++res.car_links;
            }
        }
    }
    if (!prm.links_only) {
    // --- an avenue's median: closed at the mouth by a raised nose (square, rounded corners), the pedestrians' refuge
    // (the spline's own median ended open at the cut, its grass / sidewalk seen hanging in the air) ---
    auto build_median = [&](int i, float D) {
        const Arm& A = arms[static_cast<std::size_t>(i)];
        const float w = A.med_r - A.med_l;
        const float rc = (std::min)({1.2f, 0.5f * w, D});
        // outline in (u, depth): up the left side, round the end, back down the right side
        std::vector<std::pair<float, float>> ud;
        ud.push_back({A.med_l, 0.f});
        ud.push_back({A.med_l, D - rc});
        for (int k = 1; k < 6; ++k) {
            const float t = 0.5f * kPi * static_cast<float>(k) / 6.f;
            ud.push_back({A.med_l + rc - rc * std::cos(t), D - rc + rc * std::sin(t)});
        }
        ud.push_back({A.med_l + rc, D});
        ud.push_back({A.med_r - rc, D});
        for (int k = 1; k < 6; ++k) {
            const float t = 0.5f * kPi * static_cast<float>(k) / 6.f;
            ud.push_back({A.med_r - rc + rc * std::sin(t), D - rc + rc * std::cos(t)});
        }
        ud.push_back({A.med_r, D - rc});
        ud.push_back({A.med_r, 0.f});
        std::vector<V2> pl;
        for (const auto& q : ud) pl.push_back(A.xy(q.first) - A.d * q.second);
        float area = 0.f;
        for (std::size_t k = 0; k < pl.size(); ++k) area += cross(pl[k], pl[(k + 1) % pl.size()]);
        if (area < 0.f) std::reverse(pl.begin(), pl.end()); // anticlockwise from above
        const std::size_t m = pl.size();
        V2 cen{};
        for (const auto& q : pl) cen = cen + q;
        cen = cen * (1.f / static_cast<float>(m));
        const float h = A.med_h;
        std::vector<std::uint32_t> top(m), bot(m), kt(m);
        float acc = 0.f;
        for (std::size_t k = 0; k < m; ++k) {
            const float z = z_road(pl[k]);
            const V2 q = pl[k] - C;
            top[k] = mo.vert(pl[k].x, pl[k].y, z + h, dot(q, tex_r) * ssu, dot(q, tex_d) * ssv);
            if (k) acc += vlen(pl[k] - pl[k - 1]);
            float ku = 0.f, kv = 0.f;
            kerb_uv(acc, 0.f, h, ku, kv);
            bot[k] = mo.vert(pl[k].x, pl[k].y, z, ku, kv);
            kerb_uv(acc, 1.f, h, ku, kv);
            kt[k] = mo.vert(pl[k].x, pl[k].y, z + h, ku, kv);
        }
        const V2 qc = cen - C;
        const std::uint32_t vc = mo.vert(cen.x, cen.y, z_road(cen) + h, dot(qc, tex_r) * ssu, dot(qc, tex_d) * ssv);
        for (std::size_t k = 0; k < m; ++k) mo.tri(vc, top[k], top[(k + 1) % m], kMatGreen);
        // kerb faces out, but not along the mouth (the spline's median goes on there)
        const V2 mouth_mid = (A.xy(A.med_l) + A.xy(A.med_r)) * 0.5f;
        for (std::size_t k = 0; k < m; ++k) {
            const std::size_t j = (k + 1) % m;
            const V2 mid = (pl[k] + pl[j]) * 0.5f;
            if (std::fabs(dot(mid - mouth_mid, A.d)) < 0.05f) continue;
            mo.tri(bot[k], bot[j], kt[j], kMatIslandKerb);
            mo.tri(bot[k], kt[j], kt[k], kMatIslandKerb);
        }
    };
    // every car link sampled (with its half width): what the medians, lane lines and islands keep clear of
    struct CarSmp {
        V2 p;
        float hw;
    };
    std::vector<CarSmp> car_smp;
    for (const auto& jp : res.paths) {
        if (jp.typ != 0) continue;
        JunctionPath w = jp;
        w.x += C.x;
        w.y += C.y;
        std::vector<V2> pts;
        path_points(w, pts);
        for (const auto& q : pts) car_smp.push_back({q, 0.5f * jp.width});
    }
    // how deep (from `from`) the strip u0..u1 of arm i stays clear of every car link (a car keeping to its lane
    // passes beside it; one turning over it stops it there)
    auto clear_depth = [&](int i, float u0, float u1, float from, float upto) {
        const Arm& A = arms[static_cast<std::size_t>(i)];
        float best = upto;
        for (const auto& sm : car_smp) {
            const float u = dot(sm.p - A.E, A.r), dep = -dot(sm.p - A.E, A.d);
            if (dep < -2.f || dep > upto + 3.f) continue;
            const float du = u < u0 ? u0 - u : u > u1 ? u - u1 : 0.f;
            const float lim = sm.hw - 0.3f;
            if (du >= lim) continue;
            best = (std::min)(best, dep - std::sqrt(lim * lim - du * du));
        }
        return (std::max)(best, from);
    };
    // --- an avenue's median runs on into the junction as far as the lanes beside it run straight (raised, its
    // nose a few metres short of the turns, then a painted yellow tip): the turning traffic kept apart from the
    // oncoming lanes, a refuge for walkers; else only the short nose at the mouth ---
    std::vector<float> med_end(static_cast<std::size_t>(n), 0.f);
    std::vector<std::vector<V2>> isl_polys; // (the islands laid below: lines stop short of them)
    std::vector<char> isl_raised;            // (each of them raised, else painted)
    for (int i = 0; i < n; ++i) {
        const Arm& A = arms[static_cast<std::size_t>(i)];
        if (!A.median) continue;
        const float D_old = (std::min)(4.f, 0.4f * vlen(A.E - C));
        if (D_old < 0.5f) continue;
        if (ring) {
            // (a roundabout's mouth: the median closed by its nose, short of the ring, where it covers the zebra;
            // the splitter island goes on from there)
            if (!med_zebra[static_cast<std::size_t>(i)]) continue;
            const float Dr = nose_max[static_cast<std::size_t>(i)];
            build_median(i, Dr);
            med_end[static_cast<std::size_t>(i)] = Dr;
            continue;
        }
        float D = D_old, Dp = 0.f;
        if (prm.median_ext) {
            float De = clear_depth(i, A.med_l, A.med_r, 0.f, vlen(A.E - C));
            // (and short of the kerbs: a road at a sharp angle beside it closes in)
            for (float dd = D_old; dd < De; dd += 0.25f)
                if (clearance(A.xy(A.med_l) - A.d * dd) < 2.f || clearance(A.xy(A.med_r) - A.d * dd) < 2.f) {
                    De = dd;
                    break;
                }
            if (De - 4.f > D_old) D = De - 4.f;
            if (De - 0.4f - D > 1.5f) Dp = De - 0.4f;
        }
        build_median(i, D);
        med_end[static_cast<std::size_t>(i)] = (std::max)(D, Dp);
        if (Dp > D) {
            // the painted tip: from under the nose to a point, yellow hatching in a yellow frame
            const float um = 0.5f * (A.med_l + A.med_r), hw0 = 0.5f * (A.med_r - A.med_l);
            std::vector<V2> poly;
            const int ns = 10;
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == i;
            const float da = (std::max)(D + 0.05f, zeb ? zone_end(i) + 0.2f : 0.f); // (off the nose, off the zebra)
            if (Dp - da < 1.5f) continue;
            for (int k = 0; k <= ns; ++k) {
                const float f = static_cast<float>(k) / ns;
                poly.push_back(A.xy(um - hw0 * std::sqrt(1.f - f * f) * 0.999f) - A.d * (da + (Dp - da) * f));
            }
            for (int k = ns - 1; k >= 0; --k) {
                const float f = static_cast<float>(k) / ns;
                poly.push_back(A.xy(um + hw0 * std::sqrt(1.f - f * f) * 0.999f) - A.d * (da + (Dp - da) * f));
            }
            float ar = 0.f;
            for (std::size_t k = 0; k < poly.size(); ++k) ar += cross(poly[k], poly[(k + 1) % poly.size()]);
            if (ar < 0.f) std::reverse(poly.begin(), poly.end());
            const auto tris = ear_clip(poly);
            const int my = gen_mat("yhatch"), mb = gen_mat("yellow");
            const V2 hd = unit(A.d + A.r);
            std::vector<std::uint32_t> vv;
            for (const auto& q : poly) vv.push_back(mo.vert(q.x, q.y, z_top(q) + 0.021f, dot(q - C, hd) / 1.2f, 0.5f));
            for (const auto& tr : tris)
                tri_up(vv[static_cast<std::size_t>(tr[0])], vv[static_cast<std::size_t>(tr[1])], vv[static_cast<std::size_t>(tr[2])], my);
            std::vector<V2> frame(poly.begin(), poly.end());
            for (auto& q : frame) q = q + unit(A.xy(um) - A.d * (0.5f * (da + Dp)) - q) * 0.1f;
            frame.push_back(frame.front());
            paint_strip(frame, 0.08f, 0.024f, mb, 0.3f);
        }
    }
    // the yellow box's outline (worked out before the islands, which keep off it)
    std::vector<V2> box_poly;
    if (prm.yellow_box && !circ && n >= 3) {
        // the plate's own outline (kerb to kerb), cut off at each mouth past its zebra / stop line
        std::vector<V2> poly = bnd;
        for (int i = 0; i < n && poly.size() >= 3; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == i;
            // (past the zebra and the road's own throat: the box only over the middle, where the ways cross)
            const float th = throat[static_cast<std::size_t>(i)];
            const float dep = (std::max)(zeb ? zone_end(i) + 0.4f : 1.2f,
                                         th < kThroat - 0.01f ? th - 0.3f : 0.f);
            // (an avenue: past its median's nose too)
            const float dep_m = A.median ? med_end[static_cast<std::size_t>(i)] + 0.5f : 0.f;
            const float dep2 = (std::max)(dep, dep_m);
            auto inside = [&](V2 q) { return -dot(q - A.E, A.d) - dep2; }; // >= 0 kept
            std::vector<V2> cut;
            for (std::size_t k = 0; k < poly.size(); ++k) {
                const V2 a = poly[k], b = poly[(k + 1) % poly.size()];
                const float fa = inside(a), fb = inside(b);
                if (fa >= 0.f) cut.push_back(a);
                if ((fa >= 0.f) != (fb >= 0.f)) cut.push_back(a + (b - a) * (fa / (fa - fb)));
            }
            poly.swap(cut);
        }
        // a little in from the kerbs
        {
            // (densified first: a chord between two points pulled in off a curved kerb cut over the corner)
            std::vector<V2> dp;
            for (std::size_t k = 0; k < poly.size(); ++k) {
                const V2 a = poly[k], b = poly[(k + 1) % poly.size()];
                const int ns = (std::max)(1, static_cast<int>(std::ceil(vlen(b - a) / 0.5f)));
                for (int s2 = 0; s2 < ns; ++s2) dp.push_back(a + (b - a) * (static_cast<float>(s2) / ns));
            }
            poly.swap(dp);
            // (each point pushed straight off the plate's edge, to 0.55 m in; one on the edge itself square to it - towards the
            // middle it slid along a long straight kerb and the frame ran half under the sidewalk - and off the next edge too)
            for (auto& q : poly)
                for (int pass = 0; pass < 3; ++pass) {
                    float dm = 1e9f;
                    V2 nearest{q}, along{1.f, 0.f};
                    auto seg = [&](V2 a, V2 b) {
                        const V2 ab = b - a;
                        if (dot(ab, ab) < 1e-6f) return;
                        const float tt = (std::clamp)(dot(q - a, ab) / dot(ab, ab), 0.f, 1.f);
                        const V2 pr = a + ab * tt;
                        if (vlen(q - pr) < dm) {
                            dm = vlen(q - pr);
                            nearest = pr;
                            along = unit(ab);
                        }
                    };
                    for (std::size_t k = 0; k < bnd.size(); ++k) seg(bnd[k], bnd[(k + 1) % bnd.size()]);
                    for (const auto& kp : kerb_pl) // (the kerbs as laid: a corner moved out is not on the outline)
                        for (std::size_t k = 0; k + 1 < kp.size(); ++k) seg(kp[k], kp[k + 1]);
                    if (dm > 0.54f) break;
                    q = nearest + (dm > 2e-3f ? unit(q - nearest) : V2{-along.y, along.x}) * 0.55f; // (the asphalt on their left)
                }
        }
        // a slip lane (and its island) left outside: cut along the slip lane's inner edge from road to road
        auto lanes_cnt = [&](const Arm& a, bool in) {
            std::vector<const LaneDesc*> v;
            for (const auto& ln : a.lanes)
                if (ln.typ == 0 && (in ? (ln.in && !ln.out) : (ln.out && !ln.in))) v.push_back(&ln);
            std::sort(v.begin(), v.end(), [&](const LaneDesc* x, const LaneDesc* y) { return in ? (-sigma * x->u > -sigma * y->u) : (sigma * x->u > sigma * y->u); });
            return v;
        };
        for (const auto& [fa, tb] : slip_pairs) {
            if (poly.size() < 3) break;
            const Arm& A = arms[static_cast<std::size_t>(fa)];
            const Arm& B = arms[static_cast<std::size_t>(tb)];
            const auto ia_l = lanes_cnt(A, true), ob_l = lanes_cnt(B, false);
            if (ia_l.empty() || ob_l.empty()) continue;
            // (the edge of the kerb lane toward the other lanes, a little over)
            const float sa = ia_l.size() > 1 ? (ia_l[1]->u > ia_l[0]->u ? 1.f : -1.f) : (A.road_r - ia_l[0]->u > ia_l[0]->u - A.road_l ? 1.f : -1.f);
            const float sb = ob_l.size() > 1 ? (ob_l[1]->u > ob_l[0]->u ? 1.f : -1.f) : (B.road_r - ob_l[0]->u > ob_l[0]->u - B.road_l ? 1.f : -1.f);
            const V2 qa = A.xy(ia_l[0]->u + sa * (0.5f * ia_l[0]->width + 0.4f)) - A.d * 2.f;
            const V2 qb = B.xy(ob_l[0]->u + sb * (0.5f * ob_l[0]->width + 0.4f)) - B.d * 2.f;
            V2 nrm = right_of(unit(qb - qa));
            if (dot(C - qa, nrm) < 0.f) nrm = nrm * -1.f;
            auto keep = [&](V2 q) { return dot(q - qa, nrm); };
            std::vector<V2> cut;
            for (std::size_t k = 0; k < poly.size(); ++k) {
                const V2 a = poly[k], b = poly[(k + 1) % poly.size()];
                const float fa2 = keep(a), fb2 = keep(b);
                if (fa2 >= 0.f) cut.push_back(a);
                if ((fa2 >= 0.f) != (fb2 >= 0.f)) cut.push_back(a + (b - a) * (fa2 / (fa2 - fb2)));
            }
            poly.swap(cut);
        }
        if (poly.size() >= 3) box_poly = poly;
    }
    // --- refuges ("placetas"): a big crossing leaves room on the plate that no car link uses (between the turns
    // of a wide or slanted crossing): a raised island there, sidewalk on top and a kerb round it, where people
    // wait half way over ---
    // Up to the mouths (turn_islands): an island between a turn and the other lanes - it parts the turning
    // traffic from the rest where the roads are far apart (a channelizing island). Where there is less room, or
    // asked so, a painted island instead: hatching in a white frame (an area no vehicle should use).
    const int isl_style = (std::clamp)(prm.island_style, 0, 2);
    if (!ring && n >= 3 && prm.refuges && (prm.sidewalks || isl_style == 2)) {
        struct Smp {
            V2 p;
            float hw;
        };
        std::vector<Smp> cars;
        for (const auto& jp : res.paths) {
            if (jp.typ != 0) continue;
            JunctionPath w = jp;
            w.x += C.x;
            w.y += C.y;
            std::vector<V2> pts;
            path_points(w, pts);
            for (const auto& q : pts) cars.push_back({q, 0.5f * jp.width});
        }
        // the car samples in buckets of a few metres: "clear of every car link" asks only the buckets round the point
        // (every free test went through all the samples of all the links - a big crossing's island grid made the
        // generator take hundreds of milliseconds on the editor's frame)
        constexpr float kCarBucket = 3.f;
        float cb_x0 = 1e9f, cb_y0 = 1e9f, cb_x1 = -1e9f, cb_y1 = -1e9f, car_hw_max = 0.f;
        for (const auto& s : cars) {
            cb_x0 = (std::min)(cb_x0, s.p.x);
            cb_y0 = (std::min)(cb_y0, s.p.y);
            cb_x1 = (std::max)(cb_x1, s.p.x);
            cb_y1 = (std::max)(cb_y1, s.p.y);
            car_hw_max = (std::max)(car_hw_max, s.hw);
        }
        const int cb_w = cars.empty() ? 0 : static_cast<int>((cb_x1 - cb_x0) / kCarBucket) + 1;
        const int cb_h = cars.empty() ? 0 : static_cast<int>((cb_y1 - cb_y0) / kCarBucket) + 1;
        std::vector<std::vector<std::uint32_t>> car_buckets(static_cast<std::size_t>(cb_w) * static_cast<std::size_t>(cb_h));
        for (std::size_t k = 0; k < cars.size(); ++k) {
            const int bx = static_cast<int>((cars[k].p.x - cb_x0) / kCarBucket), by = static_cast<int>((cars[k].p.y - cb_y0) / kCarBucket);
            car_buckets[static_cast<std::size_t>(by) * static_cast<std::size_t>(cb_w) + static_cast<std::size_t>(bx)].push_back(
                static_cast<std::uint32_t>(k));
        }
        auto near_car = [&](V2 q, float car_margin) {
            if (cars.empty()) return false;
            const float reach = car_hw_max + car_margin;
            const int bx0 = (std::max)(0, static_cast<int>(std::floor((q.x - reach - cb_x0) / kCarBucket)));
            const int by0 = (std::max)(0, static_cast<int>(std::floor((q.y - reach - cb_y0) / kCarBucket)));
            const int bx1 = (std::min)(cb_w - 1, static_cast<int>(std::floor((q.x + reach - cb_x0) / kCarBucket)));
            const int by1 = (std::min)(cb_h - 1, static_cast<int>(std::floor((q.y + reach - cb_y0) / kCarBucket)));
            for (int by = by0; by <= by1; ++by)
                for (int bx = bx0; bx <= bx1; ++bx)
                    for (const auto k : car_buckets[static_cast<std::size_t>(by) * static_cast<std::size_t>(cb_w) + static_cast<std::size_t>(bx)]) {
                        const auto& s = cars[k];
                        if (vlen(q - s.p) < s.hw + car_margin) return true;
                    }
            return false;
        };
        // free: well inside the plate, clear of every car link, and past the zebras / stop lines of each mouth
        // how far in from each mouth an island may start: past the zebra (its ramp) / the stop line
        std::vector<float> keep_out(static_cast<std::size_t>(n), 6.f);
        for (int i = 0; i < n; ++i) {
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == i;
            const float zend = zeb ? zone_end(i) : 0.65f;
            keep_out[static_cast<std::size_t>(i)] = ring ? zend + 0.3f : prm.turn_islands ? zend + 0.5f : (std::max)(6.f, zend + 0.5f);
        }
        auto in_box = [&](V2 q) { // (in the yellow box, or within 0.7 m of its frame)
            if (box_poly.size() < 3) return false;
            bool in = false;
            float dm = 1e9f;
            for (std::size_t i = 0, j = box_poly.size() - 1; i < box_poly.size(); j = i++) {
                const V2 a = box_poly[i], b = box_poly[j];
                if ((a.y > q.y) != (b.y > q.y) && q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x) in = !in;
                const V2 ab = b - a;
                const float tt = (std::clamp)(dot(q - a, ab) / (std::max)(dot(ab, ab), 1e-6f), 0.f, 1.f);
                dm = (std::min)(dm, vlen(q - (a + ab * tt)));
            }
            return in || dm < 0.7f;
        };
        auto free_at = [&](V2 q, float car_margin, float kerb_margin) {
            // (the same tests as always, cheapest first: the kerb distance walks every kerb segment, so it comes last)
            if (ring && vlen(q - C) < Ro + 1.2f) return false; // (a roundabout: only out in the mouths, a splitter)
            for (int i = 0; i < n; ++i) {
                const Arm& A = arms[static_cast<std::size_t>(i)];
                const float u = dot(q - A.E, A.r), dep = -dot(q - A.E, A.d);
                if (u > A.road_l - 1.f && u < A.road_r + 1.f && dep < keep_out[static_cast<std::size_t>(i)]) return false;
            }
            for (int i = 0; i < n; ++i) {
                // (off a median run on into the junction)
                const Arm& A = arms[static_cast<std::size_t>(i)];
                if (!A.median || med_end[static_cast<std::size_t>(i)] <= 0.f) continue;
                const float u = dot(q - A.E, A.r), dep = -dot(q - A.E, A.d);
                if (u > A.med_l - 1.f && u < A.med_r + 1.f && dep < med_end[static_cast<std::size_t>(i)] + 1.f) return false;
            }
            if (near_car(q, car_margin)) return false;
            if (in_box(q)) return false;
            if (in_zebra(q, 0.35f, false)) return false; // (a zebra over the islands runs over them)
            if (clearance(q) < kerb_margin) return false;
            return true;
        };
        // (painted islands may be smaller and come closer to the lanes)
        const bool may_paint = isl_style != 1;
        // (a car link keeps its own width and half a metre either side: the rest of the plate may be island)
        // (and well off the kerbs: an island along a sidewalk with a gutter between is no island)
        const float grid_car = 0.5f, grid_kerb = may_paint ? 1.6f : 2.f;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& q : bnd) {
            x0 = (std::min)(x0, q.x);
            y0 = (std::min)(y0, q.y);
            x1 = (std::max)(x1, q.x);
            y1 = (std::max)(y1, q.y);
        }
        constexpr float kCell = 0.5f;
        const int gw = (std::min)(400, static_cast<int>((x1 - x0) / kCell) + 1);
        const int gh = (std::min)(400, static_cast<int>((y1 - y0) / kCell) + 1);
        std::vector<std::uint8_t> fr(static_cast<std::size_t>(gw * gh), 0);
        auto cell_p = [&](int ix, int iy) { return V2{x0 + (static_cast<float>(ix) + 0.5f) * kCell, y0 + (static_cast<float>(iy) + 0.5f) * kCell}; };
        for (int iy = 0; iy < gh; ++iy)
            for (int ix = 0; ix < gw; ++ix)
                fr[static_cast<std::size_t>(iy * gw + ix)] = free_at(cell_p(ix, iy), grid_car, grid_kerb) ? 1 : 0;
        std::vector<int> comp(fr.size(), -1);
        int ncomp = 0;
        for (std::size_t s0 = 0; s0 < fr.size(); ++s0) {
            if (!fr[s0] || comp[s0] >= 0) continue;
            std::vector<int> stack{static_cast<int>(s0)};
            std::vector<V2> cells;
            comp[s0] = ncomp;
            while (!stack.empty()) {
                const int c = stack.back();
                stack.pop_back();
                const int cx_ = c % gw, cy_ = c / gw;
                cells.push_back(cell_p(cx_, cy_));
                const int nb4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (const auto& o : nb4) {
                    const int nx = cx_ + o[0], ny = cy_ + o[1];
                    if (nx < 0 || ny < 0 || nx >= gw || ny >= gh) continue;
                    const int ni = ny * gw + nx;
                    if (!fr[static_cast<std::size_t>(ni)] || comp[static_cast<std::size_t>(ni)] >= 0) continue;
                    comp[static_cast<std::size_t>(ni)] = ncomp;
                    stack.push_back(ni);
                }
            }
            ++ncomp;
            if (static_cast<float>(cells.size()) * kCell * kCell < (may_paint ? 4.f : 10.f)) continue; // too small
            // the island: the free cells' hull, shrunk until its whole edge is clear, corners rounded
            std::sort(cells.begin(), cells.end(), [](V2 a, V2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
            std::vector<V2> h;
            for (int pass = 0; pass < 2; ++pass) {
                const std::size_t base = h.size();
                for (std::size_t i = 0; i < cells.size(); ++i) {
                    const V2 q = pass == 0 ? cells[i] : cells[cells.size() - 1 - i];
                    while (h.size() >= base + 2 && cross(h[h.size() - 1] - h[h.size() - 2], q - h[h.size() - 2]) <= 0.f)
                        h.pop_back();
                    h.push_back(q);
                }
                h.pop_back();
            }
            if (h.size() < 3) continue;
            V2 cen{0.f, 0.f};
            for (const auto& q : cells) cen = cen + q;
            cen = cen * (1.f / static_cast<float>(cells.size()));
            auto edge_clear = [&](const std::vector<V2>& poly, float cm, float km) {
                for (std::size_t i = 0; i < poly.size(); ++i) {
                    const V2 a = poly[i], b = poly[(i + 1) % poly.size()];
                    const int ns = (std::max)(1, static_cast<int>(vlen(b - a) / 0.25f));
                    for (int k = 0; k <= ns; ++k)
                        if (!free_at(a + (b - a) * (static_cast<float>(k) / static_cast<float>(ns)), cm, km)) return false;
                }
                return true;
            };
            auto shrink_to = [&](float cm, float km) {
              std::vector<V2> isl;
              for (float f = 1.f; f > 0.45f; f -= 0.08f) {
                std::vector<V2> poly;
                for (const auto& q : h) poly.push_back(cen + (q - cen) * f);
                for (int it = 0; it < 2; ++it) { // Chaikin: rounded corners
                    std::vector<V2> sm;
                    for (std::size_t i = 0; i < poly.size(); ++i) {
                        const V2 a = poly[i], b = poly[(i + 1) % poly.size()];
                        sm.push_back(a * 0.75f + b * 0.25f);
                        sm.push_back(a * 0.25f + b * 0.75f);
                    }
                    poly.swap(sm);
                }
                if (edge_clear(poly, cm, km)) {
                    isl = poly;
                    break;
                }
              }
              return isl;
            };
            auto area_of = [](const std::vector<V2>& poly) {
                float a = 0.f;
                for (std::size_t i = 0; i < poly.size(); ++i) a += cross(poly[i], poly[(i + 1) % poly.size()]);
                return 0.5f * a;
            };
            // raised where it is big enough to stand on (auto: 12 m2), else painted (3 m2 at least)
            std::vector<V2> isl;
            bool painted = false;
            if (isl_style != 2 && prm.sidewalks) {
                isl = shrink_to(0.5f, 2.f);
                if (isl.size() < 3 || std::fabs(area_of(isl)) < (isl_style == 1 ? 5.f : 8.f)) isl.clear();
            }
            if (isl.empty() && may_paint) {
                isl = shrink_to(0.45f, 1.6f);
                painted = true;
                if (isl.size() < 3 || std::fabs(area_of(isl)) < 3.f) isl.clear();
            }
            if (isl.size() < 3) continue;
            if (area_of(isl) < 0.f) std::reverse(isl.begin(), isl.end()); // anticlockwise
            if (painted) {
                // hatching at 45 degrees to the island's long side, in a white frame
                std::size_t ia = 0, ib = 0;
                float best = -1.f;
                for (std::size_t a = 0; a < isl.size(); ++a)
                    for (std::size_t b = a + 1; b < isl.size(); ++b)
                        if (vlen(isl[b] - isl[a]) > best) {
                            best = vlen(isl[b] - isl[a]);
                            ia = a;
                            ib = b;
                        }
                const V2 ax = unit(isl[ib] - isl[ia]);
                const V2 hd = unit(ax + right_of(ax)); // (45 degrees)
                const int mh = gen_mat("hatch"), mz = gen_mat("zebra");
                V2 c2{0.f, 0.f};
                for (const auto& q : isl) c2 = c2 + q;
                c2 = c2 * (1.f / static_cast<float>(isl.size()));
                const std::uint32_t vc = mo.vert(c2.x, c2.y, z_top(c2) + 0.02f, dot(c2 - C, hd) / 1.6f, 0.5f);
                for (std::size_t k = 0; k < isl.size(); ++k) {
                    const V2 a = isl[k], b = isl[(k + 1) % isl.size()];
                    const std::uint32_t va = mo.vert(a.x, a.y, z_top(a) + 0.02f, dot(a - C, hd) / 1.6f, 0.f);
                    const std::uint32_t vb2 = mo.vert(b.x, b.y, z_top(b) + 0.02f, dot(b - C, hd) / 1.6f, 1.f);
                    tri_up(vc, va, vb2, mh);
                }
                std::vector<V2> ring_pl;
                for (std::size_t k = 0; k <= isl.size(); ++k) {
                    const V2 q = isl[k % isl.size()];
                    ring_pl.push_back(q + unit(c2 - q) * 0.08f);
                }
                paint_strip(ring_pl, 0.08f, 0.023f, mz, 0.3f);
                isl_polys.push_back(isl);
                isl_raised.push_back(0);
                ++res.painted_islands;
                continue;
            }
            const float kh = 0.15f;
            const std::size_t nb = isl.size();
            std::vector<std::uint32_t> bot(nb), top(nb);
            float acc = 0.f;
            for (std::size_t i = 0; i < nb; ++i) {
                const float z = z_road(isl[i]);
                const V2 q = isl[i] - C;
                top[i] = mo.vert(isl[i].x, isl[i].y, z + kh, dot(q, tex_r) * ssu, dot(q, tex_d) * ssv);
                if (i) acc += vlen(isl[i] - isl[i - 1]);
                float ku = 0.f, kv = 0.f;
                kerb_uv(acc, 0.f, kh, ku, kv);
                bot[i] = mo.vert(isl[i].x, isl[i].y, z, ku, kv);
                kerb_uv(acc, 1.f, kh, ku, kv);
                mo.vert(isl[i].x, isl[i].y, z + kh, ku, kv); // bot[i] + 1: the kerb top (uv along)
            }
            const V2 qc = cen - C;
            const std::uint32_t vc = mo.vert(cen.x, cen.y, z_road(cen) + kh, dot(qc, tex_r) * ssu, dot(qc, tex_d) * ssv);
            for (std::size_t i = 0; i < nb; ++i) mo.tri(vc, top[i], top[(i + 1) % nb], kMatIsland);
            for (std::size_t i = 0; i < nb; ++i) {
                const std::size_t j = (i + 1) % nb;
                mo.tri(bot[i], bot[j], bot[j] + 1, kMatIslandKerb);
                mo.tri(bot[i], bot[j] + 1, bot[i] + 1, kMatIslandKerb);
            }
            // a white frame painted round it on the road (the island's buffer, seen from afar)
            if (prm.island_frames) {
                std::vector<V2> fr;
                for (std::size_t i = 0; i <= nb; ++i) {
                    const V2 q = isl[i % nb];
                    fr.push_back(q + unit(q - cen) * 0.45f);
                }
                paint_strip(fr, 0.08f, 0.022f, gen_mat("zebra"), 0.3f);
            }
            isl_polys.push_back(isl);
            isl_raised.push_back(1);
            ++res.refuges;
        }
    }
    // --- a roundabout's splitter islands: in each mouth, between the way in and the way out, from past the zebra
    // to the ring - as wide as the two leave room (a raised teardrop where it is wide enough to wait on, else
    // painted): the entering traffic is bent off the straight, walkers cross in two halves ---
    if (ring && prm.splitters && n >= 2) {
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_of(A, true, 0), outs = lanes_of(A, false, 0);
            if (ins.empty() || outs.empty()) continue;
            // the line between the two ways
            float ui = 0.f, uo = 0.f;
            for (const auto* l : ins) ui += l->u;
            for (const auto* l : outs) uo += l->u;
            ui /= static_cast<float>(ins.size());
            uo /= static_cast<float>(outs.size());
            const LaneDesc* li_in = ins.back();  // (the lanes by the middle)
            const LaneDesc* li_out = outs.back();
            const float uc = 0.5f * (li_in->u + li_out->u);
            (void)ui;
            (void)uo;
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == ia;
            const float d0 = zeb ? zone_end(ia) + 0.3f : 0.8f;
            std::vector<std::pair<float, float>> prof; // (depth, half width free)
            for (float dep = d0; dep < vlen(A.E - C); dep += 0.25f) {
                const V2 q = A.xy(uc) - A.d * dep;
                if (vlen(q - C) < Ro + 0.6f) break;
                float w = 2.5f;
                for (const auto& sm : car_smp) {
                    const float dd = vlen(sm.p - q) - sm.hw - 0.4f;
                    if (dd < w) w = dd;
                }
                w = (std::min)(w, vlen(q - C) - Ro - 0.5f);
                prof.push_back({dep, w});
            }
            // the longest stretch at least 0.3 m either side
            std::size_t b0 = 0, b1 = 0, s0 = 0;
            for (std::size_t k = 0; k <= prof.size(); ++k) {
                if (k == prof.size() || prof[k].second < 0.3f) {
                    if (k - s0 > b1 - b0) {
                        b0 = s0;
                        b1 = k;
                    }
                    s0 = k + 1;
                }
            }
            if (b1 - b0 < 12) continue; // (3 m at least)
            float wmax = 0.f;
            for (std::size_t k = b0; k < b1; ++k) wmax = (std::max)(wmax, prof[k].second);
            const float len = prof[b1 - 1].first - prof[b0].first;
            std::vector<V2> poly;
            const std::size_t m = b1 - b0;
            auto half = [&](std::size_t k) {
                // (rounded at both ends)
                const float f = static_cast<float>(k - b0) / static_cast<float>(m - 1);
                const float round = std::sqrt((std::max)(0.f, 1.f - std::pow(2.f * f - 1.f, 8.f)));
                return (std::min)(prof[k].second, 1.6f) * (0.35f + 0.65f * round);
            };
            for (std::size_t k = b0; k < b1; ++k) poly.push_back(A.xy(uc - half(k)) - A.d * prof[k].first);
            for (std::size_t k = b1; k-- > b0;) poly.push_back(A.xy(uc + half(k)) - A.d * prof[k].first);
            float ar = 0.f;
            for (std::size_t k = 0; k < poly.size(); ++k) ar += cross(poly[k], poly[(k + 1) % poly.size()]);
            if (ar < 0.f) std::reverse(poly.begin(), poly.end());
            const auto tris = ear_clip(poly);
            if (tris.empty()) continue;
            const bool raised = prm.sidewalks && isl_style != 2 && wmax >= 0.9f && len >= 4.f;
            if (raised) {
                const float kh = 0.15f;
                const std::size_t nb = poly.size();
                std::vector<std::uint32_t> top(nb), bot(nb);
                float acc = 0.f;
                for (std::size_t i = 0; i < nb; ++i) {
                    const float z = z_road(poly[i]);
                    const V2 q = poly[i] - C;
                    top[i] = mo.vert(poly[i].x, poly[i].y, z + kh, dot(q, tex_r) * ssu, dot(q, tex_d) * ssv);
                    if (i) acc += vlen(poly[i] - poly[i - 1]);
                    float ku = 0.f, kv = 0.f;
                    kerb_uv(acc, 0.f, kh, ku, kv);
                    bot[i] = mo.vert(poly[i].x, poly[i].y, z, ku, kv);
                    kerb_uv(acc, 1.f, kh, ku, kv);
                    mo.vert(poly[i].x, poly[i].y, z + kh, ku, kv); // bot[i] + 1
                }
                for (const auto& tr : tris)
                    mo.tri(top[static_cast<std::size_t>(tr[0])], top[static_cast<std::size_t>(tr[1])], top[static_cast<std::size_t>(tr[2])], kMatIsland);
                for (std::size_t i = 0; i < nb; ++i) {
                    const std::size_t j = (i + 1) % nb;
                    mo.tri(bot[i], bot[j], bot[j] + 1, kMatIslandKerb);
                    mo.tri(bot[i], bot[j] + 1, bot[i] + 1, kMatIslandKerb);
                }
                ++res.refuges;
            } else {
                const int mh = gen_mat("hatch"), mz = gen_mat("zebra");
                const V2 hd = unit(A.d + A.r);
                std::vector<std::uint32_t> vv;
                for (const auto& q : poly) vv.push_back(mo.vert(q.x, q.y, z_top(q) + 0.02f, dot(q - C, hd) / 1.6f, 0.5f));
                for (const auto& tr : tris)
                    tri_up(vv[static_cast<std::size_t>(tr[0])], vv[static_cast<std::size_t>(tr[1])], vv[static_cast<std::size_t>(tr[2])], mh);
                V2 c2{0.f, 0.f};
                for (const auto& q : poly) c2 = c2 + q;
                c2 = c2 * (1.f / static_cast<float>(poly.size()));
                std::vector<V2> fr;
                for (std::size_t k = 0; k <= poly.size(); ++k) {
                    const V2 q = poly[k % poly.size()];
                    fr.push_back(q + unit(c2 - q) * 0.08f);
                }
                paint_strip(fr, 0.08f, 0.023f, mz, 0.3f);
                ++res.painted_islands;
            }
            isl_polys.push_back(poly);
            isl_raised.push_back(raised ? 1 : 0);
        }
    }
    // --- the islands there are in reality (JunctionParams::real_islands): each as far as no vehicle goes over it, off the kerbs
    // and (but for the mapped ones) the zebras; up against an island the streets leave there anyway, the two make one ---
    for (const auto& ri : prm.real_islands) {
        if (ri.x.size() < 3 || ri.x.size() != ri.y.size()) continue;
        std::vector<PlatePt> rim;
        V2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
        for (std::size_t k = 0; k < ri.x.size(); ++k) {
            rim.push_back({ri.x[k], ri.y[k]});
            lo = {(std::min)(lo.x, ri.x[k]), (std::min)(lo.y, ri.y[k])};
            hi = {(std::max)(hi.x, ri.x[k]), (std::max)(hi.y, ri.y[k])};
        }
        const auto close_by = [&](V2 q, float m) { return q.x > lo.x - m && q.x < hi.x + m && q.y > lo.y - m && q.y < hi.y + m; };
        std::vector<CarSmp> cars;
        for (const auto& s : car_smp)
            if (close_by(s.p, s.hw + 2.f)) cars.push_back(s);
        // (how far from a line, and which side of a closed one: + outside)
        const auto off_line = [](const std::vector<V2>& pl, bool closed, V2 p) {
            float best = 1e9f;
            for (std::size_t j = closed ? 0 : 1; j < pl.size(); ++j) {
                const V2 a = pl[j > 0 ? j - 1 : pl.size() - 1], e = pl[j] - a;
                const float l2 = dot(e, e), t = l2 > 1e-8f ? (std::clamp)(dot(p - a, e) / l2, 0.f, 1.f) : 0.f;
                best = (std::min)(best, vlen(p - a - e * t));
            }
            return best;
        };
        const auto within = [](const std::vector<V2>& pl, V2 p) {
            bool in = false;
            for (std::size_t i = 0, j = pl.size() - 1; i < pl.size(); j = i++)
                if ((pl[i].y > p.y) != (pl[j].y > p.y) && p.x < (pl[j].x - pl[i].x) * (p.y - pl[i].y) / (pl[j].y - pl[i].y) + pl[i].x) in = !in;
            return in;
        };
        const auto room = [&](float x, float y) {
            const V2 p{x, y};
            float m = 4.f;
            for (const auto& s : cars) m = (std::min)(m, vlen(p - s.p) - s.hw - 0.35f);
            if (m < -1.f) return m;
            float edge = 1e9f;
            for (std::size_t k = 0; k < kerbs.size(); ++k) edge = (std::min)(edge, off_line(kerb_pl[k], false, p));
            m = (std::min)(m, within(bnd, p) ? edge - 0.3f : -0.3f - (std::min)(edge, 1.f));
            for (const auto& h : isles) {
                const float d = off_line(h, true, p);
                m = (std::min)(m, within(h, p) ? -d : d + 0.02f);
            }
            for (const auto& h : isl_polys) {
                const float d = off_line(h, true, p);
                m = (std::min)(m, within(h, p) ? -d : d - 0.3f);
            }
            // (a mapped one stands under its zebra too, as the refuges do: the stripes stop at it)
            for (const auto& zb : zebras) {
                if (ri.mapped) break;
                const auto i = static_cast<std::size_t>(zb.arm);
                const float u = dot(p - arms[i].E, arms[i].r), dep = -dot(p - arms[i].E, arms[i].d);
                if (u > kerb_u(zb.arm, dep, true) && u < kerb_u(zb.arm, dep, false)) m = (std::min)(m, std::fabs(dep - zmid(i, u)) - 0.5f * zlen[i] - 0.15f);
            }
            for (std::size_t i = 0; i < arms.size(); ++i) {
                const Arm& A = arms[i];
                if (!A.median || med_end[i] <= 0.f) continue;
                const float u = dot(p - A.E, A.r), dep = -dot(p - A.E, A.d);
                m = (std::min)(m, (std::max)({A.med_l - u, u - A.med_r, dep - med_end[i]}) - 0.3f);
            }
            return m;
        };
        for (const auto& left : plate_carve(rim, room, 2.f)) {
            std::vector<V2> isl;
            for (const auto& q : left) isl.push_back({q.x, q.y});
            if (ri.raised) {
                raise({isl.rbegin(), isl.rend()}, std::vector<char>(isl.size(), 1), 0.15f, ri.green ? 1 : 0);
                ++res.refuges;
            } else {
                const int mh = gen_mat("hatch"), mz = gen_mat("zebra");
                const V2 hd = unit(tex_r + tex_d);
                for_cells(isl, 3.f, [&](const std::vector<V2>& c) {
                    std::vector<std::uint32_t> v;
                    for (const auto& q : c) v.push_back(mo.vert(q.x, q.y, z_top(q) + 0.02f, dot(q - C, hd) / 1.6f, 0.5f));
                    for (std::size_t k = 1; k + 1 < v.size(); ++k) tri_up(v[0], v[k], v[k + 1], mh);
                });
                std::vector<V2> frame = isl;
                frame.push_back(isl.front());
                paint_strip(frame, 0.08f, 0.023f, mz, 0.3f);
                ++res.painted_islands;
            }
            isl_polys.push_back(std::move(isl));
            isl_raised.push_back(ri.raised ? 1 : 0);
        }
    }
    // Britain: the yellow keep-left posts, on the end of an island towards who drives in, and of a median towards who drives out
    if (prm.british) {
        const auto post = [&](V2 at, V2 face, float z) {
            const V2 r = right_of(face * -1.f); // (of who looks at it)
            const auto quad = [&](V2 o, float x0, float x1, float z0, float z1, V2 ax, const char* kind) {
                std::uint32_t v[4];
                const float xs[4] = {x0, x1, x1, x0}, zs[4] = {z0, z0, z1, z1};
                for (int k = 0; k < 4; ++k) v[k] = mo.vert(o.x + ax.x * xs[k], o.y + ax.y * xs[k], zs[k], 0.5f, 0.5f);
                const int m = gen_mat(kind);
                mo.tri(v[0], v[1], v[2], m), mo.tri(v[0], v[2], v[3], m);
            };
            const V2 back = face * -1.f;
            quad(at + face * 0.08f, -0.16f, 0.16f, z, z + 1.05f, r, "gbyellow");
            quad(at + back * 0.08f, -0.16f, 0.16f, z, z + 1.05f, r * -1.f, "gbyellow");
            quad(at + r * 0.16f, -0.08f, 0.08f, z, z + 1.05f, back, "gbblack");
            quad(at + r * -0.16f, -0.08f, 0.08f, z, z + 1.05f, face, "gbblack");
            const V2 o = at + face * 0.085f, w = at + face * 0.09f;
            const auto fan = [&](V2 base, const std::vector<std::pair<float, float>>& p, const char* kind) { // (anticlockwise as seen)
                std::vector<std::uint32_t> v;
                for (const auto& [x, y] : p) v.push_back(mo.vert(base.x + r.x * x, base.y + r.y * x, z + 0.86f + y, 0.5f, 0.5f));
                const int m = gen_mat(kind);
                for (std::size_t k = 1; k + 1 < v.size(); ++k) mo.tri(v[0], v[k], v[k + 1], m);
            };
            std::vector<std::pair<float, float>> disc;
            for (int k = 0; k < 14; ++k) disc.push_back({0.14f * std::cos(static_cast<float>(k) * 0.4488f), 0.14f * std::sin(static_cast<float>(k) * 0.4488f)});
            fan(o, disc, "gbblue");
            fan(w, {{-0.045f, -0.015f}, {-0.015f, -0.045f}, {0.085f, 0.055f}, {0.055f, 0.085f}}, "gbwhite"); // its arrow, down to the left
            fan(w, {{-0.09f, -0.09f}, {0.02f, -0.08f}, {-0.08f, 0.02f}}, "gbwhite");
        };
        for (std::size_t k = 0; k < isl_polys.size(); ++k) {
            if (!isl_raised[k] || isl_polys[k].size() < 3) continue;
            V2 cen{0.f, 0.f};
            for (const auto& q : isl_polys[k]) cen = cen + q;
            cen = cen * (1.f / static_cast<float>(isl_polys[k].size()));
            for (int i = 0; i < n; ++i) {
                const Arm& A = arms[static_cast<std::size_t>(i)];
                const V2* near_ = nullptr;
                float best = 14.f;
                for (const auto& q : isl_polys[k])
                    if (const float dep = -dot(q - A.E, A.d); dep > 0.f && dep < best) best = dep, near_ = &q;
                if (!near_ || vlen(cen - *near_) < 0.7f) continue;
                const float u = dot(*near_ - A.E, A.r);
                if (u < A.road_l + 0.8f || u > A.road_r - 0.8f) continue;
                const V2 at = *near_ + unit(cen - *near_) * 0.6f;
                post(at, A.d, z_road(at) + 0.15f);
            }
        }
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const float end = med_end[static_cast<std::size_t>(i)];
            if (!A.median || end < 0.9f || A.med_r - A.med_l < 0.8f) continue;
            const V2 at = A.xy(0.5f * (A.med_l + A.med_r)) - A.d * (end - 0.7f);
            post(at, A.d * -1.f, z_road(at) + 0.15f);
        }
    }
    // where a zebra's line at depth dep crosses each island (u across its road, sorted pairs)
    auto isl_spans = [&](int ai, float dep, bool raised_only) {
        const Arm& A = arms[static_cast<std::size_t>(ai)];
        const V2 P0 = A.E - A.d * dep, dl = A.r;
        std::vector<std::pair<float, float>> out;
        for (std::size_t k = 0; k < isl_polys.size(); ++k) {
            if (raised_only && (k >= isl_raised.size() || !isl_raised[k])) continue;
            const auto& ip = isl_polys[k];
            std::vector<float> hits;
            for (std::size_t j = 0; j < ip.size(); ++j) {
                const V2 a0 = ip[j], e = ip[(j + 1) % ip.size()] - ip[j];
                const float den = cross(dl, e);
                if (std::fabs(den) < 1e-8f) continue;
                const float tt = cross(a0 - P0, e) / den, ss = cross(a0 - P0, dl) / den;
                if (ss < 0.f || ss >= 1.f) continue;
                hits.push_back(tt);
            }
            std::sort(hits.begin(), hits.end());
            for (std::size_t j = 0; j + 1 < hits.size(); j += 2) out.push_back({hits[j], hits[j + 1]});
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    // a zebra over the islands: painted on the asphalt only, the islands it crosses left bare (walkers step onto them)
    for (const auto& zb : zebras) {
        if (!zdeep[static_cast<std::size_t>(zb.arm)]) continue;
        const float zd = zdep[static_cast<std::size_t>(zb.arm)];
        std::vector<std::pair<float, float>> cov;
        const float zh = 0.5f * zlen[static_cast<std::size_t>(zb.arm)];
        for (const float dd : {zd - zh, zd, zd + zh})
            for (const auto& s : isl_spans(zb.arm, dd, false)) cov.push_back({s.first - 0.25f, s.second + 0.25f});
        std::sort(cov.begin(), cov.end());
        std::vector<std::pair<float, float>> merged;
        for (const auto& c : cov) {
            if (!merged.empty() && c.first <= merged.back().second) merged.back().second = (std::max)(merged.back().second, c.second);
            else merged.push_back(c);
        }
        const float ul = kerb_u(zb.arm, zd, true) + 0.3f, ur = kerb_u(zb.arm, zd, false) - 0.3f;
        std::vector<ZRun> runs;
        float u = ul;
        bool from_kerb = true;
        for (const auto& m : merged) {
            if (m.second <= u || m.first >= ur) continue;
            if (m.first > u + 0.5f) runs.push_back({from_kerb, u, false, m.first});
            u = (std::max)(u, m.second);
            from_kerb = false;
        }
        if (ur > u + 0.5f) runs.push_back({from_kerb, u, true, ur});
        paint_zebra(zb, runs);
    }
    for (std::size_t k = 0; k < isl_polys.size(); ++k) {
        JunctionIsland ji;
        for (const auto& q : isl_polys[k]) {
            ji.x.push_back(q.x);
            ji.y.push_back(q.y);
        }
        ji.raised = k < isl_raised.size() && isl_raised[k] != 0;
        res.islands.push_back(std::move(ji));
    }
    // --- bike lanes: every link of a lane marked as one gets a green band, white dashes along its edges ---
    {
        auto is_bus_lane = [&](std::int32_t sid, int sli) {
            if (!prm.bus_paint) return false;
            for (const auto& a : arms)
                if (a.sp->id == sid)
                    for (const auto& ln : a.lanes)
                        if (ln.sli == sli && ln.bus) return true;
            return false;
        };
        auto is_bike = [&](std::int32_t sid, int sli) {
            if (const auto* ao = arm_opt(sid); ao && (ao->kind == 1 || ao->kind == 2)) return true; // (a bike / bus way: all its lanes)
            if (is_bus_lane(sid, sli)) return true;
            for (const auto& o : prm.lane_opts)
                if (o.spline_id == sid && o.sli_path == sli && o.bike) return true;
            return false;
        };
        int mg = -1, mz = -1;
        std::set<std::tuple<std::int32_t, int, std::int32_t, int>> done;
        // one way on per bike lane (green on every turn of it covered the whole junction): straight on, else the
        // turn to the kerb side, else the one across; of those the one into a bike lane if there is one
        auto rank = [](int mv) { return mv == 0 || mv < 0 ? 0 : mv == 1 ? 1 : 2; };
        std::map<std::pair<std::int32_t, int>, std::pair<int, int>> best; // lane in -> (rank, into a bike lane)
        for (const auto& p0 : res.paths) {
            if (p0.typ != 0 || !p0.first) continue;
            if (!is_bike(p0.from_spline, p0.from_sli) && !is_bike(p0.to_spline, p0.to_sli)) continue;
            const std::pair<int, int> key{rank(p0.move), is_bike(p0.to_spline, p0.to_sli) ? 0 : 1};
            const auto lane = std::make_pair(p0.from_spline, p0.from_sli);
            const auto it = best.find(lane);
            if (it == best.end() || key < it->second) best[lane] = key;
        }
        std::set<std::pair<std::int32_t, int>> laid;
        for (std::size_t k = 0; k < res.paths.size(); ++k) {
            const auto& p0 = res.paths[k];
            if (p0.typ != 0 || !p0.first) continue;
            if (!is_bike(p0.from_spline, p0.from_sli) && !is_bike(p0.to_spline, p0.to_sli)) continue;
            if (!circ) {
                const auto lane = std::make_pair(p0.from_spline, p0.from_sli);
                const std::pair<int, int> key{rank(p0.move), is_bike(p0.to_spline, p0.to_sli) ? 0 : 1};
                if (key != best[lane] || laid.count(lane)) continue;
                laid.insert(lane);
            }
            // the link: this piece and the ones after it until the next link starts
            std::vector<V2> pl;
            float w = p0.width;
            for (std::size_t q = k; q < res.paths.size(); ++q) {
                const auto& pq = res.paths[q];
                if (q > k && (pq.first || pq.typ != 0 || pq.from_spline != p0.from_spline || pq.from_sli != p0.from_sli ||
                              pq.to_spline != p0.to_spline || pq.to_sli != p0.to_sli))
                    break;
                JunctionPath wq = pq;
                wq.x += C.x;
                wq.y += C.y;
                std::vector<V2> pts;
                path_points(wq, pts);
                for (const auto& v : pts)
                    if (pl.empty() || vlen(v - pl.back()) > 0.05f) pl.push_back(v);
            }
            if (pl.size() < 2) continue;
            if (!done.insert({p0.from_spline, p0.from_sli, p0.to_spline, p0.to_sli}).second) continue;
            if (mg < 0) {
                mg = gen_mat(prm.bike_red ? "bikered" : "bikedash");
                mz = gen_mat("dash");
            }
            // (a bus way's links: red, the full lane)
            const auto* ao_f = arm_opt(p0.from_spline);
            const auto* ao_t = arm_opt(p0.to_spline);
            const bool bus = (ao_f && ao_f->kind == 2) || (ao_t && ao_t->kind == 2) || is_bus_lane(p0.from_spline, p0.from_sli);
            const int mg_link = bus ? gen_mat("bikered") : mg;
            const float hw = bus ? 0.5f * w - 0.2f : (std::min)(0.5f * w - 0.1f, 0.9f);
            // in runs between the zebras (the green stops at a crossing: the walkers' stripes run through)
            std::vector<V2> dense;
            for (std::size_t j = 0; j + 1 < pl.size(); ++j) {
                const int ns = (std::max)(1, static_cast<int>(std::ceil(vlen(pl[j + 1] - pl[j]) / 0.25f)));
                for (int s = 0; s < ns; ++s) dense.push_back(pl[j] + (pl[j + 1] - pl[j]) * (static_cast<float>(s) / static_cast<float>(ns)));
            }
            dense.push_back(pl.back());
            std::vector<std::vector<V2>> runs(1);
            for (std::size_t j = 0; j < dense.size(); ++j) {
                if (in_zebra(dense[j], hw + 0.15f)) {
                    if (!runs.back().empty()) runs.emplace_back();
                    continue;
                }
                runs.back().push_back(dense[j]);
            }
            for (const auto& run : runs) {
                if (run.size() < 3) continue;
                // through the junction in blocks (2 m green, 1 m clear): the bike crossing's usual marking
                paint_strip(run, hw, 0.026f, mg_link, -1.f, 1.f / 3.f);
                // the edges: 0.5 m dashes (offset copies of the centre line)
                for (const float side : {-1.f, 1.f}) {
                    std::vector<V2> e;
                    for (std::size_t j = 0; j < run.size(); ++j) {
                        const V2 dd = unit(run[(std::min)(j + 1, run.size() - 1)] - run[j > 0 ? j - 1 : 0]);
                        e.push_back(run[j] + right_of(dd) * (side * hw));
                    }
                    paint_strip(e, 0.06f, 0.029f, mz);
                }
            }
            ++res.bike_links;
        }
    }
    // a point in / near a polygon?
    auto near_poly = [](V2 q, const std::vector<V2>& poly, float m) {
        bool in = false;
        float dmin = 1e9f;
        for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
            const V2 a = poly[i], b = poly[j];
            if ((a.y > q.y) != (b.y > q.y) && q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x) in = !in;
            const V2 ab = b - a;
            const float t = (std::clamp)(dot(q - a, ab) / (std::max)(dot(ab, ab), 1e-6f), 0.f, 1.f);
            dmin = (std::min)(dmin, vlen(q - (a + ab * t)));
        }
        return in || dmin < m;
    };
    // --- lane lines on the plate: where the roads are far apart the lanes run on a good way before they turn -
    // dashed lines between the lanes of one way, the centre line between the two ways (yellow if asked), each as
    // far as no car link crosses it (nor an island, a median, the yellow box) ---
    if (prm.lane_lines && !circ && n >= 3) {
        const int md = gen_mat("dash"), mc = prm.centre_yellow ? gen_mat("yellow") : gen_mat("zebra");
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == i;
            const float d0 = zeb ? zone_end(i) + 0.4f : 1.2f;
            const float dmax = vlen(A.E - C);
            std::vector<const LaneDesc*> ls;
            for (const auto& ln : A.lanes)
                if (ln.typ == 0 && ln.in != ln.out) ls.push_back(&ln);
            std::sort(ls.begin(), ls.end(), [](const LaneDesc* x, const LaneDesc* y) { return x->u < y->u; });
            for (std::size_t k = 0; k + 1 < ls.size(); ++k) {
                const LaneDesc& a = *ls[k];
                const LaneDesc& b = *ls[k + 1];
                const float ub = 0.5f * (a.u + b.u);
                const bool centre = a.in != b.in;
                if (centre && A.median && ub > A.med_l - 0.3f && ub < A.med_r + 0.3f) continue;
                if (b.u - a.u < 2.2f) continue;
                const float hw = centre ? 0.075f : 0.06f;
                const float half = centre && prm.centre_yellow ? 0.2f : hw; // (a double line: 2 x 0.15 m apart)
                float d1 = clear_depth(i, ub - half, ub + half, d0, dmax) - 0.6f;
                // (short of any island, the median's tip, the yellow box)
                for (float dd = d0; dd < d1; dd += 0.25f) {
                    const V2 q = A.xy(ub) - A.d * dd;
                    bool stop = (box_poly.size() >= 3 && near_poly(q, box_poly, 0.f)) || clearance(q) < 0.6f;
                    for (const auto& ip : isl_polys)
                        if (!stop && near_poly(q, ip, 0.8f)) stop = true;
                    if (stop) {
                        d1 = dd - 0.5f;
                        break;
                    }
                }
                if (d1 - d0 < 2.5f) continue;
                std::vector<V2> pl;
                const int ns = (std::max)(2, static_cast<int>((d1 - d0) / 1.f));
                for (int s2 = 0; s2 <= ns; ++s2) pl.push_back(A.xy(ub) - A.d * (d0 + (d1 - d0) * static_cast<float>(s2) / ns));
                if (!centre) {
                    paint_strip(pl, hw, 0.02f, md, -1.f, 1.f / 6.f); // 3 m dash, 3 m gap
                } else if (prm.centre_yellow) {
                    for (const float off : {-0.12f, 0.12f}) {
                        std::vector<V2> p2;
                        for (const auto& q : pl) p2.push_back(q + A.r * off);
                        paint_strip(p2, 0.06f, 0.02f, mc, 0.3f);
                    }
                } else {
                    paint_strip(pl, hw, 0.02f, mc, 0.3f);
                }
                ++res.lane_lines;
            }
        }
    }
    // --- give way (shark's teeth): a row of white triangles across a lane, pointing at the driver who yields ---
    auto teeth = [&](V2 c, V2 t, float halfw) {
        const int mz = gen_mat("zebra");
        const V2 nr = right_of(t);
        // (across the whole of the lane, right up to the kerb where there is one beside it: it stopped short of it)
        if (clearance(c) < 0.5f) return;
        const auto reach = [&](float side) {
            const float gap = 0.12f, most = halfw + 2.f;
            for (float u = 0.1f; u < most; u += 0.05f)
                if (clearance(c + nr * (side * u)) < gap) return u - 0.05f;
            return halfw; // (the next lane, the middle of the road)
        };
        const float lo = reach(-1.f), hi = reach(1.f);
        if (lo + hi < 1.2f) return;
        c = c + nr * (0.5f * (hi - lo));
        halfw = 0.5f * (lo + hi);
        if (prm.british) { // broken lines instead: one at a roundabout, two where a slip road joins
            for (int k = 0; k < (circ ? 1 : 2); ++k)
            {
                // (0.6 m marks, 0.3 m gaps, as many as fill it from end to end)
                const int marks = (std::max)(1, static_cast<int>(std::lround((2.f * halfw + 0.3f) / 0.9f)));
                const float each = (2.f * halfw + 0.3f) / static_cast<float>(marks);
                const V2 o = c - t * (0.5f * static_cast<float>(k));
                for (int m = 0; m < marks; ++m) {
                    const float u = -halfw + each * static_cast<float>(m);
                    paint_strip({o + nr * u, o + nr * (u + each - 0.3f)}, 0.1f, 0.022f, mz, 0.3f);
                }
            }
            ++res.give_ways;
            return;
        }
        const int cnt = (std::max)(2, static_cast<int>((2.f * halfw) / 0.75f));
        const float step = 2.f * halfw / static_cast<float>(cnt);
        for (int k = 0; k < cnt; ++k) {
            const V2 b0 = c + nr * (-halfw + step * (static_cast<float>(k) + 0.12f));
            const V2 b1 = c + nr * (-halfw + step * (static_cast<float>(k) + 0.88f));
            const V2 tip = (b0 + b1) * 0.5f - t * 0.6f;
            tri_up(mo.vert(b0.x, b0.y, z_top(b0) + 0.022f, 0.3f, 0.5f), mo.vert(b1.x, b1.y, z_top(b1) + 0.022f, 0.3f, 0.5f),
                   mo.vert(tip.x, tip.y, z_top(tip) + 0.022f, 0.3f, 0.5f), mz);
        }
        ++res.give_ways;
    };
    // a link's polyline: this piece and the ones after it until the next link starts
    auto link_line = [&](std::size_t k) {
        const auto& p0 = res.paths[k];
        std::vector<V2> pl;
        for (std::size_t q = k; q < res.paths.size(); ++q) {
            const auto& pq = res.paths[q];
            if (q > k && (pq.first || pq.typ != 0 || pq.from_spline != p0.from_spline || pq.from_sli != p0.from_sli ||
                          pq.to_spline != p0.to_spline || pq.to_sli != p0.to_sli))
                break;
            JunctionPath wq = pq;
            wq.x += C.x;
            wq.y += C.y;
            std::vector<V2> pts;
            path_points(wq, pts);
            for (const auto& v : pts)
                if (pl.empty() || vlen(v - pl.back()) > 0.05f) pl.push_back(v);
        }
        return pl;
    };
    if (prm.give_way_marks) {
        // a slip lane gives way where it joins the road it turns into (past that road's zebra)
        for (const auto& [fa, tb] : slip_pairs) {
            const Arm& A = arms[static_cast<std::size_t>(fa)];
            const Arm& B = arms[static_cast<std::size_t>(tb)];
            const auto ins = lanes_of(A, true, 0);
            if (ins.empty()) continue;
            for (std::size_t k = 0; k < res.paths.size(); ++k) {
                const auto& p0 = res.paths[k];
                if (p0.typ != 0 || !p0.first || p0.move != 1 || p0.from_spline != A.sp->id || p0.from_sli != ins.front()->sli ||
                    p0.to_spline != B.sp->id)
                    continue;
                const auto pl = link_line(k);
                if (pl.size() < 3) break;
                bool zb_b = false;
                for (const auto& zb : zebras) zb_b |= zb.arm == tb;
                const float want = zb_b ? zone_end(tb) + 1.2f : 2.5f;
                for (std::size_t j = pl.size() - 1; j > 0; --j) {
                    const float dep = -dot(pl[j] - B.E, B.d);
                    if (dep >= want) {
                        const V2 tt = unit(pl[(std::min)(j + 1, pl.size() - 1)] - pl[j - 1]);
                        if (!in_zebra(pl[j], 0.8f)) teeth(pl[j], tt, (std::min)(0.5f * p0.width, 1.7f) - 0.15f);
                        break;
                    }
                }
                break;
            }
        }
        // a roundabout's entries: at the ring's edge
        if (circ) {
            for (std::size_t k = 0; k < res.paths.size(); ++k) {
                const auto& p0 = res.paths[k];
                if (p0.typ != 0 || !p0.first) continue;
                const auto pl = link_line(k);
                if (pl.size() < 3 || vlen(pl.front() - C) < Ro + 0.5f || vlen(pl.back() - C) > Ro + 0.5f) continue; // (entries only)
                for (std::size_t j = 1; j < pl.size(); ++j)
                    if (vlen(pl[j] - C) <= Ro + 1.1f) {
                        const V2 tt = unit(pl[j] - pl[j - 1]);
                        if (!in_zebra(pl[j], 0.8f)) teeth(pl[j] - tt * 0.3f, tt, (std::min)(0.5f * p0.width, 1.7f) - 0.15f);
                        break;
                    }
            }
        }
    }
    // --- edge lines: a white line along the kerbs round the corners, half a metre out on the road ---
    if ((prm.edge_lines || prm.corner_zigzag) && !circ && n >= 3) {
        const int mz = gen_mat(prm.edge_yellow ? "yellow" : "zebra");
        for (const auto& kp : kerb_pl) {
            if (kp.size() < 2) continue;
            std::vector<V2> dense;
            for (std::size_t j = 0; j + 1 < kp.size(); ++j) {
                const int ns = (std::max)(1, static_cast<int>(std::ceil(vlen(kp[j + 1] - kp[j]) / 0.3f)));
                for (int s2 = 0; s2 < ns; ++s2) dense.push_back(kp[j] + (kp[j + 1] - kp[j]) * (static_cast<float>(s2) / ns));
            }
            dense.push_back(kp.back());
            if (dense.size() < 3) continue;
            // (to the road side: the side further from the other kerbs)
            const std::size_t mid = dense.size() / 2;
            const V2 tm = unit(dense[mid + 1] - dense[mid - 1]);
            float side = 1.f;
            {
                const V2 a = dense[mid] + right_of(tm) * 0.5f, b = dense[mid] - right_of(tm) * 0.5f;
                if (vlen(b - C) < vlen(a - C)) side = -1.f;
            }
            std::vector<std::vector<V2>> runs(1);
            for (std::size_t j = 0; j < dense.size(); ++j) {
                const V2 tt = unit(dense[(std::min)(j + 1, dense.size() - 1)] - dense[j > 0 ? j - 1 : 0]);
                const float off = prm.corner_zigzag ? 0.85f : 0.5f; // (a zigzag: its middle, 0.4 m to either side)
                const V2 q = dense[j] + right_of(tt) * (off * side);
                bool ok = !in_zebra(q, prm.corner_zigzag ? 0.9f : 0.4f) && clearance(q) > off - 0.1f;
                for (const auto& ip : isl_polys)
                    if (ok && near_poly(q, ip, prm.corner_zigzag ? 0.8f : 0.3f)) ok = false;
                if (ok && prm.corner_zigzag && near_line(q, 0.6f)) ok = false;
                for (int i = 0; i < n && ok; ++i) { // (on the plate, past the stop lines)
                    const Arm& A = arms[static_cast<std::size_t>(i)];
                    const float dep = -dot(q - A.E, A.d), u = dot(q - A.E, A.r);
                    if (dep < 0.8f && u > A.road_l - 1.f && u < A.road_r + 1.f) ok = false;
                }
                if (!ok) {
                    if (!runs.back().empty()) runs.emplace_back();
                    continue;
                }
                runs.back().push_back(q);
            }
            for (const auto& run : runs) {
                if (!prm.corner_zigzag) {
                    if (run.size() < 6) continue;
                    if (prm.british && prm.edge_yellow) { // (two, as far from the kerb as the streets' own: write_road)
                        for (const float from_kerb : {0.255f, 0.395f}) {
                            std::vector<V2> q;
                            for (std::size_t j = 0; j < run.size(); ++j) {
                                const V2 tt = unit(run[(std::min)(j + 1, run.size() - 1)] - run[j > 0 ? j - 1 : 0]);
                                q.push_back(run[j] - right_of(tt) * ((0.5f - from_kerb) * side));
                            }
                            paint_strip(q, 0.035f, 0.018f, mz, 0.3f);
                        }
                        ++res.yellow_kerbs;
                        continue;
                    }
                    paint_strip(run, 0.06f, 0.018f, mz, 0.3f);
                    continue;
                }
                // a zigzag along the kerb (no stopping or parking at the corner): 1 m a stroke, 0.4 m either side
                float L = 0.f;
                for (std::size_t j = 1; j < run.size(); ++j) L += vlen(run[j] - run[j - 1]);
                if (L < 4.f) continue;
                const int strokes = (std::max)(2, static_cast<int>(L / 1.f));
                const float step = L / static_cast<float>(strokes);
                std::vector<V2> zz;
                float acc = 0.f, next = 0.f;
                int sgn = 1;
                for (std::size_t j = 1; j < run.size(); ++j) {
                    const V2 a = run[j - 1], b = run[j];
                    const float l = vlen(b - a);
                    while (l > 1e-4f && next <= acc + l + 1e-4f) {
                        const V2 tt = unit(b - a);
                        const V2 q = a + tt * (next - acc) + right_of(tt) * (0.4f * static_cast<float>(sgn));
                        zz.push_back(q);
                        sgn = -sgn;
                        next += step;
                    }
                    acc += l;
                }
                if (zz.size() >= 3) paint_strip(zz, 0.06f, 0.018f, mz, 0.3f);
            }
        }
    }
    // --- guide lines through the middle: a dashed line along the outside of each turn across, so two turning
    // lanes side by side (or the turns from both ways) keep to their own ---
    if (prm.turn_guides && !circ && n >= 3) {
        const int md = gen_mat(prm.guides_yellow ? "yellow" : "dash");
        // (all of them first: then the longest painted first, the others broken where they would cross it or run
        // along another line - opposite turns across the middle met in an X)
        struct Guide {
            std::vector<std::vector<V2>> runs;
            float len = 0.f;
        };
        std::vector<Guide> guides;
        for (std::size_t k = 0; k < res.paths.size(); ++k) {
            const auto& p0 = res.paths[k];
            if (p0.typ != 0 || !p0.first || p0.move != 2) continue;
            const auto pl = link_line(k);
            if (pl.size() < 4) continue;
            {
                // (only over a big junction: in a small one the guides were short scraps among the turns)
                float L = 0.f;
                for (std::size_t j = 1; j < pl.size(); ++j) L += vlen(pl[j] - pl[j - 1]);
                if (L < 16.f) continue;
            }
            const V2 t0 = unit(pl[1] - pl[0]), t1 = unit(pl.back() - pl[pl.size() - 2]);
            const float side = cross(t0, t1) > 0.f ? 1.f : -1.f; // (a left turn: its outside on the right)
            const float hw = 0.5f * p0.width;
            std::vector<V2> dense;
            for (std::size_t j = 0; j + 1 < pl.size(); ++j) {
                const int ns = (std::max)(1, static_cast<int>(std::ceil(vlen(pl[j + 1] - pl[j]) / 0.25f)));
                for (int s2 = 0; s2 < ns; ++s2) dense.push_back(pl[j] + (pl[j + 1] - pl[j]) * (static_cast<float>(s2) / ns));
            }
            dense.push_back(pl.back());
            std::vector<std::vector<V2>> runs(1);
            for (std::size_t j = 0; j < dense.size(); ++j) {
                const V2 tt = unit(dense[(std::min)(j + 1, dense.size() - 1)] - dense[j > 0 ? j - 1 : 0]);
                const V2 q = dense[j] + right_of(tt) * (hw * side);
                bool ok = clearance(q) > 0.6f && !in_zebra(q, 0.6f);
                // only out in the middle: past each mouth's zebra / stop line and a little more
                for (int i = 0; i < n && ok; ++i) {
                    const Arm& A = arms[static_cast<std::size_t>(i)];
                    bool zeb = false;
                    for (const auto& zb : zebras) zeb |= zb.arm == i;
                    const float u = dot(q - A.E, A.r), dep = -dot(q - A.E, A.d);
                    if (u > A.road_l && u < A.road_r && dep < (zeb ? zone_end(i) : 0.7f) + 2.f) ok = false;
                }
                for (const auto& ip : isl_polys)
                    if (ok && near_poly(q, ip, 0.4f)) ok = false;
                if (ok && prm.yellow_box && box_poly.size() >= 3 && near_poly(q, box_poly, 0.3f)) ok = false;
                if (!ok) {
                    if (!runs.back().empty()) runs.emplace_back();
                    continue;
                }
                runs.back().push_back(q);
            }
            Guide g;
            for (auto& run : runs)
                if (run.size() >= 16) {
                    g.len += 0.25f * static_cast<float>(run.size());
                    g.runs.push_back(std::move(run));
                }
            if (!g.runs.empty()) guides.push_back(std::move(g));
        }
        std::stable_sort(guides.begin(), guides.end(), [](const Guide& a, const Guide& b) { return a.len > b.len; });
        std::vector<V2> taken; // (the guides painted: another one stops 1.2 m short of them)
        for (const auto& g : guides) {
            std::vector<V2> mine;
            for (const auto& run : g.runs) {
                std::vector<std::vector<V2>> parts(1);
                for (const auto& q : run) {
                    bool hit = near_line(q, 0.45f);
                    for (const auto& tq : taken)
                        if (!hit && std::fabs(tq.x - q.x) < 1.2f && std::fabs(tq.y - q.y) < 1.2f && vlen(tq - q) < 1.2f) hit = true;
                    if (hit) {
                        if (!parts.back().empty()) parts.emplace_back();
                        continue;
                    }
                    parts.back().push_back(q);
                }
                for (const auto& part : parts)
                    if (part.size() >= 16) {
                        paint_strip(part, 0.06f, 0.019f, md, -1.f, 0.5f); // (1 m dash, 1 m gap; 4 m at least)
                        mine.insert(mine.end(), part.begin(), part.end());
                    }
            }
            taken.insert(taken.end(), mine.begin(), mine.end());
        }
    }
    // --- arrows out on the plate too, where a road's lanes run on a good way before the turns (the arrows on
    // the road before the mouth are far behind by then) ---
    if (prm.lane_arrows && prm.lane_lines && !circ && n >= 3) {
        const int mz = gen_mat("zebra");
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_of(A, true, 0);
            const auto& mv = arm_moves[static_cast<std::size_t>(ia)];
            bool zeb = false;
            for (const auto& zb : zebras) zeb |= zb.arm == ia;
            const float d0 = (zeb ? zone_end(ia) + 0.4f : 1.2f) + 1.5f;
            const float dmax = vlen(A.E - C);
            for (std::size_t li = 0; li < ins.size() && li < mv.size(); ++li) {
                const std::uint8_t m = mv[li];
                if (!(m & (kMoveKerb | kMoveStraight | kMoveAcross)) || (m & kMoveNone)) continue;
                const LaneDesc& ln = *ins[li];
                const float e0 = ln.u - 0.5f * ln.width + 0.1f, e1 = ln.u + 0.5f * ln.width - 0.1f;
                const float room = (std::min)(clear_depth(ia, e0 - 0.05f, e0 + 0.05f, d0, dmax), clear_depth(ia, e1 - 0.05f, e1 + 0.05f, d0, dmax));
                if (room - d0 < 9.f) continue;
                const V2 fwd = A.d * -1.f, rgt = right_of(fwd);
                const V2 base = A.xy(ln.u) - A.d * (d0 + 1.f);
                bool clear = true;
                for (const auto& ip : isl_polys)
                    if (near_poly(base + fwd * 2.5f, ip, 2.f)) clear = false;
                if (!clear) continue;
                auto at = [&](V2 l) {
                    const V2 q = base + rgt * l.x + fwd * l.y;
                    return mo.vert(q.x, q.y, z_top(q) + 0.02f, 0.3f, 0.5f);
                };
                auto bar = [&](V2 a, V2 b, float hw) {
                    const V2 nr = right_of(unit(b - a)) * hw;
                    const std::uint32_t v0 = at(a - nr), v1 = at(a + nr), v2 = at(b + nr), v3 = at(b - nr);
                    tri_up(v0, v1, v2, mz);
                    tri_up(v0, v2, v3, mz);
                };
                auto head = [&](V2 b, V2 dir, float len, float hw) {
                    const V2 nr = right_of(dir) * hw;
                    tri_up(at(b - nr), at(b + nr), at(b + dir * len), mz);
                };
                const bool st = m & kMoveStraight;
                std::vector<float> turns;
                if (m & kMoveKerb) turns.push_back(sigma);
                if (m & kMoveAcross) turns.push_back(-sigma);
                const float y_branch = st ? 1.9f : 2.9f;
                bar({0.f, 0.f}, {0.f, st ? 3.6f : y_branch}, 0.08f);
                if (st) head({0.f, 3.6f}, {0.f, 1.f}, 1.4f, 0.35f);
                for (const float ts : turns) {
                    const V2 b0{0.f, y_branch}, b1{ts * 0.55f, y_branch + 0.55f};
                    bar(b0, b1, 0.08f);
                    head(b1, unit(b1 - b0), 0.9f, 0.32f);
                }
                ++res.arrows;
            }
        }
    }
    // --- trees and street lamps (objects the editor puts beside the junction) ---
    if (prm.trees || prm.lamps) {
        auto put = [&](int kind, V2 q, float zz, V2 face) {
            JunctionProp pr;
            pr.kind = kind;
            pr.x = q.x;
            pr.y = q.y;
            pr.z = zz;
            pr.heading_deg = std::atan2(face.x, face.y) * (180.f / kPi);
            if (pr.heading_deg < 0.f) pr.heading_deg += 360.f;
            res.props.push_back(pr);
        };
        auto near_zebra = [&](V2 q) { return in_zebra(q, 2.5f); };
        if (prm.trees) {
            // the roundabout's island: one in the middle, a ring of them on a big one
            if (circ && !prm.dome && Ri >= 2.5f) {
                put(0, C, z_road(C) + 0.15f, V2{0.f, 1.f});
                if (Ri >= 7.f) {
                    const float rr = 0.6f * Ri;
                    const int nt = (std::max)(4, static_cast<int>(2.f * kPi * rr / 7.f));
                    for (int k = 0; k < nt; ++k) {
                        const V2 q = C + polar(2.f * kPi * static_cast<float>(k) / static_cast<float>(nt)) * rr;
                        put(1, q, z_road(q) + 0.15f, V2{0.f, 1.f});
                    }
                }
            }
            // a median run on into the junction: a row along its middle
            for (int i = 0; i < n; ++i) {
                const Arm& A = arms[static_cast<std::size_t>(i)];
                if (!A.median || A.med_r - A.med_l < 1.8f || med_end[static_cast<std::size_t>(i)] < 6.f) continue;
                const float um = 0.5f * (A.med_l + A.med_r);
                for (float dd = 4.f; dd < med_end[static_cast<std::size_t>(i)] - 2.5f; dd += 8.f) {
                    const V2 q = A.xy(um) - A.d * dd;
                    if (near_zebra(q)) continue;
                    put(1, q, z_road(q) + A.med_h, V2{0.f, 1.f});
                }
            }
            // the big raised islands: one in the middle of each
            for (std::size_t k = 0; k < isl_polys.size(); ++k) {
                if (k >= isl_raised.size() || !isl_raised[k]) continue;
                const auto& ip = isl_polys[k];
                float ar = 0.f;
                V2 c2{0.f, 0.f};
                for (std::size_t j = 0; j < ip.size(); ++j) {
                    ar += cross(ip[j], ip[(j + 1) % ip.size()]);
                    c2 = c2 + ip[j];
                }
                if (std::fabs(0.5f * ar) < 15.f) continue;
                c2 = c2 * (1.f / static_cast<float>(ip.size()));
                put(1, c2, z_road(c2) + 0.15f, V2{0.f, 1.f});
            }
            // the sidewalks round the corners, where they are wide: a row of trees out by the sidewalk's back
            if (prm.sidewalks)
                for (std::size_t ci = 0; ci < kerbs.size(); ++ci) {
                    const auto& kp = kerb_pl[ci];
                    if (kp.size() < 2) continue;
                    const Arm& A = arms[ci];
                    const Arm& B = arms[(ci + 1) % static_cast<std::size_t>(n)];
                    const float sw = (std::min)(A.road_l - A.side_l, B.side_r - B.road_r);
                    if (sw < 2.4f) continue;
                    float acc = 0.f, next = 3.f;
                    for (std::size_t j = 0; j + 1 < kp.size(); ++j) {
                        const float L = vlen(kp[j + 1] - kp[j]);
                        while (acc + L >= next) {
                            const float f = (next - acc) / (std::max)(L, 1e-4f);
                            const V2 q0 = kp[j] + (kp[j + 1] - kp[j]) * f;
                            const V2 tt = unit(kp[j + 1] - kp[j]);
                            V2 nrm = right_of(tt);
                            if (dot(nrm, q0 - C) < 0.f) nrm = nrm * -1.f; // (away from the road)
                            const V2 q = q0 + nrm * (std::min)(sw - 0.8f, 1.2f);
                            if (!near_zebra(q)) put(0, q, z_road(q0) + 0.15f, V2{0.f, 1.f});
                            next += 10.f;
                        }
                        acc += L;
                    }
                }
        }
        if (prm.lamps) {
            // a lamp at each corner (its middle, on the sidewalk by the kerb, facing the junction); round a
            // roundabout every 25 m
            for (std::size_t ci = 0; ci < kerbs.size(); ++ci) {
                const auto& kp = kerb_pl[ci];
                if (kp.size() < 2) continue;
                float tot = 0.f;
                for (std::size_t j = 0; j + 1 < kp.size(); ++j) tot += vlen(kp[j + 1] - kp[j]);
                const float step = ring ? 25.f : (std::max)(tot, 1.f);
                float acc = 0.f, next = ring ? 0.5f * (std::fmod(tot, step) + step * 0.f) + 4.f : 0.5f * tot;
                for (std::size_t j = 0; j + 1 < kp.size(); ++j) {
                    const float L = vlen(kp[j + 1] - kp[j]);
                    while (acc + L >= next && next < tot - 2.f) {
                        const float f = (next - acc) / (std::max)(L, 1e-4f);
                        const V2 q0 = kp[j] + (kp[j + 1] - kp[j]) * f;
                        const V2 tt = unit(kp[j + 1] - kp[j]);
                        V2 nrm = right_of(tt);
                        if (dot(nrm, q0 - C) < 0.f) nrm = nrm * -1.f;
                        const V2 q = q0 + nrm * 0.6f;
                        if (!near_zebra(q)) put(2, q, z_road(q0) + 0.15f, nrm * -1.f);
                        next += step;
                    }
                    acc += L;
                }
            }
        }
    }
    // --- lane arrows: on each lane coming in, a few metres out on the road itself, the moves it may make ---
    if (prm.lane_arrows && !circ && n >= 3) {
        const int mz = gen_mat("zebra");
        for (int ia = 0; ia < n; ++ia) {
            const Arm& A = arms[static_cast<std::size_t>(ia)];
            const auto ins = lanes_of(A, true, 0);
            const auto& mv = arm_moves[static_cast<std::size_t>(ia)];
            for (std::size_t li = 0; li < ins.size() && li < mv.size(); ++li) {
                std::uint8_t m = mv[li];
                const LaneDesc& ln = *ins[li];
                if (ln.pocket_src >= 0) continue; // (on the road it is still the lane it leaves: that one's arrow)
                for (std::size_t pj = 0; pj < ins.size() && pj < mv.size(); ++pj)
                    if (ins[pj]->pocket_src >= 0 && &A.lanes[static_cast<std::size_t>(ins[pj]->pocket_src)] == &ln) m |= mv[pj];
                if (!(m & (kMoveKerb | kMoveStraight | kMoveAcross)) || (m & kMoveNone)) continue;
                // local frame: x right of the way it drives, y on towards the junction; tail at y 0, 5 m long,
                // the tip 3 m short of the mouth
                constexpr float kTip = 3.f, kLen = 5.f;
                const float s_mouth = A.along_at(ln.u);
                const float out_sign = A.at_start ? 1.f : -1.f;
                if (s_mouth + out_sign * (kTip + kLen) < 0.f || s_mouth + out_sign * (kTip + kLen) > A.sp->length) continue;
                const float h = A.surf_z(ln.u) + 0.02f;
                float xs = 1.f; // spline lateral per metre to the right of the driving direction
                {
                    const float s1 = s_mouth + out_sign * kTip;
                    const auto e0 = spline::evaluate_spline(*A.sp, s1, ln.lat_raw, h);
                    const auto e1 = spline::evaluate_spline(*A.sp, s1, ln.lat_raw + 0.5f, h);
                    if (dot(V2{e1.x - e0.x, e1.y - e0.y}, A.r * -1.f) < 0.f) xs = -1.f;
                }
                auto at = [&](V2 l) { // local -> world vertex
                    const auto e = spline::evaluate_spline(*A.sp, s_mouth + out_sign * (kTip + kLen - l.y), ln.lat_raw + xs * l.x, h);
                    return mo.vert(e.x, e.y, e.z, 0.3f, 0.5f);
                };
                auto bar = [&](V2 a, V2 b, float hw) {
                    const V2 nr = right_of(unit(b - a)) * hw;
                    const std::uint32_t v0 = at(a - nr), v1 = at(a + nr), v2 = at(b + nr), v3 = at(b - nr);
                    tri_up(v0, v1, v2, mz);
                    tri_up(v0, v2, v3, mz);
                };
                auto head = [&](V2 base, V2 dir, float len, float hw) {
                    const V2 nr = right_of(dir) * hw;
                    tri_up(at(base - nr), at(base + nr), at(base + dir * len), mz);
                };
                const bool st = m & kMoveStraight;
                // the turns: kerb side to the right of the driving direction where traffic keeps right
                std::vector<float> turns;
                if (m & kMoveKerb) turns.push_back(sigma);
                if (m & kMoveAcross) turns.push_back(-sigma);
                const float y_branch = st ? 1.9f : 2.9f;
                bar({0.f, 0.f}, {0.f, st ? 3.6f : y_branch}, 0.08f);
                if (st) head({0.f, 3.6f}, {0.f, 1.f}, 1.4f, 0.35f);
                for (const float ts : turns) {
                    const V2 b0{0.f, y_branch}, b1{ts * 0.55f, y_branch + 0.55f};
                    bar(b0, b1, 0.08f);
                    head(b1, unit(b1 - b0), 0.9f, 0.32f);
                }
                ++res.arrows;
            }
        }
    }
    // --- yellow box: a criss-cross over the middle, inside the zebras / stop lines ---
    if (!box_poly.empty()) {
        std::vector<V2> poly = box_poly;
        float ar = 0.f;
        for (std::size_t i = 0; i < poly.size(); ++i) ar += cross(poly[i], poly[(i + 1) % poly.size()]);
        if (ar < 0.f) std::reverse(poly.begin(), poly.end());
        const auto tris = ear_clip(poly);
        if (!tris.empty()) {
            const int my = gen_mat("yhatch"), mb = gen_mat("yellow");
            const V2 h1 = unit(tex_r + tex_d), h2 = unit(tex_r - tex_d);
            int layer = 0;
            for (const V2 hd : {h1, h2}) {
                const float lift = 0.021f + 0.001f * static_cast<float>(layer++);
                std::vector<std::uint32_t> vv;
                for (const auto& q : poly) vv.push_back(mo.vert(q.x, q.y, z_top(q) + lift, dot(q - C, hd) / 1.5f, 0.5f));
                for (const auto& tr : tris)
                    tri_up(vv[static_cast<std::size_t>(tr[0])], vv[static_cast<std::size_t>(tr[1])], vv[static_cast<std::size_t>(tr[2])], my);
            }
            std::vector<V2> frame = poly;
            frame.push_back(poly.front());
            paint_strip(frame, 0.1f, 0.024f, mb, 0.3f);
            res.yellow_box = true;
        }
    }
    // pedestrians round each corner, along the sidewalk
    if (prm.pedestrians) {
        for (int i = 0; i < n; ++i) {
            const Arm& A = arms[static_cast<std::size_t>(i)];
            const Arm& B = arms[static_cast<std::size_t>((i + 1) % n)];
            const LaneDesc* pa = nullptr;
            const LaneDesc* pb = nullptr;
            for (const auto& ln : A.lanes)
                if (ln.typ == 1 && ln.u <= A.road_l + 0.1f && (!pa || ln.u > pa->u)) pa = &ln;
            for (const auto& ln : B.lanes)
                if (ln.typ == 1 && ln.u >= B.road_r - 0.1f && (!pb || ln.u < pb->u)) pb = &ln;
            if (!pa || !pb) continue;
            const float offA = A.road_l - pa->u, offB = pb->u - B.road_r;
            const float off = 0.5f * (offA + offB);
            const Corner& kc = kerbs[static_cast<std::size_t>(i)];
            const V2 Qa = A.xy(pa->u), Qb = B.xy(pb->u);
            std::vector<V2> pl;
            if (ring || !kc.fillet) {
                pl = offset_right(resample(polyline_of(kc), 64), offA, offB); // parallel to the kerb
            } else {
                const Corner pc = corner_fillet(Qa, A.d, Qb, B.d, (std::max)(1.f, kc.radius - off), false);
                bool spike = false;
                if (pc.fillet && !kc.c.empty() && !pc.c.empty())
                    spike = vlen(pc.c[pc.c.size() / 2] - kc.c[kc.c.size() / 2]) > 1.6f * (std::max)(0.6f, 1.25f * off);
                if (pc.fillet && !spike) {
                    pl = polyline_of(pc);
                } else {
                    const auto kpl = polyline_of(kc);
                    const V2 apex = kpl[kpl.size() / 2];
                    pl = corner_sharp(Qa, A.d, Qb, B.d, &apex, (std::max)(0.6f, 1.25f * off));
                }
            }
            if (pl.size() < 2) continue;
            float L = 0.f;
            for (std::size_t j = 1; j < pl.size(); ++j) L += vlen(pl[j] - pl[j - 1]);
            pl = resample(pl, (std::max)(2, static_cast<int>(L / 4.f) + 1));
            const auto sa = lane_end(A, *pa);
            const auto sb = lane_end(B, *pb);
            pl.front() = {sa.x, sa.y};
            pl.back() = {sb.x, sb.y};
            // smooth: each step a biarc between the walk's tangents (tangent to the street's own pedestrian
            // path at both mouths), instead of straight chords that broke at every point
            const std::size_t m = pl.size();
            std::vector<V2> tg(m);
            for (std::size_t j = 0; j < m; ++j) {
                if (j == 0) tg[j] = A.d * -1.f;
                else if (j + 1 == m) tg[j] = B.d;
                else tg[j] = unit(pl[j + 1] - pl[j - 1]);
            }
            float acc = 0.f;
            const float w = 0.5f * (pa->width + pb->width);
            // (the length again: the ends were moved onto the street's own paths - the walk ended short of
            // the mouth's height by the difference)
            L = 0.f;
            for (std::size_t j = 1; j < m; ++j) L += vlen(pl[j] - pl[j - 1]);
            // the walk follows the sidewalk over the plate (its height over the plate blended from one mouth to
            // the other), not a straight ramp between the mouths that floated / sank on a junction on a hill
            const float off_a = sa.z - z_road(pl.front()), off_b = sb.z - z_road(pl.back());
            auto walk_z = [&](std::size_t j, float at) {
                const float t = at / (std::max)(L, 0.01f);
                if (j == 0) return sa.z;
                if (j + 1 == m) return sb.z;
                return z_road(pl[j]) + off_a + (off_b - off_a) * t;
            };
            for (std::size_t j = 0; j + 1 < m; ++j) {
                const float seg = vlen(pl[j + 1] - pl[j]);
                if (seg < 0.02f) continue;
                const float z0 = walk_z(j, acc);
                acc += seg;
                const float z1 = walk_z(j + 1, acc);
                Pose p0{pl[j], tg[j], z0}, p1{pl[j + 1], tg[j + 1], z1};
                LinkTag lt;
                lt.fa = &A;
                lt.fl = pa;
                lt.ta = &B;
                lt.tl = pb;
                add_paths(biarc(p0, p1, 1, w, 2), 0, lt);
            }
            ++res.ped_links;
        }
    }
    // over each zebra: from the sidewalk's pedestrian lane in to the crossing, over the road, out to the other
    // side's lane (both ends on the mouths, where the street's and the corners' pedestrian paths meet)
    for (const auto& zb : zebras) {
        if (!zb.pl || !zb.pr) continue;
        const Arm& A = arms[static_cast<std::size_t>(zb.arm)];
        const auto sl = lane_end(A, *zb.pl);
        const auto sr = lane_end(A, *zb.pr);
        const V2 Ml{sl.x, sl.y}, Mr{sr.x, sr.y};
        const float zeb_dep = zdep[static_cast<std::size_t>(zb.arm)];
        // (the point on the zebra's middle line at u across the road)
        const auto on_it = [&](float u) { return A.xy(u) - A.d * zmid(static_cast<std::size_t>(zb.arm), u); };
        // at the kerbs (where they really are at the zebra), on the sidewalks level with the zebra (as far from the kerb
        // as the street's own pedestrian lane)
        const float ukl = kerb_u(zb.arm, zmid(static_cast<std::size_t>(zb.arm), A.road_l), true), ukr = kerb_u(zb.arm, zmid(static_cast<std::size_t>(zb.arm), A.road_r), false);
        const V2 Wl = on_it(ukl - (A.road_l - zb.pl->u)), Wr = on_it(ukr + (zb.pr->u - A.road_r));
        const V2 Kl = on_it(ukl + 0.05f), Kr = on_it(ukr - 0.05f);
        const float zKl = z_top(Kl), zKr = z_top(Kr);
        const float w = 0.5f * (zb.pl->width + zb.pr->width);
        const bool lit = prm.signals.enabled && !circ;
        // where the walk over the carriageway is cut: between each pair of car lanes, so a walker on one lane holds
        // only the cars of that lane (one path over the whole road stopped every lane while anybody was on it)
        std::vector<float> cuts;
        {
            std::vector<float> cu;
            for (const auto& ln : A.lanes)
                if (ln.typ == 0) cu.push_back(ln.u);
            std::sort(cu.begin(), cu.end());
            for (std::size_t k = 1; k < cu.size(); ++k)
                if (cu[k] - cu[k - 1] > 1.f) cuts.push_back(0.5f * (cu[k] + cu[k - 1]));
            if (zdeep[static_cast<std::size_t>(zb.arm)]) {
                // a zebra through the islands: walkers wait in each island's gap (the island either side of them),
                // the lanes' own cuts there dropped
                std::vector<float> keep;
                std::vector<std::pair<float, float>> gaps;
                for (const auto& s : isl_spans(zb.arm, zeb_dep, true))
                    if (s.second - s.first >= 1.f && s.second > ukl + 0.5f && s.first < ukr - 0.5f) gaps.push_back(s);
                for (float c : cuts) {
                    bool in_gap = false;
                    for (const auto& g : gaps) in_gap |= c > g.first - 0.8f && c < g.second + 0.8f;
                    if (!in_gap) keep.push_back(c);
                }
                for (const auto& g : gaps) keep.push_back((std::clamp)(0.5f * (g.first + g.second), ukl + 0.6f, ukr - 0.6f));
                std::sort(keep.begin(), keep.end());
                cuts.swap(keep);
            }
        }
        auto leg = [&](V2 a, float za, V2 b, float zb2, bool over_road = false, int dir = 2) {
            JunctionPath p{};
            arc_path(a, unit(b - a), b, p);
            p.z = za;
            p.grad_start = p.grad_end = (zb2 - za) / (std::max)(p.length, 0.01f);
            p.typ = 1;
            p.width = w;
            p.direction = dir;
            LinkTag lt;
            lt.fa = &A;
            lt.fl = zb.pl;
            lt.ta = &A;
            lt.tl = zb.pr;
            lt.ped_arm = zb.arm;
            lt.stop = over_road;
            add_paths({p}, 0, lt);
        };
        // over the road from u0 to u1 in pieces: with lights one way each (the light only where it starts, so
        // nobody is held halfway), a little apart; without, one chain both ways
        auto walk_over = [&](V2 pa, V2 pb, float u0, float u1) {
            std::vector<float> us{u0};
            // (a narrow street without lights is crossed in one go: every piece is one more path for the game to search)
            const bool one_go = !lit && !zdeep[static_cast<std::size_t>(zb.arm)] && std::fabs(u1 - u0) <= 9.f;
            for (float c : cuts)
                if (!one_go && (c - u0) * (c - u1) < 0.f) us.push_back(c);
            us.push_back(u1);
            if (u1 < u0) std::sort(us.begin() + 1, us.end() - 1, std::greater<float>());
            else std::sort(us.begin() + 1, us.end() - 1);
            std::vector<V2> pts;
            for (std::size_t k = 0; k < us.size(); ++k)
                pts.push_back(k == 0 ? pa : k + 1 == us.size() ? pb : on_it(us[k]));
            auto chain = [&](V2 off, bool fwd, int dir) {
                const std::size_t m = pts.size();
                for (std::size_t k = 0; k + 1 < m; ++k) {
                    const std::size_t i0 = fwd ? k : m - 1 - k, i1 = fwd ? k + 1 : m - 2 - k;
                    // (the ends shared by both ways: there they join the sidewalk's paths)
                    const V2 a = pts[i0] + (i0 == 0 || i0 + 1 == m ? V2{0.f, 0.f} : off);
                    const V2 b = pts[i1] + (i1 == 0 || i1 + 1 == m ? V2{0.f, 0.f} : off);
                    leg(a, z_top(a), b, z_top(b), k == 0, dir);
                }
            };
            if (lit) {
                const V2 o = A.d * 0.35f;
                chain(o, true, 0);
                chain(o * -1.f, false, 0);
            } else {
                chain(V2{0.f, 0.f}, true, 2);
            }
        };
        // (the sidewalk point level with the zebra only where the walk goes on forward through it: in a small
        // junction the kerb at the zebra lies out past the mouth's own lane, and the walk zigzagged out and back)
        auto via_ok = [&](V2 a, V2 w, V2 k) {
            const float l1 = vlen(w - a), l2 = vlen(k - w);
            if (l1 < 0.3f || l2 < 0.3f) return false;
            return dot((w - a) * (1.f / l1), (k - w) * (1.f / l2)) > 0.3f;
        };
        if (via_ok(Ml, Wl, Kl)) {
            leg(Ml, sl.z, Wl, sl.z);
            leg(Wl, sl.z, Kl, zKl);
        } else {
            leg(Ml, sl.z, Kl, zKl);
        }
        if (A.median && med_zebra[static_cast<std::size_t>(zb.arm)]) {
            // over the avenue in two halves: walkers wait on the median between them (its own lights)
            const V2 ML = on_it(A.med_l - 0.05f), MR = on_it(A.med_r + 0.05f);
            const V2 ML2 = on_it(A.med_l + 0.3f), MR2 = on_it(A.med_r - 0.3f);
            const float zML = z_top(ML), zMR = z_top(MR);
            walk_over(Kl, ML, ukl + 0.05f, A.med_l - 0.05f);
            leg(ML, zML, ML2, z_road(ML2) + A.med_h);
            leg(ML2, z_road(ML2) + A.med_h, MR2, z_road(MR2) + A.med_h);
            leg(MR2, z_road(MR2) + A.med_h, MR, zMR);
            walk_over(MR, Kr, A.med_r + 0.05f, ukr - 0.05f);
        } else {
            walk_over(Kl, Kr, ukl + 0.05f, ukr - 0.05f);
        }
        if (via_ok(Kr, Wr, Mr)) {
            leg(Kr, zKr, Wr, sr.z);
            leg(Wr, sr.z, Mr, sr.z);
        } else {
            leg(Kr, zKr, Mr, sr.z);
        }
    }
    } // (not a trial)
    for (std::size_t ai_i = 0; ai_i < arms.size(); ++ai_i) {
        const Arm& a = arms[ai_i];
        JunctionArmInfo ai;
        ai.spline_id = a.sp->id;
        ai.moves = arm_moves[ai_i];
        ai.moves_possible = arm_possible[ai_i];
        ai.links = arm_links[ai_i];
        ai.in_sli = arm_in_sli[ai_i];
        ai.sli_name = omsi::path_utf8(a.sp->sli_path.filename());
        ai.member_ids = a.members.empty() ? std::vector<std::int32_t>{a.sp->id} : a.members;
        if (ai.member_ids.size() > 1) ai.sli_name += " +" + std::to_string(ai.member_ids.size() - 1);
        ai.road_width = a.road_r - a.road_l;
        ai.sidewalk_left = a.road_l - a.side_l;
        ai.sidewalk_right = a.side_r - a.road_r;
        ai.mouth_x = a.E.x;
        ai.mouth_y = a.E.y;
        ai.dir_x = a.d.x;
        ai.dir_y = a.d.y;
        ai.u_l = a.road_l;
        ai.u_r = a.road_r;
        if (a.median) {
            ai.median = true;
            ai.med_l = a.med_l;
            ai.med_r = a.med_r;
            ai.med_z = spline::evaluate_spline(*a.sp, a.along_at(0.5f * (a.med_l + a.med_r)), 0.5f * (a.med_l + a.med_r) * a.k,
                                               a.surf_z(a.med_l) + a.med_h).z;
        }
        ai.in_side = -sigma;
        for (const auto* l : lanes_of(a, false, 0)) ai.out_sli.push_back(l->sli);
        for (const auto& zb : zebras)
            if (zb.arm == static_cast<int>(ai_i)) {
                ai.zebra_dep = zdep[ai_i];
                ai.zebra_half = zhalf(ai_i);
                ai.zebra_dl = zmid(ai_i, a.road_l), ai.zebra_dr = zmid(ai_i, a.road_r);
                ai.zebra_ul = kerb_u(zb.arm, ai.zebra_dl, true), ai.zebra_ur = kerb_u(zb.arm, ai.zebra_dr, false);
            }
        ai.side_l = a.side_l;
        ai.side_r = a.side_r;
        ai.stop_dep = stop_at[ai_i];
        {
            const float zl = a.surf_z(a.road_l) + a.kerb_l, zr = a.surf_z(a.road_r) + a.kerb_r;
            ai.z_l = spline::evaluate_spline(*a.sp, a.along_at(a.road_l), a.road_l * a.k, zl).z;
            ai.z_r = spline::evaluate_spline(*a.sp, a.along_at(a.road_r), a.road_r * a.k, zr).z;
        }
        for (const auto& ln : a.lanes) {
            JunctionLaneInfo li;
            li.sli = ln.sli;
            li.spline_id = ln.src ? ln.src->id : a.sp->id;
            li.src_sli = ln.src ? ln.src_sli : ln.sli;
            li.lateral = ln.lat_raw;
            li.width = ln.width;
            li.typ = ln.typ;
            li.bus = ln.bus;
            li.closed = ln.closed;
            li.in = ln.in;
            li.out = ln.out;
            ai.lanes.push_back(li);
        }
        std::sort(ai.lanes.begin(), ai.lanes.end(),
                  [](const JunctionLaneInfo& x, const JunctionLaneInfo& y) { return x.sli < y.sli; });
        for (const auto& ln : a.lanes) {
            if (ln.typ == 1) ++ai.peds;
            else {
                ai.lanes_in += ln.in ? 1 : 0;
                ai.lanes_out += ln.out ? 1 : 0;
            }
        }
        res.arms.push_back(ai);
    }
    if (prm.links_only) return res;
    for (const auto& t : table_bars) lay(t[0], t[1], t[2], static_cast<int>(t[3])); // (after every island, so none lies under one)
    {
        // the islands' kerbs: painted yellow (as round the islands and median ends of Buenos Aires), else the kerb
        const int mk = prm.yellow_kerbs ? gen_mat("kerbyellow") : kMatKerb;
        const int mgr = prm.grass ? gen_mat("grass") : kMatIsland;
        for (auto& tq : res.mesh.triangles) {
            if (tq.material == kMatIslandKerb) tq.material = static_cast<std::uint16_t>(mk);
            else if (tq.material == kMatGreen) tq.material = static_cast<std::uint16_t>(mgr);
            else if (tq.material == kGrassTop) tq.material = static_cast<std::uint16_t>(gen_mat("grass"));
        }
    }
    // (by material again: the marks laid after the paths, painted ones last over the road)
    std::stable_sort(res.mesh.triangles.begin(), res.mesh.triangles.end(),
                     [](const o3d::TriangleU32& x, const o3d::TriangleU32& y) { return x.material < y.material; });
    // (the user's own correction of the height: the whole crossing - plate, marks, paths - up or down)
    res.cz += (std::clamp)(prm.z_offset, -3.f, 3.f);
    if (!circ) plan_junction_signals(res, prm.signals);
    if (res.mesh.triangles.empty()) res.error = i18n::tr_lit("No salio ninguna superficie (revisá que las calles rodeen un hueco).");
    return res;
}

void plan_junction_signals(JunctionResult& r, const JunctionSignalParams& sp) {
    namespace i18n = omsi::ui::i18n;
    r.signals = {};
    if (r.src) { // (planned again by the panel: the note says so too)
        auto n = std::make_shared<JunctionNote>(*r.src);
        n->prm.signals = sp;
        r.src = std::move(n);
    }
    for (auto& p : r.paths) p.tl = -1;
    const int n = static_cast<int>(r.arms.size());
    if (!sp.enabled || n < 2 || r.ring_radius_used > 0.f) return;
    // roads with traffic coming in, and which of them may turn across from 2+ lanes (a turn arrow)
    std::vector<char> has_in(static_cast<std::size_t>(n), 0), arrow(static_cast<std::size_t>(n), 0);
    for (const auto& p : r.paths)
        if (p.typ == 0 && p.first && p.from_arm >= 0 && p.from_arm < n) {
            has_in[static_cast<std::size_t>(p.from_arm)] = 1;
            if (p.move == 2) arrow[static_cast<std::size_t>(p.from_arm)] = 1;
        }
    // the metrobus: roads only buses come in by (its lanes drawn as a road of their own) beside others with cars
    std::vector<char> bus_road(static_cast<std::size_t>(n), 0), bus_in_it(static_cast<std::size_t>(n), 0), held(static_cast<std::size_t>(n), 0);
    std::vector<int> over_bus(static_cast<std::size_t>(n), 0); // (bits: the turns, 1 << move, that wait for a stage without buses)
    if (sp.bus_own) {
        bool cars = false;
        for (int a = 0; a < n; ++a) {
            bool bus = false, car = false;
            for (const auto& q : r.arms[static_cast<std::size_t>(a)].lanes)
                if (q.typ == 0 && q.in) (q.bus ? bus : car) = true;
            bus_road[static_cast<std::size_t>(a)] = bus && !car && has_in[static_cast<std::size_t>(a)];
            bus_in_it[static_cast<std::size_t>(a)] = bus && car;
            cars |= car && has_in[static_cast<std::size_t>(a)];
        }
        if (!cars) std::fill(bus_road.begin(), bus_road.end(), static_cast<char>(0));
        junction_move_cross(r);
    }
    for (int a = 0; a < n; ++a) {
        const auto& ai = r.arms[static_cast<std::size_t>(a)];
        const bool off = std::find(sp.no_arrow.begin(), sp.no_arrow.end(), ai.spline_id) != sp.no_arrow.end();
        held[static_cast<std::size_t>(a)] = sp.bus_own && !off && !bus_road[static_cast<std::size_t>(a)];
        if (held[static_cast<std::size_t>(a)] && bus_in_it[static_cast<std::size_t>(a)] && arrow[static_cast<std::size_t>(a)]) over_bus[static_cast<std::size_t>(a)] = 1 << 2; // (over its own bus lanes)
        if (!sp.turn_arrows || off || ai.lanes_in < 2) arrow[static_cast<std::size_t>(a)] = 0;
        if (bus_road[static_cast<std::size_t>(a)]) arrow[static_cast<std::size_t>(a)] = 0;
    }
    // stages: one road each, or two opposite roads together
    std::vector<char> used(static_cast<std::size_t>(n), 0);
    auto& st = r.signals.stages;
    std::vector<int> turn_of(static_cast<std::size_t>(n));
    for (int a = 0; a < n; ++a) turn_of[static_cast<std::size_t>(a)] = a;
    if (sp.by_axis)
        std::stable_sort(turn_of.begin(), turn_of.end(), [&](int a, int b) {
            const auto &A = r.arms[static_cast<std::size_t>(a)], &B = r.arms[static_cast<std::size_t>(b)];
            return A.lanes_in != B.lanes_in ? A.lanes_in > B.lanes_in : std::lround(std::fabs(A.dir_y) * 10.f) > std::lround(std::fabs(B.dir_y) * 10.f);
        });
    if (!sp.axes.empty()) {
        std::vector<JunctionSignalStage> told(sp.axes.size());
        bool fits = true;
        for (int a = 0; a < n; ++a) {
            if (!has_in[static_cast<std::size_t>(a)]) continue;
            const auto& A = r.arms[static_cast<std::size_t>(a)];
            std::size_t best = 0;
            float bd = -1.f;
            for (std::size_t k = 0; k < sp.axes.size(); ++k)
                if (const float d = std::fabs(A.dir_x * sp.axes[k].x + A.dir_y * sp.axes[k].y); d > bd) bd = d, best = k;
            for (const int b : told[best].arms) { // (no two that cross each other green together)
                const auto& B = r.arms[static_cast<std::size_t>(b)];
                fits &= std::fabs(A.dir_x * B.dir_x + A.dir_y * B.dir_y) > 0.7f;
            }
            told[best].arms.push_back(a);
        }
        for (std::size_t k = 0; k < told.size() && fits; ++k) {
            auto& s = told[k];
            s.min_green = sp.axes[k].min_green;
            for (std::size_t i = 0; i < s.arms.size(); ++i)
                s.name += (i ? " + " : "") + std::to_string(s.arms[i] + 1) + ". " + r.arms[static_cast<std::size_t>(s.arms[i])].sli_name;
            if (s.arms.empty()) s.name = i18n::tr_lit("Peatones");
        }
        if (fits) {
            st = std::move(told);
            std::fill(used.begin(), used.end(), static_cast<char>(1));
            std::fill(arrow.begin(), arrow.end(), static_cast<char>(0));
        }
    }
    const bool by_axes = !st.empty();
    for (const int a : turn_of) {
        if (used[static_cast<std::size_t>(a)] || !has_in[static_cast<std::size_t>(a)]) continue;
        used[static_cast<std::size_t>(a)] = 1;
        JunctionSignalStage s;
        s.arms.push_back(a);
        if (sp.by_axis) {
            const auto& A = r.arms[static_cast<std::size_t>(a)];
            for (int b = 0; b < n; ++b) {
                const auto& B = r.arms[static_cast<std::size_t>(b)];
                if (used[static_cast<std::size_t>(b)] || !has_in[static_cast<std::size_t>(b)] || std::fabs(A.dir_x * B.dir_x + A.dir_y * B.dir_y) < 0.82f) continue;
                used[static_cast<std::size_t>(b)] = 1;
                s.arms.push_back(b);
            }
        } else if (sp.pair_opposite) {
            const auto& A = r.arms[static_cast<std::size_t>(a)];
            int best = -1;
            float bd = -0.85f;
            for (int b = 0; b < n; ++b) {
                if (used[static_cast<std::size_t>(b)] || !has_in[static_cast<std::size_t>(b)]) continue;
                const auto& B = r.arms[static_cast<std::size_t>(b)];
                const float d = A.dir_x * B.dir_x + A.dir_y * B.dir_y;
                if (d < bd) {
                    bd = d;
                    best = b;
                }
            }
            if (best >= 0) {
                used[static_cast<std::size_t>(best)] = 1;
                s.arms.push_back(best);
            }
        }
        s.min_green = sp.min_green;
        for (std::size_t k = 0; k < s.arms.size(); ++k)
            s.name += (k ? " + " : "") + std::to_string(s.arms[k] + 1) + ". " + r.arms[static_cast<std::size_t>(s.arms[k])].sli_name;
        const auto arms_here = s.arms;
        st.push_back(std::move(s));
        // who turns over the bus lanes that have their green now waits for a stage of its own, the buses stopped: one for all of
        // them that do not cross each other
        const auto meet = [&](int a2, int turns, int b2, int others) {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    if ((turns >> i & 1) && (others >> j & 1) && r.move_cross[static_cast<std::size_t>((a2 * 3 + i) * n * 3 + b2 * 3 + j)]) return true;
            return false;
        };
        std::vector<int> wait;
        for (const int a2 : arms_here) {
            const auto x = static_cast<std::size_t>(a2);
            if (!held[x]) continue;
            for (const int b2 : arms_here)
                for (int mv = 1; mv < 3 && bus_road[static_cast<std::size_t>(b2)]; ++mv)
                    if (meet(a2, 1 << mv, b2, 7)) over_bus[x] |= 1 << mv;
            if (over_bus[x] && !arrow[x]) wait.push_back(a2); // (with an arrow its turn across has a stage already)
        }
        while (!wait.empty()) {
            JunctionSignalStage t;
            t.turn_arm = wait.front();
            t.min_green = sp.min_turn;
            std::vector<int> rest;
            for (const int a2 : wait) {
                const bool meets = std::any_of(t.arms.begin(), t.arms.end(), [&](int b2) { return meet(a2, over_bus[static_cast<std::size_t>(a2)], b2, over_bus[static_cast<std::size_t>(b2)]); });
                (meets ? rest : t.arms).push_back(a2);
            }
            for (std::size_t k = 0; k < t.arms.size(); ++k) {
                arrow[static_cast<std::size_t>(t.arms[k])] = 1;
                t.name += (k ? " + " : std::string(i18n::tr_lit("Giro "))) + std::to_string(t.arms[k] + 1) + ". " + r.arms[static_cast<std::size_t>(t.arms[k])].sli_name;
            }
            wait.swap(rest);
            st.push_back(std::move(t));
        }
        for (const int a2 : arms_here)
            if (arrow[static_cast<std::size_t>(a2)] && std::none_of(st.begin(), st.end(), [&](const auto& q) { return q.turn_arm >= 0 && std::find(q.arms.begin(), q.arms.end(), a2) != q.arms.end(); })) {
                JunctionSignalStage t;
                t.turn_arm = a2;
                t.min_green = sp.min_turn;
                t.name = std::string(i18n::tr_lit("Giro ")) + std::to_string(a2 + 1) + ". " +
                         r.arms[static_cast<std::size_t>(a2)].sli_name;
                st.push_back(std::move(t));
            }
    }
    if (st.size() < 2) {
        st.clear();
        return;
    }
    const std::size_t ns = st.size();
    // greens: the shares of what the stages' changes leave of the cycle; a stage under its minimum gets the
    // minimum and the others share the rest (the cycle grows when even the minimums do not fit)
    const float ry = (std::max)(0.f, sp.red_yellow), ye = (std::max)(0.f, sp.yellow), ar = (std::max)(0.f, sp.all_red);
    const float over = ry + ye + ar;
    std::vector<float> share(ns, 1.f / static_cast<float>(ns));
    if (sp.shares.size() == ns) {
        float sum = 0.f;
        for (const float v : sp.shares) sum += (std::max)(0.f, v);
        if (sum > 1e-4f)
            for (std::size_t i = 0; i < ns; ++i) share[i] = (std::max)(0.f, sp.shares[i]) / sum;
    }
    if (by_axes && sp.shares.empty()) {
        float sum = 0.f;
        for (std::size_t i = 0; i < ns; ++i) sum += share[i] = (std::max)(0.01f, sp.axes[i].share);
        for (auto& v : share) v /= sum;
    } else if (sp.by_axis && sp.shares.empty()) {
        float sum = 0.f;
        for (std::size_t i = 0; i < ns; ++i) {
            int most = 1;
            for (const int a : st[i].arms) most = (std::max)(most, r.arms[static_cast<std::size_t>(a)].lanes_in);
            sum += share[i] = st[i].turn_arm >= 0 ? 0.3f : 1.f + 0.3f * static_cast<float>(most - 1);
        }
        for (auto& v : share) v /= sum;
    }
    const float avail = (std::max)(0.f, sp.cycle_max - over * static_cast<float>(ns));
    std::vector<char> fixed(ns, 0);
    std::vector<float> g(ns, 0.f);
    for (int it = 0; it < 8; ++it) {
        float left = avail, sh = 0.f;
        for (std::size_t i = 0; i < ns; ++i)
            if (fixed[i]) left -= st[i].min_green;
            else sh += share[i];
        bool again = false;
        for (std::size_t i = 0; i < ns; ++i) {
            if (fixed[i]) {
                g[i] = st[i].min_green;
                continue;
            }
            g[i] = sh > 1e-5f ? (std::max)(0.f, left) * share[i] / sh : 0.f;
            if (g[i] < st[i].min_green - 1e-3f) {
                fixed[i] = 1;
                again = true;
            }
        }
        if (!again) break;
    }
    float t = 0.f;
    for (std::size_t i = 0; i < ns; ++i) {
        g[i] = (std::max)(std::floor(g[i] * 2.f + 1e-3f) * 0.5f, st[i].min_green); // half seconds, not over the cycle
        if (sp.by_axis && i + 1 == ns) g[i] += (std::max)(0.f, sp.cycle_max - (t + over + g[i])); // (all crossings in step)
        st[i].green = g[i];
        st[i].share = share[i];
        st[i].start = t;
        t += over + g[i];
    }
    const float cycle = t;
    r.signals.cycle = cycle;
    r.signals.cycle_grew = cycle > sp.cycle_max + 0.25f;
    // a light's phases from its green stages: red-yellow, green, yellow at each, red in between
    auto timeline = [&](const std::vector<char>& on) {
        std::vector<std::pair<int, float>> ph;
        auto put = [&](int phase, float d) {
            if (d <= 1e-3f) return;
            if (!ph.empty() && ph.back().first == phase) ph.back().second += d;
            else ph.push_back({phase, d});
        };
        for (std::size_t i = 0; i < ns; ++i) {
            if (on[i]) {
                const bool cont = on[(i + ns - 1) % ns] != 0; // green already: no red-yellow, no yellow between
                put(cont ? 6 : 3, ry);
                put(6, g[i]);
                if (on[(i + 1) % ns]) put(6, ye + ar);
                else {
                    put(9, ye);
                    put(0, ar);
                }
            } else {
                put(0, over + g[i]);
            }
        }
        return ph;
    };
    auto& L = r.signals.lights;
    // (a light the user set on the timeline: its own greens instead of the stages')
    auto by_hand = [&](JunctionSignalLight& l) {
        for (const auto& m : sp.manual) {
            if (m.kind != l.kind || m.spline_id != r.arms[static_cast<std::size_t>(l.arm)].spline_id) continue;
            const bool ped = l.kind == 2;
            auto g2 = m.greens;
            for (auto& q : g2) q.second = (std::clamp)(q.second, 1.f, (std::max)(1.f, cycle - (ped ? 1.f : ry + ye + 1.f)));
            l.phases = junction_phases(g2, cycle, ped ? 0.f : ry, ped ? 0.f : ye);
            l.green = 0.f;
            for (const auto& [ph, d] : l.phases) l.green += ph == 6 ? d : 0.f;
            l.manual = true;
        }
    };
    std::vector<int> road_light(static_cast<std::size_t>(n), -1), turn_light(static_cast<std::size_t>(n), -1);
    for (int a = 0; a < n; ++a) {
        if (!has_in[static_cast<std::size_t>(a)]) continue;
        if (std::find(sp.unlit.begin(), sp.unlit.end(), r.arms[static_cast<std::size_t>(a)].spline_id) != sp.unlit.end()) continue;
        std::vector<char> on(ns, 0);
        float gs = 0.f;
        for (std::size_t i = 0; i < ns; ++i)
            if (st[i].turn_arm < 0 && std::find(st[i].arms.begin(), st[i].arms.end(), a) != st[i].arms.end()) {
                on[i] = 1;
                gs += g[i];
            }
        JunctionSignalLight l;
        l.name = "Road" + std::to_string(a + 1);
        l.kind = 0;
        l.arm = a;
        l.phases = timeline(on);
        l.green = gs;
        by_hand(l);
        road_light[static_cast<std::size_t>(a)] = static_cast<int>(L.size());
        L.push_back(std::move(l));
        if (arrow[static_cast<std::size_t>(a)]) {
            std::vector<char> on2(ns, 0);
            float g2 = 0.f;
            for (std::size_t i = 0; i < ns; ++i)
                if (st[i].turn_arm == a || (st[i].turn_arm >= 0 && std::find(st[i].arms.begin(), st[i].arms.end(), a) != st[i].arms.end())) {
                    on2[i] = 1;
                    g2 += g[i];
                }
            JunctionSignalLight lt;
            lt.name = "Turn" + std::to_string(a + 1);
            lt.kind = 1;
            lt.arm = a;
            lt.phases = timeline(on2);
            lt.green = g2;
            by_hand(lt);
            turn_light[static_cast<std::size_t>(a)] = static_cast<int>(L.size());
            L.push_back(std::move(lt));
        }
    }
    // pedestrians over road k: green while no car may drive over the crossing - k's own lights red and no turn
    // arrow running - starting after the all-red, ending early enough to walk over before k gets green
    std::vector<int> ped_light(static_cast<std::size_t>(n), -1);
    if (sp.ped) {
        constexpr float dt = 0.1f;
        const int steps = static_cast<int>(std::ceil(cycle / dt));
        // car movement at time t (index): per road, any non-red phase of its lights; any arrow
        auto busy_of = [&](int k) {
            std::vector<char> b(static_cast<std::size_t>(steps), 0);
            for (const auto& l : L) {
                if (!(l.arm == k || l.kind == 1)) continue;
                float acc = 0.f;
                for (const auto& [phase, d] : l.phases) {
                    if (phase != 0) {
                        const int i0 = static_cast<int>(acc / dt), i1 = static_cast<int>((acc + d) / dt);
                        for (int i = i0; i < i1 && i < steps; ++i) b[static_cast<std::size_t>(i)] = 1;
                    }
                    acc += d;
                }
            }
            return b;
        };
        for (int k = 0; k < n; ++k) {
            bool has_cross = false;
            for (const auto& p : r.paths) has_cross |= p.typ == 1 && p.ped_arm == k && p.first;
            if (!has_cross || !has_in[static_cast<std::size_t>(k)]) continue;
            const float width = r.arms[static_cast<std::size_t>(k)].road_width;
            const float clear = width / (std::max)(0.3f, sp.ped_speed);
            const auto busy = busy_of(k);
            const int nclear = static_cast<int>(std::ceil(clear / dt)), nar = static_cast<int>(std::ceil(ar / dt));
            std::vector<char> green(static_cast<std::size_t>(steps), 0);
            for (int i = 0; i < steps; ++i) {
                bool ok = true;
                for (int j = -nar; j <= nclear && ok; ++j) ok = !busy[static_cast<std::size_t>(((i + j) % steps + steps) % steps)];
                green[static_cast<std::size_t>(i)] = ok;
            }
            std::vector<std::pair<int, float>> ph;
            float gs = 0.f;
            for (int i = 0; i < steps; ++i) {
                const int phase = green[static_cast<std::size_t>(i)] ? 6 : 0;
                const float d = (std::min)(dt, cycle - static_cast<float>(i) * dt);
                if (phase == 6) gs += d;
                if (!ph.empty() && ph.back().first == phase) ph.back().second += d;
                else ph.push_back({phase, d});
            }
            const bool mine = std::any_of(sp.manual.begin(), sp.manual.end(), [&](const JunctionSignalManual& m) {
                return m.kind == 2 && m.spline_id == r.arms[static_cast<std::size_t>(k)].spline_id;
            });
            if (gs < 4.f && !mine) continue; // no room to cross: stays without a light (unsignalled)
            for (auto& q : ph) q.second = std::round(q.second * 10.f) / 10.f;
            JunctionSignalLight l;
            l.name = "Ped" + std::to_string(k + 1);
            l.kind = 2;
            l.arm = k;
            l.phases = std::move(ph);
            l.green = gs;
            l.width = width;
            by_hand(l);
            ped_light[static_cast<std::size_t>(k)] = static_cast<int>(L.size());
            L.push_back(std::move(l));
        }
    }
    junction_find_clashes(r);
    // the paths that stop at the lights
    for (auto& p : r.paths) {
        if (!p.first) continue;
        if (p.typ == 0 && p.from_arm >= 0 && p.from_arm < n) {
            const int a = p.from_arm;
            const bool turn = p.move == 2 || (p.move == 1 && (over_bus[static_cast<std::size_t>(a)] >> 1 & 1));
            p.tl = turn && turn_light[static_cast<std::size_t>(a)] >= 0 ? turn_light[static_cast<std::size_t>(a)] : road_light[static_cast<std::size_t>(a)];
        } else if (p.typ == 1 && p.ped_arm >= 0 && p.ped_arm < n) {
            p.tl = ped_light[static_cast<std::size_t>(p.ped_arm)];
        }
    }
    // a light of their own for the bus lanes beside other lanes: green with their road, over 3 s sooner (a long bus takes
    // longer to be across), and never with the road's turn arrow, whose cars would drive over them
    std::vector<int> bus_light(static_cast<std::size_t>(n), -1);
    const auto bus_in = [&](const JunctionArmInfo& ai, int sli) {
        return std::any_of(ai.lanes.begin(), ai.lanes.end(), [&](const auto& q) { return q.typ == 0 && q.in && q.bus && (sli < 0 || q.sli == sli); });
    };
    const auto sooner = [&](const JunctionSignalLight& of) {
        auto gr = junction_greens(of, cycle);
        for (auto& q : gr)
            if (q.second > 9.f) q.second -= 3.f;
        return junction_phases(gr, cycle, ry, ye);
    };
    for (int a = 0; a < n && sp.bus_own; ++a) {
        const auto& ai = r.arms[static_cast<std::size_t>(a)];
        const int road = road_light[static_cast<std::size_t>(a)];
        if (road >= 0 && bus_road[static_cast<std::size_t>(a)]) { // (a road of buses only: its light is theirs)
            auto& l = L[static_cast<std::size_t>(road)];
            l.name = "Bus" + std::to_string(a + 1);
            l.kind = 3;
            l.manual = false;
            l.phases = sooner(l);
            l.green = 0.f;
            for (const auto& [ph, d] : l.phases) l.green += ph == 6 ? d : 0.f;
            by_hand(l);
            bus_light[static_cast<std::size_t>(a)] = road;
            road_light[static_cast<std::size_t>(a)] = -1;
            continue;
        }
        if (road < 0 || !bus_in(ai, -1) || std::none_of(ai.lanes.begin(), ai.lanes.end(), [](const auto& q) { return q.typ == 0 && q.in && !q.bus; }) ||
            std::none_of(ai.lanes.begin(), ai.lanes.end(), [](const auto& q) { return q.typ == 0 && q.out && !q.in; }))
            continue;
        JunctionSignalLight l;
        l.name = "Bus" + std::to_string(a + 1);
        l.kind = 3;
        l.arm = a;
        l.phases = sooner(L[static_cast<std::size_t>(road)]);
        for (const auto& [ph, d] : l.phases) l.green += ph == 6 ? d : 0.f;
        by_hand(l);
        bus_light[static_cast<std::size_t>(a)] = static_cast<int>(L.size());
        L.push_back(std::move(l));
        for (auto& p : r.paths)
            if (p.first && p.typ == 0 && p.from_arm == a && bus_in(ai, p.from_sli)) p.tl = bus_light[static_cast<std::size_t>(a)];
    }
    // the poles: a vehicle signal at the kerb incoming traffic keeps to (facing it), a turn arrow just before
    // it, pedestrian signals at both ends of each signalled crossing (each facing the other end)
    if (sp.poles) {
        auto hdg = [](float dx, float dy) {
            float h = std::atan2(dx, dy) * (180.f / kPi);
            if (h < 0.f) h += 360.f;
            return h;
        };
        for (int a = 0; a < n; ++a) {
            const auto& ai = r.arms[static_cast<std::size_t>(a)];
            const float rx = ai.dir_y, ry2 = -ai.dir_x; // right of outward
            const bool right = ai.in_side > 0.f;
            int car_pole = -1;
            const float u = right ? ai.u_r + 0.6f : ai.u_l - 0.6f;
            const float z = right ? ai.z_r : ai.z_l;
            if (road_light[static_cast<std::size_t>(a)] >= 0) {
                JunctionPole p;
                p.kind = 0;
                p.light = road_light[static_cast<std::size_t>(a)];
                p.x = ai.mouth_x + rx * u;
                p.y = ai.mouth_y + ry2 * u;
                p.z = z;
                p.heading_deg = hdg(ai.dir_x, ai.dir_y);
                p.arm = a;
                car_pole = static_cast<int>(r.signals.poles.size());
                r.signals.poles.push_back(p);
            }
            // a turn arrow hangs over the road at the tip of the vehicle signal's whip beam (never a pole of its own)
            if (turn_light[static_cast<std::size_t>(a)] >= 0 && car_pole >= 0) {
                r.signals.poles[static_cast<std::size_t>(car_pole)].over_light = turn_light[static_cast<std::size_t>(a)];
            } else if (turn_light[static_cast<std::size_t>(a)] >= 0) {
                JunctionPole p;
                p.kind = 1;
                p.light = turn_light[static_cast<std::size_t>(a)];
                p.x = ai.mouth_x + rx * u + ai.dir_x * 1.2f;
                p.y = ai.mouth_y + ry2 * u + ai.dir_y * 1.2f;
                p.z = z;
                p.heading_deg = hdg(ai.dir_x, ai.dir_y);
                p.over_light = p.light;
                p.arm = a;
                r.signals.poles.push_back(p);
            }
            if (ped_light[static_cast<std::size_t>(a)] >= 0) {
                const bool deep = ai.zebra_dep > 4.f; // (put further in than the crossing tool ever does: its lights along)
                const float middle = deep ? -ai.zebra_dep : -2.5f; // the zebra's centre, inside the mouth
                for (int side = 0; side < 2; ++side) {
                    const float uu = side == 0 ? (deep ? ai.zebra_ul : ai.u_l) - 0.45f : (deep ? ai.zebra_ur : ai.u_r) + 0.45f;
                    const float depth = deep ? -(side == 0 ? ai.zebra_dl : ai.zebra_dr) : middle;
                    JunctionPole p;
                    p.kind = 2;
                    p.light = ped_light[static_cast<std::size_t>(a)];
                    p.x = ai.mouth_x + rx * uu + ai.dir_x * depth;
                    p.y = ai.mouth_y + ry2 * uu + ai.dir_y * depth;
                    p.z = side == 0 ? ai.z_l : ai.z_r;
                    p.heading_deg = side == 0 ? hdg(rx, ry2) : hdg(-rx, -ry2);
                    r.signals.poles.push_back(p);
                }
                if (ai.median) {
                    // on the median, both ways: walkers waiting halfway see their light
                    for (int side = 0; side < 2; ++side) {
                        const float uu = side == 0 ? ai.med_l + 0.45f : ai.med_r - 0.45f;
                        JunctionPole p;
                        p.kind = 2;
                        p.light = ped_light[static_cast<std::size_t>(a)];
                        p.x = ai.mouth_x + rx * uu + ai.dir_x * (middle + 1.8f);
                        p.y = ai.mouth_y + ry2 * uu + ai.dir_y * (middle + 1.8f);
                        p.z = ai.med_z;
                        p.heading_deg = side == 0 ? hdg(-rx, -ry2) : hdg(rx, ry2);
                        r.signals.poles.push_back(p);
                    }
                }
            }
        }
        // what lies on top there: 0 asphalt, 1 a sidewalk or an island, -1 nothing of the crossing's
        const auto top_at = [&](float x, float y, float* z = nullptr) {
            const float px = x - r.cx, py = y - r.cy;
            float zt = -1e9f;
            int top = -1;
            for (const auto& t : r.mesh.triangles) {
                const auto &A = r.mesh.vertices[t.i0].position, &B = r.mesh.vertices[t.i1].position, &C = r.mesh.vertices[t.i2].position;
                const float ar = (B[0] - A[0]) * (C[1] - A[1]) - (B[1] - A[1]) * (C[0] - A[0]);
                if (std::fabs(ar) < 1e-6f) continue;
                const float u = ((B[0] - px) * (C[1] - py) - (B[1] - py) * (C[0] - px)) / ar;
                const float v = ((C[0] - px) * (A[1] - py) - (C[1] - py) * (A[0] - px)) / ar, w = 1.f - u - v;
                if (u < 0.f || v < 0.f || w < 0.f) continue;
                const float zz = u * A[2] + v * B[2] + w * C[2];
                if (zz <= zt) continue;
                zt = zz;
                const std::string* gen = t.material < r.materials.size() ? &r.materials[t.material].generated : nullptr;
                top = t.material == 0 || (gen && !gen->empty() && *gen != "grass" && *gen != "kerbyellow") ? 0 : 1;
            }
            if (z && top >= 0) *z = r.cz + zt;
            return top;
        };
        // no room for a pole: asphalt of the crossing, or of any of its roads from the mouth on (bus lanes too)
        const auto on_asphalt = [&](float x, float y) {
            for (const auto& b : r.arms) {
                const float dx = x - b.mouth_x, dy = y - b.mouth_y;
                const float al = dx * b.dir_x + dy * b.dir_y, u = dx * b.dir_y - dy * b.dir_x;
                if (al < -0.05f || al > 25.f || u < b.u_l - 0.2f || u > b.u_r + 0.2f) continue;
                if (b.median && u > b.med_l + 0.2f && u < b.med_r - 0.2f) continue;
                return true;
            }
            constexpr float m = 0.2f;
            for (const auto& [ox, oy] : {std::pair{0.f, 0.f}, std::pair{m, 0.f}, std::pair{-m, 0.f}, std::pair{0.f, m}, std::pair{0.f, -m}})
                if (top_at(x + ox, y + oy) == 0) return true;
            return false;
        };
        if (sp.far_side) {
            const std::size_t near_ones = r.signals.poles.size();
            for (int a = 0; a < n; ++a) {
                if (road_light[static_cast<std::size_t>(a)] < 0) continue;
                const auto& ai = r.arms[static_cast<std::size_t>(a)];
                // its drivers leave the crossing by the road across, if there is one
                int o = -1;
                float bd = -0.8f, bo = 1e9f;
                for (int b = 0; b < n; ++b) {
                    const auto& bi = r.arms[static_cast<std::size_t>(b)];
                    const float d = ai.dir_x * bi.dir_x + ai.dir_y * bi.dir_y;
                    if (b == a || bi.lanes_out == 0 || d > -0.8f) continue;
                    const float off = std::fabs((bi.mouth_x - ai.mouth_x) * ai.dir_y - (bi.mouth_y - ai.mouth_y) * ai.dir_x); // (beside its line)
                    if (off < bo - 1.f || (off < bo + 1.f && d < bd)) o = b, bd = d, bo = off;
                }
                JunctionPole p;
                p.kind = 0;
                p.light = road_light[static_cast<std::size_t>(a)];
                p.heading_deg = hdg(ai.dir_x, ai.dir_y);
                p.arm = a;
                bool ok = false;
                if (o >= 0) {
                    // the sidewalk on the side they drive out on
                    const auto& oi = r.arms[static_cast<std::size_t>(o)];
                    const float sg = oi.in_side > 0.f ? -1.f : 1.f;
                    const float edge = sg > 0.f ? oi.u_r : oi.u_l;
                    const float walk = (std::max)(sg > 0.f ? oi.side_r - oi.u_r : oi.u_l - oi.side_l, sg > 0.f ? oi.sidewalk_right : oi.sidewalk_left);
                    if (walk >= 0.9f)
                        for (const float al : {0.f, 1.f, 2.f, 3.f, -1.f}) {
                            p.x = oi.mouth_x + oi.dir_x * al + oi.dir_y * (edge + sg * 0.6f);
                            p.y = oi.mouth_y + oi.dir_y * al - oi.dir_x * (edge + sg * 0.6f);
                            p.z = sg > 0.f ? oi.z_r : oi.z_l;
                            if ((ok = !on_asphalt(p.x, p.y))) break;
                        }
                    if (ai.lanes_in >= 3 && oi.u_r - oi.u_l > 5.5f) {
                        p.beam = 2;
                        // to the road's middle: left of the way the head looks, or right
                        const float vx = -oi.dir_y * sg, vy = oi.dir_x * sg;
                        p.beam_left = -vx * ai.dir_y + vy * ai.dir_x > 0.f;
                    }
                } else {
                    // a street that ends here: on the sidewalk they look at
                    const float u0 = (ai.in_side > 0.f ? ai.u_r : ai.u_l) * (ai.lanes_out > 0 ? 0.5f : 0.f) + (ai.lanes_out > 0 ? 0.f : 0.5f * (ai.u_l + ai.u_r));
                    bool road = false;
                    for (float s = 1.f; s < 60.f && !ok; s += 0.25f) {
                        const float x = ai.mouth_x + ai.dir_y * u0 - ai.dir_x * s, y = ai.mouth_y - ai.dir_x * u0 - ai.dir_y * s;
                        const int t = top_at(x, y);
                        if (t < 0 && road) break;
                        road |= t == 0;
                        if (!road || t != 1 || top_at(x - ai.dir_x * 1.6f, y - ai.dir_y * 1.6f) == 0) continue;
                        p.x = x - ai.dir_x * 0.6f, p.y = y - ai.dir_y * 0.6f;
                        ok = top_at(p.x, p.y, &p.z) == 1 && !on_asphalt(p.x, p.y);
                        if (!ok) break;
                    }
                }
                // (an avenue's halves and its bus lanes: one head there says it for all that look the same way)
                for (std::size_t k = near_ones; k < r.signals.poles.size() && ok; ++k) {
                    const auto& q = r.signals.poles[k];
                    ok = std::hypot(q.x - p.x, q.y - p.y) > 2.f || std::fabs(std::remainder(q.heading_deg - p.heading_deg, 360.f)) > 30.f;
                }
                if (ok) r.signals.poles.push_back(p);
            }
        }
        if (sp.clear_poles) {
            std::vector<JunctionPole> kept, lost;
            for (auto p : r.signals.poles) {
                bool ok = !on_asphalt(p.x, p.y);
                if (!ok) {
                    // the road it is beside: along it, and away from it up to 1.2 m
                    const JunctionArmInfo* b = nullptr;
                    float bd = 1e9f, u = 0.f;
                    for (const auto& q : r.arms) {
                        const float dx = p.x - q.mouth_x, dy = p.y - q.mouth_y, uu = dx * q.dir_y - dy * q.dir_x;
                        const float d = std::fabs(dx * q.dir_x + dy * q.dir_y) + (std::max)({0.f, uu - q.u_r, q.u_l - uu});
                        if (d < bd) bd = d, b = &q, u = uu;
                    }
                    const float x0 = p.x, y0 = p.y;
                    const float sg = b && u < 0.5f * (b->u_l + b->u_r) ? -1.f : 1.f;
                    for (const float out : {0.f, 0.4f, 0.8f, 1.2f})
                        for (const float al : {0.f, 0.7f, -0.7f, 1.5f, 2.5f}) {
                            if (ok || !b) continue;
                            const float x = x0 + b->dir_x * al + b->dir_y * out * sg, y = y0 + b->dir_y * al - b->dir_x * out * sg;
                            if (on_asphalt(x, y)) continue;
                            p.x = x, p.y = y, ok = true;
                        }
                }
                if (ok) kept.push_back(p);
                else if (p.kind == 0 && p.arm >= 0) lost.push_back(p);
            }
            // a street whose cars were left without a light: farther along either of its kerbs, and farther off them (an
            // island, the verge beside it). It had its stages all the same, and nobody saw why the cars stopped.
            for (auto& p : lost) {
                if (std::any_of(kept.begin(), kept.end(), [&](const JunctionPole& q) { return q.kind == 0 && q.light == p.light; })) continue;
                const auto& b = r.arms[static_cast<std::size_t>(p.arm)];
                const bool right = (p.x - b.mouth_x) * b.dir_y - (p.y - b.mouth_y) * b.dir_x > 0.5f * (b.u_l + b.u_r);
                bool ok = false;
                for (const float out : {0.5f, 1.f, 1.6f, 2.4f, 3.2f})
                    for (const bool own : {true, false})
                        for (const float al : {0.f, 1.5f, 3.f, 5.f, 7.f, -1.5f, -3.f, -5.f}) {
                            if (ok) continue;
                            const bool rt = own == right;
                            const float u = rt ? b.u_r + out : b.u_l - out;
                            const float x = b.mouth_x + b.dir_x * al + b.dir_y * u, y = b.mouth_y + b.dir_y * al - b.dir_x * u;
                            if (on_asphalt(x, y)) continue;
                            p.x = x, p.y = y, p.z = rt ? b.z_r : b.z_l, p.beam = 0, ok = true;
                        }
                if (ok) kept.push_back(p);
                else ++r.signals.dark;
            }
            if (!kept.empty()) r.signals.poles = std::move(kept); // (lights with nothing to show them would stay dark)
        }
        // one mast for the heads close together (under 3 m, the same sidewalk): the pedestrian head on the vehicle
        // signal's mast, lower, the vehicle head higher - a vehicle signal's mast first, then any pedestrian one
        auto& P = r.signals.poles;
        share_posts(P); // (two vehicle signals in one place: one mast)
        std::vector<int> guests(P.size(), 0);
        for (int pass = 0; pass < 2; ++pass)
            for (std::size_t i = 0; i < P.size(); ++i) {
                if (P[i].host >= 0 || guests[i] > 0 || P[i].kind == 0) continue;
                int best = -1;
                float bd = 3.f;
                for (std::size_t j = 0; j < P.size(); ++j) {
                    if (j == i || P[j].host >= 0) continue;
                    if ((pass == 0) != (P[j].kind == 0)) continue;
                    if (pass == 1 && j > i && guests[j] == 0) continue; // (a pair of pedestrian poles: the first hosts)
                    if (std::fabs(P[j].z - P[i].z) > 0.3f) continue;
                    const float d = std::hypot(P[j].x - P[i].x, P[j].y - P[i].y);
                    if (d < bd) {
                        bd = d;
                        best = static_cast<int>(j);
                    }
                }
                if (best < 0) continue;
                P[i].host = best;
                ++guests[static_cast<std::size_t>(best)];
            }
        for (std::size_t i = 0; i < P.size(); ++i) {
            if (P[i].host >= 0) {
                auto& h = P[static_cast<std::size_t>(P[i].host)];
                P[i].head_h = h.kind == 2 ? h.head_h : P[i].kind == 2 ? 2.05f : 2.55f; // (two walkers' heads back to back)
                if (h.kind != 2) h.head_h = 2.95f;
            }
        }
        stack_heads(P);
        // the bus lanes' own post (last: nothing hangs on it, nor moves it): on the kerb between them and the other lanes
        for (int a = 0; a < n; ++a) {
            if (bus_light[static_cast<std::size_t>(a)] < 0) continue;
            const auto& ai = r.arms[static_cast<std::size_t>(a)];
            if (bus_road[static_cast<std::size_t>(a)]) { // (on the kerb that parts them from the cars, whichever side has room)
                JunctionPole p;
                p.kind = 3;
                p.light = bus_light[static_cast<std::size_t>(a)];
                p.heading_deg = hdg(ai.dir_x, ai.dir_y);
                p.arm = a;
                bool ok = false;
                const auto stand = [&](bool right, float off, float al) {
                    const float u = right ? ai.u_r + off : ai.u_l - off;
                    p.x = ai.mouth_x + ai.dir_y * u + ai.dir_x * al;
                    p.y = ai.mouth_y - ai.dir_x * u + ai.dir_y * al;
                    p.z = right ? ai.z_r : ai.z_l;
                };
                for (const bool right : {ai.in_side > 0.f, ai.in_side <= 0.f})
                    for (const float off : {0.45f, 0.3f, 0.7f})
                        for (const float al : {0.4f, 1.5f, 3.f}) {
                            if (ok) continue;
                            stand(right, off, al);
                            ok = !on_asphalt(p.x, p.y);
                        }
                if (!ok) stand(ai.in_side > 0.f, 0.3f, 0.4f);
                r.signals.poles.push_back(p);
                continue;
            }
            // (lateral of the .sli to m right of outward: the lanes in lie on in_side)
            float in_lat = 0.f, out_lat = 0.f, bus = 0.f, car = 1e9f;
            int ni = 0, no = 0;
            for (const auto& q : ai.lanes)
                if (q.typ == 0 && q.in != q.out) (q.in ? in_lat : out_lat) += q.lateral, ++(q.in ? ni : no);
            if (ni == 0 || no == 0) continue;
            in_lat /= static_cast<float>(ni), out_lat /= static_cast<float>(no);
            const float k = (in_lat - out_lat) * ai.in_side > 0.f ? 1.f : -1.f;
            int nb = 0;
            for (const auto& q : ai.lanes)
                if (q.typ == 0 && q.in && q.bus) bus += q.lateral, ++nb;
            if (nb == 0) continue;
            bus /= static_cast<float>(nb);
            for (const auto& q : ai.lanes) // the car lane next to them
                if (q.typ == 0 && q.in && !q.bus && std::fabs(q.lateral - bus) < std::fabs(car - bus)) car = q.lateral;
            if (car > 1e8f || std::fabs(car - bus) > 9.f) continue;
            const float u = (bus + (car > bus ? 1.f : -1.f) * (std::min)(1.75f, std::fabs(car - bus) * 0.5f)) * k;
            JunctionPole p;
            p.kind = 3;
            p.light = bus_light[static_cast<std::size_t>(a)];
            p.x = ai.mouth_x + ai.dir_y * u + ai.dir_x * 0.4f;
            p.y = ai.mouth_y - ai.dir_x * u + ai.dir_y * 0.4f;
            p.z = (std::min)(ai.z_l, ai.z_r);
            p.heading_deg = hdg(ai.dir_x, ai.dir_y);
            p.arm = a;
            r.signals.poles.push_back(p);
        }
        if (sp.place.real) stand_signal_posts(r, sp);
    }
}

// ---- the note at the end of a crossing's .sco: the options and streets it was made from ----
// One "#fed <what> <values>" per line, numbers as the classic locale writes them; a line or a field an older or newer
// version does not know is skipped. Positions are relative to the object (its middle, not turned).
namespace {

template <class P, class F>
void note_scalars(P& p, F&& f) {
    f("kind", p.kind);
    f("pedestrians", p.pedestrians);
    f("sidewalks", p.sidewalks);
    f("crossings", p.crossings);
    f("corner_radius", p.corner_radius);
    f("ring_radius", p.ring_radius);
    f("ring_width", p.ring_width);
    f("flare", p.flare);
    f("ring_lanes", p.ring_lanes);
    f("texture_arm", p.texture_arm);
    f("texture_scale", p.texture_scale);
    f("tex_road_m", p.tex_road_m);
    f("variant", p.variant);
    f("ring_dx", p.ring_dx);
    f("ring_dy", p.ring_dy);
    f("ring_at", p.ring_at);
    f("dome", p.dome);
    f("stop_lines", p.stop_lines);
    f("british", p.british);
    f("hong_kong", p.hong_kong);
    f("drive_side", p.drive_side);
    f("refuges", p.refuges);
    f("island_style", p.island_style);
    f("z_offset", p.z_offset);
    f("turn_islands", p.turn_islands);
    f("slip_lanes", p.slip_lanes);
    f("raised_crossings", p.raised_crossings);
    f("lane_arrows", p.lane_arrows);
    f("yellow_box", p.yellow_box);
    f("yellow_kerbs", p.yellow_kerbs);
    f("median_ext", p.median_ext);
    f("lane_lines", p.lane_lines);
    f("centre_yellow", p.centre_yellow);
    f("give_way_marks", p.give_way_marks);
    f("island_frames", p.island_frames);
    f("grass", p.grass);
    f("edge_lines", p.edge_lines);
    f("edge_yellow", p.edge_yellow);
    f("corner_zigzag", p.corner_zigzag);
    f("bike_red", p.bike_red);
    f("turn_guides", p.turn_guides);
    f("guides_yellow", p.guides_yellow);
    f("trees", p.trees);
    f("lamps", p.lamps);
    f("splitters", p.splitters);
    f("bus_no_across", p.bus_no_across);
    f("bus_paint", p.bus_paint);
    f("zebra_islands", p.zebra_islands);
    f("ways_first", p.ways_first);
    auto& s = p.signals;
    f("sig.enabled", s.enabled);
    f("sig.far_side", s.far_side);
    f("sig.clear_poles", s.clear_poles);
    f("sig.poles", s.poles);
    f("sig.pair_opposite", s.pair_opposite);
    f("sig.by_axis", s.by_axis);
    f("sig.turn_arrows", s.turn_arrows);
    f("sig.ped", s.ped);
    f("sig.bus_own", s.bus_own);
    f("sig.cycle_max", s.cycle_max);
    f("sig.yellow", s.yellow);
    f("sig.red_yellow", s.red_yellow);
    f("sig.all_red", s.all_red);
    f("sig.min_green", s.min_green);
    f("sig.min_turn", s.min_turn);
    f("sig.ped_speed", s.ped_speed);
    auto& w = s.place; // (written only where it is asked for: note_text_at)
    f("sig.place", w.real);
    f("sig.place.near", w.near_side);
    f("sig.place.far", w.beyond);
    f("sig.place.far_lanes", w.far_lanes);
    f("sig.place.arm_lanes", w.arm_lanes);
    f("sig.place.arm_far", w.arm_far);
    f("sig.place.per_lane", w.per_lane);
    f("sig.place.both_lanes", w.both_lanes);
    f("sig.place.far_most", w.far_most);
    f("sig.place.gap", w.gap);
}

template <class P, class F>
void note_textures(P& p, F&& f) {
    f("road", p.tex_road);
    f("side", p.tex_side);
    f("kerb", p.tex_kerb);
    f("island", p.tex_island);
}

// a file under the OMSI folder by its way from there (the map may be on another PC)
std::string note_path(const std::filesystem::path& p, const std::filesystem::path& root) {
    if (!root.empty()) {
        const auto rel = p.lexically_normal().lexically_relative(root.lexically_normal());
        if (!rel.empty() && *rel.begin() != "..") return omsi::path_utf8(rel);
    }
    return omsi::path_utf8(p);
}
std::filesystem::path note_file(const std::string& s, const std::filesystem::path& root) {
    const std::filesystem::path p(std::u8string(s.begin(), s.end()));
    return p.empty() || p.is_absolute() || root.empty() ? p : root / p;
}

std::string note_text_at(const JunctionNote& src, float cx, float cy, float cz, const std::filesystem::path& root) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(7);
    const auto num = [](float v) { return std::isfinite(v) ? v : 0.f; };
    const auto& p = src.prm;
    o << "\n#fed v " << src.version << "\n";
    note_scalars(p, [&](const char* name, const auto& v) {
        if (!p.signals.place.real && std::string_view(name).starts_with("sig.place")) return;
        o << "#fed p " << name << ' ';
        if constexpr (std::is_same_v<std::decay_t<decltype(v)>, float>) o << num(v);
        else o << static_cast<int>(v);
        o << '\n';
    });
    if (p.ring_at) o << "#fed ring " << num(p.ring_x - cx) << ' ' << num(p.ring_y - cy) << '\n';
    note_textures(p, [&](const char* name, const std::filesystem::path& f) {
        if (!f.empty()) o << "#fed tex " << name << ' ' << note_path(f, root) << '\n';
    });
    if (!src.arm_ang.empty()) {
        o << "#fed arms";
        for (const float a : src.arm_ang) o << ' ' << num(a);
        o << '\n';
    }
    if (!p.corner_radii.empty()) {
        o << "#fed corners";
        for (const float c : p.corner_radii) o << ' ' << num(c);
        o << '\n';
    }
    if (!p.through.empty()) {
        o << "#fed through";
        for (const auto id : p.through) o << ' ' << id;
        o << '\n';
    }
    for (const auto& a : p.signals.axes) o << "#fed axis " << num(a.x) << ' ' << num(a.y) << ' ' << num(a.share) << ' ' << num(a.min_green) << '\n';
    if (!p.main_roads.empty()) {
        o << "#fed main";
        for (const auto id : p.main_roads) o << ' ' << id;
        o << '\n';
    }
    for (const auto& u : p.lane_rules) {
        o << "#fed rule " << u.spline_id;
        for (const auto m : u.moves) o << ' ' << static_cast<int>(m);
        o << '\n';
    }
    for (const auto& l : p.lane_opts)
        o << "#fed lane " << l.spline_id << ' ' << l.sli_path << ' ' << num(l.width) << ' ' << l.group << ' ' << l.mode << ' ' << num(l.speed_kmh) << ' '
          << l.flow << ' ' << (l.bike ? 1 : 0) << ' ' << (l.bus ? 1 : 0) << '\n';
    for (const auto& a : p.arm_opts)
        o << "#fed arm " << a.spline_id << ' ' << a.kind << ' ' << a.median << ' ' << num(a.med_l) << ' ' << num(a.med_r) << ' ' << num(a.road_l) << ' '
          << num(a.road_r) << ' ' << num(a.side_l) << ' ' << num(a.side_r) << ' ' << num(a.zebra_dep) << ' ' << a.pocket << ' ' << num(a.in_l) << ' ' << num(a.in_r) << ' ' << num(a.in_len) << ' '
          << num(a.zebra_turn) << ' ' << num(a.zebra_wide) << ' ' << num(a.stop_dep) << '\n';
    for (const auto& k : p.link_picks) {
        o << "#fed link " << k.from_spline << ' ' << k.from_sli << ' ' << k.to_spline;
        for (const int s : k.to_sli) o << ' ' << s;
        o << '\n';
    }
    for (const auto& q : p.pole_opts) {
        const bool m = q.moved;
        o << "#fed pole " << (m ? 1 : 0) << ' ' << num(m ? q.x - cx : 0.f) << ' ' << num(m ? q.y - cy : 0.f) << ' ' << num(m ? q.z - cz : 0.f) << ' '
          << q.style << '\n';
    }
    if (!p.signals.shares.empty()) {
        o << "#fed shares";
        for (const float s : p.signals.shares) o << ' ' << num(s);
        o << '\n';
    }
    if (!p.signals.no_arrow.empty()) {
        o << "#fed noarrow";
        for (const auto id : p.signals.no_arrow) o << ' ' << id;
        o << '\n';
    }
    if (!p.signals.unlit.empty()) {
        o << "#fed unlit";
        for (const auto id : p.signals.unlit) o << ' ' << id;
        o << '\n';
    }
    for (const auto& m : p.signals.manual) {
        o << "#fed light " << m.spline_id << ' ' << m.kind;
        for (const auto& [s, l] : m.greens) o << ' ' << num(s) << ' ' << num(l);
        o << '\n';
    }
    const auto pts = [&](const std::vector<float>& x, const std::vector<float>& y) {
        const std::size_t n = (std::min)(x.size(), y.size());
        o << ' ' << n;
        for (std::size_t i = 0; i < n; ++i) o << ' ' << num(x[i] - cx) << ' ' << num(y[i] - cy);
    };
    for (std::size_t i = 0; i < p.corner_kerbs.size(); ++i) {
        if (p.corner_kerbs[i].empty()) continue;
        std::vector<float> x, y;
        for (const auto& [a, b] : p.corner_kerbs[i]) x.push_back(a), y.push_back(b);
        o << "#fed kerb " << p.corner_kerbs.size() << ' ' << i;
        pts(x, y);
        o << '\n';
    }
    for (const auto& i : p.real_islands) {
        o << "#fed island " << (i.raised ? 1 : 0) << ' ' << (i.green ? 1 : 0) + (i.mapped ? 2 : 0);
        pts(i.x, i.y);
        o << '\n';
    }
    for (const auto& l : p.lawns) o << "#fed lawn " << num(l.x - cx) << ' ' << num(l.y - cy) << ' ' << (l.grass ? 1 : 0) << '\n';
    for (const auto& w : p.ways) {
        o << "#fed way " << num(w.half) << ' ' << (w.oneway ? 1 : 0) << ' ' << (w.loose ? 1 : 0);
        pts(w.x, w.y);
        o << '\n';
    }
    for (const auto& w : p.beside) {
        o << "#fed beside " << num(w.half);
        pts(w.x, w.y);
        o << '\n';
    }
    for (const auto& t : p.routes) {
        o << "#fed route " << t.from_spline << ' ' << t.to_spline;
        pts(t.x, t.y);
        for (std::size_t i = 0; i < t.half.size() && i < t.oneway.size(); ++i) o << ' ' << num(t.half[i]) << ' ' << (t.oneway[i] ? 1 : 0);
        o << '\n';
    }
    for (const auto& s : src.streets)
        o << "#fed street " << s.id << ' ' << num(s.position.x - cx) << ' ' << num(s.position.y - cy) << ' ' << num(s.position.z - cz) << ' '
          << num(s.heading_deg) << ' ' << num(s.length) << ' ' << num(s.radius) << ' ' << num(s.start_grad) << ' ' << num(s.end_grad) << ' '
          << (s.is_spline_h ? 1 : 0) << ' ' << (s.use_delta_height ? 1 : 0) << ' ' << num(s.delta_height) << ' ' << num(s.cant_start) << ' '
          << num(s.cant_end) << ' ' << num(s.skew_start) << ' ' << num(s.skew_end) << ' ' << (s.mirror ? 1 : 0) << ' ' << note_path(s.sli_path, root)
          << '\n';
    return o.str();
}
std::string junction_note_text(const JunctionResult& r, const std::filesystem::path& root) { return note_text_at(*r.src, r.cx, r.cy, r.cz, root); }

} // namespace

std::string junction_note_text(const JunctionNote& n, float x, float y, float z, const std::filesystem::path& omsi_root) {
    return note_text_at(n, x, y, z, omsi_root);
}

bool read_junction_note(const std::filesystem::path& sco, const std::filesystem::path& omsi_root, JunctionNote& out) {
    out = {};
    std::ifstream f(sco, std::ios::binary);
    return f && read_junction_note(f, omsi_root, out);
}

bool read_junction_note(std::istream& f, const std::filesystem::path& omsi_root, JunctionNote& out) {
    out = {};
    bool any = false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("#fed ", 0) != 0) continue;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::istringstream s(line.substr(5));
        s.imbue(std::locale::classic());
        std::string k;
        s >> k;
        auto& p = out.prm;
        const auto yes = [&]() {
            int v = 0;
            s >> v;
            return v != 0;
        };
        const auto rest = [&]() {
            std::string t;
            std::getline(s >> std::ws, t);
            return t;
        };
        const auto pts = [&](std::vector<float>& x, std::vector<float>& y) {
            std::size_t n = 0;
            s >> n;
            for (std::size_t i = 0; i < n && s; ++i) {
                float a = 0.f, b = 0.f;
                if (s >> a >> b) x.push_back(a), y.push_back(b);
            }
        };
        if (k == "v") {
            any = static_cast<bool>(s >> out.version);
        } else if (k == "p") {
            std::string name;
            s >> name;
            note_scalars(p, [&](const char* n, auto& v) {
                if (name != n) return;
                std::decay_t<decltype(v)> t = v;
                if constexpr (std::is_same_v<std::decay_t<decltype(v)>, bool>) {
                    int b = 0;
                    if (s >> b) t = b != 0;
                } else {
                    if (!(s >> t)) t = v;
                }
                v = t;
            });
        } else if (k == "ring") {
            s >> p.ring_x >> p.ring_y;
        } else if (k == "tex") {
            std::string name;
            s >> name;
            const auto file = note_file(rest(), omsi_root);
            note_textures(p, [&](const char* n, std::filesystem::path& t) {
                if (name == n) t = file;
            });
        } else if (k == "arms") {
            for (float v = 0.f; s >> v;) out.arm_ang.push_back(v);
        } else if (k == "corners") {
            for (float v = 0.f; s >> v;) p.corner_radii.push_back(v);
        } else if (k == "through") {
            for (std::int32_t v = 0; s >> v;) p.through.push_back(v);
        } else if (k == "axis") {
            if (JunctionAxis a; s >> a.x >> a.y >> a.share >> a.min_green) p.signals.axes.push_back(a);
        } else if (k == "main") {
            for (std::int32_t v = 0; s >> v;) p.main_roads.push_back(v);
        } else if (k == "rule") {
            JunctionLaneRule u;
            s >> u.spline_id;
            for (int v = 0; s >> v;) u.moves.push_back(static_cast<std::uint8_t>(v));
            p.lane_rules.push_back(std::move(u));
        } else if (k == "lane") {
            JunctionLaneOpt l;
            s >> l.spline_id >> l.sli_path >> l.width >> l.group >> l.mode >> l.speed_kmh >> l.flow;
            l.bike = yes();
            l.bus = yes();
            p.lane_opts.push_back(l);
        } else if (k == "arm") {
            JunctionArmOpt a;
            s >> a.spline_id >> a.kind >> a.median >> a.med_l >> a.med_r >> a.road_l >> a.road_r >> a.side_l >> a.side_r >> a.zebra_dep >> a.pocket;
            for (float* v : {&a.in_l, &a.in_r, &a.in_len, &a.zebra_turn, &a.zebra_wide, &a.stop_dep}) // (an older note has none)
                if (!(s >> *v)) *v = 0.f;
            p.arm_opts.push_back(a);
        } else if (k == "link") {
            JunctionLinkPick l;
            s >> l.from_spline >> l.from_sli >> l.to_spline;
            for (int v = 0; s >> v;) l.to_sli.push_back(v);
            p.link_picks.push_back(std::move(l));
        } else if (k == "pole") {
            JunctionParams::PoleOpt q;
            q.moved = yes();
            s >> q.x >> q.y >> q.z >> q.style;
            p.pole_opts.push_back(q);
        } else if (k == "shares") {
            for (float v = 0.f; s >> v;) p.signals.shares.push_back(v);
        } else if (k == "noarrow") {
            for (std::int32_t v = 0; s >> v;) p.signals.no_arrow.push_back(v);
        } else if (k == "unlit") {
            for (std::int32_t v = 0; s >> v;) p.signals.unlit.push_back(v);
        } else if (k == "light") {
            JunctionSignalManual m;
            s >> m.spline_id >> m.kind;
            for (float a = 0.f, b = 0.f; s >> a >> b;) m.greens.push_back({a, b});
            p.signals.manual.push_back(std::move(m));
        } else if (k == "kerb") {
            std::size_t all = 0, i = 0;
            std::vector<float> x, y;
            s >> all >> i;
            pts(x, y);
            if (i < all && all < 64 && x.size() >= 2) {
                p.corner_kerbs.resize(all);
                for (std::size_t j = 0; j < x.size(); ++j) p.corner_kerbs[i].push_back({x[j], y[j]});
            }
        } else if (k == "island") {
            RealIsland i;
            i.raised = yes();
            int top = 0; // 1 grass, 2 mapped
            s >> top;
            i.green = (top & 1) != 0, i.mapped = (top & 2) != 0;
            pts(i.x, i.y);
            if (i.x.size() >= 3) p.real_islands.push_back(std::move(i));
        } else if (k == "lawn") {
            JunctionLawn l;
            s >> l.x >> l.y;
            l.grass = yes();
            p.lawns.push_back(l);
        } else if (k == "way") {
            JunctionWay w;
            s >> w.half;
            w.oneway = yes();
            w.loose = yes();
            pts(w.x, w.y);
            if (w.x.size() >= 2) p.ways.push_back(std::move(w));
        } else if (k == "beside") {
            JunctionWay w;
            s >> w.half;
            pts(w.x, w.y);
            if (w.x.size() >= 2) p.beside.push_back(std::move(w));
        } else if (k == "route") {
            JunctionRoute t;
            s >> t.from_spline >> t.to_spline;
            pts(t.x, t.y);
            for (float h = 0.f; s >> h;) {
                t.half.push_back(h);
                t.oneway.push_back(yes() ? 1 : 0);
            }
            if (t.x.size() >= 2 && t.half.size() + 1 == t.x.size()) p.routes.push_back(std::move(t));
        } else if (k == "street") {
            map::SplineInst a{};
            float v[8]{};
            s >> a.id;
            for (float& x : v) s >> x;
            a.position.x = v[0], a.position.y = v[1], a.position.z = v[2];
            a.heading_deg = v[3], a.length = v[4], a.radius = v[5], a.start_grad = v[6], a.end_grad = v[7];
            a.is_spline_h = yes();
            a.use_delta_height = yes();
            float d = 0.f, c0 = 0.f, c1 = 0.f, k0 = 0.f, k1 = 0.f;
            s >> d >> c0 >> c1 >> k0 >> k1;
            a.delta_height = d, a.cant_start = c0, a.cant_end = c1, a.skew_start = k0, a.skew_end = k1;
            a.mirror = yes();
            a.sli_path = note_file(rest(), omsi_root);
            if (a.length > 0.f) out.streets.push_back(std::move(a));
        }
    }
    return any && !out.streets.empty();
}

void place_junction_note(JunctionNote& n, float x, float y, float z, float heading_deg) {
    const float h = heading_deg * (kPi / 180.f), ch = std::cos(h), sh = std::sin(h);
    const auto turn = [&](float& px, float& py) {
        const float a = px * ch + py * sh, b = py * ch - px * sh;
        px = a, py = b;
    };
    const auto at = [&](float& px, float& py) {
        turn(px, py);
        px += x, py += y;
    };
    for (auto& s : n.streets) {
        at(s.position.x, s.position.y);
        s.position.z += z;
        s.heading_deg += heading_deg;
        while (s.heading_deg > 180.f) s.heading_deg -= 360.f;
        while (s.heading_deg <= -180.f) s.heading_deg += 360.f;
    }
    auto& p = n.prm;
    turn(p.ring_dx, p.ring_dy);
    if (p.ring_at) at(p.ring_x, p.ring_y);
    for (auto& q : p.pole_opts)
        if (q.moved) {
            at(q.x, q.y);
            q.z += z;
        }
    for (auto* l : {&p.ways, &p.beside})
        for (auto& w : *l)
            for (std::size_t i = 0; i < w.x.size(); ++i) at(w.x[i], w.y[i]);
    for (auto& t : p.routes)
        for (std::size_t i = 0; i < t.x.size(); ++i) at(t.x[i], t.y[i]);
    for (auto& l : p.lawns) at(l.x, l.y);
    for (auto& i : p.real_islands)
        for (std::size_t j = 0; j < i.x.size(); ++j) at(i.x[j], i.y[j]);
    for (auto& c : p.corner_kerbs)
        for (auto& q : c) at(q.first, q.second);
    // (the roads are counted by angle from -180 degrees: turned, the count may begin at another one)
    const std::size_t k = n.arm_ang.size();
    if (k >= 2 && std::fabs(h) > 1e-4f) {
        std::vector<std::size_t> ord(k);
        for (std::size_t i = 0; i < k; ++i) {
            ord[i] = i;
            const float a = n.arm_ang[i] - h;
            n.arm_ang[i] = std::atan2(std::sin(a), std::cos(a));
        }
        std::sort(ord.begin(), ord.end(), [&](std::size_t a, std::size_t b) { return n.arm_ang[a] < n.arm_ang[b]; });
        if (p.corner_radii.size() == k) {
            const auto was = p.corner_radii;
            for (std::size_t i = 0; i < k; ++i) p.corner_radii[i] = was[ord[i]];
        }
        if (p.corner_kerbs.size() == k) {
            const auto was = p.corner_kerbs;
            for (std::size_t i = 0; i < k; ++i) p.corner_kerbs[i] = was[ord[i]];
        }
        for (std::size_t i = 0; i < k; ++i)
            if (static_cast<int>(ord[i]) == p.texture_arm) {
                p.texture_arm = static_cast<int>(i);
                break;
            }
        std::sort(n.arm_ang.begin(), n.arm_ang.end());
        // (these are counted along the roads too, in ways not worth following: the poles where the generator puts them)
        if (ord[0] != 0) {
            p.pole_opts.clear();
            p.signals.shares.clear();
        }
    }
}

bool is_feditor_junction(const std::filesystem::path& sco) {
    struct Seen {
        std::filesystem::file_time_type t{};
        std::chrono::steady_clock::time_point at{};
        bool yes = false;
    };
    static std::mutex mu;
    static std::unordered_map<std::wstring, Seen> seen;
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(mu);
    const auto it = seen.find(sco.wstring());
    if (it != seen.end() && now - it->second.at < std::chrono::seconds(1)) return it->second.yes; // (asked every frame)
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(sco, ec);
    if (ec) return false;
    if (it != seen.end() && it->second.t == t) {
        it->second.at = now;
        return it->second.yes;
    }
    Seen s;
    s.t = t;
    s.at = now;
    std::ifstream f(sco, std::ios::binary);
    std::string line;
    while (!s.yes && std::getline(f, line)) s.yes = line.rfind("#fed ", 0) == 0 || line.rfind("Feditor junction:", 0) == 0;
    seen[sco.wstring()] = s;
    return s.yes;
}

void remap_junction_ids(JunctionParams& p, const std::function<std::int32_t(std::int32_t)>& to) {
    const auto one = [&](std::int32_t& id) {
        id = id != 0 ? to(id) : 0;
        return id == 0; // (gone)
    };
    std::erase_if(p.lane_rules, [&](JunctionLaneRule& u) { return one(u.spline_id); });
    std::erase_if(p.lane_opts, [&](JunctionLaneOpt& l) { return one(l.spline_id); });
    std::erase_if(p.arm_opts, [&](JunctionArmOpt& a) { return one(a.spline_id); });
    std::erase_if(p.link_picks, [&](JunctionLinkPick& l) {
        const bool a = one(l.from_spline), b = one(l.to_spline);
        return a || b;
    });
    std::erase_if(p.signals.no_arrow, [&](std::int32_t& id) { return one(id); });
    std::erase_if(p.signals.unlit, [&](std::int32_t& id) { return one(id); });
    std::erase_if(p.signals.manual, [&](JunctionSignalManual& m) { return one(m.spline_id); });
    std::erase_if(p.main_roads, [&](std::int32_t& id) { return one(id); });
    std::erase_if(p.through, [&](std::int32_t& id) { return one(id); });
    std::erase_if(p.routes, [&](JunctionRoute& t) {
        const bool a = one(t.from_spline), b = one(t.to_spline);
        return a || b;
    });
}

std::vector<int> join_loose_lanes(const std::vector<JunctionArmInfo>& arms, const std::vector<JunctionLaneRule>& rules, const JunctionTurnMay& may,
                                  std::vector<std::vector<JunctionArmInfo::Link>>& links) {
    std::vector<int> got(arms.size(), 0);
    links.resize(arms.size());
    for (std::size_t ai = 0; ai < arms.size(); ++ai) {
        const auto& A = arms[ai];
        auto& mine = links[ai];
        const std::size_t n = A.in_sli.size();
        const V2 in{-A.dir_x, -A.dir_y}, kerb = right_of(V2{A.dir_x, A.dir_y}) * A.in_side;
        // the roads on, from the sharpest turn to the kerb side round to the sharpest one across: the lanes, kerb side first,
        // go to them in that order or cross
        struct Way {
            int arm;
            float turn;
            int cat; // as JunctionArmInfo::Link::move
        };
        std::vector<Way> ways;
        for (std::size_t b = 0; b < arms.size(); ++b) {
            if (b == ai || arms[b].out_sli.empty()) continue;
            const V2 d{arms[b].dir_x, arms[b].dir_y};
            const float turn = std::atan2(dot(d, kerb), dot(d, in));
            ways.push_back({static_cast<int>(b), turn, std::fabs(turn) <= 0.6f ? 0 : turn > 0.f ? 1 : 2});
        }
        std::sort(ways.begin(), ways.end(), [](const Way& x, const Way& y) { return x.turn > y.turn; });
        const std::size_t W = ways.size();
        std::vector<std::vector<char>> serves(n, std::vector<char>(W, 0));
        for (const auto& l : mine) {
            const auto li = std::find(A.in_sli.begin(), A.in_sli.end(), l.from_sli);
            const auto w = std::find_if(ways.begin(), ways.end(), [&](const Way& q) { return q.arm == l.to_arm; });
            if (li != A.in_sli.end() && w != ways.end()) serves[static_cast<std::size_t>(li - A.in_sli.begin())][static_cast<std::size_t>(w - ways.begin())] = 1;
        }
        const auto none = [&](std::size_t li) { return std::find_if(mine.begin(), mine.end(), [&](const auto& l) { return l.from_sli == A.in_sli[li]; }) == mine.end(); };
        const auto outs = [&](std::size_t li, std::size_t w) { // the lanes there it may go into
            std::vector<int> v;
            for (const int to : arms[static_cast<std::size_t>(ways[w].arm)].out_sli)
                if (may(static_cast<int>(ai), A.in_sli[li], ways[w].arm, to)) v.push_back(to);
            return v;
        };
        const auto rule = std::find_if(rules.begin(), rules.end(), [&](const JunctionLaneRule& q) { return q.spline_id == A.spline_id; });
        static constexpr std::uint8_t kBit[3] = {kMoveStraight, kMoveKerb, kMoveAcross};
        std::vector<char> changed(W, 0);
        std::vector<char> loose(n, 0);
        for (std::size_t li = 0; li < n; ++li) loose[li] = none(li);
        for (std::size_t li = 0; li < n; ++li) {
            if (!loose[li]) continue;
            std::size_t from = 0, to = W; // between where the lanes to its sides go
            for (std::size_t j = 0; j < n; ++j)
                for (std::size_t w = 0; w < W; ++w)
                    if (serves[j][w]) {
                        if (j < li) from = (std::max)(from, w);
                        else to = (std::min)(to, w + 1);
                    }
            const int arrows = rule != rules.end() && li < rule->moves.size() ? rule->moves[li] & (kMoveKerb | kMoveStraight | kMoveAcross) : 0;
            std::size_t best = W;
            float cost = 1e9f;
            for (std::size_t w = from; w < to; ++w) {
                const auto o = outs(li, w);
                if (o.empty()) continue;
                int load = 1;
                for (std::size_t j = 0; j < n; ++j) load += serves[j][w];
                const float c = static_cast<float>(load) / static_cast<float>(o.size()) + (arrows && !(arrows & kBit[ways[w].cat]) ? 100.f : 0.f);
                if (c < cost) cost = c, best = w;
            }
            if (best == W) continue; // (forbidden everywhere, or only by crossing the lane beside it)
            serves[li][best] = 1, changed[best] = 1;
            ++got[ai];
        }
        for (std::size_t w = 0; w < W; ++w) {
            if (!changed[w]) continue;
            std::vector<std::size_t> lanes;
            for (std::size_t li = 0; li < n; ++li)
                if (serves[li][w]) lanes.push_back(li);
            std::vector<int> open = outs(lanes.front(), w); // to all of them
            for (const auto li : lanes) {
                const auto o = outs(li, w);
                std::erase_if(open, [&](int k) { return std::find(o.begin(), o.end(), k) == o.end(); });
            }
            if (open.empty()) { // (nothing they share: each new one by itself)
                for (const auto li : lanes)
                    if (loose[li])
                        if (const auto o = outs(li, w); !o.empty()) mine.push_back({A.in_sli[li], ways[w].arm, ways[w].cat == 2 ? o.back() : o.front(), ways[w].cat, true});
                continue;
            }
            const auto at = [&](int sli) { return static_cast<std::size_t>(std::find(open.begin(), open.end(), sli) - open.begin()); };
            const std::size_t m = open.size(), s = lanes.size();
            std::vector<char> was(m, 0);
            std::erase_if(mine, [&](const JunctionArmInfo::Link& l) {
                if (l.to_arm != ways[w].arm || at(l.to_sli) == m) return false;
                if (std::none_of(lanes.begin(), lanes.end(), [&](std::size_t li) { return A.in_sli[li] == l.from_sli; })) return false;
                was[at(l.to_sli)] = 1;
                return true;
            });
            std::vector<std::size_t> into;
            for (std::size_t k = 0; k < s; ++k) {
                into.push_back(s > m || ways[w].cat == 0 ? k * m / s : ways[w].cat == 1 ? k : m - s + k);
                was[into.back()] = 0;
                mine.push_back({A.in_sli[lanes[k]], ways[w].arm, open[into.back()], ways[w].cat, true});
            }
            for (std::size_t o = 0; o < m; ++o) { // (a lane there they went into before: still, from the one beside it)
                if (!was[o]) continue;
                std::size_t k = 0;
                while (k + 1 < s && into[k + 1] < o) ++k;
                mine.push_back({A.in_sli[lanes[k]], ways[w].arm, open[o], ways[w].cat, true});
            }
        }
    }
    return got;
}

namespace {
// The sidewalks' paving running out from their outer edges, down into the ground: 0.6 m in 2.5. Each stretch slopes straight
// away from its own edge (in the corner of a block two of them cross as the sides of a roof do), a wedge joins them where
// the edge turns the other way, and it narrows to nothing where the next street's sidewalk takes over.
void slope_outer(o3d::WritableMesh& mesh, const std::vector<JunctionResult::OuterEdge>& edges) {
    constexpr float kOut = 2.5f, kDown = 0.6f, kEnd = 1.5f;
    for (const auto& e : edges) {
        std::vector<std::array<float, 5>> p;
        for (const auto& q : e.p)
            if (p.empty() || std::hypot(q[0] - p.back()[0], q[1] - p.back()[1]) > 0.02f) p.push_back(q);
        if (p.size() < 2) continue;
        std::vector<float> at(p.size(), 0.f);
        for (std::size_t i = 1; i < p.size(); ++i) at[i] = at[i - 1] + std::hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]);
        const auto vert = [&](const std::array<float, 5>& q, V2 n, float a) {
            o3d::Vertex v{};
            const float l = std::sqrt(kOut * kOut + kDown * kDown);
            v.position[0] = q[0] + n.x * kOut * a, v.position[1] = q[1] + n.y * kOut * a, v.position[2] = q[2] - kDown * a;
            v.normal[0] = n.x * kDown / l, v.normal[1] = n.y * kDown / l, v.normal[2] = kOut / l;
            v.uv[0] = q[3] + e.du * kOut * a, v.uv[1] = q[4];
            mesh.vertices.push_back(v);
            return static_cast<std::uint32_t>(mesh.vertices.size() - 1);
        };
        const auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
            const auto &A = mesh.vertices[a].position, &B = mesh.vertices[b].position, &C = mesh.vertices[c].position;
            if ((B[0] - A[0]) * (C[1] - A[1]) - (B[1] - A[1]) * (C[0] - A[0]) < 1e-5f) return; // (nothing left of it, or its back)
            auto t = mesh.triangles.front();
            t.i0 = a, t.i1 = b, t.i2 = c, t.material = 1; // (the sidewalk's)
            mesh.triangles.push_back(t);
        };
        const auto wide = [&](std::size_t i) { return (std::clamp)((std::min)(at[i], at.back() - at[i]) / kEnd, 0.f, 1.f); };
        V2 before{};
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            const V2 d = unit(V2{p[i + 1][0] - p[i][0], p[i + 1][1] - p[i][1]}), n{d.y, -d.x};
            if (mesh.triangles.empty()) return;
            const auto a = vert(p[i], n, 0.f), b = vert(p[i + 1], n, 0.f), oa = vert(p[i], n, wide(i)), ob = vert(p[i + 1], n, wide(i + 1));
            tri(oa, ob, b);
            tri(oa, b, a);
            if (i && dot(before, n) < 0.9998f) tri(vert(p[i], before, wide(i)), oa, a);
            before = n;
        }
    }
}
} // namespace

std::filesystem::path write_junction_sco(const JunctionResult& r, const std::filesystem::path& dir, const std::string& stem,
                                         const std::filesystem::path& omsi_root, std::string& err) {
    namespace i18n = omsi::ui::i18n;
    std::error_code ec;
    std::filesystem::create_directories(dir / "model", ec);
    std::filesystem::create_directories(dir / "texture", ec);
    if (ec) {
        err = i18n::tr_lit("no se pudo crear la carpeta");
        return {};
    }
    // many crossings may share the folder (a generated map's): a texture already there is not written again
    static std::mutex tex_mu;
    const auto bring = [&](const std::filesystem::path& from, const std::filesystem::path& to) {
        std::lock_guard<std::mutex> lk(tex_mu);
        std::error_code a, b;
        if (std::filesystem::file_size(to, a) == std::filesystem::file_size(from, b) && !a && !b &&
            std::filesystem::last_write_time(to, a) == std::filesystem::last_write_time(from, b) && !a && !b)
            return;
        std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, a);
    };
    o3d::WritableMesh mesh = r.mesh;
    mesh.z_up = true; // (OMSI reads .o3d Y-up)
    slope_outer(mesh, r.outer);
    mesh.materials.clear();
    std::vector<std::pair<std::string, int>> alpha;
    for (const auto& m : r.materials) {
        o3d::Material mat{};
        mat.fixed.diffuse[0] = mat.fixed.diffuse[1] = mat.fixed.diffuse[2] = mat.fixed.diffuse[3] = 1.f;
        mat.fixed.power = 10.f;
        mat.texture = "white.bmp";
        // (grass between the lanes: the game's own photo of it, where it is there)
        if (const auto lawn = omsi_root / "Texture" / "grass_main.bmp"; m.generated == "grass" && std::filesystem::exists(lawn, ec)) {
            bring(lawn, dir / "texture" / "f4_pasto.bmp");
            mat.texture = "f4_pasto.bmp";
            mesh.materials.push_back(mat);
            continue;
        }
        if (!m.generated.empty()) {
            // painted marks: a 32-bit TGA with alpha, u = metres (one period per unit): the painted share of it
            //   zebra: white stripes 0.5 m, clear gaps 0.5 m; hatch: thin white stripes; bike: green all over;
            //   yellow / yhatch: the yellow box's frame / its criss-cross
            struct Paint {
                const char* kind;
                unsigned char r, g, b;
                int x0, x1; // painted columns of 64
            };
            static constexpr Paint kPaints[] = {{"zebra", 235, 238, 240, 4, 36},  {"hatch", 235, 238, 240, 0, 16},
                                                {"bike", 46, 150, 84, 0, 64},     {"yellow", 238, 196, 36, 4, 36},
                                                {"yhatch", 238, 196, 36, 0, 8},   {"dash", 235, 238, 240, 4, 36},
                                                {"bikedash", 46, 150, 84, 0, 43},
                                                {"kerbyellow", 232, 188, 30, 0, 64}, {"grass", 84, 122, 56, 0, 64},
                                                {"bikered", 172, 62, 50, 0, 43},
                                                {"tactile", 214, 176, 52, 0, 64},    {"tactilebuff", 206, 180, 128, 0, 64},
                                                {"tactilered", 168, 66, 54, 0, 64},  {"gbyellow", 250, 190, 20, 0, 64},
                                                {"gbblue", 16, 84, 170, 0, 64},      {"gbwhite", 240, 240, 236, 0, 64},
                                                {"gbblack", 26, 26, 28, 0, 64},      {"rampa", 152, 149, 143, 0, 64}};
            const Paint* pt = &kPaints[0];
            for (const auto& k : kPaints)
                if (m.generated == k.kind) pt = &k;
            const std::string zname = std::string("f4_") + pt->kind + ".tga";
            constexpr int W = 64, H = 16;
            std::lock_guard<std::mutex> lk(tex_mu);
            std::ofstream tf(dir / "texture" / zname, std::ios::binary | std::ios::trunc);
            unsigned char hdr[18] = {};
            hdr[2] = 2; // uncompressed true colour
            hdr[12] = W & 0xff;
            hdr[13] = (W >> 8) & 0xff;
            hdr[14] = H & 0xff;
            hdr[15] = (H >> 8) & 0xff;
            hdr[16] = 32;
            hdr[17] = 8; // 8 alpha bits
            tf.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const bool paint = x >= pt->x0 && x < pt->x1;
                    unsigned char px[4] = {pt->b, pt->g, pt->r, static_cast<unsigned char>(paint ? 255 : 0)}; // (BGRA)
                    if (m.generated.rfind("tactile", 0) == 0) { // blisters 5 cm apart (0.4 x 0.1 m of it), lit from one side
                        const int bx = x % 8 - 4, by = y % 8 - 4, r2 = bx * bx + by * by;
                        const int d = r2 <= 6 ? (bx + by < 0 ? 26 : 6) : r2 <= 12 && bx + by > 0 ? -44 : 0;
                        for (int c = 0; c < 3; ++c) px[c] = static_cast<unsigned char>((std::clamp)(px[c] + d, 0, 255));
                    }
                    if (m.generated == "rampa") { // bars of its relief, and a joint every 0.4 m
                        const int bx = x % 8, by = y % 8, d = x < 1 ? -60 : by > 1 && by < 5 && bx > 1 && bx < 6 ? 16 : by == 5 && bx > 1 && bx < 7 ? -34 : ((x * 7 + y * 13) % 5 - 2) * 4;
                        for (int c = 0; c < 3; ++c) px[c] = static_cast<unsigned char>((std::clamp)(px[c] + d, 0, 255));
                    }
                    tf.write(reinterpret_cast<const char*>(px), 4);
                }
            mat.texture = zname;
            if (m.alpha > 0) alpha.emplace_back(mat.texture, m.alpha);
            mesh.materials.push_back(mat);
            continue;
        }
        if (!m.token.empty() || !m.file.empty()) {
            const auto src = !m.file.empty() ? std::optional<std::filesystem::path>(m.file)
                                             : gfx::dx12::resolve_texture_path(m.sli, m.token, omsi_root);
            if (src && std::filesystem::exists(*src, ec)) {
                const auto name = src->filename();
                bring(*src, dir / "texture" / name);
                mat.texture = omsi::path_text(name);
                // the texture's own .cfg / .surf (surface, night map) travel with it
                for (const char* ext : {".cfg", ".surf"}) {
                    auto side = *src;
                    side += ext;
                    if (std::filesystem::exists(side, ec)) {
                        auto dst = dir / "texture" / name;
                        dst += ext;
                        bring(side, dst);
                    }
                }
            } else {
                mat.texture = omsi::path_text(omsi::text_path(m.token).filename());
            }
        } else {
            mat.fixed.diffuse[0] = mat.fixed.diffuse[1] = mat.fixed.diffuse[2] = 0.45f;
        }
        if (m.alpha > 0) alpha.emplace_back(mat.texture, m.alpha);
        mesh.materials.push_back(mat);
    }
    // what is painted on the road (zebras, stop lines, hatching) is a mesh of its own in the same object: it is seen, and
    // nothing collides with it - the collision mesh is the crossing without it
    o3d::WritableMesh paint;
    paint.z_up = true;
    std::vector<std::pair<std::string, int>> paint_alpha;
    {
        const auto is_paint = [&](std::size_t m) {
            static const std::set<std::string> kPaint{"zebra", "hatch", "yellow", "yhatch", "dash", "bikedash", "bikered", "tactile", "tactilebuff", "tactilered", "rampa"};
            return m < r.materials.size() && kPaint.count(r.materials[m].generated) > 0;
        };
        const auto pick = [&](bool painted) {
            o3d::WritableMesh o;
            o.z_up = true;
            std::vector<int> vm(mesh.vertices.size(), -1), mm(mesh.materials.size(), -1);
            for (const auto& t : mesh.triangles) {
                if (is_paint(t.material) != painted) continue;
                auto q = t;
                if (mm[t.material] < 0) mm[t.material] = static_cast<int>(o.materials.size()), o.materials.push_back(mesh.materials[t.material]);
                q.material = static_cast<std::uint16_t>(mm[t.material]);
                for (auto* i : {&q.i0, &q.i1, &q.i2}) {
                    if (vm[*i] < 0) vm[*i] = static_cast<int>(o.vertices.size()), o.vertices.push_back(mesh.vertices[*i]);
                    *i = static_cast<std::uint32_t>(vm[*i]);
                }
                o.triangles.push_back(q);
            }
            return o;
        };
        paint = pick(true);
        if (auto rest = pick(false); !paint.triangles.empty() && !rest.triangles.empty()) mesh = std::move(rest);
        else paint = {};
        if (!paint.triangles.empty()) {
            const auto uses = [](const o3d::WritableMesh& w, const std::string& tex) {
                return std::any_of(w.materials.begin(), w.materials.end(), [&](const o3d::Material& m) { return m.texture == tex; });
            };
            for (const auto& a : alpha)
                if (uses(paint, a.first)) paint_alpha.push_back(a);
            std::erase_if(alpha, [&](const auto& a) { return !uses(mesh, a.first); });
        }
    }
    const std::string game_stem = omsi::path_text(omsi::text_path(stem)); // (as the game reads it)
    const auto o3d_path = dir / "model" / omsi::text_path(stem + ".o3d");
    const auto sco_path = dir / omsi::text_path(stem + ".sco");
    if (!paint.triangles.empty() && !o3d::write_o3d_file(dir / "model" / omsi::text_path(stem + "_pintura.o3d"), paint)) {
        err = i18n::tr_lit("no se pudo escribir o3d");
        return {};
    }
    if (!o3d::write_o3d_file(o3d_path, mesh)) {
        err = i18n::tr_lit("no se pudo escribir o3d");
        return {};
    }
    std::ofstream sco(sco_path, std::ios::trunc);
    if (!sco) {
        err = i18n::tr_lit("no se pudo escribir sco");
        return {};
    }
    sco << "[friendlyname]\n" << game_stem << "\n\n";
    sco << "Feditor junction: " << r.arms.size() << " arms, " << r.car_links << " lane links, " << r.ped_links
        << " pedestrian corners\n\n";
    // (OMSI looks the meshes up in the .sco's own model folder: the bare file name, as Felix's crossings have it;
    // the collision mesh the same model, so buses and walkers stand on it)
    sco << "[collision_mesh]\n" << game_stem << ".o3d\n\n";
    sco << "[mesh]\n" << game_stem << ".o3d\n";
    for (const auto& [tex, mode] : alpha) sco << "\n[matl]\n" << tex << "\n0\n\n[matl_alpha]\n" << mode << "\n";
    if (!paint.triangles.empty()) {
        sco << "\n[mesh]\n" << game_stem << "_pintura.o3d\n";
        for (const auto& [tex, mode] : paint_alpha) sco << "\n[matl]\n" << tex << "\n0\n\n[matl_alpha]\n" << mode << "\n";
    }
    // (as Felix's crossings. [surface]: wheels stand on it - without it a vehicle falls through, the collision mesh
    // is only for bumping into)
    sco << "\n[rendertype]\nsurface\n\n[LightMapMapping]\n\n[fixed]\n\n[surface]\n\n[absheight]\n\n";
    sco.setf(std::ios::fixed);
    sco.precision(4);
    for (const auto& p : r.paths) {
        sco << "[path]\n"
            << p.x << "\n"
            << p.y << "\n"
            << p.z << "\n"
            << p.heading_deg << "\n"
            << p.radius << "\n"
            << p.length << "\n"
            << p.grad_start << "\n"
            << p.grad_end << "\n"
            << p.typ << "\n"
            << p.width << "\n"
            << p.direction << "\n"
            << p.blinker << "\n";
        if (p.tl >= 0) sco << "[use_traffic_light]\n" << p.tl << "\n";
        sco << "\n";
    }
    if (!r.signals.lights.empty()) {
        sco.unsetf(std::ios::floatfield);
        sco << "[traffic_lights_group]\n" << r.signals.cycle << "\n";
        for (const auto& l : r.signals.lights) {
            sco << "[traffic_light]\n" << l.name << "\n";
            for (const auto& [phase, d] : l.phases) sco << "[phase]\n" << phase << "\n" << d << "\n";
            sco << "[phase]\n0\n0\n[approachdist]\n0\n";
        }
        sco << "\n";
    }
    if (r.src) sco << junction_note_text(r, omsi_root); // (last: after it nothing the game reads)
    if (!sco) {
        err = i18n::tr_lit("no se pudo escribir sco");
        return {};
    }
    return sco_path;
}

} // namespace omsi::editor
