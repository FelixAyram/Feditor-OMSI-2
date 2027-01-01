#include "routegen/forest_shape.hpp"

#include <algorithm>
#include <cmath>

#include "routegen/decor_shapes.hpp"

namespace omsi::routegen {

std::vector<float> wood_cells(const std::vector<float>& h, int n, int cells, double least) {
    std::vector<float> out(static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells), -1.f);
    if (n <= 0 || cells <= 0 || h.size() != static_cast<std::size_t>(n) * static_cast<std::size_t>(n)) return out;
    std::vector<float> v;
    for (int j = 0; j < cells; ++j)
        for (int i = 0; i < cells; ++i) {
            const int x0 = i * n / cells, x1 = (std::max)(x0 + 1, (i + 1) * n / cells), y0 = j * n / cells, y1 = (std::max)(y0 + 1, (j + 1) * n / cells);
            int all = 0, dark = 0;
            v.clear();
            for (int y = y0; y < y1 && y < n; ++y)
                for (int x = x0; x < x1 && x < n; ++x) {
                    const float q = h[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)];
                    ++all, dark += q < 0;
                    if (q >= least) v.push_back(q);
                }
            auto& o = out[static_cast<std::size_t>(j) * static_cast<std::size_t>(cells) + static_cast<std::size_t>(i)];
            if (all == 0 || dark * 2 > all) continue;
            if (static_cast<int>(v.size()) * 2 < all - dark) {
                o = 0;
                continue;
            }
            const auto k = v.begin() + static_cast<std::ptrdiff_t>(v.size() * 3 / 4);
            std::nth_element(v.begin(), k, v.end());
            o = *k;
        }
    return out;
}

void drop_groves(std::vector<float>& cells, int n, int few) {
    if (n <= 0 || cells.size() != static_cast<std::size_t>(n) * static_cast<std::size_t>(n)) return;
    std::vector<char> seen(cells.size(), 0);
    std::vector<int> group;
    for (int s = 0; s < n * n; ++s) {
        if (seen[static_cast<std::size_t>(s)] || cells[static_cast<std::size_t>(s)] <= 0) continue;
        group.assign(1, s);
        seen[static_cast<std::size_t>(s)] = 1;
        bool edge = false;
        for (std::size_t k = 0; k < group.size(); ++k) {
            const int x = group[k] % n, y = group[k] / n;
            edge |= x == 0 || y == 0 || x == n - 1 || y == n - 1;
            for (const auto& [a, b] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                if (x + a < 0 || y + b < 0 || x + a >= n || y + b >= n) continue;
                const int q = (y + b) * n + x + a;
                if (seen[static_cast<std::size_t>(q)] || cells[static_cast<std::size_t>(q)] <= 0) continue;
                seen[static_cast<std::size_t>(q)] = 1, group.push_back(q);
            }
        }
        if (!edge && static_cast<int>(group.size()) < few)
            for (const int q : group) cells[static_cast<std::size_t>(q)] = 0;
    }
}

void keep_far(std::vector<float>& cells, int n, const std::vector<float>& away, double from) {
    const int half = n / 2;
    if (away.size() != static_cast<std::size_t>(half) * static_cast<std::size_t>(half) || cells.size() != static_cast<std::size_t>(n) * static_cast<std::size_t>(n)) return;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (away[static_cast<std::size_t>((std::min)(y / 2, half - 1) * half + (std::min)(x / 2, half - 1))] < from) cells[static_cast<std::size_t>(y * n + x)] = 0;
    drop_groves(cells, n, 16); // (some 500 m2)
}

FarTrees far_trees(const int (&h)[9]) {
    int known = 0, sum = 0, top = 0;
    for (const int v : h)
        if (v >= 0) ++known, sum += v, top = (std::max)(top, v);
    if (known < 5) return {};
    if (sum >= 3 * known) return {FarTrees::wood, (std::clamp)(static_cast<double>(top), 5.0, 32.0)};
    if (top >= 4) return {FarTrees::tree, (std::clamp)(static_cast<double>(top), 4.0, 32.0)};
    return {FarTrees::none, 0};
}

