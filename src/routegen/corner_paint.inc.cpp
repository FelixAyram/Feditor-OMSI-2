// Part of corner_shapes.cpp: the one picture all of the corners' things are cut from (f4_cosas_<country>.dds), drawn here by day and
// by night. No file of anybody else, no make nor brand on any of it.

constexpr int kSheet = 2048, kPad = 6;

enum Pic : int {
    // plain ones, some 0.4 m of a material
    pSteel, pDark, pBlack, pWhite, pConcrete, pGranite, pWood, pSoil, pRubber, pGlass, pRed, pYellow, pBlue, pGreen, pOrange, pLamp, pLeaves, pTimber, pTape,
    pBox, pCab, pKioskPaint, pColumnPaint, pPhonePaint, pHydrant, pPost, pPitEdge, pRailPaint, pPot, pParcelPaint,
    // the things' own
    pPillar, pUsFront, pBoxFront, pSquareFront, pPhoneRed, pPhoneSet, pBooth, pCabFront, pCabSmall, pCabTag, pCabSide, pMeterBox, pLampBox,
    pPoster0, pPoster1, pPoster2, pPoster3, pPoster4, pPoster5, pColumn, pBillboard0, pBillboard1,
    pVend0, pVend1, pVend2, pVendSide, pKioskFront, pKioskSide, pKioskBack, pKioskSign, pMagazines, pClock, pTaxi, pPay, pMeterHead,
    pBike, pBikeShared, pScoot0, pScoot1, pScoot2, pScootFront, pRail, pGrate, pPitSoil, pPitPlants, pCoverRound, pCoverTelecom, pCoverWater, pCoverGas, pDrain, pLid, pLidPair, pLidCap,
    pPatch, pTrench, pFruit, pSnacks, pCrate, pTarp, pBush, pHedge, pFlowers, pNews0, pNews1, pNews2, pCharger, pParcel, pStripe, kPics
};
struct Size {
    float w, h; // metres
    short ppm;
    bool thin;  // cut out by its alpha, in thin bars: as thick to the eye from afar
};
Size size_of(int p) {
    if (p < pPillar) return {0.4f, 0.4f, 160, false};
    switch (p) {
    case pPillar: return {1.4f, 1.2f, 190, false};
    case pUsFront: return {0.52f, 0.95f, 200, false};
    case pBoxFront: return {0.42f, 0.62f, 230, false};
    case pSquareFront: return {0.46f, 0.76f, 230, false};
    case pPhoneRed: return {0.9f, 2.4f, 130, false};
    case pPhoneSet: return {0.64f, 0.9f, 180, false};
    case pBooth: return {0.9f, 2.2f, 120, false};
    case pCabFront:
    case pCabTag: return {1.24f, 1.14f, 200, false};
    case pCabSmall: return {0.8f, 1.05f, 200, false};
    case pCabSide: return {0.36f, 1.14f, 150, false};
    case pMeterBox: return {0.5f, 1.0f, 180, false};
    case pLampBox: return {0.24f, 0.44f, 200, false};
    case pPoster0:
    case pPoster1:
    case pPoster2:
    case pPoster3:
    case pPoster4:
    case pPoster5: return {1.2f, 1.75f, 150, false};
    case pColumn: return {3.9f, 2.5f, 130, false};
    case pBillboard0:
    case pBillboard1: return {4.0f, 3.0f, 80, false};
    case pVend0:
    case pVend1:
    case pVend2: return {0.98f, 1.83f, 150, false};
    case pVendSide: return {0.7f, 1.83f, 60, false};
    case pKioskFront: return {2.9f, 2.2f, 140, false};
    case pKioskSide: return {1.4f, 2.2f, 130, false};
    case pKioskBack: return {2.9f, 2.2f, 130, false};
    case pKioskSign: return {3.0f, 0.32f, 140, false};
    case pMagazines: return {2.4f, 0.6f, 140, false};
    case pClock: return {0.72f, 0.72f, 200, true};
    case pTaxi: return {0.62f, 0.42f, 200, false};
    case pPay: return {0.34f, 1.5f, 170, false};
    case pMeterHead: return {0.18f, 0.32f, 300, false};
    case pBike:
    case pBikeShared: return {1.8f, 1.1f, 210, true};
    case pScoot0:
    case pScoot1:
    case pScoot2: return {1.8f, 1.2f, 180, false};
    case pScootFront: return {0.72f, 1.2f, 160, false};
    case pRail: return {3.0f, 1.0f, 128, true};
    case pGrate: return {1.2f, 1.2f, 150, false};
    case pPitSoil: return {1.0f, 1.0f, 130, false};
    case pPitPlants: return {1.0f, 1.0f, 130, false};
    case pCoverRound: return {0.62f, 0.62f, 200, false};
    case pCoverTelecom: return {0.9f, 0.6f, 190, false};
    case pCoverWater: return {0.32f, 0.42f, 230, false};
    case pCoverGas: return {0.2f, 0.2f, 260, false};
    case pDrain: return {0.7f, 0.42f, 200, false};
    case pLid: return {0.66f, 0.66f, 200, false};
    case pLidPair: return {1.24f, 0.8f, 150, false};
    case pLidCap: return {0.22f, 0.22f, 260, false};
    case pPatch: return {2.6f, 1.5f, 90, false};
    case pTrench: return {0.7f, 2.4f, 90, false};
    case pFruit:
    case pSnacks: return {1.8f, 0.9f, 170, false};
    case pCrate: return {0.6f, 0.36f, 170, false};
    case pTarp: return {1.6f, 0.8f, 90, false};
    case pBush: return {1.0f, 0.9f, 220, false};
    case pHedge: return {1.3f, 0.5f, 220, false};
    case pFlowers: return {1.0f, 0.5f, 220, false};
    case pNews0:
    case pNews1:
    case pNews2: return {0.48f, 0.9f, 170, false};
    case pCharger: return {0.42f, 1.5f, 160, false};
    case pParcel: return {2.7f, 2.0f, 110, false};
    default: return {1.6f, 0.4f, 60, false}; // pStripe
    }
}
struct Cell {
    int x = 0, y = 0, w = 0, h = 0;
};
const std::vector<Cell>& cells() { // in rows, the highest first
    static const std::vector<Cell> v = [] {
        std::vector<Cell> c(kPics);
        std::vector<int> order;
        for (int i = 0; i < kPics; ++i) {
            const Size s = size_of(i);
            c[static_cast<std::size_t>(i)].w = static_cast<int>(std::lround(s.w * s.ppm)), c[static_cast<std::size_t>(i)].h = static_cast<int>(std::lround(s.h * s.ppm));
            order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return c[static_cast<std::size_t>(a)].h > c[static_cast<std::size_t>(b)].h; });
        struct Shelf {
            int y, h, x;
        };
        std::vector<Shelf> rows;
        int foot = 0;
        for (const int i : order) {
            Cell& q = c[static_cast<std::size_t>(i)];
            const int w = q.w + 2 * kPad, h = q.h + 2 * kPad;
            Shelf* at = nullptr;
            for (auto& r : rows)
                if (r.h >= h && r.x + w <= kSheet && (!at || r.h < at->h)) at = &r;
            if (!at) rows.push_back({foot, h, 0}), foot += h, at = &rows.back();
            q.x = at->x + kPad, q.y = at->y + kPad, at->x += w;
        }
        return c;
    }();
    return v;
}

double clamp01(double v) { return (std::clamp)(v, 0.0, 1.0); }
double noise(int x, int y, unsigned seed) { // 0..1
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xffff) / 65535.0;
}
double cloud(double x, double y, unsigned seed) { // the same, soft: a lump a unit wide
    const int a = static_cast<int>(std::floor(x)), b = static_cast<int>(std::floor(y));
    double u = x - a, v = y - b;
    u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
    return (noise(a, b, seed) * (1 - u) + noise(a + 1, b, seed) * u) * (1 - v) + (noise(a, b + 1, seed) * (1 - u) + noise(a + 1, b + 1, seed) * u) * v;
}
Rgb lit(Rgb c, double by) { return {static_cast<float>(c.r + by), static_cast<float>(c.g + by), static_cast<float>(c.b + by)}; }
Rgb times(Rgb c, double k) { return {static_cast<float>(c.r * k), static_cast<float>(c.g * k), static_cast<float>(c.b * k)}; }
Rgb between(Rgb a, Rgb b, double t) { return {static_cast<float>(a.r + (b.r - a.r) * t), static_cast<float>(a.g + (b.g - a.g) * t), static_cast<float>(a.b + (b.b - a.b) * t)}; }

struct Sheet {
    std::vector<float> px = std::vector<float>(static_cast<std::size_t>(kSheet) * kSheet * 4, 0.f);         // r, g, b 0..255, alpha 0..1
    std::vector<std::uint8_t> glow = std::vector<std::uint8_t>(static_cast<std::size_t>(kSheet) * kSheet * 3, 0); // by night
};

// One of the pictures, in metres from its lower left corner
struct Brush {
    Sheet& s;
    Cell c;
    double k = 100, wide = 1, tall = 1, shine = 0; // shine: how much of what is painted glows at night
    unsigned seed = 1;
    std::string cc;

    Brush(Sheet& sheet, int pic, std::string whose) : s(sheet), c(cells()[static_cast<std::size_t>(pic)]), k(size_of(pic).ppm), wide(size_of(pic).w), tall(size_of(pic).h), seed(static_cast<unsigned>(pic) * 97 + 13), cc(std::move(whose)) {}

