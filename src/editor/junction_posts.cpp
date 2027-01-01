#include "editor/junction_posts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <unordered_map>

namespace omsi::editor {

namespace {
constexpr float kPi = 3.14159265358979f, kPass = 1.2f, kPole = 0.07f, kMostArm = 9.5f;

float heading(float dx, float dy) {
    const float h = std::atan2(dx, dy) * (180.f / kPi);
    return h < 0.f ? h + 360.f : h;
}

// What lies on top at a place: the crossing's own mesh, and past its mouths the roads as they come in.
class Ground {
public:
    enum Top : int { none = -1, road = 0, walk = 1, ramp = 2 }; // (ramp: where the kerb comes down for who crosses)
    explicit Ground(const JunctionResult& r) : r_(r) {
        const auto& v = r.mesh.vertices;
        for (std::size_t i = 0; i < r.mesh.triangles.size(); ++i) {
            const auto& t = r.mesh.triangles[i];
            const auto &a = v[t.i0].position, &b = v[t.i1].position, &c = v[t.i2].position;
            if (std::fabs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) < 1e-6f) continue;
            const int x0 = cell((std::min)({a[0], b[0], c[0]})), x1 = cell((std::max)({a[0], b[0], c[0]}));
            const int y0 = cell((std::min)({a[1], b[1], c[1]})), y1 = cell((std::max)({a[1], b[1], c[1]}));
            for (int x = x0; x <= x1; ++x)
                for (int y = y0; y <= y1; ++y) at_[key(x, y)].push_back(static_cast<std::uint32_t>(i));
        }
        for (const auto& m : r.materials) {
            const auto& g = m.generated;
            kind_.push_back(g.empty() || g == "grass" || g == "kerbyellow" ? walk : g == "rampa" || g.starts_with("tactile") ? ramp : road);
        }
        if (!kind_.empty()) kind_[0] = road; // (the asphalt)
    }
    [[nodiscard]] int at(float x, float y, float* z = nullptr) const {
        const float px = x - r_.cx, py = y - r_.cy;
        float top = -1e9f;
        int is = none;
        if (const auto it = at_.find(key(cell(px), cell(py))); it != at_.end())
            for (const auto i : it->second) {
                const auto& t = r_.mesh.triangles[i];
                const auto &a = r_.mesh.vertices[t.i0].position, &b = r_.mesh.vertices[t.i1].position, &c = r_.mesh.vertices[t.i2].position;
                const float ar = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
                const float u = ((b[0] - px) * (c[1] - py) - (b[1] - py) * (c[0] - px)) / ar, w = ((c[0] - px) * (a[1] - py) - (c[1] - py) * (a[0] - px)) / ar;
                if (u < 0.f || w < 0.f || u + w > 1.f) continue;
                const float h = u * a[2] + w * b[2] + (1.f - u - w) * c[2];
                if (h <= top) continue;
                top = h, is = t.material < kind_.size() ? kind_[t.material] : walk;
            }
        if (is != none) {
            if (z) *z = r_.cz + top;
            return is;
        }
        for (const auto& a : r_.arms) {
            const float dx = x - a.mouth_x, dy = y - a.mouth_y, al = dx * a.dir_x + dy * a.dir_y, u = dx * a.dir_y - dy * a.dir_x;
            if (al < -0.05f || al > 25.f) continue;
            const bool mid = a.median && u > a.med_l && u < a.med_r;
            if (u > a.u_l && u < a.u_r && !mid) return road;
            const bool left = u <= a.u_l && u > a.u_l - (std::max)(a.sidewalk_left, a.u_l - a.side_l), right = u >= a.u_r && u < a.u_r + (std::max)(a.sidewalk_right, a.side_r - a.u_r);
            if (!mid && !left && !right) continue;
            if (z) *z = mid ? a.med_z : left ? a.z_l : a.z_r;
            is = walk;
        }
        return is;
    }
    [[nodiscard]] bool dry(float x, float y, float r) const { // no asphalt within r
        for (const auto& [ox, oy] : {std::pair{0.f, 0.f}, std::pair{r, 0.f}, std::pair{-r, 0.f}, std::pair{0.f, r}, std::pair{0.f, -r}})
            if (at(x + ox, y + oy) == road) return false;
        return true;
    }

private:
    static int cell(float v) { return static_cast<int>(std::floor(v * 0.5f)); }
    static std::int64_t key(int x, int y) { return static_cast<std::int64_t>(x) << 32 ^ static_cast<std::uint32_t>(y); }
    const JunctionResult& r_;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> at_;
    std::vector<int> kind_; // by material
};

struct Spot {
    float x = 0.f, y = 0.f, z = 0.f;
};
} // namespace

