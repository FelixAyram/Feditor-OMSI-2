#include "routegen/massing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "routegen/fronts.hpp"

namespace omsi::routegen {

namespace {
constexpr double kPi_ = 3.14159265358979323846;
constexpr double kStorey = 3.05;

double roll(unsigned seed, unsigned salt) { // 0..1, the same every time
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 9100u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}
std::vector<V2d> clean(const std::vector<V2d>& in, double least = 0.05) { // no doubled corners, counter-clockwise
    std::vector<V2d> p;
    for (const V2d q : in)
        if (p.empty() || len(q - p.back()) > least) p.push_back(q);
    while (p.size() > 1 && len(p.front() - p.back()) <= least) p.pop_back();
    if (p.size() < 3) return {};
    if (ring_area(p) < 0) std::reverse(p.begin(), p.end());
    return p;
}
V2d middle(const std::vector<V2d>& p) { // of its area
    V2d c{};
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d u = p[i] - p[0], v = p[(i + 1) % p.size()] - p[0];
        const double k = cross(u, v);
        a += k, c = c + (u + v) * (k / 3);
    }
    return std::fabs(a) > 1e-9 ? p[0] + c * (1 / a) : p[0];
}
std::vector<V2d> half_of(const std::vector<V2d>& p, V2d on, V2d in) { // what of an outline lies where `in` points to
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double da = dot(a - on, in), db = dot(b - on, in);
        if (da >= 0) o.push_back(a);
        if ((da >= 0) != (db >= 0)) o.push_back(a + (b - a) * (da / (da - db)));
    }
    return clean(o, 0.02);
}
std::vector<V2d> box(V2d c, V2d d, double hl, double hw) { // counter-clockwise
    const V2d r = right_of(d);
    return {c - d * hl + r * hw, c + d * hl + r * hw, c + d * hl - r * hw, c - d * hl - r * hw};
}
std::vector<V2d> circle(V2d c, double r, int n, double from = 0) {
    std::vector<V2d> o;
    for (int i = 0; i < n; ++i) o.push_back(c + V2d{std::cos(from + 2 * kPi_ * i / n), std::sin(from + 2 * kPi_ * i / n)} * r);
    return o;
}
// is all of an outline so far inside another's edge?
bool fits(const std::vector<V2d>& ring, const std::vector<V2d>& q, double least) {
    for (std::size_t i = 0; i < q.size(); ++i) {
        const V2d a = q[i], b = q[(i + 1) % q.size()];
        const int n = (std::max)(1, static_cast<int>(std::ceil(len(b - a) / 3.0)));
        for (int k = 0; k < n; ++k)
            if (edge_gap(ring, a + (b - a) * (static_cast<double>(k) / n)) < least) return false;
    }
    return std::none_of(ring.begin(), ring.end(), [&](V2d v) { return edge_gap(q, v) > -least; });
}
} // namespace

// ---- outlines ----

double ring_area(const std::vector<V2d>& p) {
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i], p[(i + 1) % p.size()]);
    return a * 0.5;
}

bool in_outline(const std::vector<V2d>& p, V2d q) {
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}

double edge_gap(const std::vector<V2d>& p, V2d q) {
    double d = 1e18;
    for (std::size_t i = 0; i < p.size(); ++i) d = (std::min)(d, seg_dist(q, p[i], p[(i + 1) % p.size()]));
    return in_outline(p, q) ? d : -d;
}

TurnedBox box_round(const std::vector<V2d>& p) {
    TurnedBox o;
    double least = 1e18;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d e = p[(i + 1) % p.size()] - p[i];
        if (len(e) < 0.5) continue;
        const V2d d = norm(e), r = right_of(d);
        double u0 = 1e18, u1 = -1e18, v0 = 1e18, v1 = -1e18;
        for (const V2d q : p) u0 = (std::min)(u0, dot(q, d)), u1 = (std::max)(u1, dot(q, d)), v0 = (std::min)(v0, dot(q, r)), v1 = (std::max)(v1, dot(q, r));
        if (const double a = (u1 - u0) * (v1 - v0); a < least - 1e-6) least = a, o = {d * ((u0 + u1) / 2) + r * ((v0 + v1) / 2), d, u1 - u0, v1 - v0};
    }
    if (o.w > o.l) std::swap(o.l, o.w), o.d = right_of(o.d);
    return o;
}

std::vector<V2d> drawn_in(const std::vector<V2d>& in, double by) {
    const auto p = clean(in, 0.3);
    if (p.size() < 3) return {};
    std::vector<V2d> o;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
        const V2d n0 = right_of(norm(b - a)) * -1.0, n1 = right_of(norm(c - b)) * -1.0; // (inwards)
        const double k = 1 + dot(n0, n1);
        if (k < 0.25) return {}; // (a needle)
        o.push_back(b + (n0 + n1) * (by / k));
    }
    if (ring_area(o) < ring_area(p) * 0.25) return {};
    for (std::size_t i = 0; i < o.size(); ++i) { // (no wall turned round, none too near)
        const V2d e = o[(i + 1) % o.size()] - o[i];
        if (dot(e, p[(i + 1) % p.size()] - p[i]) <= 0) return {};
        for (const double t : {0.0, 0.5})
            if (edge_gap(p, o[i] + e * t) < by * 0.8) return {};
    }
    return o;
}

std::vector<V2d> pull_walls(const std::vector<V2d>& p, const std::function<bool(V2d)>& is_taken, double most) {
    const std::size_t n = p.size();
    if (n < 3) return {};
    struct Side {
        V2d a, b, d;
    };
    std::vector<Side> s;
    bool any = false;
    for (std::size_t i = 0; i < n; ++i) {
        const V2d a = p[i], b = p[(i + 1) % n];
        const double l = len(b - a);
        if (l < 0.05) continue;
        const V2d d = (b - a) * (1.0 / l), in{-d.y, d.x};
        double back = 0;
        const int m = (std::clamp)(static_cast<int>(std::ceil(l)), 2, 120);
        for (int k = 0; k < m; ++k) {
            const V2d q = a + d * (l * (k + 0.5) / m);
            if (!is_taken(q)) continue;
            double t = 0.25;
            while (t <= most && is_taken(q + in * t)) t += 0.25;
            if (t > most) { // (a street that goes in through it: not this wall's affair)
                continue;
            }
            back = (std::max)(back, t + 0.02);
        }
        any = any || back > 0;
        s.push_back({a + in * back, b + in * back, d});
    }
    if (!any) return p;
    if (s.size() < 3) return {};
    std::vector<V2d> o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const Side &u = s[(i + s.size() - 1) % s.size()], &v = s[i];
        const double turn = cross(u.d, v.d);
        if (std::fabs(turn) < 0.3) { // (nearly the same line: a step where one of them went back)
            o.push_back(u.b);
            if (len(v.a - u.b) > 0.05) o.push_back(v.a);
        } else
            o.push_back(u.a + u.d * (cross(v.a - u.a, v.d) / turn));
    }
    const double was = ring_area(p), is = ring_area(o);
    if (is < 0.3 * was || is > 1.05 * was) return {};
    for (std::size_t i = 0; i < o.size(); ++i) // no wall crosses another
        for (std::size_t j = i + 2; j < o.size(); ++j) {
            if (i == 0 && j + 1 == o.size()) continue;
            const V2d a = o[i], b = o[i + 1], c = o[j], d = o[(j + 1) % o.size()];
            if (cross(b - a, c - a) * cross(b - a, d - a) < 0 && cross(d - c, a - c) * cross(d - c, b - c) < 0) return {};
        }
    return o;
}

