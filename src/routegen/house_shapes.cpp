#include "routegen/house_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>

#include "routegen/fronts.hpp"
#include "routegen/rooftop.hpp"
#include "routegen/tall_fronts.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
// ---- the sheet of trims: 8 m along (it repeats), one band under the other ----
enum Trim { tTiles, tTilesDark, tSlate, tZinc, tSheet, tBrick, tStock, tRender, tCement, tMould, tHedge, tLawn, tPaving, tDrive, kTrims };
struct Band {
    int y, h;    // its rows
    double tall; // the metres it is high
};
constexpr int kW = 1024, kH = 2048, kPad = 4; // (kPad: rows that mipmaps may mix with the next band's)
constexpr double kWide = 8.0;
constexpr Band kBands[kTrims] = {{0, 192, 4.0},    {192, 192, 4.0},  {384, 192, 4.0},  {576, 192, 4.0}, {768, 192, 4.0},  {960, 96, 1.2},   {1056, 96, 1.2},
                                 {1152, 64, 1.2},  {1216, 64, 1.2},  {1280, 64, 0.5},  {1344, 128, 1.4}, {1472, 128, 3.0}, {1600, 96, 1.5},  {1696, 160, 3.0}};
// single pictures below them: garage doors, windows, plain colours
struct Cell {
    int x, y, w, h;
};
constexpr int kCellsTop = 1856, kDoors = 4, kWindows = 3, kPlains = 8;
constexpr Cell kDoorCell[kDoors] = {{0, 1856, 160, 192}, {160, 1856, 160, 192}, {320, 1856, 160, 192}, {480, 1856, 160, 192}};
constexpr Cell kWindowCell[kWindows] = {{640, 1856, 96, 192}, {736, 1856, 96, 192}, {832, 1856, 96, 192}};
enum Plain { pRed, pBlack, pGreen, pWhite, pPot, pTank, pGlass, pWood };
constexpr Cell kPlainCell[kPlains] = {{928, 1856, 48, 48}, {976, 1856, 48, 48}, {928, 1904, 48, 48}, {976, 1904, 48, 48},
                                      {928, 1952, 48, 48}, {976, 1952, 48, 48}, {928, 2000, 48, 48}, {976, 2000, 48, 48}};
// ---- the ironwork: 4 m along, each band a railing from its foot to its top ----
enum Iron { iSpears, iScrolls, iBars, iPickets, iGates, kIrons };
constexpr int kIronW = 1024, kIronH = 512, kIronBand = 102;
constexpr double kIronWide = 4.0, kGateWide = 3.0; // (of the gates' band 3 m are the drive's, 1 m the path's)

float grain(int x, int y, unsigned s) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
// soft noise that repeats every px, py cells
float cloud(double x, double y, int px, int py, unsigned s) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const int xa = ((x0 % px) + px) % px, xb = (xa + 1) % px, ya = ((y0 % py) + py) % py, yb = (ya + 1) % py;
    const double a = grain(xa, ya, s), b = grain(xb, ya, s), c = grain(xa, yb, s), d = grain(xb, yb, s);
    return static_cast<float>((a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy);
}
double roll(unsigned seed, unsigned salt) { // 0..1, the same every time
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 7000u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}

// ---- what a place builds with ----
struct Taste {
    const char* id;      // the looks whose id begins with it
    int stone, other;    // its low walls and chimneys, and now and then
    int cover;           // its usual roof
    double wall, rail;   // a front fence: the low wall, the ironwork on it (m)
    double hedge, lawn, post, awning; // how often: a hedge where there are no railings, grass, a letter box, a slab over the door
};
constexpr Taste kTastes[] = {
    {"ba_", tRender, tCement, tTiles, 0.45, 1.25, 0.12, 0.35, 0.25, 0.25},
    {"london", tStock, tBrick, tSlate, 0.55, 0.45, 0.45, 0.20, 0.00, 0.20},
    {"england", tBrick, tBrick, tSlate, 0.70, 0.40, 0.45, 0.35, 0.00, 0.20},
    {"ireland", tRender, tBrick, tTilesDark, 0.80, 0.30, 0.35, 0.75, 0.00, 0.30},
    {"paris", tMould, tRender, tZinc, 0.50, 1.20, 0.10, 0.10, 0.10, 0.05},
    {"poland", tCement, tBrick, tTiles, 0.35, 1.00, 0.30, 0.75, 0.60, 0.35},
    {"hungary", tRender, tCement, tTiles, 0.35, 1.00, 0.30, 0.75, 0.60, 0.35},
    {"netherlands", tBrick, tStock, tTiles, 0.40, 0.40, 0.60, 0.50, 0.20, 0.10},
    {"germany", tCement, tRender, tTiles, 0.30, 0.80, 0.50, 0.70, 0.50, 0.30},
    {"usa", tBrick, tRender, tTilesDark, 0.10, 0.90, 0.15, 0.95, 0.80, 0.30},
    {"alpine", tRender, tCement, tTilesDark, 0.35, 0.80, 0.35, 0.90, 0.30, 0.15},
    {"austria", tRender, tCement, tTiles, 0.40, 0.80, 0.55, 0.75, 0.40, 0.25},
    {"japan", tCement, tRender, tTilesDark, 0.95, 0.35, 0.30, 0.10, 0.30, 0.35},
    {"seasia", tRender, tCement, tTiles, 0.55, 1.20, 0.10, 0.15, 0.10, 0.35},
    {"africa", tRender, tCement, tSheet, 1.85, 0.00, 0.10, 0.10, 0.00, 0.20}, // (a wall one cannot look over, a gate of iron sheet)
    {"south_asia", tRender, tBrick, tTiles, 1.50, 0.00, 0.05, 0.10, 0.00, 0.40},
    {"gulf", tRender, tMould, tTiles, 2.00, 0.00, 0.05, 0.10, 0.00, 0.30},
    {"maghreb", tRender, tCement, tTiles, 1.80, 0.00, 0.10, 0.10, 0.00, 0.25},
    {"tropics", tRender, tCement, tSheet, 0.60, 0.80, 0.30, 0.70, 0.05, 0.20},
    {"", tRender, tCement, tTiles, 0.45, 1.10, 0.20, 0.50, 0.30, 0.25},
};
const Taste& taste_of(const CityLook& l) {
    for (const Taste& t : kTastes)
        if (l.id.rfind(t.id, 0) == 0) return t;
    return kTastes[0];
}

// ---- drawing ----
struct P3 {
    double x = 0, y = 0, z = 0;
};
struct Uv {
    double u = 0, v = 0;
};
struct Pen {
    o3d::WritableMesh& m;
    std::uint16_t trim = 0, iron = 0;
    double shift = 0; // where along the sheets this house begins
    int n = 0;        // triangles so far
    int things = -1;  // the sheet of rooftop.inc.cpp, once something of it is drawn
};
double apart(P3 a, P3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

// a flat convex face, counter-clockwise as one looks at it
void face(Pen& pen, const std::vector<P3>& p, const std::vector<Uv>& uv, int mat) {
    double nx = 0, ny = 0, nz = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const P3 a = p[i], b = p[(i + 1) % p.size()];
        nx += (a.y - b.y) * (a.z + b.z), ny += (a.z - b.z) * (a.x + b.x), nz += (a.x - b.x) * (a.y + b.y);
    }
    const double l = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (p.size() < 3 || l < 1e-4) return;
    const auto id = static_cast<std::uint32_t>(pen.m.vertices.size());
    for (std::size_t i = 0; i < p.size(); ++i) {
        o3d::Vertex x{};
        x.position[0] = static_cast<float>(p[i].x), x.position[1] = static_cast<float>(p[i].y), x.position[2] = static_cast<float>(p[i].z);
        x.normal[0] = static_cast<float>(nx / l), x.normal[1] = static_cast<float>(ny / l), x.normal[2] = static_cast<float>(nz / l);
        x.uv[0] = static_cast<float>(uv[i].u), x.uv[1] = static_cast<float>(uv[i].v);
        pen.m.vertices.push_back(x);
    }
    for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(p.size()); ++i) {
        pen.m.triangles.push_back({id, id + i, id + i + 1, static_cast<std::uint16_t>(mat)});
        ++pen.n;
    }
}
double row_of(int trim, double t) { // the v of t metres up a band
    const Band& b = kBands[trim];
    return (b.y + b.h - kPad - (b.h - 2 * kPad) * (std::clamp)(t / b.tall, 0.0, 1.0)) / kH;
}
// a, b: its lower edge from left to right; c, d: its upper one from right to left. at: metres along the band it begins at
void quad(Pen& pen, P3 a, P3 b, P3 c, P3 d, int trim, double at = 0) {
    const double u = pen.shift + at / kWide, w = apart(a, b) / kWide, v0 = row_of(trim, 0), v1 = row_of(trim, apart(a, d));
    face(pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{u, v0}, Uv{u + w, v0}, Uv{u + w, v1}, Uv{u, v1}}, pen.trim);
}
void picture(Pen& pen, P3 a, P3 b, P3 c, P3 d, const Cell& q) {
    const double u0 = (q.x + 1.5) / kW, u1 = (q.x + q.w - 1.5) / kW, v0 = (q.y + q.h - 1.5) / kH, v1 = (q.y + 1.5) / kH;
    face(pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{u0, v0}, Uv{u1, v0}, Uv{u1, v1}, Uv{u0, v1}}, pen.trim);
}

// A wall, a fence, any line things stand on: s along it, d out of it (to the right of its way), z up from it. It may climb.
struct Side {
    V2d a, u, n;
    double len = 0;
    double z = 0, climb = 0; // its foot's height at the beginning, and how much a metre
};
Side side_of(V2d a, V2d b, double z0, double z1) {
    Side o;
    o.a = a, o.u = norm(b - a), o.n = right_of(o.u), o.len = len(b - a);
    o.z = z0, o.climb = o.len > 0.01 ? (z1 - z0) / o.len : 0.0;
    return o;
}
V2d spot_of(const Side& f, double s, double d) { return f.a + f.u * s + f.n * d; }
P3 at(const Side& f, double s, double d, double z) {
    const V2d q = spot_of(f, s, d);
    return P3{q.x, q.y, f.z + f.climb * s + z};
}
enum Face { kFront = 1, kBack = 2, kLeft = 4, kRight = 8, kTop = 16, kUnder = 32, kAll = 63 };
// a block along a line: from s0 to s1, d0 to d1 (d1 outside), z0 to z1; plain: a colour of its own instead of a trim
void block(Pen& pen, const Side& f, double s0, double s1, double d0, double d1, double z0, double z1, int faces, int trim, int plain = -1) {
    const P3 lo[4] = {at(f, s0, d1, z0), at(f, s1, d1, z0), at(f, s1, d0, z0), at(f, s0, d0, z0)};
    const P3 hi[4] = {at(f, s0, d1, z1), at(f, s1, d1, z1), at(f, s1, d0, z1), at(f, s0, d0, z1)};
    const auto one = [&](P3 a, P3 b, P3 c, P3 d, double from) {
        if (plain >= 0) picture(pen, a, b, c, d, kPlainCell[plain]);
        else quad(pen, a, b, c, d, trim, from);
    };
    if (faces & kFront) one(lo[0], lo[1], hi[1], hi[0], s0);
    if (faces & kRight) one(lo[1], lo[2], hi[2], hi[1], s1);
    if (faces & kBack) one(lo[2], lo[3], hi[3], hi[2], s0);
    if (faces & kLeft) one(lo[3], lo[0], hi[0], hi[3], s0);
    if (faces & kTop) one(hi[0], hi[1], hi[2], hi[3], s0);
    if (faces & kUnder) one(lo[3], lo[2], lo[1], lo[0], s0);
}
// ironwork upright on a line, seen from both sides. from: metres along its band
void railing(Pen& pen, P3 a, P3 b, P3 c, P3 d, int iron, double from, double wide) {
    const double u0 = (iron == iGates ? 0.0 : pen.shift) + from / kIronWide, u1 = u0 + wide / kIronWide;
    const double v0 = (iron * kIronBand + kIronBand - 1.0) / kIronH, v1 = (iron * kIronBand + 1.0) / kIronH;
    face(pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{u0, v0}, Uv{u1, v0}, Uv{u1, v1}, Uv{u0, v1}}, pen.iron);
    face(pen, std::vector<P3>{b, a, d, c}, std::vector<Uv>{Uv{u1, v0}, Uv{u0, v0}, Uv{u0, v1}, Uv{u1, v1}}, pen.iron);
}

