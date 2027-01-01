// Filling stations (fuel_station.hpp): what goes where, their models, and the one sheet of pictures all of a map's have.
#include "routegen/fuel_station.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string_view>

#include "routegen/name_plates.hpp"

namespace omsi::routegen::fuel {
namespace fs = std::filesystem;

// ---- where there is room ----

void Grid::seal() {
    sum.assign(static_cast<std::size_t>(nx + 1) * static_cast<std::size_t>(ny + 1), 0);
    const auto at = [&](int i, int j) -> int& { return sum[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx + 1) + static_cast<std::size_t>(i)]; };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            at(i + 1, j + 1) = at(i, j + 1) + at(i + 1, j) - at(i, j) + (open[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(i)] ? 1 : 0);
}

bool Grid::all_open(double xa, double xb, double ya, double yb) const {
    const auto first = [&](double v, double o) { return static_cast<int>(std::floor((v - o) / step + 0.5 + 1e-6)); };
    const auto last = [&](double v, double o) { return static_cast<int>(std::ceil((v - o) / step + 0.5 - 1e-6)) - 1; };
    const int i0 = first(xa, x0), i1 = last(xb, x0), j0 = first(ya, y0), j1 = last(yb, y0);
    if (i0 < 0 || j0 < 0 || i1 >= nx || j1 >= ny || i1 < i0 || j1 < j0 || sum.empty()) return false;
    const auto at = [&](int i, int j) { return sum[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx + 1) + static_cast<std::size_t>(i)]; };
    return at(i1 + 1, j1 + 1) - at(i0, j1 + 1) - at(i1 + 1, j0) + at(i0, j0) == (i1 - i0 + 1) * (j1 - j0 + 1);
}

namespace {
constexpr double kPitch = 6.6, kAlong = 6.0; // from island to island: side by side, one after the other
constexpr double kDeepRoof = 9.0, kFlatRoof = 7.0, kShopDeep = 6.0;
double roof_long(const Form& f) { return f.deep ? f.islands * kPitch + 0.3 : f.islands * kAlong + 1.2; }
double roof_y(const Form& f) { return f.deep ? 3.5 + kDeepRoof / 2 : 1.5 + kFlatRoof / 2; }
double roof_x(const Form& f) { return f.shop == Shop::beside ? -4.5 : 0.0; }
V2d left_of(V2d d) { return {-d.y, d.x}; }
} // namespace

std::vector<Form> forms() {
    std::vector<Form> v;
    for (int n = 6; n >= 1; --n)
        for (const bool deep : {true, false})
            for (const Shop shop : {Shop::behind, Shop::beside, Shop::none}) {
                if (shop == Shop::behind && !deep) continue;
                Form f;
                f.islands = n, f.deep = deep, f.shop = shop;
                f.wide = (std::max)(12.0, roof_long(f) + 3) + (shop == Shop::beside ? 9 : 0);
                f.back = shop == Shop::behind ? 23.0 : deep ? 15.0 : 10.5;
                v.push_back(f);
            }
    return v;
}

std::vector<Found> search(const Grid& g, const Ask& a) {
    std::vector<Found> v;
    for (const Form& f : forms()) {
        if (f.islands > a.most || (f.shop != Shop::none && !a.shop)) continue;
        Found best;
        bool any = false;
        for (double y = g.y0 - g.step / 2; y + f.back <= g.y0 + (g.ny - 0.5) * g.step + 1e-6; y += g.step)
            for (double x = g.x0 - g.step / 2 + f.wide / 2; x + f.wide / 2 <= g.x0 + (g.nx - 0.5) * g.step + 1e-6; x += g.step) {
                const double away = len(V2d{x + roof_x(f), y + roof_y(f)} - a.want);
                if (away > a.reach) continue;
                const double worth = f.islands + (f.shop != Shop::none ? 2.0 : 0.0) + (f.deep ? 0.7 : 0.0) - away / 10 - y * 0.05;
                if ((any && worth <= best.worth + 1e-9) || !g.all_open(x - f.wide / 2, x + f.wide / 2, y, y + f.back)) continue;
                best.form = f, best.x = x, best.y = y, best.worth = worth, any = true;
            }
        if (any) v.push_back(best);
    }
    std::stable_sort(v.begin(), v.end(), [](const Found& p, const Found& q) { return p.worth > q.worth; });
    return v;
}

std::optional<V2d> sign_room(const Grid& g, V2d want, double reach) {
    std::optional<V2d> best;
    double least = reach;
    for (int i = 0; i < g.nx; ++i) {
        const V2d p{g.x0 + i * g.step, g.y0 - g.step / 2 + 1.5};
        if (const double d = len(p - want); d < least && g.all_open(p.x - 0.7, p.x + 0.7, p.y - 1.5, p.y + 1.5)) least = d, best = p;
    }
    return best;
}

// ---- what stands there ----

Layout arrange(const Found& f) {
    Layout o;
    const Form& k = f.form;
    o.roof = true, o.c = {f.x + roof_x(k), f.y + roof_y(k)}, o.l = roof_long(k), o.w = k.deep ? kDeepRoof : kFlatRoof, o.high = k.deep ? 5.0 : 4.7;
    const double pitch = k.deep ? kPitch : kAlong;
    for (int i = 0; i < k.islands; ++i) o.islands.push_back({{o.c.x + (i - (k.islands - 1) / 2.0) * pitch, o.c.y}, k.deep ? V2d{0, 1} : V2d{1, 0}, k.deep ? 2 : 1});
    if (k.shop == Shop::behind) o.shop = true, o.shop_l = (std::clamp)(k.wide - 3, 8.0, 14.0), o.shop_w = kShopDeep, o.shop_c = {f.x, f.y + k.back - 0.5 - kShopDeep / 2};
    if (k.shop == Shop::beside) o.shop = true, o.shop_l = 8, o.shop_w = kShopDeep, o.shop_c = {f.x + k.wide / 2 - 0.5 - o.shop_l / 2, f.y + k.back - 0.5 - kShopDeep / 2};
    return o;
}

Layout under_roof(V2d c, V2d d, double l, double w, double high) {
    Layout o;
    if (w > l) std::swap(l, w), d = left_of(d);
    o.roof = true, o.c = c, o.d = norm(d), o.l = l, o.w = w, o.high = high;
    const V2d n = left_of(o.d);
    if (w < 6.2) { // one after the other along it
        const int k = (std::clamp)(static_cast<int>((l - 1) / kAlong), 1, 6);
        for (int i = 0; i < k; ++i) o.islands.push_back({c + o.d * ((i - (k - 1) / 2.0) * l / k), o.d, 1});
        return o;
    }
    const int rows = w >= 17 ? 2 : 1, k = (std::clamp)(static_cast<int>(std::lround((l - 0.3) / kPitch)), 1, rows > 1 ? 4 : 6);
    const double deep = w / rows;
    for (int r = 0; r < rows; ++r)
        for (int i = 0; i < k; ++i) o.islands.push_back({c + o.d * ((i - (k - 1) / 2.0) * l / k) + n * ((r - (rows - 1) / 2.0) * deep), n, deep >= 8.2 ? 2 : 1});
    return o;
}

