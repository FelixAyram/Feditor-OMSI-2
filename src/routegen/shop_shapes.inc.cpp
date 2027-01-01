// Part of shop_fronts.cpp: a shop's front as a shape, in the mesh of its cell's houses. All of it lies a hand before the wall: the glass
// nearest to it, then the frames, the piers and the board, so that the windows are set back. 60 to 110 triangles.

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
struct P3 {
    double x = 0, y = 0, z = 0;
};
struct Uv {
    double u = 0, v = 0;
};
Uv on_sheet(const Cell& c, double u, double v) { // u from the left, v from below, 0..1 (a texel and a half inside its edges)
    return {(c.x + 1.5 + (c.w - 3) * u) / kShopSheetW, (c.y + c.h - 1.5 - (c.h - 3) * v) / kShopSheetH};
}
struct Cut { // a part of a picture: u0 may be the greater one (mirrored)
    Cell c;
    double u0 = 0, u1 = 1, v0 = 0, v1 = 1;
};

// A wall's own frame: s along it, d out of it, z up; the shop's floor is z 0
class WallPen {
public:
    int n = 0;
    WallPen(o3d::WritableMesh& m, int mat, V2d a, V2d u, double z) : m_(m), mat_(static_cast<std::uint16_t>(mat)), a_(a), u_(u), out_(right_of(u)), z_(z) {}
    [[nodiscard]] P3 at(double s, double d, double z) const {
        const V2d p = a_ + u_ * s + out_ * d;
        return {p.x, p.y, z_ + z};
    }
    // a flat face, counter-clockwise as one looks at it
    void face(const std::vector<P3>& p, const std::vector<Uv>& uv, bool both = false) {
        const P3 e{p[1].x - p[0].x, p[1].y - p[0].y, p[1].z - p[0].z}, f{p[2].x - p[0].x, p[2].y - p[0].y, p[2].z - p[0].z};
        P3 k{e.y * f.z - e.z * f.y, e.z * f.x - e.x * f.z, e.x * f.y - e.y * f.x};
        const double l = std::sqrt(k.x * k.x + k.y * k.y + k.z * k.z);
        if (l < 1e-9) return;
        for (int side = 0; side < (both ? 2 : 1); ++side) {
            const auto id = static_cast<std::uint32_t>(m_.vertices.size());
            const double q = side ? -1 / l : 1 / l;
            for (std::size_t i = 0; i < p.size(); ++i) {
                o3d::Vertex x{};
                x.position[0] = static_cast<float>(p[i].x), x.position[1] = static_cast<float>(p[i].y), x.position[2] = static_cast<float>(p[i].z);
                x.normal[0] = static_cast<float>(k.x * q), x.normal[1] = static_cast<float>(k.y * q), x.normal[2] = static_cast<float>(k.z * q);
                x.uv[0] = static_cast<float>(uv[i].u), x.uv[1] = static_cast<float>(uv[i].v);
                m_.vertices.push_back(x);
            }
            for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(p.size()); ++i, ++n) {
                if (side) m_.triangles.push_back({id, id + i + 1, id + i, mat_});
                else m_.triangles.push_back({id, id + i, id + i + 1, mat_});
            }
        }
    }
    void quad(const P3& a, const P3& b, const P3& c, const P3& d, const Cut& q, bool both = false) { // from its lower left corner
        face({a, b, c, d}, {on_sheet(q.c, q.u0, q.v0), on_sheet(q.c, q.u1, q.v0), on_sheet(q.c, q.u1, q.v1), on_sheet(q.c, q.u0, q.v1)}, both);
    }
    void front(double s0, double s1, double d, double z0, double z1, const Cut& q) {
        if (s1 - s0 > 0.004 && z1 - z0 > 0.004) quad(at(s0, d, z0), at(s1, d, z0), at(s1, d, z1), at(s0, d, z1), q);
    }
    enum Faces { kFront = 1, kEnd0 = 2, kEnd1 = 4, kTop = 8, kUnder = 16, kBox = 15 };
    // a block out of the wall, d0 to d1: its ends may lean (a corner's mitre): m0, m1 metres further out at its face
    void block(double s0, double s1, double d0, double d1, double z0, double z1, int faces, const Cut& q, double m0 = 0, double m1 = 0) {
        if (s1 - s0 < 0.004 || z1 - z0 < 0.004) return;
        const double w = (std::min)(1.0, (d1 - d0) / (std::max)(0.05, s1 - s0));
        const Cut side{q.c, q.u0, q.u0 + (q.u1 - q.u0) * w, q.v0, q.v1}, thin{q.c, q.u0, q.u1, q.v1 - (q.v1 - q.v0) * 0.15, q.v1};
        if (faces & kFront) quad(at(s0 - m0, d1, z0), at(s1 + m1, d1, z0), at(s1 + m1, d1, z1), at(s0 - m0, d1, z1), q);
        if (faces & kEnd0) quad(at(s0, d0, z0), at(s0 - m0, d1, z0), at(s0 - m0, d1, z1), at(s0, d0, z1), side);
        if (faces & kEnd1) quad(at(s1 + m1, d1, z0), at(s1, d0, z0), at(s1, d0, z1), at(s1 + m1, d1, z1), side);
        if (faces & kTop) quad(at(s0 - m0, d1, z1), at(s1 + m1, d1, z1), at(s1, d0, z1), at(s0, d0, z1), thin);
        if (faces & kUnder) quad(at(s0, d0, z0), at(s1, d0, z0), at(s1 + m1, d1, z0), at(s0 - m0, d1, z0), {q.c, q.u0, q.u1, q.v0, q.v0 + (q.v1 - q.v0) * 0.15});
    }
    // an upright box anywhere before the wall, turned by `turn`: hs along, hd out
    void box(double s, double d, double hs, double hd, double z0, double z1, const Cut& side, const Cut* top = nullptr, double turn = 0, bool under = false) {
        const double c = std::cos(turn), t = std::sin(turn);
        const auto p = [&](double x, double y, double z) { return at(s + x * c - y * t, d + x * t + y * c, z); };
        quad(p(-hs, hd, z0), p(hs, hd, z0), p(hs, hd, z1), p(-hs, hd, z1), side), quad(p(hs, -hd, z0), p(-hs, -hd, z0), p(-hs, -hd, z1), p(hs, -hd, z1), side);
        const Cut end{side.c, side.u0, side.u0 + (side.u1 - side.u0) * (std::min)(1.0, hd / (std::max)(0.01, hs)), side.v0, side.v1};
        quad(p(hs, hd, z0), p(hs, -hd, z0), p(hs, -hd, z1), p(hs, hd, z1), end), quad(p(-hs, -hd, z0), p(-hs, hd, z0), p(-hs, hd, z1), p(-hs, -hd, z1), end);
        if (top) quad(p(-hs, hd, z1), p(hs, hd, z1), p(hs, -hd, z1), p(-hs, -hd, z1), *top);
        if (under) quad(p(-hs, -hd, z0), p(hs, -hd, z0), p(hs, hd, z0), p(-hs, hd, z0), side);
    }

