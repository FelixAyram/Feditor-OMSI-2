// Part of house_shapes.cpp: roofs that stand far out over the walls (the Alps, Japan, the tropics), and the wooden houses
// of the Alps: a white ground floor, a storey of dark boards with shuttered windows over it, the balcony before that one
// with its flowers. Two pictures, only made for a map that has such houses: boards (a trim) and the wooden storey, that
// has its windows lit at night.

constexpr const char* kWoodTexture = "f4_casa_madera.dds";
constexpr const char* kWoodFront = "asp_alpes_hoja_a.dds"; // (named as a look's sheet is: front_night() finds its night)
constexpr int kWoodW = 512, kWoodH = 512;                  // 4 m along
constexpr double kWoodWide = 4.0, kWoodBay = 3.0;
struct Grove {
    int y, h;
    double tall;
};
enum Wood { wBoards, wRail, wPlanks, wFlowers, kWoods };
constexpr Grove kWoodBands[kWoods] = {{0, 224, 2.2}, {224, 112, 1.0}, {336, 112, 1.0}, {448, 64, 0.34}};

bool wooden(const House& h, const CityLook& l, const HouseShape& s) {
    return l.wood > 0 && s.mine && h.floors >= 2 && h.floors <= 3 && h.kind != Built::shed && h.kind != Built::shop && roll(h.seed, 101) < l.wood;
}
// a, b: its lower edge from left to right; c, d: its upper one. at: metres along the band it begins at
void plank(Pen& pen, P3 a, P3 b, P3 c, P3 d, int band, double at) {
    const Grove& g = kWoodBands[band];
    const auto row = [&](double t) { return (g.y + g.h - 2 - (g.h - 4) * (std::clamp)(t / g.tall, 0.0, 1.0)) / kWoodH; };
    const double u = pen.shift * 2 + at / kWoodWide, w = apart(a, b) / kWoodWide;
    face(pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{u, row(0)}, Uv{u + w, row(0)}, Uv{u + w, row(apart(b, c))}, Uv{u, row(apart(a, d))}}, material_index(pen.m, kWoodTexture));
}
void timber(Pen& pen, const Side& f, double s0, double s1, double d0, double d1, double z0, double z1, int faces, int band) {
    const P3 lo[4] = {at(f, s0, d1, z0), at(f, s1, d1, z0), at(f, s1, d0, z0), at(f, s0, d0, z0)}, hi[4] = {at(f, s0, d1, z1), at(f, s1, d1, z1), at(f, s1, d0, z1), at(f, s0, d0, z1)};
    if (faces & kFront) plank(pen, lo[0], lo[1], hi[1], hi[0], band, s0);
    if (faces & kRight) plank(pen, lo[1], lo[2], hi[2], hi[1], band, s1);
    if (faces & kBack) plank(pen, lo[2], lo[3], hi[3], hi[2], band, s0);
    if (faces & kLeft) plank(pen, lo[3], lo[0], hi[0], hi[3], band, s0);
    if (faces & kTop) plank(pen, hi[0], hi[1], hi[2], hi[3], band == wRail ? wPlanks : band, s0);
    if (faces & kUnder) plank(pen, lo[3], lo[2], lo[1], lo[0], band == wRail ? wPlanks : band, s0);
}

int wood_material(Pen& pen) { return material_index(pen.m, kWoodTexture); }
Uv on_boards(double run, double up) { return Uv{run / kWoodWide, (kWoodBands[wBoards].y + kWoodBands[wBoards].h - 2 - (kWoodBands[wBoards].h - 4) * (std::clamp)(up / 3.2, 0.0, 1.0)) / kWoodH}; }