bool is_round(const std::vector<V2d>& p) {
    if (p.size() < 7) return false;
    double round_ = 0;
    for (std::size_t i = 0; i < p.size(); ++i) round_ += len(p[(i + 1) % p.size()] - p[i]);
    return 4 * kPi_ * std::fabs(ring_area(p)) > 0.93 * round_ * round_;
}

Top top_said(const std::string& s) {
    static constexpr struct {
        const char* name;
        Top top;
    } kNames[] = {{"gabled", kGabled},       {"half-hipped", kHipped}, {"half_hipped", kHipped}, {"hipped", kHipped},   {"side_hipped", kHipped}, {"pyramidal", kPyramid}, {"cone", kPyramid},
                  {"dome", kDome},           {"onion", kOnion},        {"skillion", kSkillion},  {"round", kRound},     {"gambrel", kGambrel},    {"mansard", kMansard},   {"saltbox", kGabled},
                  {"double_saltbox", kGabled}, {"quadruple_saltbox", kHipped}, {"spherical", kDome}, {"sawtooth", kFlat}, {"crosspitched", kHipped}, {"spire", kSpire}};
    for (const auto& n : kNames)
        if (s == n.name) return n.top;
    return kFlat;
}

// ---- nobody mapped its parts ----

bool estates_at(double la, double lo) {
    if (la > 11.5 && la < 30.5 && lo > 38.5 && lo < 60.5) return la < 12.8 ? lo > 51 : true;           // (the Gulf and its hinterland)
    if (la > 5 && la < 37 && lo > 66 && lo <= 97) return true;                                          // South Asia
    if (la < -11 || la > 50 || lo <= 80 || lo > 146) return false;
    return !(lo > 130.7 && lo < 139 && la > 42.2) && !(la > 48.5 && lo > 95) && !(lo > 141 && la < 10); // (not Vladivostok's slabs, Siberia's, New Guinea)
}

std::vector<Volume> towers_on(const std::vector<V2d>& in, double z0, double z1, int floors, unsigned seed, MassUse use) {
    const auto ring = clean(in);
    if (ring.empty() || floors < 1 || z1 - z0 < 2.5) return {};
    const TurnedBox b = box_round(ring);
    const double area = ring_area(ring);
    const bool office = use == MassUse::office;
    const int want = (std::clamp)(static_cast<int>(std::lround(office ? 0.5 * area / 1050 : 0.55 * area / 520)), 1, office ? 4 : 6);
    const double wide = office ? 44 : 38, deep = office ? 40 : 25;
    const V2d r = right_of(b.d);
    std::vector<Volume> best;
    double most = 0;
    // rows and columns of them, those that leave the most of it built with towers of a sound shape
    for (int rows = 1; rows <= 3; ++rows)
        for (int cols = 1; cols <= 6; ++cols) {
            if (rows * cols < want || rows * cols > want + 1) continue;
            for (int tight = 0; tight < 2; ++tight) {
                const double gap = tight ? 10.0 : 10.5 + 3.5 * roll(seed, 1), edge = tight ? 4.0 : 4.4 + 1.6 * roll(seed, 2);
                std::vector<Volume> v;
                double sum = 0, worth = 0;
                const int left_out = rows * cols > want ? static_cast<int>(roll(seed, 3) * rows * cols) : -1;
                for (int i = 0; i < rows * cols; ++i) {
                    if (i == left_out) continue;
                    const int x = i % cols, y = i / cols;
                    const double u0 = -b.l / 2 + b.l * x / cols + (x ? gap / 2 : edge), u1 = -b.l / 2 + b.l * (x + 1) / cols - (x + 1 < cols ? gap / 2 : edge);
                    const double v0 = -b.w / 2 + b.w * y / rows + (y ? gap / 2 : edge), v1 = -b.w / 2 + b.w * (y + 1) / rows - (y + 1 < rows ? gap / 2 : edge);
                    const double full = (u1 - u0) / 2, across = (v1 - v0) / 2;
                    if (full < 5.5 || across < 5.5) continue;
                    // (its longer side lies along the longer side of its place)
                    const double hl0 = (std::min)(full, (full >= across ? wide : deep) / 2), hw0 = (std::min)(across, (full >= across ? deep : wide) / 2);
                    bool done = false;
                    for (double k = 1; k > 0.5 && !done; k *= 0.9) {
                        const double hl = hl0 * k, hw = hw0 * k;
                        if (4 * hl * hw < 220 || (std::min)(hl, hw) < 5.5) break;
                        for (const double du : {0.0, 0.5, -0.5, 1.0, -1.0}) {
                            for (const double dv : {0.0, 0.4, -0.4, 0.8, -0.8}) {
                                const V2d c = b.c + b.d * ((u0 + u1) / 2 + du * (full - hl)) + r * ((v0 + v1) / 2 + dv * (across - hw));
                                auto q = box(c, b.d, hl, hw);
                                if (!fits(ring, q, 3.0)) continue;
                                v.push_back({std::move(q), z0, z1, floors});
                                const double a = 4 * hl * hw, thin = (std::max)(hl, hw) / (std::min)(hl, hw);
                                sum += a, worth += a * (thin > 2.4 ? 0.6 : 1.0) * ((std::min)(hl, hw) < 6.5 ? 0.7 : 1.0);
                                done = true;
                                break;
                            }
                            if (done) break;
                        }
                    }
                }
                if (sum > 0.62 * area) worth *= 0.8;
                if (static_cast<int>(v.size()) < want) worth *= 0.75;
                if (worth > most + 1e-6) most = worth, best = std::move(v);
            }
        }
    double sum = 0;
    for (const auto& v : best) sum += ring_area(v.p);
    if (best.empty() || sum < 0.16 * area) return {};
    // not all as high: storeys less, never the first
    const double fh = (z1 - z0) / floors;
    const auto first = static_cast<std::size_t>(roll(seed, 4) * static_cast<double>(best.size()));
    for (std::size_t i = 0; i < best.size(); ++i) {
        if (i == first || floors < 8) continue;
        const int less = static_cast<int>(std::lround(floors * 0.13 * roll(seed, 10 + static_cast<unsigned>(i))));
        best[i].floors = floors - less, best[i].z1 = z0 + fh * best[i].floors;
    }
    return best;
}

