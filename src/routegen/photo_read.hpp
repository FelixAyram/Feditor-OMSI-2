#pragma once
// What an aerial photo tells: what grows and where the trees stand, whether a car is parked at a place.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

struct Crown {
    double x = 0, y = 0; // metres from the photo's south-west corner
    double r = 0;        // its radius
    bool bare = false;   // brown and rough, without leaves: a tree in a park, among houses it may be anything
    double high = 0;     // m, where it is measured (crowns_of_heights); 0: not known
};

// What the air and the camera put into a photo: the haze (the colour its darkest places have) and a cast (what its grey
// things have too much of). Over Viareggio the haze is bluer than the pines are green: they were taken for shade and the
// lawns for trees.
struct PhotoTone {
    Rgb dark, gain{1, 1, 1};
    [[nodiscard]] Rgb clear(Rgb c) const {
        return {(std::max)(0.f, c.r - dark.r) * gain.r, (std::max)(0.f, c.g - dark.g) * gain.g, (std::max)(0.f, c.b - dark.b) * gain.b};
    }
};

// What grows on a photo, by cells of a metre, the first row the south.
struct Greenery {
    enum : std::uint8_t { other, lawn, crown, bare };
    int n = 0;       // cells a side
    double side = 0; // metres
    std::vector<std::uint8_t> cells;
    std::vector<Crown> crowns; // the widest first
    PhotoTone tone;
    [[nodiscard]] std::uint8_t at(double x, double y) const { // metres from its south-west corner
        const auto of = [&](double v) { return static_cast<std::size_t>((std::clamp)(static_cast<int>(v / side * n), 0, n - 1)); };
        return cells[of(y) * static_cast<std::size_t>(n) + of(x)];
    }
};

namespace photo_detail {
// the mean of the (2 r + 1) x (2 r + 1) round each cell, less at the edges
inline std::vector<float> mean_of(const std::vector<float>& a, int n, int r) {
    std::vector<float> h(a.size()), o(a.size());
    const auto run = [&](const std::vector<float>& from, std::vector<float>& to, std::size_t step, std::size_t line) {
        for (int l = 0; l < n; ++l) {
            const std::size_t at = static_cast<std::size_t>(l) * line;
            double sum = 0;
            int cnt = 0;
            for (int i = 0; i < r && i < n; ++i) sum += from[at + static_cast<std::size_t>(i) * step], ++cnt;
            for (int i = 0; i < n; ++i) {
                if (i + r < n) sum += from[at + static_cast<std::size_t>(i + r) * step], ++cnt;
                if (i - r - 1 >= 0) sum -= from[at + static_cast<std::size_t>(i - r - 1) * step], --cnt;
                to[at + static_cast<std::size_t>(i) * step] = static_cast<float>(sum / cnt);
            }
        }
    };
    run(a, h, 1, static_cast<std::size_t>(n));
    run(h, o, static_cast<std::size_t>(n), 1);
    return o;
}
inline float middle_of(std::vector<float>& v) {
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
}
} // namespace photo_detail

