#include "routegen/smooth.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::routegen {
namespace {

constexpr double kStraight = 20000; // a radius nobody can tell from a straight line

V2d turned(V2d v, double a) { // anticlockwise
    const double c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}
double turn_of(V2d a, V2d b) { return std::atan2(cross(a, b), dot(a, b)); }

V2d end_of(const Arc& a, double s, V2d* dir = nullptr) {
    if (a.r == 0) {
        if (dir) *dir = a.d;
        return a.p + a.d * s;
    }
    const V2d o = a.p + right_of(a.d) * a.r;
    if (dir) *dir = turned(a.d, -s / a.r);
    return o + turned(a.p - o, -s / a.r);
}

// the arc that leaves p along d and passes through q
Arc arc_to(V2d p, V2d d, V2d q) {
    const V2d u = q - p;
    const double h = turn_of(d, u), l = len(u);
    if (l < 1e-9) return {p, d, 0, 0};
    const double r = std::fabs(h) > 1e-9 ? l / (2 * std::sin(h)) : 0; // (+ left)
    if (r == 0 || std::fabs(r) > kStraight) return {p, norm(u), l, 0};
    return {p, d, std::fabs(2 * h * r), -r};
}

} // namespace

bool biarc(V2d p, V2d t, V2d q, V2d w, Arc& a, Arc& b) {
    // with the same reach d along both: the two points it leads to lie 2 d apart
    const V2d v = q - p, s = t + w;
    const double vv = dot(v, v), k = 2 * (1 - dot(t, w)), vs = dot(v, s);
    if (k < 1e-9 && vs < 1e-6) return false;
    const double d = k < 1e-9 ? vv / (2 * vs) : (-vs + std::sqrt(vs * vs + k * vv)) / k;
    if (!(d > 0)) return false;
    const V2d m = (p + t * d + q - w * d) * 0.5;
    a = arc_to(p, t, m);
    V2d dm = t;
    (void)end_of(a, a.len, &dm);
    b = arc_to(m, dm, q);
    return true;
}

namespace {

void sample(const Arc& a, std::vector<V2d>& out) {
    int n = 1;
    if (a.r != 0) n = (std::max)(1, static_cast<int>(std::ceil(a.len / std::clamp(std::sqrt(8 * std::fabs(a.r) * 0.02), 0.6, 15.0))));
    for (int i = 1; i <= n; ++i) out.push_back(end_of(a, a.len * i / n));
}

double off(const Arc& a, V2d q) { // how far q is from the arc's line
    if (a.r == 0) return seg_dist(q, a.p, a.p + a.d * a.len);
    const V2d o = a.p + right_of(a.d) * a.r;
    double t = turn_of(a.p - o, q - o); // (+ left)
    if (a.r > 0) t = -t;
    const double all = a.len / std::fabs(a.r);
    if (t < -0.5 * (2 * 3.14159265358979 - all)) t += 2 * 3.14159265358979;
    if (t < 0) return len(q - a.p);
    if (t > all) return len(q - end_of(a, a.len));
    return std::fabs(len(q - o) - std::fabs(a.r));
}

void thin(const std::vector<V2d>& p, std::size_t a, std::size_t b, double tol, std::vector<V2d>& out) {
    // Douglas-Peucker with an explicit stack, same points in the same order
    // as the recursive form: on a zigzag/tangle the recursion depth was the
    // point count (a dense shape could overflow the stack).
    std::vector<std::pair<std::size_t, std::size_t>> stack{{a, b}};
    while (!stack.empty()) {
        const auto [lo, hi] = stack.back();
        stack.pop_back();
        double best = tol;
        std::size_t k = 0;
        for (std::size_t i = lo + 1; i < hi; ++i)
            if (const double d = seg_dist(p[i], p[lo], p[hi]); d > best) best = d, k = i;
        if (!k) {
            out.push_back(p[hi]);
            continue;
        }
        // Right half first on the stack, so the left half is emitted first.
        // A leaf on the left emits p[k] at once, exactly as recursion did.
        stack.push_back({k, hi});
        stack.push_back({lo, k});
    }
}

} // namespace