namespace decor {
namespace {

double part_of(std::int64_t x, std::int64_t y, unsigned salt) { // 0..1, the same for the same place
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xffff) / 65535.0;
}

struct P {
    V3 p, n;
};
constexpr double kLeaves = 13.0; // m the picture is wide
// The rows of cells wave about, by a tile's own measure: cells of either size alike; at its edges they are straight.
V2d waved(const Canopy& c, int i, int j) {
    if (c.across <= 0) return {0, 0};
    const auto in = [&](std::int64_t g) { return static_cast<double>(((g % c.across) + c.across) % c.across) / c.across; };
    const double u = in(c.gx + i), v = in(c.gy + j), k = 6.283185307179586;
    const double calm = (std::min)(1.0, 9 * (std::min)({u, 1 - u, v, 1 - v}));
    return V2d{0.6 * std::sin(k * (3 * v + u) + 1.1) + 0.4 * std::sin(k * (8 * v - 3 * u)), 0.6 * std::sin(k * (3 * u - v) + 0.4) + 0.4 * std::sin(k * (7 * u + 4 * v) + 2.0)} * (c.wave * calm);
}
bool fir_at(const Canopy& c, int i, int j) { return part_of(c.gx + i, c.gy + j, 10) * 100 < c.firs; }

} // namespace

int canopy_size(const Canopy& c) {
    const int w = c.n + 2;
    int t = 0;
    for (int j = 1; j <= c.n; ++j)
        for (int i = 1; i <= c.n; ++i) {
            const auto at = [&](int x, int y) { return c.what[static_cast<std::size_t>(y * w + x)]; };
            if (at(i, j) != Canopy::own) continue;
            t += c.full && !fir_at(c, i - 1, j - 1) ? 12 : 4;
            for (const auto q : {at(i - 1, j), at(i + 1, j), at(i, j - 1), at(i, j + 1)}) t += q == Canopy::own ? 0 : q == Canopy::none ? 9 : 2;
        }
    return t;
}