bool in_box(V2d p, V2d c, V2d d, double l, double w, double more) {
    const V2d v = p - c;
    return std::fabs(dot(v, d)) < l / 2 + more && std::fabs(cross(d, v)) < w / 2 + more;
}

double off_band(V2d v, V2d d, double half) { return (len(d) > 0.5 && std::fabs(dot(v, d)) < 4.1 ? std::fabs(cross(d, v)) : len(v)) - half; }

bool any_by(const std::vector<V2d>& them, V2d p, double within) {
    return std::any_of(them.begin(), them.end(), [&](V2d q) { return len(q - p) < within; });
}

bool taken(const Layout& l, V2d p, double more) { return (l.roof && in_box(p, l.c, l.d, l.l, l.w, more)) || (l.shop && in_box(p, l.shop_c, {1, 0}, l.shop_l, l.shop_w, more)); }

// ---- its floor ----

Floor fit_floor(const std::vector<std::pair<V2d, double>>& ground, double& rough) {
    Floor f;
    rough = 0;
    if (ground.empty()) return f;
    const double n = static_cast<double>(ground.size());
    V2d c{};
    double z = 0;
    for (const auto& [p, h] : ground) c = c + p * (1 / n), z += h / n;
    double xx = 0, yy = 0, xy = 0, xz = 0, yz = 0;
    for (const auto& [p, h] : ground) {
        const V2d v = p - c;
        xx += v.x * v.x, yy += v.y * v.y, xy += v.x * v.y, xz += v.x * (h - z), yz += v.y * (h - z);
    }
    if (const double det = xx * yy - xy * xy; det > 1e-6 * (std::max)(1.0, xx * yy)) f.gx = (xz * yy - yz * xy) / det, f.gy = (yz * xx - xz * xy) / det;
    f.z = z - f.gx * c.x - f.gy * c.y;
    double lo = 1e9, hi = -1e9;
    for (const auto& [p, h] : ground) lo = (std::min)(lo, h - f.at(p)), hi = (std::max)(hi, h - f.at(p));
    rough = hi - lo, f.z += hi;
    return f;
}

void settle(std::vector<Strip>& v, const Floor& f, const std::function<double(V2d)>& ground) {
    for (Strip& s : v) {
        if (!s.ok) continue;
        const double apron = (std::min)(1.4, (s.back - s.front) / 2);
        const double y[4] = {s.front, s.front + apron / 2, s.front + apron, s.back};
        for (int i = 0; i < 4; ++i) s.y[i] = y[i], s.z[i] = f.at({s.x, y[i]});
        const auto over = [&](int i, double z) { return (std::max)(z, ground({s.x, y[i]}) + 0.04); };
        s.z[0] = s.street ? s.front_z : over(0, s.z[0]);
        s.z[1] = over(1, (s.z[0] + s.z[2]) / 2);
    }
}

namespace {
// The two strips x is between, and how far from the first
const Strip* between(const std::vector<Strip>& v, double x, double& t) {
    for (std::size_t i = 0; i + 1 < v.size(); ++i)
        if (v[i].ok && v[i + 1].ok && x >= v[i].x - 1e-6 && x <= v[i + 1].x + 1e-6) return t = (std::clamp)((x - v[i].x) / (std::max)(1e-6, v[i + 1].x - v[i].x), 0.0, 1.0), &v[i];
    return nullptr;
}
} // namespace

bool on_plane(const std::vector<Strip>& v, V2d p) {
    double t = 0;
    const Strip* s = between(v, p.x, t);
    return s && p.y >= (std::max)(s[0].y[2], s[1].y[2]) - 1e-6 && p.y <= (std::min)(s[0].y[3], s[1].y[3]) + 1e-6;
}

std::optional<double> street_front(const std::vector<Strip>& v, double x) {
    double t = 0;
    const Strip* s = between(v, x, t);
    if (!s || !s[0].street || !s[1].street || std::fabs(s[0].front - s[1].front) > 2.2) return std::nullopt;
    return s[0].front + (s[1].front - s[0].front) * t;
}

std::optional<V2d> place_sign(const std::vector<Strip>& v, const Layout& l, bool right_first) {
    for (std::size_t k = 0; k < v.size() * 2; ++k) { // from both ends inwards
        const std::size_t i = k / 2;
        const bool right = (k % 2 == 0) == right_first;
        if (i * 2 >= v.size()) break;
        const double x = right ? v[v.size() - 1 - i].x - 0.8 : v[i].x + 0.8;
        const auto y = street_front(v, x);
        if (!y) continue;
        const V2d c{x, *y + 0.5 + kSignWide / 2};
        bool free = true;
        for (const double s : {-1.0, 0.0, 1.0}) free = free && !taken(l, c + V2d{0, s * kSignWide / 2}, 0.45);
        double t = 0;
        const Strip* at = between(v, x, t);
        if (free && at && c.y + kSignWide / 2 < (std::min)(at[0].back, at[1].back)) return c;
    }
    return std::nullopt;
}

std::vector<double> gate_places(const std::vector<Strip>& v, const Layout& l) {
    double lo = 1e9, hi = -1e9;
    for (const Strip& s : v)
        if (s.ok && s.street) lo = (std::min)(lo, s.x), hi = (std::max)(hi, s.x);
    if (hi - lo < 2 * kGateHalf + 0.2) return {};
    const auto off_sign = [&](double x) { // (1.2 m of the sign's own room stay beside it)
        if (!l.sign || std::fabs(x - l.sign_c.x) > kGateHalf + 0.5) return x;
        return l.sign_c.x < (lo + hi) / 2 ? l.sign_c.x + kGateHalf + 0.5 : l.sign_c.x - kGateHalf - 0.5;
    };
    if (hi - lo < 14) return {off_sign((lo + hi) / 2)};
    return {off_sign(lo + 1.2 + kGateHalf), off_sign(hi - 1.2 - kGateHalf)};
}

