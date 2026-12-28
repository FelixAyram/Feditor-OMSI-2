#include "omsi/vehicle/wheel_detect.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace omsi::vehicle {
namespace {

struct Sample {
    float r = 0.f;     // from the axle
    float area = 0.f;
    float rubber = -1.f; // 0 disc .. 1 rubber by its picture, -1 unknown
};

bool has_word(const std::string& s, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (s.find(w) != std::string::npos) return true;
    return false;
}

// 1 rubber, 0 disc, -1 does not say ("Rad.bmp" holds both)
int by_name(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool tyre = has_word(s, {"reifen", "tire", "tyre", "gummi", "rubber", "pneu", "neum", "opona", "guma", "shina", "tread", "profil"});
    const bool disc = has_word(s, {"felge", "rim", "nabe", "radkappe", "hubcap", "llanta", "disco", "chrom", "alu", "bolt", "radmutter"});
    return tyre == disc ? -1 : tyre ? 1 : 0;
}

// how much a texel looks like rubber: dark and without colour
float rubber_look(const WheelTexture& t, float u, float v) {
    if (t.rgba.empty() || t.width == 0 || t.height == 0) return -1.f;
    u -= std::floor(u);
    v -= std::floor(v);
    const auto x = (std::min)(static_cast<std::uint32_t>(u * static_cast<float>(t.width)), t.width - 1);
    const auto y = (std::min)(static_cast<std::uint32_t>(v * static_cast<float>(t.height)), t.height - 1);
    const std::size_t at = (static_cast<std::size_t>(y) * t.width + x) * 4u;
    if (at + 3 >= t.rgba.size()) return -1.f;
    const float r = t.rgba[at] / 255.f, g = t.rgba[at + 1] / 255.f, b = t.rgba[at + 2] / 255.f;
    const float lum = 0.3f * r + 0.59f * g + 0.11f * b;
    const float sat = (std::max)({r, g, b}) - (std::min)({r, g, b});
    return std::clamp((0.42f - lum) / 0.22f, 0.f, 1.f) * std::clamp((0.35f - sat) / 0.2f, 0.f, 1.f);
}

// circle through points in the least squares sense (Kasa); false when they do not span one
bool fit_circle(const std::vector<std::array<float, 2>>& p, float& cx, float& cy, float& r) {
    if (p.size() < 6) return false;
    double mx = 0, my = 0;
    for (const auto& q : p) mx += q[0], my += q[1];
    mx /= static_cast<double>(p.size());
    my /= static_cast<double>(p.size());
    double suu = 0, svv = 0, suv = 0, su = 0, sv = 0, szz = 0;
    for (const auto& q : p) {
        const double u = q[0] - mx, v = q[1] - my, z = u * u + v * v;
        suu += u * u, svv += v * v, suv += u * v, su += u * z, sv += v * z, szz += z;
    }
    const double det = suu * svv - suv * suv;
    if (std::fabs(det) < 1e-9) return false;
    const double a = 0.5 * (su * svv - sv * suv) / det, b = 0.5 * (sv * suu - su * suv) / det;
    cx = static_cast<float>(mx + a);
    cy = static_cast<float>(my + b);
    r = static_cast<float>(std::sqrt(a * a + b * b + szz / static_cast<double>(p.size())));
    return std::isfinite(cx) && std::isfinite(cy) && std::isfinite(r);
}

} // namespace

