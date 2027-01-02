#include "omsi/assistant_places.hpp"

#include <algorithm>
#include <cmath>
#include <random>

#include "omsi/o3d_format.hpp"
#include "omsi/sco_texture_tools.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/street_tools.hpp"

namespace omsi::assistant {
namespace {

constexpr float kDeg = 57.2957795f;
using XY = std::array<float, 2>;
using Quad = std::array<XY, 4>;

// Where along a street the point beside (x, y) is.
float along_of(const map::SplineInst& s, float x, float y) {
    const float h = s.heading_deg / kDeg, dx = std::sin(h), dy = std::cos(h), px = x - s.position.x, py = y - s.position.y;
    if (std::fabs(s.radius) < 1e-3f || std::fabs(s.radius) > 20000.f) return px * dx + py * dy;
    const float R = s.radius, aR = std::fabs(R), ux = -dy * R, uy = dx * R; // (from the centre to the start)
    const float vx = px + ux, vy = py + uy;
    float a = std::atan2(vx * dx + vy * dy, (vx * ux + vy * uy) / aR);
    if (a < 0.f && (a + 6.2831853f) * aR < s.length + 0.5f * (6.2831853f * aR - s.length)) a += 6.2831853f;
    return a * aR;
}
spline::SplineSample at(const Way& w, float along, float right) { return spline::evaluate_spline(w.s, along, w.s.mirror ? -right : right, 0.f); }

float cross(const XY& o, const XY& a, const XY& b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); }
bool cut(const XY& a, const XY& b, const XY& c, const XY& d) {
    return (cross(a, b, c) > 0.f) != (cross(a, b, d) > 0.f) && (cross(c, d, a) > 0.f) != (cross(c, d, b) > 0.f);
}
bool meet(const Quad& a, const Quad& b) { // (both convex: apart when a side of one has the other all on its far side)
    for (const auto* q : {&a, &b})
        for (std::size_t i = 0; i < 4; ++i) {
            const XY& p = (*q)[i];
            const XY& e = (*q)[(i + 1) % 4];
            const float nx = e[1] - p[1], ny = p[0] - e[0];
            float a0 = 1e18f, a1 = -1e18f, b0 = 1e18f, b1 = -1e18f;
            for (const auto& v : a) a0 = (std::min)(a0, v[0] * nx + v[1] * ny), a1 = (std::max)(a1, v[0] * nx + v[1] * ny);
            for (const auto& v : b) b0 = (std::min)(b0, v[0] * nx + v[1] * ny), b1 = (std::max)(b1, v[0] * nx + v[1] * ny);
            if (a1 < b0 || b1 < a0) return false;
        }
    return true;
}

void lay(Way& w) { // its middle
    const int n = (std::max)(1, static_cast<int>(std::ceil(w.s.length / 6.f)));
    for (int i = 0; i <= n; ++i) {
        const auto e = spline::evaluate_spline(w.s, w.s.length * static_cast<float>(i) / static_cast<float>(n));
        w.line.push_back({e.x, e.y});
    }
}

} // namespace

std::optional<Way> way_of(const map::SplineInst& s) {
    const auto def = spline::load_sli_shared(s.sli_path);
    if (!def || s.length < 0.5f) return std::nullopt;
    const auto has = [&](int typ) { return std::any_of(def->paths.begin(), def->paths.end(), [&](const auto& p) { return p.typ == typ; }); };
    Way w;
    const int typ = has(0) ? 0 : has(2) ? 2 : has(1) ? 1 : -1;
    if (typ < 0) return std::nullopt;
    w.kind = typ == 0 ? Way::Kind::street : typ == 2 ? Way::Kind::rail : Way::Kind::foot;
    w.s = s;
    w.l = 1e9f, w.r = -1e9f;
    for (const auto& p : def->paths)
        if (p.typ == typ) w.l = (std::min)(w.l, p.lateral - 0.5f * p.width), w.r = (std::max)(w.r, p.lateral + 0.5f * p.width);
    if (typ == 0)
        if (const auto c = street::carriageway(*def); c.ok) w.l = c.l, w.r = c.r;
    w.el = w.l, w.er = w.r;
    if (const auto e = street::edges(*def); e.ok) w.el = (std::min)(w.l, e.l), w.er = (std::max)(w.r, e.r);
    if (s.mirror) {
        std::swap(w.l, w.r), std::swap(w.el, w.er);
        w.l = -w.l, w.r = -w.r, w.el = -w.el, w.er = -w.er;
    }
    lay(w);
    return w;
}

