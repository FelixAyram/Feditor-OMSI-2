#include "omsi/spline_conform.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>

namespace omsi::editor {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg = kPi / 180.f;

float wrap_pi(float a) {
    while (a > kPi) a -= 2.f * kPi;
    while (a <= -kPi) a += 2.f * kPi;
    return a;
}
float wrap180(float a) {
    while (a > 180.f) a -= 360.f;
    while (a <= -180.f) a += 360.f;
    return a;
}

// along / lateral (as laid, + = right of the heading) of a point, exact for the straight / arc spline
struct Proj {
    float along = 0.f, lat = 0.f;
};
Proj project_xy(const map::SplineInst& s, float x, float y) {
    const float h0 = s.heading_deg * kDeg;
    const float px = x - s.position.x, py = y - s.position.y;
    const float dx = std::sin(h0), dy = std::cos(h0), nx = std::cos(h0), ny = -std::sin(h0);
    Proj p;
    if (std::fabs(s.radius) < 1.e-3f) {
        p.along = px * dx + py * dy;
        p.lat = px * nx + py * ny;
        return p;
    }
    const float R = s.radius, sg = R > 0.f ? 1.f : -1.f;
    // centre of the arc: at lateral R from the start (evaluate_spline: heading grows by along / R)
    const float cx = s.position.x + nx * R, cy = s.position.y + ny * R;
    const float vx = x - cx, vy = y - cy;
    const float r = std::hypot(vx, vy);
    if (r < 1.e-4f) {
        p.along = 0.f;
        p.lat = R;
        return p;
    }
    // P(s) - C = -R (cos h, -sin h): the heading at the point's angle round the centre
    const float h = std::atan2(sg * vy, -sg * vx);
    float along = wrap_pi(h - h0) * R;
    // (an arc of more than half a turn: the other way round may be the one on the spline)
    const float turn = 2.f * kPi * std::fabs(R);
    float best = along, best_d = 1.e30f;
    for (int k = -1; k <= 1; ++k) {
        const float a = along + static_cast<float>(k) * turn;
        const float d = a < 0.f ? -a : (a > s.length ? a - s.length : 0.f);
        if (d < best_d) {
            best_d = d;
            best = a;
        }
    }
    p.along = best;
    p.lat = R - sg * r;
    return p;
}

float interp_surf(const std::vector<std::pair<float, float>>& surf, float u) {
    if (surf.empty()) return 0.f;
    if (u <= surf.front().first) return surf.front().second;
    if (u >= surf.back().first) return surf.back().second;
    const auto it = std::lower_bound(surf.begin(), surf.end(), std::make_pair(u, -1.e30f));
    const auto& b = *it;
    const auto& a = *(it - 1);
    const float t = (b.first - a.first) > 1.e-6f ? (u - a.first) / (b.first - a.first) : 0.f;
    return a.second + (b.second - a.second) * t;
}

// Gaussian elimination with partial pivoting (n <= 6)
bool solve_small(std::vector<std::vector<double>> M, std::vector<double> b, std::vector<double>& x) {
    const std::size_t n = b.size();
    for (std::size_t c = 0; c < n; ++c) {
        std::size_t p = c;
        for (std::size_t r = c + 1; r < n; ++r)
            if (std::fabs(M[r][c]) > std::fabs(M[p][c])) p = r;
        if (std::fabs(M[p][c]) < 1.e-14) return false;
        std::swap(M[p], M[c]);
        std::swap(b[p], b[c]);
        for (std::size_t r = c + 1; r < n; ++r) {
            const double f = M[r][c] / M[c][c];
            if (f == 0.0) continue;
            for (std::size_t k = c; k < n; ++k) M[r][k] -= f * M[c][k];
            b[r] -= f * b[c];
        }
    }
    x.assign(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t k = i + 1; k < n; ++k) s -= M[i][k] * x[k];
        x[i] = s / M[i][i];
    }
    return true;
}

// the part of `s` from `a` to `b` metres (same arc)
map::SplineInst sub_arc(const map::SplineInst& s, float a, float b) {
    map::SplineInst p = s;
    const auto e = spline::evaluate_spline(s, a, 0.f, 0.f, std::nullopt, false);
    p.position.x = e.x;
    p.position.y = e.y;
    p.heading_deg = e.heading_rad / kDeg;
    p.length = (std::max)(0.02f, b - a);
    p.local_length = 0.f;
    return p;
}

