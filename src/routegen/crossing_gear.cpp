#include "routegen/crossing_gear.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::routegen::gear {
using foot::Face;
using foot::Ink;
using foot::P3;
using foot::Pen;
using foot::Stripe;

Told told_by(const Tags& t) {
    Told o;
    const std::string &b = tag(t, "crossing:barrier"), &l = tag(t, "crossing:light"), &s = tag(t, "crossing:bell"), &g = tag(t, "crossing:supervision"), &g2 = tag(t, "supervised"), &c = tag(t, "crossing");
    if (b == "no" || b == "none") o.arms = Arms::none;
    else if (b == "full" || b == "gate" || b == "gates") o.arms = Arms::full;
    else if (b == "double_half") o.arms = Arms::four;
    else if (!b.empty()) o.arms = Arms::half;
    else if (c == "uncontrolled" || tag(t, "crossing:saltire") == "only") o.arms = Arms::none;
    const auto yes = [](const std::string& v) { return static_cast<signed char>(v.empty() ? -1 : v == "no" || v == "none" ? 0 : 1); };
    o.lamps = yes(l), o.bell = yes(s), o.guard = yes(g.empty() ? g2 : g);
    if (g == "automatic") o.guard = 0;
    return o;
}
void add(Told& a, const Told& b) {
    if (static_cast<int>(b.arms) > static_cast<int>(a.arms)) a.arms = b.arms;
    a.lamps = (std::max)(a.lamps, b.lamps), a.bell = (std::max)(a.bell, b.bell), a.guard = (std::max)(a.guard, b.guard);
}

Form form_of(const std::string& cc) {
    Form f;
    f.cc = cc;
    const auto in = [&](std::initializer_list<const char*> v) { return std::any_of(v.begin(), v.end(), [&](const char* s) { return cc == s; }); };
    if (in({"JP", "KR", "TW", "KP"})) f.stripe = Stripe::yellow_black, f.cross = Form::yellow_black, f.banded = true;
    else if (in({"SE", "FI"})) f.stripe = Stripe::red_yellow, f.cross = Form::yellow_red;
    else if (in({"AR", "UY", "PY", "FR", "BE", "ES", "IT", "PT", "CH", "RO", "GR", "PL", "RU", "UA", "BY", "KZ", "BG", "RS", "HR", "SI", "TR"})) f.cross = Form::red_rim;
    else if (in({"US", "CA", "AU", "NZ", "MX", "BR", "CL", "PE", "CO", "EC", "BO", "ZA", "TH", "IN", "CN", "ID", "MY", "PH", "VN"})) f.cross = Form::black_rim;
    else if (in({"GB", "IE"})) f.cross = Form::none;
    // cabins and somebody in them: where that is still the usual thing
    f.hut = in({"AR", "UY", "IN", "PK", "BD", "LK", "CN", "VN", "TH", "ID", "EG", "RU", "UA", "BY", "KZ", "BO", "PE"});
    f.maze = in({"AR", "UY"});
    if (in({"IN", "PK", "BD", "LK", "CN", "VN", "RU", "UA", "KZ", "GB", "KR"})) f.usual = Arms::full;
    if (in({"AR", "UY", "PY", "CL", "BO", "PE", "CO", "EC", "BR", "MX", "AU", "NZ", "JP", "TW", "TH", "ID", "MY", "PH", "VN", "IE"})) f.sheet.ahead = 'd';
    if (in({"US", "CA"})) f.sheet.ahead = 'r';
    f.sheet.yellow = in({"PL", "SE", "FI", "GR", "IS"});
    if (in({"AR", "UY", "PY", "CL", "BO", "PE", "CO", "EC", "MX", "ES"})) f.sheet.tracks = "V\xC3\x8D" "AS";
    else if (in({"US", "CA", "AU", "NZ", "ZA"})) f.sheet.tracks = "TRACKS";
    else if (in({"BR", "PT"})) f.sheet.tracks = "VIAS";
    return f;
}
Arms arms_of(const Told& t, const Form& f, int rank, int tracks) {
    if (t.arms != Arms::unknown) return t.arms;
    if (f.cc == "AR" || f.cc == "JP" || f.usual == Arms::full) return f.usual; // (nearly every one in their towns)
    return rank >= 1 || tracks >= 2 ? f.usual : Arms::none;
}

