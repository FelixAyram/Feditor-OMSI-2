// See omsi/street_tools.hpp: the cross-sections (.sli) and the shapes of streets.
#include "omsi/utf8_win32.hpp"
#include "omsi/street_tools.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>

#include "editor/street_paint.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "routegen/art.hpp"
#include "ui/i18n.hpp"

namespace omsi::street {
namespace {
using ui::i18n::tr_lit;
using spline::ProfilePoint;
using Strip = std::vector<ProfilePoint>;
constexpr float kDeg = 57.2957795f;

ProfilePoint mid(const ProfilePoint& a, const ProfilePoint& b, float x) {
    const float t = std::fabs(b.x - a.x) < 1e-6f ? 0.f : (x - a.x) / (b.x - a.x);
    ProfilePoint p = a;
    p.x = x;
    p.z = a.z + (b.z - a.z) * t;
    p.uv_x = a.uv_x + (b.uv_x - a.uv_x) * t;
    p.y_tiling = a.y_tiling + (b.y_tiling - a.y_tiling) * t;
    return p;
}

void put(Def& d, Strip s, const std::string& note = {}) {
    if (s.size() < 2) return;
    d.profile_comments.resize(d.profiles.size());
    d.profiles.push_back(std::move(s));
    d.profile_comments.push_back(note);
}
void flat(Def& d, int mat, float x0, float z0, float u0, float x1, float z1, float u1, float til) {
    put(d, {{x0, z0, u0, til, mat}, {x1, z1, u1, til, mat}});
}
int texture(Def& d, const std::string& name, int alpha) {
    for (std::size_t i = 0; i < d.textures.size(); ++i)
        if (d.textures[i] == name) return static_cast<int>(i);
    d.texture_alpha.resize(d.textures.size());
    d.textures.push_back(name);
    d.texture_alpha.push_back(static_cast<std::uint8_t>(alpha));
    if (!d.texture_extra.empty()) d.texture_extra.resize(d.textures.size());
    return static_cast<int>(d.textures.size()) - 1;
}

// left for right
Def turned(Def d) {
    for (auto& s : d.profiles) {
        std::reverse(s.begin(), s.end());
        for (auto& p : s) p.x = -p.x;
        if (!s.empty()) { // (a strip's material is its first point's)
            const int m = s.back().material_id;
            for (auto& p : s) p.material_id = m;
        }
    }
    for (auto& h : d.height_profiles) {
        const float l = h.left, r = h.right;
        h.left = -r, h.right = -l;
        std::swap(h.height, h.skew);
    }
    for (auto& q : d.hole_profiles) {
        std::reverse(q.begin(), q.end());
        for (auto& p : q) p.x = -p.x;
    }
    for (auto& p : d.paths) p.lateral = -p.lateral;
    return d;
}

struct Gap { // where a street was opened
    std::vector<Strip> band; // the strips' own surface across it
};
// Everything right of `cut` goes w further right; what was cut there is carried on across the gap (u0, u1: how far
// left and right of the cut the picture for it lies).
void open_at(Def& d, float cut, float w, float u0, float u1) {
    std::vector<Strip> out;
    std::vector<std::string> notes;
    d.profile_comments.resize(d.profiles.size());
    for (std::size_t k = 0; k < d.profiles.size(); ++k) {
        const auto& s = d.profiles[k];
        Strip run;
        const auto flush = [&] {
            if (run.size() >= 2) out.push_back(run), notes.push_back(d.profile_comments[k]);
            run.clear();
        };
        const auto moved = [&](ProfilePoint p) {
            if (p.x > cut) p.x += w;
            return p;
        };
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (i > 0 && (s[i - 1].x > cut) != (s[i].x > cut)) {
                const auto &a = s[i - 1], &b = s[i];
                const bool right = b.x > a.x;
                ProfilePoint c = mid(a, b, cut), e = c;
                e.x = cut + w;
                run.push_back(right ? c : e);
                flush();
                const float du = (b.uv_x - a.uv_x) / (b.x - a.x);
                ProfilePoint p = c, q = e;
                p.uv_x = c.uv_x + u0 * du, q.uv_x = c.uv_x + u1 * du;
                out.push_back(right ? Strip{p, q} : Strip{q, p});
                notes.push_back(d.profile_comments[k]);
                run.push_back(right ? e : c);
            }
            run.push_back(moved(s[i]));
        }
        flush();
    }
    d.profiles = std::move(out);
    d.profile_comments = std::move(notes);
    for (auto& h : d.height_profiles) {
        if (h.left > cut) h.left += w;
        if (h.right > cut) h.right += w;
    }
    for (auto& q : d.hole_profiles)
        for (auto& p : q)
            if (p.x > cut) p.x += w;
}
// The street without what lies between a and b
void close_between(Def& d, float a, float b) {
    std::vector<Strip> out;
    std::vector<std::string> notes;
    d.profile_comments.resize(d.profiles.size());
    const float w = b - a;
    for (std::size_t k = 0; k < d.profiles.size(); ++k) {
        const auto& s = d.profiles[k];
        Strip run;
        const auto flush = [&] {
            if (run.size() >= 2 && (std::fabs(run.front().x - run.back().x) > 1e-4f || std::fabs(run.front().z - run.back().z) > 1e-4f || run.size() > 2))
                out.push_back(run), notes.push_back(d.profile_comments[k]);
            run.clear();
        };
        const auto zone = [&](float x) { return x <= a ? 0 : x < b ? 1 : 2; };
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (i > 0 && zone(s[i - 1].x) != zone(s[i].x)) {
                const auto &p = s[i - 1], &q = s[i];
                const auto at = [&](float x) {
                    auto m = mid(p, q, x);
                    if (x == b) m.x -= w;
                    return m;
                };
                const int z0 = zone(p.x), z1 = zone(q.x);
                if (z0 != 1) run.push_back(at(z0 == 0 ? a : b));
                flush();
                if (z1 != 1) run.push_back(at(z1 == 0 ? a : b));
            }
            if (const int z = zone(s[i].x); z != 1) {
                auto m = s[i];
                if (z == 2) m.x -= w;
                run.push_back(m);
            }
        }
        flush();
    }
    d.profiles = std::move(out);
    d.profile_comments = std::move(notes);
    const auto x_of = [&](float x) { return x <= a ? x : x >= b ? x - w : a; };
    for (auto& h : d.height_profiles) h.left = x_of(h.left), h.right = x_of(h.right);
    std::erase_if(d.height_profiles, [](const auto& h) { return h.right - h.left < 1e-3f; });
    for (auto& q : d.hole_profiles)
        for (auto& p : q) p.x = x_of(p.x);
}

