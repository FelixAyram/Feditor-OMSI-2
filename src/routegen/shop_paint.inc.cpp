// Part of shop_fronts.cpp: the sheet of the shops' pictures, all of it drawn here: a window for each trade with what is sold there,
// the boards with its name in the place's words, doors, shutters, awnings, crates. Each picture is drawn twice as large in metres
// (y up), with how much of it shines at night beside each point's colour, so the day and the night are the same drawing.

namespace omsi::routegen {
namespace {

// ---- where each picture is on the sheet ----
struct Cell {
    int x = 0, y = 0, w = 0, h = 0;
};
constexpr int kShopSheetW = 4096, kShopSheetH = 2048;
constexpr double kWindowWide = 3.6, kWindowHigh = 2.25; // m a window's picture shows
constexpr int kSeconds = 7;                             // trades with a second window, after the first kTrades
constexpr Trade kSecond[kSeconds] = {Trade::restaurant, Trade::clothes, Trade::plain, Trade::grocer, Trade::cafe, Trade::hairdresser, Trade::gifts};
constexpr Cell window_cell(int i) { return {i % 8 * 512, i / 8 * 320, 512, 320}; }
constexpr Cell board_cell(int i) { return {i % 8 * 512, 1280 + i / 8 * 64, 512, 64}; } // two of each trade
enum DoorPic { kDoorSteel, kDoorDark, kDoorWood, kDoorPaint, kDoorSlide, kDoorEntry, kDoorOpen, kDoorPale, kDoorPics };
constexpr Cell door_cell(int i) { return {i * 128, 1728, 128, 288}; }
constexpr Cell shutter_cell(int i) { return {1024 + i * 256, 1728, 256, 288}; }
constexpr Cell upright_cell(int trade) { return {1536 + trade * 64, 1728, 64, 256}; }                          // (Asia)
constexpr Cell hang_cell(int trade) { return {1536 + (trade - 1) % 12 * 128, 1728 + (trade - 1) / 12 * 128, 128, 128}; } // (the others)
constexpr int kAwnings = 5;
constexpr Cell awning_cell(int i) { return {3136 + i * 128, 1728, 128, 128}; }
constexpr Cell kHedge{3776, 1728, 128, 128};
constexpr Cell chalk_cell(int i) { return {3904 + i * 96, 1728, 96, 128}; }
enum Tint { kSilver, kAnthracite, kWhite, kBlack, kOak, kWalnut, kGreen, kNavy, kMaroon, kCream, kTeal, kOchre, kTints };
constexpr Rgb kTintOf[kTints] = {{176, 180, 183}, {62, 66, 70}, {226, 226, 220}, {34, 34, 37}, {158, 112, 68}, {88, 58, 40}, {30, 68, 50}, {32, 46, 78}, {110, 32, 38}, {222, 210, 180}, {62, 112, 116}, {200, 146, 52}};
constexpr Cell tint_cell(int i) { return {3136 + i * 64, 1856, 64, 64}; }
constexpr Cell panel_cell(int i) { return {3136 + i * 64, 1920, 64, 64}; } // the same with a panel's mouldings
enum Stuff { kTableTop, kMarble, kWicker, kSlats, kClay, kZinc, kStuffs };
constexpr Cell stuff_cell(int i) { return {3904 + i % 3 * 64, 1856 + i / 3 * 64, 64, 64}; }
enum Crates { kFruit, kGreens, kWares, kBlooms, kCrates };
constexpr Cell crate_cell(int i) { return {1536 + i * 256, 1984, 256, 64}; }
constexpr Cell stone_cell(int i) { return {2560 + i * 256, 1984, 256, 64}; } // plinths: granite, dark granite, tiles, sandstone
enum Bits { kLantern, kBarber, kCross, kLamp, kVoid, kNoren, kBits = 8 };
constexpr Cell bit_cell(int i) { return {3584 + i * 64, 1984, 64, 64}; }
constexpr int kCloths = 12;
constexpr Rgb kClothOf[kCloths] = {{232, 224, 204}, {170, 40, 42}, {36, 88, 62}, {40, 62, 110}, {226, 226, 222}, {206, 160, 60}, {72, 74, 78}, {178, 92, 52}, {120, 40, 60}, {90, 130, 140}, {214, 120, 40}, {60, 44, 36}};
constexpr Cell cloth_cell(int i) { return {i * 32, 2016, 32, 32}; }

// ---- the brush ----
float grain(int x, int y, unsigned s) { // 0..1
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float cloud(double x, double y, unsigned s) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    return static_cast<float>((grain(x0, y0, s) * (1 - fx) + grain(x0 + 1, y0, s) * fx) * (1 - fy) + (grain(x0, y0 + 1, s) * (1 - fx) + grain(x0 + 1, y0 + 1, s) * fx) * fy);
}
Rgb mixed(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Rgb lit_by(Rgb a, float k) { return {a.r * k, a.g * k, a.b * k}; }

struct Dice {
    unsigned s = 1, n = 0;
    double operator()() { return grain(static_cast<int>(++n), 71, s); }
    double operator()(double a, double b) { return a + (b - a) * (*this)(); }
    int of(int k) { return (std::min)(k - 1, static_cast<int>((*this)() * k)); }
    Rgb of(const std::vector<Rgb>& v) { return v[static_cast<std::size_t>(of(static_cast<int>(v.size())))]; }
};

class Pad {
public:
    struct Px {
        Rgb c;
        float lit = 0, glass = 0;
    };
    const double W, H;
    const int w, h;
    float lit = 1, glass = 0; // of what is drawn from now on: how much of it is seen at night; is it behind glass?
    Pad(const Cell& c, double wide, double high, int fine = 2) : W(wide), H(high), w(c.w * fine), h(c.h * fine), fine_(fine), p_(static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {}

    template <class F> void each(double x0, double y0, double x1, double y1, F&& f) {
        const int a = (std::max)(0, static_cast<int>(std::ceil(x0 / W * w - 0.5))), b = (std::min)(w, static_cast<int>(std::ceil(x1 / W * w - 0.5)));
        const int c = (std::max)(0, static_cast<int>(std::ceil((H - y1) / H * h - 0.5))), d = (std::min)(h, static_cast<int>(std::ceil((H - y0) / H * h - 0.5)));
        for (int y = c; y < d; ++y)
            for (int x = a; x < b; ++x) f(p_[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)], (x + 0.5) / w * W, H - (y + 0.5) / h * H);
    }
    void dab(Px& q, Rgb c, float a = 1) const { q.c = mixed(q.c, c, a), q.lit += (lit - q.lit) * a, q.glass += (glass - q.glass) * a; }

    void rect(double x0, double y0, double x1, double y1, Rgb top, Rgb low, float a = 1) {
        each(x0, y0, x1, y1, [&](Px& q, double, double y) { dab(q, mixed(low, top, static_cast<float>((y - y0) / (y1 - y0))), a); });
    }
    void rect(double x0, double y0, double x1, double y1, Rgb c, float a = 1) { rect(x0, y0, x1, y1, c, c, a); }
    void soft_rect(double x0, double y0, double x1, double y1, double r, Rgb top, Rgb low, float a = 1) { // rounded corners
        each(x0, y0, x1, y1, [&](Px& q, double x, double y) {
            const double dx = (std::max)({x0 + r - x, x - (x1 - r), 0.0}), dy = (std::max)({y0 + r - y, y - (y1 - r), 0.0});
            if (dx * dx + dy * dy <= r * r) dab(q, mixed(low, top, static_cast<float>((y - y0) / (y1 - y0))), a);
        });
    }
    void oval(double cx, double cy, double rx, double ry, Rgb c, float round = 0.35f, float a = 1) { // round: how much light and shade on it
        each(cx - rx, cy - ry, cx + rx, cy + ry, [&](Px& q, double x, double y) {
            const double u = (x - cx) / rx, v = (y - cy) / ry, d = u * u + v * v;
            if (d > 1) return;
            const float k = 1.f + round * static_cast<float>(0.62 * v - 0.42 * u - 0.55 * d * d + 0.12);
            const float s = round > 0.3f ? static_cast<float>((std::max)(0.0, 1 - ((u + 0.36) * (u + 0.36) + (v - 0.42) * (v - 0.42)) * 9)) * round * 0.8f : 0.f;
            dab(q, mixed(lit_by(c, k), {255, 252, 240}, s), a);
        });
    }
    void ring(double cx, double cy, double rx, double ry, double t, Rgb c, float a = 1) {
        each(cx - rx, cy - ry, cx + rx, cy + ry, [&](Px& q, double x, double y) {
            const double u = (x - cx) / rx, v = (y - cy) / ry, i = (x - cx) / (rx - t), j = (y - cy) / (ry - t);
            if (u * u + v * v <= 1 && i * i + j * j >= 1) dab(q, lit_by(c, 1.f + 0.2f * static_cast<float>(v - u)), a);
        });
    }
    using Pt = std::pair<double, double>;
    void poly(const std::vector<Pt>& v, Rgb top, Rgb low, float a = 1) {
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (const auto& [x, y] : v) x0 = (std::min)(x0, x), x1 = (std::max)(x1, x), y0 = (std::min)(y0, y), y1 = (std::max)(y1, y);
        each(x0, y0, x1, y1, [&](Px& q, double x, double y) {
            bool in = false;
            for (std::size_t i = 0, j = v.size() - 1; i < v.size(); j = i++)
                if ((v[i].second > y) != (v[j].second > y) && x < (v[j].first - v[i].first) * (y - v[i].second) / (v[j].second - v[i].second) + v[i].first) in = !in;
            if (in) dab(q, mixed(low, top, static_cast<float>((y - y0) / (y1 - y0))), a);
        });
    }
    void poly(const std::vector<Pt>& v, Rgb c, float a = 1) { poly(v, c, c, a); }
    void line(double ax, double ay, double bx, double by, double t, Rgb c, float a = 1) { // t: half its width
        const double dx = bx - ax, dy = by - ay, l2 = (std::max)(1e-9, dx * dx + dy * dy);
        each((std::min)(ax, bx) - t, (std::min)(ay, by) - t, (std::max)(ax, bx) + t, (std::max)(ay, by) + t, [&](Px& q, double x, double y) {
            const double s = (std::clamp)(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0), ex = x - ax - dx * s, ey = y - ay - dy * s;
            if (ex * ex + ey * ey <= t * t) dab(q, c, a);
        });
    }
    void glow(double cx, double cy, double r, Rgb c, float k) { // light in the air
        each(cx - r, cy - r, cx + r, cy + r, [&](Px& q, double x, double y) {
            const double d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) / r;
            if (d >= 1) return;
            const float f = static_cast<float>((1 - d) * (1 - d)) * k;
            q.c = {q.c.r + c.r * f, q.c.g + c.g * f, q.c.b + c.b * f};
        });
    }
    void shade(double x0, double y0, double x1, double y1, float top, float low) {
        each(x0, y0, x1, y1, [&](Px& q, double, double y) { q.c = lit_by(q.c, low + (top - low) * static_cast<float>((y - y0) / (y1 - y0))); });
    }
    void speckle(double x0, double y0, double x1, double y1, float k, int size, unsigned s) {
        each(x0, y0, x1, y1, [&](Px& q, double x, double y) { q.c = lit_by(q.c, 1.f + k * (grain(static_cast<int>(x / W * w) / size, static_cast<int>(y / H * h) / size, s) - 0.5f)); });
    }
    void soften(int r) { // what is farther back is less sharp
        std::vector<Px> t(p_.size());
        for (int pass = 0; pass < 2; ++pass) {
            const int n = pass ? h : w, m = pass ? w : h;
            const auto at = [&](int i, int j) { return pass ? static_cast<std::size_t>(i) * static_cast<std::size_t>(w) + static_cast<std::size_t>(j) : static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i); };
            for (int j = 0; j < m; ++j)
                for (int i = 0; i < n; ++i) {
                    Rgb s{};
                    int k = 0;
                    for (int d = -r; d <= r; ++d)
                        if (i + d >= 0 && i + d < n) {
                            const Rgb c = p_[at(i + d, j)].c;
                            s = {s.r + c.r, s.g + c.g, s.b + c.b}, ++k;
                        }
                    t[at(i, j)] = p_[at(i, j)], t[at(i, j)].c = lit_by(s, 1.f / static_cast<float>(k));
                }
            p_.swap(t);
        }
    }
    // letters: a mask of ink laid into a box, their capitals' middle at its middle
    void print(double x0, double y0, double x1, double y1, const Image& ink, Rgb top, Rgb low, float a = 1) {
        if (!ink.ok()) return;
        each(x0, y0, x1, y1, [&](Px& q, double x, double y) {
            const double u = (x - x0) / (x1 - x0) * ink.w - 0.5, v = (y1 - y) / (y1 - y0) * ink.h - 0.5;
            const int i = static_cast<int>(std::floor(u)), j = static_cast<int>(std::floor(v));
            const float s = static_cast<float>(u - i), t = static_cast<float>(v - j);
            const float k = ((ink.at(i, j).g * (1 - s) + ink.at(i + 1, j).g * s) * (1 - t) + (ink.at(i, j + 1).g * (1 - s) + ink.at(i + 1, j + 1).g * s) * t) / 255.f;
            if (k > 0.02f) dab(q, mixed(low, top, static_cast<float>((y - y0) / (y1 - y0))), k * a);
        });
    }
    // onto the sheets, by day (glass shows the street too) and by night (only what shines)
    void lay(Image& day, Image& night, const Cell& c, unsigned seed) const {
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < c.w; ++x) {
                Rgb d{}, n{};
                for (int b = 0; b < fine_; ++b)
                    for (int a = 0; a < fine_; ++a) {
                        const Px& q = p_[static_cast<std::size_t>(y * fine_ + b) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x * fine_ + a)];
                        Rgb s = q.c;
                        if (q.glass > 0.01f) {
                            const double u = static_cast<double>(x) / c.w, v = 1 - static_cast<double>(y) / c.h, px = u * W, py = v * H;
                            // the houses across the street and the sky over them; a slanting pane of light
                            const double roofs = 0.52 + 0.16 * cloud(px * 1.3, 0.5, seed) + 0.05 * grain(static_cast<int>(px * 2.2), 3, seed);
                            const float sky = static_cast<float>((std::clamp)((v - roofs) / 0.05, 0.0, 1.0));
                            const Rgb seen = mixed({112, 118, 122}, mixed({206, 216, 224}, {158, 184, 208}, static_cast<float>(v)), sky);
                            double band = px * 0.62 + py * 0.5 + 0.9 * grain(5, 5, seed);
                            band -= std::floor(band);
                            const float k = 0.09f + 0.15f * sky + (band > 0.62 && band < 0.80 ? 0.07f : 0.f) + (band > 0.84 && band < 0.88 ? 0.05f : 0.f);
                            s = mixed(s, mixed(lit_by(s, 0.84f), seen, k), q.glass);
                        }
                        d = {d.r + s.r, d.g + s.g, d.b + s.b};
                        const float l = q.lit;
                        n = {n.r + q.c.r * l, n.g + q.c.g * l * 0.965f, n.b + q.c.b * l * 0.9f};
                    }
                const float k = 1.f / static_cast<float>(fine_ * fine_);
                const std::size_t to = (static_cast<std::size_t>(c.y + y) * static_cast<std::size_t>(day.w) + static_cast<std::size_t>(c.x + x)) * 3;
                const auto put = [&](Image& im, Rgb v) {
                    im.bgr[to] = static_cast<std::uint8_t>((std::clamp)(v.b * k + 0.5f, 0.f, 255.f)), im.bgr[to + 1] = static_cast<std::uint8_t>((std::clamp)(v.g * k + 0.5f, 0.f, 255.f)),
                             im.bgr[to + 2] = static_cast<std::uint8_t>((std::clamp)(v.r * k + 0.5f, 0.f, 255.f));
                };
                put(day, d), put(night, n);
            }
    }