// ---- the sheet: where each picture is ----
namespace {
constexpr int kSide = 1024;
constexpr const char *kSheet = "f4_nafta.dds", *kNight = "f4_nafta_n.dds", *kConcreteFile = "f4_hormigon.bmp";
struct Cell {
    int x, y, w, h;
};
constexpr Cell band(int c) { return {0, c * 112, 32, 48}; }
constexpr Cell word(int c) { return {32, c * 112, 320, 48}; }
constexpr Cell board(int c) { return {0, c * 112 + 48, 352, 40}; }
constexpr Cell paint(int c) { return {0, c * 112 + 88, 24, 24}; }
constexpr Cell trim(int c) { return {24, c * 112 + 88, 24, 24}; }
constexpr Cell prices(int c) { return {352 + c % 3 * 224, c / 3 * 400, 224, 400}; }
constexpr Cell pump(int c) { return {848 + c % 3 * 56, 800 + c / 3 * 112, 56, 112}; }
constexpr Cell kLitFloor{0, 800, 224, 224}, kFront{224, 800, 400, 128}, kWall{224, 928, 128, 96}, kRoof{352, 928, 128, 96}, kSoffit{624, 800, 224, 224};
enum Plain { pWhite, pGrey, pDark, pBlack, pSteel, pYellow, pRed, pColumn, pKerb, pPlains };
constexpr Cell plain(int p) { return {480 + p % 6 * 24, 928 + p / 6 * 24, 24, 24}; }

struct Livery {
    Rgb main, trim, ink, led;
};
constexpr Livery kLivery[kColours] = {{{0, 112, 116}, {214, 218, 214}, {244, 246, 242}, {255, 196, 60}},  {{122, 38, 48}, {226, 212, 178}, {246, 240, 224}, {255, 92, 64}},
                                      {{46, 60, 84}, {222, 126, 44}, {244, 244, 240}, {240, 244, 248}},   {{40, 94, 66}, {236, 238, 230}, {246, 248, 240}, {255, 196, 60}},
                                      {{190, 130, 38}, {62, 54, 48}, {42, 36, 32}, {255, 176, 48}},        {{94, 88, 102}, {84, 172, 166}, {244, 244, 246}, {120, 240, 170}}};

unsigned stir(unsigned h, unsigned salt) {
    h ^= salt * 0x9E3779B9u, h = (h ^ (h >> 15)) * 0x85EBCA6Bu, h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    return h ^ (h >> 16);
}
double part(unsigned h, unsigned salt) { return stir(h, salt) % 10000 / 10000.0; }

// ---- the models ----
struct P3 {
    double x = 0, y = 0, z = 0;
};
P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
P3 crossed(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double size_of(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
P3 at(V2d p, double z) { return {p.x, p.y, z}; }
struct Uv {
    double u = 0, v = 0;
};
enum Mat : std::uint16_t { mSheet, mConcrete };
enum Level { kNear = 1, kAfar = 2, kBoth = 3 };

// Every face is given as it turns against the clock for who sees it: lower left, lower right, upper right, upper left.
struct Pen {
    Model& to;
    V2d mid;
    double z0 = 0;
    int levels = kBoth;

    void face(Mat mat, const P3 (&p)[4], const Uv (&t)[4]) {
        P3 n = crossed(p[2] - p[0], p[3] - p[1]);
        const double l = size_of(n);
        if (l < 1e-7) return;
        n = n * (1 / l);
        for (int k = 0; k < 2; ++k) {
            if (!(levels >> k & 1)) continue;
            auto& m = to.m[k];
            const auto first = static_cast<std::uint32_t>(m.vertices.size());
            for (int i = 0; i < 4; ++i) {
                o3d::Vertex v{};
                v.position[0] = static_cast<float>(p[i].x - mid.x), v.position[1] = static_cast<float>(p[i].y - mid.y), v.position[2] = static_cast<float>(p[i].z - z0);
                v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
                v.uv[0] = static_cast<float>(t[i].u), v.uv[1] = static_cast<float>(t[i].v);
                m.vertices.push_back(v);
            }
            if (size_of(p[1] - p[0]) > 1e-6 && size_of(p[2] - p[1]) > 1e-6) m.triangles.push_back({first, first + 1, first + 2, mat});
            if (size_of(p[3] - p[2]) > 1e-6 && size_of(p[0] - p[3]) > 1e-6) m.triangles.push_back({first, first + 2, first + 3, mat});
        }
    }
    // v0, v1: the part of the picture's height it shows, from below
    void quad(P3 a, P3 b, P3 c, P3 d, Cell k, double v0 = 0, double v1 = 1) {
        const double l = (k.x + 1.0) / kSide, r = (k.x + k.w - 1.0) / kSide;
        const auto v = [&](double t) { return (k.y + 1 + (1 - t) * (k.h - 2)) / kSide; };
        face(mSheet, {a, b, c, d}, {{l, v(v0)}, {r, v(v0)}, {r, v(v1)}, {l, v(v1)}});
    }
    void concrete(P3 a, P3 b, P3 c, P3 d) { face(mConcrete, {a, b, c, d}, {{a.x / 4, a.y / 4}, {b.x / 4, b.y / 4}, {c.x / 4, c.y / 4}, {d.x / 4, d.y / 4}}); } // (4 m of it a side)
    void skirt(P3 a, P3 b, double down) { // upright under an edge
        const P3 low{0, 0, -down};
        const double l = std::hypot(b.x - a.x, b.y - a.y) / 4;
        face(mConcrete, {a + low, b + low, b, a}, {{0, down / 4}, {l, down / 4}, {l, 0}, {0, 0}});
    }
    // on: its heights are over that floor
    void box(V2d c, V2d d, double hl, double hw, double low, double high, Cell side, Cell top, const Floor* on = nullptr, bool under = false) {
        const V2d n = left_of(d), k[4] = {c - d * hl - n * hw, c + d * hl - n * hw, c + d * hl + n * hw, c - d * hl + n * hw};
        const auto p = [&](int i, double z) { return at(k[i % 4], z + (on ? on->at(k[i % 4]) : 0.0)); };
        for (int i = 0; i < 4; ++i) quad(p(i, low), p(i + 1, low), p(i + 1, high), p(i, high), side);
        quad(p(0, high), p(1, high), p(2, high), p(3, high), top);
        if (under) quad(p(3, low), p(2, low), p(1, low), p(0, low), side);
    }
    void hose(P3 a, P3 b) { // three sides of it
        const P3 d = (b - a) * (1 / (std::max)(1e-6, size_of(b - a)));
        P3 u = crossed(std::fabs(d.z) > 0.9 ? P3{1, 0, 0} : P3{0, 0, 1}, d);
        u = u * (1 / (std::max)(1e-6, size_of(u)));
        const P3 w = crossed(d, u);
        P3 r[3];
        for (int i = 0; i < 3; ++i) r[i] = (u * std::cos(i * 2.0943951) + w * std::sin(i * 2.0943951)) * 0.022;
        for (int i = 0; i < 3; ++i) quad(a + r[i], a + r[(i + 1) % 3], b + r[(i + 1) % 3], b + r[i], plain(pBlack));
    }
};

double strip_z(const Strip& s, double y) {
    for (int i = 0; i < 3; ++i)
        if (y <= s.y[i + 1] || i == 2) return s.z[i] + (s.z[i + 1] - s.z[i]) * (std::clamp)((y - s.y[i]) / (std::max)(1e-6, s.y[i + 1] - s.y[i]), 0.0, 1.0);
    return s.z[3];
}

void draw_pad(Pen& pen, const std::vector<Strip>& v) {
    constexpr double kDown = 0.6;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const Strip& a = v[i];
        if (!a.ok) continue;
        pen.levels = kBoth;
        if (i == 0 || !v[i - 1].ok) pen.skirt({a.x, a.y[3], a.z[3]}, {a.x, a.y[0], a.z[0]}, kDown);
        if (i + 1 == v.size() || !v[i + 1].ok) {
            pen.skirt({a.x, a.y[0], a.z[0]}, {a.x, a.y[3], a.z[3]}, kDown);
            continue;
        }
        const Strip& b = v[i + 1];
        // (a wall's corner comes in between: as far as both go)
        const bool front = std::fabs(a.front - b.front) > 2.2, back = std::fabs(a.back - b.back) > 2.2;
        const double lo = front ? (std::max)(a.front, b.front) : -1e9, hi = back ? (std::min)(a.back, b.back) : 1e9;
        if (front || back)
            if ((std::max)(a.front, b.front) >= (std::min)(a.back, b.back) - 0.1) continue;
        P3 p[4], q[4];
        for (int k = 0; k < 4; ++k) {
            const double ya = (std::clamp)(a.y[k], lo, hi), yb = (std::clamp)(b.y[k], lo, hi);
            p[k] = {a.x, ya, strip_z(a, ya)}, q[k] = {b.x, yb, strip_z(b, yb)};
        }
        pen.levels = kNear;
        for (int k = 0; k < 3; ++k) pen.concrete(p[k], q[k], q[k + 1], p[k + 1]);
        pen.levels = kAfar;
        pen.concrete(p[0], q[0], q[3], p[3]);
        pen.levels = kBoth;
        pen.skirt(p[0], q[0], kDown), pen.skirt(q[3], p[3], kDown);
    }
}

void draw_island(Pen& pen, const Island& o, const Station& s, double top, int c) {
    const V2d n = left_of(o.d);
    const double z = s.floor.at(o.c);
    pen.levels = kNear;
    pen.box(o.c, o.d, o.half(), kIslandHalf, -0.25, 0.15, plain(pKerb), plain(pKerb), &s.floor);
    for (const double e : {-1.0, 1.0}) { // what a car's bumper meets first
        const V2d p = o.c + o.d * (e * (o.half() - 0.16));
        for (const double f : {-0.36, 0.36}) pen.box(p + n * f, o.d, 0.055, 0.055, 0.1, 0.85, plain(pYellow), plain(pYellow), &s.floor);
    }
    const V2d foot = o.c + o.d * (o.pumps > 1 ? 0.0 : 1.0);
    pen.levels = kBoth;
    pen.box(foot, o.d, 0.17, 0.17, z - 0.2, top, plain(pColumn), plain(pColumn));
    pen.levels = kNear;
    pen.box(foot + n * 0.25, o.d, 0.09, 0.08, z + 0.75, z + 1.3, plain(pRed), plain(pRed)); // (an extinguisher)
    for (int i = 0; i < o.pumps; ++i) {
        const V2d p = o.c + o.d * (o.pumps > 1 ? (i ? 1.45 : -1.45) : -0.4);
        const double b = s.floor.at(p) + 0.13;
        constexpr double hl = 0.46, hw = 0.27, tall = 1.84;
        const auto corner = [&](double u, double v, double h) { return at(p + o.d * u + n * v, b + h); };
        pen.levels = kBoth;
        pen.quad(corner(-hl, -hw, 0), corner(hl, -hw, 0), corner(hl, -hw, tall), corner(-hl, -hw, tall), pump(c));
        pen.quad(corner(hl, hw, 0), corner(-hl, hw, 0), corner(-hl, hw, tall), corner(hl, hw, tall), pump(c));
        pen.quad(corner(hl, -hw, 0), corner(hl, hw, 0), corner(hl, hw, tall), corner(hl, -hw, tall), plain(pGrey));
        pen.quad(corner(-hl, hw, 0), corner(-hl, -hw, 0), corner(-hl, -hw, tall), corner(-hl, hw, tall), plain(pGrey));
        pen.box(p, o.d, hl + 0.03, hw + 0.03, b + tall, b + tall + 0.14, paint(c), paint(c));
        pen.levels = kNear;
        for (const double e : {-1.0, 1.0}) { // from its head down in a loop and up to the nozzle
            const P3 x = corner(e * hl, e * 0.12, 1.66), y = corner(e * (hl + 0.16), e * 0.16, 0.5), w = corner(e * (hl + 0.03), -e * 0.1, 0.98);
            pen.hose(x, y), pen.hose(y, w);
        }
    }
}

void draw_roof(Pen& pen, const Station& s, double z, int c) {
    const Layout& l = s.l;
    const V2d n = left_of(l.d);
    const auto p = [&](double u, double v, double h) { return at(l.c + l.d * u + n * v, z + h); };
    const double hl = l.l / 2, hw = l.w / 2;
    pen.levels = kBoth;
    pen.quad(p(-hl, -hw, kFascia), p(hl, -hw, kFascia), p(hl, hw, kFascia), p(-hl, hw, kFascia), kRoof);
    const int nl = (std::max)(1, static_cast<int>(std::lround(l.l / kPitch))), nw = (std::max)(1, static_cast<int>(std::lround(l.w / 9)));
    for (int i = 0; i < nl; ++i)
        for (int j = 0; j < nw; ++j) {
            const double u0 = -hl + l.l * i / nl, u1 = -hl + l.l * (i + 1) / nl, v0 = -hw + l.w * j / nw, v1 = -hw + l.w * (j + 1) / nw;
            pen.levels = kBoth;
            pen.quad(p(u0, v1, 0), p(u1, v1, 0), p(u1, v0, 0), p(u0, v0, 0), kSoffit);
            pen.levels = kNear; // what it lights
            for (int k = 0; k < 2; ++k) {
                const double a = v0 + (v1 - v0) * k / 2, b = v0 + (v1 - v0) * (k + 1) / 2;
                const V2d q[4] = {l.c + l.d * u0 + n * a, l.c + l.d * u1 + n * a, l.c + l.d * u1 + n * b, l.c + l.d * u0 + n * b};
                if (!std::all_of(std::begin(q), std::end(q), [&](V2d o) { return on_plane(s.pad, o); })) continue;
                const auto f = [&](V2d o) { return at(o, s.floor.at(o) + 0.03); };
                pen.quad(f(q[0]), f(q[1]), f(q[2]), f(q[3]), kLitFloor, k * 0.5, k * 0.5 + 0.5);
            }
        }
    pen.levels = kBoth;
    const V2d k[4] = {{-hl, -hw}, {hl, -hw}, {hl, hw}, {-hl, hw}};
    for (int i = 0; i < 4; ++i) { // its edge, the word in the middle of it
        const V2d a = k[i], b = k[(i + 1) % 4];
        const double whole = len(b - a), w = kFascia * 320 / 48;
        const auto piece = [&](double s0, double s1, Cell g) {
            const V2d u = a + (b - a) * (s0 / whole), v = a + (b - a) * (s1 / whole);
            pen.quad(p(u.x, u.y, -0.05), p(v.x, v.y, -0.05), p(v.x, v.y, kFascia + 0.05), p(u.x, u.y, kFascia + 0.05), g);
        };
        if (whole < w + 0.5) piece(0, whole, band(c));
        else piece(0, (whole - w) / 2, band(c)), piece((whole - w) / 2, (whole + w) / 2, word(c)), piece((whole + w) / 2, whole, band(c));
    }
}

void draw_sign(Pen& pen, V2d c, double z, int k) {
    constexpr double low = 1.5, high = low + kSignWide * 400 / 224, half = kSignWide / 2, thick = 0.13;
    const V2d d{0, 1};
    pen.levels = kBoth;
    for (const double e : {-0.72, 0.72}) pen.box(c + d * e, d, 0.07, 0.07, z - 0.3, z + low, plain(pSteel), plain(pSteel));
    pen.quad({c.x + thick, c.y - half, z + low}, {c.x + thick, c.y + half, z + low}, {c.x + thick, c.y + half, z + high}, {c.x + thick, c.y - half, z + high}, prices(k));
    pen.quad({c.x - thick, c.y + half, z + low}, {c.x - thick, c.y - half, z + low}, {c.x - thick, c.y - half, z + high}, {c.x - thick, c.y + half, z + high}, prices(k));
    pen.quad({c.x - thick, c.y - half, z + low}, {c.x + thick, c.y - half, z + low}, {c.x + thick, c.y - half, z + high}, {c.x - thick, c.y - half, z + high}, paint(k));
    pen.quad({c.x + thick, c.y + half, z + low}, {c.x - thick, c.y + half, z + low}, {c.x - thick, c.y + half, z + high}, {c.x + thick, c.y + half, z + high}, paint(k));
    pen.box(c, d, half + 0.05, thick + 0.04, z + high, z + high + 0.1, trim(k), trim(k));
    pen.quad({c.x - thick, c.y + half, z + low}, {c.x + thick, c.y + half, z + low}, {c.x + thick, c.y - half, z + low}, {c.x - thick, c.y - half, z + low}, plain(pDark));
    pen.levels = kNear;
    pen.box(c, d, 1.0, 0.25, z - 0.3, z + 0.16, plain(pKerb), plain(pKerb));
}

void draw_shop(Pen& pen, const Station& s, int c) {
    const Layout& l = s.l;
    const double x0 = l.shop_c.x - l.shop_l / 2, x1 = l.shop_c.x + l.shop_l / 2, y0 = l.shop_c.y - l.shop_w / 2, y1 = l.shop_c.y + l.shop_w / 2;
    double z = -1e9, low = 1e9;
    for (const V2d p : {V2d{x0, y0}, V2d{x1, y0}, V2d{x1, y1}, V2d{x0, y1}}) z = (std::max)(z, s.floor.at(p) + 0.03), low = (std::min)(low, s.floor.at(p) - 0.4);
    constexpr double pane = 2.8, high = 3.9;
    pen.levels = kBoth;
    pen.quad({x1, y0, low}, {x1, y1, low}, {x1, y1, z + high}, {x1, y0, z + high}, kWall), pen.quad({x0, y1, low}, {x0, y0, low}, {x0, y0, z + high}, {x0, y1, z + high}, kWall);
    pen.quad({x1, y1, low}, {x0, y1, low}, {x0, y1, z + high}, {x1, y1, z + high}, kWall), pen.quad({x0, y0, z + pane}, {x1, y0, z + pane}, {x1, y0, z + high}, {x0, y0, z + high}, kWall);
    pen.quad({x0, y0, low}, {x1, y0, low}, {x1, y0, z}, {x0, y0, z}, plain(pKerb));
    pen.quad({x0, y0, z + high}, {x1, y0, z + high}, {x1, y1, z + high}, {x0, y1, z + high}, kRoof);
    const int n = (std::max)(1, static_cast<int>(std::lround(l.shop_l / 7)));
    for (int i = 0; i < n; ++i) {
        const double a = x0 + l.shop_l * i / n, b = x0 + l.shop_l * (i + 1) / n;
        pen.quad({a, y0, z}, {b, y0, z}, {b, y0, z + pane}, {a, y0, z + pane}, kFront);
    }
    // the board over it, a hand out from the wall
    const double wide = (std::min)(6.6, l.shop_l), m = l.shop_c.x, y = y0 - 0.3, b0 = z + pane + 0.05, b1 = b0 + 0.75;
    const auto piece = [&](double a, double b, Cell g) { pen.quad({a, y, b0}, {b, y, b0}, {b, y, b1}, {a, y, b1}, g); };
    if (l.shop_l > wide + 0.1) piece(x0, m - wide / 2, paint(c)), piece(m + wide / 2, x1, paint(c));
    piece(m - wide / 2, m + wide / 2, board(c));
    pen.quad({x0, y, b1}, {x1, y, b1}, {x1, y0, b1}, {x0, y0, b1}, paint(c)), pen.quad({x0, y0, b0}, {x1, y0, b0}, {x1, y, b0}, {x0, y, b0}, plain(pColumn));
    pen.quad({x0, y0, b0}, {x0, y, b0}, {x0, y, b1}, {x0, y0, b1}, paint(c)), pen.quad({x1, y, b0}, {x1, y0, b0}, {x1, y0, b1}, {x1, y, b1}, paint(c));
    pen.levels = kNear;
    pen.box({x0 + 1.5, l.shop_c.y + 0.6}, {1, 0}, 0.55, 0.4, z + high, z + high + 0.7, plain(pSteel), plain(pGrey)); // the air conditioner
    pen.box({x1 - 0.75, y0 - 0.38}, {1, 0}, 0.5, 0.32, z - 0.1, z + 1.15, plain(pWhite), plain(pGrey));               // the ice
}
} // namespace

void draw(Model& m, const Station& s) {
    Pen pen{m, s.mid, s.z0};
    const int c = static_cast<int>(stir(s.seed, 1) % static_cast<unsigned>(kColours));
    draw_pad(pen, s.pad);
    pen.levels = kBoth;
    for (const Gate& g : s.gates) {
        const auto a = [&](const V2d (&p)[2], const double (&z)[2], int i) { return at(p[i], z[i]); };
        pen.concrete(a(g.kerb, g.zk, 0), a(g.kerb, g.zk, 1), a(g.in, g.zi, 1), a(g.in, g.zi, 0));
        pen.concrete(a(g.lip, g.zl, 0), a(g.lip, g.zl, 1), a(g.kerb, g.zk, 1), a(g.kerb, g.zk, 0));
    }
    if (s.l.roof) {
        const V2d n = left_of(s.l.d);
        double top = -1e9; // (level, as high over the highest place under it)
        for (const double u : {-0.5, 0.5})
            for (const double v : {-0.5, 0.5}) top = (std::max)(top, s.floor.at(s.l.c + s.l.d * (u * s.l.l) + n * (v * s.l.w)) + s.l.high);
        draw_roof(pen, s, top, c);
        for (const Island& o : s.l.islands) draw_island(pen, o, s, top, c);
    }
    if (s.l.shop) draw_shop(pen, s, c);
    if (s.l.sign) draw_sign(pen, s.l.sign_c, s.floor.at(s.l.sign_c), c);
}

// ---- as the country has it ----
namespace {
bool one_of(const std::string& cc, std::initializer_list<const char*> v) {
    return std::any_of(v.begin(), v.end(), [&](const char* q) { return cc == q; });
}
} // namespace

Words words_of(const std::string& cc) {
    if (one_of(cc, {"AR", "UY", "PY"})) return {"NAFTA", "KIOSCO"};
    if (cc == "CL") return {"BENCINA", "TIENDA"};
    if (one_of(cc, {"ES", "MX", "PE", "CO", "VE", "EC", "BO", "CR", "PA", "GT", "HN", "SV", "NI", "DO", "CU"})) return {"GASOLINA", "TIENDA"};
    if (cc == "BR" || cc == "PT") return {"GASOLINA", "LOJA"};
    if (cc == "IT" || cc == "SM") return {"CARBURANTI", "BAR"};
    if (one_of(cc, {"FR", "MC", "LU"})) return {"CARBURANTS", "BOUTIQUE"};
    if (one_of(cc, {"DE", "AT", "CH", "LI"})) return {"TANKSTELLE", "SHOP"};
    if (cc == "NL" || cc == "BE") return {"TANKSTATION", "SHOP"};
    if (cc == "US") return {"GAS", "FOOD MART"};
    if (cc == "PL") return {"PALIWA", "SKLEP"};
    if (cc == "CZ" || cc == "SK") return {"BENZÍN", "OBCHOD"};
    if (cc == "HU") return {"BENZINKÚT", "SHOP"};
    if (cc == "RO" || cc == "MD") return {"BENZINĂRIE", "MAGAZIN"};
    if (one_of(cc, {"RS", "HR", "BA", "SI", "ME", "MK"})) return {"BENZIN", "SHOP"};
    if (cc == "BG") return {"БЕНЗИН", "МАГАЗИН"};
    if (one_of(cc, {"RU", "BY", "KZ", "UA"})) return {"АЗС", "МАГАЗИН"};
    if (cc == "GR" || cc == "CY") return {"ΒΕΝΖΙΝΗ", "ΚΑΤΑΣΤΗΜΑ"};
    if (cc == "TR") return {"AKARYAKIT", "MARKET"};
    if (one_of(cc, {"SE", "NO"})) return {"BENSIN", "KIOSK"};
    if (cc == "DK") return {"BENZIN", "KIOSK"};
    if (cc == "FI") return {"BENSIINI", "KIOSKI"};
    if (cc == "CN") return {"加油站", "便利店"};
    if (cc == "TW" || cc == "HK" || cc == "MO") return {"加油站", "便利店"};
    if (cc == "JP") return {"ガソリン", "売店"};
    if (cc == "KR") return {"주유소", "편의점"};
    if (cc == "ID") return {"BENSIN", "TOKO"};
    return {"FUEL", "SHOP"};
}

std::vector<Price> prices_of(const std::string& cc, unsigned seed) {
    struct Row {
        const char* of;
        double lo, hi;
        int digits;
        bool comma;
    };
    // (about what it cost when this was written: nobody checks the change)
    static const Row kRows[] = {{"AR", 1290, 1690, 0, false},      {"UY", 74, 82, 2, true},          {"CL", 1190, 1390, 0, false}, {"PY", 7200, 8900, 0, false},
                                {"BR", 5.79, 6.59, 2, true},       {"MX", 23.4, 26.9, 2, false},     {"US", 2.99, 4.29, 2, false}, {"CA", 1.429, 1.739, 3, false},
                                {"GB", 134.9, 147.9, 1, false},    {"AU NZ", 175.9, 209.9, 1, false}, {"JP", 166, 186, 0, false}, {"KR", 1610, 1790, 0, false},
                                {"CN", 7.4, 8.9, 2, false},        {"HK", 22.4, 26.3, 2, false},     {"TW", 28.4, 31.9, 1, false}, {"PL", 5.89, 6.69, 2, true},
                                {"CZ", 34.9, 39.5, 2, true},       {"HU", 579, 639, 1, true},        {"SE NO DK", 14.5, 19.9, 2, true}, {"CH", 1.69, 1.95, 2, false},
                                {"TR", 42, 49, 2, true},           {"RU BY UA", 52, 64, 2, true}, {"IN", 92, 107, 2, false}, {"RO", 7.1, 8.1, 2, true}};
    Row r{"", 1.559, 1.919, 3, true}; // the euro's
    for (const Row& q : kRows)
        if (cc.size() == 2 && std::string_view(q.of).find(cc) != std::string_view::npos) r = q;
    std::vector<std::string> names{"95", "98", "DIESEL", "LPG"};
    if (one_of(cc, {"AR", "UY", "PY"})) names = {"SUPER", "PREMIUM", "DIESEL", "GNC"};
    else if (one_of(cc, {"ES", "CL"})) names = {"95", "98", "DIÉSEL"};
    else if (cc == "MX") names = {"REGULAR", "PREMIUM", "DIÉSEL"};
    else if (cc == "BR") names = {"COMUM", "ADITIVADA", "ETANOL", "DIESEL"};
    else if (cc == "IT") names = {"BENZINA", "DIESEL", "GPL"};
    else if (cc == "FR") names = {"SP95", "SP98", "GAZOLE"};
    else if (cc == "DE" || cc == "AT") names = {"SUPER E10", "SUPER", "DIESEL"};
    else if (cc == "GB" || cc == "IE") names = {"UNLEADED", "DIESEL"};
    else if (cc == "US" || cc == "CA") names = {"REGULAR", "PLUS", "PREMIUM", "DIESEL"};
    else if (cc == "CN") names = {"92", "95", "98", "0"};
    else if (cc == "JP") names = {"レギュラー", "ハイオク", "軽油"};
    std::vector<Price> v;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const bool gas = names[i] == "GNC" || names[i] == "LPG" || names[i] == "GPL" || names[i] == "ETANOL";
        const double base = r.lo + (r.hi - r.lo) * 0.6 * part(seed, 7), step = (r.hi - r.lo) * (0.08 + 0.32 * part(seed, 20 + static_cast<unsigned>(i)));
        char b[32];
        std::snprintf(b, sizeof(b), "%.*f", r.digits, gas ? base * 0.52 : base + (i ? step : 0.0));
        std::string much = b;
        for (char& c : much)
            if (c == '.' && r.comma) c = ',';
        v.push_back({names[i], much});
    }
    return v;
}