std::vector<std::size_t> cars(const Def& d) { // left to right
    std::vector<std::size_t> v;
    for (std::size_t i = 0; i < d.paths.size(); ++i)
        if (d.paths[i].typ == 0) v.push_back(i);
    std::stable_sort(v.begin(), v.end(), [&](auto a, auto b) { return d.paths[a].lateral < d.paths[b].lateral; });
    return v;
}
// the height of the surface at x (the strip nearest to z)
std::optional<float> top_at(const Def& d, float x, float z, float slope = 0.5f) {
    std::optional<float> best;
    for (const auto& s : d.profiles)
        for (std::size_t i = 1; i < s.size(); ++i) {
            const auto &a = s[i - 1], &b = s[i];
            if (b.x - a.x < 1e-3f || x < a.x - 1e-3f || x > b.x + 1e-3f || std::fabs(b.z - a.z) > slope * (b.x - a.x)) continue;
            const float h = mid(a, b, x).z;
            if (!best || std::fabs(h - z) < std::fabs(*best - z)) best = h;
        }
    return best;
}
} // namespace

Edges edges(const Def& d) {
    Edges e;
    float l = 1e9f, r = -1e9f, low = 1e9f;
    for (const auto& p : d.paths) low = (std::min)(low, static_cast<float>(p.height));
    low = d.paths.empty() ? -1e9f : low - 0.6f; // (skirts that hang into the ground are no edge)
    for (const auto& s : d.profiles)
        for (const auto& p : s) {
            if (p.z < low) continue;
            if (p.x < l - 1e-3f || (p.x < l + 1e-3f && p.z > e.zl)) l = (std::min)(l, p.x), e.zl = p.z;
            if (p.x > r + 1e-3f || (p.x > r - 1e-3f && p.z > e.zr)) r = (std::max)(r, p.x), e.zr = p.z;
        }
    if (l > r)
        for (const auto& p : d.paths) l = (std::min)(l, p.lateral - p.width * 0.5f), r = (std::max)(r, p.lateral + p.width * 0.5f), e.zl = e.zr = p.height;
    e.l = l, e.r = r;
    e.ok = l < r;
    return e;
}

Carriage carriageway(const Def& d) {
    Carriage c;
    const auto v = cars(d);
    if (v.empty()) return c;
    const auto &a = d.paths[v.front()], &b = d.paths[v.back()];
    c.ok = true;
    c.l = a.lateral, c.r = b.lateral;
    c.z = top_at(d, a.lateral, a.height).value_or(a.height);
    // out from the outer lanes until the surface steps up or ends
    for (const int side : {-1, 1}) {
        const auto& p = side < 0 ? a : b;
        float z = top_at(d, p.lateral, p.height).value_or(p.height), x = p.lateral;
        const float least = p.lateral + static_cast<float>(side) * p.width * 0.35f;
        for (int n = 0; n < 400; ++n) {
            const float q = x + static_cast<float>(side) * 0.05f;
            const auto h = top_at(d, q, z);
            if (!h || std::fabs(*h - z) > 0.035f) break;
            x = q, z = *h;
        }
        if ((x - least) * static_cast<float>(side) < 0.f) x = least;
        (side < 0 ? c.l : c.r) = x;
    }
    return c;
}