private:
    int fine_;
    std::vector<Px> p_;
};

// ---- letters ----
// White on black, in a box that is `box` capitals high; wide: how many capitals wide it came out. face: a Windows font for Latin, Greek and
// Cyrillic letters; the others in what name_plates.hpp finds for them.
Image inked(const std::string& utf8, const wchar_t* face, int weight, bool italic, const std::string& cc, double& wide) {
    constexpr int kCap = 64, kHigh = 128;
    Image im;
    wide = 0;
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return im;
    std::wstring s(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), s.data(), n);
    const bool plain = std::all_of(s.begin(), s.end(), [](wchar_t c) { return c < 0x250 || (c >= 0x370 && c < 0x530) || (c >= 0x1E00 && c < 0x2000); });
    const auto cut = [&](Image from) { // to its ink, from side to side
        int a = from.w, b = -1;
        for (int y = 0; y < from.h; ++y)
            for (int x = 0; x < from.w; ++x)
                if (from.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(from.w) + static_cast<std::size_t>(x)) * 3 + 1] > 40) a = (std::min)(a, x), b = (std::max)(b, x);
        Image o;
        if (b < a) return o;
        o.w = b - a + 1, o.h = from.h, o.bgr.resize(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 3);
        for (int y = 0; y < o.h; ++y) std::copy_n(&from.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(from.w) + static_cast<std::size_t>(a)) * 3], static_cast<std::size_t>(o.w) * 3, &o.bgr[static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) * 3]);
        wide = static_cast<double>(o.w) / kCap;
        return o;
    };
    im.w = 1600, im.h = kHigh, im.bgr.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 3, 0);
    if (!plain || !face) {
        if (!fit_text(im, 4, (kHigh - kCap) / 2, im.w - 8, kCap, utf8, {255, 255, 255}, weight >= 600 ? Letters::bold : Letters::plain, -1, cc)) return {};
        return cut(std::move(im));
    }
    const HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return {};
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader), bi.bmiHeader.biWidth = im.w, bi.bmiHeader.biHeight = -im.h, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    bool ok = false;
    if (const HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); bm && bits) {
        const HGDIOBJ old = SelectObject(dc, bm);
        double px = kCap * 1.4;
        for (int pass = 0; pass < 2; ++pass) { // (its capitals measured, then written that high)
            const HFONT font = CreateFontW(-static_cast<int>(std::lround(px)), 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
            if (!font) break;
            const HGDIOBJ was = SelectObject(dc, font);
            GLYPHMETRICS g{};
            const MAT2 one{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
            const DWORD got = GetGlyphOutlineW(dc, L'H', GGO_METRICS, &g, 0, nullptr, &one);
            const double cap = got == GDI_ERROR || g.gmBlackBoxY == 0 ? px * 0.7 : static_cast<double>(g.gmBlackBoxY);
            if (pass == 0) px *= kCap / cap;
            else {
                SetBkMode(dc, TRANSPARENT), SetTextColor(dc, RGB(255, 255, 255)), SetTextAlign(dc, TA_BASELINE | TA_LEFT);
                std::memset(bits, 0, static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 4);
                TextOutW(dc, 24, kHigh / 2 + kCap / 2, s.c_str(), n);
                GdiFlush();
                const auto* b = static_cast<const std::uint8_t*>(bits);
                for (std::size_t i = 0; i < static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h); ++i) im.bgr[i * 3] = im.bgr[i * 3 + 1] = im.bgr[i * 3 + 2] = b[i * 4 + 1];
                ok = true;
            }
            SelectObject(dc, was), DeleteObject(font);
        }
        SelectObject(dc, old), DeleteObject(bm);
    }
    DeleteDC(dc);
    return ok ? cut(std::move(im)) : Image{};
}
// Laid with its capitals `cap` high about (cx, cy), no wider than `most`
void written(Pad& p, const Image& ink, double wide, double cx, double cy, double cap, double most, Rgb top, Rgb low, float a = 1) {
    if (!ink.ok()) return;
    double kx = 1, ky = 1;
    if (wide * cap > most) kx = most / (wide * cap), ky = (std::max)(kx, (std::min)(1.0, kx / 0.72));
    p.print(cx - wide * cap * kx * 0.5, cy - cap * ky, cx + wide * cap * kx * 0.5, cy + cap * ky, ink, top, low, a);
}

