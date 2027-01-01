#include "routegen/cross_case.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>

#include "omsi/path_utf8.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

int CrossCase::side() const { return static_cast<int>(std::lround(std::sqrt(static_cast<double>(bgr.size() / 3)))); }

Rgb CrossCase::at(V2d q) const {
    const int n = side();
    if (n < 2) return {};
    const double k = n / 120.0;
    const int x = std::clamp(static_cast<int>(std::floor((q.x + 60) * k)), 0, n - 1), y = std::clamp(static_cast<int>(std::floor((60 - q.y) * k)), 0, n - 1);
    const auto* c = &bgr[static_cast<std::size_t>(y * n + x) * 3];
    return {static_cast<float>(c[2]), static_cast<float>(c[1]), static_cast<float>(c[0])};
}

bool save_case(const fs::path& dir, const CrossCase& c) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto& p = c.p;
    std::ofstream f(dir / ("c" + std::to_string(c.id) + ".txt"), std::ios::binary);
    f << "n " << c.note << "\n";
    f << "p " << p.corner_radius << " " << p.sidewalks << " " << p.crossings << " " << p.centre_yellow << " " << p.pedestrians << " " << p.refuges << " "
      << p.turn_islands << " " << p.kind << " " << p.ring_radius << " " << p.ring_width << " " << p.signals.enabled << " " << p.ways_first << " " << p.drive_side << "\n";
    if (p.kind == 1) f << "q " << p.ring_lanes << " " << p.ring_at << " " << p.ring_x << " " << p.ring_y << " " << p.dome << " " << p.splitters << "\n";
    for (const auto& r : p.lane_rules) {
        f << "r " << r.spline_id << " " << r.moves.size();
        for (const auto m : r.moves) f << " " << static_cast<int>(m);
        f << "\n";
    }
    for (const auto& k : p.link_picks) {
        f << "k " << k.from_spline << " " << k.from_sli << " " << k.to_spline << " " << k.to_sli.size();
        for (const auto m : k.to_sli) f << " " << m;
        f << "\n";
    }
    const auto way = [&](char k, const editor::JunctionWay& w) {
        f << k << " " << w.half << " " << w.oneway << " " << w.x.size();
        for (std::size_t i = 0; i < w.x.size(); ++i) f << " " << w.x[i] << " " << w.y[i];
        f << "\n";
    };
    for (const auto& w : p.ways) way('w', w);
    for (const auto& w : c.near_) way('o', w);
    for (const auto& w : c.own) way('e', w);
    for (const auto& t : p.routes) {
        f << "t " << t.from_spline << " " << t.to_spline << " " << t.x.size();
        for (std::size_t i = 0; i < t.x.size(); ++i) f << " " << t.x[i] << " " << t.y[i];
        for (std::size_t i = 0; i + 1 < t.x.size(); ++i) f << " " << t.half[i] << " " << static_cast<int>(t.oneway[i]);
        f << "\n";
    }
    for (const auto& a : c.arms) {
        f << "a " << a.id << " " << a.position.x << " " << a.position.y << " " << a.position.z << " " << a.heading_deg << " " << a.length << " " << a.radius << " "
          << a.start_grad << " " << a.end_grad << " " << a.use_delta_height << " " << a.delta_height << " " << a.is_spline_h << " " << path_utf8(a.sli_path) << "\n";
        for (const auto& r : a.path_rules) f << "b " << r.path_index << " " << r.keyword << " " << r.value << " " << r.extra << "\n";
    }
    if (!c.bgr.empty()) std::ofstream(dir / ("c" + std::to_string(c.id) + ".bgr"), std::ios::binary).write(reinterpret_cast<const char*>(c.bgr.data()), static_cast<std::streamsize>(c.bgr.size()));
    return static_cast<bool>(f);
}