// The outline a wide roof covers: every wall but the ones to a neighbour moved out. The outline itself where the look has
// no such roofs or the house is not a plain one (then its eaves are the usual mouldings).
std::vector<V2d> roofed_over(const HouseJob& j) {
    const House& h = j.h;
    const std::size_t n = h.poly.size();
    if (j.l.eave <= 0 || j.s.roof == HouseShape::sheet || j.s.roof == HouseShape::mansard || !convex(h.poly)) return h.poly;
    std::vector<double> out(n, 0.0);
    double most = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (looks(h, i) == Wall::party) continue;
        const Side& w = j.wall[i];
        const V2d mid = spot_of(w, w.len * 0.5, 0);
        out[i] = j.l.eave * (0.85 + 0.3 * roll(h.seed, 102));
        if (j.a.street) // (not out over the asphalt)
            if (const Around::Street q = j.a.street(mid); q.gap < 30) out[i] = (std::clamp)(q.gap + q.walk - 0.6, 0.15, out[i]);
        for (const double d : {1.0, 0.55, 0.3}) // (nor into the house beside it)
            if (j.a.taken && out[i] > 0.2 && j.a.taken(spot_of(w, w.len * 0.5, out[i] + 0.15))) out[i] = (std::max)(0.12, out[i] * d);
        most = (std::max)(most, out[i]);
    }
    if (most < 0.1) return h.poly;
    std::vector<V2d> p;
    for (std::size_t i = 0; i < n; ++i) { // where the two moved walls meet
        const std::size_t b = (i + n - 1) % n;
        const Side &w = j.wall[i], &q = j.wall[b];
        const double turn = cross(q.u, w.u);
        if (std::fabs(turn) < 0.15) {
            p.push_back(w.a + norm(q.n + w.n) * (std::max)(out[i], out[b]));
            continue;
        }
        const V2d x = q.a + q.n * out[b], y = w.a + w.n * out[i];
        p.push_back(x + q.u * (cross(y - x, w.u) / turn));
    }
    return convex(p) ? p : h.poly;
}
// Its edge and its underside, `thick` under the covering
void roof_rim(HouseJob& j, const std::vector<Plane>& f, const std::vector<V2d>& wide) {
    const double z1 = j.h.base + j.h.height, thick = j.l.wood > 0 ? 0.2 : 0.13;
    const bool wood = j.l.wood > 0;
    for (std::size_t i = 0; i < wide.size(); ++i) {
        if (looks(j.h, i) == Wall::party) continue;
        const V2d a = wide[i], b = wide[(i + 1) % wide.size()], u = norm(b - a);
        const auto e = edge_of(f, a, b);
        const double l = len(b - a);
        for (std::size_t k = 0; k + 1 < e.size(); ++k) {
            const V2d p = a + u * (e[k].u * l), q = a + u * (e[k + 1].u * l);
            const double zp = z1 + e[k].v, zq = z1 + e[k + 1].v;
            const P3 lo{p.x, p.y, zp - thick}, lr{q.x, q.y, zq - thick}, hr{q.x, q.y, zq}, hl{p.x, p.y, zp};
            if (wood) plank(j.pen, lo, lr, hr, hl, wPlanks, e[k].u * l);
            else quad(j.pen, lo, lr, hr, hl, tMould, e[k].u * l);
        }
    }
    const int mat = wood ? material_index(j.pen.m, kWoodTexture) : static_cast<int>(j.pen.trim);
    for (const Part& q : parts_of(wide, f)) {
        const Plane& w = f[q.plane];
        const V2d up = len(w.g) > 1e-6 ? norm(w.g) : V2d{0, 1}, run = right_of(up);
        std::vector<P3> v;
        std::vector<Uv> uv;
        for (std::size_t k = q.p.size(); k-- > 0;) {
            const V2d p = q.p[k];
            v.push_back(P3{p.x, p.y, z1 + over(w, p) - thick});
            uv.push_back(wood ? Uv{dot(p, run) / kWoodWide, (kWoodBands[wPlanks].y + 4 + 0.5 * (kWoodBands[wPlanks].h - 8) * (1 + std::sin(over(w, p) * 2))) / kWoodH} : Uv{dot(p, run) / kWide, row_of(tRender, 0.7)});
        }
        face(j.pen, v, uv, mat);
    }
}