// ---- the sheet ----
namespace {
struct Sheet {
    Image day, night;
    static Image blank(Rgb c) {
        Image im;
        im.w = im.h = kSide;
        im.bgr.resize(static_cast<std::size_t>(kSide) * kSide * 3);
        for (std::size_t i = 0; i < im.bgr.size(); i += 3) im.bgr[i] = static_cast<std::uint8_t>(c.b), im.bgr[i + 1] = static_cast<std::uint8_t>(c.g), im.bgr[i + 2] = static_cast<std::uint8_t>(c.r);
        return im;
    }
    Sheet() : day(blank({128, 128, 128})), night(blank({0, 0, 0})) {}
    static void set(Image& im, int x, int y, Rgb c, double k = 1) {
        if (x < 0 || y < 0 || x >= im.w || y >= im.h) return;
        auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
        const auto q = [k](float v) { return static_cast<std::uint8_t>((std::clamp)(v * k, 0.0, 255.0)); };
        p[0] = q(c.b), p[1] = q(c.g), p[2] = q(c.r);
    }
    void fill(int x0, int y0, int x1, int y1, Rgb c) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) set(day, x, y, c);
    }
    void fill(Cell c, Rgb q) { fill(c.x, c.y, c.x + c.w, c.y + c.h, q); }
    void glow(Cell c, double k) { // seen at night as by day, so bright
        for (int y = c.y; y < c.y + c.h; ++y)
            for (int x = c.x; x < c.x + c.w; ++x) set(night, x, y, day.at(x, y), k);
    }
};
double speck(int x, int y, unsigned s) { return stir(static_cast<unsigned>(x) * 7919u + static_cast<unsigned>(y) * 104729u, s) % 1000 / 1000.0 - 0.5; }
Rgb lit(Rgb c, double k) { return {static_cast<float>(c.r * k), static_cast<float>(c.g * k), static_cast<float>(c.b * k)}; }

