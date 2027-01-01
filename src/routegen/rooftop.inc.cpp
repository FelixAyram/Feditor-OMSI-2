// Part of house_shapes.cpp: what stands on the roofs and stands out of the fronts of tall buildings, as rooftop.hpp says,
// and the sheet all of it is from (f4_casa_cosas.dds, cut out by its alpha). In the same nameless namespace as the rest.

// ---- the sheet: at its left strips that repeat upwards, four storeys of 3 m; at its right single pictures ----
constexpr int kThingsW = 2048, kThingsH = 1024, kStorey = 256;
constexpr double kPerMetre = 64; // texels along a strip
enum Strip { sPanel, sBars, sGlass, sClosed, sDoors, sFull, sFullSide, sHalf, sHalfSide, kStrips };
struct Column {
    int x, w;
};
constexpr Column kStripAt[kStrips] = {{0, 208}, {208, 208}, {416, 208}, {624, 208}, {832, 160}, {992, 60}, {1052, 30}, {1088, 60}, {1148, 30}};
constexpr double kSlab = 0.17; // m: a balcony's slab, painted at the foot of its strip's storeys
constexpr Cell grid(int c, int r, int w, int h) { return Cell{1216 + 64 * c, 64 * r, 64 * w, 64 * h}; }
enum Thing {
    gSolar, gPlant, gFans, gSplit, gSplitSide, gHutDoor, gGrille, gDuct, gDrumBlack, gDrumWhite, gDrumBlue, gDrumSteel, gLidBlack, gLidWhite, gLidBlue, gLidSteel, gDome, gPanes, gDish, gDishBack,
    gAerial, gLattice, gCell, gBush, gBush2, gLaundry, gWindow, gPergola, gPosts, gWhite, gGrey, gDark, gSteel, gStone, gTar, kThings
};
constexpr Cell kThingAt[kThings] = {grid(0, 0, 4, 3), grid(4, 0, 3, 2), grid(7, 0, 3, 2), grid(10, 0, 2, 1), grid(12, 0, 1, 1), grid(10, 1, 1, 2), grid(11, 1, 1, 1), grid(12, 1, 1, 2),
                                    grid(4, 2, 2, 2), grid(6, 2, 2, 2), grid(8, 2, 2, 2), grid(0, 3, 2, 2), grid(2, 3, 1, 1), grid(3, 3, 1, 1), grid(2, 4, 1, 1), grid(3, 4, 1, 1),
                                    grid(4, 4, 2, 2), grid(6, 4, 4, 2), grid(10, 3, 2, 2), grid(0, 5, 2, 2), grid(2, 5, 2, 4), grid(12, 5, 1, 8), grid(11, 5, 1, 4), grid(4, 6, 3, 3), grid(7, 6, 3, 3),
                                    grid(0, 9, 4, 2), grid(4, 9, 1, 2), grid(0, 11, 4, 3), grid(4, 11, 4, 2), grid(8, 9, 1, 1), grid(9, 9, 1, 1), grid(8, 10, 1, 1), grid(9, 10, 1, 1), grid(10, 9, 1, 1), grid(10, 10, 1, 1)};

struct Ink { // a texel and how much of it there is
    Dot c;
    double a = 1;
};
double within(double x, double a, double b, double soft) { return (std::clamp)((std::min)(x - a, b - x) / soft + 0.5, 0.0, 1.0); }
Ink over_ink(Ink under, Dot c, double a) { return Ink{blend(under.c, c, under.a > 0.02 ? a : (a > 0 ? 1.0 : 0.0)), (std::max)(under.a, a)}; }

// panes with the sky in them: a, b 0..1 from the left and up
Dot pane(double a, double b, double x, double z) {
    const double sky = 40 + 62 * b + (part_of(a * 0.9 + b * 0.7 + x * 0.13) < 0.2 ? 20 : 0) + (cloud(x * 1.3, z * 1.3, 64, 64, 301) - 0.5) * 26;
    return Dot{sky * 0.84, sky * 0.98, sky * 1.12};
}
Dot leaves(double x, double z, double g) {
    const double leaf = cloud(x * 22, z * 22, 256, 256, 302) + (cloud(x * 55, z * 55, 512, 512, 303) - 0.5) * 0.9;
    return lit(blend(Dot{36, 56, 28}, Dot{104, 134, 66}, (std::clamp)(leaf, 0.0, 1.0)), g * 20);
}
// A balcony's front at x metres along (0..3.25) and z up its storey (0..3), the k-th of the four: slab, parapet, and what people keep there
Ink balcony_ink(int kind, double x, double z, int k, double g) {
    constexpr double wide = 3.25, foot = kSlab, top = 1.12;
    const double soft = cloud(x * 2, z * 2 + k * 6, 64, 64, 304) - 0.5;
    if (z < foot) return Ink{lit(Dot{186, 182, 172}, soft * 22 + g * 10 + (z > foot - 0.03 ? 16 : z < 0.04 ? -34 : 0) - (part_of(x * 1.7 + k * 0.3) < 0.05 ? 12 : 0)), 1};
    Ink o{Dot{92, 94, 96}, 0};
    if (kind == sPanel) {
        o.c = Dot{206, 202, 192};
        if (z < top - 0.04) {
            const double e = (std::min)({x, wide - x, z - foot, top - 0.04 - z});
            o = Ink{lit(Dot{210, 206, 196}, soft * 26 + g * 9 + (e < 0.05 ? -14 : e < 0.075 ? -30 : 0) - (z < foot + 0.18 ? (foot + 0.18 - z) * 90 : 0)), 1};
            const double streak = cloud(x * 9, k * 3.0, 64, 16, 305); // (rain under the rail)
            if (streak > 0.62) o.c = lit(o.c, -(streak - 0.62) * 70 * (z / top));
        } else if (z < top + 0.03) o = Ink{lit(Dot{120, 122, 124}, g * 8 + (z > top ? 24 : 0)), 1};
    } else if (kind == sBars) {
        o.c = Dot{60, 61, 64};
        const double q = part_of(x / 0.13) * 0.13 - 0.065, post = part_of(x / (wide / 3)) * (wide / 3);
        const double a = z > top + 0.03 ? 0.0 : (std::max)({within(z, top - 0.045, top + 0.03, 0.02), within(z, foot + 0.07, foot + 0.125, 0.02), bar_at(q, 0, 0.017, 0.012), within(post, -0.01, 0.045, 0.012), within(x, wide - 0.05, wide + 1, 0.012)});
        o = Ink{lit(o.c, g * 8 + (z > top - 0.01 ? 26 : 0)), a};
        if (k == 1 && z > foot + 0.1 && z < top - 0.06 && a < 0.5) o = Ink{lit(blend(Dot{176, 158, 118}, Dot{150, 130, 92}, grain(static_cast<int>(x * 40), 3, 306)), soft * 18), 1}; // a reed mat behind them
    } else if (kind == sGlass) {
        const double q = part_of(x / (wide / 3)) * (wide / 3);
        o.c = Dot{150, 170, 178};
        if (z > top - 0.03 && z < top + 0.02) o = Ink{lit(Dot{176, 180, 184}, g * 8 + (z > top ? 22 : 0)), 1};
        else if (z < top && z > foot + 0.06 && q > 0.03 && q < wide / 3 - 0.03)
            o = Ink{lit(blend(Dot{124, 150, 158}, Dot{178, 196, 200}, (z - foot) / 1.0), soft * 16 + g * 4 + (part_of(q * 0.8 + z * 0.7) < 0.16 ? 20 : 0)), 1};
        else if (z < top && (q <= 0.03 || q >= wide / 3 - 0.03 || z < foot + 0.03)) o = Ink{lit(Dot{138, 142, 146}, g * 8), 1};
    } else { // glazed all the way up, each as its owner liked it
        const double sill = 0.95 + 0.12 * (k % 2), head = 2.78;
        const Dot frame = k == 2 ? Dot{116, 104, 92} : k == 1 ? Dot{176, 180, 184} : Dot{228, 227, 222};
        if (z < sill) {
            const double tile = k % 2 ? (std::min)(part_of(x / 0.3), part_of(z / 0.3)) < 0.06 ? -26.0 : 0.0 : 0.0;
            o = Ink{lit(k == 2 ? Dot{188, 176, 156} : Dot{212, 209, 200}, soft * 26 + g * 9 + tile + (z > sill - 0.05 ? -20 : 0)), 1};
        } else if (z > head) o = Ink{lit(Dot{198, 194, 184}, soft * 22 + g * 9 - (z < head + 0.05 ? 34 : 0)), 1};
        else {
            const int across = k == 2 ? 6 : 4;
            const double a = part_of(x / wide * across), b = (z - sill) / (head - sill), edge = 0.035 * across;
            const bool upper = b > 0.74;
            o = Ink{pane(a, b, x + k * 3, z), 1};
            const int leaf = static_cast<int>(x / wide * across);
            if (grain(leaf, k, 307) > 0.55 && !upper) o.c = lit(blend(Dot{196, 188, 172}, Dot{150, 140, 128}, part_of(x * 7)), -14 + g * 6); // curtains
            else if (b < 0.3 && grain(leaf, k, 308) > 0.5) o.c = blend(o.c, Dot{96, 80, 66}, 0.6);
            if (a < edge || a > 1 - edge || b < 0.045 || b > 0.965 || std::fabs(b - 0.74) < 0.03) o.c = lit(frame, g * 7 + (a > 1 - edge * 0.5 ? -24 : 0));
        }
        return o;
    }
    // plants over the rail, washing, an awning
    if (kind != sGlass || k == 3) {
        const double at = k == 0 ? 0.8 : k == 3 ? 2.3 : -9, half = k == 0 ? 0.34 : 0.5, tuft = std::fabs(x - at) / half;
        const double high = top + (k == 0 ? 0.3 : 0.2) * (1 - tuft * tuft) + (cloud(x * 16, k * 5.0, 64, 16, 309) - 0.5) * 0.16, low = top - 0.1 - 0.2 * cloud(x * 9, k * 7.0, 64, 16, 310);
        if (tuft < 1 && z < high && z > low) {
            o = Ink{blend(leaves(x, z + k * 3, g), Dot{92, 98, 74}, 0.35), 1};
            if (k == 3 && cloud(x * 26, z * 26, 128, 128, 313) > 0.68) o.c = Dot{176, 84, 78}; // (geraniums)
        }
    }
    if (kind != sGlass && k == 2 && z > 1.45 && z < 2.02 && x > 0.5 && x < 2.6) { // a line of washing
        const double q = part_of((x - 0.5) / 0.42);
        const int n = static_cast<int>((x - 0.5) / 0.42);
        static const Dot kCloth[] = {{206, 204, 200}, {86, 104, 138}, {188, 92, 82}, {214, 196, 140}, {120, 126, 132}};
        if (z > 1.99) o = Ink{Dot{150, 150, 148}, 1};
        else if (q > 0.08 && q < 0.86 && z > 1.99 - 0.5 * (0.6 + 0.4 * grain(n, 5, 311))) o = Ink{lit(kCloth[n % 5], g * 10 + soft * 24), 1};
    }
    if (kind == sBars && k == 0 && z > 2.05 && z < 2.92 && x > 0.12 && x < wide - 0.12) { // striped canvas
        const double hem = 2.12 + 0.05 * std::fabs(std::sin(x * 12));
        if (z > hem) o = Ink{lit(part_of(x / 0.36) < 0.5 ? Dot{176, 128, 92} : Dot{214, 206, 186}, g * 8 + (z - 2.5) * 34 - (z < 2.24 ? 22 : 0)), 1};
    }
    return o;
}
constexpr double kBlindFrom[4] = {0.38, 1, 1, 0.7}; // how far up a door its roller blind reaches down to
Ink doors_ink(double x, double z, int k, double g) { // the way out to a balcony, 2.5 m of it
    constexpr double wide = 2.5, foot = kSlab, head = 2.42, in = 0.1;
    const Dot frame = k == 2 ? Dot{104, 78, 56} : Dot{226, 225, 220};
    if (z < foot || z > head || x < in || x > wide - in) return Ink{lit(Dot{170, 166, 156}, g * 8), 0};
    const double a = (x - in) / (wide - 2 * in), b = (z - foot) / (head - foot), leaf = part_of(a * 3), edge = 0.075;
    if (leaf < edge || leaf > 1 - edge || b < 0.035 || b > 0.955) return Ink{lit(frame, g * 7 + (leaf > 1 - edge * 0.5 ? -26 : 0)), 1};
    const double blind = kBlindFrom[k];
    if (b > blind) return Ink{lit(Dot{196, 190, 178}, g * 6 + (part_of(z / 0.055) < 0.3 ? -26 : 4) - (b < blind + 0.03 ? 40 : 0)), 1};
    const int which = static_cast<int>(a * 3);
    if ((which == 0 && k != 1) || (which == 2 && k == 1)) return Ink{lit(Dot{190, 184, 172}, g * 6 + std::sin(x * 46) * 12 - 18), 1};
    Dot c = pane(leaf, b, x + k * 2, z);
    if (b < 0.36 && grain(which, k, 312) > 0.4) c = blend(c, Dot{74, 58, 46}, 0.55);
    return Ink{lit(c, -8), 1};
}
// a cooling unit's face: a box of white sheet, the fan behind its guard. a, b: 0..1 from the left and up, w metres wide
Dot fan_face(double a, double b, double w, double h, double g) {
    const double x = a * w, z = b * h, cx = w * 0.4, cz = h * 0.5, r = std::sqrt((x - cx) * (x - cx) + (z - cz) * (z - cz)), out = h * 0.42;
    Dot c = lit(Dot{208, 207, 200}, g * 7 + (b > 0.95 ? 12 : b < 0.05 ? -34 : 0) + (std::min)(a, 1 - a) * 8 - (a > 0.985 ? 26 : 0));
    if (r < out) {
        const double turn = std::atan2(z - cz, x - cx), blade = part_of(turn / 6.283185307 * 5 + r * 1.4);
        c = blade < 0.62 ? Dot{70, 73, 76} : Dot{44, 46, 49};
        if (r < out * 0.2) c = Dot{98, 100, 102};
        else if (part_of(r / 0.045) < 0.28 || part_of(turn / 6.283185307 * 8) < 0.03) c = lit(c, 46);
        if (r > out * 0.93) c = Dot{150, 151, 149};
    } else if (x > cx + out + 0.03 && x < w - 0.03 && b > 0.14 && b < 0.86 && part_of(z / 0.05) < 0.4) c = lit(c, -24);
    return c;
}
Ink cooler_ink(bool full, bool side, double x, double z, int k, double g) { // of a strip: 0.94 m of front or 0.47 of side
    constexpr double low = 0.34, high = 0.94;
    const double wide = side ? 0.47 : 0.94, in = 0.03;
    if (!has_unit(full, k)) return Ink{Dot{196, 194, 188}, 0};
    if (z >= low && z <= high && x > in && x < wide - in) {
        const double a = (x - in) / (wide - 2 * in), b = (z - low) / (high - low);
        if (side) return Ink{lit(Dot{196, 195, 189}, g * 7 + (b > 0.2 && b < 0.8 && a > 0.2 && part_of(z / 0.05) < 0.45 ? -34 : 0) - (a < 0.06 ? 20 : 0)), 1};
        return Ink{fan_face(a, b, wide - 2 * in, high - low, g), 1};
    }
    // what it stands on, its pipe
    if (z < low && z > low - 0.05 && (side || part_of(x / 0.5 + 0.2) < 0.2)) return Ink{Dot{96, 96, 94}, 1};
    if (!side && x > wide - 0.2 && x < wide - 0.14 && z > 0.5 && z < 1.6) return Ink{lit(Dot{206, 204, 196}, g * 8), 1};
    return Ink{Dot{196, 194, 188}, 0};
}

