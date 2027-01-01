// Part of tall_fronts.cpp: the pictures. A front is put together of rectangles in metres, each so far before the wall or
// behind it; then the light falls on it from the upper left, so that slabs, piers and reveals throw their shadows. What is
// of the wall's own colour is kept apart from the rest: the colour goes in at the very end, once per copy.

namespace {

float grain(int x, int y, unsigned s) { // 0..1
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
// soft noise that repeats every px, py cells
float cloud(double x, double y, int px, int py, unsigned s) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const auto w = [](int a, int p) { return ((a % p) + p) % p; };
    const double a = grain(w(x0, px), w(y0, py), s), b = grain(w(x0 + 1, px), w(y0, py), s), c = grain(w(x0, px), w(y0 + 1, py), s),
                 d = grain(w(x0 + 1, px), w(y0 + 1, py), s);
    return static_cast<float>((a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy);
}
float mixed(float a, float b, float t) { return a + (b - a) * t; }
Rgb mixed(Rgb a, Rgb b, float t) { return {mixed(a.r, b.r, t), mixed(a.g, b.g, t), mixed(a.b, b.b, t)}; }
Rgb lit_by(Rgb a, float k) { return {a.r * k, a.g * k, a.b * k}; }

struct Texel {
    Rgb c;          // its own colour
    float wall = 0; // how light it is of the wall's colour (0: none of that)
    float z = 0;    // metres before the wall
    float dirt = 1;
    float sheen = 0; // glass: how little of the shade is seen on it
    Rgb glow;        // at night
};
// What is behind a window, and what of it is seen from the street
struct Room {
    unsigned id = 0;
    float mirror = 0.34f; // how much of the sky the glass shows
    enum Cover : signed char { bare, blind, drapes, net } cover = bare;
    float down = 0; // so much of it covered
    Rgb cloth{206, 200, 186};
    enum Lamp : signed char { off, warm, white, dim } lamp = off;
    bool tinted = false; // the glass itself has the front's colour
    bool shop = false;   // shelves and goods
    bool room = true;    // false: only glass, with nobody behind it
};
constexpr Rgb kWhiteFrame{226, 226, 221}, kDarkFrame{58, 61, 65}, kSilver{158, 162, 166}, kBronze{84, 68, 54};

class Sheet {
public:
    const int W, H;
    int rooms = 0, lit = 0; // windows with a room behind them, and those of them with a light on
    Sheet(int w, int h, double wide, double high) : W(w), H(h), sx_(w / wide), sy_(h / high), t_(static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {}

    // every texel of a rectangle: x to the right, y up, metres; past an edge it goes on at the other one
    template <class F> void each(double x0, double y0, double x1, double y1, F&& f) {
        const int a = static_cast<int>(std::lround(x0 * sx_)), b = static_cast<int>(std::lround(x1 * sx_)), c = H - static_cast<int>(std::lround(y1 * sy_)),
                  d = H - static_cast<int>(std::lround(y0 * sy_));
        for (int y = c; y < d; ++y)
            for (int x = a; x < b; ++x) f(at(x, y), (x + 0.5) / sx_, (H - y - 0.5) / sy_);
    }
    Texel& at(int x, int y) { return t_[static_cast<std::size_t>(((y % H) + H) % H) * static_cast<std::size_t>(W) + static_cast<std::size_t>(((x % W) + W) % W)]; }

    void wall(double x0, double y0, double x1, double y1, double z, float light = 1) {
        each(x0, y0, x1, y1, [&](Texel& q, double, double) { q = {{}, light, static_cast<float>(z)}; });
    }
    void flat(double x0, double y0, double x1, double y1, double z, Rgb c) {
        each(x0, y0, x1, y1, [&](Texel& q, double, double) { q = {c, 0, static_cast<float>(z)}; });
    }
    void frame(double x0, double y0, double x1, double y1, double w, double z, Rgb c) {
        flat(x0, y0, x1, y0 + w, z, c), flat(x0, y1 - w, x1, y1, z, c), flat(x0, y0 + w, x0 + w, y1 - w, z, c), flat(x1 - w, y0 + w, x1, y1 - w, z, c);
    }
    void groove(double x0, double y0, double x1, double y1, float k) { // a joint: only darker
        each(x0, y0, x1, y1, [&](Texel& q, double, double) { q.dirt *= k; });
    }
    // water has run down there
    void run(double x, double y, double wide, double long_, float how, unsigned id) {
        each(x - wide, y - long_, x + wide, y, [&](Texel& q, double px, double py) {
            const double u = std::fabs(px - x) / wide, v = (y - py) / long_;
            const double k = (1 - u) * (1 - v) * (0.45 + 0.55 * cloud(px * 9, py * 0.7, 1 << 20, 1 << 20, id));
            if (q.sheen <= 0) q.dirt *= 1.f - how * static_cast<float>(k);
        });
    }
    // glass right across an opening, and the room behind it
    void glass(double x0, double y0, double x1, double y1, double z, const Room& r) {
        const auto h = [&](int k) { return grain(static_cast<int>(r.id), k, 91); };
        rooms += r.room, lit += r.room && (r.lamp == Room::warm || r.lamp == Room::white);
        const double tilt = (h(3) - 0.5) * (r.tinted ? 0.24 : 0.5), lamp_x = 0.25 + 0.5 * h(6);
        const float dark = 20.f + 20.f * h(1), k = r.mirror * (r.tinted ? 0.95f + 0.1f * h(5) : 0.8f + 0.4f * h(5));
        const Rgb lamp = lit_by(r.lamp == Room::warm    ? (h(8) < 0.4f ? Rgb{236, 176, 100} : Rgb{238, 200, 138})
                                : r.lamp == Room::white ? Rgb{214, 222, 218}
                                : r.lamp == Room::dim   ? Rgb{96, 74, 48}
                                                        : Rgb{},
                                r.shop ? 1.f : 0.6f + 0.4f * h(11)); // (no two as bright)
        each(x0, y0, x1, y1, [&](Texel& q, double px, double py) {
            const double u = (px - x0) / (x1 - x0), v = (py - y0) / (y1 - y0), side = (std::min)(u, 1 - u);
            // the room: darker below, the ceiling catches some light
            float in = dark + static_cast<float>(12 * v + (v > 0.84 ? 12 * (v - 0.84) / 0.16 : 0.0));
            Rgb c{in * 1.02f, in * 1.0f, in * 0.98f};
            float shine = 0.42f + 0.5f * static_cast<float>(v) + 0.35f * static_cast<float>((std::max)(0.0, 1 - std::hypot((u - lamp_x) * 1.4, v - 0.9) * 2.2));
            if (v < 0.24 + 0.12 * grain(static_cast<int>(px * 2.3), static_cast<int>(r.id), 7)) shine *= 0.6f, c = lit_by(c, 0.75f); // (what stands in it)
            if (r.shop) {
                const int shelf = static_cast<int>(std::floor(py / 0.42)), gx = static_cast<int>(std::floor(px / 0.13)) + shelf * 31,
                          rack = static_cast<int>(std::floor(px / 0.9));
                const double on = py / 0.42 - shelf;
                const float n = grain(gx, shelf + static_cast<int>(r.id) * 17, 3), tone = 66 + 84 * n;
                const Rgb goods{tone + 26 * (grain(gx, shelf, 11) - 0.3f), tone + 14 * (grain(gx, shelf, 12) - 0.5f), tone - 22 * grain(gx, shelf, 13)};
                if (v < 0.66 && grain(rack, static_cast<int>(r.id), 14) < 0.72f && on < 0.35 + 0.5 * grain(gx, shelf, 15))
                    c = mixed(c, goods, 0.5f), shine *= 0.6f + 0.7f * n;
                else if (v < 0.66 && on > 0.93) shine *= 0.6f;
                if (v > 0.8 && std::fabs(std::fmod(px * 1.1, 1.0) - 0.5) < 0.16) c = {170, 168, 158}, shine *= 1.25f;
            }
            bool covered = false;
            if (r.cover == Room::blind && v > 1 - r.down) {
                const float s = 0.88f + 0.12f * static_cast<float>(std::sin(py * 6.283 / 0.075));
                c = lit_by(r.cloth, 0.86f * s), shine = 0.5f * s, covered = true;
            } else if (r.cover == Room::drapes && side < r.down * 0.5) {
                const float s = 0.8f + 0.2f * static_cast<float>(std::sin(px * 6.283 / 0.13 + 1.5 * h(4)));
                c = lit_by(r.cloth, 0.82f * s), shine = 0.72f * s, covered = true;
            } else if (r.cover == Room::net) {
                const float s = 0.88f + 0.12f * static_cast<float>(std::sin(px * 6.283 / 0.11 + 6 * h(4)) * (0.5 + 0.5 * cloud(px * 3, 0, 64, 1, r.id)));
                c = mixed(c, lit_by(r.cloth, s), 0.5f), shine *= 0.85f * s, covered = true;
            }
            // what the glass shows: the houses across the street below, the sky over them
            const double roofs =
                0.7 * grain(static_cast<int>(std::floor(px / 1.3 + 5 * h(4))), static_cast<int>(r.id), 5) + 0.3 * cloud(px * 1.7, 0, 64, 1, r.id + 9);
            const double edge = h(2) < (r.tinted ? 0.6f : 0.35f) ? -1.0 : 0.12 + 0.3 * roofs + tilt * 0.7; // (in some only the sky)
            const float up = static_cast<float>((std::clamp)((v - edge) / 0.09, 0.0, 1.0));
            const float w = cloud(px * 0.588 + h(7) * 3, py * 0.645 + tilt * 2, 8, 8, 21);
            const Rgb sky = mixed(Rgb{206, 216, 224}, Rgb{128, 158, 190}, static_cast<float>((std::clamp)(v * 0.8 + tilt + 0.1 - 0.5 * (w - 0.5), 0.0, 1.0)));
            const Rgb town = lit_by(Rgb{104, 109, 114}, 0.86f + 0.28f * cloud(px * 1.9, py * 1.4, 1 << 20, 1 << 20, r.id));
            const double band = std::fmod((px * 0.8 + py) * 0.4 + h(9) * 3, 1.0);
            const Rgb refl = lit_by(mixed(town, sky, r.tinted ? 0.7f + 0.3f * up : up), h(10) < 0.4f && band < 0.16 ? 1.07f : 1.f);
            const float f = covered && r.cover != Room::net ? k * 0.6f : k;
            if (r.tinted)
                q.c = mixed(c, lit_by(refl, 0.95f), f * 0.32f),
                q.wall = f * 0.7f * (refl.r * 0.3f + refl.g * 0.5f + refl.b * 0.2f) / 140.f; // (some of the sky as it is)
            else q.c = mixed(c, refl, f), q.wall = 0;
            q.z = static_cast<float>(z), q.sheen = 1, q.dirt = 1;
            q.glow = r.lamp == Room::off ? Rgb{}
                     : covered && r.lamp != Room::dim
                         ? mixed(lit_by(lamp, shine), lit_by(Rgb{lamp.r * r.cloth.r / 230, lamp.g * r.cloth.g / 230, lamp.b * r.cloth.b / 230}, shine), 0.7f)
                         : lit_by(lamp, shine);
        });
    }
    // a window: glass, its frame, n panes side by side, a bar across at `bar` of its height (0: none)
    void window(double x0, double y0, double x1, double y1, double z, const Room& r, Rgb frame_, double w, int n, double bar = 0) {
        glass(x0, y0, x1, y1, z - 0.04, r);
        frame(x0, y0, x1, y1, w, z, frame_);
        for (int i = 1; i < n; ++i) flat(x0 + (x1 - x0) * i / n - w * 0.5, y0 + w, x0 + (x1 - x0) * i / n + w * 0.5, y1 - w, z, frame_);
        if (bar > 0) flat(x0 + w, y0 + (y1 - y0) * bar - w * 0.4, x1 - w, y0 + (y1 - y0) * bar + w * 0.4, z, frame_);
    }
    // thin ironwork: it hardly shades what is behind it, so it lies on that
    void iron(double x0, double y0, double x1, double y1, Rgb c) {
        each(x0, y0, x1, y1, [&](Texel& q, double, double) { q = {c, 0, q.z, 1, 0.75f}; });
    }
    void rail(double x0, double y0, double x1, double y1, Rgb c, double pitch) { // upright bars under a handrail
        const int n = (std::max)(2, static_cast<int>(std::lround((x1 - x0) / pitch)));
        for (int i = 0; i <= n; ++i) iron(x0 + (x1 - x0 - 0.022) * i / n, y0, x0 + (x1 - x0 - 0.022) * i / n + 0.022, y1, c);
        iron(x0, y1 - 0.045, x1, y1, c), iron(x0, y0 + 0.07, x1, y0 + 0.1, c);
    }
    // the box outside of an air conditioner, on its bracket: from its lower left corner
    void cooler(double x, double y, double z, unsigned id) {
        const float tone = 0.86f + 0.14f * grain(static_cast<int>(id), 1, 31);
        const double w = 0.78, h = 0.54, cx = x + 0.29, cy = y + h * 0.5;
        flat(x, y, x + w, y + h, z, lit_by(Rgb{216, 215, 207}, tone));
        each(x, y, x + w, y + h, [&](Texel& q, double px, double py) {
            const double r = std::hypot(px - cx, py - cy);
            if (r < 0.215) q.c = lit_by(Rgb{92, 94, 94}, r < 0.05 ? 1.5f : 0.85f + 0.25f * static_cast<float>(std::sin(r * 130)));
            else if (px > x + 0.56 && px < x + w - 0.05 && std::fmod(py, 0.07) < 0.025) q.c = lit_by(q.c, 0.75f);
        });
        flat(x + 0.06, y - 0.05, x + 0.11, y, z - 0.05, {74, 74, 74}), flat(x + w - 0.11, y - 0.05, x + w - 0.06, y, z - 0.05, {74, 74, 74});
        run(x + w * 0.5, y - 0.03, 0.16, 1.1 + 0.8 * grain(static_cast<int>(id), 2, 31), 0.34f, id);
    }
    // glass before what is there already (a balustrade), once the light is on it
    void pane(double x0, double y0, double x1, double y1, Rgb c, float a) { panes_.push_back({x0, y0, x1, y1, c, a}); }

    // The light. After it a texel is its own colour and the wall's, both in their shade.
    void light(unsigned seed) {
        const std::size_t n = t_.size();
        std::vector<float> z(n), soft(n), wide(n);
        float top = -1e9f;
        for (std::size_t i = 0; i < n; ++i) z[i] = t_[i].z, top = (std::max)(top, z[i]);
        soft = z, blur(soft, static_cast<int>(sx_ * 0.09));
        wide = z, blur(wide, static_cast<int>(sx_ * 0.32)), blur(wide, static_cast<int>(sx_ * 0.2));
        const float step = 1.f / static_cast<float>(sy_) * 0.95f; // (the sun 44 degrees up: a metre out shades a metre down)
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x);
                const float here = z[i];
                float shade = 0;
                for (float k = 1.5f; shade < 1 && here + k * step < top; k += k < 14 ? 1.5f : 3.f) {
                    const int a = x - static_cast<int>(k * 0.42f), b = y - static_cast<int>(k);
                    const float over =
                        z[static_cast<std::size_t>(((b % H) + H) % H) * static_cast<std::size_t>(W) + static_cast<std::size_t>(((a % W) + W) % W)] - here - k * step;
                    if (over > 0) shade = (std::max)(shade, (std::min)(1.f, over / (0.02f + k * step * 0.12f)));
                }
                const float near_ = (std::clamp)((soft[i] - here) * 2.6f, 0.f, 0.32f), far_ = (std::clamp)((wide[i] - here) * 0.75f, 0.f, 0.34f);
                // edges: an upper one catches the light, a lower one is in its own shade
                const float above = z[static_cast<std::size_t>((y + H - 1) % H) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)],
                            below = z[static_cast<std::size_t>((y + 1) % H) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)];
                const float rim = (std::clamp)((here - above) * 1.6f, 0.f, 0.14f) - (std::clamp)((here - below) * 1.6f, 0.f, 0.16f);
                float s = 1.f - 0.42f * shade - (near_ + far_) * (1.f - 0.35f * shade) + rim + (std::clamp)((wide[i] - here) * -0.12f, -0.02f, 0.05f);
                Texel& q = t_[i];
                s = mixed(s, 1.f - 0.18f * shade - 0.35f * (near_ + far_), q.sheen);
                const double u = static_cast<double>(x) / W, v = static_cast<double>(y) / H;
                float rough = 0;
                if (q.sheen <= 0) {
                    rough = (cloud(u * 4, v * 4, 4, 4, seed) - 0.5f) * 0.07f + (cloud(u * 23, v * 19, 23, 19, seed + 1) - 0.5f) * 0.06f +
                            (grain(x, y, seed + 2) - 0.5f) * 0.07f;
                    rough += (cloud(u * 60, v * 5, 60, 5, seed + 3) - 0.5f) * 0.05f; // (rain on it)
                }
                s = (std::max)(0.08f, s) * (1.f + rough) * q.dirt;
                q.c = lit_by(q.c, s), q.wall *= s;
            }
        for (const Pane& p : panes_)
            each(p.x0, p.y0, p.x1, p.y1, [&](Texel& q, double px, double py) {
                const float v = static_cast<float>((py - p.y0) / (p.y1 - p.y0)), band = std::fmod((px + py) * 0.8, 1.0) < 0.2 ? 1.15f : 1.f;
                q.c = mixed(lit_by(q.c, 0.9f), lit_by(p.c, (0.8f + 0.35f * v) * band), p.a), q.wall *= 0.9f * (1 - p.a), q.glow = lit_by(q.glow, 0.85f);
            });
    }
    [[nodiscard]] Image day(Rgb tint) const {
        return picture([&](const Texel& q) { return Rgb{q.c.r + q.wall * tint.r, q.c.g + q.wall * tint.g, q.c.b + q.wall * tint.b}; });
    }
    // Half as fine: the lamps' light, and a little of it on what is round the window
    [[nodiscard]] Image night() const {
        std::vector<float> g[3];
        Image im = picture([](const Texel& q) { return q.glow; });
        for (std::size_t k = 0; k < 3; ++k) {
            g[k].resize(t_.size());
            for (std::size_t i = 0; i < t_.size(); ++i) g[k][i] = im.bgr[i * 3 + k];
            blur(g[k], static_cast<int>(sx_ * 0.13)), blur(g[k], static_cast<int>(sx_ * 0.13));
            for (std::size_t i = 0; i < t_.size(); ++i)
                if (t_[i].sheen <= 0)
                    im.bgr[i * 3 + k] = static_cast<std::uint8_t>((std::min)(255.f, static_cast<float>(im.bgr[i * 3 + k]) + g[k][i] * 0.3f * t_[i].dirt));
        }
        return half_image(std::move(im), W / 2);
    }