namespace {
// The top of a tall office block steps in: its last storeys on an outline 2.5 m smaller
void step_in(std::vector<Volume>& out, Volume v) {
    const int top = (std::max)(2, static_cast<int>(std::lround(v.floors * 0.15)));
    auto q = drawn_in(v.p, 2.5);
    if (q.empty() || v.floors < 20 || ring_area(q) < 160) return out.push_back(std::move(v));
    const double fh = (v.z1 - v.z0) / v.floors, at = v.z1 - top * fh;
    Volume crown{std::move(q), at, v.z1, top};
    v.z1 = at, v.floors -= top;
    out.push_back(std::move(v)), out.push_back(std::move(crown));
}
} // namespace

Mass mass(const std::vector<V2d>& in, const MassAsk& a) {
    Mass o;
    const auto ring = clean(in);
    if (ring.empty() || a.floors < 10 || a.use == MassUse::never || (a.use == MassUse::home && !a.estates)) return o;
    const double area = ring_area(ring), fh = a.height / a.floors;
    if (area < 1200 || box_round(ring).w < 22 || fh < 2.2) return o;
    if (a.use == MassUse::office && a.floors >= 25 && area <= 2600) { // (it is the tower itself)
        std::vector<Volume> v;
        step_in(v, {ring, 0, a.height, a.floors});
        if (v.size() < 2) return o;
        o.base = v[0].z1, o.floors = v[0].floors, o.more.push_back(std::move(v[1]));
        return o;
    }
    int n = (std::min)(3 + static_cast<int>(a.seed % 3), (std::max)(2, static_cast<int>(a.floors * 0.35)));
    const double high = (std::min)(4.5 + 3.8 * (n - 1), 0.35 * a.height);
    n = (std::max)(1, (std::min)(n, static_cast<int>(high / 3.0)));
    const int above = (std::max)(1, static_cast<int>(std::lround((a.height - high) / fh)));
    auto v = towers_on(ring, high, a.height, above, a.seed, a.use);
    if (v.empty()) return o;
    o.base = high, o.floors = n;
    for (auto& t : v)
        if (a.use == MassUse::office && a.floors >= 25) step_in(o.more, std::move(t));
        else o.more.push_back(std::move(t));
    return o;
}

// ---- mapped parts ----

MassUse mass_use(const std::string& k, const std::string& used, const std::string& tourism, const std::string& group, int floors) {
    const auto in = [](const std::string& s, std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* q) { return s == q; }); };
    const bool home = in(k, {"", "yes", "apartments", "residential", "dormitory", "mixed_use", "mixed"});
    if (k == "office" || used == "office") return MassUse::office;
    if (in(k, {"retail", "commercial", "hotel", "supermarket", "shop", "shopping_centre", "mall", "store"}) || (tourism == "hotel" && home)) return k == "commercial" && floors >= 25 ? MassUse::office : MassUse::trade;
    if (!home) return MassUse::never;
    if (group == "commercial") return floors >= 25 ? MassUse::office : MassUse::trade;
    return group.empty() || group == "yes" || group == "residential" ? MassUse::home : MassUse::never;
}

bool sending_tower(const std::string& made, const std::string& type, const std::string& group, double height, double area) {
    if (height <= 40 || height <= 3.5 * std::sqrt(area)) return false;
    if (made == "communications_tower" || made == "mast") return true;
    if (made == "tower") return type != "bell_tower" && type != "campanile" && type != "defensive" && type != "minaret" && type != "cooling";
    return group == "entertainment" && height > 100;
}

std::vector<Wall> sides_from(const std::vector<V2d>& p, const std::vector<V2d>& whole, const std::vector<Wall>& sides, Wall high, bool grounded) {
    if (!grounded) return std::vector<Wall>(p.size(), high);
    std::vector<Wall> o(p.size(), Wall::back);
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d m = (p[i] + p[(i + 1) % p.size()]) * 0.5, d = norm(p[(i + 1) % p.size()] - p[i]);
        double least = 2.5;
        for (std::size_t k = 0; k < whole.size() && k < sides.size(); ++k) {
            const V2d a = whole[k], b = whole[(k + 1) % whole.size()];
            if (const double g = seg_dist(m, a, b); g < least && dot(d, norm(b - a)) > 0.8) least = g, o[i] = sides[k];
        }
    }
    return o;
}

Rgb colour_written(const std::string& in) {
    std::string s;
    for (const char c : in)
        if (c != ' ' && c != '_') s += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (s.size() == 4 && s[0] == '#') s = {'#', s[1], s[1], s[2], s[2], s[3], s[3]};
    if (s.size() == 7 && s[0] == '#' && s.find_first_not_of("0123456789abcdef", 1) == std::string::npos) {
        const long v = std::strtol(s.c_str() + 1, nullptr, 16);
        return {static_cast<float>(v >> 16 & 255), static_cast<float>(v >> 8 & 255), static_cast<float>(v & 255)};
    }
    static constexpr struct {
        const char* name;
        Rgb c;
    } kNames[] = {{"white", {228, 226, 220}},     {"grey", {150, 150, 150}},      {"gray", {150, 150, 150}},     {"lightgrey", {200, 200, 198}}, {"lightgray", {200, 200, 198}}, {"darkgrey", {96, 96, 98}},
                  {"darkgray", {96, 96, 98}},     {"red", {170, 80, 66}},         {"darkred", {124, 50, 44}},    {"brown", {140, 98, 72}},       {"yellow", {222, 194, 110}},    {"beige", {216, 200, 168}},
                  {"orange", {210, 138, 84}},     {"green", {132, 156, 118}},     {"lightgreen", {176, 206, 164}}, {"darkgreen", {74, 100, 74}},   {"blue", {116, 142, 176}},      {"lightblue", {172, 196, 216}},
                  {"pink", {216, 164, 156}},      {"black", {62, 62, 64}},        {"cream", {230, 218, 186}},    {"brick", {168, 92, 70}},       {"silver", {190, 192, 196}},    {"gold", {206, 168, 78}},
                  {"copper", {128, 168, 148}},    {"maroon", {112, 52, 48}},      {"tan", {204, 178, 140}},      {"sandstone", {212, 188, 146}}, {"slategray", {112, 128, 144}}, {"terracotta", {196, 112, 80}}};
    for (const auto& n : kNames)
        if (s == n.name) return n.c;
    return {-1, -1, -1};
}

