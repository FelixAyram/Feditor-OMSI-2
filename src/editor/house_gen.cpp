// The houses of the story one can go into (include/omsi/house_gen.hpp).
#include "omsi/house_gen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace omsi::house {

namespace {

constexpr float kOut = 0.2f, kIn = 0.1f; // thickness of the walls
constexpr float kFloor = 0.1f;
constexpr float kHigh = 2.6f;            // from floor to ceiling
constexpr float kBody = 0.27f;           // half of who walks, and a little to spare
constexpr float kSill = 0.95f, kLintel = 2.1f;

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull) {}
    std::uint32_t next() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return static_cast<std::uint32_t>((s * 0x2545F4914F6CDD1Dull) >> 32);
    }
    float f(float a, float b) { return a + (b - a) * static_cast<float>(next() / 4294967296.0); }
    int i(int n) { return n > 0 ? static_cast<int>(next() % static_cast<std::uint32_t>(n)) : 0; }
};

struct Rect {
    float x0, y0, x1, y1;
    [[nodiscard]] bool meets(const Rect& o) const { return x0 < o.x1 - 0.005f && o.x0 < x1 - 0.005f && y0 < o.y1 - 0.005f && o.y0 < y1 - 0.005f; }
};

struct Hole { // in a wall, along it and up from the floor
    float a, b, z0, z1;
    bool door;
};

struct Wall { // between a room and another, or the outside
    int axis = 0;  // 0: runs along x
    float c = 0.f; // where, on the other axis: the edge of the rooms
    float a = 0.f, b = 0.f;
    int lo = -1, hi = -1; // the room on the side of the lower c, of the higher
    std::vector<Hole> holes;
};

struct Look {
    std::string wood, tiles, outside, roof, door;
    std::uint32_t outside_tint = 0xFFFFFF, wall_tint[8] = {};
};

