#include "routegen/station_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>

#include "routegen/massing.hpp"

namespace omsi::routegen::station {
namespace {

bool one_of(const std::string& v, std::initializer_list<const char*> l) {
    return std::any_of(l.begin(), l.end(), [&](const char* x) { return v == x; });
}
bool inside(const std::vector<V2d>& r, V2d p) {
    bool in = false;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x) in = !in;
    return in;
}
double area_of(const std::vector<V2d>& r) {
    double a = 0;
    for (std::size_t i = 0; i < r.size(); ++i) a += cross(r[i], r[(i + 1) % r.size()]);
    return std::fabs(a) * 0.5;
}
// where the line through o along r goes in and out of an outline, in order
std::vector<double> crossings(const std::vector<V2d>& ring, V2d o, V2d r) {
    std::vector<double> v;
    const V2d d{-r.y, r.x};
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const double a = dot(ring[j] - o, d), b = dot(ring[i] - o, d);
        if ((a > 0) == (b > 0)) continue;
        const double v0 = dot(ring[j] - o, r);
        v.push_back(v0 + (dot(ring[i] - o, r) - v0) * a / (a - b));
    }
    std::sort(v.begin(), v.end());
    return v;
}
double street_at(const Place& at, V2d p) { return at.street ? at.street(p) : 1e9; }
bool built_at(const Place& at, V2d p) { return (at.built && at.built(p)) || (at.dug && at.dug(p)); }
bool dug_between(const Place& at, const Cut& a, const Cut& b) { // is there a hole anywhere under that piece?
    if (!at.dug) return false;
    const int n = (std::max)(1, static_cast<int>(std::ceil(len(b.o - a.o)))), m = (std::max)(1, static_cast<int>(std::ceil((std::max)(a.hi - a.lo, b.hi - b.lo))));
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= m; ++j) {
            const double k = static_cast<double>(i) / n, f = static_cast<double>(j) / m;
            const V2d p = a.o + a.r * (a.lo + (a.hi - a.lo) * f), q = b.o + b.r * (b.lo + (b.hi - b.lo) * f);
            if (at.dug(p + (q - p) * k)) return true;
        }
    return false;
}

std::vector<V2d> evenly(const std::vector<V2d>& line, double step) {
    std::vector<double> s{0};
    for (std::size_t i = 1; i < line.size(); ++i) s.push_back(s.back() + len(line[i] - line[i - 1]));
    if (line.size() < 2 || s.back() < 0.5) return {};
    const int n = (std::max)(1, static_cast<int>(std::lround(s.back() / step)));
    std::vector<V2d> o;
    std::size_t k = 0;
    for (int i = 0; i <= n; ++i) {
        const double q = s.back() * i / n;
        while (k + 2 < line.size() && s[k + 1] < q) ++k;
        const double l = s[k + 1] - s[k];
        o.push_back(line[k] + (line[k + 1] - line[k]) * (l > 1e-9 ? (std::clamp)((q - s[k]) / l, 0.0, 1.0) : 0.0));
    }
    return o;
}
V2d way_at(const std::vector<V2d>& p, std::size_t i) { return norm(p[(std::min)(i + 1, p.size() - 1)] - p[i ? i - 1 : 0]); }

} // namespace

// ---- countries ----

