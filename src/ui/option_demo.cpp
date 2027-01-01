#include "ui/option_demo.hpp"

#include "ui/theme.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

// The pictures are drawn in metres on a 48 x 27 m piece of street seen from above (or from the side, for heights). Each one
// is a function of the time: still at one moment it is the icon, running it is the card's film.
namespace omsi::ui::demo {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kW = 48.f, kH = 27.f;

constexpr ImU32 kGround = IM_COL32(96, 114, 86, 255), kWalk = IM_COL32(178, 171, 160, 255), kKerb = IM_COL32(212, 207, 198, 255),
                kRoad = IM_COL32(74, 73, 77, 255), kPaint = IM_COL32(240, 238, 230, 255), kYellow = IM_COL32(243, 190, 52, 255),
                kSky = IM_COL32(47, 55, 66, 255), kEarth = IM_COL32(104, 84, 62, 255), kSel = IM_COL32(120, 220, 130, 255),
                kRed = IM_COL32(178, 62, 54, 255), kConcrete = IM_COL32(150, 148, 144, 255), kLeaf = IM_COL32(104, 158, 84, 255),
                kBlue = IM_COL32(92, 150, 224, 255), kCarA = IM_COL32(222, 92, 72, 255), kCarB = IM_COL32(92, 158, 214, 255),
                kCarC = IM_COL32(232, 226, 214, 255), kBus = IM_COL32(236, 172, 60, 255), kSkin = IM_COL32(232, 190, 150, 255);

float clamp01(float x) { return x < 0.f ? 0.f : x > 1.f ? 1.f : x; }
float ease(float x) { return x = clamp01(x), x * x * (3.f - 2.f * x); }
float mix(float a, float b, float k) { return a + (b - a) * k; }
float frac(float x) { return x - std::floor(x); }
// off for a second, then the option comes in, and stays most of the five
float on_off(float t) {
    const float u = std::fmod(t, 5.f);
    return u < 1.f ? 0.f : u < 1.6f ? ease((u - 1.f) / 0.6f) : u < 4.7f ? 1.f : 1.f - ease((u - 4.7f) / 0.3f);
}
// there and back, slowly: a value being dragged
float sway(float t, float period = 4.f) { return 0.5f - 0.5f * std::cos(frac(t / period) * 2.f * kPi); }

struct P {
    float x, y;
};

struct Pen {
    ImDrawList* dl = nullptr;
    ImVec2 o{};
    float s = 1.f, al = 1.f;
    bool tiny = false;
    float tx = 0.f, ty = 0.f, c = 1.f, n = 0.f;

    ImVec2 at(float x, float y) const { return ImVec2(o.x + (tx + x * c - y * n) * s, o.y + (ty + x * n + y * c) * s); }
    Pen in(float x, float y, float ang) const {
        Pen q = *this;
        q.tx = tx + x * c - y * n, q.ty = ty + x * n + y * c;
        const float a = std::cos(ang), b = std::sin(ang);
        q.c = c * a - n * b, q.n = n * a + c * b;
        return q;
    }
    Pen dim(float k) const {
        Pen q = *this;
        q.al *= clamp01(k);
        return q;
    }
    ImU32 col(ImU32 v) const {
        const auto a = static_cast<float>((v >> IM_COL32_A_SHIFT) & 0xFF) * al;
        return (v & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
    }
    float px(float w) const { return (std::max)(tiny ? 1.1f : 1.f, w * s); }
    void rect(float x0, float y0, float x1, float y1, ImU32 v) const {
        if (al > 0.f) dl->AddQuadFilled(at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1), col(v));
    }
    void line(float x0, float y0, float x1, float y1, float w, ImU32 v) const {
        if (al > 0.f) dl->AddLine(at(x0, y0), at(x1, y1), col(v), px(w));
    }
    void dash(float x0, float y0, float x1, float y1, float w, float on, float off, ImU32 v) const {
        const float l = std::hypot(x1 - x0, y1 - y0);
        if (l < 0.01f) return;
        for (float d = 0.f; d < l; d += on + off) {
            const float a = d / l, b = (std::min)(1.f, (d + on) / l);
            line(mix(x0, x1, a), mix(y0, y1, a), mix(x0, x1, b), mix(y0, y1, b), w, v);
        }
    }
    void disc(float x, float y, float r, ImU32 v) const {
        if (al > 0.f) dl->AddCircleFilled(at(x, y), (std::max)(0.8f, r * s), col(v), r * s > 20.f ? 48 : 20);
    }
    void ring(float x, float y, float r, float w, ImU32 v) const {
        if (al > 0.f) dl->AddCircle(at(x, y), r * s, col(v), 40, px(w));
    }
    void shape(const std::vector<P>& p, ImU32 v) const { // (any outline, not only a convex one)
        if (al <= 0.f || p.size() < 3) return;
        for (const auto& q : p) dl->PathLineTo(at(q.x, q.y));
        dl->PathFillConcave(col(v));
    }
    void way(const std::vector<P>& p, float w, ImU32 v, bool closed = false) const {
        if (al <= 0.f || p.size() < 2) return;
        for (const auto& q : p) dl->PathLineTo(at(q.x, q.y));
        dl->PathStroke(col(v), closed ? ImDrawFlags_Closed : 0, px(w));
    }
    // a piece of pie: the corner of a pavement
    void pie(float x, float y, float r, float a0, float a1, ImU32 v) const {
        std::vector<P> p{{x, y}};
        for (int i = 0; i <= 10; ++i) {
            const float a = mix(a0, a1, static_cast<float>(i) * 0.1f);
            p.push_back({x + std::cos(a) * r, y + std::sin(a) * r});
        }
        // (hard edges: soft ones show the street through, as a line along each seam)
        const auto was = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        shape(p, v);
        dl->Flags = was;
    }
    void arc(float x, float y, float r, float a0, float a1, float w, ImU32 v) const {
        std::vector<P> p;
        for (int i = 0; i <= 16; ++i) {
            const float a = mix(a0, a1, static_cast<float>(i) / 16.f);
            p.push_back({x + std::cos(a) * r, y + std::sin(a) * r});
        }
        way(p, w, v);
    }
};

// ---- what stands and moves on a street ----
void car(const Pen& p, float x, float y, float ang, ImU32 col, bool bus = false) {
    const Pen q = p.in(x, y, ang);
    const float l = bus ? 5.2f : 2.2f, w = bus ? 1.25f : 0.95f;
    q.rect(-l + 0.15f, -w + 0.3f, l + 0.3f, w + 0.35f, IM_COL32(0, 0, 0, 70));
    q.rect(-l, -w, l, w, col);
    if (bus) {
        q.rect(l - 0.9f, -w + 0.15f, l - 0.2f, w - 0.15f, IM_COL32(40, 50, 60, 255));
        for (int i = 0; i < 3; ++i) q.rect(-3.8f + 2.5f * static_cast<float>(i), -0.6f, -2.6f + 2.5f * static_cast<float>(i), 0.6f, IM_COL32(255, 255, 255, 60));
    } else {
        q.rect(0.35f, -w + 0.15f, 1.1f, w - 0.15f, IM_COL32(40, 50, 60, 255));
        q.rect(-1.6f, -w + 0.2f, -1.1f, w - 0.2f, IM_COL32(40, 50, 60, 255));
    }
}
void ped(const Pen& p, float x, float y, ImU32 shirt = kBlue) {
    p.disc(x + 0.15f, y + 0.2f, 0.75f, IM_COL32(0, 0, 0, 70));
    p.disc(x, y, 0.75f, shirt);
    p.disc(x, y, 0.4f, kSkin);
}
void tree(const Pen& p, float x, float y, float r = 1.9f) {
    p.disc(x + 0.4f, y + 0.5f, r, IM_COL32(0, 0, 0, 60));
    p.disc(x, y, r, IM_COL32(72, 120, 62, 255));
    p.disc(x - r * 0.25f, y - r * 0.3f, r * 0.6f, kLeaf);
}
void lamp(const Pen& p, float x, float y, float ang, float k = 1.f) {
    const Pen q = p.dim(k).in(x, y, ang);
    q.disc(3.f, 0.f, 3.f, IM_COL32(255, 226, 140, 46));
    q.disc(3.f, 0.f, 1.7f, IM_COL32(255, 226, 140, 60));
    q.line(0.f, 0.f, 2.8f, 0.f, 0.32f, IM_COL32(210, 210, 214, 255));
    q.disc(0.f, 0.f, 0.5f, IM_COL32(210, 210, 214, 255));
    q.disc(3.f, 0.f, 0.6f, IM_COL32(255, 240, 190, 255));
}
// painted on a lane: 1 ahead, 2 left, 4 right (heading +x)
void arrow(const Pen& p, float x, float y, float ang, int ways, ImU32 v = kPaint, float size = 1.f) {
    const Pen q = p.in(x, y, ang);
    const float z = size;
    q.line(-2.f * z, 0.f, (ways & 1 ? 1.2f : 0.2f) * z, 0.f, 0.32f * z, v);
    if (ways & 1) q.shape({{1.f * z, -0.75f * z}, {2.4f * z, 0.f}, {1.f * z, 0.75f * z}}, v);
    for (const int side : {-1, 1}) {
        if (!(ways & (side < 0 ? 2 : 4))) continue;
        const float d = static_cast<float>(side) * z;
        q.line(0.1f * z, 0.f, 0.1f * z, 0.8f * d, 0.32f * z, v);
        q.shape({{-0.6f * z, 0.7f * d}, {0.1f * z, 1.6f * d}, {0.8f * z, 0.7f * d}}, v);
    }
}
void light(const Pen& p, float x, float y, int lit) { // 0 red, 1 yellow, 2 green
    p.rect(x - 0.8f, y - 2.f, x + 0.8f, y + 2.f, IM_COL32(28, 28, 30, 255));
    static const ImU32 c[3] = {IM_COL32(236, 72, 60, 255), kYellow, IM_COL32(92, 214, 110, 255)};
    for (int i = 0; i < 3; ++i) p.disc(x, y - 1.25f + 1.25f * static_cast<float>(i), 0.52f, i == lit ? c[i] : IM_COL32(70, 70, 72, 255));
}
// the mouse, and the ring of its click (c: 0 to 1 since it was pressed; below 0, none)
void hand(const Pen& p, float x, float y, float c = -1.f) {
    if (p.tiny) return;
    if (c >= 0.f && c < 1.f) p.dim(1.f - c).ring(x, y, 0.6f + 3.f * c, 0.35f, IM_COL32(230, 185, 110, 255));
    const std::vector<P> a{{x, y}, {x, y + 3.f}, {x + 0.8f, y + 2.35f}, {x + 1.35f, y + 3.5f}, {x + 1.95f, y + 3.2f}, {x + 1.4f, y + 2.1f}, {x + 2.3f, y + 2.f}};
    p.shape(a, IM_COL32(250, 250, 250, 255));
    p.way(a, 0.16f, IM_COL32(20, 20, 20, 255), true);
}
void tag(const Pen& p, float x, float y, const char* t, ImU32 v = kPaint) { // a number, on the card only
    if (p.tiny || p.al <= 0.f) return;
    const ImVec2 c = p.at(x, y), z = ImGui::CalcTextSize(t);
    p.dl->AddRectFilled(ImVec2(c.x - z.x * 0.5f - 5.f, c.y - z.y * 0.5f - 2.f), ImVec2(c.x + z.x * 0.5f + 5.f, c.y + z.y * 0.5f + 2.f), p.col(IM_COL32(20, 17, 15, 205)), 4.f);
    p.dl->AddText(ImVec2(c.x - z.x * 0.5f, c.y - z.y * 0.5f), p.col(v), t);
}

// ---- lines ----
float length(const std::vector<P>& p) {
    float l = 0.f;
    for (std::size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    return l;
}
struct Spot {
    float x, y, ang;
};
Spot along(const std::vector<P>& p, float u, float side = 0.f) {
    float d = clamp01(u) * length(p);
    for (std::size_t i = 1; i < p.size(); ++i) {
        const float dx = p[i].x - p[i - 1].x, dy = p[i].y - p[i - 1].y, l = std::hypot(dx, dy);
        if (l < 1e-4f) continue;
        if (d <= l || i + 1 == p.size()) {
            const float k = d / l;
            return {p[i - 1].x + dx * k - dy / l * side, p[i - 1].y + dy * k + dx / l * side, std::atan2(dy, dx)};
        }
        d -= l;
    }
    return {0.f, 0.f, 0.f};
}
std::vector<P> beside(const std::vector<P>& p, float off) {
    std::vector<P> r;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto& a = p[i ? i - 1 : 0];
        const auto& b = p[i + 1 < p.size() ? i + 1 : i];
        const float dx = b.x - a.x, dy = b.y - a.y, l = (std::max)(1e-4f, std::hypot(dx, dy));
        r.push_back({p[i].x - dy / l * off, p[i].y + dx / l * off});
    }
    return r;
}
std::vector<P> part(const std::vector<P>& p, float u0, float u1, int n = 24) {
    std::vector<P> r;
    for (int i = 0; i <= n; ++i) {
        const auto s = along(p, mix(u0, u1, static_cast<float>(i) / static_cast<float>(n)));
        r.push_back({s.x, s.y});
    }
    return r;
}
void bez(std::vector<P>& r, P a, P b, P c, P d, int n = 18) {
    for (int i = r.empty() ? 0 : 1; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n), u = 1.f - t;
        r.push_back({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                     u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y});
    }
}
std::vector<P> bow(P a, P b, float bend) { // from one to the other, bent sideways by so many metres
    std::vector<P> r;
    const float dx = b.x - a.x, dy = b.y - a.y, l = (std::max)(1e-4f, std::hypot(dx, dy)), nx = -dy / l * bend * 1.33f, ny = dx / l * bend * 1.33f;
    bez(r, a, {a.x + dx * 0.33f + nx, a.y + dy * 0.33f + ny}, {a.x + dx * 0.67f + nx, a.y + dy * 0.67f + ny}, b, 28);
    return r;
}
void dashes(const Pen& p, const std::vector<P>& w, float wide, float on, float off, ImU32 v) {
    const float l = length(w);
    for (float d = 0.f; d < l; d += on + off) {
        const auto a = along(w, d / l), b = along(w, (std::min)(1.f, (d + on) / l));
        p.line(a.x, a.y, b.x, b.y, wide, v);
    }
}
// a street along a line: pavements, asphalt and its middle; hw: half the carriageway
void street(const Pen& p, const std::vector<P>& w, float hw = 3.5f, bool walks = true, bool mid = true, ImU32 asphalt = kRoad) {
    if (walks) p.way(w, 2.f * (hw + 1.9f), kWalk);
    if (walks && !p.tiny) p.way(w, 2.f * hw + 0.5f, kKerb);
    p.way(w, 2.f * hw, asphalt);
    if (mid) dashes(p, w, 0.28f, 2.2f, 1.8f, kPaint);
}
// a spline picked in the editor: its line, where it begins and its nodes
void picked(const Pen& p, const std::vector<P>& w, float k = 1.f, ImU32 v = kSel) {
    const Pen q = p.dim(k);
    q.way(w, 0.45f, v);
    if (w.size() < 2) return;
    q.disc(w.front().x, w.front().y, 1.05f, v);
    const auto e = along(w, 1.f);
    const Pen h = q.in(e.x, e.y, e.ang);
    h.shape({{-1.2f, -1.3f}, {1.2f, 0.f}, {-1.2f, 1.3f}}, v);
}
void dot(const Pen& p, float x, float y, ImU32 v = kSel) {
    p.disc(x, y, 1.15f, IM_COL32(20, 17, 15, 255));
    p.disc(x, y, 0.8f, v);
}

