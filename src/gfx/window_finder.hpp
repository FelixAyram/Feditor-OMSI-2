#pragma once

// The windows of a house, found in its OMSI night texture: what shines there in a more or less rectangular patch.
// Plain CPU code (a worker runs it once per texture), no graphics API: src/test/window_interior_test.cpp uses it too.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace omsi::gfx {

struct WindowRect {
    float u0 = 0.f, v0 = 0.f, u1 = 0.f, v1 = 0.f; // of the texture, 0..1
    float su = 0.f, sv = 0.f; // the corner of the window whose night picture it wears (its own, or an equal one's)
};

namespace window_detail {
struct Box {
    int x0, y0, x1, y1; // (x1, y1 one past the end)
    int area;
    float r, g, b;
    [[nodiscard]] int w() const { return x1 - x0; }
    [[nodiscard]] int h() const { return y1 - y0; }
};
// Two panes of one window: side by side (or one over the other) with no more than a bar between them.
inline bool same_window(const Box& a, const Box& b) {
    const int gx = (std::max)(a.x0, b.x0) - (std::min)(a.x1, b.x1), gy = (std::max)(a.y0, b.y0) - (std::min)(a.y1, b.y1);
    const auto near_len = [](int p, int q) { return (std::min)(p, q) * 10 >= (std::max)(p, q) * 8; };
    const int mw = (std::min)(a.w(), b.w()), mh = (std::min)(a.h(), b.h());
    if (gy < 0 && -gy * 10 >= mh * 8 && near_len(a.h(), b.h())) return gx <= (std::max)(2, mw * 30 / 100);
    if (gx < 0 && -gx * 10 >= mw * 8 && near_len(a.w(), b.w())) return gy <= (std::max)(2, mh * 20 / 100);
    return gx < 0 && gy < 0; // (one inside the other)
}
} // namespace window_detail

