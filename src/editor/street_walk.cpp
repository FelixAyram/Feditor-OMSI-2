// A way over the street from one sidewalk to another, laid on whatever is there (omsi/street_tools.hpp).
#include "omsi/street_tools.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "editor/street_paint.hpp"
#include "ui/i18n.hpp"
#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"
#include "routegen/signs.hpp"

namespace omsi::street {
namespace {
using P3 = std::array<float, 3>;

struct Mesh {
    o3d::WritableMesh m;
    Mesh() { m.z_up = true; }
    int mat(const std::string& tex) {
        for (std::size_t i = 0; i < m.materials.size(); ++i)
            if (m.materials[i].texture == tex) return static_cast<int>(i);
        o3d::Material t{};
        for (float& d : t.fixed.diffuse) d = 1.f;
        t.fixed.power = 5.f;
        t.texture = tex;
        m.materials.push_back(t);
        return static_cast<int>(m.materials.size()) - 1;
    }
    // seen from where `see` points; u, v per metre of the map: per
    void quad(std::array<P3, 4> p, P3 see, int material, float per, const std::array<std::array<float, 2>, 4>* uv = nullptr) {
        P3 n{};
        for (std::size_t i = 0; i < 4; ++i) {
            const auto &a = p[i], &b = p[(i + 1) % 4];
            n[0] += (a[1] - b[1]) * (a[2] + b[2]), n[1] += (a[2] - b[2]) * (a[0] + b[0]), n[2] += (a[0] - b[0]) * (a[1] + b[1]);
        }
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-6f) return;
        const bool turn = n[0] * see[0] + n[1] * see[1] + n[2] * see[2] < 0.f;
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        for (std::size_t i = 0; i < 4; ++i) {
            const std::size_t k = turn ? 3 - i : i;
            o3d::Vertex v{};
            for (std::size_t j = 0; j < 3; ++j) v.position[j] = p[k][j], v.normal[j] = (turn ? -1.f : 1.f) * n[j] / l;
            v.uv[0] = uv ? (*uv)[k][0] : p[k][0] * per, v.uv[1] = uv ? (*uv)[k][1] : (p[k][1] + p[k][2]) * per;
            m.vertices.push_back(v);
        }
        const auto id = static_cast<std::uint16_t>(material);
        m.triangles.push_back({at, at + 1, at + 2, id});
        m.triangles.push_back({at, at + 2, at + 3, id});
    }
};

struct Row { // across the way, one line from sidewalk to sidewalk
    float u = 0, f = 1; // f: how far the kerb comes down here
    bool a = false, b = false;
    float ka = 0, kb = 0;             // where the kerbs are
    float ha = 0, hb = 0, ra = 0, rb = 0; // sidewalk and street there
};

std::string bring(const fs::path& tex, const fs::path& dir) { // "" when there is none
    std::error_code ec;
    if (tex.empty() || !fs::is_regular_file(tex, ec)) return {};
    const auto to = dir / tex.filename();
    if (!fs::exists(to, ec)) fs::copy_file(tex, to, ec);
    if (ec) return {};
    const auto u = tex.filename().u8string();
    for (const auto c : u)
        if (static_cast<unsigned char>(c) > 126) return {};
    return {u.begin(), u.end()};
}
} // namespace