bool load_case(const fs::path& dir, int id, CrossCase& c) {
    c = {};
    c.id = id;
    std::ifstream f(dir / ("c" + std::to_string(id) + ".txt"), std::ios::binary);
    std::string l;
    while (std::getline(f, l)) {
        std::istringstream s(l);
        char k = 0;
        s >> k;
        std::size_t n = 0;
        if (k == 'n') std::getline(s >> std::ws, c.note);
        if (k == 'p')
            s >> c.p.corner_radius >> c.p.sidewalks >> c.p.crossings >> c.p.centre_yellow >> c.p.pedestrians >> c.p.refuges >> c.p.turn_islands >> c.p.kind >>
                c.p.ring_radius >> c.p.ring_width >> c.p.signals.enabled >> c.p.ways_first >> c.p.drive_side;
        if (k == 'q') s >> c.p.ring_lanes >> c.p.ring_at >> c.p.ring_x >> c.p.ring_y >> c.p.dome >> c.p.splitters;
        if (k == 'r') {
            editor::JunctionLaneRule r;
            s >> r.spline_id >> n;
            for (int v; n-- && s >> v;) r.moves.push_back(static_cast<std::uint8_t>(v));
            c.p.lane_rules.push_back(r);
        }
        if (k == 'k') {
            editor::JunctionLinkPick r;
            s >> r.from_spline >> r.from_sli >> r.to_spline >> n;
            for (int v; n-- && s >> v;) r.to_sli.push_back(v);
            c.p.link_picks.push_back(r);
        }
        if (k == 'w' || k == 'o' || k == 'e') {
            editor::JunctionWay w;
            s >> w.half >> w.oneway >> n;
            for (float x, y; n-- && s >> x >> y;) w.x.push_back(x), w.y.push_back(y);
            (k == 'w' ? c.p.ways : k == 'o' ? c.near_ : c.own).push_back(std::move(w));
        }
        if (k == 't') {
            editor::JunctionRoute t;
            s >> t.from_spline >> t.to_spline >> n;
            for (std::size_t i = 0; i < n; ++i) {
                float x = 0, y = 0;
                s >> x >> y;
                t.x.push_back(x), t.y.push_back(y);
            }
            for (std::size_t i = 0; i + 1 < n; ++i) {
                float h = 0;
                int o = 0;
                s >> h >> o;
                t.half.push_back(h), t.oneway.push_back(static_cast<char>(o));
            }
            c.p.routes.push_back(std::move(t));
        }
        if (k == 'a') {
            map::SplineInst a{};
            float v[8]{};
            int dh = 0, sh = 0;
            s >> a.id;
            for (int i = 0; i < 8; ++i) s >> v[i];
            a.position.x = v[0], a.position.y = v[1], a.position.z = v[2];
            a.heading_deg = v[3], a.length = v[4], a.radius = v[5], a.start_grad = v[6], a.end_grad = v[7];
            float d = 0;
            s >> dh >> d >> sh;
            a.use_delta_height = dh != 0, a.delta_height = d, a.is_spline_h = sh != 0;
            std::string path;
            std::getline(s >> std::ws, path);
            a.sli_path = fs::path(std::u8string(path.begin(), path.end()));
            c.arms.push_back(a);
        }
        if (k == 'b' && !c.arms.empty()) {
            auto& r = c.arms.back().path_rules.emplace_back();
            s >> r.path_index >> r.keyword >> r.value >> r.extra;
        }
    }
    std::ifstream b(dir / ("c" + std::to_string(id) + ".bgr"), std::ios::binary);
    c.bgr.assign(std::istreambuf_iterator<char>(b), {});
    if (!c.arms.empty()) {
        const auto t = c.arms[0].sli_path.parent_path() / "texture";
        c.p.tex_road = t / "f4_asfalto.bmp", c.p.tex_side = t / "f4_vereda.bmp", c.p.tex_kerb = t / "f4_cordon.bmp";
    }
    c.p.quiet = true;
    c.p.beside = c.near_;
    return c.arms.size() >= 2 || (c.p.kind == 1 && !c.arms.empty());
}