void write_word(Image& im, int x, int y, int w, int h, const std::string& s, const char* other, Rgb ink, const std::string& cc) {
    if (!fit_text(im, x, y, w, h, s, ink, Letters::bold, 0, cc)) (void)fit_text(im, x, y, w, h, other, ink, Letters::bold); // (no letters for it on this computer)
}

void paint_livery(Sheet& s, int c, const Words& words, const std::string& cc) {
    const Livery& l = kLivery[c];
    // the roof's edge, and the same with the word
    for (const Cell k : {band(c), word(c)}) s.fill(k, l.main), s.fill(k.x, k.y, k.x + k.w, k.y + 3, lit(l.main, 0.7)), s.fill(k.x, k.y + 35, k.x + k.w, k.y + 43, l.trim);
    const Cell w = word(c), b = board(c), p = prices(c), q = pump(c);
    write_word(s.day, w.x + 8, w.y + 8, w.w - 16, 21, words.fuel, "FUEL", l.ink, cc);
    s.glow(band(c), 0.75), s.glow(w, 0.85);
    s.fill(b, l.main), s.fill(b.x, b.y + b.h - 5, b.x + b.w, b.y + b.h, l.trim);
    write_word(s.day, b.x + 12, b.y + 8, b.w - 24, 19, words.shop, "SHOP", l.ink, cc);
    s.glow(b, 0.85);
    s.fill(paint(c), l.main), s.fill(trim(c), l.trim), s.glow(paint(c), 0.45), s.glow(trim(c), 0.45);
    // the prices
    s.fill(p, l.trim), s.fill(p.x + 5, p.y + 5, p.x + p.w - 5, p.y + p.h - 5, l.main);
    write_word(s.day, p.x + 14, p.y + 36, p.w - 28, 40, words.fuel, "FUEL", l.ink, cc);
    const auto v = prices_of(cc, static_cast<unsigned>(c) * 131u + 17u);
    const int top = p.y + 110, room = p.h - 110 - 12, each = room / (std::max)(1, static_cast<int>(v.size()));
    for (std::size_t i = 0; i < v.size(); ++i) {
        const int y = top + static_cast<int>(i) * each;
        s.fill(p.x + 12, y, p.x + p.w - 12, y + each - 6, {22, 24, 28});
        (void)fit_text(s.day, p.x + 18, y + (each - 6) / 2 - 8, 82, 16, v[i].what, {232, 234, 234}, Letters::bold, -1, cc);
        (void)fit_text(s.day, p.x + 108, y + (each - 6) / 2 - 15, 98, 30, v[i].much, l.led, Letters::bold, 1);
    }
    s.glow(p, 0.95);
    // a pump's front
    s.fill(q, {224, 226, 224}), s.fill(q.x, q.y, q.x + q.w, q.y + 17, l.main), s.fill(q.x, q.y + 17, q.x + q.w, q.y + 20, l.trim);
    s.fill(q.x + 6, q.y + 25, q.x + q.w - 6, q.y + 50, {18, 22, 24});
    for (int i = 0; i < 2; ++i) (void)fit_text(s.day, q.x + 9, q.y + 28 + i * 11, q.w - 18, 8, v[static_cast<std::size_t>(i) % v.size()].much, {150, 224, 160}, Letters::bold, 1);
    constexpr Rgb kNozzle[3] = {{44, 118, 70}, {36, 78, 140}, {34, 34, 36}};
    for (int i = 0; i < 3; ++i) {
        const int x = q.x + 7 + i * 15;
        s.fill(x, q.y + 57, x + 12, q.y + 88, {178, 182, 182}), s.fill(x + 3, q.y + 60, x + 9, q.y + 80, kNozzle[i]), s.fill(x + 4, q.y + 80, x + 7, q.y + 86, {30, 30, 32});
    }
    s.fill(q.x, q.y + q.h - 12, q.x + q.w, q.y + q.h, {74, 76, 78});
    s.glow(q, 0.45);
}

