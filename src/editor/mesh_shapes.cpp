#include "editor/mesh_shapes.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::editor {
namespace {
constexpr float kPi = 3.14159265358979f;
}

MeshShapeOpt mesh_shape_default(int kind) {
    MeshShapeOpt o;
    o.kind = kind;
    auto sz = [&](float x, float y, float z, int seg) {
        o.size[0] = x;
        o.size[1] = y;
        o.size[2] = z;
        o.seg = seg;
    };
    switch (kind) {
    case kShapePlane: sz(2, 2, 0, 1); break;
    case kShapeCircle: sz(2, 2, 0, 24); break;
    case kShapeSphere: sz(2, 2, 2, 24); break;
    case kShapeCylinder: sz(2, 2, 2, 24); break;
    case kShapeCone: sz(2, 2, 2, 24); break;
    case kShapeTorus: sz(2, 2, 0.5f, 24); break;
    case kShapeGable: sz(8, 10, 3, 1); break;
    case kShapeHip: sz(8, 10, 3, 1); break;
    case kShapeRamp: sz(2, 4, 1, 1); break;
    case kShapeStairs: sz(1.5f, 3, 1.8f, 10); break;
    case kShapeArch: sz(4, 1, 4, 16); break;
    default: sz(2, 2, 2, 1); break;
    }
    return o;
}