void canopy(o3d::WritableMesh& m, const Canopy& c) {
    begin(m);
    const int w = c.n + 2;
    const auto id = [w](int x, int y) { return static_cast<std::size_t>(y * w + x); };
    if (c.n <= 0 || c.what.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(w) || c.high.size() != c.what.size() || !c.ground) return;
    // A corner of the cells (0..n) between its four: moved a little so that they stand in no rows, lower than the tops round
    // it; at the wood's edge lower still. `out`: the way out of the wood there.
    struct Corner {
        V3 p;
        V2d out{0, 0};
        double high = 0, g = 0;
        bool edge = false, still = false; // still: on the line between two meshes, where nothing may lean out
    };
    std::vector<Corner> corner(static_cast<std::size_t>(c.n + 1) * static_cast<std::size_t>(c.n + 1));
    const auto corner_at = [&](int i, int j) -> Corner& { return corner[static_cast<std::size_t>(j * (c.n + 1) + i)]; };
    for (int j = 0; j <= c.n; ++j)
        for (int i = 0; i <= c.n; ++i) {
            Corner& q = corner_at(i, j);
            double sum = 0, few = 0;
            bool still = false;
            for (int b = 0; b < 2; ++b)
                for (int a = 0; a < 2; ++a) {
                    const auto k = id(i + a, j + b);
                    if (c.what[k] == Canopy::none) {
                        q.edge = true, q.out = q.out + V2d{a - 0.5, b - 0.5};
                        continue;
                    }
                    still |= c.what[k] == Canopy::other;
                    sum += c.high[k], few += 1;
                }
            if (few == 0) continue;
            const std::int64_t gx = c.gx + i, gy = c.gy + j;
            const double r1 = part_of(gx, gy, 1), r2 = part_of(gx, gy, 2), r3 = part_of(gx, gy, 3);
            q.still = still;
            const double off = still ? 0.0 : c.step * 0.6;
            const V2d turn = waved(c, i, j);
            q.p.x = c.x + i * c.step + (r1 - 0.5) * off + turn.x, q.p.y = c.y + j * c.step + (r2 - 0.5) * off + turn.y;
            if (const double l = len(q.out); l > 0.1) q.out = q.out * (1 / l);
            q.high = sum / few;
            q.g = c.ground(q.p.x, q.p.y);
            const double low = c.step > 9 ? 0.1 : 0.0; // (several trees to a cell: less between them)
            q.p.z = q.g + q.high * (q.edge ? 0.42 + 0.24 * r3 : 0.56 + low + 0.26 * r3);
        }
    const auto tri = [&](const P (&t)[3], double u0, double v0) {
        const V3 e{t[1].p.x - t[0].p.x, t[1].p.y - t[0].p.y, t[1].p.z - t[0].p.z}, f{t[2].p.x - t[0].p.x, t[2].p.y - t[0].p.y, t[2].p.z - t[0].p.z};
        const V3 n{e.y * f.z - e.z * f.y, e.z * f.x - e.x * f.z, e.x * f.y - e.y * f.x};
        const double flat = std::sqrt(n.x * n.x + n.y * n.y);
        const bool steep = flat > std::fabs(n.z) * 1.1; // (the picture from the side: from above it would be drawn out)
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        for (const P& q : t) {
            o3d::Vertex v{};
            v.position[0] = static_cast<float>(q.p.x), v.position[1] = static_cast<float>(q.p.y), v.position[2] = static_cast<float>(q.p.z);
            const double l = (std::max)(1e-6, std::sqrt(q.n.x * q.n.x + q.n.y * q.n.y + q.n.z * q.n.z));
            v.normal[0] = static_cast<float>(q.n.x / l), v.normal[1] = static_cast<float>(q.n.y / l), v.normal[2] = static_cast<float>(q.n.z / l);
            v.uv[0] = static_cast<float>((steep ? (q.p.y * n.x - q.p.x * n.y) / flat : q.p.x) / kLeaves + u0), v.uv[1] = static_cast<float>((steep ? -q.p.z : q.p.y) / kLeaves + v0);
            m.vertices.push_back(v);
        }
        m.triangles.push_back({at, at + 1, at + 2, static_cast<std::uint16_t>(kCrown)});
    };
    for (int j = 0; j < c.n; ++j)
        for (int i = 0; i < c.n; ++i) {
            if (c.what[id(i + 1, j + 1)] != Canopy::own) continue;
            const std::int64_t gx = c.gx + i, gy = c.gy + j;
            const double h = c.high[id(i + 1, j + 1)], r1 = part_of(gx, gy, 5), r2 = part_of(gx, gy, 6), r3 = part_of(gx, gy, 7), u0 = part_of(gx, gy, 8), v0 = part_of(gx, gy, 9);
            const bool fir = fir_at(c, i, j), dome = c.full && !fir;
            const Corner* q[4] = {&corner_at(i, j), &corner_at(i + 1, j), &corner_at(i + 1, j + 1), &corner_at(i, j + 1)}; // against the clock
            V3 top{0, 0, 0};
            for (const auto* k : q) top.x += k->p.x / 4, top.y += k->p.y / 4;
            top.x += (r1 - 0.5) * c.step * 0.3, top.y += (r2 - 0.5) * c.step * 0.3;
            top.z = c.ground(top.x, top.y) + h * (fir ? 0.96 + 0.24 * r3 : dome ? 0.86 + 0.22 * r3 : 0.8 + 0.2 * r3); // (four faces to a point: a hill, if it stood as high)
            const P peak{top, {0, 0, 1}};
            // (lit as something round: a crown by itself, dark to its neighbours)
            const auto leaning = [&](V3 p, double up) {
                const double dx = p.x - top.x, dy = p.y - top.y, l = (std::max)(1e-6, std::sqrt(dx * dx + dy * dy));
                const std::int64_t px = std::llround(p.x * 16), py = std::llround(p.y * 16); // (leaves are uneven: so is the light on them)
                return P{p, {dx / l + 0.7 * part_of(px, py, 17) - 0.35, dy / l + 0.7 * part_of(px, py, 18) - 0.35, (fir ? up * 0.7 : up) + (c.step > 9 ? 0.45 : 0.0)}};
            };
            P half[4]; // a dome: halfway down to each side, and still nearly as high as its top
            for (int s = 0; dome && s < 4; ++s) {
                const V3 &a = q[s]->p, &b = q[(s + 1) % 4]->p;
                const double f = 0.6 + 0.14 * part_of(gx * 4 + s, gy, 14), mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
                half[s] = leaning({top.x + (mx - top.x) * f, top.y + (my - top.y) * f, top.z + ((a.z + b.z) / 2 - top.z) * (0.06 + 0.16 * part_of(gx * 4 + s, gy, 15))}, 1.6);
            }
            for (int s = 0; dome && s < 4; ++s) tri({half[s], half[(s + 1) % 4], peak}, u0, v0), tri({half[s], leaning(q[(s + 1) % 4]->p, 0.55), half[(s + 1) % 4]}, u0, v0);
            for (int s = 0; s < 4; ++s) {
                const Corner &a = *q[s], &b = *q[(s + 1) % 4];
                const P& up = dome ? half[s] : peak;
                constexpr int kOut[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
                const auto beyond = c.what[id(i + 1 + kOut[s][0], j + 1 + kOut[s][1])];
                const P pa = leaning(a.p, dome ? 0.55 : 0.75), pb = leaning(b.p, dome ? 0.55 : 0.75);
                if (beyond != Canopy::none) {
                    tri({pa, pb, up}, u0, v0);
                    if (beyond == Canopy::own) continue;
                    // (another mesh goes on from here: no light comes through between the two)
                    const P da{{a.p.x, a.p.y, a.g - c.foot}, pa.n}, db{{b.p.x, b.p.y, b.g - c.foot}, pb.n};
                    tri({da, db, pb}, u0, v0), tri({da, pb, pa}, u0, v0);
                    continue;
                }
                // The edge: its leaves hang out over the ground and go back in below, a bulge for each crown
                const V2d out{static_cast<double>(kOut[s][0]), static_cast<double>(kOut[s][1])};
                const double r4 = part_of(gx * 4 + s, gy, 11), r5 = part_of(gx * 4 + s, gy, 12);
                const V2d mid{(a.p.x + b.p.x) / 2, (a.p.y + b.p.y) / 2};
                const auto put = [&](V2d p, V2d way, double far_, double up, double high, double lean, bool still = false) {
                    const V2d o = p + way * (still ? 0.0 : far_ * c.step);
                    const double g = c.ground(o.x, o.y);
                    return P{{o.x, o.y, up < 0 ? g - c.foot : g + high * up}, {way.x, way.y, lean}};
                };
                const P mt = put(mid, out, 0.10 + 0.08 * r4, 0.58 + 0.2 * r5, h, 0.8);
                const P mb = put(mid, out, 0.26 + 0.14 * r4, 0.26 + 0.1 * r5, h, 0.15), mf = put(mid, out, 0.10, -1, h, -0.45);
                const auto side = [&](const Corner& k, double& r) { return r = part_of(static_cast<std::int64_t>(std::floor(k.p.x * 8)), static_cast<std::int64_t>(std::floor(k.p.y * 8)), 13), V2d{k.p.x, k.p.y}; };
                double ra = 0, rb = 0;
                const V2d ea = side(a, ra), eb = side(b, rb);
                const P ab = put(ea, a.out, 0.10 + 0.14 * ra, 0.22 + 0.1 * ra, a.high, 0.1, a.still), af = put(ea, a.out, 0.03, -1, a.high, -0.45, a.still);
                const P bb = put(eb, b.out, 0.10 + 0.14 * rb, 0.22 + 0.1 * rb, b.high, 0.1, b.still), bf = put(eb, b.out, 0.03, -1, b.high, -0.45, b.still);
                const P at{a.p, {a.out.x, a.out.y, 0.6}}, bt{b.p, {b.out.x, b.out.y, 0.6}};
                tri({pa, mt, up}, u0, v0), tri({mt, pb, up}, u0, v0);
                tri({ab, mb, mt}, u0, v0), tri({ab, mt, at}, u0, v0);
                tri({mb, bb, bt}, u0, v0), tri({mb, bt, mt}, u0, v0);
                tri({af, mf, mb}, u0, v0), tri({af, mb, ab}, u0, v0);
                tri({mf, bf, bb}, u0, v0), tri({mf, bb, mb}, u0, v0);
            }
        }
}

int far_canopy(o3d::WritableMesh& m, Canopy c, const std::function<int(double, double)>& leaves, const std::function<bool(double, double)>& wet, const std::function<bool(double, double)>& ends, int ones) {
    const int w = c.n + 2;
    c.across = c.n, c.wave = 0.6 * c.step;
    c.what.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(w), Canopy::none), c.high.assign(c.what.size(), 0.f);
    struct One {
        double order, x, y, high;
        unsigned seed;
    };
    std::vector<One> alone;
    int dark = 0, on = 0;
    for (int j = 0; j < w; ++j)
        for (int i = 0; i < w; ++i) {
            const bool past = i == 0 || j == 0 || i == w - 1 || j == w - 1;
            const double x = c.x + (i - 0.5) * c.step, y = c.y + (j - 0.5) * c.step;
            int h[9], top = 0;
            for (int k = 0; k < 9; ++k)
                if (h[k] = leaves(x + (k % 3 - 1) * c.step / 3, y + (k / 3 - 1) * c.step / 3); h[k] > h[top]) top = k;
            const auto f = far_trees(h);
            dark += f.what == FarTrees::unknown && !past;
            if (f.what == FarTrees::unknown || f.what == FarTrees::none || wet(x, y)) continue;
            if (f.what == FarTrees::tree) { // (where the highest of its nine is)
                const std::int64_t gx = c.gx + i, gy = c.gy + j;
                if (!past) alone.push_back({part_of(gx, gy, 21), x + (top % 3 - 1) * c.step / 3, y + (top / 3 - 1) * c.step / 3, f.high, static_cast<unsigned>(gx * 7919 + gy)});
                continue;
            }
            if (past && ends(x, y)) continue;
            const auto q = static_cast<std::size_t>(j * w + i);
            c.what[q] = past ? Canopy::other : Canopy::own, c.high[q] = static_cast<float>(f.high), on += !past;
        }
    if (dark * 2 > c.n * c.n) return -1;
    begin(m);
    std::sort(alone.begin(), alone.end(), [](const One& a, const One& b) { return a.order != b.order ? a.order < b.order : a.x != b.x ? a.x < b.x : a.y < b.y; });
    if (static_cast<int>(alone.size()) > ones) alone.resize(static_cast<std::size_t>((std::max)(0, ones))); // (thinned out all over)
    for (const auto& q : alone) wood(m, {q.x, q.y, c.ground(q.x, q.y)}, (std::clamp)(1.2 + 0.22 * q.high, 2.2, 6.0), q.high, q.seed);
    if (on) canopy(m, c);
    return static_cast<int>(alone.size()) + on;
}

} // namespace decor