// ---- roofs: every one of them is the lowest of a few planes, so each plane's part of the outline is convex ----
struct Plane { // z over the eaves = c + g.p
    double c = 0;
    V2d g;
};
double over(const Plane& f, V2d p) { return f.c + dot(f.g, p); }
double area_of(const std::vector<V2d>& p) {
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i], p[(i + 1) % p.size()]);
    return a * 0.5;
}
bool convex(const std::vector<V2d>& p) {
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()], c = p[(i + 2) % p.size()];
        if (cross(norm(b - a), norm(c - b)) < -0.02) return false;
    }
    return true;
}
std::vector<std::vector<V2d>> ears(const std::vector<V2d>& p) {
    std::vector<std::vector<V2d>> out;
    std::vector<V2d> r = p;
    for (int guard = 0; r.size() > 3 && guard < 400; ++guard) {
        std::size_t best = r.size();
        double most = 1e-6;
        for (std::size_t i = 0; i < r.size(); ++i) { // (the widest ear there is: no slivers)
            const V2d a = r[(i + r.size() - 1) % r.size()], b = r[i], c = r[(i + 1) % r.size()];
            const double turn = cross(b - a, c - b);
            if (turn <= 1e-9) continue;
            bool in = false;
            for (const V2d q : r) {
                if (len(q - a) < 1e-9 || len(q - b) < 1e-9 || len(q - c) < 1e-9) continue;
                if (cross(b - a, q - a) >= 0 && cross(c - b, q - b) >= 0 && cross(a - c, q - c) >= 0) in = true;
            }
            const double worth = turn / (len(b - a) * len(b - a) + len(c - b) * len(c - b) + len(a - c) * len(a - c));
            if (!in && worth > most) most = worth, best = i;
        }
        if (best == r.size()) return {};
        out.push_back(std::vector<V2d>{r[(best + r.size() - 1) % r.size()], r[best], r[(best + 1) % r.size()]});
        r.erase(r.begin() + static_cast<std::ptrdiff_t>(best));
    }
    out.push_back(r);
    return out;
}
std::vector<V2d> cut(const std::vector<V2d>& p, const Plane& keep) { // the part of a convex outline where keep >= 0
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double za = over(keep, a), zb = over(keep, b);
        if (za >= -1e-9) o.push_back(a);
        if ((za > 1e-9 && zb < -1e-9) || (za < -1e-9 && zb > 1e-9)) o.push_back(a + (b - a) * (za / (za - zb)));
    }
    return o;
}
struct Part {
    std::vector<V2d> p;
    std::size_t plane = 0;
};
std::vector<Part> parts_of(const std::vector<V2d>& p, const std::vector<Plane>& f) {
    std::vector<Part> out;
    const std::vector<std::vector<V2d>> bits = convex(p) ? std::vector<std::vector<V2d>>{p} : ears(p);
    for (const auto& bit : bits)
        for (std::size_t i = 0; i < f.size(); ++i) {
            std::vector<V2d> q = bit;
            for (std::size_t j = 0; j < f.size() && q.size() > 2; ++j)
                if (j != i) q = cut(q, Plane{f[j].c - f[i].c, f[j].g - f[i].g});
            if (q.size() > 2 && area_of(q) > 0.004) out.push_back(Part{q, i});
        }
    return out;
}
Wall looks(const House& h, std::size_t i) { return i < h.sides.size() ? h.sides[i] : Wall::back; }
double out_of_sight(const House& h, std::size_t i) { return i < h.hidden.size() ? h.hidden[i] : 0.0; }
Side wall_of(const House& h, std::size_t i) { return side_of(h.poly[i], h.poly[(i + 1) % h.poly.size()], h.base, h.base); }
std::size_t main_wall(const House& h) { // the longest one on a street
    if (h.alike > 0) return 0; // (one of a series: as its neighbours', though it stands on a corner)
    std::size_t best = 0;
    double most = -1;
    for (std::size_t i = 0; i < h.poly.size(); ++i)
        if (const double l = len(h.poly[(i + 1) % h.poly.size()] - h.poly[i]) + (looks(h, i) == Wall::front ? 1000.0 : 0.0); l > most) most = l, best = i;
    return best;
}
// how far the outline reaches from the main wall: along it and back from it
struct Extent {
    Side f;
    double s0 = 1e9, s1 = -1e9, t0 = 1e9, t1 = -1e9;
};
Extent extent_of(const House& h) {
    Extent o;
    o.f = wall_of(h, main_wall(h));
    for (const V2d q : h.poly) {
        const double s = dot(q - o.f.a, o.f.u), t = -dot(q - o.f.a, o.f.n);
        o.s0 = (std::min)(o.s0, s), o.s1 = (std::max)(o.s1, s), o.t0 = (std::min)(o.t0, t), o.t1 = (std::max)(o.t1, t);
    }
    return o;
}
constexpr double kMansard = 2.55, kSteep = 3.1; // the height of a mansard's storey, its slope (72 degrees)

std::vector<Plane> planes_of(const House& h, const HouseShape& s) {
    std::vector<Plane> f;
    const auto add = [&](V2d a, V2d n, double k) { // rises by k a metre from the line through a, away from n
        const Plane q{k * dot(a, n), n * -k};
        for (const Plane& o : f) {
            double off = 0;
            for (const V2d p : h.poly) off = (std::max)(off, std::fabs(over(o, p) - over(q, p)));
            if (off < 0.03) return;
        }
        f.push_back(q);
    };
    const Extent e = extent_of(h);
    const V2d front = spot_of(e.f, 0, -e.t0), back = spot_of(e.f, 0, -e.t1), left = spot_of(e.f, e.s0, 0), right = spot_of(e.f, e.s1, 0);
    const double k = std::tan(static_cast<double>(s.slope) * 0.017453292519943295);
    if (s.roof == HouseShape::sheet) {
        if (roll(h.seed, 12) < 0.4) add(front, e.f.n, k); // (falling to the street, else to the yard)
        else add(back, e.f.n * -1.0, k);
        return f;
    }
    if (s.roof == HouseShape::skillion) { // falls to where the map says, else to the back or the side that is nearer
        const V2d to = h.told.direction >= 0 ? dir_of_heading(static_cast<double>(h.told.direction)) : e.s1 - e.s0 < (e.t1 - e.t0) * 0.8 ? e.f.u : e.f.n * -1.0;
        V2d low = h.poly[0];
        for (const V2d p : h.poly)
            if (dot(p, to) > dot(low, to)) low = p;
        add(low, to, k);
        return f;
    }
    const bool simple = convex(h.poly);
    if (s.roof == HouseShape::pyramid && simple) { // all its sides meet over the middle; the nearest is as steep as the roof
        V2d c{};
        for (const V2d p : h.poly) c = c + p * (1.0 / static_cast<double>(h.poly.size()));
        double least = 1e9;
        for (std::size_t i = 0; i < h.poly.size(); ++i)
            if (const Side w = wall_of(h, i); w.len >= 0.8) least = (std::min)(least, dot(w.a - c, w.n));
        for (std::size_t i = 0; i < h.poly.size() && least > 0.5; ++i)
            if (const Side w = wall_of(h, i); w.len >= 0.8) add(w.a, w.n, k * least / dot(w.a - c, w.n));
        if (f.size() > 2) return f;
        f.clear();
    }
    const bool turned = s.roof == HouseShape::gable && s.across; // its gable to the street
    const V2d u = turned ? e.f.n : e.f.u;
    int before = 0, behind = 0;
    for (std::size_t i = 0; i < h.poly.size() && simple; ++i) {
        const Side w = wall_of(h, i);
        const double c = dot(w.u, u);
        if (w.len < 0.8) continue;
        if (s.roof == HouseShape::gable && std::fabs(c) < 0.8) continue;
        if (s.roof == HouseShape::mansard && looks(h, i) == Wall::party) continue;
        add(w.a, w.n, s.roof == HouseShape::mansard ? kSteep : k);
        ++(c > 0 ? before : behind);
    }
    if (s.roof == HouseShape::half_hip && before && behind) { // a gable with its top cut back: its end planes begin half way up
        const double deep = e.t1 - e.t0, wide = e.s1 - e.s0;
        const bool along = wide >= deep;
        for (Plane& q : f)
            if (std::fabs(dot(norm(q.g), along ? e.f.u : e.f.n)) > 0.7) q.c += k * (std::min)(deep, wide) * 0.28;
    }
    if (s.roof == HouseShape::mansard) {
        if (f.empty()) add(front, e.f.n, kSteep), add(back, e.f.n * -1.0, kSteep);
        f.push_back(Plane{kMansard, V2d{0, 0}});
        return f;
    }
    if (before == 0 || behind == 0) { // (no such outline: over the box round it)
        f.clear();
        if (!turned) add(front, e.f.n, k), add(back, e.f.n * -1.0, k);
        if (turned || s.roof == HouseShape::hip || s.roof == HouseShape::pyramid) add(left, e.f.u * -1.0, k), add(right, e.f.u, k);
    }
    return f;
}
double top_over(const std::vector<Plane>& f, V2d p) {
    double z = 1e9;
    for (const Plane& q : f) z = (std::min)(z, over(q, p));
    return z;
}
// what the wall a -> b meets of the roof: how far along (0..1) and how high over the eaves
std::vector<Uv> edge_of(const std::vector<Plane>& f, V2d a, V2d b) {
    std::vector<double> t{0.0, 1.0};
    for (std::size_t i = 0; i < f.size(); ++i)
        for (std::size_t j = i + 1; j < f.size(); ++j) {
            const double za = over(f[i], a) - over(f[j], a), zb = over(f[i], b) - over(f[j], b);
            if ((za > 1e-9 && zb < -1e-9) || (za < -1e-9 && zb > 1e-9)) {
                const double x = za / (za - zb);
                const V2d q = a + (b - a) * x;
                if (over(f[i], q) < top_over(f, q) + 1e-6 && x > 1e-4 && x < 1 - 1e-4) t.push_back(x);
            }
        }
    std::sort(t.begin(), t.end());
    std::vector<Uv> o;
    for (const double x : t)
        if (o.empty() || x - o.back().u > 1e-5) o.push_back(Uv{x, top_over(f, a + (b - a) * x)});
    return o;
}

// ---- a covering: a picture of the look's own, or a band of the sheet ----
struct Cover {
    int mat = 0;
    int trim = tTiles;      // (-1: the picture)
    double wide = 1, tall = 1; // metres the picture covers
};
int material_index(o3d::WritableMesh& m, const std::string& texture) {
    for (std::size_t i = 0; i < m.materials.size(); ++i)
        if (m.materials[i].texture == texture) return static_cast<int>(i);
    o3d::Material t{};
    for (float& c : t.fixed.diffuse) c = 1.f;
    t.fixed.power = 5.f;
    t.texture = texture;
    m.materials.push_back(std::move(t));
    return static_cast<int>(m.materials.size()) - 1;
}
// what the aerial has there (House::roof, of art.cpp's swatches): 0 light, 1 red, 2 dark
int tone_of(int roof) {
    if ((roof >= 4 && roof <= 7) || roof == 13 || roof == 15) return 1;
    return roof == 2 || roof == 3 || roof == 9 || roof == 10 || roof == 14 ? 2 : 0;
}
Cover cover_of(Pen& pen, const House& h, const CityLook& l, const HouseShape& s, const Taste& like) {
    Cover o;
    o.mat = pen.trim;
    const int tone = tone_of(h.roof);
    if (s.roof == HouseShape::sheet || like.cover == tSheet) {
        o.trim = tSheet;
        return o;
    }
    if (s.roof == HouseShape::skillion && s.slope < 12) {
        o.trim = tZinc;
        return o;
    }
    if (s.roof == HouseShape::mansard) o.trim = roll(h.seed, 21) < 0.62 ? tZinc : tSlate;
    else if (tone == 1) o.trim = h.roof == 5 || h.roof == 6 || h.roof == 13 ? tTilesDark : tTiles;
    else if (tone == 2) o.trim = like.cover == tTiles ? tTilesDark : tSlate;
    else o.trim = like.cover;
    // a photograph of the place's own roofs, the nearest in colour
    double least = 1e18;
    const double want[3] = {o.trim == tTiles ? 176.0 : o.trim == tTilesDark ? 124.0 : o.trim == tZinc ? 160.0 : 92.0, o.trim == tTiles ? 92.0 : o.trim == tTilesDark ? 88.0 : o.trim == tZinc ? 166.0 : 95.0,
                            o.trim == tTiles ? 66.0 : o.trim == tTilesDark ? 74.0 : o.trim == tZinc ? 172.0 : 102.0};
    for (const LookFront& q : fronts_of(l)) {
        if (q.kind != LookFront::roof || q.width_m < 0.3f || q.height_m < 0.3f) continue;
        const double off = (q.r < 0 ? 100.0 : std::fabs(q.r - want[0]) + std::fabs(q.g - want[1]) + std::fabs(q.b - want[2])) + 24.0 * // (100: nobody said its colour)
                                roll(h.seed, 22u + static_cast<unsigned>(q.sheet));
        if (off >= least || off > 150) continue;
        least = off;
        o.trim = -1, o.wide = q.width_m, o.tall = q.height_m;
        o.mat = material_index(pen.m, look_texture(q.from < 0 ? l : all_looks()[static_cast<std::size_t>(q.from)], std::string("techo_") + static_cast<char>('a' + q.sheet)));
    }
    return o;
}
// Its place on the covering: run metres along the eaves, up metres up the slope (of all: how long the slope is).
Uv on_cover(const Pen& pen, const Cover& c, double run, double up, double all) {
    if (c.trim < 0) return Uv{run / c.wide, -up / c.tall};
    const double tall = kBands[c.trim].tall;
    return Uv{pen.shift + run / kWide, row_of(c.trim, all > tall ? up * tall / all : up)};
}