void lay_on_base(map::SplineInst& p, const map::SplineInst& b, float s, float d, bool forward) {
    const auto e = spline::evaluate_spline(b, s, d, 0.f, std::nullopt, false);
    p.position.x = e.x;
    p.position.y = e.y;
    float h = e.heading_rad / kDeg + (forward ? 0.f : 180.f);
    while (h >= 360.f) h -= 360.f;
    while (h < 0.f) h += 360.f;
    p.heading_deg = h;
    if (std::fabs(b.radius) < 1.e-3f) {
        p.radius = 0.f;
    } else {
        float rp = b.radius - d; // a path at that lateral offset
        if (rp * b.radius <= 0.f) rp = b.radius > 0.f ? 0.5f : -0.5f;
        p.radius = forward ? rp : -rp;
    }
}

float ratio_at(const map::SplineInst& b, float d) {
    if (std::fabs(b.radius) < 1.e-3f) return 1.f;
    return (std::max)(0.05f, (b.radius - d) / b.radius);
}

} // namespace

float project_along(const map::SplineInst& s, float x, float y) { return project_xy(s, x, y).along; }

std::optional<ConformBase> make_conform_base(const map::SplineInst& sp, const spline::SplineDefinition& def) {
    if (sp.length < 0.05f) return std::nullopt;
    ConformBase b;
    b.sp = sp;
    // the top of the profile: every strip's points, the highest strip over each lateral
    std::vector<float> xs;
    for (const auto& prof : def.profiles)
        for (const auto& pp : prof) xs.push_back(pp.x);
    if (xs.size() < 2) return std::nullopt;
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end(), [](float a, float c) { return std::fabs(a - c) < 1.e-4f; }), xs.end());
    auto top_at = [&](float u, float& z) {
        bool any = false;
        for (const auto& prof : def.profiles) {
            for (std::size_t i = 0; i + 1 < prof.size(); ++i) {
                const float x0 = prof[i].x, x1 = prof[i + 1].x;
                const float lo = (std::min)(x0, x1) - 1.e-4f, hi = (std::max)(x0, x1) + 1.e-4f;
                if (u < lo || u > hi) continue;
                const float t = std::fabs(x1 - x0) > 1.e-5f ? (u - x0) / (x1 - x0) : 0.f;
                const float zz = std::fabs(x1 - x0) > 1.e-5f ? prof[i].z + (prof[i + 1].z - prof[i].z) * t
                                                              : (std::max)(prof[i].z, prof[i + 1].z);
                if (!any || zz > z) z = zz;
                any = true;
            }
        }
        return any;
    };
    for (const float u : xs) {
        float z = 0.f;
        if (top_at(u, z)) b.surf.push_back({u, z});
    }
    if (b.surf.size() < 2) return std::nullopt;
    b.umin = b.surf.front().first;
    b.umax = b.surf.back().first;
    const auto m = spline::evaluate_spline(sp, sp.length * 0.5f, 0.f, 0.f, std::nullopt, false);
    b.bx = m.x;
    b.by = m.y;
    b.br = sp.length * 0.5f + (std::max)(std::fabs(b.umin), std::fabs(b.umax)) + 1.f;
    // the deck's heights: along the spline at its edges and centre (cant / gradients included)
    {
        bool first = true;
        const int n = (std::clamp)(static_cast<int>(sp.length / 2.f) + 2, 3, 64);
        for (int i = 0; i < n; ++i) {
            const float a = sp.length * static_cast<float>(i) / static_cast<float>(n - 1);
            for (const auto& su : {b.surf.front(), b.surf[b.surf.size() / 2], b.surf.back()}) {
                const auto e = spline::evaluate_spline(sp, a, su.first, su.second);
                if (!std::isfinite(e.z)) continue;
                if (first) {
                    b.zlo = b.zhi = e.z;
                    first = false;
                } else {
                    b.zlo = (std::min)(b.zlo, e.z);
                    b.zhi = (std::max)(b.zhi, e.z);
                }
            }
        }
        b.zlo -= 0.5f;
        b.zhi += 0.5f;
    }
    return b;
}