float post_off(float walk) {
    if (walk >= 0.6f + kPole + kPass) return 0.6f;
    if (walk >= 0.35f + kPole + kPass) return walk - kPass - kPole;
    return walk >= 1.f ? walk - 0.22f : 0.35f;
}

float post_depth(float stop, float zebra) { return zebra > 0.f ? (std::max)(stop + 0.5f, zebra - 0.35f) : stop + 2.f; }

std::vector<float> heads_over(std::vector<float> lanes, bool every) {
    std::sort(lanes.begin(), lanes.end());
    std::erase_if(lanes, [](float d) { return d < 1.4f; }); // (right above the post)
    if (lanes.empty()) return {};
    if (!every) { // one for two or three lanes, over their middle; two from four on
        const std::size_t n = lanes.size();
        if (n == 1) lanes = {lanes[0]};
        else if (n == 2) lanes = {(lanes[0] + lanes[1]) * 0.5f};
        else if (n == 3) lanes = {lanes[1]};
        else lanes = {(lanes[0] + lanes[1]) * 0.5f, (lanes[n - 2] + lanes[n - 1]) * 0.5f};
    }
    std::vector<float> out;
    for (const float d : lanes)
        if (d <= kMostArm) out.push_back(d);
    if (out.empty()) out.push_back(kMostArm);
    return out;
}