double Site::off(V2d p) const {
    double best = 1e9;
    for (const auto& t : tracks) best = (std::min)(best, std::fabs(cross(t.d, p - (c + d * t.y))));
    return best;
}

std::vector<std::vector<std::size_t>> together(const std::vector<double>& along) {
    std::vector<std::size_t> o(along.size());
    for (std::size_t i = 0; i < o.size(); ++i) o[i] = i;
    std::sort(o.begin(), o.end(), [&](std::size_t a, std::size_t b) { return along[a] != along[b] ? along[a] < along[b] : a < b; });
    std::vector<std::vector<std::size_t>> v;
    for (const std::size_t i : o) {
        if (v.empty() || along[i] - along[v.back().back()] > 14) v.emplace_back();
        v.back().push_back(i);
    }
    return v;
}

std::vector<Part> plan(const Site& s, const Form& f, bool left_hand, const std::function<bool(V2d, double)>& room) {
    std::vector<Part> out;
    if (s.tracks.empty()) return out;
    const int n = static_cast<int>(s.tracks.size());
    const Arms arms = arms_of(s.told, f, s.rank, n);
    const bool lamps = s.told.lamps >= 0 ? s.told.lamps > 0 : arms != Arms::none ? f.lamps : f.lamps && s.rank >= 1;
    const bool bell = s.told.bell >= 0 ? s.told.bell > 0 : lamps;
    const bool guard = arms != Arms::none && (s.told.guard >= 0 ? s.told.guard > 0 : f.hut);
    const auto free_ = [&](V2d p, double r) { return !room || room(p, r); };
    bool cabin = false;
    for (const double w : {-1.0, 1.0}) { // the two ways one comes to it: from the side where y goes on in the sense w
        const V2d to_him = s.d * w;
        const double most = s.reach[w > 0 ? 1 : 0];
        const double drives = (left_hand ? -1.0 : 1.0) * -w; // x of the side who comes there drives on (right of -to_him is -right * w)
        const bool comes = w > 0 ? s.against : s.ahead; // does anybody drive in from there?
        const auto walk = [&](double x) { return x > 0 ? s.wr : s.wl; };
        const auto edge = [&](double side) { return side * (s.half + kOff); };
        // how far out its post stands on that side: clear of a train, and of the arm's own weights
        const auto place = [&](double side, double clear, double r, double from, double& y) {
            for (double k = from; k < (std::min)(from + 30.0, most); k += 0.25) {
                const V2d p = s.at(edge(side), w * k);
                if (s.off(p) < clear) continue;
                for (double more = 0; more <= 3.0; more += 0.5)
                    if (const V2d q = s.at(edge(side), w * (k + more)); s.off(q) >= clear && free_(q, r)) return y = k + more, true;
                return false;
            }
            return false;
        };
        double lo = 1e9, hi = -1e9;
        for (const auto& t : s.tracks) lo = (std::min)(lo, t.y * w), hi = (std::max)(hi, t.y * w);
        const double begin = (std::max)(0.0, hi - 2.0);
        double nearest = 1e9; // the first post who comes there meets
        const auto arm = [&](double side, double reach) {
            double y = 0;
            if (!place(side, 3.5, 0.35, begin, y)) return false;
            Part a;
            a.what = Part::arm, a.p = s.at(edge(side), w * y), a.out = to_him, a.in = right_of(s.d) * -side, a.reach = reach;
            out.push_back(a);
            Part m;
            m.what = Part::mast, m.p = s.at(edge(side), w * (y + 1.15)), m.out = to_him, m.in = a.in, m.lamps = lamps, m.bell = bell && side == drives, m.tracks = n;
            if (free_(m.p, 0.3) && y + 1.15 < most) out.push_back(m), y += 1.15;
            nearest = (std::min)(nearest, y);
            return true;
        };
        const bool both_ways = s.ahead && s.against;
        const double lane = both_ways ? s.half : 2 * s.half; // what of the street an arm on the driver's side closes
        if (arms == Arms::half && comes) {
            if (!both_ways && lane > 6.5) arm(drives, s.half - 0.15 + kOff), arm(-drives, s.half - 0.15 + kOff);
            else arm(drives, lane - 0.15 + kOff);
        } else if (arms == Arms::full || arms == Arms::four) {
            if (arms == Arms::four || 2 * s.half > 8.2) arm(drives, s.half - 0.15 + kOff), arm(-drives, s.half - 0.15 + kOff);
            else arm(comes ? drives : -drives, 2 * s.half + kOff);
        } else if (comes && (f.cross != Form::none || lamps)) {
            double y = 0;
            if (place(drives, 4.0, 0.35, begin, y)) {
                Part m;
                m.what = lamps ? Part::mast : Part::cross, m.p = s.at(edge(drives), w * y), m.out = to_him, m.in = right_of(s.d) * -drives, m.lamps = lamps, m.bell = bell, m.tracks = n;
                out.push_back(m), nearest = y;
            }
        }
        if (nearest > 1e8) nearest = hi + 5.0;
        if (comes && nearest + 2.2 < most) { // where one waits, across the lanes that come
            Part l;
            l.what = Part::line, l.out = to_him, l.in = right_of(s.d) * -drives;
            const double x0 = both_ways ? 0.12 : -drives * (s.half - 0.25), x1 = drives * (s.half - 0.25);
            l.p = s.at((both_ways ? drives * x0 + x1 : x0 + x1) * 0.5, w * (nearest + 1.6));
            l.reach = std::fabs(x1 - (both_ways ? drives * x0 : x0));
            out.push_back(l);
        }
        for (const double side : {-1.0, 1.0}) { // those on foot: on each sidewalk, before the tracks
            const double wide = walk(side);
            if (!f.maze || arms == Arms::none || wide < 1.9) continue;
            const double from = side == drives || arms == Arms::four || arms == Arms::full ? nearest + 1.3 : hi;
            const double mid = side * (s.half + wide * 0.5);
            for (double y = (std::max)(from, begin); y < most - 1; y += 0.5) {
                const double r = wide * 0.5 - 0.1;
                if (s.off(s.at(side * s.half, w * y)) < 3.6 || s.off(s.at(side * (s.half + wide), w * y)) < 3.6) continue;
                if (!free_(s.at(mid, w * (y + 0.7)), (std::min)(r, 1.0))) continue;
                Part m;
                m.what = Part::maze, m.p = s.at(mid, w * y), m.out = to_him, m.in = right_of(s.d) * -side, m.reach = wide;
                out.push_back(m);
                break;
            }
        }
        if (guard && !cabin) // the cabin, behind the sidewalk on the side nobody comes by: it sees both ways of the street
            for (const double side : {-drives, drives}) {
                for (const double y : {hi + 4.4, hi + 5.4, hi + 6.6, hi + 8.0}) {
                    const V2d p = s.at(side * (s.half + walk(side) + 1.25), w * y);
                    if (y > most || s.off(p) < 3.9 || !free_(p, 1.35)) continue;
                    Part h;
                    h.what = Part::hut, h.p = p, h.out = to_him, h.in = right_of(s.d) * -side;
                    out.push_back(h), cabin = true;
                    break;
                }
                if (cabin) break;
            }
        if (comes && s.rank >= 0) // the sign that says it is there, as far before it as the block lets
            for (double y = (std::min)(nearest + 45.0, most - 9.0); y > nearest + 14; y -= 5)
                if (const V2d p = s.at(drives * (s.half + 0.65), w * y); walk(drives) > 0.9 && free_(p, 1.2)) {
                    Part a;
                    a.what = Part::ahead, a.p = p, a.out = to_him, a.in = right_of(s.d) * -drives;
                    out.push_back(a);
                    break;
                }
    }
    return out;
}