// night: w x h x 4 bytes; day: the wall by day, aw x ah (may be null): the windows that are dark in the night texture
// but look like a lit one, in line with it, are found there. Empty: nothing in it looks like a window (a sign, a lamp's glow, a wall lit as a whole).
inline std::vector<WindowRect> find_windows(const std::uint8_t* rgba, int w, int h, const std::uint8_t* day = nullptr, int aw = 0,
                                            int ah = 0) {
    using window_detail::Box;
    if (!rgba || w < 16 || h < 16) return {};
    const int step = (std::max)(1, ((std::max)(w, h) + 511) / 512);
    const int sw = w / step, sh = h / step;
    if (sw < 8 || sh < 8) return {};
    std::vector<std::array<float, 3>> px(static_cast<std::size_t>(sw) * sh);
    std::vector<std::uint8_t> lum(px.size());
    std::array<int, 256> hist{};
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            std::array<float, 3> c{};
            for (int j = 0; j < step; ++j)
                for (int i = 0; i < step; ++i) {
                    const auto* p = rgba + (static_cast<std::size_t>(y * step + j) * w + static_cast<std::size_t>(x * step + i)) * 4u;
                    for (int k = 0; k < 3; ++k) c[k] += p[k];
                }
            for (auto& v : c) v /= static_cast<float>(step * step);
            const std::size_t at = static_cast<std::size_t>(y) * sw + x;
            px[at] = c;
            lum[at] = static_cast<std::uint8_t>((std::max)({c[0], c[1], c[2]}));
            ++hist[lum[at]];
        }
    // lit against dark (Otsu): some night textures show the whole wall in a dim light
    const double n = static_cast<double>(px.size());
    double sum = 0.0;
    for (int i = 0; i < 256; ++i) sum += static_cast<double>(i) * hist[i];
    double wb = 0.0, sb = 0.0, best = -1.0;
    int cut = 60;
    for (int i = 0; i < 255; ++i) {
        wb += hist[i];
        sb += static_cast<double>(i) * hist[i];
        if (wb <= 0.0 || wb >= n) continue;
        const double mb = sb / wb, mf = (sum - sb) / (n - wb), v = wb * (n - wb) * (mb - mf) * (mb - mf);
        if (v > best) { best = v; cut = i; }
    }
    cut = (std::clamp)(cut, 30, 130);
    if (const int low = (std::min)(cut, 40); low < cut) { // (dimly lit rooms count too, unless the wall itself is as light)
        double over = 0.0;
        for (int i = low + 1; i < 256; ++i) over += hist[i];
        if (over < 0.35 * n) cut = low;
    }

    std::vector<std::uint8_t> on(px.size());
    std::size_t lit = 0;
    for (std::size_t i = 0; i < px.size(); ++i) lit += (on[i] = lum[i] > cut ? 1 : 0);
    if (lit == 0 || static_cast<double>(lit) > 0.80 * n) return {};

    std::vector<Box> boxes;
    std::vector<int> todo;
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            if (on[static_cast<std::size_t>(y) * sw + x] != 1) continue;
            Box b{x, y, x + 1, y + 1, 0, 0.f, 0.f, 0.f};
            todo.assign(1, y * sw + x);
            on[static_cast<std::size_t>(y) * sw + x] = 2;
            while (!todo.empty()) {
                const int at = todo.back();
                todo.pop_back();
                const int cx = at % sw, cy = at / sw;
                b.x0 = (std::min)(b.x0, cx); b.x1 = (std::max)(b.x1, cx + 1);
                b.y0 = (std::min)(b.y0, cy); b.y1 = (std::max)(b.y1, cy + 1);
                ++b.area;
                b.r += px[at][0]; b.g += px[at][1]; b.b += px[at][2];
                const auto go = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= sw || ny >= sh) return;
                    auto& o = on[static_cast<std::size_t>(ny) * sw + nx];
                    if (o == 1) { o = 2; todo.push_back(ny * sw + nx); }
                };
                go(cx - 1, cy); go(cx + 1, cy); go(cx, cy - 1); go(cx, cy + 1);
            }
            if (b.area >= 6 && b.w() >= 2 && b.h() >= 2) boxes.push_back(b);
        }
    if (boxes.size() > 6000) return {}; // (noise, not windows)

    for (bool again = boxes.size() < 2500; again;) { // panes of one window
        again = false;
        for (std::size_t i = 0; i < boxes.size(); ++i)
            for (std::size_t j = i + 1; j < boxes.size();) {
                if (!window_detail::same_window(boxes[i], boxes[j])) { ++j; continue; }
                Box& a = boxes[i];
                const Box b = boxes[j];
                a = {(std::min)(a.x0, b.x0), (std::min)(a.y0, b.y0), (std::max)(a.x1, b.x1), (std::max)(a.y1, b.y1),
                     a.area + b.area, a.r + b.r, a.g + b.g, a.b + b.b};
                boxes[j] = boxes.back();
                boxes.pop_back();
                again = true;
            }
    }

    std::vector<WindowRect> out;
    std::vector<Box> kept;
    for (const auto& b : boxes) {
        const int bw = b.w(), bh = b.h();
        if (bw < 4 || bh < 4 || bw > bh * 14 || bh > bw * 6) continue;
        const double box = static_cast<double>(bw) * bh;
        if (b.area < 0.55 * box || box > 0.45 * n) continue; // letters, glows, a wall
        // neon and signs: a strong colour that no lamp behind a window has
        const float hi = (std::max)({b.r, b.g, b.b}), lo = (std::min)({b.r, b.g, b.b});
        const bool warm = b.r >= b.g * 0.98f && b.g >= b.b * 0.9f && b.g > b.r * 0.42f;
        if (hi > 0.f && (hi - lo) / hi > 0.60f && !warm) continue;
        // bars and panes are straight: lit where both its column and its row are. Letters are not.
        std::vector<int> cols(static_cast<std::size_t>(bw)), rows(static_cast<std::size_t>(bh));
        const auto lit_at = [&](int x, int y) { return lum[static_cast<std::size_t>(b.y0 + y) * sw + b.x0 + x] > cut; };
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x)
                if (lit_at(x, y)) { ++cols[x]; ++rows[y]; }
        int odd = 0;
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) odd += lit_at(x, y) != (cols[x] * 2 > bh && rows[y] * 2 > bw) ? 1 : 0;
        if (odd > (bw > bh * 3 ? 0.11 : 0.20) * box) continue; // (a long one is a sign sooner than a window)
        kept.push_back(b);
    }

    if (kept.size() > 2) { // a lamp, a small sign: far smaller than the windows are, or a flat strip
        std::vector<int> ws, hs;
        for (const auto& b : kept) { ws.push_back(b.w()); hs.push_back(b.h()); }
        std::sort(ws.begin(), ws.end());
        std::sort(hs.begin(), hs.end());
        const int mw = ws[ws.size() * 3 / 4], mh = hs[hs.size() * 3 / 4];
        std::erase_if(kept, [&](const Box& b) {
            return (b.w() * 5 < mw * 2 && b.h() * 5 < mh * 2) || (b.w() > b.h() * 4 && b.h() * 2 < mh);
        });
    }

    // --- the dark ones: what looks in the day picture like a lit window, in its row or its column
    struct Twin { int x, y, of; float like; };
    std::vector<Twin> twins;
    if (day && aw >= 16 && ah >= 16 && !kept.empty() && kept.size() < 200) {
        std::vector<float> g(static_cast<std::size_t>(sw) * sh);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) {
                float v = 0.f; // (four places of the cell: enough at this size)
                for (int k = 0; k < 4; ++k) {
                    const int ax = (std::min)(aw - 1, static_cast<int>((x + 0.25f + 0.5f * (k & 1)) * aw / sw));
                    const int ay = (std::min)(ah - 1, static_cast<int>((y + 0.25f + 0.5f * (k >> 1)) * ah / sh));
                    const auto* q = day + (static_cast<std::size_t>(ay) * aw + ax) * 4u;
                    v += 0.30f * q[0] + 0.59f * q[1] + 0.11f * q[2];
                }
                g[static_cast<std::size_t>(y) * sw + x] = v * 0.25f;
            }
        for (std::size_t t = 0; t < kept.size() && t < 48; ++t) {
            const Box& b = kept[t];
            if (b.w() < 6 || b.h() < 6 || b.w() > sw / 4 || b.h() > sh / 2) continue;
            // with a little of the wall round it, on a grid of at most 14 x 14
            const int m = (std::max)(2, (std::min)(b.w(), b.h()) / 5);
            const int fw = b.w() + 2 * m, fh = b.h() + 2 * m, nx = (std::min)(14, fw), ny = (std::min)(14, fh);
            std::vector<float> ta(static_cast<std::size_t>(nx) * ny), tb(ta.size());
            const auto take = [&](int x0, int y0, std::vector<float>& o) { // zero mean, length 1; its contrast
                float mean = 0.f;
                for (int j = 0; j < ny; ++j)
                    for (int i = 0; i < nx; ++i) {
                        const int x = (std::clamp)(x0 - m + i * fw / nx, 0, sw - 1), y = (std::clamp)(y0 - m + j * fh / ny, 0, sh - 1);
                        mean += o[static_cast<std::size_t>(j) * nx + i] = g[static_cast<std::size_t>(y) * sw + x];
                    }
                mean /= static_cast<float>(o.size());
                float len = 0.f;
                for (auto& v : o) { v -= mean; len += v * v; }
                len = std::sqrt(len);
                for (auto& v : o) v /= (std::max)(len, 1e-3f);
                return len / std::sqrt(static_cast<float>(o.size()));
            };
            const float own = take(b.x0, b.y0, ta);
            if (own < 6.f) continue; // (nothing to recognise it by)
            const auto look = [&](int x, int y, bool sure) {
                if (x < 0 || y < 0 || x + b.w() > sw || y + b.h() > sh) return;
                const float c = take(x, y, tb);
                if (c < own * 0.45f) return;
                float like = 0.f;
                for (std::size_t i = 0; i < ta.size(); ++i) like += ta[i] * tb[i];
                if (like > (sure ? 0.64f : 0.74f)) twins.push_back({x, y, static_cast<int>(t), like + (sure ? 0.1f : 0.f)});
            };
            for (int dy = -1; dy <= 1; ++dy)
                for (int x = 0; x + b.w() <= sw; ++x) look(x, b.y0 + dy, false);
            for (int dx = -1; dx <= 1; ++dx)
                for (int y = 0; y + b.h() <= sh; ++y) look(b.x0 + dx, y, false);
            // where the row of one window and the column of another cross there is nearly always a third
            for (const auto& q : kept)
                for (const auto& o : kept) {
                    if (kept.size() > 60) break;
                    const int cx = (q.x0 + q.x1 - b.w()) / 2, cy = (o.y0 + o.y1 - b.h()) / 2;
                    for (int dy = -2; dy <= 2; dy += 2)
                        for (int dx = -2; dx <= 2; dx += 2) look(cx + dx, cy + dy, true);
                }
        }
        std::sort(twins.begin(), twins.end(), [](const Twin& a, const Twin& b) { return a.like > b.like; });
    }
    // (a cell more on each side: the soft edge of the light goes out with it)
    const auto put = [&](int x, int y, const Box& of) {
        const auto u = [&](int v) { return (std::clamp)(static_cast<float>(v) / sw, 0.f, 1.f); };
        const auto v = [&](int q) { return (std::clamp)(static_cast<float>(q) / sh, 0.f, 1.f); };
        out.push_back({u(x - 1), v(y - 1), u(x + of.w() + 1), v(y + of.h() + 1), u(of.x0 - 1), v(of.y0 - 1)});
    };
    std::vector<Box> taken = kept;
    for (const auto& b : kept) put(b.x0, b.y0, b);
    // (nor over anything else that shines: a sign, a lamp)
    for (const auto& b : boxes) taken.push_back(b);
    for (const auto& t : twins) {
        const Box& of = kept[static_cast<std::size_t>(t.of)];
        const bool free_ = std::none_of(taken.begin(), taken.end(), [&](const Box& o) {
            return t.x < o.x1 + 1 && o.x0 < t.x + of.w() + 1 && t.y < o.y1 + 1 && o.y0 < t.y + of.h() + 1;
        });
        if (!free_ || out.size() > 800) continue;
        taken.push_back({t.x, t.y, t.x + of.w(), t.y + of.h(), 0, 0.f, 0.f, 0.f});
        put(t.x, t.y, of);
    }
    return out;
}

