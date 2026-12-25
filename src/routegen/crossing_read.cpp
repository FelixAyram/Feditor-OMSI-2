#include "routegen/crossing_read.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <queue>
#include <utility>

namespace omsi::routegen {

namespace {

constexpr double kCell = 0.25; // metres
constexpr double kFine = 0.5;  // the step the zebras are looked for with
constexpr float kNone = -99.f; // (light where there is no photo)
constexpr double kDeg = 0.017453292519943295;

// what a cell looks like by itself. Leaves hide what is below them, as a shadow does.
enum Kind : std::uint8_t { kLeaves, kRoad, kPaving, kLawn, kRoof, kWater, kShade, kNoPhoto };

struct Tone { // its light (log), red and blue against green (both by its light: the same in dim and in bright places)
    float l = 0.f, a = 0.f, b = 0.f;
};

double unit(double v) { return (std::clamp)(v, 0.0, 1.0); }
float unit_f(double v) { return static_cast<float>(unit(v)); }

template <class T>
struct Cells { // n x n
    int n = 0;
    std::vector<T> v;
    Cells() = default;
    explicit Cells(int n_, T x = T()) : n(n_), v(static_cast<std::size_t>(n_) * static_cast<std::size_t>(n_), x) {}
    [[nodiscard]] std::size_t id(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); }
    [[nodiscard]] bool in(int x, int y) const { return x >= 0 && y >= 0 && x < n && y < n; }
    T& operator()(int x, int y) { return v[id(x, y)]; }
    const T& operator()(int x, int y) const { return v[id(x, y)]; }
};

// the mean of the (2 r + 1)^2 cells round each
Cells<float> mean_round(const Cells<float>& a, int r) {
    const int n = a.n, w = n + 1;
    std::vector<double> s(static_cast<std::size_t>(w) * static_cast<std::size_t>(w), 0.0);
    const auto at = [w](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); };
    for (int y = 0; y < n; ++y) {
        double row = 0;
        for (int x = 0; x < n; ++x) row += static_cast<double>(a(x, y)), s[at(x + 1, y + 1)] = s[at(x + 1, y)] + row;
    }
    Cells<float> o(n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const int x0 = (std::max)(0, x - r), y0 = (std::max)(0, y - r), x1 = (std::min)(n, x + r + 1), y1 = (std::min)(n, y + r + 1);
            o(x, y) = static_cast<float>((s[at(x1, y1)] - s[at(x0, y1)] - s[at(x1, y0)] + s[at(x0, y0)]) / ((x1 - x0) * (y1 - y0)));
        }
    return o;
}

// the highest (sign 1) or lowest (-1) of the (2 r + 1)^2 cells round each
Cells<float> extreme(const Cells<float>& a, int r, float sign) {
    const int n = a.n;
    Cells<float> t(n), o(n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float m = -1e9f;
            for (int k = (std::max)(0, x - r); k <= (std::min)(n - 1, x + r); ++k) m = (std::max)(m, a(k, y) * sign);
            t(x, y) = m;
        }
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            float m = -1e9f;
            for (int k = (std::max)(0, y - r); k <= (std::min)(n - 1, y + r); ++k) m = (std::max)(m, t(x, k));
            o(x, y) = m * sign;
        }
    return o;
}

// metres from each cell to the nearest one that is `what`
Cells<float> metres_to(const Cells<char>& m, char what) {
    const int n = m.n;
    Cells<float> d(n, 1e6f);
    for (std::size_t i = 0; i < m.v.size(); ++i)
        if (m.v[i] == what) d.v[i] = 0.f;
    constexpr float kA = 0.955f, kB = 1.3693f;
    const auto step = [&](int x, int y, int dx, int dy, float c) {
        if (d.in(x + dx, y + dy)) d(x, y) = (std::min)(d(x, y), d(x + dx, y + dy) + c);
    };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) step(x, y, -1, 0, kA), step(x, y, 0, -1, kA), step(x, y, -1, -1, kB), step(x, y, 1, -1, kB);
    for (int y = n - 1; y >= 0; --y)
        for (int x = n - 1; x >= 0; --x) step(x, y, 1, 0, kA), step(x, y, 0, 1, kA), step(x, y, 1, 1, kB), step(x, y, -1, 1, kB);
    for (auto& x : d.v) x *= static_cast<float>(kCell);
    return d;
}

struct Sheet { // a street rolled out: rows along it (s), columns across it (u, to the right going out)
    int ns = 0, nu = 0;
    std::vector<float> v;
    Sheet() = default;
    Sheet(int s, int u, float x = 0.f) : ns(s), nu(u), v(static_cast<std::size_t>(s) * static_cast<std::size_t>(u), x) {}
    float& operator()(int s, int u) { return v[static_cast<std::size_t>(s) * static_cast<std::size_t>(nu) + static_cast<std::size_t>(u)]; }
    float operator()(int s, int u) const { return v[static_cast<std::size_t>(s) * static_cast<std::size_t>(nu) + static_cast<std::size_t>(u)]; }
};

// ---- a zebra's stripes: waves of one length across the street ----

constexpr int kWaves = 6, kReach = 8;
struct Waves {
    float c[kWaves][2 * kReach + 1], s[kWaves][2 * kReach + 1];
    Waves() {
        constexpr double kLong[kWaves] = {0.8, 0.9, 1.0, 1.1, 1.25, 1.4}; // metres, a stripe and its gap
        for (int p = 0; p < kWaves; ++p)
            for (int q = -kReach; q <= kReach; ++q) {
                const double t = 2 * 180 * kDeg * q * kCell / kLong[p];
                c[p][q + kReach] = static_cast<float>(std::cos(t)), s[p][q + kReach] = static_cast<float>(std::sin(t));
            }
    }
};
const Waves& waves() {
    static const Waves w;
    return w;
}

// How much (0..1) of what varies across the street round each place is stripes, looked at `half` cells to both sides; and
// how strong they are. They may lean up to 40 degrees off the street's own way. On every second row and column.
void stripes(const Sheet& U, int half, Sheet& share, Sheet& strong) {
    const Waves& w = waves();
    const int ms = (U.ns + 1) / 2, mu = (U.nu + 1) / 2, m = 2 * half + 1;
    share = Sheet(ms, mu), strong = Sheet(ms, mu);
    float q2 = 0;
    for (int q = -half; q <= half; ++q) q2 += static_cast<float>(q * q);
    std::vector<float> V(static_cast<std::size_t>(U.nu));
    std::array<float, 2 * kReach + 1> f{};
    for (const double lean : {-40.0, -20.0, 0.0, 20.0, 40.0}) {
        std::array<int, 7> off{};
        for (int q = -3; q <= 3; ++q) off[static_cast<std::size_t>(q + 3)] = static_cast<int>(std::lround(q * std::tan(lean * kDeg)));
        for (int a = 0; a < ms; ++a) {
            for (int b = 0; b < U.nu; ++b) { // the mean along the stripes
                float x = 0;
                int k = 0;
                for (int q = -3; q <= 3; ++q) {
                    const int aa = 2 * a + q, bb = b + off[static_cast<std::size_t>(q + 3)];
                    if (aa < 0 || aa >= U.ns || bb < 0 || bb >= U.nu || U(aa, bb) < -50.f) continue;
                    x += U(aa, bb), ++k;
                }
                V[static_cast<std::size_t>(b)] = k > 3 ? x / static_cast<float>(k) : kNone;
            }
            for (int i = 0; i < mu; ++i) {
                const int b = 2 * i;
                if (b < half || b >= U.nu - half) continue;
                const float* v = &V[static_cast<std::size_t>(b)];
                if (v[-half] < -50.f || v[half] < -50.f || v[0] < -50.f) continue;
                float mid = 0, slope = 0, e = 0;
                for (int q = -half; q <= half; ++q) mid += v[q], slope += v[q] * static_cast<float>(q);
                mid /= static_cast<float>(m), slope /= q2;
                for (int q = -half; q <= half; ++q) {
                    const float d = v[q] - mid - slope * static_cast<float>(q);
                    f[static_cast<std::size_t>(q + half)] = d;
                    e += d * d;
                }
                if (e < static_cast<float>(m) * 0.0012f) continue;
                float best = 0;
                for (int p = 0; p < kWaves; ++p) {
                    float x = 0, y = 0;
                    const float *cs = &w.c[p][kReach - half], *sn = &w.s[p][kReach - half];
                    for (int q = 0; q < m; ++q) x += f[static_cast<std::size_t>(q)] * cs[q], y += f[static_cast<std::size_t>(q)] * sn[q];
                    best = (std::max)(best, (x * x + y * y) * 2.f / static_cast<float>(m));
                }
                const float g = (std::min)(1.f, best / e);
                if (g > share(a, i)) share(a, i) = g, strong(a, i) = std::sqrt(2.f * best / static_cast<float>(m));
            }
        }
    }
}

struct Leg { // a street that comes in, on the map
    V2d m, d, r; // its mouth's middle, the way out, the right of that
    double l = 0, h = 0; // its carriageway's edges
    bool median = false;
    double ml = 0, mh = 0;
    int in = 0, out = 0; // lanes
    double side = -1;    // the one incoming traffic keeps to
};

struct Zebra { // on the photo, about the leg's place on the map
    bool is = false;
    double l = 0, h = 0;         // from .. to across
    double at = 0, slope = 0;    // its middle line: s = at + slope u
    double wide = 0, cover = 0, clear = 0;
    double free = 1, over = 1;   // no leaves on it; it lies over its own street
    double much = 0;             // its size, less far from the mouth
    [[nodiscard]] double sure(const Leg& a) const {
        const double w = h - l;
        if (!is || w < 2.4 || wide < 1.2) return 0;
        const double k = (std::min)(1.0, w / (std::max)(3.0, 0.8 * (a.h - a.l)));
        return unit((k - 0.25) / 0.45) * unit((cover - 0.55) / 0.3) * (std::min)(1.0, clear / 0.8) * free * over;
    }
};

struct Edge2 {
    double u = 0, sure = 0;
};
struct Sides {
    Edge2 l, h;
};

// ---- the arrows painted on a lane, as who drives in sees them ----

enum Turns : std::uint8_t { kAhead = 1, kLeft = 2, kRight = 4 };
struct Arrow {
    std::uint8_t turns = 0;
    int w = 0, h = 0;
    std::vector<float> v; // rows from its tip back; mean 0, length 1
};

bool inside(const std::vector<V2d>& p, V2d q) {
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < p[i].x + (q.y - p[i].y) / (p[j].y - p[i].y) * (p[j].x - p[i].x)) in = !in;
    return in;
}