bool drives_left(const Def& d) {
    float along = 0.f, against = 0.f;
    int n = 0, m = 0;
    for (const auto& p : d.paths) {
        if (p.typ != 0) continue;
        if (p.direction == 0) along += p.lateral, ++n;
        if (p.direction == 1) against += p.lateral, ++m;
    }
    return n && m && along / static_cast<float>(n) < against / static_cast<float>(m);
}

float lane_width(const Def& d, int side) {
    const auto v = cars(d);
    if (v.empty()) return 0.f;
    const auto& p = d.paths[side > 0 ? v.back() : v.front()];
    if (v.size() > 1) { // (a .sli's path may say any width: the lane beside it tells better)
        const auto& q = d.paths[side > 0 ? v[v.size() - 2] : v[1]];
        const float gap = std::fabs(p.lateral - q.lateral);
        if (gap > 2.2f && gap < 4.5f) return gap;
    }
    return (std::clamp)(p.width, 2.6f, 4.f);
}

std::optional<Def> with_lane(const Def& src, int side, float width) {
    const auto v = cars(src);
    if (v.empty()) return {};
    if (side < 0) {
        auto o = with_lane(turned(src), 1, width);
        if (o) *o = turned(std::move(*o));
        return o;
    }
    Def d = src;
    const float full = lane_width(src, 1), w = width < 0.f ? full : (std::max)(width, 0.02f);
    const auto lane = src.paths[v.back()];
    const float cut = lane.lateral, z = top_at(src, cut, lane.height).value_or(lane.height);
    const float b = (std::max)(0.4f, full * 0.5f - 0.35f);
    open_at(d, cut, w, -b, b);
    for (auto& p : d.paths)
        if (p.lateral > cut + 0.01f) p.lateral += w;
    // the outer one keeps its number (whatever hangs on it stays by the kerb), the new one comes last
    d.paths[v.back()].lateral = cut + w;
    auto n = lane;
    n.lateral = cut;
    d.paths.push_back(n);
    // a broken line between the two, once there is room
    const float lx = cut + w * 0.5f, lz = w > full * 0.6f ? z + 0.008f : z - 0.05f;
    flat(d, texture(d, kPaint[paint_line].name, 1), lx - 0.06f, lz, 0.f, lx + 0.06f, lz, 1.f, 1.f / 6.f);
    return d;
}

std::optional<Def> without_lane(const Def& src, int side, int& gone) {
    const auto v = cars(src);
    if (v.size() < 2) return {};
    if (side < 0) {
        auto o = without_lane(turned(src), 1, gone);
        if (o) *o = turned(std::move(*o));
        return o;
    }
    const auto &out = src.paths[v.back()], &in = src.paths[v[v.size() - 2]];
    if (out.direction != in.direction || out.lateral - in.lateral < 1.f) return {}; // (one is left for each way)
    Def d = src;
    const float a = in.lateral, b = out.lateral;
    close_between(d, a, b);
    gone = static_cast<int>(v.back());
    d.paths.erase(d.paths.begin() + gone);
    for (auto& p : d.paths)
        if (p.lateral > a + 0.01f) p.lateral = (std::max)(a, p.lateral - (b - a));
    return d;
}

int outer_way(const Def& d, int side) {
    const auto v = cars(d);
    return v.empty() ? -1 : d.paths[side > 0 ? v.back() : v.front()].direction;
}

std::optional<Def> with_bay(const Def& src, int side, float w, float full) {
    const auto v = cars(src);
    if (v.empty()) return {};
    if (side < 0) {
        auto o = with_bay(turned(src), 1, w, full);
        if (o) *o = turned(std::move(*o));
        return o;
    }
    full = (std::max)(full, 0.5f), w = (std::clamp)(w, 0.02f, full);
    const auto c = carriageway(src);
    const auto e = edges(src);
    const auto lane = src.paths[v.back()];
    const float cut = lane.lateral, b = (std::max)(0.4f, lane_width(src, 1) * 0.5f - 0.35f), k = c.r;
    Def d = src;
    open_at(d, cut, w, -b, b);
    // the sidewalk is narrower there, down to 1.5 m, and only what that does not give goes outwards
    const float top = k + w + 0.3f, out = e.r + w, give = e.ok ? (std::clamp)(e.r - k - 0.3f - 1.5f, 0.f, w) : 0.f;
    const auto to = [&](float x) { return x <= top || out - top < 0.1f ? x : x < out ? top + (x - top) * (out - give - top) / (out - top) : x - give; };
    if (give > 0.f) {
        for (auto& s : d.profiles) {
            float lo = 1e9f, hi = -1e9f;
            for (const auto& p : s) lo = (std::min)(lo, p.x), hi = (std::max)(hi, p.x);
            const bool walk = lo > k + w - 0.05f && hi - lo > 0.4f && hi < out + 0.05f; // (its picture stays where it was)
            const Strip was = s;
            for (std::size_t i = 0; i < s.size(); ++i) {
                s[i].x = to(was[i].x);
                if (!walk) continue;
                for (const std::size_t j : {i + 1, i - 1}) { // (i - 1 of the first: past the end too)
                    if (j >= was.size() || std::fabs(was[j].x - was[i].x) < 0.05f) continue;
                    s[i].uv_x += (was[j].uv_x - was[i].uv_x) / (was[j].x - was[i].x) * (s[i].x - was[i].x + give);
                    break;
                }
            }
        }
        for (auto& h : d.height_profiles) h.left = to(h.left), h.right = to(h.right);
        for (auto& q : d.hole_profiles)
            for (auto& p : q) p.x = to(p.x);
    }
    for (auto& p : d.paths)
        if (p.lateral > cut + 0.01f) p.lateral = to(p.lateral + w);
    // a broken line where the kerb was, once there is room
    const float z = top_at(src, k - 0.1f, c.z).value_or(c.z) + (w > full * 0.6f ? 0.008f : -0.05f);
    flat(d, texture(d, kPaint[paint_line].name, 1), k - 0.06f, z, 0.f, k + 0.06f, z, 1.f, 1.f / 6.f);
    auto n = lane;
    n.lateral = lane.lateral + (k + full * 0.5f - lane.lateral) * w / full;
    n.width = (std::min)(static_cast<float>(lane.width), full);
    d.paths.push_back(n);
    return d;
}

