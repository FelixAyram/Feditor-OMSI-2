#pragma once

// Is a scenery model turned inside out? OMSI (and we, as it does) leaves out the faces seen from behind, so a model
// brought from another program with its faces the wrong way round, all or some, shows walls missing.
//
// Measured on straight lines across the whole object, from four sides: where a line meets it first and where it leaves
// it, the face there must look outwards. A line that crosses one lone sheet (a fence, a sign, a facade with nothing
// behind it) says nothing, and one meant to be seen from both sides is right either way.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "omsi/o3d_format.hpp"

namespace omsi::o3d {

struct FaceSides {
    std::uint32_t good = 0;  // lines whose two ends both look outwards
    std::uint32_t mixed = 0; // one of the two
    std::uint32_t bad = 0;   // neither
    std::uint32_t lone = 0;  // a single sheet
    bool roofed = false;     // it has walls and is closed above (asked only of those that look turned)
    float lo[3]{1e30f, 1e30f, 1e30f}, hi[3]{-1e30f, -1e30f, -1e30f};

    [[nodiscard]] std::uint32_t through() const { return good + mixed + bad; }

    // Faces the wrong way round, all of them or a good part. Lines that are wrong at both ends are what tells it: a row of
    // facades without backs gives lines wrong at one end, never at both. Flat things (roads, floors), those with many
    // lone sheets and those open above (the banks of a canal look inwards, and should) are left as their author made them.
    [[nodiscard]] bool turned() const { return suspect() && roofed; }
    [[nodiscard]] bool suspect() const {
        const std::uint32_t n = through(), wrong = bad + mixed;
        if (n < 200 || n < lone * 4u || wrong * 100u < n * 35u) return false;
        return bad * 100u >= n * 15u || (bad * 100u >= n && lone * 10u <= n); // (the second: only some walls of it)
    }
};

// The faces of one object put together, as they are drawn (Z up, the winding prepare_o3d_triangles gives).
class FaceSidesMeter {
public:
    static constexpr std::size_t kMaxTriangles = 400000;
    static constexpr float kLowest = 2.5f;

    // see_through: glass, fences, leaves. Right from either side: a window must not be taken for a hole into the house.
    void add(const Vertex* v, std::size_t vertices, const std::uint32_t* idx, std::size_t indices, const float move[3],
             bool see_through = false) {
        for (std::size_t i = 0; i + 2 < indices && tris_.size() < kMaxTriangles; i += 3) {
            if (idx[i] >= vertices || idx[i + 1] >= vertices || idx[i + 2] >= vertices) continue;
            Tri t;
            t.either = see_through;
            bool fine = true;
            for (int k = 0; k < 3; ++k)
                for (int a = 0; a < 3; ++a) {
                    t.p[k][a] = v[idx[i + static_cast<std::size_t>(k)]].position[a] + move[a];
                    fine = fine && std::isfinite(t.p[k][a]);
                }
            if (!fine) continue;
            for (const auto& p : t.p)
                for (int a = 0; a < 3; ++a) s_.lo[a] = (std::min)(s_.lo[a], p[a]), s_.hi[a] = (std::max)(s_.hi[a], p[a]);
            tris_.push_back(t);
        }
    }