std::vector<V2d> smooth_line(const std::vector<V2d>& in, const V2d* before, const V2d* after) {
    if (in.size() < 2) return in;
    std::vector<V2d> v{in.front()};
    thin(in, 0, in.size() - 1, 0.2, v);
    for (std::size_t i = 1; i + 1 < v.size();) // (points on top of each other)
        if (len(v[i] - v[i - 1]) < 1.0 || len(v[i] - v[i + 1]) < 1.0) v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
        else ++i;
    const std::size_t n = v.size();
    if (n < 3 && !before && !after) return in;
    // how far a side may bow out from its straight line: a side much longer than the next one is a straight stretch
    const auto most = [](double l, double other) { return 4 * (std::min)(0.9, 0.9 * other / l) * (std::min)(1.0, 60 / l) / l; };
    struct Knot {
        bool curve = false;
        double from_a = 0, from_b = 0; // the turn there, shared between the side before and the one after
        double phi = 0;
    };
    std::vector<Knot> k(n);
    const auto knot = [&](V2d a, V2d m, V2d b) {
        Knot o;
        const double la = len(m - a), lb = len(b - m);
        o.phi = turn_of(m - a, b - m);
        const double s = o.phi < 0 ? -1 : 1, f = std::fabs(o.phi), ma = most(la, lb), mb = most(lb, la);
        if (f > 0.75) return o;
        double x = (std::min)(f * la / (la + lb), ma), y = f - x;
        if (y > mb) y = mb, x = f - y;
        if (x > ma + 1e-9) return o;
        o.curve = true;
        o.from_a = s * x, o.from_b = s * y;
        return o;
    };
    for (std::size_t i = 1; i + 1 < n; ++i) k[i] = knot(v[i - 1], v[i], v[i + 1]);
    if (before) k[0] = knot(*before, v[0], v[1]);
    if (after) k[n - 1] = knot(v[n - 2], v[n - 1], *after);
    struct At {
        V2d p, in, out;
        bool arc = false; // from here to the next one: a corner's round
    };
    std::vector<At> at;
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0 && i + 1 < n && !k[i].curve) { // a corner
            const V2d a = norm(v[i] - v[i - 1]), b = norm(v[i + 1] - v[i]);
            const double h = std::fabs(k[i].phi) * 0.5;
            if (h < 1e-4 || h > 1.45) {
                at.push_back({v[i], a, b});
                continue;
            }
            const double room = (std::min)(len(v[i] - v[i - 1]), len(v[i + 1] - v[i])) * 0.48;
            const double r = (std::min)(room / std::tan(h), 1.2 / (1.0 / std::cos(h) - 1.0)), t = r * std::tan(h);
            at.push_back({v[i] - a * t, a, a, true});
            at.push_back({v[i] + b * t, b, b});
            continue;
        }
        V2d d;
        if (k[i].curve) d = i > 0 ? turned(norm(v[i] - v[i - 1]), k[i].from_a) : turned(norm(v[1] - v[0]), -k[0].from_b);
        else if (i == 0) d = turned(norm(v[1] - v[0]), k[1].curve ? -k[1].from_a : 0); // (one arc to the next point)
        else d = turned(norm(v[i] - v[i - 1]), k[i - 1].curve ? k[i - 1].from_b : 0);
        at.push_back({v[i], d, d});
    }
    std::vector<V2d> out{v.front()};
    for (std::size_t i = 1; i < at.size(); ++i) {
        const At &a = at[i - 1], &b = at[i];
        if (len(b.p - a.p) < 1e-3) continue;
        if (a.arc) {
            sample(arc_to(a.p, a.out, b.p), out);
            continue;
        }
        Arc x, y;
        const double l = len(b.p - a.p);
        if (!biarc(a.p, a.out, b.p, b.in, x, y) || x.len + y.len > 1.3 * l) {
            out.push_back(b.p);
            continue;
        }
        sample(x, out);
        sample(y, out);
    }
    out.front() = in.front(), out.back() = in.back();
    // (nothing gained by the points along a straight stretch)
    std::vector<V2d> t{out.front()};
    thin(out, 0, out.size() - 1, 0.004, t);
    return t;
}