    // dist(x, y): how far outside it is, m; colour(x, y)
    template <class D, class C> void shape(double x0, double y0, double x1, double y1, const D& dist, const C& colour, double a = 1) {
        const int i0 = (std::max)(0, static_cast<int>(std::floor(x0 * k)) - 1), i1 = (std::min)(c.w, static_cast<int>(std::ceil(x1 * k)) + 1);
        const int j0 = (std::max)(0, static_cast<int>(std::floor((tall - y1) * k)) - 1), j1 = (std::min)(c.h, static_cast<int>(std::ceil((tall - y0) * k)) + 1);
        for (int j = j0; j < j1; ++j)
            for (int i = i0; i < i1; ++i) {
                const double x = (i + 0.5) / k, y = tall - (j + 0.5) / k, q = clamp01(0.5 - dist(x, y) * k) * a;
                if (q <= 0) continue;
                const Rgb col = colour(x, y);
                const std::size_t at = static_cast<std::size_t>(c.y + j) * kSheet + static_cast<std::size_t>(c.x + i);
                float* p = &s.px[at * 4];
                const float t = p[3] < 0.02f ? 1.f : static_cast<float>(q);
                p[0] += (col.r - p[0]) * t, p[1] += (col.g - p[1]) * t, p[2] += (col.b - p[2]) * t, p[3] = (std::max)(p[3], static_cast<float>(q));
                std::uint8_t* g = &s.glow[at * 3];
                const auto to = [&](std::uint8_t was, float v) { return static_cast<std::uint8_t>((std::clamp)(was + ((std::min)(255.0, v * shine) - was) * q, 0.0, 255.0)); };
                g[0] = to(g[0], col.b), g[1] = to(g[1], col.g), g[2] = to(g[2], col.r);
            }
    }
    static double box(double x, double y, double x0, double y0, double x1, double y1, double r = 0) {
        const double dx = std::fabs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, dy = std::fabs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r;
        return std::hypot((std::max)(dx, 0.0), (std::max)(dy, 0.0)) + (std::min)((std::max)(dx, dy), 0.0) - r;
    }
    static double seg(double x, double y, double ax, double ay, double bx, double by) {
        const double ux = bx - ax, uy = by - ay, l = ux * ux + uy * uy, t = l > 0 ? clamp01(((x - ax) * ux + (y - ay) * uy) / l) : 0;
        return std::hypot(x - ax - ux * t, y - ay - uy * t);
    }
    void rect(double x0, double y0, double x1, double y1, Rgb col, double a = 1, double r = 0) {
        shape(x0, y0, x1, y1, [&](double x, double y) { return box(x, y, x0, y0, x1, y1, r); }, [&](double, double) { return col; }, a);
    }
    void fade(double x0, double y0, double x1, double y1, Rgb low, Rgb high, double a = 1, double r = 0) { // from its foot to its top
        shape(x0, y0, x1, y1, [&](double x, double y) { return box(x, y, x0, y0, x1, y1, r); }, [&](double, double y) { return between(low, high, clamp01((y - y0) / (y1 - y0))); }, a);
    }
    void frame(double x0, double y0, double x1, double y1, double t, Rgb col, double a = 1, double r = 0) {
        shape(x0 - t, y0 - t, x1 + t, y1 + t, [&](double x, double y) { return std::fabs(box(x, y, x0, y0, x1, y1, r)) - t / 2; }, [&](double, double) { return col; }, a);
    }
    void disc(double x, double y, double r, Rgb col, double a = 1) {
        shape(x - r, y - r, x + r, y + r, [&](double p, double q) { return std::hypot(p - x, q - y) - r; }, [&](double, double) { return col; }, a);
    }
    void ring(double x, double y, double r, double t, Rgb col, double a = 1) {
        shape(x - r - t, y - r - t, x + r + t, y + r + t, [&](double p, double q) { return std::fabs(std::hypot(p - x, q - y) - r) - t / 2; }, [&](double, double) { return col; }, a);
    }
    void line(double ax, double ay, double bx, double by, double t, Rgb col, double a = 1) {
        shape((std::min)(ax, bx) - t, (std::min)(ay, by) - t, (std::max)(ax, bx) + t, (std::max)(ay, by) + t, [&](double x, double y) { return seg(x, y, ax, ay, bx, by) - t / 2; }, [&](double, double) { return col; }, a);
    }
    void poly(const std::vector<V2d>& p, Rgb col, double a = 1) {
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const V2d q : p) x0 = (std::min)(x0, q.x), y0 = (std::min)(y0, q.y), x1 = (std::max)(x1, q.x), y1 = (std::max)(y1, q.y);
        shape(x0, y0, x1, y1, [&](double x, double y) {
            bool in = false;
            double d = 1e9;
            for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
                d = (std::min)(d, seg(x, y, p[i].x, p[i].y, p[j].x, p[j].y));
                if ((p[i].y > y) != (p[j].y > y) && x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
            }
            return in ? -d : d;
        }, [&](double, double) { return col; }, a);
    }
    // a sheet pressed into its panel: light at its upper left, dark at its lower right
    void raised(double x0, double y0, double x1, double y1, double t, double by = 26) {
        const double a = std::fabs(by) / 100;
        const Rgb w{255, 255, 255}, b{0, 0, 0};
        const bool up = by > 0;
        line(x0, y1, x1, y1, t, up ? w : b, a), line(x0, y0, x0, y1, t, up ? w : b, a * 0.7), line(x0, y0, x1, y0, t, up ? b : w, a * 1.3), line(x1, y0, x1, y1, t, up ? b : w, a);
    }
    bool text(double x0, double y0, double x1, double y1, const std::string& what, Rgb col, bool bold = true, int align = 0) {
        const int w = static_cast<int>((x1 - x0) * k), h = static_cast<int>((y1 - y0) * k);
        if (w < 4 || h < 3) return false;
        const int m = h; // (letters go below their line and above it)
        Image im;
        im.w = w, im.h = h + 2 * m, im.bgr.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 3, 0);
        if (!fit_text(im, 0, m, w, h, what, {255, 255, 255}, bold ? Letters::bold : Letters::plain, align, cc)) return false;
        for (int j = 0; j < im.h; ++j)
            for (int i = 0; i < w; ++i) {
                const float q = im.bgr[(static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i)) * 3] / 255.f;
                const int px = c.x + static_cast<int>(x0 * k) + i, py = c.y + static_cast<int>((tall - y1) * k) - m + j;
                if (q <= 0 || px < c.x || py < c.y || px >= c.x + c.w || py >= c.y + c.h) continue;
                const std::size_t at = static_cast<std::size_t>(py) * kSheet + static_cast<std::size_t>(px);
                float* p = &s.px[at * 4];
                p[0] += (col.r - p[0]) * q, p[1] += (col.g - p[1]) * q, p[2] += (col.b - p[2]) * q, p[3] = (std::max)(p[3], q);
                std::uint8_t* g = &s.glow[at * 3];
                const auto to = [&](std::uint8_t was, float v) { return static_cast<std::uint8_t>((std::clamp)(was + ((std::min)(255.0, v * shine) - was) * q, 0.0, 255.0)); };
                g[0] = to(g[0], col.b), g[1] = to(g[1], col.g), g[2] = to(g[2], col.r);
            }
        return true;
    }
    void all(Rgb col) { rect(-1, -1, wide + 1, tall + 1, col); }
    // years in the street: soft stains, streaks under what is on it, splashes at its foot
    void worn(double much, double foot = 0.25) {
        for (int j = 0; j < c.h; ++j)
            for (int i = 0; i < c.w; ++i) {
                float* p = &s.px[(static_cast<std::size_t>(c.y + j) * kSheet + static_cast<std::size_t>(c.x + i)) * 4];
                if (p[3] <= 0) continue;
                const double x = i / k, y = tall - j / k;
                double d = (noise(i, j, seed) - 0.5) * 9 * much + (cloud(x * 5, y * 5, seed + 1) - 0.5) * 22 * much;
                const double streak = cloud(x * 34, y * 1.2, seed + 2);
                if (streak > 0.68) d -= (streak - 0.68) * 90 * much;
                if (foot > 0 && y < foot) d -= (1 - y / foot) * 26 * much * (0.4 + cloud(x * 14, y * 14, seed + 3));
                for (int q = 0; q < 3; ++q) p[q] = static_cast<float>((std::clamp)(p[q] + d, 0.0, 255.0));
            }
    }
    void bolt(double x, double y, double r = 0.008) { disc(x, y, r, {60, 62, 64}, 0.8), disc(x - r * 0.25, y + r * 0.3, r * 0.5, {190, 192, 194}, 0.8); }
};