#include "routegen/shop_scenes.inc.cpp"

// ---- the boards ----
struct BoardLook {
    Rgb ground, ink;
    int tint = kWhite;    // its frame and its door go with it
    bool shines = false;  // lit from inside (else only its letters are, or a lamp over it)
    const wchar_t* face = L"Segoe UI";
    int weight = 700;
    bool italic = false, capital = false;
};
// The two looks a trade's board has in a country
BoardLook board_look(const ShopStyle& s, Trade t, int which) {
    BoardLook b;
    const Rgb white{244, 243, 238}, cream{238, 224, 186}, gold{222, 184, 96}, black{36, 36, 38};
    const int i = static_cast<int>(t);
    const unsigned h = static_cast<unsigned>(i * 2 + which);
    const auto look = [&](Rgb g, Rgb k, int tint) { b.ground = g, b.ink = k, b.tint = tint; };
    static const wchar_t* const kFaces[] = {L"Segoe UI", L"Trebuchet MS", L"Verdana", L"Arial", L"Tahoma", L"Franklin Gothic Medium"};
    b.face = kFaces[grain(static_cast<int>(h), 1, 5) * 5.99f < 5.99f ? static_cast<int>(grain(static_cast<int>(h), 1, 5) * 5.99f) : 0];
    if (s.kind == ShopStyle::british || s.kind == ShopStyle::french) { // painted wood, letters of gold
        static constexpr int kBoth[] = {kGreen, kNavy, kMaroon, kBlack, kTeal, kWalnut, kCream, kAnthracite};
        const int k = kBoth[(h * 5 + h / 8) % 8];
        look(kTintOf[k], k == kCream ? Rgb{60, 44, 36} : h % 3 == 0 ? white : h % 3 == 1 ? gold : cream, k);
        static const wchar_t* const kSerif[] = {L"Georgia", L"Times New Roman", L"Palatino Linotype", L"Book Antiqua", L"Segoe UI"};
        b.face = kSerif[(h + h / 5) % 5], b.weight = h % 4 == 0 ? 400 : 700, b.italic = h % 7 == 3, b.capital = h % 3 != 1;
        if (t == Trade::pharmacy) look({22, 104, 66}, white, kGreen);
        if (t == Trade::fast_food && which) look({186, 32, 34}, white, kAnthracite), b.face = L"Franklin Gothic Medium", b.shines = true;
        if (t == Trade::bank) look(kTintOf[kAnthracite], white, kAnthracite), b.face = L"Segoe UI";
        return b;
    }
    if (s.kind == ShopStyle::north) { // letters of one colour on a quiet ground
        static constexpr Rgb kInks[] = {{176, 34, 36}, {30, 74, 132}, {40, 40, 44}, {28, 104, 70}, {190, 92, 26}, {96, 34, 62}};
        if (which == 0) look(h % 4 == 0 ? Rgb{214, 212, 204} : white, kInks[(h / 2) % 6], h % 4 == 0 ? kSilver : kWhite);
        else look(h % 3 == 0 ? kTintOf[kAnthracite] : h % 3 == 1 ? Rgb{84, 60, 46} : Rgb{52, 78, 84}, white, h % 3 == 1 ? kWalnut : kAnthracite);
        if (t == Trade::pharmacy) look(white, {200, 22, 34}, which ? kAnthracite : kSilver);
        if (t == Trade::bakery) look(which ? Rgb{120, 66, 34} : cream, which ? cream : Rgb{120, 60, 28}, which ? kWalnut : kSilver);
        if (t == Trade::fast_food) look(which ? Rgb{186, 30, 32} : Rgb{232, 178, 40}, which ? white : Rgb{150, 26, 28}, kAnthracite), b.shines = true;
        b.weight = 600;
        return b;
    }
    // elsewhere a trade's own colours, bright where the country likes them so
    static constexpr struct {
        Rgb a, b;
    } kOf[kTrades] = {{{70, 84, 98}, {150, 156, 160}}, {{12, 134, 74}, {240, 242, 240}}, {{140, 76, 32}, {222, 164, 70}}, {{74, 48, 36}, {36, 78, 72}}, {{150, 30, 32}, {44, 40, 38}}, {{30, 32, 44}, {112, 58, 26}}, {{46, 126, 52}, {214, 62, 38}}, {{206, 34, 36}, {20, 92, 168}},
                    {{38, 38, 42}, {196, 60, 108}}, {{116, 62, 38}, {42, 66, 112}}, {{118, 54, 120}, {34, 34, 38}}, {{226, 126, 24}, {30, 82, 146}}, {{18, 58, 112}, {150, 24, 40}}, {{222, 170, 30}, {24, 98, 158}}, {{24, 112, 188}, {96, 46, 146}}, {{44, 92, 84}, {158, 44, 40}},
                    {{98, 72, 52}, {48, 54, 60}}, {{24, 120, 142}, {40, 46, 52}}, {{66, 120, 62}, {150, 60, 98}}, {{26, 62, 116}, {204, 48, 34}}, {{206, 38, 30}, {236, 172, 32}}, {{170, 28, 32}, {240, 238, 232}}, {{232, 120, 150}, {84, 178, 190}}, {{40, 130, 186}, {78, 156, 140}}, {{176, 60, 120}, {234, 150, 46}}};
    look(which ? kOf[i].b : kOf[i].a, white, kSilver);
    const float light = b.ground.r * 0.3f + b.ground.g * 0.59f + b.ground.b * 0.11f;
    if (light > 165) b.ink = t == Trade::pharmacy ? Rgb{12, 126, 70} : t == Trade::butcher ? Rgb{170, 26, 30} : black;
    else if (h % 5 == 2) b.ink = {250, 214, 80};
    b.tint = light > 165 ? kWhite : h % 4 == 0 ? kAnthracite : h % 4 == 1 ? kSilver : h % 4 == 2 ? kWhite : kBlack;
    b.capital = h % 3 != 2;
    b.shines = h % 4 != 3;
    if (s.kind == ShopStyle::south || s.kind == ShopStyle::east || s.kind == ShopStyle::america) b.ground = mixed(b.ground, {90, 86, 82}, 0.16f), b.shines = h % 5 < 2;
    if (s.kind == ShopStyle::south && h % 4 == 1) b.face = L"Georgia";
    if (s.asian() || s.kind == ShopStyle::tropics || s.kind == ShopStyle::india || s.kind == ShopStyle::arab) {
        b.shines = true, b.weight = 800, b.capital = s.kind == ShopStyle::tropics || s.kind == ShopStyle::india;
        if (s.kind == ShopStyle::china && (t == Trade::restaurant || t == Trade::fast_food)) look(which ? Rgb{112, 24, 20} : Rgb{204, 30, 26}, {252, 218, 96}, which ? kWalnut : kMaroon);
        if (s.kind == ShopStyle::japan && which) look(t == Trade::restaurant || t == Trade::bar || t == Trade::bakery ? Rgb{54, 40, 32} : Rgb{238, 236, 228}, t == Trade::restaurant || t == Trade::bar || t == Trade::bakery ? cream : kOf[i].a, t == Trade::restaurant || t == Trade::bar ? kWalnut : kSilver);
        if (s.kind == ShopStyle::korea && which) look({240, 240, 236}, light > 165 ? black : lit_by(kOf[i].b, 0.9f), kWhite);
    }
    return b;
}
// How much of a board's picture its words may take, m to a board one metre high
double board_words(const ShopStyle& s) { return s.asian() ? 3.4 : 6.2; }