std::vector<Way> ways_through(const sco::SceneryObject& o, float x, float y, float yaw) {
    std::vector<Way> v;
    const float sn = std::sin(yaw / kDeg), cs = std::cos(yaw / kDeg);
    for (const auto& p : o.paths) {
        if (p.type != 0 || p.length < 0.5f) continue;
        Way w;
        w.kind = Way::Kind::crossing;
        w.s.position.x = x + p.x * cs + p.y * sn, w.s.position.y = y - p.x * sn + p.y * cs;
        w.s.heading_deg = yaw + p.heading_deg, w.s.radius = p.radius, w.s.length = p.length;
        w.r = 0.5f * (std::max)(p.width, 2.f), w.l = -w.r;
        w.er = w.r + 2.5f, w.el = -w.er; // (its sidewalks: its paths do not say how wide)
        lay(w);
        v.push_back(std::move(w));
    }
    return v;
}

bool on_way(const std::vector<Way>& ways, float x, float y, float margin, bool outer) {
    for (const auto& w : ways) {
        if (!outer && w.kind == Way::Kind::foot) continue;
        const float far_ = w.s.length + (std::max)(std::fabs(w.el), std::fabs(w.er)) + margin;
        if (std::fabs(w.s.position.x - x) > far_ || std::fabs(w.s.position.y - y) > far_) continue;
        const float a = along_of(w.s, x, y);
        if (a < -margin || a > w.s.length + margin) continue;
        const auto e = spline::evaluate_spline(w.s, std::clamp(a, 0.f, static_cast<float>(w.s.length)));
        const float right = (x - e.x) * std::cos(e.heading_rad) - (y - e.y) * std::sin(e.heading_rad);
        if (right > (outer ? w.el : w.l) - margin && right < (outer ? w.er : w.r) + margin) return true;
    }
    return false;
}

bool same_block(const std::vector<Way>& ways, float ax, float ay, float bx, float by) {
    const XY a{ax, ay}, b{bx, by};
    for (const auto& w : ways)
        if (w.kind == Way::Kind::street || w.kind == Way::Kind::crossing)
            for (std::size_t i = 0; i + 1 < w.line.size(); ++i)
                if (cut(a, b, w.line[i], w.line[i + 1])) return false;
    return true;
}

bool taken(const std::vector<Standing>& all, float x, float y, float r) {
    return std::any_of(all.begin(), all.end(), [&](const Standing& s) { return std::hypot(s.x - x, s.y - y) < s.r + r; });
}

std::optional<Body> body_of(const std::filesystem::path& sco, const std::filesystem::path& omsi_root, int front) {
    const auto o = sco_texture::read_object(sco, omsi_root);
    Body b;
    b.sco = sco, b.front = std::clamp(front, 0, 3);
    b.x0 = b.y0 = 1e9f, b.x1 = b.y1 = -1e9f;
    float best = -1.f;
    for (const auto& m : o.meshes)
        if (!m.v.empty()) best = (std::max)(best, m.lod);
    for (const auto& m : o.meshes) {
        if (m.lod < best) continue;
        float move[3]{};
        if (m.has_axes) {
            const auto root = o3d::o3d_unity_root_transform(m.axes.rows);
            for (int k = 0; k < 3; ++k) move[k] = root.m[3][k];
        }
        for (const auto& v : m.v) { // (made in Blender: the axes swapped)
            const float x = v.position[0] + move[0], y = v.position[m.has_axes ? 2 : 1] + move[1];
            if (!std::isfinite(x) || !std::isfinite(y)) continue;
            b.x0 = (std::min)(b.x0, x), b.x1 = (std::max)(b.x1, x), b.y0 = (std::min)(b.y0, y), b.y1 = (std::max)(b.y1, y);
        }
    }
    const float w = b.x1 - b.x0, d = b.y1 - b.y0;
    if (!(w > 1.f && d > 1.f && w < 120.f && d < 120.f)) return std::nullopt; // (no model, or a whole quarter in one)
    return b;
}

float facing(float towards, int front) {
    static constexpr float kFront[4] = {90.f, 0.f, 270.f, 180.f};
    return std::fmod(towards - kFront[std::clamp(front, 0, 3)] + 1080.f, 360.f);
}