private:
    o3d::WritableMesh& m_;
    std::uint16_t mat_;
    V2d a_, u_, out_;
    double z_;
};
constexpr double kGlassOut = 0.045, kFrameOut = 0.085, kSillOut = 0.12, kPierOut = 0.15, kBoardOut = 0.21;
} // namespace

int add_shop(o3d::WritableMesh& m, const ShopFront& f, const ShopParts& p, const ShopPlace& at, const ShopStyle& s) {
    if (p.lintel <= 0) return 0;
    const double k = at.k, l = (f.s1 - f.s0) * k;
    WallPen w(m, material_of(m, shop_texture(s)), at.a + at.u * (f.s0 * k), at.u, at.floor);
    const int which = static_cast<int>(f.seed >> 9 & 1), t = static_cast<int>(f.trade);
    const BoardLook look = board_look(s, f.trade, which);
    const bool entry = f.part == ShopFront::entry, east = s.asian() || s.kind == ShopStyle::tropics || s.kind == ShopStyle::india || s.kind == ShopStyle::arab || s.kind == ShopStyle::africa;
    // round a corner the faces go on until they meet
    const double lean0 = f.round & 1 ? std::tan((std::min)(1.4, static_cast<double>(std::fabs(f.turn0))) * 0.5) : 0, lean1 = f.round & 2 ? std::tan((std::min)(1.4, static_cast<double>(std::fabs(f.turn1))) * 0.5) : 0;
    const int ends = WallPen::kFront | (f.round & 1 ? 0 : WallPen::kEnd0) | (f.round & 2 ? 0 : WallPen::kEnd1);
    const Cut plain{tint_cell(look.tint)}, panel{panel_cell(look.tint)}, stone{stone_cell(p.wood ? 0 : static_cast<int>(roll(f.seed, 30) * 4))};
    const double low = (std::min)(at.low, -0.05);

    if (entry) { // the way in to the storeys above, framed in stone
        const Cut frame{stone_cell(roll(f.seed, 31) < 0.5 ? 0 : 3), 0, 0.3};
        const double a = p.door0 * k, b = p.door1 * k, high = (std::min)(p.lintel, 2.75);
        w.block(0, a, 0, kPierOut, low, high, WallPen::kFront | WallPen::kEnd0 | WallPen::kEnd1, frame), w.block(b, l, 0, kPierOut, low, high, WallPen::kFront | WallPen::kEnd0 | WallPen::kEnd1, frame);
        w.block(0, l, 0, kPierOut + 0.05, high, high + 0.3, WallPen::kBox | WallPen::kUnder, {frame.c, 0, 1});
        w.block(a, b, 0, kPierOut + 0.1, low, 0.02, WallPen::kFront | WallPen::kTop, frame);
        w.front(a, b, kGlassOut, 0.02, high, {door_cell(kDoorEntry)});
        return w.n;
    }

    // ---- piers, and what the glass stands on ----
    const double a = p.pier * k, b = l - p.pier * k;
    const bool tiled = !p.wood && !east && roll(f.seed, 32) < 0.35; // (of the plinth's stone up to the board)
    const Cut pier = p.wood ? Cut{panel_cell(look.tint), 0, 1, 0, 1} : tiled ? Cut{stone.c, 0, 0.12} : plain;
    if (p.wood)
        for (const double s0 : {0.0, b}) { // a foot, a shaft, a head under the board
            const bool first = s0 == 0.0;
            const double s1 = first ? a : l, q0 = first ? lean0 : 0, q1 = first ? 0 : lean1;
            const int sides = WallPen::kFront | (first ? (f.round & 1 ? 0 : 2) | 4 : (f.round & 2 ? 0 : 4) | 2);
            w.block(s0, s1, 0, kPierOut + 0.03, low, 0.3, sides | WallPen::kTop, plain, q0 * (kPierOut + 0.03), q1 * (kPierOut + 0.03));
            w.block(s0, s1, 0, kPierOut, 0.3, p.lintel, sides, {panel.c, 0, 1, 0, 1}, q0 * kPierOut, q1 * kPierOut);
        }
    else
        w.block(0, a, 0, kPierOut, low, p.lintel, WallPen::kFront | (f.round & 1 ? 0 : 2) | 4, pier, lean0 * kPierOut), w.block(b, l, 0, kPierOut, low, p.lintel, WallPen::kFront | (f.round & 2 ? 0 : 4) | 2, pier, 0, lean1 * kPierOut);

    const double door0 = p.door0 * k, door1 = p.door1 * k;
    const bool garage = f.trade == Trade::garage;
    const double down = f.shut ? 1.0 : 0.0;
    const int second = [&] {
        for (int i = 0; i < kSeconds; ++i)
            if (kSecond[i] == f.trade && roll(f.seed, 33) < 0.5) return kTrades + i;
        return t;
    }();
    // a stretch of glass, or of the open shop: its picture at its own scale, another piece of it (turned round) where it is longer
    const auto view = [&](double s0, double s1, double z0, double z1, double v0, unsigned salt) {
        const double scale = (z1 - z0) / (kWindowHigh * (1 - v0)), whole = kWindowWide * scale;
        const int parts = (std::max)(1, static_cast<int>(std::ceil((s1 - s0) / whole - 0.02)));
        const double each = (s1 - s0) / parts, part = (std::min)(1.0, each / whole);
        for (int i = 0; i < parts; ++i) {
            const double u0 = (1 - part) * (parts > 1 ? (i % 2 ? 1.0 : 0.0) : 0.15 + 0.7 * roll(f.seed, 34 + salt));
            const bool turned = i % 2 == 1;
            w.front(s0 + each * i, s0 + each * (i + 1), kGlassOut, z0, z1, {window_cell(second), turned ? u0 + part : u0, turned ? u0 : u0 + part, v0, 1});
        }
    };
    const double sill = p.sill * k;
    unsigned salt = 0;
    for (const auto& [x, y] : p.panes) {
        const double s0 = x * k, s1 = y * k;
        ++salt;
        if (p.wood) { // panels under the glass
            const int n = (std::max)(1, static_cast<int>(std::lround((s1 - s0) / 0.95)));
            for (int i = 0; i < n; ++i) w.front(s0 + (s1 - s0) * i / n, s0 + (s1 - s0) * (i + 1) / n, kSillOut, 0.02, sill, panel);
            w.block(s0, s1, 0, kSillOut + 0.02, low, 0.1, WallPen::kFront | WallPen::kTop, plain);
            w.block(s0, s1, 0, kSillOut + 0.035, sill, sill + 0.05, WallPen::kFront | WallPen::kTop | WallPen::kUnder, plain);
        } else w.block(s0, s1, 0, kSillOut, low, sill, WallPen::kFront | WallPen::kTop, {stone.c, 0, (std::min)(1.0, (s1 - s0) / 2 + 0.05)});
        const double z0 = sill + (p.wood ? 0.05 : 0.0), z1 = p.lintel;
        if (down < 1) {
            view(s0, s1, z0, z1, 0, salt);
            // the frame: bars between the panes, one across near the top of a wooden front
            const double pitch = p.wood ? 1.15 : f.trade == Trade::supermarket || f.trade == Trade::furniture ? 2.6 : 1.75;
            const int n = (std::max)(1, static_cast<int>(std::lround((s1 - s0) / pitch)));
            const double bar = p.wood ? 0.032 : 0.025;
            for (int i = 0; i <= n; ++i) {
                const double c = s0 + (s1 - s0) * i / n, c0 = i == 0 ? s0 : c - bar, c1 = i == n ? s1 : c + bar;
                w.block(c0, i == 0 ? s0 + bar : c1, 0.03, kFrameOut, z0, z1, WallPen::kFront | (i ? 2 : 0) | (i < n ? 4 : 0), plain);
            }
            w.front(s0, s1, kFrameOut, z0, z0 + 0.05, plain), w.front(s0, s1, kFrameOut, z1 - 0.06, z1, plain);
            if (p.wood) w.block(s0, s1, 0.03, kFrameOut, z1 - 0.52, z1 - 0.47, WallPen::kFront | WallPen::kTop | WallPen::kUnder, plain);
        }
    }
    // ---- the way in ----
    if (p.door0 >= 0) {
        w.block(door0, door1, 0, kPierOut + 0.06, low, 0.02, WallPen::kFront | WallPen::kTop, {stone_cell(0), 0, 0.4}); // (its step)
        const double top = p.lintel;
        if (down < 1 && p.open) {
            view(door0, door1, 0.02, top, 0, 9);
            if (!garage && f.trade != Trade::kiosk && roll(f.seed, 35) < 0.6) { // the counter one stands before
                const double c1 = door0 + (door1 - door0) * 0.58;
                w.block(door0, c1, 0.03, kSillOut, 0.02, 0.95, WallPen::kFront | WallPen::kTop | 4, roll(f.seed, 36) < 0.5 ? Cut{stone_cell(2), 0, 0.8} : panel);
            }
        } else if (down < 1) {
            const int kind = p.twin ? kDoorSlide : p.wood ? (look.tint == kGreen ? kDoorPaint : kDoorWood) : look.tint == kAnthracite || look.tint == kBlack || look.tint == kNavy ? kDoorDark : roll(f.seed, 37) < s.open * 0.7 + 0.08 ? kDoorOpen : look.tint == kWhite ? kDoorPale : look.tint == kSilver ? kDoorSteel : look.tint == kWalnut || look.tint == kOak ? kDoorWood : kDoorDark;
            const double leaf = (std::min)(top, 2.42);
            if (p.twin) {
                const double mid = (door0 + door1) * 0.5;
                w.front(door0, mid, kGlassOut, 0.02, leaf, {door_cell(kind)}), w.front(mid, door1, kGlassOut, 0.02, leaf, {door_cell(kind), 1, 0});
            } else {
                const bool other = roll(f.seed, 38) < 0.5; // (which side it opens on)
                w.front(door0, door1, kGlassOut, 0.02, leaf, {door_cell(kind), other ? 1.0 : 0.0, other ? 0.0 : 1.0});
            }
            if (top - leaf > 0.03) w.front(door0, door1, kGlassOut, leaf, top, plain);
        }
        for (const auto& [x, side] : {std::pair{door0, 4}, std::pair{door1, 2}}) // its jambs
            w.block(side == 4 ? x : x - 0.04, side == 4 ? x + 0.04 : x, 0.02, kFrameOut + 0.02, 0.02, top, WallPen::kFront | side, plain);
    }
    if (down > 0) { // closed: the shutter over all of it
        const Cut c{shutter_cell(static_cast<int>(f.seed >> 11 & 1)), 0, (std::min)(1.0, (b - a) / 2.5), 0, (std::min)(1.0, p.lintel / 2.8)};
        const int n = (std::max)(1, static_cast<int>(std::ceil((b - a) / 2.6)));
        for (int i = 0; i < n; ++i) w.front(a + (b - a) * i / n, a + (b - a) * (i + 1) / n, kSillOut + 0.012, 0.0, p.lintel, {c.c, 0, (std::min)(1.0, (b - a) / n / 2.5), 0, c.v1});
    }

    // ---- the board ----
    const double z0 = p.lintel, z1 = p.top, h = z1 - z0, from = -lean0 * kBoardOut, to = l + lean1 * kBoardOut;
    const Cell bc = board_cell(t * 2 + which);
    const auto part_u = [&](double x) { return (4.0 + x) / 8.0; }; // (x: board heights from its middle)
    {
        const bool named = f.part != ShopFront::side || l > 3.2 * h;
        const double words = f.trade == Trade::plain ? 0.0 : board_words(s), room = l - 0.12;
        double tall = h;
        if (words * tall > room) tall = room / words; // (a narrow front: the words smaller, the ground round them)
        const double half = named && words > 0 ? words * tall * 0.5 : 0, mid = l * 0.5;
        const Cut empty{bc, 0.01, 0.045};
        w.front(from, mid - half, kBoardOut, z0, z1, empty), w.front(mid + half, to, kBoardOut, z0, z1, empty);
        if (half > 0) {
            const double c = (z0 + z1) * 0.5;
            w.front(mid - half, mid + half, kBoardOut, c - tall * 0.5, c + tall * 0.5, {bc, part_u(-words * 0.5), part_u(words * 0.5)});
            if (h - tall > 0.01) w.front(mid - half, mid + half, kBoardOut, c + tall * 0.5, z1, {bc, 0.01, 0.045, 0.9, 1}), w.front(mid - half, mid + half, kBoardOut, z0, c - tall * 0.5, {bc, 0.01, 0.045, 0, 0.1});
        }
        w.block(0, l, 0, kBoardOut, z0, z1, (ends & ~WallPen::kFront) | WallPen::kTop | WallPen::kUnder, {bc, 0.01, 0.045}, lean0 * kBoardOut, lean1 * kBoardOut);
        if (p.wood) w.block(0, l, 0, kBoardOut + 0.1, z1, z1 + 0.08, ends | WallPen::kTop | WallPen::kUnder, plain, lean0 * (kBoardOut + 0.1), lean1 * (kBoardOut + 0.1));
    }
    if (at.room <= 0) return w.n;

    // ---- what stands out over the sidewalk: never as far as the kerb, never at the height of a head ----
    const bool side_only = f.part == ShopFront::side;
    const double reach = at.room - 0.75; // (a bus has mirrors)
    const bool sunny = f.trade != Trade::bank && f.trade != Trade::supermarket && !garage && f.part != ShopFront::corner;
    if (!f.shut && sunny && reach > 0.8 && p.lintel >= 2.38 && roll(f.seed, 40) < s.awning * (f.trade == Trade::cafe || f.trade == Trade::restaurant || f.trade == Trade::bakery || f.trade == Trade::butcher || f.trade == Trade::grocer || f.trade == Trade::florist ? 1.5 : 0.8)) {
        const double out = (std::min)({reach, 1.45, (p.lintel - 2.12) / 0.26}), z = p.lintel - 0.02, drop = z - out * 0.26 + 0.05;
        const Cell c = awning_cell(static_cast<int>(roll(f.seed, 41) * kAwnings));
        const double e0 = 0.05 + (f.round & 1 ? 0.0 : 0.0), e1 = l - 0.05, u1 = l > 5 ? 1.0 : l > 2.6 ? 0.75 : 0.5;
        w.quad(w.at(e0, out, drop), w.at(e1, out, drop), w.at(e1, kBoardOut - 0.02, z), w.at(e0, kBoardOut - 0.02, z), {c, 0, u1, 0.2, 1}, true);
        w.quad(w.at(e0, out + 0.005, drop - 0.2), w.at(e1, out + 0.005, drop - 0.2), w.at(e1, out, drop), w.at(e0, out, drop), {c, 0, u1, 0, 0.2}, true);
    }
    if (f.trade == Trade::pharmacy && !side_only && !s.asian()) { // the green cross, on both sides
        const double c = roll(f.seed, 42) < 0.5 ? 0.35 : l - 0.35, z = (std::max)(2.86, p.lintel + 0.3), r = 0.34, d = kBoardOut + 0.1 + r, t2 = 0.055;
        if (d + r < reach + 0.2) {
            const Cut g{bit_cell(kCross)};
            for (const auto& [hd, hz] : {std::pair{r, r * 0.34}, std::pair{r * 0.34, r}}) w.box(c, d, t2 + (hd > hz ? 0.0 : 0.004), hd, z - hz, z + hz, g, &g, 0, true);
            w.box(c, (kBoardOut + d - r) * 0.5, 0.02, (d - r - kBoardOut) * 0.5 + 0.02, z - 0.03, z + 0.03, {tint_cell(kAnthracite)});
        }
    } else if (!side_only && f.trade != Trade::plain && !s.asian() && roll(f.seed, 43) < s.hang) {
        const double c = roll(f.seed, 42) < 0.5 ? 0.3 : l - 0.3, r = 0.3, d = kBoardOut + 0.12 + r, z = (std::max)(2.8, p.lintel + 0.28);
        if (d + r < reach + 0.2) {
            const Cut g{hang_cell(t)}, edge{tint_cell(p.wood ? kBlack : kSilver)};
            w.quad(w.at(c + 0.05, d + r, z - r), w.at(c + 0.05, d - r, z - r), w.at(c + 0.05, d - r, z + r), w.at(c + 0.05, d + r, z + r), g), w.quad(w.at(c - 0.05, d - r, z - r), w.at(c - 0.05, d + r, z - r), w.at(c - 0.05, d + r, z + r), w.at(c - 0.05, d - r, z + r), g);
            w.quad(w.at(c - 0.05, d + r, z - r), w.at(c + 0.05, d + r, z - r), w.at(c + 0.05, d + r, z + r), w.at(c - 0.05, d + r, z + r), edge), w.quad(w.at(c - 0.05, d + r, z + r), w.at(c + 0.05, d + r, z + r), w.at(c + 0.05, d - r, z + r), w.at(c - 0.05, d - r, z + r), edge);
            w.quad(w.at(c - 0.05, d - r, z - r), w.at(c + 0.05, d - r, z - r), w.at(c + 0.05, d + r, z - r), w.at(c - 0.05, d + r, z - r), edge);
            w.box(c, (d - r) * 0.5 + 0.1, 0.015, (d - r) * 0.5 - 0.08, z + r - 0.05, z + r - 0.015, {tint_cell(kBlack)});
        }
    } else if (!side_only && f.trade != Trade::plain && s.asian() && roll(f.seed, 43) < s.upright && at.above > 2.6) { // one over the other up the wall
        const double c = roll(f.seed, 42) < 0.5 ? 0.3 : l - 0.3, r = 0.3, d = 0.18 + r, z = p.top + 0.15, high = (std::min)(2.4, at.above - 0.3);
        if (d + r < reach + 0.2) {
            const Cut g{upright_cell(t)}, edge{tint_cell(kSilver)};
            w.quad(w.at(c + 0.08, d + r, z), w.at(c + 0.08, d - r, z), w.at(c + 0.08, d - r, z + high), w.at(c + 0.08, d + r, z + high), g), w.quad(w.at(c - 0.08, d - r, z), w.at(c - 0.08, d + r, z), w.at(c - 0.08, d + r, z + high), w.at(c - 0.08, d - r, z + high), g);
            w.quad(w.at(c - 0.08, d + r, z), w.at(c + 0.08, d + r, z), w.at(c + 0.08, d + r, z + high), w.at(c - 0.08, d + r, z + high), edge), w.quad(w.at(c - 0.08, d - r, z), w.at(c + 0.08, d - r, z), w.at(c + 0.08, d + r, z), w.at(c - 0.08, d + r, z), edge);
            for (const double q : {0.25, high - 0.25}) w.box(c, 0.1, 0.02, 0.1, z + q - 0.02, z + q + 0.02, {tint_cell(kAnthracite)});
        }
    }
    if (f.trade == Trade::hairdresser && !side_only && !p.wood && roll(f.seed, 44) < 0.5) w.box(p.door0 > l * 0.5 ? a * 0.5 : l - a * 0.5, kPierOut + 0.09, 0.055, 0.055, 1.5, 2.1, {bit_cell(kBarber), 0, 0.3}, nullptr); // (the striped pole)
    if ((f.trade == Trade::restaurant || f.trade == Trade::bar) && (s.kind == ShopStyle::japan || s.kind == ShopStyle::china) && !side_only && !f.shut && p.door0 >= 0)
        for (const double c : {door0 - 0.12, door1 + 0.12}) {
            if (c < 0.2 || c > l - 0.2) continue;
            const double d = kPierOut + 0.2, z = 1.98, r = 0.14; // paper lamps at its door
            const Cut g{bit_cell(kLantern), 0, 0.33};
            for (int i = 0; i < 6; ++i) {
                const double q0 = i * 1.0472, q1 = (i + 1) * 1.0472;
                w.quad(w.at(c + r * std::cos(q0), d - r * std::sin(q0), z), w.at(c + r * std::cos(q1), d - r * std::sin(q1), z), w.at(c + r * std::cos(q1), d - r * std::sin(q1), z + 0.38), w.at(c + r * std::cos(q0), d - r * std::sin(q0), z + 0.38), {g.c, 0.33, 0, 0, 1}, true);
            }
        }
    if (s.kind == ShopStyle::japan && (f.trade == Trade::restaurant || f.trade == Trade::bar || f.trade == Trade::bakery) && p.door0 >= 0 && !f.shut) w.quad(w.at(door0, kPierOut, 1.75), w.at(door1, kPierOut, 1.75), w.at(door1, kPierOut, 2.2), w.at(door0, kPierOut, 2.2), {bit_cell(kNoren)}, true);
    if (p.wood && roll(f.seed, 45) < 0.45 && !side_only) // lamps that lean over the board
        for (int i = 0, n = (std::max)(2, static_cast<int>(l / 1.7)); i < n; ++i) {
            const double c = l * (i + 0.5) / n;
            w.box(c, 0.33, 0.012, 0.13, z1 + 0.16, z1 + 0.185, {tint_cell(kBlack)}), w.box(c, 0.47, 0.09, 0.05, z1 + 0.07, z1 + 0.17, {tint_cell(kBlack)});
        }
    return w.n;
}