private:
    struct Pane {
        double x0, y0, x1, y1;
        Rgb c;
        float a;
    };
    double sx_, sy_;
    std::vector<Texel> t_;
    std::vector<Pane> panes_;
    template <class F> Image picture(F&& f) const {
        Image im;
        im.w = W, im.h = H, im.bgr.resize(t_.size() * 3);
        const auto b = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v + 0.5f, 0.f, 255.f)); };
        for (std::size_t i = 0; i < t_.size(); ++i) {
            const Rgb c = f(t_[i]);
            im.bgr[i * 3] = b(c.b), im.bgr[i * 3 + 1] = b(c.g), im.bgr[i * 3 + 2] = b(c.r);
        }
        return im;
    }
    // a mean over 2r + 1 texels each way, round the edges
    void blur(std::vector<float>& a, int r) const {
        r = (std::max)(1, r);
        const auto w = static_cast<std::size_t>(W);
        const float by = 1.f / static_cast<float>(2 * r + 1);
        std::vector<float> was(a.size());
        for (int y = 0; y < H; ++y) {
            const float* in = &a[static_cast<std::size_t>(y) * w];
            float* out = &was[static_cast<std::size_t>(y) * w];
            double sum = 0;
            for (int i = -r; i <= r; ++i) sum += in[(i + W) % W];
            for (int i = 0; i < W; ++i) out[i] = static_cast<float>(sum) * by, sum += in[(i + r + 1) % W] - in[(i - r + W) % W];
        }
        std::vector<double> sum(w, 0.0); // (whole rows at a time, as they lie in memory)
        const auto row = [&](int y) { return &was[static_cast<std::size_t>((y + H) % H) * w]; };
        for (int i = -r; i <= r; ++i)
            for (std::size_t x = 0; x < w; ++x) sum[x] += row(i)[x];
        for (int y = 0; y < H; ++y) {
            float* out = &a[static_cast<std::size_t>(y) * w];
            const float *in = row(y + r + 1), *gone = row(y - r);
            for (std::size_t x = 0; x < w; ++x) out[x] = static_cast<float>(sum[x]) * by, sum[x] += in[x] - gone[x];
        }
    }
};