// ---- a crossing ----
struct Cross {
    float hx = 3.5f, hy = 3.5f; // half the carriageway of the street that runs across the picture / up it
    float r = 3.f;
    float walks = 1.f, zebra = 0.f, stop = 0.f;
};
float mouth_x(const Cross& c) { return c.hy + c.r; }
float mouth_y(const Cross& c) { return c.hx + c.r; }
// arm 0 east, 1 south, 2 west, 3 north: x outwards; who comes in keeps to y < 0
Pen arm(const Pen& p, int i) { return p.in(0.f, 0.f, static_cast<float>(i) * kPi * 0.5f); }

void zebra(const Pen& a, float x, float hw, float k, float deep = 2.4f) {
    const int n = a.tiny ? 4 : static_cast<int>(hw * 2.f / 1.1f);
    const float s = 2.f * hw / static_cast<float>(n);
    const Pen q = a.dim(k);
    for (int i = 0; i < n; ++i) q.rect(x, -hw + s * (static_cast<float>(i) + 0.22f), x + deep, -hw + s * (static_cast<float>(i) + 0.78f), kPaint);
}
void cross(const Pen& p, const Cross& c) {
    constexpr float wide = 2.2f, reach = 60.f;
    const float w = wide * c.walks;
    p.rect(-reach, -c.hx - w, reach, c.hx + w, kWalk);
    p.rect(-c.hy - w, -reach, c.hy + w, reach, kWalk);
    for (int i = 0; i < 4; ++i) {
        const float sx = i == 0 || i == 3 ? 1.f : -1.f, sy = i < 2 ? 1.f : -1.f;
        const float cx = sx * (c.hy + c.r), cy = sy * (c.hx + c.r);
        const float a0 = sx > 0 ? (sy > 0 ? kPi : kPi * 0.5f) : (sy > 0 ? kPi * 1.5f : 0.f);
        p.rect(sx * c.hy, sy * c.hx, cx, cy, kRoad);
        p.pie(cx, cy, c.r, a0, a0 + kPi * 0.5f, c.walks > 0.f ? kWalk : kGround);
        if (c.r > w && c.walks > 0.f) p.pie(cx, cy, c.r - w, a0, a0 + kPi * 0.5f, kGround);
    }
    p.rect(-reach, -c.hx, reach, c.hx, kRoad);
    p.rect(-c.hy, -reach, c.hy, reach, kRoad);
    if (!p.tiny && c.walks > 0.f) {
        const Pen q = p.dim(c.walks);
        for (int i = 0; i < 4; ++i) {
            const Pen a = arm(p, i).dim(c.walks);
            const float hw = i % 2 ? c.hy : c.hx, m = i % 2 ? mouth_y(c) : mouth_x(c);
            a.line(m, -hw, reach, -hw, 0.3f, kKerb), a.line(m, hw, reach, hw, 0.3f, kKerb);
            const float sx = i == 0 || i == 3 ? 1.f : -1.f, sy = i < 2 ? 1.f : -1.f;
            const float a0 = sx > 0 ? (sy > 0 ? kPi : kPi * 0.5f) : (sy > 0 ? kPi * 1.5f : 0.f);
            q.arc(sx * (c.hy + c.r), sy * (c.hx + c.r), c.r, a0, a0 + kPi * 0.5f, 0.3f, kKerb);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const Pen a = arm(p, i);
        const float hw = i % 2 ? c.hy : c.hx, m = (i % 2 ? mouth_y(c) : mouth_x(c)) + 0.6f;
        if (hw < 5.f) a.dash(m + (c.zebra > 0.f ? 4.6f : 0.f), 0.f, 30.f, 0.f, 0.28f, 2.f, 1.6f, kPaint);
        else a.line(m + (c.zebra > 0.f ? 4.f : 0.f), 0.f, 30.f, 0.f, 0.34f, kPaint);
        if (c.zebra > 0.f) zebra(a, m, hw, c.zebra);
        if (c.stop > 0.f) a.dim(c.stop).rect(m + 3.2f, -hw + 0.2f, m + 3.9f, -0.15f, kPaint);
    }
}
// the way of a car from one arm to another
std::vector<P> route(const Cross& c, int from, int to, float in = -1.f, float out = -1.f) {
    const auto place = [](int i, float x, float y) {
        const float a = static_cast<float>(i) * kPi * 0.5f, s = std::sin(a), k = std::cos(a);
        return P{x * k - y * s, x * s + y * k};
    };
    const float hi = from % 2 ? c.hy : c.hx, ho = to % 2 ? c.hy : c.hx;
    const float li = in >= 0.f ? in : hi * 0.5f, lo = out >= 0.f ? out : ho * 0.5f;
    const float mi = from % 2 ? mouth_y(c) : mouth_x(c), mo = to % 2 ? mouth_y(c) : mouth_x(c);
    std::vector<P> r{place(from, 30.f, -li)};
    const P a = place(from, mi, -li), d = place(to, mo, lo);
    bez(r, a, place(from, mi * 0.35f, -li), place(to, mo * 0.35f, lo), d);
    r.push_back(place(to, 30.f, lo));
    return r;
}
void drive(const Pen& p, const std::vector<P>& w, float u, ImU32 col, bool bus = false) {
    const auto s = along(w, u);
    car(p, s.x, s.y, s.ang, col, bus);
}
void walker(const Pen& p, int i, float x, float hw, float u, ImU32 v = kBlue) { ped(arm(p, i), x, mix(-hw - 1.6f, hw + 1.6f, u), v); }

// ---- a roundabout ----
struct Ring {
    float R = 9.f, wide = 4.4f, flare = 2.5f;
    int lanes = 1;
    float split = 0.f, dome = 0.f, grass = 1.f, trees = 0.f;
};
void roundabout(const Pen& p, const Ring& r) {
    const float hw = 3.2f;
    for (int i = 0; i < 4; ++i) arm(p, i).rect(0.f, -hw - 2.f, 60.f, hw + 2.f, kWalk);
    p.disc(0.f, 0.f, r.R + 2.f, kWalk);
    for (int i = 0; i < 4; ++i) {
        const Pen a = arm(p, i);
        a.rect(0.f, -hw, 60.f, hw, kRoad);
        a.shape({{r.R * 0.6f, -hw - r.flare}, {r.R + 5.f, -hw}, {r.R + 5.f, hw}, {r.R * 0.6f, hw + r.flare}}, kRoad);
    }
    p.disc(0.f, 0.f, r.R, kRoad);
    const float in = (std::max)(1.2f, r.R - r.wide);
    if (r.dome > 0.f) {
        p.dim(1.f - r.dome).disc(0.f, 0.f, in, kWalk);
        p.dim(r.dome).disc(0.f, 0.f, 2.2f, kPaint);
        for (int i = 0; i < 3; ++i) arrow(p.dim(r.dome), 3.6f * std::cos(2.1f * static_cast<float>(i)), 3.6f * std::sin(2.1f * static_cast<float>(i)), 2.1f * static_cast<float>(i) - kPi * 0.5f, 1, kPaint, 0.7f);
    } else {
        p.disc(0.f, 0.f, in, kKerb);
        p.disc(0.f, 0.f, in - 0.35f, kWalk);
        p.dim(r.grass).disc(0.f, 0.f, in - 0.8f, kLeaf);
        if (r.trees > 0.f) tree(p.dim(r.trees), 0.f, 0.f, (std::min)(2.2f, in * 0.6f));
    }
    for (int k = 1; k < r.lanes; ++k) {
        const float q = r.R - r.wide * static_cast<float>(k) / static_cast<float>(r.lanes);
        for (int i = 0; i < 16; ++i) p.arc(0.f, 0.f, q, static_cast<float>(i) * kPi / 8.f, static_cast<float>(i) * kPi / 8.f + 0.22f, 0.26f, kPaint);
    }
    for (int i = 0; i < 4; ++i) {
        const Pen a = arm(p, i);
        a.dash(r.R + 0.5f, -hw - r.flare * 0.4f, r.R + 0.5f, -0.3f, 0.4f, 0.8f, 0.6f, kPaint);
        a.dash(r.R + 7.f, 0.f, 40.f, 0.f, 0.28f, 2.f, 1.6f, kPaint);
        const Pen q = a.dim(r.split);
        q.shape({{r.R + 0.6f, -1.7f}, {r.R + 0.6f, 1.7f}, {r.R + 7.f, 0.f}}, kKerb);
        q.shape({{r.R + 1.f, -1.2f}, {r.R + 1.f, 1.2f}, {r.R + 5.8f, 0.f}}, kWalk);
    }
}
std::vector<P> round_way(const Ring& r, int from, int to, float lane = 0.5f) {
    const float q = r.R - r.wide * lane, a0 = static_cast<float>(from) * kPi * 0.5f - 0.42f;
    float a1 = static_cast<float>(to) * kPi * 0.5f + 0.42f;
    while (a1 >= a0) a1 -= 2.f * kPi;
    const auto place = [](int i, float x, float y) {
        const float a = static_cast<float>(i) * kPi * 0.5f, s = std::sin(a), k = std::cos(a);
        return P{x * k - y * s, x * s + y * k};
    };
    std::vector<P> w{place(from, 30.f, -1.7f), place(from, r.R + 2.5f, -1.9f)};
    for (int i = 0; i <= 20; ++i) {
        const float a = mix(a0, a1, static_cast<float>(i) / 20.f);
        w.push_back({std::cos(a) * q, std::sin(a) * q});
    }
    w.push_back(place(to, r.R + 2.5f, 1.9f));
    w.push_back(place(to, 30.f, 1.7f));
    return w;
}

// ---- from the side ----
void side_car(const Pen& p, float x, float y, float ang, ImU32 v = kCarA) { // y: the road under its wheels
    const Pen q = p.in(x, y, ang);
    q.shape({{-2.4f, -0.45f}, {-2.4f, -1.4f}, {-1.4f, -1.5f}, {-0.8f, -2.3f}, {0.8f, -2.3f}, {1.4f, -1.5f}, {2.4f, -1.3f}, {2.4f, -0.45f}}, v);
    q.shape({{-1.1f, -1.5f}, {-0.65f, -2.1f}, {0.7f, -2.1f}, {1.1f, -1.5f}}, IM_COL32(40, 50, 60, 255));
    q.disc(-1.4f, -0.5f, 0.55f, IM_COL32(20, 20, 22, 255)), q.disc(1.4f, -0.5f, 0.55f, IM_COL32(20, 20, 22, 255));
}
template <class F>
std::vector<P> graph(F f, float x0 = -24.f, float x1 = 24.f, int n = 48) {
    std::vector<P> r;
    for (int i = 0; i <= n; ++i) {
        const float x = mix(x0, x1, static_cast<float>(i) / static_cast<float>(n));
        r.push_back({x, f(x)});
    }
    return r;
}
template <class F>
void ground(const Pen& p, F f) {
    p.rect(-60.f, -60.f, 60.f, 60.f, kSky);
    auto g = graph(f, -30.f, 30.f, 60);
    const auto top = g;
    g.push_back({30.f, 60.f}), g.push_back({-30.f, 60.f});
    p.shape(g, kEarth);
    p.way(top, 0.9f, kLeaf);
}
template <class F>
void deck(const Pen& p, F f, float x0, float x1, ImU32 v = kRoad) {
    const auto g = graph(f, x0, x1, 40);
    p.way(beside(g, 0.35f), 1.f, v);
    p.way(beside(g, -0.15f), 0.3f, kPaint);
}
template <class F>
void rolling(const Pen& p, F f, float x, ImU32 v = kCarA) {
    side_car(p, x, f(x) - 0.2f, std::atan2(f(x + 0.6f) - f(x - 0.6f), 1.2f), v);
}
void bars(const Pen& p, float x, float y0, float y1, ImU32 v) { // a measure, up and down
    p.line(x, y0, x, y1, 0.22f, v);
    p.line(x - 0.8f, y0, x + 0.8f, y0, 0.22f, v), p.line(x - 0.8f, y1, x + 0.8f, y1, 0.22f, v);
}

// ---- where the icon looks: the middle and the metres it takes in ----
struct Look {
    float x, y, w;
};
Look look(Id id) {
    switch (id) {
    case Id::Zebra: case Id::Raised: case Id::Refuge: case Id::StopLine: case Id::British: return {9.f, 0.f, 15.f};
    case Id::Arrows: case Id::LaneLines: case Id::CentreYellow: return {14.f, 0.f, 17.f};
    case Id::Walks: case Id::Peds: case Id::EdgeLines: case Id::ZigZag: case Id::EdgeYellow: case Id::CornerRadius: return {7.f, 6.5f, 17.f};
    case Id::TurnIsland: case Id::Slip: case Id::IslandZebra: case Id::YellowKerb: case Id::Frames: case Id::IslandKind: case Id::IslandRaised:
    case Id::IslandPainted: return {7.5f, 7.f, 15.f};
    case Id::Guides: case Id::GuidesYellow: case Id::Box: return {0.f, 0.f, 18.f};
    case Id::GiveWay: return {11.f, 0.f, 13.f};
    case Id::Splitters: return {12.f, 0.f, 15.f};
    case Id::Lamps: case Id::Trees: case Id::Grass: case Id::LampFlip: return {6.f, 5.5f, 18.f};
    case Id::Mark: case Id::DropKerb: case Id::WalkBars: case Id::WalkRaised: case Id::WalkDots: case Id::WalkDrops: return {0.f, 0.f, 18.f};
    case Id::HumpLong: case Id::HumpRubber: case Id::Studs: case Id::Ditch: case Id::Hump: return {0.f, 0.f, 20.f};
    case Id::OneWay: case Id::WayBack: case Id::TwoWay: return {0.f, 0.f, 15.f};
    case Id::LaneMoreL: case Id::LaneMoreR: case Id::LaneLessL: case Id::LaneLessR: return {0.f, 0.f, 22.f};
    case Id::Stop: case Id::Station: case Id::Bay: return {0.f, 2.5f, 22.f};
    case Id::Undo: case Id::Again: case Id::More: case Id::Move: case Id::Sign: case Id::Rail: return {0.f, 0.f, 24.f};
    default: return {0.f, 0.f, 38.f};
    }
}

ImU32 blend(ImU32 a, ImU32 b, float k) {
    const auto ch = [&](int s) { return static_cast<ImU32>(mix(static_cast<float>((a >> s) & 0xFF), static_cast<float>((b >> s) & 0xFF), clamp01(k)) + 0.5f) << s; };
    return ch(0) | ch(8) | ch(16) | ch(24);
}

// one island at the corner where the east and the south arms meet
void corner_island(const Pen& p, const Cross& c, float k, int style, bool frame, bool yellow, float gap = 0.f) {
    const float x = c.hy + 0.9f, y = c.hx + 0.9f, z = c.r * 0.62f;
    const std::vector<P> tri{{x, y}, {x + z, y}, {x, y + z}};
    const Pen q = p.dim(k);
    if (style == 1) { // painted
        q.way(tri, 0.3f, kPaint, true);
        for (int i = 1; i < 4; ++i) {
            const float d = z * static_cast<float>(i) * 0.25f;
            q.line(x + d, y, x, y + d, 0.3f, kPaint);
        }
        return;
    }
    if (frame) q.way({{x - 0.55f, y - 0.55f}, {x + z + 1.3f, y - 0.55f}, {x - 0.55f, y + z + 1.3f}}, 0.28f, kPaint, true);
    q.shape(tri, kWalk);
    q.way(tri, yellow ? 0.6f : 0.4f, yellow ? kYellow : kKerb, true);
    if (gap > 0.f) q.dim(gap).rect(x + z * 0.2f, y + z * 0.2f, x + z * 0.45f, y + z * 0.45f, kRoad);
}

void film_junction(const Pen& p, Id id, float t) {
    const float k = on_off(t), u = frac(t / 3.2f);
    Cross c;
    const auto cars = [&](float a, float b) {
        if (p.tiny) return;
        drive(p, route(c, 2, 0), a, kCarA);
        drive(p, route(c, 0, 2), b, kCarB);
    };
    switch (id) {
    case Id::Simple: case Id::Full: {
        const bool full = id == Id::Full;
        c.hx = 6.4f, c.r = 3.f, c.zebra = p.tiny ? 1.f : k, c.stop = k;
        cross(p, c);
        for (const int i : {0, 2}) {
            const Pen a = arm(p, i).dim(k);
            if (!full) continue;
            a.line(11.f, -3.2f, 30.f, -3.2f, 0.26f, kPaint), a.line(11.f, 3.2f, 30.f, 3.2f, 0.26f, kPaint);
            arrow(a, 15.f, -4.8f, kPi, 5), arrow(a, 15.f, -1.6f, kPi, 3);
            a.rect(7.f, -0.7f, 10.2f, 0.7f, kWalk);
        }
        if (full) dashes(p.dim(k), part(route(c, 2, 3, 1.6f), 0.42f, 0.62f), 0.26f, 1.f, 0.8f, kPaint);
        cars(u, frac(u + 0.4f));
        break;
    }
    case Id::Walks: c.walks = k, c.r = 4.f; cross(p, c); cars(u, frac(u + 0.5f)); break;
    case Id::Peds: {
        c.r = 5.f;
        cross(p, c);
        const float m = 1.1f;
        std::vector<P> w{{30.f, c.hx + m}};
        for (int i = 0; i <= 10; ++i) {
            const float a = kPi * 1.5f - static_cast<float>(i) * 0.1f * kPi * 0.5f;
            w.push_back({c.hy + c.r + std::cos(a) * (c.r - m), c.hx + c.r + std::sin(a) * (c.r - m)});
        }
        w.push_back({c.hy + m, 30.f});
        dashes(p.dim(k), w, 0.4f, 1.f, 0.7f, kSel);
        for (int i = 0; i < 3 && k > 0.f; ++i) {
            const auto s = along(w, frac(t * 0.09f + static_cast<float>(i) * 0.33f));
            ped(p.dim(k), s.x, s.y, i == 1 ? kCarA : kBlue);
        }
        break;
    }
    case Id::Zebra:
        c.zebra = k, c.stop = k * 0.f;
        cross(p, c);
        walker(p.dim(p.tiny ? 0.f : k), 0, 8.3f, c.hx, frac(t / 5.f) * 1.4f - 0.35f);
        walker(p.dim(p.tiny ? 0.f : k), 2, 8.3f, c.hx, 1.2f - frac(t / 5.f) * 1.4f, kCarA);
        if (!p.tiny) drive(p, route(c, 1, 3), u, kCarC);
        break;
    case Id::Raised:
        c.zebra = 1.f;
        cross(p, c);
        for (int i = 0; i < 4; ++i) {
            const Pen a = arm(p, i).dim(k);
            const float m = 6.6f, hw = 3.5f;
            a.rect(m - 0.7f, -hw, m + 3.6f, hw, IM_COL32(150, 84, 66, 255));
            zebra(a, m, hw, 1.f);
            for (int j = -1; j <= 1; ++j) {
                const float y = static_cast<float>(j) * 2.2f;
                a.shape({{m + 3.4f, y - 0.6f}, {m + 3.4f, y + 0.6f}, {m + 2.7f, y}}, kPaint);
            }
        }
        walker(p, 0, 8.f, c.hx, frac(t / 4.f) * 1.4f - 0.2f);
        cars(ease(u), frac(u + 0.5f));
        break;
    case Id::Refuge:
        c.hx = 5.f, c.zebra = 1.f;
        cross(p, c);
        for (const int i : {0, 2}) {
            const Pen a = arm(p, i).dim(k);
            a.rect(6.4f, -1.f, 11.f, 1.f, kKerb), a.rect(6.8f, -0.65f, 10.6f, 0.65f, kWalk);
            a.rect(7.4f, -1.f, 9.4f, 1.f, IM_COL32(120, 116, 108, 255));
        }
        {
            const float w = frac(t / 5.f) * 3.f;
            walker(p, 0, 8.3f, c.hx, w < 1.f ? w * 0.5f : w < 1.8f ? 0.5f : 0.5f + (w - 1.8f) * 0.42f);
        }
        cars(u, frac(u + 0.5f));
        break;
    case Id::TurnIsland: case Id::IslandKind: case Id::IslandRaised: case Id::IslandPainted: case Id::YellowKerb: case Id::Frames: case Id::IslandZebra: {
        c.r = 9.f;
        cross(p, c);
        int style = id == Id::IslandPainted ? 1 : 0;
        float v = id == Id::TurnIsland ? k : 1.f;
        if (id == Id::IslandKind && !p.tiny) style = std::fmod(t, 4.f) > 2.f ? 1 : 0;
        for (int i = 0; i < 4; ++i) {
            const Pen a = arm(p, i);
            corner_island(a, c, v, style, false, false);
            if (id == Id::Frames) corner_island(a, c, k, 0, true, false);
            if (id == Id::YellowKerb) corner_island(a, c, k, 0, false, true);
        }
        if (id == Id::IslandZebra) {
            const Pen a = arm(p, 0);
            zebra(a, 13.f, 3.5f, 1.f - k);
            zebra(a, 5.2f, 3.5f, k);
            zebra(p.in(9.6f, 9.4f, kPi * 0.25f), -1.2f, 2.f, k);
            if (!p.tiny) ped(p, mix(14.2f, 6.4f, k), mix(-5.f, 5.f, frac(t / 3.f)));
        }
        if (!p.tiny) drive(p, route(c, 1, 0, 1.75f, 1.75f), u, kCarB), drive(p, route(c, 2, 0), frac(u + 0.45f), kCarA);
        break;
    }
    case Id::Slip: {
        c.hx = 6.4f, c.r = 7.f;
        cross(p, c);
        // (south arm, its kerb lane, away from the crossing)
        const auto w = route(c, 1, 0, 2.6f, 5.f);
        p.dim(k).way(part(w, 0.3f, 0.72f), 3.2f, kRoad);
        corner_island(p, c, k, 0, false, false);
        dashes(p.dim(k), beside(part(w, 0.38f, 0.62f), -1.6f), 0.26f, 1.f, 0.8f, kPaint);
        if (!p.tiny) {
            drive(p, w, u, kCarB);
            car(p, 1.7f, 16.f - 0.4f * std::sin(t), -kPi * 0.5f, kCarA), car(p, 1.7f, 21.5f, -kPi * 0.5f, kCarC);
        }
        break;
    }
    case Id::Boulevard: {
        c.hx = 7.f, c.r = 4.f;
        cross(p, c);
        for (const int i : {0, 2}) {
            const Pen a = arm(p, i);
            const float x = mix(12.5f, 5.2f, k);
            a.rect(x, -1.3f, 40.f, 1.3f, kKerb), a.rect(x + 0.4f, -0.95f, 40.f, 0.95f, kLeaf);
            a.dim(k).disc(x + 0.4f, 0.f, 1.2f, kYellow);
        }
        cars(u, frac(u + 0.5f));
        break;
    }
    case Id::Splitters: case Id::RingRadius: case Id::RingWidth: case Id::Flare: case Id::RingLanes: case Id::Dome: {
        Ring r;
        const float s = sway(t);
        if (id == Id::Splitters) r.split = k;
        if (id == Id::RingRadius) r.R = p.tiny ? 10.f : mix(6.5f, 11.5f, s);
        if (id == Id::RingWidth) r.R = 11.f, r.wide = p.tiny ? 4.5f : mix(3.f, 7.5f, s);
        if (id == Id::Flare) r.flare = p.tiny ? 5.f : mix(0.6f, 6.5f, s);
        if (id == Id::RingLanes) r.R = 11.f, r.lanes = p.tiny ? 2 : 1 + static_cast<int>(std::fmod(t, 4.5f) / 1.5f), r.wide = 2.6f * static_cast<float>(r.lanes) + 0.6f;
        if (id == Id::Dome) r.R = 6.5f, r.dome = k, r.flare = 1.5f;
        roundabout(p, r);
        char b[24];
        if (id == Id::RingRadius) {
            p.line(0.f, 0.f, r.R, 0.f, 0.35f, kSel), dot(p, r.R, 0.f);
            std::snprintf(b, sizeof b, "%.1f m", static_cast<double>(r.R)), tag(p, 0.f, -2.f, b, kSel);
        }
        if (id == Id::RingWidth) {
            p.line(0.f, -r.R, 0.f, -r.R + r.wide, 0.4f, kSel);
            std::snprintf(b, sizeof b, "%.1f m", static_cast<double>(r.wide)), tag(p, 0.f, 0.f, b, kSel);
        }
        if (id == Id::RingLanes) std::snprintf(b, sizeof b, "%d", r.lanes), tag(p, 0.f, 0.f, b);
        if (!p.tiny) {
            drive(p, round_way(r, 2, 0), u, kCarA);
            drive(p, round_way(r, 0, 3), frac(u + 0.45f), kCarB);
            if (r.lanes > 1) drive(p, round_way(r, 1, 2, r.lanes > 2 ? 0.8f : 0.72f), frac(u + 0.7f), kCarC);
        }
        break;
    }
    case Id::British: {
        c.zebra = 1.f - k, c.stop = 1.f - k;
        cross(p, c);
        for (const int i : {1, 3, 0}) {
            const Pen a = arm(p, i).dim(k);
            if (i != 0) {
                a.dash(7.f, -3.4f, 7.f, -0.2f, 0.35f, 0.7f, 0.45f, kPaint), a.dash(7.8f, -3.4f, 7.8f, -0.2f, 0.35f, 0.7f, 0.45f, kPaint);
                a.way({{10.4f, -2.6f}, {10.4f, -0.9f}, {13.6f, -1.75f}}, 0.3f, kPaint, true);
            } else {
                for (int j = 0; j < 6; ++j)
                    for (const float x : {7.2f, 9.8f}) a.rect(x, -3.3f + 1.2f * static_cast<float>(j), x + 0.55f, -2.75f + 1.2f * static_cast<float>(j), kPaint);
            }
        }
        cars(u, frac(u + 0.5f));
        break;
    }
    case Id::StopLine: {
        c.stop = k, c.zebra = 1.f;
        cross(p, c);
        const float x = 13.6f, a = (std::min)(1.f, frac(t / 5.f) * 2.f);
        if (!p.tiny) car(p, mix(27.f, k > 0.5f ? x : 10.6f, ease(a)), -1.75f, kPi, kCarA), walker(p, 0, 8.3f, c.hx, frac(t / 5.f) * 1.8f - 0.7f);
        break;
    }
    case Id::GiveWay: {
        Ring r;
        r.R = 7.5f;
        roundabout(p, r);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) {
                const float y = -2.9f + 1.1f * static_cast<float>(j);
                arm(p, i).dim(k).shape({{r.R + 1.6f, y - 0.45f}, {r.R + 1.6f, y + 0.45f}, {r.R + 3.1f, y}}, kPaint);
            }
        if (!p.tiny) drive(p, round_way(r, 2, 3), u, kCarA), car(p, r.R + 6.4f, -1.7f, kPi, kCarB);
        break;
    }
    case Id::Arrows: case Id::LaneLines: case Id::CentreYellow: case Id::LaneCars: case Id::PathWidth: {
        c.hx = 6.6f, c.r = 3.f, c.stop = 1.f;
        cross(p, c);
        for (const int i : {0, 2}) {
            const Pen a = arm(p, i);
            a.dash(8.f, -3.3f, 30.f, -3.3f, 0.26f, 2.f, 1.5f, kPaint), a.dash(8.f, 3.3f, 30.f, 3.3f, 0.26f, 2.f, 1.5f, kPaint);
            if (id == Id::Arrows) arrow(a.dim(k), 15.f, -4.9f, kPi, 5), arrow(a.dim(k), 15.f, -1.65f, kPi, 2);
            if (id == Id::CentreYellow) a.dim(k).rect(7.f, -0.5f, 30.f, 0.5f, kRoad), a.dim(k).line(7.f, -0.3f, 30.f, -0.3f, 0.26f, kYellow), a.dim(k).line(7.f, 0.3f, 30.f, 0.3f, 0.26f, kYellow);
        }
        if (id == Id::LaneLines) {
            for (const float y : {-3.3f, 3.3f}) p.dim(k).dash(-8.f, y, 8.f, y, 0.3f, 1.2f, 0.9f, kPaint);
            if (p.tiny) p.dash(4.f, -3.3f, 24.f, -3.3f, 0.5f, 2.f, 1.5f, kPaint);
        }
        if (id == Id::PathWidth || id == Id::LaneCars) {
            const float w = id == Id::LaneCars ? mix(1.6f, 3.f, sway(t)) : 2.8f;
            p.dim(0.55f * k).way(route(c, 2, 0, 1.65f, 1.65f), w, kSel);
            p.dim(0.55f * k).way(route(c, 2, 0, 4.95f, 4.95f), w, kBlue);
            p.dim(0.55f * k).way(route(c, 1, 0, 1.75f, 4.95f), w, kYellow);
        }
        if (id == Id::Arrows && !p.tiny) drive(p, route(c, 0, 1, 1.65f, 1.75f), u, kCarA), drive(p, route(c, 0, 2, 4.95f, 4.95f), frac(u + 0.3f), kCarB);
        else if (id == Id::LaneCars) drive(p, route(c, 2, 0, 4.95f, 4.95f), u, kBus, true), drive(p, route(c, 2, 0, 1.65f, 1.65f), frac(u + 0.4f), kCarA);
        else cars(u, frac(u + 0.5f));
        break;
    }
    case Id::Guides: case Id::GuidesYellow: {
        c.hx = 6.6f;
        cross(p, c);
        const ImU32 v = id == Id::GuidesYellow ? blend(kPaint, kYellow, k) : kPaint;
        for (const int i : {0, 2}) {
            const auto w = beside(part(route(c, i, i + 1 > 3 ? 0 : i + 1, 1.65f, 1.75f), 0.36f, 0.66f), -1.5f);
            dashes(p.dim(id == Id::Guides ? k : 1.f), w, p.tiny ? 0.7f : 0.34f, 1.1f, 0.8f, v);
        }
        if (!p.tiny) drive(p, route(c, 0, 1, 1.65f, 1.75f), u, kCarA), drive(p, route(c, 2, 3, 1.65f, 1.75f), u, kCarB);
        break;
    }
    case Id::EdgeLines: case Id::ZigZag: case Id::EdgeYellow: {
        c.r = 5.5f;
        cross(p, c);
        const ImU32 v = id == Id::EdgeYellow ? blend(kPaint, kYellow, k) : id == Id::ZigZag ? kYellow : kPaint;
        for (int i = 0; i < 4; ++i) {
            const Pen a = arm(p, i).dim(id == Id::EdgeYellow ? 1.f : k);
            const float x = c.hy + c.r, y = c.hx + c.r;
            std::vector<P> w{{26.f, c.hx - 0.7f}, {x, c.hx - 0.7f}};
            for (int j = 1; j < 16; ++j) {
                const float g = kPi * 1.5f - static_cast<float>(j) / 16.f * kPi * 0.5f, z = c.r + 0.7f + (id == Id::ZigZag ? (j % 2 ? 0.55f : -0.35f) : 0.f);
                w.push_back({x + std::cos(g) * z, y + std::sin(g) * z});
            }
            w.push_back({c.hy - 0.7f, y});
            if (id != Id::ZigZag) w.push_back({c.hy - 0.7f, 26.f});
            else w.erase(w.begin());
            a.way(w, 0.34f, v);
        }
        cars(u, frac(u + 0.5f));
        break;
    }
    case Id::Box:
        c.hx = 5.f, c.hy = 5.f, c.stop = 1.f;
        cross(p, c);
        {
            const Pen q = p.dim(k);
            q.way({{-5.f, -5.f}, {5.f, -5.f}, {5.f, 5.f}, {-5.f, 5.f}}, 0.35f, kYellow, true);
            for (float d = -7.5f; d <= 7.6f; d += 2.5f) {
                const float a = (std::max)(-5.f, d - 5.f), b = (std::min)(5.f, d + 5.f);
                q.line(a, d - a, b, d - b, 0.3f, kYellow), q.line(a, a - d, b, b - d, 0.3f, kYellow);
            }
        }
        if (!p.tiny) drive(p, route(c, 1, 3), u, kCarB), car(p, -11.5f, 2.5f, 0.f, kCarA), car(p, 15.f, 2.5f, 0.f, kCarC);
        break;
    case Id::BikeRed: case Id::BusPaint: case Id::BusNoAcross: {
        c.hx = 7.f;
        cross(p, c);
        const bool bike = id == Id::BikeRed;
        const float a = bike ? 4.8f : -1.6f, b = bike ? 6.7f : 1.6f;
        p.dim(bike || id == Id::BusNoAcross ? 1.f : k).rect(-60.f, a, 60.f, b, bike ? blend(IM_COL32(70, 140, 84, 255), kRed, k) : kRed);
        if (bike) {
            const Pen q = p.in(mix(-26.f, 26.f, u), 5.75f, 0.f);
            q.disc(-0.8f, 0.f, 0.45f, kPaint), q.disc(0.8f, 0.f, 0.45f, kPaint), q.line(-0.8f, 0.f, 0.8f, 0.f, 0.3f, kPaint), q.disc(0.f, 0.f, 0.45f, kSkin);
        } else if (!p.tiny) car(p, mix(-30.f, 30.f, u), 0.f, 0.f, kBus, true);
        if (id == Id::BusNoAcross) {
            const auto w = route(c, 0, 1, 4.2f, 1.75f);
            const Pen q = p.dim(p.tiny ? 1.f : 1.f - k * 0.65f);
            dashes(q, part(w, 0.3f, 0.7f), 0.4f, 1.3f, 0.8f, kPaint);
            p.dim(k).line(-1.8f, -3.8f, 1.8f, -0.4f, 0.8f, IM_COL32(236, 72, 60, 255)), p.dim(k).line(-1.8f, -0.4f, 1.8f, -3.8f, 0.8f, IM_COL32(236, 72, 60, 255));
        }
        if (!p.tiny) drive(p, route(c, 2, 0, 3.4f, 3.4f), frac(u + 0.5f), kCarB);
        break;
    }
    case Id::Grass: case Id::Trees: {
        Ring r;
        r.grass = id == Id::Grass ? k : 1.f, r.trees = id == Id::Trees ? k : 0.f, r.R = 10.f;
        const Pen q = p.tiny ? p.in(6.f, 5.5f, 0.f) : p;
        roundabout(q, r);
        if (id == Id::Trees)
            for (int i = 0; i < 4; ++i) tree(arm(q, i).dim(k), 15.f, 9.f, 1.8f), tree(arm(q, i).dim(k), 21.f, 9.f, 1.8f);
        if (!p.tiny) drive(p, round_way(r, 2, 0), u, kCarA);
        break;
    }
    case Id::Lamps: case Id::LampFlip:
        cross(p, c);
        for (int i = 0; i < 4; ++i) lamp(arm(p, i), 6.4f, 5.f, id == Id::LampFlip && k < 0.5f ? kPi * 0.25f : -kPi * 0.75f, id == Id::LampFlip ? 1.f : k);
        cars(u, frac(u + 0.5f));
        break;
    case Id::CrossHeight: {
        ground(p, [](float) { return 5.f; });
        const float h = 4.f - (p.tiny ? 2.5f : mix(-1.2f, 4.f, sway(t)));
        deck(p, [](float) { return 4.4f; }, -30.f, -8.f), deck(p, [](float) { return 4.4f; }, 8.f, 30.f);
        deck(p, [&](float) { return h; }, -8.f, 8.f, IM_COL32(110, 88, 60, 255));
        p.line(0.f, h - 7.f, 0.f, h - 2.f, 0.4f, kSel);
        p.shape({{-1.f, h - 6.5f}, {0.f, h - 8.f}, {1.f, h - 6.5f}}, kSel), p.shape({{-1.f, h - 2.4f}, {0.f, h - 1.f}, {1.f, h - 2.4f}}, kSel);
        break;
    }
    case Id::Aerial: {
        const float s = ease(on_off(t));
        c.r = mix(2.f, 7.f, s);
        Cross photo;
        photo.r = 7.f;
        cross(p, photo);
        p.rect(-60.f, -60.f, 60.f, 60.f, IM_COL32(150, 130, 90, 60));
        for (int i = 0; i < 4; ++i) {
            const Pen a = arm(p, i);
            a.arc(c.hy + c.r, c.hx + c.r, c.r, kPi, kPi * 1.5f, 0.6f, kSel);
            a.line(c.hy + c.r, c.hx, 26.f, c.hx, 0.6f, kSel), a.line(c.hy, c.hx + c.r, c.hy, 26.f, 0.6f, kSel);
        }
        break;
    }
    case Id::CornerRadius: case Id::Handles: {
        c.r = p.tiny ? 6.f : mix(1.5f, 9.f, sway(t));
        cross(p, c);
        const float d = c.r * (1.f - 0.7071f);
        char b[24];
        std::snprintf(b, sizeof b, "%.1f m", static_cast<double>(c.r));
        p.arc(c.hy + c.r, c.hx + c.r, c.r, kPi, kPi * 1.5f, 0.6f, kSel);
        tag(p, 15.f, 10.5f, b, kSel);
        if (id == Id::Handles) {
            for (int i = 0; i < 4; ++i) dot(arm(p, i), c.hy + d, c.hx + d, IM_COL32(236, 130, 190, 255));
            hand(p, c.hy + d, c.hx + d);
        }
        cars(u, frac(u + 0.5f));
        break;
    }
    case Id::TexScale: case Id::Materials: {
        const float s = id == Id::TexScale ? (p.tiny ? 3.f : mix(1.6f, 5.f, sway(t))) : 3.4f;
        p.rect(-60.f, -60.f, 60.f, 60.f, IM_COL32(92, 90, 88, 255));
        for (int y = -10; y < 10; ++y)
            for (int x = -16; x < 16; ++x) {
                const float a = (static_cast<float>(x) + (y % 2 ? 0.5f : 0.f)) * s * 1.6f, b = static_cast<float>(y) * s;
                if (std::fabs(a) > 32.f || std::fabs(b) > 20.f) continue;
                const int g = 118 + ((x * 7 + y * 13) & 15);
                p.rect(a + 0.12f, b + 0.12f, a + s * 1.6f - 0.12f, b + s - 0.12f, IM_COL32(g, g - 6, g - 14, 255));
                if (id == Id::Materials) p.dim(k).rect(a + 0.12f, b + 0.12f, a + s * 1.6f - 0.12f, b + 0.6f, IM_COL32(236, 228, 210, 200)), p.dim(k).rect(a + 0.12f, b + s - 0.7f, a + s * 1.6f - 0.12f, b + s - 0.12f, IM_COL32(30, 28, 26, 200));
            }
        break;
    }
    case Id::MainRoad: {
        // an avenue that bends as it goes through
        const auto w = bow({-30.f, 8.f}, {30.f, 3.f}, -9.f);
        street(p, {{3.f, 30.f}, {1.f, 0.f}}, 3.f);
        street(p, w, 5.f);
        p.dim(k).way(beside(w, 5.f), 0.6f, kSel), p.dim(k).way(beside(w, -5.f), 0.6f, kSel);
        if (!p.tiny) drive(p, beside(w, 2.4f), u, kCarA), drive(p, beside(w, 2.4f), frac(u + 0.5f), kBus, true);
        break;
    }
    case Id::HideModel:
        cross(p.dim(1.f - 0.85f * k), c);
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 2) % 4, r = (i + 3) % 4;
            p.way(route(c, i, j), 0.4f, kSel), p.way(route(c, i, r), 0.4f, kBlue);
        }
        break;
    case Id::AddRoad: case Id::CrossClick: case Id::Zone: case Id::FromLight: case Id::HiddenLanes: case Id::Again: case Id::CrossTouch: {
        const float s = std::fmod(t, 5.f);
        if (id == Id::Again) {
            c.r = p.tiny ? 5.f : 2.f + 2.4f * static_cast<float>(static_cast<int>(std::fmod(t, 4.f)));
            c.zebra = 1.f;
            cross(p, c);
            break;
        }
        if (id == Id::Zone) c.zebra = k;
        const float gap = 8.f, fill = id == Id::CrossTouch ? ease((s - 2.f) / 0.5f) : id == Id::Zone ? 1.f : k;
        const float slide = id == Id::CrossTouch ? mix(9.f, 0.f, ease(s / 1.8f)) : 0.f;
        for (int i = 0; i < 4; ++i) {
            const bool late = id == Id::AddRoad && i == 3;
            const Pen a = i == 1 ? arm(p, i).in(slide, 0.f, 0.f) : arm(p, i);
            street(a, {{gap, 0.f}, {40.f, 0.f}});
            if (id == Id::AddRoad || id == Id::FromLight) picked(a.dim(late ? k : id == Id::FromLight ? k : 1.f), {{gap + 1.f, 0.f}, {40.f, 0.f}});
            if (id == Id::HiddenLanes) a.dim(k).line(gap, -1.75f, 40.f, -1.75f, 0.45f, kBlue), a.dim(k).line(gap, 1.75f, 40.f, 1.75f, 0.45f, kBlue);
        }
        if (p.tiny || fill > 0.f) {
            if (id != Id::AddRoad && id != Id::FromLight && id != Id::HiddenLanes) cross(p.dim(p.tiny ? 1.f : fill), c);
        }
        if (id == Id::Zone) p.ring(0.f, 0.f, 11.5f, 0.45f, kSel);
        if (id == Id::FromLight) light(p, 5.8f, 5.8f, static_cast<int>(t) % 3), hand(p, 6.f, 6.f, s - 0.9f);
        if (id == Id::AddRoad) hand(p, 1.f, -11.f, s - 0.9f);
        if (id == Id::CrossClick || id == Id::Zone) hand(p, 1.f, 1.f, s - 0.9f);
        break;
    }
    case Id::Undo: p.rect(-60.f, -60.f, 60.f, 60.f, kRoad); p.arc(0.f, 1.f, 5.f, -kPi * 0.9f, kPi * 0.5f, 1.4f, kPaint); p.shape({{-8.f, 0.f}, {-2.f, 0.f}, {-5.f, 4.5f}}, kPaint); break;
    default: break;
    }
}