const std::vector<Arrow>& arrow_shapes() {
    static const std::vector<Arrow> all = [] {
        std::vector<Arrow> o;
        for (const double L : {3.4, 5.0}) {
            const double h = L / 2, head = L < 4 ? 1.1 : 1.5;
            using Shape = std::vector<std::vector<V2d>>;
            const auto ahead = [&](Shape& s) {
                s.push_back({{-0.09, -h}, {0.09, -h}, {0.09, h - head + 0.1}, {-0.09, h - head + 0.1}});
                s.push_back({{-0.42, h - head}, {0.42, h - head}, {0, h}});
            };
            const auto turn = [&](Shape& s, double g, bool shaft) {
                const double t = h - (shaft ? 0 : head * 0.7);
                if (shaft) s.push_back({{-0.09, -h}, {0.09, -h}, {0.09, t - 0.45}, {-0.09, t - 0.45}});
                s.push_back({{-0.09 * g, t - 0.75}, {-0.09 * g, t - 0.35}, {g * 0.5, t - 0.3}, {g * 0.5, t - 0.55}});
                s.push_back({{g * 0.45, t}, {g * 0.45, t - 0.9}, {g * 1.05, t - 0.42}});
            };
            for (const int kind : {1, 2, 4, 3, 5}) {
                Shape s;
                if (kind & kAhead) ahead(s);
                if (kind & kLeft) turn(s, -1, !(kind & kAhead));
                if (kind & kRight) turn(s, 1, !(kind & kAhead));
                Arrow a;
                a.turns = static_cast<std::uint8_t>(kind);
                a.w = 10, a.h = static_cast<int>((L + 1.0) / kCell);
                std::vector<float> c(static_cast<std::size_t>(a.w * a.h), 0.f);
                constexpr int kSub = 6;
                for (int y = 0; y < a.h; ++y)
                    for (int x = 0; x < a.w; ++x) {
                        int k = 0;
                        for (int j = 0; j < kSub; ++j)
                            for (int i = 0; i < kSub; ++i) {
                                const V2d q{(x + (i + 0.5) / kSub) * kCell - 1.25, h + 0.5 - (y + (j + 0.5) / kSub) * kCell};
                                k += std::any_of(s.begin(), s.end(), [&](const auto& p) { return inside(p, q); });
                            }
                        c[static_cast<std::size_t>(y * a.w + x)] = static_cast<float>(k) / static_cast<float>(kSub * kSub);
                    }
                a.v = c; // as soft as a photo has it
                constexpr float kSoft[3] = {0.11f, 0.78f, 0.11f};
                double mean = 0, sq = 0;
                for (int y = 0; y < a.h; ++y)
                    for (int x = 0; x < a.w; ++x) {
                        float t = 0;
                        for (int j = -1; j <= 1; ++j)
                            for (int i = -1; i <= 1; ++i)
                                if (x + i >= 0 && x + i < a.w && y + j >= 0 && y + j < a.h) t += c[static_cast<std::size_t>((y + j) * a.w + x + i)] * kSoft[i + 1] * kSoft[j + 1];
                        a.v[static_cast<std::size_t>(y * a.w + x)] = t;
                        mean += static_cast<double>(t);
                    }
                mean /= static_cast<double>(a.v.size());
                for (auto& t : a.v) t -= static_cast<float>(mean), sq += static_cast<double>(t) * static_cast<double>(t);
                for (auto& t : a.v) t /= static_cast<float>(std::sqrt(sq));
                o.push_back(std::move(a));
            }
        }
        return o;
    }();
    return all;
}

struct Curve {
    std::vector<V2d> p;
    float radius = 0.f, sure = 0.f;
};

struct Blot { // something that is no road, shut in by road
    int k = 0;
    double sure = 0, green = 0;
    V2d c;
    std::vector<V2d> rim;
};

bool says(const std::string& tag, const char* what) { // "key=value" among the "a=b;c=d" of a hint
    return (";" + tag + ";").find(";" + std::string(what) + ";") != std::string::npos;
}

// Works on the photo's own ground: a place of the map is at + shift_ there.
class Reader {
public:
    Reader(const std::vector<editor::JunctionArmInfo>& arms, const SeenAt& photo, const std::vector<CrossHint>& hints, double half) : arms_(arms), hints_(hints) {
        double reach = 0;
        for (const auto& a : arms) {
            Leg g;
            g.m = {a.mouth_x, a.mouth_y}, g.d = norm({a.dir_x, a.dir_y}), g.r = right_of(g.d);
            g.l = a.u_l, g.h = a.u_r;
            g.median = a.median && a.med_r > a.med_l;
            g.ml = a.med_l, g.mh = a.med_r;
            g.in = a.lanes_in, g.out = a.lanes_out;
            g.side = a.in_side > 0.f ? 1 : -1;
            reach = (std::max)(reach, len(g.m));
            mid_ = mid_ + g.m * (1.0 / static_cast<double>(arms.size()));
            legs_.push_back(g);
        }
        take((std::clamp)((std::max)(half, reach + 20.0), 25.0, 60.0), photo);
    }

    void run(CrossSeen& out) {
        const std::size_t N = legs_.size();
        std::vector<std::vector<Zebra>> may;
        for (const auto& a : legs_) may.push_back(find_zebras(a)), zebras_.push_back(may.back().empty() ? Zebra{} : may.back().front());
        for (int turn = 0; turn < 2; ++turn) { // (the colours are learnt where the streets are: again when they lie elsewhere)
            told_ = learn();
            sort_cells();
            for (std::size_t i = 0; i < N; ++i) zebras_[i].free = free_of_leaves(legs_[i], zebras_[i]);
            weigh();
            const V2d was = shift_;
            shift_ = find_shift();
            if (len(shift_ - was) < 1.1) break;
        }
        if (!told_) shift_ = {};
        bool other = false;
        for (std::size_t i = 0; i < N; ++i) { // of what looks like a zebra, that which lies over its street
            const auto& a = legs_[i];
            double best = 0;
            for (std::size_t k = 0; k < may[i].size(); ++k) {
                auto& z = may[i][k];
                const double e = dot(shift_, a.r), o = (std::min)(z.h, a.h + e + 1.5) - (std::max)(z.l, a.l + e - 1.5);
                z.over = unit(((std::max)(0.0, o) / (std::max)(1.0, (std::min)(z.h - z.l, a.h - a.l)) - 0.3) / 0.3); // (one zebra may cross several streets side by side)
                z.free = free_of_leaves(a, z);
                const double v = z.sure(a) * z.much;
                if (k && v <= best) continue;
                best = v, zebras_[i] = z;
                other = other || k > 0;
            }
        }
        if (other) weigh();
        for (std::size_t i = 0; i < N; ++i) sides_.push_back(find_sides(legs_[i], zebras_[i]));
        soft_ = mean_round(light_, 1);
        std::vector<Curve> kerbs(N);
        if (N >= 2)
            for (std::size_t i = 0; i < N; ++i) kerbs[i] = find_kerb(i, (i + 1) % N);
        room(kerbs);
        const auto blots = find_blots();

        out.shift = shift_;
        out.corners.resize(N), out.arms.resize(N);
        for (std::size_t i = 0; i < N; ++i) {
            auto& c = out.corners[i];
            c.radius = kerbs[i].radius, c.sure = told_ ? kerbs[i].sure : 0.f;
            for (const V2d p : kerbs[i].p) c.kerb.push_back(p - shift_);
            read_leg(i, out.arms[i]);
        }
        for (const auto& b : blots) {
            if (b.sure < 0.25) continue;
            CrossSeen::Island q;
            for (const V2d p : b.rim) q.rim.push_back(p - shift_);
            q.green = b.green >= 0.4;
            q.sure = static_cast<float>(b.sure);
            out.islands.push_back(std::move(q));
        }
        lay_ground(blots, out);
        use_hints(out);
    }

private:
    // ---- the photo ----
    [[nodiscard]] int cx(double x) const { return static_cast<int>(std::floor((x - lo_.x) / kCell)); }
    [[nodiscard]] int cy(double y) const { return static_cast<int>(std::floor((y - lo_.y) / kCell)); }
    [[nodiscard]] V2d middle(int x, int y) const { return lo_ + V2d{(x + 0.5) * kCell, (y + 0.5) * kCell}; }
    template <class T>
    [[nodiscard]] T at(const Cells<T>& g, V2d p, T none) const {
        const int x = cx(p.x), y = cy(p.y);
        return g.in(x, y) ? g(x, y) : none;
    }
    [[nodiscard]] float road_at(V2d p) const { return at(road_, p, 0.f); }

    void take(double half, const SeenAt& photo) {
        n_ = static_cast<int>(2 * half / kCell);
        lo_ = {-half, -half};
        light_ = Cells<float>(n_), red_ = Cells<float>(n_), blue_ = Cells<float>(n_);
        gone_ = Cells<char>(n_, 0);
        const double q = kCell / 4, most = (half + 3) * (half + 3);
        for (int y = 0; y < n_; ++y)
            for (int x = 0; x < n_; ++x) {
                const V2d p = middle(x, y);
                Rgb c;
                if (dot(p, p) < most) {
                    const Rgb a = photo(p + V2d{-q, -q}), b = photo(p + V2d{q, q});
                    c = {(a.r + b.r) * 0.5f, (a.g + b.g) * 0.5f, (a.b + b.b) * 0.5f};
                }
                const float s = c.r + c.g + c.b, l = s / 3.f + 4.f;
                gone_(x, y) = s < 6.f;
                light_(x, y) = std::log(l), red_(x, y) = (c.r - c.g) / l, blue_(x, y) = (c.b - c.g) / l;
            }
        Cells<float> d(n_);
        for (int y = 0; y + 1 < n_; ++y)
            for (int x = 0; x + 1 < n_; ++x) d(x, y) = std::fabs(light_(x, y) - light_(x + 1, y)) + std::fabs(light_(x, y) - light_(x, y + 1));
        rough_ = mean_round(d, 2);
        painted_ = Cells<char>(n_, 0);
    }

    // the light between the cells' middles
    [[nodiscard]] float light_at(V2d p) const {
        const double fx = (p.x - lo_.x) / kCell - 0.5, fy = (p.y - lo_.y) / kCell - 0.5;
        const int x = static_cast<int>(std::floor(fx)), y = static_cast<int>(std::floor(fy));
        if (x < 0 || y < 0 || x + 1 >= n_ || y + 1 >= n_) return kNone;
        if (gone_(x, y) || gone_(x + 1, y) || gone_(x, y + 1) || gone_(x + 1, y + 1)) return kNone;
        const float a = static_cast<float>(fx - x), b = static_cast<float>(fy - y);
        return (light_(x, y) * (1 - a) + light_(x + 1, y) * a) * (1 - b) + (light_(x, y + 1) * (1 - a) + light_(x + 1, y + 1) * a) * b;
    }

    // every cell with its middle in the shape
    template <class F>
    void each_in(const std::vector<V2d>& p, F&& put) const {
        if (p.size() < 3) return;
        double y0 = 1e9, y1 = -1e9;
        for (const V2d q : p) y0 = (std::min)(y0, q.y), y1 = (std::max)(y1, q.y);
        std::vector<double> xs;
        for (int y = (std::max)(0, cy(y0)); y <= (std::min)(n_ - 1, cy(y1)); ++y) {
            const double at_y = lo_.y + (y + 0.5) * kCell;
            xs.clear();
            for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
                if ((p[i].y > at_y) != (p[j].y > at_y)) xs.push_back(p[i].x + (at_y - p[i].y) / (p[j].y - p[i].y) * (p[j].x - p[i].x));
            std::sort(xs.begin(), xs.end());
            for (std::size_t k = 0; k + 1 < xs.size(); k += 2) {
                const int a = (std::max)(0, static_cast<int>(std::ceil((xs[k] - lo_.x) / kCell - 0.5))), b = (std::min)(n_ - 1, static_cast<int>(std::floor((xs[k + 1] - lo_.x) / kCell - 0.5)));
                for (int x = a; x <= b; ++x) put(x, y);
            }
        }
    }