void paint_ground(Sheet& s) { // 6.6 m along the roof, 9 m across: slabs, what has dripped on them, the channel round it
    const Cell c = kLitFloor;
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const double u = (x + 0.5) / c.w, v = (y + 0.5) / c.h;
            double k = 1 + 0.10 * speck(x, y, 3) + 0.07 * speck(x / 9, y / 9, 4);
            if (x % 112 < 1 || y % 75 < 1) k *= 0.8;
            for (unsigned i = 0; i < 9; ++i) { // where the engines stand, to both sides of the island
                const double ox = i % 2 ? 0.12 + 0.14 * part(i, 31) : 0.74 + 0.14 * part(i, 31), oy = 0.12 + 0.76 * part(i, 32), r = 0.018 + 0.035 * part(i, 33);
                if (const double d = std::hypot((u - ox) * 0.73, v - oy) / r; d < 1) k *= 1 - 0.32 * (1 - d * d);
            }
            if (v < 0.022 || v > 0.978) k *= y % 2 ? 0.45 : 0.62;
            const Rgb q = lit({160, 158, 151}, k);
            Sheet::set(s.day, c.x + x, c.y + y, q);
            const double e = 2 * v - 1;
            Sheet::set(s.night, c.x + x, c.y + y, {q.r, q.g * 0.98f, q.b * 0.93f}, 0.72 * (1 - 0.6 * e * e)); // (bright under it, less towards its edge)
        }
    const Cell f = kSoffit;
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) {
            const bool seam = x % 28 < 1;
            double near_ = 1e9; // to the nearest lamp
            for (const int lx : {56, 168})
                for (const int ly : {40, 112, 184}) near_ = (std::min)(near_, std::hypot((std::max)(0, std::abs(x - lx) - 15), (std::max)(0, std::abs(y - ly) - 10)));
            const bool lamp = near_ < 0.5, rim = !lamp && near_ < 3;
            const Rgb q = lamp ? Rgb{252, 252, 246} : rim ? Rgb{150, 152, 152} : lit({222, 224, 222}, (seam ? 0.84 : 1.0) + 0.03 * speck(x, y, 5));
            Sheet::set(s.day, f.x + x, f.y + y, q), Sheet::set(s.night, f.x + x, f.y + y, q, lamp ? 1.0 : 0.38 + 0.3 / (1 + near_ / 9));
        }
}