std::optional<Def> median_strips(const Def& src, bool turn, float& lo, float& hi, float& top) {
    const Def d = turn ? turned(src) : src;
    const auto v = cars(d);
    std::size_t at = v.size();
    for (std::size_t k = 1; k < v.size(); ++k)
        if (d.paths[v[k]].direction != d.paths[v[k - 1]].direction) {
            if (at != v.size()) return {};
            at = k;
        }
    if (at == v.size()) return {};
    const auto &a = d.paths[v[at - 1]], &b = d.paths[v[at]];
    const float half = (std::min)(1.6f, (b.lateral - a.lateral) * 0.5f), m = (a.lateral + b.lateral) * 0.5f;
    lo = a.lateral + half, hi = b.lateral - half;
    if (hi - lo < 0.6f) lo = m - 0.3f, hi = m + 0.3f;
    const float z = top_at(d, a.lateral, a.height).value_or(a.height);
    Def o = d;
    o.profiles.clear(), o.profile_comments.clear(), o.paths.clear();
    o.height_profiles.clear(), o.hole_profiles.clear();
    top = z;
    for (const auto& s : d.profiles) { // the street's own, where it stands over the road
        float l = 1e9f, r = -1e9f, t = -1e9f;
        for (const auto& p : s) l = (std::min)(l, p.x), r = (std::max)(r, p.x), t = (std::max)(t, p.z);
        if (l < lo - 0.7f || r > hi + 0.7f || t < z + 0.05f || t > z + 1.5f) continue;
        put(o, s);
        top = (std::max)(top, t);
    }
    if (!o.profiles.empty()) {
        lo = 1e9f, hi = -1e9f;
        for (const auto& s : o.profiles)
            for (const auto& p : s) lo = (std::min)(lo, p.x), hi = (std::max)(hi, p.x);
        return o;
    }
    const int kerb = texture(o, kPaint[paint_concrete].name, 0), in = texture(o, hi - lo > 1.4f ? kPaint[paint_brick].name : kPaint[paint_slab].name, 0);
    const float h = top = z + 0.15f, y = 0.15f;
    flat(o, kerb, lo, z - 0.1f, 0.f, lo, h, 0.15f, 0.5f);
    flat(o, kerb, lo, h, 0.f, lo + y, h, 0.1f, 0.5f);
    flat(o, in, lo + y, h, 0.f, hi - y, h, (hi - lo - 2.f * y) * 0.5f, 0.5f);
    flat(o, kerb, hi - y, h, 0.f, hi, h, 0.1f, 0.5f);
    flat(o, kerb, hi, h, 0.f, hi, z - 0.1f, 0.15f, 0.5f);
    return o;
}

void drop_path_rules(std::vector<map::PathRuleEntry>& r, int gone) {
    std::erase_if(r, [&](const auto& e) { return e.path_index == gone; });
    for (auto& e : r)
        if (e.path_index > gone) --e.path_index;
}

bool set_ways(Def& d, int how, bool left_hand) {
    const auto v = cars(d);
    if (v.empty()) return false;
    if (how != 2) {
        for (const auto i : v) d.paths[i].direction = how;
        return true;
    }
    if (v.size() == 1) {
        d.paths[v[0]].direction = 2;
        return true;
    }
    for (std::size_t k = 0; k < v.size(); ++k) d.paths[v[k]].direction = (k < v.size() / 2) != left_hand ? 1 : 0;
    return true;
}