MeshShapeData make_mesh_shape(const MeshShapeOpt& o) {
    MeshShapeData m;
    const float hx = (std::max)(0.005f, o.size[0] * 0.5f), hy = (std::max)(0.005f, o.size[1] * 0.5f), h = (std::max)(0.01f, o.size[2]);
    const int n = (std::clamp)(o.seg, 3, 128);
    auto v = [&](float x, float y, float z) {
        m.v.push_back({x, y, z});
        return static_cast<int>(m.v.size()) - 1;
    };
    auto tri = [&](int a, int b, int c) { m.t.push_back({a, b, c}); };
    auto quad = [&](int a, int b, int c, int d) {
        tri(a, b, c);
        tri(a, c, d);
    };
    auto ring = [&](float rx, float ry, float z) {
        const int at = static_cast<int>(m.v.size());
        for (int i = 0; i < n; ++i) v(rx * std::cos(2 * kPi * i / n), ry * std::sin(2 * kPi * i / n), z);
        return at;
    };
    auto fan = [&](int r, float z, bool up) {
        const int c = v(0, 0, z);
        for (int i = 0; i < n; ++i) up ? tri(c, r + i, r + (i + 1) % n) : tri(c, r + (i + 1) % n, r + i);
    };
    auto band = [&](int lo, int hi) {
        for (int i = 0; i < n; ++i) quad(lo + i, lo + (i + 1) % n, hi + (i + 1) % n, hi + i);
    };
    switch (o.kind) {
    case kShapePlane: quad(v(-hx, -hy, 0), v(hx, -hy, 0), v(hx, hy, 0), v(-hx, hy, 0)); break;
    case kShapeCircle: fan(ring(hx, hy, 0), 0, true); break;
    case kShapeCylinder: {
        const int a = ring(hx, hy, 0), b = ring(hx, hy, h);
        band(a, b);
        fan(a, 0, false);
        fan(b, h, true);
        break;
    }
    case kShapeCone: {
        const int a = ring(hx, hy, 0), top = v(0, 0, h);
        for (int i = 0; i < n; ++i) tri(a + i, a + (i + 1) % n, top);
        fan(a, 0, false);
        break;
    }
    case kShapeSphere: {
        const int rows = (std::max)(2, n / 2);
        const int bot = v(0, 0, 0);
        int prev = -1;
        for (int r = 1; r < rows; ++r) {
            const float a = kPi * r / rows;
            const int cur = ring(hx * std::sin(a), hy * std::sin(a), h * 0.5f * (1 - std::cos(a)));
            if (prev < 0)
                for (int i = 0; i < n; ++i) tri(bot, cur + (i + 1) % n, cur + i);
            else band(prev, cur);
            prev = cur;
        }
        const int top = v(0, 0, h);
        for (int i = 0; i < n; ++i) tri(prev + i, prev + (i + 1) % n, top);
        break;
    }
    case kShapeTorus: { // size z = thickness of the tube
        const float r = (std::min)({h * 0.5f, hx * 0.95f, hy * 0.95f});
        const int k = (std::max)(6, n / 2);
        for (int j = 0; j < k; ++j) {
            const float a = 2 * kPi * j / k;
            ring(hx - r + r * std::cos(a), hy - r + r * std::cos(a), r + r * std::sin(a));
        }
        for (int j = 0; j < k; ++j) band(j * n, ((j + 1) % k) * n);
        break;
    }
    case kShapeGable:
    case kShapeHip: { // a roof: the ridge along the longer side
        const bool along_y = hy >= hx;
        const float in = o.kind == kShapeHip ? (std::min)(hx, hy) : 0.f;
        const int a = v(-hx, -hy, 0), b = v(hx, -hy, 0), c = v(hx, hy, 0), d = v(-hx, hy, 0);
        if (along_y) {
            const int p = v(0, -hy + in, h);
            const int q = hy - in > 0.01f ? v(0, hy - in, h) : p;
            tri(a, b, p);
            tri(c, d, q);
            if (q == p) tri(b, c, p), tri(d, a, p);
            else quad(b, c, q, p), quad(d, a, p, q);
        } else {
            const int p = v(-hx + in, 0, h), q = v(hx - in, 0, h);
            tri(d, a, p);
            tri(b, c, q);
            quad(a, b, q, p);
            quad(c, d, p, q);
        }
        break;
    }
    case kShapeRamp: {
        const int a = v(-hx, -hy, 0), b = v(hx, -hy, 0), c = v(hx, hy, 0), d = v(-hx, hy, 0), e = v(hx, hy, h), f = v(-hx, hy, h);
        quad(a, b, e, f);
        quad(c, d, f, e);
        tri(b, c, e);
        tri(d, a, f);
        quad(a, d, c, b);
        break;
    }
    case kShapeStairs: {
        const int s = (std::clamp)(o.seg, 1, 60);
        for (int i = 0; i < s; ++i) {
            const float y0 = -hy + 2 * hy * i / s, y1 = -hy + 2 * hy * (i + 1) / s, z0 = h * i / s, z1 = h * (i + 1) / s;
            quad(v(-hx, y0, z0), v(hx, y0, z0), v(hx, y0, z1), v(-hx, y0, z1));
            quad(v(-hx, y0, z1), v(hx, y0, z1), v(hx, y1, z1), v(-hx, y1, z1));
            quad(v(hx, y0, 0), v(hx, y1, 0), v(hx, y1, z1), v(hx, y0, z1));
            quad(v(-hx, y1, 0), v(-hx, y0, 0), v(-hx, y0, z1), v(-hx, y1, z1));
        }
        quad(v(hx, hy, 0), v(-hx, hy, 0), v(-hx, hy, h), v(hx, hy, h));
        break;
    }
    case kShapeArch: { // a wall with a round-topped passage through it (along Y)
        const float r = (std::min)(hx * 0.7f, h * 0.45f), zs = (std::max)(0.05f, h - r - h * 0.15f);
        std::vector<std::array<float, 2>> in, out; // the opening's outline and the point of the wall's edge in front of it
        in.push_back({r, 0});
        out.push_back({hx, 0});
        for (int i = 0; i <= n; ++i) {
            const float a = kPi * i / n, cx = std::cos(a), sx = std::sin(a);
            in.push_back({r * cx, zs + r * sx});
            const float k = (std::min)(std::fabs(cx) > 1e-4f ? hx / std::fabs(cx) : 1e9f, sx > 1e-4f ? (h - zs) / sx : 1e9f);
            out.push_back({k * cx, zs + k * sx});
        }
        in.push_back({-r, 0});
        out.push_back({-hx, 0});
        for (std::size_t i = 0; i + 1 < in.size(); ++i) {
            const auto a = in[i], b = in[i + 1], c = out[i + 1], d = out[i];
            quad(v(a[0], -hy, a[1]), v(d[0], -hy, d[1]), v(c[0], -hy, c[1]), v(b[0], -hy, b[1]));
            quad(v(b[0], hy, b[1]), v(c[0], hy, c[1]), v(d[0], hy, d[1]), v(a[0], hy, a[1]));
            quad(v(a[0], -hy, a[1]), v(b[0], -hy, b[1]), v(b[0], hy, b[1]), v(a[0], hy, a[1]));
            // the wall's own outside, with its corner when the edge turns
            const bool turn = std::fabs(c[0] - d[0]) > 1e-4f && std::fabs(c[1] - d[1]) > 1e-4f;
            std::vector<std::array<float, 2>> e{d};
            if (turn) {
                const std::array<float, 2> k{d[0] > 0 ? hx : -hx, h};
                e.push_back(k);
                tri(v(d[0], -hy, d[1]), v(k[0], -hy, k[1]), v(c[0], -hy, c[1]));
                tri(v(c[0], hy, c[1]), v(k[0], hy, k[1]), v(d[0], hy, d[1]));
            }
            e.push_back(c);
            for (std::size_t q = 0; q + 1 < e.size(); ++q)
                quad(v(e[q][0], -hy, e[q][1]), v(e[q][0], hy, e[q][1]), v(e[q + 1][0], hy, e[q + 1][1]), v(e[q + 1][0], -hy, e[q + 1][1]));
        }
        break;
    }
    default: {
        const int a = v(-hx, -hy, 0), b = v(hx, -hy, 0), c = v(hx, hy, 0), d = v(-hx, hy, 0);
        const int e = v(-hx, -hy, h), f = v(hx, -hy, h), g = v(hx, hy, h), i = v(-hx, hy, h);
        quad(a, b, f, e);
        quad(b, c, g, f);
        quad(c, d, i, g);
        quad(d, a, e, i);
        quad(e, f, g, i);
        quad(a, d, c, b);
        break;
    }
    }
    // the pieces made apart share their corners, so the shape is one connected surface
    MeshShapeData w;
    std::vector<int> to(m.v.size());
    for (std::size_t i = 0; i < m.v.size(); ++i) {
        int at = -1;
        for (std::size_t k = 0; k < w.v.size() && at < 0; ++k)
            if (std::fabs(w.v[k][0] - m.v[i][0]) + std::fabs(w.v[k][1] - m.v[i][1]) + std::fabs(w.v[k][2] - m.v[i][2]) < 1e-4f) at = static_cast<int>(k);
        if (at < 0) at = static_cast<int>(w.v.size()), w.v.push_back(m.v[i]);
        to[i] = at;
    }
    for (const auto& t : m.t) {
        const std::array<int, 3> q{to[static_cast<std::size_t>(t[0])], to[static_cast<std::size_t>(t[1])], to[static_cast<std::size_t>(t[2])]};
        if (q[0] != q[1] && q[1] != q[2] && q[0] != q[2]) w.t.push_back(q);
    }
    return w;
}

} // namespace omsi::editor