Look look_of(const std::string& cc, int year) {
    Look l;
    l.cc = cc;
    const Rgb white{242, 242, 238}, black{28, 28, 30}, brick{152, 76, 54}, none{-1, -1, -1};
    const auto english = [&] { // as the English railways built them all over the world
        l.canopy = Canopy::iron, l.house = 'e', l.wall = brick, l.roof = {126, 128, 128};
    };
    if (cc == "AR") {
        english();
        l.high = 1.05, l.wide = 4.0, l.usual = 180, l.halt = 120, l.paving = 't', l.sheet = {96, 122, 104}, l.roof = {116, 122, 118}, l.iron = {44, 74, 58}, l.door = {42, 76, 58};
        l.board = {22, 112, 168};
    } else if (one_of(cc, {"UY", "PY", "CL", "BO", "PE", "CO", "EC", "VE", "MX", "CR", "CU", "DO", "PR"})) {
        english();
        l.high = cc == "CL" ? 1.05 : 0.6, l.wide = 3.6, l.usual = 120, l.halt = 80, l.paving = 't', l.sheet = {150, 88, 66}, l.board = {24, 66, 118};
        if (cc != "UY") l.house = 'p', l.wall = {212, 194, 150};
    } else if (cc == "BR") {
        l.high = 1.1, l.wide = 4.5, l.usual = 170, l.halt = 120, l.paving = 'a', l.canopy = Canopy::butterfly, l.house = 'c', l.board = {20, 52, 104};
    } else if (one_of(cc, {"GB", "IM", "JE", "GG", "IE"})) {
        english();
        l.high = 0.915, l.wide = 3.2, l.usual = 130, l.halt = 80, l.paving = 'a', l.edge = 'b', l.brick_front = true, l.iron = {52, 62, 92}, l.trim = {232, 226, 204}, l.sheet = {104, 106, 110}, l.roof = {92, 96, 104};
        l.door = {40, 52, 88}, l.board = white, l.ink = {24, 26, 44}, l.rim = {24, 26, 44};
        if (cc == "IE") l.iron = {44, 84, 62}, l.door = {38, 86, 62};
    } else if (one_of(cc, {"AU", "NZ", "ZA", "ZW", "KE", "MT"})) {
        english();
        l.high = cc == "NZ" ? 0.7 : 1.0, l.wide = 3.8, l.usual = 160, l.halt = 100, l.paving = 'a', l.edge = cc == "ZA" ? 'l' : 'y', l.brick_front = true, l.sheet = {156, 158, 156}, l.iron = {92, 44, 40}, l.board = {20, 56, 110};
    } else if (one_of(cc, {"IN", "PK", "BD", "LK", "MM"})) {
        english();
        l.high = 0.8, l.wide = 5.0, l.usual = 300, l.halt = 160, l.edge = 'y', l.brick_front = true, l.wall = {168, 84, 60}, l.sheet = {150, 152, 150}, l.board = {232, 190, 36}, l.ink = black, l.rim = black;
    } else if (one_of(cc, {"DE", "AT", "LU"})) {
        l.high = cc == "AT" ? 0.55 : 0.76, l.wide = 3.2, l.usual = 160, l.halt = 110, l.edge = 'w', l.house = 'p', l.storeys = 2, l.wall = {188, 128, 96}, l.board = {18, 50, 122}, l.trim = {214, 206, 190};
    } else if (one_of(cc, {"PL", "CZ", "SK", "HU", "SI", "HR", "RS", "RO", "BG", "BA", "MK", "ME", "LT", "LV", "EE"})) {
        l.high = one_of(cc, {"PL", "LT"}) ? 0.76 : 0.55, l.wide = 3.4, l.usual = 180, l.halt = 100, l.edge = cc == "PL" || cc == "CZ" ? 'w' : 'l', l.storeys = 2, l.wall = cc == "HU" ? Rgb{222, 190, 118} : cc == "PL" ? Rgb{176, 96, 70} : Rgb{212, 200, 164}, l.board = {20, 48, 112};
        if (cc == "HU") l.canopy = Canopy::iron, l.sheet = {128, 132, 134}, l.iron = {62, 84, 74};
    } else if (one_of(cc, {"CH", "LI"})) {
        l.high = 0.55, l.wide = 3.4, l.usual = 200, l.halt = 120, l.paving = 'a', l.edge = 'w', l.canopy = Canopy::cantilever, l.storeys = 2, l.wall = {222, 212, 188}, l.board = {20, 58, 140}, l.iron = {92, 98, 104};
    } else if (one_of(cc, {"NL", "BE", "DK", "SE", "NO", "FI"})) {
        l.high = cc == "NL" ? 0.8 : cc == "BE" || cc == "NO" ? 0.76 : 0.55, l.wide = 3.6, l.usual = 200, l.halt = 110, l.edge = 'w', l.canopy = Canopy::cantilever, l.wall = cc == "NL" || cc == "BE" || cc == "DK" ? Rgb{160, 90, 68} : Rgb{206, 170, 104}, l.storeys = 2;
        l.iron = {104, 110, 114}, l.board = {18, 42, 104};
    } else if (one_of(cc, {"FR", "MC"})) {
        l.high = 0.55, l.wide = 3.6, l.usual = 200, l.halt = 110, l.paving = 'a', l.edge = 'w', l.canopy = Canopy::cantilever, l.storeys = 2, l.wall = {224, 208, 176}, l.board = {26, 38, 92}, l.iron = {110, 114, 118};
    } else if (one_of(cc, {"IT", "SM", "VA", "GR", "AL"})) {
        l.high = 0.55, l.wide = 3.8, l.usual = 220, l.halt = 130, l.paving = 't', l.edge = 'l', l.canopy = Canopy::butterfly, l.storeys = 2, l.wall = {206, 142, 92}, l.board = {16, 62, 142}, l.rim = white;
    } else if (one_of(cc, {"ES", "PT", "AD"})) {
        l.high = cc == "PT" ? 0.9 : 0.68, l.wide = 3.8, l.usual = 200, l.halt = 110, l.paving = 't', l.edge = 'y', l.canopy = Canopy::cantilever, l.storeys = 2, l.wall = {232, 226, 208}, l.board = {34, 52, 118}, l.iron = {120, 124, 126};
    } else if (one_of(cc, {"US", "CA"})) {
        l.high = 0.2, l.wide = 4.2, l.usual = 180, l.halt = 110, l.paving = 'a', l.edge = 'd', l.canopy = Canopy::shelter, l.house = 'e', l.wall = {146, 82, 62}, l.roof = {88, 84, 82}, l.iron = {60, 66, 70}, l.board = {20, 60, 104}, l.rim = white;
    } else if (cc == "JP") {
        l.high = 1.1, l.wide = 4.2, l.usual = 180, l.halt = 90, l.paving = 'a', l.edge = 'y', l.canopy = Canopy::butterfly, l.house = 'c', l.iron = {150, 156, 154}, l.sheet = {146, 150, 150}, l.board = white, l.ink = black, l.rim = {40, 110, 80};
    } else if (one_of(cc, {"CN", "HK", "MO", "TW", "KR", "SG", "MY", "TH", "VN", "ID", "PH"})) {
        l.high = one_of(cc, {"TH", "VN", "ID", "PH"}) ? 0.55 : 1.1, l.wide = 5.0, l.usual = 230, l.halt = 140, l.paving = 't', l.edge = 'y', l.canopy = Canopy::cantilever, l.house = 'c', l.iron = {150, 156, 158}, l.board = {20, 66, 140};
    } else if (one_of(cc, {"RU", "UA", "BY", "KZ", "MD", "GE", "AM", "AZ", "UZ"})) {
        l.high = 1.1, l.wide = 4.0, l.usual = 220, l.halt = 150, l.paving = 'a', l.edge = 'l', l.canopy = Canopy::cantilever, l.wall = {222, 206, 160}, l.board = {200, 44, 38}, l.iron = {110, 118, 124};
        if (cc != "RU") l.board = {24, 74, 150};
    } else if (one_of(cc, {"TR", "MA", "DZ", "TN", "EG", "IL", "IR", "SA"})) {
        l.high = cc == "TR" ? 0.76 : 0.68, l.wide = 4.0, l.usual = 200, l.halt = 130, l.paving = 't', l.canopy = Canopy::cantilever, l.wall = {222, 206, 172}, l.board = {20, 58, 122}, l.iron = {112, 118, 122};
    }
    if (year > 1975) { // (whatever the country once built)
        l.canopy = l.canopy == Canopy::shelter ? l.canopy : year > 1995 && l.canopy != Canopy::butterfly ? Canopy::glass : Canopy::cantilever, l.house = 'c', l.wall = {188, 186, 178}, l.iron = {112, 118, 122}, l.sheet = {146, 150, 152}, l.storeys = 1, l.brick_front = false;
    }
    if (l.house == 'c') l.roof = {150, 152, 152}, l.door = {74, 82, 88};
    if (l.rim.r < 0) l.rim = none;
    return l;
}