void ground_of(const Network& n, int ci, const std::vector<int>& inner, const TurnRules& t, editor::JunctionParams& p) {
    const auto& c = n.clusters[static_cast<std::size_t>(ci)];
    p.ways.clear();
    p.routes.clear();
    // an edge's end inside the crossing, from its node out to where its spline starts (and a metre on)
    const auto end_of = [&](const Edge& e, bool b, double more) {
        std::vector<V2d> v = e.pts, o;
        if (b) std::reverse(v.begin(), v.end());
        const double to = (b ? e.cut_b : e.cut_a) + more;
        double s = 0;
        o.push_back(v[0] - c.c);
        for (std::size_t i = 1; i < v.size() && s < to; ++i) {
            const double l = len(v[i] - v[i - 1]);
            if (l < 1e-9) continue;
            o.push_back(v[i - 1] + (v[i] - v[i - 1]) * ((std::min)(1.0, (to - s) / l)) - c.c);
            s += l;
        }
        return o;
    };
    const auto add = [&](const std::vector<V2d>& v, const Edge& e) {
        editor::JunctionWay w;
        for (const auto& q : v) w.x.push_back(static_cast<float>(q.x)), w.y.push_back(static_cast<float>(q.y));
        w.half = static_cast<float>(e.cls.road_half());
        w.oneway = e.oneway;
        if (w.x.size() >= 2) p.ways.push_back(std::move(w));
    };
    for (const int ei : c.edges) {
        const auto& e = n.edges[static_cast<std::size_t>(ei)];
        if (e.pieces.empty()) continue;
        if (e.a == ci) add(end_of(e, false, 1.0), e);
        if (e.b == ci) add(end_of(e, true, 1.0), e);
    }
    for (const int ii : inner) {
        const auto& e = n.edges[static_cast<std::size_t>(ii)];
        std::vector<V2d> v;
        for (const auto& q : e.pts) v.push_back(q - c.c);
        add(v, e);
    }
    std::map<std::pair<int, int>, std::vector<int>> via;
    (void)allowed_turns(n, ci, inner, t, &via);
    for (const auto& [k, w] : via) {
        const auto &A = n.edges[static_cast<std::size_t>(k.first / 2)], &B = n.edges[static_cast<std::size_t>(k.second / 2)];
        if (A.pieces.empty() || B.pieces.empty()) continue;
        editor::JunctionRoute r;
        r.from_spline = k.first % 2 ? A.pieces.back().id : A.pieces.front().id;
        r.to_spline = k.second % 2 ? B.pieces.back().id : B.pieces.front().id;
        const auto put = [&](std::vector<V2d> v, const Edge& e, bool turn) {
            if (turn) std::reverse(v.begin(), v.end());
            for (const auto& q : v) {
                if (!r.x.empty()) {
                    if (std::hypot(q.x - r.x.back(), q.y - r.y.back()) < 0.05) continue;
                    r.half.push_back(static_cast<float>(e.cls.road_half())), r.oneway.push_back(e.oneway);
                }
                r.x.push_back(static_cast<float>(q.x)), r.y.push_back(static_cast<float>(q.y));
            }
        };
        put(end_of(A, k.first % 2, 0), A, true);
        for (const int x : w) {
            const auto& e = n.edges[static_cast<std::size_t>(x / 2)];
            std::vector<V2d> v;
            for (const auto& q : e.pts) v.push_back(q - c.c);
            put(v, e, x % 2);
        }
        put(end_of(B, k.second % 2, 0), B, false);
        if (r.x.size() >= 2) p.routes.push_back(std::move(r));
    }
}

std::vector<V2d> line_of(const editor::JunctionPath& p, V2d mid) {
    std::vector<V2d> o;
    const int n = (std::max)(1, static_cast<int>(std::ceil(p.length / 0.5)));
    const V2d P = mid + V2d{p.x, p.y}, d = dir_of_heading(p.heading_deg);
    for (int i = 0; i <= n; ++i) {
        const double s = p.length * static_cast<double>(i) / n;
        if (std::fabs(p.radius) < 1e-3) {
            o.push_back(P + d * s);
            continue;
        }
        const V2d c = P + right_of(d) * p.radius, u = P - c;
        const double a = -s / p.radius, ca = std::cos(a), sa = std::sin(a);
        o.push_back(c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca});
    }
    return o;
}