struct Ends { // how a moulding ends: how much longer it gets a metre out of the wall, a face of its own or not
    double a = 0, b = 0;
    bool cap_a = true, cap_b = true;
};
// where two walls that both have it meet, it goes round the corner
Ends ends_of(const House& h, const std::vector<char>& on, std::size_t i) {
    Ends o;
    const std::size_t n = h.poly.size(), before = (i + n - 1) % n, after = (i + 1) % n;
    const V2d u = wall_of(h, i).u, v = wall_of(h, before).u, w = wall_of(h, after).u;
    if (on[before] && dot(u, v) > -0.4) o.a = -cross(v, u) / (1 + dot(u, v)), o.cap_a = false;
    if (on[after] && dot(u, w) > -0.4) o.b = cross(u, w) / (1 + dot(u, w)), o.cap_b = false;
    return o;
}
// a moulding along a wall: `out` metres deep, from z0 up to z1; its upper side falls by `fall` on the way out
void moulding(Pen& pen, const Side& f, const Ends& e, double z0, double z1, double out, double fall, int trim, const Cover* top = nullptr) {
    const double a = e.a * out, b = f.len + e.b * out;
    const P3 wa = at(f, 0, 0, z0), wb = at(f, f.len, 0, z0), ta = at(f, 0, 0, z1), tb = at(f, f.len, 0, z1);
    const P3 ua = at(f, a, out, z0), ub = at(f, b, out, z0), va = at(f, a, out, z1 - fall), vb = at(f, b, out, z1 - fall);
    quad(pen, ua, ub, vb, va, trim);
    quad(pen, wa, wb, ub, ua, trim);
    if (top) {
        const double up = std::sqrt(out * out + fall * fall);
        face(pen, std::vector<P3>{va, vb, tb, ta}, std::vector<Uv>{on_cover(pen, *top, a, 0, 9), on_cover(pen, *top, b, 0, 9), on_cover(pen, *top, f.len, up, 9), on_cover(pen, *top, 0, up, 9)}, top->mat);
    } else quad(pen, va, vb, tb, ta, trim);
    if (e.cap_a) quad(pen, wa, ua, va, ta, trim);
    if (e.cap_b) quad(pen, ub, wb, tb, vb, trim);
}

// ---- the whole of a house's trims ----
struct HouseJob {
    Pen& pen;
    const House& h;
    const CityLook& l;
    const HouseShape& s;
    const Around& a;
    const Taste& like;
    std::vector<Side> wall;
    int stone = tRender;
    int most = 150; // triangles it may take
};
bool room(const HouseJob& j, int n) { return j.pen.n + n <= j.most; }
bool shown(const HouseJob& j, std::size_t i) { return looks(j.h, i) == Wall::front && out_of_sight(j.h, i) < 0.5; }
double wall_top(const House& h) { return h.height + (h.gable || h.kind == Built::drawn ? 0.0 : kParapet); }
// how high the k-th storey begins (fronts.cpp and art.cpp build them so)
double storey(const House& h, int k) {
    const int n = (std::max)(1, h.floors);
    const double top = wall_top(h);
    if (h.kind == Built::flats && n > 1 && k > 0) {
        const double g = (std::clamp)(top / n * 1.1, 3.0, 3.8);
        return g + (top - g) / (n - 1) * (k - 1);
    }
    return (h.kind == Built::drawn ? h.height : top) / n * k;
}

// (house_wood.inc.cpp)
std::vector<V2d> roofed_over(const HouseJob& j);
void roof_rim(HouseJob& j, const std::vector<Plane>& f, const std::vector<V2d>& wide);
bool wooden(const House& h, const CityLook& l, const HouseShape& s);
void wooden_balcony(HouseJob& j, const std::vector<Plane>& f);
void wooden_storey(HouseJob& j, const std::vector<Plane>& f);
void plank(Pen& pen, P3 a, P3 b, P3 c, P3 d, int band, double at);
int wood_material(Pen& pen);
Uv on_boards(double run, double up);

// ---- roofs ----
double slope_in(const std::vector<Plane>& f, const Side& w) { // how steeply it rises from a wall's middle inwards
    const V2d q = spot_of(w, w.len * 0.5, 0);
    return (top_over(f, q - w.n * 0.1) - top_over(f, q)) / 0.1;
}
void roof(HouseJob& j, const std::vector<Plane>& f, const Cover& cover) {
    const House& h = j.h;
    const double z1 = h.base + h.height;
    Cover lead; // (what is all but level)
    lead.mat = j.pen.trim, lead.trim = tZinc;
    const std::vector<V2d> wide = roofed_over(j); // (the outline, or beyond it)
    const bool beyond = area_of(wide) > area_of(h.poly) + 0.01, wood = wooden(h, j.l, j.s);
    for (const Part& q : parts_of(wide, f)) {
        const Plane& w = f[q.plane];
        const double k = len(w.g);
        const V2d up = k > 1e-6 ? norm(w.g) : V2d{0, 1}, run = right_of(up);
        const double along = k > 1e-6 ? std::sqrt(1 + k * k) / k : 0.0;
        double all = 0, low = 0;
        for (const V2d p : q.p) low = beyond ? (std::min)(low, over(w, p)) : 0.0; // (under the wall's top, out there)
        for (const V2d p : q.p) all = (std::max)(all, (over(w, p) - low) * along);
        std::vector<P3> v;
        std::vector<Uv> uv;
        for (const V2d p : q.p) {
            v.push_back(P3{p.x, p.y, z1 + over(w, p)});
            uv.push_back(k > 1e-6 ? on_cover(j.pen, cover, dot(p, run), (over(w, p) - low) * along, all) : on_cover(j.pen, lead, dot(p, run), 1.0 + std::fabs(dot(p - q.p[0], up)) * 0.2, 9));
        }
        face(j.pen, v, uv, k > 1e-6 ? cover.mat : lead.mat);
    }
    // the walls go on up to it
    const bool drawn = h.kind == Built::drawn && h.facade >= 0 && h.facade < kFacades;
    std::vector<char> eave(h.poly.size(), 0);
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        const Side& w = j.wall[i];
        if (out_of_sight(h, i) > 1e8 || w.len < 0.05) continue;
        const std::vector<Uv> e = edge_of(f, w.a, spot_of(w, w.len, 0));
        double most = 0;
        for (const Uv& q : e) most = (std::max)(most, q.v);
        if (most < 0.05) {
            const V2d by = spot_of(w, w.len * 0.5, 0.45);
            const double k = slope_in(f, w);
            eave[i] = looks(h, i) != Wall::party && w.len > 0.8 && k > 0.12 && k < 2 && !(looks(h, i) == Wall::back && j.a.taken && j.a.taken(by));
            continue;
        }
        for (std::size_t m = 0; m + 1 < e.size(); ++m) {
            const double s0 = e[m].u * w.len, s1 = e[m + 1].u * w.len, h0 = (std::max)(0.0, e[m].v), h1 = (std::max)(0.0, e[m + 1].v);
            std::vector<P3> v;
            std::vector<Uv> uv;
            const auto put = [&](double s, double z) {
                v.push_back(at(w, s, 0, h.height + z));
                uv.push_back(wood ? on_boards(s, z) : drawn ? Uv{0.01 + 0.025 * s / w.len, 0.4 - 0.3 * z / most} : Uv{j.pen.shift + s / kWide, row_of(tCement, z / (std::max)(most, 1.2) * 1.2)});
            };
            put(s0, 0), put(s1, 0);
            if (h1 > 0.004) put(s1, h1);
            if (h0 > 0.004) put(s0, h0);
            face(j.pen, v, uv, wood ? wood_material(j.pen) : drawn ? h.facade : static_cast<int>(j.pen.trim));
        }
    }
    if (beyond) return roof_rim(j, f, wide);
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        if (!eave[i]) continue;
        const double k = slope_in(f, j.wall[i]), out = k > 0.9 ? 0.22 : 0.32;
        moulding(j.pen, j.wall[i], ends_of(h, eave, i), h.height - k * out - 0.13, h.height, out, k * out, tMould, &cover);
    }
}
// Stacks at the walls between two houses, where the roof is highest there
void chimneys(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    if (f.empty() || j.s.roof == HouseShape::sheet || roll(h.seed, 41) >= j.l.chimneys) return;
    const bool big = j.s.roof == HouseShape::mansard;
    int left = big ? 2 : 1;
    const std::size_t n = h.poly.size(), first = h.seed / 7 % n;
    for (int pass = 0; pass < 2 && left > 0; ++pass) // (else at a gable of its own)
        for (std::size_t c = 0; c < n && left > 0; ++c) {
            const std::size_t i = (first + c) % n;
            const Side& w = j.wall[i];
            if ((pass == 0) != (looks(h, i) == Wall::party) || (pass == 1 && (looks(h, i) == Wall::front || left < (big ? 2 : 1))) || !room(j, 30)) continue;
            double best = 0, s = 0;
            for (const Uv& q : edge_of(f, w.a, spot_of(w, w.len, 0)))
                if (q.v > best + 0.01) best = q.v, s = q.u * w.len;
            const double wide = big ? 1.9 : 0.85 + 0.35 * roll(h.seed, 42), thick = 0.42;
            if (best < 0.8 || w.len < wide + 0.6) continue;
            if (big) s = w.len * (0.3 + 0.4 * roll(h.seed, 43));
            s = (std::clamp)(s, wide * 0.5 + 0.2, w.len - wide * 0.5 - 0.2);
            const double s0 = s - wide * 0.5, s1 = s + wide * 0.5, d0 = -0.02 - thick, d1 = -0.02;
            double low = 1e9, high = -1e9;
            for (const double x : {s0, s1})
                for (const double d : {d0, d1}) low = (std::min)(low, top_over(f, spot_of(w, x, d))), high = (std::max)(high, top_over(f, spot_of(w, x, d)));
            if (low < 0) continue;
            const double z1 = h.height + (std::max)(high, best) + (big ? 1.2 : 0.75 + 0.3 * roll(h.seed, 44));
            block(j.pen, w, s0, s1, d0, d1, h.height + low - 0.03, z1, kAll - kUnder, j.stone == tMould ? tRender : j.stone);
            const int pots = 2;
            for (int p = 0; p < pots; ++p) {
                const double x = s0 + wide * (p + 0.5) / pots;
                block(j.pen, w, x - 0.11, x + 0.11, -0.02 - thick * 0.5 - 0.11, -0.02 - thick * 0.5 + 0.11, z1, z1 + 0.34, kAll - kUnder, 0, pPot);
            }
            --left;
        }
}
// Windows standing in the slope over the street
void dormers(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    const bool big = j.s.roof == HouseShape::mansard;
    if (f.empty() || j.s.roof == HouseShape::sheet || (!big && roll(h.seed, 51) >= 0.2)) return;
    const Cell& window = kWindowCell[big ? 0 : 2];
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        const Side& w = j.wall[i];
        const double k = slope_in(f, w);
        if (!shown(j, i) || k < 0.55) continue;
        const int n = big ? (std::min)(6, static_cast<int>((w.len - 0.6) / 2.5)) : w.len > 7.5 ? 2 : w.len > 4 ? 1 : 0;
        const double in = big ? 0.14 : 0.95, wide = big ? 1.12 : 1.3, foot = k * in, top = foot + (big ? 1.65 : 1.2), back = top / k;
        for (int c = 0; c < n && room(j, 6); ++c) {
            const double s0 = w.len * (c + 0.5) / n - wide * 0.5, s1 = s0 + wide;
            // (all of it on this one slope)
            if (std::fabs(top_over(f, spot_of(w, s0, -in)) - foot) > 0.03 || std::fabs(top_over(f, spot_of(w, s1, -in)) - foot) > 0.03 || std::fabs(top_over(f, spot_of(w, s0, -back)) - top) > 0.03 ||
                std::fabs(top_over(f, spot_of(w, s1, -back)) - top) > 0.03) continue;
            const double z0 = h.height + foot, z1 = h.height + top;
            const P3 a = at(w, s0, -in, z0), b = at(w, s1, -in, z0), d = at(w, s1, -in, z1), e = at(w, s0, -in, z1), g = at(w, s1, -back, z1), o = at(w, s0, -back, z1);
            picture(j.pen, a, b, d, e, window);
            const Uv lo{j.pen.shift, row_of(tZinc, 0)}, hi{j.pen.shift, row_of(tZinc, 1.5)}, far_{j.pen.shift + 0.1, row_of(tZinc, 1.5)};
            face(j.pen, std::vector<P3>{a, e, o}, std::vector<Uv>{lo, hi, far_}, j.pen.trim);
            face(j.pen, std::vector<P3>{b, g, d}, std::vector<Uv>{lo, far_, hi}, j.pen.trim);
            quad(j.pen, e, d, g, o, tZinc);
        }
    }
}

// ---- the front ----
void cornices(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    const bool big = j.s.roof == HouseShape::mansard, iron = j.s.roof == HouseShape::sheet;
    if (h.kind == Built::shed || (!f.empty() && !big && !iron) || (!big && roll(h.seed, 31) >= (h.kind == Built::flats ? 0.7 : 0.5))) return;
    std::vector<char> on(h.poly.size(), 0);
    double up = wall_top(h);
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        on[i] = shown(j, i) && j.wall[i].len > 1.2;
        if (!on[i] || !iron) continue;
        const double a = top_over(f, j.wall[i].a), b = top_over(f, spot_of(j.wall[i], j.wall[i].len, 0));
        on[i] = i == main_wall(h) && a > 0.3 && std::fabs(a - b) < 0.05; // (the wall that hides the iron)
        if (on[i]) up = h.height + (std::min)(a, b);
    }
    const double out = big ? 0.3 : 0.1 + 0.1 * roll(h.seed, 32), tall = big ? 0.3 : 0.18 + 0.12 * roll(h.seed, 33);
    for (std::size_t i = 0; i < h.poly.size(); ++i)
        if (on[i] && room(j, 10)) moulding(j.pen, j.wall[i], ends_of(h, on, i), up - tall, up, out, 0.02, tMould);
}

