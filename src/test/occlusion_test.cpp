// occlusion.hpp against rays: whatever it calls hidden must have a wall in front of every point of it, seen from the
// eye. Random streets of box houses and random things among them; and how long a frame's worth takes.
#include "gfx/dx12/o3d/occlusion.hpp"

#include <chrono>
#include <cstdio>
#include <random>

using namespace omsi::gfx::occlusion;

namespace {
struct V {
    float x, y, z;
};
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// a z-up look-at + perspective, rows for column vectors; mirrored: x turned round
Mat camera(V eye, float yaw, float pitch, float aspect, bool mirrored) {
    const V f{std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
    V r = cross(f, {0, 0, 1});
    const float rl = std::sqrt(dot(r, r));
    r = {r.x / rl, r.y / rl, r.z / rl};
    const V u = cross(r, f);
    const float t = 1.f / std::tan(0.45f), sx = (mirrored ? -1.f : 1.f) * t / aspect;
    Mat m{};
    const V rows[3] = {{r.x * sx, r.y * sx, r.z * sx}, {u.x * t, u.y * t, u.z * t}, f};
    const int at[3] = {0, 1, 3};
    for (int k = 0; k < 3; ++k) {
        m.m[at[k]][0] = rows[k].x;
        m.m[at[k]][1] = rows[k].y;
        m.m[at[k]][2] = rows[k].z;
        m.m[at[k]][3] = -dot(rows[k], eye);
    }
    m.m[2][3] = 0.1f;
    return m;
}

// a box's 12 triangles, clockwise seen from outside in a right-handed z-up world drawn unmirrored
void box(Mesh& out, V a, V b) {
    const V p[8] = {{a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, b.y, a.z}, {a.x, b.y, a.z},
                    {a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}};
    const int q[6][4] = {{0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}, {4, 7, 6, 5}, {0, 1, 2, 3}};
    for (const auto& f : q)
        for (const int k : {0, 1, 2, 0, 2, 3}) out.xyz.insert(out.xyz.end(), {p[f[k]].x, p[f[k]].y, p[f[k]].z});
}

bool blocked(const Mesh& m, V eye, V to) {
    const V d = to - eye;
    for (std::size_t t = 0; t < m.tris(); ++t) {
        const float* p = &m.xyz[t * 9];
        const V a{p[0], p[1], p[2]}, b{p[3], p[4], p[5]}, c{p[6], p[7], p[8]};
        const V e1 = b - a, e2 = c - a, h = cross(d, e2);
        const float det = dot(e1, h);
        if (std::fabs(det) < 1.e-9f) continue;
        const V s = eye - a;
        const float u = dot(s, h) / det;
        if (u < -1.e-4f || u > 1.0001f) continue;
        const V q = cross(s, e1);
        const float v = dot(d, q) / det;
        if (v < -1.e-4f || u + v > 1.0001f) continue;
        const float k = dot(e2, q) / det;
        if (k > 1.e-4f && k < 1.f) return true;
    }
    return false;
}
} // namespace

int main() {
    std::mt19937 rng(7);
    const auto rnd = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    const float id[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    int hidden = 0, tested = 0, wrong = 0, missed = 0, blank = 0;
    for (int scene = 0; scene < 400; ++scene) {
        Mesh walls;
        for (int k = 0; k < 30; ++k) {
            const V a{rnd(-120, 120), rnd(8, 160), 0.f};
            box(walls, a, {a.x + rnd(4, 30), a.y + rnd(4, 20), rnd(4, 20)});
        }
        const bool mirrored = (scene & 1) != 0;
        const V eye{rnd(-5, 5), rnd(-5, 5), rnd(1.5f, 12)};
        Buffer b;
        const Mat cam = camera(eye, 1.5708f + rnd(-0.5f, 0.5f), rnd(-0.5f, 0.1f), 1.78f, mirrored);
        b.begin(800, 225, cam, mirrored);
        const auto on_screen = [&](V p) {
            const auto row = [&](int r) { return cam.m[r][0] * p.x + cam.m[r][1] * p.y + cam.m[r][2] * p.z + cam.m[r][3]; };
            return row(3) > 0.f && std::fabs(row(0)) < row(3) && std::fabs(row(1)) < row(3);
        };
        std::vector<ScreenTri> tris;
        b.project(walls, id, tris);
        b.draw_band(0, b.height(), &tris, 1);
        if (tris.empty()) { // (looking at the ground)
            ++blank;
            continue;
        }
        for (int k = 0; k < 300; ++k) {
            const V c{rnd(-150, 150), rnd(5, 220), rnd(0, 8)};
            const V h{rnd(0.1f, 4), rnd(0.1f, 4), rnd(0.1f, 3)};
            const float mn[3] = {c.x - h.x, c.y - h.y, c.z - h.z}, mx[3] = {c.x + h.x, c.y + h.y, c.z + h.z};
            ++tested;
            const bool gone = b.hidden(mn, mx);
            bool all = true;
            for (int n = 0; n < 60 && all; ++n) {
                const V p{rnd(mn[0], mx[0]), rnd(mn[1], mx[1]), rnd(mn[2], mx[2])};
                all = !on_screen(p) || blocked(walls, eye, p);
            }
            if (gone) ++hidden;
            if (gone && !all) ++wrong;
            if (!gone && all) ++missed;
        }
    }
    std::printf("boxes %d hidden %d wrong %d (hidden but not said %d)\n", tested, hidden, wrong, missed);

    std::vector<Mesh> houses(400);
    for (auto& m : houses)
        for (int k = 0; k < 6; ++k) {
            const V a{rnd(-150, 150), rnd(5, 250), 0.f};
            box(m, a, {a.x + rnd(4, 20), a.y + rnd(4, 20), rnd(4, 20)});
        }
    Buffer b;
    std::vector<ScreenTri> tris;
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t gone = 0;
    for (int f = 0; f < 50; ++f) {
        b.begin(800, 225, camera({0, 0, 6}, 1.57f + 0.001f * static_cast<float>(f), -0.1f, 1.78f, false), false);
        tris.clear();
        for (const auto& m : houses) b.project(m, id, tris);
        b.draw_band(0, b.height(), &tris, 1);
        for (int k = 0; k < 12000; ++k) {
            const float x = static_cast<float>(k % 300) - 150.f, y = 5.f + static_cast<float>(k % 217), mn[3] = {x, y, 0.f}, mx[3] = {x + 1, y + 1, 2.f};
            gone += b.hidden(mn, mx) ? 1u : 0u;
        }
    }
    std::printf("one thread: %.2f ms a frame (28800 triangles, 12000 boxes, %zu hidden)\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 50.0, gone / 50);
    return wrong * 2000 <= hidden && hidden > 10000 && blank < 40 ? 0 : 1; // (a gap thinner than a pixel may go unseen)
}