MappedPart mapped_part(const Footprint& f, std::vector<V2d> ring) {
    MappedPart o;
    o.key = f.key, o.p = std::move(ring);
    o.height = f.height, o.low = std::isfinite(f.low) && f.low > 0 ? f.low : 0, o.floors = f.floors, o.low_floors = f.low_floors;
    o.top = top_said(f.roof), o.top_told = !f.roof.empty();
    o.rise = std::isfinite(f.roof_high) && f.roof_high > 0 ? f.roof_high : 0, o.way = std::isfinite(f.roof_way) ? f.roof_way : -1, o.across = f.roof_across;
    o.wall = colour_written(f.wall_colour), o.cover = colour_written(f.roof_colour), o.wall_of = f.wall_of, o.cover_of = f.roof_of;
    return o;
}

namespace {
struct Stood { // a part on its way
    const MappedPart* of = nullptr;
    std::vector<V2d> p, points; // points: places just inside its edge
    double z0 = 0, eaves = 0, z1 = 0; // where it begins (at last: what it stands on), its walls' top, its roof's
    int floors = 0;       // as counted, 0: nobody has
    double each = kStorey; // how high one is
    double area = 0;
    bool gone = false;
};
std::vector<V2d> just_inside(const std::vector<V2d>& p) {
    std::vector<V2d> o;
    double all = 0;
    for (std::size_t i = 0; i < p.size(); ++i) all += len(p[(i + 1) % p.size()] - p[i]);
    const double in = (std::min)(0.3, std::fabs(ring_area(p)) / (std::max)(all, 0.1) * 0.6);
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()], n = right_of(norm(b - a)) * -in;
        for (const double t : {0.12, 0.5, 0.88}) o.push_back(a + (b - a) * t + n);
    }
    return o;
}
std::vector<V2d> spread(const std::vector<V2d>& p, int about) { // places all over an outline
    V2d lo = p[0], hi = p[0];
    for (const V2d q : p) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
    const double step = std::sqrt((std::max)(1e-3, (hi.x - lo.x) * (hi.y - lo.y)) / about);
    std::vector<V2d> o;
    for (double y = lo.y + step / 2; y < hi.y; y += step)
        for (double x = lo.x + step / 2; x < hi.x; x += step)
            if (in_outline(p, {x, y})) o.push_back({x, y});
    return o;
}
double share_in(const std::vector<V2d>& points, const std::vector<V2d>& ring) {
    if (points.empty()) return 0;
    return static_cast<double>(std::count_if(points.begin(), points.end(), [&](V2d q) { return in_outline(ring, q); })) / static_cast<double>(points.size());
}
bool copper(Rgb c) { return c.r >= 0 && c.g > c.r + 12 && c.g >= c.b - 6; }
// what a roof is covered with, as its material says or its colour
signed char covering_of(const std::string& of, Rgb c) {
    if (of.find("tile") != std::string::npos) return 1;
    if (of == "slate") return 2;
    if (of == "metal" || of == "zinc" || of == "copper" || of == "glass" || of == "sheet" || of == "steel") return 3;
    if (c.r < 0) return 0;
    if (c.r > c.b + 34 && c.r > c.g + 18) return 1;
    return static_cast<signed char>(copper(c) || c.r + c.g + c.b > 420 ? 3 : 2);
}
} // namespace

int stands_in(const std::vector<V2d>& part, const std::vector<const std::vector<V2d>*>& outlines) {
    if (part.size() < 3) return -1;
    auto ring = part;
    if (ring_area(ring) < 0) std::reverse(ring.begin(), ring.end());
    auto s = spread(ring, 40);
    if (s.size() < 6) s = just_inside(ring); // (a mast)
    int best = -1;
    double least = 1e18;
    for (std::size_t i = 0; i < outlines.size(); ++i)
        if (const double size = std::fabs(ring_area(*outlines[i])); outlines[i]->size() >= 3 && size < least && share_in(s, *outlines[i]) >= 0.7) best = static_cast<int>(i), least = size;
    return best;
}