void film_spline(const Pen& p, Id id, float t) {
    const float k = on_off(t), s = std::fmod(t, 5.f), u = frac(t / 3.2f), w = sway(t);
    char b[24];
    switch (id) {
    case Id::Stick: case Id::Fill: {
        // the middle piece is pulled: its neighbours follow, or new pieces fill the hole
        const float d = p.tiny ? 5.f : 6.5f * w;
        const P a{-8.f, 4.f - d}, c{8.f, 4.f - d};
        if (id == Id::Stick) {
            std::vector<P> l, r;
            bez(l, {-30.f, 4.f}, {-20.f, 4.f}, {-15.f, a.y}, a), bez(r, c, {15.f, c.y}, {20.f, 4.f}, {30.f, 4.f});
            street(p, l), street(p, r);
        } else {
            std::vector<P> l, r;
            bez(l, {-19.f, 4.f}, {-14.f, 4.f}, {-13.f, a.y}, a), bez(r, c, {13.f, c.y}, {14.f, 4.f}, {19.f, 4.f});
            street(p, {{-30.f, 4.f}, {-19.f, 4.f}}), street(p, {{19.f, 4.f}, {30.f, 4.f}});
            street(p, l, 3.5f, true, true, IM_COL32(96, 88, 60, 255)), street(p, r, 3.5f, true, true, IM_COL32(96, 88, 60, 255));
            dot(p, -19.f, 4.f, kYellow), dot(p, 19.f, 4.f, kYellow);
        }
        street(p, {a, c});
        picked(p, {a, c}), dot(p, a.x, a.y), dot(p, c.x, c.y);
        hand(p, 0.5f, a.y + 0.5f);
        break;
    }
    case Id::Conform: case Id::SameStart: case Id::ToEnd: case Id::SameTurn: case Id::SameRadius: case Id::Set: {
        // rails laid on a street: loose, then as the street
        const auto st = bow({-20.f, 7.f}, {20.f, 7.f}, -10.f);
        street(p, part(st, 0.f, 1.f), 5.f, true, false);
        const auto on = beside(st, -2.2f);
        const float e = p.tiny ? 1.f : k;
        float u0 = 0.f, u1 = 1.f;
        std::vector<P> v;
        if (id == Id::SameStart) u0 = mix(0.28f, 0.f, e);
        if (id == Id::ToEnd) u1 = mix(0.6f, 1.f, e);
        const auto goal = part(on, u0, u1);
        const float flat = id == Id::Conform || id == Id::SameTurn || id == Id::SameRadius ? 1.f - e : 0.f;
        for (std::size_t i = 0; i < goal.size(); ++i) {
            const float q = static_cast<float>(i) / static_cast<float>(goal.size() - 1);
            const P l = id == Id::SameTurn ? P{mix(-20.f, 16.f, q), mix(9.f, -8.f, q)} : id == Id::SameRadius ? P{mix(goal.front().x, goal.back().x, q), mix(goal.front().y, goal.back().y, q)} : P{mix(-18.f, 18.f, q), 9.f};
            v.push_back({mix(goal[i].x, l.x, flat), mix(goal[i].y, l.y, flat)});
        }
        p.way(beside(v, 0.8f), 0.35f, IM_COL32(200, 206, 212, 255)), p.way(beside(v, -0.8f), 0.35f, IM_COL32(200, 206, 212, 255));
        if (id == Id::Set) {
            for (int i = 0; i <= 4; ++i) {
                const auto d = along(v, static_cast<float>(i) * 0.25f);
                if (i == 0 || i == 4) dot(p, d.x, d.y);
                else dot(p.dim(1.f - k), d.x, d.y, kYellow);
            }
            p.dim(k).way(v, 0.45f, kSel);
        } else picked(p, v);
        break;
    }
    case Id::Adapt: case Id::StartOn3D: case Id::EndOn3D: case Id::AlignGrad: case Id::OnGround: {
        const auto g = [](float x) { return 5.f + 3.f * std::sin(x * 0.16f); };
        ground(p, g);
        const float e = p.tiny ? 1.f : k;
        const auto f = [&](float x) {
            const float q = (x + 19.f) / 38.f, line = mix(id == Id::EndOn3D || id == Id::AlignGrad ? g(-19.f) - 0.6f : -4.f, -4.f, q);
            const float touch = g(x) - 0.6f, straight = mix(g(-19.f), g(19.f), q) - 0.6f;
            if (id == Id::StartOn3D) return line + (g(-19.f) - 0.6f - line) * e * (1.f - q);
            if (id == Id::EndOn3D) return mix(line, straight, e);
            if (id == Id::AlignGrad) return mix(straight, touch, e);
            return mix(-4.f, touch, e);
        };
        deck(p, f, -19.f, 19.f);
        dot(p, -19.f, f(-19.f)), dot(p, 19.f, f(19.f));
        if (!p.tiny) rolling(p, f, mix(-17.f, 17.f, u));
        break;
    }
    case Id::Snap: {
        p.rect(-60.f, -60.f, 60.f, 60.f, kGround);
        const P v[4] = {{2.f, -8.f}, {18.f, -8.f}, {18.f, 6.f}, {2.f, 6.f}};
        p.shape({v[0], v[1], v[2], v[3]}, kConcrete);
        const float e = ease((s - 1.f) / 0.4f), x = p.tiny || s > 1.f ? mix(-3.f, 2.f, p.tiny ? 1.f : e) : mix(-16.f, -3.f, ease(s)), y = p.tiny || s > 1.f ? mix(3.5f, 6.f, p.tiny ? 1.f : e) : 3.5f;
        street(p, {{x - 26.f, y}, {x, y}}, 2.6f);
        dot(p, x, y), p.ring(2.f, 6.f, 1.9f, 0.4f, kYellow);
        hand(p, x + 0.6f, y + 0.6f);
        break;
    }
    case Id::Move: {
        p.rect(-60.f, -60.f, 60.f, 60.f, kGround);
        const float d = p.tiny ? 0.f : 4.f * (w - 0.5f);
        const Pen q = p.in(d, 0.f, 0.f);
        q.line(0.f, 0.f, 8.f, 0.f, 0.6f, IM_COL32(226, 88, 76, 255)), q.shape({{8.f, -1.3f}, {10.5f, 0.f}, {8.f, 1.3f}}, IM_COL32(226, 88, 76, 255));
        q.line(0.f, 0.f, 0.f, -5.f, 0.6f, kSel), q.shape({{-1.3f, -5.f}, {0.f, -7.5f}, {1.3f, -5.f}}, kSel);
        q.line(0.f, 0.f, -4.f, 4.f, 0.6f, kBlue), q.shape({{-5.f, 3.2f}, {-5.6f, 5.6f}, {-3.2f, 5.f}}, kBlue);
        dot(q, 0.f, 0.f);
        break;
    }
    case Id::Length: case Id::Radius: case Id::Turn: {
        std::vector<P> v;
        float l = p.tiny ? 30.f : id == Id::Length ? mix(10.f, 36.f, w) : 32.f, bend = 0.f, ang = 0.f;
        if (id == Id::Radius) bend = p.tiny ? -0.045f : mix(0.f, -0.055f, w);
        if (id == Id::Turn) ang = p.tiny ? -0.4f : mix(0.3f, -0.6f, w);
        float x = -17.f, y = id == Id::Radius ? 8.f : 4.f;
        for (int i = 0; i <= 32; ++i) {
            v.push_back({x, y});
            x += std::cos(ang) * l / 32.f, y += std::sin(ang) * l / 32.f, ang += bend * l / 32.f;
        }
        street(p, v);
        picked(p, v);
        if (id == Id::Length) std::snprintf(b, sizeof b, "%.0f m", static_cast<double>(l * 2.f)), tag(p, 0.f, -5.f, b, kSel);
        if (id == Id::Radius) {
            if (bend > -0.004f) std::snprintf(b, sizeof b, "0");
            else std::snprintf(b, sizeof b, "%.0f m", static_cast<double>(-1.f / bend * 2.f));
            tag(p, -2.f, -6.f, b, kSel);
        }
        if (id == Id::Turn) std::snprintf(b, sizeof b, "%.0f°", static_cast<double>(-ang * 57.3f)), tag(p, -8.f, -8.f, b, kSel);
        if (!p.tiny) drive(p, beside(v, 1.75f), u, kCarA);
        break;
    }
    case Id::Grade: case Id::DeltaH: case Id::EvenGrade: {
        ground(p, [](float) { return 8.f; });
        const float h = p.tiny ? 8.f : id == Id::EvenGrade ? 8.f : 9.f * w, e = p.tiny ? 1.f : k;
        const auto f = [&](float x) {
            const float q = clamp01((x + 19.f) / 38.f);
            if (id == Id::Grade) return 7.4f - h * q * q;                       // (the slope grows towards its end)
            if (id == Id::DeltaH) return 7.4f - h * q * q * (3.f - 2.f * q);    // (level at both ends)
            return 7.4f - h * q - (1.f - e) * 1.7f * std::sin(q * 5.f * kPi);
        };
        deck(p, f, -19.f, 19.f);
        dot(p, -19.f, f(-19.f)), dot(p, 19.f, f(19.f));
        if (id == Id::DeltaH) {
            p.dash(-19.f, 7.4f, 22.f, 7.4f, 0.2f, 0.8f, 0.7f, kPaint), bars(p, 21.8f, 7.4f, 7.4f - h, kSel);
            std::snprintf(b, sizeof b, "%.1f m", static_cast<double>(h * 0.5f)), tag(p, 16.f, 10.5f, b, kSel);
        }
        if (id == Id::Grade) std::snprintf(b, sizeof b, "%.0f %%", static_cast<double>(h * 1.2f)), tag(p, 12.f, 3.f - h, b, kSel);
        rolling(p, f, p.tiny ? 0.f : mix(-17.f, 17.f, u));
        break;
    }
    case Id::Cant: { // cut across
        p.rect(-60.f, -60.f, 60.f, 60.f, kSky);
        p.rect(-60.f, 6.f, 60.f, 60.f, kEarth);
        const float a = p.tiny ? -0.22f : mix(0.f, -0.26f, w);
        const Pen q = p.in(0.f, 5.f, a);
        q.rect(-14.f, 0.f, 14.f, 5.f, kEarth), q.rect(-14.f, -0.5f, 14.f, 0.7f, kRoad), q.rect(-0.2f, -0.6f, 0.2f, -0.3f, kPaint);
        const Pen c = q.in(5.f, -0.5f, 0.f);
        c.rect(-2.6f, -4.2f, 2.6f, -0.6f, kCarA), c.rect(-2.1f, -3.8f, 2.1f, -2.4f, IM_COL32(40, 50, 60, 255));
        c.rect(-2.4f, -0.9f, -1.5f, 0.f, IM_COL32(20, 20, 22, 255)), c.rect(1.5f, -0.9f, 2.4f, 0.f, IM_COL32(20, 20, 22, 255));
        std::snprintf(b, sizeof b, "%.0f %%", static_cast<double>(-a * 40.f)), tag(p, -10.f, -6.f, b, kSel);
        break;
    }
    case Id::Skew: {
        const float d = p.tiny ? 4.f : 7.f * (w - 0.5f);
        p.shape({{-15.f - d, -5.4f}, {15.f + d, -5.4f}, {15.f - d, 5.4f}, {-15.f + d, 5.4f}}, kWalk);
        p.shape({{-15.f - d * 0.65f, -3.5f}, {15.f + d * 0.65f, -3.5f}, {15.f - d * 0.65f, 3.5f}, {-15.f + d * 0.65f, 3.5f}}, kRoad);
        p.dash(-14.f, 0.f, 14.f, 0.f, 0.28f, 2.f, 1.6f, kPaint);
        p.line(-15.f - d, -5.4f, -15.f + d, 5.4f, 0.6f, kSel), p.line(15.f + d, -5.4f, 15.f - d, 5.4f, 0.6f, kSel);
        break;
    }
    case Id::Mirror: case Id::GroupMirror: case Id::Reverse: {
        // what is on one side (a wide pavement with trees) changes to the other
        const int n = id == Id::GroupMirror ? 3 : 1;
        for (int i = 0; i < n; ++i) {
            const float dy = n == 1 ? 0.f : -9.f + 9.f * static_cast<float>(i), z = n == 1 ? 1.f : 0.62f;
            const float e = p.tiny ? 1.f : ease(k), m = std::cos(e * kPi);
            Pen q = p.in(0.f, dy, 0.f);
            const float side = id == Id::Reverse ? 1.f : m;
            if (id == Id::Reverse) q = q.in(0.f, 0.f, e * kPi);
            const float x0 = id == Id::Reverse ? -18.f : -30.f, x1 = -x0;
            q.rect(x0, -5.f * z * side, x1, 5.5f * z * side, kWalk), q.rect(x0, -3.f * z, x1, 3.f * z, kRoad);
            q.dash(x0, 0.f, x1, 0.f, 0.26f, 2.f, 1.6f, kPaint);
            for (int j = 0; j < 5; ++j) tree(q, -16.f + 8.f * static_cast<float>(j), 5.f * z * side, 1.4f * z);
            if (id == Id::Reverse) picked(q, {{x0 + 1.f, 0.f}, {x1 - 1.f, 0.f}});
        }
        break;
    }
    case Id::Complete: {
        std::vector<P> v;
        bez(v, {-10.f, 7.f}, {2.f, 7.f}, {-2.f, -6.f}, {10.f, -6.f}, 28);
        street(p, {{-30.f, 7.f}, {-10.f, 7.f}}), street(p, {{10.f, -6.f}, {30.f, -6.f}});
        if (k > 0.f) {
            const auto d = part(v, 0.f, p.tiny ? 1.f : ease((s - 1.f) / 0.9f));
            street(p.dim(s < 4.7f ? 1.f : k), d);
            picked(p.dim(k), d);
        }
        dot(p, -10.f, 7.f), dot(p, 10.f, -6.f);
        break;
    }
    case Id::Split: case Id::CutClick: case Id::Join: {
        const int n = id == Id::Split ? 3 : 2;
        const float g = 0.9f * (id == Id::Join ? (p.tiny ? 0.5f : 1.f - k) : p.tiny ? 1.f : k);
        for (int i = 0; i < n; ++i) {
            const float x0 = mix(-20.f, 20.f, static_cast<float>(i) / static_cast<float>(n)), x1 = mix(-20.f, 20.f, static_cast<float>(i + 1) / static_cast<float>(n));
            const std::vector<P> v{{x0 + (i ? g : 0.f), 0.f}, {x1 - (i + 1 < n ? g : 0.f), 0.f}};
            street(p, v), picked(p.dim(0.9f), v, 1.f, i % 2 ? kYellow : kSel);
        }
        if (id == Id::Join) p.dim(k).way({{-20.f, 0.f}, {20.f, 0.f}}, 0.5f, kSel);
        if (id == Id::CutClick) hand(p, 0.f, 0.5f, s - 0.9f);
        if (id != Id::Join && !p.tiny)
            for (int i = 1; i < n; ++i) p.dim(k).dash(mix(-20.f, 20.f, static_cast<float>(i) / static_cast<float>(n)), -9.f, mix(-20.f, 20.f, static_cast<float>(i) / static_cast<float>(n)), 9.f, 0.4f, 1.2f, 0.8f, kPaint);
        break;
    }
    case Id::GroundCut: { // cut across: the ground takes the street's shape
        const float e = p.tiny ? 1.f : k;
        ground(p, [&](float x) {
            const float a = std::fabs(x), hill = 1.5f + 2.f * std::sin(x * 0.25f);
            return mix(hill, a < 9.f ? 4.4f : mix(4.4f, hill, ease((a - 9.f) / 6.f)), e);
        });
        p.rect(-9.f, 3.4f, 9.f, 4.3f, kWalk), p.rect(-6.f, 3.7f, 6.f, 4.5f, kRoad);
        break;
    }
    case Id::Prev: case Id::Next: {
        const auto v = bow({-30.f, 6.f}, {30.f, 6.f}, -9.f);
        street(p, v);
        const bool nx = id == Id::Next;
        const float a = p.tiny ? (nx ? 1.f : 0.f) : nx ? k : 1.f - k;
        for (int i = 0; i < 3; ++i) {
            const auto q = part(v, 0.05f + 0.3f * static_cast<float>(i), 0.33f + 0.3f * static_cast<float>(i));
            const float lit = i == (nx ? 1 : 0) + (nx ? 0 : 0) ? 0.f : 0.f;
            (void)lit;
            const float on = nx ? (i == 1 ? 1.f - a : i == 2 ? a : 0.f) : (i == 1 ? a : i == 0 ? 1.f - a : 0.f);
            p.dim(0.35f).way(q, 0.35f, kPaint);
            picked(p, q, on);
        }
        break;
    }
    case Id::AlignStart: case Id::AlignEnd: {
        const bool end = id == Id::AlignEnd;
        const float e = p.tiny ? 0.9f : k, m = end ? -1.f : 1.f;
        const auto pt = [&](float x, float y) { return P{x * m, y}; };
        street(p, {pt(-30.f, 0.f), pt(-6.f, 0.f)});
        std::vector<P> v{pt(mix(-3.f, -6.f, e), mix(4.5f, 0.f, e)), pt(20.f, mix(-7.f, 0.f, e))};
        street(p, v);
        if (end) std::reverse(v.begin(), v.end());
        picked(p, v);
        p.dim(1.f - e).ring(-5.f * m, 2.f, 4.f, 0.4f, IM_COL32(236, 72, 60, 255));
        break;
    }
    default: break;
    }
}