void paint_shop(Sheet& s) {
    const Cell c = kFront; // 7 m: a door in two leaves between windows, the shelves behind them
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const int pane = x / 50, in = x % 50;
            const bool door = pane == 3 || pane == 4;
            Rgb q{58, 62, 64};
            const bool frame = in < 2 || in > 47 || y < 5 || (!door && y > 112) || (door && y > 123);
            if (frame) q = !door && y > 114 ? Rgb{146, 144, 138} : Rgb{66, 70, 72};
            else {
                q = {206, 198, 176}; // the far wall, lit
                if (y < 24) q = {236, 232, 216};
                if (!door && y > 38) { // goods on their boards
                    const int row = (y - 38) / 15, up = (y - 38) % 15;
                    const unsigned h = stir(static_cast<unsigned>(x / 5 + 100 * row), 41);
                    constexpr Rgb kGoods[6] = {{186, 62, 50}, {222, 176, 62}, {58, 112, 150}, {80, 134, 78}, {226, 222, 210}, {136, 84, 120}};
                    q = up > 12 ? Rgb{120, 116, 106} : up < 2 + static_cast<int>(h % 4) ? Rgb{92, 86, 78} : lit(kGoods[h / 7 % 6], x % 5 == 0 ? 0.6 : 0.9);
                }
                if (door && y > 70) q = {164, 156, 138};
                if (door && y > 58 && y < 62) q = {236, 236, 232}; // (so that nobody runs into it)
                if ((x + y / 2) % 130 < 16) q = lit(q, 1.13);
            }
            Sheet::set(s.day, c.x + x, c.y + y, lit(q, 0.92)), Sheet::set(s.night, c.x + x, c.y + y, q, frame ? 0.25 : 0.95);
        }
    for (int y = 0; y < kWall.h; ++y)
        for (int x = 0; x < kWall.w; ++x) Sheet::set(s.day, kWall.x + x, kWall.y + y, lit({214, 210, 200}, 1 + 0.05 * speck(x, y, 6) + 0.04 * speck(x / 11, y / 17, 7) - (y > 86 ? 0.14 : 0.0)));
    for (int y = 0; y < kRoof.h; ++y)
        for (int x = 0; x < kRoof.w; ++x) Sheet::set(s.day, kRoof.x + x, kRoof.y + y, lit({168, 170, 168}, (x % 16 < 1 ? 0.84 : 1.0) + 0.06 * speck(x, y, 8) + 0.06 * speck(x / 13, y / 13, 9)));
    constexpr Rgb kPlain[pPlains] = {{236, 238, 236}, {196, 200, 200}, {62, 64, 66}, {24, 24, 26}, {142, 146, 148}, {226, 186, 40}, {184, 40, 34}, {230, 232, 228}, {176, 174, 166}};
    for (int i = 0; i < pPlains; ++i) s.fill(plain(i), kPlain[i]);
    for (const int i : {int{pColumn}, int{pKerb}, int{pYellow}, int{pGrey}}) s.glow(plain(i), 0.4); // (they stand in the light)
}
} // namespace