Arranged arrange(const std::vector<V2d>& in, const std::vector<MappedPart>& parts, const PartsAsk& a) {
    Arranged o;
    const auto ring = clean(in);
    if (ring.empty() || parts.empty()) return o;
    const double fh = a.height > 0 && a.floors > 0 ? (std::clamp)(a.height / a.floors, 2.7, 4.8) : kStorey;
    const double told = a.height > 0 ? a.height : a.floors * fh;
    std::vector<Stood> v;
    for (const auto& q : parts) {
        Stood s;
        s.of = &q, s.p = clean(q.p, 0.03);
        if (s.p.size() < 3) continue;
        s.area = ring_area(s.p);
        const double own = q.height > 0 && q.floors > 0 ? (std::clamp)(q.height / q.floors, 2.4, 6.0) : fh;
        s.z0 = q.low > 0 ? q.low : q.low_floors * own;
        const TurnedBox b = box_round(s.p);
        double rise = 0;
        if (q.top != kFlat) rise = q.rise > 0 ? q.rise : (std::min)(9.0, q.top == kDome || q.top == kRound ? b.w * 0.5 : q.top == kOnion ? b.w * 1.1 : q.top == kPyramid ? b.w * 0.6 : q.top == kSkillion ? b.w * 0.2 : b.w * 0.42);
        // (OpenStreetMap's height goes to the roof's top, its storeys only to the eaves)
        s.z1 = q.height > 0 ? q.height : q.floors > 0 ? q.floors * fh + rise : (told > 0 ? told : a.usual);
        if (q.height <= 0 && q.floors <= 0 && s.z1 <= s.z0 + 0.5) s.z1 = s.z0 + own;
        if (s.z1 - s.z0 < 0.4) continue;
        if (rise > 0 && q.rise <= 0) rise = (std::min)(rise, (s.z1 - s.z0) * 0.5);
        s.eaves = s.z1 - (std::min)(rise, s.z1 - s.z0);
        s.floors = q.floors > q.low_floors && s.eaves > s.z0 + 2 ? (std::max)(1, static_cast<int>(std::lround((s.eaves - s.z0) / own))) : 0;
        s.each = s.floors > 0 ? (s.eaves - s.z0) / s.floors : fh;
        // (nothing under 4 m2, but for a mast up on a tower)
        if (s.area < 4 && !(s.area > 0.2 && s.z0 > 25 && s.z1 - s.z0 > 3 * std::sqrt(s.area))) continue;
        v.push_back(std::move(s));
    }
    // the ones that show the most, in an order of their own
    std::sort(v.begin(), v.end(), [](const Stood& x, const Stood& y) {
        const double p = std::sqrt(x.area) * (x.z1 - x.z0), q = std::sqrt(y.area) * (y.z1 - y.z0);
        return p != q ? p > q : x.of->key < y.of->key;
    });
    if (v.size() > static_cast<std::size_t>(kMostParts)) v.resize(static_cast<std::size_t>(kMostParts));
    std::sort(v.begin(), v.end(), [](const Stood& x, const Stood& y) { return x.area != y.area ? x.area > y.area : x.of->key < y.of->key; });
    if (v.empty()) return o;

    // how much of the outline they cover, in all and from the ground up
    const auto all = spread(ring, 220);
    std::size_t any = 0, foot = 0;
    for (const V2d q : all) {
        bool on = false, low = false;
        for (const auto& s : v)
            if ((!on || (!low && s.z0 < 1.5)) && in_outline(s.p, q)) on = true, low |= s.z0 < 1.5;
        any += on, foot += low;
    }
    const double n = static_cast<double>((std::max)(all.size(), std::size_t{1})), covered = static_cast<double>(any) / n, grounded = static_cast<double>(foot) / n;
    double highest = 0, lowest = 1e9, hangs = 1e9;
    for (const auto& s : v) {
        highest = (std::max)(highest, s.z1);
        if (s.z0 < 1.5 && s.area > 0.06 * ring_area(ring)) lowest = (std::min)(lowest, s.eaves);
        if (s.z0 >= 1.5) hangs = (std::min)(hangs, s.z0);
    }
    // OpenStreetMap's rule: with parts the outline itself is not built. Where they leave some of it bare it is what they
    // stand on: as high as is told of it (that is less than they are), or up to the lowest of them.
    o.base = !(grounded >= 0.9 || covered >= 0.88 || a.smooth);
    if (o.base) {
        if (told > 0 && told < highest - 1.0) o.base_height = told;
        else if (lowest < 1e8) o.base_height = lowest;
        else if (hangs < 1e8) o.base_height = hangs;
        else o.base_height = told;
        if (o.base_height > highest && lowest < 1e8) o.base_height = lowest;
        if (o.base_height < 2.2) o.base = false;
    }
    o.base_floors = (std::max)(1, static_cast<int>(std::lround(o.base_height / fh)));

    // what each stands on: it is drawn from there up
    for (auto& s : v) s.points = just_inside(s.p);
    for (std::size_t i = 0; i < v.size(); ++i) {
        Stood& s = v[i];
        if (o.base && s.z0 < o.base_height + 1.0 && share_in(s.points, ring) >= 0.9) s.z0 = o.base_height; // (a hand's breadth between them is rounding)
        if (s.z1 < s.z0 + 0.3) s.gone = true;
    }
    for (int again = 0; again < 6; ++again) {
        bool moved = false;
        for (std::size_t i = 0; i < v.size(); ++i)
            for (std::size_t j = 0; j < v.size() && !v[i].gone; ++j) {
                Stood& s = v[i];
                const Stood& q = v[j];
                if (i == j || q.gone || q.z0 > s.z0 + 0.3 || q.eaves <= s.z0 + 0.02 || (q.area < s.area * 0.95)) continue;
                if (share_in(s.points, q.p) < 0.97) continue;
                if (q.eaves >= s.z1 - 0.05) {
                    if (q.area > s.area + 0.01 || j < i) s.gone = moved = true;
                } else s.z0 = q.eaves, moved = true;
            }
        if (!moved) break;
    }
    double top = 0;
    V2d peak{};
    for (const auto& s : v)
        if (!s.gone && s.z1 > top) top = s.z1, peak = middle(s.p);

    std::vector<Volume> under; // what may hide a wall: the base first
    if (o.base) under.push_back({ring, 0, o.base_height, 1});
    for (std::size_t i = 0; i < v.size(); ++i) {
        const Stood& s = v[i];
        if (s.gone) continue;
        const MappedPart& q = *s.of;
        House h;
        h.poly = s.p, h.base = s.z0, h.height = (std::max)(0.0, s.eaves - s.z0), h.seed = static_cast<unsigned>(q.key ^ q.key >> 32);
        h.top = q.top, h.rise = static_cast<float>(s.z1 - (std::max)(s.eaves, s.z0)), h.way = q.top == kSkillion || q.way >= 0 ? static_cast<float>(q.way) : -1.f;
        if (q.top != kSkillion && q.top != kFlat && q.way < 0) { // (the ridge along its longer side, or across it)
            const TurnedBox b = box_round(s.p);
            h.way = static_cast<float>(heading_of(q.across ? right_of(b.d) : b.d));
        }
        h.street = s.z0 < 0.5, h.deep = h.street ? 1.0 : 0.0;
        h.floors = (std::max)(1, static_cast<int>(std::lround(h.height / s.each)));
        h.paint = q.wall, h.cover = q.cover, h.covering = covering_of(q.cover_of, q.cover);
        if (h.covering == 0 && a.church) h.covering = 1;
        // no windows: a tower's, something slender nobody counted storeys of, a little thing
        const double across_ = std::sqrt(s.area), high = s.z1 - s.z0;
        double broad = 0;
        for (std::size_t k = 0; k < s.p.size(); ++k) broad = (std::max)(broad, len(s.p[(k + 1) % s.p.size()] - s.p[k]));
        const bool round_ = is_round(s.p);
        const bool bare = a.smooth || (q.floors <= 0 && (high > 5 * across_ || (s.z0 > 15 && s.area < 60))) || s.area < 12 || (broad < 2.6 && !round_) || h.height < 1.8;
        h.piece = bare ? kSmooth : a.church ? kChurch : kPart;
        if (a.church && !(broad < 2.2) && s.area >= 9 && high >= 3.5) h.piece = kChurch;
        // (a round body as high as it is wide, up on a shaft, is a ball)
        const double r = std::sqrt(s.area / kPi_);
        if (h.piece == kSmooth && round_ && s.z0 > 15 && s.area > 20 && high > 1.3 * r && high < 2.5 * r && (q.top == kFlat || q.top == kDome)) h.top = kBall, h.rise = 0, h.height = high;
        // its walls nobody sees: those against a higher part, and the ones two parts have in common
        h.hidden.assign(s.p.size(), 0.f);
        double shown = 0;
        for (std::size_t k = 0; k < s.p.size(); ++k) {
            const V2d x = s.p[k], y = s.p[(k + 1) % s.p.size()], out = right_of(norm(y - x));
            double cover = 1e9;
            for (const double t : {0.06, 0.3, 0.5, 0.7, 0.94}) {
                double to = s.z0;
                for (int again = 0; again < 3; ++again) { // (one on top of the other)
                    if (o.base && s.z0 < o.base_height && in_outline(ring, x + (y - x) * t + out * 0.3)) to = (std::max)(to, o.base_height);
                    for (std::size_t j = 0; j < v.size(); ++j) {
                        const Stood& w = v[j];
                        if (j == i || w.gone || w.z0 > to + 0.3 || w.eaves <= to) continue;
                        if (in_outline(w.p, x + (y - x) * t + out * 0.3) || (j < i && in_outline(w.p, x + (y - x) * t - out * 0.2))) to = w.eaves;
                    }
                }
                cover = (std::min)(cover, to - s.z0);
            }
            h.hidden[k] = static_cast<float>(cover >= h.height - 0.05 ? (h.height > 0.05 ? 1e9 : 0.0) : cover);
            if (h.hidden[k] < 1e8f) shown += len(y - x);
        }
        if (a.church && h.street && h.piece == kSmooth && !round_ && broad >= 2.6 && broad < 7.5 && high >= 4.2) { // (something so thin at its foot is what a door is in)
            double most = 0;
            for (std::size_t k = 0; k < s.p.size() && k < 31; ++k) {
                const V2d x = s.p[k], y = s.p[(k + 1) % s.p.size()], q_ = (x + y) * 0.5 + right_of(norm(y - x)) * 1.5;
                if (len(y - x) > most + 0.05 && len(y - x) > 2.6 && h.hidden[k] <= 0 && std::none_of(v.begin(), v.end(), [&](const Stood& w) { return !w.gone && w.z0 < 3 && in_outline(w.p, q_); })) most = len(y - x), h.plain_mask = 1 << k;
            }
            if (h.plain_mask) h.piece = kChurch;
        }
        h.sides.assign(s.p.size(), Wall::front);
        h.soffit = s.z0 > 2.0;
        if (h.soffit) { // (what it stands on shuts it from below)
            double on = o.base && std::fabs(s.z0 - o.base_height) < 0.4 ? share_in(s.points, ring) : 0;
            for (std::size_t j = 0; j < v.size(); ++j)
                if (j != i && !v[j].gone && v[j].eaves > s.z0 - 0.4 && v[j].z0 < s.z0) on = (std::max)(on, share_in(s.points, v[j].p));
            h.soffit = on < 0.9;
        }
        if (shown < 0.01 && h.top == kFlat && !h.soffit && h.height > 0.05 && std::any_of(v.begin(), v.end(), [&](const Stood& w) { return &w != &s && !w.gone && w.eaves > s.eaves && share_in(s.points, w.p) > 0.97; })) continue;
        o.more.push_back(std::move(h));
    }
    if (a.church && std::none_of(o.more.begin(), o.more.end(), [](const House& h) { return h.plain_mask != 0; })) { // its door: in the wall farthest west
        const TurnedBox b = box_round(ring);
        const V2d west = b.d.x > 0 ? b.d * -1.0 : b.d;
        House* at = nullptr;
        double best = 0;
        int mask = 0;
        for (House& h : o.more)
            for (std::size_t k = 0; k < h.poly.size() && k < 31 && h.piece == kChurch && h.street; ++k) {
                const V2d x = h.poly[k], y = h.poly[(k + 1) % h.poly.size()];
                const double c = dot(right_of(norm(y - x)), west) * b.l + dot((x + y) * 0.5 - b.c, west);
                if (len(y - x) > 2.7 && h.hidden[k] <= 0 && h.height > 3.5 && c > best) best = c, at = &h, mask = 1 << k;
            }
        if (at) at->plain_mask = mask;
    }
    if (a.smooth && a.height > top * 1.03 && top > 40) { // (its mast is not mapped to the top)
        House h;
        h.poly = circle(peak, (std::clamp)((a.height - top) * 0.012, 0.25, 0.9), 8), h.base = top, h.height = 0, h.rise = static_cast<float>(a.height - top);
        h.top = kPyramid, h.piece = kSmooth, h.street = false, h.deep = 0, h.paint = h.cover = {206, 74, 62}, h.covering = 3;
        h.hidden.assign(h.poly.size(), 0.f), h.sides.assign(h.poly.size(), Wall::front);
        o.more.push_back(std::move(h));
    }
    if (o.more.empty()) return Arranged{};
    if (!o.base) { // (what is certain to stand in the way of a look)
        o.base_height = grounded > 0.85 && lowest < 1e8 ? lowest : 0.1;
        o.base_floors = (std::max)(1, static_cast<int>(std::lround(o.base_height / fh)));
    }
    return o;
}