WalkFiles make_walk(const WalkOver& w, const std::function<float(float, float)>& height, const fs::path& dir, const std::string& stem, std::string& err) {
    WalkFiles out;
    const float L = std::hypot(w.bx - w.ax, w.by - w.ay);
    if (L < 2.f || L > 80.f) {
        err = ui::i18n::tr_lit("De vereda a vereda tiene que haber entre 2 y 80 metros.");
        return out;
    }
    const float dx = (w.bx - w.ax) / L, dy = (w.by - w.ay) / L, half = w.wide * 0.5f, flare = 0.8f, ramp = 1.2f;
    const float cx = (w.ax + w.bx) * 0.5f, cy = (w.ay + w.by) * 0.5f;
    const auto H = [&](float t, float u) { return height(w.ax + dx * t + dy * u, w.ay + dy * t - dx * u); };
    // the kerbs, line by line: the last step down of 5 cm or more from each end, before it goes up again
    std::vector<Row> rows;
    const float out_u = half + (w.kind == 1 ? ramp : w.drop ? flare : 0.f);
    std::vector<float> us;
    const int k = (std::max)(2, static_cast<int>(std::ceil(w.wide / 0.5f)));
    for (int i = 0; i <= k; ++i) us.push_back(-half + w.wide * static_cast<float>(i) / static_cast<float>(k));
    if (out_u > half)
        for (const float q : {(half + out_u) * 0.5f, out_u}) us.insert(us.begin(), -q), us.push_back(q);
    const bool across_it = w.kind >= 4; // drawn over the street, no way for people
    if (across_it) {
        us.clear();
        const int m = w.kind == 7 ? 4 : 12;
        for (int i = 0; i <= m; ++i) us.push_back(-half + w.wide * static_cast<float>(i) / static_cast<float>(m));
    }
    for (const float u : us) {
        Row r;
        r.u = u;
        r.f = (std::clamp)((half + flare - std::fabs(u)) / flare, 0.f, 1.f);
        for (const bool end : {false, true}) {
            const auto at = [&](float q) { return H(end ? L - q : q, u); };
            float since = 0.f; // where it last went down
            const float step = 0.15f, reach = (std::min)(8.f, L * 0.5f);
            float was = at(0.f);
            for (float q = step; q <= reach; q += step) {
                const float z = at(q);
                if (was - z > 0.05f && was - z < 0.5f) {
                    float lo = q - step, hi = q;
                    for (int n = 0; n < 5; ++n) {
                        const float mid = (lo + hi) * 0.5f;
                        (at(mid) > (was + z) * 0.5f ? lo : hi) = mid;
                    }
                    if (end) r.b = true, r.kb = L - hi, r.hb = was, r.rb = z;
                    else r.a = true, r.ka = hi, r.ha = was, r.ra = z;
                    since = q;
                } else if (z - was > 0.05f && (end ? r.b : r.a)) {
                    if (q - since > 2.f) break;  // (up again after a lane: an island, the last step down was the kerb)
                    (end ? r.b : r.a) = false;   // (a gutter, or the grass before the sidewalk)
                }
                was = z;
            }
        }
        rows.push_back(r);
    }
    // a line that found none, or one far from its neighbours' (a post, a car standing there): as they have it
    for (const bool end : {false, true}) {
        std::vector<float> v;
        for (const auto& r : rows)
            if (end ? r.b : r.a) v.push_back(end ? r.kb : r.ka);
        if (v.size() * 2 < rows.size()) {
            for (auto& r : rows) (end ? r.b : r.a) = false, (end ? r.kb : r.ka) = end ? L : 0.f;
            continue;
        }
        ++out.kerbs;
        const auto good = rows;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (end ? rows[i].b : rows[i].a) continue;
            std::size_t best = i;
            for (std::size_t j = 0; j < good.size(); ++j)
                if ((end ? good[j].b : good[j].a) && (best == i || std::fabs(good[j].u - rows[i].u) < std::fabs(good[best].u - rows[i].u))) best = j;
            const auto& g = good[best];
            if (end) rows[i].b = true, rows[i].kb = g.kb, rows[i].hb = g.hb, rows[i].rb = g.rb;
            else rows[i].a = true, rows[i].ka = g.ka, rows[i].ha = g.ha, rows[i].ra = g.ra;
        }
    }
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    const auto tex = dir / "texture";
    const int tone = (std::clamp)(w.blisters - 1, 0, 2);
    if (!write_paint(tex) || (w.blisters > 0 && !across_it && !routegen::write_blisters(tex, tone))) {
        err = ui::i18n::tr_lit("no se pudo escribir sco");
        return out;
    }
    std::string road = bring(w.road_tex, tex), walk = bring(w.walk_tex, tex);
    // (the drawn sheets of a made street, with its lines or a hundred things on it, are no ground by themselves)
    const auto sheet = [](const std::string& f) { return f.starts_with("f4") || f.starts_with("calle_"); };
    if (road.empty() || sheet(road)) road = kPaint[paint_asphalt].name;
    if (walk.empty() || sheet(walk)) walk = kPaint[paint_slab].name;
    const std::string dots = "f4_tactil_" + std::to_string(tone) + ".bmp";
    out.x = cx, out.y = cy, out.z = (std::min)(H(0.f, 0.f), H(L, 0.f)) - 0.1f;
    const auto P = [&](float t, float u, float z) { return P3{w.ax + dx * t + dy * u - cx, w.ay + dy * t - dx * u - cy, z - out.z}; };
    const P3 up{0, 0, 1};
    const bool table = w.kind == 1 && out.kerbs == 2;
    // what the paint lies on
    const auto top = [&](float t, const Row& r) {
        const float z = H(t, r.u);
        if (!table) return z;
        const float q = (std::clamp)((t - r.ka) / (std::max)(0.1f, r.kb - r.ka), 0.f, 1.f);
        const float f = (std::clamp)((half + ramp - std::fabs(r.u)) / ramp, 0.f, 1.f);
        return (std::max)(z + 0.015f * f, z + f * (r.ha + (r.hb - r.ha) * q - z));
    };
    Mesh pan, lid, slab, paint;
    const int stone = w.drop && !table && !across_it ? pan.mat(kPaint[paint_concrete].name) : 0;
    for (const bool end : {false, true}) {
        if (across_it || !(end ? rows.front().b : rows.front().a)) continue;
        const float s = end ? 1.f : -1.f; // from the kerb into the sidewalk
        const auto kerb = [&](const Row& r) { return end ? r.kb : r.ka; };
        const auto high = [&](const Row& r, float q) { return q < 0.02f ? (end ? r.hb : r.ha) : H(kerb(r) + s * q, r.u); };
        const float deep = (std::max)(0.6f, w.deep);
        const auto low = [&](const Row& r, float q) {
            const float h = high(r, q), foot = (end ? r.rb : r.ra) + 0.02f;
            return (std::min)(h, h + r.f * (foot + (high(r, deep) - foot) * q / deep - h));
        };
        const bool cut = w.drop && !table;
        const P3 to_road{-s * dx, -s * dy, 0.f};
        std::vector<float> qs{0.f, 0.15f};
        for (int i = 1; i <= 4; ++i) qs.push_back(0.15f + (deep - 0.15f) * static_cast<float>(i) / 4.f);
        for (std::size_t i = 0; cut && i + 1 < rows.size(); ++i) {
            const Row &a = rows[i], &b = rows[i + 1];
            const auto at = [&](const Row& r, float q, float z) { return P(kerb(r) + s * q, r.u, z); };
            for (std::size_t j = 0; j + 1 < qs.size(); ++j) {
                const float q0 = qs[j], q1 = qs[j + 1];
                pan.quad({at(a, q0, low(a, q0)), at(b, q0, low(b, q0)), at(b, q1, low(b, q1)), at(a, q1, low(a, q1))}, up, j == 0 ? stone : pan.mat(walk), 0.5f);
                lid.quad({at(a, q0, high(a, q0) + 0.01f), at(b, q0, high(b, q0) + 0.01f), at(b, q1, high(b, q1) + 0.01f), at(a, q1, high(a, q1) + 0.01f)}, up, lid.mat("f4c_nada.tga"), 1.f);
            }
            const float fa = end ? a.rb : a.ra, fb = end ? b.rb : b.ra;
            pan.quad({at(a, 0.f, fa - 0.03f), at(b, 0.f, fb - 0.03f), at(b, 0.f, low(b, 0.f)), at(a, 0.f, low(a, 0.f))}, to_road, stone, 0.5f);
            // (the lid comes down before the old kerb's face, 2 cm off it)
            lid.quad({at(a, -0.02f, fa + 0.012f), at(b, -0.02f, fb + 0.012f), at(b, -0.02f, high(b, 0.f) + 0.01f), at(a, -0.02f, high(a, 0.f) + 0.01f)}, to_road, lid.mat("f4c_nada.tga"), 1.f);
            lid.quad({at(a, -0.02f, high(a, 0.f) + 0.01f), at(b, -0.02f, high(b, 0.f) + 0.01f), at(b, 0.f, high(b, 0.f) + 0.01f), at(a, 0.f, high(a, 0.f) + 0.01f)}, up, lid.mat("f4c_nada.tga"), 1.f);
            // the street before it once more, a little lower: who looks from the sidewalk sees it through the lid's edge
            const float qr[4] = {0.f, -0.6f, -1.3f, -2.2f};
            for (int j = 0; j < 3; ++j) {
                const auto z = [&](const Row& r, float q) { return (q > -0.02f ? (end ? r.rb : r.ra) : H(kerb(r) + s * q, r.u)) - 0.015f; };
                pan.quad({at(a, qr[j], z(a, qr[j])), at(b, qr[j], z(b, qr[j])), at(b, qr[j + 1], z(b, qr[j + 1])), at(a, qr[j + 1], z(a, qr[j + 1]))}, up, pan.mat(road), 0.25f);
            }
        }
        if (w.blisters > 0) {
            Mesh& on = cut ? pan : paint;
            const int m = on.mat(dots);
            const float q0 = 0.2f, q1 = (std::max)(0.5f, (std::min)(1.f, deep - 0.15f));
            for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
                const Row &a = rows[i], &b = rows[i + 1];
                if (std::fabs(a.u) > half + 0.01f || std::fabs(b.u) > half + 0.01f) continue;
                const auto z = [&](const Row& r, float q) { return cut ? low(r, q) + 0.008f : high(r, q) + 0.014f; };
                for (int j = 0; j < 2; ++j) {
                    const float g0 = q0 + (q1 - q0) * 0.5f * static_cast<float>(j), g1 = q0 + (q1 - q0) * 0.5f * static_cast<float>(j + 1);
                    const std::array<std::array<float, 2>, 4> uv{{{a.u / 0.4f, g0 / 0.4f}, {b.u / 0.4f, g0 / 0.4f}, {b.u / 0.4f, g1 / 0.4f}, {a.u / 0.4f, g1 / 0.4f}}};
                    on.quad({P(kerb(a) + s * g0, a.u, z(a, g0)), P(kerb(b) + s * g0, b.u, z(b, g0)), P(kerb(b) + s * g1, b.u, z(b, g1)), P(kerb(a) + s * g1, a.u, z(a, g1))}, up, m, 1.f, &uv);
                }
            }
        }
    }
    const auto mid = rows.size() / 2;
    const float t0 = rows[mid].ka, t1 = rows[mid].kb, across = t1 - t0;
    const auto along = [&](const Row& r, float q) { return r.ka + (r.kb - r.ka) * q; }; // (kerbs that are not parallel)
    if (table) {
        const int n = (std::max)(2, static_cast<int>(std::ceil(across / 0.6f))), m = slab.mat(road);
        for (std::size_t i = 0; i + 1 < rows.size(); ++i)
            for (int j = 0; j < n; ++j) {
                const Row &a = rows[i], &b = rows[i + 1];
                const float q0 = static_cast<float>(j) / static_cast<float>(n), q1 = static_cast<float>(j + 1) / static_cast<float>(n);
                const auto at = [&](const Row& r, float q) { return P(along(r, q), r.u, top(along(r, q), r)); };
                slab.quad({at(a, q0), at(b, q0), at(b, q1), at(a, q1)}, up, m, 0.25f);
            }
    }
    if (across_it && across > 1.f) {
        const float side = w.kind == 8 ? 0.f : 0.3f; // (the water runs on by the kerb)
        const auto bow = [&](float u) { return w.kind == 5 || w.kind == 6 ? std::sqrt((std::max)(0.f, 1.f - 4.f * u * u / (w.wide * w.wide))) : 0.5f + 0.5f * std::cos(6.2831853f * u / w.wide); };
        const float run = (std::max)(0.5f, across - 2.f * side), piece = w.kind == 6 ? 0.5f : 1.f;
        const int n = (std::max)(1, static_cast<int>(std::lround(run / piece)));
        const auto at_t = [&](const Row& r, float q) { return along(r, (side + run * q) / across); };
        const auto colour = [&](Mesh& m, int band) { return std::pair{m.mat(kPaint[paint_colours].name), (static_cast<float>(band) + 0.5f) / 8.f}; };
        const auto patch = [&](Mesh& m, const Row& a, const Row& b, float q0, float q1, float up_a, float up_b, int mat, float v = -1.f) {
            const auto at = [&](const Row& r, float q, float by) { return P(at_t(r, q), r.u, H(at_t(r, q), r.u) + by); };
            const std::array<std::array<float, 2>, 4> uv{{{0.2f, v}, {0.4f, v}, {0.4f, v}, {0.2f, v}}};
            m.quad({at(a, q0, up_a), at(b, q0, up_b), at(b, q1, up_b), at(a, q1, up_a)}, up, mat, 0.25f, v >= 0.f ? &uv : nullptr);
        };
        if (w.kind == 7) { // three rows of studs, 40 cm from one to the next
            const auto [m, v] = colour(paint, 4);
            const std::array<std::array<float, 2>, 4> uv{{{0.2f, v}, {0.4f, v}, {0.4f, v}, {0.2f, v}}};
            const int k7 = static_cast<int>(run / 0.4f);
            for (const float u : {-half * 0.7f, 0.f, half * 0.7f})
                for (int j = 0; j <= k7; ++j) {
                    const float t = t0 + side + run * (static_cast<float>(j) + (u == 0.f ? 0.5f : 0.f)) / static_cast<float>((std::max)(1, k7)), z = H(t, u), e = 0.07f;
                    if (t > t1 - 0.1f) continue;
                    const P3 c[8] = {P(t - e, u - e, z - 0.01f), P(t + e, u - e, z - 0.01f), P(t + e, u + e, z - 0.01f), P(t - e, u + e, z - 0.01f),
                                     P(t - e / 2, u - e / 2, z + 0.03f), P(t + e / 2, u - e / 2, z + 0.03f), P(t + e / 2, u + e / 2, z + 0.03f), P(t - e / 2, u + e / 2, z + 0.03f)};
                    paint.quad({c[4], c[5], c[6], c[7]}, up, m, 1.f, &uv);
                    for (int s = 0; s < 4; ++s) paint.quad({c[s], c[(s + 1) % 4], c[4 + (s + 1) % 4], c[4 + s]}, up, m, 1.f, &uv);
                }
        } else if (w.kind == 8) { // under the street that is there: seen through the same lid as the kerbs
            const float deep = (std::clamp)(w.high, 0.02f, 0.15f);
            const int grey = pan.mat(kPaint[paint_concrete].name), clear = lid.mat("f4c_nada.tga");
            for (std::size_t i = 0; i + 1 < rows.size(); ++i)
                for (int j = 0; j < n; ++j) {
                    const float q0 = static_cast<float>(j) / static_cast<float>(n), q1 = static_cast<float>(j + 1) / static_cast<float>(n);
                    patch(pan, rows[i], rows[i + 1], q0, q1, -deep * bow(rows[i].u), -deep * bow(rows[i + 1].u), grey);
                    patch(lid, rows[i], rows[i + 1], q0, q1, 0.01f, 0.01f, clear);
                }
        } else {
            const float high = (std::clamp)(w.high, 0.02f, 0.15f);
            const auto tall = [&](const Row& r) { return -0.01f + (high + 0.01f) * bow(r.u); };
            for (std::size_t i = 0; i + 1 < rows.size(); ++i)
                for (int j = 0; j < n; ++j) {
                    const float q0 = static_cast<float>(j) / static_cast<float>(n), q1 = static_cast<float>(j + 1) / static_cast<float>(n), qm = (q0 + q1) * 0.5f;
                    const Row &a = rows[i], &b = rows[i + 1];
                    if (w.kind == 6) {
                        const auto [m, v] = colour(slab, j % 2 ? 1 : 4);
                        patch(slab, a, b, q0, q1, tall(a), tall(b), m, v);
                        continue;
                    }
                    const int white = slab.mat(kPaint[paint_white].name), dark = slab.mat(road);
                    patch(slab, a, b, q0, qm, tall(a), tall(b), dark);
                    patch(slab, a, b, qm, q1, tall(a), tall(b), white); // stripes along the street
                }
            for (const bool end : {false, true}) { // its ends, closed
                const float q = end ? 1.f : 0.f, s = end ? 1.f : -1.f;
                const auto [m, v] = colour(slab, w.kind == 6 ? 4 : 0);
                const std::array<std::array<float, 2>, 4> uv{{{0.2f, v}, {0.4f, v}, {0.4f, v}, {0.2f, v}}};
                for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
                    const Row &a = rows[i], &b = rows[i + 1];
                    const auto at = [&](const Row& r, float by) { return P(at_t(r, q), r.u, H(at_t(r, q), r.u) + by); };
                    slab.quad({at(a, -0.02f), at(b, -0.02f), at(b, tall(b)), at(a, tall(a))}, {s * dx, s * dy, 0.f}, m, 1.f, &uv);
                }
                if (w.kind != 6) continue;
                const float t = end ? t1 - 0.15f : t0 + 0.15f, z = H(t, 0.f); // a post beside it
                for (int k6 = 0; k6 < 5; ++k6) {
                    const auto [pm, pv] = colour(paint, k6 % 2 ? 1 : 4);
                    const std::array<std::array<float, 2>, 4> pu{{{0.2f, pv}, {0.4f, pv}, {0.4f, pv}, {0.2f, pv}}};
                    const float z0 = z + 0.16f * static_cast<float>(k6), z1 = z0 + 0.16f, e = 0.045f;
                    const float c[4][2] = {{-e, -e}, {e, -e}, {e, e}, {-e, e}};
                    for (int f = 0; f < 4; ++f) {
                        const auto &g = c[f], &h = c[(f + 1) % 4];
                        const float nt = (g[0] + h[0]) * 0.5f / e, nu = (g[1] + h[1]) * 0.5f / e;
                        paint.quad({P(t + g[0], g[1], z0), P(t + h[0], h[1], z0), P(t + h[0], h[1], z1), P(t + g[0], g[1], z1)}, {dx * nt + dy * nu, dy * nt - dx * nu, 0.f}, pm, 1.f, &pu);
                    }
                    if (k6 == 4) paint.quad({P(t - e, -e, z1), P(t + e, -e, z1), P(t + e, e, z1), P(t - e, e, z1)}, up, pm, 1.f, &pu);
                }
            }
        }
    }
    if (w.kind < 3 && across > 1.f) {
        const int white = paint.mat(kPaint[paint_white].name);
        const float lift = table ? 0.012f : 0.015f;
        const auto patch = [&](float q0, float q1, const Row& a, const Row& b) {
            const auto at = [&](const Row& r, float q) { return P(along(r, q), r.u, top(along(r, q), r) + lift); };
            paint.quad({at(a, q0), at(b, q0), at(b, q1), at(a, q1)}, up, white, 0.5f);
        };
        if (w.kind == 2) {
            const int n = static_cast<int>(across / 0.5f);
            for (int j = 0; j <= n; ++j)
                for (const float u : {-half, half}) {
                    Row a = rows[u < 0 ? 0 : rows.size() - 1];
                    for (const auto& r : rows)
                        if (std::fabs(r.u - u) < std::fabs(a.u - u)) a = r;
                    Row b = a;
                    a.u -= 0.06f, b.u += 0.06f;
                    const float q = 0.02f + 0.96f * static_cast<float>(j) / static_cast<float>((std::max)(1, n)), e = 0.06f / across;
                    patch(q - e, q + e, a, b);
                }
        } else {
            const int bars = (std::max)(1, static_cast<int>(std::lround((across - 0.6f) / 1.f)));
            for (int j = 0; j < bars; ++j) {
                const float c = (0.3f + (across - 0.6f) * (static_cast<float>(j) + 0.5f) / static_cast<float>(bars)) / across, e = 0.25f / across;
                for (std::size_t i = 0; i + 1 < rows.size(); ++i)
                    if (std::fabs(rows[i].u) < half + 0.01f && std::fabs(rows[i + 1].u) < half + 0.01f) patch(c - e, c, rows[i], rows[i + 1]), patch(c, c + e, rows[i], rows[i + 1]);
            }
        }
    }
    // people walk here
    std::ostringstream way;
    if (!across_it) {
        const float a = (std::max)(0.f, t0 - 1.f), b = (std::min)(L, t1 + 1.f), za = H(a, 0.f), zb = H(b, 0.f);
        const auto p = P(a, 0.f, za);
        way << "[path]\n" << p[0] << "\n" << p[1] << "\n" << p[2] << "\n" << std::atan2(dx, dy) * 57.29578f << "\n0\n" << b - a << "\n" << (zb - za) / (b - a) * 100.f << "\n"
            << (zb - za) / (b - a) * 100.f << "\n1\n" << w.wide * 0.8f << "\n2\n0\n\n";
    }
    const auto write = [&](const std::string& name, const std::vector<std::pair<const Mesh*, std::string>>& parts, const std::string& extra) {
        std::ostringstream o;
        o << "[friendlyname]\n" << name << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
        int n = 0;
        for (const auto& [m, after] : parts) {
            const auto f = name + (n++ ? "_" + std::to_string(n) : "") + ".o3d";
            if (m->m.triangles.empty() || !o3d::write_o3d_file(dir / "model" / f, m->m)) return fs::path{};
            o << "[mesh]\n" << f << "\n\n" << after;
        }
        o << extra << "[fixed]\n\n[absheight]\n\n";
        const auto sco = dir / (name + ".sco");
        std::ofstream s(sco, std::ios::trunc);
        s << o.str();
        s.close();
        return s ? sco : fs::path{};
    };
    bool ok = true;
    if (!pan.m.triangles.empty() && !lid.m.triangles.empty()) {
        // (all but clear: a game that leaves out what is wholly clear would leave out its depth as well)
        if (!fs::exists(tex / "f4c_nada.tga", ec)) {
        std::ofstream t(tex / "f4c_nada.tga", std::ios::binary | std::ios::trunc);
        std::string d(18 + 4 * 4 * 4, '\0');
        d[2] = 2, d[12] = 4, d[14] = 4, d[16] = 32, d[17] = 8;
        for (std::size_t i = 18; i < d.size(); i += 4) d[i + 3] = 2;
        t << d;
        }
        out.cut = write(stem + "_cordon", {{&pan, ""}, {&lid, "[matl]\nf4c_nada.tga\n0\n\n[matl_alpha]\n2\n\n"}}, "[rendertype]\npresurface\n\n" + (paint.m.triangles.empty() ? way.str() : std::string()));
        ok = !out.cut.empty();
    }
    if (!slab.m.triangles.empty()) ok = !(out.slab = write(stem + "_meseta", {{&slab, ""}}, "[rendertype]\nsurface\n\n[surface]\n\n")).empty() && ok;
    if (!paint.m.triangles.empty()) ok = !(out.paint = write(stem + "_senda", {{&paint, ""}}, way.str())).empty() && ok;
    if (!ok) err = ui::i18n::tr_lit("no se pudo escribir sco"), out.cut.clear(), out.slab.clear(), out.paint.clear();
    return out;
}