// Which of n windows are lit: always that share of them, spread about
std::vector<char> lit_ones(int n, double share, unsigned salt) {
    std::vector<int> order(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) order[static_cast<std::size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return std::pair{grain(a, 3, salt), a} < std::pair{grain(b, 3, salt), b}; });
    std::vector<char> on(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < static_cast<int>(std::lround(n * share)); ++i) on[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])] = 1;
    return on;
}
constexpr Rgb kCloths[] = {{214, 208, 194}, {226, 224, 216}, {186, 176, 156}, {172, 150, 120}, {150, 164, 172}, {196, 166, 142}, {160, 170, 146}, {206, 200, 190}};
Room home(unsigned id, bool on) { // a room somebody lives in
    Room r;
    r.id = id;
    const float a = grain(static_cast<int>(id), 41, 5), b = grain(static_cast<int>(id), 42, 5);
    r.cover = a < 0.26f ? Room::bare : a < 0.52f ? Room::blind : a < 0.8f ? Room::drapes : Room::net;
    r.down = r.cover == Room::blind ? 0.15f + 0.75f * b : 0.3f + 0.6f * b;
    r.cloth = kCloths[static_cast<std::size_t>(grain(static_cast<int>(id), 43, 5) * 7.99f)];
    r.lamp = on ? (grain(static_cast<int>(id), 44, 5) < 0.86f ? Room::warm : Room::white) : grain(static_cast<int>(id), 45, 5) < 0.07f ? Room::dim : Room::off;
    return r;
}
Room office(unsigned id, bool on) {
    Room r;
    r.id = id;
    const float a = grain(static_cast<int>(id), 51, 5);
    r.cover = a < 0.45f ? Room::bare : Room::blind;
    r.down = 0.1f + 0.8f * grain(static_cast<int>(id), 52, 5);
    r.cloth = a < 0.85f ? Rgb{208, 208, 202} : Rgb{170, 174, 176};
    r.lamp = on ? (grain(static_cast<int>(id), 53, 5) < 0.6f ? Room::white : Room::warm) : Room::off;
    return r;
}

// ---- the fronts: 4 modules of 3.4 m by 4 storeys of 3.1 m ----
constexpr double kB = kTallBay, kS = 3.1;
unsigned id_of(int m, int s, int k) { return static_cast<unsigned>(s * 64 + m * 8 + k + 1); }