    // ---- the zebra over a street: read from the light alone, so in the shade too ----
    std::vector<Zebra> find_zebras(const Leg& a) { // the widest first
        std::vector<Zebra> found;
        const double out = legs_.size() > 2 ? (std::min)(dot(a.m - mid_, a.d), dot(a.m, a.d)) : dot(a.m, a.d);
        const double back = (std::clamp)(out, 8.0, 30.0), s0 = -std::ceil(back) - 2.0, u0 = a.l - 8;
        Sheet U(static_cast<int>((14 - s0) / kCell), static_cast<int>((a.h - a.l + 16) / kCell) + 1);
        for (int i = 0; i < U.ns; ++i)
            for (int j = 0; j < U.nu; ++j) U(i, j) = light_at(a.m + a.d * (s0 + i * kCell) + a.r * (u0 + j * kCell));
        Sheet wide, wide_s, tight, tight_s; // (a small zebra shows only in a narrow look)
        stripes(U, 8, wide, wide_s);
        stripes(U, 5, tight, tight_s);
        const int ms = wide.ns, mu = wide.nu;
        Sheet raw(ms, mu), k(ms, mu);
        for (std::size_t i = 0; i < raw.v.size(); ++i) {
            float v = 0;
            if (wide.v[i] > 0.5f && wide_s.v[i] > 0.06f) v = (std::min)(1.f, (wide.v[i] - 0.3f) / 0.4f);
            if (tight.v[i] > 0.72f && tight_s.v[i] > 0.12f) v = (std::max)(v, (std::min)(1.f, (tight.v[i] - 0.4f) / 0.4f));
            raw.v[i] = v;
        }
        double sum = 0;
        int some = 0;
        for (int i = 0; i < ms; ++i)
            for (int j = 0; j < mu; ++j) {
                float t = 0;
                for (int p = (std::max)(0, i - 1); p <= (std::min)(ms - 1, i + 1); ++p)
                    for (int q = (std::max)(0, j - 1); q <= (std::min)(mu - 1, j + 1); ++q) t += raw(p, q);
                if (t / 9.f <= 0.45f || raw(i, j) <= 0.f) continue;
                k(i, j) = raw(i, j);
                sum += static_cast<double>(raw(i, j)), ++some;
                if (raw(i, j) <= 0.5f) continue;
                const V2d p = a.m + a.d * (s0 + i * kFine) + a.r * (u0 + j * kFine);
                for (int y = cy(p.y) - 1; y <= cy(p.y) + 1; ++y)
                    for (int x = cx(p.x) - 1; x <= cx(p.x) + 1; ++x)
                        if (painted_.in(x, y)) painted_(x, y) = 1;
            }
        if (!some) return found;
        // the straight band that holds most of them, rather near the mouth
        double best = 0, bs = 0, bt = 0;
        const int j0 = (std::max)(0, static_cast<int>(std::ceil((a.l - 6 - u0) / kFine))), j1 = (std::min)(mu - 1, static_cast<int>(std::floor((a.h + 6 - u0) / kFine)));
        for (int ti = -9; ti <= 9; ++ti) {
            const double t = std::tan(ti * 5 * kDeg);
            for (double s = -back + 1; s <= 12; s += kFine) {
                double g = 0;
                for (int j = j0; j <= j1; ++j) {
                    const int i = static_cast<int>(std::floor((s + (u0 + j * kFine) * t - s0) / kFine + 0.5));
                    for (int q = (std::max)(0, i - 2); q <= (std::min)(ms - 1, i + 2); ++q) g += static_cast<double>(k(q, j)) / 5;
                }
                g = g * (1 - 0.012 * (std::min)(30.0, std::fabs(s + 2))) - std::abs(ti) * 0.12;
                if (g > best) best = g, bs = s, bt = t;
            }
        }
        if (best < 4) return found;
        struct Col {
            double u, a, b;
        };
        std::vector<std::vector<Col>> runs;
        for (int j = j0; j <= j1; ++j) {
            const double u = u0 + j * kFine;
            const int i0 = static_cast<int>(std::lround((bs + u * bt - s0) / kFine));
            std::vector<int> got;
            for (int i = (std::max)(0, i0 - 1); i <= (std::min)(ms - 1, i0 + 1); ++i)
                if (k(i, j) > 0.f) got.push_back(i);
            if (got.empty()) continue;
            const int c = got[got.size() / 2];
            int a0 = c, a1 = c;
            while (a0 > 0 && k(a0 - 1, j) > 0.f && c - a0 < 8) --a0;
            while (a1 + 1 < ms && k(a1 + 1, j) > 0.f && a1 - c < 8) ++a1;
            if (runs.empty() || u - runs.back().back().u > 2.6) runs.emplace_back();
            runs.back().push_back({u, s0 + a0 * kFine - 0.25, s0 + a1 * kFine + 0.25});
        }
        for (const auto& R : runs) {
            if (R.size() < 4) continue;
            Zebra z;
            double mid_u = 0, mid_s = 0, uu = 0, us = 0;
            const double c = static_cast<double>(R.size());
            std::vector<double> thick;
            for (const auto& q : R) mid_u += q.u / c, mid_s += (q.a + q.b) / 2 / c, thick.push_back(q.b - q.a);
            for (const auto& q : R) uu += (q.u - mid_u) * (q.u - mid_u), us += (q.u - mid_u) * ((q.a + q.b) / 2 - mid_s);
            std::nth_element(thick.begin(), thick.begin() + static_cast<std::ptrdiff_t>(thick.size() / 2), thick.end());
            z.is = true;
            z.l = R.front().u - 0.25, z.h = R.back().u + 0.25;
            z.slope = uu > 0 ? us / uu : 0, z.at = mid_s - z.slope * mid_u;
            z.wide = thick[thick.size() / 2];
            z.cover = c / ((R.back().u - R.front().u) / kFine + 1);
            z.clear = sum / some;
            z.much = c * (1 - 0.012 * (std::min)(30.0, std::fabs(bs + 2)));
            found.push_back(z);
        }
        std::stable_sort(found.begin(), found.end(), [](const Zebra& p, const Zebra& q) { return p.much > q.much; });
        return found;
    }

    [[nodiscard]] static std::vector<V2d> shape_of(const Leg& a, const Zebra& z) {
        const auto f = [&](double u, double s) { return a.m + a.d * (z.at + z.slope * u + s * z.wide / 2) + a.r * u; };
        return {f(z.l, -1), f(z.h, -1), f(z.h, 1), f(z.l, 1)};
    }

    [[nodiscard]] double free_of_leaves(const Leg& a, const Zebra& z) const {
        if (!z.is) return 0;
        int all = 0, leaf = 0;
        each_in(shape_of(a, z), [&](int x, int y) {
            const auto k = kind_(x, y);
            ++all, leaf += k == kLeaves || k == kLawn || k == kRoof;
        });
        return all < 10 ? 0 : 1 - unit((static_cast<double>(leaf) / all - 0.25) / 0.2);
    }

