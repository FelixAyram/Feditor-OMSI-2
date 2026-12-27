    // ===== The autopilot's way round the traffic =============================================================
    // (included by mod_omsi_bus.inc.cpp before the autopilot.) Eight times a second it drives its next metres in
    // thought, with all of the body and the very steering it drives with: along the route first, then beside it, as
    // far to each side as the lanes that go its way reach. It takes the nearest way that touches nobody. Stuck
    // before somebody it toots twice (the traffic makes room for that: openOMSI make_way.rs, two_wheels.rs), and
    // backs up as far as it takes to get round. It never goes over to the lanes that come towards it.
    // The numbers were tried out in a simulation: standing queues, motorbikes on the line, bends, corners.
    struct DodgeBody {
        float x = 0.f, y = 0.f, fx = 0.f, fy = 1.f; // its middle and which way it points
        float hl = 0.f, hw = 0.f, v = 0.f;          // half length and width, speed along it (m/s)
    };
    // The bus from the point it turns about, which lies `rot` ahead of its origin; its tightest curve (1/m).
    struct DodgeRig {
        float front = 9.f, rear = 4.f, half_w = 1.25f, rot = 0.f, tight = 0.13f;
    };
    // The route and, at each point, how far the road that goes its way reaches to the left and right of it.
    struct DodgeWay {
        const std::vector<std::array<float, 3>>& p;
        const std::vector<std::array<float, 2>>& edge;
    };
    struct DodgePose {
        float x = 0.f, y = 0.f, h = 0.f;
    };
    struct DodgeFind {
        float off = 0.f, look = 0.f, margin = 0.f, free = 0.f;
        int who = -1;
    };
    struct BusDodge {
        float off = 0.f, look = 0.f, margin = 0.45f; // what it drives now: metres beside the route (+ right), ...
        float free = 1e9f, who_v = 0.f;              // free that far; how fast whom it meets there goes
        int kind = 0;                                // that one goes our way 1, towards us -1, across 0
        bool blocked = false, wide = false, flip = false;
        float think = 0.f, wait = 0.f;  // s to the next look; s stood before somebody
        float toot = 0.f, toot_t = -1.f; // s to the next toots; s into them
        int phase = 0;                  // 0 drives, 1 shifts to reverse, 2 backs up, 3 shifts to drive
        int gear_step = 0, back_n = 0, backs = 0;
        float phase_t = 0.f, back = 0.f, gone = 0.f, fwd = 0.f, rest = 0.f;
        float lx = 0.f, ly = 0.f;
        bool seen = false;
    };
    struct DodgeOrder {
        float vmax = 1e9f;              // at most (km/h)
        float off = 0.f, look = 0.f;    // look 0: as ever
        int gear = 1;                   // 1 drives, 0 stands on the brake, -1 backs up
        bool traffic = false;           // that speed is because of somebody
    };
    // What it holds down of the bus: let go of when the autopilot is switched off in the middle of it.
    struct DodgeKeys {
        OoBus* of = nullptr;
        bool horn = false, reverse = false;
        int step = 0;
        float t = 0.f;
    } dodge_keys;

    // Metres between two boxes across their widest gap (negative: how deep they are in each other).
    const auto dodge_sep = [](const DodgeBody& a, const DodgeBody& b) -> float {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float c = std::fabs(a.fx * b.fx + a.fy * b.fy), s = std::fabs(a.fx * b.fy - a.fy * b.fx);
        const float al = std::fabs(dx * a.fx + dy * a.fy) - a.hl - b.hl * c - b.hw * s;
        const float aw = std::fabs(dx * a.fy - dy * a.fx) - a.hw - b.hl * s - b.hw * c;
        const float bl = std::fabs(dx * b.fx + dy * b.fy) - b.hl - a.hl * c - a.hw * s;
        const float bw = std::fabs(dx * b.fy - dy * b.fx) - b.hw - a.hl * s - a.hw * c;
        return (std::max)((std::max)(al, aw), (std::max)(bl, bw));
    };
    // The bus's body with its origin at `q`, grown by `more` metres backwards.
    const auto dodge_body = [](const DodgeRig& r, const DodgePose& q, float more) -> DodgeBody {
        const float fx = std::sin(q.h), fy = std::cos(q.h), m = r.rot + (r.front - r.rear - more) * 0.5f;
        return DodgeBody{q.x + fx * m, q.y + fy * m, fx, fy, (r.front + r.rear + more) * 0.5f, r.half_w, 0.f};
    };
    // How far the middle of the bus may go to each side of route point `t`.
    const auto dodge_room = [](const DodgeWay& w, float half_w, std::size_t t) -> std::array<float, 2> {
        const std::array<float, 2> e = t < w.edge.size() ? w.edge[t] : std::array<float, 2>{1.5f, 1.5f};
        return {(std::max)(e[0] - half_w, 0.f), (std::max)(e[1] - half_w, 0.f)};
    };
    // Where the wheels point: at the route `look` metres on from point `i`, `off` metres beside it (point `t`, at x, y).
    const auto dodge_aim = [dodge_room](const DodgeWay& w, float half_w, std::size_t i, float off, float look, std::size_t& t,
                                        float& x, float& y) {
        t = i;
        for (float acc = 0.f; t + 1 < w.p.size() && acc < look; ++t)
            acc += std::hypot(w.p[t + 1][0] - w.p[t][0], w.p[t + 1][1] - w.p[t][1]);
        x = w.p[t][0];
        y = w.p[t][1];
        if (off == 0.f) return;
        // (over a joint, where two points may lie on each other, a longer piece tells the direction)
        const std::size_t t0 = t >= 2 ? t - 2 : 0;
        const float dx = w.p[t][0] - w.p[t0][0], dy = w.p[t][1] - w.p[t0][1], n = (std::max)(std::hypot(dx, dy), 1e-3f);
        const auto room = dodge_room(w, half_w, t);
        const float o = std::clamp(off, -room[0], room[1]);
        x += dy / n * o;
        y -= dx / n * o;
    };
    // Drives on in thought from `q` (nearest route point `i`): metres until it comes within `margin` of one of the
    // first `n` bodies (1e9: not within `reach`), and of which.
    const auto dodge_try = [dodge_sep, dodge_body, dodge_aim](const DodgeWay& w, const DodgeRig& r, DodgePose q, std::size_t i,
                                                              const std::vector<DodgeBody>& bodies, std::size_t n, float off,
                                                              float look, float margin, float reach, int& who) -> float {
        static std::vector<std::pair<DodgeBody, float>> at; // where each will be, and the room kept to it
        at.clear();
        const DodgeBody me = dodge_body(r, q, 0.f);
        for (std::size_t k = 0; k < n; ++k) {
            DodgeBody b = bodies[k];
            const float along = b.fx * me.fx + b.fy * me.fy;
            if (std::fabs(b.v) >= 0.5f && along * b.v <= 0.7f * std::fabs(b.v)) {
                // (one that moves and not our way counts as longer ahead of it: where it is about to be)
                const float e = b.v * (along < -0.7f ? 0.8f : 2.f);
                b.x += b.fx * e * 0.5f;
                b.y += b.fy * e * 0.5f;
                b.hl += std::fabs(e) * 0.5f;
            }
            // (closer already: no closer still)
            at.emplace_back(b, (std::min)(margin, dodge_sep(me, b) - 0.03f));
        }
        who = -1;
        const float step = reach > 40.f ? 1.f : 0.5f;
        float px = q.x + me.fx * r.rot, py = q.y + me.fy * r.rot;
        for (float s = 0.f; s < reach && i + 2 < w.p.size(); s += step) {
            float best = 1e9f;
            for (std::size_t k = i, e = (std::min)(w.p.size(), i + 8); k < e; ++k)
                if (const float d = std::hypot(w.p[k][0] - q.x, w.p[k][1] - q.y); d < best) {
                    best = d;
                    i = k;
                }
            std::size_t t = 0;
            float tx = 0.f, ty = 0.f;
            dodge_aim(w, r.half_w, i, off, look, t, tx, ty);
            const float dx = tx - q.x, dy = ty - q.y;
            const float fwd = dx * std::sin(q.h) + dy * std::cos(q.h), right = dx * std::cos(q.h) - dy * std::sin(q.h);
            const float k = std::clamp(2.f * std::sin(std::atan2(right, fwd)) / (std::max)(std::hypot(dx, dy), 1.f), -r.tight, r.tight);
            q.h += k * step * 0.5f;
            px += std::sin(q.h) * step;
            py += std::cos(q.h) * step;
            q.h += k * step * 0.5f;
            q.x = px - std::sin(q.h) * r.rot;
            q.y = py - std::cos(q.h) * r.rot;
            const DodgeBody b = dodge_body(r, q, 0.f);
            for (std::size_t j = 0; j < at.size(); ++j)
                if (dodge_sep(b, at[j].first) < at[j].second) {
                    who = static_cast<int>(j);
                    return s;
                }
        }
        return 1e9f;
    };
    // The way nearest to the route that is free for `reach` metres, else the one free the longest over `need`.
    // `wide`: also right over to another lane.
    const auto dodge_search = [dodge_try, dodge_room](const DodgeWay& w, const DodgeRig& r, const DodgePose& q, std::size_t i,
                                                      const std::vector<DodgeBody>& bodies, bool wide, std::initializer_list<float> looks,
                                                      std::initializer_list<float> margins, float reach, float need, DodgeFind& out) -> bool {
        std::array<float, 2> most{0.f, 0.f};
        float acc = 0.f;
        for (std::size_t t = i; t + 1 < w.p.size() && acc < reach; ++t) {
            const auto a = dodge_room(w, r.half_w, t);
            most = {(std::max)(most[0], a[0]), (std::max)(most[1], a[1])};
            acc += std::hypot(w.p[t + 1][0] - w.p[t][0], w.p[t + 1][1] - w.p[t][1]);
        }
        if (!wide) most = {(std::min)(most[0], 1.3f), (std::min)(most[1], 1.3f)};
        float offs[18];
        int n = 0;
        for (const float a : {0.3f, 0.6f, 0.9f, 1.2f, 1.7f, 2.2f, 2.7f, 3.2f, 3.7f})
            for (const float side : {1.f, -1.f}) {
                const float o = side * (std::min)(a, most[side > 0.f ? 1 : 0]); // (its limit is one to try too)
                if (std::fabs(o) > 0.1f && std::find(offs, offs + n, o) == offs + n) offs[n++] = o;
            }
        bool any = false;
        for (const float margin : margins)
            for (const float look : looks)
                for (int k = 0; k < n; ++k) {
                    int who = -1;
                    const float f = dodge_try(w, r, q, i, bodies, bodies.size(), offs[k], look, margin, reach, who);
                    if (f >= reach || (f >= need && (!any || f > out.free + 2.f))) {
                        out = DodgeFind{offs[k], look, margin, f, who};
                        any = true;
                        if (f >= reach) return true;
                    }
                }
        return any;
    };
    // Is it free to roll `far_m` metres straight back?
    const auto dodge_behind = [dodge_sep, dodge_body](const DodgeRig& r, const DodgePose& q, const std::vector<DodgeBody>& bodies, float far_m) {
        const DodgeBody now = dodge_body(r, q, 0.f), swept = dodge_body(r, q, far_m);
        for (DodgeBody o : bodies) {
            o.x += o.fx * o.v; // (where it is in a second)
            o.y += o.fy * o.v;
            if (dodge_sep(swept, o) < (std::min)(0.4f, dodge_sep(now, o) - 0.03f)) return false;
        }
        return true;
    };
    // Neutral, then `gear`, each pressed and let go with the foot on the brake (the gearbox scripts go from D to R
    // by way of N only). True once it is in.
    const auto dodge_shift = [](OoBus* oo, int& step, float t, const char* gear) -> bool {
        constexpr float at[4] = {0.05f, 0.25f, 0.45f, 0.7f};
        while (step < 4 && t >= at[step]) {
            oo_key(oo, step < 2 ? "automatic_N" : gear, step % 2 == 0 ? 1 : 0);
            ++step;
        }
        return step >= 4 && t > 1.2f;
    };
    // The pedals while it backs up at `want` km/h (its speed `kmh` is below nought then).
    const auto dodge_back_pedals = [](float want, float kmh, float& thr, float& brk) {
        const float more = want + (std::min)(kmh, 0.f);
        thr = std::clamp(more * 0.12f, 0.f, 0.35f);
        brk = more < -1.5f || kmh > 0.5f ? 0.4f : 0.f;
        if (brk > 0.f) thr = 0.f;
    };
    // The autopilot is off: the horn let go of and drive selected again. True while the pedals are needed for it.
    const auto dodge_let_go = [&dodge_keys, dodge_shift](OoBus* oo, float dt) -> bool {
        auto& k = dodge_keys;
        if (k.of != oo) k = {};
        k.of = oo;
        if (k.horn) oo_key(oo, "horn", 0);
        k.horn = false;
        if (!k.reverse) return false;
        k.t += dt;
        const bool done = dodge_shift(oo, k.step, k.t, "automatic_D");
        oo_set_analog(oo, done ? 0 : 1, 0.f, done ? 0.f : 0.6f, 0.f);
        if (done) k = {};
        return !done;
    };
    // One frame: how fast, where beside the route, or backwards. `i`: the nearest route point, `v` m/s forwards,
    // `usual`: how far ahead the autopilot looks by itself; `waits`: it stands for a light, not for them.
    auto bus_dodge = [&](OmsiBusInst& b, BusDodge& d, const DodgeWay& w, std::size_t i, float v, float dt, float usual, bool waits) -> DodgeOrder {
        DodgeOrder o;
        const DodgePose q{b.x, b.y, b.heading_deg * 3.14159265f / 180.f};
        const float fx = std::sin(q.h), fy = std::cos(q.h);
        if (dodge_keys.of != b.oo) {
            dodge_keys = {};
            d = BusDodge{};
        }
        dodge_keys.of = b.oo;
        // (switched off and on again in the middle of it: the horn quiet, and into drive)
        if (dodge_keys.horn && d.toot_t < 0.f) d.toot_t = 0.72f;
        if (dodge_keys.reverse && d.phase == 0) {
            d.phase = 3;
            d.phase_t = 0.f;
            d.gear_step = 0;
        }
        const float moved = d.seen ? (b.x - d.lx) * fx + (b.y - d.ly) * fy : 0.f;
        d.lx = b.x;
        d.ly = b.y;
        d.seen = true;
        d.gone -= moved;
        d.fwd += (std::max)(moved, 0.f);
        if (d.fwd > 25.f) d.backs = 0;
        d.think -= dt;
        d.toot -= dt;
        d.rest -= dt;
        if (d.toot_t >= 0.f) { // (two short ones)
            d.toot_t += dt;
            const bool on = d.toot_t < 0.22f || (d.toot_t > 0.5f && d.toot_t < 0.72f);
            if (on != dodge_keys.horn) oo_key(b.oo, "horn", on ? 1 : 0);
            dodge_keys.horn = on;
            if (d.toot_t > 0.8f) d.toot_t = -1.f;
        }
        if (d.phase == 0 && (ai_boxes_snap.empty() || i + 2 >= w.p.size())) {
            d.off = d.look = d.wait = 0.f;
            d.margin = 0.45f;
            d.blocked = false;
            return o;
        }
        DodgeRig rig;
        rig.rot = b.doc.rot_pnt_long_m;
        rig.front = b.doc.bbox_half_y + b.doc.bbox_offset_y - rig.rot;
        rig.rear = b.doc.bbox_half_y - b.doc.bbox_offset_y + rig.rot;
        rig.half_w = b.doc.bbox_half_x;
        rig.tight = (std::max)(oo_inv_min_turn_radius(b.oo), 0.02f);
        // the traffic around first, then what stands on the map right beside the bus (nothing the route avoids, but
        // the way round somebody has to)
        static std::vector<DodgeBody> near_b;
        near_b.clear();
        for (std::size_t k = 0; k + 7 < ai_boxes_snap.size(); k += 8) {
            const float* s = &ai_boxes_snap[k];
            if (std::fabs(s[0] - b.x) > 75.f || std::fabs(s[1] - b.y) > 75.f || std::fabs(s[2] - b.z) > 3.5f) continue;
            near_b.push_back(DodgeBody{s[0], s[1], s[3], s[4], s[5], s[6], s[7]});
        }
        const std::size_t n_ai = near_b.size();
        for (const auto& ob : bus_obstacles) {
            if (ob.z1 < b.z + 0.35 || ob.z0 > b.z + b.doc.bbox_half_z * 2.f) continue;
            near_b.push_back(DodgeBody{static_cast<float>(ob.center.x), static_cast<float>(ob.center.y), static_cast<float>(std::sin(ob.heading)),
                                       static_cast<float>(std::cos(ob.heading)), static_cast<float>(ob.half.y), static_cast<float>(ob.half.x), 0.f});
        }
        const auto brake_on = [&]() {
            o.vmax = 0.f;
            o.gear = 0;
            o.traffic = true;
            return o;
        };
        const auto shift_to = [&](int phase) {
            d.phase = phase;
            d.phase_t = 0.f;
            d.gear_step = 0;
        };
        if (d.phase != 0) {
            d.phase_t += dt;
            if (d.phase == 1) {
                dodge_keys.reverse = true;
                if (!dodge_shift(b.oo, d.gear_step, d.phase_t, "automatic_R")) return brake_on();
                // (a gearbox that did not take it: as before, and not again for a while)
                const bool in = oo_var(b.oo, "antrieb_getr_gangvorwahl", 0.f) < 0.5f;
                if (!in) {
                    log::info("bus dodge: no reverse gear");
                    d.rest = 90.f;
                }
                shift_to(in ? 2 : 3);
                d.gone = 0.f;
            } else if (d.phase == 2) {
                const bool stays = d.phase_t > 5.f && d.gone < 0.2f;
                if (stays) d.rest = 90.f;
                if (d.gone >= d.back || stays || d.phase_t > 25.f || !dodge_behind(rig, q, near_b, 0.8f)) {
                    shift_to(3);
                } else {
                    o.gear = -1;
                    o.traffic = true;
                    o.vmax = (std::min)(1.1f, std::sqrt(d.back - d.gone) + 0.15f) * 3.6f;
                    return o;
                }
            } else if (std::fabs(v) < 0.3f || d.gear_step > 0) {
                if (dodge_shift(b.oo, d.gear_step, d.phase_t, "automatic_D")) {
                    dodge_keys.reverse = false;
                    dodge_keys.step = 0;
                    dodge_keys.t = 0.f;
                    d.phase = 0;
                    d.think = 0.f;
                    d.wait = 3.5f;
                    d.fwd = 0.f;
                    d.blocked = false;
                }
            } else {
                d.phase_t = 0.f; // (it comes to a stand first)
            }
            return brake_on();
        }
        const auto kind_of = [&](const DodgeBody& c) {
            const float along = c.fx * fx + c.fy * fy;
            return along > 0.6f ? 1 : (along < -0.6f ? -1 : 0);
        };
        if (d.think <= 0.f) {
            d.think = 0.12f;
            d.flip = !d.flip;
            const bool stuck = d.blocked && d.wait > 4.f && std::fabs(d.who_v) < 0.5f && std::fabs(v) < 0.4f;
            if (d.flip && stuck && d.rest <= 0.f && (d.kind < 1 || d.wide) && b.sec_oo.empty()) {
                // back by one length more each time, up to 10 m: does it get round from there? (no bus with a
                // coupled section: that folds up)
                d.back_n = d.back_n % 8 + 1;
                const float back = static_cast<float>(d.back_n) * 1.25f;
                if (!dodge_behind(rig, q, near_b, back + 0.5f)) {
                    d.back_n = 0;
                } else {
                    const DodgePose from{q.x - fx * back, q.y - fy * back, q.h};
                    const std::size_t j = i - (std::min)(i, static_cast<std::size_t>(back) + 1);
                    DodgeFind got;
                    if (dodge_search(w, rig, from, j, near_b, d.wide, {5.5f, 4.5f}, {0.2f, 0.12f}, back + 16.f, back + 16.f, got)) {
                        d.back = back;
                        d.off = got.off;
                        d.look = got.look;
                        d.margin = got.margin;
                        if (++d.backs >= 2) { // (twice at one place at most, then only after a while)
                            d.backs = 0;
                            d.rest = 45.f;
                        }
                        shift_to(1);
                        log::info("bus dodge: backs up " + std::to_string(back) + " m to get round, " + std::to_string(got.off) + " m beside the route");
                        return brake_on();
                    }
                }
            } else {
                const float was = d.off;
                const float reach = std::clamp(v * v / 3.6f + 20.f, 24.f, 70.f);
                const auto take = [&](float off, float look, float margin, float free, int who) {
                    d.off = off;
                    d.look = look;
                    d.margin = margin;
                    d.blocked = who >= 0;
                    d.free = free;
                    d.who_v = who >= 0 ? near_b[static_cast<std::size_t>(who)].v : 0.f;
                };
                int who = -1;
                const float f0 = dodge_try(w, rig, q, i, near_b, n_ai, 0.f, usual, d.off != 0.f ? 0.55f : 0.45f, reach, who);
                if (who < 0) {
                    take(0.f, 0.f, 0.45f, 1e9f, -1);
                } else {
                    const DodgeBody first = near_b[static_cast<std::size_t>(who)];
                    d.kind = kind_of(first);
                    // behind somebody who goes our way it stays, unless he stands there by himself for long: before a
                    // red light there are others ahead of him
                    bool alone = true;
                    for (std::size_t k = 0; k < n_ai && alone; ++k) {
                        const float dx = near_b[k].x - first.x, dy = near_b[k].y - first.y, on = dx * fx + dy * fy;
                        alone = !(on > 0.f && on < first.hl + near_b[k].hl + 9.f && std::fabs(dx * fy - dy * fx) < 1.6f && kind_of(near_b[k]) == 1);
                    }
                    d.wide = std::fabs(first.v) < 0.5f && d.wait > (d.kind < 1 ? 2.5f : (alone ? 12.f : 45.f));
                    DodgeFind got;
                    int whom = -1;
                    const float keep = d.off != 0.f ? dodge_try(w, rig, q, i, near_b, near_b.size(), d.off, d.look > 0.f ? d.look : usual,
                                                                (std::max)(d.margin - 0.08f, 0.07f), reach, whom)
                                                    : 0.f;
                    if (d.off == 0.f && d.kind == 1 && std::fabs(first.v) > 1.f) {
                        take(0.f, 0.f, 0.45f, f0, who); // (follows him)
                    } else if (keep >= reach || (keep > f0 + 6.f && keep > 12.f)) {
                        take(d.off, d.look, d.margin, keep, whom); // (goes on with what it does)
                    } else if (const float need = (std::max)(f0 + 6.f, 12.f);
                               v < 5.f ? (d.wait > 3.f ? dodge_search(w, rig, q, i, near_b, d.wide, {usual, 4.5f}, {0.45f, 0.2f, 0.1f}, reach, need, got)
                                                       : dodge_search(w, rig, q, i, near_b, d.wide, {usual, 4.5f}, {0.45f, 0.2f}, reach, need, got))
                                       : dodge_search(w, rig, q, i, near_b, d.wide, {usual}, {0.45f, 0.2f}, reach, need, got)) {
                        take(got.off, got.look == usual ? 0.f : got.look, got.margin, got.free, got.who);
                    } else {
                        // no way round: past them with less room at a crawl, else up to them
                        int near_who = -1;
                        (void)dodge_try(w, rig, q, i, near_b, n_ai, 0.f, usual, 0.2f, reach, near_who);
                        if (near_who < 0) take(0.f, 0.f, 0.2f, 1e9f, -1);
                        else take(0.f, 0.f, 0.45f, f0, who);
                    }
                }
                if (std::fabs(d.off - was) > 0.25f)
                    log::info("bus dodge: " + std::to_string(d.off) + " m beside the route (route free " + std::to_string((std::min)(f0, 999.f)) +
                              " m, this way " + std::to_string((std::min)(d.free, 999.f)) + " m, kind " + std::to_string(d.kind) + ")");
            }
        }
        o.off = d.off;
        o.look = d.look;
        // (the closer it passes, the slower)
        if (d.margin < 0.15f) o.vmax = 1.5f;
        else if (d.margin < 0.4f) o.vmax = d.off != 0.f ? 2.5f : 4.f;
        else if (d.off != 0.f) o.vmax = 5.5f;
        if (d.blocked) {
            const float stop = d.off != 0.f ? 1.f : (d.kind == 1 ? 2.5f : 4.f); // (room left to swing out)
            const float his = d.kind == 1 ? (std::max)(d.who_v, 0.f) : 0.f;
            o.vmax = (std::min)(o.vmax, std::sqrt(his * his + 4.f * (std::max)(d.free - stop, 0.f)));
            if (waits) {
                d.wait = 0.f;
            } else if (std::fabs(v) < 0.4f && o.vmax < 0.5f) {
                d.wait += dt;
                if (d.kind < 1 && d.wait > 2.f && d.toot <= 0.f) {
                    d.toot = 12.f;
                    d.toot_t = 0.f;
                    log::info("bus dodge: stands before somebody (kind " + std::to_string(d.kind) + "), toots");
                }
            } else if (o.vmax > 0.5f) {
                d.wait = (std::max)(d.wait - dt * 0.5f, 0.f);
            }
            // (till it looks again, less what it drives)
            d.free = (std::max)(d.free - (std::max)(moved, 0.f), 0.f);
        } else {
            d.wait = 0.f;
        }
        o.traffic = o.vmax < 1e8f;
        if (o.traffic) o.vmax *= 3.6f;
        return o;
    };
    // How far the road that goes the way of a lane reaches to the left and to the right of its middle: over the
    // lanes beside that go the same way, a little onto the kerb's side, not quite up to the line towards the others.
    struct DodgeLane {
        float at = 0.f, half = 1.5f; // its middle to the right of the lane's own, half its width
        bool same = false;           // it goes the same way
    };
    const auto dodge_edges = [](float half, const std::vector<DodgeLane>& beside) -> std::array<float, 2> {
        std::array<float, 2> e{half, half};
        for (int s = 0; s < 2; ++s) {
            const float sg = s == 1 ? 1.f : -1.f;
            float more = 0.4f;
            bool on = true;
            for (int n = 0; on && n < 8; ++n) {
                on = false;
                more = 0.4f;
                for (const auto& l : beside) {
                    const float mid = l.at * sg;
                    if (mid < e[static_cast<std::size_t>(s)] - 0.3f || std::fabs(mid - l.half - e[static_cast<std::size_t>(s)]) > 0.9f) continue;
                    if (l.same) {
                        e[static_cast<std::size_t>(s)] = mid + l.half;
                        on = true;
                        break;
                    }
                    more = -0.1f;
                }
            }
            e[static_cast<std::size_t>(s)] += more;
        }
        return e;
    };