// a street of so many lanes each way, straight through the picture
void lanes(const Pen& p, float top, float bottom, float mid, bool two) {
    p.rect(-60.f, top - 2.f, 60.f, bottom + 2.f, kWalk), p.rect(-60.f, top - 0.25f, 60.f, bottom + 0.25f, kKerb), p.rect(-60.f, top, 60.f, bottom, kRoad);
    for (float y = mid - 3.5f; y > top + 1.f; y -= 3.5f) p.dash(-30.f, y, 30.f, y, 0.26f, 2.f, 1.6f, kPaint);
    for (float y = mid + 3.5f; y < bottom - 1.f; y += 3.5f) p.dash(-30.f, y, 30.f, y, 0.26f, 2.f, 1.6f, kPaint);
    if (two) p.line(-30.f, mid, 30.f, mid, 0.3f, kYellow);
    else p.dash(-30.f, mid, 30.f, mid, 0.26f, 2.f, 1.6f, kPaint);
}

void film_street(const Pen& p, Id id, float t) {
    const float k = p.tiny ? 1.f : on_off(t), s = std::fmod(t, 5.f), u = frac(t / 3.2f), go = mix(-28.f, 28.f, u), go2 = mix(-28.f, 28.f, frac(u + 0.5f));
    const std::vector<P> flat{{-30.f, 0.f}, {30.f, 0.f}};
    switch (id) {
    case Id::OneWay: case Id::WayBack: case Id::TwoWay: {
        lanes(p, -3.5f, 3.5f, 0.f, false);
        const bool a = id == Id::OneWay || (id == Id::WayBack && k < 0.5f), top = id == Id::TwoWay ? k < 0.5f : a; // top lane ahead?
        const bool low = id == Id::TwoWay ? true : a;
        if (id == Id::OneWay && k < 0.5f) {
            car(p, go, 1.75f, 0.f, kCarA), car(p, -go, -1.75f, kPi, kCarB);
            break;
        }
        const Pen q = p;
        for (const float x : {-14.f, 0.f, 14.f}) {
            arrow(q, x, -1.75f, top ? 0.f : kPi, 1, id == Id::TwoWay && !top ? kYellow : kPaint, p.tiny ? 1.5f : 0.9f);
            arrow(q, x, 1.75f, low ? 0.f : kPi, 1, kPaint, p.tiny ? 1.5f : 0.9f);
        }
        if (!p.tiny) car(p, low ? go : -go, 1.75f, low ? 0.f : kPi, kCarA), car(p, top ? go2 : -go2, -1.75f, top ? 0.f : kPi, kCarB);
        break;
    }
    case Id::LaneMoreL: case Id::LaneMoreR: case Id::LaneLessL: case Id::LaneLessR: {
        const bool more = id == Id::LaneMoreL || id == Id::LaneMoreR, left = id == Id::LaneMoreL || id == Id::LaneLessL;
        const float e = 3.5f * (more ? k : p.tiny ? 0.f : 1.f - k), top = -3.5f - (left ? e : 0.f), bot = 3.5f + (left ? 0.f : e);
        lanes(p, top, bot, 0.f, false);
        const float y = left ? -5.25f : 5.25f;
        const Pen q = p.dim(p.tiny ? 1.f : more ? k : 1.f - k * 0.f);
        const ImU32 v = more ? kSel : IM_COL32(236, 96, 80, 255);
        if (more && !p.tiny) p.dim(0.35f * k).rect(-60.f, y - 1.7f, 60.f, y + 1.7f, kSel);
        const float my = more ? y : left ? -5.6f : 5.6f, z = p.tiny ? 1.7f : 1.f;
        q.rect(-2.f * z, my - 0.45f * z, 2.f * z, my + 0.45f * z, v);
        if (more) q.rect(-0.45f * z, my - 2.f * z, 0.45f * z, my + 2.f * z, v);
        arrow(p, 14.f, -1.75f, 0.f, 1), arrow(p, 14.f, 1.75f, 0.f, 1);
        if (!p.tiny) car(p, go, 1.75f, 0.f, kCarA), car(p, go2, -1.75f, 0.f, kCarB);
        break;
    }
    case Id::Smooth: { // from narrow to wide, all at once or little by little
        const float a = mix(0.4f, 11.f, k);
        for (int j = 0; j < 2; ++j) {
            const float z = j ? 0.f : 2.f;
            p.shape({{-60.f, -3.f - z}, {-a, -3.f - z}, {a, -7.f - z}, {60.f, -7.f - z}, {60.f, 7.f + z}, {a, 7.f + z}, {-a, 3.f + z}, {-60.f, 3.f + z}}, j ? kRoad : kWalk);
        }
        p.dash(-30.f, 0.f, 30.f, 0.f, 0.28f, 2.f, 1.6f, kPaint);
        if (!p.tiny) {
            const auto w = std::vector<P>{{-30.f, 1.5f}, {-a, 1.5f}, {a, 4.6f}, {30.f, 4.6f}};
            drive(p, w, u, kCarA);
        }
        break;
    }
    case Id::CopyKind: case Id::PutKind: case Id::ClickKind: case Id::WholeRoad: case Id::PickBeside: {
        const bool whole = id == Id::WholeRoad, side = id == Id::PickBeside;
        if (whole) {
            for (const float x : {-10.f, 10.f}) street(p, {{x, -30.f}, {x, 30.f}}, 2.2f);
            street(p, flat);
            picked(p, {{-7.f, 0.f}, {7.f, 0.f}}, 1.f - k), picked(p, {{-23.f, 0.f}, {23.f, 0.f}}, k);
            break;
        }
        if (side) {
            street(p, {{-30.f, -6.f}, {30.f, -6.f}}, 2.6f), street(p, {{-30.f, 6.f}, {30.f, 6.f}}, 2.6f);
            p.line(-30.f, -0.7f, 30.f, -0.7f, 0.35f, kConcrete), p.line(-30.f, 0.7f, 30.f, 0.7f, 0.35f, kConcrete);
            picked(p, {{-20.f, -6.f}, {20.f, -6.f}});
            picked(p, {{-20.f, 0.f}, {20.f, 0.f}}, k), picked(p, {{-20.f, 6.f}, {20.f, 6.f}}, k);
            break;
        }
        const ImU32 kind = IM_COL32(140, 84, 66, 255);
        street(p, {{-30.f, -6.5f}, {30.f, -6.5f}}, 2.8f, true, true, kind);
        street(p, {{-30.f, 6.5f}, {30.f, 6.5f}}, 2.8f, true, true, id == Id::CopyKind ? kRoad : blend(kRoad, kind, k));
        if (id == Id::CopyKind) p.dim(p.tiny ? 1.f : k).way({{-22.f, -10.6f}, {22.f, -10.6f}, {22.f, -2.4f}, {-22.f, -2.4f}}, 0.6f, kSel, true), hand(p, 2.f, -6.f, s - 0.9f);
        else {
            p.line(0.f, -4.f, 0.f, 2.6f, 0.6f, kSel), p.shape({{-1.6f, 2.2f}, {1.6f, 2.2f}, {0.f, 4.8f}}, kSel);
            if (id == Id::ClickKind) hand(p, 8.f, 6.5f, s - 0.9f);
        }
        break;
    }
    case Id::Straighten: street(p, bow({-21.f, 0.f}, {21.f, 0.f}, p.tiny ? 0.f : -8.f * (1.f - k))); if (p.tiny) p.dim(0.8f).way(bow({-21.f, 0.f}, {21.f, 0.f}, -9.f), 0.5f, kSel); dot(p, -21.f, 0.f), dot(p, 21.f, 0.f); break;
    case Id::Bay: {
        const float d = 3.2f * k;
        p.rect(-60.f, -5.5f, 60.f, 6.5f + d * 0.6f, kWalk), p.rect(-60.f, -3.5f, 60.f, 3.5f, kRoad);
        p.shape({{-13.f, 3.4f}, {-8.f, 3.4f + d}, {8.f, 3.4f + d}, {13.f, 3.4f}}, kRoad);
        p.dash(-30.f, 0.f, 30.f, 0.f, 0.28f, 2.f, 1.6f, kPaint), p.dim(k).dash(-12.f, 3.5f, 12.f, 3.5f, 0.26f, 1.f, 0.8f, kPaint);
        const float x = p.tiny ? 0.f : s < 2.f ? mix(-34.f, 0.f, ease(s / 2.f)) : s < 3.6f ? 0.f : mix(0.f, 40.f, ease((s - 3.6f) / 1.4f));
        const float in = 1.f - ease((std::fabs(x) - 5.f) / 9.f);
        car(p, x, mix(1.8f, 1.8f + d, in), 0.f, kBus, true);
        if (!p.tiny) car(p, go, -1.75f, 0.f, kCarB), ped(p, 3.f, 8.f), ped(p, 5.f, 7.8f, kCarA);
        break;
    }
    case Id::TurnLane: {
        street(p, {{14.f, -30.f}, {14.f, 30.f}});
        p.rect(-60.f, -5.5f, 10.f, 5.5f + 3.f * k, kWalk), p.rect(-60.f, -3.5f, 60.f, 3.5f, kRoad);
        p.shape({{-16.f, 3.4f}, {-9.f, 3.4f + 3.3f * k}, {11.f, 3.4f + 3.3f * k}, {11.f, 3.4f}}, kRoad);
        p.dash(-30.f, 0.f, 9.f, 0.f, 0.28f, 2.f, 1.6f, kPaint), p.dim(k).line(-9.f, 3.5f, 9.f, 3.5f, 0.28f, kPaint);
        arrow(p.dim(k), 0.f, 5.1f, 0.f, 4, kPaint, p.tiny ? 1.4f : 0.9f), arrow(p, 0.f, 1.75f, 0.f, 1);
        if (!p.tiny) drive(p, {{-30.f, 1.75f}, {-15.f, 1.75f}, {-8.f, 5.f}, {9.f, 5.f}, {12.f, 8.f}, {12.3f, 30.f}}, u, kCarA), car(p, go2, 1.75f, 0.f, kCarB);
        break;
    }
    case Id::MedianThrough: {
        Cross c;
        c.hx = 6.5f;
        cross(p, c);
        const float x = mix(8.f, 0.f, k);
        for (const int i : {0, 2}) arm(p, i).rect(x, -1.1f, 60.f, 1.1f, kKerb), arm(p, i).rect(x, -0.75f, 60.f, 0.75f, kLeaf);
        if (!p.tiny) drive(p, route(c, 2, 0, 4.f, 4.f), u, kCarA), drive(p, route(c, 0, 2, 4.f, 4.f), frac(u + 0.4f), kCarC), drive(p, route(c, 1, 0, 1.75f, 4.f), frac(u + 0.7f), kCarB);
        break;
    }
    case Id::WalkBars: case Id::WalkRaised: case Id::WalkDots: case Id::WalkDrops: case Id::HumpLong: case Id::HumpRubber: case Id::Studs: case Id::Ditch: case Id::DropKerb: case Id::Hump: {
        street(p, flat);
        const Pen q = p.dim(k);
        const bool hump = id == Id::HumpLong || id == Id::Hump;
        if (id == Id::WalkRaised || hump) {
            const float h = id == Id::WalkRaised ? 2.6f : id == Id::HumpLong ? 2.4f : 1.8f;
            q.rect(-h, -3.5f, h, 3.5f, IM_COL32(150, 84, 66, 255));
            for (const float y : {-2.3f, 0.f, 2.3f}) q.shape({{-h, y - 0.7f}, {-h, y + 0.7f}, {-h + 1.3f, y}}, kPaint), q.shape({{h, y - 0.7f}, {h, y + 0.7f}, {h - 1.3f, y}}, kPaint);
        }
        if (id == Id::WalkBars || id == Id::WalkRaised) zebra(q, -1.4f, 3.5f, 1.f, 2.8f);
        if (id == Id::WalkDots)
            for (int j = 0; j < 6; ++j)
                for (const float x : {-1.8f, 1.3f}) q.rect(x, -3.2f + 1.15f * static_cast<float>(j), x + 0.6f, -2.6f + 1.15f * static_cast<float>(j), kPaint);
        if (id == Id::WalkDrops || id == Id::DropKerb || id == Id::WalkBars || id == Id::WalkDots)
            for (const float y : {-1.f, 1.f}) q.shape({{-2.f, 3.4f * y}, {2.f, 3.4f * y}, {1.3f, 5.f * y}, {-1.3f, 5.f * y}}, IM_COL32(214, 176, 84, 255));
        if (id == Id::HumpRubber) {
            for (int j = 0; j < 7; ++j) q.rect(-0.5f, -3.5f + static_cast<float>(j), 0.5f, -2.5f + static_cast<float>(j), j % 2 ? IM_COL32(28, 28, 30, 255) : kYellow);
            q.disc(0.f, -4.2f, 0.5f, kCarA), q.disc(0.f, 4.2f, 0.5f, kCarA);
        }
        if (id == Id::Studs)
            for (int j = 0; j < 6; ++j) q.disc(-0.5f, -2.9f + 1.16f * static_cast<float>(j), 0.38f, kYellow), q.disc(0.7f, -2.3f + 1.16f * static_cast<float>(j), 0.38f, kYellow);
        if (id == Id::Ditch) q.rect(-1.1f, -3.5f, 1.1f, 3.5f, IM_COL32(120, 118, 112, 255)), q.line(0.f, -3.5f, 0.f, 3.5f, 0.6f, IM_COL32(74, 104, 132, 255));
        if (p.tiny) break;
        if (hump || id == Id::HumpRubber || id == Id::Studs || id == Id::Ditch) {
            const float d = std::fabs(go);
            car(p, go + (d < 12.f ? go * -0.12f : 0.f), 1.75f, 0.f, kCarA);
        } else ped(p, 0.f, mix(-5.f, 5.f, frac(t / 3.f))), car(p, -9.f, 1.75f, 0.f, kCarA);
        break;
    }
    case Id::Mark: {
        street(p, flat, 4.f);
        const Pen q = p.dim(k);
        q.ring(0.f, 2.f, 1.6f, 0.35f, kPaint), q.line(-0.5f, 1.2f, -0.5f, 2.8f, 0.4f, kPaint), q.line(0.6f, 1.2f, 0.6f, 2.8f, 0.4f, kPaint);
        arrow(q, 7.f, 2.f, 0.f, 5), arrow(q, -7.f, -2.f, kPi, 1);
        hand(p, 0.5f, 2.f, s - 0.9f);
        break;
    }
    case Id::Sign: {
        ground(p, [](float) { return 8.f; });
        const Pen q = p.dim(k);
        q.line(0.f, 8.f, 0.f, -2.f, 0.6f, IM_COL32(190, 190, 194, 255));
        q.disc(0.f, -4.f, 4.2f, IM_COL32(214, 56, 48, 255)), q.disc(0.f, -4.f, 3.1f, kPaint);
        q.line(-1.f, -5.4f, -1.f, -2.6f, 0.6f, IM_COL32(24, 24, 26, 255)), q.ring(0.9f, -4.f, 1.05f, 0.6f, IM_COL32(24, 24, 26, 255));
        break;
    }
    case Id::Rail: {
        ground(p, [](float) { return 6.f; });
        const Pen q = p.dim(k);
        const ImU32 v = IM_COL32(206, 208, 212, 255);
        q.line(-11.f, -1.f, 11.f, -1.f, 0.5f, v), q.line(-11.f, 4.f, 11.f, 4.f, 0.4f, v);
        for (int i = -5; i <= 5; ++i) q.line(static_cast<float>(i) * 2.2f, -1.f, static_cast<float>(i) * 2.2f, std::abs(i) == 5 ? 6.f : 4.f, 0.35f, v);
        break;
    }
    case Id::DeadEnd: {
        const float r = p.tiny ? 7.f : mix(0.f, 7.f, k);
        street(p, {{-30.f, 0.f}, {8.f, 0.f}});
        p.disc(8.f, 0.f, (std::max)(5.4f, r + 1.9f), kWalk), p.disc(8.f, 0.f, (std::max)(3.5f, r), kRoad), p.rect(-20.f, -3.5f, 8.f, 3.5f, kRoad);
        p.dash(-24.f, 0.f, 0.f, 0.f, 0.28f, 2.f, 1.6f, kPaint);
        if (!p.tiny && k > 0.f) {
            std::vector<P> w{{-30.f, 1.75f}, {3.f, 2.6f}};
            for (int i = 0; i <= 14; ++i) w.push_back({8.f + std::cos(2.2f - 0.3f * static_cast<float>(i)) * 4.6f, std::sin(2.2f - 0.3f * static_cast<float>(i)) * 4.6f});
            w.push_back({-30.f, -1.75f});
            drive(p, w, u, kCarA);
        }
        break;
    }
    case Id::Drive: {
        street(p, flat);
        p.rect(-6.f, 9.f, 6.f, 20.f, IM_COL32(150, 92, 74, 255)), p.rect(-2.4f, 9.f, 2.4f, 10.f, IM_COL32(60, 60, 64, 255));
        p.dim(k).shape({{-3.2f, 3.4f}, {3.2f, 3.4f}, {2.4f, 5.f}, {2.4f, 9.f}, {-2.4f, 9.f}, {-2.4f, 5.f}}, kConcrete);
        if (!p.tiny) drive(p, {{-30.f, 1.75f}, {-4.f, 1.75f}, {-0.5f, 3.5f}, {0.f, 7.f}}, ease(u * 1.2f), kCarA);
        break;
    }
    case Id::Level: {
        street(p, flat);
        const float x = 0.f;
        p.rect(x - 2.2f, -30.f, x + 2.2f, 30.f, IM_COL32(112, 100, 88, 255));
        for (int i = -8; i <= 8; ++i) p.rect(x - 1.9f, static_cast<float>(i) * 1.8f - 0.3f, x + 1.9f, static_cast<float>(i) * 1.8f + 0.3f, IM_COL32(86, 66, 50, 255));
        p.line(x - 1.f, -30.f, x - 1.f, 30.f, 0.35f, IM_COL32(200, 206, 212, 255)), p.line(x + 1.f, -30.f, x + 1.f, 30.f, 0.35f, IM_COL32(200, 206, 212, 255));
        const float down = p.tiny ? 1.f : ease((s - 0.6f) / 0.7f) * (1.f - ease((s - 4.f) / 0.7f));
        for (const float d : {-1.f, 1.f}) {
            const Pen q = p.in(d * 4.f, d * -4.4f, d > 0 ? kPi * 0.5f * (1.f - down) + kPi * 0.5f * down - kPi * 0.5f * (1.f - down) : -kPi * 0.5f * down + kPi * (1.f - down));
            for (int i = 0; i < 5; ++i) q.rect(static_cast<float>(i) * 1.6f, -0.35f, static_cast<float>(i) * 1.6f + 1.6f, 0.35f, i % 2 ? kPaint : IM_COL32(214, 56, 48, 255));
            q.disc(0.f, 0.f, 0.7f, IM_COL32(40, 40, 44, 255));
        }
        if (!p.tiny) {
            const float y = mix(34.f, -40.f, clamp01((s - 1.6f) / 2.2f));
            p.rect(-1.7f, y - 9.f, 1.7f, y + 9.f, kBlue), p.rect(-1.2f, y - 8.f, 1.2f, y - 6.6f, IM_COL32(40, 50, 60, 255));
            car(p, s < 4.4f ? mix(-24.f, -8.f, ease(s)) : mix(-8.f, 28.f, ease((s - 4.4f) / 0.6f)), 1.75f, 0.f, kCarA);
        }
        break;
    }
    case Id::Metrobus: case Id::Station: case Id::BusLight: {
        lanes(p, -10.f, 10.f, 0.f, false);
        const float e = id == Id::Metrobus ? k : 1.f;
        p.dim(e).rect(-60.f, -3.5f, 60.f, 3.5f, kRed), p.dim(e).line(-60.f, -3.6f, 60.f, -3.6f, 0.5f, kKerb), p.dim(e).line(-60.f, 3.6f, 60.f, 3.6f, 0.5f, kKerb);
        if (id == Id::Station) p.dim(k).rect(-12.f, 3.7f, 12.f, 6.6f, kKerb), p.dim(k).rect(-10.f, 4.6f, 10.f, 6.2f, IM_COL32(230, 176, 62, 255));
        const float hold = p.tiny ? 0.f : s < 1.8f ? mix(-36.f, 0.f, ease(s / 1.8f)) : s < 3.2f ? 0.f : mix(0.f, 40.f, ease((s - 3.2f) / 1.6f));
        if (id == Id::BusLight) {
            p.rect(9.f, -10.f, 9.8f, 10.f, kPaint);
            const bool bar = s > 2.4f;
            p.dim(p.tiny ? 1.f : k).rect(12.f, -9.f, 16.f, -4.4f, IM_COL32(24, 24, 26, 255));
            if (bar || p.tiny) p.rect(13.7f, -8.4f, 14.3f, -5.f, kPaint);
            else p.rect(12.6f, -7.f, 15.4f, -6.4f, kPaint);
            car(p, p.tiny ? 0.f : bar ? mix(3.f, 40.f, ease((s - 2.4f) / 2.f)) : 3.f, 1.75f, 0.f, kBus, true), car(p, 5.f, 6.8f, 0.f, kCarB);
            break;
        }
        car(p, id == Id::Station ? hold : p.tiny ? 0.f : go, 1.75f, 0.f, kBus, true);
        if (id == Id::Station && !p.tiny) ped(p, -4.f, 5.4f), ped(p, 0.f, 5.4f, kCarA), ped(p, 4.f, 5.4f, kLeaf);
        if (!p.tiny) car(p, go2, 6.8f, 0.f, kCarA), car(p, -go2, -6.8f, kPi, kCarB);
        break;
    }
    case Id::Stop: case Id::OsmStops: {
        street(p, flat);
        for (int i = -1; i <= 1; ++i) {
            if (id == Id::Stop && i) continue;
            const Pen q = p.dim(id == Id::Stop || p.tiny ? k : ease((s - 1.f - 0.4f * static_cast<float>(i + 1)) / 0.4f)).in(static_cast<float>(i) * 13.f, i ? -6.f * 0.f + 5.6f : 5.6f, 0.f);
            q.rect(-3.f, -0.5f, 3.f, 1.4f, IM_COL32(70, 96, 128, 255)), q.rect(-2.7f, -0.2f, 2.7f, 1.1f, IM_COL32(150, 190, 220, 255));
            q.disc(4.2f, 0.f, 1.1f, kYellow), q.disc(4.2f, 0.f, 0.6f, kBlue);
        }
        const float x = p.tiny ? -1.f : s < 2.4f ? mix(-36.f, 0.f, ease(s / 2.4f)) : s < 3.6f ? 0.f : mix(0.f, 40.f, ease((s - 3.6f) / 1.4f));
        car(p, id == Id::Stop ? x : go, 1.75f, 0.f, kBus, true);
        if (!p.tiny && id == Id::Stop) ped(p, -1.f, 6.3f), ped(p, 1.f, 6.2f, kCarA);
        break;
    }
    case Id::LampRow:
        p.rect(-60.f, -60.f, 60.f, 60.f, IM_COL32(20, 26, 40, 90));
        street(p, flat);
        for (int i = 0; i < 5; ++i) lamp(p, -18.f + 9.f * static_cast<float>(i), 4.6f, -kPi * 0.5f, p.tiny ? 1.f : ease((s - 0.8f - 0.25f * static_cast<float>(i)) / 0.3f) * (1.f - ease((s - 4.7f) / 0.3f)));
        if (!p.tiny) car(p, go, -1.75f, 0.f, kCarA);
        break;
    case Id::Rise: case Id::Deck: case Id::Pillars: case Id::Under: {
        const float h = id == Id::Rise ? (p.tiny ? 8.f : 9.f * sway(t, 5.f)) : 8.f;
        const bool dig = id == Id::Under;
        const auto f = [&](float x) { return (dig ? 1.f : -1.f) * h * (1.f - ease((std::fabs(x) - 6.f) / 13.f)) + (dig ? -3.4f : 6.4f); };
        ground(p, [&](float) { return dig ? -3.f : 7.f; });
        if (dig) {
            p.dim(k * 0.75f).rect(-60.f, -3.f, 60.f, 60.f, kSky);
            for (float y = -1.f; y < 14.f; y += 3.f) p.dim(k * 0.5f).line(-30.f, y, 30.f, y, 0.15f, kLeaf);
            for (float x = -24.f; x < 25.f; x += 4.f) p.dim(k * 0.5f).line(x, -3.f, x, 14.f, 0.15f, kLeaf);
        }
        const float e = id == Id::Rise || id == Id::Pillars ? 1.f : k;
        if (!dig) p.dim(e).way(beside(graph(f, -20.f, 20.f), 1.2f), 1.3f, kConcrete);
        if (!dig)
            for (int i = -2; i <= 2; ++i) {
                const float x = static_cast<float>(i) * 5.f, y = f(x);
                if (y < 5.f) p.dim(id == Id::Rise ? 1.f : k).rect(x - 0.6f, y + 1.4f, x + 0.6f, 7.f, kConcrete);
            }
        deck(p.dim(dig ? k : 1.f), f, -24.f, 24.f);
        if (!dig || k > 0.5f) rolling(p, f, p.tiny ? 0.f : mix(-22.f, 22.f, u));
        break;
    }
    case Id::DrawCurve: case Id::DrawStraight: case Id::DrawCorner: case Id::DrawTwoCorners: {
        std::vector<P> v, dots;
        const float r = 5.f;
        if (id == Id::DrawStraight) v = {{-19.f, 6.f}, {19.f, -6.f}}, dots = v;
        else if (id == Id::DrawCurve) v = bow({-19.f, 7.f}, {19.f, 5.f}, -11.f), dots = {v.front(), v.back()};
        else if (id == Id::DrawCorner) {
            v = {{-19.f, 7.f}, {11.f - r, 7.f}}, bez(v, {11.f - r, 7.f}, {11.f - r * 0.45f, 7.f}, {11.f, 7.f - r * 0.45f}, {11.f, 7.f - r}), v.push_back({11.f, -11.f});
            dots = {{-19.f, 7.f}, {11.f, 7.f}, {11.f, -11.f}};
        } else {
            v = {{-19.f, 8.f}, {-4.f - r, 8.f}}, bez(v, {-4.f - r, 8.f}, {-4.f - r * 0.45f, 8.f}, {-4.f, 8.f - r * 0.45f}, {-4.f, 8.f - r}), v.push_back({-4.f, -7.f + r});
            bez(v, {-4.f, -7.f + r}, {-4.f, -7.f + r * 0.45f}, {-4.f + r * 0.45f, -7.f}, {-4.f + r, -7.f}), v.push_back({19.f, -7.f});
            dots = {{-19.f, 8.f}, {-4.f, 8.f}, {-4.f, -7.f}, {19.f, -7.f}};
        }
        const float g = p.tiny ? 1.f : ease(s / 3.f);
        if (g > 0.01f) street(p.dim(s > 4.7f && !p.tiny ? k : 1.f), part(v, 0.f, g, 40), 2.8f);
        const auto e = along(v, g);
        for (std::size_t i = 0; i < dots.size(); ++i)
            if (p.tiny || g >= static_cast<float>(i) / static_cast<float>(dots.size() - 1) - 0.02f) dot(p, dots[i].x, dots[i].y);
        hand(p, e.x + 0.4f, e.y + 0.4f, s - 3.f);
        break;
    }
    case Id::Parallel: case Id::StickBeside: {
        const auto v = bow({-24.f, 0.f}, {24.f, 0.f}, -6.f);
        const float d = id == Id::Parallel ? 9.5f : p.tiny ? 9.4f : mix(15.f, 9.4f, k);
        const Pen q = p.in(0.f, -2.f, 0.f);
        if (id == Id::Parallel) street(q.dim(k), beside(v, d), 2.6f);
        else street(q, k > 0.5f ? beside(v, d) : std::vector<P>{{-20.f, 14.f}, {20.f, 11.f}}, 2.6f);
        street(q, v, 2.8f);
        picked(q, id == Id::Parallel ? v : k > 0.5f ? beside(v, d) : std::vector<P>{{-20.f, 14.f}, {20.f, 11.f}});
        break;
    }
    case Id::ForkY: case Id::ForkR: case Id::ForkL: {
        const float e = p.tiny ? 1.f : k;
        const auto branch = [&](float y) {
            std::vector<P> v;
            bez(v, {-2.f, 0.f}, {7.f, 0.f}, {12.f, y * 0.7f}, {28.f, y * 1.25f});
            return part(v, 0.f, (std::max)(0.02f, e));
        };
        const auto a = branch(id == Id::ForkR ? 0.f : -11.f), b2 = branch(id == Id::ForkL ? 0.f : 11.f);
        for (const auto* v : {&a, &b2}) p.way(*v, 9.4f, kWalk);
        p.way({{-30.f, 0.f}, {-2.f, 0.f}}, 9.4f, kWalk);
        for (const auto* v : {&a, &b2}) p.way(*v, 5.8f, kRoad), dashes(p, *v, 0.26f, 2.f, 1.6f, kPaint);
        p.way({{-30.f, 0.f}, {-1.f, 0.f}}, 5.8f, kRoad), p.dash(-28.f, 0.f, -3.f, 0.f, 0.26f, 2.f, 1.6f, kPaint);
        hand(p, -1.f, 0.5f, s - 0.9f);
        if (!p.tiny && s > 1.8f) drive(p, a, u, kCarB), drive(p, b2, frac(u + 0.4f), kCarA);
        break;
    }
    case Id::Blocks: {
        const auto show = [&](int i) { return p.tiny ? 1.f : ease((s - 0.3f * static_cast<float>(i)) / 0.4f) * (1.f - ease((s - 4.7f) / 0.3f)); };
        for (int i = 0; i < 3; ++i) street(p.dim(show(i)), {{-22.f, -9.f + 9.f * static_cast<float>(i)}, {22.f, -9.f + 9.f * static_cast<float>(i)}}, 1.4f, true, false);
        for (int i = 0; i < 4; ++i) street(p.dim(show(i + 3)), {{-18.f + 12.f * static_cast<float>(i), -12.f}, {-18.f + 12.f * static_cast<float>(i), 12.f}}, 1.4f, true, false);
        for (int i = 0; i < 3; ++i) p.dim(show(3)).rect(-22.f, -10.4f + 9.f * static_cast<float>(i), 22.f, -7.6f + 9.f * static_cast<float>(i), kRoad);
        break;
    }
    case Id::Oval: {
        const auto oval = [](float a, float b2) {
            std::vector<P> v;
            for (int i = 0; i < 40; ++i) v.push_back({a * std::cos(static_cast<float>(i) * kPi / 20.f), b2 * std::sin(static_cast<float>(i) * kPi / 20.f)});
            return v;
        };
        street(p, flat, 2.8f), street(p, {{0.f, -30.f}, {0.f, 30.f}}, 2.8f);
        const Pen q = p.dim(k);
        q.shape(oval(16.5f, 11.f), kWalk), q.shape(oval(14.8f, 9.3f), kRoad), q.shape(oval(9.6f, 4.4f), kKerb), q.shape(oval(9.f, 3.8f), kLeaf);
        if (!p.tiny && k > 0.5f) {
            const float a = -t * 1.1f;
            for (int i = 0; i < 2; ++i) {
                const float g = a + kPi * static_cast<float>(i);
                car(p, 12.2f * std::cos(g), 6.8f * std::sin(g), std::atan2(-6.8f * std::cos(g), 12.2f * std::sin(g)), i ? kCarB : kCarA);
            }
        }
        break;
    }
    case Id::Wave: {
        for (const float x : {-14.f, 2.f, 18.f}) street(p, {{x, -30.f}, {x, 30.f}}, 2.2f, true, false);
        street(p, flat);
        const float x = p.tiny ? -6.f : mix(-32.f, 34.f, frac(t / 4.f));
        for (int i = 0; i < 3; ++i) {
            const float at = -14.f + 16.f * static_cast<float>(i);
            light(p, at - 4.f, -6.4f, p.tiny ? 2 : x > at - 13.f && x < at + 6.f ? 2 : 0);
        }
        p.dim(0.3f).rect(x - 7.f, -3.5f, x + 4.f, 3.5f, kSel);
        car(p, x, 1.75f, 0.f, kCarA), car(p, x - 6.f, 1.75f, 0.f, kCarB);
        break;
    }
    case Id::Compare: {
        const auto v = bow({-30.f, 5.f}, {30.f, 5.f}, -7.f);
        street(p, part(v, 0.f, 0.62f));
        const float e = p.tiny ? 1.f : ease(s / 3.f);
        p.way(part(v, 0.f, (std::min)(e, 0.62f)), 1.f, kSel);
        if (e > 0.62f) p.way(part(v, 0.62f, e), 1.f, IM_COL32(236, 72, 60, 255));
        break;
    }
    case Id::More: p.rect(-60.f, -60.f, 60.f, 60.f, kRoad); for (int i = -1; i <= 1; ++i) p.line(-8.f, 4.5f * static_cast<float>(i), 8.f, 4.5f * static_cast<float>(i), 0.7f, kPaint), p.disc(4.f * std::sin(t + static_cast<float>(i) * 2.f), 4.5f * static_cast<float>(i), 1.6f, kYellow); break;
    default: break;
    }
}

