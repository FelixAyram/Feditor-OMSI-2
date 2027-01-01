// Part of shop_paint.inc.cpp (inside its namespace): what one sees through the windows, 3.6 x 2.25 m of it: the room at the back a
// little out of focus, then what stands behind the glass. Plus the trades' little pictures and the crates before a grocer's.

using Pt = Pad::Pt;
using Tones = std::vector<Rgb>;
const Tones kPacks{{206, 44, 40}, {236, 184, 44}, {42, 96, 170}, {60, 146, 78}, {238, 236, 228}, {226, 118, 40}, {150, 60, 130}, {96, 178, 200}, {240, 214, 150}};
const Tones kQuiet{{236, 236, 232}, {214, 226, 226}, {190, 212, 206}, {220, 208, 190}, {150, 190, 200}, {238, 226, 200}};

// ---- things ----
void lamp(Pad& p, double x, double y, double r, Rgb c, float k = 0.5f) { // hangs from the ceiling
    p.line(x, y, x, kWindowHigh, 0.006, {40, 38, 36});
    p.glow(x, y - r * 0.3, r * 5.5, {255, 214, 150}, k);
    p.poly({{x - r, y - r * 0.5}, {x + r, y - r * 0.5}, {x + r * 0.35, y + r * 0.6}, {x - r * 0.35, y + r * 0.6}}, c, lit_by(c, 0.8f));
    p.oval(x, y - r * 0.5, r * 0.8, r * 0.2, {255, 246, 220}, 0.f);
}
void spots(Pad& p, double y, int n, float k = 0.22f) { // a row of small ones, each its cone of light
    for (int i = 0; i < n; ++i) {
        const double x = kWindowWide * (i + 0.5) / n;
        p.oval(x, y, 0.035, 0.022, {255, 252, 240}, 0.f), p.glow(x, y - 0.28, 0.5, {255, 238, 206}, k);
    }
}
void room(Pad& p, Rgb wall, Rgb floor, Rgb ceiling, int tubes) {
    const double W = kWindowWide, H = kWindowHigh, x0 = 0.5, x1 = W - 0.5, y0 = 0.6, y1 = 1.9;
    p.poly({{0, H}, {W, H}, {x1, y1}, {x0, y1}}, lit_by(ceiling, 0.86f), ceiling);
    p.poly({{0, 0}, {W, 0}, {x1, y0}, {x0, y0}}, lit_by(floor, 0.8f), floor);
    for (int i = -4; i <= 4; ++i) p.line(W / 2 + i * 0.29, y0, W / 2 + i * 0.6, 0, 0.004, lit_by(floor, 0.72f), 0.6f);
    for (const double y : {0.12, 0.27, 0.39, 0.48}) p.line(0, y, W, y, 0.004, lit_by(floor, 0.76f), 0.5f);
    p.poly({{0, 0}, {x0, y0}, {x0, y1}, {0, H}}, lit_by(wall, 0.84f), lit_by(wall, 0.66f)), p.poly({{W, 0}, {W, H}, {x1, y1}, {x1, y0}}, lit_by(wall, 0.78f), lit_by(wall, 0.6f));
    p.rect(x0, y0, x1, y1, wall, lit_by(wall, 0.84f));
    for (int i = 0; i < tubes; ++i) {
        const double u = (i + 0.5) / tubes, a = x0 + (x1 - x0) * u, b = W * u;
        p.poly({{a - 0.05, y1 + 0.02}, {a + 0.05, y1 + 0.02}, {b + 0.11, H - 0.03}, {b - 0.11, H - 0.03}}, {255, 254, 246});
        p.glow((a + b) / 2, H - 0.16, 0.7, {255, 250, 236}, 0.2f);
    }
}
using Row = std::function<void(double x0, double x1, double y, double high)>; // what stands on a board
void shelves(Pad& p, double x0, double y0, double x1, double y1, int n, Rgb wood, Rgb back, const Row& goods) {
    p.rect(x0, y0, x1, y1, back, lit_by(back, 0.8f));
    const double step = (y1 - y0) / n;
    for (int i = 0; i < n; ++i) {
        const double y = y0 + step * i;
        p.shade(x0, y + step * 0.78, x1, y + step, 0.55f, 1.f);
        goods(x0 + 0.02, x1 - 0.02, y + 0.03, step - 0.07);
        p.rect(x0, y, x1, y + 0.03, lit_by(wood, 1.15f), lit_by(wood, 0.8f));
    }
    for (const double x : {x0, x1 - 0.025}) p.rect(x, y0, x + 0.025, y1, lit_by(wood, 0.9f));
    p.rect(x0, y1 - 0.02, x1, y1 + 0.015, lit_by(wood, 1.1f));
}
Row boxes(Pad& p, Dice& r, const Tones& of, double w0, double w1, double fill = 1) {
    return [&p, &r, of, w0, w1, fill](double x0, double x1, double y, double high) {
        for (double x = x0; x < x1 - w0;) {
            const double w = r(w0, w1), t = high * r(0.55, 0.98);
            const int same = 1 + r.of(4);
            const Rgb c = r.of(of), l = r.of(of);
            const bool on = r() < fill;
            for (int k = 0; k < same && x + w < x1; ++k, x += w + 0.004)
                if (on) {
                    p.rect(x, y, x + w, y + t, lit_by(c, 1.06f), lit_by(c, 0.84f)), p.rect(x + w * 0.12, y + t * 0.42, x + w * 0.88, y + t * 0.72, mixed(l, {250, 248, 240}, 0.4f));
                    p.rect(x + w * 0.9, y, x + w, y + t, lit_by(c, 0.62f));
                }
        }
    };
}
void bottle(Pad& p, double x, double y, double t, Rgb c, Rgb label, bool wine = true) {
    const double w = t * (wine ? 0.13 : 0.17);
    p.soft_rect(x - w, y, x + w, y + t * 0.64, w * 0.5, c, lit_by(c, 0.75f)), p.rect(x - w * 0.38, y + t * 0.55, x + w * 0.38, y + t * 0.96, c);
    p.rect(x - w * 0.45, y + t * 0.86, x + w * 0.45, y + t, lit_by(label, 0.8f));
    p.rect(x - w * 0.92, y + t * 0.16, x + w * 0.92, y + t * 0.44, label), p.rect(x - w * 0.7, y + t * 0.05, x - w * 0.45, y + t * 0.6, {255, 255, 255}, 0.35f);
}
Row bottles(Pad& p, Dice& r, const Tones& of, double pitch) {
    return [&p, &r, of, pitch](double x0, double x1, double y, double high) {
        Rgb c = r.of(of), l{240, 234, 214};
        int left = 0;
        for (double x = x0 + pitch * 0.5; x < x1 - pitch * 0.4; x += pitch) {
            if (left-- <= 0) left = r.of(4), c = r.of(of), l = r.of({{240, 234, 214}, {30, 30, 32}, {214, 170, 70}, {178, 40, 40}});
            bottle(p, x, y, high * r(0.8, 0.96), c, l);
        }
    };
}
Row spines(Pad& p, Dice& r) {
    return [&p, &r](double x0, double x1, double y, double high) {
        static const Tones kSpines{{152, 40, 38}, {34, 62, 104}, {48, 88, 62}, {216, 204, 172}, {60, 54, 52}, {198, 142, 54}, {112, 60, 90}, {230, 226, 214}, {84, 120, 140}, {190, 88, 46}};
        for (double x = x0; x < x1 - 0.03;) {
            const double w = r(0.018, 0.045), t = high * r(0.68, 0.98);
            const Rgb c = r.of(kSpines);
            p.rect(x, y, x + w, y + t, lit_by(c, 1.05f), lit_by(c, 0.85f)), p.rect(x + w * 0.85, y, x + w, y + t, lit_by(c, 0.6f));
            p.rect(x + w * 0.2, y + t * 0.72, x + w * 0.75, y + t * 0.8, {236, 220, 170}, 0.8f);
            x += w + 0.002;
            if (r() < 0.03) x += 0.07;
        }
    };
}
void heap(Pad& p, Dice& r, double x0, double x1, double y, double high, double d, const Tones& of, float round = 0.5f) { // fruit piled up
    const int rows = (std::max)(1, static_cast<int>(high / (d * 0.62)));
    for (int k = rows - 1; k >= 0; --k)
        for (double x = x0 + d * 0.5 + (k % 2 ? d * 0.45 : 0); x < x1 - d * 0.35; x += d * 0.92) {
            const Rgb c = lit_by(r.of(of), static_cast<float>(r(0.88, 1.1)));
            p.oval(x + r(-0.1, 0.1) * d, y + d * 0.5 + k * d * 0.6 + r(-0.06, 0.06) * d, d * 0.52, d * 0.5, c, round);
        }
}
void leaves(Pad& p, Dice& r, double cx, double cy, double rx, double ry, int n, double size, Rgb c = {62, 112, 52}) {
    for (int i = 0; i < n; ++i) {
        const double a = r(0, 6.283), d = std::sqrt(r()), x = cx + std::cos(a) * d * rx, y = cy + std::sin(a) * d * ry, t = r(0, 6.283), l = size * r(0.7, 1.3);
        const Rgb k = lit_by(c, static_cast<float>(r(0.55, 1.4)));
        p.poly({{x + std::cos(t) * l, y + std::sin(t) * l}, {x - std::sin(t) * l * 0.36, y + std::cos(t) * l * 0.36}, {x - std::cos(t) * l, y - std::sin(t) * l}, {x + std::sin(t) * l * 0.36, y - std::cos(t) * l * 0.36}}, k);
    }
}
void plant(Pad& p, Dice& r, double x, double y, double t) {
    leaves(p, r, x, y + t * 0.66, t * 0.3, t * 0.34, 70, t * 0.09);
    p.poly({{x - t * 0.13, y + t * 0.3}, {x + t * 0.13, y + t * 0.3}, {x + t * 0.1, y}, {x - t * 0.1, y}}, {226, 222, 212}, {180, 176, 166});
}
void ledge(Pad& p, double y, Rgb c) { // the floor of the window, a step behind the glass
    p.rect(0, 0, kWindowWide, y, lit_by(c, 0.8f), lit_by(c, 0.55f)), p.rect(0, y, kWindowWide, y + 0.09, lit_by(c, 0.9f), lit_by(c, 1.12f));
    p.rect(0, y - 0.012, kWindowWide, y + 0.004, lit_by(c, 1.25f));
}
void ticket(Pad& p, Dice& r, double x, double y, double w, Rgb c = {248, 246, 236}) { // a price: strokes, no words
    p.rect(x, y, x + w, y + w * 0.62, c), p.rect(x + w * 0.12, y + w * 0.16, x + w * r(0.55, 0.85), y + w * 0.36, {30, 30, 32}, 0.8f), p.rect(x + w * 0.12, y + w * 0.46, x + w * 0.5, y + w * 0.52, {90, 90, 92}, 0.8f);
}
void head(Pad& p, double x, double y, double t, Rgb c) { p.line(x, y - t * 0.1, x, y + t * 0.05, t * 0.022, c), p.oval(x, y + t * 0.095, t * 0.043, t * 0.062, c, 0.3f); }