Rgb sheet_seen(Rgb c, Rgb usual) {
    if (c.r + c.g + c.b < 60) return usual; // (no photo there, or a shadow)
    const float hi = (std::max)({c.r, c.g, c.b}), lo = (std::min)({c.r, c.g, c.b}), sat = (hi - lo) / hi;
    if (sat < 0.10f) return hi > 175 ? Rgb{186, 188, 186} : usual;
    if (c.g >= c.r && c.g >= c.b * 0.98f && sat < 0.45f) return {88, 122, 100}; // (greener than that are the trees over it)
    if (c.r > c.g * 1.22f && c.r > c.b * 1.3f) return {146, 74, 56};
    if (c.b > c.r * 1.18f && c.b > c.g * 1.05f) return {82, 112, 146};
    return usual;
}

// ---- tracks ----

void Tracks::add(std::vector<V2d> raw) {
    Line l;
    for (const V2d p : raw) {
        if (!l.p.empty()) {
            const V2d a = l.p.back();
            const double d = len(p - a);
            if (d < 0.01) continue;
            const int n = (std::max)(1, static_cast<int>(std::ceil(d / 6)));
            for (int i = 1; i < n; ++i) l.p.push_back(a + (p - a) * (static_cast<double>(i) / n));
        }
        l.p.push_back(p);
    }
    if (l.p.size() < 2) return;
    l.s.push_back(0);
    for (std::size_t i = 1; i < l.p.size(); ++i) {
        l.s.push_back(l.s.back() + len(l.p[i] - l.p[i - 1]));
        const V2d m = (l.p[i] + l.p[i - 1]) * 0.5;
        at_[{static_cast<int>(std::floor(m.x / 20)), static_cast<int>(std::floor(m.y / 20))}].push_back({static_cast<int>(lines_.size()), static_cast<int>(i) - 1});
    }
    lines_.push_back(std::move(l));
}

V2d Tracks::spot(const Line& l, double s) const {
    const auto it = std::upper_bound(l.s.begin(), l.s.end(), s);
    const std::size_t i = (std::clamp)(static_cast<std::ptrdiff_t>(it - l.s.begin()) - 1, std::ptrdiff_t{0}, static_cast<std::ptrdiff_t>(l.p.size()) - 2);
    return l.p[i] + (l.p[i + 1] - l.p[i]) * ((s - l.s[i]) / (l.s[i + 1] - l.s[i]));
}

bool crossed(const Tracks& t, V2d a, V2d b) {
    const double l = len(b - a);
    if (l < 0.1) return false;
    const auto v = t.across(a, norm(b - a), l);
    return std::any_of(v.begin(), v.end(), [&](double m) { return m > 0 && m < l; });
}
std::vector<double> Tracks::across(V2d o, V2d r, double reach) const {
    std::vector<double> v;
    if (lines_.empty()) return v;
    const V2d a = o - r * reach, b = o + r * reach;
    const auto c = [](double x) { return static_cast<int>(std::floor(x / 20)); };
    for (int x = c((std::min)(a.x, b.x) - 4); x <= c((std::max)(a.x, b.x) + 4); ++x)
        for (int y = c((std::min)(a.y, b.y) - 4); y <= c((std::max)(a.y, b.y) + 4); ++y) {
            const auto it = at_.find({x, y});
            if (it == at_.end()) continue;
            for (const auto& [l, i] : it->second) {
                const auto& p = lines_[static_cast<std::size_t>(l)].p;
                const V2d u = p[static_cast<std::size_t>(i)] - o, w = p[static_cast<std::size_t>(i) + 1] - o;
                const double du = cross(r, u), dw = cross(r, w);
                if ((du > 0) == (dw > 0) || std::fabs(cross(r, norm(w - u))) < 0.5) continue;
                if (const double t = dot(u, r) + (dot(w, r) - dot(u, r)) * du / (du - dw); std::fabs(t) <= reach) v.push_back(t);
            }
        }
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [](double p, double q) { return q - p < 0.35; }), v.end());
    return v;
}