struct Hover {
    Id id = Id::None;
    std::string name, text;
    ImVec2 a{}, b{};
    int frame = -10;
    double since = 0.0;
};
Hover g_hover;

ImVec2 icon_size() {
    const float h = ImGui::GetFrameHeight() - 2.f;
    return ImVec2(std::floor(h * 1.5f), h);
}
void icon_at(ImDrawList* dl, const ImVec2& a, Id id) {
    const ImVec2 z = icon_size();
    scene(dl, a, ImVec2(a.x + z.x, a.y + z.y), id, 3.f, true, ImGui::GetStyle().Alpha);
}
void clipped_text(ImDrawList* dl, const ImVec2& at, float right, const char* s) {
    const float h = ImGui::GetTextLineHeight();
    dl->PushClipRect(ImVec2(at.x, at.y - 2.f), ImVec2(right, at.y + h + 4.f), true);
    dl->AddText(at, ImGui::GetColorU32(ImGuiCol_Text), s, ImGui::FindRenderedTextEnd(s));
    dl->PopClipRect();
}

} // namespace

void scene(ImDrawList* dl, const ImVec2& a, const ImVec2& b, Id id, float t, bool tiny, float alpha, ImU32 back) {
    if (id <= Id::None || id >= Id::Count) return;
    Pen p;
    p.dl = dl, p.tiny = tiny, p.al = alpha;
    const Look l = tiny ? look(id) : Look{0.f, 0.f, kW};
    p.s = tiny ? (b.x - a.x) / l.w : (std::max)((b.x - a.x) / kW, (b.y - a.y) / kH);
    p.o = ImVec2(0.5f * (a.x + b.x) - l.x * p.s, 0.5f * (a.y + b.y) - l.y * p.s);
    dl->PushClipRect(a, b, true);
    dl->AddRectFilled(a, b, p.col(kGround));
    if (id == Id::Materials || id < Id::Stick || id == Id::CrossClick || id == Id::CrossTouch || id == Id::Zone) film_junction(p, id, t);
    else if (id < Id::OneWay || id == Id::Reverse || id == Id::Join || id == Id::CutClick || id == Id::EvenGrade || id == Id::OnGround) film_spline(p, id, t);
    else film_street(p, id, t);
    dl->PopClipRect();
    if (back) { // the corners: the panel's colour over them, a clip is always square
        const float r = 7.f;
        for (int i = 0; i < 4; ++i) {
            const float x = i == 0 || i == 3 ? a.x : b.x, y = i < 2 ? a.y : b.y, sx = i == 0 || i == 3 ? 1.f : -1.f, sy = i < 2 ? 1.f : -1.f;
            dl->PathLineTo(ImVec2(x - sx, y - sy));
            for (int j = 0; j <= 6; ++j) {
                const float g = static_cast<float>(j) / 6.f * kPi * 0.5f;
                dl->PathLineTo(ImVec2(x + sx * (r - r * std::sin(g)) - (j == 6 ? sx : 0.f), y + sy * (r - r * std::cos(g)) - (j == 0 ? sy : 0.f)));
            }
            dl->PathFillConcave(back);
        }
        return;
    }
    dl->AddRect(a, b, p.col(IM_COL32(20, 17, 15, 255)), tiny ? 3.f : 6.f, 0, tiny ? 1.f : 1.5f);
}

