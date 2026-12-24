// What the big walls of the picture hide: their triangles are drawn on the CPU into a small depth picture and a box
// that lies wholly behind them, over every pixel it covers and one more all round, is left out of the frame. In a city
// more than half of what the frustum lets through stands behind the houses of the street.
// Every step errs on the side of "seen": only solid front faces count, a triangle's depth is the farthest it has in the
// pixel, the box is taken larger and nearer than it is. No D3D here (see src/test/occlusion_test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <emmintrin.h>

namespace omsi::gfx::occlusion {

// row-major matrix for column vectors: clip = m * (x, y, z, 1)
struct Mat {
    float m[4][4];
};

inline Mat mul(const float (*a)[4], const float (*b)[4]) {
    Mat r;
    for (int i = 0; i < 4; ++i) {
        const __m128 v = _mm_add_ps(
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(a[i][0]), _mm_loadu_ps(b[0])), _mm_mul_ps(_mm_set1_ps(a[i][1]), _mm_loadu_ps(b[1]))),
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(a[i][2]), _mm_loadu_ps(b[2])), _mm_mul_ps(_mm_set1_ps(a[i][3]), _mm_loadu_ps(b[3]))));
        _mm_storeu_ps(r.m[i], v);
    }
    return r;
}

// The triangles of a mesh worth drawing (its large solid ones), three points each.
struct Mesh {
    std::vector<float> xyz; // 9 floats a triangle
    [[nodiscard]] std::size_t tris() const { return xyz.size() / 9; }
};

// a triangle ready for the picture: edges and 1/w as planes over the pixels
struct ScreenTri {
    float x[3], y[3];
    float zx, zy, z0, zmin; // 1/w = z0 + zx * px + zy * py, never under zmin
    int y0, y1;
};

class Buffer {
public:
    static constexpr int kTile = 8;

