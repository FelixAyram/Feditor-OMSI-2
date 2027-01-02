// The ground opened along the streets, for the phone. The PC refines the border of the hole with thousands of little squares
// (src/editor/terrain_polycut.cpp); here each square of the ground is split along the very lines of the outline, which
// gives the same border with a few triangles and in a few milliseconds a tile.
#include "engine/scene.hpp"

#include "editor/terrain_polycut.hpp"

#include <algorithm>

namespace feditor {
namespace {
struct P {
    float x, y;
};
using Ring = omsi::editor::TerrainHoleRing;
bool crosses(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy) {
    const auto side = [](float px, float py, float qx, float qy, float rx, float ry) { return (qx - px) * (ry - py) - (qy - py) * (rx - px); };
    const float a = side(ax, ay, bx, by, cx, cy), b = side(ax, ay, bx, by, dx, dy), c = side(cx, cy, dx, dy, ax, ay), d = side(cx, cy, dx, dy, bx, by);
    return ((a > 0) != (b > 0)) && ((c > 0) != (d > 0)) && a != 0 && b != 0 && c != 0 && d != 0;
}
bool simple(const Ring& r) { // (the game cuts nothing with an outline that crosses itself)
    const std::size_t n = r.x.size();
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t i2 = (i + 1) % n;
        const float lo = std::min(r.x[i], r.x[i2]), hi = std::max(r.x[i], r.x[i2]);
        for (std::size_t j = i + 2; j < n; ++j) {
            const std::size_t j2 = (j + 1) % n;
            if (j2 == i || std::max(r.x[j], r.x[j2]) < lo || std::min(r.x[j], r.x[j2]) > hi) continue;
            if (crosses(r.x[i], r.y[i], r.x[i2], r.y[i2], r.x[j], r.y[j], r.x[j2], r.y[j2])) return false;
        }
    }
    return true;
}
bool inside(const Ring& r, float x, float y) {
    bool in = false;
    for (std::size_t i = 0, n = r.x.size(), j = n - 1; i < n; j = i++)
        if ((r.y[i] > y) != (r.y[j] > y) && x < (r.x[j] - r.x[i]) * (y - r.y[i]) / (r.y[j] - r.y[i]) + r.x[i]) in = !in;
    return in;
}
} // namespace