void icon(Id id) {
    const ImVec2 a = ImGui::GetCursorScreenPos(), z = icon_size();
    icon_at(ImGui::GetWindowDrawList(), ImVec2(a.x, a.y + 1.f), id);
    ImGui::Dummy(ImVec2(z.x, ImGui::GetFrameHeight()));
    ImGui::SameLine(0.f, 8.f);
}
void gap() {
    ImGui::Dummy(ImVec2(icon_size().x, ImGui::GetFrameHeight()));
    ImGui::SameLine(0.f, 8.f);
}

void hover(Id id, const char* name, const char* text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    const int fr = ImGui::GetFrameCount();
    if (g_hover.id != id || fr - g_hover.frame > 1) {
        // (from one option to the next, the card stays; after a while away, it waits a moment again)
        const bool shown = fr - g_hover.frame < 15 && ImGui::GetTime() - g_hover.since > 0.3;
        g_hover.since = ImGui::GetTime() - (shown ? 0.3 : 0.0);
    }
    g_hover.id = id, g_hover.frame = fr;
    g_hover.name.assign(name, static_cast<std::size_t>(ImGui::FindRenderedTextEnd(name) - name));
    g_hover.text = text ? text : "";
    // (the texts written for a tooltip break their lines by hand: the card has a width of its own)
    for (std::size_t i = 1; i < g_hover.text.size(); ++i)
        if (g_hover.text[i] == '\n' && g_hover.text[i - 1] != '.' && g_hover.text[i - 1] != ':') g_hover.text[i] = ' ';
    g_hover.a = ImGui::GetItemRectMin(), g_hover.b = ImGui::GetItemRectMax();
}