ConformTop conform_top_from_def(const spline::SplineDefinition& def) {
    ConformTop t;
    bool any = false;
    for (const auto& prof : def.profiles)
        for (const auto& pp : prof) {
            if (!any) {
                t.umin = t.umax = pp.x;
                t.zmin = pp.z;
                any = true;
            } else {
                t.umin = (std::min)(t.umin, pp.x);
                t.umax = (std::max)(t.umax, pp.x);
                t.zmin = (std::min)(t.zmin, pp.z);
            }
        }
    return t;
}

std::optional<SurfaceHit> surface_under(float x, float y, const ConformWorld& w) {
    if (!w.nearby) return std::nullopt;
    thread_local std::vector<const ConformBase*> cands;
    cands.clear();
    w.nearby(x, y, cands);
    std::optional<SurfaceHit> best;
    for (const ConformBase* b : cands) {
        if (!b) continue;
        const float qx = x - b->bx, qy = y - b->by;
        if (qx * qx + qy * qy > b->br * b->br) continue;
        const Proj p = project_xy(b->sp, x, y);
        if (p.along < -0.05f || p.along > b->sp.length + 0.05f) continue;
        const float u = b->sp.mirror ? -p.lat : p.lat;
        if (u < b->umin - 0.02f || u > b->umax + 0.02f) continue;
        const float along = (std::clamp)(p.along, 0.f, b->sp.length);
        const float zp = interp_surf(b->surf, u);
        const auto e = spline::evaluate_spline(b->sp, along, u, zp);
        if (!std::isfinite(e.z)) continue;
        if (!best || e.z > best->z) {
            SurfaceHit h;
            h.base = b;
            h.along = along;
            h.lat_world = p.lat;
            h.z = e.z;
            best = h;
        }
    }
    return best;
}

std::optional<SurfaceHit> ray_surface_hit(float ox, float oy, float oz, float dx, float dy, float dz, float ground_x,
                                          float ground_y, const ConformWorld& w) {
    // March along the ray through the height band of the decks around, the first point where the ray goes
    // under a deck is the hit (the deck the user sees, also on a bridge over another road); then bisection.
    if (w.nearby && dz < -1.e-4f) {
        thread_local std::vector<const ConformBase*> cands;
        cands.clear();
        w.nearby(ground_x, ground_y, cands);
        float zlo = 1.e30f, zhi = -1.e30f;
        for (const auto* b : cands) {
            if (!b) continue;
            zlo = (std::min)(zlo, b->zlo);
            zhi = (std::max)(zhi, b->zhi);
        }
        if (zhi > zlo) {
            const float t0 = (std::max)(0.f, (zhi - oz) / dz);
            const float t1 = (zlo - oz) / dz;
            if (t1 > t0) {
                const float hlen = std::hypot(dx, dy) * (t1 - t0);
                const int steps = (std::clamp)(static_cast<int>(hlen / 0.1f) + 2, 2, 4000);
                float tp = t0;
                std::optional<SurfaceHit> hprev;
                for (int i = 1; i <= steps; ++i) {
                    const float t = t0 + (t1 - t0) * static_cast<float>(i) / static_cast<float>(steps);
                    const auto h = surface_under(ox + dx * t, oy + dy * t, w);
                    // off the side of the deck it was just over, already lower than it: the ray met that deck's
                    // edge (a bridge seen from the side)
                    if (hprev && oz + dz * t <= hprev->z && (!h || h->base != hprev->base)) return hprev;
                    hprev = h;
                    if (h && oz + dz * t <= h->z) {
                        float a = tp, c = t;
                        std::optional<SurfaceHit> best = h;
                        for (int k = 0; k < 12; ++k) {
                            const float m = 0.5f * (a + c);
                            const auto hm = surface_under(ox + dx * m, oy + dy * m, w);
                            if (hm && oz + dz * m <= hm->z) {
                                c = m;
                                best = hm;
                            } else {
                                a = m;
                            }
                        }
                        return best;
                    }
                    tp = t;
                }
            }
        }
    }
    float px = ground_x, py = ground_y;
    std::optional<SurfaceHit> hit = surface_under(px, py, w);
    if (std::fabs(dz) < 1.e-3f) return hit;
    for (int it = 0; it < 8; ++it) {
        if (!hit) break;
        const float t = (hit->z - oz) / dz;
        if (!(t > 0.f)) break;
        const float nx = ox + dx * t, ny = oy + dy * t;
        const bool still = std::fabs(nx - px) < 0.005f && std::fabs(ny - py) < 0.005f;
        px = nx;
        py = ny;
        auto h2 = surface_under(px, py, w);
        if (!h2) break;
        hit = h2;
        if (still) break;
    }
    return hit;
}