// A dummy t high in what is sold: 0 a dress, 1 a shirt and trousers, 2 a jacket, 3 a coat, 4 a skirt
void dummy(Pad& p, Dice& r, double x, double y, double t, int what, Rgb a, Rgb b) {
    const Rgb skin{226, 218, 206};
    const auto side = [&](const std::vector<Pt>& half, Rgb c) { // (its left half: the other is its mirror)
        std::vector<Pt> v;
        for (const auto& [dx, dy] : half) v.push_back({x - dx * t, y + dy * t});
        for (std::size_t i = half.size(); i-- > 0;) v.push_back({x + half[i].first * t, y + half[i].second * t});
        p.poly(v, lit_by(c, 1.1f), lit_by(c, 0.86f));
        for (auto& q : v) // (the shaded half)
            if (q.first < x) q.first = x + (x - q.first) * 0.15;
        p.poly(v, lit_by(c, 0.7f), 0.45f);
    };
    p.oval(x, y + 0.012, t * 0.13, 0.022, {120, 122, 124}, 0.2f), p.line(x, y, x, y + t * 0.5, 0.012, {170, 172, 174});
    if (what == 0 || what == 4) {
        for (const double s : {-1.0, 1.0}) p.line(x + s * t * 0.035, y + t * 0.03, x + s * t * 0.04, y + t * 0.36, t * 0.02, skin);
    } else {
        for (const double s : {-1.0, 1.0}) {
            const Rgb c = s < 0 ? b : lit_by(b, 0.82f);
            p.poly({{x, y + t * 0.5}, {x + s * t * 0.095, y + t * 0.52}, {x + s * t * 0.085, y + t * 0.05}, {x + s * t * 0.02, y + t * 0.05}}, c, lit_by(c, 0.8f));
            p.oval(x + s * t * 0.058, y + t * 0.03, t * 0.04, t * 0.02, {50, 40, 36}, 0.3f);
        }
    }
    for (const double s : {-1.0, 1.0}) { // arms
        const Rgb c = what == 0 ? skin : s < 0 ? a : lit_by(a, 0.75f);
        p.line(x + s * t * 0.105, y + t * 0.795, x + s * t * 0.135, y + t * 0.62, t * 0.026, c), p.line(x + s * t * 0.135, y + t * 0.62, x + s * t * 0.115, y + t * 0.47, t * 0.022, what == 1 ? skin : c);
        p.oval(x + s * t * 0.113, y + t * 0.45, t * 0.02, t * 0.028, skin, 0.2f);
    }
    head(p, x, y + t * 0.87, t, skin);
    if (what == 0) side({{0.045, 0.83}, {0.105, 0.815}, {0.095, 0.73}, {0.07, 0.62}, {0.115, 0.5}, {0.17, 0.28}, {0, 0.27}}, a), p.poly({{x - t * 0.03, y + t * 0.835}, {x + t * 0.03, y + t * 0.835}, {x, y + t * 0.77}}, skin), p.rect(x - t * 0.075, y + t * 0.605, x + t * 0.075, y + t * 0.63, lit_by(a, 0.6f));
    if (what == 4) side({{0.05, 0.835}, {0.11, 0.815}, {0.095, 0.7}, {0.08, 0.6}, {0, 0.59}}, a), side({{0.08, 0.61}, {0.105, 0.52}, {0.12, 0.36}, {0, 0.355}}, b);
    if (what == 1) {
        side({{0.05, 0.835}, {0.115, 0.815}, {0.1, 0.7}, {0.095, 0.5}, {0, 0.495}}, a);
        p.line(x, y + t * 0.5, x, y + t * 0.82, 0.004, lit_by(a, 0.6f));
        p.poly({{x - t * 0.04, y + t * 0.84}, {x + t * 0.04, y + t * 0.84}, {x, y + t * 0.79}}, lit_by(a, 1.3f));
    }
    if (what == 2 || what == 3) {
        side({{0.05, 0.84}, {0.125, 0.815}, {0.112, 0.7}, {0.1, 0.62}, {what == 3 ? 0.135 : 0.112, what == 3 ? 0.34 : 0.47}, {0, what == 3 ? 0.335 : 0.465}}, a);
        p.poly({{x - t * 0.035, y + t * 0.85}, {x + t * 0.035, y + t * 0.85}, {x, y + t * 0.67}}, {240, 240, 236}), p.poly({{x - 0.012, y + t * 0.83}, {x + 0.012, y + t * 0.83}, {x + 0.016, y + t * 0.71}, {x, y + t * 0.69}, {x - 0.016, y + t * 0.71}}, r.of({{150, 34, 40}, {36, 54, 96}, {60, 60, 62}}));
        for (const double s : {-1.0, 1.0}) p.poly({{x + s * t * 0.036, y + t * 0.85}, {x + s * t * 0.06, y + t * 0.79}, {x, y + t * 0.665}}, lit_by(a, s < 0 ? 1.28f : 0.62f));
        p.line(x, y + t * 0.48, x, y + t * 0.665, 0.004, lit_by(a, 0.5f));
    }
}
void hung_clothes(Pad& p, Dice& r, double x0, double x1, double y) { // on a rail
    p.line(x0, y, x1, y, 0.01, {190, 192, 194}), p.line(x0, y, x0, 0.5, 0.01, {150, 152, 154}), p.line(x1, y, x1, 0.5, 0.01, {150, 152, 154});
    for (double x = x0 + 0.05; x < x1 - 0.06; x += r(0.045, 0.075)) {
        const double t = r(0.42, 0.66);
        const Rgb c = r.of({{54, 60, 74}, {176, 60, 62}, {214, 208, 196}, {92, 110, 92}, {190, 150, 96}, {60, 88, 128}, {120, 78, 96}, {36, 36, 40}});
        p.poly({{x - 0.01, y - 0.03}, {x + 0.03, y - 0.03}, {x + 0.05, y - 0.08}, {x + 0.055, y - t}, {x - 0.03, y - t}, {x - 0.028, y - 0.08}}, c, lit_by(c, 0.75f)), p.line(x + 0.04, y - 0.1, x + 0.045, y - t, 0.005, lit_by(c, 0.55f));
    }
}
void shoe(Pad& p, double x, double y, double l, Rgb c, bool heel, bool left) {
    const double s = left ? -1 : 1;
    const auto at = [&](double a, double b) { return Pt{x + s * a * l, y + b * l}; };
    if (heel) {
        p.poly({at(-0.5, 0.42), at(-0.34, 0.5), at(-0.1, 0.26), at(0.24, 0.12), at(0.5, 0.08), at(0.5, 0.01), at(0.16, 0.01), at(-0.12, 0.14), at(-0.42, 0.3)}, lit_by(c, 1.15f), lit_by(c, 0.8f)), p.poly({at(-0.5, 0.36), at(-0.4, 0.33), at(-0.43, 0), at(-0.48, 0)}, lit_by(c, 0.6f));
    } else {
        p.poly({at(-0.5, 0.4), at(-0.2, 0.42), at(-0.04, 0.27), at(0.34, 0.2), at(0.5, 0.1), at(0.5, 0.03), at(-0.5, 0.03)}, lit_by(c, 1.15f), lit_by(c, 0.8f)), p.poly({at(-0.52, 0.06), at(0.53, 0.06), at(0.53, 0), at(-0.52, 0)}, {236, 234, 228});
        for (int k = 0; k < 3; ++k) p.line(at(-0.06 + 0.09 * k, 0.31 - 0.035 * k).first, at(0, 0.31 - 0.035 * k).second, at(0.0 + 0.09 * k, 0.25 - 0.03 * k).first, at(0, 0.25 - 0.03 * k).second, l * 0.012, {240, 240, 236});
    }
}
void hand_bag(Pad& p, double x, double y, double w, Rgb c) {
    p.ring(x, y + w * 0.75, w * 0.3, w * 0.34, w * 0.05, lit_by(c, 0.8f)), p.poly({{x - w * 0.42, y + w * 0.75}, {x + w * 0.42, y + w * 0.75}, {x + w * 0.52, y}, {x - w * 0.52, y}}, lit_by(c, 1.15f), lit_by(c, 0.78f));
    p.rect(x - w * 0.45, y + w * 0.44, x + w * 0.45, y + w * 0.47, lit_by(c, 0.6f)), p.oval(x, y + w * 0.44, w * 0.05, w * 0.05, {222, 186, 92}, 0.3f);
}
void glasses(Pad& p, double x, double y, double w, Rgb c, float dark) {
    for (const double s : {-1.0, 1.0}) p.oval(x + s * w * 0.27, y, w * 0.2, w * 0.15, {90, 100, 106}, 0.2f, dark), p.ring(x + s * w * 0.27, y, w * 0.22, w * 0.17, w * 0.045, c), p.line(x + s * w * 0.48, y + w * 0.05, x + s * w * 0.56, y + w * 0.06, w * 0.02, c);
    p.line(x - w * 0.06, y + w * 0.04, x + w * 0.06, y + w * 0.04, w * 0.022, c);
}
void phone(Pad& p, Dice& r, double x, double y, double t) {
    static const Tones a{{40, 60, 160}, {180, 50, 120}, {30, 130, 150}, {230, 130, 50}}, b{{120, 190, 240}, {250, 180, 120}, {150, 230, 190}, {250, 220, 140}};
    p.soft_rect(x - t * 0.25, y, x + t * 0.25, y + t, t * 0.05, {24, 24, 27}, {24, 24, 27}), p.soft_rect(x - t * 0.225, y + t * 0.03, x + t * 0.225, y + t * 0.97, t * 0.03, r.of(b), r.of(a));
    p.rect(x - t * 0.12, y + t * 0.68, x + t * 0.12, y + t * 0.74, {255, 255, 255}, 0.8f);
}
void croissant(Pad& p, double x, double y, double w) {
    for (int i = -2; i <= 2; ++i) p.oval(x + i * w * 0.18, y + w * (0.17 - 0.035 * i * i), w * (0.17 - 0.025 * std::abs(i)), w * (0.17 - 0.03 * std::abs(i)), i % 2 ? Rgb{206, 138, 62} : Rgb{188, 116, 46}, 0.55f);
}
void loaf(Pad& p, double x, double y, double w, double t, Rgb c) {
    p.oval(x, y + t * 0.5, w * 0.5, t * 0.5, c, 0.6f);
    for (int k = -1; k <= 1; ++k) p.line(x + k * w * 0.24 - w * 0.05, y + t * 0.52, x + k * w * 0.24 + w * 0.05, y + t * 0.86, t * 0.05, mixed(c, {250, 226, 176}, 0.6f));
}
void cake(Pad& p, Dice& r, double x, double y, double w) {
    const Rgb c = r.of({{246, 236, 218}, {96, 54, 36}, {240, 184, 196}, {250, 226, 150}});
    p.rect(x - w * 0.09, y, x + w * 0.09, y + w * 0.2, {220, 222, 222}), p.oval(x, y + w * 0.22, w * 0.62, w * 0.05, {236, 238, 238}, 0.1f);
    p.rect(x - w * 0.46, y + w * 0.24, x + w * 0.46, y + w * 0.62, c, lit_by(c, 0.84f)), p.oval(x, y + w * 0.62, w * 0.46, w * 0.09, lit_by(c, 1.1f), 0.1f), p.rect(x - w * 0.46, y + w * 0.38, x + w * 0.46, y + w * 0.42, lit_by(c, 0.7f));
    for (int k = 0; k < 6; ++k) p.oval(x - w * 0.36 + w * 0.145 * k, y + w * 0.68, w * 0.055, w * 0.055, {190, 30, 44}, 0.6f);
}
void wine_glass(Pad& p, double x, double y, double t) {
    p.oval(x, y + 0.004, t * 0.2, t * 0.03, {226, 232, 234}, 0.f, 0.7f), p.line(x, y, x, y + t * 0.5, t * 0.018, {232, 238, 240}), p.oval(x, y + t * 0.72, t * 0.19, t * 0.28, {216, 226, 230}, 0.2f, 0.42f);
    p.oval(x, y + t * 0.6, t * 0.15, t * 0.13, {120, 20, 34}, 0.2f, 0.7f), p.line(x - t * 0.12, y + t * 0.62, x - t * 0.12, y + t * 0.88, t * 0.015, {255, 255, 255}, 0.8f);
}
void chair(Pad& p, double x, double y, double w, Rgb c) { // seen from behind, its back to the glass
    for (const double s : {-1.0, 1.0}) p.rect(x + s * w * 0.42 - 0.014, y, x + s * w * 0.42 + 0.014, y + w * 2.0, lit_by(c, 1.1f), lit_by(c, 0.7f));
    p.rect(x - w * 0.42, y + w * 1.5, x + w * 0.42, y + w * 2.0, lit_by(c, 1.15f), lit_by(c, 0.85f)), p.rect(x - w * 0.42, y + w * 1.2, x + w * 0.42, y + w * 1.3, c), p.rect(x - w * 0.45, y + w * 0.92, x + w * 0.45, y + w * 1.0, lit_by(c, 0.8f));
}
void laid_table(Pad& p, Dice& r, double x, double y, double w, bool cloth, Rgb wood) {
    if (cloth) {
        p.poly({{x - w * 0.5, y + 0.72}, {x + w * 0.5, y + 0.72}, {x + w * 0.54, y + 0.16}, {x - w * 0.54, y + 0.16}}, {240, 238, 232}, {196, 192, 184});
        for (int k = -2; k <= 2; ++k) p.line(x + k * w * 0.2, y + 0.7, x + k * w * 0.215, y + 0.18, 0.008, {206, 202, 194});
        p.poly({{x - w * 0.5, y + 0.72}, {x + w * 0.5, y + 0.72}, {x + w * 0.42, y + 0.82}, {x - w * 0.42, y + 0.82}}, {250, 248, 244});
    } else p.line(x, y, x, y + 0.72, 0.025, {50, 48, 46}), p.poly({{x - w * 0.5, y + 0.7}, {x + w * 0.5, y + 0.7}, {x + w * 0.42, y + 0.8}, {x - w * 0.42, y + 0.8}}, lit_by(wood, 1.15f)), p.rect(x - w * 0.5, y + 0.67, x + w * 0.5, y + 0.705, lit_by(wood, 0.7f));
    for (const double s : {-0.28, 0.28}) {
        if (cloth) wine_glass(p, x + s * w * 0.62, y + 0.77, 0.24), p.poly({{x + s * w - 0.05, y + 0.76}, {x + s * w + 0.05, y + 0.76}, {x + s * w, y + 0.9}}, r.of({{150, 34, 40}, {236, 232, 220}, {60, 84, 72}}));
        else p.oval(x + s * w, y + 0.762, 0.07, 0.02, {240, 240, 236}, 0.1f), p.soft_rect(x + s * w - 0.035, y + 0.765, x + s * w + 0.035, y + 0.83, 0.012, {244, 242, 236}, {206, 202, 194}), p.oval(x + s * w, y + 0.83, 0.033, 0.009, {74, 46, 32}, 0.f);
    }
    if (cloth) p.rect(x - 0.012, y + 0.77, x + 0.012, y + 0.86, {244, 240, 226}), p.glow(x, y + 0.9, 0.3, {255, 196, 110}, 0.45f), p.oval(x, y + 0.885, 0.012, 0.024, {255, 236, 170}, 0.f);
}
void framed(Pad& p, double x0, double y0, double x1, double y1, Rgb frame, Rgb top, Rgb low) { p.rect(x0, y0, x1, y1, frame), p.rect(x0 + 0.025, y0 + 0.025, x1 - 0.025, y1 - 0.025, top, low); }
void washer(Pad& p, double x, double y, double w, Rgb c) {
    p.soft_rect(x, y, x + w, y + w * 1.3, 0.02, lit_by(c, 1.04f), lit_by(c, 0.86f)), p.rect(x + w * 0.05, y + w * 1.1, x + w * 0.95, y + w * 1.25, {70, 76, 82});
    p.oval(x + w * 0.78, y + w * 1.175, w * 0.045, w * 0.045, {220, 222, 224}), p.rect(x + w * 0.12, y + w * 1.14, x + w * 0.4, y + w * 1.21, {90, 210, 170});
    p.oval(x + w * 0.5, y + w * 0.58, w * 0.39, w * 0.39, {196, 200, 204}, 0.4f), p.oval(x + w * 0.5, y + w * 0.58, w * 0.3, w * 0.3, {52, 62, 72}, 0.5f), p.oval(x + w * 0.5, y + w * 0.47, w * 0.22, w * 0.14, {150, 180, 196}, 0.3f, 0.7f), p.oval(x + w * 0.4, y + w * 0.7, w * 0.07, w * 0.1, {240, 246, 248}, 0.f, 0.5f);
}
void car_front(Pad& p, double x, double y, double w, Rgb c) {
    const auto at = [&](double a, double b) { return Pt{x + a * w, y + b * w}; };
    for (const double s : {-1.0, 1.0}) p.soft_rect(x + s * 0.4 * w - 0.07 * w, y, x + s * 0.4 * w + 0.07 * w, y + 0.24 * w, 0.02, {30, 30, 32}, {18, 18, 20});
    p.poly({at(-0.36, 0.44), at(-0.27, 0.74), at(0.27, 0.74), at(0.36, 0.44)}, lit_by(c, 1.1f), c), p.poly({at(-0.32, 0.455), at(-0.245, 0.7), at(0.245, 0.7), at(0.32, 0.455)}, {120, 140, 152}, {48, 56, 62});
    p.soft_rect(x - 0.48 * w, y + 0.1 * w, x + 0.48 * w, y + 0.47 * w, 0.06 * w, lit_by(c, 1.15f), lit_by(c, 0.72f)), p.poly({at(-0.4, 0.47), at(0.4, 0.47), at(0.3, 0.41), at(-0.3, 0.41)}, lit_by(c, 1.3f));
    p.rect(x - 0.24 * w, y + 0.24 * w, x + 0.24 * w, y + 0.33 * w, {30, 32, 34}), p.rect(x - 0.44 * w, y + 0.11 * w, x + 0.44 * w, y + 0.17 * w, {48, 50, 52}), p.rect(x - 0.13 * w, y + 0.14 * w, x + 0.13 * w, y + 0.2 * w, {236, 236, 230});
    for (const double s : {-1.0, 1.0}) p.oval(x + s * 0.36 * w, y + 0.32 * w, 0.085 * w, 0.055 * w, {240, 244, 246}, 0.5f), p.oval(x + s * 0.5 * w, y + 0.5 * w, 0.045 * w, 0.03 * w, lit_by(c, 0.8f), 0.3f);
}
void burger(Pad& p, double x, double y, double w) {
    p.soft_rect(x - w * 0.46, y, x + w * 0.46, y + w * 0.2, w * 0.08, {226, 160, 84}, {186, 120, 54}), p.soft_rect(x - w * 0.5, y + w * 0.18, x + w * 0.5, y + w * 0.33, w * 0.05, {100, 56, 34}, {74, 40, 26});
    p.poly({{x - w * 0.5, y + w * 0.36}, {x + w * 0.5, y + w * 0.36}, {x + w * 0.38, y + w * 0.27}, {x + w * 0.2, y + w * 0.32}, {x, y + w * 0.24}, {x - w * 0.3, y + w * 0.32}}, {250, 198, 60}), p.soft_rect(x - w * 0.52, y + w * 0.35, x + w * 0.52, y + w * 0.43, w * 0.04, {110, 170, 60}, {84, 140, 44});
    p.each(x - w * 0.5, y + w * 0.42, x + w * 0.5, y + w * 0.86, [&](Pad::Px& q, double px, double py) {
        const double u = (px - x) / (w * 0.5), v = (py - y - w * 0.42) / (w * 0.4);
        if (u * u + v * v < 1) p.dab(q, lit_by({224, 152, 74}, 0.86f + 0.3f * static_cast<float>(v)));
    });
    for (int k = 0; k < 7; ++k) p.oval(x - w * 0.3 + w * 0.1 * k, y + w * (0.7 - 0.02 * (k - 3) * (k - 3) + 0.03 * (k % 2)), w * 0.022, w * 0.015, {250, 236, 200}, 0.f);
}
void cone(Pad& p, double x, double y, double t, const Tones& of, Dice& r) {
    p.poly({{x - t * 0.16, y + t * 0.52}, {x + t * 0.16, y + t * 0.52}, {x, y}}, {226, 168, 96}, {190, 128, 64});
    for (int k = -3; k <= 3; ++k) p.line(x + k * t * 0.05, y + t * 0.52, x + k * t * 0.05 + t * 0.09, y + t * 0.3, t * 0.006, {166, 108, 52}, 0.7f);
    p.oval(x - t * 0.09, y + t * 0.6, t * 0.13, t * 0.13, r.of(of), 0.5f), p.oval(x + t * 0.1, y + t * 0.61, t * 0.13, t * 0.13, r.of(of), 0.5f), p.oval(x, y + t * 0.78, t * 0.14, t * 0.14, r.of(of), 0.5f);
}
void sausages(Pad& p, double x, double y, int n) {
    for (int k = 0; k < n; ++k) p.oval(x + (k % 2 ? 0.012 : -0.012), y - 0.085 - 0.15 * k, 0.035, 0.08, {166, 62, 48}, 0.6f), p.oval(x, y - 0.16 - 0.15 * k, 0.008, 0.008, {220, 200, 170}, 0.f);
    p.line(x, y, x, y + 0.05, 0.005, {200, 200, 200});
}
void paint_can(Pad& p, double x, double y, double t, Rgb c) {
    const double w = t * 0.42;
    p.rect(x - w, y, x + w, y + t, {196, 200, 202}, {150, 154, 158}), p.rect(x - w, y + t * 0.16, x + w, y + t * 0.82, c, lit_by(c, 0.8f)), p.oval(x, y + t, w, t * 0.08, {214, 218, 220}, 0.1f), p.rect(x + w * 0.62, y, x + w, y + t, {30, 30, 30}, 0.25f), p.rect(x - w * 0.6, y + t * 0.36, x + w * 0.2, y + t * 0.6, {250, 250, 246}, 0.85f);
}
void tools(Pad& p, Dice& r, double x0, double y0, double x1, double y1) { // on their board
    p.rect(x0, y0, x1, y1, {196, 160, 110}, {168, 132, 86});
    for (double y = y0 + 0.05; y < y1; y += 0.09)
        for (double x = x0 + 0.05; x < x1; x += 0.09) p.oval(x, y, 0.007, 0.007, {110, 82, 52}, 0.f);
    int k = 0;
    for (double x = x0 + 0.12; x < x1 - 0.08; x += 0.21, ++k)
        for (double y = y0 + 0.06; y + 0.42 < y1; y += 0.5) {
            const Rgb grip = r.of({{206, 50, 40}, {236, 176, 40}, {36, 90, 160}, {40, 40, 42}});
            switch (r.of(5)) {
            case 0: p.line(x, y, x, y + 0.3, 0.014, {176, 122, 66}), p.soft_rect(x - 0.07, y + 0.29, x + 0.06, y + 0.35, 0.01, {120, 124, 128}, {82, 86, 90}); break;                     // a hammer
            case 1: p.line(x, y + 0.02, x, y + 0.15, 0.02, grip), p.line(x, y + 0.15, x, y + 0.36, 0.007, {200, 204, 208}); break;                                                      // a screwdriver
            case 2: p.line(x, y + 0.05, x, y + 0.3, 0.013, {180, 186, 190}), p.ring(x, y + 0.32, 0.045, 0.045, 0.02, {180, 186, 190}), p.ring(x, y + 0.03, 0.035, 0.035, 0.014, {180, 186, 190}); break; // a spanner
            case 3: p.poly({{x - 0.07, y + 0.36}, {x + 0.05, y + 0.36}, {x + 0.02, y}, {x - 0.02, y}}, {206, 210, 214}, {160, 166, 170}), p.soft_rect(x - 0.075, y + 0.3, x + 0.06, y + 0.4, 0.02, grip, grip); break; // a saw
            default: p.line(x - 0.03, y, x + 0.01, y + 0.2, 0.013, grip), p.line(x + 0.03, y, x - 0.01, y + 0.2, 0.013, grip), p.line(x + 0.01, y + 0.2, x - 0.02, y + 0.31, 0.012, {130, 134, 138}), p.line(x - 0.01, y + 0.2, x + 0.02, y + 0.31, 0.012, {130, 134, 138}); break; // pliers
            }
        }
}
void blooms(Pad& p, Dice& r, double cx, double cy, double rx, double ry, int n, double size, const Tones& of) {
    leaves(p, r, cx, cy - ry * 0.3, rx * 1.05, ry * 1.0, n * 2, size * 1.5);
    for (int i = 0; i < n; ++i) {
        const double a = r(0, 6.283), d = std::sqrt(r()), x = cx + std::cos(a) * d * rx, y = cy + std::sin(a) * d * ry, s = size * r(0.75, 1.2);
        const Rgb c = r.of(of);
        for (int k = 0; k < 5; ++k) p.oval(x + std::cos(k * 1.257 + a) * s * 0.55, y + std::sin(k * 1.257 + a) * s * 0.55, s * 0.55, s * 0.55, c, 0.35f);
        p.oval(x, y, s * 0.35, s * 0.35, lit_by(c, 0.62f), 0.2f);
    }
}
void flower_pail(Pad& p, Dice& r, double x, double y, double t, const Tones& of) {
    blooms(p, r, x, y + t * 0.74, t * 0.3, t * 0.26, 16, t * 0.055, of);
    p.poly({{x - t * 0.19, y + t * 0.46}, {x + t * 0.19, y + t * 0.46}, {x + t * 0.14, y}, {x - t * 0.14, y}}, {168, 174, 176}, {118, 124, 128}), p.rect(x - t * 0.2, y + t * 0.43, x + t * 0.2, y + t * 0.47, {200, 206, 208}), p.rect(x + t * 0.08, y, x + t * 0.14, y + t * 0.43, {60, 64, 68}, 0.3f);
}
const Tones kPetals[] = {{{214, 40, 60}, {180, 24, 44}}, {{250, 210, 70}, {246, 180, 40}}, {{244, 150, 180}, {250, 196, 210}}, {{246, 244, 238}}, {{150, 90, 190}, {190, 140, 220}}, {{240, 120, 50}, {250, 160, 70}}};
void cross_mark(Pad& p, double x, double y, double r, Rgb c) { p.rect(x - r, y - r * 0.34, x + r, y + r * 0.34, c), p.rect(x - r * 0.34, y - r, x + r * 0.34, y + r, c); }