std::optional<Def> with_busway(const Def& src, float plat_l, float plat_r, std::vector<int>& bus) {
    bus.clear();
    auto v = cars(src);
    // left to right the ways come one after the other: where they change is the middle
    std::size_t turn = v.size();
    for (std::size_t k = 1; k < v.size(); ++k)
        if (src.paths[v[k]].direction != src.paths[v[k - 1]].direction) {
            if (turn != v.size()) return {};
            turn = k;
        }
    if (v.size() < 4 || turn < 2 || v.size() - turn < 2) return {};
    bus = {static_cast<int>(v[turn - 1]), static_cast<int>(v[turn])};
    Def d = src;
    const int sep = texture(d, kPaint[paint_kerb].name, 0), con = texture(d, kPaint[paint_concrete].name, 0);
    const int words[2] = {texture(d, kPaint[paint_bus].name, 1), texture(d, kPaint[paint_bus_back].name, 1)};
    const auto half = [&](Def& e, float plat) { // the right one
        const auto& in = e.paths[static_cast<std::size_t>(cars(e)[turn])];
        const auto& next = e.paths[static_cast<std::size_t>(cars(e)[turn + 1])];
        const float at = (in.lateral + next.lateral) * 0.5f, z = top_at(e, at, in.height).value_or(in.height);
        const float w = (std::max)(plat, 0.f);
        if (w > 0.f) {
            open_at(e, at, w, 0.4f, 0.9f);
            for (auto& p : e.paths)
                if (p.lateral > at) p.lateral += w;
            // (it grows out of the street with its width: the same strips from nothing on)
            const float h = z + 0.30f * (std::min)(1.f, w / 1.2f), e0 = at, e1 = at + w, y = (std::min)(0.25f, w * 0.3f);
            flat(e, sep, e0, z, 0.f, e0, h, 0.3f, 0.5f);
            flat(e, sep, e0, h, 0.f, e0 + y, h, 0.4f, 0.5f);
            flat(e, con, e0 + y, h, 0.f, e1 - 0.001f, h, w * 0.25f, 0.25f);
            flat(e, con, e1 - 0.001f, h, 0.f, e1, z, 0.1f, 0.25f);
        }
        const float s0 = at + w - (w > 0.f ? 0.f : 0.15f), s1 = s0 + 0.3f, hs = z + 0.12f;
        flat(e, sep, s0, z, 0.f, s0, hs, 0.2f, 0.5f);
        flat(e, sep, s0, hs, 0.f, s1, hs, 0.6f, 0.5f);
        flat(e, sep, s1, hs, 0.f, s1, z, 0.2f, 0.5f);
    };
    // (paint first: where the lanes are now is where they stay, the outer ones go)
    for (const int i : bus) {
        const auto& p = d.paths[static_cast<std::size_t>(i)];
        const float z = top_at(d, p.lateral, p.height).value_or(p.height) + 0.01f;
        flat(d, words[p.direction == 1 ? 1 : 0], p.lateral - 1.2f, z, 0.f, p.lateral + 1.2f, z, 1.f, 1.f / 24.f);
    }
    half(d, plat_r);
    d = turned(std::move(d));
    turn = v.size() - turn;
    half(d, plat_l);
    d = turned(std::move(d));
    // (turned round twice, the words' strips are as they were)
    return d;
}