using Opening = Around::Opening;
// The doors of a wall: as told, or where art.cpp draws them; of the drawn ones its windows too, for a bay.
std::vector<Opening> doors_on(const HouseJob& j, std::size_t i) {
    std::vector<Opening> o;
    const double l = j.wall[i].len;
    for (const Opening& q : j.a.openings)
        if (q.wall == static_cast<int>(i) && q.s1 - q.s0 > 0.5 && q.s0 > -0.2 && q.s1 < l + 0.2) o.push_back(q);
    if (j.h.kind != Built::drawn || j.h.tall >= 0 || l < 1.8 || (j.h.plain_mask >> (i % 31) & 1)) return o;
    const int bays = (std::max)(1, static_cast<int>(l / 3.5 + 0.5)), first = static_cast<int>((j.h.seed >> (i % 8)) % 4);
    const double w = l / bays;
    for (int b = 0; b < bays; ++b) {
        const int what = (first + b) % 4;
        Opening q;
        q.wall = static_cast<int>(i);
        q.kind = what == 0 ? Opening::door : what == 2 ? Opening::garage : Opening::bay;
        const double x0 = what == 0 ? 82 : what == 2 ? 22 : 40, x1 = what == 0 ? 170 : what == 2 ? 234 : 216;
        q.s0 = w * (b + x0 / 256), q.s1 = w * (b + x1 / 256);
        if (what != 2 || j.h.facade % 2 == 0) o.push_back(q); // (the others have a shop there)
    }
    return o;
}
// The picture on a wall there.
bool skin_at(const HouseJob& j, std::size_t i, double s, double z, Uv& uv, int& mat) {
    const House& h = j.h;
    if (h.kind == Built::drawn) {
        const double l = j.wall[i].len, fh = h.height / (std::max)(1, h.floors);
        const int bays = (std::max)(1, static_cast<int>(l / 3.5 + 0.5)), k = (std::clamp)(static_cast<int>(z / fh), 0, (std::max)(1, h.floors) - 1);
        const double up = z / fh - k;
        uv.u = static_cast<double>((h.seed >> (i % 8)) % 4) * 0.25 + s / l * bays * 0.25;
        uv.v = k == 0 ? 0.999 - up * 0.497 : 0.5 - up * 0.498;
        mat = h.facade;
        return h.facade >= 0 && h.facade < kFacades;
    }
    float q[2] = {0, 0};
    std::uint16_t m = 0;
    if (!j.a.skin || !j.a.skin(static_cast<int>(i), s, z, q, m)) return false;
    uv.u = q[0], uv.v = q[1], mat = m;
    return true;
}
double gap_before(const HouseJob& j, const Side& w, double s) { // from the wall to the sidewalk
    return j.a.street ? j.a.street(spot_of(w, s, 0)).gap : 0.0;
}
// The bay of a wall's picture stood out into the garden: seen from straight before it nothing has moved.
void bay_window(HouseJob& j) {
    const House& h = j.h;
    if (h.kind == Built::drawn && roll(h.seed, 71) >= j.l.bay) return; // (what a photograph shows is there)
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        if (!shown(j, i)) continue;
        const Side& w = j.wall[i];
        for (const Opening& q : doors_on(j, i)) {
            if (q.kind != Opening::bay || q.s1 - q.s0 < 1.5 || q.s0 < 0.1 || q.s1 > w.len - 0.1) continue;
            const double out = (std::min)(0.7, (q.s1 - q.s0) * 0.28), c = out * 0.85, e = 0.012;
            if (gap_before(j, w, (q.s0 + q.s1) * 0.5) < out + 0.7) continue;
            const int storeys = h.floors > 1 && roll(h.seed, 72) < 0.45 ? 2 : 1;
            const double s[4] = {q.s0, q.s0 + c, q.s1 - c, q.s1}, d[4] = {0, out, out, 0};
            std::vector<std::vector<P3>> v;
            std::vector<std::vector<Uv>> uv;
            int mat = -1;
            bool ok = true;
            for (int k = 0; k < storeys; ++k)
                for (int m = 0; m < 3; ++m) {
                    const double z0 = storey(h, k), z1 = storey(h, k + 1) - (k + 1 == h.floors ? 0.4 : 0.0);
                    std::vector<Uv> t(4);
                    Uv mid;
                    int mt[5] = {0, 0, 0, 0, 0};
                    ok = ok && skin_at(j, i, s[m] + e, z0 + e, t[0], mt[0]) && skin_at(j, i, s[m + 1] - e, z0 + e, t[1], mt[1]) && skin_at(j, i, s[m + 1] - e, z1 - e, t[2], mt[2]) &&
                         skin_at(j, i, s[m] + e, z1 - e, t[3], mt[3]) && skin_at(j, i, (s[m] + s[m + 1]) * 0.5, (z0 + z1) * 0.5, mid, mt[4]);
                    for (int x = 1; x < 5; ++x) ok = ok && mt[x] == mt[0];
                    // (one picture all over it)
                    ok = ok && std::fabs((t[0].u + t[1].u + t[2].u + t[3].u) * 0.25 - mid.u) < 0.002 && std::fabs((t[0].v + t[1].v + t[2].v + t[3].v) * 0.25 - mid.v) < 0.002;
                    if (!ok) break;
                    mat = mt[0];
                    v.push_back(std::vector<P3>{at(w, s[m], d[m], z0), at(w, s[m + 1], d[m + 1], z0), at(w, s[m + 1], d[m + 1], z1), at(w, s[m], d[m], z1)});
                    uv.push_back(t);
                }
            if (!ok || !room(j, static_cast<int>(v.size()) * 2 + 10)) continue;
            for (std::size_t k = 0; k < v.size(); ++k) face(j.pen, v[k], uv[k], mat);
            for (int m = 0; m < 3; ++m) quad(j.pen, at(w, s[m], d[m], -0.4), at(w, s[m + 1], d[m + 1], -0.4), at(w, s[m + 1], d[m + 1], 0), at(w, s[m], d[m], 0), tCement);
            const double z = storey(h, storeys) - (storeys == h.floors ? 0.4 : 0.0), up = z + 0.3;
            const P3 a = at(w, s[1], 0, up), b = at(w, s[2], 0, up), p0 = at(w, s[0], 0, z), p1 = at(w, s[1], out, z), p2 = at(w, s[2], out, z), p3 = at(w, s[3], 0, z);
            quad(j.pen, p1, p2, b, a, tSlate);
            const Uv lo{j.pen.shift, row_of(tSlate, 0)}, lr{j.pen.shift + 0.1, row_of(tSlate, 0)}, hi{j.pen.shift + 0.1, row_of(tSlate, 0.7)};
            face(j.pen, std::vector<P3>{p0, p1, a}, std::vector<Uv>{lo, lr, hi}, j.pen.trim);
            face(j.pen, std::vector<P3>{p2, p3, b}, std::vector<Uv>{lo, lr, hi}, j.pen.trim);
            return;
        }
    }
}
void balconies(HouseJob& j) {
    const House& h = j.h;
    if (h.kind == Built::shed || h.floors < 2 || roll(h.seed, 61) >= j.l.balcony) return;
    const bool french = j.l.mansard > 0.3f;
    int walls = 0;
    for (std::size_t c = 0; c < h.poly.size() && walls < 2; ++c) {
        const std::size_t i = (main_wall(h) + c) % h.poly.size();
        const Side& w = j.wall[i];
        if (!shown(j, i) || w.len < 3.2) continue;
        double out = 0.45, walk = 0; // (walk: the sidewalk's upper end, over the door)
        if (j.a.street) { // (never as far as the kerb)
            const Around::Street q = j.a.street(spot_of(w, w.len * 0.5, 0));
            if (q.gap < 30) out = (std::clamp)(q.gap + q.walk - 1.0, 0.0, french ? 0.55 : 0.75 + 0.25 * roll(h.seed, 62));
            walk = (std::max)(j.a.street(w.a).z, j.a.street(spot_of(w, w.len, 0)).z) - h.base;
        }
        if (out < 0.3) continue;
        ++walls;
        const bool whole = french || h.kind == Built::flats || roll(h.seed, 63) < 0.35;
        const double wide = whole ? w.len - 0.3 : (std::min)(w.len - 0.4, 2.4 + 0.8 * roll(h.seed, 64));
        const double s0 = whole ? 0.15 : 0.2 + (w.len - 0.4 - wide) * roll(h.seed, 65), s1 = s0 + wide;
        const int iron = french ? iScrolls : roll(h.seed, 66) < 0.6 ? iBars : iScrolls;
        for (int k = 1; k < h.floors && k < 9; ++k) {
            if (french && k != (h.floors > 3 ? 2 : 1) && k != h.floors - 1) continue;
            const double z = storey(h, k);
            if (z - (std::max)(walk, 0.0) < 2.6 || z > h.height - 1.8 || !room(j, 22)) continue;
            block(j.pen, w, s0, s1, 0, out, z - 0.15, z, kAll - kBack, french ? tMould : tRender);
            const double r = out - 0.04, top = z + 0.98;
            railing(j.pen, at(w, s0 + 0.04, r, z), at(w, s1 - 0.04, r, z), at(w, s1 - 0.04, r, top), at(w, s0 + 0.04, r, top), iron, 0, wide - 0.08);
            railing(j.pen, at(w, s0 + 0.04, 0, z), at(w, s0 + 0.04, r, z), at(w, s0 + 0.04, r, top), at(w, s0 + 0.04, 0, top), iron, 0, r);
            railing(j.pen, at(w, s1 - 0.04, r, z), at(w, s1 - 0.04, 0, z), at(w, s1 - 0.04, 0, top), at(w, s1 - 0.04, r, top), iron, 0, r);
        }
    }
}
void doorsteps(HouseJob& j) { // a step before a door in its garden, a slab over it
    const House& h = j.h;
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        if (!shown(j, i)) continue;
        const Side& w = j.wall[i];
        for (const Opening& q : doors_on(j, i)) {
            if (q.kind != Opening::door || gap_before(j, w, (q.s0 + q.s1) * 0.5) < 1.2) continue;
            const double s0 = (std::max)(0.05, q.s0 - 0.2), s1 = (std::min)(w.len - 0.05, q.s1 + 0.2);
            if (room(j, 8)) block(j.pen, w, s0, s1, 0, 0.42, -0.25, 0.1, kFront | kLeft | kRight | kTop, tCement);
            if (room(j, 10) && storey(h, 1) > 2.7 && roll(h.seed, 67) < j.like.awning) block(j.pen, w, s0, s1, 0, 0.75, 2.42, 2.54, kAll - kBack, tMould);
        }
    }
}