Tracks::On Tracks::nearest(V2d p, double reach) const {
    On o;
    const auto c = [](double x) { return static_cast<int>(std::floor(x / 20)); };
    for (int x = c(p.x - reach - 3); x <= c(p.x + reach + 3); ++x)
        for (int y = c(p.y - reach - 3); y <= c(p.y + reach + 3); ++y) {
            const auto it = at_.find({x, y});
            if (it == at_.end()) continue;
            for (const auto& [l, i] : it->second) {
                const auto& q = lines_[static_cast<std::size_t>(l)];
                const V2d a = q.p[static_cast<std::size_t>(i)], b = q.p[static_cast<std::size_t>(i) + 1];
                double t = 0;
                if (const double d = seg_dist(p, a, b, &t); d < o.gap && d <= reach)
                    o.gap = d, o.p = a + (b - a) * t, o.d = norm(b - a), o.line = l, o.s = q.s[static_cast<std::size_t>(i)] + len(b - a) * t;
            }
        }
    return o;
}

bool by_tram_only(const std::vector<V2d>& p, const Tracks& all, const Tracks& trains) {
    bool tram = false;
    for (const V2d q : p) {
        if (trains.nearest(q, 12).line >= 0) return false;
        tram = tram || all.nearest(q, 12).line >= 0;
    }
    return tram;
}

std::vector<V2d> Tracks::stretch(const On& at, double back, double on) const {
    std::vector<V2d> out;
    if (at.line < 0) return out;
    const auto walk = [&](int way, double far_) { // the points past the place, that way
        std::vector<V2d> v;
        int l = at.line, turn = way;
        double s = at.s, left = far_, done = 5;
        for (int guard = 0; guard < 12; ++guard) {
            const Line& q = lines_[static_cast<std::size_t>(l)];
            const double room = turn > 0 ? q.s.back() - s : s;
            for (; done <= (std::min)(room, left) + 1e-9; done += 5) v.push_back(spot(q, s + turn * done));
            if (room >= left) break;
            left -= room, done -= room;
            const V2d end = turn > 0 ? q.p.back() : q.p.front(), d = turn > 0 ? way_at(q.p, q.p.size() - 1) : way_at(q.p, 0) * -1.0;
            int next = -1, nt = 0;
            for (std::size_t j = 0; j < lines_.size() && next < 0; ++j) { // (it goes on under another number)
                if (static_cast<int>(j) == l) continue;
                const Line& w = lines_[j];
                if (len(w.p.front() - end) < 2 && dot(way_at(w.p, 0), d) > 0.95) next = static_cast<int>(j), nt = 1;
                else if (len(w.p.back() - end) < 2 && dot(way_at(w.p, w.p.size() - 1), d) < -0.95) next = static_cast<int>(j), nt = -1;
            }
            if (next < 0) break;
            l = next, turn = nt, s = nt > 0 ? 0.0 : lines_[static_cast<std::size_t>(next)].s.back();
        }
        return v;
    };
    out = walk(-1, back);
    std::reverse(out.begin(), out.end());
    out.push_back(at.p);
    const auto more = walk(1, on);
    out.insert(out.end(), more.begin(), more.end());
    return out;
}

// ---- platforms ----

namespace {
// The free edge brought in where a street or a house is; and no sudden steps in it.
void narrowed(std::vector<Cut>& v, bool low, const Place& at) {
    const double least = low ? 1.2 : 1.5;
    for (auto& c : v) {
        if (!c.ok) continue;
        if (c.rail_lo && c.rail_hi) {
            c.ok = c.hi - c.lo >= least && street_at(at, c.o + c.r * ((c.lo + c.hi) / 2)) > 0.2;
            continue;
        }
        const bool from_hi = c.rail_hi; // (measured from the edge by the track)
        const double w = c.hi - c.lo;
        double got = 0;
        for (double q = 0.4; q <= w + 1e-9; q += 0.2) {
            const V2d p = c.o + c.r * (from_hi ? c.hi - q : c.lo + q);
            if (street_at(at, p) < 0.25 || built_at(at, p)) break;
            got = q + 0.2 > w ? w : q;
        }
        (from_hi ? c.lo : c.hi) = from_hi ? c.hi - got : c.lo + got;
        c.ok = got >= least;
    }
    for (int turn = 0; turn < 2; ++turn, std::reverse(v.begin(), v.end()))
        for (std::size_t i = 1; i < v.size(); ++i) {
            Cut &a = v[i - 1], &b = v[i];
            if (!a.ok || !b.ok || a.rail_hi != b.rail_hi || a.rail_lo != b.rail_lo) continue;
            const double most = a.hi - a.lo + 0.14 * len(b.o - a.o);
            if (b.hi - b.lo <= most) continue;
            if (b.rail_hi && !b.rail_lo) b.lo = b.hi - most;
            else if (!b.rail_hi) b.hi = b.lo + most;
        }
}
} // namespace