bool open_bends(std::vector<V2d>& p, double r, double most) {
    double all = 0;
    for (std::size_t i = 1; i < p.size(); ++i) all += len(p[i] - p[i - 1]);
    const auto n = static_cast<std::size_t>(std::ceil(all));
    if (n < 6 || n > 20000) return false;
    std::vector<V2d> was; // a point every metre
    {
        std::size_t k = 1;
        double at = 0;
        for (std::size_t i = 0; i <= n; ++i) {
            const double s = all * static_cast<double>(i) / static_cast<double>(n);
            while (k + 1 < p.size() && at + len(p[k] - p[k - 1]) < s) at += len(p[k] - p[k - 1]), ++k;
            const double l = len(p[k] - p[k - 1]);
            was.push_back(l > 1e-9 ? p[k - 1] + (p[k] - p[k - 1]) * (std::min)(1.0, (s - at) / l) : p[k]);
        }
    }
    std::vector<V2d> v = was;
    // how much it bends at a point (1 / radius), over two metres to each side
    const auto bend = [&](std::size_t i) {
        const V2d a = v[i] - v[i - 2], b = v[i + 2] - v[i];
        return std::fabs(turn_of(a, b)) / (0.5 * (len(a) + len(b)) + 1e-9);
    };
    const auto worst = [&] {
        double k = 0;
        for (std::size_t i = 2; i + 2 <= n; ++i) k = (std::max)(k, bend(i));
        return k;
    };
    const double k0 = worst();
    if (k0 <= 1 / r) return false;
    std::vector<char> on(n + 1);
    std::vector<V2d> to;
    for (int turn = 0; turn < 400; ++turn) {
        std::fill(on.begin(), on.end(), char{0});
        bool any = false;
        for (std::size_t i = 2; i + 2 <= n; ++i)
            if (bend(i) > 1 / (r * 1.05)) {
                any = true;
                for (std::size_t j = i > 3 ? i - 3 : 1; j <= i + 3 && j < n; ++j) on[j] = 1;
            }
        if (!any) break;
        to = v;
        for (std::size_t i = 1; i < n; ++i) {
            if (!on[i]) continue;
            const V2d d = v[i] + ((v[i - 1] + v[i + 1]) * 0.5 - v[i]) * 0.5 - was[i];
            const double l = len(d);
            to[i] = was[i] + (l > most ? d * (most / l) : d);
        }
        v.swap(to);
    }
    if (worst() > k0 * 0.85) return false; // (no room for more: as it is drawn)
    v.front() = p.front(), v.back() = p.back();
    p.assign(1, v.front());
    thin(v, 0, n, 0.02, p);
    return true;
}