void paint_glass(Sheet& t) { // a curtain wall: two panes to a module, the slab's edge behind darker glass
    const auto on = lit_ones(32, 0.3, 11);
    for (int s = 0; s < 4; ++s)
        for (int m = 0; m < 4; ++m)
            for (int k = 0; k < 2; ++k) {
                const double x0 = m * kB + k * kB / 2, x1 = x0 + kB / 2, y = s * kS;
                const unsigned id = id_of(m, s, k);
                Room r = office(id, on[static_cast<std::size_t>(s * 8 + m * 2 + k)] != 0);
                r.mirror = 0.66f, r.tinted = true, r.down *= 0.6f;
                if (grain(static_cast<int>(id), 2, 61) < 0.7f) r.cover = Room::bare;
                t.glass(x0, y + 0.5, x1, y + 2.78, 0, r);
                Room slab;
                slab.id = id + 500, slab.mirror = 0.5f, slab.tinted = true, slab.room = false;
                t.glass(x0, y - 0.32, x1, y + 0.5, 0, slab);
                const float tone = 0.96f + 0.08f * grain(static_cast<int>(id), 5, 61);
                t.each(x0, y - 0.32, x1, y + 0.5, [&](Texel& q, double, double) { q.c = lit_by(Rgb{40, 42, 44}, tone), q.wall = (q.wall * 0.35f + 0.3f) * tone; });
                t.each(x0, y + 0.5, x1, y + 2.78, [&](Texel& q, double, double) { q.wall *= 0.95f + 0.1f * grain(static_cast<int>(id), 6, 61); });
                if (grain(static_cast<int>(id), 7, 61) < 0.09f) t.frame(x0 + 0.03, y + 0.52, x1 - 0.03, y + 1.5, 0.05, 0.07, kDarkFrame); // (one that opens)
            }
    for (int s = 0; s < 4; ++s)
        t.flat(0, s * kS + 0.475, 4 * kB, s * kS + 0.525, 0.05, {126, 131, 135}), t.flat(0, s * kS - 0.345, 4 * kB, s * kS - 0.295, 0.05, {126, 131, 135});
    for (int k = 0; k < 8; ++k)
        t.flat(k * kB / 2 - (k % 2 ? 0.028 : 0.05), 0, k * kB / 2 + (k % 2 ? 0.028 : 0.05), 4 * kS, k % 2 ? 0.08 : 0.17,
               k % 2 ? Rgb{140, 145, 149} : Rgb{166, 170, 173});
}

void paint_ribbon(Sheet& t) { // bands of windows from corner to corner, bands of wall between them
    const auto on = lit_ones(16, 0.31, 23);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        for (int m = 0; m < 4; ++m) {
            Room r = office(id_of(m, s, 0), on[static_cast<std::size_t>(s * 4 + m)] != 0);
            r.mirror = 0.42f;
            for (int k = 0; k < 3; ++k) { // (each pane its own blind)
                Room q = r;
                q.id = id_of(m, s, k + 1);
                if (r.cover == Room::blind) q.down = (std::clamp)(r.down + (grain(static_cast<int>(q.id), 1, 71) - 0.5f) * 0.5f, 0.f, 0.95f);
                t.glass(m * kB + k * kB / 3, y + 0.95, m * kB + (k + 1) * kB / 3, y + 2.5, -0.2, q);
            }
        }
        t.flat(0, y + 0.95, 4 * kB, y + 1.01, -0.15, kDarkFrame), t.flat(0, y + 2.44, 4 * kB, y + 2.5, -0.15, kDarkFrame);
        for (int k = 0; k < 12; ++k) t.flat(k * kB / 3 - 0.035, y + 0.95, k * kB / 3 + 0.035, y + 2.5, k % 3 ? -0.14 : -0.1, kDarkFrame);
        t.wall(0, y + 0.88, 4 * kB, y + 0.95, 0.07, 1.08f);
        t.wall(0, y + 2.5, 4 * kB, y + 2.56, 0.04, 1.02f);
        for (int k = 0; k < 8; ++k) t.wall(k * kB / 2 - 0.012, y - 0.54, k * kB / 2 + 0.012, y + 0.88, -0.05, 0.8f);
        for (int k = 0; k < 8; ++k) {
            const unsigned id = id_of(k, s, 5);
            const float tone = 0.965f + 0.07f * grain(static_cast<int>(id), 3, 71);
            t.each(k * kB / 2 + 0.012, y - 0.54, (k + 1) * kB / 2 - 0.012, y + 0.88, [&](Texel& q, double, double) { q.dirt *= tone; });
            if (grain(static_cast<int>(id), 4, 71) < 0.45f) t.run(k * kB / 2 + 0.3 + 1.1 * grain(static_cast<int>(id), 5, 71), y + 0.88, 0.22, 1.2, 0.13f, id);
        }
    }
}

void paint_base(Sheet& t) { // shops upstairs: broad panes between piers
    const auto on = lit_ones(16, 0.31, 31);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int s = 0; s < 4; ++s)
        for (int m = 0; m < 4; ++m) {
            const double x = m * kB, y = s * kS;
            const unsigned id = id_of(m, s, 0);
            Room r;
            r.id = id, r.mirror = 0.4f, r.shop = true,
            r.lamp = on[static_cast<std::size_t>(s * 4 + m)] ? (grain(static_cast<int>(id), 1, 81) < 0.5f ? Room::white : Room::warm) : Room::off;
            const float kind = grain(static_cast<int>(id), 2, 81);
            if (kind < 0.2f) r.shop = false, r.cover = Room::blind, r.down = 0.3f + 0.5f * grain(static_cast<int>(id), 3, 81);
            t.window(x + 0.42, y + 0.32, x + kB - 0.42, y + 2.62, -0.16, r, kDarkFrame, 0.055, 3, 0.78);
            if (kind > 0.88f) // (a film of one colour over the lower panes)
                t.each(x + 0.48, y + 0.38, x + kB - 0.48, y + 2.0, [&](Texel& q, double, double) {
                    if (q.sheen > 0) q.c = mixed(q.c, kind > 0.94f ? Rgb{150, 122, 104} : Rgb{112, 126, 132}, 0.55f), q.glow = lit_by(q.glow, 0.4f);
                });
            // the slab's edge: a metal panel, louvres in some
            t.flat(x + 0.42, y - 0.42, x + kB - 0.42, y + 0.26, 0.02, {96, 99, 102});
            for (int k = 1; k < 3; ++k)
                t.flat(x + 0.42 + (kB - 0.84) * k / 3 - 0.01, y - 0.42, x + 0.42 + (kB - 0.84) * k / 3 + 0.01, y + 0.26, -0.01, {52, 54, 57});
            if (kind > 0.45f && kind < 0.7f)
                for (int k = 0; k < 7; ++k) t.flat(x + 0.5, y - 0.34 + k * 0.08, x + 0.5 + (kB - 1) * 0.6, y - 0.30 + k * 0.08, 0.05, {120, 123, 125});
            t.wall(x + 0.4, y + 0.26, x + kB - 0.4, y + 0.32, 0.08, 1.06f);
            t.wall(x + 0.4, y - 0.48, x + kB - 0.4, y - 0.42, 0.08, 1.0f);
        }
    for (int m = 0; m < 4; ++m) {
        t.wall(m * kB - 0.4, 0, m * kB + 0.4, 4 * kS, 0.32, 1.0f);
        t.wall(m * kB - 0.07, 0, m * kB + 0.07, 4 * kS, 0.27, 0.95f);
        for (int s = 0; s < 4; ++s)
            t.groove(m * kB - 0.4, s * kS - 0.09, m * kB + 0.4, s * kS - 0.07, 0.72f),
                t.run(m * kB + 0.24 * (grain(m, s, 82) - 0.5), s * kS + 0.2, 0.3, 2.4, 0.1f, static_cast<unsigned>(s * 9 + m));
    }
}