void draw_board(Image& day, Image& night, const ShopStyle& s, Trade t, int which) {
    const Cell c = board_cell(static_cast<int>(t) * 2 + which);
    Pad p(c, 8, 1);
    const BoardLook b = board_look(s, t, which);
    const float dim = b.shines ? 0.88f : s.kind == ShopStyle::british || s.kind == ShopStyle::french ? 0.34f : 0.1f, ink = b.shines ? 1.f : 0.9f;
    p.lit = dim;
    p.rect(0, 0, 8, 1, lit_by(b.ground, 1.07f), lit_by(b.ground, 0.93f));
    if (b.shines) { // a box of light: brighter in its middle, a frame of metal round it
        p.each(0, 0, 8, 1, [&](Pad::Px& q, double x, double y) { q.c = lit_by(q.c, 0.94f + 0.1f * static_cast<float>(1 - 4 * (y - 0.5) * (y - 0.5)) + 0.02f * static_cast<float>(std::sin(x * 9.4))); });
        p.lit = 0.05f;
        for (const double y : {0.0, 0.955}) p.rect(0, y, 8, y + 0.045, lit_by(kTintOf[b.tint == kWhite ? kSilver : b.tint], 0.9f), lit_by(kTintOf[b.tint == kWhite ? kSilver : b.tint], 0.7f));
    } else if (s.kind == ShopStyle::british || s.kind == ShopStyle::french) { // a line of the letters' colour
        for (const double y : {0.09, 0.89}) p.rect(0, y, 8, y + 0.022, b.ink, 0.75f);
        p.shade(0, 0, 8, 0.06, 1.f, 0.7f), p.shade(0, 0.94, 8, 1, 1.15f, 1.f);
    } else p.shade(0, 0, 8, 0.05, 1.f, 0.72f), p.shade(0, 0.95, 8, 1, 1.12f, 1.f);
    const std::string word = shop_word(t, s.lang);
    double wide = 0;
    const Image w = inked(b.capital ? capitals(word, s.cc) : word, b.face, b.weight, b.italic, s.cc, wide);
    if (!w.ok()) return p.lay(day, night, c, 3); // (offices: the plain board)
    const double cap = s.asian() ? 0.6 : s.kind == ShopStyle::north ? 0.46 : 0.5, most = board_words(s) - 0.3, mid = b.capital || !s.asian() ? 0.5 : 0.5;
    const bool sign = t != Trade::plain && !s.asian() && which == 1 && (wide * cap < most - 1.6) && s.kind != ShopStyle::british; // (its own little picture beside it)
    const double cx = sign ? 4.42 : 4.0;
    p.lit = 0;
    written(p, w, wide, cx + 0.022, mid - 0.034, cap, most, {0, 0, 0}, {0, 0, 0}, b.shines ? 0.16f : 0.42f); // (they stand out: a shadow)
    p.lit = ink;
    written(p, w, wide, cx, mid, cap, most, b.ink, lit_by(b.ink, 0.93f));
    if (sign) {
        const double r = 0.31, x = cx - (std::min)(wide * cap, most) * 0.5 - 0.22 - r;
        p.oval(x, mid, r, r, b.ink, 0.f);
        draw_mark(p, t, x, mid, r * 0.78, b.ground, b.ink);
    }
    p.lay(day, night, c, 3);
}