    void begin(int w, int h, const Mat& view_proj, bool mirrored) {
        w_ = (std::max)(kTile, (w + kTile - 1) / kTile * kTile);
        h_ = (std::max)(kTile, (h + kTile - 1) / kTile * kTile);
        vp_ = view_proj;
        mirrored_ = mirrored;
        z_.resize(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_));
        tile_.resize(static_cast<std::size_t>(w_ / kTile) * static_cast<std::size_t>(h_ / kTile));
    }
    [[nodiscard]] int width() const { return w_; }
    [[nodiscard]] int height() const { return h_; }
    [[nodiscard]] float at(int x, int y) const { return z_[static_cast<std::size_t>(y) * w_ + x]; }

    // Any thread, each with its own list.
    void project(const Mesh& mesh, const float (*world)[4], std::vector<ScreenTri>& out) const {
        const Mat m = mul(vp_.m, world);
        const std::size_t n = mesh.tris();
        const float* p = mesh.xyz.data();
        for (std::size_t t = 0; t < n; ++t, p += 9) {
            float c[3][3]; // clip x, y, w
            int behind = 0;
            for (int k = 0; k < 3; ++k) {
                const float x = p[k * 3], y = p[k * 3 + 1], z = p[k * 3 + 2];
                c[k][0] = m.m[0][0] * x + m.m[0][1] * y + m.m[0][2] * z + m.m[0][3];
                c[k][1] = m.m[1][0] * x + m.m[1][1] * y + m.m[1][2] * z + m.m[1][3];
                c[k][2] = m.m[3][0] * x + m.m[3][1] * y + m.m[3][2] * z + m.m[3][3];
                if (c[k][2] < kNear) ++behind;
            }
            if (behind == 3) continue;
            // wholly off one side of the picture
            if ((c[0][0] < -c[0][2] && c[1][0] < -c[1][2] && c[2][0] < -c[2][2]) ||
                (c[0][0] > c[0][2] && c[1][0] > c[1][2] && c[2][0] > c[2][2]) ||
                (c[0][1] < -c[0][2] && c[1][1] < -c[1][2] && c[2][1] < -c[2][2]) ||
                (c[0][1] > c[0][2] && c[1][1] > c[1][2] && c[2][1] > c[2][2]))
                continue;
            if (behind == 0) {
                emit(c[0], c[1], c[2], out);
                continue;
            }
            float q[4][3];
            int nq = 0;
            for (int k = 0; k < 3; ++k) {
                const float* a = c[k];
                const float* b = c[(k + 1) % 3];
                const bool ia = a[2] >= kNear, ib = b[2] >= kNear;
                if (ia) {
                    for (int j = 0; j < 3; ++j) q[nq][j] = a[j];
                    ++nq;
                }
                if (ia != ib) {
                    const float s = (kNear - a[2]) / (b[2] - a[2]);
                    for (int j = 0; j < 2; ++j) q[nq][j] = a[j] + (b[j] - a[j]) * s;
                    q[nq][2] = kNear;
                    ++nq;
                }
            }
            for (int k = 2; k < nq; ++k) emit(q[0], q[k - 1], q[k], out);
        }
    }

    // Rows [y0, y1) (whole tiles) from every list: cleared, drawn, and the farthest depth of each tile noted. The bands
    // are apart from each other: one thread each.
    void draw_band(int y0, int y1, const std::vector<ScreenTri>* lists, std::size_t n_lists) {
        std::fill(z_.begin() + static_cast<std::ptrdiff_t>(y0) * w_, z_.begin() + static_cast<std::ptrdiff_t>(y1) * w_, 0.f);
        for (std::size_t l = 0; l < n_lists; ++l)
            for (const ScreenTri& t : lists[l])
                if (t.y1 >= y0 && t.y0 < y1) draw(t, (std::max)(t.y0, y0), (std::min)(t.y1, y1 - 1));
        for (int ty = y0 / kTile; ty < y1 / kTile; ++ty)
            for (int tx = 0; tx < w_ / kTile; ++tx) {
                __m128 lo = _mm_set1_ps(1.e30f);
                for (int y = 0; y < kTile; ++y) {
                    const float* r = &z_[static_cast<std::size_t>(ty * kTile + y) * w_ + tx * kTile];
                    lo = _mm_min_ps(lo, _mm_min_ps(_mm_loadu_ps(r), _mm_loadu_ps(r + 4)));
                }
                alignas(16) float v[4];
                _mm_store_ps(v, lo);
                tile_[static_cast<std::size_t>(ty) * (w_ / kTile) + tx] = (std::min)((std::min)(v[0], v[1]), (std::min)(v[2], v[3]));
            }
    }

    // Is the world box wholly behind what was drawn?
    [[nodiscard]] bool hidden(const float* mn, const float* mx) const {
        const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
        const float ex = 0.5f * (mx[0] - mn[0]), ey = 0.5f * (mx[1] - mn[1]), ez = 0.5f * (mx[2] - mn[2]);
        const float big = (std::max)(ex, (std::max)(ey, ez));
        const float pad = (std::min)(kPad + 0.05f * big, 1.5f); // (animated parts, swaying leaves)
        const auto& m = vp_.m;
        const float gx = ex + pad, gy = ey + pad, gz = ez + pad;
        const float wc = m[3][0] * cx + m[3][1] * cy + m[3][2] * cz + m[3][3];
        const float we = std::fabs(m[3][0]) * gx + std::fabs(m[3][1]) * gy + std::fabs(m[3][2]) * gz;
        const float w_near = wc - we;
        if (w_near < 1.f) return false; // (around the eye, or beside it)
        const float zbox = 1.f / (w_near * 0.99f);
        float x0 = 1.e30f, x1 = -1.e30f, y0 = 1.e30f, y1 = -1.e30f;
        for (int k = 0; k < 8; ++k) {
            const float x = cx + ((k & 1) ? gx : -gx), y = cy + ((k & 2) ? gy : -gy), z = cz + ((k & 4) ? gz : -gz);
            const float iw = 1.f / (m[3][0] * x + m[3][1] * y + m[3][2] * z + m[3][3]);
            const float sx = (m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3]) * iw;
            const float sy = (m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3]) * iw;
            x0 = (std::min)(x0, sx);
            x1 = (std::max)(x1, sx);
            y0 = (std::min)(y0, sy);
            y1 = (std::max)(y1, sy);
        }
        if (x1 < -1.f || x0 > 1.f || y1 < -1.f || y0 > 1.f) return false; // (outside: the frustum's margin kept it)
        const float hw = 0.5f * static_cast<float>(w_), hh = 0.5f * static_cast<float>(h_);
        const int px0 = (std::max)(0, static_cast<int>(std::floor((x0 + 1.f) * hw)) - 1);
        const int px1 = (std::min)(w_ - 1, static_cast<int>(std::floor((x1 + 1.f) * hw)) + 1);
        const int py0 = (std::max)(0, static_cast<int>(std::floor((1.f - y1) * hh)) - 1);
        const int py1 = (std::min)(h_ - 1, static_cast<int>(std::floor((1.f - y0) * hh)) + 1);
        const int tw = w_ / kTile;
        for (int ty = py0 / kTile; ty <= py1 / kTile; ++ty)
            for (int tx = px0 / kTile; tx <= px1 / kTile; ++tx) {
                if (tile_[static_cast<std::size_t>(ty) * tw + tx] > zbox) continue;
                const int ax = (std::max)(px0, tx * kTile), bx = (std::min)(px1, tx * kTile + kTile - 1);
                const int ay = (std::max)(py0, ty * kTile), by = (std::min)(py1, ty * kTile + kTile - 1);
                for (int y = ay; y <= by; ++y) {
                    const float* r = &z_[static_cast<std::size_t>(y) * w_];
                    for (int x = ax; x <= bx; ++x)
                        if (!(r[x] > zbox)) return false;
                }
            }
        return true;
    }