// ---- before the house ----
// How far straight out of a wall the street's paving is, or (kerb) its asphalt; -1: none near.
double reach(const HouseJob& j, V2d p, V2d n, bool kerb) {
    double d = 0;
    for (int i = 0; i < 8; ++i) {
        const Around::Street q = j.a.street(p + n * d);
        if (q.gap > 40 || q.walk <= 0) return -1;
        const double step = q.gap + (kerb ? q.walk : 0.0);
        d += step;
        if (d > 25 || d < -3) return -1;
        if (std::fabs(step) < 0.008) break;
    }
    return d;
}
struct Yard { // the ground between a wall and the sidewalk
    bool on = false, joined_a = false, joined_b = false, next_a = false, next_b = false; // (goes round the house's corner; a neighbour's begins there)
    double g = 0, k = 0;   // at s along the wall the sidewalk is g + k * s before it
    double ra = 0, rb = 0; // its sides: how far along for each metre out
    double s0 = 0, s1 = 0; // where its fence ends, along the wall
    double z0 = 0, z1 = 0; // how high the sidewalk is there
};
double before(const Yard& y, double s) { return y.g + y.k * s; }
bool inside(const std::vector<V2d>& p, V2d q) {
    bool in = false;
    for (std::size_t k = 0, i = p.size() - 1; k < p.size(); i = k++)
        if ((p[k].y > q.y) != (p[i].y > q.y) && q.x < (p[i].x - p[k].x) * (q.y - p[k].y) / (p[i].y - p[k].y) + p[k].x) in = !in;
    return in;
}
std::vector<Yard> yards_of(const HouseJob& j) {
    const House& h = j.h;
    const std::size_t n = h.poly.size();
    std::vector<Yard> y(n);
    if (!j.a.street || h.kind == Built::shed) return y;
    for (std::size_t i = 0; i < n; ++i) {
        const Side& w = j.wall[i];
        if (!shown(j, i) || w.len < 2.8) continue;
        double d[5] = {0, 0, 0, 0, 0};
        bool ok = true;
        for (int m = 0; m < 5 && ok; ++m) d[m] = reach(j, spot_of(w, w.len * (0.01 + 0.245 * m), 0), w.n, false), ok = d[m] > 0 && d[m] < 11;
        if (!ok) continue;
        double more = 0; // (a straight fence, and nowhere on the sidewalk)
        for (int m = 1; m < 4; ++m) more = (std::max)(more, d[0] + (d[4] - d[0]) * m / 4 - d[m]);
        const double ga = d[0] - more - 0.05, gb = d[4] - more - 0.05;
        if ((std::min)(ga, gb) < 1.0 || std::fabs(gb - ga) > 0.6 * w.len) continue;
        Yard q;
        q.g = ga, q.k = (gb - ga) / w.len, q.s1 = w.len;
        for (const double t : {0.08, 0.5, 0.92})
            for (const double r : {0.3, 0.65, 0.97}) {
                const V2d p = spot_of(w, w.len * t, before(q, w.len * t) * r);
                ok = ok && !inside(h.poly, p) && !(j.a.taken && j.a.taken(p));
            }
        q.on = ok;
        y[i] = q;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (!y[i].on) continue;
        const Side& w = j.wall[i];
        for (int end = 0; end < 2; ++end) {
            const std::size_t o = end ? (i + 1) % n : (i + n - 1) % n;
            const V2d c = end ? spot_of(w, w.len, 0) : w.a;
            const double way = end ? 1.0 : -1.0, deep = before(y[i], end ? w.len : 0.0);
            double r = 0;
            bool joined = false, next = false;
            const double turn = end ? cross(w.u, j.wall[o].u) : cross(j.wall[o].u, w.u);
            if (y[o].on && std::fabs(turn) > 0.1) { // the garden goes round the corner: to where the two fences meet
                const V2d p = spot_of(w, 0, y[i].g), u = w.u + w.n * y[i].k, q = spot_of(j.wall[o], 0, y[o].g), v = j.wall[o].u + j.wall[o].n * y[o].k;
                const V2d x = p + u * (cross(q - p, v) / cross(u, v));
                const double t = dot(x - c, w.n);
                if (t > 0.3 && std::fabs(dot(x - c, w.u) / t) < 6 && j.a.street(x).gap > -0.02) r = dot(x - c, w.u) / t, joined = true;
            }
            if (!joined && turn < -0.02) { // (a wall of its own runs out along it)
                const V2d v = end ? j.wall[o].u : j.wall[o].u * -1.0;
                if (const double t = dot(v, w.n); t > 0.1) r = way * (std::min)(0.0, way * dot(v, w.u) / t);
            }
            for (const auto& [a, b] : j.a.fronts) {
                if (joined) break;
                const V2d m = right_of(norm(b - a)), both = w.n + m;
                const double e = (std::min)(len(a - c), len(b - c)), t = dot(both, w.n), lean = dot(m, w.u) * way;
                if (e > 9 || t < 0.3) continue;
                const double half = dot(both, w.u) / t; // the line between the two
                if (e < 1.6) {
                    next = true;
                    if (way * half < way * r || r == 0) r = half;
                } else if (lean < -0.03) r = way * (std::min)(way * r, way * half + 0.5 * e / deep);
            }
            if (!joined) r = (std::clamp)(r, -1.2, 1.2);
            const auto reach_to = [&](double q) { return end ? (w.len + q * y[i].g) / (1 - q * y[i].k) : q * y[i].g / (1 - q * y[i].k); };
            double s = reach_to(r);
            if (!joined && way * r > 0) // (wider before than at the house: not over the sidewalk, nor over another's)
                if (const V2d p = spot_of(w, s, before(y[i], s)); j.a.street(p).gap < 0.02 || (j.a.taken && j.a.taken(p))) r = 0, s = reach_to(0);
            if (end) y[i].rb = r, y[i].s1 = s, y[i].joined_b = joined, y[i].next_b = next;
            else y[i].ra = r, y[i].s0 = s, y[i].joined_a = joined, y[i].next_a = next;
        }
        Yard& q = y[i];
        q.z0 = j.a.street(spot_of(w, q.s0, before(q, q.s0))).z, q.z1 = j.a.street(spot_of(w, q.s1, before(q, q.s1))).z;
    }
    for (Yard& q : y)
        if (q.on && (q.s1 - q.s0 < 1.8 || std::fabs(q.z1 - q.z0) > 3)) q.on = false;
    // (a corner both sides of which are not there any more)
    for (std::size_t i = 0; i < n; ++i) {
        if (y[i].joined_a && !y[(i + n - 1) % n].on) y[i].joined_a = false;
        if (y[i].joined_b && !y[(i + 1) % n].on) y[i].joined_b = false;
    }
    return y;
}
// Where houses stand round the outer side of a bend the ground before them narrows: how far in from a wall's end the next
// one's begins, `deep` metres before it.
double squeeze(const HouseJob& j, const Side& w, bool end, double deep) {
    const V2d c = end ? spot_of(w, w.len, 0) : w.a;
    double s = 0;
    for (const auto& [a, b] : j.a.fronts) {
        const V2d both = w.n + right_of(norm(b - a));
        const double e = (std::min)(len(a - c), len(b - c)), t = dot(both, w.n);
        if (e < 9 && t > 0.3) s = (std::max)(s, (end ? -1.0 : 1.0) * dot(both, w.u) / t * deep - e * 0.5);
    }
    return s;
}
// The drive over the sidewalk, from g0 and g1 metres before the wall at s0 and s1, and the kerb brought down to the street.
void over_walk(HouseJob& j, const Side& w, double s0, double s1, double g0, double g1) {
    if (!j.a.street || !room(j, 6)) return;
    const V2d p0 = spot_of(w, s0, g0), p1 = spot_of(w, s1, g1);
    double k0 = reach(j, p0, w.n, true), k1 = reach(j, p1, w.n, true);
    if ((std::min)(k0, k1) < 0.6 || (std::max)(k0, k1) > 9) return;
    const double in0 = (std::max)(0.0, squeeze(j, w, false, g0 + k0) - s0), in1 = (std::max)(0.0, squeeze(j, w, true, g1 + k1) - (w.len - s1));
    if (s1 - s0 - in0 - in1 < 1.6) return;
    const V2d b0 = p0 + w.u * in0, b1 = p1 - w.u * in1, mid = (b0 + b1) * 0.5;
    if (in0 > 0) k0 = reach(j, b0, w.n, true);
    if (in1 > 0) k1 = reach(j, b1, w.n, true);
    const double km = reach(j, mid, w.n, true);
    if ((std::min)({k0, k1, km}) < 0.6 || (std::max)({k0, k1, km}) > 9 || std::fabs(k0 - k1) > 1.5) return;
    const double more = (std::max)(0.0, (k0 + k1) * 0.5 - km);
    k0 -= more, k1 -= more;
    const V2d q0 = b0 + w.n * k0, q1 = b1 + w.n * k1;
    const Around::Street a = j.a.street(q0 - w.n * 0.05), b = j.a.street(q1 - w.n * 0.05), c = j.a.street(p0), d = j.a.street(p1);
    if (!a.plain || !b.plain || !c.plain || !d.plain || c.gap > 3 || d.gap > 3) return;
    for (const double t : {0.15, 0.5, 0.85})
        if (j.a.taken && (j.a.taken(p0 + w.n * (k0 * t)) || j.a.taken(p1 + w.n * (k1 * t)) || j.a.taken(mid + w.n * (km * t)))) return;
    constexpr double kLift = 0.014, kKerb = 0.15, kRun = 0.14, kFlare = 0.35;
    const P3 fa{q0.x, q0.y, a.z + kLift}, fb{q1.x, q1.y, b.z + kLift}, ha{p0.x, p0.y, c.z + kLift}, hb{p1.x, p1.y, d.z + kLift};
    quad(j.pen, fa, fb, hb, ha, tDrive);
    const V2d r0 = q0 + w.n * kRun, r1 = q1 + w.n * kRun, along = norm(q1 - q0) * kFlare, e0 = q0 - along + w.n * 0.004, e1 = q1 + along + w.n * 0.004;
    const double za = a.z - kKerb - 0.004, zb = b.z - kKerb - 0.004;
    const P3 ga{r0.x, r0.y, za}, gb{r1.x, r1.y, zb}, la{e0.x, e0.y, za}, lb{e1.x, e1.y, zb};
    quad(j.pen, ga, gb, fb, fa, tCement);
    const Uv lo{j.pen.shift, row_of(tCement, 0)}, lr{j.pen.shift + 0.05, row_of(tCement, 0)}, hi{j.pen.shift + 0.05, row_of(tCement, 0.2)};
    face(j.pen, std::vector<P3>{la, ga, fa}, std::vector<Uv>{lo, lr, hi}, j.pen.trim);
    face(j.pen, std::vector<P3>{gb, lb, fb}, std::vector<Uv>{lo, lr, hi}, j.pen.trim);
}
struct Span {
    double a = 0, b = 0;
    bool drive = false;
};
bool meet(const std::vector<Span>& v, double a, double b) {
    for (const Span& q : v)
        if (a < q.b + 0.25 && b > q.a - 0.25) return true;
    return false;
}
// A garage door of our own where a drawn wall has room for one: a frame, and the door set back in it.
void own_garage(HouseJob& j, std::size_t i, std::vector<Opening>& have) {
    const House& h = j.h;
    if (h.kind != Built::drawn || h.floors > 3 || roll(h.seed, 73) >= j.l.garage || !room(j, 24) || storey(h, 1) < 2.6) return;
    for (const Opening& q : have)
        if (q.kind == Opening::garage) return;
    for (Opening& q : have) {
        if (q.kind != Opening::bay) continue;
        const Side& w = j.wall[i];
        const double c = (q.s0 + q.s1) * 0.5, s0 = c - 1.4, s1 = c + 1.4;
        if (s0 < 0.1 || s1 > w.len - 0.1) continue;
        block(j.pen, w, s0, s0 + 0.18, 0, 0.045, -0.1, 2.42, kFront | kLeft | kRight | kTop, tRender);
        block(j.pen, w, s1 - 0.18, s1, 0, 0.045, -0.1, 2.42, kFront | kLeft | kRight | kTop, tRender);
        picture(j.pen, at(w, s0 + 0.18, 0.012, -0.02), at(w, s1 - 0.18, 0.012, -0.02), at(w, s1 - 0.18, 0.012, 2.24), at(w, s0 + 0.18, 0.012, 2.24), kDoorCell[(std::min)(kDoors - 1, static_cast<int>(roll(h.seed, 74) * kDoors))]);
        block(j.pen, w, s0 + 0.18, s1 - 0.18, 0, 0.045, 2.24, 2.42, kFront | kTop | kUnder, tRender);
        q.kind = Opening::garage, q.s0 = s0 + 0.18, q.s1 = s1 - 0.18;
        return;
    }
}
void grounds(HouseJob& j) {
    const House& h = j.h;
    const std::vector<Yard> yards = yards_of(j);
    // one fence for all of it
    const double chance = roll(h.seed, 81);
    enum { rails, hedge, low, open } fence = chance < j.l.railing ? rails : roll(h.seed, 82) < j.like.hedge ? hedge : roll(h.seed, 83) < (j.like.wall > 1.4 ? 0.96 : 0.6) ? low : open; // (behind walls: hardly anybody without one)
    const double foot = j.like.wall * (0.85 + 0.35 * roll(h.seed, 84)), rail = j.like.rail * (0.9 + 0.2 * roll(h.seed, 85)), tall = 0.9 + 0.5 * roll(h.seed, 86);
    const int iron = j.l.id.rfind("usa", 0) == 0 ? iPickets : roll(h.seed, 87) < 0.65 ? iSpears : iBars;
    const bool lawn = roll(h.seed, 88) < j.like.lawn;
    const bool walled_in = static_cast<bool>(j.a.wall); // (a high wall instead, which somebody else draws)
    bool gate_done = false;
    for (std::size_t c = 0; c < h.poly.size(); ++c) {
        const std::size_t i = (main_wall(h) + c) % h.poly.size();
        const Side& w = j.wall[i];
        const Yard& y = yards[i];
        if (!shown(j, i)) continue;
        std::vector<Opening> doors = doors_on(j, i);
        own_garage(j, i, doors);
        std::vector<Span> drives;
        for (const Opening& q : doors)
            if (q.kind == Opening::garage) {
                const double m = (q.s0 + q.s1) * 0.5, half = (std::clamp)((q.s1 - q.s0) * 0.5 + 0.1, 1.2, 1.7);
                const Span d{(std::max)(0.05, m - half), (std::min)(w.len - 0.05, m + half), true};
                if (drives.size() < 2 && !meet(drives, d.a, d.b)) drives.push_back(d);
            }
        if (!y.on) {
            if (h.kind != Built::shed || h.floors < 3)
                for (const Span& d : drives) over_walk(j, w, d.a, d.b, 0, 0);
            continue;
        }
        if (!room(j, 12)) return;
        double door = -1;
        for (const Opening& q : doors)
            if (q.kind == Opening::door && door < 0) door = (q.s0 + q.s1) * 0.5;
        const bool left = roll(h.seed, 89) < 0.5;
        const double a0 = (std::max)(0.0, y.s0) + 0.3, b0 = (std::min)(w.len, y.s1) - 0.3;
        // (a car stands in the garden where the house has no garage)
        if (drives.empty() && !gate_done && (std::min)(before(y, 0), before(y, w.len)) > 4.6 && b0 - a0 > 5.6 && roll(h.seed, 90) < j.l.garage) {
            const Span d = left ? Span{a0, a0 + 2.6, true} : Span{b0 - 2.6, b0, true};
            if (door < 0 || door < d.a - 0.7 || door > d.b + 0.7) drives.push_back(d);
        }
        if (door < 0) door = !drives.empty() ? (drives[0].a > w.len - drives[0].b ? drives[0].a * 0.5 : (drives[0].b + w.len) * 0.5) : w.len * (left ? 0.25 : 0.75);
        // the ground, from the sidewalk up (or down) to the door
        const auto level = [&](double s) { return y.z0 + (y.z1 - y.z0) * (s - y.s0) / (y.s1 - y.s0); };
        double lift = h.base - 0.03 - level(w.len * 0.5);
        if (j.a.ground)
            for (const double t : {0.05, 0.5, 0.95})
                for (const double r : {0.02, 0.5}) { // (r: how far out)
                    const double s = w.len * t;
                    lift = (std::max)(lift, (j.a.ground(spot_of(w, s, before(y, s) * r)) + 0.03 - level(s)) / (1 - r));
                }
        lift = (std::clamp)(lift, -1.0, 1.6);
        const auto ground = [&](double s, double out, double up) { // out: 0 at the wall, 1 at the fence
            const V2d q = spot_of(w, s, before(y, s) * out);
            return P3{q.x, q.y, level(s) + lift * (1 - out) + up};
        };
        std::vector<Span> mouths; // where the drives come out, within its own ground
        for (const Span& d : drives) mouths.push_back(Span{(std::max)(d.a, y.s0 + 0.2), (std::min)(d.b, y.s1 - 0.2), true});
        std::erase_if(mouths, [](const Span& d) { return d.b - d.a < 1.8; });
        if (mouths.size() < drives.size()) drives = mouths; // (no way in for a car)
        const P3 fa = ground(y.s0, 1, 0), fb = ground(y.s1, 1, 0);
        const double deep = (std::max)(before(y, 0), before(y, w.len));
        quad(j.pen, fa, fb, ground(w.len, 0, 0), ground(0, 0, 0), lawn ? tLawn : deep < 2.6 ? tPaving : tDrive);
        for (std::size_t m = 0; m < drives.size(); ++m) quad(j.pen, ground(mouths[m].a, 1, 0.03), ground(mouths[m].b, 1, 0.03), ground(drives[m].b, 0, 0.03), ground(drives[m].a, 0, 0.03), tDrive);
        const bool path = !gate_done && door > y.s0 + 0.8 && door < y.s1 - 0.8 && !meet(drives, door - 0.5, door + 0.5) && !meet(mouths, door - 0.5, door + 0.5);
        if (path && lawn) quad(j.pen, ground(door - 0.5, 1, 0.022), ground(door + 0.5, 1, 0.022), ground(door + 0.5, 0, 0.022), ground(door - 0.5, 0, 0.022), tPaving);
        // the fence, open where one goes in
        const Side f = side_of(V2d{fa.x, fa.y}, V2d{fb.x, fb.y}, y.z0, y.z1);
        const auto on_fence = [&](double s) { return (s - y.s0) / (y.s1 - y.s0) * f.len; };
        std::vector<Span> gaps;
        for (const Span& d : mouths) gaps.push_back(Span{on_fence(d.a), on_fence(d.b), true});
        if (path) gaps.push_back(Span{on_fence(door - 0.5), on_fence(door + 0.5), false});
        std::sort(gaps.begin(), gaps.end(), [](const Span& p, const Span& q) { return p.a < q.a; });
        gaps.push_back(Span{f.len, f.len + 9, false});
        const double thick = fence == hedge ? 0.62 : 0.18;
        double from = y.joined_a && fence != open ? thick : 0.0; // (at a corner the one fence runs up to the other)
        const double first = from;
        if (walled_in) {
            std::vector<std::pair<double, double>> open_;
            for (const Span& g : gaps)
                if (g.a < f.len) open_.push_back({g.a, g.b});
            j.a.wall(V2d{fa.x, fa.y}, V2d{fb.x, fb.y}, fa.z, fb.z, open_);
            gaps.clear();
        }
        for (const Span& g : gaps) {
            if (g.a - from > 0.12 && room(j, 14)) {
                const int ends = (from > first + 0.01 || !y.joined_a ? kLeft : 0) | kRight;
                if (fence == hedge) block(j.pen, f, from, g.a, -0.62, -0.08, -0.15, tall, kAll - kUnder, tHedge);
                else if (fence == open) quad(j.pen, at(f, from, 0, -0.3), at(f, g.a, 0, -0.3), at(f, g.a, 0, 0), at(f, from, 0, 0), tCement);
                else block(j.pen, f, from, g.a, -0.18, 0, -0.35, foot, kFront | kBack | kTop | ends, j.stone);
                if (fence == rails) {
                    const double r0 = from > first + 0.01 ? from : from * 0.5, r1 = g.a < f.len - 0.01 || !y.joined_b ? g.a : g.a - 0.09;
                    railing(j.pen, at(f, r0, -0.09, foot), at(f, r1, -0.09, foot), at(f, r1, -0.09, foot + rail), at(f, r0, -0.09, foot + rail), iron, r0, r1 - r0);
                }
            }
            if (g.a < f.len && (fence == rails || (fence == low && !g.drive)) && room(j, 4)) {
                const double z = fence == rails ? foot + rail : (std::max)(foot, 0.85);
                railing(j.pen, at(f, g.a, -0.09, 0.05), at(f, g.b, -0.09, 0.05), at(f, g.b, -0.09, z), at(f, g.a, -0.09, z), iGates, g.drive ? 0.0 : kGateWide, g.drive ? kGateWide : kIronWide - kGateWide);
            }
            from = (std::max)(from, (std::min)(g.b, f.len));
        }
        // a letter box by the gate
        if (path && !walled_in && roll(h.seed, 91) < j.like.post && room(j, 18)) {
            const double q = on_fence(door + 0.5) + 0.1, z = fence == rails || fence == low ? (std::max)(foot, 0.5) : 0.85;
            if (q + 0.3 < f.len && !meet(mouths, door + 0.5, door + 1.0)) {
                if (z > foot || fence == hedge || fence == open) block(j.pen, f, q + 0.08, q + 0.18, -0.2, -0.1, -0.05, z, kFront | kBack | kLeft | kRight, 0, pBlack);
                block(j.pen, f, q, q + 0.26, -0.24, -0.04, z, z + 0.34, kAll - kUnder, 0, static_cast<int>(roll(h.seed, 92) * 4));
            }
        }
        // towards the neighbours; what stands between two gardens is the one's whose left it is
        const double wall = fence == rails || fence == low ? (std::max)(foot, 0.5) : 0.55 + 0.3 * roll(h.seed, 93), back = fence == hedge ? 0.63 : 0.19;
        const bool walled = !walled_in && (fence != open || roll(h.seed, 94) < 0.35);
        const P3 wa = ground(0, 0, 0), wb = ground(w.len, 0, 0);
        if (walled_in && !y.joined_a) j.a.wall(V2d{wa.x, wa.y}, V2d{fa.x, fa.y}, wa.z, fa.z, {});
        if (walled_in && !y.joined_b && !y.next_b) j.a.wall(V2d{fb.x, fb.y}, V2d{wb.x, wb.y}, fb.z, wb.z, {});
        if (walled && !y.joined_a && room(j, 10)) {
            const Side d = side_of(V2d{fa.x, fa.y}, V2d{wa.x, wa.y}, fa.z, wa.z);
            if (d.len > back + 0.3) block(j.pen, d, back, d.len, 0.01, 0.13, -0.35, wall, kFront | kBack | kTop | kLeft, j.stone);
        }
        if (walled && !y.joined_b && !y.next_b && room(j, 10)) {
            const Side d = side_of(V2d{wb.x, wb.y}, V2d{fb.x, fb.y}, wb.z, fb.z);
            if (d.len > back + 0.3) block(j.pen, d, 0, d.len - back, 0.01, 0.13, -0.35, wall, kFront | kBack | kTop | kRight, j.stone);
        }
        for (const Span& d : mouths) over_walk(j, w, d.a, d.b, before(y, d.a), before(y, d.b));
        gate_done = true;
    }
}