void stand_signal_posts(JunctionResult& r, const JunctionSignalParams& sp) {
    const auto& at = sp.place;
    const int n = static_cast<int>(r.arms.size());
    std::vector<int> road(static_cast<std::size_t>(n), -1), turn = road, ped = road;
    for (std::size_t i = 0; i < r.signals.lights.size(); ++i)
        if (const auto& l = r.signals.lights[i]; l.arm >= 0 && l.arm < n && l.kind < 3) (l.kind == 0 ? road : l.kind == 1 ? turn : ped)[static_cast<std::size_t>(l.arm)] = static_cast<int>(i);
    std::vector<JunctionPole> bus, P;
    for (auto& p : r.signals.poles)
        if (p.kind == 3) bus.push_back(p);
    r.signals.dark = 0;
    const Ground ground(r);
    const auto arm = [&](int a) -> const JunctionArmInfo& { return r.arms[static_cast<std::size_t>(a)]; };
    // u: to the right of the way out, dep: in from the mouth
    const auto world = [](const JunctionArmInfo& a, float u, float dep) { return Spot{a.mouth_x + a.dir_y * u - a.dir_x * dep, a.mouth_y - a.dir_x * u - a.dir_y * dep, 0.f}; };
    const auto across = [](const JunctionArmInfo& a, float x, float y) { return (x - a.mouth_x) * a.dir_y - (y - a.mouth_y) * a.dir_x; };
    const auto zebra_from = [](const JunctionArmInfo& a, float s) { // where its zebra starts, at that kerb
        if (a.zebra_dep <= 0.f) return 0.f;
        return (std::max)(0.3f, (s > 0.f ? a.zebra_dr : a.zebra_dl) - (std::min)(a.zebra_half, 4.f));
    };
    // a free place for a post behind the kerb on side s of a road, that far in
    const auto stand = [&](const JunctionArmInfo& a, float s, float dep) -> std::optional<Spot> {
        const float edge = s > 0.f ? a.u_r : a.u_l;
        float u = edge - s * 1.2f;
        const auto top = [&](float q) { const Spot w = world(a, q, dep); return ground.at(w.x, w.y); };
        if (top(u) != Ground::road) return {};
        while (top(u) == Ground::road) // (the kerb may lie back there: a corner begins)
            if (u += s * 0.05f; std::fabs(u - edge) > 1.9f) return {};
        float wide = 0.f;
        while (wide < 4.f && top(u + s * (wide + 0.05f)) > 0) wide += 0.05f;
        const float off = wide < 0.3f ? 0.6f : post_off(wide);
        Spot q = world(a, u + s * off, dep);
        if (!ground.dry(q.x, q.y, 0.18f)) return {};
        q.z = s > 0.f ? a.z_r : a.z_l;
        (void)ground.at(q.x, q.y, &q.z);
        return q;
    };
    const auto by = [&](const Spot& q, float within) { // a post there already
        int best = -1;
        for (std::size_t i = 0; i < P.size(); ++i)
            if (const float d = std::hypot(P[i].x - q.x, P[i].y - q.y); P[i].host < 0 && d < within && std::fabs(P[i].z - q.z) < 0.35f) within = d, best = static_cast<int>(i);
        return best;
    };
    const auto same_light = [&](int a, int b) { // green and red together
        if (a == b) return true;
        const auto &x = r.signals.lights[static_cast<std::size_t>(a)].phases, &y = r.signals.lights[static_cast<std::size_t>(b)].phases;
        return std::equal(x.begin(), x.end(), y.begin(), y.end(), [](const auto& p, const auto& q) { return p.first == q.first && std::fabs(p.second - q.second) < 0.6f; });
    };
    // on post h: a head that looks nearly as road a's would, its light the same or not
    const auto looks_so = [&](int h, int a, bool same) {
        const float want = heading(arm(a).dir_x, arm(a).dir_y);
        for (std::size_t i = 0; i < P.size(); ++i)
            if ((static_cast<int>(i) == h || P[i].host == h) && P[i].kind == 0 && std::fabs(std::remainder(P[i].heading_deg - want, 360.f)) < 45.f &&
                same_light(P[i].light, road[static_cast<std::size_t>(a)]) == same)
                return true;
        return false;
    };
    // no place for another post: a bus lane's own stands there, or one whose head would hang inside that of road a, with other times
    // (two streets that come in side by side; a < 0: only the first)
    const auto crowded = [&](int a, const Spot& q) {
        for (const auto& b : bus)
            if (std::hypot(b.x - q.x, b.y - q.y) < 1.f) return true;
        const int h = a >= 0 ? by(q, 1.f) : -1;
        return h >= 0 && looks_so(h, a, false);
    };
    const auto first_of = [&](const JunctionArmInfo& a, float s, std::initializer_list<float> deps, int who) -> std::optional<Spot> {
        for (int pass = 0; pass < 3; ++pass) // (free and off the ramps; free; any: a street's light has to be somewhere)
            for (const float d : deps)
                if (const auto q = stand(a, s, d); q && ((pass > 1 && who >= 0) || !crowded(who, *q)) && (pass > 0 || ground.at(q->x, q->y) != Ground::ramp)) return q;
        return {};
    };
    // the heads over road a's lanes on an arm from a post at q
    const auto reach = [&](int a, JunctionPole& p) {
        const auto& ai = arm(a);
        float in = 0.f, out = 0.f;
        int ni = 0, no = 0;
        for (const auto& l : ai.lanes)
            if (l.typ == 0 && l.in != l.out) (l.in ? in : out) += l.lateral, ++(l.in ? ni : no);
        // (a lane's place is the .sli's: which way that is seen looking out)
        const float k = ni > 0 && no > 0 ? ((in / static_cast<float>(ni) - out / static_cast<float>(no)) * ai.in_side > 0.f ? 1.f : -1.f) : 1.f;
        const float post = across(ai, p.x, p.y);
        std::vector<float> d[2];
        for (const auto& l : ai.lanes)
            if (l.typ == 0 && l.in && !l.closed && !l.bus) d[l.lateral * k > post].push_back(std::fabs(l.lateral * k - post));
        const bool right = d[1].size() >= d[0].size();
        p.over = heads_over(std::move(d[right ? 1 : 0]), at.per_lane);
        if (!p.over.empty()) p.beam = 2, p.beam_left = !right;
    };
    const auto pole = [&](int a, const Spot& q, int place) {
        JunctionPole p;
        p.kind = 0, p.light = road[static_cast<std::size_t>(a)], p.arm = a, p.place = place;
        p.x = q.x, p.y = q.y, p.z = q.z, p.head_h = kHeadHigh;
        p.heading_deg = heading(arm(a).dir_x, arm(a).dir_y);
        return p;
    };
    std::vector<char> seen(static_cast<std::size_t>(n), 0); // (its light is another's, that looks the same way)
    const auto put = [&](JunctionPole p) { // (two posts within a metre are one; the same light twice there is once enough) -> its post
        const int h = by({p.x, p.y, p.z}, 1.f);
        if (h >= 0) {
            if (looks_so(h, p.arm, true)) {
                seen[static_cast<std::size_t>(p.arm)] = 1;
                return h;
            }
            const auto& o = P[static_cast<std::size_t>(h)];
            p.host = h, p.x = o.x, p.y = o.y, p.z = o.z, p.over.clear(), p.beam = 0;
        }
        P.push_back(std::move(p));
        return h >= 0 ? h : static_cast<int>(P.size()) - 1;
    };
    const auto near_of = [&](int a, float s) -> std::optional<Spot> { // at the stop line; far from it only where nothing else is free
        const auto& ai = arm(a);
        const float stop = ai.stop_dep > 0.f ? ai.stop_dep : 0.45f, d = post_depth(stop, zebra_from(ai, s));
        // (past the line first, were it on the edge of the ramp that begins right behind it: before the line nobody who stops there sees it)
        for (const bool dipped : {false, true})
            for (const float dep : {d, (std::max)(stop + 0.4f, d - 0.5f), d + 0.4f, stop + 0.4f})
                if (const auto q = stand(ai, s, dipped && dep == d ? stop + 0.4f : dep); q && !crowded(a, *q) && (dipped || ground.at(q->x, q->y) != Ground::ramp)) return q;
        return first_of(ai, s, {d, (std::max)(stop + 0.4f, d - 0.5f), d + 0.4f, stop + 0.4f, 0.f, -0.8f, -1.6f, -3.f, -5.f}, a);
    };
    // the road's other side: its other kerb, or the median its lanes run along
    const auto beside = [&](int a) -> std::optional<Spot> {
        const auto& ai = arm(a);
        const float s = ai.in_side > 0.f ? 1.f : -1.f, stop = ai.stop_dep > 0.f ? ai.stop_dep : 0.45f;
        if (!ai.median) return near_of(a, -s);
        if (ai.med_r - ai.med_l < 0.9f) return {};
        const float u = s > 0.f ? ai.med_r - (std::min)(0.5f, 0.5f * (ai.med_r - ai.med_l)) : ai.med_l + (std::min)(0.5f, 0.5f * (ai.med_r - ai.med_l));
        const float d = post_depth(stop, zebra_from(ai, s));
        for (const float dep : {d, stop + 0.4f, 0.f, -0.8f, -2.f}) {
            Spot q = world(ai, u, dep);
            if (ground.at(q.x, q.y, &q.z) > 0 && ground.dry(q.x, q.y, 0.18f) && !crowded(a, q)) return q;
        }
        return {};
    };
    // one half of a street with a median: another road beside it goes the other way
    const auto divided = [&](int a) {
        const auto& ai = arm(a);
        if (ai.lanes_out > 0) return false;
        for (int b = 0; b < n; ++b) {
            const auto& bi = arm(b);
            if (b == a || bi.lanes_in > 0 || bi.lanes_out == 0 || ai.dir_x * bi.dir_x + ai.dir_y * bi.dir_y < 0.94f) continue;
            const float off = across(ai, bi.mouth_x, bi.mouth_y) * (ai.in_side > 0.f ? -1.f : 1.f); // (on its inner side)
            if (off > 0.f && off < 0.5f * (ai.road_width + bi.road_width) + 16.f) return true;
        }
        return false;
    };

    std::vector<int> near_post(static_cast<std::size_t>(n), -1);
    const auto near_put = [&](int a) {
        const auto& ai = arm(a);
        const float s = ai.in_side > 0.f ? 1.f : -1.f;
        if (const auto q = near_of(a, s)) {
            auto p = pole(a, *q, 1);
            if (at.arm_lanes > 0 && !at.arm_far && ai.lanes_in >= at.arm_lanes) reach(a, p);
            near_post[static_cast<std::size_t>(a)] = put(std::move(p));
        }
    };
    if (at.near_side || at.beyond == 2)
        for (int a = 0; a < n; ++a)
            if (road[static_cast<std::size_t>(a)] >= 0) near_put(a);

    std::vector<char> ahead(static_cast<std::size_t>(n), 0); // (its light is seen past the crossing)
    for (int a = 0; a < n && at.beyond > 0; ++a) {
        const auto& ai = arm(a);
        if (road[static_cast<std::size_t>(a)] < 0 || ai.lanes_in < at.far_lanes) continue;
        const auto along = [&](const Spot& q) { return -((q.x - ai.mouth_x) * ai.dir_x + (q.y - ai.mouth_y) * ai.dir_y); };
        // the road across, if there is one: straight ahead, its mouth beside this one's line
        int o = -1;
        float bd = -0.8f, bo = 1e9f;
        for (int b = 0; b < n; ++b) {
            const auto& bi = arm(b);
            const float d = ai.dir_x * bi.dir_x + ai.dir_y * bi.dir_y;
            if (b == a || (at.beyond == 1 && bi.lanes_out == 0) || d > -0.8f) continue;
            const float off = std::fabs(across(ai, bi.mouth_x, bi.mouth_y));
            if (off < bo - 1.f || (off < bo + 1.f && d < bd)) o = b, bd = d, bo = off;
        }
        std::optional<Spot> q;
        if (o >= 0 && at.beyond == 2 && near_post[static_cast<std::size_t>(o)] >= 0) { // Britain: on the post the opposite traffic stops at
            const int h = near_post[static_cast<std::size_t>(o)];
            const auto host = P[static_cast<std::size_t>(h)];
            if (const float d = along({host.x, host.y, host.z}); d > 6.f && d <= at.far_most) {
                auto p = pole(a, {host.x, host.y, host.z}, 4);
                p.host = h;
                P.push_back(std::move(p));
                ahead[static_cast<std::size_t>(a)] = 1;
                continue;
            }
        } else if (o >= 0) {
            const auto& oi = arm(o);
            const float s = (oi.in_side > 0.f ? 1.f : -1.f) * (at.beyond == 2 ? 1.f : -1.f), z = zebra_from(oi, s);
            q = first_of(oi, s, {z > 0.f ? z - 0.35f : 0.6f, 0.f, -0.8f, -1.6f, -3.f}, a);
        } else { // it ends here: on the sidewalk they look at
            const float s = ai.in_side > 0.f ? 1.f : -1.f;
            const float lane = (s > 0.f ? ai.u_r : ai.u_l) * (ai.lanes_out > 0 ? 0.5f : 0.f) + (ai.lanes_out > 0 ? 0.f : 0.5f * (ai.u_l + ai.u_r));
            for (const float u : {lane, lane - s * 2.5f, lane + s * 2.5f}) {
                bool was = false;
                for (float d = 1.f; d < 60.f && !q; d += 0.2f) {
                    const Spot w = world(ai, u, d);
                    const int t = ground.at(w.x, w.y);
                    if (t < 0 && was) break;
                    was |= t == Ground::road;
                    if (!was || t <= 0) continue;
                    const Spot past = world(ai, u, d + 2.2f);
                    if (ground.at(past.x, past.y) == Ground::road) continue; // (an island: on over it)
                    float wide = 0.f;
                    while (wide < 4.f) {
                        const Spot e = world(ai, u, d + wide + 0.05f);
                        if (ground.at(e.x, e.y) <= 0) break;
                        wide += 0.05f;
                    }
                    Spot e = world(ai, u, d + post_off(wide));
                    if (ground.at(e.x, e.y, &e.z) > 0 && ground.dry(e.x, e.y, 0.18f) && !crowded(a, e)) q = e;
                    break;
                }
                if (q) break;
            }
        }
        if (q && (along(*q) > at.far_most || along(*q) < 6.f)) q.reset();
        if (!q) continue;
        auto p = pole(a, *q, 3);
        if (at.arm_lanes > 0 && at.arm_far && ai.lanes_in >= at.arm_lanes) reach(a, p);
        // (an avenue's halves and its bus lanes: one head there says it for all that look the same way)
        const auto same = std::find_if(P.begin(), P.end(), [&](const JunctionPole& w) { return w.place >= 3 && std::hypot(w.x - p.x, w.y - p.y) < 2.f && std::fabs(std::remainder(w.heading_deg - p.heading_deg, 360.f)) < 30.f && same_light(w.light, p.light); });
        ahead[static_cast<std::size_t>(a)] = 1;
        if (same == P.end()) put(std::move(p));
        else seen[static_cast<std::size_t>(a)] = 1;
    }
    for (int a = 0; a < n; ++a) {
        const auto i = static_cast<std::size_t>(a);
        if (road[i] < 0) continue;
        const auto& ai = arm(a);
        const bool wide = at.both_lanes > 0 && ((ai.lanes_out == 0 && ai.lanes_in >= at.both_lanes) || ((ai.median || divided(a)) && ai.lanes_in * 2 >= at.both_lanes));
        // (nothing past the crossing though there should be: the road's other side)
        if (wide || (at.beyond > 0 && !ahead[i] && ai.lanes_in >= at.far_lanes))
            if (const auto q = beside(a)) put(pole(a, *q, 2));
        if (!at.near_side && !ahead[i] && near_post[i] < 0) near_put(a);
        if (!seen[i] && std::none_of(P.begin(), P.end(), [&](const JunctionPole& p) { return p.kind == 0 && p.light == road[i]; })) ++r.signals.dark;
        // a turn arrow: on the post at the stop line
        if (turn[i] >= 0)
            for (auto& p : P)
                if (p.arm == a && p.kind == 0 && p.over_light < 0 && (p.place == 1 || p.place == 2)) {
                    p.over_light = turn[i];
                    break;
                }
    }
    // who crosses: at both ends of the zebra, off its band, on the post that is there already if there is one
    for (int a = 0; a < n; ++a) {
        const auto i = static_cast<std::size_t>(a);
        if (ped[i] < 0) continue;
        const auto& ai = arm(a);
        const auto walker = [&](Spot q, float s) {
            JunctionPole p;
            p.kind = 2, p.light = ped[i], p.arm = a, p.head_h = kWalkerHigh;
            p.heading_deg = heading(-ai.dir_y * s, ai.dir_x * s);
            if (const int h = by(q, 1.6f); h >= 0) {
                p.host = h;
                const auto& o = P[static_cast<std::size_t>(h)];
                p.x = o.x, p.y = o.y, p.z = o.z;
            } else {
                p.x = q.x, p.y = q.y, p.z = q.z;
            }
            P.push_back(p);
        };
        for (const float s : {-1.f, 1.f}) {
            const float z = zebra_from(ai, s), end = z + 2.f * (std::min)(ai.zebra_half, 4.f);
            if (const auto q = first_of(ai, s, {(std::max)(0.3f, z - 0.35f), end + 0.35f, (std::max)(0.1f, z - 0.9f), end + 0.8f, z + 0.5f, 0.f}, -1)) walker(*q, s);
        }
        if (ai.median) // on the median, both ways: who waits halfway sees his light
            for (const float s : {-1.f, 1.f}) {
                const float half = 0.5f * (ai.med_r - ai.med_l), u = s < 0.f ? ai.med_l + (std::min)(0.45f, half) : ai.med_r - (std::min)(0.45f, half);
                for (const float d : {zebra_from(ai, 1.f) - 0.35f, zebra_from(ai, 1.f) + 2.f * ai.zebra_half + 0.35f}) {
                    Spot q = world(ai, u, d);
                    if (ground.at(q.x, q.y, &q.z) <= 0 || !ground.dry(q.x, q.y, 0.15f) || crowded(-1, q)) continue;
                    walker(q, -s);
                    break;
                }
            }
    }
    P.insert(P.end(), bus.begin(), bus.end());
    r.signals.poles = std::move(P);
}

} // namespace omsi::editor