void paint_balcony(Sheet& t) { // flats: two balconies side by side, then two windows
    const auto on = lit_ones(28, 0.3, 43);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        int n = s * 7;
        t.wall(0, y - 0.05, 4 * kB, y + 0.05, 0.015, 0.97f);
        for (int m = 0; m < 2; ++m) { // the loggia behind, its door and a window
            const double x = m * kB + (m ? 0.1 : 0.3), x1 = x + 3.0;
            const auto X = [&](double u) { return m ? x1 - u : x + u; }; // (the second is the first one's mirror image)
            const auto put = [&](double a, double b, auto&& f) { f((std::min)(X(a), X(b)), (std::max)(X(a), X(b))); };
            t.wall(x, y + 0.02, x1, y + 2.86, -0.4, 1.0f);
            const Rgb fr = grain(m, s, 101) < 0.7f ? kWhiteFrame : kBronze;
            put(0.75, 2.75,
                [&](double a, double b) { t.window(a, y + 0.06, b, y + 2.25, -0.45, home(id_of(m, s, 0), on[static_cast<std::size_t>(n++)] != 0), fr, 0.055, 2); });
            put(0.12, 0.52,
                [&](double a, double b) { t.window(a, y + 1.25, b, y + 2.05, -0.45, home(id_of(m, s, 1), on[static_cast<std::size_t>(n++)] != 0), fr, 0.045, 1); });
            const float what = grain(m + 7, s, 102);
            if (what < 0.3f) // (something green)
                put(0.2, 0.8, [&](double a, double b) {
                    t.flat(a + 0.15, y + 0.08, b - 0.12, y + 0.36, 0.2, {150, 92, 66});
                    t.each(a - 0.05, y + 0.32, b + 0.1, y + 1.25, [&](Texel& q, double px, double py) {
                        const double r = std::hypot((px - (a + b) * 0.5) / 0.36, (py - y - 0.74) / 0.46);
                        if (const float g = cloud(px * 13, py * 13, 1 << 20, 1 << 20, 104); r + g * 0.7 < 1.15)
                            q.c = lit_by(Rgb{76, 102, 52}, 0.6f + 0.8f * g), q.wall = 0, q.z = 0.1f + 0.2f * g, q.sheen = 0, q.glow = {};
                    });
                });
            else if (m == 1 && s == 2) // (washing on a line)
                for (int k = 0; k < 4; ++k)
                    put(0.5 + k * 0.42, 0.84 + k * 0.42, [&](double a, double b) {
                        t.flat(a, y + 1.35 - 0.3 * grain(k, s, 105), b, y + 1.95, 0.35, lit_by(kCloths[static_cast<std::size_t>(k * 2 + m)], 1.0f));
                    });
            else if (what < 0.8f) put(1.9, 2.68, [&](double a, double) { t.cooler(a, y + 0.1, 0.1, id_of(m, s, 3)); });
        }
        // the slab, and the railing on it
        t.wall(0.2, y - 0.17, 2 * kB - 0.2, y + 0.03, 0.8, 1.05f);
        t.wall(kB - 0.05, y + 0.03, kB + 0.05, y + 1.9, 0.55, 0.96f);
        for (int m = 0; m < 2; ++m) t.rail(m ? kB + 0.05 : 0.22, y + 0.03, m ? 2 * kB - 0.22 : kB - 0.05, y + 1.05, {74, 77, 81}, 0.125);
        for (int k = 0; k < 3; ++k) t.run(0.6 + 2.6 * k + grain(k, s, 106), y - 0.17, 0.1, 0.5, 0.16f, static_cast<unsigned>(k + s * 7));
        // the other half: a broad window and a narrow pair, sills and shutter boxes
        const double wx[3][2] = {{2 * kB + 0.75, 2 * kB + 2.45}, {3 * kB + 0.2, 3 * kB + 0.8}, {3 * kB + 1.45, 3 * kB + 2.85}};
        for (int k = 0; k < 3; ++k) {
            const double lo = k == 1 ? 1.35 : 0.95, hi = 2.35;
            Room r = home(id_of(2, s, k), on[static_cast<std::size_t>(n++)] != 0);
            const float shut = grain(k, s, 107);
            t.wall(wx[k][0] - 0.07, y + lo - 0.07, wx[k][1] + 0.07, y + hi + 0.07, 0.025, 1.06f);
            t.window(wx[k][0], y + lo, wx[k][1], y + hi, -0.17, r, kWhiteFrame, 0.055, k == 1 ? 1 : 2);
            if (k != 1 && shut < 0.55f) { // a roller shutter part of the way down
                const double to = hi - (hi - lo) * (0.12 + 0.7 * grain(k, s, 108));
                for (double z = to; z < hi - 0.01; z += 0.056)
                    t.flat(wx[k][0], y + z, wx[k][1], y + (std::min)(z + 0.042, hi), -0.09, {206, 203, 192}),
                        t.flat(wx[k][0], y + z + 0.042, wx[k][1], y + (std::min)(z + 0.056, hi), -0.11, {150, 147, 138});
            }
            t.wall(wx[k][0] - 0.1, y + lo - 0.13, wx[k][1] + 0.1, y + lo - 0.06, 0.09, 1.1f);
            t.run(wx[k][0] + 0.02, y + lo - 0.13, 0.07, 0.8, 0.17f, id_of(2, s, k)), t.run(wx[k][1] - 0.02, y + lo - 0.13, 0.07, 0.8, 0.17f, id_of(2, s, k + 3));
        }
        if (grain(9, s, 109) < 0.6f) t.cooler(3 * kB - 0.62, y + 0.35, 0.36, id_of(3, s, 6));
    }
}

void paint_asia(Sheet& t) { // flats: glazed-in balconies, small windows, a cooler to each room, tiles and what has run down them
    const auto on = lit_ones(28, 0.33, 57);
    const Rgb green{104, 132, 128};
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int i = 0; i < 4 * 34; ++i) t.groove(i * 0.1, 0, i * 0.1 + 0.013, 4 * kS, 0.955f);
    for (int i = 0; i < 4 * 31; ++i) t.groove(0, i * 0.1, 4 * kB, i * 0.1 + 0.013, 0.955f);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        int n = s * 7;
        t.wall(0, y - 0.06, 4 * kB, y + 0.06, 0.05, 1.04f);
        for (int m = 0; m < 4; m += 3) { // the balcony, closed in with sliding panes
            const double x = m * kB + 0.3, x1 = x + 2.8;
            const float how = grain(m, s, 121);
            t.wall(x, y - 0.12, x1, y + 0.98, 0.62, 1.03f);
            t.wall(x, y + 2.72, x1, y + 2.88, 0.62, 0.98f);
            for (int k = 0; k < 2; ++k) {
                Room r = home(id_of(m, s, k), on[static_cast<std::size_t>(n++)] != 0);
                r.mirror = 0.46f;
                t.window(x + 1.4 * k, y + 0.98, x + 1.4 * (k + 1), y + 2.72, 0.56, r,
                         how < 0.5f   ? Rgb{188, 191, 192}
                         : how < 0.8f ? kWhiteFrame
                                      : green,
                         0.045, 2, 0.74);
            }
            if (how > 0.62f) // (a cage before it)
                for (int k = 0; k <= 18; ++k) t.iron(x + k * (2.8 - 0.02) / 18, y + 0.9, x + k * (2.8 - 0.02) / 18 + 0.02, y + 2.6, {158, 161, 160});
            if (how > 0.62f)
                for (const double q : {0.9, 1.45, 2.0, 2.57}) t.iron(x, y + q, x1, y + q + 0.03, {158, 161, 160});
            if (how < 0.62f && s == 1)
                for (int k = 0; k < 5; ++k)
                    t.flat(x + 0.2 + k * 0.5, y + 1.5 + 0.25 * grain(k, s + m, 122), x + 0.56 + k * 0.5, y + 2.3, 0.75, lit_by(kCloths[(k * 3 + s + m) % 8], 1.05f));
            t.run(x + 0.1, y - 0.12, 0.12, 0.9, 0.24f, id_of(m, s, 5)), t.run(x1 - 0.12, y - 0.12, 0.12, 1.1, 0.24f, id_of(m, s, 6));
            t.cooler(m ? 3 * kB - 0.55 : x1 + 0.12, y + 0.2, 0.38, id_of(m, s, 7));
        }
        // kitchen and bath, small; then a bedroom window with its hood
        const double wx[4][4] = {{kB + 1.1, kB + 1.7, 1.25, 2.3}, {kB + 2.15, kB + 2.65, 1.5, 2.3}, {2 * kB + 0.25, 2 * kB + 1.95, 0.95, 2.35}, {0, 0, 0, 0}};
        for (int k = 0; k < 3; ++k) {
            Room r = home(id_of(1, s, k + 3), on[static_cast<std::size_t>(n++)] != 0);
            r.mirror = 0.4f;
            t.window(wx[k][0], y + wx[k][2], wx[k][1], y + wx[k][3], -0.12, r, kSilver, 0.045, k == 2 ? 3 : 1, k == 2 ? 0.72 : 0);
            t.wall(wx[k][0] - 0.08, y + wx[k][2] - 0.1, wx[k][1] + 0.08, y + wx[k][2], 0.08, 1.05f);
            if (k == 2 || grain(k, s, 124) < 0.4f) t.wall(wx[k][0] - 0.12, y + wx[k][3] + 0.04, wx[k][1] + 0.12, y + wx[k][3] + 0.12, 0.4, 1.02f);
            t.run((wx[k][0] + wx[k][1]) * 0.5, y + wx[k][2] - 0.1, (wx[k][1] - wx[k][0]) * 0.5, 1.0, 0.2f, id_of(2, s, k));
        }
        if (grain(3, s, 125) < 0.75f) t.cooler(kB + 1.3, y + 0.42, 0.36, id_of(1, s, 7));
        if (grain(4, s, 125) < 0.5f) t.cooler(2 * kB + 0.7, y + 0.2, 0.36, id_of(2, s, 7));
    }
    t.flat(kB + 1.9, 0, kB + 1.98, 4 * kS, 0.09, {196, 194, 184}), t.flat(kB + 2.9, 0, kB + 2.99, 4 * kS, 0.09, {186, 184, 176}); // drain pipes
    for (int s = 0; s < 4; ++s)
        t.flat(kB + 1.87, s * kS + 0.5, kB + 2.01, s * kS + 0.56, 0.11, {150, 150, 144}),
            t.flat(kB + 2.87, s * kS + 0.5, kB + 3.02, s * kS + 0.56, 0.11, {150, 150, 144});
}