// ---- churches ----

namespace {
struct Land { // how churches are built round there
    ChurchWall wall, other;
    double other_often; // how often the other
    double steep;       // their roofs' slope: height to half the width
    int cap;            // of their towers: 0 a tall spire, 1 an onion as often as a spire, 2 a low pyramid or a dome, 3 none as often as a spire
    signed char covering; // 1 tiles, 2 slate
};
Land land_at(double la, double lo) {
    const auto in = [&](double s, double n, double w, double e) { return la >= s && la <= n && lo >= w && lo <= e; };
    if (in(49.8, 61.5, -11, 1.9)) return {ChurchWall::stone, ChurchWall::brick, 0.15, 1.15, 3, 2};                                       // Britain, Ireland
    if (in(51.3, 60, 2.5, 7.2) || in(52, 58, 7.2, 24)) return {ChurchWall::brick, ChurchWall::stone, 0.2, 1.3, 0, 1};                      // the Low Countries, the Baltic
    if (in(58, 72, 4, 32)) return {ChurchWall::plaster, ChurchWall::brick, 0.25, 1.35, 0, 2};                                              // the North
    if (in(45.8, 52, 8.5, 24)) return {ChurchWall::plaster, ChurchWall::cream, 0.5, 1.3, 1, 1};                                            // the Alps, Bavaria, Bohemia, Hungary
    if (in(42.5, 51.3, -5, 8.5)) return {ChurchWall::stone, ChurchWall::cream, 0.25, 1.15, 0, 2};                                          // France, the Rhine
    if (in(30, 72, -170, -52)) return {ChurchWall::brick, ChurchWall::plaster, 0.5, 1.05, 0, 2};                                           // North America
    if (in(34, 45.8, -10, 20)) return {ChurchWall::cream, ChurchWall::stone, 0.45, 0.55, 2, 1};                                            // the South
    if (in(-56, 30, -118, -34)) return {ChurchWall::cream, ChurchWall::plaster, 0.5, 0.55, 2, 1};                                          // Latin America
    if (in(36, 72, 22, 180)) return {ChurchWall::plaster, ChurchWall::cream, 0.4, 0.75, 1, 3};                                             // the East
    return {ChurchWall::plaster, ChurchWall::brick, 0.35, 0.8, 0, 1};
}
House church_part(std::vector<V2d> p, double z0, double eaves, Top top, double rise, int wall, unsigned seed) {
    House h;
    h.poly = std::move(p), h.base = z0, h.height = eaves - z0, h.top = top, h.rise = static_cast<float>(rise);
    h.piece = kChurch, h.wall = static_cast<signed char>(wall), h.seed = seed, h.street = z0 < 0.5, h.deep = z0 < 0.5 ? 1.0 : 0.0;
    h.floors = 1, h.hidden.assign(h.poly.size(), 0.f), h.sides.assign(h.poly.size(), Wall::front);
    return h;
}
constexpr Rgb kVerdigris{128, 168, 148}, kLeadGrey{118, 122, 128};
Rgb eastern_dome(unsigned seed) { return roll(seed, 40) < 0.4 ? Rgb{204, 164, 72} : roll(seed, 40) < 0.7 ? Rgb{78, 112, 156} : Rgb{104, 142, 118}; }
// a tower with its cap; body: up to its eaves
void tower_of(std::vector<House>& out, V2d c, V2d d, double side, double high, double least, const Land& land, int wall, const ChurchAsk& a, unsigned salt) {
    const double hs = side / 2, pick = roll(a.seed, salt);
    Top cap = kSpire;
    double share = 0.42; // of its height, the cap's
    if (a.eastern || (land.cap == 1 && pick < 0.45)) cap = kOnion, share = 0.26;
    else if (land.cap == 2) cap = pick < 0.35 ? kDome : kPyramid, share = pick < 0.35 ? 0.16 : 0.13;
    else if (land.cap == 3 && pick < 0.6 && !a.cathedral) cap = kFlat, share = 0;
    double body = high * (1 - share);
    if (body < least) body = (std::min)(least, high - 0.35 * side), share = 1 - body / high;
    House h = church_part(box(c, d, hs, hs), 0, body, cap, high - body, wall, a.seed);
    h.floors = 2; // (two storeys of openings: volumes.cpp puts the bells' and the clock)
    h.covering = cap == kPyramid && land.covering == 1 ? 1 : 3;
    h.cover = cap == kFlat ? Rgb{-1, -1, -1} : a.eastern ? eastern_dome(a.seed) : roll(a.seed, salt + 1) < 0.55 ? kVerdigris : kLeadGrey;
    h.way = static_cast<float>(heading_of(d));
    out.push_back(std::move(h));
}
} // namespace