// ---- the trades' little pictures, r to every side ----
void draw_mark(Pad& p, Trade t, double x, double y, double r, Rgb ink, Rgb ground) {
    const auto at = [&](double a, double b) { return Pt{x + a * r, y + b * r}; };
    const auto line = [&](double a, double b, double c, double d, double w, Rgb k) { p.line(x + a * r, y + b * r, x + c * r, y + d * r, w * r, k); };
    const auto oval = [&](double a, double b, double rx, double ry, Rgb k) { p.oval(x + a * r, y + b * r, rx * r, ry * r, k, 0.f); };
    const auto rect = [&](double a, double b, double c, double d, Rgb k) { p.rect(x + a * r, y + b * r, x + c * r, y + d * r, k); };
    switch (t) {
    case Trade::pharmacy: cross_mark(p, x, y, r, ink); break;
    case Trade::bakery: // an ear of wheat
        line(0, -1, 0, 0.6, 0.06, ink);
        for (int k = 0; k < 4; ++k)
            for (const double s : {-1.0, 1.0}) p.poly({at(0, -0.1 + 0.27 * k), at(s * 0.42, 0.18 + 0.27 * k), at(s * 0.3, 0.42 + 0.27 * k), at(s * 0.03, 0.2 + 0.27 * k)}, ink);
        break;
    case Trade::cafe: p.soft_rect(x - r * 0.7, y - r * 0.55, x + r * 0.4, y + r * 0.35, r * 0.25, ink, ink), p.ring(x + r * 0.45, y - r * 0.05, r * 0.34, r * 0.3, r * 0.12, ink), rect(-0.9, -0.82, 0.7, -0.7, ink);
        for (const double s : {-0.42, -0.12, 0.18}) line(s, 0.5, s + 0.08, 0.72, 0.045, ink), line(s + 0.08, 0.72, s, 0.95, 0.045, ink);
        break;
    case Trade::restaurant:
        for (const double s : {-0.62, -0.42, -0.22}) line(s, 0.35, s, 0.95, 0.05, ink);
        line(-0.62, 0.35, -0.22, 0.35, 0.06, ink), line(-0.42, 0.35, -0.42, -0.9, 0.09, ink), p.poly({at(0.3, 0.95), at(0.62, 0.6), at(0.62, -0.05), at(0.42, -0.05), at(0.3, -0.05)}, ink), line(0.42, 0, 0.42, -0.9, 0.09, ink);
        break;
    case Trade::bar: p.poly({at(-0.75, 0.8), at(0.75, 0.8), at(0, -0.1)}, ink), line(0, 0, 0, -0.8, 0.05, ink), rect(-0.4, -0.92, 0.4, -0.8, ink), oval(0.12, 0.5, 0.14, 0.14, ground); break;
    case Trade::grocer: oval(-0.26, -0.15, 0.48, 0.6, ink), oval(0.26, -0.15, 0.48, 0.6, ink), line(0, 0.35, 0.1, 0.75, 0.06, ink), p.poly({at(0.1, 0.55), at(0.62, 0.95), at(0.5, 0.52)}, ink); break;
    case Trade::supermarket: line(-0.95, 0.65, -0.68, 0.65, 0.06, ink), line(-0.68, 0.65, -0.42, -0.35, 0.06, ink), p.poly({at(-0.6, 0.42), at(0.9, 0.42), at(0.7, -0.22), at(-0.45, -0.22)}, ink), line(-0.42, -0.42, 0.7, -0.42, 0.05, ink), oval(-0.25, -0.72, 0.16, 0.16, ink), oval(0.52, -0.72, 0.16, 0.16, ink); break;
    case Trade::clothes: p.ring(x, y + r * 0.62, r * 0.2, r * 0.22, r * 0.08, ink), line(0, 0.4, 0, 0.22, 0.05, ink), line(0, 0.22, -0.95, -0.4, 0.07, ink), line(0, 0.22, 0.95, -0.4, 0.07, ink), line(-0.95, -0.4, 0.95, -0.4, 0.07, ink); break;
    case Trade::shoes: p.poly({at(-0.95, 0.6), at(-0.55, 0.7), at(-0.1, 0.15), at(0.55, -0.2), at(0.95, -0.38), at(0.95, -0.55), at(0.3, -0.55), at(-0.3, -0.12), at(-0.72, 0.2)}, ink), p.poly({at(-0.95, 0.45), at(-0.72, 0.35), at(-0.78, -0.55), at(-0.9, -0.55)}, ink); break;
    case Trade::hairdresser: line(-0.35, -0.3, 0.5, 0.95, 0.09, ink), line(0.35, -0.3, -0.5, 0.95, 0.09, ink), p.ring(x - r * 0.45, y - r * 0.6, r * 0.3, r * 0.34, r * 0.1, ink), p.ring(x + r * 0.45, y - r * 0.6, r * 0.3, r * 0.34, r * 0.1, ink); break;
    case Trade::hardware: line(-0.7, -0.75, 0.35, 0.3, 0.13, ink), p.poly({at(0.02, 0.6), at(0.6, 0.02), at(0.9, 0.32), at(0.62, 0.62), at(0.3, 0.88)}, ink); break;
    case Trade::bank: p.poly({at(-0.95, 0.35), at(0.95, 0.35), at(0, 0.95)}, ink), rect(-0.9, -0.85, 0.9, -0.65, ink);
        for (const double s : {-0.62, -0.2, 0.2, 0.62}) rect(s - 0.11, -0.6, s + 0.11, 0.28, ink);
        break;
    case Trade::kiosk: rect(-0.75, -0.85, 0.75, 0.85, ink), rect(-0.55, 0.45, 0.55, 0.65, ground), rect(-0.55, -0.1, -0.05, 0.32, ground);
        for (const double b : {0.24, 0.02, -0.36, -0.58}) rect(b > 0 ? 0.08 : -0.55, b, 0.55, b + 0.08, ground);
        break;
    case Trade::phones: p.soft_rect(x - r * 0.45, y - r * 0.95, x + r * 0.45, y + r * 0.95, r * 0.12, ink, ink), rect(-0.34, -0.62, 0.34, 0.72, ground), oval(0, -0.79, 0.08, 0.08, ground); break;
    case Trade::books: p.poly({at(-0.95, 0.6), at(-0.04, 0.42), at(-0.04, -0.72), at(-0.95, -0.5)}, ink), p.poly({at(0.95, 0.6), at(0.04, 0.42), at(0.04, -0.72), at(0.95, -0.5)}, ink);
        for (const double b : {0.28, 0.06, -0.16}) line(-0.78, b + 0.1, -0.2, b, 0.03, ground), line(0.78, b + 0.1, 0.2, b, 0.03, ground);
        break;
    case Trade::furniture: p.soft_rect(x - r * 0.7, y - r * 0.1, x + r * 0.7, y + r * 0.6, r * 0.2, ink, ink), p.soft_rect(x - r * 0.98, y - r * 0.55, x - r * 0.55, y + r * 0.2, r * 0.14, ink, ink), p.soft_rect(x + r * 0.55, y - r * 0.55, x + r * 0.98, y + r * 0.2, r * 0.14, ink, ink), rect(-0.7, -0.5, 0.7, -0.05, ink), line(-0.55, -0.06, 0.55, -0.06, 0.025, ground), rect(-0.75, -0.75, -0.6, -0.5, ink), rect(0.6, -0.75, 0.75, -0.5, ink); break;
    case Trade::optician: p.ring(x - r * 0.5, y, r * 0.44, r * 0.4, r * 0.11, ink), p.ring(x + r * 0.5, y, r * 0.44, r * 0.4, r * 0.11, ink), line(-0.1, 0.12, 0.1, 0.12, 0.06, ink), line(-0.94, 0.12, -0.98, 0.3, 0.05, ink), line(0.94, 0.12, 0.98, 0.3, 0.05, ink); break;
    case Trade::florist:
        for (int k = 0; k < 5; ++k) oval(0.36 * std::cos(k * 1.2566 + 1.57), 0.35 + 0.36 * std::sin(k * 1.2566 + 1.57), 0.26, 0.26, ink);
        oval(0, 0.35, 0.16, 0.16, ground), line(0, -0.1, 0, -0.95, 0.06, ink), p.poly({at(0, -0.75), at(0.55, -0.25), at(0.45, -0.65)}, ink), p.poly({at(0, -0.6), at(-0.55, -0.15), at(-0.42, -0.52)}, ink);
        break;
    case Trade::garage: p.poly({at(-0.62, 0.05), at(-0.42, 0.52), at(0.42, 0.52), at(0.62, 0.05)}, ink), p.poly({at(-0.46, 0.08), at(-0.32, 0.4), at(0.32, 0.4), at(0.46, 0.08)}, ground), p.soft_rect(x - r * 0.85, y - r * 0.5, x + r * 0.85, y + r * 0.1, r * 0.14, ink, ink), oval(-0.55, -0.18, 0.14, 0.1, ground), oval(0.55, -0.18, 0.14, 0.1, ground), rect(-0.75, -0.75, -0.45, -0.45, ink), rect(0.45, -0.75, 0.75, -0.45, ink); break;
    case Trade::fast_food:
        p.each(x - r * 0.85, y + r * 0.1, x + r * 0.85, y + r * 0.8, [&](Pad::Px& q, double px, double py) {
            const double u = (px - x) / (0.85 * r), v = (py - y - 0.1 * r) / (0.65 * r);
            if (u * u + v * v < 1) p.dab(q, ink);
        });
        p.soft_rect(x - r * 0.9, y - r * 0.2, x + r * 0.9, y + r * 0.02, r * 0.1, ink, ink), p.soft_rect(x - r * 0.85, y - r * 0.7, x + r * 0.85, y - r * 0.3, r * 0.14, ink, ink);
        break;
    case Trade::butcher: p.oval(x - r * 0.15, y + r * 0.2, r * 0.62, r * 0.6, ink, 0.f), line(0.2, -0.2, 0.72, -0.72, 0.13, ink), oval(0.68, -0.86, 0.14, 0.14, ink), oval(0.86, -0.68, 0.14, 0.14, ink), oval(-0.2, 0.28, 0.2, 0.18, ground); break;
    case Trade::ice_cream: p.poly({at(-0.45, 0.05), at(0.45, 0.05), at(0, -1)}, ink), oval(0, 0.4, 0.5, 0.48, ink), line(-0.42, 0.08, 0.42, 0.08, 0.05, ground); break;
    case Trade::laundry: p.poly({at(-0.4, 0.8), at(-0.15, 0.68), at(0.15, 0.68), at(0.4, 0.8), at(0.95, 0.35), at(0.68, 0.02), at(0.46, 0.2), at(0.46, -0.85), at(-0.46, -0.85), at(-0.46, 0.2), at(-0.68, 0.02), at(-0.95, 0.35)}, ink); break;
    case Trade::gifts: rect(-0.75, -0.85, 0.75, 0.25, ink), rect(-0.85, 0.25, 0.85, 0.5, ink), rect(-0.1, -0.85, 0.1, 0.5, ground), p.ring(x - r * 0.3, y + r * 0.7, r * 0.28, r * 0.2, r * 0.09, ink), p.ring(x + r * 0.3, y + r * 0.7, r * 0.28, r * 0.2, r * 0.09, ink); break;
    default: break;
    }
}