// a single picture at u, v (0..1 from its left and its top)
Ink thing_ink(int k, double u, double v, int px, int py, double g) {
    const double soft = cloud(u * 6, v * 6, 64, 64, 320u + static_cast<unsigned>(k)) - 0.5, rim = (std::min)({u, 1 - u, v, 1 - v}), up = 1 - v;
    const double mx = u - 0.5, my = v - 0.5, r = std::sqrt(mx * mx + my * my) * 2, turn = std::atan2(my, mx) / 6.283185307 + 0.5;
    switch (k) {
    case gSolar: { // four panels of 6 x 10 cells
        const double a = part_of(u * 4), x = part_of(a * 6), y = part_of(v * 10);
        if (a < 0.03 || a > 0.97 || v < 0.018 || v > 0.982) return {lit(Dot{186, 189, 192}, g * 6)};
        const double line = x < 0.06 || y < 0.06 ? 34 : 0, bus = std::fabs(x - 0.35) < 0.025 || std::fabs(x - 0.68) < 0.025 ? 16 : 0;
        return {lit(blend(Dot{26, 36, 66}, Dot{38, 52, 90}, grain(static_cast<int>(u * 24), static_cast<int>(v * 10), 321)), line + bus + g * 5 + (part_of(u * 1.3 + v * 0.6) < 0.25 ? 12 : 0))};
    }
    case gPlant: { // a big unit's side: slats, a door, its feet
        if (v > 0.93) return {lit(Dot{70, 71, 72}, g * 8)};
        const bool slats = u > 0.06 && u < 0.62 && v > 0.12 && v < 0.82, door = u > 0.68 && u < 0.94 && v > 0.1 && v < 0.86;
        double by = soft * 18 + g * 7 + (rim < 0.025 ? -26 : 0) - (v > 0.8 ? 12 : 0);
        if (slats) return {lit(Dot{118, 121, 122}, by + (part_of(v * 22) < 0.45 ? -40 : 14))};
        if (door && (u < 0.69 || u > 0.93 || v < 0.115 || v > 0.845)) by -= 34;
        if (door && std::fabs(u - 0.71) < 0.01 && std::fabs(v - 0.5) < 0.04) by -= 70;
        return {lit(Dot{186, 188, 186}, by)};
    }
    case gFans: { // from above: two fans under their guards
        const double a = part_of(u * 2), x = a - 0.5, y = (v - 0.5) * 1.33, q = std::sqrt(x * x + y * y), t = std::atan2(y, x) / 6.283185307 + 0.5;
        if (q < 0.4) {
            Dot c = part_of(t * 6 + q) < 0.55 ? Dot{66, 68, 70} : Dot{38, 40, 42};
            if (q < 0.09) c = Dot{110, 112, 113};
            else if (part_of(q / 0.045) < 0.25 || part_of(t * 12) < 0.05) c = lit(c, 44);
            return {q > 0.375 ? Dot{150, 152, 152} : c};
        }
        return {lit(Dot{180, 182, 180}, soft * 20 + g * 7 + (rim < 0.02 || a < 0.01 ? -30 : 0))};
    }
    case gSplit: return {fan_face(u, up, 0.95, 0.72, g)};
    case gSplitSide: return {lit(Dot{202, 201, 195}, g * 7 + soft * 12 + (rim < 0.04 ? -24 : 0) + (v > 0.2 && v < 0.8 && u > 0.25 && part_of(v * 13) < 0.4 ? -26 : 0))};
    case gHutDoor: {
        const double e = (std::min)({u, 1 - u, v});
        if (e < 0.07) return {lit(Dot{120, 122, 122}, g * 7)};
        if (v > 0.68 && v < 0.9 && u > 0.22 && u < 0.78) return {lit(Dot{92, 100, 104}, part_of(v * 34) < 0.45 ? -30.0 : 8.0)};
        if (std::fabs(u - 0.82) < 0.035 && std::fabs(v - 0.54) < 0.018) return {Dot{40, 41, 42}};
        return {lit(Dot{112, 122, 126}, soft * 26 + g * 9 + (e < 0.09 ? -36 : 0) - (v > 0.93 ? 24 : 0))};
    }
    case gGrille: return {rim < 0.06 ? lit(Dot{150, 152, 150}, g * 7) : lit(Dot{112, 114, 114}, (part_of(v * 11) < 0.5 ? -46 : 16) + g * 6)};
    case gDuct: return {lit(Dot{170, 175, 179}, soft * 22 + g * 8 + (part_of(v * 4) < 0.05 ? -44 : part_of(v * 4) < 0.1 ? 26 : 0) + (std::fabs(u - 0.5) < 0.02 ? 8 : 0))};
    case gDrumBlack: case gDrumWhite: case gDrumBlue: case gDrumSteel: {
        const Dot c = k == gDrumBlack ? Dot{44, 45, 47} : k == gDrumWhite ? Dot{208, 206, 196} : k == gDrumBlue ? Dot{86, 124, 158} : Dot{168, 173, 178};
        const double rib = std::sin(part_of(up * 7) * 6.283185307) * (k == gDrumSteel ? 7 : 11), band = std::fabs(up - 0.92) < 0.03 ? 14 : up > 0.95 ? -18 : 0;
        const double drip = cloud(u * 20, 3, 64, 16, 330), dirt = k == gDrumBlack ? 0 : drip > 0.55 ? -(drip - 0.55) * 90 * up : 0;
        return {lit(c, rib + band + dirt + soft * 16 + g * 6 - (up < 0.05 ? 24 : 0) + (k == gDrumSteel && part_of(u * 2) < 0.03 ? -20 : 0))};
    }
    case gLidBlack: case gLidWhite: case gLidBlue: case gLidSteel: {
        const Dot c = k == gLidBlack ? Dot{52, 53, 55} : k == gLidWhite ? Dot{214, 212, 202} : k == gLidBlue ? Dot{94, 132, 166} : Dot{176, 181, 185};
        return {lit(c, (r < 0.36 ? 14 : r < 0.42 ? -40 : 0) + (r > 0.42 && part_of(turn * 8) < 0.12 ? 12 : 0) + soft * 18 + g * 6 - r * 8)};
    }
    case gDome: { // a skylight's top
        if (rim < 0.07) return {lit(Dot{176, 178, 178}, g * 7 + (rim < 0.02 ? -30 : 0))};
        const double shine = (std::max)(0.0, 1 - std::sqrt((u - 0.36) * (u - 0.36) + (v - 0.34) * (v - 0.34)) * 3.2);
        return {lit(Dot{168, 184, 190}, -r * 34 + shine * 54 + soft * 12 + g * 4)};
    }
    case gPanes: { // a long skylight's slope
        const double a = part_of(u * 8);
        if (a < 0.07 || v < 0.06 || v > 0.92) return {lit(Dot{190, 192, 190}, g * 7 + (a > 0.055 && a < 0.07 ? -30 : 0))};
        return {lit(Dot{122, 144, 152}, 30 * up + soft * 34 + g * 5 + (part_of(u * 2.3 + v * 0.5) < 0.3 ? 14 : 0))};
    }
    case gDish: case gDishBack: {
        if (r > 0.97) {
            if (k == gDish || std::fabs(mx) > 0.04 || my < 0) return {Dot{170, 170, 166}, 0};
            return {Dot{120, 121, 122}};
        }
        const Dot c = lit(Dot{204, 204, 198}, soft * 16 + g * 6 - r * (k == gDish ? 10 : 30) + (r > 0.92 ? -30 : 0));
        if (k == gDishBack) return {std::fabs(mx) < 0.05 && my > -0.1 ? Dot{116, 118, 120} : lit(c, -34)};
        const double arm = std::fabs(mx) < 0.018 && my > 0 ? 1.0 : 0.0; // the arm and its head, seen from before
        return {r < 0.13 ? Dot{74, 76, 80} : arm > 0 ? Dot{110, 112, 114} : c};
    }
    case gAerial: { // 2 m wide, 4 m high: the mast, two booms with their rods
        const double x = u * 2 - 1, z = up * 4;
        double a = (std::max)(within(std::fabs(x), -1, 0.022, 0.016), 0.0);
        a = (std::max)(a, within(std::fabs(z - 3.55), -1, 0.022, 0.016) * within(x, -0.85, 0.8, 0.02));
        for (int i = 0; i < 11; ++i) {
            const double at = -0.82 + i * 0.16, tall = 0.30 - i * 0.013;
            a = (std::max)(a, bar_at(x, at, 0.014, 0.014) * within(std::fabs(z - 3.55), -1, tall, 0.02));
        }
        a = (std::max)(a, within(std::fabs(z - 2.85), -1, 0.02, 0.016) * within(x, -0.55, 0.45, 0.02));
        for (int i = 0; i < 5; ++i) a = (std::max)(a, bar_at(x, -0.5 + i * 0.22, 0.014, 0.014) * within(std::fabs(z - 2.85), -1, 0.17, 0.02));
        return {lit(Dot{132, 134, 136}, g * 14), a};
    }
    case gLattice: { // half a metre wide, 8 m: rails, rungs, braces; painted by turns
        const double x = std::fabs(mx) * 2, z = up * 16, q = part_of(z);
        const double brace = static_cast<int>(z) % 2 ? q : 1 - q;
        double a = (std::max)({bar_at(x, 0.84, 0.13, 0.05), bar_at(q, 0.04, 0.06, 0.04) * (x < 0.9 ? 1 : 0), bar_at(u, 0.08 + 0.84 * brace, 0.06, 0.04)});
        if (v < 0.03) a = bar_at(mx, 0, 0.05, 0.03);
        return {lit(static_cast<int>(up * 7) % 2 ? Dot{212, 208, 200} : Dot{182, 74, 58}, g * 12), a};
    }
    case gCell: { // 1.3 m wide, 4.2 m high: a pole, long white panels, their boxes
        const double x = mx * 1.3, z = up * 4.2, e = std::fabs(x);
        if (z > 2.0 && z < 3.95 && e > 0.36 && e < 0.62) return {lit(Dot{214, 214, 210}, g * 5 + (e > 0.59 || e < 0.39 ? -26 : 0) + (z > 3.88 || z < 2.07 ? -30 : 0))};
        if (z > 1.0 && z < 1.6 && x > 0.05 && x < 0.34) return {lit(Dot{176, 177, 174}, part_of(z / 0.06) < 0.4 ? -22.0 : 0.0)};
        const double arms = (std::max)(bar_at(z, 2.4, 0.035, 0.02), bar_at(z, 3.5, 0.035, 0.02)) * (e < 0.5 ? 1 : 0), feet = bar_at(e, (1.1 - z) * 0.5, 0.03, 0.02) * (z < 1.1 ? 1 : 0);
        return {lit(Dot{142, 145, 147}, g * 9), (std::max)({bar_at(x, 0, 0.045, 0.02), arms, feet})};
    }
    case gBush: case gBush2: { // in a tub
        const unsigned s = k == gBush ? 341u : 342u;
        const double edge = 0.80 + (cloud(turn * 16, 1, 16, 16, s) - 0.5) * 0.5, y = (v - 0.42) / 0.42, x = mx / (k == gBush ? 0.47 : 0.36), q = std::sqrt(x * x + y * y);
        if (v > 0.8 && std::fabs(mx) < 0.2 - (v - 0.8) * 0.25) return {lit(k == gBush ? Dot{152, 88, 62} : Dot{92, 92, 90}, g * 9 - std::fabs(mx) * 90 + (v < 0.83 ? 16 : 0))};
        const double hole = cloud(u * 30, v * 30, 64, 64, s + 5);
        return {lit(leaves(u * 1.6 + k, up * 1.6, g), (0.5 - v) * 46 - (hole < 0.3 ? 20 : 0)), q < edge && (q < edge * 0.75 || hole > 0.26) ? 1.0 : 0.0};
    }
    case gLaundry: { // 4 m by 2: two poles, a line, sheets and shirts
        const double x = u * 4, z = up * 2;
        if ((std::max)(bar_at(x, 0.05, 0.03, 0.015), bar_at(x, 3.95, 0.03, 0.015)) > 0.5) return {lit(Dot{126, 126, 122}, g * 10)};
        const double line = 1.86 - 0.05 * (1 - (x - 2) * (x - 2) / 4);
        if (z > line - 0.012 && z < line + 0.012) return {Dot{190, 190, 186}};
        static const double kFrom[] = {0.25, 1.2, 1.75, 2.35, 3.25}, kTo[] = {1.1, 1.65, 2.2, 3.15, 3.7}, kLong[] = {1.15, 0.7, 0.62, 1.05, 0.75};
        static const Dot kCloth[] = {{216, 214, 208}, {84, 106, 146}, {186, 84, 74}, {196, 206, 212}, {206, 186, 128}};
        for (int i = 0; i < 5; ++i) {
            const double in = (x - kFrom[i]) / (kTo[i] - kFrom[i]), low = line - kLong[i] - 0.03 * std::sin(x * 9 + i);
            if (in < 0 || in > 1 || z > line || z < low) continue;
            const bool shirt = i % 3 != 0;
            if (shirt && z < line - 0.26 && (in < 0.2 || in > 0.8)) continue; // (sleeves)
            return {lit(kCloth[i], std::sin(x * 21 + i) * 9 + g * 7 - (line - z) * 10)};
        }
        return {Dot{190, 190, 186}, 0};
    }
    case gWindow: { // in the slope of a roof
        const double x = u * 0.78, y = v * 1.18, e = (std::min)({x, 0.78 - x, y, 1.18 - y});
        if (e < 0.045) return {lit(Dot{84, 86, 90}, g * 8 + (y < 0.045 ? 16 : 0))};
        if (e < 0.085) return {lit(Dot{198, 184, 160}, g * 8)};
        return {pane(u, up, u * 3, up * 2)};
    }
    case gPergola: { // from above: beams one way, laths the other, something growing over them
        const double x = u * 4.4, y = v * 3.2;
        if (cloud(u * 9, v * 7, 64, 64, 343) > 0.63 && cloud(u * 40, v * 30, 64, 64, 344) > 0.3) return {leaves(x, y, g)};
        const double a = (std::max)({bar_at(part_of(x / 0.4) * 0.4, 0.2, 0.045, 0.02), bar_at(part_of(y / 1.5) * 1.5, 0.1, 0.07, 0.02)});
        return {lit(Dot{138, 98, 66}, soft * 24 + g * 12), a};
    }
    case gPosts: {
        const double x = u * 4.4, z = up * 2.4;
        return {lit(Dot{128, 90, 60}, soft * 24 + g * 12), (std::max)({bar_at(part_of(x / 2.13) * 2.13, 0.08, 0.06, 0.02), bar_at(z, 2.3, 0.09, 0.02)})};
    }
    case gWhite: return {lit(Dot{218, 217, 210}, soft * 14 + g * 7)};
    case gGrey: return {lit(Dot{168, 167, 162}, soft * 22 + g * 10)};
    case gDark: return {lit(Dot{66, 68, 71}, soft * 14 + g * 8)};
    case gSteel: return {lit(Dot{172, 177, 181}, soft * 22 + g * 7)};
    case gStone: return {lit(Dot{190, 184, 172}, soft * 24 + g * 12)};
    default: return {lit(Dot{92, 92, 92}, soft * 30 + g * 16)};
    }
    (void)px, (void)py;
}
Ink things_ink(int x, int y) { // the sheet's texel there
    const double g = grain(x, y, 6) - 0.5;
    for (int k = 0; k < kStrips; ++k) {
        const Column& c = kStripAt[k];
        if (x < c.x || x >= c.x + c.w) continue;
        const int row = kThingsH - 1 - y;
        const double along = (x - c.x + 0.5) / kPerMetre, z = (row % kStorey + 0.5) * 3.0 / kStorey;
        if (k <= sClosed) return balcony_ink(k, along, z, row / kStorey, g);
        if (k == sDoors) return doors_ink(along, z, row / kStorey, g);
        return cooler_ink(k < sHalf, k == sFullSide || k == sHalfSide, along, z, row / kStorey, g);
    }
    for (int k = 0; k < kThings; ++k)
        if (const Cell& c = kThingAt[k]; x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h) return thing_ink(k, (x - c.x + 0.5) / c.w, (y - c.y + 0.5) / c.h, x, y, g);
    return Ink{Dot{150, 150, 148}, 1};
}
bool write_things(const fs::path& p) {
    std::vector<float> f(static_cast<std::size_t>(kThingsW) * kThingsH * 4);
    for (int y = 0; y < kThingsH; ++y)
        for (int x = 0; x < kThingsW; ++x) {
            const Ink i = things_ink(x, y);
            float* q = &f[(static_cast<std::size_t>(y) * kThingsW + static_cast<std::size_t>(x)) * 4];
            q[0] = static_cast<float>(i.c.r), q[1] = static_cast<float>(i.c.g), q[2] = static_cast<float>(i.c.b), q[3] = static_cast<float>(i.a);
        }
    std::vector<Cell> thin{Cell{kStripAt[sBars].x, 0, kStripAt[sBars].w, kThingsH}}; // what must not fade far off
    for (const int k : {gAerial, gLattice, gCell, gPergola, gPosts, gLaundry}) thin.push_back(kThingAt[k]);
    return save_cut(p, kThingsW, kThingsH, std::move(f), thin);
}
// Half as large: the windows of the glazed balconies and the doors to the others, some of them lit
bool write_things_night(const fs::path& p) {
    Image im;
    im.w = kThingsW / 2, im.h = kThingsH / 2;
    im.bgr.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 3, 0);
    for (const int s : {sClosed, sDoors})
        for (int y = 0; y < im.h; ++y)
            for (int i = 0; i < kStripAt[s].w / 2; ++i) {
                const int row = im.h * 2 - 2 - y * 2, k = row / kStorey, x = kStripAt[s].x + i * 2;
                const double z = (row % kStorey) * 3.0 / kStorey, low = s == sClosed ? 1.0 + 0.12 * (k % 2) : 0.24, high = s == sClosed ? 2.74 : 2.34;
                if (z < low || z > high || grain(k * 2 + i * 4 / kStripAt[s].w, s, 350) < (s == sClosed ? 0.5 : 0.42)) continue;
                const Ink day = things_ink(x, y * 2);
                const double l = (day.c.r + day.c.g + day.c.b) / 3;
                if (day.a < 0.5) continue;
                const double along = i * 2 / kPerMetre, across = s == sClosed ? (k == 2 ? 6.0 : 4.0) : 3.0, a = part_of(s == sClosed ? along / 3.25 * across : (along - 0.1) / 2.3 * across), edge = s == sClosed ? 0.035 * across : 0.075;
                const bool frame = a < edge || a > 1 - edge || (s == sClosed && std::fabs((z - low + 0.05) / 1.8 - 0.74) < 0.035), blind = s == sDoors && (z - kSlab) / (2.42 - kSlab) > kBlindFrom[k];
                const double by = frame ? 0.16 : blind ? 0.34 : l > 118 ? 0.92 : 0.5 + 0.3 * (z - low) / (high - low); // (a blind that is down, curtains before the lamp, the room)
                std::uint8_t* q = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x / 2)) * 3];
                q[0] = static_cast<std::uint8_t>(92 * by), q[1] = static_cast<std::uint8_t>(142 * by), q[2] = static_cast<std::uint8_t>(192 * by);
            }
    return save_dds(p, im);
}