ChurchWall church_wall(double lat, double lon, unsigned seed) {
    const Land l = land_at(lat, lon);
    return roll(seed, 30) < l.other_often ? l.other : l.wall;
}

std::vector<House> church_of(const std::vector<V2d>& in, const ChurchAsk& a) {
    const auto ring = clean(in, 0.2);
    std::vector<House> o;
    if (ring.empty()) return o;
    const double area = ring_area(ring);
    const TurnedBox b = box_round(ring);
    if (area < 18 || b.w < 3) return o;
    const Land land = land_at(a.lat, a.lon);
    const int wall = a.wall >= 0 ? a.wall : static_cast<int>(church_wall(a.lat, a.lon, a.seed));
    const V2d west = b.d.x > 0 ? b.d * -1.0 : b.d, r = right_of(b.d); // (the end towards the sunset has the tower)
    const float along = static_cast<float>(heading_of(b.d));
    const auto put = [&](std::vector<V2d> p, double z0, double eaves, Top top, double rise) -> House* {
        if (p.size() < 3 || ring_area(p) < 3) return nullptr;
        House h = church_part(std::move(p), z0, eaves, top, rise, wall, a.seed);
        h.way = along, h.covering = a.cover.r >= 0 ? covering_of("", a.cover) : land.covering, h.cover = a.cover;
        o.push_back(std::move(h));
        return &o.back();
    };
    double ridge = 0;
    const bool apart = a.tower_apart && a.height > 6; // (the height is the nave's then)
    if (a.eastern) { // a body with a low roof, drums and domes over it
        const double e = (std::clamp)(b.w * 0.62, 5.0, 15.0), rr = (std::clamp)(b.w * 0.2, 1.3, 6.5);
        put(ring, 0, e, kHipped, b.w * 0.16);
        const auto dome = [&](V2d c, double rad, double z, double drum) {
            House h = church_part(circle(c, rad, 14), z, z + drum, kOnion, rad * 2.3, wall, a.seed);
            h.covering = 3, h.cover = eastern_dome(a.seed);
            h.piece = rad < 1.6 ? kSmooth : kChurch, h.paint = {232, 230, 222};
            if (edge_gap(ring, c) > rad * 0.8) o.push_back(std::move(h));
        };
        dome(b.c, rr, e, b.w * 0.42);
        if (b.w > 11)
            for (const int x : {-1, 1})
                for (const int y : {-1, 1}) dome(b.c + b.d * (x * b.w * 0.3) + r * (y * b.w * 0.3), rr * 0.45, e, b.w * 0.24);
        ridge = e + b.w * 0.2;
    } else if (b.w > 15.5 && b.l > b.w * 1.1 && (b.w > 21 || roll(a.seed, 41) < 0.65)) { // a nave over its two aisles
        const double hn = b.w * (0.25 + 0.03 * roll(a.seed, 42)), e = apart ? a.height - hn * land.steep : (std::clamp)(b.w * (a.cathedral ? 0.8 : 0.62), 8.0, a.cathedral ? 26.0 : 18.0), low = e * 0.52;
        put(half_of(half_of(ring, b.c - r * hn, r), b.c + r * hn, r * -1.0), 0, e, kGabled, hn * land.steep);
        for (const int s : {-1, 1}) {
            if (House* h = put(half_of(ring, b.c + r * (s * hn), r * static_cast<double>(s)), 0, low, kSkillion, (b.w / 2 - hn) * (std::min)(0.6, land.steep * 0.5))) h->way = static_cast<float>(heading_of(r * static_cast<double>(s)));
        }
        // (the nave's own walls begin over the aisles')
        for (std::size_t i = 0; i < o.size() && !o.empty(); ++i) {
            if (i > 0 || o.size() < 3) break;
            for (std::size_t k = 0; k < o[0].poly.size(); ++k) {
                const V2d m = (o[0].poly[k] + o[0].poly[(k + 1) % o[0].poly.size()]) * 0.5;
                if (std::fabs(std::fabs(dot(m - b.c, r)) - hn) < 0.1) o[0].hidden[k] = static_cast<float>(low);
            }
        }
        for (std::size_t i = 1; i < o.size(); ++i)
            for (std::size_t k = 0; k < o[i].poly.size(); ++k) {
                const V2d m = (o[i].poly[k] + o[i].poly[(k + 1) % o[i].poly.size()]) * 0.5;
                if (std::fabs(std::fabs(dot(m - b.c, r)) - hn) < 0.1) o[i].hidden[k] = 1e9f;
            }
        ridge = e + hn * land.steep;
    } else {
        double rise = b.w / 2 * land.steep;
        double e = (std::clamp)(b.w * 0.6, area < 90 ? 3.2 : 4.6, 13.0);
        if (apart) e = (std::max)(a.height * 0.45, a.height - rise), rise = a.height - e;
        const bool square = b.l < b.w * 1.15;
        put(ring, 0, e, square ? kPyramid : kGabled, square ? rise * 0.8 : rise);
        ridge = e + rise;
    }
    if (o.empty()) return o;
    const auto door = [&](House& h) { // in the wall that looks farthest west
        double best = 0.5;
        for (std::size_t i = 0; i < h.poly.size() && i < 31; ++i) {
            const V2d e = h.poly[(i + 1) % h.poly.size()] - h.poly[i];
            if (const double c = dot(right_of(norm(e)), west) + 0.01 * dot(h.poly[i] - b.c, west); len(e) > 2.7 && c > best) best = c, h.plain_mask = 1 << i;
        }
    };
    door(o[0]);
    if (a.tower_apart) return o;
    if (area < 95) { // a chapel's bell hangs in a little turret on its ridge
        const double s = (std::clamp)(b.w * 0.2, 1.1, 1.8);
        House h = church_part(box(b.c + west * (b.l / 2 - s * 1.3), b.d, s / 2, s / 2), ridge - s * 0.6, ridge + s * 0.9, kSpire, s * 1.9, wall, a.seed);
        h.piece = kSmooth, h.paint = wall == static_cast<int>(ChurchWall::brick) ? Rgb{150, 96, 78} : Rgb{226, 222, 210};
        h.covering = 3, h.cover = kLeadGrey, h.street = false;
        o.push_back(std::move(h));
        return o;
    }
    double side = (std::clamp)(b.w * (b.w > 16 ? 0.27 : 0.36), 3.4, a.cathedral ? 11.0 : 9.0);
    const double usual = (std::clamp)(b.l * (a.cathedral ? 0.85 : 0.75) + 6, ridge + 7, 95.0);
    const double high = a.height > ridge + 4 ? (std::min)(a.height, 160.0) : usual;
    const int two = a.cathedral && b.w > 18 && b.w * 0.5 > side * 1.4 ? 2 : 1;
    for (int t = 0; t < two; ++t) {
        const double off = two == 2 ? (t ? 1 : -1) * (b.w / 2 - side / 2 - 0.4) : 0;
        for (double in = 0.35; in < b.l * 0.4; in += 1.0) { // (as far out as the outline lets it)
            const V2d c = b.c + west * (b.l / 2 - side / 2 - in) + r * off;
            const auto q = box(c, b.d, side / 2, side / 2);
            if (std::count_if(q.begin(), q.end(), [&](V2d v) { return edge_gap(ring, v) > -0.6; }) < 4) continue;
            tower_of(o, c, b.d, side, high, ridge + 1.2, land, wall, a, 50);
            break;
        }
    }
    return o;
}