bool check(Id id, const char* label, bool* v, const char* text) {
    const float h = ImGui::GetFrameHeight(), w = (std::max)(60.f, ImGui::GetContentRegionAvail().x);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    const bool hit = ImGui::InvisibleButton("##opt", ImVec2(w, h));
    const ImGuiID kid = ImGui::GetID("##knob");
    ImGui::PopID();
    if (hit) *v = !*v;
    hover(id, label, text);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(a.x - 3.f, a.y - 1.f), ImVec2(a.x + w, a.y + h + 1.f), ImGui::GetColorU32(theme::rgb(theme::surface_hi, 0.7f)), 6.f);
    icon_at(dl, ImVec2(a.x, a.y + 1.f), id);
    const float sw = 30.f, sh = 16.f, tx = a.x + icon_size().x + 8.f;
    clipped_text(dl, ImVec2(tx, a.y + (h - ImGui::GetTextLineHeight()) * 0.5f), a.x + w - sw - 8.f, label);
    ImGuiStorage* stg = ImGui::GetStateStorage();
    const float goal = *v ? 1.f : 0.f;
    float k = stg->GetFloat(kid, goal);
    k += (goal - k) * (std::min)(1.f, ImGui::GetIO().DeltaTime * 18.f);
    if (std::fabs(goal - k) < 0.01f) k = goal;
    stg->SetFloat(kid, k);
    const ImVec2 s(a.x + w - sw - 2.f, a.y + (h - sh) * 0.5f);
    const ImVec4 off = theme::rgb(theme::line), on = theme::rgb(theme::accent);
    dl->AddRectFilled(s, ImVec2(s.x + sw, s.y + sh), ImGui::GetColorU32(ImVec4(mix(off.x, on.x, k), mix(off.y, on.y, k), mix(off.z, on.z, k), 1.f)), sh * 0.5f);
    const float r = sh * 0.5f - 2.f;
    dl->AddCircleFilled(ImVec2(s.x + 2.f + r + (sw - 4.f - 2.f * r) * k, s.y + sh * 0.5f), r, ImGui::GetColorU32(theme::rgb(k > 0.5f ? theme::crust : theme::muted)), 20);
    return hit;
}