void paint_panel(Sheet& t) { // a block of cast panels: its joints, white windows, loggias with a pale parapet
    const auto on = lit_ones(20, 0.32, 67);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        int n = s * 5;
        for (int m = 0; m < 4; ++m) { // (each panel a shade of its own; every other one paler, as they were painted)
            const float tone = (m == 1 || m == 2 ? 1.0f : 1.05f) * (0.975f + 0.05f * grain(m, s, 141));
            t.each(m * kB, y, (m + 1) * kB, y + kS, [&](Texel& q, double, double) { q.dirt *= tone; });
        }
        const double wx[4][2] = {{0.75, 2.65}, {0, 0}, {2 * kB + 0.75, 2 * kB + 2.65}, {3 * kB + 0.95, 3 * kB + 2.35}};
        for (int m = 0; m < 4; ++m) {
            if (m == 1) { // the loggia
                const double x = kB + 0.2, x1 = 2 * kB - 0.2;
                const bool closed = grain(m, s, 142) < 0.4f;
                t.wall(x, y + 0.02, x1, y + 2.82, closed ? 0.0 : -0.95, 0.96f);
                Room a = home(id_of(m, s, 0), on[static_cast<std::size_t>(n++)] != 0), b = home(id_of(m, s, 1), on[static_cast<std::size_t>(n++)] != 0);
                if (closed)
                    t.window(x, y + 1.0, (x + x1) * 0.5, y + 2.78, 0.02, a, kWhiteFrame, 0.055, 2, 0.72),
                        t.window((x + x1) * 0.5, y + 1.0, x1, y + 2.78, 0.02, b, kWhiteFrame, 0.055, 2, 0.72);
                else {
                    t.window(x + 0.3, y + 0.08, x + 1.05, y + 2.2, -1.0, a, kWhiteFrame, 0.06, 1),
                        t.window(x + 1.05, y + 0.85, x + 2.6, y + 2.2, -1.0, b, kWhiteFrame, 0.06, 2);
                    if (grain(3, s, 143) < 0.5f) t.flat(x + 2.1, y + 0.05, x + 2.7, y + 1.4, -0.4, {128, 92, 62});
                }
                t.flat(x - 0.06, y - 0.1, x1 + 0.06, y + 1.0, 0.13, {222, 219, 210}); // the parapet: ribbed, white
                for (int k = 0; k < 24; ++k) t.flat(x + k * 0.125, y - 0.06, x + k * 0.125 + 0.03, y + 0.93, 0.10, {208, 205, 196});
                t.flat(x - 0.06, y + 0.96, x1 + 0.06, y + 1.03, 0.17, {214, 212, 204});
                if (grain(5, s, 144) < 0.45f) // (a dish)
                    t.each(x1 - 0.75, y + 1.0, x1 - 0.1, y + 1.65, [&](Texel& q, double px, double py) {
                        if (std::hypot(px - x1 + 0.42, py - y - 1.33) < 0.3) q.c = {206, 206, 202}, q.wall = 0, q.z = 0.4f, q.sheen = 0, q.glow = {};
                    });
                t.run(x + 0.05, y - 0.1, 0.08, 0.9, 0.16f, id_of(m, s, 6)), t.run(x1 - 0.05, y - 0.1, 0.08, 0.9, 0.16f, id_of(m, s, 7));
                continue;
            }
            Room r = home(id_of(m, s, 2), on[static_cast<std::size_t>(n++)] != 0);
            t.window(wx[m][0], y + 0.9, wx[m][1], y + 2.35, -0.13, r, grain(m, s, 145) < 0.86f ? kWhiteFrame : Rgb{132, 92, 60}, 0.065, m == 3 ? 2 : 3);
            t.flat(wx[m][0] - 0.06, y + 0.83, wx[m][1] + 0.06, y + 0.9, 0.09, {176, 176, 172});
            t.run((wx[m][0] + wx[m][1]) * 0.5, y + 0.83, 0.8, 0.8, 0.1f, id_of(m, s, 5));
            if (grain(m + 4, s, 146) < 0.12f) t.cooler(wx[m][1] - 0.2, y + 0.18, 0.36, id_of(m, s, 4));
        }
    }
    for (int m = 0; m < 4; ++m) t.wall(m * kB - 0.02, 0, m * kB + 0.02, 4 * kS, -0.035, 0.74f);
    for (int s = 0; s < 4; ++s)
        t.wall(0, s * kS - 0.02, kB + 0.14, s * kS + 0.02, -0.035, 0.74f), t.wall(2 * kB - 0.14, s * kS - 0.02, 4 * kB, s * kS + 0.02, -0.035, 0.74f);
}

void paint_hotel(Sheet& t) { // a balcony right along every storey, a glass balustrade, a wall between each two rooms
    const auto on = lit_ones(16, 0.31, 77);
    t.wall(0, 0, 4 * kB, 4 * kS, -0.3, 1.05f);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        for (int m = 0; m < 4; ++m) {
            const double x = m * kB;
            Room r = home(id_of(m, s, 0), on[static_cast<std::size_t>(s * 4 + m)] != 0);
            if (r.cover == Room::blind || r.cover == Room::bare) r.cover = grain(m, s, 164) < 0.6f ? Room::drapes : Room::bare;
            r.cloth = grain(m, s, 161) < 0.8f ? Rgb{228, 224, 212} : Rgb{190, 172, 148}, r.down = 0.45f + 0.5f * r.down;
            t.window(x + 0.62, y + 0.05, x + 2.82, y + 2.3, -0.36, r, kSilver, 0.055, 2);
            if (grain(m, s, 162) < 0.45f) { // a table and a chair
                t.flat(x + 0.6, y + 0.62, x + 1.2, y + 0.67, 0.2, {176, 170, 158}), t.flat(x + 0.87, y + 0.06, x + 0.93, y + 0.62, 0.2, {120, 116, 108});
                t.flat(x + 1.4, y + 0.42, x + 1.85, y + 0.48, 0.2, {150, 120, 92}), t.flat(x + 1.4, y + 0.06, x + 1.45, y + 0.95, 0.2, {150, 120, 92}),
                    t.flat(x + 1.8, y + 0.06, x + 1.85, y + 0.42, 0.2, {150, 120, 92});
            }
        }
        for (int m = 0; m < 4; ++m) t.wall(m * kB - 0.1, y, m * kB + 0.1, y + kS, 0.62, 1.04f);
        t.wall(0, y - 0.3, 4 * kB, y + 0.08, 0.7, 1.07f);
        t.wall(0, y - 0.3, 4 * kB, y - 0.26, 0.67, 0.92f);
        t.flat(0, y + 1.05, 4 * kB, y + 1.1, 0.82, {176, 180, 183});
        for (int k = 0; k < 8; ++k) t.flat(k * kB / 2 - 0.018, y + 0.05, k * kB / 2 + 0.018, y + 1.05, 0.82, {168, 172, 175});
        t.pane(0, y + 0.1, 4 * kB, y + 1.05, {186, 206, 206}, 0.44f);
        for (int k = 0; k < 4; ++k) t.run(k * kB + 0.5 + 2.4 * grain(k, s, 163), y - 0.2, 0.12, 0.5, 0.1f, static_cast<unsigned>(k + s * 5));
    }
}