// ---- drawing with it ----
int things_of(Pen& pen) {
    if (pen.things < 0) pen.things = material_index(pen.m, kThingsTexture);
    return pen.things;
}
// a picture on a flat face; both: seen from behind too
void stick(Pen& pen, P3 a, P3 b, P3 c, P3 d, int thing, bool both = false) {
    const Cell& q = kThingAt[thing];
    const double u0 = (q.x + 1.5) / kThingsW, u1 = (q.x + q.w - 1.5) / kThingsW, v0 = (q.y + q.h - 1.5) / kThingsH, v1 = (q.y + 1.5) / kThingsH;
    const int mat = things_of(pen);
    face(pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{u0, v0}, Uv{u1, v0}, Uv{u1, v1}, Uv{u0, v1}}, mat);
    if (both) face(pen, std::vector<P3>{b, a, d, c}, std::vector<Uv>{Uv{u1, v0}, Uv{u0, v0}, Uv{u0, v1}, Uv{u1, v1}}, mat);
}
// a box with pictures: before and behind, at its ends, on it
void crate(Pen& pen, const Side& f, double s0, double s1, double d0, double d1, double z0, double z1, int faces, int front, int ends, int top) {
    if (faces & kFront) stick(pen, at(f, s0, d1, z0), at(f, s1, d1, z0), at(f, s1, d1, z1), at(f, s0, d1, z1), front);
    if (faces & kRight) stick(pen, at(f, s1, d1, z0), at(f, s1, d0, z0), at(f, s1, d0, z1), at(f, s1, d1, z1), ends);
    if (faces & kBack) stick(pen, at(f, s1, d0, z0), at(f, s0, d0, z0), at(f, s0, d0, z1), at(f, s1, d0, z1), front);
    if (faces & kLeft) stick(pen, at(f, s0, d0, z0), at(f, s0, d1, z0), at(f, s0, d1, z1), at(f, s0, d0, z1), ends);
    if (faces & kTop) stick(pen, at(f, s0, d1, z1), at(f, s1, d1, z1), at(f, s1, d0, z1), at(f, s0, d0, z1), top);
    if (faces & kUnder) stick(pen, at(f, s0, d0, z0), at(f, s1, d0, z0), at(f, s1, d1, z0), at(f, s0, d1, z0), top);
}
// a piece of a strip, upright from (s0, d0) to (s1, d1): m0 to m1 metres of it; its storeys begin at z0 and are `each` high, `up` of them
void ribbon(Pen& pen, const Side& f, double s0, double d0, double s1, double d1, int strip, double m0, double m1, double z0, double each, double up, int first) {
    const Column& c = kStripAt[strip];
    const double most = c.w / kPerMetre, in = 0.02;
    const auto u = [&](double m) { return (c.x + (std::clamp)(m, in, most - in) * kPerMetre) / kThingsW; };
    const double lo = 1.0 - first * 0.25 - 0.0008, hi = lo - up * 0.25;
    face(pen, std::vector<P3>{at(f, s0, d0, z0), at(f, s1, d1, z0), at(f, s1, d1, z0 + each * up), at(f, s0, d0, z0 + each * up)}, std::vector<Uv>{Uv{u(m0), lo}, Uv{u(m1), lo}, Uv{u(m1), hi}, Uv{u(m0), hi}}, things_of(pen));
}
// A wall of the building's own colour: of a drawn front its bare strip, else a trim
void own_wall(HouseJob& j, P3 a, P3 b, P3 c, P3 d, int trim) {
    const House& h = j.h;
    if (h.tall >= 0) { // (the bare wall of its own picture)
        const double w = std::hypot(b.x - a.x, b.y - a.y) / kTallBay * 0.25, up = std::fabs(d.z - a.z) / 3.1 * 0.25;
        face(j.pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{0, 1}, Uv{w, 1}, Uv{w, 1 - up}, Uv{0, 1 - up}}, material_index(j.pen.m, blind_texture(static_cast<Tall>(h.tall), h.tall_tint)));
        return;
    }
    if (h.kind == Built::drawn && h.facade >= 0 && h.facade < kFacades) face(j.pen, std::vector<P3>{a, b, c, d}, std::vector<Uv>{Uv{0.012, 0.4}, Uv{0.03, 0.4}, Uv{0.03, 0.12}, Uv{0.012, 0.12}}, h.facade);
    else quad(j.pen, a, b, c, d, trim);
}
void own_box(HouseJob& j, const Side& f, double s0, double s1, double d0, double d1, double z0, double z1, int trim) {
    own_wall(j, at(f, s0, d1, z0), at(f, s1, d1, z0), at(f, s1, d1, z1), at(f, s0, d1, z1), trim), own_wall(j, at(f, s1, d1, z0), at(f, s1, d0, z0), at(f, s1, d0, z1), at(f, s1, d1, z1), trim);
    own_wall(j, at(f, s1, d0, z0), at(f, s0, d0, z0), at(f, s0, d0, z1), at(f, s1, d0, z1), trim), own_wall(j, at(f, s0, d0, z0), at(f, s0, d1, z0), at(f, s0, d1, z1), at(f, s0, d0, z1), trim);
}