// im: a square photo, `side` metres wide, north up.
inline Greenery read_greenery(const Image& im, double side) {
    using photo_detail::mean_of;
    Greenery g;
    const int n = static_cast<int>(side);
    if (!im.ok() || n < 20) return g;
    g.n = n, g.side = side;
    const auto all = static_cast<std::size_t>(n) * static_cast<std::size_t>(n);
    const auto id = [n](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); };
    std::vector<Rgb> seen(all);
    std::vector<float> rough(all);
    const double q = im.w / side;
    const int k = (std::max)(1, static_cast<int>(q + 0.5));
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const int x0 = static_cast<int>(x * q), y0 = static_cast<int>(im.h - (y + 1) * q);
            Rgb c;
            float hi = 0, lo = 255;
            for (int b = 0; b < k; ++b)
                for (int a = 0; a < k; ++a) {
                    const Rgb p = im.at(x0 + a, y0 + b);
                    c.r += p.r, c.g += p.g, c.b += p.b;
                    hi = (std::max)(hi, p.g), lo = (std::min)(lo, p.g);
                }
            const float m = 1.f / static_cast<float>(k * k);
            seen[id(x, y)] = {c.r * m, c.g * m, c.b * m};
            rough[id(x, y)] = hi - lo;
        }
    { // the haze: what the darkest three in a thousand look like
        std::vector<std::pair<float, std::size_t>> v(all);
        for (std::size_t i = 0; i < all; ++i) v[i] = {seen[i].r + seen[i].g + seen[i].b, i};
        const std::size_t few = (std::max)(std::size_t{1}, all / 300);
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(few), v.end());
        Rgb d;
        for (std::size_t i = 0; i < few; ++i) d.r += seen[v[i].second].r, d.g += seen[v[i].second].g, d.b += seen[v[i].second].b;
        const float m = 0.95f / static_cast<float>(few);
        g.tone.dark = {(std::min)(d.r * m, 90.f), (std::min)(d.g * m, 90.f), (std::min)(d.b * m, 90.f)};
        g.tone.gain = {255.f / (255.f - g.tone.dark.r), 255.f / (255.f - g.tone.dark.g), 255.f / (255.f - g.tone.dark.b)};
        // the cast: streets and roofs are grey
        std::vector<float> a, b;
        for (std::size_t i = 0; i < all; i += 3) {
            const Rgb c = g.tone.clear(seen[i]);
            const float l = (c.r + c.g + c.b) / 3.f;
            if (l < 45 || l > 190 || (std::max)({c.r, c.g, c.b}) - (std::min)({c.r, c.g, c.b}) > l * 0.25f) continue;
            a.push_back(c.g / (std::max)(1.f, c.r)), b.push_back(c.g / (std::max)(1.f, c.b));
        }
        if (a.size() > 500) g.tone.gain.r *= (std::clamp)(photo_detail::middle_of(a), 0.8f, 1.25f), g.tone.gain.b *= (std::clamp)(photo_detail::middle_of(b), 0.8f, 1.25f);
    }
    std::vector<float> lum(all), lum2(all), r(all), gr(all), b(all);
    for (std::size_t i = 0; i < all; ++i) {
        const Rgb c = g.tone.clear(seen[i]);
        r[i] = c.r, gr[i] = c.g, b[i] = c.b;
        lum[i] = (c.r + c.g + c.b) / 3.f, lum2[i] = lum[i] * lum[i];
    }
    r = mean_of(r, n, 1), gr = mean_of(gr, n, 1), b = mean_of(b, n, 1); // (one dark metre has any colour)
    const auto mean = mean_of(lum, n, 2), square = mean_of(lum2, n, 2), fine = mean_of(rough, n, 2);
    std::vector<char> plant(all);
    std::vector<float> uneven(all);
    std::vector<double> hist(64, 0.0);
    double plants = 0;
    for (std::size_t i = 0; i < all; ++i) {
        const float s = r[i] + gr[i] + b[i];
        plant[i] = 2 * gr[i] - r[i] - b[i] > 0.085f * s + 1.5f && gr[i] > r[i] * 0.98f && b[i] < r[i] * 1.05f + 7 && s > 12 && lum[i] < 165;
        uneven[i] = (std::sqrt((std::max)(0.f, square[i] - mean[i] * mean[i])) + 0.6f * fine[i]) / (std::max)(mean[i], 22.f);
        // (leaves in their own shade, on a photo taken low in the sun or by a bluish lens: dark, uneven, far more green than red; a wall's shade is grey)
        if (!plant[i] && mean[i] < 60 && uneven[i] > 0.16f && gr[i] > r[i] * 1.3f + 2 && b[i] < gr[i] * (mean[i] < 28 ? 1.7f : 1.12f) && s > 14) plant[i] = 2;
        if (!plant[i]) continue;
        ++plants;
        if (mean[i] >= 10 && mean[i] < 170) hist[static_cast<std::size_t>((mean[i] - 10) * 0.4f)] += 1;
    }
    // how light a lawn is and how dark leaves are differs from photo to photo: the lightness that parts the two best (Otsu)
    float part = 75;
    if (plants > 2000) {
        double w = 0, m = 0, whole = 0, moment = 0, best = -1;
        for (int i = 0; i < 64; ++i) whole += hist[static_cast<std::size_t>(i)], moment += hist[static_cast<std::size_t>(i)] * i;
        for (int i = 0; i < 63; ++i) {
            w += hist[static_cast<std::size_t>(i)], m += hist[static_cast<std::size_t>(i)] * i;
            if (w <= 0 || w >= whole) continue;
            const double d = moment * w - m * whole, v = d * d / (w * (whole - w));
            if (v > best) best = v, part = 10.f + 2.5f * static_cast<float>(i + 1);
        }
    }
    part = (std::clamp)(part, 38.f, 100.f);
    std::vector<float> leaves(all), twigs(all);
    for (std::size_t i = 0; i < all; ++i) {
        const float s = r[i] + gr[i] + b[i];
        // (the shade of a tower on a lawn is dark as leaves are, but smooth)
        leaves[i] = plant[i] && uneven[i] > 0.10f && (part - mean[i]) / part + (uneven[i] - 0.20f) * 1.5f > 0 ? 1.f : 0.f;
        twigs[i] = !plant[i] && mean[i] < part * 1.05f && uneven[i] > 0.24f && r[i] < gr[i] * 1.42f && b[i] < gr[i] * 1.02f && s > 14 ? 1.f : 0.f;
    }
    // no lone specks, no holes between two crowns
    g.cells.assign(all, Greenery::other);
    {
        const auto f = mean_of(leaves, n, 2);
        for (std::size_t i = 0; i < all; ++i) {
            leaves[i] = f[i] > 0.5f ? 1.f : 0.f;
            if (leaves[i] > 0) twigs[i] = 0;
        }
        const auto t = mean_of(twigs, n, 3), l = mean_of(leaves, n, 3);
        for (std::size_t i = 0; i < all; ++i)
            g.cells[i] = leaves[i] > 0 ? Greenery::crown : t[i] > 0.3f && t[i] + l[i] > 0.62f ? Greenery::bare : plant[i] ? Greenery::lawn : Greenery::other;
    }
    // How wide a disc of leaves fits round each place, up to 6 m: a wider crown is made of several. The lightest place of
    // a crown is its top.
    constexpr int kWide = 6;
    std::vector<std::pair<int, int>> ring[kWide + 1];
    for (int y = -kWide; y <= kWide; ++y)
        for (int x = -kWide; x <= kWide; ++x)
            for (int w = 1; w <= kWide; ++w)
                if (x * x + y * y <= w * w + 1) {
                    ring[w].push_back({x, y});
                    break;
                }
    struct At {
        float key, r;
        int x, y;
    };
    std::vector<At> v;
    const auto close = mean_of(lum, n, 1);
    const auto leafy = [&](int x, int y) { return x < 0 || y < 0 || x >= n || y >= n || g.cells[id(x, y)] >= Greenery::crown; };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            if (!leafy(x, y)) continue;
            int in = 0, whole = 0;
            float best = 0;
            for (int w = 1; w <= kWide; ++w) {
                for (const auto& [a, c] : ring[w]) ++whole, in += leafy(x + a, y + c);
                const float full = static_cast<float>(in) / static_cast<float>(whole);
                if (full < 0.8f) break;
                best = static_cast<float>(w) + (full - 0.8f) * 4.5f;
            }
            if (best < 1.6f) continue;
            const auto i = id(x, y);
            v.push_back({best + 1.5f * (std::clamp)(close[i] / (std::max)(mean[i], 8.f) - 1.f, -0.3f, 0.3f), best, x, y});
        }
    std::sort(v.begin(), v.end(), [](const At& a, const At& c) { return a.key != c.key ? a.key > c.key : a.y != c.y ? a.y < c.y : a.x < c.x; });
    std::vector<char> gone(all, 0); // the next stands no nearer than its crown allows
    for (const auto& a : v) {
        if (gone[id(a.x, a.y)]) continue;
        g.crowns.push_back({(a.x + 0.5) * side / n, (a.y + 0.5) * side / n, a.r, g.cells[id(a.x, a.y)] == Greenery::bare});
        const int w = static_cast<int>(std::ceil(a.r * 1.15f + 1));
        for (int y = -w; y <= w; ++y)
            for (int x = -w; x <= w; ++x)
                if (x * x + y * y <= w * w && a.x + x >= 0 && a.y + y >= 0 && a.x + x < n && a.y + y < n) gone[id(a.x + x, a.y + y)] = 1;
    }
    return g;
}