    // ---- the road's own colour, from the middle of its streets ----
    bool learn() {
        struct Seed {
            Tone t;
            float w;
        };
        std::vector<Seed> S;
        const double every = legs_.size() > 8 ? 2.0 : 1.0;
        for (const auto& a : legs_) {
            const std::pair<double, double> part[2] = {{a.l, a.median ? a.ml : a.h}, {a.median ? a.mh : a.h, a.h}};
            for (int k = 0; k < (a.median ? 2 : 1); ++k)
                for (double s = -8; s < 16.5; s += every)
                    for (const double f : {0.3, 0.5, 0.7}) {
                        const V2d p = a.m + shift_ + a.d * s + a.r * (part[k].first + (part[k].second - part[k].first) * f);
                        const int x = cx(p.x), y = cy(p.y);
                        if (!light_.in(x, y) || gone_(x, y)) continue;
                        const float r = rough_(x, y);
                        S.push_back({{light_(x, y), red_(x, y), blue_(x, y)}, r < 0.09f ? 1.f : r < 0.16f ? 0.35f : 0.1f}); // (smooth places: no cars, no paint)
                    }
        }
        tones_.clear();
        has_shade_ = false;
        const std::size_t n = S.size();
        if (n < 20) return false;
        const auto apart = [](const Tone& p, const Tone& q) {
            const float l = (p.l - q.l) / 0.13f, a = (p.a - q.a) / 0.045f, b = (p.b - q.b) / 0.045f;
            return l * l + a * a + b * b;
        };
        std::vector<float> D(n, 0.f), G(n); // how many are like each; how much it is a road's grey
        const auto ramp = [](float v, float a, float b) { return (std::clamp)((v - a) / (b - a), 0.f, 1.f); };
        for (std::size_t i = 0; i < n; ++i) {
            const Tone& p = S[i].t;
            for (std::size_t j = 0; j < n; ++j)
                if (const float d = apart(p, S[j].t); d < 4.f) D[i] += (1.f - d / 4.f) * S[j].w;
            D[i] /= static_cast<float>(n);
            G[i] = D[i] * ramp(p.a, -0.32f, -0.22f) * ramp(-p.a, -0.32f, -0.22f) * ramp(p.b, -0.46f, -0.34f) * ramp(-p.b, -0.22f, -0.12f) * ramp(p.l, 3.807f, 4.248f);
        }
        const auto centre = [&](Tone m) { // the middle of those like it
            for (int k = 0; k < 4; ++k) {
                float w = 0, l = 0, a = 0, b = 0;
                for (const auto& s : S)
                    if (apart(s.t, m) < 4.f) w += s.w, l += s.t.l * s.w, a += s.t.a * s.w, b += s.t.b * s.w;
                if (w < 2.f) break;
                m = {l / w, a / w, b / w};
            }
            return m;
        };
        const auto top = static_cast<std::size_t>(std::max_element(G.begin(), G.end()) - G.begin());
        const float most = G[top];
        if (most < 0.012f) return false;
        tones_.push_back(centre(S[top].t));
        const Tone lit = tones_[0];
        // a second paving (concrete by asphalt), and the road in the shade
        float two = 0, dark = 0;
        std::size_t i2 = 0, i3 = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const Tone& p = S[i].t;
            if (G[i] > two && apart(p, lit) > 5.f && std::fabs(p.l - lit.l) < 0.38f) two = G[i], i2 = i;
            if (D[i] > dark && p.l < lit.l - 0.35f && p.a < lit.a - 0.08f) dark = D[i], i3 = i;
        }
        if (two > 0.22f * most) tones_.push_back(centre(S[i2].t));
        if (dark > 0.01f) shade_ = centre(S[i3].t), has_shade_ = true;
        return true;
    }

    // ---- what each cell looks like, and how much like road (-1 .. 1, 0 not to be told) ----
    void sort_cells() {
        const Tone lit = told_ ? tones_[0] : Tone{4.6f, -0.1f, -0.15f};
        kind_ = Cells<std::uint8_t>(n_, kLeaves);
        like_ = Cells<float>(n_, 0.f);
        // green: a lawn is even, leaves are not
        Cells<char> green(n_, 0);
        for (std::size_t i = 0; i < green.v.size(); ++i) {
            const float l = light_.v[i] - lit.l, a = red_.v[i] - lit.a, b = blue_.v[i] - lit.b;
            green.v[i] = !gone_.v[i] && -(a + b) > 0.17f && b < -0.02f && a < 0.2f && l > -0.9f;
        }
        Cells<float> uneven(n_, 0.f), count(n_, 0.f);
        for (int y = 0; y + 1 < n_; ++y)
            for (int x = 0; x + 1 < n_; ++x)
                if (green(x, y) && green(x + 1, y) && green(x, y + 1)) {
                    uneven(x, y) = std::fabs(light_(x, y) - light_(x + 1, y)) + std::fabs(light_(x, y) - light_(x, y + 1));
                    count(x, y) = 1.f;
                }
        uneven = mean_round(uneven, 4), count = mean_round(count, 4);
        for (std::size_t i = 0; i < kind_.v.size(); ++i) {
            auto& k = kind_.v[i];
            auto& v = like_.v[i];
            if (gone_.v[i]) {
                k = kNoPhoto;
                continue;
            }
            const float l = light_.v[i] - lit.l, a = red_.v[i] - lit.a, b = blue_.v[i] - lit.b;
            const bool dim = l < -0.62f || (l < -0.33f && a < -0.05f && b > -0.05f);
            if (a < -0.3f && b > -0.27f && l > -0.2f) { // a cycle path's green paint
                k = kRoad, v = 0.5f;
            } else if (green.v[i]) {
                if (count.v[i] > 0.12f && uneven.v[i] < 0.17f * count.v[i]) k = kLawn, v = -1.f;
            } else if (dim) {
                k = kShade;
                if (!has_shade_) continue;
                const float e = light_.v[i] - shade_.l;
                if (std::fabs(e) < 0.22f && std::fabs(red_.v[i] - shade_.a) < 0.1f && std::fabs(blue_.v[i] - shade_.b) < 0.12f) v = 0.3f;
                else if (e > 0.3f && e < 0.7f) v = -0.2f;
            } else {
                float d = (l / 0.17f) * (l / 0.17f) + (a / 0.06f) * (a / 0.06f) + (b / 0.075f) * (b / 0.075f);
                for (std::size_t q = 1; q < tones_.size(); ++q) {
                    const float l2 = (light_.v[i] - tones_[q].l) / 0.15f, a2 = (red_.v[i] - tones_[q].a) / 0.05f, b2 = (blue_.v[i] - tones_[q].b) / 0.065f;
                    d = (std::min)(d, l2 * l2 + a2 * a2 + b2 * b2);
                }
                if (d < 2.2f) k = kRoad, v = 1.f - d / 2.2f * 0.6f;
                else if (a > 0.16f) k = kRoof, v = -1.f;
                else k = kPaving, v = -(std::min)(1.f, (d - 2.2f) / 4.f);
            }
        }
    }

    // paint, a car's gap, a branch's shadow: what is narrow and has road on both sides is road
    void weigh() {
        road_ = extreme(extreme(like_, 3, 1.f), 3, -1.f);
        for (std::size_t i = 0; i < legs_.size(); ++i)
            if (zebras_[i].sure(legs_[i]) > 0.35) each_in(shape_of(legs_[i], zebras_[i]), [&](int x, int y) { road_(x, y) = 1.f; });
    }

    // ---- how far the photo lies off the map: the streets' ground is road, what is beside them is not ----
    [[nodiscard]] V2d find_shift() const {
        Cells<float> e = road_;
        for (std::size_t i = 0; i < e.v.size(); ++i)
            if (kind_.v[i] == kLeaves && std::fabs(e.v[i]) < 0.02f) e.v[i] = -0.25f; // (trees stand beside a street more than on it)
        e = mean_round(e, 1);
        struct Probe {
            int x, y;
            float w;
        };
        std::vector<Probe> P;
        std::vector<V2d> on, off;
        for (const auto& a : legs_) {
            on.clear(), off.clear();
            const double back = (std::clamp)(dot(a.m - mid_, a.d) - 2, 2.0, 8.0);
            for (double s = -back; s < 19; s += 1) {
                for (double u = a.l + 0.75; u < a.h - 0.5; u += 1)
                    if (!a.median || u <= a.ml - 0.5 || u >= a.mh + 0.5) on.push_back(a.m + a.d * s + a.r * u);
                if (s >= 1)
                    for (const double u : {1.5, 2.5, 3.5}) off.push_back(a.m + a.d * s + a.r * (a.l - u)), off.push_back(a.m + a.d * s + a.r * (a.h + u));
            }
            for (const V2d p : on) P.push_back({cx(p.x), cy(p.y), 1.f / static_cast<float>(on.size())});
            for (const V2d p : off) P.push_back({cx(p.x), cy(p.y), -0.8f / static_cast<float>(off.size())});
        }
        const double N = static_cast<double>(legs_.size());
        double best = -1e18;
        V2d got;
        constexpr int kMost = 14; // half metres
        for (int sy = -kMost; sy <= kMost; ++sy)
            for (int sx = -kMost; sx <= kMost; ++sx) {
                float t = 0;
                for (const auto& p : P)
                    if (e.in(p.x + 2 * sx, p.y + 2 * sy)) t += e(p.x + 2 * sx, p.y + 2 * sy) * p.w;
                const V2d v{sx * 0.5, sy * 0.5};
                double sc = static_cast<double>(t) / N;
                for (std::size_t i = 0; i < legs_.size(); ++i) { // a zebra lies between the kerbs, a whole one from one to the other
                    const auto& a = legs_[i];
                    const auto& z = zebras_[i];
                    const double k = z.sure(a);
                    if (k < 0.5) continue;
                    const double by = dot(v, a.r), over = (std::max)(0.0, a.l + by - z.l) + (std::max)(0.0, z.h - a.h - by);
                    sc -= k * 0.20 * (std::min)(over, 4.0) / N;
                    if (z.h - z.l > 0.8 * (a.h - a.l)) sc -= k * 0.08 * (std::min)(std::fabs(by - (z.l + z.h - a.l - a.h) / 2), 3.0) / N;
                }
                const double h = len(v);
                sc -= 0.012 * h + 0.02 * (std::max)(0.0, h - 3);
                if (sc > best) best = sc, got = v;
            }
        return got;
    }

    // a roof: red, or whiter than any sidewalk
    [[nodiscard]] bool is_house(V2d p) const {
        const int x = cx(p.x), y = cy(p.y);
        return kind_.in(x, y) && (kind_(x, y) == kRoof || (light_(x, y) > 5.40f && !painted_(x, y) && !gone_(x, y)));
    }

    // ---- a street's edges past its mouth ----
    [[nodiscard]] Sides find_sides(const Leg& a, const Zebra& z) const {
        const V2d m = a.m + shift_;
        const double u0 = a.l - 6;
        const int nu = static_cast<int>((a.h + 6 - u0) / kCell + 1e-6) + 1;
        std::vector<double> q(static_cast<std::size_t>(nu)), seen(static_cast<std::size_t>(nu)), wall(static_cast<std::size_t>(nu));
        std::vector<float> v;
        for (int j = 0; j < nu; ++j) {
            v.clear();
            int all = 0, roof = 0;
            for (double s = 0.5; s < 16; s += 0.5) {
                const V2d p = m + a.d * s + a.r * (u0 + j * kCell);
                ++all;
                roof += is_house(p);
                if (const float e = road_at(p); std::fabs(e) > 0.02f) v.push_back(e);
            }
            const auto k = static_cast<std::size_t>(j);
            seen[k] = static_cast<double>(v.size()) / all, wall[k] = static_cast<double>(roof) / all;
            if (v.size() < 5) continue;
            const auto i = (std::min)(v.size() - 1, static_cast<std::size_t>(0.7 * static_cast<double>(v.size()))); // (between parked cars the road shows)
            std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
            q[k] = static_cast<double>(v[i]);
        }
        const double by = dot(shift_, a.r), zk = z.sure(a);
        const auto side = [&](double edge, int sg) {
            Edge2 o{edge, 0};
            double best = -9;
            for (double out = -3.5; out < 4.1; out += 0.25) {
                const double u = edge + sg * out;
                const int j = static_cast<int>(std::lround((u - u0) / kCell));
                double si = 0, so = 0, qi = 0, qo = 0, w = 0;
                int ni = 0, no = 0, nw = 0;
                for (int k = 1; k <= 8; ++k) {
                    if (const int i = j - sg * k; i >= 0 && i < nu) ++ni, si += seen[static_cast<std::size_t>(i)], qi += q[static_cast<std::size_t>(i)] * seen[static_cast<std::size_t>(i)];
                    if (const int i = j + sg * k; k <= 7 && i >= 0 && i < nu) {
                        ++no, so += seen[static_cast<std::size_t>(i)], qo += q[static_cast<std::size_t>(i)] * seen[static_cast<std::size_t>(i)];
                        if (k <= 5) ++nw, w += wall[static_cast<std::size_t>(i)];
                    }
                }
                if (ni < 4 || no < 4) continue;
                qi /= (std::max)(1e-6, si), qo /= (std::max)(1e-6, so), si /= ni, so /= no;
                const double house = nw >= 5 ? (std::min)(1.0, 2 * w / nw) : 0.0;
                const double differs = (qi - qo) * (std::min)(1.0, si / 0.4) * (std::min)(1.0, so / 0.4);
                double sc = differs * (1 - 0.5 * house) - 0.06 * std::fabs(out), sure = unit((differs - 0.35) / 0.8) * (1 - 0.85 * house);
                if (qi < 0.15) sure = 0, sc -= 0.5;
                if (sc > best) best = sc, o = {u, sure};
            }
            if (best < 0.1) o = {edge, 0};
            else if (o.sure < 0.15 && sg * (o.u - edge) > 0) o.u = edge; // (out to a house: the sidewalk before it does not show)
            if (zk > 0.6 && o.sure < 0.45 && z.h - z.l > 0.65 * (a.h - a.l))
                if (const double e = (sg > 0 ? z.h : z.l) - by + sg * 0.3; std::fabs(e - edge) < 3) o = {e, 0.45 * zk};
            return o;
        };
        return {side(a.l, -1), side(a.h, 1)};
    }

    // ---- the kerb from street i's left edge round to street j's right one ----
    [[nodiscard]] static std::vector<V2d> ways_along(const std::vector<V2d>& p) {
        std::vector<V2d> t(p.size());
        for (std::size_t i = 0; i < p.size(); ++i) t[i] = norm(p[(std::min)(i + 1, p.size() - 1)] - p[i ? i - 1 : 0]);
        return t;
    }
    // what is a roof just past the kerb: its house's wall was found, not the kerb
    [[nodiscard]] double house_past(const std::vector<V2d>& p) const {
        const auto t = ways_along(p);
        int red = 0, white = 0;
        for (std::size_t i = 0; i < p.size(); ++i)
            for (const double d : {0.5, 1.0, 1.5}) {
                const V2d q = p[i] + right_of(t[i]) * d;
                if (at(kind_, q, static_cast<std::uint8_t>(kNoPhoto)) == kRoof) ++red;
                else white += is_house(q);
            }
        const double all = static_cast<double>(p.size() * 3);
        return 1 - 0.85 * (std::min)(1.0, 2 * (std::max)(0.0, red / all - 0.1) + 2.5 * white / all);
    }

    [[nodiscard]] Curve find_kerb(std::size_t i, std::size_t j) const {
        const Leg &a = legs_[i], &b = legs_[j];
        const V2d da = a.d, db = b.d, pa = a.m + shift_ + a.r * sides_[i].l.u, pb = b.m + shift_ + b.r * sides_[j].h.u;
        double ang = std::atan2(cross(da, db), dot(da, db));
        if (ang < 0) ang += 360 * kDeg;
        Curve out;
        if (ang > 0.3 && ang < 2.75) {
            const double den = cross(da, db), s = cross(pb - pa, db) / den, t = cross(pb - pa, da) / den; // where both edges meet: pa + da s = pb + db t
            if (s > -45 && s < 4 && t > -45 && t < 4) {
                bend(a, b, pa + da * s, ang, (std::min)(-s, -t), out);
                return out;
            }
        }
        return along(pa, pb);
    }

    // two edges that meet at x: the round or cut corner that leaves the road's cells before it and the others behind it
    void bend(const Leg& a, const Leg& b, V2d x, double ang, double spare, Curve& out) const {
        const V2d da = a.d, db = b.d, o = norm(da + db);
        const double lim = (std::clamp)(spare + 7, 3.0, 26.0), tn = std::tan(ang / 2), sn = std::sin(ang / 2);
        const double usual = (std::max)(a.h - a.l, b.h - b.l) >= 11 ? 7 : 5;
        const int m = static_cast<int>(lim / 0.5);
        std::vector<float> e(static_cast<std::size_t>(m) * static_cast<std::size_t>(m));
        const auto id = [m](int u, int v) { return static_cast<std::size_t>(u) * static_cast<std::size_t>(m) + static_cast<std::size_t>(v); };
        for (int u = 0; u < m; ++u)
            for (int v = 0; v < m; ++v) e[id(u, v)] = road_at(x + da * (0.25 + 0.5 * u) + db * (0.25 + 0.5 * v));
        const double area = std::sin(ang) * 0.25;
        double best = -1e18, size = usual, reach = usual / tn;
        bool cut = false;
        const auto attempt = [&](double r, bool straight) {
            const double T = straight ? r : r / tn;
            if (T > lim) return;
            const V2d c = x + o * (r / sn);
            double sc = 0;
            for (int u = 0; u < m; ++u)
                for (int v = 0; v < m; ++v) {
                    const double uu = 0.25 + 0.5 * u, vv = 0.25 + 0.5 * v;
                    const bool road = straight ? uu + vv < T : uu < T && vv < T && len(x + da * uu + db * vv - c) > r;
                    if (road) sc += static_cast<double>(e[id(u, v)]) * area;
                }
            const double as_round = straight ? r * tn : r;
            sc -= 0.10 * std::fabs(as_round - usual) * (straight ? 1.3 : 1.0) + (straight ? 1.0 : 0.0);
            if (sc > best) best = sc, size = r, reach = T, cut = straight;
        };
        for (const double r : {0.5, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 8.0, 9.5, 11.0, 13.0, 15.0, 18.0, 22.0}) attempt(r, false);
        for (const double r : {2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.5, 10.0, 12.0}) attempt(r, true);
        std::vector<V2d> c;
        for (double u = reach + 3; u > reach + 0.01; u -= 0.5) c.push_back(x + da * u);
        const V2d p0 = x + da * reach, p1 = x + db * reach;
        if (cut) {
            const int k = (std::max)(2, static_cast<int>(len(p1 - p0) / 0.5));
            for (int q = 0; q <= k; ++q) c.push_back(p0 + (p1 - p0) * (static_cast<double>(q) / k));
        } else {
            const V2d z = x + o * (size / sn), v0 = p0 - z, v1 = p1 - z;
            const double al = std::atan2(cross(v0, v1), dot(v0, v1));
            const int k = (std::max)(2, static_cast<int>(std::fabs(al) * size / 0.5));
            for (int q = 0; q <= k; ++q) {
                const double t = al * q / k, cs = std::cos(t), si = std::sin(t);
                c.push_back(z + V2d{v0.x * cs - v0.y * si, v0.x * si + v0.y * cs});
            }
        }
        for (double u = reach + 0.5; u < reach + 3.01; u += 0.5) c.push_back(x + db * u);
        out.radius = static_cast<float>(cut ? size * tn : size);

        // the kerb itself: the smooth line near this one with road on its left and none on its right
        const auto t = ways_along(c);
        const std::size_t N = c.size();
        constexpr int kOff = 21; // -2.5 .. 2.5 m
        std::vector<std::array<float, kOff>> differ(N), known(N), D(N);
        std::vector<std::array<int, kOff>> from(N);
        const auto off = [](int w) { return (w - kOff / 2) * 0.25; };
        for (std::size_t i = 0; i < N; ++i) {
            const V2d r = right_of(t[i]);
            for (int w = 0; w < kOff; ++w) {
                const V2d p = c[i] + r * off(w);
                float in = 0, past = 0, li = 0, lp = 0;
                for (const double d : {0.35, 0.75, 1.25}) in += road_at(p - r * d) / 3.f, past += road_at(p + r * d) / 3.f;
                for (const double d : {0.25, 0.6}) li += at(soft_, p - r * d, 0.f) / 2.f, lp += at(soft_, p + r * d, 0.f) / 2.f;
                const auto k = static_cast<std::size_t>(w);
                differ[i][k] = in - past;
                known[i][k] = std::fabs(in) > 0.1f && std::fabs(past) > 0.1f ? 1.f : 0.f;
                const float cost = -(in - past) - 0.6f * (std::min)(std::fabs(li - lp), 0.4f) + 0.10f * static_cast<float>(off(w) * off(w));
                D[i][k] = i ? 1e9f : cost;
                from[i][k] = w;
                if (!i) continue;
                for (int q = (std::max)(0, w - 2); q <= (std::min)(kOff - 1, w + 2); ++q)
                    if (const float v = D[i - 1][static_cast<std::size_t>(q)] + 0.35f * static_cast<float>((w - q) * (w - q)); v < D[i][k]) D[i][k] = v, from[i][k] = q;
                D[i][k] += cost;
            }
        }
        std::vector<int> pick(N);
        pick[N - 1] = static_cast<int>(std::min_element(D[N - 1].begin(), D[N - 1].end()) - D[N - 1].begin());
        for (std::size_t i = N - 1; i > 0; --i) pick[i - 1] = from[i][static_cast<std::size_t>(pick[i])];
        double differs = 0, told = 0;
        for (std::size_t i = 0; i < N; ++i) {
            const auto k = static_cast<std::size_t>(pick[i]);
            differs += static_cast<double>(differ[i][k]) / static_cast<double>(N), told += static_cast<double>(known[i][k]) / static_cast<double>(N);
            double u = 0;
            for (int q = -2; q <= 2; ++q) u += off(pick[static_cast<std::size_t>((std::clamp)(static_cast<int>(i) + q, 0, static_cast<int>(N) - 1))]) / 5;
            out.p.push_back(c[i] + right_of(t[i]) * u);
        }
        out.sure = static_cast<float>(unit((differs - 0.3) / 0.8) * (std::min)(1.0, told / 0.7) * house_past(out.p));
    }

    // no plain corner (a street that runs through, two carriageways side by side, a big crossing): the way along the
    // road's edge, road on the left, from pa to pb
    [[nodiscard]] Curve along(V2d pa, V2d pb) const {
        Curve out;
        out.p = {pa, pb};
        if (len(pb - pa) < 1) return out;
        constexpr double h = 0.5, kRound = 9;
        const V2d lo{(std::min)(pa.x, pb.x) - kRound, (std::min)(pa.y, pb.y) - kRound};
        const int w = static_cast<int>(std::ceil(((std::max)(pa.x, pb.x) + kRound - lo.x) / h)), t = static_cast<int>(std::ceil(((std::max)(pa.y, pb.y) + kRound - lo.y) / h));
        if (w * t > 40000) return out;
        constexpr int kWay[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
        const auto cell = [&](V2d p) { return static_cast<int>((p.y - lo.y) / h) * w + static_cast<int>((p.x - lo.x) / h); };
        const auto place = [&](int k) { return lo + V2d{(k % w + 0.5) * h, (k / w + 0.5) * h}; };
        const auto edge = [&](V2d p, int k) { // how much there is road on the left and none on the right
            const V2d d = norm({static_cast<double>(kWay[k][0]), static_cast<double>(kWay[k][1])}), l = right_of(d) * -1.0;
            float s = 0;
            for (const double q : {0.5, 1.0}) s += (road_at(p + l * q) - road_at(p - l * q)) / 2.f;
            return static_cast<double>(s);
        };
        const auto dear = [](double s) { return (std::clamp)(1.1 - s * 0.75, 0.12, 1.6); };
        const auto total = static_cast<std::size_t>(w) * static_cast<std::size_t>(t);
        std::vector<double> D(total, 1e18);
        std::vector<signed char> by(total, -1);
        using Next = std::pair<double, int>;
        std::priority_queue<Next, std::vector<Next>, std::greater<Next>> Q;
        const int first = cell(pa), last = cell(pb);
        D[static_cast<std::size_t>(first)] = 0;
        Q.push({0.0, first});
        while (!Q.empty()) {
            const auto [d, k] = Q.top();
            Q.pop();
            if (d > D[static_cast<std::size_t>(k)]) continue;
            if (k == last) break;
            const V2d p = place(k);
            for (int q = 0; q < 8; ++q) {
                const int x = k % w + kWay[q][0], y = k / w + kWay[q][1];
                if (x < 0 || y < 0 || x >= w || y >= t) continue;
                const double c = d + dear(edge(p, q)) * h * (q % 2 ? 1.41421356 : 1.0);
                const auto to = static_cast<std::size_t>(y * w + x);
                if (c < D[to]) D[to] = c, by[to] = static_cast<signed char>(q), Q.push({c, y * w + x});
            }
        }
        std::vector<V2d> p;
        double differs = 0;
        int steps = 0;
        for (int k = last; k != first;) {
            const int q = by[static_cast<std::size_t>(k)];
            if (q < 0) return out;
            p.push_back(place(k));
            k -= kWay[q][1] * w + kWay[q][0];
            differs += (1.1 - dear(edge(place(k), q))) / 0.75, ++steps;
        }
        if (!steps) return out;
        p.push_back(place(first));
        std::reverse(p.begin(), p.end());
        for (int k = 0; k < 3 && p.size() > 4; ++k) {
            const auto was = p;
            for (std::size_t i = 1; i + 1 < p.size(); ++i) p[i] = (was[i - 1] + was[i] * 2 + was[i + 1]) * 0.25;
        }
        p.front() = pa, p.back() = pb;
        const auto d = ways_along(p);
        int told = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V2d r = right_of(d[i]);
            float in = 0, past = 0;
            for (const double q : {0.5, 1.0}) in += road_at(p[i] - r * q) / 2.f, past += road_at(p[i] + r * q) / 2.f;
            told += std::fabs(in) > 0.1f && std::fabs(past) > 0.1f;
        }
        out.sure = static_cast<float>(unit((differs / steps - 0.3) / 0.8) * (std::min)(1.0, static_cast<double>(told) / static_cast<double>(p.size()) / 0.7) * house_past(p));
        out.p = std::move(p);
        return out;
    }

    // the crossing's own ground: between its kerbs, and 12 m of each street
    void room(const std::vector<Curve>& kerbs) {
        std::vector<V2d> p;
        for (std::size_t i = 0; i < legs_.size(); ++i) {
            const auto& a = legs_[i];
            const V2d m = a.m + shift_ + a.d * 12;
            p.push_back(m + a.r * sides_[i].h.u), p.push_back(m + a.r * sides_[i].l.u);
            p.insert(p.end(), kerbs[i].p.begin(), kerbs[i].p.end());
        }
        room_ = Cells<char>(n_, 0);
        each_in(p, [&](int x, int y) { room_(x, y) = 1; });
        in_room_ = metres_to(room_, 0);
        off_room_ = metres_to(room_, 1);
    }

    // ---- what stands in the road: islands and medians ----
    std::vector<Blot> find_blots() {
        std::vector<Blot> out;
        spot_ = Cells<int>(n_, 0);
        if (!told_) return out;
        const auto count = room_.v.size();
        const auto road = [&](std::size_t i) { return painted_.v[i] ? 1.f : road_.v[i]; };
        std::vector<char> plain(count);
        Cells<float> f(n_);
        for (std::size_t i = 0; i < count; ++i) {
            plain[i] = road(i) < -0.15f || (kind_.v[i] == kLawn && !painted_.v[i]);
            f.v[i] = room_.v[i] && (plain[i] || (kind_.v[i] == kLeaves && road(i) < 0.2f)) ? 1.f : 0.f;
        }
        f = extreme(extreme(f, 2, 1.f), 2, -1.f); // (one thing in two pieces)
        for (std::size_t i = 0; i < count; ++i)
            if (road(i) > 0.35f || !room_.v[i]) f.v[i] = 0.f;
        f = extreme(extreme(f, 1, -1.f), 1, 1.f);
        Cells<char> is(n_, 0);
        for (std::size_t i = 0; i < count; ++i) is.v[i] = f.v[i] > 0.5f;
        const auto deep = metres_to(is, 0);
        Cells<int> ring(n_, 0);
        std::vector<int> st, all;
        std::vector<float> lights;
        int k = 0;
        for (int y0 = 0; y0 < n_; ++y0)
            for (int x0 = 0; x0 < n_; ++x0) {
                if (!is(x0, y0) || spot_(x0, y0)) continue;
                ++k;
                all.clear();
                st.assign(1, y0 * n_ + x0);
                spot_(x0, y0) = k;
                while (!st.empty()) {
                    const int c = st.back();
                    st.pop_back();
                    all.push_back(c);
                    for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                        const int x = c % n_ + dx, y = c / n_ + dy;
                        if (is.in(x, y) && is(x, y) && !spot_(x, y)) spot_(x, y) = k, st.push_back(y * n_ + x);
                    }
                }
                const double cells = static_cast<double>(all.size()), area = cells * kCell * kCell;
                if (area < 5) continue;
                double mx = 0, my = 0, xx = 0, yy = 0, xy = 0, within = 0, sure = 0, green = 0, wide = 0, red = 0, white = 0;
                lights.clear();
                for (const int c : all) {
                    const auto i = static_cast<std::size_t>(c);
                    mx += c % n_ / cells, my += c / n_ / cells;
                    within += in_room_.v[i] > 0.75f, sure += plain[i], green += kind_.v[i] == kLawn || kind_.v[i] == kLeaves;
                    red += kind_.v[i] == kRoof, white += light_.v[i] > 5.40f;
                    wide = (std::max)(wide, 2.0 * static_cast<double>(deep.v[i]));
                    lights.push_back(light_.v[i]);
                }
                within /= cells, sure /= cells, green /= cells, red /= cells, white /= cells;
                for (const int c : all) {
                    const double x = c % n_ - mx, y = c / n_ - my;
                    xx += x * x, yy += y * y, xy += x * y;
                }
                const double t = 0.5 * std::atan2(2 * xy, xx - yy);
                const V2d L{std::cos(t), std::sin(t)}, W{-L.y, L.x};
                double l0 = 1e9, l1 = -1e9, w0 = 1e9, w1 = -1e9;
                int edge = 0, tar = 0;
                for (const int c : all) {
                    const V2d q{static_cast<double>(c % n_), static_cast<double>(c / n_)};
                    l0 = (std::min)(l0, dot(q, L)), l1 = (std::max)(l1, dot(q, L)), w0 = (std::min)(w0, dot(q, W)), w1 = (std::max)(w1, dot(q, W));
                    for (int y = c / n_ - 3; y <= c / n_ + 3; ++y)
                        for (int x = c % n_ - 3; x <= c % n_ + 3; ++x) {
                            if (!is.in(x, y) || spot_(x, y) == k || ring(x, y) == k) continue;
                            ring(x, y) = k;
                            ++edge, tar += road(ring.id(x, y)) > 0.2f;
                        }
                }
                const double along = (l1 - l0 + 1) * kCell, across = (w1 - w0 + 1) * kCell, shut = edge ? static_cast<double>(tar) / edge : 0.0;
                const auto half = lights.begin() + static_cast<std::ptrdiff_t>(lights.size() / 2);
                std::nth_element(lights.begin(), half, lights.end());
                const float usual = *half;
                for (auto& v : lights) v = std::fabs(v - usual);
                std::nth_element(lights.begin(), half, lights.end());
                const double uneven = static_cast<double>(*half);
                const bool lawn = green >= 0.4;
                double s = unit((within - 0.8) / 0.15) * unit((sure - 0.25) / 0.25);
                s *= area > 40 && within > 0.95 ? unit((shut - 0.2) / 0.25) : unit((shut - 0.4) / 0.25);
                // a car, a bus, some of them side by side
                if ((area < 14 && across < 3.1 && along < 7.5 && !lawn) || (green < 0.3 && across < 3.4 && along < 14 && area / (along * across) > 0.72)) s *= 0.1;
                if (!lawn) s *= unit((0.2 - uneven) / 0.08) * (std::min)(1.0, area / 14);
                if (wide < 1.6) s *= 0.5;
                if (along > 18 && green < 0.3 && across > 6) s *= 0.5;
                if (red > 0.6) s *= 0.2; // (a red bike lane)
                if (white > 0.5 && area > 14 && area < 100) s *= 0.15; // (a lorry, a tent)
                if (area < 20 && usual < tones_[0].l - 0.3f) s *= 0.4; // (a shadow's edge)
                if (s < 0.05) continue;
                Blot b;
                b.k = k, b.green = green;
                b.c = lo_ + V2d{(mx + 0.5) * kCell, (my + 0.5) * kCell};
                b.rim = rim_of(x0, y0, k);
                // a piece of sidewalk or of a tree's crown at the road's edge has no lane on its other side
                s *= area >= 100 ? unit((lanes_round(b.rim, k, 2) - 0.35) / 0.2) : unit((lanes_round(b.rim, k, 3) - 0.55) / 0.2);
                b.sure = s;
                if (s >= 0.05 && b.rim.size() >= 3) out.push_back(std::move(b));
            }
        return out;
    }

    // how much of a spot's rim has `least` metres of road beyond it
    [[nodiscard]] double lanes_round(const std::vector<V2d>& rim, int k, double least) const {
        const std::size_t n = rim.size();
        int open = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const V2d r = right_of(norm(rim[(i + 1) % n] - rim[(i + n - 1) % n]));
            const auto road = [&](double d) { return road_at(rim[i] + r * d) > 0.3f || at(spot_, rim[i] + r * d, 0) == k; };
            double from = 0.25;
            while (from < 1.6 && !road(from)) from += 0.25;
            double to = from;
            while (to < 7.9 && road(to)) to += 0.25;
            open += to - from >= least - 1e-6;
        }
        return n ? static_cast<double>(open) / static_cast<double>(n) : 0.0;
    }

    // round a spot, anticlockwise, from its lowest cell (x0, y0)
    [[nodiscard]] std::vector<V2d> rim_of(int x0, int y0, int k) const {
        std::vector<V2d> v;
        const auto on = [&](int x, int y) { return spot_.in(x, y) && spot_(x, y) == k; };
        int x = x0, y = y0, d = 0; // d: 0 east, 1 north, 2 west, 3 south; the spot lies on the left
        constexpr int kDx[4] = {1, 0, -1, 0}, kDy[4] = {0, 1, 0, -1};
        constexpr int kL[4][2] = {{0, 0}, {-1, 0}, {-1, -1}, {0, -1}}, kR[4][2] = {{0, -1}, {0, 0}, {-1, 0}, {-1, -1}}; // the cells ahead, left and right
        for (int guard = 0; guard < 60000; ++guard) {
            v.push_back(lo_ + V2d{x * kCell, y * kCell});
            x += kDx[d], y += kDy[d];
            if (on(x + kL[d][0], y + kL[d][1])) {
                if (on(x + kR[d][0], y + kR[d][1])) d = (d + 3) % 4;
            } else d = (d + 1) % 4;
            if (x == x0 && y == y0 && d == 0) break;
        }
        const int n = static_cast<int>(v.size());
        if (n < 12) return v;
        std::vector<V2d> o;
        for (int i = 0; i < n; i += 3) {
            V2d s;
            for (int q = -3; q <= 3; ++q) s = s + v[static_cast<std::size_t>((i + q + n) % n)] * (1.0 / 7);
            o.push_back(s);
        }
        return o;
    }

    // ---- one street: width, median, zebra, stop line, arrows ----
    void read_leg(std::size_t i, CrossSeen::Arm& o) const {
        const Leg& a = legs_[i];
        const Zebra& z = zebras_[i];
        const Sides& e = sides_[i];
        const double W = a.h - a.l, w = e.h.u - e.l.u, by = dot(shift_, a.r), out = dot(shift_, a.d), mouth = dot(a.m, a.d);
        o.width = static_cast<float>(w), o.offset = static_cast<float>((e.l.u + e.h.u) / 2 - (a.l + a.h) / 2);
        o.width_sure = told_ && w > 2 ? static_cast<float>((std::min)(e.l.sure, e.h.sure)) : 0.f;
        if (told_) find_median(a, e, o);

        const double zk = z.sure(a);
        const double uc = (e.l.u + e.h.u) / 2;
        o.zebra = zk > 0.35;
        if (o.zebra) {
            o.zebra_at = static_cast<float>(mouth + z.at - out + z.slope * (uc + by));
            o.zebra_wide = static_cast<float>((std::clamp)(z.wide, 1.5, 6.0));
            o.zebra_turn = static_cast<float>(std::atan(z.slope) / kDeg);
            o.zebra_sure = static_cast<float>(zk);
        } else if (told_) { // none, and the road is there to see (a zebra shows in the shade too): how sure that is
            int all = 0;
            double clear = 0;
            for (double s = -8; s <= 5; s += 0.5)
                for (double u = e.l.u + 1; u < e.h.u - 0.9; u += 0.5) {
                    const V2d p = a.m + shift_ + a.d * s + a.r * u;
                    ++all, clear += at(kind_, p, static_cast<std::uint8_t>(kNoPhoto)) == kShade ? 0.7 : road_at(p) > 0.35f ? 1.0 : 0.0;
                }
            o.zebra_sure = all ? 0.9f * unit_f((clear / all - 0.4) / 0.35) * (1.f - unit_f(zk / 0.35)) : 0.f;
        }

        // where those who come in drive
        double u0 = e.l.u, u1 = e.h.u;
        if (a.in <= 0) return;
        if (a.out > 0) {
            const double part = static_cast<double>(a.in) / (a.in + a.out);
            if (a.side < 0) u1 = a.median ? (std::max)(u0 + 2, (std::min)(a.ml, u1)) : u0 + (u1 - u0) * part;
            else u0 = a.median ? (std::min)(u1 - 2, (std::max)(a.mh, u0)) : u1 - (u1 - u0) * part;
        }
        const V2d m = a.m + shift_;
        const double lean = o.zebra ? z.slope : 0.0;
        { // the stop line: a bright one across all of them, just past the zebra
            const double from = o.zebra ? z.at + z.wide / 2 - out + 0.3 : -10.0, to = o.zebra ? from + 5 : 8.0;
            double best = 0, at_s = 0;
            std::vector<double> us;
            for (double u = u0 + 0.6; u < u1 - 0.6; u += kCell) us.push_back(u);
            for (double s = from; us.size() >= 8 && s < to; s += kCell) {
                int hit = 0;
                for (const double u : us) {
                    const auto L = [&](double d) { return light_at(m + a.d * (s + d + lean * (u + by)) + a.r * u); };
                    const float v = (L(-0.12) + L(0.12)) / 2, side = (std::max)((L(-0.75) + L(-1.0)) / 2, (L(0.75) + L(1.0)) / 2);
                    hit += v > 0.f && side > 0.f && v - side > 0.10f;
                }
                if (const double f = static_cast<double>(hit) / static_cast<double>(us.size()); f > best) best = f, at_s = s;
            }
            const double wide = static_cast<double>(us.size()) * kCell;
            if ((o.zebra && best >= 0.62 && wide > 2) || (best >= 0.82 && wide > 3.5)) {
                o.stop_at = static_cast<float>(mouth + at_s + lean * ((u0 + u1) / 2 + by));
                o.stop_sure = static_cast<float>(unit((best - 0.45) / 0.35) * (std::min)(1.0, wide / 3.5));
            }
        }
        const std::size_t lanes = arms_[i].in_sli.empty() ? static_cast<std::size_t>(a.in) : arms_[i].in_sli.size();
        const double each = (u1 - u0) / static_cast<double>(lanes);
        if (!told_ || each < 1.8 || W < 2) return;
        const double from = o.zebra ? z.at + z.wide / 2 - out + 0.5 : -2.0;
        o.lanes.resize(lanes);
        for (std::size_t k = 0; k < lanes; ++k) {
            const double c = a.side < 0 ? u0 + (static_cast<double>(k) + 0.5) * each : u1 - (static_cast<double>(k) + 0.5) * each;
            find_arrows(m, a, c, (std::min)(0.9, each * 0.3), from, o.lanes[k]);
        }
        if (std::none_of(o.lanes.begin(), o.lanes.end(), [](const auto& l) { return l.sure > 0; })) o.lanes.clear();
    }

    void find_median(const Leg& a, const Sides& e, CrossSeen::Arm& o) const {
        if (!a.median && (a.in <= 0 || a.out <= 0)) return;
        struct Row {
            bool is = false, leaves = false;
            double part = 0;
        };
        std::vector<Row> v;
        const V2d m = a.m + shift_;
        const double u0 = e.l.u + 1.8;
        std::vector<float> l;
        int road = 0, all_road = 0;
        for (double u = u0; u < e.h.u - 1.79; u += kCell) {
            int all = 0, seen = 0, other = 0, lawn = 0, green = 0;
            l.clear();
            for (double s = 1; s < 14; s += 0.5) {
                const V2d p = m + a.d * s + a.r * u;
                const auto k = at(kind_, p, static_cast<std::uint8_t>(kNoPhoto));
                const bool told = k != kShade && k != kLeaves && k != kNoPhoto;
                ++all, seen += told, other += told && at(like_, p, 0.f) < -0.1f, lawn += k == kLawn, green += k == kLawn || k == kLeaves;
                l.push_back(at(light_, p, 0.f));
                if (a.median && u > a.ml && u < a.mh) ++all_road, road += road_at(p) > 0.2f && k != kShade;
            }
            const auto half = l.begin() + static_cast<std::ptrdiff_t>(l.size() / 2);
            std::nth_element(l.begin(), half, l.end());
            const float usual = *half;
            for (auto& x : l) x = std::fabs(x - usual);
            std::nth_element(l.begin(), half, l.end());
            Row r;
            r.part = seen ? static_cast<double>(other) / seen : 0.0;
            r.is = r.part > 0.75 && seen > 0.35 * all && (*half < 0.2f || lawn * 2 > all);
            if (!r.is && green > 0.85 * all) r.is = r.leaves = true, r.part = 0.85; // (a hedge)
            v.push_back(r);
        }
        double best = 0, sure = 0;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!v[i].is) continue;
            std::size_t j = i;
            double part = 0;
            int leaves = 0;
            for (; j < v.size() && v[j].is; ++j) part += v[j].part, leaves += v[j].leaves;
            const double c = static_cast<double>(j - i), w = c * kCell;
            // (leaves that reach in from the street's side are its trees)
            if (w > best && !(leaves * 2 > static_cast<int>(j - i) && (i == 0 || j == v.size() || w > 8))) best = w, sure = unit((part / c - 0.6) / 0.35) * (std::min)(1.0, w / 1.5) * (a.median ? 1.0 : 0.7);
            i = j;
        }
        if (best >= 0.9) o.median = static_cast<float>(best), o.median_sure = static_cast<float>(sure);
        else if (a.median && all_road > 0 && road > 0.7 * all_road) o.median_sure = 0.6f; // (the map has one: there is road)
    }

    void find_arrows(V2d m, const Leg& a, double c, double by, double from, CrossSeen::Lane& o) const {
        const auto& shapes = arrow_shapes();
        const int nb = static_cast<int>(by / kCell);
        constexpr int kLong = 104; // 26 m of the lane, `wide` columns
        const int wide = 10 + 2 * nb;
        std::vector<float> I(static_cast<std::size_t>(kLong * wide));
        int open = 0;
        for (int y = 0; y < kLong; y += 2) open += road_at(m + a.d * (from + (y + 0.5) * kCell) + a.r * c) > 0.2f;
        if (open * 5 < kLong) return; // (leaves, shade or cars over most of it)
        // rows out from the crossing; columns to the right of who drives in
        const float top = tones_[0].l + 0.9f;
        for (int y = 0; y < kLong; ++y)
            for (int x = 0; x < wide; ++x) {
                const V2d p = m + a.d * (from + (y + 0.5) * kCell) + a.r * (c - (x + 0.5 - wide / 2.0) * kCell);
                const int px = cx(p.x), py = cy(p.y);
                I[static_cast<std::size_t>(y * wide + x)] = light_.in(px, py) && !gone_(px, py) ? (std::min)(top, light_(px, py)) : tones_[0].l;
            }
        struct Hit {
            float v;
            int y;
            std::uint8_t turns;
        };
        std::vector<Hit> hits;
        for (const auto& s : shapes) {
            const auto count = static_cast<float>(s.w * s.h);
            for (int y = 0; y + s.h <= kLong; ++y)
                for (int x = 0; x + s.w <= wide; ++x) {
                    float sum = 0, sq = 0, t = 0;
                    const float* w = s.v.data();
                    for (int j = 0; j < s.h; ++j) {
                        const float* r = &I[static_cast<std::size_t>((y + j) * wide + x)];
                        for (int i = 0; i < s.w; ++i, ++w) sum += r[i], sq += r[i] * r[i], t += r[i] * *w;
                    }
                    const float var = sq - sum * sum / count;
                    if (var < count * 0.0004f) continue;
                    const float g = t / std::sqrt(var);
                    if (g > 0.58f) hits.push_back({g, y + s.h / 2, s.turns});
                }
        }
        std::sort(hits.begin(), hits.end(), [](const Hit& p, const Hit& q) { return p.v != q.v ? p.v > q.v : p.y < q.y; });
        std::vector<Hit> kept;
        for (const auto& h : hits) {
            if (std::any_of(kept.begin(), kept.end(), [&](const Hit& k) { return std::abs(k.y - h.y) < 16; })) continue;
            // on open road, not on a car or among leaves; painted, neither faint nor glaring
            const double s = from + (h.y + 0.5) * kCell;
            int all = 0, road = 0;
            float hi = -1e9f;
            for (double x = -1; x <= 1.01; x += 0.5)
                for (double y = -2; y <= 2.01; y += 0.5) {
                    const V2d p = m + a.d * (s + y) + a.r * (c + x);
                    ++all, road += road_at(p) > 0.2f;
                    hi = (std::max)(hi, at(light_, p, 0.f));
                }
            if (road * 4 < all * 3 || hi - tones_[0].l < 0.08f) continue;
            kept.push_back(h);
            if (kept.size() >= 4) break;
        }
        if (kept.empty()) return;
        const auto t = kept[0].turns;
        double sure = unit((static_cast<double>(kept[0].v) - 0.55) / 0.25);
        for (std::size_t k = 1; k < kept.size(); ++k) sure += kept[k].turns == t ? 0.2 : -0.15; // (the same one again further back)
        o.ahead = (t & kAhead) != 0, o.left = (t & kLeft) != 0, o.right = (t & kRight) != 0;
        o.sure = static_cast<float>(unit(sure));
    }

    // ---- the ground, cell by cell ----
    void lay_ground(const std::vector<Blot>& blots, CrossSeen& out) const {
        out.n = n_, out.cell = kCell, out.lo = lo_ - shift_;
        const auto count = kind_.v.size();
        out.ground.assign(count, Ground::unknown);
        out.ground_sure.assign(count, 0.f);
        if (!told_) return;
        std::vector<char> stands(blots.empty() ? 1 : static_cast<std::size_t>(*std::max_element(spot_.v.begin(), spot_.v.end())) + 1, 0);
        for (const auto& b : blots)
            if (b.sure >= 0.25) stands[static_cast<std::size_t>(b.k)] = 1;
        const auto wet = water();
        double all = 0, told = 0;
        for (std::size_t i = 0; i < count; ++i) {
            auto& g = out.ground[i];
            auto& s = out.ground_sure[i];
            const auto k = kind_.v[i];
            const float e = road_.v[i], a = red_.v[i] - tones_[0].a, in = in_room_.v[i], off = off_room_.v[i];
            const auto set = [&](Ground what, double sure) { g = what, s = unit_f(sure); };
            if (k == kNoPhoto) continue;
            if (k == kShade) {
                if (wet.v[i]) set(Ground::water, 0.8);
                else if (e > 0.25f && room_.v[i]) set(Ground::asphalt, e > 0.9f ? 0.7 : 0.25);
                else set(Ground::shadow, 0.6);
            } else if (k == kLawn) {
                set(Ground::green, 0.85);
            } else if (e > 0.25f) { // (a sidewalk as grey as the road looks just so: past the kerb it proves little, beside a street less than on it)
                const int x = static_cast<int>(i % static_cast<std::size_t>(n_)), y = static_cast<int>(i / static_cast<std::size_t>(n_));
                set(Ground::asphalt, (off > 0.5f ? 0.4 : beside_street(middle(x, y)) ? 0.6 : 1.0) * static_cast<double>(e));
            } else if (k == kPaving || k == kRoof || k == kRoad) {
                const double no = static_cast<double>(-e);
                const bool stand = !blots.empty() && stands[static_cast<std::size_t>(spot_.v[i])];
                if (in > 1.f && !stand) set(Ground::asphalt, 0.3); // (a car, most likely)
                else if (off < 4.5f && (k != kRoof || a < 0.3f)) set(Ground::sidewalk, (std::clamp)(no, 0.2, 1.0) * (off < 0.01f ? (stand ? 0.8 : 0.6) : (std::clamp)(1.15 - static_cast<double>(off) / 6, 0.3, 0.9)));
                else set(Ground::roof, (std::clamp)(no, 0.3, 1.0));
            }
            if (off < 3.f) all += 1, told += g != Ground::unknown && g != Ground::shadow && s > 0.2f;
        }
        out.sure = all > 0 ? static_cast<float>(told / all) : 0.f;
    }

    // off every street as the map has it, but just by one
    [[nodiscard]] bool beside_street(V2d p) const {
        double least = 1e9;
        for (const auto& a : legs_) {
            const V2d q = p - a.m - shift_;
            if (const double u = dot(q, a.r); dot(q, a.d) > -12) least = (std::min)(least, (std::max)({0.0, a.l - u, u - a.h}));
        }
        return least > 0.3 && least < 4;
    }

    // still water is far more even than any shade: 6 m of it without a wrinkle
    [[nodiscard]] Cells<char> water() const {
        Cells<float> dim(n_);
        for (std::size_t i = 0; i < dim.v.size(); ++i) dim.v[i] = kind_.v[i] == kShade ? 1.f : 0.f;
        const auto full = mean_round(dim, 12), even = mean_round(rough_, 12), here = mean_round(rough_, 2);
        Cells<char> core(n_, 0), keep(n_, 0), o(n_, 0);
        for (std::size_t i = 0; i < core.v.size(); ++i) core.v[i] = full.v[i] > 0.985f && even.v[i] < 0.03f;
        std::vector<int> all;
        bool some = false;
        for (std::size_t i = 0; i < core.v.size(); ++i) {
            if (core.v[i] != 1) continue;
            all.assign(1, static_cast<int>(i));
            core.v[i] = 2;
            for (std::size_t q = 0; q < all.size(); ++q)
                for (int y = all[q] / n_ - 1; y <= all[q] / n_ + 1; ++y)
                    for (int x = all[q] % n_ - 1; x <= all[q] % n_ + 1; ++x)
                        if (core.in(x, y) && core(x, y) == 1) core(x, y) = 2, all.push_back(y * n_ + x);
            if (static_cast<double>(all.size()) * kCell * kCell < 40) continue;
            some = true;
            for (const int q : all) keep.v[static_cast<std::size_t>(q)] = 1;
        }
        if (!some) return o;
        const auto from = metres_to(keep, 1);
        for (std::size_t i = 0; i < o.v.size(); ++i) o.v[i] = from.v[i] < 4.f && kind_.v[i] == kShade && here.v[i] < 0.06f;
        return o;
    }

    // ---- what the map knows: it bears out what is seen, and says what trees and shade hide ----
    // which street a place of the map lies on, and where on it
    [[nodiscard]] int leg_at(V2d p, double& s, double& u, double wider = 1.0) const {
        int best = -1;
        double least = 1e9;
        for (std::size_t i = 0; i < legs_.size(); ++i) {
            const auto& a = legs_[i];
            const double ss = dot(p - a.m, a.d), uu = dot(p - a.m, a.r);
            if (uu < a.l - wider || uu > a.h + wider || ss > 20 || dot(p, a.d) < 0.3 * dot(a.m, a.d)) continue;
            if (const double d = std::fabs(ss) + std::fabs(uu - (a.l + a.h) / 2); d < least) least = d, best = static_cast<int>(i), s = ss, u = uu;
        }
        return best;
    }
    // how much of the road round there the photo shows (map's own places)
    [[nodiscard]] double shown(const Leg& a, double s) const {
        int all = 0, clear = 0;
        for (double y = -2; y <= 2; y += 0.5)
            for (double u = a.l + 1; u < a.h - 0.9; u += 0.5) {
                const V2d p = a.m + shift_ + a.d * (s + y) + a.r * u;
                ++all, clear += road_at(p) > 0.35f && at(kind_, p, static_cast<std::uint8_t>(kNoPhoto)) != kShade;
            }
        return all ? static_cast<double>(clear) / all : 0.0;
    }

    void use_hints(CrossSeen& out) const {
        for (const auto& h : hints_) {
            if (h.at.empty()) continue;
            double s = 0, u = 0;
            switch (h.kind) {
            case CrossHint::zebra: {
                const bool plain = says(h.tag, "crossing=unmarked") || says(h.tag, "crossing:markings=no") || says(h.tag, "crossing=informal") || says(h.tag, "crossing=no");
                int i = -1;
                double turn = 0;
                if (h.at.size() == 1) i = leg_at(h.at[0], s, u);
                for (std::size_t k = 1; k < h.at.size() && i < 0; ++k) { // a way across: where it meets a street's middle line
                    const V2d p = h.at[k - 1], d = h.at[k] - p;
                    for (std::size_t q = 0; q < legs_.size() && i < 0; ++q) {
                        const auto& a = legs_[q];
                        const double c = (a.l + a.h) / 2, u0 = dot(p - a.m, a.r) - c, u1 = u0 + dot(d, a.r);
                        if (u0 * u1 > 0 || std::fabs(u1 - u0) < 0.5) continue;
                        const V2d x = p + d * (u0 / (u0 - u1));
                        double ss = 0, uu = 0;
                        if (leg_at(x, ss, uu) != static_cast<int>(q)) continue;
                        const double t = dot(d, a.d) / dot(d, a.r);
                        if (std::fabs(t) > 1) continue;
                        i = static_cast<int>(q), s = ss, u = c, turn = std::atan(t) / kDeg;
                    }
                }
                if (i < 0) break;
                const auto& a = legs_[static_cast<std::size_t>(i)];
                auto& o = out.arms[static_cast<std::size_t>(i)];
                const double at_s = dot(a.m, a.d) + s;
                if (o.zebra) {
                    if (std::fabs(static_cast<double>(o.zebra_at) - at_s) < 6) o.zebra_sure = (std::clamp)(o.zebra_sure + (plain ? -0.15f : 0.25f), 0.f, 1.f);
                    break;
                }
                const double seen = shown(a, s);
                if (plain) {
                    o.zebra_sure = (std::max)(o.zebra_sure, 0.8f);
                } else if (seen < 0.6) { // hidden: the map's word
                    o.zebra = true;
                    o.zebra_at = static_cast<float>(at_s), o.zebra_turn = static_cast<float>(turn), o.zebra_wide = 3.f;
                    o.zebra_sure = static_cast<float>(0.65 - 0.25 * seen);
                } else {
                    o.zebra_sure = (std::min)(o.zebra_sure, 0.5f); // (worn off, or painted since)
                }
                break;
            }
            case CrossHint::stop:
            case CrossHint::give_way: {
                const int i = leg_at(h.at[0], s, u);
                if (i < 0) break;
                const auto& a = legs_[static_cast<std::size_t>(i)];
                auto& o = out.arms[static_cast<std::size_t>(i)];
                const double at_s = dot(a.m, a.d) + s;
                if (a.in <= 0) break;
                if (o.stop_sure > 0.f) {
                    if (std::fabs(static_cast<double>(o.stop_at) - at_s) < 6) o.stop_sure = (std::min)(1.f, o.stop_sure + 0.2f);
                } else if (h.kind == CrossHint::stop && shown(a, s) < 0.6 && s > -6 && s < 6) {
                    o.stop_at = static_cast<float>(at_s), o.stop_sure = 0.5f;
                }
                break;
            }
            case CrossHint::signals: {
                const V2d p = h.at[0];
                // on a street, or the crossing's own node: it says that there are some, not where their poles stand
                const bool on = std::any_of(legs_.begin(), legs_.end(), [&](const Leg& a) {
                    const double x = dot(p - a.m, a.r);
                    return dot(p - a.m, a.d) > -4 && x > a.l - 0.3 && x < a.h + 0.3;
                });
                if (on || at(room_, p + shift_, static_cast<char>(0)) != 0) break;
                if (std::none_of(out.lights.begin(), out.lights.end(), [&](V2d q) { return len(q - p) < 2.5; })) out.lights.push_back(p);
                break;
            }
            case CrossHint::island: {
                V2d c;
                for (const V2d q : h.at) c = c + q * (1.0 / static_cast<double>(h.at.size()));
                CrossSeen::Island* best = nullptr;
                double least = 5;
                for (auto& q : out.islands) {
                    if (inside(q.rim, c)) best = &q, least = 0;
                    for (const V2d v : q.rim)
                        if (const double d = len(v - c); d < least) least = d, best = &q;
                }
                if (best) {
                    best->sure = (std::max)(best->sure, 0.75f);
                    break;
                }
                if (h.at.size() < 4 || len(h.at.front() - h.at.back()) > 0.5) break;
                CrossSeen::Island q; // its outline as mapped
                q.rim.assign(h.at.begin(), h.at.end() - 1);
                double road = 0, count = 0;
                std::vector<V2d> on;
                for (const V2d v : q.rim) on.push_back(v + shift_);
                each_in(on, [&](int x, int y) { count += 1, road += static_cast<double>(road_(x, y)); });
                if (count < 16) break;
                q.raised = road < 0.5 * count; // (as grey as the road: painted)
                q.sure = q.raised ? 0.6f : 0.45f;
                double turn = 0;
                for (std::size_t k = 0; k < q.rim.size(); ++k) turn += cross(q.rim[k], q.rim[(k + 1) % q.rim.size()]);
                if (turn < 0) std::reverse(q.rim.begin(), q.rim.end());
                out.islands.push_back(std::move(q));
                break;
            }
            case CrossHint::kerb_line:
                if (h.at.size() < 2) break;
                for (auto& c : out.corners) { // a corner the photo hides, with a mapped kerb just by it
                    if (c.sure >= 0.45f || c.kerb.size() < 5) continue;
                    auto k = c.kerb;
                    std::size_t by = 0;
                    for (auto& p : k) {
                        double d = 2.5;
                        const V2d from = p;
                        for (std::size_t q = 1; q < h.at.size(); ++q) {
                            double t = 0;
                            const double x = seg_dist(from, h.at[q - 1], h.at[q], &t);
                            if (x < d) d = x, p = h.at[q - 1] + (h.at[q] - h.at[q - 1]) * t;
                        }
                        by += d < 2.5;
                    }
                    if (by * 10 < k.size() * 7) continue;
                    c.kerb = std::move(k);
                    c.sure = 0.6f;
                }
                break;
            case CrossHint::bump:
            case CrossHint::footway: break; // (nothing of a crossing's own shape)
            }
        }
    }

    const std::vector<editor::JunctionArmInfo>& arms_;
    const std::vector<CrossHint>& hints_;
    std::vector<Leg> legs_;
    V2d mid_; // of their mouths
    int n_ = 0;
    V2d lo_;
    Cells<float> light_, red_, blue_, rough_, soft_, like_, road_, in_room_, off_room_;
    Cells<char> gone_, painted_, room_;
    Cells<std::uint8_t> kind_;
    Cells<int> spot_;
    std::vector<Tone> tones_; // the road's, in the light
    Tone shade_;
    bool has_shade_ = false, told_ = false;
    std::vector<Zebra> zebras_;
    std::vector<Sides> sides_;
    V2d shift_;
};

} // namespace

CrossSeen read_crossing(const std::vector<editor::JunctionArmInfo>& arms, const SeenAt& photo, const std::vector<CrossHint>& hints, double half_side) {
    CrossSeen out;
    if (arms.empty() || !photo) return out;
    Reader(arms, photo, hints, half_side).run(out);
    return out;
}

} // namespace omsi::routegen