std::optional<HeightFitResult> fit_heights(map::SplineInst& s, const ConformTop& ti,
                                           const std::function<std::optional<float>(float, float)>& surface,
                                           const HeightFitOptions& opt) {
    const float L = (std::max)(s.length, 0.05f);
    // the body's own width as laid (a thin line: its centre only, its cant hardly shows)
    float u0 = ti.umin, u1 = ti.umax;
    if (s.mirror) {
        u0 = -ti.umax;
        u1 = -ti.umin;
    }
    const bool wide = (u1 - u0) > 0.05f;
    const bool fit_cant = opt.fit_cant && wide;
    const int n = (std::clamp)(static_cast<int>(std::ceil(L * static_cast<float>((std::max)(1, opt.samples_per_m)))) + 1, 6, 320);
    struct Row {
        std::array<double, 6> a{};
        double rhs = 0.0;
        bool centre = false;
    };
    std::vector<Row> rows;
    rows.reserve(static_cast<std::size_t>(n) * 3);
    const float lats[3] = {u0, 0.5f * (u0 + u1), u1};
    int distinct_u = 0;
    for (int i = 0; i < n; ++i) {
        const float sig = L * static_cast<float>(i) / static_cast<float>(n - 1);
        const double u = static_cast<double>(sig / L);
        bool any_here = false;
        for (int li = 0; li < 3; ++li) {
            const float l = lats[li];
            if (!wide && li != 1) continue;
            const auto e = spline::evaluate_spline(s, sig, l, 0.f, std::nullopt, false);
            const auto zs = surface(e.x, e.y);
            if (!zs || !std::isfinite(*zs)) continue;
            Row r;
            r.a = {1.0, u, u * u, u * u * u, -static_cast<double>(l) * (1.0 - u), -static_cast<double>(l) * u};
            r.rhs = static_cast<double>(*zs) + opt.clearance - ti.zmin;
            r.centre = li == 1;
            rows.push_back(r);
            any_here = true;
        }
        if (any_here) ++distinct_u;
    }
    if (rows.size() < 4 || distinct_u < 3) return std::nullopt;
    // known / free unknowns: z0, B, A, C (the cubic in u = along / L), k0, k1 (cant as a fraction)
    std::array<bool, 6> fixed{};
    std::array<double, 6> val{};
    if (opt.keep_start_z) {
        fixed[0] = true;
        val[0] = s.position.z;
    }
    if (opt.fixed_start_grad) {
        fixed[1] = true;
        val[1] = static_cast<double>(*opt.fixed_start_grad) * 0.01 * static_cast<double>(L);
    }
    if (!fit_cant) {
        fixed[4] = fixed[5] = true;
        val[4] = s.cant_start * 0.01;
        val[5] = s.cant_end * 0.01;
    } else if (opt.fixed_cant_start) {
        fixed[4] = true;
        val[4] = *opt.fixed_cant_start * 0.01;
    }
    std::vector<int> fr;
    for (int j = 0; j < 6; ++j)
        if (!fixed[static_cast<std::size_t>(j)]) fr.push_back(j);
    std::vector<double> w(rows.size(), 1.0);
    std::array<double, 6> x = val;
    // the current shape as the starting point (and the pull for unknowns the samples say nothing about)
    {
        const double g0 = s.start_grad * 0.01, g1 = s.end_grad * 0.01;
        const double dh = (s.use_delta_height || s.is_spline_h) ? s.delta_height : 0.0;
        const double Lc = L;
        const double c = ((g1 - g0) * Lc - 2.0 * (dh - g0 * Lc)) / (Lc * Lc * Lc);
        const double a = (-(g1 - g0) * Lc + 3.0 * (dh - g0 * Lc)) / (Lc * Lc);
        if (!fixed[0]) x[0] = s.position.z;
        if (!fixed[1]) x[1] = g0 * Lc;
        if (!fixed[2]) x[2] = a * Lc * Lc;
        if (!fixed[3]) x[3] = c * Lc * Lc * Lc;
        if (!fixed[4]) x[4] = s.cant_start * 0.01;
        if (!fixed[5]) x[5] = s.cant_end * 0.01;
    }
    auto residual = [&](const Row& r) {
        double m = 0.0;
        for (int j = 0; j < 6; ++j) m += r.a[static_cast<std::size_t>(j)] * x[static_cast<std::size_t>(j)];
        return m - r.rhs;
    };
    const std::size_t nf = fr.size();
    double cap = opt.noise > 0.f ? 30.0 : 1.e7;
    for (int iter = 0; iter < 24 && nf > 0; ++iter) {
        std::vector<std::vector<double>> M(nf, std::vector<double>(nf, 0.0));
        std::vector<double> b(nf, 0.0);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            double rhs = r.rhs;
            for (int j = 0; j < 6; ++j)
                if (fixed[static_cast<std::size_t>(j)]) rhs -= r.a[static_cast<std::size_t>(j)] * val[static_cast<std::size_t>(j)];
            for (std::size_t p = 0; p < nf; ++p) {
                const double ap = r.a[static_cast<std::size_t>(fr[p])] * w[i];
                b[p] += ap * rhs;
                for (std::size_t q = 0; q < nf; ++q) M[p][q] += ap * r.a[static_cast<std::size_t>(fr[q])];
            }
        }
        // a whisper of ridge so a short or one-sided sample set stays solvable, and a weak pull towards a
        // straight ramp and an even cant: where the deck under it ends, the body goes on the way it came
        // instead of the cubic shooting off
        const double ridge = 1.e-7 * static_cast<double>(rows.size());
        for (std::size_t p = 0; p < nf; ++p) M[p][p] += ridge;
        const double pull = (opt.noise > 0.f ? 2.e-3 : 2.e-4) * static_cast<double>(rows.size());
        for (std::size_t p = 0; p < nf; ++p) {
            const int j = fr[p];
            if (j == 2 || j == 3) M[p][p] += pull; // A, C -> 0
        }
        if (!fixed[4] && !fixed[5]) {
            // (k1 - k0)^2
            std::size_t p4 = 0, p5 = 0;
            for (std::size_t p = 0; p < nf; ++p) {
                if (fr[p] == 4) p4 = p;
                if (fr[p] == 5) p5 = p;
            }
            M[p4][p4] += pull;
            M[p5][p5] += pull;
            M[p4][p5] -= pull;
            M[p5][p4] -= pull;
        } else if (fixed[4] && !fixed[5]) {
            std::size_t p5 = 0;
            for (std::size_t p = 0; p < nf; ++p)
                if (fr[p] == 5) p5 = p;
            M[p5][p5] += pull;
            b[p5] += pull * val[4];
        }
        std::vector<double> sol;
        if (!solve_small(M, b, sol)) return std::nullopt;
        for (std::size_t p = 0; p < nf; ++p) x[static_cast<std::size_t>(fr[p])] = sol[p];
        // never into the deck: the samples left below weigh more, until none is (rough samples: within their
        // noise, and the weights only grow so far - a smooth body over them, not one bent onto two of them)
        bool below = false;
        const double lim = -5.e-4 - static_cast<double>(opt.noise);
        const double gr = opt.noise > 0.f ? 3.0 : 6.0;
        double deepest = 0.0;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const double r = residual(rows[i]);
            deepest = (std::min)(deepest, r);
            if (r < lim) {
                if (w[i] < cap) below = true;
                w[i] = (std::min)(w[i] * gr, cap);
            }
        }
        if (!below && cap < 1.e6 && deepest < -(0.02 + static_cast<double>(opt.noise))) {
            // the capped weights let the body sink into the surface (an end buried in a deck / a bridge):
            // not noise any more - the deep samples win after all
            cap = 1.e7;
            below = true;
        }
        if (!below) break;
    }
    double rmin = 1.e30;
    for (const auto& r : rows) rmin = (std::min)(rmin, residual(r));
    if (!fixed[0] && rmin < 0.0) {
        x[0] -= rmin; // the whole body up by the deepest dip
        rmin = 0.0;
    }
    HeightFitResult res;
    for (const auto& r : rows) res.max_err = (std::max)(res.max_err, static_cast<float>(std::fabs(residual(r))));
    res.penetration = rmin < 0.0 ? static_cast<float>(-rmin) : 0.f;
    const double B = x[1], A = x[2], C = x[3];
    s.position.z = static_cast<float>(x[0]);
    s.start_grad = static_cast<float>(100.0 * B / L);
    s.end_grad = static_cast<float>(100.0 * (3.0 * C + 2.0 * A + B) / L);
    s.delta_height = static_cast<float>(A + B + C);
    s.use_delta_height = true;
    s.is_spline_h = true;
    s.cant_start = static_cast<float>(100.0 * x[4]);
    s.cant_end = static_cast<float>(100.0 * x[5]);
    return res;
}