bool round_out(std::vector<V2d>& p, double r, double most) {
    double all = 0;
    for (std::size_t i = 1; i < p.size(); ++i) all += len(p[i] - p[i - 1]);
    const auto n = static_cast<std::size_t>(std::ceil(all));
    if (n < 12 || n > 20000 || r < 5) return false;
    std::vector<V2d> was; // a point every metre
    {
        std::size_t k = 1;
        double at = 0;
        for (std::size_t i = 0; i <= n; ++i) {
            const double s = all * static_cast<double>(i) / static_cast<double>(n);
            while (k + 1 < p.size() && at + len(p[k] - p[k - 1]) < s) at += len(p[k] - p[k - 1]), ++k;
            const double l = len(p[k] - p[k - 1]);
            was.push_back(l > 1e-9 ? p[k - 1] + (p[k] - p[k - 1]) * (std::min)(1.0, (s - at) / l) : p[k]);
        }
    }
    std::vector<V2d> v = was, c(n + 1);
    const auto worst = [&] {
        double k = 0;
        for (std::size_t i = 2; i + 2 <= n; ++i) {
            const V2d a = v[i] - v[i - 2], b = v[i + 2] - v[i];
            k = (std::max)(k, std::fabs(turn_of(a, b)) / (0.5 * (len(a) + len(b)) + 1e-9));
        }
        return k;
    };
    const double k0 = worst();
    if (k0 <= 1 / r) return false;
    for (int turn = 0; turn < 1500; ++turn) {
        bool any = false;
        for (const std::size_t k : {std::size_t{2}, std::size_t{4}, std::size_t{1}}) {
            // a point stands no further off the line between those k before and after it than on a circle of r: it goes one
            // way, they the other
            const double kd = static_cast<double>(k), sag = r - std::sqrt(r * r - kd * kd);
            std::fill(c.begin(), c.end(), V2d{});
            for (std::size_t i = k; i + k <= n; ++i) {
                const V2d d = v[i] - (v[i - k] + v[i + k]) * 0.5;
                const double l = len(d);
                if (l <= sag) continue;
                any = any || l > sag * 1.03;
                const V2d f = d * ((1 - sag / l) * 0.3);
                c[i] = c[i] - f, c[i - k] = c[i - k] + f * 0.5, c[i + k] = c[i + k] + f * 0.5;
            }
            for (std::size_t i = 0; i <= n; ++i) v[i] = v[i] + c[i];
        }
        if (!any) break;
        double mean = 0; // (and they stay evenly apart)
        for (std::size_t i = 1; i <= n; ++i) mean += len(v[i] - v[i - 1]);
        mean /= static_cast<double>(n);
        std::fill(c.begin(), c.end(), V2d{});
        for (std::size_t i = 1; i <= n; ++i) {
            const V2d g = v[i] - v[i - 1];
            const V2d u = g * ((1 - mean / (len(g) + 1e-9)) * 0.25);
            c[i - 1] = c[i - 1] + u, c[i] = c[i] - u;
        }
        for (std::size_t i = 0; i <= n; ++i) {
            const V2d d = v[i] + c[i] - was[i];
            const double l = len(d);
            v[i] = was[i] + (l > most ? d * (most / l) : d);
        }
        v.front() = was.front(), v.back() = was.back();
    }
    if (worst() > k0 * 0.9) return false;
    v.front() = p.front(), v.back() = p.back();
    p.assign(1, v.front());
    thin(v, 0, n, 0.02, p);
    return true;
}

bool round_joint(std::vector<V2d>& p, std::vector<V2d>& q) {
    if (p.size() < 2 || q.size() < 2) return false;
    const auto starts = [](const std::vector<V2d>& v) { // the direction it begins in, as fit_arcs takes it
        const V2d a = v[1] - v[0];
        const double la = len(a);
        if (v.size() == 2 || la >= 16) return norm(a);
        const V2d b = v[2] - v[1];
        return turned(norm(a), -turn_of(a, b) * len(b) / (la + len(b)));
    };
    const auto whole = [](const std::vector<V2d>& v) {
        double s = 0;
        for (std::size_t i = 1; i < v.size(); ++i) s += len(v[i] - v[i - 1]);
        return s;
    };
    const std::vector<V2d> back(p.rbegin(), p.rend()); // (both looked at from where they meet)
    const double f = std::fabs(turn_of(starts(back) * -1.0, starts(q)));
    if (!(f > 0.02) || f > 1.9) return false;
    const double h = f * 0.5, out = 1.0 / std::cos(h) - 1.0;
    // (a street that turns a corner there: as round as a car needs it, the corner cut a little more for that)
    const double r = (std::max)(1.2 / out, 6.0), let = (std::max)(1.3, r * out * 1.05);
    double t = (std::min)({r * std::tan(h), 25.0, 0.45 * whole(back), 0.45 * whole(q)});
    // the place t metres along v, its direction there, and how many of its points come before
    const auto at = [](const std::vector<V2d>& v, double left, V2d& pt, V2d& d) {
        for (std::size_t i = 1; i < v.size(); ++i) {
            const double l = len(v[i] - v[i - 1]);
            if (l > 1e-9 && (left <= l || i + 1 == v.size())) {
                d = norm(v[i] - v[i - 1]);
                pt = v[i - 1] + d * (std::min)(left, l);
                return i;
            }
            left -= l;
        }
        return v.size();
    };
    for (int tries = 0; tries < 6 && t > 0.5; ++tries, t *= 0.6) {
        V2d a, da, b, db;
        const std::size_t i = at(back, t, a, da), j = at(q, t, b, db);
        if (i >= back.size() || j >= q.size()) return false;
        Arc x, y;
        if (!biarc(a, da * -1.0, b, db, x, y) || x.len + y.len > 1.5 * len(b - a)) continue;
        bool near_it = true; // (a street that bends by itself there keeps its shape)
        for (std::size_t k = 0; k < i; ++k) near_it &= (std::min)(off(x, back[k]), off(y, back[k])) < let;
        for (std::size_t k = 0; k < j; ++k) near_it &= (std::min)(off(x, q[k]), off(y, q[k])) < let;
        if (!near_it) continue;
        std::vector<V2d> np, nq;
        for (std::size_t k = back.size(); k-- > i;)
            if (len(back[k] - a) > 0.02) np.push_back(back[k]);
        np.push_back(a);
        sample(x, np);
        nq.push_back(np.back());
        sample(y, nq);
        for (std::size_t k = j; k < q.size(); ++k)
            if (len(q[k] - b) > 0.02) nq.push_back(q[k]);
        p = std::move(np), q = std::move(nq);
        return true;
    }
    return false;
}