    [[nodiscard]] FaceSides measure() {
        if (tris_.empty() || s_.hi[2] - s_.lo[2] < kLowest) return s_; // (too low to have walls)
        constexpr int kN = 40;
        const float cx = 0.5f * (s_.lo[0] + s_.hi[0]), cy = 0.5f * (s_.lo[1] + s_.hi[1]);
        const float r = 0.5f * std::hypot(s_.hi[0] - s_.lo[0], s_.hi[1] - s_.lo[1]) + 1e-3f;
        const float h = (std::max)(s_.hi[2] - s_.lo[2], 1e-3f);
        struct Hit { float d; bool front, back; };
        std::vector<std::vector<Hit>> at(static_cast<std::size_t>(kN) * kN);
        for (int side = 0; side < 4; ++side) {
            for (auto& a : at) a.clear();
            const float w = 0.13f + 0.7853982f * static_cast<float>(side); // (not along the walls: most are square to the axes)
            const float dx = std::cos(w), dy = std::sin(w);
            for (const Tri& t : tris_) {
                float u[3], z[3], d[3];
                for (int k = 0; k < 3; ++k) {
                    const float x = t.p[k][0] - cx, y = t.p[k][1] - cy;
                    u[k] = ((-dy * x + dx * y) / r * 0.5f + 0.5f) * kN - 0.5f;
                    z[k] = (t.p[k][2] - s_.lo[2]) / h * kN - 0.5f;
                    d[k] = dx * x + dy * y;
                }
                const float area = (u[1] - u[0]) * (z[2] - z[0]) - (u[2] - u[0]) * (z[1] - z[0]);
                if (std::fabs(area) < 1e-7f) continue;
                const int u0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({u[0], u[1], u[2]}))));
                const int u1 = (std::min)(kN - 1, static_cast<int>(std::floor((std::max)({u[0], u[1], u[2]}))));
                const int z0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({z[0], z[1], z[2]}))));
                const int z1 = (std::min)(kN - 1, static_cast<int>(std::floor((std::max)({z[0], z[1], z[2]}))));
                for (int j = z0; j <= z1; ++j)
                    for (int i = u0; i <= u1; ++i) {
                        const float fu = static_cast<float>(i), fz = static_cast<float>(j);
                        const float a = ((u[1] - fu) * (z[2] - fz) - (u[2] - fu) * (z[1] - fz)) / area;
                        const float b = ((u[2] - fu) * (z[0] - fz) - (u[0] - fu) * (z[2] - fz)) / area;
                        const float c = 1.f - a - b;
                        if (a < 0.f || b < 0.f || c < 0.f) continue;
                        at[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)].push_back({a * d[0] + b * d[1] + c * d[2], t.either || area < 0.f, t.either || area > 0.f});
                    }
            }
            const float same = (std::max)(0.02f, r * 0.0005f); // (a sheet's two sides)
            for (const auto& a : at) {
                if (a.empty()) continue;
                float first = 1e30f, last = -1e30f;
                for (const Hit& q : a) first = (std::min)(first, q.d), last = (std::max)(last, q.d);
                if (last - first <= same) {
                    ++s_.lone;
                    continue;
                }
                bool in = false, out = false;
                for (const Hit& q : a) {
                    in = in || (q.d - first <= same && q.front);
                    out = out || (last - q.d <= same && q.back);
                }
                if (!(in && out) && last - first < 1.f) { // (two sheets of a sign, one behind the other: no wall is that near)
                    ++s_.lone;
                    continue;
                }
                ++(in && out ? s_.good : in || out ? s_.mixed : s_.bad);
            }
        }
        if (s_.suspect()) s_.roofed = has_walls() && closed_above();
        return s_;
    }

private:
    // (a piece of landscape is slopes: seen from the side its far end shows its back, and nothing is wrong with it)
    [[nodiscard]] bool has_walls() const {
        double all = 0.0, walls = 0.0;
        for (const Tri& t : tris_) {
            double u[3], w[3];
            for (int a = 0; a < 3; ++a) u[a] = t.p[1][a] - t.p[0][a], w[a] = t.p[2][a] - t.p[0][a];
            const double x = u[1] * w[2] - u[2] * w[1], y = u[2] * w[0] - u[0] * w[2], z = u[0] * w[1] - u[1] * w[0];
            const double area = std::sqrt(x * x + y * y + z * z);
            all += area;
            if (std::fabs(z) < 0.3 * area) walls += area;
        }
        return walls > 0.25 * all;
    }

    [[nodiscard]] bool closed_above() const {
        constexpr int kN = 48;
        std::vector<float> top(static_cast<std::size_t>(kN) * kN, -1e30f);
        std::vector<char> back(top.size(), 0); // (the highest face there shows its back)
        const float wx = (std::max)(s_.hi[0] - s_.lo[0], 1e-3f), wy = (std::max)(s_.hi[1] - s_.lo[1], 1e-3f);
        for (const Tri& t : tris_) {
            float x[3], y[3];
            for (int k = 0; k < 3; ++k) x[k] = (t.p[k][0] - s_.lo[0]) / wx * kN - 0.5f, y[k] = (t.p[k][1] - s_.lo[1]) / wy * kN - 0.5f;
            const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-7f) continue;
            const int x0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({x[0], x[1], x[2]}))));
            const int x1 = (std::min)(kN - 1, static_cast<int>(std::floor((std::max)({x[0], x[1], x[2]}))));
            const int y0 = (std::max)(0, static_cast<int>(std::ceil((std::min)({y[0], y[1], y[2]}))));
            const int y1 = (std::min)(kN - 1, static_cast<int>(std::floor((std::max)({y[0], y[1], y[2]}))));
            for (int j = y0; j <= y1; ++j)
                for (int i = x0; i <= x1; ++i) {
                    const float fx = static_cast<float>(i), fy = static_cast<float>(j);
                    const float a = ((x[1] - fx) * (y[2] - fy) - (x[2] - fx) * (y[1] - fy)) / area;
                    const float b = ((x[2] - fx) * (y[0] - fy) - (x[0] - fx) * (y[2] - fy)) / area;
                    if (a < 0.f || b < 0.f || a + b > 1.f) continue;
                    float& z = top[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)];
                    const float at = a * t.p[0][2] + b * t.p[1][2] + (1.f - a - b) * t.p[2][2];
                    if (at <= z) continue;
                    z = at;
                    back[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)] = !t.either && area < 0.f;
                }
        }
        int covered = 0, wrong = 0, open = 0; // (a cell with something before it and after it, along both axes, and nothing above: open)
        const float low = s_.lo[2] + 1.5f;
        const auto shut = [&](int i, int j) { return top[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)] > low; };
        const auto any = [&](int i, int j) { return top[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)] > -1e29f; };
        for (int j = 0; j < kN; ++j)
            for (int i = 0; i < kN; ++i) {
                if (shut(i, j)) {
                    ++covered;
                    wrong += back[static_cast<std::size_t>(j) * kN + static_cast<std::size_t>(i)];
                    continue;
                }
                bool l = false, r = false, d = false, u = false;
                for (int k = 0; k < i; ++k) l = l || any(k, j);
                for (int k = i + 1; k < kN; ++k) r = r || any(k, j);
                for (int k = 0; k < j; ++k) d = d || any(i, k);
                for (int k = j + 1; k < kN; ++k) u = u || any(i, k);
                open += l && r && d && u;
            }
        // (rows of fronts without backs on both sides of a street look turned from the side: their roofs are right, and many
        //  lines meet one sheet alone)
        return covered > 0 && covered >= open && (s_.lone * 10u <= s_.through() || wrong * 10 >= covered);
    }

    struct Tri { float p[3][3]; bool either; };
    std::vector<Tri> tris_;
    FaceSides s_;
};

