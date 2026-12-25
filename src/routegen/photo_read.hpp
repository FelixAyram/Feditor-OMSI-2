#pragma once
// What an aerial photo tells: where the trees stand, whether a car is parked at a place.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

struct Crown {
    double x = 0, y = 0; // metres from the photo's south-west corner
    double r = 0;        // its radius
};

// im: a square photo, `side` metres wide, north up. Crowns are the dark or rough green: a lawn is light and even.
inline std::vector<Crown> find_crowns(const Image& im, double side) {
    std::vector<Crown> out;
    const int n = static_cast<int>(side);
    if (!im.ok() || n < 20) return out;
    const auto id = [n](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); };
    std::vector<float> lum(static_cast<std::size_t>(n) * n), rough(lum.size());
    std::vector<char> leaf(lum.size(), 0);
    std::vector<Rgb> seen(lum.size());
    const double q = im.w / side;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const int x0 = static_cast<int>(x * q), y0 = static_cast<int>(im.h - (y + 1) * q), k = (std::max)(1, static_cast<int>(q + 0.5));
            Rgb c;
            float hi = 0, lo = 255;
            for (int b = 0; b < k; ++b)
                for (int a = 0; a < k; ++a) {
                    const Rgb p = im.at(x0 + a, y0 + b);
                    c.r += p.r, c.g += p.g, c.b += p.b;
                    hi = (std::max)(hi, p.g), lo = (std::min)(lo, p.g);
                }
            const float m = 1.f / static_cast<float>(k * k);
            c.r *= m, c.g *= m, c.b *= m;
            lum[id(x, y)] = c.g;
            rough[id(x, y)] = hi - lo;
            seen[id(x, y)] = c;
        }
    // the camera's own cast: what the grey things (streets, roofs) have too much of
    float kr = 1, kb = 1;
    {
        std::vector<float> a, b;
        for (std::size_t i = 0; i < seen.size(); i += 3) {
            const Rgb& c = seen[i];
            const float l = (c.r + c.g + c.b) / 3.f;
            if (l < 45 || l > 170 || (std::max)({c.r, c.g, c.b}) - (std::min)({c.r, c.g, c.b}) > l * 0.2f) continue;
            a.push_back(c.g / (std::max)(1.f, c.r)), b.push_back(c.g / (std::max)(1.f, c.b));
        }
        if (a.size() > 500) {
            const auto mid = [](std::vector<float>& q) {
                std::nth_element(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() / 2), q.end());
                return (std::clamp)(q[q.size() / 2], 0.85f, 1.18f);
            };
            kr = mid(a), kb = mid(b);
        }
    }
    for (std::size_t i = 0; i < seen.size(); ++i) {
        const Rgb c{seen[i].r * kr, seen[i].g, seen[i].b * kb};
        const float s = c.r + c.g + c.b;
        // (a green roof or awning is bluer than leaves, the shade of a building has next to no colour)
        leaf[i] = s > 75 && s < 420 && (2 * c.g - c.r - c.b) > 0.10f * s && c.g > c.r * 0.97f && c.b < c.r * 1.12f;
    }
    // unevenness over 5 m, by sums over the picture
    const auto summed = [&](const auto& f) {
        std::vector<double> s(static_cast<std::size_t>(n + 1) * static_cast<std::size_t>(n + 1), 0.0);
        for (int y = 0; y < n; ++y) {
            double row = 0;
            for (int x = 0; x < n; ++x) {
                row += f(id(x, y));
                s[static_cast<std::size_t>(y + 1) * (n + 1) + x + 1] = s[static_cast<std::size_t>(y) * (n + 1) + x + 1] + row;
            }
        }
        return s;
    };
    const auto over = [&](const std::vector<double>& s, int x, int y, int r, double& cnt) {
        const int x0 = (std::max)(0, x - r), y0 = (std::max)(0, y - r), x1 = (std::min)(n, x + r + 1), y1 = (std::min)(n, y + r + 1);
        cnt = static_cast<double>(x1 - x0) * (y1 - y0);
        const auto at = [&](int a, int b) { return s[static_cast<std::size_t>(b) * (n + 1) + a]; };
        return at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0);
    };
    const auto s1 = summed([&](std::size_t i) { return static_cast<double>(lum[i]); });
    const auto s2 = summed([&](std::size_t i) { return static_cast<double>(lum[i]) * lum[i]; });
    const auto s3 = summed([&](std::size_t i) { return static_cast<double>(rough[i]); });
    std::vector<char> crown(lum.size(), 0);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            if (!leaf[id(x, y)]) continue;
            double c = 0;
            const double mean = over(s1, x, y, 2, c) / c, var = (std::max)(0.0, over(s2, x, y, 2, c) / c - mean * mean), fine = over(s3, x, y, 2, c) / c;
            const double uneven = std::sqrt(var) + fine * 0.6, l = lum[id(x, y)];
            crown[id(x, y)] = l < 62 || (l < 105 && uneven > 7) || uneven > 14;
        }
    // how wide a disc of crown fits round each place
    const auto sc = summed([&](std::size_t i) { return static_cast<double>(crown[i]); });
    struct At {
        float r, dark;
        int x, y;
    };
    std::vector<At> v;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            if (!crown[id(x, y)]) continue;
            double c = 0;
            if (over(sc, x, y, 1, c) < c * 0.75) continue;
            float best = 0;
            double full = 0;
            for (int r = 2; r <= 8; ++r) {
                int in = 0, all = 0;
                for (int b = -r; b <= r; ++b)
                    for (int a = -r; a <= r; ++a) {
                        if (a * a + b * b > r * r + 1 || x + a < 0 || y + b < 0 || x + a >= n || y + b >= n) continue;
                        ++all;
                        in += crown[id(x + a, y + b)];
                    }
                full = static_cast<double>(in) / all;
                if (full < 0.80) break;
                best = static_cast<float>(r) + static_cast<float>(full - 0.8) * 4.f;
            }
            if (best > 0) v.push_back({best, static_cast<float>(over(s1, x, y, 2, c) / c), x, y});
        }
    std::sort(v.begin(), v.end(), [](const At& a, const At& b) {
        return a.r != b.r ? a.r > b.r : a.dark != b.dark ? a.dark < b.dark : a.y != b.y ? a.y < b.y : a.x < b.x;
    });
    // A crown throws a shadow, all of them the same way: dark, without colour, just past its edge. The way most of them
    // have it is found first; then what is green, light and has none is a patch of the lawn, not a tree.
    std::vector<float> l2(lum);
    float usual = 0;
    if (!l2.empty()) std::nth_element(l2.begin(), l2.begin() + static_cast<std::ptrdiff_t>(l2.size() / 2), l2.end()), usual = l2[l2.size() / 2];
    constexpr double kWays[8][2] = {{1, 0}, {0.707, 0.707}, {0, 1}, {-0.707, 0.707}, {-1, 0}, {-0.707, -0.707}, {0, -1}, {0.707, -0.707}};
    const auto shade = [&](const At& a, int w) { // 0..1, how much of the places past its edge that way is shade
        int in = 0, all = 0;
        for (double d = a.r + 0.5; d <= a.r + 3.0; d += 1)
            for (const double s : {-1.5, 0.0, 1.5}) {
                const int x = a.x + static_cast<int>(std::lround(kWays[w][0] * d - kWays[w][1] * s)), y = a.y + static_cast<int>(std::lround(kWays[w][1] * d + kWays[w][0] * s));
                if (x < 0 || y < 0 || x >= n || y >= n) continue;
                ++all, in += lum[id(x, y)] < usual * 0.62f;
            }
        return all ? static_cast<double>(in) / all : 0.0;
    };
    double sum[8] = {}, most = 0, whole = 0;
    int way = 0;
    std::size_t asked = 0;
    for (std::size_t i = 0; i < v.size(); i += 7) {
        if (v[i].r < 2 || v[i].r > 5) continue;
        ++asked;
        for (int w = 0; w < 8; ++w) sum[w] += shade(v[i], w);
    }
    for (int w = 0; w < 8; ++w) {
        whole += sum[w] / 8;
        if (sum[w] > most) most = sum[w], way = w;
    }
    if (asked > 40 && most > whole * 1.35 && most > 0.12 * static_cast<double>(asked))
        std::erase_if(v, [&](const At& a) { return a.dark > usual * 0.78f && a.dark > 78 && shade(a, way) < 0.12 && shade(a, (way + 1) % 8) < 0.12 && shade(a, (way + 7) % 8) < 0.12; });
    // the widest first; the next stands no nearer than their crowns allow
    std::vector<char> gone(lum.size(), 0);
    for (const auto& a : v) {
        if (gone[id(a.x, a.y)]) continue;
        const double r = (std::min)(8.0, static_cast<double>(a.r));
        out.push_back({(a.x + 0.5) * side / n, (a.y + 0.5) * side / n, r});
        const int k = static_cast<int>(std::ceil(r * 1.45 + 1));
        for (int b = -k; b <= k; ++b)
            for (int c = -k; c <= k; ++c)
                if (b * b + c * c <= k * k && a.x + c >= 0 && a.y + b >= 0 && a.x + c < n && a.y + b < n) gone[id(a.x + c, a.y + b)] = 1;
    }
    return out;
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