std::vector<Cut> along_line(const std::vector<V2d>& line, double wide, bool low, const Place& at) {
    const double off = low ? kTramClear : kClear;
    const auto pts = evenly(line, 5);
    std::vector<Cut> v;
    std::vector<std::vector<double>> rails;
    int votes = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        Cut c;
        V2d d = way_at(pts, i);
        if (at.tracks)
            if (const auto t = at.tracks->nearest(pts[i], 9); t.line >= 0 && std::fabs(dot(t.d, d)) > 0.94) d = t.d * (dot(t.d, d) < 0 ? -1.0 : 1.0);
        c.o = pts[i], c.r = right_of(d);
        rails.push_back(at.tracks ? at.tracks->across(c.o, c.r, 14) : std::vector<double>{});
        double m = 0, least = 1e9;
        for (const double q : rails.back())
            if (std::fabs(q) < least) least = std::fabs(q), m = q;
        votes += least > 8 || std::fabs(m) < 0.4 ? 0 : m > 0 ? 1 : -1;
        v.push_back(c);
    }
    const double s = votes < 0 ? -1 : 1; // the side its track is on
    std::vector<std::pair<double, double>> by(v.size(), {1e9, 1e9}); // to the track on that side, to the one on the other; along s
    int central = 0, sided = 0; // (one answer for all of it: drawn nearer to the middle of the two than to where a side one would be?)
    for (std::size_t i = 0; i < v.size(); ++i) {
        auto& [mine, other] = by[i];
        for (const double q : rails[i]) {
            const double m = q * s;
            if (m > -0.4 && m < mine) mine = m;
            if (m <= -0.4 && -m < other) other = -m;
        }
        if (mine < 1e8 && other < 1e8 && mine + other - 2 * off < 12) ++(std::fabs(other - mine) / 2 < std::fabs(mine - off - wide / 2) ? central : sided);
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        Cut& c = v[i];
        const auto [mine, other] = by[i];
        if (mine > wide / 2 + off + 3.5) { // (no track by it)
            c.lo = -wide / 2, c.hi = wide / 2;
            continue;
        }
        const double edge = mine - off, room = edge + other - off;
        const bool both = other < 1e8 && (room < wide + 1.6 || (central > sided && room < 12));
        const double from = both ? -(other - off) : edge - wide;
        if (s > 0) c.hi = edge, c.lo = from, c.rail_hi = true, c.rail_lo = both;
        else c.lo = -edge, c.hi = -from, c.rail_lo = true, c.rail_hi = both;
    }
    narrowed(v, low, at);
    return v;
}

std::vector<Cut> across_ring(const std::vector<V2d>& ring, bool low, const Place& at) {
    std::vector<Cut> v;
    if (ring.size() < 3) return v;
    const TurnedBox b = box_round(ring);
    if (b.l < 3 || b.w < 1.2) return v;
    const bool long_ = b.l >= 12 && b.l >= b.w * 2.5;
    if (!long_ && area_of(ring) < b.l * b.w * 0.72) return v; // (its box would lie on the tracks)
    const double off = low ? kTramClear : kClear;
    const int n = (std::max)(2, static_cast<int>(b.l / 6));
    std::vector<V2d> mids;
    std::vector<double> wides;
    for (int i = 0; i <= n; ++i) {
        const V2d o = b.c + b.d * ((static_cast<double>(i) / n - 0.5) * (b.l - 0.6)), r = right_of(b.d);
        const auto q = crossings(ring, o, r);
        double lo = 0, hi = 0;
        for (std::size_t j = 0; j + 1 < q.size(); j += 2)
            if (q[j + 1] - q[j] > hi - lo) lo = q[j], hi = q[j + 1];
        if (hi - lo > 0.3) mids.push_back(o + r * ((lo + hi) / 2)), wides.push_back(hi - lo);
    }
    if (long_ && mids.size() > 4) { // (an end that is cut askew: what the box's line finds there is not its middle)
        if (wides.back() < wides[wides.size() - 2] * 0.75) mids.pop_back(), wides.pop_back();
        if (wides[0] < wides[1] * 0.75) mids.erase(mids.begin()), wides.erase(wides.begin());
    }
    if (mids.size() < 2) return v;
    for (std::size_t i = 0; i < mids.size(); ++i) { // (square to its own middle line: in a curve the box's are not)
        Cut c;
        c.o = mids[i], c.r = right_of(long_ ? way_at(mids, i) : dot(b.d, mids.back() - mids.front()) < 0 ? b.d * -1.0 : b.d);
        if (at.tracks && long_)
            if (const auto t = at.tracks->nearest(c.o, wides[i] / 2 + 3.2); t.line >= 0 && std::fabs(dot(t.d, right_of(c.r))) > 0.94) c.r = right_of(t.d) * (dot(right_of(t.d), c.r) < 0 ? -1.0 : 1.0);
        const auto q = crossings(ring, c.o, c.r);
        c.ok = false;
        for (std::size_t j = 0; j + 1 < q.size(); j += 2)
            if (q[j] <= 0 && q[j + 1] >= 0) c.lo = q[j], c.hi = q[j + 1], c.ok = true;
        const double mid = (c.lo + c.hi) / 2;
        if (at.tracks && c.ok)
            for (const double m : at.tracks->across(c.o, c.r, (c.hi - c.lo) / 2 + 3.2)) {
                // (up to where a train goes by, no farther from it than one steps over)
                if (m < mid) {
                    if (const double e = m + off; e > c.lo - 1.3) c.lo = e, c.rail_lo = true;
                } else if (const double e = m - off; e < c.hi + 1.3 && !c.rail_hi) c.hi = e, c.rail_hi = true;
            }
        if (low && c.hi > c.lo) { // (streets are drawn a little wider or narrower than they are: a narrower platform, not none)
            const double o = (c.lo + c.hi) / 2, half = (std::min)((c.hi - c.lo) / 2, street_at(at, c.o + c.r * o));
            c.lo = o - half, c.hi = o + half;
        }
        c.ok = c.ok && c.hi - c.lo >= 1.2 && street_at(at, c.o + c.r * ((c.lo + c.hi) / 2)) >= (c.hi - c.lo) / 2 - 0.4; // (not over a street, but over one in a tunnel it is right)
        v.push_back(c);
    }
    return v;
}

double long_of(const std::vector<Cut>& c) {
    double s = 0;
    for (std::size_t i = 1; i < c.size(); ++i) s += len(c[i].o - c[i - 1].o);
    return s;
}