bool conform_single(map::SplineInst& top, const ConformTop& ti, float cx, float cy, const ConformWorld& w,
                    const ConformOptions& opt, ConformReport* rep) {
    const auto hit = surface_under(cx, cy, w);
    if (!hit) {
        if (rep) rep->ok = false;
        return false;
    }
    map::SplineInst t = top;
    const auto& B = hit->base->sp;
    if (opt.align_rotation) {
        const float s0 = opt.same_start ? 0.f : hit->along;
        const float d = hit->lat_world;
        const auto e = spline::evaluate_spline(B, s0, d, 0.f, std::nullopt, false);
        const bool forward = std::fabs(wrap180(top.heading_deg - e.heading_rad / kDeg)) <= 90.f;
        lay_on_base(t, B, s0, d, forward);
        if (opt.to_end) t.length = (std::max)(0.1f, (forward ? B.length - s0 : s0) * ratio_at(B, d));
    } else {
        t.position.x = cx;
        t.position.y = cy;
        if (opt.align_radius) {
            // the road's curve at that offset, as long as the spline runs more or less along it (one crossing
            // the road stays straight)
            const auto e = spline::evaluate_spline(B, hit->along, hit->lat_world, 0.f, std::nullopt, false);
            const float dh = std::fabs(wrap180(top.heading_deg - e.heading_rad / kDeg));
            if (dh <= 45.f || dh >= 135.f) {
                map::SplineInst q = t;
                lay_on_base(q, B, hit->along, hit->lat_world, dh <= 90.f);
                t.radius = q.radius;
            }
        }
    }
    auto surf = [&](float x, float y) -> std::optional<float> {
        const auto h = surface_under(x, y, w);
        if (!h) return std::nullopt;
        return h->z;
    };
    HeightFitOptions ho;
    ho.clearance = opt.clearance;
    ho.fit_cant = true;
    const auto r = fit_heights(t, ti, surf, ho);
    if (!r) {
        // (too little deck under it to fit: at least sit on the point under the cursor)
        t.position.z = hit->z + opt.clearance - ti.zmin;
    }
    top = t;
    if (rep) {
        rep->ok = true;
        rep->base_id = B.id;
        rep->along = hit->along;
        rep->lateral = hit->lat_world;
        rep->max_err = r ? r->max_err : 0.f;
        rep->penetration = r ? r->penetration : 0.f;
        rep->parts = 1;
    }
    return true;
}