// Asia: the characters one under the other, lit from inside
void draw_upright(Image& day, Image& night, const ShopStyle& s, Trade t) {
    const Cell c = upright_cell(static_cast<int>(t));
    Pad p(c, 1, 4);
    const BoardLook b = board_look(s, t, static_cast<int>(t) % 2);
    p.lit = 0.05f, p.rect(0, 0, 1, 4, {190, 192, 194}, {150, 152, 156});
    p.lit = 0.9f, p.soft_rect(0.05, 0.05, 0.95, 3.95, 0.06, lit_by(b.ground, 1.06f), lit_by(b.ground, 0.96f));
    const std::string word = shop_word(t, s.lang);
    std::vector<std::string> each;
    for (std::size_t i = 0; i < word.size();) {
        std::size_t n = 1;
        while (i + n < word.size() && (static_cast<unsigned char>(word[i + n]) & 0xC0) == 0x80) ++n;
        if (word.compare(i, n, "ー") == 0) each.push_back("丨"); // (upright, that one is a line down)
        else if (word[i] != ' ') each.push_back(word.substr(i, n));
        i += n;
    }
    p.lit = 1;
    const double step = each.empty() ? 1 : (std::min)(0.95, 3.6 / static_cast<double>(each.size())), from = 2 + step * static_cast<double>(each.size()) * 0.5;
    for (std::size_t i = 0; i < each.size(); ++i) {
        double wide = 0;
        const Image w = inked(each[i], nullptr, 800, false, s.cc, wide);
        written(p, w, wide, 0.5, from - step * (static_cast<double>(i) + 0.5), step * 0.66, 0.8, b.ink, b.ink);
    }
    p.lay(day, night, c, 3);
}
// The small sign that stands out of the wall: the trade's picture
void draw_hang(Image& day, Image& night, const ShopStyle& s, Trade t) {
    const Cell c = hang_cell(static_cast<int>(t));
    Pad p(c, 1, 1);
    const BoardLook b = board_look(s, t, 0);
    const bool wood = s.kind == ShopStyle::british || s.kind == ShopStyle::french;
    p.lit = 0.05f, p.rect(0, 0, 1, 1, wood ? lit_by(b.ink, 0.9f) : Rgb{198, 200, 202}, wood ? lit_by(b.ink, 0.7f) : Rgb{160, 162, 166});
    p.lit = wood ? 0.4f : 0.95f;
    p.rect(0.05, 0.05, 0.95, 0.95, lit_by(b.ground, 1.05f), lit_by(b.ground, 0.95f));
    p.lit = wood ? 0.6f : 1.f;
    draw_mark(p, t, 0.5, 0.5, 0.36, b.ink, b.ground);
    p.lay(day, night, c, 3);
}