ForestPlan plan_forest(const std::vector<float>& high, int n, const std::vector<float>& away, const std::vector<float> (&beyond)[4], double side, int firs, int most) {
    using decor::Canopy;
    ForestPlan out;
    const int half = n / 2;
    if (n <= 0 || n % (2 * kForestParts) != 0 || high.size() != static_cast<std::size_t>(n) * static_cast<std::size_t>(n) || away.size() != static_cast<std::size_t>(half) * static_cast<std::size_t>(half)) return out;
    for (const auto& b : beyond)
        if (b.size() != static_cast<std::size_t>(n)) return out;
    if (std::none_of(high.begin(), high.end(), [](float h) { return h > 0; })) return out;
    const auto fine_at = [&](int x, int y) { return high[static_cast<std::size_t>(y * n + x)]; };
    const auto away_at = [&](int x, int y) { return away[static_cast<std::size_t>(y * half + x)]; };
    const auto wide_at = [&](int x, int y) { // four cells as one: at least two of them are wood
        float s = 0;
        int k = 0;
        for (int b = 0; b < 2; ++b)
            for (int a = 0; a < 2; ++a)
                if (const float h = fine_at(2 * x + a, 2 * y + b); h > 0) s += h, ++k;
        return k >= 2 ? s / static_cast<float>(k) : 0.f;
    };
    const auto past = [&](int x, int y, int cells) { // (a cell outside the tile: the neighbour's, of whatever size those are)
        const int k = n / cells, e = x < 0 ? 0 : x >= cells ? 1 : y < 0 ? 2 : 3, along = (std::clamp)(e < 2 ? y : x, 0, cells - 1);
        float h = 0;
        for (int a = 0; a < k; ++a) h = (std::max)(h, beyond[e][static_cast<std::size_t>(along * k + a)]);
        return h;
    };
    struct Cell {
        std::uint8_t what;
        float high;
    };
    // (how far the fine cells go, and the domes)
    for (const auto& [to, domes] : {std::pair{170.0, 100.0}, std::pair{150.0, 80.0}, std::pair{130.0, 65.0}, std::pair{110.0, 0.0}, std::pair{85.0, 0.0}, std::pair{65.0, 0.0}, std::pair{0.0, 0.0}}) {
        out.parts.clear(), out.fine_to = to, out.triangles = 0;
        const auto cell = [&, to = to](int x, int y, bool fine) -> Cell { // as one of that size sees it; `same`: of that size
            const int cells = fine ? n : half;
            if (x < 0 || y < 0 || x >= cells || y >= cells) {
                const float h = past(x, y, cells);
                return h > 0 ? Cell{Canopy::other, h} : Cell{Canopy::none, 0};
            }
            if (fine) {
                if (away_at(x / 2, y / 2) < to) return fine_at(x, y) > 0 ? Cell{Canopy::same, fine_at(x, y)} : Cell{Canopy::none, 0};
                const float h = wide_at(x / 2, y / 2);
                return h > 0 ? Cell{Canopy::other, h} : Cell{Canopy::none, 0};
            }
            if (away_at(x, y) >= to) return wide_at(x, y) > 0 ? Cell{Canopy::same, wide_at(x, y)} : Cell{Canopy::none, 0};
            float h = 0;
            for (int b = 0; b < 2; ++b)
                for (int a = 0; a < 2; ++a) h = (std::max)(h, fine_at(2 * x + a, 2 * y + b));
            return h > 0 ? Cell{Canopy::other, h} : Cell{Canopy::none, 0};
        };
        for (int py = 0; py < kForestParts; ++py)
            for (int px = 0; px < kForestParts; ++px)
                for (const bool fine : {true, false}) {
                    const int m = (fine ? n : half) / kForestParts, w = m + 2, x0 = px * m, y0 = py * m;
                    ForestPlan::Part p;
                    p.px = px, p.py = py, p.c.n = m, p.c.step = side / (fine ? n : half), p.c.x = x0 * p.c.step, p.c.y = y0 * p.c.step;
                    p.c.gx = x0, p.c.gy = y0, p.c.firs = firs, p.c.across = fine ? n : half, p.c.wave = 0.6 * side / half;
                    p.c.what.assign(static_cast<std::size_t>(w * w), Canopy::none), p.c.high.assign(p.c.what.size(), 0.f);
                    bool any = false;
                    for (int y = 0; y < w; ++y)
                        for (int x = 0; x < w; ++x) {
                            auto q = cell(x0 + x - 1, y0 + y - 1, fine);
                            if (q.what == Canopy::same && x > 0 && y > 0 && x <= m && y <= m) {
                                q.what = Canopy::own, any = true;
                                p.c.full |= fine && away_at((x0 + x - 1) / 2, (y0 + y - 1) / 2) < domes;
                            }
                            p.c.what[static_cast<std::size_t>(y * w + x)] = q.what, p.c.high[static_cast<std::size_t>(y * w + x)] = q.high;
                        }
                    if (!any) continue;
                    out.triangles += decor::canopy_size(p.c);
                    out.parts.push_back(std::move(p));
                }
        if (out.triangles <= most) break;
    }
    return out;
}

} // namespace omsi::routegen