// ---- the pictures ----
struct Dot { // a texel: its colour, 0..255
    double r = 0, g = 0, b = 0;
};
Dot lit(Dot c, double by) { return Dot{c.r + by, c.g + by, c.b + by}; }
Dot blend(Dot a, Dot b, double t) { return Dot{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
double part_of(double x) { return x - std::floor(x); }
int whole_of(double x) { return static_cast<int>(std::floor(x)); }
int around(int x, int n) { return ((x % n) + n) % n; }

// a band at x metres along (0..8) and t metres up; px, py: the texel, for its grain
Dot trim_dot(int trim, double x, double t, int px, int py) {
    const double g = grain(px, py, 5) - 0.5;
    const double soft = cloud(x * 2, t * 2, 16, 64, 11u + static_cast<unsigned>(trim)) - 0.5; // stains of half a metre
    if (trim == tTiles) { // clay pantiles
        const double row = t / (1.0 / 3), up = part_of(row), col = x / 0.2;
        const int r = whole_of(row), c = whole_of(col);
        const double round = std::sin(part_of(col) * 6.283185307);
        Dot o = blend(Dot{176, 92, 66}, Dot{150, 72, 52}, grain(c, r, 21));
        o = lit(o, round * 20 + soft * 34 + g * 16 + (up < 0.10 ? -46 : up < 0.2 ? 14 : 0));
        return grain(c, r, 22) > 0.93 ? blend(o, Dot{108, 84, 70}, 0.5) : o;
    }
    if (trim == tTilesDark || trim == tSlate) { // flat tiles, slates: half a one aside every other row
        const bool slate = trim == tSlate;
        const double high = slate ? 0.2 : 0.25, row = t / high, up = part_of(row);
        const int r = whole_of(row);
        const double col = x / 0.25 + (around(r, 2) ? 0.5 : 0.0), in = part_of(col);
        const int c = around(whole_of(col), 32);
        const double k = grain(c, r, 23);
        const Dot o = slate ? blend(Dot{84, 88, 96}, Dot{112, 114, 120}, k) : blend(Dot{116, 82, 68}, Dot{140, 100, 82}, k);
        return lit(o, soft * 24 + g * 14 + (up < 0.1 ? -30 : up < 0.18 ? 9 : 0) + (in < 0.035 || in > 0.965 ? -26 : 0));
    }
    if (trim == tZinc) { // sheets with a standing seam every half metre
        const double in = part_of(x / 0.5), streak = cloud(x * 8, t * 0.7, 64, 16, 24) - 0.5;
        const double seam = in < 0.04 ? 30 : in < 0.09 ? -34 : 0, lap = part_of(t / 2) < 0.012 ? -26 : 0;
        return lit(Dot{158, 165, 171}, soft * 18 + streak * 20 + g * 7 + seam + lap + (grain(whole_of(x / 0.5), whole_of(t / 2), 25) - 0.5) * 12);
    }
    if (trim == tSheet) { // corrugated iron, rust from its nails down
        const double wave = std::sin(part_of(x * 13) * 6.283185307);
        const Dot o = lit(Dot{164, 167, 167}, wave * 24 + soft * 20 + g * 9 + (part_of(x) < 0.012 ? -30 : 0) + (part_of(t / 2) < 0.012 ? -34 : 0));
        const double rust = cloud(x * 6, t * 1.5, 48, 16, 26) + (cloud(x * 26, t * 9, 208, 64, 27) - 0.5) * 0.6;
        return blend(o, Dot{138, 88, 58}, (std::clamp)((rust - 0.74) * 2.4, 0.0, 0.6));
    }
    if (trim == tBrick || trim == tStock) {
        const double row = t / 0.075, up = part_of(row);
        const int r = whole_of(row);
        const double col = x / 0.25 + (around(r, 2) ? 0.5 : 0.0), in = part_of(col);
        const double k = grain(around(whole_of(col), 32), r, 28);
        const Dot o = trim == tBrick ? blend(Dot{142, 72, 54}, Dot{174, 98, 74}, k) : blend(Dot{170, 146, 104}, Dot{128, 106, 80}, k);
        if (up < 0.16 || in < 0.045) return lit(Dot{178, 170, 158}, g * 16 + soft * 20);
        return lit(o, soft * 22 + g * 18);
    }
    if (trim == tRender) return lit(Dot{216, 210, 196}, soft * 16 + g * 9 - (t < 0.22 ? (0.22 - t) * 150 : 0) + (t > 1.14 ? 8 : 0));
    if (trim == tCement) return lit(Dot{158, 155, 149}, soft * 26 + g * 14 + (cloud(x * 12, t * 12, 96, 64, 29) - 0.5) * 14 - (t < 0.2 ? (0.2 - t) * 120 : 0));
    if (trim == tMould) { // the profile of a cornice, lit from above
        const double p = t / 0.5;
        const double shade = p > 0.86 ? 14 : p > 0.8 ? -40 : p > 0.55 ? 4 : p > 0.5 ? -34 : p > 0.2 ? -6 : p > 0.15 ? -30 : -14;
        return lit(Dot{222, 218, 208}, shade + soft * 12 + g * 7);
    }
    if (trim == tHedge) {
        const double leaf = cloud(x * 24, t * 24, 192, 64, 30) + (cloud(x * 60, t * 60, 480, 128, 31) - 0.5) * 0.9, tuft = cloud(x * 5, t * 5, 40, 16, 32) - 0.5;
        const Dot o = blend(Dot{34, 52, 26}, Dot{96, 122, 62}, (std::clamp)(leaf, 0.0, 1.0));
        return lit(o, tuft * 30 + g * 22 - (t < 0.25 ? (0.25 - t) * 90 : 0));
    }
    if (trim == tLawn) {
        const double blade = cloud(x * 40, t * 14, 320, 64, 33) - 0.5, big = cloud(x * 1.5, t * 1.5, 12, 8, 34) - 0.5;
        return lit(blend(Dot{92, 112, 56}, Dot{128, 134, 74}, (std::clamp)(0.5 + big, 0.0, 1.0)), blade * 44 + g * 22);
    }
    if (trim == tPaving) { // slabs of half a metre
        const double a = part_of(x / 0.5), b = part_of(t / 0.5);
        const double k = grain(whole_of(x / 0.5), whole_of(t / 0.5), 35) - 0.5;
        return lit(Dot{170, 164, 152}, k * 22 + soft * 16 + g * 13 + (a < 0.03 || b < 0.035 ? -44 : 0));
    }
    // the drive: concrete drawn across with a broom, a joint every metre and a half
    const double joint = part_of(t / 1.5) < 0.014 ? -40 : 0, broom = part_of(t / 0.1) < 0.22 ? -10 : 0;
    const double oil = cloud(x * 1.5, t * 1.5, 12, 8, 36);
    return lit(Dot{152, 149, 143}, soft * 24 + g * 13 + joint + broom - (oil > 0.66 ? (oil - 0.66) * 90 : 0));
}
// a cell at u, v (0..1 from its left and its top)
Dot door_dot(int k, double u, double v, double g) {
    const double rim = (std::min)({u, 1 - u, v});
    if (k == 0) { // white panels, four across
        const double a = part_of(u * 4), b = part_of(v * 4), in = (std::min)({a, 1 - a, b, 1 - b});
        return lit(Dot{214, 213, 208}, g * 5 + (in < 0.05 ? -34 : in < 0.13 ? 10 : 0) - (rim < 0.012 ? 60 : 0) - v * 10);
    }
    if (k == 1) { // upright boards
        const double a = part_of(u * 14);
        return lit(blend(Dot{122, 80, 50}, Dot{146, 100, 64}, grain(whole_of(u * 14), 3, 41)), g * 12 + (a < 0.08 ? -40 : 0) + (std::fabs(v - 0.5) < 0.02 ? -24 : 0) + (cloud(u * 60, v * 5, 60, 5, 42) - 0.5) * 22);
    }
    if (k == 2) { // a roller shutter
        const double b = part_of(v * 24);
        return lit(Dot{150, 153, 156}, g * 7 + (b < 0.2 ? -34 : b < 0.5 ? 12 : 0) - v * 12 + (cloud(u * 5, v * 3, 5, 3, 43) - 0.5) * 16);
    }
    // two leaves of iron sheet, painted green, glass over them
    const double a = part_of(u * 2), b = v;
    if (b > 0.1 && b < 0.26 && a > 0.1 && a < 0.9) return part_of(a * 6) < 0.12 ? Dot{40, 58, 48} : Dot{52, 60, 66};
    const double in = (std::min)({a, 1 - a, std::fabs(b - 0.32), 1 - b});
    return lit(Dot{52, 82, 66}, g * 7 + (in < 0.02 ? -26 : in < 0.05 ? 14 : 0) + (part_of(a * 8) < 0.1 && b > 0.36 ? -12 : 0));
}
Dot window_dot(int k, double u, double v, double g) {
    const Dot frame = k == 0 ? Dot{204, 206, 204} : Dot{232, 231, 226};
    const double edge = k == 0 ? 0.13 : 0.1, top = k == 0 ? 0.12 : 0.08;
    if (u < edge || u > 1 - edge || v < top || v > 0.93) return lit(k == 0 ? Dot{150, 156, 162} : Dot{206, 200, 188}, g * 8 + (v < top * 0.35 ? 20 : v > 0.965 ? -40 : 0)); // the surround
    const double a = (u - edge) / (1 - 2 * edge), b = (v - top) / (0.93 - top);
    const int across = k == 1 ? 1 : 2;
    const double x = part_of(a * across), y = k == 1 ? part_of(b * 2) : k == 0 ? part_of(b * 3) : b;
    const double bar = k == 0 ? 0.05 : 0.06;
    if (x < 0.07 * across || x > 1 - 0.07 * across || y < bar || y > 1 - bar) return lit(frame, g * 6 + (y > 1 - bar ? -22 : 0));
    const double glow = 44 + 48 * (1 - b) + (part_of(a * 1.2 + b * 0.8) < 0.22 ? 24 : 0);
    if (k == 1 && b < 0.42 && a > 0.1) return lit(Dot{150, 146, 138}, g * 6 - b * 40); // a curtain
    return Dot{glow * 0.86, glow * 0.98, glow * 1.12};
}
Dot plain_dot(int k, double u, double v, double g) {
    constexpr double kc[kPlains][3] = {{172, 40, 34}, {40, 41, 43}, {48, 78, 58}, {222, 222, 216}, {178, 104, 74}, {96, 118, 132}, {58, 66, 76}, {118, 82, 54}};
    return lit(Dot{kc[k][0], kc[k][1], kc[k][2]}, g * 8 - v * 14 - (std::fabs(u - 0.5) > 0.44 ? 8 : 0));
}
Dot piece_dot(int x, int y) { // the sheet's texel there
    const double g = grain(x, y, 6) - 0.5;
    if (y >= kCellsTop) {
        for (int k = 0; k < kDoors; ++k)
            if (const Cell& c = kDoorCell[k]; x >= c.x && x < c.x + c.w) return door_dot(k, (x - c.x + 0.5) / c.w, (y - c.y + 0.5) / c.h, g);
        for (int k = 0; k < kWindows; ++k)
            if (const Cell& c = kWindowCell[k]; x >= c.x && x < c.x + c.w) return window_dot(k, (x - c.x + 0.5) / c.w, (y - c.y + 0.5) / c.h, g);
        for (int k = 0; k < kPlains; ++k)
            if (const Cell& c = kPlainCell[k]; x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h) return plain_dot(k, (x - c.x + 0.5) / c.w, (y - c.y + 0.5) / c.h, g);
        return Dot{128, 128, 128};
    }
    int t = 0;
    while (t + 1 < kTrims && y >= kBands[t + 1].y) ++t;
    const Band& b = kBands[t];
    return trim_dot(t, (x + 0.5) * kWide / kW, b.tall * (b.y + b.h - kPad - (y + 0.5)) / (b.h - 2 * kPad), x, y);
}
// The ironwork: how much of it there is at x metres along (0..4), v from its top (0) to its foot (1); its colour too.
double bar_at(double x, double c, double half, double soft) { return (std::clamp)((half - std::fabs(x - c)) / soft + 0.5, 0.0, 1.0); }
double ring_at(double x, double y, double cx, double cy, double r, double half, double soft) { return bar_at(std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)), r, half, soft); }
double iron_at(int k, double x, double v, Dot& c) {
    constexpr double sx = 0.005, sv = 0.012; // (a texel's width)
    c = Dot{44, 45, 48};
    double a = 0;
    if (k == iSpears) { // bars with a point, every 12.5 cm
        const double q = part_of(x / 0.125) * 0.125 - 0.0625, tip = v < 0.1 ? 0.02 * v / 0.1 : 0.011;
        a = (std::max)(bar_at(q, 0, tip, sx), v > 0.1 && v < 0.14 ? bar_at(q, 0, 0.02, sx) : 0.0);
        a = (std::max)({a, bar_at(v, 0.22, 0.014, sv), bar_at(v, 0.92, 0.014, sv)});
        const double p = part_of(x / 2.0) * 2.0; // a post every two metres
        return (std::max)(a, bar_at(p, 0.03, 0.026, sx));
    }
    if (k == iScrolls) { // Paris: a belly of rings between thin bars, a hand rail
        const double q = part_of(x / 0.25) * 0.25, y = v; // (y: a metre)
        a = (std::max)({bar_at(v, 0.025, 0.026, sv), bar_at(v, 0.13, 0.011, sv), bar_at(v, 0.95, 0.018, sv), bar_at(v, 0.82, 0.01, sv)});
        a = (std::max)({a, bar_at(q, 0.0, 0.010, sx), bar_at(q, 0.25, 0.010, sx)});
        a = (std::max)({a, ring_at(q, y, 0.125, 0.32, 0.085, 0.009, 0.008), ring_at(q, y, 0.125, 0.63, 0.085, 0.009, 0.008), ring_at(q, y, 0.125, 0.475, 0.045, 0.009, 0.008)});
        return (std::max)({a, v > 0.13 && v < 0.24 ? bar_at(q, 0.125, 0.009, sx) : 0.0, v > 0.71 && v < 0.95 ? bar_at(q, 0.125, 0.009, sx) : 0.0, v > 0.82 && v < 0.95 ? bar_at(q, 0.0625, 0.008, sx) + bar_at(q, 0.1875, 0.008, sx) : 0.0});
    }
    if (k == iBars) { // plain upright bars
        const double q = part_of(x / 0.1) * 0.1;
        a = (std::max)({bar_at(q, 0.05, 0.009, sx), bar_at(v, 0.03, 0.03, sv), bar_at(v, 0.93, 0.018, sv)});
        const double p = part_of(x / 2.0) * 2.0;
        return (std::max)(a, bar_at(p, 0.025, 0.022, sx));
    }
    if (k == iPickets) { // white boards with a gap between them
        const double q = std::fabs(part_of(x / 0.125) * 0.125 - 0.0625), point = v < 0.12 ? 0.042 * (0.25 + 0.75 * v / 0.12) : 0.042;
        c = q < 0.036 ? Dot{228, 227, 221} : Dot{200, 199, 193};
        const double board = (std::clamp)((point - q) / sx + 0.5, 0.0, 1.0), rail = (std::max)(bar_at(v, 0.3, 0.045, sv), bar_at(v, 0.76, 0.045, sv));
        if (board < 0.5 && rail > 0.5) c = Dot{190, 189, 183};
        return (std::max)(board, rail);
    }
    // the gates: the drive's, two leaves with iron sheet at their foot; the path's, one
    const bool drive = x < kGateWide;
    const double wide = drive ? 1.5 : 1.0, q = part_of((drive ? x : x - kGateWide) / wide) * wide;
    a = (std::max)({bar_at(q, 0.03, 0.03, sx), bar_at(q, wide - 0.03, 0.03, sx), bar_at(v, 0.03, 0.03, sv), bar_at(v, 0.96, 0.035, sv), bar_at(v, 0.62, 0.02, sv)});
    if (v < 0.62) a = (std::max)(a, bar_at(part_of(q / 0.1) * 0.1, 0.05, 0.009, sx));
    if (v > 0.62 && v < 0.96) {
        c = lit(Dot{50, 52, 55}, part_of(q / 0.1) < 0.1 ? -12 : 0);
        a = 1;
    }
    return a;
}