// ---- doors, shutters and the rest ----
void draw_door(Image& day, Image& night, const ShopStyle& s, int i) {
    const Cell c = door_cell(i);
    Pad p(c, 1, 2.25);
    Dice r{static_cast<unsigned>(i) + 40u};
    const Rgb frame = i == kDoorSteel || i == kDoorSlide ? kTintOf[kSilver] : i == kDoorDark ? kTintOf[kAnthracite] : i == kDoorWood ? kTintOf[kOak] : i == kDoorPaint ? (s.kind == ShopStyle::british || s.kind == ShopStyle::french ? kTintOf[kGreen] : kTintOf[kMaroon]) : i == kDoorEntry ? Rgb{74, 52, 38} : i == kDoorPale ? kTintOf[kWhite] : Rgb{60, 58, 56};
    const auto bars = [&](double x0, double y0, double x1, double y1, double t) { // a leaf's frame, the light on its upper and left edges
        p.lit = 0.03f, p.glass = 0;
        p.rect(x0, y0, x1, y1, lit_by(frame, 1.05f), lit_by(frame, 0.85f));
        p.rect(x0, y0, x0 + 0.012, y1, lit_by(frame, 1.3f)), p.rect(x1 - 0.014, y0, x1, y1, lit_by(frame, 0.55f)), p.rect(x0, y1 - 0.012, x1, y1, lit_by(frame, 1.3f));
        p.rect(x0 + t - 0.01, y0 + t - 0.01, x1 - t + 0.01, y1 - t + 0.01, lit_by(frame, 0.5f));
    };
    const auto inside = [&](double x0, double y0, double x1, double y1) { // the shop behind it
        p.lit = 0.92f, p.glass = 1;
        p.rect(x0, y0, x1, y1, {176, 166, 148}, {78, 70, 62});
        const double mid = y0 + (y1 - y0) * 0.36;
        p.rect(x0, y0, x1, mid, {112, 98, 82}, {74, 66, 58});
        for (int k = 0; k < 4; ++k) p.rect(x0, mid + (y1 - mid) * (0.12 + 0.17 * k), x1, mid + (y1 - mid) * (0.14 + 0.17 * k), {96, 78, 60});
        for (int k = 0; k < 26; ++k) {
            const double x = r(x0, x1 - 0.05), y = mid + (y1 - mid) * (0.14 + 0.17 * r.of(4));
            p.rect(x, y, x + r(0.03, 0.07), y + r(0.05, 0.13), lit_by({r(120, 226) > 170 ? 210.f : 150.f, static_cast<float>(r(90, 190)), static_cast<float>(r(60, 170))}, 0.85f));
        }
        p.rect(x0, y1 - 0.13, x1, y1 - 0.1, {250, 244, 226});
        p.glow((x0 + x1) * 0.5, y1 - 0.12, 0.6, {255, 236, 196}, 0.28f);
        p.soften(2);
    };
    p.lit = 0.02f, p.rect(0, 0, 1, 2.25, lit_by(frame, 0.9f), lit_by(frame, 0.75f));
    if (i == kDoorOpen) { // nobody shuts it: the shop itself, a mat before it
        inside(0, 0, 1, 2.25);
        p.lit = 0.02f, p.glass = 0;
        p.poly({{0, 0}, {0.17, 0.1}, {0.17, 2.1}, {0, 2.25}}, {96, 92, 88}, {58, 56, 54});
        p.rect(0.165, 0.1, 0.18, 2.1, {168, 166, 160});
        p.lit = 0.4f, p.poly({{0.2, 0}, {0.98, 0}, {0.86, 0.13}, {0.32, 0.13}}, {82, 60, 48}, {60, 44, 36});
        p.lay(day, night, c, 9);
        return;
    }
    if (i == kDoorEntry) { // the way in to the flats: two leaves of wood under a fanlight, the bells beside them
        for (const double x : {0.05, 0.505}) {
            bars(x, 0.03, x + 0.445, 1.82, 0.05);
            p.lit = 0.02f, p.rect(x + 0.05, 0.08, x + 0.395, 0.62, lit_by(frame, 0.95f), lit_by(frame, 0.75f));
            p.rect(x + 0.09, 0.13, x + 0.355, 0.57, lit_by(frame, 1.25f), lit_by(frame, 0.95f));
            p.lit = 0.5f, p.glass = 1, p.rect(x + 0.06, 0.7, x + 0.385, 1.75, {120, 112, 96}, {58, 54, 50});
            p.lit = 0.02f, p.glass = 0;
            for (int k = 1; k < 5; ++k) p.line(x + 0.06 + 0.065 * k, 0.7, x + 0.06 + 0.065 * k, 1.75, 0.007, {26, 26, 28});
            for (const double y : {0.95, 1.5}) p.ring(x + 0.2225, y, 0.1, 0.1, 0.014, {26, 26, 28});
        }
        p.lit = 0.6f, p.glass = 1, p.rect(0.06, 1.89, 0.94, 2.2, {190, 170, 128}, {150, 128, 92});
        p.lit = 0.02f, p.glass = 0;
        for (int k = 1; k < 6; ++k) p.line(0.06 + 0.146 * k, 1.89, 0.06 + 0.146 * k, 2.2, 0.008, {30, 28, 28});
        p.oval(0.47, 1.0, 0.018, 0.018, {212, 176, 92}), p.oval(0.53, 1.0, 0.018, 0.018, {212, 176, 92});
        p.lay(day, night, c, 9);
        return;
    }
    const bool wood = i == kDoorWood || i == kDoorPaint;
    if (i == kDoorSlide) { // half of a pair: no handle, a strip across so that nobody walks into it
        bars(0.01, 0.01, 0.99, 2.24, 0.045), inside(0.055, 0.055, 0.945, 2.195);
        p.lit = 0.5f, p.glass = 0.3f;
        for (int k = 0; k < 9; ++k) p.oval(0.13 + 0.093 * k, 1.05, 0.025, 0.025, {236, 238, 238}, 0.f, 0.8f), p.oval(0.13 + 0.093 * k, 1.5, 0.025, 0.025, {236, 238, 238}, 0.f, 0.8f);
        p.lay(day, night, c, 9);
        return;
    }
    const double low = wood ? 0.66 : 0.12;
    bars(0.03, 0.02, 0.97, 2.04, wood ? 0.12 : 0.075), inside(wood ? 0.15 : 0.105, low, wood ? 0.85 : 0.895, 1.95);
    bars(0.03, 2.07, 0.97, 2.24, 0.035), inside(0.075, 2.105, 0.925, 2.205); // (over the leaf)
    p.lit = 0.03f, p.glass = 0;
    if (wood) {
        p.rect(0.15, 0.14, 0.85, 0.56, lit_by(frame, 0.7f)), p.rect(0.17, 0.155, 0.84, 0.545, lit_by(frame, 1.2f), lit_by(frame, 0.95f));
        p.line(0.5, 0.66, 0.5, 1.95, 0.014, lit_by(frame, 0.95f)), p.line(0.15, 1.36, 0.85, 1.36, 0.014, lit_by(frame, 0.95f));
        p.line(0.89, 0.92, 0.89, 1.18, 0.014, {208, 172, 88});
    } else p.line(0.845, 0.72, 0.845, 1.5, 0.017, {120, 122, 124}), p.line(0.84, 0.72, 0.84, 1.5, 0.008, {236, 238, 240});
    p.lit = 0.75f, p.rect(0.36, 1.4, 0.62, 1.58, {244, 242, 236}), p.rect(0.39, 1.51, 0.59, 1.55, {180, 40, 40}), p.rect(0.39, 1.44, 0.55, 1.455, {120, 120, 120}), p.rect(0.39, 1.475, 0.57, 1.49, {120, 120, 120}); // (when it is open)
    p.lay(day, night, c, 9);
}