// The picture the shader reads (window_hlsl.inc): for each cell three RGBA8 texels with the rectangle of the window it
// lies in, 16 bits a number, high byte first: u0 v0 | u1 v1 | su sv. All zero: no window there.
struct WindowMap {
    std::uint32_t width = 0, height = 0; // (width: three times the cells)
    std::vector<std::uint8_t> rgba;
};
inline WindowMap window_map(const std::vector<WindowRect>& rects, int w, int h) {
    WindowMap m;
    if (rects.empty() || w <= 0 || h <= 0) return m;
    const float k = 192.f / static_cast<float>((std::max)(w, h));
    const int cw = (std::max)(8, static_cast<int>(static_cast<float>(w) * (std::min)(k, 1.f)));
    const int ch = (std::max)(8, static_cast<int>(static_cast<float>(h) * (std::min)(k, 1.f)));
    m.width = static_cast<std::uint32_t>(cw * 3);
    m.height = static_cast<std::uint32_t>(ch);
    m.rgba.assign(static_cast<std::size_t>(cw) * ch * 12u, 0);
    for (const auto& r : rects) {
        std::uint8_t t[12];
        const float v[6] = {r.u0, r.v0, r.u1, r.v1, r.su, r.sv};
        for (int i = 0; i < 6; ++i) {
            const auto q = static_cast<std::uint32_t>((std::clamp)(v[i], 0.f, 1.f) * 65535.f + 0.5f);
            t[i * 2] = static_cast<std::uint8_t>(q >> 8);
            t[i * 2 + 1] = static_cast<std::uint8_t>(q & 255u);
        }
        // every cell it touches; where two share one, the one that has the cell's middle
        const int x0 = static_cast<int>(r.u0 * cw), x1 = (std::min)(cw - 1, static_cast<int>(r.u1 * cw));
        const int y0 = static_cast<int>(r.v0 * ch), y1 = (std::min)(ch - 1, static_cast<int>(r.v1 * ch));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                auto* p = &m.rgba[(static_cast<std::size_t>(y) * cw + x) * 12u];
                const float mu = (x + 0.5f) / cw, mv = (y + 0.5f) / ch;
                const bool mid = mu >= r.u0 && mu <= r.u1 && mv >= r.v0 && mv <= r.v1;
                if (mid || (p[4] | p[5]) == 0) std::copy(t, t + 12, p);
            }
    }
    return m;
}

} // namespace omsi::gfx