// ---- drawing ----
void draw_floor(Pen& q, const Site& s, const std::function<double(V2d)>& surface, bool rubber) {
    constexpr double kRail = 0.7525, kHead = 0.036, kOn = 0.119, kUp = 0.262; // (over the splines: on the asphalt, which is at 0.10; on a sidewalk, at 0.25)
    for (const auto& t : s.tracks) {
        const double run = cross(s.d, t.d), along = dot(s.d, t.d); // of the track: across the street, along it
        if (std::fabs(run) < 0.35) continue; // (it runs along the street more than across it)
        const double skew = along / -run; // y it goes on for each metre of x to the right
        const double k = 1 / std::fabs(run);
        struct Band {
            double x0, x1, up;
        };
        std::vector<Band> bands;
        if (s.wl > 0.4) bands.push_back({-s.half - s.wl, -s.half, kUp});
        const int cuts = (std::max)(1, static_cast<int>(std::ceil(2 * s.half / 3.5)));
        for (int i = 0; i < cuts; ++i) bands.push_back({-s.half + 2 * s.half * i / cuts, -s.half + 2 * s.half * (i + 1) / cuts, kOn});
        if (s.wr > 0.4) bands.push_back({s.half, s.half + s.wr, kUp});
        // strips along it: panels, rails with the groove inside them, panels (offsets across the track)
        struct Strip {
            double a, b, z;
            int what; // 0 panel, 1 rail, 2 groove
        };
        const double g = kHead + 0.055;
        const Strip strips[] = {{-kRail - 0.56, -kRail - kHead, 0, 0}, {-kRail - kHead, -kRail + kHead, 0.004, 1}, {-kRail + kHead, -kRail + g, 0.001, 2}, {-kRail + g, 0, 0, 0},
                                {0, kRail - g, 0, 0},                  {kRail - g, kRail - kHead, 0.001, 2},       {kRail - kHead, kRail + kHead, 0.004, 1},   {kRail + kHead, kRail + 0.56, 0, 0}};
        for (const Band& b : bands) {
            const auto at = [&](double x, double o, double z) { // the point of the line `o` beside the track over the street's x
                const V2d p = s.at(x, t.y + skew * x + o * k);
                return P3{p.x, p.y, surface(p) + b.up + z};
            };
            const double u0 = b.x0 * k, u1 = b.x1 * k;
            for (const Strip& r : strips) {
                const P3 p0 = at(b.x0, r.a, r.z), p1 = at(b.x1, r.a, r.z), p2 = at(b.x1, r.b, r.z), p3 = at(b.x0, r.b, r.z);
                if (r.what == 0) {
                    const double v0 = std::fabs(r.a) > kRail ? 0.0 : 0.05, v1 = (std::min)(1.0, v0 + (r.b - r.a));
                    if (rubber) q.face(p0, p1, p2, p3, foot::on_rubber(u0, v0), foot::on_rubber(u1, v0), foot::on_rubber(u1, v1), foot::on_rubber(u0, v1));
                    else q.face(p0, p1, p2, p3, foot::on_floor(foot::Floor::concrete, u0, 0.12 + 0.3 * v0), foot::on_floor(foot::Floor::concrete, u1, 0.12 + 0.3 * v0), foot::on_floor(foot::Floor::concrete, u1, 0.12 + 0.3 * v1), foot::on_floor(foot::Floor::concrete, u0, 0.12 + 0.3 * v1));
                } else q.plain(p0, p1, p2, p3, r.what == 1 ? Ink::galva : Ink::night);
            }
            // its edge towards the kerb or the end, seen from the street
            for (const bool far_ : {false, true})
                if (b.up == kUp && (far_ ? b.x1 : b.x0) * (b.x0 < 0 ? -1 : 1) < s.half + 0.01) {
                    const double x = far_ ? b.x1 : b.x0, o = kRail + 0.56;
                    const P3 l = at(x, -o, 0), r = at(x, o, 0), low{0, 0, -0.17};
                    const auto down = [&](P3 p) { return P3{p.x, p.y, p.z + low.z}; };
                    if (far_) q.plain(down(l), down(r), r, l, Ink::dark);
                    else q.plain(down(r), down(l), l, r, Ink::dark);
                }
        }
    }
}