void draw_rest(Image& day, Image& night, const ShopStyle& s) {
    const auto flat = [&](const Cell& c, double wide, double high, float lit, auto&& f) {
        Pad p(c, wide, high);
        p.lit = lit;
        f(p);
        p.lay(day, night, c, 5);
    };
    for (int i = 0; i < 2; ++i) // shutters: slats and what the rain leaves on them; of the second one one sees in through its links
        flat(shutter_cell(i), 2.5, 2.8, 0.f, [&](Pad& p) {
            const Rgb c = i ? Rgb{136, 138, 140} : s.kind == ShopStyle::latin || s.kind == ShopStyle::africa ? Rgb{112, 122, 128} : Rgb{150, 153, 155};
            p.each(0, 0, 2.5, 2.8, [&](Pad::Px& q, double x, double y) {
                const double v = y / 0.085 - std::floor(y / 0.085);
                float k = 0.78f + 0.34f * static_cast<float>(std::sin(v * 3.14159));
                if (v < 0.12) k *= 0.6f;
                k *= 0.88f + 0.2f * cloud(x * 5, y * 0.7, 31u + static_cast<unsigned>(i)) - 0.1f * static_cast<float>((std::max)(0.0, 0.5 - y));
                p.dab(q, lit_by(c, k));
            });
            if (i == 1) { // links: the shop behind them
                p.lit = 0.55f;
                p.each(0.05, 0.25, 2.45, 2.75, [&](Pad::Px& q, double x, double y) {
                    const double u = x / 0.14 - std::floor(x / 0.14), row = std::floor(y / 0.085), v = y / 0.085 - row;
                    const double w = (static_cast<int>(row) % 2 ? u + 0.5 - std::floor(u + 0.5) : u);
                    if (w > 0.2 && w < 0.8 && v > 0.32 && v < 0.78) p.dab(q, {84, 74, 60});
                });
            }
            p.lit = 0, p.rect(0, 0, 2.5, 0.09, {92, 94, 96}, {58, 60, 62});
            p.line(1.1, 0.13, 1.4, 0.13, 0.014, {40, 40, 42});
        });
    static constexpr int kStripes[kAwnings][2] = {{4, 1}, {4, 2}, {0, 8}, {6, 6}, {3, 3}};
    for (int i = 0; i < kAwnings; ++i) // cloth, its upper edge at the wall
        flat(awning_cell(i), 1, 1, 0.1f, [&](Pad& p) {
            p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) {
                const Rgb c = kClothOf[kStripes[i][static_cast<int>(x * 8) % 2]];
                p.dab(q, lit_by(c, 0.9f + 0.16f * static_cast<float>(y) + 0.06f * (cloud(x * 14, y * 3, 77u + static_cast<unsigned>(i)) - 0.5f)));
            });
            p.shade(0, 0, 1, 0.02, 0.8f, 0.7f);
        });
    flat(kHedge, 1, 1, 0.02f, [&](Pad& p) {
        Dice r{12};
        p.rect(0, 0, 1, 1, {30, 48, 26});
        for (int k = 0; k < 900; ++k) {
            const double x = r(), y = r(), a = r(0, 3.1416), t = r(0.018, 0.034);
            const float l = static_cast<float>(r(0.55, 1.25));
            const Rgb c = lit_by(k % 5 == 0 ? Rgb{110, 140, 62} : Rgb{66, 104, 46}, l);
            p.poly({{x + std::cos(a) * t * 1.6, y + std::sin(a) * t * 1.6}, {x - std::sin(a) * t * 0.7, y + std::cos(a) * t * 0.7}, {x - std::cos(a) * t * 1.6, y - std::sin(a) * t * 1.6}, {x + std::sin(a) * t * 0.7, y - std::cos(a) * t * 0.7}}, c);
        }
    });
    for (int i = 0; i < 2; ++i) // a slate with what there is today, in a hand nobody can read from the bus
        flat(chalk_cell(i), 0.6, 0.8, 0.12f, [&](Pad& p) {
            Dice r{static_cast<unsigned>(i) + 3u};
            p.rect(0, 0, 0.6, 0.8, {150, 106, 66}, {128, 88, 54}), p.rect(0.04, 0.04, 0.56, 0.76, {48, 52, 50}, {40, 43, 42});
            const Rgb chalk{226, 226, 216};
            const auto scrawl = [&](double x0, double x1, double y, double tall, Rgb c) {
                double x = x0, py = y;
                while (x < x1) {
                    const double nx = x + r(0.008, 0.018), ny = y + r(-0.5, 0.5) * tall;
                    p.line(x, py, nx, ny, 0.003, c), x = nx, py = ny;
                    if (r() < 0.12) x += 0.02;
                }
            };
            scrawl(0.14, 0.46, 0.68, 0.055, i ? Rgb{240, 206, 110} : chalk);
            p.line(0.12, 0.62, 0.48, 0.625, 0.003, chalk);
            for (int k = 0; k < 6; ++k) scrawl(0.08, r(0.3, 0.4), 0.55 - 0.08 * k, 0.026, chalk), scrawl(0.46, 0.52, 0.55 - 0.08 * k, 0.026, {240, 206, 110});
            if (i) p.ring(0.3, 0.12, 0.05, 0.04, 0.006, chalk), p.line(0.25, 0.08, 0.35, 0.08, 0.003, chalk);
        });
    for (int i = 0; i < kTints; ++i) {
        const Rgb c = kTintOf[i];
        const bool grown = i == kOak || i == kWalnut;
        const auto ground = [&](Pad& p) {
            p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) { p.dab(q, lit_by(c, 0.97f + 0.05f * static_cast<float>(y) + (grown ? 0.22f * (cloud(x * 26, y * 1.6, 9u + static_cast<unsigned>(i)) - 0.5f) : 0.05f * (cloud(x * 6, y * 6, 9) - 0.5f)))); });
        };
        flat(tint_cell(i), 1, 1, 0.02f, ground);
        flat(panel_cell(i), 1, 1, 0.02f, [&](Pad& p) {
            ground(p);
            p.poly({{0.1, 0.9}, {0.9, 0.9}, {0.84, 0.84}, {0.16, 0.84}}, lit_by(c, 0.62f)), p.poly({{0.1, 0.1}, {0.16, 0.16}, {0.16, 0.84}, {0.1, 0.9}}, lit_by(c, 0.7f));
            p.poly({{0.1, 0.1}, {0.9, 0.1}, {0.84, 0.16}, {0.16, 0.16}}, lit_by(c, 1.38f)), p.poly({{0.9, 0.1}, {0.9, 0.9}, {0.84, 0.84}, {0.84, 0.16}}, lit_by(c, 1.24f));
        });
    }
    flat(stuff_cell(kTableTop), 1, 1, 0.06f, [&](Pad& p) {
        p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) { p.dab(q, lit_by({166, 122, 78}, 0.86f + 0.26f * cloud(x * 3, y * 26, 8) - (std::fmod(y * 6, 1.0) < 0.06 ? 0.3f : 0.f))); });
        p.oval(0.36, 0.42, 0.13, 0.13, {236, 234, 228}, 0.1f), p.oval(0.36, 0.42, 0.06, 0.06, {70, 44, 30}, 0.f), p.oval(0.68, 0.66, 0.1, 0.1, {232, 230, 224}, 0.1f), p.rect(0.62, 0.24, 0.8, 0.36, {200, 60, 50});
    });
    flat(stuff_cell(kMarble), 1, 1, 0.06f, [&](Pad& p) {
        p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) { p.dab(q, lit_by({222, 220, 214}, 0.9f + 0.14f * cloud(x * 4 + 2 * cloud(x * 3, y * 3, 4), y * 5, 6))); });
        p.oval(0.6, 0.4, 0.12, 0.12, {248, 248, 246}, 0.1f), p.oval(0.6, 0.4, 0.055, 0.055, {84, 54, 36}, 0.f), p.oval(0.32, 0.62, 0.09, 0.09, {180, 204, 208}, 0.4f);
    });
    flat(stuff_cell(kWicker), 1, 1, 0.02f, [&](Pad& p) {
        p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) {
            const int a = static_cast<int>(x * 12), b = static_cast<int>(y * 12);
            p.dab(q, lit_by((a + b) % 2 ? Rgb{186, 146, 92} : Rgb{128, 92, 56}, 0.85f + 0.3f * static_cast<float>(std::sin((a + b) % 2 ? x * 75.4 : y * 75.4) * 0.5 + 0.5)));
        });
    });
    flat(stuff_cell(kSlats), 1, 1, 0.02f, [&](Pad& p) {
        p.rect(0, 0, 1, 1, {58, 42, 30});
        for (int k = 0; k < 3; ++k) p.rect(0, 0.06 + 0.32 * k, 1, 0.3 + 0.32 * k, {196, 156, 104}, {166, 126, 80});
        p.speckle(0, 0, 1, 1, 0.14f, 4, 5);
        for (const double x : {0.08, 0.92}) p.rect(x - 0.05, 0, x + 0.05, 1, {180, 140, 92}, {156, 118, 76});
    });
    flat(stuff_cell(kClay), 1, 1, 0.02f, [&](Pad& p) { p.rect(0, 0, 1, 1, {186, 104, 70}, {146, 78, 52}), p.rect(0, 0.82, 1, 1, {204, 122, 86}, {178, 98, 68}), p.rect(0, 0.8, 1, 0.82, {110, 58, 40}), p.speckle(0, 0, 1, 1, 0.1f, 3, 8); });
    flat(stuff_cell(kZinc), 1, 1, 0.02f, [&](Pad& p) { p.rect(0, 0, 1, 1, {150, 156, 158}, {112, 118, 120}), p.rect(0, 0.9, 1, 1, {196, 202, 204}, {160, 166, 168}), p.rect(0, 0.46, 1, 0.5, {104, 110, 112}), p.speckle(0, 0, 1, 1, 0.08f, 3, 8); });
    for (int i = 0; i < kCrates; ++i)
        flat(crate_cell(i), 2.4, 0.6, 0.12f, [&](Pad& p) { draw_crates(p, i); });
    for (int i = 0; i < 4; ++i)
        flat(stone_cell(i), 2, 0.5, 0.02f, [&](Pad& p) {
            static constexpr Rgb kStone[4] = {{168, 166, 162}, {76, 76, 80}, {178, 154, 122}, {196, 182, 156}};
            p.each(0, 0, 2, 0.5, [&](Pad::Px& q, double x, double y) {
                float k = 0.9f + 0.2f * cloud(x * 7, y * 7, 50u + static_cast<unsigned>(i)) + 0.3f * (grain(static_cast<int>(x * 256), static_cast<int>(y * 256), 2u + static_cast<unsigned>(i)) - 0.5f) * (i < 2 ? 1.f : 0.3f);
                const double bw = i == 2 ? 0.2 : 1.0, bh = i == 2 ? 0.125 : 0.5, u = x / bw - std::floor(x / bw), v = y / bh - std::floor(y / bh);
                if (u * bw < 0.008 || v * bh < 0.006) k *= 0.62f;
                if (i == 2) k *= 0.88f + 0.2f * grain(static_cast<int>(x / bw), static_cast<int>(y / bh), 17);
                p.dab(q, lit_by(kStone[i], k * (0.86f + 0.14f * static_cast<float>((std::min)(1.0, y / 0.1)))));
            });
        });
    flat(bit_cell(kLantern), 1, 1, 1.f, [&](Pad& p) {
        p.rect(0, 0, 1, 1, {232, 60, 40}, {206, 40, 28}), p.glow(0.5, 0.5, 0.6, {255, 150, 80}, 0.35f);
        for (int k = 0; k < 9; ++k) p.rect(0, 0.1 * k + 0.1, 1, 0.1 * k + 0.112, {150, 24, 18});
        p.rect(0, 0.9, 1, 1, {40, 26, 20}), p.rect(0, 0, 1, 0.08, {40, 26, 20});
    });
    flat(bit_cell(kBarber), 1, 1, 0.9f, [&](Pad& p) {
        p.each(0, 0, 1, 1, [&](Pad::Px& q, double x, double y) {
            const double v = x + y * 3 - std::floor(x + y * 3);
            p.dab(q, v < 0.25 ? Rgb{200, 36, 40} : v < 0.5 ? Rgb{240, 240, 238} : v < 0.75 ? Rgb{36, 62, 150} : Rgb{240, 240, 238});
        });
    });
    flat(bit_cell(kCross), 1, 1, 1.f, [&](Pad& p) { p.rect(0, 0, 1, 1, {30, 190, 90}, {16, 164, 74}); });
    flat(bit_cell(kLamp), 1, 1, 1.f, [&](Pad& p) { p.rect(0, 0, 1, 1, {255, 240, 206}, {250, 224, 176}); });
    flat(bit_cell(kVoid), 1, 1, 0.f, [&](Pad& p) { p.rect(0, 0, 1, 1, {26, 25, 25}); });
    flat(bit_cell(kNoren), 1, 1, 0.3f, [&](Pad& p) { // the short curtain over a Japanese door
        p.rect(0, 0, 1, 1, {40, 58, 104}, {30, 44, 84});
        for (int k = 0; k < 4; ++k) p.shade(0.25 * k, 0, 0.25 * k + 0.03, 1, 0.8f, 0.4f);
        p.oval(0.5, 0.52, 0.2, 0.2, {232, 230, 222}, 0.f), p.oval(0.5, 0.52, 0.14, 0.14, {36, 52, 96}, 0.f), p.rect(0.47, 0.36, 0.53, 0.68, {232, 230, 222});
    });
    for (int i = 0; i < kCloths; ++i)
        flat(cloth_cell(i), 1, 1, 0.08f, [&](Pad& p) { p.rect(0, 0, 1, 1, kClothOf[i]); });
}