// ---- before the shop: what lies in the crates, seen from above and before ----
void draw_crates(Pad& p, int what) { // 2.4 x 0.6 m, five of them side by side
    Dice r{static_cast<unsigned>(what) * 7u + 5u};
    p.rect(0, 0, 2.4, 0.6, {70, 52, 38});
    if (what == kBlooms) {
        leaves(p, r, 1.2, 0.3, 1.3, 0.32, 500, 0.05);
        for (int k = 0; k < 8; ++k) blooms(p, r, 0.15 + 0.3 * k, 0.3 + (k % 2 ? 0.06 : -0.04), 0.14, 0.2, 16, 0.035, kPetals[k % 6]);
        return;
    }
    static const Tones kFruits[2][5] = {{{{238, 136, 34}, {244, 150, 44}}, {{196, 36, 34}, {210, 70, 44}}, {{240, 208, 60}, {232, 190, 50}}, {{122, 166, 52}, {150, 182, 66}}, {{98, 40, 84}, {76, 34, 70}}},
                                        {{{210, 46, 34}, {222, 62, 40}}, {{70, 124, 50}, {92, 146, 62}}, {{176, 140, 92}, {156, 120, 74}}, {{226, 120, 40}, {236, 134, 52}}, {{236, 232, 214}, {214, 206, 180}}}};
    for (int k = 0; k < 5; ++k) {
        const double x0 = 0.48 * k + 0.02, x1 = x0 + 0.44;
        p.rect(x0, 0.03, x1, 0.57, {190, 150, 100}, {160, 120, 76}), p.rect(x0 + 0.025, 0.055, x1 - 0.025, 0.545, {60, 46, 34});
        if (what == kWares) boxes(p, r, kPacks, 0.05, 0.1)(x0 + 0.03, x1 - 0.03, 0.06, 0.42);
        else if (what == kGreens && k == 1)
            for (int q = 0; q < 6; ++q) leaves(p, r, x0 + 0.1 + 0.12 * (q % 3), 0.18 + 0.22 * (q / 3), 0.09, 0.09, 40, 0.04, {110, 170, 70});
        else heap(p, r, x0 + 0.03, x1 - 0.03, 0.055, 0.44, what == kFruit && k == 4 ? 0.035 : 0.075, kFruits[what == kGreens][k]);
        ticket(p, r, x0 + 0.15, 0.36, 0.14, k % 2 ? Rgb{250, 226, 90} : Rgb{250, 250, 246});
    }
}