std::function<bool(float, float)> grass_on(const SeenAt& seen, const std::vector<editor::JunctionWay>& ways) {
    std::vector<float> a, b;
    for (const auto& w : ways)
        for (std::size_t i = 1; i < w.x.size(); ++i)
            for (int s = 0; s < 20; ++s) {
                const double u = (s + 0.5) / 20;
                const Rgb k = seen({w.x[i - 1] + (w.x[i] - w.x[i - 1]) * u, w.y[i - 1] + (w.y[i] - w.y[i - 1]) * u});
                if (k.r > 40 && k.b > 40 && k.g < 200) a.push_back(k.g / k.r), b.push_back(k.g / k.b);
            }
    const auto mid = [](std::vector<float>& q) {
        if (q.size() <= 30) return 1.f;
        const auto at = q.begin() + static_cast<std::ptrdiff_t>(q.size() / 2);
        std::nth_element(q.begin(), at, q.end());
        return (std::clamp)(*at, 0.8f, 1.4f);
    };
    return [seen, kr = mid(a), kb = mid(b)](float x, float y) {
        const Rgb k = seen({x, y});
        const float r = k.r * kr, bl = k.b * kb;
        return 2 * k.g - r - bl > 14 && k.g > r - 10; // (dry grass too)
    };
}

std::string CrossFlaws::text() const {
    char b[240];
    std::snprintf(b, sizeof(b), "score %.0f off %d lane %.1f hole %.1f street %.1f lost %.1f extra %.0f tight %d kink %d none %d%s%s", score(), off, lane, hole, street, lost, extra,
                  tight, kink, none, error ? " ERROR" : "", ((proven > 0.5 ? " seen " + std::to_string(std::lround(proven)) : std::string()) + (bends > tight ? " bends " + std::to_string(bends) : std::string())).c_str());
    return b;
}

// Where the photo shows road (cells of `cell` m): the colour the mapped streets have down their middles, most of what is
// round a place too. Empty: it does not tell.
static std::vector<char> seen_road(const SeenAt& seen, V2d lo, double cell, int w, int h, const std::function<bool(int, int)>& middle) {
    const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    std::vector<float> l(n), a(n), b(n);
    std::vector<float> m[3];
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Rgb k = seen(lo + V2d{(x + 0.5) * cell, (y + 0.5) * cell});
            const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
            l[i] = (k.r + k.g + k.b) / 3, a[i] = k.r - k.g, b[i] = k.g - k.b;
            if (l[i] > 1 && middle(x, y)) m[0].push_back(l[i]), m[1].push_back(a[i]), m[2].push_back(b[i]);
        }
    if (m[0].size() < 40) return {};
    float mid[3];
    for (int k = 0; k < 3; ++k) {
        const auto at = m[k].begin() + static_cast<std::ptrdiff_t>(m[k].size() / 2);
        std::nth_element(m[k].begin(), at, m[k].end());
        mid[k] = *at;
    }
    std::vector<char> is(n, 0), out(n, 0);
    for (std::size_t i = 0; i < n; ++i)
        is[i] = std::fabs(a[i] - mid[1]) <= 10 && std::fabs(b[i] - mid[2]) <= 12 && l[i] >= 0.55f * mid[0] && l[i] <= 1.6f * mid[0] + 10;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int k = 0, all = 0;
            for (int q = (std::max)(0, y - 1); q <= (std::min)(h - 1, y + 1); ++q)
                for (int p = (std::max)(0, x - 1); p <= (std::min)(w - 1, x + 1); ++p) ++all, k += is[static_cast<std::size_t>(q) * static_cast<std::size_t>(w) + static_cast<std::size_t>(p)];
            out[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = k * 2 > all;
        }
    return out;
}