bool button(Id id, const char* label, const ImVec2& size, const char* text, bool lit) {
    ImGui::PushID(label);
    if (lit) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const ImVec2 z = icon_size();
    float w = size.x == 0.f ? z.x + 26.f + ImGui::CalcTextSize(label, nullptr, true).x : size.x;
    const bool hit = ImGui::Button("##b", ImVec2(w, size.y));
    if (lit) ImGui::PopStyleColor();
    ImGui::PopID();
    hover(id, label, text);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    icon_at(dl, ImVec2(a.x + 4.f, 0.5f * (a.y + b.y - z.y)), id);
    clipped_text(dl, ImVec2(a.x + z.x + 11.f, 0.5f * (a.y + b.y - ImGui::GetTextLineHeight())), b.x - 4.f, label);
    return hit;
}

bool combo(Id id, const char* label, int* v, const char* const* names, const Id* ids, int n, const char* text) {
    *v = (std::clamp)(*v, 0, n - 1);
    const Id now = ids ? ids[*v] : id;
    icon(now);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::PushID(label);
    bool hit = false;
    const bool open = ImGui::BeginCombo("##c", names[*v], ImGuiComboFlags_HeightLarge);
    if (!open) hover(now, label, text);
    if (open) {
        for (int i = 0; i < n; ++i) {
            ImGui::PushID(i);
            if (ids) icon(ids[i]);
            if (ImGui::Selectable(names[i], i == *v, 0, ImVec2(0.f, ids ? ImGui::GetFrameHeight() : 0.f))) hit = i != *v, *v = i;
            hover(ids ? ids[i] : id, names[i], text);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
    return hit;
}

bool header(Id id, const char* label, ImGuiTreeNodeFlags flags) {
    const bool open = ImGui::CollapsingHeader(label, flags);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), z = icon_size();
    icon_at(ImGui::GetWindowDrawList(), ImVec2(b.x - z.x - 5.f, 0.5f * (a.y + b.y - z.y)), id);
    return open;
}

void draw(const ImVec2& pos, const ImVec2& size) {
    if (g_hover.id == Id::None || ImGui::GetFrameCount() - g_hover.frame > 1 || ImGui::GetTime() - g_hover.since < 0.25) return;
    const float w = size.x - 16.f, pad = 10.f, pic = w - 2.f * pad;
    const float tall = pic * kH / kW;
    const ImVec2 ts = g_hover.text.empty() ? ImVec2(0.f, 0.f) : ImGui::CalcTextSize(g_hover.text.c_str(), nullptr, false, pic);
    const float h = pad * 2.f + tall + 8.f + ImGui::CalcTextSize(g_hover.name.c_str(), nullptr, false, pic).y + (ts.y > 0.f ? ts.y + 6.f : 0.f);
    // at the inspector's top; when the option is in the inspector itself, at the end that leaves it in sight
    ImVec2 at(pos.x + 8.f, pos.y + 8.f);
    const bool inside = g_hover.b.x > pos.x && g_hover.a.x < pos.x + size.x;
    if (inside) {
        const float low = pos.y + size.y - h - 8.f;
        if (g_hover.b.y + 6.f < low) at.y = low;
        else if (g_hover.a.y - 6.f < at.y + h) at.x = pos.x - w - 8.f, at.y = (std::clamp)(g_hover.a.y - h * 0.5f, pos.y + 8.f, (std::max)(pos.y + 8.f, low));
    }
    ImGui::SetNextWindowPos(at);
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::SetNextWindowBgAlpha(1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 6.f));
    ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(theme::accent, 0.75f));
    if (ImGui::Begin("##option_demo", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        const ImVec2 a = ImGui::GetCursorScreenPos();
        scene(ImGui::GetWindowDrawList(), a, ImVec2(a.x + pic, a.y + tall), g_hover.id, static_cast<float>(ImGui::GetTime() - g_hover.since - 0.25), false);
        ImGui::Dummy(ImVec2(pic, tall + 2.f));
        ImGui::PushTextWrapPos(pad + pic);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::accent_hi));
        ImGui::TextUnformatted(g_hover.name.c_str());
        ImGui::PopStyleColor();
        if (!g_hover.text.empty()) ImGui::TextUnformatted(g_hover.text.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}

} // namespace omsi::ui::demo
