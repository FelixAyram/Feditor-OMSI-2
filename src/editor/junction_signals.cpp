// The traffic lights' timeline: phases from greens set by hand, and which movements may not be green together.
#include "omsi/junction_gen.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::editor {

std::vector<std::pair<int, float>> junction_phases(const std::vector<std::pair<float, float>>& greens, float cycle, float red_yellow,
                                                   float yellow) {
    std::vector<std::pair<int, float>> out;
    if (cycle <= 0.1f) return out;
    const auto wrap = [&](float t) {
        t = std::fmod(t, cycle);
        return t < 0.f ? t + cycle : t;
    };
    std::vector<float> cut{0.f, cycle};
    for (const auto& [s, len] : greens) {
        if (len >= cycle - 1e-3f) return {{6, cycle}};
        for (const float t : {s - red_yellow, s, s + len, s + len + yellow}) cut.push_back(wrap(t));
    }
    std::sort(cut.begin(), cut.end());
    for (std::size_t i = 0; i + 1 < cut.size(); ++i) {
        const float d = cut[i + 1] - cut[i];
        if (d < 1e-3f) continue;
        const float t = 0.5f * (cut[i] + cut[i + 1]);
        int ph = 0;
        for (const auto& [s, len] : greens) {
            const float q = wrap(t - s);
            if (q < len) {
                ph = 6;
                break;
            }
            if (q < len + yellow) ph = 9;
            else if (ph != 9 && cycle - q < red_yellow) ph = 3;
        }
        if (!out.empty() && out.back().first == ph) out.back().second += d;
        else out.push_back({ph, d});
    }
    return out;
}

std::vector<std::pair<float, float>> junction_greens(const JunctionSignalLight& l, float cycle) {
    std::vector<std::pair<float, float>> out;
    float t = 0.f;
    for (const auto& [ph, d] : l.phases) {
        if (ph == 6) {
            if (!out.empty() && std::fabs(out.back().first + out.back().second - t) < 1e-3f) out.back().second += d;
            else out.push_back({t, d});
        }
        t += d;
    }
    // (one that runs over the cycle's end: a single green)
    if (out.size() > 1 && out.front().first < 1e-3f && out.back().first + out.back().second > cycle - 0.05f) {
        out.back().second += out.front().second;
        out.erase(out.begin());
    }
    return out;
}

namespace {

struct Line {
    int key = -1; // arm * 3 + move
    std::int32_t to_spline = 0;
    int to_sli = -1;
    std::vector<std::pair<float, float>> p;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};

std::vector<Line> car_lines(const JunctionResult& r) {
    std::vector<Line> out;
    bool open = false;
    for (const auto& p : r.paths) {
        if (p.typ != 0 || p.from_arm < 0 || p.move < 0 || p.move > 2) {
            open = false;
            continue;
        }
        if (p.first || !open) {
            out.push_back({});
            out.back().key = p.from_arm * 3 + p.move;
            out.back().to_spline = p.to_spline;
            out.back().to_sli = p.to_sli;
            open = true;
        }
        auto& l = out.back();
        const int n = (std::max)(1, static_cast<int>(std::ceil(p.length / (p.radius == 0.f ? 50.f : 1.5f))));
        const float h = p.heading_deg * 0.0174532925f;
        for (int i = l.p.empty() ? 0 : 1; i <= n; ++i) {
            const float s = p.length * static_cast<float>(i) / static_cast<float>(n);
            float x = p.x, y = p.y;
            if (p.radius == 0.f) {
                x += std::sin(h) * s;
                y += std::cos(h) * s;
            } else { // (> 0 turns right)
                const float a = h + s / p.radius;
                x += p.radius * (std::cos(h) - std::cos(a));
                y += p.radius * (std::sin(a) - std::sin(h));
            }
            l.p.push_back({x, y});
            l.x0 = (std::min)(l.x0, x), l.x1 = (std::max)(l.x1, x);
            l.y0 = (std::min)(l.y0, y), l.y1 = (std::max)(l.y1, y);
        }
    }
    return out;
}

bool meet(const Line& a, const Line& b) {
    if (a.to_spline == b.to_spline && a.to_sli == b.to_sli) return true; // (into the same lane)
    if (a.x1 < b.x0 || b.x1 < a.x0 || a.y1 < b.y0 || b.y1 < a.y0) return false;
    const auto side = [](const auto& p, const auto& q, const auto& t) {
        return (q.first - p.first) * (t.second - p.second) - (q.second - p.second) * (t.first - p.first);
    };
    for (std::size_t i = 0; i + 1 < a.p.size(); ++i)
        for (std::size_t j = 0; j + 1 < b.p.size(); ++j) {
            const float s0 = side(a.p[i], a.p[i + 1], b.p[j]), s1 = side(a.p[i], a.p[i + 1], b.p[j + 1]);
            if (s0 * s1 >= 0.f) continue;
            const float t0 = side(b.p[j], b.p[j + 1], a.p[i]), t1 = side(b.p[j], b.p[j + 1], a.p[i + 1]);
            if (t0 * t1 < 0.f) return true;
        }
    return false;
}

} // namespace