Def with_deck(const Def& src, Deck k, float deep) {
    Def d = src;
    if (k == Deck::none) return d;
    const auto e = edges(src);
    if (!e.ok) return d;
    const int con = texture(d, kPaint[k == Deck::brick ? paint_brick : k == Deck::tunnel ? paint_tiles : paint_concrete].name, 0);
    const auto wall = [&](float x0, float z0, float x1, float z1) {
        flat(d, con, x0, z0, 0.f, x1, z1, std::hypot(x1 - x0, z1 - z0) * 0.25f, 0.25f);
    };
    const float L = e.l, R = e.r, T = 0.25f;
    const float zl = e.zl, zr = e.zr;
    const auto parapet = [&](float h) {
        wall(L - T, zl - 0.6f, L - T, zl + h), wall(L - T, zl + h, L, zl + h), wall(L, zl + h, L, zl);
        wall(R, zr, R, zr + h), wall(R, zr + h, R + T, zr + h), wall(R + T, zr + h, R + T, zr - 0.6f);
    };
    // (pictures one can see through: from both sides)
    const auto fence = [&](int mat, float h, float til) {
        for (const auto& [x, z] : {std::pair{L - 0.06f, zl}, std::pair{R + 0.06f, zr}}) {
            flat(d, mat, x, z, 1.f, x, z + h, 0.f, til);
            flat(d, mat, x, z + h, 0.f, x, z, 1.f, til);
        }
    };
    const float low = (std::min)(zl, zr);
    switch (k) {
    case Deck::girder: { // a box under a thin deck that sticks out
        parapet(0.95f);
        const float b = (std::min)(1.6f, (R - L) * 0.18f), z0 = low - 0.6f, z1 = low - 1.7f;
        wall(R + T, z0, R - b, z0 - 0.1f), wall(R - b, z0 - 0.1f, R - b - 0.4f, z1);
        wall(R - b - 0.4f, z1, L + b + 0.4f, z1);
        wall(L + b + 0.4f, z1, L + b, z0 - 0.1f), wall(L + b, z0 - 0.1f, L - T, z0);
        break;
    }
    case Deck::slab: {
        const float z1 = low - 0.75f;
        wall(L - T, z1, L - T, zl), wall(L - T, zl, L, zl), wall(R, zr, R + T, zr), wall(R + T, zr, R + T, z1), wall(R + T, z1, L - T, z1);
        fence(texture(d, kPaint[paint_rail].name, 1), 1.1f, 1.f / 2.f);
        break;
    }
    case Deck::truss: {
        const float z1 = low - 0.95f;
        wall(L - T, z1, L - T, zl), wall(L - T, zl, L, zl), wall(R, zr, R + T, zr), wall(R + T, zr, R + T, z1), wall(R + T, z1, L - T, z1);
        fence(texture(d, kPaint[paint_truss].name, 1), 4.6f, 1.f / 5.f);
        break;
    }
    case Deck::brick:
        parapet(1.05f);
        wall(R + T, zr - 0.6f, R + T, low - 1.9f), wall(R + T, low - 1.9f, L - T, low - 1.9f), wall(L - T, low - 1.9f, L - T, zl - 0.6f);
        break;
    case Deck::walls: // earth between two walls
        parapet(0.95f);
        wall(R + T, zr - 0.6f, R + T, low - 12.f), wall(L - T, low - 12.f, L - T, zl - 0.6f);
        break;
    case Deck::cutting: {
        const float g = deep, top = g + 0.95f;
        wall(L, top, L, zl), wall(L - T, g - 0.4f, L - T, top), wall(L - T, top, L, top);
        wall(R, zr, R, top), wall(R, top, R + T, top), wall(R + T, top, R + T, g - 0.4f);
        // paving over what the ground leaves open behind the walls
        wall(L - T - 6.f, g - 0.1f, L - T, g), wall(R + T, g, R + T + 6.f, g - 0.1f);
        d.hole_profiles = {{{L - T - 0.05f, g + 0.05f, 0.f}, {L - T, low - 0.35f, 0.f}, {R + T, low - 0.35f, 0.f}, {R + T + 0.05f, g + 0.05f, 0.f}}};
        break;
    }
    case Deck::tunnel: {
        const float g = (std::max)(deep - 0.4f, 5.f), roof = (std::min)(g, 5.4f);
        wall(L, roof, L, zl), wall(R, zr, R, roof);
        const int c2 = texture(d, kPaint[paint_concrete].name, 0);
        flat(d, c2, R, roof, 0.f, L, roof, (R - L) * 0.25f, 0.25f);
        const int lit = texture(d, kPaint[paint_light].name, 0);
        for (const float x : {L + (R - L) * 0.3f, L + (R - L) * 0.7f}) flat(d, lit, x + 0.15f, roof - 0.03f, 0.f, x - 0.15f, roof - 0.03f, 1.f, 1.f / 6.f);
        break;
    }
    case Deck::none: break;
    }
    return d;
}

// ---- files ----
fs::path write_variant(const Def& src, const fs::path& from, const fs::path& omsi, const std::string& tag, std::string& err) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    Def d = src;
    const auto dir = omsi / "Splines" / "f4_calles";
    std::error_code ec;
    fs::create_directories(dir / "texture", ec);
    if (!write_paint(dir / "texture")) {
        err = tr_lit("no se pudo crear la carpeta");
        return {};
    }
    std::vector<std::pair<fs::path, fs::path>> bring;
    for (auto& t : d.textures) {
        const auto name = path_text(text_path(t).filename());
        if (is_paint(name)) {
            t = name;
            continue;
        }
        const auto p = gfx::dx12::resolve_texture_path(from, t, omsi);
        if (!p) continue;
        // (two streets' textures may be called the same: another name for the second)
        auto to = p->filename();
        for (int n = 2; n < 50 && fs::exists(dir / "texture" / to, ec) && fs::file_size(dir / "texture" / to, ec) != fs::file_size(*p, ec); ++n)
            to = p->stem().concat("_" + std::to_string(n)).concat(p->extension().native());
        bring.emplace_back(*p, to);
        t = path_text(to);
    }
    std::string text = spline::format_sli(d);
    for (const auto& q : d.hole_profiles) {
        std::ostringstream o;
        o << "\n[terrainholeprofile]\n\n";
        for (const auto& p : q) o << "[terrainholeprofilepnt]\n" << p.x << "\n" << p.y << "\n" << p.z << "\n\n";
        text += o.str();
    }
    unsigned h = 2166136261u;
    for (const char c : text) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    std::wstring stem = from.stem().wstring();
    if (const auto at = stem.find(L"__"); at != std::wstring::npos) stem.resize(at);
    char b[16];
    std::snprintf(b, sizeof b, "_%08x", h);
    const auto file = dir / fs::path(stem.substr(0, 60)).concat("__").concat(tag).concat(b).concat(".sli");
    if (fs::exists(file, ec)) return file;
    for (const auto& [p, to] : bring) {
        if (fs::exists(dir / "texture" / to, ec)) continue;
        fs::copy_file(p, dir / "texture" / to, ec);
        for (const char* ext : {".cfg", ".surf"}) {
            auto side = p;
            side += ext;
            auto dst = dir / "texture" / to;
            dst += ext;
            if (fs::exists(side, ec)) fs::copy_file(side, dst, fs::copy_options::skip_existing, ec);
        }
    }
    auto root = original_of(from, omsi);
    if (root.empty()) root = from;
    // (lines that are no keyword: the game skips them)
    text += "\nFeditor, hecha de:\n" + path_utf8(root.lexically_relative(omsi).empty() ? root : root.lexically_relative(omsi)) + "\n";
    std::ofstream o(file, std::ios::trunc);
    o << text;
    if (!o) {
        err = tr_lit("no se pudo escribir la calle nueva");
        return {};
    }
    o.close();
    spline::invalidate_sli_cache(file);
    return file;
}