bool write_pictures(const fs::path& dir, const std::string& cc) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!fs::exists(dir / kConcreteFile, ec) && !write_concrete(dir)) return false;
    if (fs::exists(dir / kSheet, ec) && fs::exists(dir / kNight, ec)) return true;
    Sheet s;
    const Words w = words_of(cc);
    paint_ground(s), paint_shop(s);
    for (int c = 0; c < kColours; ++c) paint_livery(s, c, w, cc);
    return save_dds(dir / kNight, half_image(s.night, kSide / 2)) && save_dds(dir / kSheet, s.day);
}

bool write(const fs::path& dir, const std::string& stem, Model&& model) {
    std::error_code ec;
    if (model.m[0].triangles.empty() || model.m[1].triangles.empty()) return false;
    fs::create_directories(dir / "model", ec);
    double reach = 0;
    for (const auto& v : model.m[0].vertices) reach = (std::max)(reach, std::hypot(static_cast<double>(v.position[0]), static_cast<double>(v.position[1]), static_cast<double>(v.position[2])));
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * reach / ((reach + 150) * 1.047)); // (its size on the screen from 150 m past its end, of 60 degrees)
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n";
    for (int level = 0; level < 2; ++level) {
        auto& m = model.m[level];
        m.z_up = true;
        const bool floor = std::any_of(m.triangles.begin(), m.triangles.end(), [](const auto& t) { return t.material == mConcrete; });
        for (const char* t : {kSheet, kConcreteFile}) {
            if (t == kConcreteFile && !floor) continue;
            o3d::Material mt{};
            for (float& d : mt.fixed.diffuse) d = 1.f;
            mt.fixed.power = 5.f, mt.texture = t;
            m.materials.push_back(mt);
        }
        const std::string file = stem + (level ? "_1.o3d" : ".o3d");
        if (!o3d::write_o3d_file(dir / "model" / file, m)) return false;
        o << "[LOD]\n" << (level ? "0" : near_) << "\n\n[mesh]\n" << file << "\n\n[matl]\n" << kSheet << "\n0\n\n[matl_nightmap]\n" << kNight << "\n\n";
    }
    o << "[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::fuel