std::vector<Put> houses(const std::vector<Way>& ways, const std::vector<std::pair<std::size_t, int>>& fronts, const std::vector<Body>& bodies, const std::vector<Standing>& there,
                        const std::optional<Block>& in, int most, std::uint32_t seed) {
    constexpr float kSetback = 2.5f;
    std::vector<Put> out;
    if (bodies.empty()) return out;
    std::vector<Quad> made;
    std::mt19937 rng(seed);
    const auto wide = [](const Body& b) { return b.front % 2 == 0 ? b.y1 - b.y0 : b.x1 - b.x0; };
    const auto deep = [](const Body& b) { return b.front % 2 == 0 ? b.x1 - b.x0 : b.y1 - b.y0; };
    for (const auto& [wi, side] : fronts) {
        const Way& w = ways[wi];
        if (w.kind != Way::Kind::street) continue;
        const float end = w.s.length - 2.f, g = side > 0 ? 1.f : -1.f, edge = side > 0 ? w.er : -w.el;
        for (float a = 2.f; a < end && static_cast<int>(out.size()) < most;) {
            std::size_t k = rng() % bodies.size();
            if (a + wide(bodies[k]) > end) // (the last place of the street: the narrowest there is)
                k = static_cast<std::size_t>(std::min_element(bodies.begin(), bodies.end(), [&](const Body& p, const Body& q) { return wide(p) < wide(q); }) - bodies.begin());
            const Body& b = bodies[k];
            const float ww = wide(b), dd = deep(b);
            if (a + ww > end) break;
            const auto c = at(w, a + ww * 0.5f, g * (edge + kSetback + dd * 0.5f)), f = at(w, a + ww * 0.5f, g * (edge + 0.5f));
            Put p;
            p.what = k;
            p.yaw = facing(c.heading_rad * kDeg - 90.f * g, b.front);
            const float sn = std::sin(p.yaw / kDeg), cs = std::cos(p.yaw / kDeg), mx = 0.5f * (b.x0 + b.x1), my = 0.5f * (b.y0 + b.y1);
            const auto world = [&](float x, float y) { return XY{x * cs + y * sn, -x * sn + y * cs}; }; // its frame turned to the map's
            const XY m = world(mx, my);
            p.x = c.x - m[0], p.y = c.y - m[1];
            Quad q;
            const float xs[4] = {b.x0, b.x1, b.x1, b.x0}, ys[4] = {b.y0, b.y0, b.y1, b.y1};
            for (std::size_t i = 0; i < 4; ++i) q[i] = world(xs[i], ys[i]), q[i][0] += p.x, q[i][1] += p.y;
            const auto free = [&] {
                if (in && (std::hypot(c.x - in->x, c.y - in->y) > in->reach || !same_block(ways, in->x, in->y, f.x, f.y))) return false;
                for (std::size_t i = 0; i < 4; ++i)
                    for (const float t : {0.f, 0.25f, 0.5f, 0.75f})
                        if (on_way(ways, q[i][0] + (q[(i + 1) % 4][0] - q[i][0]) * t, q[i][1] + (q[(i + 1) % 4][1] - q[i][1]) * t, 0.3f, true)) return false;
                if (on_way(ways, c.x, c.y, 0.3f, true)) return false;
                for (const auto& s : there) { // (from its middle, in its own frame)
                    const float rx = s.x - c.x, ry = s.y - c.y, lx = std::fabs(rx * cs - ry * sn), ly = std::fabs(rx * sn + ry * cs);
                    if (std::hypot((std::max)(0.f, lx - 0.5f * (b.x1 - b.x0)), (std::max)(0.f, ly - 0.5f * (b.y1 - b.y0))) < s.r) return false;
                }
                return std::none_of(made.begin(), made.end(), [&](const Quad& o) { return meet(o, q); });
            };
            if (!free()) {
                a += 2.5f;
                continue;
            }
            made.push_back(q);
            out.push_back(p);
            a += ww + 0.8f + static_cast<float>(rng() % 100) * 0.02f;
        }
    }
    return out;
}