// Which faces of a building have to be turned over for it to look outwards. `faces`: the triangles of each. A face looks
// inwards when lines from it, along its own normal, meet the rest an odd number of times: asked from points all over it,
// as part of it may lie under another body of the building. (Never downwards: buildings have no floor. Those of a face that
// looks down go the other way, and the answer is turned round.)
[[nodiscard]] inline std::vector<bool> faces_to_turn(const std::vector<std::vector<std::array<std::array<float, 3>, 3>>>& faces) {
    using V = std::array<double, 3>;
    const auto sub = [](const auto& a, const auto& b) { return V{double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]}; };
    const auto cross = [](const V& a, const V& b) { return V{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    const auto dot = [](const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    constexpr int kPoints = 15;
    std::vector<bool> turn(faces.size(), false);
    for (std::size_t f = 0; f < faces.size(); ++f) {
        V n{};
        std::vector<double> upto; // (area of its triangles, added up)
        for (const auto& t : faces[f]) {
            const V c = cross(sub(t[1], t[0]), sub(t[2], t[0]));
            for (std::size_t a = 0; a < 3; ++a) n[a] += c[a];
            upto.push_back((upto.empty() ? 0.0 : upto.back()) + std::sqrt(dot(c, c)));
        }
        const double l = std::sqrt(dot(n, n));
        if (l < 1e-9) continue;
        for (double& a : n) a /= l;
        const bool down = n[2] < -0.1;
        if (down)
            for (double& a : n) a = -a;
        const V side = std::fabs(n[2]) < 0.9 ? V{-n[1], n[0], 0.0} : V{1.0, 0.0, 0.0}, up = cross(n, side);
        int in = 0;
        for (int i = 0; i < kPoints; ++i) {
            const double area = (i + 0.5) / kPoints * upto.back();
            const auto& on = faces[f][static_cast<std::size_t>(std::lower_bound(upto.begin(), upto.end(), area) - upto.begin())];
            double u = std::fmod(0.5 + i * 0.7548776662, 1.0), w = std::fmod(0.5 + i * 0.5698402910, 1.0); // (spread evenly)
            if (u + w > 1.0) u = 1.0 - u, w = 1.0 - w;
            const double ls = 0.08 * std::sin(i * 2.4), lu = 0.05 + 0.04 * std::cos(i * 2.4);
            V from{}, d{};
            for (std::size_t a = 0; a < 3; ++a) {
                from[a] = on[0][a] * (1.0 - u - w) + on[1][a] * u + on[2][a] * w;
                d[a] = n[a] + side[a] * ls + (std::fabs(n[2]) < 0.9 ? up[a] : V{0.0, 1.0, 0.0}[a]) * lu;
            }
            int met = 0;
            for (std::size_t g = 0; g < faces.size(); ++g) {
                if (g == f) continue;
                for (const auto& t : faces[g]) {
                    const V e1 = sub(t[1], t[0]), e2 = sub(t[2], t[0]), p = cross(d, e2);
                    const double det = dot(e1, p);
                    if (std::fabs(det) < 1e-12) continue;
                    const V s = sub(from, t[0]);
                    const double b = dot(s, p) / det;
                    if (b < 0.0 || b > 1.0) continue;
                    const V q = cross(s, e1);
                    const double c = dot(d, q) / det;
                    if (c < 0.0 || b + c > 1.0) continue;
                    if (dot(e2, q) / det > 1e-3) ++met;
                }
            }
            in += met & 1;
        }
        turn[f] = (in * 2 > kPoints) != down;
    }
    return turn;
}

} // namespace omsi::o3d