std::vector<map::SplineInst> conform_parts(const map::SplineInst& top, const ConformTop& ti, const ConformWorld& w,
                                           const ConformOptions& opt, ConformReport* rep) {
    std::vector<map::SplineInst> pieces;
    if (opt.align_rotation) {
        // the start's place on the road, then road spline after road spline along the chain
        const auto e0 = spline::evaluate_spline(top, (std::min)(0.05f, top.length * 0.5f), 0.f, 0.f, std::nullopt, false);
        const auto hit = surface_under(e0.x, e0.y, w);
        if (hit) {
            const ConformBase* cb = hit->base;
            const auto& b0 = cb->sp;
            const Proj p0 = project_xy(b0, top.position.x, top.position.y);
            float s = (std::clamp)(p0.along, 0.f, b0.length);
            float d = p0.lat;
            const auto eb = spline::evaluate_spline(b0, s, 0.f, 0.f, std::nullopt, false);
            bool forward = std::fabs(wrap180(top.heading_deg - eb.heading_rad / kDeg)) <= 90.f;
            float remaining = top.length;
            for (int guard = 0; guard < opt.max_parts && remaining > 0.01f && cb; ++guard) {
                const auto& b = cb->sp;
                const float k = ratio_at(b, d);
                const float avail = (std::max)(0.f, forward ? b.length - s : s) * k;
                float take = (std::min)(remaining, avail);
                const ConformBase* nb = nullptr;
                if (take < remaining - 0.01f) {
                    nb = w.by_id ? w.by_id(forward ? b.next_id : b.prev_id) : nullptr;
                    if (!nb && w.nearby) {
                        // not chained: a road spline starting / ending right where this one ends, going on the
                        // same way (placed apart, or joined only by eye)
                        const auto eb2 = spline::evaluate_spline(b, forward ? b.length : 0.f, 0.f, 0.f, std::nullopt, false);
                        const float hb = eb2.heading_rad / kDeg + (forward ? 0.f : 180.f);
                        std::vector<const ConformBase*> cand;
                        w.nearby(eb2.x, eb2.y, cand);
                        float best = 0.8f;
                        for (const auto* c : cand) {
                            if (!c || c == cb || c->sp.id == b.id) continue;
                            for (int end = 0; end < 2; ++end) {
                                const auto ec = spline::evaluate_spline(c->sp, end ? c->sp.length : 0.f, 0.f, 0.f, std::nullopt, false);
                                const float dd = std::hypot(ec.x - eb2.x, ec.y - eb2.y);
                                const float hc = ec.heading_rad / kDeg + (end ? 180.f : 0.f); // (leaving that end)
                                if (dd < best && std::fabs(wrap180(hc - hb)) < 25.f) {
                                    best = dd;
                                    nb = c;
                                }
                            }
                        }
                    }
                    if (!nb) take = remaining; // the road ends: the rest goes on the same way
                }
                if (take > 0.01f) {
                    map::SplineInst p = top;
                    p.id = pieces.empty() ? top.id : 0;
                    p.local_length = 0.f;
                    lay_on_base(p, b, s, d, forward);
                    p.length = take;
                    pieces.push_back(p);
                }
                remaining -= take;
                if (remaining <= 0.01f || !nb) break;
                // on to the next road spline: the lateral offset stays (as laid); a neighbour laid the other way
                // round turns the walk round with it
                const auto end_b = spline::evaluate_spline(b, forward ? b.length : 0.f, 0.f, 0.f, std::nullopt, false);
                const auto& nbs = nb->sp;
                const auto st_n = spline::evaluate_spline(nbs, 0.f, 0.f, 0.f, std::nullopt, false);
                const auto en_n = spline::evaluate_spline(nbs, nbs.length, 0.f, 0.f, std::nullopt, false);
                const float d_start = std::hypot(st_n.x - end_b.x, st_n.y - end_b.y);
                const float d_end = std::hypot(en_n.x - end_b.x, en_n.y - end_b.y);
                // (we leave b at the point we touch: the neighbour's start there -> along it, its end -> back along it)
                const bool n_forward = d_start <= d_end;
                if (n_forward != forward) d = -d;
                forward = n_forward;
                cb = nb;
                s = forward ? 0.f : nbs.length;
            }
        }
    }
    if (pieces.empty()) pieces.push_back(top);
    // tiny leftovers join the piece before them (a sliver of a few cm is not worth a spline of its own)
    for (std::size_t i = 1; i < pieces.size();) {
        if (pieces[i].length < 0.15f) {
            pieces[i - 1].length += pieces[i].length;
            pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    // one piece over several road splines when a single arc runs along them anyway (a straight road or one
    // curve cut into many short splines): a part per road spline gave 16-32 parts for a plain slope
    {
        std::vector<map::SplineInst> merged;
        for (auto& p : pieces) {
            if (merged.empty()) {
                merged.push_back(p);
                continue;
            }
            auto& c = merged.back();
            map::SplineInst cand = c;
            cand.length = c.length + p.length;
            bool ok = true;
            const int ns = (std::max)(2, static_cast<int>(std::ceil(p.length / 2.f)));
            for (int k = 0; k <= ns && ok; ++k) {
                const float a = p.length * static_cast<float>(k) / static_cast<float>(ns);
                const auto e1 = spline::evaluate_spline(p, a, 0.f, 0.f, std::nullopt, false);
                const auto e2 = spline::evaluate_spline(cand, c.length + a, 0.f, 0.f, std::nullopt, false);
                if (std::hypot(e1.x - e2.x, e1.y - e2.y) > opt.merge_xy) ok = false;
                if (k == ns && std::fabs(wrap_pi(e1.heading_rad - e2.heading_rad)) > 0.25f * kDeg) ok = false;
            }
            if (ok) {
                c.length = cand.length;
            } else {
                // (the merged arc ends within merge_xy of where this one starts: it starts there exactly)
                const auto ce = spline::evaluate_spline(c, c.length, 0.f, 0.f, std::nullopt, false);
                p.position.x = ce.x;
                p.position.y = ce.y;
                merged.push_back(p);
            }
        }
        pieces.swap(merged);
    }
    auto surf = [&](float x, float y) -> std::optional<float> {
        const auto h = surface_under(x, y, w);
        if (!h) return std::nullopt;
        return h->z;
    };
    // heights piece by piece: each one starts where the one before ended (height and cant), and a piece
    // that cannot follow the deck closely enough is cut in two
    std::deque<map::SplineInst> todo(pieces.begin(), pieces.end());
    std::vector<map::SplineInst> out;
    float worst = 0.f, worst_pen = 0.f;
    int total = static_cast<int>(todo.size());
    while (!todo.empty()) {
        map::SplineInst p = todo.front();
        todo.pop_front();
        HeightFitOptions ho;
        ho.clearance = opt.clearance;
        ho.fit_cant = true;
        if (!out.empty()) {
            const auto& q = out.back();
            const auto ee = spline::evaluate_spline(q, q.length, 0.f, 0.f, std::nullopt, false);
            p.position.z = ee.z;
            ho.keep_start_z = true;
            ho.fixed_cant_start = q.cant_end;
        }
        map::SplineInst fitted = p;
        const auto r = fit_heights(fitted, ti, surf, ho);
        if (r && r->max_err > opt.tolerance && p.length > 1.f && total < opt.max_parts) {
            const float half = p.length * 0.5f;
            map::SplineInst a = sub_arc(p, 0.f, half), c = sub_arc(p, half, p.length);
            a.id = p.id;
            c.id = 0;
            a.position.z = p.position.z;
            todo.push_front(c);
            todo.push_front(a);
            ++total;
            continue;
        }
        if (r) {
            worst = (std::max)(worst, r->max_err);
            worst_pen = (std::max)(worst_pen, r->penetration);
            out.push_back(fitted);
        } else {
            // no deck under this piece: it carries on the slope it came with
            if (!out.empty()) {
                const auto& q = out.back();
                p.start_grad = p.end_grad = q.end_grad;
                p.use_delta_height = p.is_spline_h = true;
                p.delta_height = q.end_grad * 0.01f * p.length;
                p.cant_start = p.cant_end = q.cant_end;
            }
            out.push_back(p);
        }
    }
    // the chain: the parts one after the other, the first and last keep the spline's own neighbours
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i].prev_id = i == 0 ? top.prev_id : 0;
        out[i].next_id = i + 1 == out.size() ? top.next_id : 0;
    }
    out.front().id = top.id;
    if (rep) {
        rep->ok = true;
        rep->max_err = worst;
        rep->penetration = worst_pen;
        rep->parts = static_cast<int>(out.size());
    }
    return out;
}

} // namespace omsi::editor