int add_shop_thing(o3d::WritableMesh& m, const ShopThing& t, const ShopFront& f, const ShopPlace& at, const ShopStyle& s, double ground) {
    const double k = at.k;
    WallPen w(m, material_of(m, shop_texture(s)), at.a + at.u * (f.s0 * k), at.u, ground);
    const double c = t.s * k, d = t.out * k;
    const auto roll_ = [&](unsigned salt) { return roll(t.seed, 60 + salt); };
    const Cut dark{tint_cell(kAnthracite)};
    switch (t.kind) {
    case ShopThing::table: {
        const bool round = roll(f.seed, 50) < 0.6;
        const Cut top{stuff_cell(roll(f.seed, 51) < 0.5 ? kTableTop : kMarble)}, edge{tint_cell(roll(f.seed, 51) < 0.5 ? kWalnut : kWhite)};
        const double r = 0.31, z = 0.73;
        const int n = round ? 8 : 4;
        std::vector<P3> ring;
        std::vector<Uv> uv;
        for (int i = 0; i < n; ++i) {
            const double q = (i + (round ? 0.0 : 0.5)) * 2 * 3.14159265 / n, e = round ? r : r * 1.38;
            ring.push_back(w.at(c + e * std::cos(q), d - e * std::sin(q), z)), uv.push_back(on_sheet(top.c, 0.5 + 0.48 * std::cos(q) * (round ? 1 : 1.4), 0.5 + 0.48 * std::sin(q) * (round ? 1 : 1.4)));
        }
        w.face(ring, uv);
        for (int i = 0; i < n; ++i) {
            const P3 &x = ring[static_cast<std::size_t>(i)], &y = ring[static_cast<std::size_t>((i + 1) % n)];
            w.quad({x.x, x.y, x.z - 0.035}, {y.x, y.y, y.z - 0.035}, y, x, edge);
        }
        w.box(c, d, 0.025, 0.025, 0, z - 0.03, dark), w.box(c, d, 0.2, 0.2, 0, 0.025, dark, &dark, 0.6);
        const Cut seat{roll(f.seed, 52) < 0.45 ? stuff_cell(kWicker) : tint_cell(roll(f.seed, 53) < 0.4 ? kOak : roll(f.seed, 53) < 0.7 ? kSilver : kMaroon)};
        for (const double side : {-1.0, 1.0}) { // a chair to either hand, not quite pushed in
            const double x = c + side * (0.55 + 0.05 * roll_(side > 0 ? 1 : 2)), y = d + 0.08 * (roll_(side > 0 ? 3 : 4) - 0.5), h = 0.2;
            w.quad(w.at(x - h, y + h, 0.45), w.at(x + h, y + h, 0.45), w.at(x + h, y - h, 0.45), w.at(x - h, y - h, 0.45), seat, true);
            const double b = x + side * h;
            w.quad(w.at(b + side * 0.05, y + h, 0.55), w.at(b + side * 0.05, y - h, 0.55), w.at(b + side * 0.09, y - h, 0.86), w.at(b + side * 0.09, y + h, 0.86), seat, true);
            for (const double e : {-1.0, 1.0}) // its legs, the ones behind going on up to its back
                w.quad(w.at(b + side * 0.02, y + e * h - 0.016, 0), w.at(b + side * 0.02, y + e * h + 0.016, 0), w.at(b + side * 0.09, y + e * h + 0.016, 0.86), w.at(b + side * 0.09, y + e * h - 0.016, 0.86), dark, true),
                    w.quad(w.at(x - side * h - 0.016, y + e * h, 0), w.at(x - side * h + 0.016, y + e * h, 0), w.at(x - side * h + 0.016, y + e * h, 0.45), w.at(x - side * h - 0.016, y + e * h, 0.45), dark, true);
        }
        if (t.umbrella) {
            const int cloth = static_cast<int>(roll(f.seed, 54) * kCloths), other = roll(f.seed, 55) < 0.4 ? 0 : cloth;
            const double y = 2.12, r2 = 1.02;
            w.box(c, d, 0.022, 0.022, z, y + 0.42, {tint_cell(kOak)});
            for (int i = 0; i < 8; ++i) {
                const double q0 = (i + 0.5) * 0.785398, q1 = (i + 1.5) * 0.785398;
                const Cut g{cloth_cell(i % 2 ? other : cloth), 0.1, 0.9, 0.1, 0.9};
                const P3 x = w.at(c + r2 * std::cos(q0), d - r2 * std::sin(q0), y), x2 = w.at(c + r2 * std::cos(q1), d - r2 * std::sin(q1), y), o = w.at(c, d, y + 0.42);
                w.face({x, x2, o}, {on_sheet(g.c, 0.1, 0.1), on_sheet(g.c, 0.9, 0.1), on_sheet(g.c, 0.5, 0.9)}, true);
                w.quad({x.x, x.y, x.z - 0.14}, {x2.x, x2.y, x2.z - 0.14}, x2, x, g, true);
            }
        }
        break;
    }
    case ShopThing::crates: case ShopThing::buckets: { // two steps of them, leaning towards who passes
        const double h = t.half * k, dd = t.deep * k;
        const int what = t.kind == ShopThing::buckets ? kBlooms : f.trade == Trade::grocer ? (t.seed & 1 ? kGreens : kFruit) : kWares;
        const double u1 = (std::min)(1.0, 2 * h / 2.5), u0 = (1 - u1) * roll_(5);
        const Cut wood{t.kind == ShopThing::buckets ? stuff_cell(kZinc) : stuff_cell(kSlats)};
        const double far0 = d - dd, near1 = d + dd;
        for (int step = 0; step < 2; ++step) {
            const double d0 = step ? far0 : d, d1 = step ? d : near1, z0 = step ? 0.78 : 0.42, z1 = z0 + (t.kind == ShopThing::buckets ? 0.05 : 0.13);
            const Cut goods{crate_cell(step ? (what == kFruit ? kGreens : what == kGreens ? kFruit : what) : what), u0, u0 + u1};
            w.quad(w.at(c - h, d1, z0), w.at(c + h, d1, z0), w.at(c + h, d0, z1), w.at(c - h, d0, z1), goods);
            const Cut face{wood.c, 0, 1, 0, 1};
            const int n = (std::max)(1, static_cast<int>(std::lround(h * 2 / 0.5)));
            for (int i = 0; i < n; ++i) w.front(c - h + 2 * h * i / n, c - h + 2 * h * (i + 1) / n, d1, step ? 0.42 + 0.08 : 0.0, z0, face);
            w.quad(w.at(c - h, d0, 0), w.at(c - h, d1, 0), w.at(c - h, d1, z0), w.at(c - h, d0, z1), wood), w.quad(w.at(c + h, d1, 0), w.at(c + h, d0, 0), w.at(c + h, d0, z1), w.at(c + h, d1, z0), wood);
            if (t.kind == ShopThing::buckets) // (the blooms stand up out of it)
                w.quad(w.at(c - h, d0 + 0.05, z1 - 0.04), w.at(c + h, d0 + 0.05, z1 - 0.04), w.at(c + h, d0 - 0.02, z1 + 0.24), w.at(c - h, d0 - 0.02, z1 + 0.24), {crate_cell(kBlooms), u0, u0 + u1}, true);
        }
        break;
    }
    case ShopThing::board: {
        const Cut g{chalk_cell(static_cast<int>(t.seed & 1))}, frame{tint_cell(kOak)};
        const double h = 0.29, z = 0.95;
        w.quad(w.at(c - h, d + 0.24, 0), w.at(c + h, d + 0.24, 0), w.at(c + h, d + 0.02, z), w.at(c - h, d + 0.02, z), g), w.quad(w.at(c + h, d - 0.24, 0), w.at(c - h, d - 0.24, 0), w.at(c - h, d - 0.02, z), w.at(c + h, d - 0.02, z), g);
        w.quad(w.at(c - h, d + 0.02, z), w.at(c + h, d + 0.02, z), w.at(c + h, d - 0.02, z), w.at(c - h, d - 0.02, z), frame);
        w.face({w.at(c - h, d - 0.24, 0), w.at(c - h, d + 0.24, 0), w.at(c - h, d, z)}, {on_sheet(kHedge, 0, 0), on_sheet(kHedge, 0.01, 0), on_sheet(kHedge, 0, 0.01)}), w.face({w.at(c + h, d + 0.24, 0), w.at(c + h, d - 0.24, 0), w.at(c + h, d, z)}, {on_sheet(kHedge, 0, 0), on_sheet(kHedge, 0.01, 0), on_sheet(kHedge, 0, 0.01)});
        break;
    }
    case ShopThing::plant: {
        const Cut pot{stuff_cell(roll(f.seed, 56) < 0.5 ? kClay : kZinc)}, green{kHedge};
        const double h = 0.2, turn = 0.15 * (roll_(6) - 0.5);
        w.box(c, d, h, h, 0, 0.42, pot, nullptr, turn);
        const bool ball = roll(f.seed, 57) < 0.5;
        if (ball) { // cut to a ball on a stem
            w.box(c, d, 0.02, 0.02, 0.4, 0.85, {tint_cell(kWalnut)});
            w.quad(w.at(c - h, d + h, 0.41), w.at(c + h, d + h, 0.41), w.at(c + h, d - h, 0.41), w.at(c - h, d - h, 0.41), {green.c, 0, 0.6, 0, 0.6});
            const double r = 0.27, z = 1.08;
            constexpr int kSides = 6;
            for (int i = 0; i < kSides; ++i) {
                const double q0 = i * 1.0472, q1 = (i + 1) * 1.0472;
                const auto o = [&](double q, double e, double y) { return w.at(c + e * std::cos(q), d - e * std::sin(q), y); };
                w.quad(o(q0, r * 0.72, z - r * 0.7), o(q1, r * 0.72, z - r * 0.7), o(q1, r, z), o(q0, r, z), {green.c, 0.16 * i, 0.16 * i + 0.16, 0.2, 0.55}), w.quad(o(q0, r, z), o(q1, r, z), o(q1, r * 0.68, z + r * 0.72), o(q0, r * 0.68, z + r * 0.72), {green.c, 0.16 * i, 0.16 * i + 0.16, 0.55, 0.9});
                w.face({o(q0, r * 0.68, z + r * 0.72), o(q1, r * 0.68, z + r * 0.72), w.at(c, d, z + r)}, {on_sheet(green.c, 0.16 * i, 0.8), on_sheet(green.c, 0.16 * i + 0.16, 0.8), on_sheet(green.c, 0.16 * i + 0.08, 1)});
            }
        } else w.box(c, d, h * 1.06, h * 1.06, 0.4, 0.98 + 0.25 * roll(f.seed, 58), {green.c, 0, 0.55, 0, 1}, &green, turn);
        break;
    }
    }
    return w.n;
}