// How far apart two trees stand at the least, by the higher one's height.
inline double tree_room(double high) { return (std::clamp)(2.0 + 0.40 * high, 3.4, 9.0); }

// The trees in a square of heights (n x n, the first row the south, m of leaves over the ground, < 0: not known), `side`
// metres wide: the highest place first, the next no nearer than such a tree leaves room for. A crown reaches out to where
// the leaves round it are half as high as it is; among others that never comes, and it has the room it stands in.
inline std::vector<Crown> crowns_of_heights(const std::vector<float>& h, int n, double side, double least = 3.0) {
    std::vector<Crown> out;
    if (n < 8 || h.size() != static_cast<std::size_t>(n) * static_cast<std::size_t>(n) || side <= 0) return out;
    const double m = side / n; // a cell
    std::vector<float> a(h.size());
    for (std::size_t i = 0; i < h.size(); ++i) a[i] = (std::max)(0.f, h[i]);
    const auto soft = photo_detail::mean_of(a, n, 1);
    const auto id = [n](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); };
    const auto at = [&](double x, double y) { // cells; outside: nothing known
        const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
        return i < 0 || j < 0 || i >= n || j >= n ? -1.f : soft[id(i, j)];
    };
    struct At {
        float key;
        int x, y;
    };
    std::vector<At> v;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (const float s = soft[id(x, y)]; s >= least * 0.8 && a[id(x, y)] >= least) {
                // (whole metres: on a level roof of leaves they would stand in rows)
                const unsigned q = static_cast<unsigned>(x) * 73856093u ^ static_cast<unsigned>(y) * 19349663u;
                v.push_back({s + 0.0004f * static_cast<float>((q ^ (q >> 13)) % 1000u), x, y});
            }
    std::sort(v.begin(), v.end(), [](const At& p, const At& q) { return p.key != q.key ? p.key > q.key : p.y != q.y ? p.y < q.y : p.x < q.x; });
    std::vector<char> gone(h.size(), 0);
    for (const auto& p : v) {
        if (gone[id(p.x, p.y)]) continue;
        // its own height: the highest of the nine, which the mean lowers
        float high = 0;
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
                if (p.x + i >= 0 && p.y + j >= 0 && p.x + i < n && p.y + j < n) high = (std::max)(high, a[id(p.x + i, p.y + j)]);
        const double cx = p.x + 0.5, cy = p.y + 0.5, room = tree_room(high);
        bool skirt = false; // the lower leaves of one that is twice as high, not a tree
        double r = 0;
        for (double w = 1.0; w <= 6.5; w += 0.5) {
            double sum = 0;
            int k = 0;
            for (int i = 0; i < 12; ++i)
                if (const float q = at(cx + std::cos(i * 0.5235988) * w / m, cy + std::sin(i * 0.5235988) * w / m); q >= 0) sum += q, ++k, skirt |= w <= 3.0 && q > 2 * high;
            if (k == 0 || sum / k < high * 0.5) break;
            r = w;
        }
        const bool closed = r >= 6.5;
        r = closed ? room * 0.62 : (std::min)(r + 0.25, 6.0);
        if (!skirt) out.push_back({cx * m, cy * m, (std::clamp)(r, 1.2, 6.0), false, static_cast<double>(high)});
        const double keep = skirt ? 1.5 : (std::max)(room, closed ? 0.0 : r * 1.15);
        const int w = static_cast<int>(std::ceil(keep / m));
        for (int y = -w; y <= w; ++y)
            for (int x = -w; x <= w; ++x)
                if ((x * x + y * y) * m * m <= keep * keep && p.x + x >= 0 && p.y + y >= 0 && p.x + x < n && p.y + y < n) gone[id(p.x + x, p.y + y)] = 1;
    }
    return out;
}