// ---- the windows ----
void draw_window(Pad& p, Trade t, bool second, const ShopStyle& s) {
    Dice r{static_cast<unsigned>(t) * 31u + (second ? 1717u : 17u)};
    const double W = kWindowWide, H = kWindowHigh;
    const Rgb pale{232, 230, 224}, planks{160, 118, 78}, dark{56, 44, 38}, white{244, 244, 240};
    const auto back = [&] { p.soften(3); };
    switch (t) {
    case Trade::pharmacy: {
        room(p, {236, 240, 238}, {206, 210, 208}, {246, 248, 246}, 3);
        for (const double x : {0.62, 1.42, 2.22}) shelves(p, x, 0.62, x + 0.76, 1.84, 5, {240, 242, 240}, {214, 226, 222}, boxes(p, r, kQuiet, 0.04, 0.09));
        back();
        p.rect(0.7, 0, 2.7, 0.78, {248, 250, 248}, {200, 206, 204}), p.rect(0.7, 0.78, 2.7, 0.83, {60, 160, 110}), p.rect(0.7, 0.3, 2.7, 0.36, {40, 150, 96});
        ledge(p, 0.16, {236, 238, 236});
        for (int k = 0; k < 4; ++k) // packets piled up, tubes and bottles
            for (int q = 0; q < 4 - k; ++q) {
                const double x = 0.25 + 0.17 * q + 0.085 * k, y = 0.24 + 0.14 * k;
                p.rect(x, y, x + 0.16, y + 0.135, {250, 250, 248}, {222, 226, 226}), p.rect(x, y + 0.04, x + 0.16, y + 0.08, k % 2 ? Rgb{40, 140, 190} : Rgb{40, 160, 104}), p.rect(x + 0.02, y + 0.095, x + 0.09, y + 0.11, {90, 96, 98});
            }
        for (int k = 0; k < 6; ++k) bottle(p, 2.42 + 0.16 * k, 0.24, 0.3 + 0.05 * (k % 3), k % 2 ? Rgb{240, 240, 238} : Rgb{206, 226, 214}, k % 2 ? Rgb{70, 170, 130} : Rgb{230, 150, 170}, false);
        framed(p, 1.32, 0.95, 2.12, 2.0, {250, 250, 248}, {190, 224, 210}, {232, 244, 238}); // a poster: a leaf, a few lines
        p.poly({{1.5, 1.35}, {1.62, 1.66}, {1.96, 1.84}, {1.88, 1.5}, {1.64, 1.34}}, {92, 176, 110}, {52, 140, 84}), p.line(1.48, 1.3, 1.9, 1.78, 0.008, {226, 244, 226}), p.rect(1.42, 1.12, 2.0, 1.16, {40, 130, 86}), p.rect(1.42, 1.03, 1.8, 1.06, {120, 150, 140});
        break;
    }
    case Trade::bakery: {
        room(p, {214, 172, 120}, {150, 104, 68}, {232, 214, 184}, 0);
        shelves(p, 0.56, 0.7, 3.04, 1.84, 3, planks, {150, 102, 62}, [&](double x0, double x1, double y, double high) {
            for (double x = x0 + 0.14; x < x1 - 0.1; x += 0.27) loaf(p, x, y, 0.26, (std::min)(high * 0.75, 0.17), r.of({{196, 128, 58}, {172, 100, 44}, {214, 156, 84}, {140, 84, 44}}));
        });
        back();
        lamp(p, 0.9, 1.86, 0.11, {60, 50, 44}), lamp(p, 1.8, 1.86, 0.11, {60, 50, 44}), lamp(p, 2.7, 1.86, 0.11, {60, 50, 44});
        for (int k = 0; k < 9; ++k) { // baguettes in a basket
            const double x = 3.05 + 0.045 * k;
            p.line(x, 0.4, x + 0.05 * (k - 4), 1.12 + 0.05 * (k % 3), 0.035, lit_by({206, 146, 74}, 0.86f + 0.06f * static_cast<float>(k % 4)));
        }
        ledge(p, 0.2, {150, 104, 64});
        p.poly({{2.92, 0.7}, {3.52, 0.7}, {3.44, 0.27}, {3.0, 0.27}}, {186, 140, 84}, {140, 98, 56});
        for (int k = 0; k < 6; ++k) p.line(2.94, 0.33 + 0.07 * k, 3.5, 0.33 + 0.07 * k, 0.008, {112, 76, 42});
        p.rect(0.12, 0.66, 2.8, 0.69, {226, 232, 232}, {170, 178, 180}); // a glass shelf with cakes over the pastries
        for (int k = 0; k < 6; ++k) cake(p, r, 0.4 + 0.44 * k, 0.69, 0.34);
        for (int k = 0; k < 11; ++k) croissant(p, 0.24 + 0.245 * k, 0.35 + 0.02 * (k % 2), 0.23);
        for (int k = 0; k < 13; ++k) p.oval(0.2 + 0.205 * k, 0.285, 0.085, 0.055, k % 3 ? Rgb{222, 164, 88} : Rgb{120, 66, 38}, 0.5f), p.oval(0.2 + 0.205 * k, 0.3, 0.035, 0.018, k % 3 ? Rgb{196, 40, 50} : Rgb{250, 236, 210}, 0.3f);
        break;
    }
    case Trade::cafe: {
        const Rgb wall = second ? Rgb{206, 200, 186} : Rgb{92, 66, 50};
        room(p, wall, second ? Rgb{176, 142, 104} : Rgb{104, 74, 54}, second ? Rgb{236, 232, 224} : Rgb{120, 92, 70}, 0);
        p.rect(1.9, 1.02, 3.0, 1.82, {36, 40, 38}, {30, 33, 32}), p.rect(1.88, 1.0, 3.02, 1.03, planks); // what there is, in chalk
        for (int k = 0; k < 7; ++k) p.rect(1.98, 1.7 - 0.09 * k, 1.98 + r(0.3, 0.6), 1.72 - 0.09 * k, {214, 214, 204}), p.rect(2.75, 1.7 - 0.09 * k, 2.88, 1.72 - 0.09 * k, {230, 200, 110});
        shelves(p, 0.62, 1.08, 1.72, 1.8, 2, planks, lit_by(wall, 0.8f), boxes(p, r, {{236, 234, 226}, {196, 150, 90}, {60, 52, 46}, {180, 70, 50}}, 0.05, 0.1, 0.8));
        p.rect(0.6, 0.35, 3.0, 0.86, second ? Rgb{226, 222, 212} : Rgb{128, 88, 58}, second ? Rgb{190, 184, 172} : Rgb{84, 58, 40}), p.rect(0.56, 0.86, 3.04, 0.92, {190, 150, 100});
        p.soft_rect(0.95, 0.92, 1.5, 1.24, 0.03, {214, 218, 220}, {130, 136, 140}), p.rect(1.0, 1.13, 1.45, 1.17, {190, 40, 36}), p.rect(1.05, 0.94, 1.4, 1.02, {48, 50, 52}); // the machine
        for (int k = 0; k < 5; ++k) p.oval(1.05 + 0.09 * k, 1.27, 0.035, 0.03, white, 0.2f);
        back();
        for (const double x : {0.6, 1.4, 2.2, 3.0}) lamp(p, x, 1.72 + 0.05 * std::sin(x * 9), 0.1, second ? Rgb{40, 42, 44} : Rgb{190, 130, 60}, 0.55f);
        for (const double x : {0.75, 2.05, 3.2}) laid_table(p, r, x, -0.04, 0.72, false, planks);
        for (const double x : {0.4, 1.12, 1.68, 2.44, 2.86}) chair(p, x, 0, 0.4, second ? Rgb{196, 150, 96} : Rgb{74, 48, 34});
        plant(p, r, 3.42, 0.1, 0.8);
        break;
    }
    case Trade::restaurant: {
        if (second && (s.asian() || s.kind == ShopStyle::tropics)) { // wood, paper lamps, stools along a counter
            room(p, {186, 140, 92}, {120, 84, 56}, {150, 110, 74}, 0);
            for (int k = 0; k < 22; ++k) p.rect(0.5 + 0.12 * k, 0.6, 0.53 + 0.12 * k, 1.9, {120, 82, 50});
            for (int k = 0; k < 6; ++k) framed(p, 0.62 + 0.4 * k, 1.3, 0.92 + 0.4 * k, 1.78, {90, 60, 40}, {246, 236, 210}, {236, 220, 186}), p.rect(0.72 + 0.4 * k, 1.42, 0.8 + 0.4 * k, 1.7, {50, 40, 36}, 0.8f);
            back();
            for (const double x : {0.5, 1.15, 1.8, 2.45, 3.1}) p.line(x, 1.95, x, H, 0.006, {40, 30, 26}), p.glow(x, 1.74, 0.6, {255, 190, 110}, 0.45f), p.oval(x, 1.75, 0.16, 0.2, {250, 226, 176}, 0.25f), p.rect(x - 0.07, 1.93, x + 0.07, 1.96, {40, 30, 26}), p.rect(x - 0.07, 1.54, x + 0.07, 1.57, {40, 30, 26});
            p.rect(0, 0.3, W, 0.84, {140, 96, 60}, {92, 62, 40}), p.rect(0, 0.84, W, 0.91, {214, 170, 114}, {176, 132, 84});
            for (int k = 0; k < 6; ++k) {
                const double x = 0.35 + 0.58 * k;
                p.poly({{x - 0.12, 1.02}, {x + 0.12, 1.02}, {x + 0.07, 0.91}, {x - 0.07, 0.91}}, {176, 40, 36}, {130, 26, 26}), p.oval(x, 1.02, 0.12, 0.028, {236, 206, 140}, 0.1f), p.line(x + 0.02, 1.03, x + 0.2, 1.14, 0.006, {90, 56, 36}), p.line(x + 0.05, 1.03, x + 0.22, 1.12, 0.006, {90, 56, 36});
                p.line(x, 0, x, 0.52, 0.02, {60, 44, 36}), p.oval(x, 0.54, 0.16, 0.045, {150, 48, 40}, 0.3f);
            }
            break;
        }
        const Rgb wall = second ? Rgb{120, 44, 40} : Rgb{196, 160, 112};
        room(p, wall, {120, 80, 54}, {206, 186, 154}, 0);
        shelves(p, 0.6, 0.95, 1.35, 1.8, 3, planks, {90, 60, 42}, bottles(p, r, {{40, 60, 40}, {60, 26, 30}, {120, 90, 40}}, 0.075));
        for (const double x : {1.75, 2.35}) framed(p, x, 1.2, x + 0.42, 1.72, {186, 150, 80}, {206, 214, 206}, {120, 130, 96});
        for (const double x : {1.52, 2.27, 2.93}) p.glow(x, 1.6, 0.42, {255, 206, 130}, 0.5f), p.oval(x, 1.56, 0.045, 0.07, {255, 238, 196}, 0.f);
        back();
        for (const double x : {0.62, 1.8, 2.98}) laid_table(p, r, x, 0, 0.86, true, planks);
        for (const double x : {0.05, 1.2, 2.38, 3.55}) chair(p, x, 0, 0.42, second ? Rgb{60, 40, 32} : Rgb{122, 80, 50});
        for (const double x0 : {0.0, W - 0.42}) // curtains
            p.each(x0, 0.2, x0 + 0.42, H, [&](Pad::Px& q, double x, double y) {
                const double in = x0 > 1 ? (W - x) : x, edge = 0.42 - 0.2 * std::exp(-(y - 1.0) * (y - 1.0) * 8);
                if (in < edge) p.dab(q, lit_by(second ? Rgb{196, 170, 118} : Rgb{136, 34, 38}, 0.8f + 0.26f * static_cast<float>(std::sin(in * 70))));
            });
        break;
    }
    case Trade::bar: {
        room(p, {66, 48, 42}, {70, 50, 40}, {52, 42, 38}, 0);
        p.rect(0.6, 0.98, 3.0, 1.84, {236, 178, 104}, {206, 132, 66}); // the bottles stand before a wall of light
        shelves(p, 0.6, 0.98, 3.0, 1.84, 3, {70, 46, 34}, {222, 160, 88}, bottles(p, r, {{70, 110, 60}, {150, 80, 36}, {214, 214, 200}, {60, 90, 130}, {120, 30, 40}, {200, 150, 60}}, 0.085));
        back();
        p.rect(0.35, 0.25, 3.25, 0.9, {110, 70, 46}, {60, 40, 30}), p.rect(0.28, 0.9, 3.32, 0.97, {190, 134, 82}, {130, 86, 52});
        for (int k = 0; k < 6; ++k) framed(p, 0.45 + 0.46 * k, 0.33, 0.85 + 0.46 * k, 0.82, {86, 54, 36}, {120, 78, 50}, {92, 60, 40});
        for (int k = 0; k < 4; ++k) p.rect(1.6 + 0.12 * k, 0.97, 1.63 + 0.12 * k, 1.12, {214, 184, 96}), p.line(1.615 + 0.12 * k, 1.12, 1.615 + 0.12 * k, 1.27, 0.018, r.of({{180, 40, 40}, {40, 90, 60}, {40, 60, 130}, {230, 200, 90}}));
        for (const double x : {0.6, 1.2, 2.4, 3.0}) lamp(p, x, 1.78, 0.12, {150, 40, 34}, 0.5f);
        for (const double x : {0.5, 1.15, 1.8, 2.45, 3.1}) p.line(x, 0, x, 0.62, 0.02, {170, 172, 174}), p.oval(x, 0.02, 0.14, 0.03, {120, 122, 124}, 0.2f), p.oval(x, 0.65, 0.17, 0.055, {126, 34, 34}, 0.45f), p.ring(x, 0.3, 0.11, 0.035, 0.014, {170, 172, 174});
        for (const double x : {0.9, 2.1, 2.75}) wine_glass(p, x, 0.96, 0.22);
        break;
    }
    case Trade::grocer: {
        room(p, second ? Rgb{226, 222, 208} : Rgb{216, 206, 176}, {150, 128, 104}, {238, 236, 226}, 2);
        shelves(p, 0.54, 0.62, 3.06, 1.86, 4, second ? Rgb{214, 216, 214} : planks, {190, 176, 146}, boxes(p, r, kPacks, 0.045, 0.1));
        back();
        for (int k = 0; k < 5 && !second; ++k) p.oval(2.5 + 0.2 * k, 1.86 - 0.05 * (k % 2), 0.06, 0.15, k % 2 ? Rgb{150, 60, 44} : Rgb{196, 150, 96}, 0.5f), p.line(2.5 + 0.2 * k, 2.0, 2.5 + 0.2 * k, H, 0.005, {90, 80, 70});
        if (second) { // the cold shelf with the drinks
            p.rect(0.1, 0.25, 1.35, 1.95, {60, 64, 68}), p.rect(0.15, 0.32, 1.3, 1.82, {230, 244, 250}, {206, 226, 234}), p.rect(0.15, 1.84, 1.3, 1.93, {196, 40, 38});
            for (int k = 0; k < 4; ++k) bottles(p, r, {{190, 40, 40}, {60, 140, 70}, {236, 150, 40}, {70, 120, 190}, {90, 50, 36}}, 0.085)(0.18, 1.27, 0.36 + 0.36 * k, 0.33), p.rect(0.15, 0.33 + 0.36 * k, 1.3, 0.36 + 0.36 * k, {170, 180, 186});
            p.line(0.725, 0.32, 0.725, 1.82, 0.012, {60, 64, 68});
        }
        ledge(p, 0.12, {120, 92, 64});
        static const Tones kOf[7] = {{{240, 140, 36}}, {{200, 40, 36}, {214, 70, 44}}, {{120, 164, 54}}, {{242, 210, 66}}, {{214, 60, 44}}, {{100, 150, 60}, {130, 176, 80}}, {{120, 50, 96}}};
        for (int row = 1; row >= 0; --row)
            for (int k = 0; k < 6; ++k) {
                const double x0 = second ? 1.45 + 0.36 * k : 0.06 + 0.59 * k, w = second ? 0.34 : 0.56, y = 0.2 + 0.36 * row;
                if (x0 + w > W + 0.2) continue;
                heap(p, r, x0 + 0.02, x0 + w - 0.02, y + 0.1, 0.24, 0.085, kOf[(k * 3 + row * 2) % 7]);
                p.rect(x0, y, x0 + w, y + 0.15, {196, 156, 102}, {156, 116, 72}), p.rect(x0, y + 0.07, x0 + w, y + 0.082, {110, 80, 50}), ticket(p, r, x0 + w * 0.3, y + 0.12, 0.15, k % 2 ? Rgb{250, 226, 90} : white);
            }
        break;
    }
    case Trade::supermarket: {
        room(p, {232, 234, 232}, {214, 214, 210}, {248, 248, 246}, 4);
        for (int a = 0; a < 3; ++a) { // the ends of its aisles
            const double x = 0.62 + 0.86 * a;
            shelves(p, x, 0.6, x + 0.62, 1.55, 4, {220, 222, 224}, {206, 210, 212}, boxes(p, r, kPacks, 0.035, 0.07)), p.rect(x, 1.56, x + 0.62, 1.68, r.of({{206, 40, 38}, {30, 100, 170}, {50, 140, 70}}));
        }
        for (const double side : {0.0, 1.0}) // and the shelves along its walls, away from the eye
            for (int k = 0; k < 11; ++k)
                for (int q = 0; q < 4; ++q) {
                    const double a = k / 11.0, b = (k + 0.86) / 11.0, x0 = 0.48 * a, x1 = 0.48 * b;
                    const auto y = [&](double u, double v) { return 0.6 * u + (1.9 - 0.6 * u + (1 - u) * 0.35 - 0.3) * v; };
                    const double v0 = 0.12 + 0.2 * q, v1 = v0 + 0.16;
                    const Rgb c = lit_by(r.of(kPacks), 0.8f);
                    p.poly({{side > 0 ? W - x0 : x0, y(a, v0)}, {side > 0 ? W - x1 : x1, y(b, v0)}, {side > 0 ? W - x1 : x1, y(b, v1)}, {side > 0 ? W - x0 : x0, y(a, v1)}}, c, lit_by(c, 0.8f));
                }
        back();
        for (int k = 0; k < 4; ++k) { // carts, one into the other
            const double x = 0.5 + 0.2 * k;
            p.poly({{x, 0.86}, {x + 0.75, 0.94}, {x + 0.66, 0.48}, {x + 0.12, 0.46}}, {180, 186, 190}, 0.35f), p.line(x, 0.86, x + 0.75, 0.94, 0.012, {206, 40, 38}), p.line(x + 0.12, 0.46, x + 0.66, 0.48, 0.01, {190, 194, 198}), p.line(x + 0.75, 0.94, x + 0.66, 0.48, 0.01, {190, 194, 198}), p.line(x + 0.66, 0.48, x + 0.7, 0.14, 0.01, {170, 174, 178});
            for (int q = 1; q < 6; ++q) p.line(x + 0.12 * q, 0.87 + 0.012 * q, x + 0.12 + 0.09 * q, 0.47, 0.004, {200, 204, 208});
            p.oval(x + 0.2, 0.1, 0.05, 0.05, {40, 40, 42}, 0.3f), p.oval(x + 0.7, 0.1, 0.05, 0.05, {40, 40, 42}, 0.3f);
        }
        for (int k = 0; k < 4; ++k) { // this week's prices stuck to the glass: large strokes, no words
            const double x = 0.12 + 0.88 * k, y = 1.2;
            const Rgb c = k % 2 ? Rgb{250, 214, 40} : Rgb{212, 34, 36}, ink = k % 2 ? Rgb{196, 26, 30} : Rgb{250, 246, 236};
            p.rect(x, y, x + 0.72, y + 0.86, c, lit_by(c, 0.93f)), p.rect(x + 0.05, y + 0.42, x + 0.67, y + 0.81, {250, 250, 246});
            heap(p, r, x + 0.1, x + 0.62, y + 0.47, 0.2, 0.12, k == 0 ? Tones{{200, 40, 36}} : k == 1 ? Tones{{230, 150, 60}} : k == 2 ? Tones{{110, 160, 60}} : Tones{{120, 60, 100}});
            p.ring(x + 0.2, y + 0.21, 0.1, 0.14, 0.045, ink), p.ring(x + 0.43, y + 0.21, 0.1, 0.14, 0.045, ink), p.rect(x + 0.56, y + 0.22, x + 0.66, y + 0.33, ink);
        }
        break;
    }
    case Trade::clothes: {
        if (second) room(p, {74, 78, 82}, {120, 92, 66}, {60, 62, 66}, 0), p.rect(0.5, 0.6, 3.1, 1.9, {92, 96, 100}, {64, 68, 72});
        else room(p, {238, 234, 226}, {196, 164, 122}, {248, 246, 240}, 0);
        hung_clothes(p, r, 0.7, 1.7, 1.42), hung_clothes(p, r, 1.95, 2.95, 1.42);
        back();
        spots(p, 2.12, 5, 0.3f);
        ledge(p, 0.12, second ? Rgb{96, 74, 56} : Rgb{226, 220, 210});
        const Tones a = second ? Tones{{46, 56, 84}, {104, 96, 86}, {36, 38, 42}, {92, 64, 46}, {150, 154, 158}} : Tones{{178, 36, 54}, {34, 62, 108}, {232, 214, 178}, {60, 112, 96}, {226, 150, 170}, {240, 238, 232}};
        const int kinds[5] = {second ? 2 : 0, second ? 1 : 4, second ? 3 : 0, second ? 2 : 1, second ? 1 : 3};
        for (int k = 0; k < 4; ++k) dummy(p, r, 0.5 + 0.87 * k, 0.17, 1.72 + 0.05 * (k % 2), kinds[k], a[static_cast<std::size_t>(k) % a.size()], second ? Rgb{60, 62, 70} : a[static_cast<std::size_t>(k + 2) % a.size()]);
        hand_bag(p, 0.95, 0.18, 0.26, {160, 96, 50}), hand_bag(p, 2.68, 0.18, 0.24, {40, 40, 44});
        ticket(p, r, 1.7, 0.18, 0.2);
        break;
    }
    case Trade::shoes: {
        room(p, {222, 212, 196}, {170, 132, 92}, {240, 236, 228}, 0);
        shelves(p, 0.56, 0.7, 3.04, 1.84, 4, {236, 232, 224}, {196, 180, 158}, [&](double x0, double x1, double y, double) {
            for (double x = x0 + 0.12; x < x1 - 0.1; x += 0.24) shoe(p, x, y, 0.19, r.of({{40, 36, 36}, {130, 72, 40}, {176, 40, 44}, {220, 214, 204}, {44, 66, 110}}), r() < 0.5, false);
        });
        back(), spots(p, 2.12, 4, 0.26f);
        for (int k = 2; k >= 0; --k) { // three steps of them
            const double y = 0.08 + 0.36 * k;
            p.rect(0, 0, W, y, {214, 206, 194}, {186, 176, 162}), p.rect(0, y - 0.02, W, y + 0.05, {244, 240, 232}, {226, 220, 210});
            for (int q = 0; q < 8; ++q) {
                const double x = 0.26 + 0.44 * q + (k % 2 ? 0.1 : 0);
                if ((q + k * 3) % 5 == 4) hand_bag(p, x, y + 0.03, 0.27, r.of({{150, 40, 44}, {40, 40, 44}, {190, 140, 80}, {60, 90, 86}}));
                else {
                    const Rgb c = r.of({{34, 32, 34}, {146, 84, 46}, {186, 36, 44}, {236, 232, 224}, {40, 70, 120}, {90, 60, 44}});
                    const bool heel = r() < 0.45;
                    shoe(p, x + 0.05, y + 0.045, 0.29, lit_by(c, 0.75f), heel, false), shoe(p, x - 0.03, y + 0.02, 0.3, c, heel, false);
                }
            }
        }
        break;
    }
    case Trade::hairdresser: {
        const Rgb wall = second ? Rgb{60, 60, 64} : Rgb{226, 214, 214};
        room(p, wall, second ? Rgb{110, 92, 78} : Rgb{206, 204, 202}, second ? Rgb{70, 70, 74} : Rgb{246, 244, 242}, second ? 0 : 2);
        for (int k = 0; k < 3; ++k) { // the mirrors with their lights
            const double x = 0.95 + 0.85 * k;
            p.glow(x, 1.32, 0.6, {255, 236, 206}, 0.32f), p.soft_rect(x - 0.27, 0.92, x + 0.27, 1.76, second ? 0.02 : 0.26, {250, 246, 234}, {250, 240, 220}), p.soft_rect(x - 0.23, 0.96, x + 0.23, 1.72, second ? 0.02 : 0.22, {186, 200, 206}, {130, 142, 148});
            p.poly({{x - 0.12, 1.7}, {x + 0.02, 1.7}, {x - 0.1, 1.0}, {x - 0.22, 1.0}}, {240, 246, 248}, 0.3f), p.rect(x - 0.34, 0.8, x + 0.34, 0.85, {240, 238, 234}, {190, 186, 180});
            for (int q = 0; q < 4; ++q) bottle(p, x - 0.24 + 0.16 * q, 0.85, 0.15, r.of({{200, 70, 110}, {60, 120, 150}, {240, 238, 230}, {60, 60, 64}}), white, false);
        }
        p.soften(2);
        for (int k = 0; k < 3; ++k) { // the chairs
            const double x = 0.95 + 0.85 * k;
            p.oval(x, 0.05, 0.2, 0.045, {176, 180, 184}, 0.3f), p.line(x, 0.05, x, 0.4, 0.035, {190, 194, 198}), p.soft_rect(x - 0.27, 0.38, x + 0.27, 0.54, 0.05, {52, 48, 50}, {30, 28, 30}), p.soft_rect(x - 0.22, 0.5, x + 0.22, 1.0, 0.07, {70, 64, 66}, {40, 36, 38});
            for (const double q : {-0.31, 0.31}) p.soft_rect(x + q - 0.035, 0.6, x + q + 0.035, 0.67, 0.03, {190, 194, 198}, {140, 144, 148}), p.line(x + q, 0.45, x + q, 0.62, 0.012, {170, 174, 178});
        }
        framed(p, 0.06, 0.9, 0.6, 1.9, {250, 250, 248}, second ? Rgb{196, 176, 150} : Rgb{238, 196, 206}, second ? Rgb{150, 128, 104} : Rgb{226, 160, 178}); // a poster: a head of hair
        p.oval(0.36, 1.36, 0.12, 0.17, {236, 200, 172}, 0.2f), p.poly({{0.2, 1.1}, {0.17, 1.42}, {0.24, 1.62}, {0.4, 1.68}, {0.52, 1.55}, {0.46, 1.5}, {0.36, 1.55}, {0.28, 1.46}, {0.3, 1.24}, {0.26, 1.02}}, {92, 48, 30}, {60, 30, 22}), p.rect(0.31, 1.1, 0.41, 1.24, {226, 188, 160});
        plant(p, r, 3.36, 0.05, 1.0);
        break;
    }
    case Trade::hardware: {
        room(p, {214, 206, 186}, {150, 146, 138}, {236, 236, 230}, 3);
        tools(p, r, 0.54, 0.75, 3.06, 1.86);
        p.soften(2);
        p.line(3.2, 0.1, 3.36, 2.0, 0.018, {206, 210, 214}), p.line(3.5, 0.1, 3.48, 2.0, 0.018, {180, 184, 188}); // a ladder
        for (int k = 0; k < 7; ++k) p.line(3.22 + 0.02 * k, 0.32 + 0.25 * k, 3.5, 0.32 + 0.25 * k, 0.012, {196, 200, 204});
        ledge(p, 0.12, {150, 140, 126});
        for (int k = 0; k < 4; ++k)
            for (int q = 0; q < 4 - k; ++q) paint_can(p, 0.24 + 0.22 * q + 0.11 * k, 0.2 + 0.24 * k, 0.24, r.of({{206, 46, 40}, {40, 100, 170}, {240, 190, 50}, {60, 140, 80}, {236, 120, 40}}));
        for (int k = 0; k < 3; ++k) { // drills in their boxes, a coil of hose, buckets
            const double x = 1.2 + 0.36 * k;
            p.rect(x, 0.2, x + 0.33, 0.48, k % 2 ? Rgb{20, 90, 90} : Rgb{230, 170, 30}, k % 2 ? Rgb{14, 66, 66} : Rgb{196, 138, 20}), p.soft_rect(x + 0.05, 0.34, x + 0.24, 0.42, 0.02, {40, 40, 42}, {30, 30, 32}), p.line(x + 0.12, 0.34, x + 0.1, 0.24, 0.025, {40, 40, 42}), p.line(x + 0.24, 0.38, x + 0.3, 0.38, 0.008, {190, 194, 198});
        }
        for (int k = 0; k < 3; ++k) p.ring(2.48, 0.42, 0.22 - 0.045 * k, 0.21 - 0.045 * k, 0.034, k % 2 ? Rgb{50, 130, 70} : Rgb{66, 156, 86});
        for (int k = 0; k < 2; ++k) p.poly({{2.76 + 0.04 * k, 0.5 + 0.08 * k}, {3.12 - 0.02 * k, 0.5 + 0.08 * k}, {3.06, 0.2}, {2.82, 0.2}}, k ? Rgb{60, 60, 62} : Rgb{196, 60, 44}, k ? Rgb{40, 40, 42} : Rgb{150, 40, 30});
        for (int k = 0; k < 3; ++k) p.line(1.3 + 0.12 * k, 0.5, 1.34 + 0.13 * k, 1.5, 0.014, {186, 140, 84}), p.rect(1.22 + 0.12 * k, 0.48, 1.4 + 0.12 * k, 0.62, k == 1 ? Rgb{60, 120, 170} : Rgb{206, 170, 96}); // brooms
        break;
    }
    case Trade::bank: {
        room(p, {206, 212, 218}, {150, 154, 158}, {242, 244, 246}, 3);
        p.rect(0.7, 0.62, 2.3, 1.02, {236, 238, 240}, {186, 192, 198}), p.rect(0.7, 1.02, 2.3, 1.06, {60, 70, 80}), p.rect(1.0, 1.06, 1.3, 1.28, {40, 44, 50}), p.rect(1.7, 1.06, 2.0, 1.28, {40, 44, 50});
        back();
        plant(p, r, 1.55, 0.05, 1.1);
        p.rect(0, 0.72, W, 1.0, {240, 244, 246}, 0.55f);
        for (int k = 0; k < 40; ++k) p.rect(0.09 * k, 0.72, 0.09 * k + 0.045, 1.0, {250, 252, 252}, 0.5f); // a frosted band
        for (int k = 0; k < 2; ++k) { // posters: a house, coins that grow
            const double x = 0.18 + 0.78 * k;
            framed(p, x, 1.08, x + 0.68, 2.04, {250, 250, 250}, k ? Rgb{36, 88, 150} : Rgb{150, 196, 220}, k ? Rgb{24, 58, 110} : Rgb{226, 236, 240});
            if (k == 0) p.poly({{x + 0.14, 1.56}, {x + 0.34, 1.78}, {x + 0.54, 1.56}}, {190, 70, 50}), p.rect(x + 0.19, 1.34, x + 0.49, 1.56, {250, 246, 236}), p.rect(x + 0.3, 1.34, x + 0.38, 1.48, {110, 74, 50});
            else
                for (int q = 0; q < 4; ++q) p.rect(x + 0.1 + 0.125 * q, 1.34, x + 0.2 + 0.125 * q, 1.42 + 0.1 * q, {240, 196, 70}, {214, 160, 40});
            p.rect(x + 0.08, 1.2, x + 0.5, 1.24, k ? white : Rgb{36, 74, 120}), p.rect(x + 0.08, 1.14, x + 0.36, 1.16, k ? Rgb{190, 206, 226} : Rgb{110, 130, 146});
        }
        p.soft_rect(2.5, 0.3, 3.35, 2.05, 0.03, {52, 74, 104}, {34, 52, 78}), p.rect(2.62, 1.28, 3.23, 1.7, {20, 24, 30}), p.rect(2.66, 1.32, 3.19, 1.66, {120, 190, 230}, {50, 110, 180}); // the machine in the wall
        p.rect(2.72, 1.52, 3.0, 1.56, white), p.rect(2.62, 1.0, 3.23, 1.2, {186, 192, 198}, {140, 146, 152});
        for (int k = 0; k < 12; ++k) p.rect(2.68 + 0.09 * (k % 3), 1.02 + 0.043 * (k / 3), 2.74 + 0.09 * (k % 3), 1.05 + 0.043 * (k / 3), {240, 242, 244});
        p.rect(3.02, 1.08, 3.18, 1.12, {30, 32, 34}), p.rect(2.62, 0.86, 3.23, 0.92, {20, 22, 26}), p.rect(2.5, 1.8, 3.35, 2.05, {70, 130, 190}, {50, 104, 166});
        break;
    }
    case Trade::kiosk: {
        p.rect(0, 0, W, H, {150, 140, 126}, {90, 80, 70});
        shelves(p, 0.05, 1.2, 2.3, 2.12, 5, {200, 196, 186}, {120, 108, 96}, boxes(p, r, kPacks, 0.03, 0.065));
        p.rect(2.4, 0.2, 3.55, 2.1, {190, 36, 36}), p.rect(2.46, 0.3, 3.49, 1.86, {232, 246, 250}, {206, 228, 236}); // the drinks
        for (int k = 0; k < 4; ++k) bottles(p, r, {{190, 40, 40}, {60, 140, 70}, {236, 150, 40}, {70, 120, 190}, {90, 50, 36}, {240, 220, 90}}, 0.095)(2.48, 3.47, 0.33 + 0.38 * k, 0.35), p.rect(2.46, 0.3 + 0.38 * k, 3.49, 0.33 + 0.38 * k, {170, 180, 186});
        p.line(2.975, 0.3, 2.975, 1.86, 0.012, {150, 30, 30}), p.rect(2.46, 1.9, 3.49, 2.06, {250, 244, 236});
        p.soften(1);
        ledge(p, 0.5, {170, 140, 104});
        for (int k = 0; k < 13; ++k) p.rect(0.06 + 0.175 * k, 0.58, 0.21 + 0.175 * k, 0.72 + 0.05 * (k % 3), r.of(kPacks)), p.rect(0.08 + 0.175 * k, 0.66, 0.19 + 0.175 * k, 0.7, white, 0.7f);
        for (int k = 0; k < 12; ++k) { // magazines hung over them
            const double x = 0.08 + 0.185 * k, y = 0.84 + 0.012 * (k % 2);
            const Rgb c = r.of(kPacks);
            p.rect(x, y, x + 0.165, y + 0.26, lit_by(c, 1.05f), lit_by(c, 0.85f)), p.rect(x + 0.015, y + 0.2, x + 0.14, y + 0.24, white, 0.9f), p.oval(x + 0.08, y + 0.11, 0.045, 0.065, r.of({{232, 196, 168}, {150, 100, 74}, {80, 130, 170}}), 0.3f), p.line(x - 0.01, y + 0.262, x + 0.18, y + 0.262, 0.005, {200, 204, 208});
        }
        for (int k = 0; k < 6; ++k) p.rect(0.1 + 0.37 * k, 0.04, 0.42 + 0.37 * k, 0.44, r.of(kPacks), {120, 110, 100}, 0.7f);
        break;
    }
    case Trade::phones: {
        room(p, {240, 242, 246}, {200, 204, 208}, {250, 252, 254}, 3);
        shelves(p, 0.56, 0.8, 1.7, 1.82, 5, {250, 250, 252}, {214, 220, 228}, boxes(p, r, {{250, 250, 250}, {40, 42, 48}, {230, 60, 60}, {60, 130, 210}, {250, 200, 60}}, 0.05, 0.08, 0.92));
        for (int k = 0; k < 2; ++k) p.rect(1.86 + 0.6 * k, 1.24, 2.38 + 0.6 * k, 1.62, {24, 24, 28}), p.rect(1.88 + 0.6 * k, 1.26, 2.36 + 0.6 * k, 1.6, k ? Rgb{250, 160, 90} : Rgb{90, 190, 230}, k ? Rgb{150, 40, 110} : Rgb{30, 70, 160});
        back();
        ledge(p, 0.4, {246, 248, 250});
        for (int k = 0; k < 9; ++k) {
            const double x = 0.24 + 0.39 * k;
            p.poly({{x - 0.1, 0.5}, {x + 0.1, 0.5}, {x + 0.05, 0.56}, {x - 0.05, 0.56}}, {206, 210, 214}), phone(p, r, x, 0.54, 0.3), ticket(p, r, x + 0.09, 0.47, 0.11);
        }
        framed(p, 2.3, 0.98, 3.3, 2.04, {250, 250, 252}, {60, 90, 190}, {140, 60, 160}), phone(p, r, 2.66, 1.1, 0.78), p.rect(2.94, 1.6, 3.2, 1.66, white), p.rect(2.94, 1.5, 3.12, 1.53, {220, 220, 240}), p.rect(2.94, 1.2, 3.2, 1.34, {250, 210, 60});
        break;
    }
    case Trade::books: {
        room(p, {190, 160, 120}, {130, 94, 64}, {226, 216, 196}, 0);
        shelves(p, 0.5, 0.6, 3.1, 1.9, 5, {120, 80, 50}, {80, 56, 38}, spines(p, r));
        p.soften(2);
        lamp(p, 1.0, 1.95, 0.1, {60, 110, 80}), lamp(p, 2.6, 1.95, 0.1, {60, 110, 80});
        for (int row = 2; row >= 0; --row) { // covers on three steps
            const double y = 0.1 + 0.3 * row;
            p.rect(0, 0, W, y + 0.02, {150, 108, 70}, {110, 76, 48}), p.rect(0, y, W, y + 0.035, {190, 144, 96});
            for (int k = 0; k < 11; ++k) {
                const double x = 0.08 + 0.32 * k + (row % 2 ? 0.1 : 0), w = r(0.17, 0.2), t = w * r(1.3, 1.5);
                const Rgb c = r.of({{170, 44, 40}, {36, 70, 116}, {236, 226, 200}, {60, 110, 84}, {226, 160, 50}, {60, 54, 60}, {196, 206, 210}, {130, 70, 110}}), ink = c.r + c.g + c.b > 420 ? Rgb{60, 50, 50} : Rgb{246, 236, 210};
                p.rect(x, y + 0.03, x + w, y + 0.03 + t, lit_by(c, 1.08f), lit_by(c, 0.88f)), p.rect(x, y + 0.03, x + 0.012, y + 0.03 + t, lit_by(c, 0.6f)), p.rect(x + w * 0.2, y + 0.03 + t * 0.72, x + w * 0.86, y + 0.03 + t * 0.8, ink, 0.9f), p.rect(x + w * 0.3, y + 0.03 + t * 0.62, x + w * 0.76, y + 0.03 + t * 0.66, ink, 0.7f);
                if (k % 3 == 0) p.oval(x + w * 0.53, y + 0.03 + t * 0.32, w * 0.24, w * 0.24, r.of(kPacks), 0.2f);
                else if (k % 3 == 1) p.poly({{x + w * 0.2, y + 0.03 + t * 0.12}, {x + w * 0.85, y + 0.03 + t * 0.12}, {x + w * 0.5, y + 0.03 + t * 0.48}}, r.of(kPacks));
            }
        }
        break;
    }
    case Trade::furniture: {
        room(p, {206, 200, 188}, {176, 134, 92}, {240, 236, 228}, 0);
        framed(p, 1.25, 1.18, 2.2, 1.78, {60, 50, 44}, {226, 186, 130}, {90, 120, 130}), p.poly({{1.3, 1.22}, {1.6, 1.5}, {1.8, 1.36}, {2.15, 1.55}, {2.15, 1.22}}, {60, 80, 90}); // a picture on the wall
        shelves(p, 2.5, 0.66, 3.05, 1.8, 4, {150, 104, 66}, {170, 140, 104}, boxes(p, r, {{236, 232, 220}, {90, 110, 110}, {190, 90, 60}, {60, 60, 62}}, 0.05, 0.12, 0.55));
        back();
        p.oval(1.75, 0.12, 1.5, 0.13, {150, 60, 52}, 0.05f), p.oval(1.75, 0.12, 1.3, 0.1, {186, 96, 74}, 0.05f); // a carpet
        const Rgb sofa = {74, 104, 112};
        p.soft_rect(0.72, 0.42, 2.72, 1.05, 0.09, lit_by(sofa, 1.12f), lit_by(sofa, 0.92f));
        for (const double x : {0.8, 1.72}) p.soft_rect(x, 0.36, x + 0.92, 0.6, 0.06, lit_by(sofa, 1.3f), lit_by(sofa, 0.95f)), p.soft_rect(x + 0.03, 0.58, x + 0.89, 0.98, 0.06, lit_by(sofa, 1.18f), sofa);
        for (const double x : {0.55, 2.6}) p.soft_rect(x, 0.2, x + 0.27, 0.78, 0.09, lit_by(sofa, 1.2f), lit_by(sofa, 0.8f));
        p.rect(0.7, 0.18, 2.75, 0.38, sofa, lit_by(sofa, 0.7f));
        for (const double x : {0.66, 2.7}) p.rect(x, 0.08, x + 0.05, 0.2, {110, 74, 46});
        p.poly({{0.95, 0.62}, {1.28, 0.66}, {1.24, 0.96}, {0.92, 0.92}}, {232, 176, 70}, {206, 146, 50}), p.poly({{2.1, 0.64}, {2.42, 0.6}, {2.46, 0.92}, {2.14, 0.95}}, {236, 228, 212}, {206, 196, 180});
        p.line(3.2, 0.06, 3.2, 1.55, 0.014, {60, 58, 56}), p.oval(3.2, 0.06, 0.16, 0.035, {60, 58, 56}, 0.3f), p.glow(3.2, 1.6, 0.75, {255, 220, 160}, 0.55f), p.poly({{3.0, 1.5}, {3.4, 1.5}, {3.32, 1.82}, {3.08, 1.82}}, {255, 236, 196}, {250, 220, 166}); // a lamp
        p.poly({{1.2, 0.34}, {2.2, 0.34}, {2.3, 0.26}, {1.1, 0.26}}, {206, 160, 106}, {186, 136, 84}), p.rect(1.1, 0.23, 2.3, 0.27, {140, 98, 60}), p.line(1.2, 0.04, 1.2, 0.24, 0.016, {110, 74, 46}), p.line(2.2, 0.04, 2.2, 0.24, 0.016, {110, 74, 46}), p.oval(1.55, 0.36, 0.1, 0.03, {240, 238, 232}, 0.2f);
        plant(p, r, 0.28, 0.06, 1.2);
        break;
    }
    case Trade::optician: {
        room(p, {238, 242, 244}, {190, 182, 172}, {250, 250, 250}, 2);
        for (int k = 0; k < 3; ++k) {
            const double x = 0.62 + 0.8 * k;
            shelves(p, x, 0.8, x + 0.72, 1.84, 6, {226, 230, 232}, {250, 250, 246}, [&](double x0, double x1, double y, double) {
                for (double q = x0 + 0.09; q < x1 - 0.05; q += 0.16) glasses(p, q, y + 0.05, 0.13, r.of({{40, 38, 40}, {130, 70, 40}, {60, 80, 120}, {150, 40, 50}}), 0.3f);
            });
        }
        back(), spots(p, 2.12, 4, 0.2f);
        for (int row = 1; row >= 0; --row) {
            const double y = 0.12 + 0.34 * row;
            p.rect(0, 0, W, y, {232, 234, 236}, {200, 204, 208}), p.rect(0, y, W, y + 0.05, {250, 252, 252});
            for (int k = 0; k < 8; ++k) {
                const double x = 0.25 + 0.45 * k + (row ? 0.12 : 0);
                p.soft_rect(x - 0.1, y + 0.04, x + 0.1, y + 0.1, 0.02, {206, 210, 214}, {170, 174, 178}), glasses(p, x, y + 0.17, 0.32, r.of({{34, 32, 34}, {120, 64, 36}, {40, 66, 110}, {160, 36, 46}, {190, 150, 80}}), row ? 0.85f : 0.35f);
            }
        }
        framed(p, 0.1, 0.98, 1.3, 2.02, {250, 250, 250}, {214, 176, 150}, {190, 148, 124}); // a poster: a face behind glasses
        p.oval(0.7, 1.42, 0.27, 0.4, {238, 204, 178}, 0.15f), p.poly({{0.4, 1.5}, {0.42, 1.86}, {0.7, 1.99}, {0.98, 1.86}, {1.0, 1.5}, {0.94, 1.66}, {0.7, 1.78}, {0.46, 1.66}}, {70, 46, 34}, {50, 32, 26}), glasses(p, 0.7, 1.5, 0.58, {36, 32, 34}, 0.12f);
        for (const double s_ : {-1.0, 1.0}) p.oval(0.7 + s_ * 0.155, 1.5, 0.045, 0.03, {250, 250, 250}, 0.f), p.oval(0.7 + s_ * 0.155, 1.5, 0.022, 0.026, {60, 44, 36}, 0.f);
        p.line(0.6, 1.2, 0.8, 1.2, 0.018, {186, 80, 76});
        break;
    }
    case Trade::florist: {
        room(p, {206, 214, 190}, {150, 140, 122}, {238, 240, 230}, 1);
        for (int k = 0; k < 9; ++k) leaves(p, r, 0.6 + 0.3 * k, 1.2 + 0.2 * (k % 3), 0.26, 0.34, 60, 0.06);
        p.soften(2);
        for (int k = 0; k < 5; ++k) { // what hangs
            const double x = 0.3 + 0.76 * k;
            p.line(x, 1.95, x, H, 0.005, {90, 80, 70}), leaves(p, r, x, 1.72, 0.17, 0.26, 70, 0.05, {80, 130, 60}), p.poly({{x - 0.1, 1.98}, {x + 0.1, 1.98}, {x + 0.07, 1.84}, {x - 0.07, 1.84}}, {190, 110, 74}, {150, 82, 54});
        }
        for (int row = 2; row >= 0; --row) {
            const double y = 0.02 + 0.3 * row;
            if (row) p.rect(0, 0, W, y, {150, 116, 80}, {110, 82, 56}), p.rect(0, y - 0.03, W, y + 0.01, {186, 146, 102});
            for (int k = 0; k < 7; ++k) flower_pail(p, r, 0.24 + 0.52 * k + (row % 2 ? 0.2 : 0), y, 0.58, kPetals[(k * 5 + row * 2) % 6]);
        }
        break;
    }
    case Trade::garage: {
        room(p, {150, 152, 150}, {112, 110, 106}, {128, 130, 130}, 3);
        tools(p, r, 0.56, 1.05, 1.5, 1.86);
        shelves(p, 2.2, 0.66, 3.04, 1.84, 4, {150, 60, 44}, {110, 108, 104}, boxes(p, r, {{60, 62, 66}, {190, 50, 44}, {226, 180, 60}, {50, 100, 160}}, 0.06, 0.14));
        p.soften(2);
        for (const double x : {0.95, 2.55}) p.rect(x - 0.06, 0.05, x + 0.06, 2.05, {226, 170, 40}, {176, 126, 26}), p.rect(x + 0.02, 0.05, x + 0.06, 2.05, {120, 84, 16}, 0.6f); // the lift
        car_front(p, 1.75, 0.34, 1.4, {150, 36, 40}), p.rect(0.92, 0.3, 2.58, 0.37, {200, 150, 36}, {150, 106, 24});
        for (int k = 0; k < 4; ++k) p.oval(3.2, 0.12 + 0.19 * k, 0.3, 0.115, {38, 38, 40}, 0.45f), p.oval(3.2, 0.16 + 0.19 * k, 0.16, 0.05, {16, 16, 18}, 0.1f); // tyres
        p.soft_rect(0.1, 0.02, 0.66, 0.82, 0.02, {196, 40, 36}, {146, 26, 26});
        for (int k = 0; k < 5; ++k) p.rect(0.13, 0.1 + 0.14 * k, 0.63, 0.22 + 0.14 * k, {216, 56, 48}, {176, 36, 34}), p.rect(0.28, 0.17 + 0.14 * k, 0.48, 0.19 + 0.14 * k, {220, 224, 226});
        p.oval(1.7, 0.03, 0.5, 0.05, {40, 38, 38}, 0.f, 0.5f);
        break;
    }
    case Trade::fast_food: {
        const bool east = s.asian() || s.kind == ShopStyle::tropics;
        room(p, {214, 60, 44}, {196, 190, 180}, {240, 236, 228}, 2);
        for (int k = 0; k < 4; ++k) { // what there is, lit, over the counter
            const double x = 0.42 + 0.7 * k;
            p.rect(x, 1.3, x + 0.66, 1.86, {40, 36, 34}), p.rect(x + 0.02, 1.32, x + 0.64, 1.84, k % 2 ? Rgb{250, 214, 90} : Rgb{250, 244, 230}, k % 2 ? Rgb{240, 180, 50} : Rgb{240, 226, 196});
            if (east) p.poly({{x + 0.1, 1.62}, {x + 0.42, 1.62}, {x + 0.34, 1.44}, {x + 0.18, 1.44}}, {186, 40, 34}), p.oval(x + 0.26, 1.62, 0.16, 0.045, {240, 206, 130}, 0.1f), p.oval(x + 0.2, 1.64, 0.05, 0.03, {250, 246, 236}, 0.f), p.oval(x + 0.31, 1.63, 0.05, 0.025, {110, 150, 60}, 0.f);
            else if (k % 2 == 0) burger(p, x + 0.24, 1.44, 0.3);
            else {
                for (int q = 0; q < 7; ++q) p.line(x + 0.15 + 0.03 * q, 1.52, x + 0.13 + 0.036 * q, 1.7 + 0.02 * (q % 2), 0.012, {250, 206, 80});
                p.poly({{x + 0.11, 1.62}, {x + 0.36, 1.62}, {x + 0.32, 1.4}, {x + 0.15, 1.4}}, {206, 34, 34}, {166, 24, 26});
            }
            for (int q = 0; q < 4; ++q) p.rect(x + 0.46, 1.42 + 0.1 * q, x + 0.6, 1.45 + 0.1 * q, {60, 40, 36}, 0.8f);
        }
        p.glow(1.8, 1.55, 1.5, {255, 236, 190}, 0.18f);
        p.rect(0.5, 0.3, 3.1, 0.92, {236, 232, 222}, {196, 190, 178}), p.rect(0.5, 0.6, 3.1, 0.7, {206, 36, 34}), p.rect(0.46, 0.92, 3.14, 0.98, {90, 92, 94});
        for (int k = 0; k < 3; ++k) p.rect(0.8 + 0.8 * k, 0.98, 1.06 + 0.8 * k, 1.16, {36, 38, 40}), p.rect(1.2 + 0.8 * k, 0.98, 1.28 + 0.8 * k, 1.14, {206, 40, 38}), p.rect(1.32 + 0.8 * k, 0.98, 1.4 + 0.8 * k, 1.14, {240, 190, 50});
        back();
        p.rect(0, 0.92, W, 1.0, {214, 160, 100}, {166, 116, 66}); // the board along the glass where one eats standing
        for (const double x : {0.4, 1.1, 1.8, 2.5, 3.2}) p.line(x, 0, x, 0.6, 0.02, {150, 154, 158}), p.oval(x, 0.63, 0.17, 0.05, {206, 40, 38}, 0.4f), p.oval(x, 0.03, 0.15, 0.035, {120, 124, 128}, 0.3f);
        for (const double x : {0.75, 2.15}) p.rect(x - 0.05, 1.0, x + 0.05, 1.17, {206, 36, 36}, {160, 24, 26}), p.line(x, 1.17, x + 0.04, 1.27, 0.008, white);
        if (!east) burger(p, 1.45, 1.0, 0.2), burger(p, 2.9, 1.0, 0.2);
        break;
    }
    case Trade::butcher: {
        room(p, {240, 240, 238}, {200, 190, 184}, {248, 248, 246}, 3);
        for (int a = 0; a < 26; ++a) p.line(0.5 + 0.1 * a, 0.6, 0.5 + 0.1 * a, 1.9, 0.003, {206, 206, 204});
        for (int a = 0; a < 13; ++a) p.line(0.5, 0.6 + 0.1 * a, 3.1, 0.6 + 0.1 * a, 0.003, {206, 206, 204});
        p.rect(0.5, 1.3, 3.1, 1.36, {180, 34, 36});
        back();
        p.line(0.1, 1.98, 3.5, 1.98, 0.016, {190, 194, 198});
        for (int k = 0; k < 11; ++k) {
            const double x = 0.25 + 0.31 * k;
            if (k % 3 == 1) p.oval(x, 1.64, 0.12, 0.26, {176, 82, 54}, 0.55f), p.line(x, 1.88, x, 1.98, 0.01, {230, 220, 200}), p.oval(x + 0.02, 1.52, 0.07, 0.1, {206, 120, 90}, 0.3f, 0.6f);
            else sausages(p, x, 1.96, 3 + k % 3);
        }
        p.rect(0, 0, W, 0.34, {246, 246, 244}, {206, 206, 204}), p.rect(0, 0.3, W, 0.34, {180, 34, 36});
        p.rect(0, 0.34, W, 0.95, {250, 240, 236}, {236, 220, 214});
        for (int row = 1; row >= 0; --row)
            for (int k = 0; k < 7; ++k) { // trays of it, parsley between them
                const double x = 0.05 + 0.51 * k, y = 0.38 + 0.27 * row;
                p.rect(x, y, x + 0.47, y + 0.22, {250, 250, 250}, {214, 218, 220});
                const Rgb c = r.of({{178, 34, 38}, {196, 60, 54}, {150, 28, 34}, {226, 150, 140}});
                for (int q = 0; q < 6; ++q) p.oval(x + 0.09 + 0.145 * (q % 3), y + 0.07 + 0.085 * (q / 3), 0.075, 0.05, lit_by(c, static_cast<float>(r(0.9, 1.12))), 0.4f), p.line(x + 0.05 + 0.145 * (q % 3), y + 0.085 + 0.085 * (q / 3), x + 0.13 + 0.145 * (q % 3), y + 0.07 + 0.085 * (q / 3), 0.006, {250, 226, 216});
                leaves(p, r, x + 0.49, y + 0.1, 0.03, 0.1, 16, 0.025, {70, 140, 60}), ticket(p, r, x + 0.17, y + 0.14, 0.13);
            }
        p.rect(0, 0.95, W, 0.99, {226, 234, 236}, 0.8f);
        break;
    }
    case Trade::ice_cream: {
        room(p, {250, 226, 224}, {226, 220, 214}, {252, 250, 246}, 2);
        for (int k = 0; k < 13; ++k) p.rect(0.5 + 0.2 * k, 0.6, 0.6 + 0.2 * k, 1.9, {176, 222, 222}, 0.75f);
        p.rect(0.75, 1.2, 2.2, 1.76, {90, 60, 50}), p.rect(0.78, 1.23, 2.17, 1.73, {250, 246, 236});
        for (int k = 0; k < 12; ++k) p.oval(0.88 + 0.22 * (k % 6), 1.6 - 0.24 * (k / 6), 0.05, 0.05, r.of({{250, 200, 210}, {120, 70, 46}, {206, 226, 150}, {250, 230, 150}, {190, 60, 90}}), 0.3f), p.rect(0.84 + 0.22 * (k % 6), 1.48 - 0.24 * (k / 6), 0.95 + 0.22 * (k % 6), 1.5 - 0.24 * (k / 6), {90, 70, 64});
        back();
        p.rect(0, 0, W, 0.5, {250, 250, 248}, {214, 210, 206}), p.rect(0, 0.42, W, 0.5, {232, 110, 140});
        for (int k = 0; k < 18; ++k) p.rect(0.2 * k, 0, 0.2 * k + 0.1, 0.42, {250, 200, 210}, 0.7f);
        static const Tones kIces{{250, 214, 222}, {118, 70, 46}, {200, 224, 150}, {252, 236, 170}, {196, 60, 96}, {250, 250, 240}, {240, 160, 80}, {150, 200, 226}, {206, 160, 110}};
        for (int row = 1; row >= 0; --row)
            for (int k = 0; k < 8; ++k) {
                const double x = 0.04 + 0.445 * k, y = 0.52 + 0.17 * row;
                const Rgb c = kIces[static_cast<std::size_t>((k * 4 + row * 7) % 9)];
                p.poly({{x, y + 0.16}, {x + 0.42, y + 0.16}, {x + 0.44, y}, {x - 0.02, y}}, {206, 212, 216}, {166, 172, 176});
                for (int q = 0; q < 4; ++q) p.oval(x + 0.07 + 0.095 * q, y + 0.115 + 0.03 * (q % 2), 0.085, 0.07, c, 0.4f);
            }
        cone(p, 3.0, 0.98, 1.02, kIces, r), cone(p, 0.36, 0.98, 0.62, kIces, r);
        p.poly({{0, 1.02}, {W, 1.02}, {W, 0.98}, {0, 0.98}}, {236, 242, 244}, 0.8f);
        break;
    }
    case Trade::laundry: {
        room(p, {206, 226, 236}, {214, 214, 210}, {250, 252, 252}, 3);
        back();
        for (int row = 0; row < 2; ++row)
            for (int k = 0; k < 6; ++k) washer(p, 0.1 + 0.58 * k, 0.12 + 0.8 * row, 0.54, k == 5 || (k == 2 && row) ? Rgb{196, 202, 206} : Rgb{246, 248, 250});
        p.rect(0, 1.72, W, 1.86, {40, 130, 186}, {30, 104, 156}), p.rect(0, 1.86, W, H, {226, 240, 246});
        for (int k = 0; k < 12; ++k) p.ring(0.2 + 0.31 * k, 2.04 + 0.03 * (k % 3), 0.07 + 0.02 * (k % 2), 0.07 + 0.02 * (k % 2), 0.01, {120, 190, 226}); // suds
        p.rect(0.8, 0.24, 2.8, 0.32, {206, 160, 106}, {150, 110, 68}), p.line(0.95, 0, 0.95, 0.24, 0.02, {90, 92, 94}), p.line(2.65, 0, 2.65, 0.24, 0.02, {90, 92, 94}); // a bench, a basket on it
        p.poly({{1.35, 0.62}, {2.0, 0.62}, {1.92, 0.32}, {1.43, 0.32}}, {70, 150, 200}, {40, 110, 160}), p.oval(1.55, 0.64, 0.16, 0.09, {240, 240, 236}, 0.3f), p.oval(1.8, 0.66, 0.15, 0.1, {236, 170, 90}, 0.3f);
        break;
    }
    case Trade::gifts: {
        room(p, second ? Rgb{196, 216, 210} : Rgb{236, 222, 200}, {176, 140, 104}, {246, 242, 234}, 0);
        shelves(p, 0.55, 0.66, 3.05, 1.84, 4, {190, 146, 96}, {216, 196, 166}, boxes(p, r, {{236, 170, 170}, {120, 180, 180}, {240, 214, 120}, {240, 238, 230}, {150, 120, 170}, {206, 90, 70}}, 0.06, 0.13, 0.85));
        back(), spots(p, 2.12, 4, 0.24f);
        for (int row = 1; row >= 0; --row) {
            const double y = 0.1 + 0.42 * row;
            p.rect(0, 0, W, y, {196, 160, 118}, {150, 116, 80}), p.rect(0, y, W, y + 0.04, {226, 196, 154});
            for (int k = 0; k < 9; ++k) {
                const double x = 0.2 + 0.4 * k + (row ? 0.1 : 0);
                const Rgb c = r.of({{206, 60, 70}, {60, 120, 170}, {240, 196, 80}, {110, 160, 110}, {170, 110, 170}, {240, 236, 226}});
                switch ((k * 2 + row + (second ? 3 : 0)) % 6) {
                case 0: p.rect(x - 0.13, y + 0.04, x + 0.13, y + 0.25, c, lit_by(c, 0.85f)), p.rect(x - 0.02, y + 0.04, x + 0.02, y + 0.25, white), p.rect(x - 0.13, y + 0.13, x + 0.13, y + 0.165, white), p.ring(x - 0.05, y + 0.28, 0.05, 0.035, 0.014, white), p.ring(x + 0.05, y + 0.28, 0.05, 0.035, 0.014, white); break; // a parcel
                case 1: p.oval(x, y + 0.15, 0.09, 0.11, c, 0.5f), p.rect(x - 0.035, y + 0.24, x + 0.035, y + 0.32, lit_by(c, 0.9f)), p.oval(x, y + 0.32, 0.055, 0.014, lit_by(c, 0.6f), 0.f); break;                                                                                                            // a vase
                case 2: p.oval(x, y + 0.13, 0.1, 0.1, {176, 120, 70}, 0.4f), p.oval(x, y + 0.27, 0.08, 0.075, {186, 130, 78}, 0.4f), p.oval(x - 0.065, y + 0.335, 0.028, 0.028, {166, 110, 62}, 0.3f), p.oval(x + 0.065, y + 0.335, 0.028, 0.028, {166, 110, 62}, 0.3f), p.oval(x, y + 0.25, 0.03, 0.022, {226, 190, 146}, 0.2f), p.oval(x - 0.03, y + 0.29, 0.009, 0.009, {20, 18, 18}, 0.f), p.oval(x + 0.03, y + 0.29, 0.009, 0.009, {20, 18, 18}, 0.f); break; // a bear
                case 3: framed(p, x - 0.1, y + 0.04, x + 0.1, y + 0.32, {190, 150, 80}, {170, 200, 214}, {110, 140, 100}); break;
                case 4: p.line(x, y + 0.04, x, y + 0.2, 0.016, {190, 150, 80}), p.poly({{x - 0.11, y + 0.18}, {x + 0.11, y + 0.18}, {x + 0.06, y + 0.34}, {x - 0.06, y + 0.34}}, {250, 232, 190}, {240, 210, 156}), p.glow(x, y + 0.22, 0.3, {255, 224, 170}, 0.35f); break; // a lamp
                default: p.oval(x, y + 0.15, 0.11, 0.11, c, 0.6f), p.poly({{x - 0.1, y + 0.17}, {x + 0.1, y + 0.17}, {x + 0.1, y + 0.13}, {x - 0.1, y + 0.13}}, white, 0.7f); break; // a ball
                }
            }
        }
        break;
    }
    default: { // an office, an agency
        room(p, second ? Rgb{222, 218, 208} : Rgb{212, 216, 220}, {150, 146, 140}, {244, 244, 242}, 3);
        for (const double x : {0.95, 2.1}) p.rect(x, 0.86, x + 0.8, 0.92, {196, 156, 108}, {150, 112, 72}), p.rect(x + 0.04, 0.5, x + 0.1, 0.86, {110, 112, 114}), p.rect(x + 0.7, 0.5, x + 0.76, 0.86, {110, 112, 114}), p.rect(x + 0.22, 0.95, x + 0.58, 1.18, {36, 38, 42}), p.rect(x + 0.24, 0.97, x + 0.56, 1.16, {130, 180, 214}, {80, 130, 180}), p.rect(x + 0.38, 0.92, x + 0.42, 0.96, {60, 62, 64});
        framed(p, 1.4, 1.36, 2.2, 1.8, {60, 62, 64}, {180, 206, 216}, {110, 146, 130});
        back();
        if (second) { // sheets hung on wires, each a picture and some lines: homes for sale, journeys
            for (int row = 0; row < 3; ++row)
                for (int k = 0; k < 7; ++k) {
                    const double x = 0.16 + 0.48 * k, y = 0.5 + 0.5 * row;
                    p.line(x + 0.05, 0.2, x + 0.05, H, 0.003, {190, 194, 198});
                    p.rect(x, y, x + 0.4, y + 0.4, {250, 250, 248}), p.rect(x + 0.02, y + 0.16, x + 0.38, y + 0.38, {170, 204, 226}, {206, 222, 226}), p.rect(x + 0.02, y + 0.16, x + 0.38, y + 0.22, {120, 160, 90});
                    const Rgb c = r.of({{226, 214, 190}, {190, 96, 74}, {240, 238, 230}, {206, 180, 140}});
                    const double a = x + r(0.06, 0.12), b = x + r(0.28, 0.34), t = y + r(0.27, 0.31);
                    p.rect(a, y + 0.2, b, t, c), p.poly({{a - 0.02, t}, {b + 0.02, t}, {(a + b) / 2, t + 0.055}}, {150, 70, 52}), p.rect((a + b) / 2 - 0.02, y + 0.2, (a + b) / 2 + 0.02, y + 0.25, {90, 70, 60});
                    p.rect(x + 0.03, y + 0.1, x + 0.26, y + 0.125, {40, 70, 110}), p.rect(x + 0.03, y + 0.06, x + 0.34, y + 0.072, {130, 132, 134}), p.rect(x + 0.03, y + 0.03, x + 0.28, y + 0.042, {130, 132, 134});
                }
        } else { // a blind half down, frosted glass below
            p.rect(0, 0, W, 0.95, {236, 240, 240}, {220, 226, 228}, 0.72f);
            for (int k = 0; k < 24; ++k) p.rect(0, 1.62 + 0.026 * k, W, 1.638 + 0.026 * k, {238, 236, 230}, {200, 198, 192});
            for (int k = 0; k < 3; ++k) p.rect(0, 0.92 - 0.03 * k, W, 0.935 - 0.03 * k, {90, 110, 130}, 0.8f);
            for (const double x : {0.6, 1.8, 3.0}) p.line(x, 1.62, x, H, 0.004, {150, 150, 148});
        }
        plant(p, r, 3.3, 0.05, 1.15);
        break;
    }
    }
    (void)dark, (void)pale, (void)H;
}