std::vector<Put> scattered(const std::vector<Way>& ways, const std::vector<Standing>& there, const Block& in, float step, int most, std::uint32_t seed) {
    std::vector<Put> out;
    if (most <= 0) return out;
    step = (std::max)({2.f, step, std::sqrt(3.14159f * in.reach * in.reach / 4000.f)}); // (no more than some thousand places to look at)
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> off(-0.35f, 0.35f);
    const int n = static_cast<int>(in.reach / step);
    for (int j = -n; j <= n; ++j)
        for (int i = -n; i <= n; ++i) {
            Put p;
            p.x = in.x + (static_cast<float>(i) + off(rng)) * step, p.y = in.y + (static_cast<float>(j) + off(rng)) * step;
            p.yaw = static_cast<float>(rng() % 360);
            if (std::hypot(p.x - in.x, p.y - in.y) > in.reach || on_way(ways, p.x, p.y, 1.5f, true) || taken(there, p.x, p.y, 1.2f) || !same_block(ways, in.x, in.y, p.x, p.y)) continue;
            out.push_back(p);
        }
    if (static_cast<int>(out.size()) > most) std::shuffle(out.begin(), out.end(), rng), out.resize(static_cast<std::size_t>(most)); // (thinner, all over it)
    return out;
}

std::pair<float, float> off_line(const std::vector<XY>& line, float x, float y) {
    if (line.empty()) return {1e9f, 0.f};
    if (line.size() == 1) return {std::hypot(x - line[0][0], y - line[0][1]), 0.f};
    float best = 1e9f, where = 0.f, gone = 0.f;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const float dx = line[i + 1][0] - line[i][0], dy = line[i + 1][1] - line[i][1], len = std::hypot(dx, dy);
        const float t = len > 1e-4f ? (std::clamp)(((x - line[i][0]) * dx + (y - line[i][1]) * dy) / (len * len), 0.f, 1.f) : 0.f;
        if (const float d = std::hypot(x - line[i][0] - dx * t, y - line[i][1] - dy * t); d < best) best = d, where = gone + t * len;
        gone += len;
    }
    return {best, gone > 1e-4f ? where / gone : 0.f};
}

bool shape_ground(std::vector<float>& heights, float size, float x0, float y0, const GroundShape& g, const std::function<float(float, float)>& was) {
    constexpr int n = 61;
    if (heights.size() < static_cast<std::size_t>(n * n) || g.at.empty() || !(g.radius > 0.f) || !(size > 0.f)) return false;
    const float step = size / (n - 1);
    const float r = (std::max)(g.radius, step * 0.75f); // (the ground is a grid: a narrower one could fall between its points)
    float lx = 1e9f, hx = -1e9f, ly = 1e9f, hy = -1e9f;
    for (const auto& p : g.at) lx = (std::min)(lx, p[0]), hx = (std::max)(hx, p[0]), ly = (std::min)(ly, p[1]), hy = (std::max)(hy, p[1]);
    const auto from = [&](float v) { return (std::clamp)(static_cast<int>(std::ceil(v / step)), 0, n); };
    const auto upto = [&](float v) { return (std::clamp)(static_cast<int>(std::floor(v / step)), -1, n - 1); };
    bool changed = false;
    for (int j = from(ly - r - y0); j <= upto(hy + r - y0); ++j)
        for (int i = from(lx - r - x0); i <= upto(hx + r - x0); ++i) {
            const float x = x0 + static_cast<float>(i) * step, y = y0 + static_cast<float>(j) * step;
            const auto [d, along] = off_line(g.at, x, y);
            if (d >= r) continue;
            float& h = heights[static_cast<std::size_t>(j * n + i)];
            const float before = h;
            // (a hill is round; what is levelled or smoothed is so to 0.6 of its reach and then comes down to what is there)
            const float u = d / r, hill = (1.f - u * u) * (1.f - u * u), e = (std::clamp)((1.f - u) / 0.4f, 0.f, 1.f), flat = e * e * (3.f - 2.f * e);
            switch (g.kind) {
            case GroundShape::Kind::raise: h += g.metres * hill; break;
            case GroundShape::Kind::lower: h -= g.metres * hill; break;
            case GroundShape::Kind::level: h += (g.metres + (g.metres_end - g.metres) * along - h) * flat; break;
            case GroundShape::Kind::smooth: {
                float sum = 0.f, all = 0.f;
                for (int b = -2; b <= 2; ++b)
                    for (int a = -2; a <= 2; ++a) {
                        const float w = 1.f / static_cast<float>(1 + a * a + b * b);
                        sum += w * was(x + static_cast<float>(a) * step, y + static_cast<float>(b) * step), all += w;
                    }
                h += (sum / all - h) * flat;
                break;
            }
            }
            changed = changed || std::fabs(h - before) > 1e-4f;
        }
    return changed;
}

} // namespace omsi::assistant