std::vector<std::vector<Cut>> stretches(const std::vector<Cut>& cuts, double high, bool low, const Place& at) {
    std::vector<std::vector<Cut>> out;
    std::vector<Cut> cur;
    const auto done = [&] {
        if (cur.size() >= 2 && long_of(cur) >= (low ? 3.0 : 12.0)) out.push_back(cur);
        cur.clear();
    };
    for (const auto& c : cuts) {
        if (c.ok && !cur.empty() && dug_between(at, cur.back(), c)) done();
        if (c.ok) cur.push_back(c);
        else done();
    }
    done();
    for (auto& v : out)
        for (int end = 0; end < 2; ++end, std::reverse(v.begin(), v.end())) { // (twice turned round: as it was)
            const Cut& e = v.back();
            const V2d d = norm(e.o - v[v.size() - 2].o);
            for (const double slope : {9.0, 6.0}) {
                const double l = (std::max)(1.5, high * slope);
                Cut c = e;
                c.o = e.o + d * l, c.down = true;
                if (at.tracks && (e.rail_lo || e.rail_hi))
                    if (const auto t = at.tracks->nearest(c.o, 16); t.line >= 0 && std::fabs(dot(t.d, d)) > 0.9) c.r = right_of(t.d) * (dot(right_of(t.d), e.r) < 0 ? -1.0 : 1.0);
                const double off = low ? kTramClear : kClear, mid = (c.lo + c.hi) / 2;
                double lo = -1e9, hi = 1e9;
                if (at.tracks)
                    for (const double m : at.tracks->across(c.o, c.r, 14)) (m < mid ? lo : hi) = m < mid ? (std::max)(lo, m + off) : (std::min)(hi, m - off);
                const double w = c.hi - c.lo;
                if (e.rail_lo && lo > -1e8) c.lo = lo, c.hi = (std::min)(hi, e.rail_hi ? hi : lo + w);
                else if (e.rail_hi && hi < 1e8) c.hi = hi, c.lo = (std::max)(lo, hi - w);
                else c.lo = (std::max)(c.lo, lo), c.hi = (std::min)(c.hi, hi);
                bool free = c.hi - c.lo >= 1.2 && c.hi - c.lo < w + 4;
                for (double q = 0.5; q <= l + 0.6 && free; q += 1.0)
                    for (const double f : {0.12, 0.5, 0.88}) {
                        const double k = q / l;
                        const V2d p = e.o + (c.o - e.o) * k + c.r * ((e.lo + (c.lo - e.lo) * k) * (1 - f) + (e.hi + (c.hi - e.hi) * k) * f);
                        free = free && street_at(at, p) > 0.2 && !built_at(at, p);
                    }
                if (!free) continue;
                v.push_back(c);
                break;
            }
        }
    return out;
}

double gap_to(const Cut& a, const Cut& b, V2d p) {
    const V2d d = b.o - a.o;
    const double l = len(d);
    if (l < 1e-6) return len(p - a.o);
    const double t = dot(p - a.o, d) / (l * l), k = (std::clamp)(t, 0.0, 1.0);
    const V2d o = a.o + d * k, r = norm(a.r * (1 - k) + b.r * k);
    const double v = dot(p - o, r), side = (std::max)(a.lo * (1 - k) + b.lo * k - v, v - a.hi * (1 - k) - b.hi * k), past = (t < 0 ? -t : t > 1 ? t - 1 : 0) * l;
    return past <= 0 ? side : side > 0 ? std::hypot(side, past) : past;
}

Where where(const std::vector<Cut>& c, double s) {
    Where w;
    if (c.empty()) return w;
    std::size_t i = 0;
    double q = 0;
    for (; i + 2 < c.size(); ++i) {
        const double l = len(c[i + 1].o - c[i].o);
        if (q + l >= s) break;
        q += l;
    }
    const Cut &a = c[i], &b = c[(std::min)(i + 1, c.size() - 1)];
    const double l = len(b.o - a.o), k = l > 1e-9 ? (std::clamp)((s - q) / l, 0.0, 1.0) : 0.0;
    const auto mix = [&](double x, double y) { return x + (y - x) * k; };
    w.o = a.o + (b.o - a.o) * k, w.r = norm(a.r * (1 - k) + b.r * k);
    w.lo = mix(a.lo, b.lo), w.hi = mix(a.hi, b.hi), w.z = mix(a.z, b.z), w.foot_lo = mix(a.foot_lo, b.foot_lo), w.foot_hi = mix(a.foot_hi, b.foot_hi);
    w.rail_lo = k < 0.5 ? a.rail_lo : b.rail_lo, w.rail_hi = k < 0.5 ? a.rail_hi : b.rail_hi;
    return w;
}

double along(const std::vector<Cut>& c, V2d p) {
    double best = 1e18, at = 0, s = 0;
    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        double t = 0;
        const double l = len(c[i + 1].o - c[i].o);
        if (const double d = seg_dist(p, c[i].o, c[i + 1].o, &t); d < best) best = d, at = s + l * t;
        s += l;
    }
    return at;
}

// ---- nobody drew them ----