// ---- its pictures ----

std::string shop_texture(const ShopStyle& s) {
    std::string c = s.lang.empty() ? "en" : s.lang; // (two countries of one tongue may have fronts of another kind)
    for (char& ch : c) ch = static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch == '-' ? '_' : ch);
    return "f4_local_" + c + "_" + static_cast<char>('a' + static_cast<int>(s.kind)) + ".dds";
}
std::string shop_night(const std::string& t) {
    if (t.rfind("f4_local_", 0) != 0 || t.size() < 14 || t.find("_noche") != std::string::npos) return {};
    std::string n = t;
    return n.insert(n.size() - 4, "_noche");
}

bool write_shop_textures(const fs::path& dir, const ShopStyle& s) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    const std::string day = shop_texture(s), night = shop_night(day);
    std::error_code ec;
    if (fs::exists(dir / day, ec) && fs::exists(dir / night, ec)) return true;
    fs::create_directories(dir, ec);
    Image a, b;
    draw_shop_sheet(s, a, b);
    for (const auto& [name, im] : {std::pair{&day, &a}, std::pair{&night, &b}}) {
        const fs::path part = dir / (*name + ".part"); // (whole or not at all)
        std::error_code e2;
        if (save_dds(part, *im)) fs::rename(part, dir / *name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (e2) {
            log::warn("routegen: shops: " + *name + " could not be made");
            fs::remove(part, ec);
            return false;
        }
    }
    return true;
}

} // namespace omsi::routegen