CrossFlaws flaws_of(const editor::JunctionResult& r, const editor::JunctionParams& p, const std::vector<editor::JunctionWay>& near_, const SeenAt* seen) {
    CrossFlaws f;
    if (!r.error.empty() || r.mesh.triangles.empty()) {
        f.error = true;
        return f;
    }
    f.off = r.off_road_paths;
    constexpr double kC = 0.25;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& v : r.mesh.vertices) {
        x0 = (std::min)(x0, static_cast<double>(v.position[0])), x1 = (std::max)(x1, static_cast<double>(v.position[0]));
        y0 = (std::min)(y0, static_cast<double>(v.position[1])), y1 = (std::max)(y1, static_cast<double>(v.position[1]));
    }
    x0 += r.cx - 2, x1 += r.cx + 2, y0 += r.cy - 2, y1 += r.cy + 2;
    const int W = (std::min)(1200, static_cast<int>((x1 - x0) / kC) + 1), H = (std::min)(1200, static_cast<int>((y1 - y0) / kC) + 1);
    const auto N = static_cast<std::size_t>(W) * static_cast<std::size_t>(H);
    std::vector<float> z(N, -1e9f);
    std::vector<signed char> top(N, -1); // 0 asphalt, 1 raised, -1 nothing
    for (const auto& t : r.mesh.triangles) {
        const auto &a = r.mesh.vertices[t.i0].position, &b = r.mesh.vertices[t.i1].position, &c = r.mesh.vertices[t.i2].position;
        const double ax = a[0] + r.cx - x0, ay = a[1] + r.cy - y0, bx = b[0] + r.cx - x0, by = b[1] + r.cy - y0, cx = c[0] + r.cx - x0, cy = c[1] + r.cy - y0;
        const double ar = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
        if (ar < 1e-6) continue; // (upright, or its back)
        const std::string* gen = t.material < r.materials.size() ? &r.materials[t.material].generated : nullptr;
        const bool road = t.material == 0 || (gen && !gen->empty() && *gen != "grass" && *gen != "kerbyellow");
        const int ix0 = (std::max)(0, static_cast<int>((std::min)({ax, bx, cx}) / kC)), ix1 = (std::min)(W - 1, static_cast<int>((std::max)({ax, bx, cx}) / kC));
        const int iy0 = (std::max)(0, static_cast<int>((std::min)({ay, by, cy}) / kC)), iy1 = (std::min)(H - 1, static_cast<int>((std::max)({ay, by, cy}) / kC));
        for (int iy = iy0; iy <= iy1; ++iy)
            for (int ix = ix0; ix <= ix1; ++ix) {
                const double px = (ix + 0.5) * kC, py = (iy + 0.5) * kC;
                const double u = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / ar, v = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / ar, w = 1 - u - v;
                if (u < -1e-6 || v < -1e-6 || w < -1e-6) continue;
                const float zz = static_cast<float>(u * a[2] + v * b[2] + w * c[2]);
                const auto k = static_cast<std::size_t>(iy) * static_cast<std::size_t>(W) + static_cast<std::size_t>(ix);
                if (zz > z[k]) z[k] = zz, top[k] = road ? 0 : 1;
            }
    }
    // what each place should be: bit 1 a street of this crossing, 2 another street's (or this one's, past its mouth), 4 a bus' room, 8 the
    // middle of a street
    std::vector<unsigned char> want(N, 0);
    // (end0, end1: a street's own end is flat, its bends are round)
    const auto strip = [&](V2d a, V2d b, double half, unsigned char bit, bool flat, bool end0 = false, bool end1 = false) {
        const V2d d = norm(b - a);
        const double l = len(b - a);
        const int ix0 = (std::max)(0, static_cast<int>(((std::min)(a.x, b.x) - half - x0) / kC)), ix1 = (std::min)(W - 1, static_cast<int>(((std::max)(a.x, b.x) + half - x0) / kC));
        const int iy0 = (std::max)(0, static_cast<int>(((std::min)(a.y, b.y) - half - y0) / kC)), iy1 = (std::min)(H - 1, static_cast<int>(((std::max)(a.y, b.y) + half - y0) / kC));
        for (int iy = iy0; iy <= iy1; ++iy)
            for (int ix = ix0; ix <= ix1; ++ix) {
                const V2d q{x0 + (ix + 0.5) * kC, y0 + (iy + 0.5) * kC};
                const double s = dot(q - a, d);
                if (flat ? s < 0 || s > l || std::fabs(cross(d, q - a)) > half : seg_dist(q, a, b) > half || (end0 && s < 0) || (end1 && s > l)) continue;
                want[static_cast<std::size_t>(iy) * static_cast<std::size_t>(W) + static_cast<std::size_t>(ix)] |= bit;
            }
    };
    for (const auto& w : p.ways)
        for (std::size_t i = 1; i < w.x.size(); ++i) strip({w.x[i - 1], w.y[i - 1]}, {w.x[i], w.y[i]}, w.half - 0.3, 1, false, i == 1, i + 1 == w.x.size());
    // (a street that runs into a ring ends on the ring's middle line, half its own width round: that is not a street over the island)
    if (p.kind == 1 && p.ring_at && !p.dome && p.ring_radius > p.ring_width)
        for (int iy = 0; iy < H; ++iy)
            for (int ix = 0; ix < W; ++ix)
                if (std::hypot(x0 + (ix + 0.5) * kC - p.ring_x, y0 + (iy + 0.5) * kC - p.ring_y) < p.ring_radius - p.ring_width)
                    want[static_cast<std::size_t>(iy) * static_cast<std::size_t>(W) + static_cast<std::size_t>(ix)] = 0;
    for (const auto& w : near_)
        for (std::size_t i = 1; i < w.x.size(); ++i) strip({w.x[i - 1], w.y[i - 1]}, {w.x[i], w.y[i]}, w.half - 0.3, 2, true);
    if (seen)
        for (const auto* l : {&p.ways, &near_})
            for (const auto& w : *l)
                for (std::size_t i = 1; i < w.x.size(); ++i) strip({w.x[i - 1], w.y[i - 1]}, {w.x[i], w.y[i]}, w.half * 0.5, 8, true);
    for (const auto& a : r.arms) {
        const V2d m{a.mouth_x, a.mouth_y}, d{a.dir_x, a.dir_y}, q = right_of(d) * (0.5 * (a.u_l + a.u_r));
        if (!a.median) strip(m + q - d * 0.15, m + q + d * 14, 0.5 * (a.u_r - a.u_l) - 0.3, 2, true);
    }
    const V2d mid{r.cx, r.cy};
    std::map<int, int> links;
    bool told = false; // this link has been counted
    const editor::JunctionPath* before = nullptr;
    for (std::size_t i = 0; i < r.paths.size(); ++i) {
        const auto& q = r.paths[i];
        if (q.typ != 0) continue;
        // (the pieces of a link follow each other; those of a ring belong to none: each stretch of it by itself)
        if (!before || q.first || (!q.from_spline && !q.to_spline) || q.from_spline != before->from_spline || q.to_spline != before->to_spline || q.from_sli != before->from_sli || q.to_sli != before->to_sli) told = false;
        before = &q;
        const auto v = line_of(q, mid);
        for (std::size_t k = 1; k < v.size(); ++k) strip(v[k - 1], v[k], 1.25, 4, false);
        if (q.from_arm >= 0) ++links[q.from_arm];
        if (std::fabs(q.radius) > 0.01 && std::fabs(q.radius) < 5.0 && q.length > 0.8) f.tight += !told, told = true, ++f.bends;
        if (q.first && q.from_arm >= 0) {
            const auto& a = r.arms[static_cast<std::size_t>(q.from_arm)];
            if (dot(dir_of_heading(q.heading_deg), {-a.dir_x, -a.dir_y}) < 0.94) ++f.kink;
        }
    }
    for (std::size_t a = 0; a < r.arms.size(); ++a)
        if (r.arms[a].lanes_in > 0 && !links.count(static_cast<int>(a)) && p.kind == 0) {
            // (a street that meets the end of a one-way one: the map has no way on for it either)
            const auto& ids = r.arms[a].member_ids;
            const auto leaves = [&](const editor::JunctionRoute& t) { return t.from_spline == r.arms[a].spline_id || std::find(ids.begin(), ids.end(), t.from_spline) != ids.end(); };
            if ((p.routes.empty() && p.ways.empty()) || std::any_of(p.routes.begin(), p.routes.end(), leaves)) ++f.none; // (streets known and no route: none may be driven)
        }
    // nothing on them: not reached from outside
    std::vector<int> st;
    std::vector<char> out(N, 0);
    const auto go = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        const auto k = static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x);
        if (out[k] || top[k] >= 0) return;
        out[k] = 1;
        st.push_back(static_cast<int>(k));
    };
    for (int x = 0; x < W; ++x) go(x, 0), go(x, H - 1);
    for (int y = 0; y < H; ++y) go(0, y), go(W - 1, y);
    while (!st.empty()) {
        const int k = st.back();
        st.pop_back();
        go(k % W + 1, k / W), go(k % W - 1, k / W), go(k % W, k / W + 1), go(k % W, k / W - 1);
    }
    std::vector<char> road; // (by 2 x 2 cells)
    const int W2 = (W + 1) / 2, H2 = (H + 1) / 2;
    if (seen && *seen)
        road = seen_road(*seen, {x0, y0}, kC * 2, W2, H2, [&](int x, int y) { return (want[static_cast<std::size_t>(y) * 2 * static_cast<std::size_t>(W) + static_cast<std::size_t>(x) * 2] & 8) != 0; });
    constexpr double kA = kC * kC;
    for (std::size_t k = 0; k < N; ++k) {
        const auto w = want[k] & 7;
        if (top[k] < 0 && !out[k] && !(w & 2)) f.hole += kA;
        if (top[k] != 0 && (w & 4) && !(w & 2)) f.lane += kA;
        if (top[k] == 1 && (w & 2)) f.street += kA;
        if (top[k] != 0 && (w & 1) && !(w & 2)) f.lost += kA;
        if (top[k] == 0 && !w) {
            const std::size_t at = k / static_cast<std::size_t>(W) / 2 * static_cast<std::size_t>(W2) + k % static_cast<std::size_t>(W) / 2;
            (!road.empty() && road[at] ? f.proven : f.extra) += kA;
        }
    }
    return f;
}