private:
    static constexpr float kNear = 0.25f;
    static constexpr float kPad = 0.25f;

    void emit(const float* a, const float* b, const float* c, std::vector<ScreenTri>& out) const {
        const float hw = 0.5f * static_cast<float>(w_), hh = 0.5f * static_cast<float>(h_);
        ScreenTri t;
        float z[3];
        const float* v[3] = {a, b, c};
        for (int k = 0; k < 3; ++k) {
            z[k] = 1.f / v[k][2];
            t.x[k] = (v[k][0] * z[k] + 1.f) * hw - 0.5f; // (pixel centres at whole numbers)
            t.y[k] = (1.f - v[k][1] * z[k]) * hh - 0.5f;
        }
        float area = (t.x[1] - t.x[0]) * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * (t.y[1] - t.y[0]);
        // (clockwise on the screen is the front, as the pipelines have it; turned round when the picture is mirrored)
        if (mirrored_ ? area > -0.5f : area < 0.5f) return;
        if (area < 0.f) {
            std::swap(t.x[1], t.x[2]);
            std::swap(t.y[1], t.y[2]);
            std::swap(z[1], z[2]);
            area = -area;
        }
        const float ylo = (std::min)(t.y[0], (std::min)(t.y[1], t.y[2])), yhi = (std::max)(t.y[0], (std::max)(t.y[1], t.y[2]));
        const float xlo = (std::min)(t.x[0], (std::min)(t.x[1], t.x[2])), xhi = (std::max)(t.x[0], (std::max)(t.x[1], t.x[2]));
        if (yhi < 0.f || ylo > static_cast<float>(h_ - 1) || xhi < 0.f || xlo > static_cast<float>(w_ - 1)) return;
        t.y0 = static_cast<int>(std::ceil((std::max)(ylo, 0.f)));
        t.y1 = static_cast<int>(std::floor((std::min)(yhi, static_cast<float>(h_ - 1))));
        if (t.y0 > t.y1) return;
        const float ia = 1.f / area;
        t.zx = ((z[1] - z[0]) * (t.y[2] - t.y[0]) - (z[2] - z[0]) * (t.y[1] - t.y[0])) * ia;
        t.zy = ((z[2] - z[0]) * (t.x[1] - t.x[0]) - (z[1] - z[0]) * (t.x[2] - t.x[0])) * ia;
        // (the farthest over the pixel, not at its centre)
        t.z0 = z[0] - t.zx * t.x[0] - t.zy * t.y[0] - 0.5f * (std::fabs(t.zx) + std::fabs(t.zy));
        t.zmin = (std::min)(z[0], (std::min)(z[1], z[2]));
        out.push_back(t);
    }

    void draw(const ScreenTri& t, int y0, int y1) {
        for (int y = y0; y <= y1; ++y) {
            // where the row crosses the triangle
            float lo = 1.e30f, hi = -1.e30f;
            const float fy = static_cast<float>(y);
            for (int k = 0; k < 3; ++k) {
                const int j = (k + 1) % 3;
                const float ya = t.y[k], yb = t.y[j];
                if ((ya < fy && yb < fy) || (ya > fy && yb > fy)) continue;
                if (ya == yb) {
                    lo = (std::min)(lo, (std::min)(t.x[k], t.x[j]));
                    hi = (std::max)(hi, (std::max)(t.x[k], t.x[j]));
                    continue;
                }
                const float x = t.x[k] + (t.x[j] - t.x[k]) * ((fy - ya) / (yb - ya));
                lo = (std::min)(lo, x);
                hi = (std::max)(hi, x);
            }
            if (lo > hi) continue;
            // (a hair wider: two triangles of a wall leave no gap between them on their shared edge)
            const int x0 = static_cast<int>(std::ceil((std::max)(lo - 0.01f, 0.f)));
            const int x1 = static_cast<int>(std::floor((std::min)(hi + 0.01f, static_cast<float>(w_ - 1))));
            if (x0 > x1) continue;
            float* r = &z_[static_cast<std::size_t>(y) * w_];
            const float zr = t.z0 + t.zy * fy;
            int x = x0;
            const __m128 zmin = _mm_set1_ps(t.zmin);
            const __m128 step = _mm_set1_ps(t.zx * 4.f);
            __m128 z = _mm_add_ps(_mm_set1_ps(zr + t.zx * static_cast<float>(x)),
                                  _mm_mul_ps(_mm_set1_ps(t.zx), _mm_set_ps(3.f, 2.f, 1.f, 0.f)));
            for (; x + 3 <= x1; x += 4) {
                _mm_storeu_ps(r + x, _mm_max_ps(_mm_loadu_ps(r + x), _mm_max_ps(z, zmin)));
                z = _mm_add_ps(z, step);
            }
            for (; x <= x1; ++x) r[x] = (std::max)(r[x], (std::max)(zr + t.zx * static_cast<float>(x), t.zmin));
        }
    }

    int w_ = 0, h_ = 0;
    bool mirrored_ = false;
    Mat vp_{};
    std::vector<float> z_;    // 1/w of the nearest wall, 0 = none
    std::vector<float> tile_; // the farthest of each 8x8 pixels
};

} // namespace omsi::gfx::occlusion