void paint_stone(Sheet& t) { // offices: a grid of stone, deep windows, a metal panel under each
    const auto on = lit_ones(32, 0.3, 87);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        // the slabs of the cladding, each its own shade
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 16; ++i) {
                const double x0 = i * kB / 4 + (j % 2) * kB / 8, y0 = y + j * kS / 4;
                const float tone = 0.95f + 0.1f * grain(i, s * 4 + j, 181);
                t.each(x0, y0, x0 + kB / 4, y0 + kS / 4, [&](Texel& q, double, double) { q.dirt *= tone; });
                t.groove(x0, y0, x0 + 0.013, y0 + kS / 4, 0.8f), t.groove(x0, y0, x0 + kB / 4, y0 + 0.013, 0.8f);
            }
        for (int k = 0; k < 8; ++k) {
            const double x = k * kB / 2 + 0.29, x1 = x + kB / 2 - 0.58;
            const unsigned id = id_of(k, s, 1);
            Room r = office(id, on[static_cast<std::size_t>(s * 8 + k)] != 0);
            r.mirror = 0.4f;
            t.flat(x, y + 0.12, x1, y + 0.75, -0.3, {88, 80, 72});
            t.flat(x + 0.07, y + 0.19, x1 - 0.07, y + 0.68, -0.27, {98, 90, 81});
            t.window(x, y + 0.75, x1, y + 2.62, -0.33, r, kBronze, 0.05, k % 2 ? 2 : 2, 0.76);
            t.wall(x - 0.05, y + 0.03, x1 + 0.05, y + 0.12, 0.08, 1.1f);
            t.run((x + x1) * 0.5, y + 0.03, 0.5, 0.5, 0.12f, id);
        }
    }
    for (int m = 0; m < 4; ++m) t.wall(m * kB - 0.2, 0, m * kB + 0.2, 4 * kS, 0.13, 1.03f);
    for (int s = 0; s < 4; ++s)
        for (int j = 0; j < 4; ++j)
            for (int m = 0; m < 4; ++m) t.groove(m * kB - 0.2, s * kS + j * kS / 4, m * kB + 0.2, s * kS + j * kS / 4 + 0.013, 0.8f);
}

void lay_bricks(Sheet& t, unsigned seed) { // 42 courses to a storey, 14 bricks to a module
    t.each(0, 0, 4 * kB, 4 * kS, [&](Texel& q, double x, double y) {
        const double r = y / kS * 42, c = x / kB * 14 + (static_cast<int>(r) % 2) * 0.5;
        const int row = static_cast<int>(r), col = static_cast<int>(c) % 56;
        const float n = grain(col, row, seed);
        q.dirt *= r - row < 0.18 || c - std::floor(c) < 0.07 ? 1.1f : n > 0.95f ? 0.78f : 0.88f + 0.2f * n;
    });
}

void paint_brick(Sheet& t) { // brickwork, tall windows with a pale lintel and sill, a stone course to each storey
    const auto on = lit_ones(32, 0.31, 97);
    t.wall(0, 0, 4 * kB, 4 * kS, 0);
    lay_bricks(t, 201);
    const Rgb stone{198, 190, 174};
    for (int s = 0; s < 4; ++s) {
        const double y = s * kS;
        for (int k = 0; k < 8; ++k) {
            const double x = (k / 2) * kB + (k % 2 ? 1.9 : 0.4), x1 = x + 1.1;
            const unsigned id = id_of(k, s, 2);
            Room r = home(id, on[static_cast<std::size_t>(s * 8 + k)] != 0);
            t.window(x, y + 0.85, x1, y + 2.5, -0.2, r, grain(k, s, 202) < 0.8f ? Rgb{214, 213, 206} : kDarkFrame, 0.06, k % 4 == 1 ? 2 : 1, 0.5);
            t.flat(x - 0.1, y + 2.5, x1 + 0.1, y + 2.72, 0.03, stone);
            t.flat(x - 0.08, y + 0.75, x1 + 0.08, y + 0.85, 0.09, stone);
            t.run(x + 0.05, y + 0.75, 0.1, 0.7, 0.2f, id), t.run(x1 - 0.05, y + 0.75, 0.1, 0.7, 0.2f, id + 700);
            if (grain(k, s, 203) < 0.17f) { // (a cooler in the window)
                t.flat(x + 0.22, y + 0.9, x1 - 0.22, y + 1.32, 0.28, {190, 188, 178});
                for (int j = 0; j < 6; ++j) t.flat(x + 0.27, y + 0.95 + j * 0.06, x1 - 0.27, y + 0.97 + j * 0.06, 0.26, {120, 119, 114});
            }
        }
        t.flat(0, y - 0.07, 4 * kB, y + 0.06, 0.05, lit_by(stone, 0.97f));
    }
}

// The bare wall towards a neighbour: rendered, or brick (512 x 512, as many modules and storeys)
void paint_blind(Sheet& t, bool brick) {
    t.wall(0, 0, 4 * kB, 4 * kS, 0, 0.93f);
    if (brick) lay_bricks(t, 211);
    for (int s = 0; s < 4; ++s) {
        if (!brick)
            t.groove(0, s * kS - 0.03, 4 * kB, s * kS + 0.03, 0.88f), t.each(0, s * kS - 0.25, 4 * kB, s * kS, [&](Texel& q, double, double) { q.dirt *= 0.975f; });
        for (int k = 0; k < 6; ++k)
            t.run(13.6 * grain(k, s, 212), (s + 1) * kS * 1.0, 0.25 + 0.5 * grain(k, s, 213), 1.5 + 3 * grain(k, s, 214), 0.13f, static_cast<unsigned>(s * 8 + k));
    }
    for (int k = 0; k < 7 && !brick; ++k) { // patches of newer render
        const double x = 13.6 * grain(k, 1, 215), y = 12.4 * grain(k, 2, 215), w = 0.5 + 1.6 * grain(k, 3, 215), h = 0.4 + 1.2 * grain(k, 4, 215);
        const float tone = 0.95f + 0.1f * grain(k, 5, 215);
        t.each(x, y, x + w, y + h, [&](Texel& q, double, double) { q.dirt *= tone; });
    }
}