// ---- the fronts of tall buildings ----
struct Reach { // how far something may stand out of a wall, and how high the sidewalk before it is over the house's base
    double out = 0, walk = 0;
};
Reach reach_of(const HouseJob& j, const Side& w, double most) { // (never as far as the kerb)
    Reach r{most, -1e9};
    if (!j.a.street) return r;
    for (const double t : {0.02, 0.5, 0.98}) {
        const Around::Street q = j.a.street(spot_of(w, w.len * t, 0));
        if (q.gap < 30) r.out = (std::min)(r.out, q.gap + q.walk - 1.0), r.walk = (std::max)(r.walk, q.z - j.h.base);
    }
    return r;
}
// Balconies over one another, all of a column from a few faces; cooling units beside the windows; lines round the building.
// True: that is all it gets (false: balconies() goes on as for a house).
bool tall_front(HouseJob& j) {
    const House& h = j.h;
    const Habits& like = habits_of(j.l);
    if (j.a.fittings && h.use == 'x') return true; // (a church has neither)
    if (!j.a.fittings || h.floors < 5 || (j.l.mansard > 0.3f && h.floors < 9)) return false;
    if (h.use == 's' || h.kind == Built::shed) return true;
    const double each = storey(h, 2) - storey(h, 1);
    const int last = h.floors - 1;
    if (each < 2.4 || each > 4.5) return true;
    const bool homes = h.use != 'o', cooled = j.l.ac > 0.6f;
    // the walls: those on a street first, then the longest
    std::vector<std::size_t> walls;
    double longest = 0;
    for (std::size_t i = 0; i < h.poly.size(); ++i) longest = (std::max)(longest, looks(h, i) == Wall::party ? 0.0 : j.wall[i].len);
    for (std::size_t i = 0; i < h.poly.size(); ++i)
        if (looks(h, i) != Wall::party && j.wall[i].len > (std::max)(4.5, longest * 0.45) && out_of_sight(h, i) < h.height - 2 * each && !(h.kind == Built::drawn && (h.plain_mask >> (i % 31) & 1))) walls.push_back(i);
    std::stable_sort(walls.begin(), walls.end(), [&](std::size_t a, std::size_t b) {
        const bool fa = looks(h, a) == Wall::front, fb = looks(h, b) == Wall::front;
        return fa != fb ? fa : j.wall[a].len > j.wall[b].len + 0.01;
    });
    if (walls.size() > 4) walls.resize(4);

    const double how = roll(h.seed, 210), kind = roll(h.seed, 211);
    const Balconies set = h.use == 'h' ? (how < 0.7 ? Balconies::along : Balconies::single) : cooled ? (how < 0.08 ? Balconies::along : how < 0.5 ? Balconies::pairs : Balconies::single) : like.walked ? (how < 0.3 ? Balconies::along : how < 0.62 ? Balconies::pairs : Balconies::single) : how < 0.06 ? Balconies::along : how < 0.52 ? Balconies::pairs : Balconies::single;
    const int strip = h.use == 'h' ? (kind < 0.75 ? sGlass : sBars) : cooled ? (kind < 0.5 ? sClosed : kind < 0.75 ? sBars : sPanel) : like.walked ? (kind < 0.38 ? sBars : kind < 0.7 ? sPanel : kind < 0.9 ? sGlass : sClosed) : kind < 0.5 ? sPanel : kind < 0.8 ? sGlass : kind < 0.93 ? sBars : sClosed;
    const bool photo = h.kind != Built::drawn; // (its picture may have balconies of its own)
    const bool has = homes && roll(h.seed, 212) < (h.use == 'h' ? 0.8 : (0.4 + 0.6 * static_cast<double>(j.l.balcony)) * (h.use == 'a' ? 1.0 : 0.8)) * (photo ? 0.75 : 1.0);
    const auto lowest = [&](const Side&, std::size_t i, double walk, double foot) { // the first storey over the heads on the sidewalk, and over a neighbour's roof
        int k = 1;
        while (k < last && (storey(h, k) - foot - (std::max)(walk, 0.0) < 2.7 || storey(h, k) - foot < out_of_sight(h, i) + 0.3)) ++k;
        return k;
    };
    struct Row {
        std::size_t wall;
        BalconyRow at;
        double out;
        int from;
    };
    std::vector<Row> rows;
    std::vector<std::vector<char>> taken_bay(h.poly.size());
    for (const std::size_t i : walls) taken_bay[i].assign(static_cast<std::size_t>(bays_of(j.wall[i].len)), 0);
    if (has)
        for (const std::size_t i : walls) {
            const Side& w = j.wall[i];
            const Reach r = reach_of(j, w, 1.15 + 0.35 * roll(h.seed, 213));
            if (r.out < 0.6) continue;
            const int from = lowest(w, i, r.walk, kSlab);
            if (from >= last || h.height - storey(h, last) < 2.0) continue;
            for (const BalconyRow& b : balcony_rows(w.len, set, h.seed)) {
                bool free = true;
                for (const double t : {0.0, 0.5, 1.0}) free &= !(j.a.taken && j.a.taken(spot_of(w, b.s0 + (b.s1 - b.s0) * t, r.out + 0.5)));
                if (free) rows.push_back({i, b, r.out, from});
            }
        }
    const auto cost = [&](const Row& r, bool floors) {
        if (strip == sClosed) return 2 * r.at.bays + 8;
        const int n = last - r.from + 1;
        return 4 * r.at.bays + (photo ? 6 : 4) + n * (floors ? 4 : 2) + (r.at.bays > 1 ? 4 * (r.at.bays / 2) : 0);
    };
    const auto all = [&](bool floors) {
        int n = 0;
        for (const Row& r : rows) n += cost(r, floors);
        return n;
    };
    // (what does not fit: first the shorter walls, then the floors, which only a bird sees; then the wall behind)
    const int may = j.most - j.pen.n - (homes ? static_cast<int>(60 * j.l.ac) : 0);
    while (!rows.empty() && all(false) > may || (all(true) > may && std::count_if(walls.begin(), walls.end(), [&](std::size_t i) { return std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return r.wall == i; }); }) > 2)) {
        const std::size_t i = rows.back().wall;
        std::vector<std::size_t> of;
        for (std::size_t k = 0; k < rows.size(); ++k)
            if (rows[k].wall == i) of.push_back(k);
        if (i != rows.front().wall || of.size() < 2) rows.resize(of.front()); // (all of the last wall)
        else { // every other one of the only wall
            std::vector<Row> some;
            for (std::size_t k = 0; k < rows.size(); k += 2) some.push_back(rows[k]);
            rows = std::move(some);
        }
    }
    const bool floors = all(true) <= may;
    unsigned nth = 0;
    for (const Row& r : rows) {
        const Side& w = j.wall[r.wall];
        const double z0 = storey(h, r.from) - kSlab, wide = (r.at.s1 - r.at.s0) / r.at.bays, whole = kStripAt[strip].w / kPerMetre;
        const unsigned salt = 1000u + 40u * nth++;
        const auto first = [&](int b) { return static_cast<int>(roll(h.seed, salt + static_cast<unsigned>(b)) * 4); }; // (which of the picture's storeys: no two bays alike)
        const int n = last - r.from + 1;
        const bool closed = strip == sClosed;
        const double up = closed ? n - 0.03 : n - 1 + 0.49; // (its plants over the topmost rail)
        const double w0 = w.len / bays_of(w.len);
        for (int b = 0; b < bays_of(w.len); ++b)
            if (const double m = w0 * (b + 0.5); m > r.at.s0 && m < r.at.s1) taken_bay[r.wall][static_cast<std::size_t>(b)] = 1;
        for (int b = 0; b < r.at.bays; ++b) {
            const double a = r.at.s0 + wide * b;
            ribbon(j.pen, w, a, r.out, a + wide, r.out, strip, 0, whole, z0, each, up, first(b));
            if (closed) continue;
            const double c = a + wide * 0.5, half = (std::min)(1.25, wide * 0.42), m = kStripAt[sDoors].w / kPerMetre * 0.5;
            ribbon(j.pen, w, c - half, 0.055, c + half, 0.055, sDoors, m - half, m + half, z0, each, n - 1 + 0.82, first(b + 20));
        }
        if (photo && !closed) { // (whatever the photograph has there is behind it: another balcony, half a window)
            const double zt = (std::min)(z0 + each * n, h.height + kParapet - 0.05);
            stick(j.pen, at(w, r.at.s0, 0.03, z0), at(w, r.at.s1, 0.03, z0), at(w, r.at.s1, 0.03, zt), at(w, r.at.s0, 0.03, zt), roll(h.seed, 215) < 0.6 ? gWhite : gStone);
        }
        ribbon(j.pen, w, r.at.s0, 0, r.at.s0, r.out, strip, r.out, 0, z0, each, up, first(0));
        ribbon(j.pen, w, r.at.s1, r.out, r.at.s1, 0, strip, whole, whole - r.out, z0, each, up, first(r.at.bays - 1));
        if (closed) {
            block(j.pen, w, r.at.s0, r.at.s1, 0, r.out, z0, z0 + each * up, kUnder | kTop, tCement);
            continue;
        }
        for (int k = 0; k < n; ++k) block(j.pen, w, r.at.s0, r.at.s1, 0, r.out, z0 + each * k, z0 + each * k + kSlab, floors ? kUnder | kTop : kUnder, tRender);
        for (int b = 2; b <= r.at.bays - (r.at.bays == 2 ? -1 : 1); b += 2) { // the wall between two flats
            const double s = r.at.bays == 2 ? r.at.s0 + wide : r.at.s0 + wide * b, zt = z0 + each * (n - 1 + 0.4);
            stick(j.pen, at(w, s - 0.05, 0, z0), at(w, s - 0.05, r.out - 0.02, z0), at(w, s - 0.05, r.out - 0.02, zt), at(w, s - 0.05, 0, zt), gStone);
            stick(j.pen, at(w, s + 0.05, r.out - 0.02, z0), at(w, s + 0.05, 0, z0), at(w, s + 0.05, 0, zt), at(w, s + 0.05, r.out - 0.02, zt), gStone);
            if (r.at.bays == 2) break;
        }
    }

    // lines round it: over the ground floor, under the last one; where houses are cooled each few storeys
    if (!photo && roll(h.seed, 214) < 0.75) { // (a photograph has its own)
        std::vector<char> on(h.poly.size(), 0);
        for (std::size_t i = 0; i < h.poly.size(); ++i) on[i] = looks(h, i) != Wall::party && j.wall[i].len > 0.6 && out_of_sight(h, i) < 1;
        const int n = static_cast<int>(std::count(on.begin(), on.end(), 1)), step = cooled && h.floors > 9 ? (std::max)(4, h.floors / 4) : 0;
        std::vector<int> at_{1};
        if (h.floors > 6) at_.push_back(last);
        for (int k = 1 + step; step && k < last - 2; k += step) at_.push_back(k);
        if (n <= 8)
            for (const int k : at_) {
                if (!room(j, n * 8 + (k == 1 ? 0 : 40))) break;
                const double z = storey(h, k);
                for (std::size_t i = 0; i < h.poly.size(); ++i)
                    if (on[i]) moulding(j.pen, j.wall[i], ends_of(h, on, i), z - 0.2, z + 0.04, k == 1 ? 0.16 : 0.1, 0.02, tMould);
            }
    }

    // cooling units, one over the other between the balconies
    const double ac = static_cast<double>(j.l.ac) * (homes ? 1.0 : 0.3);
    if (ac < 0.02) return true;
    const bool full = ac > 0.55;
    for (const std::size_t i : walls) {
        const Side& w = j.wall[i];
        const Reach r = reach_of(j, w, 0.42);
        const int bays = bays_of(w.len), from = lowest(w, i, r.walk, -0.3), n = last - from + 1;
        if (r.out < 0.3 || n < 2) continue;
        const double wide = w.len / bays;
        for (int b = 0; b < bays; ++b) {
            const unsigned salt = 230u + static_cast<unsigned>(b) + 40u * static_cast<unsigned>(i % 8);
            if (taken_bay[i][static_cast<std::size_t>(b)] || roll(h.seed, salt) >= (full ? ac : (std::min)(1.0, ac * 1.8))) continue;
            const int first = static_cast<int>(roll(h.seed, salt + 400) * 4), under = (std::min)(n, 4);
            if (!room(j, 6 + 2 * under)) return true;
            const double s0 = wide * b + (roll(h.seed, salt + 800) < 0.5 ? 0.12 : wide - 1.06), s1 = s0 + 0.94, z0 = storey(h, from), up = n - 0.4;
            if (s0 < 0.05 || s1 > w.len - 0.05 || (j.a.taken && j.a.taken(spot_of(w, s0 + 0.5, 0.7)))) continue;
            ribbon(j.pen, w, s0, r.out, s1, r.out, full ? sFull : sHalf, 0, 0.94, z0, each, up, first);
            ribbon(j.pen, w, s0, 0.02, s0, r.out, full ? sFullSide : sHalfSide, 0, 0.47, z0, each, up, first);
            ribbon(j.pen, w, s1, r.out, s1, 0.02, full ? sFullSide : sHalfSide, 0, 0.47, z0, each, up, first);
            for (int k = 0; k < under; ++k)
                if (has_unit(full, first + k)) crate(j.pen, w, s0 + 0.03, s1 - 0.03, 0.02, r.out - 0.02, z0 + each * (k + 0.34 / 3), 0, kUnder, gGrey, gGrey, gGrey);
        }
    }
    return true;
}
// A house's own unit or two, upstairs beside a window
void units(HouseJob& j) {
    const House& h = j.h;
    if (!j.a.fittings || h.floors < 2 || h.floors > 4 || h.kind == Built::shed || h.use == 'x' || j.l.mansard > 0.3f) return;
    int done = 0;
    for (std::size_t c = 0; c < h.poly.size() && done < 2; ++c) {
        const std::size_t i = (main_wall(h) + c) % h.poly.size();
        const Side& w = j.wall[i];
        if (looks(h, i) == Wall::party || w.len < 4 || out_of_sight(h, i) > 0.5 || roll(h.seed, 260 + static_cast<unsigned>(c % 8)) >= static_cast<double>(j.l.ac) * 0.8 || !room(j, 10)) continue;
        const Reach r = reach_of(j, w, 0.36);
        const int k = h.floors > 2 && roll(h.seed, 268) < 0.5 ? 2 : 1;
        const double z = storey(h, k) + 0.22, s = roll(h.seed, 270 + static_cast<unsigned>(c % 8)) < 0.5 ? 0.3 : w.len - 1.15;
        if (r.out < 0.3 || z - (std::max)(r.walk, 0.0) < 2.6 || z + 0.7 > h.height || (j.a.taken && j.a.taken(spot_of(w, s + 0.4, 0.6)))) continue;
        crate(j.pen, w, s, s + 0.85, 0.05, r.out, z, z + 0.58, kAll - kBack, gSplit, gSplitSide, gGrey);
        ++done;
    }
}