// The storey of boards, over the photograph's upper one
void wooden_storey(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    const int from = h.floors == 3 && roll(h.seed, 103) < 0.4 ? 1 : h.floors - 1;
    const auto mat = material_index(j.pen.m, kWoodFront);
    const double z0 = storey(h, from) - 0.05;
    const int shutters = static_cast<int>(roll(h.seed, 104) * 4);
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        const Side& w = j.wall[i];
        if (looks(h, i) == Wall::party || out_of_sight(h, i) > z0 || w.len < 0.6) continue;
        const double d = 0.05;
        const int bays = (std::max)(1, static_cast<int>(std::lround(w.len / kWoodBay)));
        const bool blind = w.len < 1.9;
        const double top = h.height + (top_over(f, spot_of(w, w.len * 0.5, 0)) > 0.1 ? 0.02 : -0.05); // (under a gable, or under the eaves)
        for (int k = from; k < h.floors; ++k) {
            const double lo = (std::max)(z0, storey(h, k) - 0.05), hi = k + 1 == h.floors ? top : storey(h, k + 1) - 0.05;
            const P3 a = at(w, -d, d, lo), b = at(w, w.len + d, d, lo), c = at(w, w.len + d, d, hi), e = at(w, -d, d, hi);
            if (blind) plank(j.pen, a, b, c, e, wBoards, 0);
            else {
                const double u0 = shutters * 0.25;
                face(j.pen, std::vector<P3>{a, b, c, e}, std::vector<Uv>{Uv{u0, 0.998}, Uv{u0 + bays * 0.25, 0.998}, Uv{u0 + bays * 0.25, 0.002}, Uv{u0, 0.002}}, mat);
            }
        }
        timber(j.pen, w, -0.1, w.len + 0.1, 0, 0.1, z0 - 0.14, z0 + 0.02, kFront | kTop | kUnder, wPlanks); // (the beam it stands on)
    }
}
// Balconies of boards along the street side, under the roof
void wooden_balcony(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    if (h.kind == Built::shed || h.floors < 2 || h.floors > 4 || !j.s.mine || roll(h.seed, 61) >= j.l.balcony) return;
    const std::size_t i = main_wall(h);
    const Side& w = j.wall[i];
    if (looks(h, i) == Wall::party || out_of_sight(h, i) > 0.5 || w.len < 4) return;
    double out = 1.15, walk = 0;
    if (j.a.street) {
        const Around::Street q = j.a.street(spot_of(w, w.len * 0.5, 0));
        if (q.gap < 30) out = (std::clamp)(q.gap + q.walk - 1.0, 0.0, 1.15);
        walk = (std::max)(j.a.street(w.a).z, j.a.street(spot_of(w, w.len, 0)).z) - h.base;
    }
    if (out < 0.5) return;
    const bool flowers = roll(h.seed, 105) < 0.7;
    for (int k = h.floors - 1; k >= 1 && k >= h.floors - 2; --k) {
        const double z = storey(h, k), s0 = 0.12, s1 = w.len - 0.12;
        if (z - (std::max)(walk, 0.0) < 2.5 || !room(j, 30)) continue;
        timber(j.pen, w, s0, s1, 0, out, z - 0.16, z, kAll - kBack, wPlanks);
        timber(j.pen, w, s0, s1, out - 0.07, out, z, z + 0.98, kFront | kBack | kTop, wRail);
        for (const double s : {s0, s1 - 0.07}) timber(j.pen, w, s, s + 0.07, 0, out - 0.07, z, z + 0.98, kLeft | kRight | kTop, wRail);
        if (flowers) timber(j.pen, w, s0 + 0.15, s1 - 0.15, out, out + 0.2, z + 0.68, z + 1.02, kAll - kBack, wFlowers);
        if (k == h.floors - 1) // the posts up to the roof
            for (const double s : {s0, w.len * 0.5 - 0.06, s1 - 0.12}) timber(j.pen, w, s, s + 0.12, out - 0.12, out, z + 0.98, h.height + (std::min)(0.0, top_over(f, spot_of(w, s, out))) - 0.1, kFront | kLeft | kRight, wBoards);
    }
}