// ---- posters: a dozen kinds of picture made of plain shapes and a word ----
void poster(Brush& b, double x0, double y0, double x1, double y1, unsigned seed, const Words& w, bool paper) {
    static const Rgb kInk[][3] = {{{206, 58, 44}, {244, 224, 190}, {38, 42, 62}}, {{28, 78, 118}, {242, 196, 78}, {238, 238, 230}}, {{244, 240, 228}, {196, 52, 60}, {34, 36, 44}}, {{34, 104, 92}, {246, 214, 140}, {240, 238, 226}},
                                  {{240, 172, 52}, {60, 44, 72}, {250, 246, 236}}, {{74, 52, 104}, {236, 112, 92}, {248, 232, 214}}, {{120, 176, 196}, {24, 48, 78}, {250, 250, 246}}, {{40, 40, 44}, {226, 62, 56}, {244, 236, 214}}};
    const auto& c = kInk[seed % 8];
    const double W = x1 - x0, H = y1 - y0, u = (std::min)(W, H);
    const std::string word = seed % 4 == 0 ? w.theatre : seed % 4 == 1 ? w.concert : seed % 4 == 2 ? w.museum : w.circus;
    b.rect(x0, y0, x1, y1, c[0]);
    const auto clip = [&](double x, double y) { return Brush::box(x, y, x0, y0, x1, y1); };
    const auto inked = [&](const auto& dist, Rgb col, double a = 1) { b.shape(x0, y0, x1, y1, [&](double x, double y) { return (std::max)(dist(x, y), clip(x, y)); }, [&](double, double) { return col; }, a); };
    const double mx = x0 + W / 2;
    switch (seed / 8 % 6) {
    case 0: // a sun over hills
        inked([&](double x, double y) { return std::hypot(x - mx, y - (y0 + H * 0.56)) - u * 0.27; }, c[1]);
        for (int i = 0; i < 3; ++i) inked([&, i](double x, double y) { return y - (y0 + H * (0.38 - i * 0.1) + std::sin((x - x0) / W * (5 + i) + i * 2 + seed % 7) * H * 0.045); }, i == 0 ? between(c[0], c[2], 0.35) : i == 1 ? between(c[0], c[2], 0.65) : c[2]);
        break;
    case 1: // rays
        inked([&](double x, double y) { const double a = std::atan2(y - (y0 + H * 0.5), x - mx) / kPi * 9; return (std::fabs(a - std::floor(a) - 0.5) - 0.25) * u * 0.2; }, c[1], 0.9);
        b.disc(mx, y0 + H * 0.5, u * 0.24, c[2]), b.disc(mx, y0 + H * 0.5, u * 0.17, c[0]);
        break;
    case 2: // somebody's head and shoulders
        inked([&](double x, double y) { return std::hypot(x - mx, (y - (y0 + H * 0.55)) * 0.86) - u * 0.17; }, c[2]);
        inked([&](double x, double y) { return std::hypot((x - mx) * 0.8, y - (y0 + H * 0.12)) - u * 0.33; }, c[2]);
        inked([&](double x, double y) { return Brush::box(x, y, mx - u * 0.2, y0 + H * 0.55, mx + u * 0.2, y0 + H * 0.585); }, c[1]);
        break;
    case 3: // bands aslant
        inked([&](double x, double y) { const double a = ((x - x0) + (y - y0)) / (u * 0.34); return (std::fabs(a - std::floor(a) - 0.5) - 0.24) * u * 0.34; }, c[1]);
        b.rect(x0 + W * 0.12, y0 + H * 0.38, x1 - W * 0.12, y0 + H * 0.66, c[2]);
        break;
    case 4: // circles over each other
        for (int i = 0; i < 6; ++i) {
            const double x = x0 + W * (0.2 + 0.6 * noise(i, 1, seed)), y = y0 + H * (0.3 + 0.4 * noise(i, 2, seed)), r = u * (0.1 + 0.16 * noise(i, 3, seed));
            inked([&, x, y, r](double p, double q) { return std::hypot(p - x, q - y) - r; }, i % 2 ? c[1] : c[2], 0.82);
        }
        break;
    default: // a tent of stripes
        inked([&](double x, double y) { return (std::max)(std::fabs(x - mx) - (y0 + H * 0.74 - y) * 0.75 * W / H, y0 + H * 0.3 - y); }, c[1]);
        inked([&](double x, double y) { const double a = (x - mx) / (std::max)(0.01, y0 + H * 0.74 - y) * 5; return (std::max)({(std::fabs(a - std::floor(a) - 0.5) - 0.25) * 0.06, std::fabs(x - mx) - (y0 + H * 0.74 - y) * 0.75 * W / H, y0 + H * 0.3 - y}); }, c[2]);
    }
    b.rect(x0, y1 - H * 0.22, x1, y1, seed % 3 == 1 ? c[2] : c[0]);
    b.text(x0 + W * 0.08, y1 - H * 0.165, x1 - W * 0.08, y1 - H * 0.055, word, seed % 3 == 1 ? c[0] : c[2]);
    for (int i = 0; i < 3; ++i) { // what one cannot read from the street
        const double y = y0 + H * (0.155 - i * 0.042), w2 = W * (0.62 - 0.12 * noise(i, 5, seed));
        for (double x = x0 + W * 0.1; x < x0 + W * 0.1 + w2; x += u * 0.05) b.rect(x, y, x + u * 0.05 * (0.4 + 0.5 * noise(static_cast<int>(x * 200), i, seed)), y + H * 0.014, c[2], 0.85);
    }
    if (paper) { // stuck on: its edges, a crease, a corner gone
        b.frame(x0, y0, x1, y1, 0.008, {30, 28, 26}, 0.35);
        if (seed % 3 == 0) b.line(x0, y0 + H * 0.6, x1, y0 + H * (0.55 + 0.1 * noise(1, 1, seed)), 0.008, {255, 255, 250}, 0.3);
        if (seed % 5 == 1) b.poly({{x1, y0}, {x1, y0 + H * 0.12}, {x1 - W * 0.22, y0}}, {170, 164, 152});
    }
}
// somebody's scrawl
void scrawl(Brush& b, double x, double y, double size, Rgb col, unsigned seed) {
    double px = x, py = y;
    for (int i = 1; i < 15; ++i) {
        const double qx = x + size * (i / 14.0 * 2.2 + 0.24 * (noise(i, 1, seed) - 0.5)), qy = y + size * (noise(i, 2, seed) - 0.35);
        b.line(px, py, qx, qy, size * 0.09, col, 0.85), px = qx, py = qy;
    }
}
void wheel(Brush& b, double x, double y, double r, double tyre, Rgb rim, int spokes) {
    b.ring(x, y, r - tyre / 2, tyre, {26, 26, 28}), b.ring(x, y, r - tyre * 1.4, tyre * 0.6, rim);
    for (int i = 0; i < spokes; ++i) b.line(x - std::cos(i * kPi / spokes) * (r - tyre), y - std::sin(i * kPi / spokes) * (r - tyre), x + std::cos(i * kPi / spokes) * (r - tyre), y + std::sin(i * kPi / spokes) * (r - tyre), 0.006, {150, 152, 154}, 0.6);
    b.disc(x, y, tyre * 0.9, rim);
}
// leaf upon leaf, the later the more light they get; dist: how far outside its outline
void leaves_on(Brush& b, const std::function<double(double, double)>& dist, unsigned seed, Rgb light, Rgb dark, Rgb bloom = {-1, -1, -1}) {
    const auto off = [&](double x, double y) { return dist(x, y) + (cloud(x * 13, y * 13, seed) - 0.5) * 0.17; };
    b.shape(0, 0, b.wide, b.tall, [&](double x, double y) { return off(x, y) + 0.035; }, [&](double x, double y) { return times(dark, 0.55 + 0.5 * cloud(x * 26, y * 26, seed + 1)); });
    const int n = static_cast<int>(b.wide * b.tall * 2600);
    for (int i = 0; i < n; ++i) {
        const auto roll = [&](unsigned salt) { return noise(i, i / 7, seed * 31 + salt); };
        const double x = roll(1) * b.wide, y = roll(2) * b.tall, d = off(x, y), late = static_cast<double>(i) / n;
        if (d > -0.004) continue;
        const double a = roll(3) * 2 * kPi, l = 0.017 + 0.02 * roll(4), up = clamp01(y / b.tall * 0.55 + late * 0.45 + (cloud(x * 7, y * 7, seed + 3) - 0.5) * 0.7);
        if (bloom.r >= 0 && late > 0.8 && roll(6) > 0.62) {
            b.disc(x, y, 0.017 + 0.006 * roll(7), lit(bloom, (roll(5) - 0.5) * 50)), b.disc(x, y, 0.006, {240, 214, 120});
            continue;
        }
        b.line(x, y, x + std::cos(a) * l, y + std::sin(a) * l, 0.011 + 0.007 * roll(5), lit(between(dark, light, up), (roll(8) - 0.5) * 30));
    }
}
// goods by the crate: what is on a stall, seen from above and from before
void goods(Brush& b, double x0, double y0, double x1, double y1, int kind, unsigned seed) {
    static const Rgb kFruit[] = {{222, 120, 30}, {196, 40, 36}, {112, 152, 48}, {240, 200, 60}, {150, 40, 60}, {236, 160, 60}, {70, 120, 50}, {216, 190, 120}};
    static const Rgb kPack[] = {{206, 40, 44}, {240, 196, 40}, {40, 96, 168}, {60, 140, 80}, {232, 232, 226}, {226, 110, 40}, {120, 60, 130}, {40, 160, 170}};
    b.rect(x0, y0, x1, y1, {74, 56, 40});
    if (kind == 0) {
        const double r = 0.036;
        for (double y = y0 + r; y < y1; y += r * 1.5)
            for (double x = x0 + r; x < x1; x += r * 1.8) {
                const double qx = x + (noise(static_cast<int>(x * 99), static_cast<int>(y * 99), seed) - 0.5) * r, qy = y + (noise(static_cast<int>(x * 99), static_cast<int>(y * 99), seed + 1) - 0.5) * r;
                const Rgb col = lit(kFruit[seed % 8], (noise(static_cast<int>(x * 99), static_cast<int>(y * 99), seed + 2) - 0.5) * 34);
                b.disc((std::clamp)(qx, x0 + r, x1 - r), (std::clamp)(qy, y0 + r, y1 - r), r, times(col, 0.62)), b.disc((std::clamp)(qx, x0 + r, x1 - r) - r * 0.12, (std::clamp)(qy, y0 + r, y1 - r) + r * 0.14, r * 0.78, col);
            }
    } else {
        for (double x = x0; x < x1 - 0.03; x += 0.095)
            for (double y = y0; y < y1 - 0.03; y += 0.14) {
                const unsigned h = static_cast<unsigned>(noise(static_cast<int>(x * 60), static_cast<int>(y * 60), seed) * 4096);
                b.rect(x + 0.006, y + 0.006, (std::min)(x1, x + 0.089), (std::min)(y1, y + 0.132), lit(kPack[(h / 3 + static_cast<unsigned>(x * 10)) % 8], h % 24 - 12.0), 1, 0.012);
                b.rect(x + 0.02, y + 0.05, (std::min)(x1, x + 0.075), (std::min)(y1, y + 0.08), {244, 240, 230}, 0.8);
            }
    }
    b.frame(x0, y0, x1, y1, 0.022, {134, 104, 68});
}
void covers_of_magazines(Brush& b, double x0, double y0, double x1, double y1, double w, double h, unsigned seed) {
    static const Rgb kBack[] = {{200, 44, 48}, {238, 200, 70}, {54, 104, 160}, {236, 234, 228}, {60, 60, 66}, {196, 120, 150}, {110, 160, 120}, {230, 140, 60}, {120, 170, 200}};
    int j = 0;
    for (double y = y0; y + h * 0.9 <= y1; y += h * 1.06, ++j) {
        int i = 0;
        for (double x = x0; x + w * 0.9 <= x1; x += w * 1.05, ++i) {
            const unsigned q = static_cast<unsigned>(noise(i, j, seed) * 9999);
            const Rgb back = lit(kBack[q % 9], q % 30 - 15.0);
            b.rect(x, y, x + w, y + h, back);
            b.rect(x + w * 0.08, y + h * 0.8, x + w * (0.6 + 0.3 * noise(i, j, seed + 1)), y + h * 0.93, q % 2 ? Rgb{250, 248, 240} : Rgb{30, 30, 34}); // its name
            b.disc(x + w * 0.52, y + h * 0.5, w * 0.17, {214, 170, 140}), b.poly({{x + w * 0.2, y}, {x + w * 0.84, y}, {x + w * 0.68, y + h * 0.36}, {x + w * 0.36, y + h * 0.36}}, times(back, 0.55)); // a face on it
            if (q % 3 == 0) b.rect(x + w * 0.06, y + h * 0.1, x + w * 0.4, y + h * 0.17, {250, 240, 120});
        }
        b.line(x0, y - h * 0.02, x1, y - h * 0.02, 0.012, {40, 40, 42}); // the wire they are clipped to
    }
}

void paint_plain(Brush& b, int pic, const Kit& k) {
    const auto speck = [&](Rgb c, double fine, double broad, double much = 1) {
        b.shape(0, 0, b.wide, b.tall, [](double, double) { return -1.0; }, [&](double x, double y) { return lit(c, ((noise(static_cast<int>(x * 160), static_cast<int>(y * 160), b.seed) - 0.5) * fine + (cloud(x * 14, y * 14, b.seed + 1) - 0.5) * broad) * much); });
    };
    switch (pic) {
    case pSteel: speck({158, 161, 164}, 10, 20); break;
    case pDark: speck({72, 75, 80}, 8, 12); break;
    case pBlack: speck({32, 33, 36}, 7, 8); break;
    case pWhite: speck({226, 226, 222}, 6, 10); break;
    case pConcrete: speck({170, 167, 158}, 20, 26); break;
    case pGranite: speck({150, 147, 142}, 52, 14); break;
    case pWood:
    case pTimber:
        b.shape(0, 0, b.wide, b.tall, [](double, double) { return -1.0; }, [&](double x, double y) { return lit(pic == pWood ? Rgb{146, 108, 70} : k.of(Thing::pole).paint, (cloud(x * 60, y * 5, b.seed) - 0.5) * 44 + (cloud(x * 160, y * 9, b.seed + 1) - 0.5) * 26); });
        break;
    case pSoil: speck({92, 74, 56}, 34, 34); break;
    case pRubber: speck({38, 38, 40}, 6, 5); break;
    case pGlass: b.fade(0, 0, b.wide, b.tall, {52, 66, 74}, {128, 152, 164}); break;
    case pRed: speck({184, 34, 32}, 8, 12); break;
    case pYellow: speck({234, 184, 34}, 8, 12); break;
    case pBlue: speck({42, 82, 142}, 8, 12); break;
    case pGreen: speck({44, 96, 66}, 8, 12); break;
    case pOrange: speck({224, 112, 38}, 8, 12); break;
    case pLamp: b.shine = 1, b.all({250, 246, 226}); break;
    case pLeaves: leaves_on(b, [](double, double) { return -1.0; }, 5, {112, 144, 66}, {36, 58, 30}); break;
    case pTape: // black and yellow, aslant
        b.shape(0, 0, b.wide, b.tall, [](double, double) { return -1.0; }, [&](double x, double y) { const double a = (x + y) / 0.2; return lit(a - std::floor(a) < 0.5 ? Rgb{36, 36, 38} : Rgb{232, 188, 34}, (noise(static_cast<int>(x * 160), static_cast<int>(y * 160), 3) - 0.5) * 12); });
        break;
    case pBox: speck(k.of(Thing::post_box).paint, 7, 10); break;
    case pCab: speck(k.of(Thing::cabinet).paint, 7, 10); break;
    case pKioskPaint: speck(k.of(Thing::kiosk).paint, 8, 12); break;
    case pColumnPaint: speck(k.of(Thing::ad_column).paint, 10, 14); break;
    case pPhonePaint: speck(k.of(Thing::phone).paint, 6, 8); break;
    case pHydrant: speck(k.of(Thing::hydrant).paint, 10, 18); break;
    case pPost: speck(k.of(Thing::bollard).paint, 8, 14); break;
    case pPitEdge: speck(k.of(Thing::pit).paint, 22, 24); break;
    case pRailPaint: speck(k.of(Thing::rail).paint, 7, 12); break;
    case pPot: speck(k.of(Thing::planter).paint, 16, 26); break;
    default: speck(k.of(Thing::parcel).paint, 7, 10); break;
    }
}