std::vector<std::vector<V2d>> unmapped(const Halt& h, const Tracks& t, const Look& l) {
    std::vector<std::vector<V2d>> out;
    const auto on = t.nearest(h.p, 45);
    if (on.line < 0) return out;
    const double half = (h.small_ ? l.halt : l.usual) * 0.5;
    const auto way = t.stretch(on, half, half);
    if (way.size() < 5) return out;
    // the tracks beside each other there, no farther apart than a platform between them is wide
    const V2d r = right_of(on.d);
    std::vector<double> at;
    for (const double m : t.across(on.p, r, 40)) at.push_back(m);
    std::size_t me = 0;
    for (std::size_t i = 0; i < at.size(); ++i)
        if (std::fabs(at[i]) < std::fabs(at[me])) me = i;
    if (at.empty()) return out;
    std::size_t a = me, b = me;
    while (a > 0 && at[a] - at[a - 1] < 15.5) --a;
    while (b + 1 < at.size() && at[b + 1] - at[b] < 15.5) ++b;
    std::vector<double> mids;
    std::set<std::size_t> served;
    for (std::size_t i = a; i < b; ++i)
        if (at[i + 1] - at[i] >= 2 * kClear + 2.8) mids.push_back((at[i] + at[i + 1]) / 2), served.insert(i), served.insert(i + 1);
    const double out_by = kClear + l.wide / 2;
    if (a == b) {
        const double side = dot(h.p - on.p, r); // (its own building's side, else where who waits for the train on the right track stands)
        mids.push_back(at[a] + (std::fabs(side) > 2.5 ? (side > 0 ? 1 : -1) : h.left ? -1 : 1) * out_by);
    } else {
        if (!served.count(a)) mids.push_back(at[a] - out_by);
        if (!served.count(b)) mids.push_back(at[b] + out_by);
    }
    std::sort(mids.begin(), mids.end());
    for (const double m : mids) {
        std::vector<V2d> v;
        for (std::size_t i = 0; i < way.size(); ++i) v.push_back(way[i] + right_of(way_at(way, i)) * m);
        out.push_back(std::move(v));
    }
    return out;
}

// ---- outlines ----

Becomes what_is(const Outline& o) {
    const double share = o.area > 0 ? o.on / o.area : 0;
    if (one_of(o.kind, {"roof", "canopy", "carport"})) return share >= 0.25 ? Becomes::roof : Becomes::as_ever;
    const bool some = o.on >= 8 || share >= 0.05;
    if (o.kind == "train_station") {
        if (o.area >= 1000 && (o.through || share < 0.3)) return Becomes::as_ever; // (a terminal, with its hall)
        if (some) return share >= 0.7 ? Becomes::roof : Becomes::both;
        return o.gap < 14 && o.area >= 60 && o.area < 1000 ? Becomes::hall : Becomes::as_ever;
    }
    if (o.kind.empty() || one_of(o.kind, {"yes", "transportation", "public", "service", "hut", "kiosk", "shed"})) {
        if (share >= 0.6) return Becomes::roof;
        if ((o.floors >= 5 || (o.floors >= 3 && !o.inside)) && share < 0.3) return Becomes::as_ever; // (somebody counted them: a house, a little off its place)
        if (some && o.area < 3000) return Becomes::both;
        if (o.gap < 25 && o.area >= 25 && o.area < 1500 && o.floors < 3 && (o.inside || o.rail < 3)) return Becomes::hall;
        return Becomes::as_ever;
    }
    return share >= 0.5 || (some && o.inside && o.area < 3000) ? Becomes::both : Becomes::as_ever;
}

double covered(const std::vector<V2d>& ring, const std::function<double(V2d)>& gap) {
    if (ring.size() < 3) return 0;
    V2d lo = ring[0], hi = ring[0];
    for (const V2d p : ring) lo = {(std::min)(lo.x, p.x), (std::min)(lo.y, p.y)}, hi = {(std::max)(hi.x, p.x), (std::max)(hi.y, p.y)};
    const double step = (std::max)(1.0, std::sqrt((hi.x - lo.x) * (hi.y - lo.y)) / 60);
    int n = 0;
    for (double x = lo.x + step / 2; x < hi.x; x += step)
        for (double y = lo.y + step / 2; y < hi.y; y += step)
            if (const V2d p{x, y}; inside(ring, p) && gap(p) < 0) ++n;
    return n * step * step;
}

std::vector<Span> over_platform(const std::vector<V2d>& ring, const std::vector<Cut>& c) {
    std::vector<Span> v;
    const double l = long_of(c);
    for (double s = 0.5; s < l; s += 1) {
        const Where w = where(c, s);
        int n = 0;
        for (const double f : {0.2, 0.4, 0.6, 0.8}) n += inside(ring, w.at(w.lo + (w.hi - w.lo) * f));
        if (n < 2) continue;
        if (!v.empty() && s - v.back().s1 < 6) v.back().s1 = s + 0.5;
        else v.push_back({s - 0.5, s + 0.5});
    }
    std::erase_if(v, [](const Span& s) { return s.s1 - s.s0 < 4; });
    return v;
}