void junction_move_cross(JunctionResult& r) {
    const int m = static_cast<int>(r.arms.size()) * 3;
    if (static_cast<int>(r.move_cross.size()) == m * m) return;
    r.move_cross.assign(static_cast<std::size_t>(m * m), 0);
    const auto ln = car_lines(r);
    for (std::size_t i = 0; i < ln.size(); ++i)
        for (std::size_t j = i + 1; j < ln.size(); ++j) {
            const int a = ln[i].key, b = ln[j].key;
            if (a / 3 == b / 3 || a >= m || b >= m || r.move_cross[static_cast<std::size_t>(a * m + b)]) continue;
            if (meet(ln[i], ln[j])) r.move_cross[static_cast<std::size_t>(a * m + b)] = r.move_cross[static_cast<std::size_t>(b * m + a)] = 1;
        }
}

void junction_find_clashes(JunctionResult& r) {
    auto& S = r.signals;
    S.clashes.clear();
    const int n = static_cast<int>(r.arms.size()), m = n * 3;
    if (n < 2 || S.cycle <= 0.f) return;
    if (std::none_of(S.lights.begin(), S.lights.end(), [](const auto& l) { return l.manual; })) return; // (the plan has none)
    junction_move_cross(r);
    const auto has_arrow = [&](int arm) {
        return std::any_of(S.lights.begin(), S.lights.end(), [&](const auto& l) { return l.kind == 1 && l.arm == arm; });
    };
    const auto moves_meet = [&](const JunctionSignalLight& a, const JunctionSignalLight& b) {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                if (a.kind == 1 ? i != 2 : i == 2 && has_arrow(a.arm)) continue;
                if (b.kind == 1 ? j != 2 : j == 2 && has_arrow(b.arm)) continue;
                if (r.move_cross[static_cast<std::size_t>((a.arm * 3 + i) * m + b.arm * 3 + j)]) return true;
            }
        return false;
    };
    for (std::size_t i = 0; i < S.lights.size(); ++i)
        for (std::size_t j = i + 1; j < S.lights.size(); ++j) {
            const auto *a = &S.lights[i], *b = &S.lights[j];
            if (!a->manual && !b->manual) continue;
            if ((a->kind == 2 && b->kind == 2) || a->kind == 3 || b->kind == 3) continue; // (a bus light goes with its road's)
            if (a->arm < 0 || b->arm < 0 || a->arm >= n || b->arm >= n) continue;
            bool bad = false;
            if (a->kind == 2 || b->kind == 2) {
                if (a->kind != 2) std::swap(a, b); // (a: the walkers)
                bad = a->arm == b->arm;            // the road they cross comes in
                if (!bad && b->kind == 1)          // an arrow into that road
                    for (const auto& p : r.paths)
                        bad |= p.typ == 0 && p.from_arm == b->arm && p.move == 2 && p.to_spline == r.arms[static_cast<std::size_t>(a->arm)].spline_id;
            } else if (a->arm != b->arm) {
                const auto &A = r.arms[static_cast<std::size_t>(a->arm)], &B = r.arms[static_cast<std::size_t>(b->arm)];
                // (two facing roads: who turns across gives way, as in the automatic plan)
                if (a->kind == 0 && b->kind == 0 && A.dir_x * B.dir_x + A.dir_y * B.dir_y < -0.85f) continue;
                bad = moves_meet(*a, *b);
            }
            if (!bad) continue;
            float both = 0.f;
            for (const auto& [s, l] : junction_greens(*a, S.cycle))
                for (const auto& [t, k] : junction_greens(*b, S.cycle))
                    for (const float o : {-S.cycle, 0.f, S.cycle}) both += (std::max)(0.f, (std::min)(s + l, t + k + o) - (std::max)(s, t + o));
            if (both > 0.05f) S.clashes.push_back({static_cast<int>(a - S.lights.data()), static_cast<int>(b - S.lights.data()), both});
        }
}

} // namespace omsi::editor