WalkFiles make_symbol(const SymbolOn& w, const std::function<float(float, float)>& height, const fs::path& dir, const std::string& stem, std::string& err) {
    WalkFiles out;
    const float L = std::hypot(w.bx - w.ax, w.by - w.ay);
    if (L < 0.3f) return out;
    const float dx = (w.bx - w.ax) / L, dy = (w.by - w.ay) / L;
    const auto H = [&](float t, float u) { return height(w.ax + dx * t + dy * u, w.ay + dy * t - dx * u); };
    out.x = w.ax, out.y = w.ay, out.z = H(0.f, 0.f);
    const auto P = [&](float t, float u, float z) { return P3{dx * t + dy * u, dy * t - dx * u, z - out.z}; };
    const P3 up{0, 0, 1};
    std::error_code ec;
    const auto tex = dir / "texture";
    fs::create_directories(dir / "model", ec);
    bool ok = write_paint(tex);
    Mesh solid, clear;
    std::string cfg; // of the see-through textures
    const auto picture = [&](int what, const std::string& text, float wide, float tall, bool back, int alpha) {
        const auto f = back ? "f4_dorso_" + routegen::mark_file(what, "", wide, tall) : routegen::mark_file(what, text, wide, tall);
        ok = routegen::write_mark(tex / f, what, text, wide, tall, back) && ok;
        const auto n = clear.m.materials.size();
        const int k = clear.mat(f);
        if (clear.m.materials.size() > n) cfg += "[matl]\n" + f + "\n0\n\n[matl_alpha]\n" + std::to_string(alpha) + "\n\n";
        return k;
    };
    const std::array<std::array<float, 2>, 4> full{{{0.f, 1.f}, {1.f, 1.f}, {1.f, 0.f}, {0.f, 0.f}}};
    const int steel = 0, yellow = 4;
    const auto block = [&](float t, float u, float ht, float hu, float z0, float z1, int band) {
        const int m = solid.mat(kPaint[paint_colours].name);
        const float v = (static_cast<float>(band) + 0.5f) / 8.f;
        const std::array<std::array<float, 2>, 4> uv{{{0.2f, v}, {0.4f, v}, {0.4f, v}, {0.2f, v}}};
        const float c[4][2] = {{-ht, -hu}, {ht, -hu}, {ht, hu}, {-ht, hu}};
        for (int f = 0; f < 4; ++f) {
            const auto &a = c[f], &b = c[(f + 1) % 4];
            const float nt = (a[0] + b[0]) * 0.5f / ht, nu = (a[1] + b[1]) * 0.5f / hu;
            solid.quad({P(t + a[0], u + a[1], z0), P(t + b[0], u + b[1], z0), P(t + b[0], u + b[1], z1), P(t + a[0], u + a[1], z1)}, {dx * nt + dy * nu, dy * nt - dx * nu, 0.f}, m, 1.f, &uv);
        }
        solid.quad({P(t - ht, u - hu, z1), P(t + ht, u - hu, z1), P(t + ht, u + hu, z1), P(t - ht, u + hu, z1)}, up, m, 1.f, &uv);
    };
    // a picture standing at t, u, seen by who drives along s (1: the way it was drawn, -1: against it)
    const auto stand = [&](int what, const std::string& text, float t, float u, float z, float wide, float tall, float s, bool backed) {
        for (const bool back : {false, true}) {
            if (back && !backed) break;
            const int m = picture(what, text, wide, tall, back, 1);
            const float q = t + (back ? 0.006f : 0.f) * s, r = wide * 0.5f * s, side = back ? 1.f : -1.f;
            clear.quad({P(q, u - r, z - tall * 0.5f), P(q, u + r, z - tall * 0.5f), P(q, u + r, z + tall * 0.5f), P(q, u - r, z + tall * 0.5f)}, {dx * s * side, dy * s * side, 0.f}, m, 1.f, &full);
        }
    };
    bool road = false;
    if (w.what < routegen::mark_count) { // on the ground, bent to it
        const int m = picture(w.what, w.text, w.wide, w.tall, false, 2);
        const int nu = (std::clamp)(static_cast<int>(std::ceil(w.wide / 0.3f)), 1, 40), nt = (std::clamp)(static_cast<int>(std::ceil(w.tall / 0.3f)), 1, 80);
        std::vector<P3> g;
        for (int j = 0; j <= nt; ++j)
            for (int i = 0; i <= nu; ++i) {
                const float u = w.wide * (static_cast<float>(i) / static_cast<float>(nu) - 0.5f), t = w.tall * (static_cast<float>(j) / static_cast<float>(nt) - 0.5f);
                g.push_back(P(t, u, H(t, u) + 0.015f));
            }
        for (int j = 0; j < nt; ++j)
            for (int i = 0; i < nu; ++i) {
                const float u0 = static_cast<float>(i) / static_cast<float>(nu), u1 = static_cast<float>(i + 1) / static_cast<float>(nu), v0 = 1.f - static_cast<float>(j) / static_cast<float>(nt), v1 = 1.f - static_cast<float>(j + 1) / static_cast<float>(nt);
                const std::array<std::array<float, 2>, 4> uv{{{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}};
                const auto at = [&](int a, int b) { return g[static_cast<std::size_t>(b * (nu + 1) + a)]; };
                clear.quad({at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)}, up, m, 1.f, &uv);
            }
    } else if (w.what < routegen::board_last) { // on a post, turned to who comes from where it was clicked second
        const float zc = 2.1f + w.tall * 0.5f, z = out.z;
        const bool two = w.wide > 1.1f;
        for (const float u : {-0.35f * w.wide, 0.35f * w.wide}) {
            if (!two && u > 0.f) break;
            block(-0.045f, two ? u : 0.f, 0.03f, 0.03f, z - 0.4f, z + zc + w.tall * (two ? 0.45f : 0.3f), steel);
        }
        stand(w.what, w.text, 0.f, 0.f, z + zc, w.wide, w.tall, -1.f, true);
    } else if (w.what == symbol_rail) {
        const int n = (std::max)(1, static_cast<int>(std::lround(L / 2.f))), m = picture(routegen::rail_panel, "", 2.f, 1.1f, false, 1);
        const float one = L / static_cast<float>(n);
        for (int i = 0; i <= n; ++i) {
            const float t = one * static_cast<float>(i), z = H(t, 0.f);
            block(t, 0.f, 0.03f, 0.03f, z - 0.3f, z + 1.12f, steel);
            if (i == n) break;
            const float z1 = H(t + one, 0.f);
            for (const float s : {-1.f, 1.f})
                clear.quad({P(t, 0.f, z), P(t + one, 0.f, z1), P(t + one, 0.f, z1 + 1.1f), P(t, 0.f, z + 1.1f)}, {dy * s, -dx * s, 0.f}, m, 1.f, &full);
        }
    } else { // an island with rounded ends; a gap for who walks across when it is long enough
        road = true;
        const float half = w.wide * 0.5f, gap = L > 5.5f ? 1.2f : 0.f, mid = L * 0.5f;
        std::vector<float> ts;
        for (int i = 0; i <= 6; ++i) {
            const float a = half * (1.f - std::cos(1.5707963f * static_cast<float>(i) / 6.f));
            ts.push_back(a), ts.push_back(L - a);
        }
        for (float t = half + 0.5f; t < L - half; t += 0.5f) ts.push_back(t);
        if (gap > 0.f)
            for (const float q : {-gap - 0.5f, -gap, gap, gap + 0.5f}) ts.push_back(mid + q);
        std::sort(ts.begin(), ts.end());
        ts.erase(std::unique(ts.begin(), ts.end(), [](float a, float b) { return b - a < 0.02f; }), ts.end());
        const auto hw = [&](float t) {
            const float e = (std::min)(t, L - t);
            return e >= half ? half : std::sqrt((std::max)(0.f, half * half - (half - e) * (half - e)));
        };
        const auto rise = [&](float t) { return gap > 0.f ? 0.02f + 0.1f * (std::clamp)((std::fabs(t - mid) - gap) / 0.5f, 0.f, 1.f) : 0.12f; };
        const int slab = solid.mat(kPaint[paint_slab].name), stone = solid.mat(kPaint[paint_concrete].name);
        for (std::size_t i = 0; i + 1 < ts.size(); ++i) {
            const float a = ts[i], b = ts[i + 1], ha = hw(a), hb = hw(b);
            const auto z = [&](float t, float u) { return H(t, u) + rise(t); };
            for (const float s : {-1.f, 1.f}) { // each half its own height, then its kerb
                solid.quad({P(a, 0.f, z(a, 0.f)), P(b, 0.f, z(b, 0.f)), P(b, s * hb, z(b, s * hb)), P(a, s * ha, z(a, s * ha))}, up, slab, 0.5f);
                const float nt = -(hb - ha), nu = s * (b - a);
                solid.quad({P(a, s * ha, H(a, s * ha) - 0.05f), P(b, s * hb, H(b, s * hb) - 0.05f), P(b, s * hb, z(b, s * hb)), P(a, s * ha, z(a, s * ha))}, {dx * nt + dy * nu, dy * nt - dx * nu, 0.f}, stone, 0.5f);
            }
        }
        if (gap > 0.f && routegen::write_blisters(tex, 1)) {
            const int dots = solid.mat("f4_tactil_1.bmp");
            const float e = half - 0.05f, g = gap - 0.05f;
            for (int a = 0; a < 6; ++a) // (in pieces: the street under it is not flat)
                for (int b = 0; b < 4; ++b) {
                    const float t0 = -g + 2.f * g * static_cast<float>(a) / 6.f, t1 = -g + 2.f * g * static_cast<float>(a + 1) / 6.f;
                    const float u0 = -e + 2.f * e * static_cast<float>(b) / 4.f, u1 = -e + 2.f * e * static_cast<float>(b + 1) / 4.f;
                    const std::array<std::array<float, 2>, 4> uv{{{u0 / 0.4f, t0 / 0.4f}, {u1 / 0.4f, t0 / 0.4f}, {u1 / 0.4f, t1 / 0.4f}, {u0 / 0.4f, t1 / 0.4f}}};
                    const auto at = [&](float t, float u) { // (over the slab as it was laid: its middle to its edge)
                        const float zm = H(mid + t, 0.f), zs = H(mid + t, u < 0.f ? -half : half);
                        return P(mid + t, u, zm + (zs - zm) * std::fabs(u) / half + 0.036f);
                    };
                    solid.quad({at(t0, u0), at(t0, u1), at(t1, u1), at(t1, u0)}, up, dots, 1.f, &uv);
                }
        }
        const float in = (std::min)(half * 0.9f, 0.6f);
        for (const float s : {1.f, -1.f}) { // the post who comes sees first: keep to the side they drive on
            const float t = s > 0.f ? in : L - in, z = H(t, 0.f) + 0.1f;
            block(t, 0.f, 0.07f, 0.17f, z, z + 1.05f, yellow);
            stand(w.left ? routegen::board_keep_left : routegen::board_keep_right, "", t - s * 0.076f, 0.f, z + 0.78f, 0.3f, 0.3f, s, false);
        }
    }
    std::ostringstream o;
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
    for (const auto* m : {&solid, &clear}) {
        if (m->m.triangles.empty()) continue;
        const auto f = stem + (m == &solid ? "" : "_plano") + ".o3d";
        ok = o3d::write_o3d_file(dir / "model" / f, m->m) && ok;
        o << "[mesh]\n" << f << "\n\n" << (m == &clear ? cfg : "");
    }
    if (road) o << "[surface]\n\n";
    else if (w.what < routegen::mark_count) o << "[nocollision]\n\n";
    o << "[fixed]\n\n[absheight]\n\n";
    if (!ok || (solid.m.triangles.empty() && clear.m.triangles.empty())) {
        err = ui::i18n::tr_lit("no se pudo escribir sco");
        return out;
    }
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << o.str();
    s.close();
    if (s) out.paint = dir / (stem + ".sco");
    else err = ui::i18n::tr_lit("no se pudo escribir sco");
    return out;
}
} // namespace omsi::street
