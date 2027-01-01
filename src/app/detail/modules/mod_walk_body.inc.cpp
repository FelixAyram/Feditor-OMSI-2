    // (included by mod_coop.inc.cpp, before coop_walk_tick.) The player's body on foot: it gathers speed and stops within a
    // step, slides along what it meets and does not stick to it, goes up a kerb without a jolt of the view, and holds the
    // handles of what it pushes - a wheelchair, a refuse container (walk.cart).
    //   Costs three rays a frame, as before; a few more while something is touched or pushed.
    auto walk_excluded = [&](std::vector<std::size_t>& out) {
        out.clear();
        av_chunks_of(out);
        out.insert(out.end(), walk_veg_excl.begin(), walk_veg_excl.end()); // (through trees)
        // people are met as what they are, round (walk_people), not as a mesh: the wheelchair pushed was a wall before the
        // one who pushed it, and the ground under it was its own seat
        for (const auto& [id, w] : people.shown) {
            if (w.chunk != kNoChunk) out.push_back(w.chunk);
            if (w.prop != kNoChunk) out.push_back(w.prop);
        }
        out.insert(out.end(), walk.cart.chunks.begin(), walk.cart.chunks.end());
    };
    // Is there something upright within `reach` that way? n: the way it faces, level; t: how far
    auto walk_probe = [&](float x, float y, float z, float dx, float dy, float reach, const std::vector<std::size_t>& excl, float n[2], float& t) {
        float tri[9]{};
        if (!renderer.pick_surface_hit_tri(x, y, z, dx, dy, 0.f, excl.empty() ? nullptr : excl.data(), excl.size(), tri, &t) || t > reach) return false;
        const float ux = tri[3] - tri[0], uy = tri[4] - tri[1], uz = tri[5] - tri[2], vx = tri[6] - tri[0], vy = tri[7] - tri[1], vz = tri[8] - tri[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const float l = std::sqrt(nx * nx + ny * ny + nz * nz), h = std::hypot(nx, ny);
        if (l < 1e-9f || std::fabs(nz) > 0.7f * l || h < 1e-9f) return false; // (a slope one walks up)
        nx /= h, ny /= h;
        if (nx * dx + ny * dy > 0.f) nx = -nx, ny = -ny;
        n[0] = nx, n[1] = ny;
        return true;
    };
    // A step dx, dy from where they are: what is left of it with what stands in the way
    auto walk_slide = [&](float& dx, float& dy, const std::vector<std::size_t>& excl) {
        constexpr float kBody = 0.28f;
        static bool s_left = false;
        s_left = !s_left;
        for (int pass = 0; pass < 2; ++pass) {
            const float d = std::hypot(dx, dy);
            if (d < 1e-5f) return;
            const float ux = dx / d, uy = dy / d;
            float best[2]{}, most = 0.f;
            const auto look = [&](float ox, float oy, float h) {
                float n[2]{}, t = 0.f;
                if (!walk_probe(walk.x + ox, walk.y + oy, walk.z + h, ux, uy, d + 1.2f, excl, n, t)) return;
                const float c = -(ux * n[0] + uy * n[1]); // how squarely it is met
                if (c < 0.05f) return;
                const float over = kBody - (t - d) * c; // how far into it the body would be
                if (over > most) most = over, best[0] = n[0], best[1] = n[1];
            };
            look(0.f, 0.f, 0.55f);
            look(0.f, 0.f, 1.3f);
            if (pass == 0) { // (the shoulders in turn, one a frame)
                const float s = s_left ? -0.2f : 0.2f;
                look(uy * s, -ux * s, 1.f);
            }
            if (most <= 0.f) return;
            if (pass == 1) { // (a corner)
                dx = dy = 0.f;
                return;
            }
            const float in = dx * best[0] + dy * best[1];
            const float back = (std::min)(most, (std::max)(-in, 0.f) + 0.02f); // (out of it bit by bit, never flung)
            dx += best[0] * back, dy += best[1] * back;
        }
    };
    // People are walked round, not through
    auto walk_people = [&]() {
        for (std::size_t i = 0; i < people.n && i < people.all.size(); ++i) {
            const auto& q = people.all[i];
            if (q.bus != 0 || (walk.cart.who && q.id == walk.cart.who) || std::fabs(q.m[14] - walk.z) > 1.5f) continue;
            const float dx = walk.x - q.m[12], dy = walk.y - q.m[13], d = std::hypot(dx, dy);
            if (d > 0.42f || d < 1e-3f) continue;
            const float k = (std::min)(0.42f - d, 0.03f) / d;
            walk.x += dx * k, walk.y += dy * k;
        }
    };
    // The handles of something that stands at x, y are taken: it turns about its middle, away from the player, who steps up to it
    auto walk_take_cart = [&](std::uint32_t who, float x, float y, float z, float yaw, float reach, float half_len, float half_w) {
        auto& c = walk.cart;
        c.on = true, c.who = who, c.x = x, c.y = y, c.z = z, c.yaw = yaw, c.reach = reach, c.half_len = half_len, c.half_w = half_w;
        c.grab = 0.f, c.gone = 0.0, c.from_x = walk.x, c.from_y = walk.y, c.from_yaw = yaw;
        const float dx = x - walk.x, dy = y - walk.y;
        c.to_yaw = std::hypot(dx, dy) > 0.15f ? std::atan2(dx, dy) : walk.yaw;
    };
    auto walk_leave_cart = [&]() {
        walk.cart.on = false, walk.cart.who = 0;
        walk.cart.chunks.clear();
        people.hand = 0;
    };
    // May what is pushed stand so? (from the hands to its front, and its two sides)
    auto walk_cart_fits = [&](float x, float y, float yaw, const std::vector<std::size_t>& excl) {
        const auto& c = walk.cart;
        const float fx = std::sin(yaw), fy = std::cos(yaw);
        for (const float s : {-0.85f, 0.85f}) {
            float n[2]{}, t = 0.f;
            if (walk_probe(x + fy * c.half_w * s, y - fx * c.half_w * s, walk.z + 0.5f, fx, fy, c.reach + c.half_len, excl, n, t)) return false;
        }
        return true;
    };
    // One frame of the body: mx, my the way wanted (the map's, 0..1 long)
    auto walk_body = [&](float mx, float my, bool run, bool jump, float dt) {
        static std::vector<std::size_t> excl;
        walk_excluded(excl);
        const bool solid = panel.imgui_state().col_walk; // Vista > Colisiones > Peaton con objetos
        auto& c = walk.cart;
        float top = run ? story_shared.run : story_shared.walk;
        if (c.on && c.grab < 1.f) { // (up to the handles)
            c.grab = (std::min)(1.f, c.grab + dt / 0.55f);
            const float k = c.grab * c.grab * (3.f - 2.f * c.grab);
            c.yaw = wrap_pi(c.from_yaw + wrap_pi(c.to_yaw - c.from_yaw) * k);
            walk.x = c.from_x + (c.x - std::sin(c.to_yaw) * c.reach - c.from_x) * k;
            walk.y = c.from_y + (c.y - std::cos(c.to_yaw) * c.reach - c.from_y) * k;
            walk.yaw = wrap_pi(walk.yaw + wrap_pi(c.to_yaw - walk.yaw) * (std::min)(1.f, dt * 7.f));
            walk.vx = walk.vy = 0.f;
            mx = my = 0.f, jump = false;
        } else if (c.on) {
            // it turns after the look: at once while they walk, standing only when they look well past it
            const float ml = std::hypot(mx, my), off = wrap_pi(walk.yaw - c.yaw);
            if (ml > 0.1f || std::fabs(off) > 0.8f) {
                const float to = c.yaw + std::clamp(off * 5.f, -1.9f, 1.9f) * dt;
                if (!solid || walk_cart_fits(walk.x, walk.y, to, excl)) c.yaw = wrap_pi(to);
            }
            const float fx = std::sin(c.yaw), fy = std::cos(c.yaw);
            float ahead = mx * fx + my * fy, side = (mx * fy - my * fx) * 0.35f;
            if (ahead < 0.f) ahead *= 0.65f;
            mx = fx * ahead + fy * side, my = fy * ahead - fx * side;
            top *= run ? 0.42f : 0.68f;
            jump = false;
        }
        // speed: most of it within a tenth of a second, less grip in the air
        const float k = 1.f - std::exp(-dt * (walk.on_ground ? (mx * mx + my * my > 0.01f ? 11.f : 16.f) : 1.8f));
        walk.vx += (mx * top - walk.vx) * k, walk.vy += (my * top - walk.vy) * k;
        if (std::hypot(walk.vx, walk.vy) < 0.02f) walk.vx = walk.vy = 0.f;
        float dx = walk.vx * dt, dy = walk.vy * dt;
        if (dx != 0.f || dy != 0.f) {
            const float wx = dx, wy = dy;
            if (solid) {
                if (c.on && dx * std::sin(c.yaw) + dy * std::cos(c.yaw) > 0.f && !walk_cart_fits(walk.x + dx, walk.y + dy, c.yaw, excl)) dx = dy = 0.f;
                walk_slide(dx, dy, excl);
            }
            walk.x += dx, walk.y += dy;
            // (what was stopped is not kept as speed; what the wall gave back is no speed either)
            const float was = std::hypot(wx, wy), is = (dx * wx + dy * wy) / (std::max)(was, 1e-6f);
            if (is < was * 0.98f) {
                const float keep = std::clamp(is / was, 0.f, 1.f);
                walk.vx *= (std::max)(keep, 0.2f), walk.vy *= (std::max)(keep, 0.2f);
            }
        }
        if (solid) walk_people();
        // up and down: steps of up to 45 cm are taken as one goes, both ways; the view follows softly
        const bool stood = walk.on_ground;
        walk.air = stood ? 0.f : walk.air + dt;
        if (jump && walk.air < 0.1f && walk.vz <= 0.01f) walk.vz = 4.6f, walk.air = 1.f, walk.on_ground = false;
        walk.vz -= 9.81f * dt;
        const float was_z = walk.z;
        walk.z += walk.vz * dt;
        const float g = coop_ground(walk.x, walk.y, was_z + 0.45f);
        if (walk.z <= g || (stood && walk.vz <= 0.f && walk.z - g < 0.45f)) {
            if (stood) walk.lift += was_z - g;
            walk.z = g, walk.vz = 0.f, walk.on_ground = true;
        } else {
            walk.on_ground = false;
        }
        walk.lift = std::clamp(walk.lift, -0.5f, 0.5f) * std::exp(-dt * 13.f);
        if (!c.on) return;
        if (c.grab >= 1.f) c.x = walk.x + std::sin(c.yaw) * c.reach, c.y = walk.y + std::cos(c.yaw) * c.reach;
        const float cg = coop_ground(c.x, c.y, walk.z + 0.5f);
        c.z += ((std::fabs(cg - walk.z) < 0.6f ? cg : walk.z) - c.z) * (std::min)(1.f, dt * 12.f);
        if (c.grab >= 1.f) c.gone += std::hypot(dx, dy);
        if (c.who) people.hand = c.who, people.hand_at = {c.x, c.y, c.z, c.yaw};
    };