// The whole sheet and its night
void draw_shop_sheet(const ShopStyle& s, Image& day, Image& night) {
    for (Image* im : {&day, &night}) im->w = kShopSheetW, im->h = kShopSheetH, im->bgr.assign(static_cast<std::size_t>(kShopSheetW) * static_cast<std::size_t>(kShopSheetH) * 3, 60);
    for (int i = 0; i < kTrades + kSeconds; ++i) {
        const Cell c = window_cell(i);
        Pad p(c, kWindowWide, kWindowHigh);
        p.glass = 1;
        draw_window(p, i < kTrades ? static_cast<Trade>(i) : kSecond[i - kTrades], i >= kTrades, s);
        p.shade(0, 2.05, kWindowWide, kWindowHigh, 0.62f, 1.f); // (under the board)
        p.lay(day, night, c, static_cast<unsigned>(i) + 11u);
    }
    for (int i = 0; i < kTrades; ++i) {
        const auto t = static_cast<Trade>(i);
        for (int k = 0; k < 2; ++k) draw_board(day, night, s, t, k);
        if (s.asian()) draw_upright(day, night, s, t);
        else if (i > 0) draw_hang(day, night, s, t);
    }
    for (int i = 0; i < kDoorPics; ++i) draw_door(day, night, s, i);
    draw_rest(day, night, s);
}

} // namespace
} // namespace omsi::routegen