// How many of a hundred trees are firs and pines where nobody says it, 0..85, by the latitude and the ground's height: the
// belt of them comes down from 2000 m at 38 degrees to the sea at 60; America's cold comes farther south. South of the
// equator the woods are of broad leaves up to the snow.
inline int firs_of_100(double lat, double lon, double high) {
    if (lat <= 0) return 0;
    if (lon < -50) lat += 8;
    return static_cast<int>((std::clamp)(85.0 + 0.09 * (high + 90.0 * (lat - 60.0)), 0.0, 85.0));
}

// How high a tree may grow beside or under a beam or a deck, m: `gap` from its trunk to the deck's edge (< 0: under it),
// `under` from the ground up to the deck's lower side, r its crown. 1e9: it does not reach it.
inline double under_deck(double gap, double under, double r) {
    return gap >= r * 0.9 + 0.8 ? 1e9 : (std::max)(0.0, under - 0.8);
}

// Is there a car at c (metres from the photo's south-west corner), standing along d? in: the unit vector towards the
// road's middle, lane: how far that way its nearest lane's middle is. 1 yes, 0 no, -1 it cannot be told (leaves or
// shade over it, the photo's edge).
inline int car_seen(const Image& im, double side, V2d c, V2d d, V2d in, double lane) {
    if (!im.ok()) return -1;
    const double q = im.w / side;
    const auto at = [&](V2d p, Rgb& o) {
        const int x = static_cast<int>(p.x * q), y = static_cast<int>(im.h - p.y * q);
        if (x < 1 || y < 1 || x >= im.w - 1 || y >= im.h - 1) return false;
        o = {};
        for (int a = 0; a < 2; ++a)
            for (int b = 0; b < 2; ++b) {
                const Rgb k = im.at(x + a, y + b);
                o.r += k.r * 0.25f, o.g += k.g * 0.25f, o.b += k.b * 0.25f;
            }
        return true;
    };
    const auto lum = [](const Rgb& k) { return (k.r + k.g + k.b) / 3.f; };
    // the road's own colour: the usual one of its lane, 24 m of it
    std::vector<Rgb> road;
    for (double s = -12; s <= 12; s += 0.8)
        for (const double o : {-0.5, 0.0, 0.5})
            if (Rgb k; at(c + in * (lane + o) + d * s, k)) road.push_back(k);
    if (road.size() < 60) return -1;
    std::sort(road.begin(), road.end(), [&](const Rgb& a, const Rgb& b) { return lum(a) < lum(b); });
    const Rgb ref = road[road.size() / 2];
    const float lr = lum(ref);
    if (lr < 32) return -1; // (all of it in the shade)
    int best = 0;
    bool told = false;
    for (const double off : {0.0, -0.7, 0.7, -1.4, -2.1}) { // (the photo lies a little off the map, mostly towards the kerb)
        int n = 0, other = 0, leaves = 0, dark = 0;
        double s1 = 0, s2 = 0, p1 = 0, p2 = 0;
        int rows = 0;
        for (double y = -2.4; y <= 2.41; y += 0.4) {
            double row = 0;
            for (double x = -0.8; x <= 0.81; x += 0.4) {
                Rgb k;
                if (!at(c + in * (off + x) + d * y, k)) return -1;
                const float l = lum(k), tone = std::fabs((k.r - ref.r) - (l - lr)) + std::fabs((k.b - ref.b) - (l - lr));
                ++n;
                s1 += l, s2 += static_cast<double>(l) * l, row += l / 5;
                leaves += (2 * k.g - k.r - k.b) > 0.10f * (k.r + k.g + k.b) && k.b < k.r * 1.1f && l > 25;
                dark += l < lr * 0.55f;
                other += std::fabs(l - lr) > (std::max)(16.f, lr * 0.24f) || tone > 26;
            }
            ++rows, p1 += row, p2 += row * row;
        }
        if (leaves * 3 > n) continue;
        const double sd = std::sqrt((std::max)(0.0, s2 / n - (s1 / n) * (s1 / n)));
        // along the street a kerb or a sidewalk is even, a car is not (bonnet, screens, roof, the gap behind it)
        const double along = std::sqrt((std::max)(0.0, p2 / rows - (p1 / rows) * (p1 / rows)));
        if (dark * 10 > n * 8 && sd < 9) continue; // (a building's shade)
        told = true;
        if (other * 100 > n * 42 && sd > 15 && along > 11) best = 1;
    }
    return told ? best : -1;
}

} // namespace omsi::routegen