// Two arcs made to reach a point in a direction a little wrong share a bend badly: 7.7 m and then 65 in the middle of one of
// 14, and a bus stood there with its wheel hard over. From the tightest on, a few arcs in a row are laid again as two, where
// that is an easier bend and no more than `most` beside the other.
static void even_bends(std::vector<Arc>& v, double most) {
    const auto bent = [](const Arc& a) { return a.r == 0 ? 0.0 : 1 / std::fabs(a.r); };
    std::vector<char> tried(v.size(), 0);
    for (int turn = 0; turn < 200; ++turn) {
        std::size_t k = v.size();
        for (std::size_t i = 0; i < v.size(); ++i)
            if (!tried[i] && bent(v[i]) > 1 / 30.0 && (k == v.size() || bent(v[i]) > bent(v[k]))) k = i;
        if (k == v.size()) return;
        tried[k] = 1;
        double best = bent(v[k]) * 0.88;
        std::size_t from = 0, to = 0;
        Arc a, b;
        for (std::size_t i = k >= 3 ? k - 3 : 0; i <= k; ++i)
            for (std::size_t j = (std::max)(k, i + 1); j < v.size() && j <= i + 4; ++j) {
                V2d w = v[j].d;
                const V2d q = end_of(v[j], v[j].len, &w);
                Arc x, y;
                double all = 0;
                for (std::size_t m = i; m <= j; ++m) all += v[m].len;
                if (!biarc(v[i].p, v[i].d, q, w, x, y) || std::fabs(x.len + y.len - all) > 0.05 * all + 0.3) continue;
                const double c = (std::max)(bent(x), bent(y));
                if (c >= best) continue;
                bool near_ = true;
                for (std::size_t m = i; m <= j && near_; ++m)
                    for (int t = 1; t <= 4 && near_; ++t) {
                        const V2d p = end_of(v[m], v[m].len * t / 4);
                        near_ = (std::min)(off(x, p), off(y, p)) <= most;
                    }
                if (near_) best = c, from = i, to = j, a = x, b = y;
            }
        if (to == from) continue;
        std::vector<Arc> put;
        for (const Arc& x : {a, b})
            if (x.len > 1e-3) put.push_back(x);
        v.erase(v.begin() + static_cast<std::ptrdiff_t>(from), v.begin() + static_cast<std::ptrdiff_t>(to) + 1);
        v.insert(v.begin() + static_cast<std::ptrdiff_t>(from), put.begin(), put.end());
        tried.assign(v.size(), 0);
    }
}