WheelShape detect_wheel(const std::vector<WheelMeshPart>& parts, const std::vector<WheelTexture>& textures, float usual_rim) {
    WheelShape out;
    // the middle: of the box round everything, then of the circle the outermost points lie on
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    std::size_t nv = 0;
    for (const auto& p : parts)
        for (std::size_t i = 0; i + 2 < p.pos.size(); i += 3, ++nv)
            for (int k = 0; k < 3; ++k) {
                lo[k] = (std::min)(lo[k], p.pos[i + k]);
                hi[k] = (std::max)(hi[k], p.pos[i + k]);
            }
    if (nv < 12) return out;
    float cy = 0.5f * (lo[1] + hi[1]), cz = 0.5f * (lo[2] + hi[2]), radius = 0.f;
    for (int pass = 0; pass < 3; ++pass) {
        radius = 0.f;
        for (const auto& p : parts)
            for (std::size_t i = 0; i + 2 < p.pos.size(); i += 3) radius = (std::max)(radius, std::hypot(p.pos[i + 1] - cy, p.pos[i + 2] - cz));
        std::vector<std::array<float, 2>> ring;
        for (const auto& p : parts)
            for (std::size_t i = 0; i + 2 < p.pos.size(); i += 3)
                if (std::hypot(p.pos[i + 1] - cy, p.pos[i + 2] - cz) > 0.95f * radius) ring.push_back({p.pos[i + 1], p.pos[i + 2]});
        float fx = 0.f, fy = 0.f, fr = 0.f;
        if (!fit_circle(ring, fx, fy, fr) || std::hypot(fx - cy, fy - cz) > 0.1f * radius) break; // (a piece of a ring: the box's middle)
        cy = fx;
        cz = fy;
    }
    if (radius < 0.15f || radius > 1.5f) return out;

    // the mesh's own axis: the thinnest direction of the outer ring
    {
        double m[3]{}, c[3][3]{};
        double n = 0;
        const auto each = [&](auto&& f) {
            for (const auto& p : parts)
                for (std::size_t i = 0; i + 2 < p.pos.size(); i += 3)
                    if (std::hypot(p.pos[i + 1] - cy, p.pos[i + 2] - cz) > 0.8f * radius) f(&p.pos[i]);
        };
        each([&](const float* q) {
            for (int k = 0; k < 3; ++k) m[k] += q[k];
            n += 1;
        });
        if (n > 8) {
            for (double& k : m) k /= n;
            each([&](const float* q) {
                for (int a = 0; a < 3; ++a)
                    for (int b = 0; b < 3; ++b) c[a][b] += (q[a] - m[a]) * (q[b] - m[b]) / n;
            });
            for (int k = 0; k < 3; ++k) c[k][k] += 1e-7;
            // (inverse iteration from the axle)
            double x[3] = {1, 0, 0};
            const double det = c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1]) - c[0][1] * (c[1][0] * c[2][2] - c[1][2] * c[2][0]) +
                               c[0][2] * (c[1][0] * c[2][1] - c[1][1] * c[2][0]);
            if (std::fabs(det) > 1e-18) {
                double inv[3][3];
                for (int a = 0; a < 3; ++a)
                    for (int b = 0; b < 3; ++b) {
                        const int a1 = (b + 1) % 3, a2 = (b + 2) % 3, b1 = (a + 1) % 3, b2 = (a + 2) % 3;
                        inv[a][b] = (c[a1][b1] * c[a2][b2] - c[a1][b2] * c[a2][b1]) / det;
                    }
                for (int it = 0; it < 12; ++it) {
                    double y[3]{};
                    for (int a = 0; a < 3; ++a)
                        for (int b = 0; b < 3; ++b) y[a] += inv[a][b] * x[b];
                    const double l = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
                    if (l < 1e-12) break;
                    for (int a = 0; a < 3; ++a) x[a] = y[a] / l;
                }
                out.tilt_deg = static_cast<float>(std::acos((std::min)(1.0, std::fabs(x[0]))) * 57.29577951);
            }
        }
    }

    // the faces looked at in points: how far from the axle, how much they look like rubber
    std::vector<int> name(textures.size());
    for (std::size_t i = 0; i < textures.size(); ++i) name[i] = by_name(textures[i].name);
    std::vector<Sample> samples;
    std::vector<std::vector<float>> look(parts.size()); // per face: the mean of its points, -1 unknown
    for (std::size_t pi = 0; pi < parts.size(); ++pi) {
        const auto& p = parts[pi];
        const std::size_t nf = p.tri.size() / 3;
        look[pi].assign(nf, -1.f);
        for (std::size_t f = 0; f < nf; ++f) {
            const std::uint32_t v[3] = {p.tri[f * 3], p.tri[f * 3 + 1], p.tri[f * 3 + 2]};
            if (static_cast<std::size_t>((std::max)({v[0], v[1], v[2]})) * 3 + 2 >= p.pos.size()) continue;
            const float* a = &p.pos[v[0] * 3u];
            const float* b = &p.pos[v[1] * 3u];
            const float* c = &p.pos[v[2] * 3u];
            const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
            const float area = 0.5f * std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (area < 1e-9f) continue;
            const int ti = f < p.tex.size() && p.tex[f] >= 0 && p.tex[f] < static_cast<int>(textures.size()) ? p.tex[f] : -1;
            constexpr int kN = 5;
            float sum = 0.f;
            int got = 0;
            for (int i = 0; i < kN; ++i)
                for (int j = 0; i + j < kN; ++j) {
                    const float w1 = (static_cast<float>(i) + 0.33f) / kN, w2 = (static_cast<float>(j) + 0.33f) / kN, w0 = 1.f - w1 - w2;
                    Sample s;
                    s.r = std::hypot(w0 * a[1] + w1 * b[1] + w2 * c[1] - cy, w0 * a[2] + w1 * b[2] + w2 * c[2] - cz);
                    s.area = area / 15.f;
                    if (ti >= 0) {
                        if (name[static_cast<std::size_t>(ti)] >= 0) s.rubber = static_cast<float>(name[static_cast<std::size_t>(ti)]);
                        else if (static_cast<std::size_t>((std::max)({v[0], v[1], v[2]})) * 2 + 1 < p.uv.size())
                            s.rubber = rubber_look(textures[static_cast<std::size_t>(ti)], w0 * p.uv[v[0] * 2u] + w1 * p.uv[v[1] * 2u] + w2 * p.uv[v[2] * 2u],
                                                   w0 * p.uv[v[0] * 2u + 1] + w1 * p.uv[v[1] * 2u + 1] + w2 * p.uv[v[2] * 2u + 1]);
                    }
                    if (s.rubber >= 0.f) sum += s.rubber, ++got;
                    samples.push_back(s);
                }
            if (got > 0) look[pi][f] = sum / static_cast<float>(got);
        }
    }

    // along the radius: rubber outside, disc inside - the radius that parts them best
    const float usual = usual_rim > 0.05f && usual_rim < 0.93f * radius ? usual_rim : 0.61f * radius;
    out.rim = usual;
    {
        constexpr int kBins = 60;
        float look_sum[kBins]{}, area_sum[kBins]{};
        for (const auto& s : samples) {
            if (s.rubber < 0.f) continue;
            const int b = std::clamp(static_cast<int>(s.r / radius * kBins), 0, kBins - 1);
            look_sum[b] += s.rubber * s.area;
            area_sum[b] += s.area;
        }
        float best = 0.f;
        for (int b = kBins * 45 / 100; b <= kBins * 92 / 100; ++b) {
            // (a hand's breadth either side: a dark hub far inside says nothing about the edge)
            float in = 0.f, in_a = 0.f, on = 0.f, on_a = 0.f;
            for (int k = (std::max)(0, b - kBins / 5); k < b; ++k) in += look_sum[k], in_a += area_sum[k];
            for (int k = b; k < (std::min)(kBins, b + kBins / 5); ++k) on += look_sum[k], on_a += area_sum[k];
            if (in_a < 1e-6f || on_a < 1e-6f) continue;
            // (near the usual place a little sooner: 22.5" discs are what buses have)
            const float at = static_cast<float>(b) / kBins * radius;
            const float d = on / on_a - in / in_a, score = d * (1.f - 0.6f * std::fabs(at - usual) / radius);
            if (score > best) {
                best = score;
                if (d > 0.12f) {
                    out.rim = at;
                    out.rim_sure = std::clamp(d * 1.5f, 0.f, 1.f);
                }
            }
        }
    }
    out.rubber.resize(parts.size());
    for (std::size_t pi = 0; pi < parts.size(); ++pi) {
        const auto& p = parts[pi];
        const std::size_t nf = p.tri.size() / 3;
        out.rubber[pi].assign(nf, 0);
        for (std::size_t f = 0; f < nf; ++f) {
            const std::uint32_t v[3] = {p.tri[f * 3], p.tri[f * 3 + 1], p.tri[f * 3 + 2]};
            if (static_cast<std::size_t>((std::max)({v[0], v[1], v[2]})) * 3 + 2 >= p.pos.size()) continue;
            float r = 0.f;
            for (const auto k : v) r += std::hypot(p.pos[k * 3u + 1] - cy, p.pos[k * 3u + 2] - cz) / 3.f;
            const float d = r - out.rim;
            // (at the edge the picture decides)
            out.rubber[pi][f] = std::fabs(d) < 0.04f * radius && look[pi][f] >= 0.f ? look[pi][f] > 0.5f : d > 0.f;
        }
    }

    // across: what the outermost faces cover; a gap in the middle is a twin's
    float a0 = 1e9f, a1 = -1e9f;
    std::vector<std::array<float, 2>> spans;
    for (const auto& p : parts)
        for (std::size_t f = 0; f + 2 < p.tri.size(); f += 3) {
            float x0 = 1e9f, x1 = -1e9f;
            bool outer = true;
            for (int k = 0; k < 3 && outer; ++k) {
                const std::size_t v = p.tri[f + static_cast<std::size_t>(k)];
                if (v * 3 + 2 >= p.pos.size()) outer = false;
                else {
                    outer = std::hypot(p.pos[v * 3 + 1] - cy, p.pos[v * 3 + 2] - cz) > 0.9f * radius;
                    x0 = (std::min)(x0, p.pos[v * 3]);
                    x1 = (std::max)(x1, p.pos[v * 3]);
                }
            }
            if (!outer) continue;
            a0 = (std::min)(a0, x0);
            a1 = (std::max)(a1, x1);
            spans.push_back({x0, x1});
        }
    // (a mesh with the wheels of both sides in it: only the one here, by the hub)
    std::sort(spans.begin(), spans.end());
    if (a1 - a0 > 1.f) {
        float b0 = 0.f, b1 = 0.f, off = 1e9f;
        for (std::size_t i = 0; i < spans.size();) {
            float c0 = spans[i][0], c1 = spans[i][1];
            for (++i; i < spans.size() && spans[i][0] < c1 + 0.5f; ++i) c1 = (std::max)(c1, spans[i][1]);
            const float d = c0 > 0.f ? c0 : c1 < 0.f ? -c1 : 0.f;
            if (d < off) off = d, b0 = c0, b1 = c1;
        }
        a0 = b0;
        a1 = b1;
        std::erase_if(spans, [&](const auto& s) { return s[0] < a0 || s[1] > a1; });
    }
    if (a1 - a0 < 0.05f) { // (no tread drawn: the whole wheel's width)
        a0 = lo[0];
        a1 = hi[0];
    }
    const float all = a1 - a0;
    float reach = a0, gap = 0.f;
    for (const auto& s : spans) {
        const float d = s[0] - reach;
        if (d > gap && reach > a0 + 0.25f * all && s[0] < a1 - 0.25f * all) gap = d;
        reach = (std::max)(reach, s[1]);
    }
    const bool twin = (gap > 0.012f && all > 0.36f) || all > 0.47f;
    out.gap = !twin ? -1.f : gap > 0.012f ? gap : 0.03f;
    out.width = std::clamp(twin ? 0.5f * (all - out.gap) : all, 0.08f, 0.7f);
    out.centre[0] = 0.5f * (a0 + a1);
    out.centre[1] = cy;
    out.centre[2] = cz;
    out.radius = radius;
    out.rim = std::clamp(out.rim, 0.05f, radius - 0.03f);
    out.ok = true;
    return out;
}

} // namespace omsi::vehicle