// ---- its two pictures ----
Dot board_dot(double across, double along, int i, double g, unsigned s) { // one of so many boards, i; weathered, darker to the rain
    const double k = grain(i, 7, 61u + s), fibre = cloud(across * 60, along * 2.2, 240, 9, 62u + s) - 0.5, stain = cloud(across * 3, along * 1.4, 12, 6, 63u + s) - 0.5;
    const Dot c = blend(Dot{104, 68, 42}, Dot{74, 48, 32}, k);
    return lit(c, fibre * 34 + stain * 26 + g * 10);
}
Dot wood_dot(int x, int y) {
    const double g = grain(x, y, 64) - 0.5, m = (x + 0.5) * kWoodWide / kWoodW;
    int b = 0;
    while (b + 1 < kWoods && y >= kWoodBands[b + 1].y) ++b;
    const double t = kWoodBands[b].tall * (1 - (y + 0.5 - kWoodBands[b].y) / kWoodBands[b].h); // metres up
    if (b == wBoards) {
        const double q = part_of(m / 0.16);
        return lit(board_dot(m, t, whole_of(m / 0.16), g, 0), q < 0.07 ? -46 : q < 0.13 ? 12 : 0);
    }
    if (b == wPlanks) {
        const double q = part_of(t / 0.2);
        return lit(board_dot(t, m, whole_of(t / 0.2) + 40, g, 5), q < 0.07 ? -42 : q < 0.14 ? 10 : 0);
    }
    if (b == wRail) { // boards with a carved edge between two rails: the gaps are the shade behind
        if (t > 0.9 || t < 0.07) return lit(board_dot(t, m, 90, g, 9), t > 0.985 || (t < 0.9 && t > 0.055) ? -30 : 14);
        const double q = part_of(m / 0.2) * 0.2 - 0.1, half = 0.082 - 0.030 * std::exp(-std::pow((t - 0.62) / 0.075, 2)) - 0.030 * std::exp(-std::pow((t - 0.3) / 0.075, 2));
        if (std::fabs(q) > half) return lit(Dot{26, 20, 17}, g * 6);
        const bool heart = std::hypot(q, t - 0.47) < 0.024;
        return heart ? Dot{28, 22, 18} : lit(board_dot(m, t, whole_of(m / 0.2) + 20, g, 12), 16 + (std::fabs(q) > half - 0.01 ? -22 : 0));
    }
    // geraniums over their box
    if (t < 0.13) return lit(board_dot(t, m, 77, g, 15), t > 0.115 ? 12 : -4);
    const double leaf = cloud(m * 28, t * 28, 112, 10, 66), bloom = cloud(m * 22, t * 22, 88, 8, 67);
    const Dot green = blend(Dot{30, 52, 24}, Dot{88, 122, 58}, leaf);
    return bloom > 0.57 ? lit(grain(whole_of(m / 0.8), 3, 68) < 0.7 ? Dot{196, 40, 38} : Dot{214, 104, 132}, (leaf - 0.5) * 60 + g * 16) : lit(green, g * 20);
}
// A storey of boards 12 m long and 2.75 m high, four bays; at night only what shines
constexpr int kFrontW = 1024, kFrontH = 512;
Dot front_dot(int x, int y, bool night) {
    const double g = grain(x, y, 71) - 0.5, m = (x + 0.5) * 12.0 / kFrontW, t = 2.75 * (1 - (y + 0.5) / kFrontH);
    const int bay = whole_of(m / kWoodBay);
    const double s = m - (bay + 0.5) * kWoodBay; // (from the window's middle)
    constexpr double kHalf = 0.52, kSill = 0.95, kTop_ = 2.15, kLeaf = 0.5;
    const Dot none{0, 0, 0};
    if (std::fabs(s) < kHalf && t > kSill && t < kTop_) {
        const double q = std::fabs(s), v = (t - kSill) / (kTop_ - kSill);
        const bool bar = q > kHalf - 0.07 || q < 0.035 || v < 0.06 || v > 0.94 || std::fabs(v - 0.62) < 0.02;
        if (night) return bar || bay % 4 == 1 || bay % 4 == 3 ? (bar ? Dot{8, 6, 4} : none) : lit(Dot{226, 172, 96}, (cloud(m * 9, t * 9, 108, 25, 72) - 0.5) * 70 + (1 - v) * -20);
        if (bar) return lit(Dot{232, 230, 222}, g * 8 + (v < 0.06 ? -16 : 0));
        const double glow = 40 + 46 * v + (part_of(s * 1.1 + t * 0.8) < 0.2 ? 22 : 0);
        return v > 0.66 || q > kHalf - 0.2 ? lit(Dot{206, 200, 188}, g * 8 - 24 * part_of(s * 12)) : Dot{glow * 0.86, glow * 0.97, glow * 1.1}; // (curtains)
    }
    if (night) return none;
    if (std::fabs(s) < kHalf + 0.09 && t > kSill - 0.1 && t < kTop_ + 0.1) return lit(Dot{222, 218, 206}, g * 8 + (t < kSill ? 6 : -4)); // the frame round it
    if (std::fabs(s) < kHalf + 0.09 + kLeaf && std::fabs(s) > kHalf + 0.09 && t > kSill - 0.03 && t < kTop_ + 0.03) { // shutters: green, red, green, of the wood
        const Dot paint = bay == 0 ? Dot{54, 92, 62} : bay == 1 ? Dot{150, 44, 38} : bay == 2 ? Dot{66, 108, 76} : Dot{146, 98, 58};
        const double q = part_of((std::fabs(s) - kHalf - 0.09) / kLeaf), up = part_of((t - kSill) / 0.06);
        const bool rim = q < 0.12 || q > 0.88 || t < kSill + 0.06 || t > kTop_ - 0.06 || std::fabs(t - 1.55) < 0.04;
        return lit(paint, g * 9 + (rim ? 10 : up < 0.35 ? -26 : 4) + (q < 0.03 || q > 0.97 ? -34 : 0));
    }
    const double q = part_of(m / 0.1875);
    return lit(board_dot(m / 3, t, whole_of(m / 0.1875), g, 20), (q < 0.06 ? -44 : q < 0.12 ? 12 : 0) + (t > 2.6 ? -26 : 0));
}
