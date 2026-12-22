#include "routegen/aerial_cross.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::routegen {

// The corners as the aerial shows them: for each one, the kerb's radius that best splits what looks like the road
// from what does not. The picture and the map may be a metre or two off, so the whole crossing is tried moved about.
// 0 where the picture does not tell (shade, trees, a sidewalk as grey as the road).
AerialCross read_aerial_cross(const std::vector<editor::JunctionArmInfo>& A, const SeenAt& seen, float usual) {
    AerialCross res;
    const V2d c{0, 0};
    const std::size_t n = A.size();
    auto& out = res.radii;
    out.assign(n, 0.f);
    if (n < 2) return res;
    // the road's own colour: the middle of its lanes, out of the mouths and in to the crossing
    std::vector<float> ch[3];
    for (const auto& a : A) {
        const V2d m{a.mouth_x + c.x, a.mouth_y + c.y}, d{a.dir_x, a.dir_y}, r = right_of(d);
        for (double s = -6; s <= 14; s += 2)
            for (const double f : {0.25, 0.5, 0.75}) {
                const Rgb k = seen(m + d * s + r * (a.u_l + (a.u_r - a.u_l) * f));
                ch[0].push_back(k.r), ch[1].push_back(k.g), ch[2].push_back(k.b);
            }
    }
    float ref[3];
    for (int i = 0; i < 3; ++i) {
        std::nth_element(ch[i].begin(), ch[i].begin() + static_cast<std::ptrdiff_t>(ch[i].size() / 2), ch[i].end());
        ref[i] = ch[i][ch[i].size() / 2];
    }
    if ((std::max)({ref[0], ref[1], ref[2]}) - (std::min)({ref[0], ref[1], ref[2]}) > 40) return res;
    constexpr double kStep = 0.5, kReach = 15, kSide = 4;
    constexpr float kEdge = 42;
    struct Pt {
        V2d p;
        double a, b, near_; // along each kerb line from where they meet, and how far in from the nearer one
    };
    struct Cor {
        std::size_t i;
        V2d x, o; // where the kerb lines meet, and the way to the arc's centre
        double sn, tn, tmax;
        std::vector<Pt> pts;
    };
    std::vector<Cor> cs;
    for (std::size_t i = 0; i < n; ++i) {
        const auto &a = A[i], &b = A[(i + 1) % n];
        const V2d da{a.dir_x, a.dir_y}, db{b.dir_x, b.dir_y};
        double ang = std::atan2(cross(da, db), dot(da, db));
        if (ang < 0.6 || ang > 2.6) continue;
        const V2d pa = V2d{a.mouth_x + c.x, a.mouth_y + c.y} + right_of(da) * a.u_l, pb = V2d{b.mouth_x + c.x, b.mouth_y + c.y} + right_of(db) * b.u_r;
        const double den = cross(da, db);
        const double s = cross(pb - pa, db) / den, t = cross(pb - pa, da) / den; // pa + da s = pb + db t
        if (s > -1.5 || t > -1.5 || s < -40 || t < -40) continue;
        Cor k;
        k.i = i;
        k.x = pa + da * s;
        k.o = norm(da + db);
        k.sn = std::sin(ang / 2);
        k.tn = std::tan(ang / 2);
        k.tmax = (std::min)(-s, -t);
        for (double u = 0.25; u < kReach; u += kStep)
            for (double v = 0.25; v < kReach; v += kStep) {
                const double in = (std::min)(u, v) * std::sin(ang);
                k.pts.push_back({k.x + da * u + db * v, u, v, in});
            }
        cs.push_back(std::move(k));
    }
    if (cs.empty()) return res;
    double best_all = -1e18;
    for (int sx = -2; sx <= 2; ++sx)
        for (int sy = -2; sy <= 2; ++sy) {
            double sum = 0;
            std::vector<float> got(n, 0.f);
            for (const auto& k : cs) {
                std::vector<float> df(k.pts.size());
                for (std::size_t q = 0; q < k.pts.size(); ++q) {
                    const Rgb v = seen(k.pts[q].p + V2d{static_cast<double>(sx), static_cast<double>(sy)});
                    df[q] = (std::min)(2 * kEdge, std::fabs(v.r - ref[0]) + std::fabs(v.g - ref[1]) + std::fabs(v.b - ref[2])) - kEdge;
                }
                double top = -1e18, base = -1e18, side_mean = 0;
                float r_top = 0;
                for (const double R : {1.5, 2.5, 3.5, 5.0, 6.0, 7.0, 8.0, 9.5, 11.0, 13.0, 15.0, 18.0}) {
                    const double T = R / k.tn;
                    // (a neighbourhood corner that looks far rounder than usual is a drive or a shadow)
                    if (T > k.tmax + 0.5 || (usual < 6 && R > 8)) break;
                    const V2d o = k.x + k.o * (R / k.sn);
                    double sc = 0, side = 0;
                    int cnt = 0, ns = 0;
                    for (std::size_t q = 0; q < k.pts.size(); ++q) {
                        const auto& p = k.pts[q];
                        const double dd = len(p.p - o) - R;
                        if (p.a < T && p.b < T && dd > 0) {
                            sc -= df[q]; // road
                            ++cnt;
                        } else if (p.near_ < kSide || dd > -kSide) {
                            sc += df[q];
                            side += df[q];
                            ++cnt, ++ns;
                        }
                    }
                    if (!cnt || !ns) continue;
                    sc /= cnt;
                    if (sc > top) top = sc, r_top = static_cast<float>(R), side_mean = side / ns;
                    if (std::fabs(R - usual) < 0.6) base = sc;
                }
                if (top > 12 && side_mean > 12 && top > base + 0.8) got[k.i] = r_top;
                sum += (std::max)(top, 0.0);
            }
            sum -= 0.6 * std::hypot(sx, sy) * static_cast<double>(cs.size());
            if (sum > best_all) best_all = sum, out = got, res.shift = {static_cast<double>(sx), static_cast<double>(sy)};
        }
    for (const float r : out) res.told += r > 0;
    return res;
}

} // namespace omsi::routegen