Solid solid_of(float x0, float y0, float z0, float x1, float y1, float z1) { return {(x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2, 0.f, z0, z1}; }

// ---- the building ----

struct Builder {
    House& h;
    const Look& look;

    Mesh& mesh(Surface s, int room, const std::string& tex, std::uint32_t tint = 0xFFFFFF) {
        for (auto& m : h.meshes)
            if (m.surface == s && m.room == room && m.texture == tex && m.tint == tint) return m;
        h.meshes.push_back({s, room, tex, tint, {}, {}});
        return h.meshes.back();
    }
    // Four corners, the way round seen from the side it faces
    static void quad(Mesh& m, const std::array<std::array<float, 3>, 4>& p, float per_m = 0.5f) {
        const float ux = p[1][0] - p[0][0], uy = p[1][1] - p[0][1], uz = p[1][2] - p[0][2];
        const float vx = p[2][0] - p[0][0], vy = p[2][1] - p[0][1], vz = p[2][2] - p[0][2];
        float n[3] = {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-7f) return;
        for (float& q : n) q /= l;
        const auto at = static_cast<std::uint32_t>(m.v.size());
        for (const auto& q : p) {
            Vertex v{q[0], q[1], q[2], n[0], n[1], n[2], 0.f, 0.f};
            if (std::fabs(n[2]) > 0.9f) v.u = q[0], v.v = q[1];
            else if (std::fabs(n[2]) > 0.1f) { // a slope: up along it
                const float run = std::hypot(n[0], n[1]);
                v.u = std::fabs(n[0]) > std::fabs(n[1]) ? q[1] : q[0];
                v.v = -q[2] / (std::max)(run, 0.1f);
            } else v.u = std::fabs(n[0]) > std::fabs(n[1]) ? q[1] : q[0], v.v = -q[2];
            v.u *= per_m, v.v *= per_m;
            m.v.push_back(v);
        }
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) m.idx.push_back(at + k);
    }
    static void box(Mesh& m, float x0, float y0, float z0, float x1, float y1, float z1, float per_m = 0.5f) {
        quad(m, {{{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}}, per_m);
        quad(m, {{{x1, y1, z0}, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}}}, per_m);
        quad(m, {{{x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}}}, per_m);
        quad(m, {{{x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}}}, per_m);
        quad(m, {{{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}}, per_m);
        quad(m, {{{x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}}}, per_m);
    }
    // An upright piece of a wall's face: along axis from a to b, at c, looking to the higher c or to the lower
    static void upright(Mesh& m, int axis, float c, float a, float b, float z0, float z1, bool to_high) {
        if (b - a < 1e-4f || z1 - z0 < 1e-4f) return;
        if (axis == 0) {
            if (to_high) std::swap(a, b);
            quad(m, {{{a, c, z0}, {b, c, z0}, {b, c, z1}, {a, c, z1}}});
        } else {
            if (!to_high) std::swap(a, b);
            quad(m, {{{c, a, z0}, {c, b, z0}, {c, b, z1}, {c, a, z1}}});
        }
    }
    static void face(Mesh& m, const Wall& w, float c, float a, float b, float z0, float z1, bool to_high) {
        float at = a;
        for (const auto& o : w.holes) {
            upright(m, w.axis, c, at, o.a, z0, z1, to_high);
            upright(m, w.axis, c, o.a, o.b, z0, kFloor + o.z0, to_high);
            upright(m, w.axis, c, o.a, o.b, kFloor + o.z1, z1, to_high);
            at = o.b;
        }
        upright(m, w.axis, c, at, b, z0, z1, to_high);
    }
    void solid(int axis, float c0, float c1, float a, float b, float z0, float z1) {
        if (b - a < 0.01f) return;
        h.solids.push_back(axis == 0 ? solid_of(a, c0, z0, b, c1, z1) : solid_of(c0, a, z0, c1, b, z1));
    }
    Mesh& inside(int room) {
        const bool bath = h.rooms[static_cast<std::size_t>(room)].kind == Room::Bathroom;
        return mesh(Surface::Wall, room, bath ? "casa_azulejo.dds" : "casa_revoque.dds", look.wall_tint[room & 7]);
    }

    void wall(Wall& w, float top_out) {
        std::sort(w.holes.begin(), w.holes.end(), [](const Hole& p, const Hole& q) { return p.a < q.a; });
        const bool outer = w.lo < 0 || w.hi < 0;
        const float c0 = outer ? (w.lo < 0 ? w.c - kOut : w.c) : w.c - kIn / 2, c1 = outer ? (w.lo < 0 ? w.c : w.c + kOut) : w.c + kIn / 2;
        const float top = kFloor + kHigh;
        if (w.lo >= 0) face(inside(w.lo), w, c0, w.a, w.b, kFloor, top, false);
        if (w.hi >= 0) face(inside(w.hi), w, c1, w.a, w.b, kFloor, top, true);
        if (outer) face(mesh(Surface::Outside, -1, look.outside, look.outside_tint), w, w.lo < 0 ? c0 : c1, w.a, w.b, -0.8f, top_out, w.lo >= 0);
        auto& frame = mesh(Surface::Frame, -1, "casa_marco.dds");
        float at = w.a;
        for (const auto& o : w.holes) {
            solid(w.axis, c0, c1, at, o.a, kFloor, top);
            if (!o.door) solid(w.axis, c0, c1, o.a, o.b, kFloor, top);
            at = o.b;
            // round the hole
            const float z0 = kFloor + o.z0, z1 = kFloor + o.z1;
            const auto p = [&](float a, float c, float z) { return w.axis == 0 ? std::array<float, 3>{a, c, z} : std::array<float, 3>{c, a, z}; };
            const auto ring = [&](std::array<float, 3> q0, std::array<float, 3> q1, std::array<float, 3> q2, std::array<float, 3> q3) {
                if (w.axis == 0) quad(frame, {{q0, q1, q2, q3}});
                else quad(frame, {{q3, q2, q1, q0}});
            };
            ring(p(o.a, c0, z0), p(o.a, c1, z0), p(o.a, c1, z1), p(o.a, c0, z1));
            ring(p(o.b, c1, z0), p(o.b, c0, z0), p(o.b, c0, z1), p(o.b, c1, z1));
            ring(p(o.a, c0, z1), p(o.a, c1, z1), p(o.b, c1, z1), p(o.b, c0, z1));
            if (o.z0 > 0.f) ring(p(o.a, c1, z0), p(o.a, c0, z0), p(o.b, c0, z0), p(o.b, c1, z0));
            if (o.door) continue;
            const float m = (c0 + c1) / 2, bar = 0.05f;
            const auto slat = [&](float a, float b, float y0, float y1, float thick) {
                if (w.axis == 0) box(frame, a, m - thick, y0, b, m + thick, y1);
                else box(frame, m - thick, a, y0, m + thick, b, y1);
            };
            slat(o.a, o.a + bar, z0, z1, 0.03f), slat(o.b - bar, o.b, z0, z1, 0.03f);
            slat(o.a + bar, o.b - bar, z0, z0 + bar, 0.03f), slat(o.a + bar, o.b - bar, z1 - bar, z1, 0.03f);
            if (o.b - o.a > 0.9f) slat((o.a + o.b) / 2 - bar / 2, (o.a + o.b) / 2 + bar / 2, z0 + bar, z1 - bar, 0.025f);
            auto& glass = mesh(Surface::Glass, -1, "casa_vidrio.dds");
            upright(glass, w.axis, m, o.a + bar, o.b - bar, z0 + bar, z1 - bar, true);
            upright(glass, w.axis, m, o.a + bar, o.b - bar, z0 + bar, z1 - bar, false);
        }
        solid(w.axis, c0, c1, at, w.b, kFloor, top);
    }

    void roof(float w, float d, float walls, float top, int storeys) {
        auto& out = mesh(Surface::Outside, -1, look.outside, look.outside_tint);
        const float x = w / 2, y = d / 2;
        for (const float sx : {-1.f, 1.f})
            for (const float sy : {-1.f, 1.f}) { // the corners, where the outer faces do not reach
                const float cx0 = sx < 0 ? -x : x - kOut, cy0 = sy < 0 ? -y : y - kOut;
                upright(out, 0, sy * y, cx0, cx0 + kOut, -0.8f, walls, sy > 0);
                upright(out, 1, sx * x, cy0, cy0 + kOut, -0.8f, walls, sx > 0);
                h.solids.push_back(solid_of(cx0, cy0, kFloor, cx0 + kOut, cy0 + kOut, kFloor + kHigh));
            }
        // the floor above is only seen from outside: dark panes
        auto& pane = mesh(Surface::Glass, -1, "casa_ventana.dds");
        auto& frame = mesh(Surface::Frame, -1, "casa_marco.dds");
        for (int k = 1; k < storeys; ++k)
            for (int side = 0; side < 4; ++side) {
                const float len = side < 2 ? w : d, z0 = kFloor + 2.9f * static_cast<float>(k) + 0.9f, z1 = z0 + 1.2f;
                if (z1 > walls - 0.15f) continue;
                const int n = (std::max)(1, static_cast<int>(len / 3.2f));
                for (int i = 0; i < n; ++i) {
                    const float a = -len / 2 + len * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
                    const float c = (side < 2 ? y : x) * (side & 1 ? 1.f : -1.f), s = side & 1 ? 1.f : -1.f;
                    upright(frame, side < 2 ? 0 : 1, c + s * 0.01f, a - 0.68f, a + 0.68f, z0 - 0.08f, z1 + 0.08f, side & 1);
                    upright(pane, side < 2 ? 0 : 1, c + s * 0.02f, a - 0.6f, a + 0.6f, z0, z1, side & 1);
                }
            }
        auto& r = mesh(Surface::Roof, -1, look.roof);
        const float over = 0.35f;
        if (top - walls < 0.7f) { // flat, with its parapet
            auto& slab = mesh(Surface::Stone, -1, "casa_cemento.dds");
            box(slab, -x + kOut, -y + kOut, walls - 0.25f, x - kOut, y - kOut, walls - 0.1f);
            const float p = (std::max)(top, walls + 0.25f);
            const float lo = walls - 0.25f; // (from under the slab: no slit beside it)
            box(out, -x, -y, lo, x, -y + kOut, p), box(out, -x, y - kOut, lo, x, y, p);
            box(out, -x, -y + kOut, lo, -x + kOut, y - kOut, p), box(out, x - kOut, -y + kOut, lo, x, y - kOut, p);
            return;
        }
        // two slopes, the ridge along the longer side
        const bool along_x = w >= d;
        const float half = along_x ? y : x, len = along_x ? x : y, rise = top - walls, drop = rise * over / half, t = 0.12f;
        const auto p = [&](float a, float c, float z) { return along_x ? std::array<float, 3>{a, c, z} : std::array<float, 3>{-c, a, z}; };
        for (const float s : {-1.f, 1.f}) {
            const float e = len + over;
            const auto lo0 = p(-e * s, s * -(half + over), walls - drop), lo1 = p(e * s, s * -(half + over), walls - drop), hi1 = p(e * s, 0.f, top), hi0 = p(-e * s, 0.f, top);
            const auto up = [&](std::array<float, 3> q) { return q[2] += t, q; };
            quad(r, {{up(lo0), up(lo1), up(hi1), up(hi0)}});
            quad(frame, {{lo1, lo0, hi0, hi1}});
            quad(frame, {{lo0, lo1, up(lo1), up(lo0)}});
            quad(frame, {{lo1, hi1, up(hi1), up(lo1)}});
            quad(frame, {{hi0, lo0, up(lo0), up(hi0)}});
        }
        for (const float s : {-1.f, 1.f}) { // the gables
            const auto a = p(s * len, -s * half, walls), b = p(s * len, s * half, walls), c = p(s * len, 0.f, top);
            quad(out, {{a, b, c, c}});
            if (rise > 1.8f) { // the attic's window
                const int axis = along_x ? 1 : 0;
                upright(frame, axis, s * (len + 0.01f), -0.53f, 0.53f, walls + 0.22f, walls + 1.28f, s > 0.f);
                upright(pane, axis, s * (len + 0.02f), -0.45f, 0.45f, walls + 0.3f, walls + 1.2f, s > 0.f);
            }
        }
    }
};

// ---- the furniture ----

struct Placer {
    House& h;
    const std::vector<Piece>& pieces;
    const std::vector<Wall>& walls;
    Rng& rng;
    int tier;
    int room = 0;
    Rect in{};
    std::vector<Rect> full, clear, gates; // what there is; what stays free before it; the floor at the doors
    std::vector<std::array<float, 2>> spots;

    void enter(int r) {
        room = r;
        const auto& q = h.rooms[static_cast<std::size_t>(r)];
        const float m = kIn / 2 + 0.02f;
        in = {q.x0 + m, q.y0 + m, q.x1 - m, q.y1 - m};
        full.clear(), clear.clear(), gates.clear(), spots.clear();
        for (const auto& w : walls) {
            if (w.lo != r && w.hi != r) continue;
            for (const auto& o : w.holes) {
                if (!o.door) continue;
                const float s = w.hi == r ? 1.f : -1.f, c0 = w.c, c1 = w.c + s * 0.98f;
                Rect g = w.axis == 0 ? Rect{o.a - 0.05f, (std::min)(c0, c1), o.b + 0.05f, (std::max)(c0, c1)} : Rect{(std::min)(c0, c1), o.a - 0.05f, (std::max)(c0, c1), o.b + 0.05f};
                gates.push_back(g), clear.push_back(g);
                const float mid = (o.a + o.b) / 2, c = w.c + s * 0.45f;
                spots.push_back(w.axis == 0 ? std::array<float, 2>{mid, c} : std::array<float, 2>{c, mid});
            }
        }
    }
    [[nodiscard]] bool free(const Rect& r) const {
        if (r.x0 < in.x0 - 0.001f || r.y0 < in.y0 - 0.001f || r.x1 > in.x1 + 0.001f || r.y1 > in.y1 + 0.001f) return false;
        for (const auto& o : full)
            if (r.meets(o)) return false;
        for (const auto& o : clear)
            if (r.meets(o)) return false;
        return true;
    }
    // Whether one still gets from each door to every other and to all there is to use
    [[nodiscard]] bool walkable(const Rect* more, int n_more, const std::array<float, 2>* spot) const {
        constexpr float kCell = 0.1f;
        const int nx = static_cast<int>((in.x1 - in.x0) / kCell) + 1, ny = static_cast<int>((in.y1 - in.y0) / kCell) + 1;
        std::vector<char> g(static_cast<std::size_t>(nx * ny), 0);
        const auto block = [&](const Rect& r) {
            const int x0 = (std::max)(0, static_cast<int>(std::ceil((r.x0 - kBody - in.x0) / kCell))), x1 = (std::min)(nx - 1, static_cast<int>(std::floor((r.x1 + kBody - in.x0) / kCell)));
            const int y0 = (std::max)(0, static_cast<int>(std::ceil((r.y0 - kBody - in.y0) / kCell))), y1 = (std::min)(ny - 1, static_cast<int>(std::floor((r.y1 + kBody - in.y0) / kCell)));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) g[static_cast<std::size_t>(y * nx + x)] = 1;
        };
        block({in.x0 - 1.f, in.y0 - 1.f, in.x0 - 0.02f, in.y1 + 1.f}), block({in.x1 + 0.02f, in.y0 - 1.f, in.x1 + 1.f, in.y1 + 1.f}); // the walls
        block({in.x0 - 1.f, in.y0 - 1.f, in.x1 + 1.f, in.y0 - 0.02f}), block({in.x0 - 1.f, in.y1 + 0.02f, in.x1 + 1.f, in.y1 + 1.f});
        for (const auto& r : full) block(r);
        for (int i = 0; i < n_more; ++i) block(more[i]);
        const auto cell = [&](const std::array<float, 2>& p) {
            const int x = (std::clamp)(static_cast<int>(std::lround((p[0] - in.x0) / kCell)), 0, nx - 1), y = (std::clamp)(static_cast<int>(std::lround((p[1] - in.y0) / kCell)), 0, ny - 1);
            return y * nx + x;
        };
        std::vector<int> want;
        for (const auto& s : spots) want.push_back(cell(s));
        if (spot) want.push_back(cell(*spot));
        if (want.empty()) return true;
        for (const int w : want)
            if (g[static_cast<std::size_t>(w)] == 1) return false;
        std::vector<int> q{want[0]};
        g[static_cast<std::size_t>(want[0])] = 2;
        for (std::size_t k = 0; k < q.size(); ++k) {
            const int x = q[k] % nx, y = q[k] / nx;
            const int to[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
            for (const auto& t : to)
                if (t[0] >= 0 && t[1] >= 0 && t[0] < nx && t[1] < ny)
                    if (auto& c = g[static_cast<std::size_t>(t[1] * nx + t[0])]; c == 0) c = 2, q.push_back(t[1] * nx + t[0]);
        }
        return std::all_of(want.begin(), want.end(), [&](int w) { return g[static_cast<std::size_t>(w)] == 2; });
    }
    // The pieces of a kind: those for the house first, then any other
    std::vector<const Piece*> of(const char* kind) {
        std::vector<const Piece*> a, b;
        for (const auto& p : pieces)
            if (p.kind == kind) (p.tiers >> tier & 1u ? a : b).push_back(&p);
        for (std::size_t i = a.size(); i > 1; --i) std::swap(a[i - 1], a[static_cast<std::size_t>(rng.i(static_cast<int>(i)))]);
        std::sort(b.begin(), b.end(), [](const Piece* p, const Piece* q) { return p->w * p->d < q->w * q->d; });
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }
    Item& put(const Piece& p, float x, float y, float z, float yaw, Use use = Use::None, float ax = 0.f, float ay = 0.f) {
        Item i;
        i.kind = p.kind, i.model = p.model, i.x = x, i.y = y, i.z = kFloor + z, i.yaw = yaw, i.w = p.w, i.d = p.d, i.h = p.h;
        i.room = room, i.use = use, i.at[0] = ax, i.at[1] = ay;
        h.items.push_back(i);
        return h.items.back();
    }
    [[nodiscard]] bool window_behind(int side, float a, float b) const {
        const auto& q = h.rooms[static_cast<std::size_t>(room)];
        for (const auto& w : walls) {
            const bool mine = side == 0 ? w.axis == 0 && w.lo == room && w.c == q.y1 : side == 1 ? w.axis == 1 && w.hi == room && w.c == q.x0 : side == 2 ? w.axis == 0 && w.hi == room && w.c == q.y0 : w.axis == 1 && w.lo == room && w.c == q.x1;
            if (!mine) continue;
            for (const auto& o : w.holes)
                if (!o.door && a < o.b - 0.05f && o.a < b - 0.05f) return true;
        }
        return false;
    }

    struct Spot {
        float x, y, yaw, score;
        int side;
        Rect r, front;
        std::array<float, 2> at;
    };
    // With its back to a wall. room_before: metres kept free in front of it. like: how good a place is
    template <class Like>
    int wall(const char* kind, Use use, float before, Like&& like) { // -> in h.items, -1: there is no place
        for (const Piece* p : of(kind)) {
            std::vector<Spot> all;
            for (int side = 0; side < 4; ++side) { // 0 the far wall, 1 the left, 2 the near, 3 the right
                const bool lx = side % 2 == 0;
                const float a0 = (lx ? in.x0 : in.y0) + p->w / 2, a1 = (lx ? in.x1 : in.y1) - p->w / 2;
                if (a1 < a0) continue;
                const int n = (std::max)(1, static_cast<int>((a1 - a0) / 0.1f));
                for (int k = 0; k <= n; ++k) {
                    const float a = a0 + (a1 - a0) * static_cast<float>(k) / static_cast<float>(n);
                    if (p->h > kSill + 0.1f && window_behind(side, a - p->w / 2, a + p->w / 2)) continue;
                    Spot s;
                    s.side = side;
                    const float wl = a - p->w / 2, wh = a + p->w / 2;
                    if (side == 0) s.yaw = 0.f, s.x = a, s.y = in.y1 - p->d / 2, s.r = {wl, in.y1 - p->d, wh, in.y1}, s.front = {wl, s.r.y0 - before, wh, s.r.y0}, s.at = {a, s.r.y0 - 0.35f};
                    else if (side == 1) s.yaw = 90.f, s.x = in.x0 + p->d / 2, s.y = a, s.r = {in.x0, wl, in.x0 + p->d, wh}, s.front = {s.r.x1, wl, s.r.x1 + before, wh}, s.at = {s.r.x1 + 0.35f, a};
                    else if (side == 2) s.yaw = 180.f, s.x = a, s.y = in.y0 + p->d / 2, s.r = {wl, in.y0, wh, in.y0 + p->d}, s.front = {wl, s.r.y1, wh, s.r.y1 + before}, s.at = {a, s.r.y1 + 0.35f};
                    else s.yaw = -90.f, s.x = in.x1 - p->d / 2, s.y = a, s.r = {in.x1 - p->d, wl, in.x1, wh}, s.front = {s.r.x0 - before, wl, s.r.x0, wh}, s.at = {s.r.x0 - 0.35f, a};
                    // (what is narrow and in a corner is used from a bit to the side: one does not fit against the wall)
                    s.at = {(std::clamp)(s.at[0], in.x0 + 0.33f, in.x1 - 0.33f), (std::clamp)(s.at[1], in.y0 + 0.33f, in.y1 - 0.33f)};
                    if (!free(s.r)) continue;
                    if (s.front.x0 < in.x0 - 0.01f || s.front.y0 < in.y0 - 0.01f || s.front.x1 > in.x1 + 0.01f || s.front.y1 > in.y1 + 0.01f) continue;
                    if (std::any_of(full.begin(), full.end(), [&](const Rect& o) { return s.front.meets(o); })) continue;
                    s.score = like(s, *p) + rng.f(0.f, 0.15f);
                    if (s.score > -1e8f) all.push_back(s);
                }
            }
            std::sort(all.begin(), all.end(), [](const Spot& a, const Spot& b) { return a.score > b.score; });
            for (std::size_t k = 0, tried = 0; k < all.size() && tried < 12; ++k) {
                const auto& s = all[k];
                ++tried;
                const bool needs = use != Use::None;
                if (!walkable(&s.r, 1, needs ? &s.at : nullptr)) continue;
                full.push_back(s.r), clear.push_back(s.front);
                if (needs) spots.push_back(s.at);
                put(*p, s.x, s.y, 0.f, s.yaw, use, s.at[0], s.at[1]);
                return static_cast<int>(h.items.size()) - 1;
            }
        }
        return -1;
    }
    [[nodiscard]] float corner(const Spot& s) const { // 0 in a corner, less away from it
        const float a = s.side % 2 == 0 ? (std::min)(s.r.x0 - in.x0, in.x1 - s.r.x1) : (std::min)(s.r.y0 - in.y0, in.y1 - s.r.y1);
        return -a;
    }
    [[nodiscard]] float middle(const Spot& s) const { return -std::fabs(s.side % 2 == 0 ? s.x - (in.x0 + in.x1) / 2 : s.y - (in.y0 + in.y1) / 2); }
    static float apart(const Rect& a, const Rect& b) {
        const float dx = (std::max)({0.f, a.x0 - b.x1, b.x0 - a.x1}), dy = (std::max)({0.f, a.y0 - b.y1, b.y0 - a.y1});
        return std::hypot(dx, dy);
    }

    bool kitchen() {
        std::vector<Rect> mine;
        const auto row = [&](const Spot& s, const Piece&) { // one beside the other
            if (mine.empty()) return corner(s);
            float d = 1e9f;
            for (const auto& r : mine) d = (std::min)(d, apart(r, s.r));
            return -d * 2.f;
        };
        bool ok = true;
        const auto one = [&](const char* k, Use u, bool must) {
            const int i = wall(k, u, 0.7f, row);
            if (i >= 0) mine.push_back(full.back());
            else if (must) ok = false;
        };
        one("mesada", Use::Dishes, true), one("cocina", Use::Cook, true), one("heladera", Use::Food, true);
        return ok;
    }
    void kitchen_more() {
        wall("lavarropas", Use::Laundry, 0.6f, [&](const Spot& s, const Piece&) { return corner(s); });
        if (tier > 0) wall("alacena", Use::None, 0.5f, [&](const Spot& s, const Piece&) { return corner(s); });
    }

    bool lounge(bool must) {
        const int i = wall("sofa", Use::Sit, 1.5f, [&](const Spot& s, const Piece&) { return middle(s) * 0.5f; });
        if (i < 0) return !must;
        const Item sofa = h.items[static_cast<std::size_t>(i)];
        const int side = sofa.yaw == 0.f ? 0 : sofa.yaw == 90.f ? 1 : sofa.yaw == 180.f ? 2 : 3;
        const auto facing = [&](const Spot& s, const Piece&) {
            const float off = side % 2 == 0 ? std::fabs(s.x - sofa.x) : std::fabs(s.y - sofa.y);
            return (s.side == (side + 2) % 4 ? 3.f : s.side == side ? -3.f : 0.f) - off;
        };
        int t = -1;
        if (tier > 0) t = wall("mueble_tele", Use::None, 0.3f, facing);
        if (t >= 0) {
            const Item stand = h.items[static_cast<std::size_t>(t)];
            for (const Piece* p : of("tele"))
                if (p->h < 0.8f && p->w < stand.w && p->d < stand.d + 0.1f) {
                    put(*p, stand.x, stand.y, stand.h, stand.yaw, Use::Watch, sofa.at[0], sofa.at[1]);
                    break;
                }
            if (h.items.back().kind != "tele") t = -1;
        }
        if (t < 0) { // on its own legs, or on something low
            t = wall("tele", Use::None, 0.3f, [&](const Spot& s, const Piece& p) { return p.h > 0.8f ? facing(s, p) : -1e9f; });
            if (t >= 0) h.items[static_cast<std::size_t>(t)].use = Use::Watch, std::copy(sofa.at, sofa.at + 2, h.items[static_cast<std::size_t>(t)].at);
        }
        if (t < 0 && must) return false;
        // the low table before the sofa: what is kept free there is for it
        for (const Piece* p : of("ratona")) {
            const float away = sofa.d / 2 + 0.42f + p->d / 2, a = sofa.yaw * 0.01745329f;
            const float x = sofa.x + std::sin(a) * away, y = sofa.y - std::cos(a) * away, hw = side % 2 == 0 ? p->w / 2 : p->d / 2, hd = side % 2 == 0 ? p->d / 2 : p->w / 2;
            const Rect r{x - hw, y - hd, x + hw, y + hd};
            bool bad = r.x0 < in.x0 || r.y0 < in.y0 || r.x1 > in.x1 || r.y1 > in.y1;
            for (const auto& o : full) bad = bad || r.meets(o);
            for (const auto& o : gates) bad = bad || r.meets(o);
            // (who sits walks in by its side)
            auto keep = spots;
            std::replace_if(spots.begin(), spots.end(), [&](const std::array<float, 2>& s) { return s[0] == sofa.at[0] && s[1] == sofa.at[1]; },
                            std::array<float, 2>{x + std::sin(a) * (p->d / 2 + 0.4f), y - std::cos(a) * (p->d / 2 + 0.4f)});
            if (bad || !walkable(&r, 1, nullptr)) {
                spots = keep;
                continue;
            }
            full.push_back(r);
            for (auto& it : h.items)
                if (it.room == room && (it.use == Use::Sit || it.use == Use::Watch) && it.at[0] == sofa.at[0] && it.at[1] == sofa.at[1]) it.at[0] = x + std::sin(a) * (p->d / 2 + 0.4f), it.at[1] = y - std::cos(a) * (p->d / 2 + 0.4f);
            put(*p, x, y, 0.f, sofa.yaw);
            if (tier > 0)
                if (const auto v = of("planta"); !v.empty()) put(*v.front(), x, y, p->h, 0.f);
            break;
        }
        return true;
    }
    void living_more() {
        if (tier > 0) wall("sillon", Use::None, 0.5f, [&](const Spot& s, const Piece&) { return corner(s); });
        wall("estante", Use::None, 0.5f, [&](const Spot& s, const Piece&) { return corner(s); });
        if (tier == 0) wall("estufa", Use::None, 0.5f, [&](const Spot& s, const Piece&) { return corner(s); });
        if (tier > 1) wall("comoda", Use::None, 0.6f, [&](const Spot& s, const Piece&) { return middle(s); });
    }
    // A table with its chairs, where there is most room
    bool table() {
        const auto chairs = of("silla");
        if (chairs.empty()) return false;
        const Piece& c = *chairs.front();
        for (const Piece* p : of("mesa"))
            for (int turn = 0; turn < 2; ++turn) {
                const float hw = (turn ? p->d : p->w) / 2, hd = (turn ? p->w : p->d) / 2, out = c.d - 0.18f;
                const int nx = (std::max)(1, (std::min)(3, static_cast<int>(hw * 2 / (c.w + 0.12f)))), ny = hd * 2 > c.w + 0.1f ? 1 : 0;
                std::vector<std::pair<float, std::array<float, 2>>> at;
                for (float x = in.x0 + hw + out; x <= in.x1 - hw - out; x += 0.15f)
                    for (float y = in.y0 + hd + out; y <= in.y1 - hd - out; y += 0.15f)
                        if (free({x - hw - out, y - hd - out, x + hw + out, y + hd + out})) {
                            float d = 9.f; // (as far from everything as it can)
                            for (const auto& o : full) d = (std::min)(d, apart(o, {x - hw - out, y - hd - out, x + hw + out, y + hd + out}));
                            at.push_back({d + rng.f(0.f, 0.05f), {x, y}});
                        }
                std::sort(at.begin(), at.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                for (std::size_t k = 0; k < at.size() && k < 8; ++k) {
                    const auto [x, y] = at[k].second;
                    const Rect r{x - hw - out, y - hd - out, x + hw + out, y + hd + out};
                    if (!walkable(&r, 1, nullptr)) continue;
                    full.push_back(r);
                    put(*p, x, y, 0.f, turn ? 90.f : 0.f);
                    const float away = c.d / 2 - 0.18f;
                    for (int i = 0; i < nx; ++i) {
                        const float cx = x - hw + 2 * hw * (static_cast<float>(i) + 0.5f) / static_cast<float>(nx);
                        put(c, cx, y + hd + away, 0.f, 0.f), put(c, cx, y - hd - away, 0.f, 180.f);
                    }
                    if (ny) put(c, x - hw - away, y, 0.f, 90.f), put(c, x + hw + away, y, 0.f, -90.f);
                    return true;
                }
            }
        return false;
    }
    bool bedroom(bool main) {
        int b = wall(main ? "cama2" : "cama1", Use::Sleep, 0.5f, [&](const Spot& s, const Piece& p) { return main && p.w > 1.2f ? middle(s) * 0.6f : corner(s); });
        if (b < 0 && main) b = wall("cama1", Use::Sleep, 0.5f, [&](const Spot& s, const Piece&) { return corner(s); });
        if (b < 0) return false;
        const Item bed = h.items[static_cast<std::size_t>(b)];
        const Rect br = full.back();
        for (int i = 0; i < (main ? 2 : 1); ++i)
            wall("noche", Use::None, 0.2f, [&](const Spot& s, const Piece&) { return s.yaw == bed.yaw && apart(s.r, br) < 0.25f ? -apart(s.r, br) : -1e9f; });
        wall("ropero", Use::Clothes, 0.7f, [&](const Spot& s, const Piece&) { return corner(s); });
        if (tier > 0) wall("comoda", Use::None, 0.6f, [&](const Spot& s, const Piece&) { return middle(s); });
        return true;
    }
    bool bathroom() {
        const auto by = [&](const Spot& s, const Piece&) { return corner(s); };
        static const Piece kShower{"ducha", "", 0.85f, 0.85f, 2.1f, 15u};
        // the shower is made here
        bool shower = false;
        for (int c = 0, c0 = rng.i(4); c < 4 && !shower; ++c) {
            const int k = (c + c0) & 3;
            const bool right = k & 1, back = k & 2;
            const float q = kShower.w;
            const Rect r{right ? in.x1 - q : in.x0, back ? in.y1 - q : in.y0, right ? in.x1 : in.x0 + q, back ? in.y1 : in.y0 + q};
            const std::array<float, 2> at{(r.x0 + r.x1) / 2, back ? r.y0 - 0.35f : r.y1 + 0.35f};
            if (!free(r) || window_behind(back ? 0 : 2, r.x0, r.x1) || window_behind(right ? 3 : 1, r.y0, r.y1) || !walkable(&r, 1, &at)) continue;
            full.push_back(r), spots.push_back(at);
            clear.push_back(back ? Rect{r.x0, r.y0 - 0.5f, r.x1, r.y0} : Rect{r.x0, r.y1, r.x1, r.y1 + 0.5f});
            put(kShower, (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2, 0.f, back ? 0.f : 180.f, Use::Shower, at[0], at[1]);
            shower = true;
        }
        const bool wc = wall("inodoro", Use::Toilet, 0.5f, by) >= 0;
        const int w = wall("lavatorio", Use::Wash, 0.5f, by);
        if (w >= 0) h.items[static_cast<std::size_t>(w)].z += 0.38f; // (it hangs)
        if (tier > 0) wall("banera", Use::None, 0.5f, by);
        return shower && wc && w >= 0;
    }
};

std::uint32_t pick(Rng& r, std::initializer_list<std::uint32_t> l) { return *(l.begin() + r.i(static_cast<int>(l.size()))); }
std::string pick(Rng& r, std::initializer_list<const char*> l) { return *(l.begin() + r.i(static_cast<int>(l.size()))); }

// The finished house walked from the street, with all that stands in it: does one get to everything there is to use?
bool reached(const House& h, const Spec& s) {
    constexpr float kCell = 0.08f, kHalf = 0.275f; // (who walks is 0.22: the rest is what rounding to cells may take)
    const float ox = -s.w / 2 - 1.3f, oy = -s.d / 2 - 1.3f;
    const int nx = static_cast<int>((s.w + 2.6f) / kCell) + 1, ny = static_cast<int>((s.d + 2.6f) / kCell) + 1;
    std::vector<char> g(static_cast<std::size_t>(nx * ny), 0);
    for (const auto& b : h.solids) {
        const bool side = std::fabs(std::fabs(b.yaw) - 90.f) < 1.f;
        const float hw = (side ? b.hd : b.hw) + kHalf, hd = (side ? b.hw : b.hd) + kHalf;
        const int x0 = (std::max)(0, static_cast<int>(std::ceil((b.x - hw - ox) / kCell))), x1 = (std::min)(nx - 1, static_cast<int>(std::floor((b.x + hw - ox) / kCell)));
        const int y0 = (std::max)(0, static_cast<int>(std::ceil((b.y - hd - oy) / kCell))), y1 = (std::min)(ny - 1, static_cast<int>(std::floor((b.y + hd - oy) / kCell)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) g[static_cast<std::size_t>(y * nx + x)] = 1;
    }
    const auto cell = [&](const float* p) {
        const int x = (std::clamp)(static_cast<int>(std::lround((p[0] - ox) / kCell)), 0, nx - 1), y = (std::clamp)(static_cast<int>(std::lround((p[1] - oy) / kCell)), 0, ny - 1);
        return y * nx + x;
    };
    for (const auto& i : h.items) { // where one stands, to the millimetre
        if (i.use == Use::None) continue;
        for (const auto& b : h.solids) {
            const bool side = std::fabs(std::fabs(b.yaw) - 90.f) < 1.f;
            if (std::fabs(i.at[0] - b.x) < (side ? b.hd : b.hw) + kHalf && std::fabs(i.at[1] - b.y) < (side ? b.hw : b.hd) + kHalf) return false;
        }
    }
    std::vector<int> q{cell(h.entrance)};
    if (g[static_cast<std::size_t>(q[0])]) return false;
    g[static_cast<std::size_t>(q[0])] = 2;
    for (std::size_t k = 0; k < q.size(); ++k) {
        const int x = q[k] % nx, y = q[k] / nx;
        const int to[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
        for (const auto& t : to)
            if (t[0] >= 0 && t[1] >= 0 && t[0] < nx && t[1] < ny)
                if (auto& c = g[static_cast<std::size_t>(t[1] * nx + t[0])]; c == 0) c = 2, q.push_back(t[1] * nx + t[0]);
    }
    return std::all_of(h.items.begin(), h.items.end(), [&](const Item& i) { 
        if (i.use == Use::None) return true;
        for (const float dx : {0.f, -kCell, kCell}) // (its own cell may have been rounded into what is beside it)
            for (const float dy : {0.f, -kCell, kCell}) {
                const float p[2] = {i.at[0] + dx, i.at[1] + dy};
                if (g[static_cast<std::size_t>(cell(p))] == 2) return true;
            }
        return false;
    });
}

// One try: false if some room was left without what it needs
bool attempt(const Spec& s, const std::vector<Piece>& pieces, std::uint64_t seed, House& h) {
    Rng rng(seed);
    h = {};
    h.ceiling = kFloor + kHigh;
    h.meshes.reserve(128); // (Builder::mesh hands out references: it must not move; at most 5 rooms of 7 and some 15 more)
    const int tier = (std::clamp)(s.tier, 0, 3);
    const float X = s.w / 2 - kOut, Y = s.d / 2 - kOut, W = 2 * X, D = 2 * Y;

    // The rooms: bands from the front to the back, every room reached from the one before it
    struct Link {
        int a, b;
        bool open;
    };
    std::vector<Link> links;
    const auto add = [&](Room::Kind k, float x0, float y0, float x1, float y1) {
        h.rooms.push_back({k, x0, y0, x1, y1});
        return static_cast<int>(h.rooms.size()) - 1;
    };
    const bool flip = rng.i(2) != 0; // (left for right)
    const auto span = [&](Room::Kind k, float a, float y0, float b, float y1) { return flip ? add(k, -b, y0, -a, y1) : add(k, a, y0, b, y1); };
    const float bath_w = (std::clamp)(W * 0.24f, 2.1f, 2.9f);
    if (D > W * 1.45f && D > 10.f) { // deep and narrow
        const float y1 = -Y + D * rng.f(0.34f, 0.4f), y2 = y1 + D * 0.27f, xb = X - bath_w;
        const int l = add(Room::Living, -X, -Y, X, y1);
        const int k = span(Room::Kitchen, -X, y1, xb, y2), b = span(Room::Bathroom, xb, y1, X, y2);
        links.push_back({l, k, true}), links.push_back({k, b, false});
        if (W > 7.6f) {
            const float m = rng.f(-0.06f, 0.02f) * W;
            const int b1 = span(Room::Bedroom, -X, y2, m, Y), b2 = span(Room::Bedroom, m, y2, X, Y);
            links.push_back({k, b1, false});
            links.push_back({xb - m > 1.3f ? k : b1, b2, false});
        } else links.push_back({k, add(Room::Bedroom, -X, y2, X, Y), false});
    } else {
        const float y1 = -Y + D * rng.f(0.5f, 0.56f);
        int l, k = -1;
        float xk = X;
        if (W > 8.2f && tier > 0) {
            xk = -X + W * rng.f(0.56f, 0.62f);
            l = span(Room::Living, -X, -Y, xk, y1), k = span(Room::Kitchen, xk, -Y, X, y1);
            links.push_back({l, k, true});
        } else l = add(Room::Living, -X, -Y, X, y1);
        const int from_right = k >= 0 ? k : l;
        if (W > 9.f) { // a bedroom at each side of the bath
            const float a = -X + (W - bath_w) * rng.f(0.5f, 0.56f), b = a + bath_w;
            const int b1 = span(Room::Bedroom, -X, y1, a, Y), t = span(Room::Bathroom, a, y1, b, Y), b2 = span(Room::Bedroom, b, y1, X, Y);
            links.push_back({l, b1, false}), links.push_back({xk - a > 1.2f ? l : from_right, t, false}), links.push_back({from_right, b2, false});
        } else {
            const int b1 = span(Room::Bedroom, -X, y1, X - bath_w, Y), t = span(Room::Bathroom, X - bath_w, y1, X, Y);
            links.push_back({l, b1, false}), links.push_back({from_right, t, false});
        }
    }

    // Their walls
    std::vector<Wall> walls;
    const int n = static_cast<int>(h.rooms.size());
    for (int i = 0; i < n; ++i) {
        const auto r = h.rooms[static_cast<std::size_t>(i)];
        for (int side = 0; side < 4; ++side) { // 0 far, 1 left, 2 near, 3 right
            const int axis = side % 2;
            const float c = side == 0 ? r.y1 : side == 1 ? r.x0 : side == 2 ? r.y0 : r.x1, a = axis ? r.y0 : r.x0, b = axis ? r.y1 : r.x1;
            const bool high = side == 0 || side == 3; // the neighbour is on the higher side
            const bool edge = std::fabs(std::fabs(c) - (axis ? X : Y)) < 0.01f;
            if (edge) {
                walls.push_back({axis, c, a, b, high ? i : -1, high ? -1 : i, {}});
                continue;
            }
            if (!high) continue;
            for (int j = 0; j < n; ++j) {
                const auto q = h.rooms[static_cast<std::size_t>(j)];
                const float cq = side == 0 ? q.y0 : q.x0, lo = (std::max)(a, axis ? q.y0 : q.x0), hi = (std::min)(b, axis ? q.y1 : q.x1);
                if (j != i && std::fabs(cq - c) < 0.01f && hi - lo > 0.01f) walls.push_back({axis, c, lo, hi, i, j, {}});
            }
        }
    }

    Look look;
    look.wood = pick(rng, {"casa_piso_a.dds", "casa_piso_b.dds"});
    if (tier == 0 && rng.i(2)) look.wood = "casa_piso_c.dds"; // (old boards)
    look.tiles = pick(rng, {"casa_baldosa_a.dds", "casa_baldosa_b.dds"});
    look.door = pick(rng, {"casa_puerta_a.dds", "casa_puerta_b.dds"});
    look.outside = tier == 0 || rng.i(2) ? "casa_frente_revoque.dds" : pick(rng, {"casa_ladrillo_a.dds", "casa_ladrillo_b.dds"});
    if (look.outside == "casa_frente_revoque.dds") look.outside_tint = pick(rng, {0xF4EFE3u, 0xE9D9B5u, 0xD9E2E4u, 0xE6C9B3u, 0xD5DEC6u, 0xF1F1EEu});
    look.roof = pick(rng, {"casa_teja_a.dds", "casa_teja_b.dds", "casa_teja_c.dds"});
    for (int i = 0; i < 8; ++i) look.wall_tint[i] = pick(rng, {0xF5F1E6u, 0xEDE3CFu, 0xDDE6EAu, 0xE3EADAu, 0xF0DCD2u, 0xF2F2F0u, 0xE8E0EAu});
    for (int i = 0; i < n; ++i)
        if (h.rooms[static_cast<std::size_t>(i)].kind == Room::Bathroom) look.wall_tint[i & 7] = pick(rng, {0xFFFFFFu, 0xE6F2F4u, 0xF6F0E4u});

    // The doors. Near an end of the wall: the rest of it is for the furniture
    const auto hinge = [&](const Wall& w, float a, float b, int into) { // the leaf opens into that room
        Door o;
        const bool low = rng.i(2) != 0; // the hinge at the lower end
        o.w = b - a, o.z = kFloor, o.from = into;
        const float at = low ? a : b;
        const bool to_high = w.hi == into;
        const float t = (w.lo < 0 || w.hi < 0) ? kOut / 2 * (w.lo < 0 ? -1.f : 1.f) : 0.f;
        const float c = w.c + t;
        o.x = w.axis ? c : at, o.y = w.axis ? at : c;
        o.closed = w.axis ? (low ? 90.f : -90.f) : (low ? 0.f : 180.f);
        // closed it lies along the wall; open, it points into the room
        const float inward = w.axis ? (to_high ? 0.f : 180.f) : (to_high ? 90.f : -90.f);
        float sw = std::fmod(inward - o.closed + 540.f, 360.f) - 180.f;
        o.open = o.closed + (sw > 0.f ? 88.f : -88.f);
        o.leaf.surface = Surface::Frame, o.leaf.texture = look.door;
        Builder::box(o.leaf, 0.01f, -0.02f, 0.01f, o.w - 0.01f, 0.02f, o.h - 0.01f, 1.f);
        for (auto& v : o.leaf.v) v.u = v.x / o.w, v.v = 1.f - v.z / o.h; // (the whole drawing on it)
        return o;
    };
    { // the entrance
        std::vector<Wall*> f;
        for (auto& w : walls)
            if (w.axis == 0 && w.lo < 0 && h.rooms[static_cast<std::size_t>(w.hi)].kind == Room::Living && w.c < 0.f) f.push_back(&w);
        if (f.empty()) return false;
        auto& w = *f.front();
        const float q = 0.95f, a = w.a + 0.3f + (w.b - w.a - q - 0.6f) * (rng.i(2) ? rng.f(0.02f, 0.2f) : rng.f(0.8f, 0.98f));
        w.holes.push_back({a, a + q, 0.f, 2.05f, true});
        auto o = hinge(w, a, a + q, w.hi);
        o.to = -1;
        h.doors.push_back(std::move(o));
        h.entrance[0] = a + q / 2, h.entrance[1] = -s.d / 2 - 0.8f, h.entrance[2] = 0.f;
    }
    for (const auto& k : links) {
        Wall* w = nullptr;
        for (auto& q : walls)
            if ((q.lo == k.a && q.hi == k.b) || (q.lo == k.b && q.hi == k.a)) w = &q;
        if (!w || w->b - w->a < 1.05f) return false;
        const float len = w->b - w->a;
        if (k.open) {
            const float q = (std::min)(1.8f, len - 0.5f), a = w->a + (len - q) * rng.f(0.3f, 0.7f);
            w->holes.push_back({a, a + q, 0.f, 2.2f, true});
            continue;
        }
        const float q = 0.82f, a = rng.i(2) ? w->a + 0.12f : w->b - 0.12f - q;
        w->holes.push_back({a, a + q, 0.f, 2.05f, true});
        auto o = hinge(*w, a, a + q, k.b);
        o.to = k.a;
        h.doors.push_back(std::move(o));
    }
    // The windows
    for (auto& w : walls) {
        if (w.lo >= 0 && w.hi >= 0) continue;
        const int r = (std::max)(w.lo, w.hi);
        const bool bath = h.rooms[static_cast<std::size_t>(r)].kind == Room::Bathroom;
        const float len = w.b - w.a, q = bath ? 0.6f : (std::min)(1.5f, len * 0.45f);
        if (len < 1.5f) continue;
        if (!bath && w.holes.empty() && tier < 2 && rng.i(4) == 0) continue;
        const int k = bath ? 1 : (std::max)(1, static_cast<int>(len / 4.2f));
        for (int i = 0; i < k; ++i) {
            const float m = w.a + len * (static_cast<float>(i) + 0.5f) / static_cast<float>(k), a = m - q / 2;
            if (std::any_of(w.holes.begin(), w.holes.end(), [&](const Hole& o) { return a < o.b + 0.2f && o.a < a + q + 0.2f; })) continue;
            w.holes.push_back({a, a + q, bath ? 1.5f : kSill, kLintel, false});
        }
    }

    // What there is in them
    Placer p{h, pieces, walls, rng, tier};
    bool eaten = false, first_bed = true, have_kitchen = false;
    for (const auto& r : h.rooms) have_kitchen = have_kitchen || r.kind == Room::Kitchen;
    for (int i = 0; i < n; ++i) {
        p.enter(i);
        switch (h.rooms[static_cast<std::size_t>(i)].kind) {
        case Room::Kitchen:
            if (!p.kitchen()) return false;
            eaten = p.table() || eaten;
            p.kitchen_more();
            break;
        case Room::Living:
            if (!have_kitchen && !p.kitchen()) return false;
            if (!p.lounge(true)) return false;
            if (!have_kitchen || tier > 1) eaten = p.table() || eaten;
            p.living_more();
            if (!have_kitchen) p.kitchen_more();
            break;
        case Room::Bedroom:
            if (!p.bedroom(first_bed)) return false;
            first_bed = false;
            break;
        case Room::Bathroom:
            if (!p.bathroom()) return false;
            break;
        }
        // the light, the curtains, something on the wall
        const auto& r = h.rooms[static_cast<std::size_t>(i)];
        if (const auto v = p.of("lampara"); !v.empty()) {
            const Piece* l = v.front();
            if (r.kind == Room::Bathroom || l->h > 1.f) // (nobody knocks their head on it)
                for (const Piece* q : v)
                    if (r.kind == Room::Bathroom ? q->w < l->w : q->h < l->h) l = q; // (a fan is no lamp for a bath)
            auto& it = p.put(*l, (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2, kHigh, 0.f);
            if (l->h > 0.55f) it.scale = 0.55f / l->h;
        }
        bool hung = false;
        for (const auto& w : walls) {
            if (w.lo != i && w.hi != i) continue;
            const bool outer = w.lo < 0 || w.hi < 0, high = w.hi == i; // the room is on the higher side
            const float yaw = w.axis ? (high ? 90.f : -90.f) : (high ? 180.f : 0.f), face = w.c + (high ? 1.f : -1.f) * (outer ? 0.f : kIn / 2);
            const auto hang = [&](const Piece& q, float a, float z, float k) {
                const float c = face + (high ? 1.f : -1.f) * (q.d * k / 2 + 0.01f);
                auto& it = p.put(q, w.axis ? c : a, w.axis ? a : c, z, yaw);
                it.scale = k;
            };
            if (outer && r.kind != Room::Bathroom) {
                if (const auto v = p.of("cortina"); !v.empty())
                    for (const auto& o : w.holes)
                        if (!o.door) {
                            const Piece& q = *v.front();
                            const float k = (std::min)((o.b - o.a + 0.5f) / q.w, 2.1f / q.h);
                            hang(q, (o.a + o.b) / 2, kLintel + 0.12f - q.h * k, k);
                        }
            } else if (!outer && !hung && r.kind != Room::Bathroom) {
                const auto v = p.of(r.kind == Room::Kitchen ? "reloj" : "cuadro");
                if (v.empty()) continue;
                for (int t = 0; t < 8 && !hung; ++t) {
                    const Piece& q = *v.front();
                    const float a = rng.f(w.a + q.w, w.b - q.w);
                    if (w.b - w.a < 2 * q.w || std::any_of(w.holes.begin(), w.holes.end(), [&](const Hole& o) { return a - q.w < o.b && o.a < a + q.w; })) continue;
                    const float c = face + (high ? 0.15f : -0.15f); // (not behind a wardrobe)
                    const bool behind = std::any_of(h.items.begin(), h.items.end(), [&](const Item& it) {
                        const float e = (std::max)(it.w, it.d) / 2 + q.w / 2;
                        return it.room == i && it.h > 1.3f && it.z < 1.f && std::fabs(it.x - (w.axis ? c : a)) < e && std::fabs(it.y - (w.axis ? a : c)) < e;
                    });
                    if (!behind) hang(q, a, 1.45f, 1.f), hung = true;
                }
            }
        }
    }
    (void)eaten;

    // The building itself
    Builder b{h, look};
    const float rise = (std::min)((std::min)(s.w, s.d) * 0.36f, 3.2f);
    const bool flat = s.h < kFloor + kHigh + 0.9f;
    const float least = kFloor + kHigh + 0.25f;
    const float top = (std::max)(s.h, least + 0.2f), eaves = flat ? (std::max)(least, top - 0.3f) : (std::max)(least, top - rise);
    for (auto& w : walls) b.wall(w, eaves);
    b.roof(s.w, s.d, eaves, top, (std::max)(1, static_cast<int>((eaves - kFloor) / 2.85f)));
    for (int i = 0; i < n; ++i) {
        const auto& r = h.rooms[static_cast<std::size_t>(i)];
        const bool wet = r.kind == Room::Bathroom || r.kind == Room::Kitchen;
        Builder::quad(b.mesh(Surface::Floor, i, wet ? look.tiles : look.wood), {{{r.x0, r.y0, kFloor}, {r.x1, r.y0, kFloor}, {r.x1, r.y1, kFloor}, {r.x0, r.y1, kFloor}}});
        Builder::quad(b.mesh(Surface::Ceiling, i, "casa_revoque.dds"), {{{r.x0, r.y1, kFloor + kHigh}, {r.x1, r.y1, kFloor + kHigh}, {r.x1, r.y0, kFloor + kHigh}, {r.x0, r.y0, kFloor + kHigh}}});
    }
    auto& stone = b.mesh(Surface::Stone, -1, "casa_cemento.dds");
    { // the doorstep, and the floor under the leaf
        const auto& o = h.doors.front();
        const float x = h.entrance[0];
        Builder::box(stone, x - 0.75f, -s.d / 2 - 0.55f, -0.5f, x + 0.75f, -s.d / 2 + 0.002f, kFloor * 0.6f);
        Builder::box(stone, x - o.w / 2, -s.d / 2, -0.1f, x + o.w / 2, -Y + 0.001f, kFloor);
        h.grounds.push_back({x, -s.d / 2 - 0.275f, 0.75f, 0.275f, 0.f, kFloor * 0.6f});
        h.grounds.push_back({0.f, 0.f, s.w / 2, s.d / 2, 0.f, kFloor}); // (the whole floor, under the walls too)
    }
    for (const auto& it : h.items) {
        if (it.kind == "ducha") {
            const float q = it.w / 2, off = it.yaw == 0.f ? 1.f : -1.f; // off: towards the wall behind
            Builder::box(b.mesh(Surface::Frame, it.room, "casa_marco.dds"), it.x - q, it.y - q, kFloor, it.x + q, it.y + q, kFloor + 0.1f);
            auto& metal = b.mesh(Surface::Metal, it.room, "casa_metal.dds");
            const float y = it.y + off * (q - 0.04f);
            Builder::box(metal, it.x - 0.012f, y - 0.012f, kFloor + 1.f, it.x + 0.012f, y + 0.012f, kFloor + 2.1f);
            Builder::box(metal, it.x - 0.012f, (std::min)(y, y - off * 0.3f), kFloor + 2.08f, it.x + 0.012f, (std::max)(y, y - off * 0.3f), kFloor + 2.1f);
            Builder::box(metal, it.x - 0.09f, y - off * 0.3f - 0.09f, kFloor + 2.05f, it.x + 0.09f, y - off * 0.3f + 0.09f, kFloor + 2.08f);
            Builder::box(metal, it.x - 0.1f, y - 0.03f, kFloor + 0.98f, it.x + 0.1f, y + 0.03f, kFloor + 1.04f);
            // the glass, on the side that is not a wall
            const auto& r = h.rooms[static_cast<std::size_t>(it.room)];
            const bool right = it.x > (r.x0 + r.x1) / 2;
            auto& glass = b.mesh(Surface::Glass, it.room, "casa_vidrio.dds");
            const float gx = it.x + (right ? -q : q);
            Builder::upright(glass, 1, gx, it.y - q, it.y + q, kFloor + 0.1f, kFloor + 2.f, true);
            Builder::upright(glass, 1, gx, it.y - q, it.y + q, kFloor + 0.1f, kFloor + 2.f, false);
            h.solids.push_back(solid_of(gx - 0.01f, it.y - q, kFloor, gx + 0.01f, it.y + q, kFloor + 2.f));
            h.grounds.push_back({it.x, it.y, q, q, 0.f, kFloor + 0.1f});
            continue;
        }
        if (it.z > kFloor + 0.6f || it.kind == "cortina" || it.kind == "planta") continue; // (what hangs, what stands on something)
        h.solids.push_back({it.x, it.y, it.w / 2, it.d / 2, it.yaw, kFloor, it.z + it.h});
    }
    h.meshes.erase(std::remove_if(h.meshes.begin(), h.meshes.end(), [](const Mesh& m) { return m.idx.empty(); }), h.meshes.end());
    // It was thought of with the door towards -y and the ground at 0: turned half round and lowered to what the header says
    const auto turn = [](float& a, float& b) { a = -a, b = -b; };
    const auto angle = [](float a) { return a > 0.f ? a - 180.f : a + 180.f; };
    for (auto& r : h.rooms) r = {r.kind, -r.x1, -r.y1, -r.x0, -r.y0};
    for (auto& m : h.meshes)
        for (auto& v : m.v) turn(v.x, v.y), turn(v.nx, v.ny), v.z -= kFloor;
    for (auto& d : h.doors) {
        turn(d.x, d.y), d.z -= kFloor;
        const float by = d.open - d.closed;
        d.closed = angle(d.closed), d.open = d.closed + by;
    }
    for (auto& i : h.items) turn(i.x, i.y), turn(i.at[0], i.at[1]), i.z -= kFloor, i.yaw = angle(i.yaw);
    for (auto& q : h.solids) turn(q.x, q.y), q.z0 -= kFloor, q.z1 -= kFloor;
    for (auto& q : h.grounds) turn(q.x, q.y), q.z -= kFloor;
    turn(h.entrance[0], h.entrance[1]);
    h.entrance[2] -= kFloor, h.entrance_yaw = -90.f;
    h.ground = -kFloor, h.ceiling -= kFloor;
    if (!reached(h, s)) return false;
    h.ok = true;
    return true;
}

} // namespace

bool fits(float w, float d, float h) { return w >= 7.f && d >= 7.f && w <= 18.f && d <= 18.f && h >= 2.7f && h <= 13.f; }

std::vector<Piece> read_pieces(const std::string& text) {
    std::vector<Piece> out;
    std::istringstream f(text);
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        std::vector<std::string> c;
        std::istringstream q(l);
        for (std::string w; std::getline(q, w, '|');) c.push_back(w);
        if (c.size() != 6 || c[0].empty() || c[0][0] == '#') continue;
        Piece p;
        p.kind = c[0], p.model = c[1];
        p.w = static_cast<float>(std::atof(c[2].c_str())), p.d = static_cast<float>(std::atof(c[3].c_str())), p.h = static_cast<float>(std::atof(c[4].c_str()));
        for (const char t : c[5])
            if (t >= '0' && t <= '3') p.tiers |= 1u << (t - '0');
        if (p.w > 0.f && p.d > 0.f && p.h > 0.f) out.push_back(std::move(p));
    }
    return out;
}

House make(const Spec& s, const std::vector<Piece>& pieces) {
    House h;
    if (!fits(s.w, s.d, s.h)) return h;
    for (std::uint64_t k = 0; k < 60; ++k)
        if (attempt(s, pieces, (static_cast<std::uint64_t>(s.seed) << 8 | k) + 1, h)) return h;
    return {};
}

} // namespace omsi::house