// ---- roofs ----
// the outline drawn in by d
std::vector<V2d> inset(const std::vector<V2d>& p, double d) {
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = right_of(norm(p[i] - p[(i + p.size() - 1) % p.size()])), b = right_of(norm(p[(i + 1) % p.size()] - p[i])), both = a + b;
        o.push_back(p[i] - both * (d / (std::max)(0.35, 1 + dot(a, b))));
    }
    return o;
}
// A flat roof ends in a low wall with a coping (a photographed front goes up to it already: only its top is missing). How high it is.
double parapet(HouseJob& j) {
    const House& h = j.h;
    const bool drawn = h.kind == Built::drawn;
    const double area = area_of(h.poly), high = !drawn ? kParapet : habits_of(j.l).walked && h.use != 's' && (h.floors > 1 || area > 90) ? 0.95 : 0.5;
    if (h.poly.size() > 48 || area < kLeastRoof * 0.5) return 0;
    const std::vector<V2d> in = inset(h.poly, 0.24);
    std::vector<V2d> out = inset(h.poly, -0.05);
    for (std::size_t i = 0; i < out.size(); ++i) // (not over the neighbour's own)
        if (looks(h, i) == Wall::party || looks(h, (i + out.size() - 1) % out.size()) == Wall::party) out[i] = h.poly[i];
    const double z0 = h.base + h.height, z1 = z0 + high;
    const auto p3 = [](V2d q, double z) { return P3{q.x, q.y, z}; };
    const int cap = j.l.pitched > 0.6f ? tZinc : tCement;
    for (std::size_t i = 0; i < h.poly.size(); ++i) {
        const std::size_t k = (i + 1) % h.poly.size();
        if (out_of_sight(h, i) > h.height) continue;
        const auto run = [&](V2d q) { return j.pen.shift + dot(q - h.poly[i], j.wall[i].u) / kWide; };
        const double v0 = row_of(cap, 0.5), v1 = row_of(cap, 0.79);
        face(j.pen, std::vector<P3>{p3(out[i], z1), p3(out[k], z1), p3(in[k], z1), p3(in[i], z1)}, std::vector<Uv>{Uv{run(out[i]), v0}, Uv{run(out[k]), v0}, Uv{run(in[k]), v1}, Uv{run(in[i]), v1}}, j.pen.trim);
        if (!drawn) continue;
        own_wall(j, p3(h.poly[i], z0), p3(h.poly[k], z0), p3(h.poly[k], z1), p3(h.poly[i], z1), tRender);
        own_wall(j, p3(in[k], z0), p3(in[i], z0), p3(in[i], z1), p3(in[k], z1), tRender);
    }
    return high;
}
void draw_thing(HouseJob& j, const RoofThing& t, int trim) {
    Pen& pen = j.pen;
    Side f;
    f.a = t.c, f.u = t.u, f.n = right_of(t.u), f.z = j.h.base + j.h.height;
    const double w = t.w * 0.5, d = t.d * 0.5, z = t.z, top = t.z + t.h;
    const auto upright = [&](V2d along, double half, double z0, double z1, int thing) { // from both sides
        const V2d a = t.c - along * half, b = t.c + along * half;
        stick(pen, P3{a.x, a.y, f.z + z0}, P3{b.x, b.y, f.z + z0}, P3{b.x, b.y, f.z + z1}, P3{a.x, a.y, f.z + z1}, thing, true);
    };
    switch (t.kind) {
    case RoofThing::hut: {
        own_box(j, f, -w, w, -d, d, z, top, trim);
        block(pen, f, -w - 0.16, w + 0.16, -d - 0.16, d + 0.16, top, top + 0.14, kAll - kUnder, tCement);
        const double s = -w * 0.45, g = w * 0.5;
        stick(pen, at(f, s - 0.48, d + 0.02, z), at(f, s + 0.48, d + 0.02, z), at(f, s + 0.48, d + 0.02, z + 2.08), at(f, s - 0.48, d + 0.02, z + 2.08), gHutDoor);
        stick(pen, at(f, g - 0.4, d + 0.02, top - 0.95), at(f, g + 0.4, d + 0.02, top - 0.95), at(f, g + 0.4, d + 0.02, top - 0.3), at(f, g - 0.4, d + 0.02, top - 0.3), gGrille);
        return;
    }
    case RoofThing::drum: {
        const int pick_ = t.look & 3, of = habits_of(j.l).laundry > 0.4f ? (pick_ ? 0 : 3) : pick_ == 0 && j.l.id.rfind("ba", 0) == 0 ? 1 : pick_; // (black ones in the hot countries)
        if (t.look & 4) block(pen, f, -w * 0.85, w * 0.85, -w * 0.85, w * 0.85, 0, z, kFront | kBack | kLeft | kRight, tCement);
        std::vector<P3> lid;
        std::vector<Uv> uv;
        const Cell &side = kThingAt[gDrumBlack + of], &over_ = kThingAt[gLidBlack + of];
        for (int i = 0; i < 8; ++i) {
            const double a = i * 0.7853981633974483, b = (i + 1) * 0.7853981633974483;
            const V2d p{std::cos(a), std::sin(a)}, q{std::cos(b), std::sin(b)};
            const double u0 = (side.x + 1.5 + (side.w - 3) * (i % 4) * 0.25) / kThingsW, u1 = u0 + (side.w - 3) * 0.25 / kThingsW, v0 = (side.y + side.h - 1.5) / kThingsH, v1 = (side.y + 1.5) / kThingsH;
            const V2d A = t.c + p * w, B = t.c + q * w;
            face(pen, std::vector<P3>{P3{A.x, A.y, f.z + z}, P3{B.x, B.y, f.z + z}, P3{B.x, B.y, f.z + top}, P3{A.x, A.y, f.z + top}}, std::vector<Uv>{Uv{u0, v0}, Uv{u1, v0}, Uv{u1, v1}, Uv{u0, v1}}, things_of(pen));
            o3d::Vertex* v = &pen.m.vertices[pen.m.vertices.size() - 4]; // (round to the eye)
            for (int n = 0; n < 4; ++n) v[n].normal[0] = static_cast<float>(n == 0 || n == 3 ? p.x : q.x), v[n].normal[1] = static_cast<float>(n == 0 || n == 3 ? p.y : q.y);
            lid.push_back(P3{A.x, A.y, f.z + top});
            uv.push_back(Uv{(over_.x + over_.w * (0.5 + p.x * 0.47)) / kThingsW, (over_.y + over_.h * (0.5 - p.y * 0.47)) / kThingsH});
        }
        face(pen, lid, uv, things_of(pen));
        return;
    }
    case RoofThing::cube:
        if (t.look & 4) block(pen, f, -w * 0.8, w * 0.8, -d * 0.8, d * 0.8, 0, z, kFront | kBack | kLeft | kRight, tCement);
        own_box(j, f, -w, w, -d, d, z, top, trim);
        stick(pen, at(f, -w, d, top), at(f, w, d, top), at(f, w, -d, top), at(f, -w, -d, top), gGrey);
        return;
    case RoofThing::plant: return crate(pen, f, -w, w, -d, d, z, top, kAll - kUnder, gPlant, gPlant, gFans);
    case RoofThing::split: return crate(pen, f, -w, w, -d, d, z, top, kAll - kUnder, gSplit, gSplitSide, gGrey);
    case RoofThing::stack:
        own_box(j, f, -w, w, -d, d, z, top - 0.12, trim);
        return stick(pen, at(f, -w, d, top - 0.12), at(f, w, d, top - 0.12), at(f, w, -d, top - 0.12), at(f, -w, -d, top - 0.12), gDark);
    case RoofThing::vent: return crate(pen, f, -w, w, -d, d, z, top, kAll - kUnder, gGrille, gGrille, gSteel);
    case RoofThing::dome: return crate(pen, f, -w, w, -d, d, z, top, kAll - kUnder, gWhite, gWhite, gDome);
    case RoofThing::duct: { // (its joints across it)
        const Cell& q = kThingAt[gDuct];
        const double u0 = (q.x + 1.5) / kThingsW, u1 = (q.x + q.w - 1.5) / kThingsW, v0 = (q.y + 1.5) / kThingsH, v1 = (q.y + q.h - 1.5) / kThingsH;
        const std::vector<Uv> uv{Uv{u0, v0}, Uv{u0, v1}, Uv{u1, v1}, Uv{u1, v0}};
        face(pen, std::vector<P3>{at(f, -w, d, z), at(f, w, d, z), at(f, w, d, top), at(f, -w, d, top)}, uv, things_of(pen));
        face(pen, std::vector<P3>{at(f, w, -d, z), at(f, -w, -d, z), at(f, -w, -d, top), at(f, w, -d, top)}, uv, things_of(pen));
        face(pen, std::vector<P3>{at(f, -w, d, top), at(f, w, d, top), at(f, w, -d, top), at(f, -w, -d, top)}, uv, things_of(pen));
        return crate(pen, f, -w, w, -d, d, z, top, kLeft | kRight, gSteel, gSteel, gSteel);
    }
    case RoofThing::solar: {
        const P3 a = at(f, -w, d, z), b = at(f, w, d, z), c = at(f, w, -d, top), e = at(f, -w, -d, top);
        stick(pen, a, b, c, e, gSolar), stick(pen, b, a, e, c, gDark);
        return;
    }
    case RoofThing::strip: {
        const P3 r0 = at(f, -w, 0, top), r1 = at(f, w, 0, top);
        stick(pen, at(f, -w, d, z), at(f, w, d, z), r1, r0, gPanes), stick(pen, at(f, w, -d, z), at(f, -w, -d, z), r0, r1, gPanes);
        const Cell& q = kThingAt[gWhite];
        const Uv x{(q.x + 20.0) / kThingsW, (q.y + 40.0) / kThingsH}, y{(q.x + 44.0) / kThingsW, x.v}, m{(q.x + 32.0) / kThingsW, (q.y + 20.0) / kThingsH};
        face(pen, std::vector<P3>{at(f, w, d, z), at(f, w, -d, z), r1}, std::vector<Uv>{x, y, m}, things_of(pen));
        face(pen, std::vector<P3>{at(f, -w, -d, z), at(f, -w, d, z), r0}, std::vector<Uv>{x, y, m}, things_of(pen));
        return;
    }
    case RoofThing::lattice: upright(t.u, 0.3, z, top, gLattice), upright(f.n, 0.3, z, top, gLattice); return;
    case RoofThing::cell: upright(norm(t.u + f.n), 0.65, z, top, gCell), upright(norm(t.u - f.n), 0.65, z, top, gCell); return;
    case RoofThing::bush: upright(norm(t.u + f.n * 0.4), w, z, top, t.look ? gBush2 : gBush), upright(norm(f.n - t.u * 0.4), w, z, top, t.look ? gBush2 : gBush); return;
    case RoofThing::aerial: upright(t.u, 1.0, z, top, gAerial); return;
    case RoofThing::laundry: upright(t.u, w, z, top, gLaundry); return;
    case RoofThing::dish: { // looking up over the roofs
        const double k = 0.42, r = w;
        const P3 a = at(f, -r, r * k, z + 0.2), b = at(f, r, r * k, z + 0.2), c = at(f, r, -r * k, z + 0.2 + 2 * r * 0.9), e = at(f, -r, -r * k, z + 0.2 + 2 * r * 0.9);
        stick(pen, a, b, c, e, gDish), stick(pen, b, a, e, c, gDishBack);
        return;
    }
    case RoofThing::lawn: {
        const int n = (triangles_of(t)) / 2;
        for (int i = 0; i < n; ++i) quad(pen, at(f, -w, d - t.d * i / n, z + 0.06), at(f, w, d - t.d * i / n, z + 0.06), at(f, w, d - t.d * (i + 1) / n, z + 0.06), at(f, -w, d - t.d * (i + 1) / n, z + 0.06), tLawn);
        return;
    }
    case RoofThing::hedge: return block(pen, f, -w, w, -d, d, z, top, kAll - kUnder, tHedge);
    case RoofThing::pergola: {
        const P3 a = at(f, -w, d, top), b = at(f, w, d, top), c = at(f, w, -d, top), e = at(f, -w, -d, top);
        stick(pen, a, b, c, e, gPergola, true);
        stick(pen, at(f, -w, d, z), at(f, w, d, z), b, a, gPosts, true), stick(pen, at(f, w, -d, z), at(f, -w, -d, z), e, c, gPosts, true);
        return;
    }
    }
}
void rooftop(HouseJob& j) {
    const House& h = j.h;
    RoofAsk q;
    q.ring = h.poly, q.floors = h.floors, q.use = h.use, q.seed = h.seed, q.ac = j.l.ac, q.tank = j.l.tank, q.habits = habits_of(j.l), q.lat = j.a.lat, q.green = j.a.green;
    if (h.kind == Built::shed && !q.use) q.use = 's';
    V2d tank{};
    const bool stands = roof_tank(h, tank); // (fronts.cpp has put one there)
    if (stands) q.tank = 0;
    if (stands || j.a.roof_taken) q.taken = [&](V2d p) { return (stands && len(p - tank) < 1.3) || (j.a.roof_taken && j.a.roof_taken(p)); };
    double gap = j.a.street ? 1e9 : 0.0;
    for (const Side& w : j.wall)
        if (j.a.street) gap = (std::min)(gap, j.a.street(spot_of(w, w.len * 0.5, 0)).gap);
    q.most = roof_budget(area_of(h.poly), h.floors, gap);
    if (q.most <= 0) return;
    const int trim = j.stone == tBrick || j.stone == tStock ? j.stone : roll(h.seed, 280) < 0.7 ? tRender : tCement;
    for (const RoofThing& t : plan_rooftop(q)) draw_thing(j, t, trim);
}
// A dome on a flat roof, where the map says so
void dome(HouseJob& j) {
    const House& h = j.h;
    V2d c{};
    for (const V2d p : h.poly) c = c + p * (1.0 / static_cast<double>(h.poly.size()));
    double r = 1e9;
    for (std::size_t i = 0; i < h.poly.size(); ++i) r = (std::min)(r, seg_dist(c, h.poly[i], h.poly[(i + 1) % h.poly.size()]));
    if (r < 1.2 || !inside(h.poly, c)) return;
    r = (std::min)(r * 0.86, 24.0);
    const double high = h.told.height > 0 ? static_cast<double>(h.told.height) : r * 0.95, z = h.base + h.height;
    constexpr int kRound = 12, kUp = 4;
    const double shade = tone_of(h.roof) == 2 ? 3 : 0; // (which end of the zinc)
    for (int k = 0; k < kUp; ++k)
        for (int i = 0; i < kRound; ++i) {
            const auto p = [&](int a, int b) {
                const double x = a * 6.283185307179586 / kRound, y = b * 1.5707963267948966 / kUp;
                return P3{c.x + std::cos(x) * std::cos(y) * r, c.y + std::sin(x) * std::cos(y) * r, z + std::sin(y) * high};
            };
            std::vector<P3> v{p(i, k), p(i + 1, k), p(i + 1, k + 1)};
            if (k + 1 < kUp) v.push_back(p(i, k + 1));
            std::vector<Uv> uv;
            for (std::size_t n = 0; n < v.size(); ++n) uv.push_back(Uv{j.pen.shift + (n == 1 || n == 2 ? 0.0625 : 0.0), row_of(tZinc, (std::min)(3.9, shade + (n >= 2 ? 0.8 : 0.1)))});
            face(j.pen, v, uv, j.pen.trim);
            o3d::Vertex* o = &j.pen.m.vertices[j.pen.m.vertices.size() - v.size()];
            for (std::size_t n = 0; n < v.size(); ++n) {
                const double x = (v[n].x - c.x) / (r * r), y = (v[n].y - c.y) / (r * r), u = (v[n].z - z) / (high * high), l = std::sqrt(x * x + y * y + u * u);
                o[n].normal[0] = static_cast<float>(x / l), o[n].normal[1] = static_cast<float>(y / l), o[n].normal[2] = static_cast<float>(u / l);
            }
        }
}
// Panels, windows, a dish and an aerial on a roof with a slope
void on_slopes(HouseJob& j, const std::vector<Plane>& f) {
    const House& h = j.h;
    const Habits& like = habits_of(j.l);
    if (f.empty() || h.use == 'x' || h.floors > 6 || j.s.roof == HouseShape::mansard) return;
    const bool little = j.s.roof == HouseShape::sheet;
    // a flat picture w metres wide and `up` metres up the slope, its foot `in` metres back from the wall; not over an edge of the roof
    const auto lies = [&](const Side& w, double s, double wide, double in, double deep) {
        for (const double x : {s - wide * 0.5 - 0.25, s + wide * 0.5 + 0.25}) {
            const double a = top_over(f, spot_of(w, x, -in + 0.2)), b = top_over(f, spot_of(w, x, -in - deep - 0.2)), k = slope_in(f, w);
            if (!inside(h.poly, spot_of(w, x, -in)) || !inside(h.poly, spot_of(w, x, -in - deep)) || std::fabs(b - a - k * (deep + 0.4)) > 0.02 || std::fabs(a - k * (in - 0.2)) > 0.02) return false;
        }
        return true;
    };
    const auto lay = [&](const Side& w, double s, double wide, double in, double deep, double lift, int thing) {
        const double k = slope_in(f, w), a = h.height + k * in + lift, b = h.height + k * (in + deep) + lift;
        stick(j.pen, at(w, s - wide * 0.5, -in, a), at(w, s + wide * 0.5, -in, a), at(w, s + wide * 0.5, -in - deep, b), at(w, s - wide * 0.5, -in - deep, b), thing);
    };
    const bool dormered = roll(h.seed, 51) < 0.2; // (dormers() has the street's slope then)
    const V2d sun{0, j.a.lat >= 0 ? -1.0 : 1.0};
    std::size_t lit_ = h.poly.size();
    if (roll(h.seed, 281) < static_cast<double>(like.solar)) {
        double best = 0.35;
        for (std::size_t i = 0; i < h.poly.size(); ++i)
            if (const double k = slope_in(f, j.wall[i]), v = dot(j.wall[i].n, sun); k > 0.1 && k < 1.7 && j.wall[i].len > 5 && v > best && !(dormered && shown(j, i))) best = v, lit_ = i;
        if (lit_ < h.poly.size()) {
            const Side& w = j.wall[lit_];
            const double k = slope_in(f, w), flat_ = 1 / std::sqrt(1 + k * k), deep = 1.65 * flat_;
            const int across = (std::min)(3, static_cast<int>((w.len - 1.4) / 4.25)), up = 1 + (roll(h.seed, 282) < 0.6);
            for (int r = 0; r < up; ++r)
                for (int c = 0; c < across; ++c)
                    if (const double s = w.len * 0.5 + (c - (across - 1) * 0.5) * 4.25, in = 0.75 + r * (deep + 0.02); lies(w, s, 4.2, in, deep) && room(j, 2)) lay(w, s, 4.2, in, deep, 0.09, gSolar);
        }
    }
    for (std::size_t i = 0; i < h.poly.size() && !little; ++i) {
        const Side& w = j.wall[i];
        const double k = slope_in(f, w);
        if (looks(h, i) == Wall::party || w.len < 4 || k < 0.35 || k > 1.6 || i == lit_ || (dormered && shown(j, i)) || roll(h.seed, 283 + static_cast<unsigned>(i % 6)) >= static_cast<double>(like.window)) continue;
        const int n = 1 + static_cast<int>(roll(h.seed, 290) * (std::min)(3.0, w.len / 3.2));
        const double deep = 1.18 / std::sqrt(1 + k * k), in = (std::max)(1.0, 1.35 / k);
        for (int c = 0; c < n; ++c)
            if (const double s = w.len * (c + 0.5) / n; lies(w, s, 0.78, in, deep) && room(j, 2)) lay(w, s, 0.78, in, deep, 0.05, gWindow);
    }
    if (roll(h.seed, 291) < static_cast<double>(like.aerial) && room(j, 4)) { // at the ridge, near one end
        V2d c{};
        double best = 0.6;
        const Extent e = extent_of(h);
        for (int a = 1; a < 10; ++a)
            for (int b = 1; b < 10; ++b)
                if (const V2d p = spot_of(e.f, e.s0 + (e.s1 - e.s0) * a / 10, -(e.t0 + (e.t1 - e.t0) * b / 10)); inside(h.poly, p))
                    if (const double z = top_over(f, p) - 0.004 * a; z > best) best = z, c = p;
        if (best > 0.6) {
            const double turn = roll(h.seed, 292) * 3.14, z = h.base + h.height + top_over(f, c) - 0.9;
            const V2d u{std::cos(turn), std::sin(turn)};
            const P3 a{c.x - u.x * 0.75, c.y - u.y * 0.75, z}, b{c.x + u.x * 0.75, c.y + u.y * 0.75, z};
            stick(j.pen, a, b, P3{b.x, b.y, z + 3.1}, P3{a.x, a.y, z + 3.1}, gAerial, true);
        }
    }
    if (roll(h.seed, 293) < static_cast<double>(like.dish) * 0.8 && room(j, 4)) // on the wall under the eaves that sees the satellites
        for (std::size_t i = 0; i < h.poly.size(); ++i) {
            const Side& w = j.wall[i];
            if (looks(h, i) == Wall::party || w.len < 3 || out_of_sight(h, i) > 0.5 || dot(w.n, sun) < 0.2 || reach_of(j, w, 0.6).out < 0.6 || h.height < 3.4) continue;
            const double s = w.len * (roll(h.seed, 294) < 0.5 ? 0.12 : 0.88), z = h.height - 1.25, r = 0.36;
            if (j.a.taken && j.a.taken(spot_of(w, s, 0.8))) continue;
            const P3 a = at(w, s - r, 0.55, z), b = at(w, s + r, 0.55, z), c = at(w, s + r, 0.24, z + 0.7), e = at(w, s - r, 0.24, z + 0.7);
            stick(j.pen, a, b, c, e, gDish), stick(j.pen, b, a, e, c, gDishBack);
            break;
        }
}