namespace {
P3 up(V2d p, double z) { return {p.x, p.y, z}; }

void crossbuck(Pen& q, V2d p, V2d out, double z, Form::Cross how) { // two boards on their middle
    if (how == Form::none) return;
    const V2d r = right_of(out * -1.0);
    const bool yellow = how == Form::yellow_red || how == Form::yellow_black;
    const Ink in = yellow ? Ink::yellow : Ink::white, rim = how == Form::black_rim || how == Form::yellow_black ? Ink::black : Ink::red;
    const double hl = 0.62, hw = 0.095, a = how == Form::red_ends || how == Form::red_rim ? 0.62 : 0.75; // (half its length, half its width, its slope in radians)
    int layer = 0;
    for (const double s : {-1.0, 1.0}) {
        const double cs = std::cos(a), sn = std::sin(a) * s;
        const double fwd = 0.075 + 0.012 * layer++;
        const auto at = [&](double l, double w, double f) { // l along the board, w across it
            const V2d g = p + r * (l * cs - w * sn) + out * (fwd + f);
            return P3{g.x, g.y, z + l * sn + w * cs};
        };
        const auto board = [&](double l0, double l1, double w, double f, Ink i) { q.plain(at(l0, -w, f), at(l1, -w, f), at(l1, w, f), at(l0, w, f), i); };
        if (how == Form::red_ends) { // white, its last third red
            board(-hl * 0.55, hl * 0.55, hw, 0, in);
            board(-hl, -hl * 0.55, hw, 0, rim), board(hl * 0.55, hl, hw, 0, rim);
        } else board(-hl, hl, hw, 0, rim), board(-hl + 0.025, hl - 0.025, hw - 0.025, 0.004, in);
        q.plain(at(hl, -hw, -0.02), at(-hl, -hw, -0.02), at(-hl, hw, -0.02), at(hl, hw, -0.02), Ink::galva); // (its back)
    }
}

void mast(Pen& q, const Part& p, const Form& f, double z) {
    q.block(p.p, p.out, 0.24, 0.24, z - 0.4, z + 0.10, Ink::grey, Ink::grey);
    if (f.banded) q.striped(up(p.p, z + 0.1), up(p.p, z + 3.3), 0.11, 0.11, f.stripe, 1.2);
    else q.pipe(p.p, 0.055, 0.055, z + 0.1, z + 3.35, 8, Ink::galva);
    const double at = p.lamps ? 2.78 : 2.45;
    crossbuck(q, p.p, p.out, z + at, f.cross);
    if (p.lamps) {
        const V2d r = right_of(p.out * -1.0), c = p.p + p.out * 0.13;
        const double y = z + (f.cross == Form::none ? 2.5 : 1.98);
        q.block(c, r, 0.40, 0.045, y - 0.20, y + 0.20, Ink::black, Ink::black);
        const V2d g = p.p + p.out * 0.19;
        q.sign(up(g, y), p.out, 0.78, 0.38, Face::lamps, 4);
        for (const double s : {-0.18, 0.18}) // (their hoods)
            q.plain(up(g + r * (s - 0.11), y + 0.12), up(g + r * (s - 0.11) + p.out * 0.17, y + 0.10), up(g + r * (s + 0.11) + p.out * 0.17, y + 0.10), up(g + r * (s + 0.11), y + 0.12), Ink::black),
                q.plain(up(g + r * (s + 0.11), y + 0.118), up(g + r * (s + 0.11) + p.out * 0.17, y + 0.098), up(g + r * (s - 0.11) + p.out * 0.17, y + 0.098), up(g + r * (s - 0.11), y + 0.118), Ink::black);
    }
    if (p.tracks == f.sheet.many && !f.sheet.tracks.empty()) q.sign(up(p.p + p.out * 0.09, z + (p.lamps ? 1.52 : 1.85)), p.out, 0.40, 0.40, Face::plate, 4);
    if (p.bell) q.pipe(p.p, 0.13, 0.13, z + 3.35, z + 3.43, 10, Ink::dark), q.pipe(p.p, 0.13, 0.03, z + 3.43, z + 3.52, 10, Ink::dark);
}

void arm(Pen& q, const Part& p, const Form& f, double z) {
    q.block(p.p, p.out, 0.34, 0.28, z - 0.4, z + 0.12, Ink::grey, Ink::grey);
    q.block(p.p, p.out, 0.19, 0.16, z + 0.12, z + 1.05, f.stripe == Stripe::yellow_black ? Ink::yellow : Ink::galva, Ink::dark); // its machine
    q.block(p.p + p.out * 0.195, p.out, 0.005, 0.12, z + 0.25, z + 0.85, Ink::dark, Ink::dark);                                  // (the door of it)
    const V2d hub = p.p + p.out * 0.26; // the arm turns beside the machine, on the side who comes sees
    q.bar(up(p.p, z + 0.92), up(hub + p.out * 0.05, z + 0.92), 0.10, Ink::dark);
    // up: 4 degrees short of upright, over the sidewalk all the way
    const double a = 0.07, ca = std::cos(a), sa = std::sin(a), l = (std::clamp)(p.reach, 2.4, 9.5);
    const auto on = [&](double t) { return up(hub + p.in * (t * sa), z + 0.92 + t * ca); };
    q.striped(on(0.35), on(l), 0.12, 0.05, f.stripe);
    q.bar(on(-0.75), on(0.40), 0.09, Ink::dark);
    const V2d w = hub + p.in * (-0.72 * sa); // the weights at its short end
    for (const double s : {-0.09, 0.09}) q.block(w + p.out * s, p.out, 0.055, 0.17, z + 0.08, z + 0.44, Ink::dark, Ink::dark);
    if (p.reach > 6.5) q.bar(on(l * 0.98), on(l * 0.6), 0.02, Ink::galva);
}

void maze(Pen& q, const Part& p, const Form& f, double z) { // two bent tubes, one from the kerb's side and one from the house's, a step apart
    const double gap = (std::max)(1.2, p.reach * 0.42), l = p.reach - gap - 0.15;
    if (l < 0.4) return;
    int i = 0;
    for (const double side : {1.0, -1.0}) { // in: towards the street
        const V2d o = p.p + p.out * (1.35 * i++), a = o + p.in * (side * (p.reach * 0.5 - 0.10)), b = a - p.in * (side * l);
        for (const V2d e : {a, b}) q.block(e, p.out, 0.09, 0.09, z - 0.2, z + 0.012, Ink::grey, Ink::grey);
        q.striped(up(a, z), up(a, z + 1.02), 0.06, 0.06, f.stripe, 0.6), q.striped(up(b, z), up(b, z + 1.02), 0.06, 0.06, f.stripe, 0.6);
        q.striped(up(a, z + 1.02), up(b, z + 1.02), 0.06, 0.06, f.stripe, 0.6);
        q.bar(up(a, z + 0.55), up(b, z + 0.55), 0.045, Ink::galva);
    }
}

void hut(Pen& q, const Part& p, double z) { // the guard's: walls, a door to the street, windows, a roof of sheet that stands out
    const V2d d = p.out, r = p.in; // (the door looks at the street)
    constexpr double hl = 0.95, hw = 0.85, high = 2.25;
    q.block(p.p, d, hl + 0.12, hw + 0.12, z - 0.5, z + 0.10, Ink::grey, Ink::grey);
    q.block(p.p, d, hl, hw, z + 0.1, z + 0.95, Ink::green, Ink::green);
    q.block(p.p, d, hl - 0.004, hw - 0.004, z + 0.95, z + high, Ink::stone, Ink::stone);
    const auto pane = [&](V2d mid, V2d out, double half, double z0, double z1, Ink i) {
        const V2d s = right_of(out * -1.0);
        const V2d o = mid + out * 0.012;
        q.plain(up(o - s * half, z0), up(o + s * half, z0), up(o + s * half, z1), up(o - s * half, z1), i);
    };
    pane(p.p + r * hw + d * 0.42, r, 0.38, z + 0.12, z + 2.02, Ink::dark);            // the door
    pane(p.p + r * hw + d * 0.42 + r * 0.004, r, 0.28, z + 1.15, z + 1.90, Ink::glass);
    pane(p.p + r * hw - d * 0.42, r, 0.36, z + 1.05, z + 1.90, Ink::white), pane(p.p + r * (hw + 0.004) - d * 0.42, r, 0.31, z + 1.10, z + 1.85, Ink::glass);
    for (const double s : {-1.0, 1.0}) pane(p.p + d * (s * hl), d * s, 0.52, z + 1.05, z + 1.90, Ink::white), pane(p.p + d * (s * (hl + 0.004)), d * s, 0.47, z + 1.10, z + 1.85, Ink::glass);
    // the roof falls to the back
    const double ol = hl + 0.28, f = hw + 0.42, b = hw + 0.22, z1 = z + high + 0.20, z0 = z + high + 0.02;
    const auto at = [&](double l, double w, double h) { const V2d g = p.p + d * l + r * w; return P3{g.x, g.y, h}; };
    const auto sheet = [&](P3 a, P3 c, P3 e, P3 g, double u) { q.face(a, c, e, g, foot::on_sheet(0, 1), foot::on_sheet(u, 1), foot::on_sheet(u, 0), foot::on_sheet(0, 0)); };
    if (dot(right_of(d), r) > 0) {
        sheet(at(-ol, f, z1), at(ol, f, z1), at(ol, -b, z0), at(-ol, -b, z0), 2 * ol);
        sheet(at(ol, f, z1 - 0.05), at(-ol, f, z1 - 0.05), at(-ol, -b, z0 - 0.05), at(ol, -b, z0 - 0.05), 2 * ol);
        q.plain(at(-ol, f, z1 - 0.05), at(ol, f, z1 - 0.05), at(ol, f, z1), at(-ol, f, z1), Ink::green);
        q.plain(at(ol, -b, z0 - 0.05), at(-ol, -b, z0 - 0.05), at(-ol, -b, z0), at(ol, -b, z0), Ink::green);
        q.plain(at(ol, f, z1 - 0.05), at(ol, -b, z0 - 0.05), at(ol, -b, z0), at(ol, f, z1), Ink::green);
        q.plain(at(-ol, -b, z0 - 0.05), at(-ol, f, z1 - 0.05), at(-ol, f, z1), at(-ol, -b, z0), Ink::green);
    } else {
        sheet(at(ol, f, z1), at(-ol, f, z1), at(-ol, -b, z0), at(ol, -b, z0), 2 * ol);
        sheet(at(-ol, f, z1 - 0.05), at(ol, f, z1 - 0.05), at(ol, -b, z0 - 0.05), at(-ol, -b, z0 - 0.05), 2 * ol);
        q.plain(at(ol, f, z1 - 0.05), at(-ol, f, z1 - 0.05), at(-ol, f, z1), at(ol, f, z1), Ink::green);
        q.plain(at(-ol, -b, z0 - 0.05), at(ol, -b, z0 - 0.05), at(ol, -b, z0), at(-ol, -b, z0), Ink::green);
        q.plain(at(-ol, f, z1 - 0.05), at(-ol, -b, z0 - 0.05), at(-ol, -b, z0), at(-ol, f, z1), Ink::green);
        q.plain(at(ol, -b, z0 - 0.05), at(ol, f, z1 - 0.05), at(ol, f, z1), at(ol, -b, z0), Ink::green);
    }
}
} // namespace