void cut_ground(Mesh& g, int dim, float size, const std::vector<Ring>& all) {
    struct Box {
        float x0, y0, x1, y1;
    };
    std::vector<const Ring*> rings;
    std::vector<Box> boxes;
    for (const auto& r : all) {
        if (r.x.size() < 3 || r.y.size() != r.x.size()) continue;
        const auto [x0, x1] = std::minmax_element(r.x.begin(), r.x.end());
        const auto [y0, y1] = std::minmax_element(r.y.begin(), r.y.end());
        if (*x1 < 0 || *y1 < 0 || *x0 > size || *y0 > size || !simple(r)) continue;
        rings.push_back(&r), boxes.push_back({*x0, *y0, *x1, *y1});
    }
    if (rings.empty()) return;
    const int cells = dim - 1;
    const float step = size / static_cast<float>(cells);
    struct Seg {
        std::uint16_t ring;
        std::uint16_t at;
    };
    std::vector<std::vector<Seg>> in_cell(static_cast<std::size_t>(cells * cells));
    std::vector<char> touched(in_cell.size(), 0);
    const auto cell = [&](float v) { return std::clamp(static_cast<int>(std::floor(v / step)), 0, cells - 1); };
    for (std::size_t k = 0; k < rings.size(); ++k) {
        const auto& r = *rings[k];
        for (int y = cell(boxes[k].y0); y <= cell(boxes[k].y1); ++y)
            for (int x = cell(boxes[k].x0); x <= cell(boxes[k].x1); ++x) touched[static_cast<std::size_t>(y * cells + x)] = 1;
        for (std::size_t i = 0, n = r.x.size(); i < n; ++i) {
            const std::size_t j = (i + 1) % n;
            const float x0 = std::min(r.x[i], r.x[j]), x1 = std::max(r.x[i], r.x[j]), y0 = std::min(r.y[i], r.y[j]), y1 = std::max(r.y[i], r.y[j]);
            if (x1 < 0 || y1 < 0 || x0 > size || y0 > size) continue;
            for (int y = cell(y0 - 1e-3f); y <= cell(y1 + 1e-3f); ++y)
                for (int x = cell(x0 - 1e-3f); x <= cell(x1 + 1e-3f); ++x) in_cell[static_cast<std::size_t>(y * cells + x)].push_back({static_cast<std::uint16_t>(k), static_cast<std::uint16_t>(i)});
        }
    }
    std::vector<std::uint32_t> idx;
    idx.reserve(g.i.size());
    std::vector<std::vector<P>> parts, next;
    for (int cy = 0; cy < cells; ++cy)
        for (int cx = 0; cx < cells; ++cx) {
            const auto c = static_cast<std::size_t>(cy * cells + cx);
            const auto a = static_cast<std::uint32_t>(cy * dim + cx), b = a + static_cast<std::uint32_t>(dim);
            const std::uint32_t corner[4] = {a, a + 1, b + 1, b};
            const float x0 = static_cast<float>(cx) * step, y0 = static_cast<float>(cy) * step;
            const auto hidden = [&](float x, float y) {
                for (std::size_t k = 0; k < rings.size(); ++k)
                    if (x >= boxes[k].x0 && x <= boxes[k].x1 && y >= boxes[k].y0 && y <= boxes[k].y1 && inside(*rings[k], x, y)) return true;
                return false;
            };
            if (in_cell[c].empty()) { // whole, or wholly gone
                if (!touched[c] || !hidden(x0 + step * 0.5f, y0 + step * 0.5f))
                    for (const int q : {0, 1, 2, 0, 2, 3}) idx.push_back(corner[q]);
                continue;
            }
            const auto lerp = [&](float x, float y, auto f) {
                const float u = std::clamp((x - x0) / step, 0.f, 1.f), v = std::clamp((y - y0) / step, 0.f, 1.f);
                // (on the two triangles of the square, as it is drawn where it is whole)
                const float h0 = f(corner[0]), h1 = f(corner[1]), h2 = f(corner[2]), h3 = f(corner[3]);
                return u >= v ? h0 + (h1 - h0) * u + (h2 - h1) * v : h0 + (h2 - h3) * u + (h3 - h0) * v;
            };
            const auto point = [&](float x, float y) {
                Vtx v{};
                v.p[0] = v.uv[0] = x, v.p[1] = v.uv[1] = y;
                v.p[2] = lerp(x, y, [&](std::uint32_t i) { return g.v[i].p[2]; });
                for (int k = 0; k < 3; ++k) v.n[k] = static_cast<std::int8_t>(lerp(x, y, [&](std::uint32_t i) { return static_cast<float>(g.v[i].n[k]); }));
                return v;
            };
            // from the ground up (or down) to the street's own edge, or the sky would be seen between both
            for (const auto& s : in_cell[c]) {
                const auto& r = *rings[s.ring];
                if (r.z.size() != r.x.size()) continue;
                const std::size_t j = (s.at + 1u) % r.x.size();
                const float ax = r.x[s.at], ay = r.y[s.at], dx = r.x[j] - ax, dy = r.y[j] - ay;
                float t0 = 0, t1 = 1;
                for (const auto& [p, d] : {std::pair{ax - x0, dx}, std::pair{ay - y0, dy}}) {
                    if (std::fabs(d) < 1e-6f) {
                        if (p < 0 || p >= step) t1 = -1;
                        continue;
                    }
                    const float u = -p / d, v = (step - p) / d;
                    t0 = std::max(t0, std::min(u, v)), t1 = std::min(t1, std::max(u, v));
                }
                if (t1 - t0 < 1e-5f) continue;
                float cut[3] = {t0, t1, t1};
                int n = 2;
                if (const float e = dx - dy; std::fabs(e) > 1e-6f) // (the square's diagonal)
                    if (const float t = ((ay - y0) - (ax - x0)) / e; t > t0 && t < t1) cut[1] = t, n = 3;
                const auto base = static_cast<std::uint32_t>(g.v.size());
                float most = 0;
                for (int i = 0; i < n; ++i) {
                    Vtx v = point(ax + dx * cut[i], ay + dy * cut[i]);
                    const float z = r.z[s.at] + (r.z[j] - r.z[s.at]) * cut[i];
                    most = std::max(most, std::fabs(z - v.p[2]));
                    g.v.push_back(v);
                    v.p[2] = z;
                    g.v.push_back(v);
                }
                if (most < 0.004f || most > 4.f) {
                    g.v.resize(base);
                    continue;
                }
                for (std::uint32_t i = 0; i + 1 < static_cast<std::uint32_t>(n); ++i)
                    for (const std::uint32_t q : {0u, 1u, 3u, 0u, 3u, 2u}) idx.push_back(base + i * 2 + q);
            }
            parts = {{{x0, y0}, {x0 + step, y0}, {x0 + step, y0 + step}}, {{x0, y0}, {x0 + step, y0 + step}, {x0, y0 + step}}};
            for (const auto& s : in_cell[c]) {
                const auto& r = *rings[s.ring];
                const std::size_t j = (s.at + 1u) % r.x.size();
                const float ax = r.x[s.at], ay = r.y[s.at], bx = r.x[j], by = r.y[j];
                const float len = std::hypot(bx - ax, by - ay);
                if (len < 1e-4f) continue;
                const float nx = -(by - ay) / len, ny = (bx - ax) / len;
                next.clear();
                for (auto& q : parts) {
                    // does the line between both points run through this piece?
                    float t0 = 0, t1 = 1;
                    bool out = false, left = false, right = false;
                    for (std::size_t i = 0; i < q.size(); ++i) {
                        const P &p = q[i], &o = q[(i + 1) % q.size()];
                        const float d = (p.x - ax) * nx + (p.y - ay) * ny;
                        left = left || d > 2e-3f, right = right || d < -2e-3f;
                        const float ex = o.x - p.x, ey = o.y - p.y; // (pieces are anticlockwise: inside is on the left)
                        const float da = ex * (ay - p.y) - ey * (ax - p.x), db = ex * (by - p.y) - ey * (bx - p.x);
                        if (da < 0 && db < 0) out = true;
                        else if (da < 0) t0 = std::max(t0, da / (da - db));
                        else if (db < 0) t1 = std::min(t1, da / (da - db));
                    }
                    if (out || !left || !right || (t1 - t0) * len < 2e-3f) {
                        next.push_back(std::move(q));
                        continue;
                    }
                    std::vector<P> l, m;
                    for (std::size_t i = 0; i < q.size(); ++i) {
                        const P &p = q[i], &o = q[(i + 1) % q.size()];
                        const float d = (p.x - ax) * nx + (p.y - ay) * ny, e = (o.x - ax) * nx + (o.y - ay) * ny;
                        if (d >= 0) l.push_back(p);
                        if (d <= 0) m.push_back(p);
                        if ((d > 0) != (e > 0) && d != 0 && e != 0) {
                            const float t = d / (d - e);
                            const P w{p.x + (o.x - p.x) * t, p.y + (o.y - p.y) * t};
                            l.push_back(w), m.push_back(w);
                        }
                    }
                    if (l.size() >= 3) next.push_back(std::move(l));
                    if (m.size() >= 3) next.push_back(std::move(m));
                }
                parts.swap(next);
                if (parts.size() > 400) break; // (an outline gone mad)
            }
            for (const auto& q : parts) {
                float mx = 0, my = 0, area = 0;
                for (std::size_t i = 0; i < q.size(); ++i) {
                    const P &p = q[i], &o = q[(i + 1) % q.size()];
                    mx += p.x, my += p.y, area += p.x * o.y - p.y * o.x;
                }
                if (std::fabs(area) < 1e-4f || hidden(mx / static_cast<float>(q.size()), my / static_cast<float>(q.size()))) continue;
                const auto base = static_cast<std::uint32_t>(g.v.size());
                for (const P& p : q) g.v.push_back(point(p.x, p.y));
                for (std::uint32_t i = 2; i < q.size(); ++i) idx.push_back(base), idx.push_back(base + i - 1), idx.push_back(base + i);
            }
        }
    g.i = std::move(idx);
}
} // namespace feditor