void paint_one(Sheet& s, int pic, const Kit& k) {
    Brush b(s, pic, k.cc);
    if (pic < pPillar) return paint_plain(b, pic, k);
    const Rgb white{236, 236, 230}, black{30, 31, 34}, steel{160, 163, 166};
    const double W = b.wide, H = b.tall;
    switch (pic) {
    case pPillar: { // all round it; its front in the middle
        const Rgb c = k.of(Thing::post_box).paint;
        b.shape(0, 0, W, H, [](double, double) { return -1.0; }, [&](double x, double y) { return lit(c, (cloud(x * 6, y * 6, 3) - 0.5) * 14 + std::cos((x / W - 0.42) * 2 * kPi) * 9); });
        const double m = W / 2;
        b.rect(m - 0.15, 0.93, m + 0.15, 0.975, {14, 14, 16}, 1, 0.012), b.line(m - 0.16, 0.985, m + 0.16, 0.985, 0.014, lit(c, 46)), b.line(m - 0.15, 0.925, m + 0.15, 0.925, 0.008, times(c, 0.5)); // the slot under its brow
        b.frame(m - 0.17, 0.14, m + 0.17, 0.86, 0.008, times(c, 0.5)), b.frame(m - 0.163, 0.147, m + 0.177, 0.867, 0.005, lit(c, 34), 0.6); // the door
        b.rect(m - 0.095, 0.56, m + 0.095, 0.8, {238, 236, 226}), b.rect(m - 0.095, 0.755, m + 0.095, 0.8, times(c, 0.8));
        for (int i = 0; i < 6; ++i) b.line(m - 0.075, 0.735 - i * 0.027, m + 0.075 - 0.05 * noise(i, 1, 9), 0.735 - i * 0.027, 0.007, {60, 60, 64}, 0.75);
        b.disc(m + 0.13, 0.5, 0.014, {200, 180, 110}), b.disc(m + 0.13, 0.5, 0.005, black);
        b.text(m - 0.16, 1.03, m + 0.16, 1.09, k.words.letters, c.r + c.g + c.b > 420 ? Rgb{40, 60, 120} : Rgb{238, 226, 196});
        b.line(0, H - 0.03, W, H - 0.03, 0.01, lit(c, 32), 0.6), b.line(0, 0.05, W, 0.05, 0.012, times(c, 0.55), 0.7);
        b.worn(0.7, 0.3);
        break;
    }
    case pUsFront: {
        const Rgb c = k.of(Thing::post_box).paint;
        b.all(c);
        b.fade(0, 0.62, W, H, c, lit(c, 26));
        b.rect(0.06, 0.66, W - 0.06, 0.86, times(c, 0.82)), b.raised(0.06, 0.66, W - 0.06, 0.86, 0.01), b.rect(0.14, 0.79, W - 0.14, 0.825, steel, 1, 0.012), b.line(0.14, 0.786, W - 0.14, 0.786, 0.006, black, 0.7); // the flap one pulls
        b.frame(0.05, 0.04, W - 0.05, 0.6, 0.007, times(c, 0.5)), b.raised(0.055, 0.045, W - 0.055, 0.595, 0.006, 18);
        b.rect(0.13, 0.36, W - 0.13, 0.55, white), b.text(0.15, 0.49, W - 0.15, 0.53, k.words.letters, times(c, 0.8));
        for (int i = 0; i < 4; ++i) b.line(0.155, 0.468 - i * 0.026, W - 0.16 - 0.06 * noise(i, 2, 3), 0.468 - i * 0.026, 0.006, {80, 80, 86}, 0.8);
        b.disc(W - 0.09, 0.3, 0.014, steel), b.disc(W - 0.09, 0.3, 0.005, black);
        b.worn(0.8);
        break;
    }
    case pBoxFront: { // the box on a post, or on a wall
        const Rgb c = k.of(Thing::post_box).paint;
        const bool pale = c.r + c.g + c.b > 420;
        b.all(c), b.raised(0.012, 0.012, W - 0.012, H - 0.012, 0.012, 24);
        b.rect(0.05, 0.50, W - 0.05, 0.535, {16, 16, 18}, 1, 0.01), b.line(0.045, 0.543, W - 0.045, 0.543, 0.012, lit(c, 40));
        const Rgb ink = pale ? Rgb{36, 44, 74} : Rgb{244, 236, 214};
        b.text(0.05, 0.41, W - 0.05, 0.465, k.words.letters, ink);
        b.rect(0.12, 0.25, 0.3, 0.37, ink, 1, 0.006), b.line(0.12, 0.368, 0.21, 0.3, 0.01, c), b.line(0.3, 0.368, 0.21, 0.3, 0.01, c); // an envelope
        b.rect(0.09, 0.06, W - 0.09, 0.21, white);
        for (int i = 0; i < 4; ++i) b.line(0.11, 0.185 - i * 0.03, W - 0.12 - 0.08 * noise(i, 4, 5), 0.185 - i * 0.03, 0.006, {80, 80, 86}, 0.8);
        b.worn(0.6, 0.1);
        break;
    }
    case pSquareFront: { // two slots
        const Rgb c = k.of(Thing::post_box).paint;
        b.all(c), b.raised(0.012, 0.012, W - 0.012, H - 0.012, 0.012, 24);
        for (const double x : {0.035, 0.245}) b.rect(x, 0.575, x + 0.18, 0.61, {16, 16, 18}, 1, 0.008), b.line(x, 0.618, x + 0.18, 0.618, 0.012, lit(c, 44));
        b.rect(0.04, 0.635, W - 0.04, 0.715, white, c.r + c.g + c.b > 560 ? 0.0 : 1.0), b.text(0.06, 0.65, W - 0.06, 0.7, k.words.letters, c.r + c.g + c.b > 560 ? Rgb{40, 44, 60} : c);
        b.frame(0.03, 0.04, W - 0.03, 0.53, 0.007, times(c, 0.55)), b.rect(0.08, 0.22, W - 0.08, 0.46, white), b.rect(0.08, 0.42, W - 0.08, 0.46, times(c, 0.85));
        for (int i = 0; i < 6; ++i) b.line(0.1, 0.395 - i * 0.028, W - 0.11 - 0.1 * noise(i, 4, 7), 0.395 - i * 0.028, 0.006, {80, 80, 86}, 0.8);
        b.disc(W - 0.075, 0.13, 0.014, steel);
        b.worn(0.6, 0.12);
        break;
    }
    case pPhoneRed: { // one side of the red box: 3 panes across, 8 up, between bars of its colour
        const Rgb c = k.of(Thing::phone).paint;
        b.all(c), b.fade(0, 0, W, H, times(c, 0.88), lit(c, 10));
        b.rect(0.07, 2.12, W - 0.07, 2.27, times(c, 0.7));
        b.shine = 0.95, b.rect(0.1, 2.14, W - 0.1, 2.25, {246, 242, 222}), b.shine = 0, b.text(0.13, 2.165, W - 0.13, 2.225, k.words.phone, {30, 28, 28});
        b.raised(0.1, 2.14, W - 0.1, 2.25, 0.008, -30);
        const double x0 = 0.13, x1 = W - 0.13, y0 = 0.36, y1 = 2.02;
        b.rect(x0 - 0.03, y0 - 0.03, x1 + 0.03, y1 + 0.03, times(c, 0.72));
        b.shine = 0.5;
        b.shape(x0, y0, x1, y1, [&](double x, double y) { return Brush::box(x, y, x0, y0, x1, y1); }, [&](double x, double y) { return lit(between(Rgb{70, 78, 80}, Rgb{150, 164, 168}, clamp01((y - y0) / 1.6 + (cloud(x * 4, y * 3, 5) - 0.5) * 0.7)), x + y - 0.6 * std::floor((x + y) / 0.6) < 0.14 ? 18 : 0); });
        b.shine = 0;
        b.rect(0.34, 0.95, 0.56, 1.5, {44, 46, 50}, 0.7), b.rect(0.38, 1.12, 0.46, 1.42, {24, 24, 26}, 0.8); // the telephone inside
        for (const double x : {x0 + 0.12, x1 - 0.12}) b.line(x, y0, x, y1, 0.026, c), b.line(x + 0.011, y0, x + 0.011, y1, 0.006, lit(c, 40), 0.6);
        for (int i = 1; i < 8; ++i) { const double y = y0 + (y1 - y0) * i / 8; b.line(x0, y, x1, y, 0.024, c), b.line(x0, y + 0.011, x1, y + 0.011, 0.006, lit(c, 40), 0.6); }
        b.frame(x0 - 0.03, y0 - 0.03, x1 + 0.03, y1 + 0.03, 0.01, lit(c, 30), 0.5), b.raised(0.1, 0.08, W - 0.1, 0.28, 0.012, 24);
        b.disc(W - 0.09, 1.15, 0.018, {190, 170, 110});
        b.worn(0.7);
        break;
    }
    case pPhoneSet: { // the telephone under its hood
        const Rgb c = k.of(Thing::phone).paint;
        b.shine = 0.25, b.all(lit(c, 22)), b.shine = 0;
        b.rect(0.12, 0.12, 0.52, 0.76, {168, 172, 176}, 1, 0.02), b.raised(0.12, 0.12, 0.52, 0.76, 0.012, 30), b.rect(0.14, 0.18, 0.24, 0.7, {30, 31, 34}, 1, 0.03), b.disc(0.19, 0.65, 0.045, {20, 20, 22}), b.disc(0.19, 0.24, 0.045, {20, 20, 22});
        b.shine = 0.6, b.rect(0.29, 0.6, 0.48, 0.7, {150, 176, 140}), b.shine = 0;
        for (int i = 0; i < 12; ++i) b.rect(0.3 + i % 3 * 0.062, 0.5 - i / 3 * 0.055, 0.344 + i % 3 * 0.062, 0.54 - i / 3 * 0.055, {60, 62, 66}, 1, 0.008), b.rect(0.312 + i % 3 * 0.062, 0.513 - i / 3 * 0.055, 0.332 + i % 3 * 0.062, 0.527 - i / 3 * 0.055, white, 0.8);
        b.rect(0.33, 0.19, 0.46, 0.27, {40, 42, 46}, 1, 0.01);
        b.rect(0.06, 0.8, W - 0.06, 0.88, white), b.text(0.09, 0.815, W - 0.09, 0.865, k.words.phone, times(c, 0.7));
        b.worn(0.6, 0.1);
        break;
    }
    case pBooth: {
        const Rgb f = k.cc == "JP" ? Rgb{196, 198, 196} : Rgb{128, 132, 136}, set = k.cc == "JP" ? Rgb{70, 150, 80} : Rgb{180, 60, 110};
        b.all(f);
        b.shine = 0.9, b.rect(0.05, 2.03, W - 0.05, 2.16, {240, 240, 232}), b.shine = 0, b.text(0.15, 2.06, W - 0.15, 2.13, k.words.phone, {40, 60, 90});
        b.shine = 0.55, b.fade(0.05, 0.12, W - 0.05, 2.0, {92, 112, 116}, {168, 190, 196}), b.shine = 0.3;
        b.poly({{0.05, 0.9}, {0.05, 1.5}, {0.62, 2.0}, {0.85, 2.0}}, {214, 226, 230}, 0.35), b.poly({{0.2, 0.12}, {0.42, 0.12}, {W - 0.05, 0.8}, {W - 0.05, 1.1}}, {214, 226, 230}, 0.25);
        b.shine = 0.4, b.rect(0.3, 0.98, 0.62, 1.42, set, 0.9, 0.02), b.rect(0.33, 1.04, 0.41, 1.38, {30, 30, 34}, 0.9, 0.02), b.rect(0.45, 1.27, 0.58, 1.36, {190, 206, 180}, 0.9), b.shine = 0;
        b.rect(0.26, 0.86, 0.66, 0.9, {90, 92, 96}, 0.9);
        b.line(W / 2, 0.12, W / 2, 2.0, 0.03, f), b.line(0.05, 0.72, W - 0.05, 0.72, 0.035, f), b.raised(0.05, 0.12, W - 0.05, 2.0, 0.012, -26), b.rect(W / 2 + 0.03, 1.0, W / 2 + 0.05, 1.2, {60, 62, 66});
        b.worn(0.5);
        break;
    }
    case pCabFront:
    case pCabTag:
    case pCabSmall: { // sheet doors with louvres, their handles, a plate
        const Rgb c = k.of(Thing::cabinet).paint;
        b.all(c);
        const int doors = pic == pCabSmall ? 1 : 2;
        const double w = (W - 0.06) / doors;
        for (int d = 0; d < doors; ++d) {
            const double x0 = 0.03 + d * w + 0.008, x1 = 0.03 + (d + 1) * w - 0.008, y0 = 0.05, y1 = H - 0.05;
            b.fade(x0, y0, x1, y1, times(c, 0.93), lit(c, 12)), b.frame(x0, y0, x1, y1, 0.008, times(c, 0.45)), b.raised(x0 + 0.008, y0 + 0.008, x1 - 0.008, y1 - 0.008, 0.008, 24);
            for (const double y : {y1 - 0.2, y0 + 0.07})
                for (int i = 0; i < 6; ++i) b.line(x0 + 0.1, y + i * 0.022, x1 - 0.1, y + i * 0.022, 0.009, times(c, 0.42)), b.line(x0 + 0.1, y + i * 0.022 - 0.008, x1 - 0.1, y + i * 0.022 - 0.008, 0.005, lit(c, 40), 0.7);
            const double hx = d == 0 && doors == 2 ? x1 - 0.045 : x0 + 0.045;
            b.rect(hx - 0.014, H * 0.46, hx + 0.014, H * 0.58, {52, 54, 58}, 1, 0.008), b.disc(hx, H * 0.49, 0.007, steel);
            for (const double y : {y0 + 0.16, y1 - 0.16}) b.rect(d == 0 ? x0 - 0.004 : x1 - 0.014, y, d == 0 ? x0 + 0.014 : x1 + 0.004, y + 0.06, times(c, 0.6));
        }
        if (pic == pCabSmall) b.poly({{0.33, 0.62}, {0.47, 0.62}, {0.4, 0.74}}, {238, 194, 40}), b.poly({{0.405, 0.725}, {0.375, 0.672}, {0.4, 0.675}, {0.39, 0.632}, {0.425, 0.685}, {0.4, 0.682}}, black); // danger
        else b.rect(0.16, H * 0.62, 0.32, H * 0.7, white), b.line(0.175, H * 0.675, 0.3, H * 0.675, 0.008, black, 0.8), b.line(0.175, H * 0.648, 0.27, H * 0.648, 0.006, black, 0.7);
        if (pic == pCabTag) { // what the street has left on it
            scrawl(b, 0.12, 0.42, 0.24, {28, 28, 34}, 41), scrawl(b, 0.7, 0.62, 0.2, k.cc == "AR" ? Rgb{40, 70, 150} : Rgb{170, 30, 60}, 77);
            poster(b, 0.74, 0.2, 0.96, 0.52, 27, k.words, true), poster(b, 0.42, 0.62, 0.6, 0.88, 46, k.words, true);
            b.rect(0.14, 0.78, 0.24, 0.86, {240, 200, 60}, 1, 0.01), b.disc(0.36, 0.3, 0.035, {230, 232, 228}), b.disc(0.36, 0.3, 0.024, {190, 40, 50});
        }
        b.worn(pic == pCabTag ? 1.3 : 0.9, 0.3);
        break;
    }
    case pCabSide: {
        const Rgb c = k.of(Thing::cabinet).paint;
        b.all(times(c, 0.95)), b.raised(0.02, 0.03, W - 0.02, H - 0.03, 0.01, 16);
        for (int i = 0; i < 7; ++i) b.line(0.07, H - 0.24 + i * 0.022, W - 0.07, H - 0.24 + i * 0.022, 0.009, times(c, 0.45));
        b.worn(0.9, 0.3);
        break;
    }
    case pMeterBox: {
        const Rgb c = k.of(Thing::meter_box).paint;
        b.all(c), b.fade(0, 0, W, H, times(c, 0.9), lit(c, 10));
        b.rect(0.05, 0.36, W - 0.05, 0.95, lit(c, 8), 1, 0.015), b.frame(0.05, 0.36, W - 0.05, 0.95, 0.008, times(c, 0.45), 1, 0.015), b.raised(0.06, 0.37, W - 0.06, 0.94, 0.008, 26);
        b.poly({{0.17, 0.62}, {0.33, 0.62}, {0.25, 0.76}}, {238, 194, 40}), b.poly({{0.255, 0.742}, {0.222, 0.68}, {0.25, 0.684}, {0.238, 0.632}, {0.278, 0.694}, {0.252, 0.69}}, black);
        b.disc(0.4, 0.55, 0.018, {60, 62, 66}), b.disc(0.4, 0.55, 0.008, {150, 150, 150}), b.line(0.05, 0.3, W - 0.05, 0.3, 0.008, times(c, 0.6));
        b.worn(1.1, 0.35);
        break;
    }
    case pLampBox:
        b.all({148, 150, 150}), b.raised(0.015, 0.015, W - 0.015, H - 0.015, 0.012, 30), b.rect(0.1, 0.2, 0.14, 0.26, {50, 52, 56}), b.poly({{0.08, 0.3}, {0.16, 0.3}, {0.12, 0.37}}, {238, 194, 40}), b.worn(1.0, 0.1);
        break;
    case pPoster0:
    case pPoster1:
    case pPoster2:
    case pPoster3:
    case pPoster4:
    case pPoster5:
        b.shine = 0.85, poster(b, 0, 0, W, H, static_cast<unsigned>(std::array{0, 10, 23, 28, 37, 43}[static_cast<std::size_t>(pic - pPoster0)]), k.words, false);
        b.shine = 0, b.poly({{0, H * 0.5}, {0, H * 0.72}, {W * 0.75, H}, {W, H}, {W, H * 0.98}}, {255, 255, 255}, 0.07); // its glass
        break;
    case pBillboard0: poster(b, 0, 0, W, H, 8 * 7 + 1, k.words, false), b.worn(0.4, 0); break;
    case pBillboard1: poster(b, 0, 0, W, H, 8 * 3 + 3, k.words, false), b.worn(0.4, 0); break;
    case pColumn: { // papered all round, sheet over sheet
        b.all({150, 144, 132});
        unsigned q = 3;
        for (int layer = 0; layer < 2; ++layer) {
            double x = layer * 0.3;
            while (x < W - 0.35) {
                const double w = 0.42 + 0.4 * noise(static_cast<int>(q), layer, 5), h = w * 1.42;
                double y = layer ? 0.15 + 0.9 * noise(static_cast<int>(q), 3, 5) : 0.02;
                while (y + h < H) {
                    if (!layer || noise(static_cast<int>(q), 4, 5) > 0.45) poster(b, x, y, (std::min)(x + w, W), y + h, 5 + q * 7, k.words, true);
                    y += h + 0.03 + (layer ? 0.5 : 0), ++q;
                }
                x += w + 0.02 + (layer ? 0.35 : 0), ++q;
            }
        }
        b.worn(0.7, 0.3);
        break;
    }
    case pVend0:
    case pVend1:
    case pVend2: { // a machine that sells drinks: its lit window with the rows of cans, buttons, the slot at its foot
        static const Rgb kSkin[] = {{196, 38, 40}, {232, 232, 228}, {36, 84, 152}}, kCan[] = {{200, 44, 40}, {60, 110, 60}, {226, 180, 60}, {60, 90, 160}, {236, 236, 230}, {120, 70, 40}, {230, 120, 40}, {140, 180, 200}};
        const int n = pic - pVend0;
        b.all(kSkin[n]), b.raised(0.015, 0.03, W - 0.015, H - 0.015, 0.014, 24);
        b.shine = 1, b.rect(0.06, 0.78, W - 0.06, 1.74, {238, 242, 240}), b.shine = 0.9;
        for (int r = 0; r < 3; ++r) {
            const double y = 0.86 + r * 0.3;
            for (int i = 0; i < 9; ++i) {
                const double x = 0.09 + i * 0.09, w = 0.056, h = (i + r * 3 + n) % 4 == 0 ? 0.19 : 0.14;
                const Rgb c = kCan[(static_cast<std::size_t>(i / 2) + static_cast<std::size_t>(r * 3 + n * 2)) % 8];
                b.rect(x, y, x + w, y + h, c, 1, 0.012), b.rect(x + 0.006, y + 0.05, x + w - 0.006, y + 0.09, lit(c, 70), 0.9), b.line(x + 0.012, y + 0.01, x + 0.012, y + h - 0.01, 0.007, {255, 255, 255}, 0.5);
                b.shine = 0.5, b.rect(x + 0.006, y - 0.034, x + w - 0.006, y - 0.012, i % 3 ? Rgb{70, 120, 200} : Rgb{200, 60, 50}, 1, 0.005), b.shine = 0.9; // hot or cold
            }
            b.line(0.06, y - 0.045, W - 0.06, y - 0.045, 0.012, {130, 136, 140});
        }
        b.shine = 0;
        b.rect(W - 0.2, 0.42, W - 0.07, 0.68, {58, 60, 64}, 1, 0.01), b.shine = 0.7, b.rect(W - 0.185, 0.6, W - 0.085, 0.65, {90, 210, 130}), b.shine = 0, b.line(W - 0.15, 0.54, W - 0.12, 0.54, 0.008, steel), b.disc(W - 0.11, 0.48, 0.016, steel);
        b.rect(0.1, 0.16, 0.7, 0.36, {24, 25, 28}, 1, 0.02), b.raised(0.1, 0.16, 0.7, 0.36, 0.014, -30), b.rect(0.06, 0.44, 0.6, 0.7, lit(kSkin[n], n == 1 ? -30 : 26)), b.rect(0.0, 0, W, 0.05, {60, 62, 66});
        b.worn(0.4, 0.2);
        break;
    }
    case pVendSide: b.all({206, 206, 202}), b.raised(0.02, 0.04, W - 0.02, H - 0.02, 0.02, 14), b.worn(0.8, 0.3); break;
    case pKioskFront: { // open: papers on the shelves, who sells them behind the counter
        b.all({40, 40, 42});
        b.shine = 0.75, b.fade(0.04, 0.7, W - 0.04, H, {92, 78, 60}, {210, 192, 150});
        covers_of_magazines(b, 0.08, 1.0, 1.02, 2.14, 0.17, 0.23, 71), covers_of_magazines(b, 1.94, 1.0, W - 0.08, 2.14, 0.17, 0.23, 72);
        b.rect(1.06, 0.98, 1.9, 2.12, {66, 54, 44});
        for (int i = 0; i < 4; ++i) goods(b, 1.08 + i * 0.205, 1.86, 1.08 + (i + 1) * 0.205, 2.1, 1, 81 + static_cast<unsigned>(i));
        b.disc(1.48, 1.5, 0.1, {196, 152, 122}), b.shape(1.2, 0.98, 1.78, 1.38, [&](double x, double y) { return std::hypot((x - 1.48) * 0.9, y - 1.06) - 0.27; }, [&](double, double) { return Rgb{74, 92, 120}; }), b.shape(1.36, 1.5, 1.6, 1.62, [&](double x, double y) { return (std::max)(std::hypot(x - 1.48, y - 1.51) - 0.108, 1.52 - y); }, [&](double, double) { return Rgb{70, 62, 56}; });
        b.shine = 0.4, goods(b, 0.06, 0.72, 1.4, 0.98, 1, 90), covers_of_magazines(b, 1.44, 0.72, W - 0.06, 0.98, 0.16, 0.2, 73);
        b.shine = 0.15, covers_of_magazines(b, 0.06, 0.12, W - 0.06, 0.68, 0.2, 0.26, 74), b.shine = 0;
        b.line(0, 0.7, W, 0.7, 0.03, k.of(Thing::kiosk).paint), b.rect(0, 0, W, 0.1, times(k.of(Thing::kiosk).paint, 0.8)), b.rect(0, 0, 0.05, H, k.of(Thing::kiosk).paint), b.rect(W - 0.05, 0, W, H, k.of(Thing::kiosk).paint);
        b.worn(0.4, 0.15);
        break;
    }
    case pKioskSide: { // sheet iron in panels, a poster on it
        const Rgb c = k.of(Thing::kiosk).paint;
        b.all(c);
        for (int i = 0; i < 2; ++i) b.fade(0.05 + i * 0.66, 0.12, 0.69 + i * 0.66, H - 0.1, times(c, 0.95), lit(c, 14)), b.raised(0.05 + i * 0.66, 0.12, 0.69 + i * 0.66, H - 0.1, 0.012, 26);
        poster(b, 0.16, 0.8, 0.58, 1.42, 19, k.words, true), poster(b, 0.8, 1.0, 1.26, 1.68, 60, k.words, true);
        b.worn(1.0, 0.35);
        break;
    }
    case pKioskBack: { // towards the carriageway: shut, two lit panels with advertising
        const Rgb c = k.of(Thing::kiosk).paint;
        b.all(c);
        for (int i = 0; i < 2; ++i) {
            const double x = 0.16 + i * 1.36;
            b.rect(x, 0.42, x + 1.22, 2.06, {60, 62, 66}), b.shine = 0.8, poster(b, x + 0.05, 0.47, x + 1.17, 2.01, i ? 13 : 34, k.words, false), b.shine = 0, b.raised(x, 0.42, x + 1.22, 2.06, 0.014, -24);
        }
        for (double x = 0.06; x < W; x += 0.12) b.line(x, 0.06, x, 0.34, 0.012, times(c, 0.7), 0.8), b.line(x + 0.012, 0.06, x + 0.012, 0.34, 0.006, lit(c, 30), 0.6);
        b.worn(0.9, 0.35);
        break;
    }
    case pKioskSign: {
        const Rgb c = k.of(Thing::kiosk).paint;
        b.shine = 0.85, b.all(k.cc == "IT" || k.cc == "ES" || k.cc == "PT" ? Rgb{236, 234, 226} : lit(c, c.r + c.g + c.b > 480 ? 10 : 24));
        const bool pale = k.cc == "IT" || k.cc == "ES" || k.cc == "PT" || c.r + c.g + c.b > 480;
        b.shine = pale ? 0.2 : 1, b.text(0.35, 0.09, W - 0.35, 0.23, k.words.papers, pale ? times(c, c.r + c.g + c.b > 480 ? 0.35 : 0.9) : Rgb{246, 236, 200});
        b.shine = 0, b.line(0, 0.012, W, 0.012, 0.024, times(c, 0.6)), b.line(0, H - 0.012, W, H - 0.012, 0.02, times(c, 0.7)), b.worn(0.4, 0);
        break;
    }
    case pMagazines: covers_of_magazines(b, 0.02, 0.04, W, H, 0.2, 0.26, 75), b.worn(0.3, 0); break;
    case pClock: {
        b.shine = 0.9, b.disc(0.36, 0.36, 0.34, {244, 242, 230}), b.shine = 0, b.ring(0.36, 0.36, 0.345, 0.03, {36, 38, 42});
        for (int i = 0; i < 12; ++i) { const double a = i * kPi / 6, c = std::cos(a), q = std::sin(a), r = i % 3 ? 0.27 : 0.24; b.line(0.36 + c * r, 0.36 + q * r, 0.36 + c * 0.305, 0.36 + q * 0.305, i % 3 ? 0.014 : 0.026, black); }
        b.line(0.36, 0.36, 0.36 - 0.13, 0.36 + 0.09, 0.028, black), b.line(0.36, 0.36, 0.36 + 0.08, 0.36 + 0.24, 0.02, black), b.disc(0.36, 0.36, 0.022, black);
        break;
    }
    case pTaxi:
        b.all(black), b.shine = 0.9, b.rect(0.02, 0.02, W - 0.02, H - 0.02, {244, 196, 40}, 1, 0.02), b.shine = 0.1, b.text(0.07, 0.13, W - 0.07, 0.29, "TAXI", black);
        for (int i = 0; i < 12; ++i) b.rect(0.04 + i * 0.045, i % 2 ? 0.35 : 0.37, 0.085 + i * 0.045, i % 2 ? 0.37 : 0.39, black), b.rect(0.04 + i * 0.045, i % 2 ? 0.05 : 0.03, 0.085 + i * 0.045, i % 2 ? 0.07 : 0.05, black);
        break;
    case pPay: {
        const Rgb c = k.of(Thing::meter).paint;
        b.all(c), b.raised(0.01, 0.01, W - 0.01, H - 0.01, 0.012, 24);
        b.rect(0.05, 1.22, W - 0.05, 1.44, {40, 88, 160}, 1, 0.02), b.text(0.1, 1.255, W - 0.1, 1.405, "P", white);
        b.shine = 0.7, b.rect(0.07, 1.04, W - 0.07, 1.16, {164, 190, 150}), b.shine = 0;
        for (int i = 0; i < 4; ++i) b.disc(0.09 + i * 0.052, 0.96, 0.015, i == 3 ? Rgb{60, 160, 80} : steel);
        b.rect(0.08, 0.82, 0.2, 0.88, {24, 24, 26}), b.rect(W - 0.1, 0.8, W - 0.06, 0.9, {24, 24, 26}), b.rect(0.09, 0.56, W - 0.09, 0.68, {28, 30, 34}, 1, 0.01), b.frame(0.03, 0.05, W - 0.03, 0.48, 0.007, times(c, 0.5));
        b.worn(0.7);
        break;
    }
    case pMeterHead:
        b.all({92, 98, 106}), b.raised(0.008, 0.008, W - 0.008, H - 0.008, 0.01, 30), b.shine = 0.4, b.rect(0.03, 0.18, W - 0.03, 0.28, {176, 190, 168}, 1, 0.01), b.shine = 0, b.line(0.08, 0.13, 0.1, 0.13, 0.01, black), b.rect(0.04, 0.03, W - 0.04, 0.09, {54, 58, 64}, 1, 0.01);
        b.worn(0.8, 0.05);
        break;
    case pBike:
    case pBikeShared: { // from its right side
        const bool shared = pic == pBikeShared;
        const Rgb c = shared ? (k.cc == "CN" ? Rgb{240, 196, 30} : Rgb{40, 150, 110}) : Rgb{44, 62, 96}, metal{168, 170, 172};
        const double r = 0.335, ax = 0.37, bx = 1.42, y = 0.345;
        wheel(b, ax, y, r, 0.042, metal, 9), wheel(b, bx, y, r, 0.042, metal, 9);
        const V2d bb{0.82, 0.31}, seat{0.68, 0.84}, head{1.2, 0.86};
        const auto tube = [&](V2d p, V2d q, double t, Rgb col) { b.line(p.x, p.y, q.x, q.y, t, col), b.line(p.x, p.y + t * 0.2, q.x, q.y + t * 0.2, t * 0.3, lit(col, 50), 0.6); };
        if (shared) tube({0.8, 0.36}, {1.2, 0.66}, 0.06, c), tube({1.18, 0.62}, head, 0.05, c);
        else tube({0.7, 0.76}, {1.19, 0.79}, 0.034, c), tube(bb, {1.21, 0.72}, 0.036, c);
        tube(bb, seat, 0.034, c), tube({ax, y}, bb, 0.022, c), tube({ax, y}, {0.7, 0.75}, 0.02, c), tube(head, {bx, y}, 0.03, shared ? metal : c);
        b.ring(ax, y, r + 0.025, 0.018, shared ? lit(c, -40) : Rgb{50, 50, 54}, 0.9), b.ring(bx, y, r + 0.025, 0.014, shared ? lit(c, -40) : Rgb{50, 50, 54}, 0.9); // mudguards
        tube(seat, {0.66, 0.93}, 0.024, metal), b.shape(0.5, 0.9, 0.84, 1.0, [&](double x, double q) { return Brush::seg(x, q, 0.57, 0.95, 0.77, 0.94) - 0.035 + (x - 0.57) * 0.06; }, [&](double, double) { return Rgb{32, 32, 34}; });
        tube(head, {1.17, 0.98}, 0.024, metal), tube({1.17, 0.98}, {1.06, 1.02}, 0.026, {36, 36, 40}), b.ring(bb.x, bb.y, 0.085, 0.022, {120, 122, 126}), tube(bb, {0.88, 0.15}, 0.022, {90, 92, 96}), b.line(0.84, 0.14, 0.95, 0.14, 0.026, {36, 36, 38});
        b.line(ax, y + 0.03, bb.x, bb.y + 0.08, 0.01, {60, 60, 62}), b.line(ax, y - 0.03, bb.x, bb.y - 0.08, 0.01, {60, 60, 62});
        if (shared) b.poly({{1.25, 0.72}, {1.58, 0.74}, {1.62, 1.0}, {1.22, 0.98}}, {70, 72, 76}), b.poly({{1.28, 0.75}, {1.55, 0.77}, {1.58, 0.97}, {1.25, 0.95}}, {120, 124, 128}); // its basket
        else b.line(0.2, 0.74, 0.62, 0.74, 0.02, {60, 60, 64});
        break;
    }
    case pScoot0:
    case pScoot1:
    case pScoot2: { // a small motorcycle from its right side, on its stand
        const Rgb c = std::array<Rgb, 3>{Rgb{176, 34, 38}, Rgb{212, 214, 212}, Rgb{38, 62, 104}}[static_cast<std::size_t>(pic - pScoot0)], dark{38, 38, 42};
        const double y = 0.235;
        b.poly({{0.28, 0.3}, {1.08, 0.22}, {1.12, 0.34}, {0.98, 0.42}, {0.34, 0.5}}, dark);                                         // its engine and floor
        wheel(b, 0.33, y, 0.235, 0.075, {130, 132, 136}, 3), wheel(b, 1.47, y, 0.235, 0.075, {130, 132, 136}, 3);
        b.poly({{0.12, 0.62}, {0.2, 0.74}, {0.86, 0.74}, {0.96, 0.6}, {0.98, 0.36}, {0.7, 0.36}, {0.52, 0.5}, {0.22, 0.5}}, c);                // its tail
        b.poly({{0.2, 0.7}, {0.3, 0.68}, {0.84, 0.68}, {0.84, 0.72}, {0.22, 0.735}}, lit(c, 40), 0.7);
        b.poly({{0.92, 0.3}, {1.22, 0.28}, {1.26, 0.36}, {0.96, 0.38}}, times(c, 0.8));
        b.poly({{1.16, 0.3}, {1.28, 0.32}, {1.36, 0.7}, {1.33, 0.95}, {1.24, 0.98}, {1.22, 0.7}}, c), b.line(1.27, 0.4, 1.33, 0.9, 0.018, lit(c, 46), 0.7); // its shield
        b.shape(1.2, 0.2, 1.75, 0.56, [&](double x, double q) { return (std::max)(std::fabs(std::hypot(x - 1.47, q - y) - 0.285) - 0.035, 0.36 - q); }, [&](double, double) { return c; });
        b.line(1.3, 0.72, 1.46, 0.26, 0.036, {110, 112, 116});
        b.shape(0.16, 0.7, 0.96, 0.86, [&](double x, double q) { return Brush::box(x, q, 0.17, 0.74, 0.92, 0.83 - (x < 0.55 ? 0 : (x - 0.55) * 0.12), 0.035); }, [&](double, double q) { return lit(Rgb{34, 34, 38}, (q - 0.76) * 200); }); // the seat
        b.line(1.31, 0.94, 1.24, 1.06, 0.04, dark), b.line(1.24, 1.05, 1.1, 1.08, 0.036, {26, 26, 28}), b.disc(1.37, 0.92, 0.05, {236, 236, 226}), b.line(1.24, 1.06, 1.27, 1.16, 0.012, {60, 60, 64}), b.disc(1.26, 1.16, 0.036, {60, 62, 66});
        b.rect(0.08, 0.56, 0.15, 0.62, {200, 40, 36}, 1, 0.012), b.line(0.12, 0.56, 0.06, 0.4, 0.03, dark), b.line(0.28, 0.3, 0.62, 0.3, 0.05, {150, 152, 154}), b.line(0.78, 0.3, 0.7, 0.03, 0.022, {90, 92, 96});
        if (pic == pScoot2) b.rect(0.04, 0.78, 0.36, 1.08, {48, 50, 54}, 1, 0.04), b.raised(0.05, 0.79, 0.35, 1.07, 0.012, 24); // a case behind
        break;
    }
    case pScootFront: { // the shield, the handlebar, its wheel
        const Rgb c{150, 152, 156}, dark{38, 38, 42};
        b.rect(0.315, 0.0, 0.405, 0.46, dark, 1, 0.03), b.poly({{0.2, 0.34}, {0.52, 0.34}, {0.58, 0.7}, {0.48, 0.98}, {0.24, 0.98}, {0.14, 0.7}}, c), b.poly({{0.24, 0.4}, {0.34, 0.36}, {0.34, 0.92}, {0.27, 0.92}}, lit(c, 40), 0.6);
        b.line(0.06, 1.03, 0.66, 1.03, 0.045, dark), b.disc(0.36, 0.88, 0.07, {238, 238, 228}), b.ring(0.36, 0.88, 0.07, 0.014, dark);
        for (const double x : {0.1, 0.62}) b.line(x, 1.03, x, 1.13, 0.012, dark), b.disc(x, 1.15, 0.042, {60, 62, 66});
        break;
    }
    case pRail: { // a panel of upright bars between two rails
        const Rgb c = k.of(Thing::rail).paint;
        for (double x = 0.075; x < W; x += 0.15) b.line(x, 0.1, x, 0.92, 0.024, c), b.line(x + 0.007, 0.1, x + 0.007, 0.92, 0.006, times(c, 0.72));
        for (const double y : {0.1, 0.78, 0.94}) b.rect(0, y - 0.022, W, y + 0.022, c), b.rect(0, y - 0.022, W, y - 0.012, times(c, 0.7));
        for (double x = 0.075; x < W; x += 0.3) b.disc(x + 0.075, 0.86, 0.03, k.cc == "CN" ? Rgb{52, 110, 170} : times(c, 0.85));
        break;
    }
    case pGrate: { // round a tree: two halves of cast iron
        const Rgb c{84, 80, 76};
        b.shape(0, 0, W, H, [](double, double) { return -1.0; }, [&](double x, double y) {
            const double r = std::hypot(x - 0.6, y - 0.6), a = std::atan2(y - 0.6, x - 0.6) / (2 * kPi) * 40, bar = std::fabs(a - std::floor(a) - 0.5);
            if (r < 0.2) return lit(Rgb{82, 66, 50}, (noise(static_cast<int>(x * 150), static_cast<int>(y * 150), 4) - 0.5) * 30);
            const bool open = r > 0.24 && r < 0.56 && std::fabs(r - 0.4) > 0.02 && bar < 0.27;
            return lit(open ? Rgb{38, 32, 28} : c, (noise(static_cast<int>(x * 150), static_cast<int>(y * 150), 5) - 0.5) * 16 + (open ? 0 : bar > 0.42 ? 14 : 0));
        });
        b.frame(0.01, 0.01, W - 0.01, H - 0.01, 0.02, {112, 108, 102}), b.line(0.6, 0, 0.6, 0.38, 0.012, {30, 28, 26}), b.line(0.6, 0.82, 0.6, H, 0.012, {30, 28, 26});
        break;
    }
    case pPitSoil:
        b.shape(0, 0, W, H, [](double, double) { return -1.0; }, [&](double x, double y) {
            return lit(between(Rgb{84, 66, 50}, Rgb{122, 100, 76}, cloud(x * 7, y * 7, 7)), (noise(static_cast<int>(x * 130), static_cast<int>(y * 130), 9) - 0.5) * 34 + (cloud(x * 30, y * 30, 8) - 0.5) * 24);
        });
        for (int i = 0; i < 900; ++i) { // weeds here and there, a few fallen leaves
            const double x = noise(i, 1, 10), y = noise(i, 2, 10), a = noise(i, 3, 10) * 2 * kPi, l = 0.012 + 0.03 * noise(i, 4, 10);
            if (cloud(x * 4, y * 4, 11) > 0.6) b.line(x, y, x + std::cos(a) * l, y + std::sin(a) * l, 0.008, between(Rgb{62, 84, 38}, Rgb{122, 144, 70}, noise(i, 5, 10)));
            else if (i % 26 == 0) b.line(x, y, x + std::cos(a) * 0.022, y + std::sin(a) * 0.022, 0.02, between(Rgb{150, 112, 58}, Rgb{120, 78, 44}, noise(i, 5, 10)));
        }
        break;
    case pPitPlants:
        leaves_on(b, [](double, double) { return -1.0; }, 12, {116, 150, 68}, {38, 60, 30});
        break;
    case pCoverRound:
    case pLid: { // cast iron in a ring, its pattern of studs
        const double m = W / 2;
        b.disc(m, m, m, {116, 112, 106}), b.disc(m, m, m - 0.035, {70, 67, 64});
        for (double x = m - 0.27; x < m + 0.27; x += 0.05)
            for (double y = m - 0.27; y < m + 0.27; y += 0.05)
                if (std::hypot(x - m, y - m) < m - 0.07) b.rect(x - 0.016, y - 0.016, x + 0.016, y + 0.016, {104, 100, 95}, 1, 0.005), b.line(x - 0.014, y + 0.014, x + 0.014, y + 0.014, 0.004, {150, 146, 140}, 0.7);
        b.ring(m, m, m - 0.045, 0.012, {40, 38, 36}), b.disc(m - 0.17, m, 0.02, {24, 23, 22}), b.disc(m + 0.17, m, 0.02, {24, 23, 22}), b.disc(m, m, 0.07, {88, 84, 80}), b.worn(0.9, 0);
        break;
    }
    case pCoverTelecom: // of concrete in iron frames, in two halves
        b.all({96, 93, 88});
        for (int i = 0; i < 2; ++i) b.rect(0.03 + i * 0.425, 0.03, 0.445 + i * 0.425, H - 0.03, {158, 154, 146}), b.raised(0.035 + i * 0.425, 0.035, 0.44 + i * 0.425, H - 0.035, 0.008, 22), b.disc(0.24 + i * 0.425, 0.1, 0.02, {50, 48, 46}), b.disc(0.24 + i * 0.425, H - 0.1, 0.02, {50, 48, 46});
        b.worn(1.4, 0);
        break;
    case pCoverWater:
        b.all({78, 76, 74}), b.rect(0.02, 0.02, W - 0.02, H - 0.02, {104, 102, 98}), b.raised(0.022, 0.022, W - 0.022, H - 0.022, 0.006, 26);
        for (double y = 0.05; y < H - 0.04; y += 0.03) if (y < 0.15 || y > 0.27) b.line(0.04, y, W - 0.04, y, 0.01, {70, 68, 66});
        b.text(0.035, 0.18, W - 0.035, 0.235, k.words.water, {150, 148, 142}), b.worn(1.0, 0);
        break;
    case pCoverGas: b.all({88, 86, 82}), b.disc(0.1, 0.1, 0.08, {64, 62, 60}), b.ring(0.1, 0.1, 0.075, 0.008, {130, 128, 122}), b.rect(0.085, 0.05, 0.115, 0.15, {110, 108, 102}), b.worn(1.0, 0); break;
    case pDrain: // by the kerb: bars over the dark
        b.all({104, 101, 97}), b.rect(0.03, 0.03, W - 0.03, H - 0.03, {20, 20, 21});
        for (double x = 0.055; x < W - 0.03; x += 0.052) b.line(x, 0.03, x, H - 0.03, 0.024, {86, 83, 80}), b.line(x - 0.006, 0.03, x - 0.006, H - 0.03, 0.006, {134, 130, 124});
        b.line(0.03, H / 2, W - 0.03, H / 2, 0.026, {92, 89, 85}), b.raised(0.01, 0.01, W - 0.01, H - 0.01, 0.014, 22), b.worn(1.1, 0);
        break;
    case pLidPair:
        b.all({98, 95, 90});
        for (int i = 0; i < 2; ++i) {
            const double x0 = 0.03 + i * 0.595, x1 = x0 + 0.585;
            b.rect(x0, 0.03, x1, H - 0.03, {72, 70, 67}), b.raised(x0, 0.03, x1, H - 0.03, 0.01, 24);
            for (double x = x0 + 0.06; x < x1 - 0.04; x += 0.07)
                for (double y = 0.09; y < H - 0.06; y += 0.07) b.line(x - 0.02, y - 0.02, x + 0.02, y + 0.02, 0.012, {106, 103, 98});
            b.disc(x0 + 0.1, H / 2, 0.02, {26, 25, 24}), b.disc(x1 - 0.1, H / 2, 0.02, {26, 25, 24});
        }
        b.worn(1.1, 0);
        break;
    case pLidCap: b.disc(0.11, 0.11, 0.108, {104, 101, 96}), b.disc(0.11, 0.11, 0.08, {66, 64, 62}), b.rect(0.095, 0.05, 0.125, 0.17, {96, 93, 88}); break;
    case pPatch:
    case pTrench: { // newer asphalt, its edges sealed
        const double in = 0.05;
        b.shape(0, 0, W, H, [&](double x, double y) { return Brush::box(x, y, in, in, W - in, H - in, 0.03) + (cloud(x * 9, y * 9, b.seed) - 0.5) * 0.045; }, [&](double x, double y) {
            const double e = -Brush::box(x, y, in, in, W - in, H - in, 0.03) - (cloud(x * 9, y * 9, b.seed) - 0.5) * 0.045;
            const double g = (noise(static_cast<int>(x * 90), static_cast<int>(y * 90), 21) - 0.5) * 26 + (cloud(x * 3, y * 3, 22) - 0.5) * 12;
            return lit(e < 0.045 ? Rgb{40, 40, 42} : Rgb{70, 70, 72}, g * (e < 0.045 ? 0.4 : 1));
        });
        break;
    }
    case pFruit:
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 2; ++j) goods(b, i * 0.45, j * 0.45, (i + 1) * 0.45, (j + 1) * 0.45, 0, static_cast<unsigned>(i * 3 + j * 5));
        break;
    case pSnacks:
        for (int i = 0; i < 3; ++i) goods(b, i * 0.6, 0, (i + 1) * 0.6, H, 1, static_cast<unsigned>(130 + i));
        break;
    case pCrate: b.all({150, 116, 74}), b.line(0, 0.09, W, 0.09, 0.02, {60, 44, 30}), b.line(0, 0.2, W, 0.2, 0.02, {60, 44, 30}), b.line(0, 0.31, W, 0.31, 0.016, {60, 44, 30}), b.rect(0, 0, 0.05, H, {130, 98, 62}), b.rect(W - 0.05, 0, W, H, {130, 98, 62}), b.worn(1.2, 0); break;
    case pTarp: // stripes from its top to its hem
        b.shape(0, 0, W, H, [](double, double) { return -1.0; }, [&](double x, double y) {
            const double a = x / 0.32;
            const Rgb c = k.of(Thing::stall).shape == 1 ? Rgb{52, 96, 150} : Rgb{196, 60, 48};
            return lit(a - std::floor(a) < 0.5 ? c : Rgb{232, 226, 210}, (cloud(x * 9, y * 5, 31) - 0.5) * 24 + (y / H - 0.5) * 16);
        });
        break;
    case pBush: leaves_on(b, [](double x, double y) { return (std::max)(std::hypot((x - 0.5) * 0.92, y - 0.42) - 0.38, -y); }, 41, {126, 156, 74}, {40, 62, 32}); break;
    case pHedge: leaves_on(b, [](double x, double y) { return Brush::box(x, y, 0.05, -0.1, 1.25, 0.4, 0.05); }, 47, {118, 148, 70}, {38, 60, 30}); break;
    case pFlowers: leaves_on(b, [](double x, double y) { return (std::max)(std::hypot((x - 0.5) * 0.55, y - 0.02) - 0.26, -y); }, 53, {120, 152, 70}, {44, 68, 34}, {214, 74, 96}); break;
    case pNews0:
    case pNews1:
    case pNews2: { // a box that gives a paper for a coin
        const Rgb c = std::array<Rgb, 3>{Rgb{40, 74, 140}, Rgb{196, 44, 40}, Rgb{222, 168, 40}}[static_cast<std::size_t>(pic - pNews0)];
        b.all(c), b.raised(0.012, 0.012, W - 0.012, H - 0.012, 0.012, 24);
        b.rect(0.05, 0.38, W - 0.05, 0.72, {50, 54, 58}, 1, 0.01), b.rect(0.08, 0.41, W - 0.08, 0.7, {228, 224, 212}), b.rect(0.1, 0.645, W - 0.12, 0.68, {30, 30, 34}), b.rect(0.1, 0.5, 0.25, 0.62, {120, 126, 132});
        for (int i = 0; i < 7; ++i) b.line(i < 4 ? 0.27 : 0.1, 0.615 - i * 0.028, W - 0.11, 0.615 - i * 0.028, 0.007, {90, 90, 94}, 0.8);
        b.poly({{0.05, 0.6}, {0.05, 0.68}, {0.2, 0.72}, {0.32, 0.72}}, white, 0.18), b.rect(W - 0.14, 0.76, W - 0.05, 0.87, steel, 1, 0.01), b.line(W - 0.1, 0.83, W - 0.09, 0.83, 0.016, black), b.line(0.12, 0.35, W - 0.12, 0.35, 0.022, steel);
        b.text(0.06, 0.78, W - 0.17, 0.85, k.words.papers, white), b.text(0.06, 0.16, W - 0.06, 0.25, k.words.papers, white);
        b.worn(0.9, 0.2);
        break;
    }
    case pCharger:
        b.all({234, 236, 234}), b.fade(0, 0.86, W, H, {52, 58, 66}, {38, 42, 50}), b.shine = 0.8, b.rect(0.07, 1.14, W - 0.07, 1.38, {60, 120, 170}, 1, 0.01), b.line(0.1, 1.32, 0.28, 1.32, 0.014, white), b.line(0.1, 1.27, 0.24, 1.27, 0.01, white), b.rect(0.1, 1.17, 0.32, 1.21, {80, 200, 120});
        b.shine = 1, b.rect(0.0, 0.82, W, 0.85, {70, 220, 130}), b.shine = 0, b.poly({{0.23, 0.72}, {0.13, 0.52}, {0.2, 0.53}, {0.17, 0.34}, {0.29, 0.56}, {0.21, 0.55}}, {60, 170, 100}), b.disc(0.31, 0.98, 0.05, {24, 26, 30}), b.ring(0.31, 0.98, 0.05, 0.01, steel), b.worn(0.4, 0.2);
        break;
    case pParcel: { // doors of three sizes, the screen in their middle
        const Rgb c = k.of(Thing::parcel).paint;
        b.all(times(c, 0.6));
        for (int i = 0; i < 6; ++i) {
            const double x0 = 0.03 + i * 0.44, x1 = x0 + 0.43;
            const int n = i == 2 ? 0 : i % 3 == 0 ? 5 : i % 3 == 1 ? 8 : 6;
            for (int j = 0; j < n; ++j) { const double y0 = 0.08 + j * 1.86 / n, y1 = 0.08 + (j + 1) * 1.86 / n - 0.012; b.rect(x0, y0, x1, y1, lit(c, noise(i, j, 9) * 10)), b.raised(x0 + 0.004, y0 + 0.004, x1 - 0.004, y1 - 0.004, 0.009, 24), b.disc(x1 - 0.04, (y0 + y1) / 2, 0.01, {60, 62, 66}); }
            if (n) continue;
            b.rect(x0, 0.08, x1, 1.93, {226, 226, 222}), b.shine = 0.8, b.rect(x0 + 0.07, 1.22, x1 - 0.07, 1.48, {70, 130, 180}, 1, 0.01), b.shine = 0, b.rect(x0 + 0.12, 1.06, x1 - 0.12, 1.12, {40, 42, 46}), b.rect(x0 + 0.1, 0.7, x1 - 0.1, 0.86, {60, 62, 66});
        }
        b.worn(0.5, 0.2);
        break;
    }
    default: // pStripe: red and white
        b.shape(0, 0, W, H, [](double, double) { return -1.0; }, [&](double x, double) { return static_cast<int>(x / 0.2) % 2 ? Rgb{232, 230, 222} : Rgb{192, 36, 34}; });
    }
}