// ---- the ground floors: four rows, 4 modules by 3.9 m each. From the top: shops, an office's hall, a house door, a back wall ----
constexpr double kG = 3.9;
void paint_ground(Sheet& t) {
    const Rgb stone{126, 122, 117}, light_{196, 190, 179}, metal{74, 77, 81};
    const auto clad = [&](double y, Rgb c, double x0, double x1) { // slabs of stone 0.85 x 0.65
        for (int j = 0; j < 6; ++j)
            for (int i = 0; i < 16; ++i) {
                const double a = (std::max)(x0, i * 0.85), b = (std::min)(x1, (i + 1) * 0.85);
                if (b > a)
                    t.flat(a, y + j * kG / 6, b, y + (j + 1) * kG / 6, 0, lit_by(c, 0.94f + 0.12f * grain(i, j, 231))),
                        t.groove(a, y + j * kG / 6, a + 0.014, y + (j + 1) * kG / 6, 0.7f), t.groove(a, y + j * kG / 6, b, y + j * kG / 6 + 0.014, 0.7f);
            }
    };
    const auto shop = [&](unsigned id, Room::Lamp lamp) {
        Room r;
        r.id = id, r.mirror = 0.3f, r.shop = true, r.lamp = lamp;
        return r;
    };
    { // shops
        const double y = 3 * kG;
        clad(y, stone, 0, 4 * kB);
        const Rgb sign[4] = {{58, 80, 98}, {122, 60, 50}, {60, 62, 64}, {66, 88, 72}};
        for (int m = 0; m < 4; ++m) {
            const double x = m * kB + 0.28, x1 = (m + 1) * kB - 0.28;
            if (m == 2) { // (shut)
                t.flat(x, y + 0.02, x1, y + 2.85, -0.12, {150, 150, 146});
                for (double z = 0.02; z < 2.8; z += 0.1) t.flat(x, y + z, x1, y + z + 0.03, -0.15, {108, 108, 105});
                t.flat(x, y + 2.7, x1, y + 2.95, 0.12, metal);
            } else {
                t.window(x, y + 0.3, x1 - 1.0, y + 2.85, -0.18, shop(300u + static_cast<unsigned>(m), m == 3 ? Room::warm : Room::white),
                         m == 1 ? kSilver : kDarkFrame, 0.06, 2);
                t.window(x1 - 1.0, y + 0.03, x1, y + 2.85, -0.18, shop(310u + static_cast<unsigned>(m), m == 3 ? Room::warm : Room::white),
                         m == 1 ? kSilver : kDarkFrame, 0.07, 1, 0.8);
                t.flat(x1 - 0.86, y + 0.95, x1 - 0.82, y + 1.35, -0.05, {190, 190, 186}); // the handle
                t.flat(x, y + 0.02, x1 - 1.0, y + 0.3, -0.05, lit_by(stone, 0.7f));
            }
            t.flat(x - 0.1, y + 2.92, x1 + 0.1, y + 3.55, 0.16, sign[m]); // the board, no name on it; a lamp over it
            t.flat(x, y + 3.0, x1, y + 3.47, 0.18, lit_by(sign[m], 1.16f));
            if (m != 2) t.each(x, y + 3.0, x1, y + 3.47, [&](Texel& q, double, double) { q.glow = lit_by(sign[m], 0.9f); });
            if (m == 1) // an awning, in stripes
                t.each(x - 0.05, y + 2.35, x1 + 0.05, y + 2.98, [&](Texel& q, double px, double py) {
                    q.c = static_cast<int>(std::floor(px / 0.24)) % 2 ? Rgb{206, 200, 188} : Rgb{146, 62, 50}, q.wall = 0, q.sheen = 0,
                    q.z = static_cast<float>(1.0 - (py - y - 2.35) * 1.1), q.glow = {};
                });
        }
        t.flat(0, y + 3.6, 4 * kB, y + kG, 0.24, light_);
    }
    { // an office's hall
        const double y = 2 * kG;
        clad(y, light_, 0, 4 * kB);
        for (int m = 0; m < 4; ++m) {
            const double x = m * kB + 0.35, x1 = (m + 1) * kB - 0.35;
            Room r = shop(320u + static_cast<unsigned>(m), Room::warm);
            r.shop = false, r.mirror = 0.36f;
            t.window(x, y + 0.12, x1, y + 3.3, -0.3, r, kDarkFrame, 0.05, 3, 0.74);
            if (m == 1) { // its doors, and a canopy
                for (int k = 0; k < 2; ++k) t.frame(x + 0.45 + k * 0.92, y + 0.06, x + 1.35 + k * 0.92, y + 2.4, 0.08, -0.2, {182, 184, 184});
                for (const double h : {1.24, 1.42}) t.flat(x + h, y + 0.8, x + h + 0.04, y + 1.5, -0.12, {214, 214, 210});
                t.flat(x - 0.3, y + 2.62, x1 + 0.3, y + 2.82, 1.0, {92, 95, 98});
            }
        }
        for (int m = 0; m < 4; ++m)
            t.flat(m * kB - 0.35, y, m * kB + 0.35, y + 3.5, 0.2, lit_by(light_, 1.08f)), t.groove(m * kB - 0.35, y + 1.16, m * kB + 0.35, y + 1.18, 0.7f),
                t.groove(m * kB - 0.35, y + 2.33, m * kB + 0.35, y + 2.35, 0.7f);
        t.flat(0, y + 3.5, 4 * kB, y + kG, 0.24, lit_by(light_, 1.04f));
    }
    { // a house door, a gate, ground floor flats
        const double y = kG;
        clad(y, light_, 0, 4 * kB);
        t.flat(0, y, 4 * kB, y + 0.55, 0.05, stone);
        // the door in its porch
        t.flat(0.6, y + 0.02, 2.9, y + 2.75, -0.5, lit_by(light_, 0.86f));
        Room hall = shop(330, Room::warm);
        hall.shop = false;
        t.window(0.85, y + 0.04, 1.75, y + 2.4, -0.55, hall, {86, 66, 48}, 0.09, 1), t.window(1.75, y + 0.04, 2.65, y + 2.4, -0.55, hall, {86, 66, 48}, 0.09, 1);
        t.flat(2.72, y + 1.25, 2.84, y + 1.65, -0.42, {190, 190, 186});
        t.flat(0.4, y + 2.75, 3.1, y + 2.95, 0.8, lit_by(light_, 1.1f));
        for (int m = 1; m < 3; ++m) // two windows behind bars
            for (int k = 0; k < 1; ++k) {
                const double x = m * kB + 0.75;
                t.window(x, y + 1.25, x + 1.9, y + 2.75, -0.15, home(340u + static_cast<unsigned>(m), m == 1), kWhiteFrame, 0.06, 2);
                t.rail(x, y + 1.25, x + 1.9, y + 2.75, {70, 72, 74}, 0.14);
                t.flat(x - 0.1, y + 1.17, x + 2.0, y + 1.25, 0.1, lit_by(light_, 1.12f));
            }
        t.flat(3 * kB + 0.35, y + 0.02, 4 * kB - 0.35, y + 2.65, -0.25, {126, 128, 128}); // the garage
        for (int k = 0; k < 12; ++k) t.flat(3 * kB + 0.4, y + 0.12 + k * 0.21, 4 * kB - 0.4, y + 0.14 + k * 0.21, -0.28, {84, 86, 86});
        t.flat(0, y + 3.55, 4 * kB, y + kG, 0.24, lit_by(light_, 1.1f)); // (as far out as anything: the row over it throws no shadow in)
    }
    { // the back: a bare plinth, a steel door, louvres
        clad(0, lit_by(stone, 1.25f), 0, 4 * kB);
        t.flat(1.0, 0.03, 2.0, 2.2, -0.12, {104, 108, 106}), t.flat(1.85, 1.0, 1.9, 1.15, -0.06, {180, 180, 176});
        for (int k = 0; k < 14; ++k)
            t.flat(kB + 0.8, 1.7 + k * 0.09, kB + 2.8, 1.74 + k * 0.09, 0.03, {146, 148, 147}),
                t.flat(kB + 0.8, 1.74 + k * 0.09, kB + 2.8, 1.79 + k * 0.09, -0.08, {62, 64, 64});
        Room r = home(350, false);
        t.window(3 * kB + 0.7, 1.6, 3 * kB + 2.5, 2.7, -0.15, r, kSilver, 0.05, 3);
        t.flat(0, 3.6, 4 * kB, kG, 0.24, lit_by(light_, 1.02f));
        for (int k = 0; k < 5; ++k) t.run(13.6 * grain(k, 3, 232), 3.6, 0.3, 2.2, 0.16f, static_cast<unsigned>(k));
    }
}

} // namespace