fs::path original_of(const fs::path& sli, const fs::path& omsi) {
    std::ifstream f(sli);
    std::string l;
    while (std::getline(f, l))
        if (l.rfind("Feditor, hecha de:", 0) == 0 && std::getline(f, l)) {
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            const fs::path p(reinterpret_cast<const char8_t*>(l.c_str()));
            return p.is_absolute() ? p : omsi / p;
        }
    return {};
}

fs::path generated_ways(const fs::path& sli, int how, std::string& err) {
    namespace rg = routegen;
    static const std::regex re(R"(calle_(\d+)_(\d+)_w(\d+)_e(\d+)_(\d+)_v(\d+)(?:-(\d+))?_t(\d+)(?:_bus(i\d?)?(v\d?)?)?(_adoquin|_hormigon|_tierra)?(?:_bici(\d+)_(\d+))?(?:_a(\d+))?(?:_p(\d+))?(.*))");
    std::smatch m;
    const std::string stem = omsi::path_utf8(sli.stem());
    if (!std::regex_match(stem, m, re)) return {};
    const auto n = [&](int i) { return m[static_cast<std::size_t>(i)].matched && m[static_cast<std::size_t>(i)].length() ? std::stoi(m[static_cast<std::size_t>(i)].str()) : 0; };
    const auto bus_at = [&](std::size_t i) { return m[i].length() == 0 ? 0 : m[i].length() == 1 ? 1 : m[i].str()[1] - '0'; };
    rg::RoadClass c;
    c.fwd = n(1), c.back = n(2), c.lane_dm = n(3), c.park_l_dm = n(4), c.park_r_dm = n(5), c.side_l_dm = n(6);
    c.side_r_dm = m[7].matched ? n(7) : c.side_l_dm;
    c.rank = n(8), c.bus_f = bus_at(9), c.bus_b = bus_at(10);
    c.surf = m[11] == "_adoquin" ? 1 : m[11] == "_hormigon" ? 2 : m[11] == "_tierra" ? 3 : 0;
    c.cyc_l_dm = n(12), c.cyc_r_dm = n(13), c.tone = n(14), c.walk = n(15);
    int kind = -1;
    for (int k = 0; k < 80 && kind < 0; ++k)
        if (c.stem() + rg::kind_suffix(k) == stem) kind = k;
    if (kind < 0) return {};
    const auto def = spline::load_sli_shared(sli);
    if (!def) return {};
    const bool left = drives_left(*def);
    const int all = c.fwd + c.back;
    if (how == 2 && all < 2) return {};
    if (how == 0) c.fwd = all, c.back = 0;
    else if (how == 1) c.fwd = 0, c.back = all;
    else c.back = all / 2, c.fwd = all - c.back;
    if (how == 0) c.bus_f = c.bus_f ? c.bus_f : c.bus_b, c.bus_b = 0;
    if (how == 1) c.bus_b = c.bus_b ? c.bus_b : c.bus_f, c.bus_f = 0;
    const auto dir = sli.parent_path(), out = dir / (c.stem() + rg::kind_suffix(kind) + ".sli");
    std::error_code ec;
    if (fs::exists(out, ec)) return out;
    // the asphalt as light as the street's own
    rg::Palette pal;
    if (!def->textures.empty())
        if (const auto im = rg::load_image(dir / "texture" / text_path(def->textures[0])); im.ok()) {
            double r = 0, g = 0, b = 0;
            int k = 0, yellow = 0;
            for (int y = 3; y < im.h; y += 7)
                for (int x = 2; x < im.w; x += 5) {
                    const auto p = im.at(x, y);
                    if (p.r > 170 && p.g > 125 && p.b < 100) ++yellow;
                    if (p.r > 185 || (p.r - p.b) > 50) continue; // (paint)
                    r += p.r, g += p.g, b += p.b, ++k;
                }
            if (k > 50) pal.asphalt = {static_cast<float>(r / k), static_cast<float>(g / k), static_cast<float>(b / k)};
            pal.yellow_centre = yellow > 20 && c.bus_f == 0 && c.bus_b == 0;
        }
    const bool there = fs::exists(dir / "texture" / (c.road_stem() + ".bmp"), ec) || fs::exists(dir / "texture" / (c.road_stem() + ".dds"), ec);
    if (!rg::write_road(dir, c, {kind}, pal, left, !there)) {
        err = tr_lit("no se pudo escribir la calle nueva");
        return {};
    }
    spline::invalidate_sli_cache(out);
    return out;
}