std::uint16_t to565(double r, double g, double b) {
    const auto q = [](double v, int n) { return static_cast<int>((std::clamp)(v, 0.0, 255.0) * n / 255.0 + 0.5); };
    return static_cast<std::uint16_t>(q(r, 31) << 11 | q(g, 63) << 5 | q(b, 31));
}
bool save_cut(const fs::path& p, int w, int h, std::vector<float> f, const std::vector<Cell>& thin);
bool write_iron(const fs::path& p) {
    const int w = kIronW, h = kIronH;
    std::vector<float> f(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int k = (std::min)(y / kIronBand, kIrons - 1);
            Dot c;
            const double a = y >= kIrons * kIronBand ? 0.0 : iron_at(k, (x + 0.5) * kIronWide / kIronW, (y - k * kIronBand + 0.5) / kIronBand, c);
            float* q = &f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4];
            const double g = (grain(x, y, 51) - 0.5) * 10;
            q[0] = static_cast<float>(c.r + g), q[1] = static_cast<float>(c.g + g), q[2] = static_cast<float>(c.b + g), q[3] = static_cast<float>(a);
        }
    std::vector<Cell> bands;
    for (int k = 0; k < kIrons; ++k) bands.push_back(Cell{0, k * kIronBand, kIronW, kIronBand});
    return save_cut(p, w, h, std::move(f), bands);
}
// A picture (r, g, b 0..255, alpha 0..1) as DXT5 with its mipmaps: in each of them the thin parts are as thick to the eye as
// in the first, or a railing would be gone thirty metres off.
bool save_cut(const fs::path& p, int w, int h, std::vector<float> f, const std::vector<Cell>& thin) {
    const int w0 = w, h0 = h;
    int levels = 1;
    while ((w | h) >> levels) ++levels;
    std::uint32_t hd[32]{};
    hd[0] = 0x20534444, hd[1] = 124, hd[2] = 0xA1007;
    hd[3] = static_cast<std::uint32_t>(h), hd[4] = static_cast<std::uint32_t>(w);
    hd[5] = static_cast<std::uint32_t>(w / 4 * (h / 4) * 16), hd[7] = static_cast<std::uint32_t>(levels);
    hd[19] = 32, hd[20] = 4, hd[21] = 0x35545844; // "DXT5"
    hd[27] = 0x401008;
    std::vector<std::uint8_t> out;
    std::vector<double> seen(thin.size()); // the share of each that is iron
    for (int level = 0;; ++level) {
        for (std::size_t k = 0; k < thin.size() && h >= 32; ++k) {
            const int y0 = thin[k].y * h / h0, y1 = (thin[k].y + thin[k].h) * h / h0, x0 = thin[k].x * w / w0, x1 = (thin[k].x + thin[k].w) * w / w0;
            const auto share = [&](double by) {
                int n = 0;
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) n += f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + 3] * by >= 0.5;
                return static_cast<double>(n) / ((std::max)(1, y1 - y0) * (std::max)(1, x1 - x0));
            };
            if (level == 0) {
                seen[k] = share(1);
                continue;
            }
            double lo = 1, hi = 8;
            for (int t = 0; t < 9; ++t) {
                const double m = (lo + hi) * 0.5;
                (share(m) < seen[k] ? lo : hi) = m;
            }
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    float& a = f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + 3];
                    a = (std::min)(1.f, a * static_cast<float>(hi));
                }
        }
        const int bw = (std::max)(1, w / 4), bh = (std::max)(1, h / 4);
        for (int by = 0; by < bh; ++by)
            for (int bx = 0; bx < bw; ++bx) {
                std::uint64_t alpha = 0;
                std::uint32_t pick = 0;
                double lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
                const float* t[16];
                for (int i = 0; i < 16; ++i) {
                    const int x = (std::min)(bx * 4 + i % 4, w - 1), y = (std::min)(by * 4 + i / 4, h - 1);
                    t[i] = &f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4];
                    for (int c = 0; c < 3; ++c) lo[c] = (std::min)(lo[c], static_cast<double>(t[i][c])), hi[c] = (std::max)(hi[c], static_cast<double>(t[i][c]));
                }
                std::uint16_t c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
                if (c0 < c1) std::swap(c0, c1);
                const double span = (std::max)(1.0, hi[0] + hi[1] + hi[2] - lo[0] - lo[1] - lo[2]);
                for (int i = 0; i < 16; ++i) {
                    // alpha from 255 down to 0 in seven steps: 0 the first, 1 the last, 2..7 between
                    const int s = static_cast<int>((1 - (std::clamp)(static_cast<double>(t[i][3]), 0.0, 1.0)) * 7 + 0.5);
                    alpha |= static_cast<std::uint64_t>(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
                    const int q = static_cast<int>((hi[0] + hi[1] + hi[2] - t[i][0] - t[i][1] - t[i][2]) / span * 3 + 0.5); // 0 light .. 3 dark
                    pick |= (q <= 0 ? 0u : q >= 3 ? 1u : static_cast<std::uint32_t>(q) + 1u) << (2 * i);
                }
                out.push_back(255), out.push_back(0);
                for (int i = 0; i < 6; ++i) out.push_back(static_cast<std::uint8_t>(alpha >> (8 * i) & 255));
                out.push_back(static_cast<std::uint8_t>(c0 & 255)), out.push_back(static_cast<std::uint8_t>(c0 >> 8));
                out.push_back(static_cast<std::uint8_t>(c1 & 255)), out.push_back(static_cast<std::uint8_t>(c1 >> 8));
                for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(pick >> (8 * i) & 255));
            }
        if (w == 1 && h == 1) break;
        const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2);
        std::vector<float> g(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x)
                for (int c = 0; c < 4; ++c) {
                    float sum = 0;
                    for (int i = 0; i < 4; ++i)
                        sum += f[(static_cast<std::size_t>((std::min)(2 * y + i / 2, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(2 * x + i % 2, w - 1))) * 4 + static_cast<std::size_t>(c)];
                    g[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] = sum * 0.25f;
                }
        f.swap(g), w = nw, h = nh;
    }
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(hd), sizeof(hd));
    o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(o);
}
#include "routegen/house_wood.inc.cpp"
#include "rooftop.inc.cpp"
} // namespace