std::vector<Arc> fit_arcs(const std::vector<V2d>& in, double tol) {
    std::vector<V2d> v;
    for (const auto& q : in)
        if (v.empty() || len(q - v.back()) > 0.02) v.push_back(q);
    // (a cut a few centimetres past one of its points: what is left of that side says nothing about where the street
    // heads, and became a splinter of a spline with a radius of its own)
    while (v.size() > 2 && len(v[1] - v[0]) < 0.5) v.erase(v.begin() + 1);
    while (v.size() > 2 && len(v[v.size() - 2] - v.back()) < 0.5) v.erase(v.end() - 2);
    std::vector<Arc> out;
    const std::size_t n = v.size();
    if (n < 2) return out;
    std::vector<V2d> d(n);
    for (std::size_t i = 1; i + 1 < n; ++i) { // (the longer side leads: it is the straight one)
        const double a = len(v[i] - v[i - 1]), b = len(v[i + 1] - v[i]);
        d[i] = turned(norm(v[i] - v[i - 1]), turn_of(v[i] - v[i - 1], v[i + 1] - v[i]) * b / (a + b));
    }
    d[0] = norm(v[1] - v[0]), d[n - 1] = norm(v[n - 1] - v[n - 2]);
    if (n > 2 && len(v[1] - v[0]) < 16) d[0] = turned(d[0], -turn_of(v[1] - v[0], d[1]));
    if (n > 2 && len(v[n - 1] - v[n - 2]) < 16) d[n - 1] = turned(d[n - 1], turn_of(d[n - 2], v[n - 1] - v[n - 2]));
    const auto good = [&](std::size_t i, std::size_t j, Arc& a, Arc& b) {
        if (!biarc(v[i], d[i], v[j], d[j], a, b)) return false;
        if (j == i + 1) return true;
        const double l = len(v[j] - v[i]);
        if (a.len + b.len > 2.5 * l) return false;
        for (std::size_t k = i + 1; k < j; ++k)
            if ((std::min)(off(a, v[k]), off(b, v[k])) > tol) return false;
        // (nor may the arcs wander off between two far points)
        for (const Arc* x : {&a, &b}) {
            const V2d m = end_of(*x, x->len * 0.5);
            double best = 1e9;
            for (std::size_t k = i + 1; k <= j; ++k) best = (std::min)(best, seg_dist(m, v[k - 1], v[k]));
            if (best > tol + 0.05) return false;
        }
        return true;
    };
    for (std::size_t i = 0; i + 1 < n;) {
        std::size_t j = i + 1;
        Arc a, b;
        bool ok = good(i, j, a, b);
        for (std::size_t step = 1; ok && j + 1 < n;) { // as far as two arcs do
            const std::size_t t = (std::min)(n - 1, j + step);
            Arc x, y;
            if (good(i, t, x, y)) j = t, a = x, b = y, step *= 2;
            else if (step > 1) step = (std::max)(std::size_t{1}, step / 4);
            else break;
        }
        if (!ok) a = {v[i], norm(v[j] - v[i]), len(v[j] - v[i]), 0}, b = {};
        for (const Arc& x : {a, b}) {
            if (x.len < 1e-3) continue;
            if (!out.empty()) { // (one with the last where the bend stays the same)
                Arc& l = out.back();
                const double c0 = l.r == 0 ? 0 : 1 / l.r, c1 = x.r == 0 ? 0 : 1 / x.r, all = l.len + x.len;
                if (std::fabs(c0 - c1) * all * all < 0.12 && dot(end_of(l, l.len) - x.p, end_of(l, l.len) - x.p) < 1e-4) {
                    const Arc one = arc_to(l.p, l.d, end_of(x, x.len));
                    if (std::fabs(one.len - all) < 0.02 + 0.001 * all && len(end_of(one, one.len * l.len / all) - x.p) < 0.03) {
                        l = one;
                        continue;
                    }
                }
            }
            out.push_back(x);
        }
        i = j;
    }
    even_bends(out, 0.35);
    return out;
}

} // namespace omsi::routegen