// ---- shapes ----
SplineInst piece(const SplineInst& s, float a, float b) {
    a = (std::max)(0.f, a), b = (std::min)(static_cast<float>(s.length), b);
    SplineInst o = s;
    const auto p = spline::evaluate_spline(s, a), q = spline::evaluate_spline(s, b);
    const auto slope = [&](float t) {
        const float t0 = (std::max)(0.f, t - 0.05f), t1 = (std::min)(static_cast<float>(s.length), t + 0.05f);
        return (spline::evaluate_spline(s, t1).z - spline::evaluate_spline(s, t0).z) / (std::max)(t1 - t0, 0.01f) * 100.f;
    };
    if (a > 0.f) o.start_grad = slope(a);
    if (b < s.length) o.end_grad = slope(b);
    o.position.x = p.x, o.position.y = p.y, o.position.z = p.z;
    o.heading_deg = p.heading_rad * kDeg;
    o.length = b - a;
    o.delta_height = q.z - p.z;
    const float L = (std::max)(static_cast<float>(s.length), 0.01f);
    o.cant_start = s.cant_start + (s.cant_end - s.cant_start) * a / L;
    o.cant_end = s.cant_start + (s.cant_end - s.cant_start) * b / L;
    if (a > 0.f) o.skew_start = 0.f, o.prev_id = 0;
    if (b < s.length) o.skew_end = 0.f, o.next_id = 0;
    return o;
}

SplineInst beside(const SplineInst& s, float right) {
    SplineInst o = s;
    const float h = s.heading_deg / kDeg;
    o.position.x += std::cos(h) * right, o.position.y -= std::sin(h) * right;
    if (std::fabs(s.radius) > 0.01f) {
        const float r = s.radius - right; // (> 0: it bends to the right)
        if (r * s.radius <= 0.f || std::fabs(r) < 3.f) {
            o.length = 0.f; // no room inside the bend
            return o;
        }
        o.length = s.length * r / s.radius;
        o.radius = r;
        const float k = s.radius / r; // the same heights along a longer or shorter way
        o.start_grad *= k, o.end_grad *= k;
    }
    o.prev_id = o.next_id = 0;
    return o;
}

std::vector<Rise> rise_plan(float length, float high, float ramp, bool at_start, bool at_end, float step) {
    std::vector<Rise> v;
    const int ends = (at_start ? 1 : 0) + (at_end ? 1 : 0);
    if (ends) ramp = (std::clamp)(ramp, 1.f, length / static_cast<float>(ends));
    // a ramp is two halves of a parabola: up to height h over t of 0..1
    const auto h_of = [&](float t) { return high * (t < 0.5f ? 2.f * t * t : 1.f - 2.f * (1.f - t) * (1.f - t)); };
    const auto g_of = [&](float t) { return high / ramp * (t < 0.5f ? 4.f * t : 4.f * (1.f - t)); };
    const int n = 2 * (std::max)(1, static_cast<int>(std::ceil(std::fabs(high) / (std::max)(step, 0.1f) * 0.5f)));
    const auto cuts = [&] { // cut where the height goes by even steps, and in the middle
        std::vector<float> t{0.f};
        for (int i = 1; i < n; ++i) {
            const float f = static_cast<float>(i) / static_cast<float>(n);
            t.push_back(f < 0.5f ? std::sqrt(f / 2.f) : f == 0.5f ? 0.5f : 1.f - std::sqrt((1.f - f) / 2.f));
        }
        t.push_back(1.f);
        return t;
    }();
    if (at_start)
        for (std::size_t i = 1; i < cuts.size(); ++i)
            v.push_back({cuts[i - 1] * ramp, cuts[i] * ramp, h_of(cuts[i - 1]), h_of(cuts[i]), g_of(cuts[i - 1]), g_of(cuts[i])});
    const float a = at_start ? ramp : 0.f, b = at_end ? length - ramp : length;
    if (b - a > 0.05f) v.push_back({a, b, high, high, 0.f, 0.f});
    if (at_end)
        for (std::size_t i = cuts.size() - 1; i > 0; --i)
            v.push_back({length - cuts[i] * ramp, length - cuts[i - 1] * ramp, h_of(cuts[i]), h_of(cuts[i - 1]), -g_of(cuts[i]), -g_of(cuts[i - 1])});
    return v;
}

} // namespace omsi::street