bool ring_as_streets(const std::vector<map::SplineInst>& arms, const fs::path& omsi_root, editor::JunctionParams& p, editor::JunctionResult& r, const std::vector<editor::JunctionWay>& beside) {
    if (p.kind != 1) return false;
    const auto f = flaws_of(r, p, beside);
    if (!f.error && f.off <= (r.from_ways ? 2 : 0) && !f.none && f.lane + f.lost < 10) return false;
    auto q = p;
    q.kind = 0;
    q.ways_first = true;
    auto r2 = editor::build_junction(arms, omsi_root, q);
    const auto g = flaws_of(r2, q, beside);
    const auto bad = [](CrossFlaws x) { return x.extra = 0, x.score(); }; // (how much asphalt there is says nothing here)
    if (g.error || (!f.error && bad(g) >= bad(f))) return false;
    p = std::move(q), r = std::move(r2);
    return true;
}

bool bare_walks(const std::vector<map::SplineInst>& arms, const fs::path& omsi_root, editor::JunctionParams& p, editor::JunctionResult& r, const std::vector<editor::JunctionWay>& beside) {
    if (!p.sidewalks || p.kind != 0 || !r.error.empty()) return false;
    const auto f = flaws_of(r, p, beside);
    if (f.error || f.street < 5) return false;
    auto q = p;
    q.sidewalks = q.crossings = false;
    auto r2 = editor::build_junction(arms, omsi_root, q);
    const auto g = flaws_of(r2, q, beside);
    if (g.error || g.score() > f.score() - 5) return false;
    p = std::move(q), r = std::move(r2);
    return true;
}

} // namespace omsi::routegen