// ---- the file ----
std::uint16_t to565(const double* c) {
    const auto q = [](double v, int n) { return static_cast<int>((std::clamp)(v, 0.0, 255.0) * n / 255.0 + 0.5); };
    return static_cast<std::uint16_t>(q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31));
}
void colour_block(const float* const (&t)[16], std::uint8_t* o) { // its two colours at the ends of their main axis; what is cut out does not count
    double mean[3]{}, n = 0;
    for (const float* q : t)
        if (q[3] > 0.1f) n += 1, mean[0] += q[0], mean[1] += q[1], mean[2] += q[2];
    double c[6]{};
    for (double& v : mean) v /= (std::max)(1.0, n);
    for (const float* q : t) {
        if (n > 0 && q[3] <= 0.1f) continue;
        const double d[3] = {q[0] - mean[0], q[1] - mean[1], q[2] - mean[2]};
        c[0] += d[0] * d[0], c[1] += d[0] * d[1], c[2] += d[0] * d[2], c[3] += d[1] * d[1], c[4] += d[1] * d[2], c[5] += d[2] * d[2];
    }
    double a[3] = {0.6, 0.7, 0.4};
    for (int i = 0; i < 6; ++i) {
        const double b[3] = {c[0] * a[0] + c[1] * a[1] + c[2] * a[2], c[1] * a[0] + c[3] * a[1] + c[4] * a[2], c[2] * a[0] + c[4] * a[1] + c[5] * a[2]}, l = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
        if (l < 1e-9) break;
        for (int q = 0; q < 3; ++q) a[q] = b[q] / l;
    }
    double lo = 0, hi = 0;
    const auto along = [&](const float* q) { return (q[0] - mean[0]) * a[0] + (q[1] - mean[1]) * a[1] + (q[2] - mean[2]) * a[2]; };
    for (const float* q : t)
        if (n <= 0 || q[3] > 0.1f) lo = (std::min)(lo, along(q)), hi = (std::max)(hi, along(q));
    const double e0[3] = {mean[0] + a[0] * hi, mean[1] + a[1] * hi, mean[2] + a[2] * hi}, e1[3] = {mean[0] + a[0] * lo, mean[1] + a[1] * lo, mean[2] + a[2] * lo};
    std::uint16_t c0 = to565(e0), c1 = to565(e1);
    const bool turned = c0 < c1;
    if (turned) std::swap(c0, c1);
    std::uint32_t pick = 0;
    for (int i = 0; i < 16; ++i) {
        int s = hi - lo < 1e-6 ? 0 : static_cast<int>((std::clamp)((hi - along(t[i])) / (hi - lo), 0.0, 1.0) * 3 + 0.5);
        if (turned) s = 3 - s;
        if (c0 == c1) s = 0;
        pick |= (s == 0 ? 0u : s == 3 ? 1u : static_cast<std::uint32_t>(s) + 1u) << (2 * i);
    }
    o[0] = static_cast<std::uint8_t>(c0 & 255), o[1] = static_cast<std::uint8_t>(c0 >> 8), o[2] = static_cast<std::uint8_t>(c1 & 255), o[3] = static_cast<std::uint8_t>(c1 >> 8);
    for (int i = 0; i < 4; ++i) o[4 + i] = static_cast<std::uint8_t>(pick >> (8 * i) & 255);
}
// DXT5 with its mipmaps. In the smaller ones the thin bars (Size::thin) are as thick to the eye as in the first.
bool save_cut(const fs::path& p, std::vector<float> f) {
    int w = kSheet, h = kSheet, levels = 1;
    while (w >> levels) ++levels;
    std::uint32_t hd[32]{};
    hd[0] = 0x20534444, hd[1] = 124, hd[2] = 0xA1007, hd[3] = static_cast<std::uint32_t>(h), hd[4] = static_cast<std::uint32_t>(w), hd[5] = static_cast<std::uint32_t>(w / 4 * (h / 4) * 16), hd[7] = static_cast<std::uint32_t>(levels);
    hd[19] = 32, hd[20] = 4, hd[21] = 0x35545844, hd[27] = 0x401008; // "DXT5"
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4 / 3 + 1024);
    std::vector<double> seen(kPics, 0);
    for (int level = 0;; ++level) {
        for (int k = 0; k < kPics && h >= 64; ++k) {
            if (!size_of(k).thin) continue;
            const Cell& c = cells()[static_cast<std::size_t>(k)];
            const int x0 = c.x >> level, y0 = c.y >> level, x1 = (c.x + c.w) >> level, y1 = (c.y + c.h) >> level;
            const auto share = [&](double by) {
                int n = 0;
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) n += f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + 3] * by >= 0.5;
                return static_cast<double>(n) / (std::max)(1, (y1 - y0) * (x1 - x0));
            };
            if (!level) {
                seen[static_cast<std::size_t>(k)] = share(1);
                continue;
            }
            double lo = 1, hi = 8;
            for (int t = 0; t < 9; ++t) {
                const double m = (lo + hi) / 2;
                (share(m) < seen[static_cast<std::size_t>(k)] ? lo : hi) = m;
            }
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    float& a = f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + 3];
                    a = (std::min)(1.f, a * static_cast<float>(hi));
                }
        }
        for (int by = 0; by < (std::max)(1, h / 4); ++by)
            for (int bx = 0; bx < (std::max)(1, w / 4); ++bx) {
                const float* t[16];
                std::uint64_t alpha = 0;
                for (int i = 0; i < 16; ++i) {
                    t[i] = &f[(static_cast<std::size_t>((std::min)(by * 4 + i / 4, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(bx * 4 + i % 4, w - 1))) * 4];
                    const int s = static_cast<int>((1 - (std::clamp)(static_cast<double>(t[i][3]), 0.0, 1.0)) * 7 + 0.5); // from 255 down to 0 in seven steps: 0 the first, 1 the last, 2..7 between
                    alpha |= static_cast<std::uint64_t>(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
                }
                std::uint8_t o[16] = {255, 0};
                for (int i = 0; i < 6; ++i) o[2 + i] = static_cast<std::uint8_t>(alpha >> (8 * i) & 255);
                colour_block(t, o + 8);
                out.insert(out.end(), o, o + 16);
            }
        if (w == 1) break;
        const int nw = w / 2, nh = h / 2;
        std::vector<float> g(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                float* o = &g[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4];
                for (int i = 0; i < 4; ++i) {
                    const float* q = &f[(static_cast<std::size_t>(y * 2 + i / 2) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x * 2 + i % 2)) * 4];
                    for (int c = 0; c < 4; ++c) o[c] += q[c] * 0.25f;
                }
            }
        f = std::move(g), w = nw, h = nh;
    }
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(hd), sizeof(hd)), o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(o);
}
// Round each picture its own edge goes on, and where it is cut out its colour does: no dark hems from afar
void hem(Sheet& s) {
    for (const Cell& c : cells()) {
        double sum[3]{}, n = 0;
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < c.w; ++x)
                if (const float* p = &s.px[(static_cast<std::size_t>(c.y + y) * kSheet + static_cast<std::size_t>(c.x + x)) * 4]; p[3] > 0.5f) sum[0] += p[0], sum[1] += p[1], sum[2] += p[2], n += 1;
        for (int y = -kPad; y < c.h + kPad; ++y)
            for (int x = -kPad; x < c.w + kPad; ++x) {
                const std::size_t to = static_cast<std::size_t>(c.y + y) * kSheet + static_cast<std::size_t>(c.x + x);
                float* p = &s.px[to * 4];
                if (x < 0 || y < 0 || x >= c.w || y >= c.h) {
                    const std::size_t from = static_cast<std::size_t>(c.y + (std::clamp)(y, 0, c.h - 1)) * kSheet + static_cast<std::size_t>(c.x + (std::clamp)(x, 0, c.w - 1));
                    std::copy_n(&s.px[from * 4], 4, p), std::copy_n(&s.glow[from * 3], 3, &s.glow[to * 3]);
                } else if (p[3] < 0.02f && n > 0)
                    for (int q = 0; q < 3; ++q) p[q] = static_cast<float>(sum[q] / n);
            }
    }
}