std::vector<House> bell_tower(const std::vector<V2d>& in, double height, const ChurchAsk& a) {
    const auto ring = clean(in, 0.2);
    std::vector<House> o;
    if (ring.empty()) return o;
    const TurnedBox b = box_round(ring);
    const double side = (b.l + b.w) / 2, high = height > 6 ? height : (std::clamp)(side * 5.0, 14.0, 40.0);
    if (b.w < 2 || b.l > b.w * 2.2 || high < side * 1.4) return o;
    const Land land = land_at(a.lat, a.lon);
    tower_of(o, b.c, b.d, side, high, high * 0.5, land, a.wall >= 0 ? a.wall : static_cast<int>(church_wall(a.lat, a.lon, a.seed)), a, 50);
    if (!o.empty() && ring_area(ring) > 0.7 * b.l * b.w) o[0].poly = box(b.c, b.d, b.l / 2 + 0.1, b.w / 2 + 0.1); // (the church's outline often goes round it as well)
    return o;
}

std::vector<House> plain_tower(const std::vector<V2d>& in, double height, unsigned seed) {
    const auto ring = clean(in, 0.2);
    std::vector<House> o;
    if (ring.empty() || height < 40) return o;
    const double area = ring_area(ring), R = std::sqrt(area / kPi_);
    if (height < 3.5 * std::sqrt(area)) return o; // (a block, whatever it is called)
    const V2d c = middle(ring);
    const double foot = (std::min)(R, (std::clamp)(height * 0.036, 2.0, 9.0));
    const Rgb pale{206, 203, 196}, glass{70, 84, 98}, white{232, 232, 228};
    const auto put = [&](double r, double z0, double z1, Rgb paint, Top top = kFlat, double rise = 0) {
        House h;
        h.poly = circle(c, r, r > 6 ? 24 : r > 1 ? 16 : 8), h.base = z0, h.height = z1 - z0, h.top = top, h.rise = static_cast<float>(rise);
        h.piece = kSmooth, h.paint = h.cover = paint, h.covering = 3, h.street = z0 < 0.5, h.deep = z0 < 0.5 ? 1.0 : 0.0, h.soffit = z0 > 2, h.seed = seed;
        h.hidden.assign(h.poly.size(), 0.f), h.sides.assign(h.poly.size(), Wall::front);
        o.push_back(std::move(h));
    };
    const double deck = height * (0.62 + 0.08 * roll(seed, 60)), rd = foot * (1.9 + 0.7 * roll(seed, 61)), tall = (std::clamp)(height * 0.045, 6.0, 15.0);
    if (R > foot * 1.4) { // (the building at its foot)
        House h = church_part(ring, 0, (std::min)(6.0, height * 0.06), kFlat, 0, -1, seed);
        h.piece = kPart, h.floors = 1;
        o.push_back(std::move(h));
    }
    put(foot, 0, deck, pale);
    put(rd * 0.8, deck, deck + tall * 0.3, white);
    put(rd, deck + tall * 0.3, deck + tall * 0.45, white);
    put(rd * 0.97, deck + tall * 0.45, deck + tall * 0.75, glass);
    put(rd, deck + tall * 0.75, deck + tall * 0.9, white, kPyramid, tall * 0.25);
    put(foot * 0.42, deck + tall, deck + tall + height * 0.08, pale);
    put((std::max)(0.35, foot * 0.16), deck + tall + height * 0.08, height * 0.93, {206, 74, 62}, kPyramid, height * 0.07);
    return o;
}

} // namespace omsi::routegen