bool hall_behind(const std::vector<V2d>& ring, const std::vector<Cut>& c, const Place& at, Hall& out) {
    double best = 0;
    const double l = long_of(c);
    double from = 0, to = l; // (not on its ramps)
    if (c.size() > 2 && c.front().down) from = len(c[1].o - c[0].o);
    if (c.size() > 2 && c.back().down) to = l - len(c[c.size() - 1].o - c[c.size() - 2].o);
    for (const int side : {1, -1}) {
        std::vector<double> deep;
        const int n = static_cast<int>(to - from);
        for (int i = 0; i <= n; ++i) {
            const Where w = where(c, from + i);
            double got = 0;
            if (!(side > 0 ? w.rail_hi : w.rail_lo))
                for (double q = 0.25; q < 10.6; q += 0.5) {
                    const V2d p = w.at(side > 0 ? w.hi + q : w.lo - q);
                    if ((!inside(ring, p) && q > 0.9) || street_at(at, p) < 0.8 || (at.tracks && at.tracks->nearest(p, 2.6).line >= 0)) break;
                    got = q + 0.25;
                }
            deep.push_back(got);
        }
        for (int i = 0; i < n; ++i) {
            double least = 1e9;
            for (int j = i; j <= n && j - i <= 38; ++j) {
                least = (std::min)(least, deep[static_cast<std::size_t>(j)]);
                if (least < 3.6) break;
                const double wide = j - i, d = (std::min)(least, 9.0);
                if (wide < 7 || wide > (std::max)(14.0, d * 4.2)) continue;
                if (const double good = wide * d; good > best + 1e-9) best = good, out.side = side, out.at = {from + i, from + j}, out.deep = d;
            }
        }
    }
    if (best <= 0) return false;
    const double spare = (out.at.s1 - out.at.s0 - std::floor((out.at.s1 - out.at.s0 - 0.05) / kBay) * kBay - 0.05) / 2; // (whole bays)
    out.at.s0 += spare, out.at.s1 -= spare;
    // a straight front: past everything of the platform's edge between its two ends
    const auto edge = [&](double s) {
        const Where w = where(c, s);
        return w.at(out.side > 0 ? w.hi : w.lo);
    };
    const V2d p0 = edge(out.at.s0), p1 = edge(out.at.s1), d = norm(p1 - p0);
    out.back = right_of(d) * static_cast<double>(out.side);
    double push = 0;
    for (double s = out.at.s0; s <= out.at.s1; s += 1) push = (std::max)(push, dot(edge(s) - p0, out.back));
    out.wide = len(p1 - p0), out.deep -= push;
    out.d = right_of(out.back);
    out.a = (dot(out.d, d) > 0 ? p0 : p1) + out.back * push;
    return out.deep >= 3;
}

bool hall_alone(const std::vector<V2d>& ring, const Place& at, Hall& out) {
    if (ring.size() < 3 || !at.tracks) return false;
    const TurnedBox b = box_round(ring);
    if (b.l < 5 || b.l > 48 || b.w < 3.4 || b.w > 14 || area_of(ring) < b.l * b.w * 0.7) return false;
    const auto t = at.tracks->nearest(b.c, 45);
    if (t.line < 0) return false;
    V2d back = right_of(b.d);
    if (dot(b.c - t.p, back) < 0) back = back * -1.0;
    out = {};
    out.back = back, out.d = right_of(back), out.wide = b.l, out.deep = b.w;
    out.a = b.c - out.d * (b.l / 2) - back * (b.w / 2);
    for (double x = 0; x <= b.l; x += (std::max)(0.5, b.l / 8))
        for (const double y : {0.0, b.w})
            if (const V2d p = out.a + out.d * x + back * y; street_at(at, p) < 0.2 || at.tracks->nearest(p, 2.4).line >= 0) return false;
    return true;
}

void meet(std::vector<Cut>& c, const Hall& h) {
    if (!h.side) return;
    std::vector<Cut> v;
    double s = 0;
    const auto touch = [&](Cut& q) {
        const double k = dot(q.r, h.back);
        if (std::fabs(k) < 0.7) return;
        const double t = dot(h.a - q.o, h.back) / k;
        if (h.side > 0) q.hi = (std::max)(q.hi, t);
        else q.lo = (std::min)(q.lo, t);
    };
    for (std::size_t i = 0; i < c.size(); ++i) {
        if (i) {
            const double l = len(c[i].o - c[i - 1].o);
            for (const double e : {h.at.s0, h.at.s1})
                if (e > s + 0.3 && e < s + l - 0.3) { // (one more where it begins, where it ends)
                    const Where w = where(c, e);
                    Cut q = c[i - 1];
                    q.o = w.o, q.r = w.r, q.lo = w.lo, q.hi = w.hi, q.down = false;
                    touch(q), v.push_back(q);
                }
            s += l;
        }
        Cut q = c[i];
        if (s > h.at.s0 - 0.31 && s < h.at.s1 + 0.31) touch(q);
        v.push_back(q);
    }
    c = std::move(v);
}

std::vector<Span> roof_spans(double length, double mid, int told, bool small_, std::vector<Span> mapped) {
    const auto round = [&](double l) {
        l = (std::min)(l, length - 2);
        const double c = (std::clamp)(mid, l / 2 + 1, length - l / 2 - 1);
        return Span{c - l / 2, c + l / 2};
    };
    if (!mapped.empty()) {
        std::sort(mapped.begin(), mapped.end(), [](const Span& a, const Span& b) { return a.s0 < b.s0; });
        std::vector<Span> v;
        for (Span s : mapped) {
            s.s0 = (std::max)(s.s0, 0.0), s.s1 = (std::min)(s.s1, length);
            if (!v.empty() && s.s0 < v.back().s1 + 5) v.back().s1 = (std::max)(v.back().s1, s.s1);
            else if (s.s1 - s.s0 > 3) v.push_back(s);
        }
        return v;
    }
    if (length < 6) return {};
    if (told == 2) return {round(length * 0.85)};
    if (small_) return {round(5.2)};
    if (told == 1) return {round((std::clamp)(length * 0.16, 9.0, 32.0))};
    return length >= 70 ? std::vector<Span>{round((std::clamp)(length * 0.36, 26.0, 76.0))} : std::vector<Span>{};
}

} // namespace omsi::routegen::station