void draw(Pen& q, const Part& p, const Form& f, double z) {
    switch (p.what) {
    case Part::mast:
    case Part::cross: mast(q, p, f, z); break;
    case Part::arm: arm(q, p, f, z); break;
    case Part::hut: hut(q, p, z); break;
    case Part::maze: maze(q, p, f, z); break;
    case Part::ahead: {
        q.pipe(p.p, 0.032, 0.032, z - 0.3, z + 2.75, 6, Ink::galva);
        const char a = f.sheet.ahead;
        q.sign(up(p.p + p.out * 0.05, z + 2.42), p.out, a == 'd' ? 0.95 : 0.78, a == 't' ? 0.68 : a == 'd' ? 0.95 : 0.78, Face::ahead, a == 't' ? 3 : a == 'd' ? 5 : 14);
        break;
    }
    case Part::line: { // (z: the asphalt's own height here)
        const V2d a = p.p - p.in * (p.reach * 0.5), b = p.p + p.in * (p.reach * 0.5), w = p.out * 0.2;
        const bool turned = cross(b - a, w) > 0;
        const V2d l = turned ? a : b, r = turned ? b : a;
        q.plain(up(l - w, z + 0.018), up(r - w, z + 0.018), up(r + w, z + 0.018), up(l + w, z + 0.018), Ink::white);
        break;
    }
    }
}

} // namespace omsi::routegen::gear
