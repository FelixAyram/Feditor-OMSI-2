// ============================================================================
// MOD: path_snap � aislado. No importar funciones de otros modulos.
// Editar solo aqui para alineacion path lateral / path align grab.
// ============================================================================
    auto centerline_at_path_pick = [&](const PathEndpointPick& pick, float& cx, float& cy, float& cz,
                                       float& ch) -> bool {
        if (!pick.valid) return false;
        if (pick.from_object) {
            cx = pick.x;
            cy = pick.y;
            cz = pick.z;
            ch = pick.heading_deg;
            return true;
        }
        for (const auto& s : edit_splines) {
            if (s.id != pick.owner_id) continue;
            const float along = pick.is_start ? 0.f : s.length;
            const auto c = spline::evaluate_spline(s, along, 0.f, 0.f);
            cx = c.x;
            cy = c.y;
            cz = c.z;
            ch = c.heading_rad * (180.f / 3.14159265f);
            return true;
        }
        return false;
    };
    // Path endpoint ? centerline anchor (keep lateral offset; do not place spline origin on path point).
    auto centerline_anchor_for_path_pick = [&](const map::SplineInst& proto, const PathEndpointPick& pick,
                                                 float& ax, float& ay, float& az, float& ah) -> bool {
        if (!pick.valid) return false;
        if (pick.from_object) return centerline_at_path_pick(pick, ax, ay, az, ah);
        const auto def = spline::load_sli(proto.sli_path);
        if (!def || pick.path_index < 0 ||
            static_cast<std::size_t>(pick.path_index) >= def->paths.size())
            return centerline_at_path_pick(pick, ax, ay, az, ah);
        const auto& pp = def->paths[static_cast<std::size_t>(pick.path_index)];
        const map::SplineInst& tmp = proto;
        const float along = pick.is_start ? 0.f : tmp.length;
        const auto path_p = spline::evaluate_spline(tmp, along, pp.lateral, pp.height);
        const auto ctr_p = spline::evaluate_spline(tmp, along, 0.f, 0.f);
        ax = pick.x - (path_p.x - ctr_p.x);
        ay = pick.y - (path_p.y - ctr_p.y);
        az = pick.z - (path_p.z - ctr_p.z);
        ah = pick.heading_deg;
        return true;
    };
    auto normalize_heading_deg = [](float h) {
        while (h > 180.f) h -= 360.f;
        while (h < -180.f) h += 360.f;
        return h;
    };
    auto object_path_endpoint_world = [&](const map::MapObjectInst& o, int path_idx, bool is_start, float& ox,
                                        float& oy, float& oz, float& oh) -> bool {
        const auto sco = sco::load_sco(o.sco_path);
        if (!sco || path_idx < 0 || static_cast<std::size_t>(path_idx) >= sco->paths.size()) return false;
        const auto& path = sco->paths[static_cast<std::size_t>(path_idx)];
        map::SplineInst mini{};
        mini.position.x = path.x;
        mini.position.y = path.y;
        mini.position.z = path.z;
        mini.heading_deg = path.heading_deg;
        mini.radius = path.radius;
        mini.length = (std::max)(0.05f, std::abs(path.length));
        const float th = terrain_add(sco::skip_terrain_add(*sco), o.position.x, o.position.y);
        const XMMATRIX world_m = sco_world_matrix(o, nullptr, th, 0.f, 0.f);
        const auto local = spline::evaluate_spline(mini, is_start ? 0.f : mini.length);
        DirectX::XMFLOAT3 w{};
        DirectX::XMStoreFloat3(&w, xform_point(world_m, local.x, local.y, local.z));
        log_sco_path_placement(o, *sco, path, path_idx, is_start, th, w.x, w.y, w.z, "snap");
        ox = w.x;
        oy = w.y;
        oz = w.z;
        oh = local.heading_rad * (180.f / 3.14159265f);
        return true;
    };
    int path_align_path_index = 0;
    int path_align_hover_marker = -1;
    // --- Ctrl while moving: joined to the end under the mouse, the way round it was ---------------------------------
    // A piece goes on from there with its start or with its end: whichever keeps the heading it had. It never turns
    // over by itself; Tab goes through the ways it can lie.
    struct SnapTarget {
        float u = 0.f; // the lane across, right of `d`
        int flow = 0;  // its traffic along `d` (0: both ways)
        int typ = 0;
        bool across = false; // (u is known)
    };
    auto snap_away = [&](const PathEndpointPick& p) { // away from the piece whose end it is
        float cx = 0.f, cy = 0.f, cz = 0.f, ch = 0.f;
        if (!centerline_at_path_pick(p, cx, cy, cz, ch)) ch = p.heading_deg;
        return normalize_heading_deg(ch + (p.is_start ? 180.f : 0.f));
    };
    auto snap_target = [&](const PathEndpointPick& p, float d) {
        SnapTarget t;
        const auto flow = [](int dir) { return dir == 2 ? 0 : (dir == 1 ? -1 : 1); };
        const float sgn = std::fabs(normalize_heading_deg(snap_away(p) - d)) > 90.f ? -1.f : 1.f; // (d kept from the street across the joint)
        const float along = (p.is_start ? -1.f : 1.f) * sgn;
        if (p.from_object) {
            for (const auto& o : edit_objects) {
                if (o.id != p.owner_id) continue;
                const auto* sco = sco::load_sco(o.sco_path);
                if (sco && p.path_index >= 0 && static_cast<std::size_t>(p.path_index) < sco->paths.size()) {
                    const auto& q = sco->paths[static_cast<std::size_t>(p.path_index)];
                    t.typ = q.type;
                    t.flow = flow(q.direction) * (along < 0.f ? -1 : 1);
                }
                break;
            }
            return t;
        }
        for (const auto& s : edit_splines) {
            if (s.id != p.owner_id) continue;
            const auto def = spline::load_sli_shared(s.sli_path);
            if (def && p.path_index >= 0 && static_cast<std::size_t>(p.path_index) < def->paths.size()) {
                const auto& q = def->paths[static_cast<std::size_t>(p.path_index)];
                const float m = s.mirror ? -1.f : 1.f;
                t.typ = q.typ;
                t.u = q.lateral * m * along;
                t.flow = flow(q.direction) * (m * along < 0.f ? -1 : 1);
                t.across = true;
            }
            break;
        }
        return t;
    };
    // the piece's own lane for it, `way` being +1 when it runs along d and -1 against
    auto snap_own_lane = [&](const map::SplineInst& s, const spline::SplineDefinition& def, const SnapTarget& t, float way) {
        if (snap_hold.path_by_hand && path_align_path_index < static_cast<int>(def.paths.size())) return path_align_path_index;
        int best = -1;
        float bd = 1e9f;
        const float m = s.mirror ? -1.f : 1.f;
        for (std::size_t i = 0; i < def.paths.size(); ++i) {
            const auto& q = def.paths[i];
            const float f = q.direction == 2 ? 0.f : (q.direction == 1 ? -1.f : 1.f) * m * way;
            const float c = (t.across ? std::fabs(q.lateral * m * way - t.u) : std::fabs(q.lateral)) + (q.typ != t.typ ? 2000.f : 0.f) +
                            (f * static_cast<float>(t.flow) < 0.f ? 1000.f : 0.f);
            if (c < bd) bd = c, best = static_cast<int>(i);
        }
        return best;
    };
    // its start (or end) onto the end `p`, running along `heading` there
    auto snap_spline_place = [&](map::SplineInst& s, const PathEndpointPick& p, const SnapTarget& t, float d, float heading, bool own_end) {
        const auto def = spline::load_sli_shared(s.sli_path);
        const int k = def ? snap_own_lane(s, *def, t, std::fabs(normalize_heading_deg(heading - d)) > 90.f ? -1.f : 1.f) : -1;
        const float lat = k >= 0 ? def->paths[static_cast<std::size_t>(k)].lateral : 0.f, hgt = k >= 0 ? def->paths[static_cast<std::size_t>(k)].height : 0.f;
        const float bend = own_end ? (spline::evaluate_spline(s, s.length).heading_rad - spline::evaluate_spline(s, 0.f).heading_rad) * (180.f / 3.14159265f) : 0.f;
        s.heading_deg = normalize_heading_deg(heading - bend);
        const auto e = spline::evaluate_spline(s, own_end ? s.length : 0.f, lat, hgt);
        s.position.x += p.x - e.x;
        s.position.y += p.y - e.y;
        s.position.z += p.z - e.z;
        return k;
    };
    std::function<void(map::MapObjectInst&, float, float)> snap_stand; // (apply_sco_follow_xy, further on)
    auto snap_reset = [&]() { snap_hold = {}; };
    // it comes loose: as it was before
    auto snap_let_go = [&](map::SplineInst* s, map::MapObjectInst* o) {
        if (!snap_hold.on) return;
        if (s) s->heading_deg = snap_hold.ref;
        if (o) o->rotation_deg.x = snap_hold.ref;
        snap_hold.on = false;
        snap_hold.at = {};
        snap_hold.done_turn = -1;
    };
    // the end under the mouse, or the one it is joined to when that is the same place
    auto snap_choose = [&](const PathEndpointPick& fresh) {
        float d = snap_away(fresh);
        if (snap_hold.at.valid) {
            const float apart = std::hypot(fresh.x - snap_hold.at.x, fresh.y - snap_hold.at.y);
            if (apart < 0.6f && std::fabs(fresh.z - snap_hold.at.z) < 1.5f) return; // (the other street's end there)
            const bool other = fresh.owner_id != snap_hold.at.owner_id || fresh.from_object != snap_hold.at.from_object;
            if (other && apart < 4.f && std::fabs(normalize_heading_deg(d - snap_hold.d)) > 120.f) d = snap_hold.d; // (its next lane)
        }
        snap_hold.at = fresh;
        snap_hold.d = d;
        snap_hold.done_turn = -1;
    };
    // a whole street or object moved with Ctrl; false: nothing there to join
    auto snap_piece = [&](map::SplineInst* s, map::MapObjectInst* o, const PathEndpointPick& fresh) -> bool {
        if (!fresh.valid || (!s && !o)) {
            snap_let_go(s, o);
            return false;
        }
        if (!snap_hold.on) {
            snap_hold.on = true;
            snap_hold.ref = s ? s->heading_deg : o->rotation_deg.x;
        }
        snap_choose(fresh);
        if (snap_hold.tab) ++snap_hold.turn;
        snap_hold.shown_t = glfwGetTime();
        const int by_hand = snap_hold.path_by_hand ? path_align_path_index : -1;
        if (snap_hold.done_turn == snap_hold.turn && snap_hold.done_path == by_hand) return true; // (it lies there)
        snap_hold.done_turn = snap_hold.turn;
        snap_hold.done_path = by_hand;
        const auto& at = snap_hold.at;
        const float d = snap_hold.d, ref = snap_hold.ref;
        const auto off = [&](float a) { return std::fabs(normalize_heading_deg(a - ref)); };
        const SnapTarget t = snap_target(at, d);
        if (s) {
            snap_hold.ways = 2;
            const float bend = (spline::evaluate_spline(*s, s->length).heading_rad - spline::evaluate_spline(*s, 0.f).heading_rad) * (180.f / 3.14159265f);
            bool own_end = off(d + 180.f - bend) < off(d);
            if (snap_hold.turn & 1) own_end = !own_end;
            snap_spline_place(*s, at, t, d, own_end ? d + 180.f : d, own_end);
            set_spline_chunk_offset(s->id, 0.f, 0.f, 0.f);
            remesh_spline(*s, true);
            return true;
        }
        struct Way {
            float yaw, cost;
            int path;
            bool own_start;
        };
        std::vector<Way> ways, kept;
        const auto* sco = sco::load_sco(o->sco_path);
        const std::size_t n = sco ? sco->paths.size() : 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (by_hand >= 0 && by_hand < static_cast<int>(n) && static_cast<int>(i) != by_hand) continue;
            const auto& p = sco->paths[i];
            map::SplineInst mini{};
            mini.heading_deg = p.heading_deg;
            mini.radius = p.radius;
            mini.length = (std::max)(0.05f, std::abs(p.length));
            const int f = p.direction == 2 ? 0 : (p.direction == 1 ? -1 : 1);
            for (int e = 0; e < 2; ++e) {
                const float own = spline::evaluate_spline(mini, e ? mini.length : 0.f).heading_rad * (180.f / 3.14159265f);
                const float yaw = normalize_heading_deg((e ? d + 180.f : d) - own);
                // (the nearest to how it stands; of those alike, the lane that goes on with the traffic)
                const float cost = std::round(off(yaw)) + (f * (e ? -1 : 1) * t.flow < 0 ? 40.f : 0.f) + (p.type != t.typ ? 400.f : 0.f);
                ways.push_back({yaw, cost, static_cast<int>(i), e == 0});
            }
        }
        std::stable_sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.cost < b.cost; });
        for (const auto& w : ways)
            if (std::none_of(kept.begin(), kept.end(), [&](const Way& k) { return std::fabs(normalize_heading_deg(k.yaw - w.yaw)) < 10.f; })) kept.push_back(w);
        if (kept.empty()) { // (no lanes of its own: it stands there, a quarter turn with each Tab)
            snap_hold.ways = 4;
            o->rotation_deg.x = normalize_heading_deg(ref + 90.f * static_cast<float>(snap_hold.turn % 4));
            if (snap_stand) snap_stand(*o, at.x, at.y);
            return true;
        }
        snap_hold.ways = static_cast<int>(kept.size());
        const Way& w = kept[static_cast<std::size_t>(snap_hold.turn) % kept.size()];
        o->rotation_deg.x = w.yaw; // (turned first: put there and then turned, it stood beside the end)
        for (int it = 0; it < 2; ++it) { // (the ground under it, once more from its new place)
            float ox = 0.f, oy = 0.f, oz = 0.f, oh = 0.f;
            if (!object_path_endpoint_world(*o, w.path, w.own_start, ox, oy, oz, oh)) break;
            o->position.x += at.x - ox;
            o->position.y += at.y - oy;
            o->position.z += at.z - oz;
        }
        sync_object_gpu(*o);
        return true;
    };
    // a new street's start (N) onto the end under the mouse
    auto snap_new_start = [&](map::SplineInst& s, const PathEndpointPick& fresh) {
        snap_choose(fresh);
        if (snap_hold.tab) snap_hold.d = normalize_heading_deg(snap_hold.d + 180.f);
        snap_hold.turn = 0, snap_hold.ways = 2;
        snap_hold.shown_t = glfwGetTime();
        snap_spline_place(s, snap_hold.at, snap_target(snap_hold.at, snap_hold.d), snap_hold.d, snap_hold.d, false);
    };
    auto path_align_path_count
 = [&]() -> int {
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
            if (const auto def = spline::load_sli(s.sli_path))
                return static_cast<int>((std::max)(std::size_t{1}, def->paths.size()));
        } else if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
            const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
            if (const auto sco = sco::load_sco(o.sco_path))
                return static_cast<int>((std::max)(std::size_t{1}, sco->paths.size()));
        }
        return 1;
    };