bool write_wood_textures(const fs::path& dir) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    const auto make = [&](const std::string& name, int w, int h, const auto& dot) { // (whole or not at all)
        if (fs::exists(dir / name, ec)) return;
        Image im;
        im.w = w, im.h = h;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const Dot c = dot(x, y);
                for (const double v : {c.b, c.g, c.r}) im.bgr.push_back(static_cast<std::uint8_t>((std::clamp)(v, 0.0, 255.0)));
            }
        const fs::path part = dir / (name + ".part");
        std::error_code e2;
        if (save_dds(part, im)) fs::rename(part, dir / name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (e2) ok = false, fs::remove(part, ec);
    };
    make(kWoodTexture, kWoodW, kWoodH, [](int x, int y) { return wood_dot(x, y); });
    make(kWoodFront, kFrontW, kFrontH, [](int x, int y) { return front_dot(x, y, false); });
    make(front_night(kWoodFront), kFrontW, kFrontH, [](int x, int y) { return front_dot(x, y, true); });
    return ok;
}

bool write_shape_textures(const fs::path& dir) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    const auto make = [&](const char* name, const auto& draw) { // (whole or not at all)
        if (fs::exists(dir / name, ec)) return;
        const fs::path part = dir / (std::string(name) + ".part");
        std::error_code e2;
        if (draw(part)) fs::rename(part, dir / name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (e2) ok = false, fs::remove(part, e2);
    };
    make(kPiecesTexture, [](const fs::path& p) {
        Image im;
        im.w = kW, im.h = kH;
        im.bgr.resize(static_cast<std::size_t>(kW) * static_cast<std::size_t>(kH) * 3);
        std::size_t i = 0;
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x) {
                const Dot c = piece_dot(x, y);
                for (const double v : {c.b, c.g, c.r}) im.bgr[i++] = static_cast<std::uint8_t>((std::clamp)(v, 0.0, 255.0));
            }
        return save_dds(p, im);
    });
    make(kIronTexture, [](const fs::path& p) { return write_iron(p); });
    make(kThingsTexture, [](const fs::path& p) { return write_things(p); });
    make(kThingsNight, [](const fs::path& p) { return write_things_night(p); });
    return ok;
}

double setback_of(const CityLook& l, unsigned street_seed) {
    if (l.setback <= 0 || roll(street_seed, 1) >= l.setback / 2.4) return 0;
    return (std::max)(1.5, static_cast<double>(l.setback)) * (0.85 + 0.3 * roll(street_seed, 2));
}

HouseShape plan_shape(House& h, const CityLook& l) {
    HouseShape o;
    const double area = h.poly.size() < 3 ? 0.0 : area_of(h.poly);
    const RoofTold& said = h.told; // (what the map says is so; only what it leaves open goes by chance)
    if (area < 20 || h.tall >= 0 || (h.kind == Built::shed && !said.pitched()) || said.shape == RoofTold::flat || said.shape == RoofTold::dome) { // (its outline must run counter-clockwise)
        h.gable = false;
        return o;
    }
    const Extent e = extent_of(h);
    const double wide = e.s1 - e.s0, deep = e.t1 - e.t0, full = area / (std::max)(1.0, wide * deep);
    const bool told = said.pitched();
    h.gable = false;
    int party = 0;
    for (std::size_t i = 0; i < h.poly.size(); ++i) party += looks(h, i) == Wall::party && wall_of(h, i).len > 3;
    const double steep = l.slope < 1 ? 30.0 : static_cast<double>(l.slope);
    if (told ? said.shape == RoofTold::mansard && h.floors >= 2 : h.floors >= 3 && deep > 7 && wide > 4 && area < 1600 && roll(h.seed, 3) < l.mansard) {
        o.roof = HouseShape::mansard, o.slope = 72.f;
        if (!told) h.height = storey(h, h.floors - 1), --h.floors; // (the map counts the storeys under it)
    } else if (told) {
        if (deep < 3 || wide < 3 || full < 0.5) return o;
        o.roof = said.shape == RoofTold::gable ? HouseShape::gable : said.shape == RoofTold::half_hip ? HouseShape::half_hip : said.shape == RoofTold::pyramid ? HouseShape::pyramid : said.shape == RoofTold::skillion ? HouseShape::skillion : HouseShape::hip;
        if (o.roof == HouseShape::gable && party == 0) { // its ridge along the longer side, unless the map has it otherwise
            o.across = (deep > wide * 1.08) != (said.across == 1);
            if (said.direction >= 0) o.across = std::fabs(dot(dir_of_heading(static_cast<double>(said.direction)), e.f.u)) > 0.7;
        }
        o.slope = static_cast<float>(o.roof == HouseShape::skillion ? 9.0 : (std::clamp)(steep < 18 ? steep + 10 : steep + 5 * (roll(h.seed, 6) - 0.5), 16.0, 50.0));
    } else if (h.floors <= (std::max)(3, l.storeys_hi) && deep > 3.5 && wide > 3 && (std::min)(deep, wide) < 17 && full > 0.62 && roll(h.seed, 4) < l.pitched) {
        const bool detached = party == 0 && full > 0.9, alps = l.wood > 0.5f; // (there no hips, and the gable looks to the street)
        const double kind = roll(h.seed, 5);
        o.roof = steep < 18 ? HouseShape::sheet : detached && kind < 0.45 && !alps ? HouseShape::hip : HouseShape::gable;
        o.across = o.roof == HouseShape::gable && detached && kind > (alps ? 0.3 : 0.8) && wide < deep * (alps ? 1.5 : 1.15);
        // (a row's roofs are alike, a house by itself is as it is)
        const double some = steep + (party > 0 ? 2.0 : 7.0) * (roll(h.seed, 6) - 0.5);
        o.slope = static_cast<float>(o.roof == HouseShape::sheet ? (std::clamp)(some, 4.0, 16.0) : (std::clamp)(steep < 18 ? some + 14 : some, 14.0, 55.0));
    }
    if (o.roof == HouseShape::flat) return o;
    const auto rise = [&] {
        double z = 0;
        const std::vector<Plane> f = planes_of(h, o);
        for (const Part& q : parts_of(h.poly, f))
            for (const V2d p : q.p) z = (std::max)(z, over(f[q.plane], p));
        return z;
    };
    double z = rise();
    const bool high = said.height > 0.3f && o.roof != HouseShape::mansard; // (it is as high as the map says)
    const double most = high ? (std::clamp)(static_cast<double>(said.height), 0.3, 8.9) : o.roof == HouseShape::sheet ? 1.15 : o.roof == HouseShape::mansard ? 9.0 : o.roof == HouseShape::skillion ? 2.4 : 4.6;
    if (z > most || (high && z > 0.01)) o.slope = static_cast<float>(std::atan(std::tan(o.slope * 0.017453292519943295) * most / z) * 57.29577951308232), z = rise();
    if (z < 0.1 || z > 9) { // (an outline no roof of ours fits)
        if (o.roof == HouseShape::mansard && !told) h.height += kMansard, ++h.floors;
        return HouseShape{};
    }
    o.mine = true, o.rise = static_cast<float>(z);
    h.gable = true;
    return o;
}

int add_shape(o3d::WritableMesh& m, const House& h, const CityLook& l, const HouseShape& s, const Around& a) {
    if (h.poly.size() < 3 || area_of(h.poly) < 8) return 0;
    Pen pen{m};
    pen.trim = static_cast<std::uint16_t>(material_index(m, kPiecesTexture)), pen.iron = static_cast<std::uint16_t>(material_index(m, kIronTexture));
    pen.shift = std::floor(roll(h.seed, 7) * 16) / 16;
    const Taste& like = taste_of(l);
    HouseJob j{pen, h, l, s, a, like, {}, roll(h.seed, 8) < 0.7 ? like.stone : like.other};
    double round = 0;
    for (std::size_t i = 0; i < h.poly.size(); ++i) j.wall.push_back(wall_of(h, i)), round += j.wall.back().len;
    if (a.fittings) j.most = trim_budget(h.floors, round);
    std::vector<Plane> f;
    if (s.mine && h.roofed) {
        f = planes_of(h, s);
        const Cover cover = cover_of(pen, h, l, s, like);
        roof(j, f, cover);
        if (s.roof == HouseShape::mansard) cornices(j, f), dormers(j, f);
    }
    if (h.tall >= 0) { // (its balconies and bays are on its picture)
        grounds(j), cornices(j, f);
        if (!a.fittings || !h.roofed) return pen.n;
        j.most = pen.n + 1000;
        parapet(j), rooftop(j);
        return pen.n;
    }
    chimneys(j, f);
    House lone = h;
    if (h.alike > 0) lone.seed = h.own; // (houses alike, each garden its own)
    HouseJob yard{pen, lone, l, s, a, like, j.wall, j.stone};
    grounds(yard);
    if (s.roof != HouseShape::mansard) cornices(j, f);
    if (l.wood > 0 && h.roofed && wooden(h, l, s)) wooden_storey(j, f);
    bay_window(j);
    if (l.wood > 0 && s.mine) wooden_balcony(j, f);
    else if (!tall_front(j)) balconies(j);
    doorsteps(j);
    if (s.roof != HouseShape::mansard) dormers(j, f);
    if (!a.fittings) return pen.n;
    units(j);
    if (!h.roofed) return pen.n;
    j.most = pen.n + 30;
    if (s.mine) return on_slopes(j, f), pen.n;
    j.most = pen.n + 1000; // (what stands on a flat roof has a budget of its own)
    parapet(j);
    if (h.told.shape == RoofTold::dome) dome(j);
    else rooftop(j);
    return pen.n;
}

} // namespace omsi::routegen
