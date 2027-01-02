    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas de calle, second half (included by mod_street_tools.inc.cpp): what a street's own properties offer.
    // Its kind, lay-bys, turn lanes, a median through a crossing, streets drawn by their corners, its shape and its
    // deck; and the "Calle" section of the spline panel with all of it at hand. After OpenAgus / openMapper (AGPL-3.0,
    // see NOTICE.md).
    // ---------------------------------------------------------------------------------------------------------------

    // ---- crossings ----
    struct StCross {
        std::int32_t obj = 0;
        float x = 0.f, y = 0.f, z = 0.f;
        std::vector<std::int32_t> ids;
        std::shared_ptr<editor::JunctionParams> prm;
    };
    // the nearest crossing of ours within `far_`, with its options; street != 0: one that takes that street
    auto st_cross = [&](std::int32_t street_id, float x, float y, float far_) {
        StCross best;
        float bd = far_;
        for (const auto& o : edit_objects) {
            const float d = std::hypot(o.position.x - x, o.position.y - y);
            if (d >= bd || o.id == junc.preview_obj || o.id == junc.edit_obj) continue;
            StCross c;
            c.obj = o.id, c.x = o.position.x, c.y = o.position.y, c.z = o.position.z;
            c.prm = std::make_shared<editor::JunctionParams>();
            if (const auto it = lc.by_path.find(omsi::path_utf8(o.sco_path)); it != lc.by_path.end()) c.ids = it->second.ids, *c.prm = it->second.prm;
            else {
                const auto* sc = sco::load_sco(o.sco_path);
                int lost = 0;
                if (!sc || sc->paths.size() < 2 || !junc_note_of(o, *c.prm, c.ids, lost) || lost > 0) continue;
            }
            if (street_id != 0 && std::find(c.ids.begin(), c.ids.end(), street_id) == c.ids.end()) continue;
            c.prm->quiet = true;
            best = std::move(c), bd = d;
        }
        return best;
    };
    // made again with other options (takes the place of a plain remake that waits)
    auto st_redo_with = [&](const StCross& c) {
        std::erase_if(st.todo, [&](const auto& t) { return t.obj == c.obj; });
        StreetTools::Redo r;
        r.obj = c.obj, r.prm = c.prm, r.x = c.x, r.y = c.y, r.ids = c.ids;
        st.todo.push_back(std::move(r));
        st.waiting = true;
    };
    // which end of a street looks at a point, and the way it goes in there
    struct StEnd {
        std::int32_t id = 0;
        bool end = false; // at the .sli's end, not its start
        float x = 0.f, y = 0.f, z = 0.f, h = 0.f, slope = 0.f;
        int lanes = 0;
        bool two = false;
    };
    auto st_end_at = [&](const map::SplineInst& s, float x, float y) {
        const auto a = spline::evaluate_spline(s, 0.f), b = spline::evaluate_spline(s, s.length);
        StEnd e;
        e.id = s.id;
        e.end = std::hypot(b.x - x, b.y - y) < std::hypot(a.x - x, a.y - y);
        const auto& p = e.end ? b : a;
        e.x = p.x, e.y = p.y, e.z = p.z;
        e.h = p.heading_rad + (e.end ? 0.f : 3.14159265f);
        const float t0 = e.end ? s.length - 0.1f : 0.f;
        e.slope = (spline::evaluate_spline(s, t0 + 0.1f).z - spline::evaluate_spline(s, t0).z) / 0.1f * (e.end ? 1.f : -1.f);
        if (const auto def = spline::load_sli_shared(s.sli_path)) {
            bool f = false, g = false;
            for (const auto& q : def->paths)
                if (q.typ == 0) ++e.lanes, f |= q.direction != 1, g |= q.direction != 0;
            e.two = f && g;
        }
        return e;
    };
    // one arc from a point with a heading (radians) to another; the heights go from slope g0 to g1 (fractions)
    auto st_arc = [&](const std::filesystem::path& sli, float x0, float y0, float z0, float h0, float x1, float y1, float z1, float g0, float g1) {
        map::SplineInst s{};
        s.sli_path = sli;
        const float dx = x1 - x0, dy = y1 - y0, c = std::hypot(dx, dy);
        const float turn = 2.f * street_wrap((std::atan2(dx, dy) - h0) * 57.2957795f) * 0.0174532925f;
        s.position.x = x0, s.position.y = y0, s.position.z = z0;
        s.heading_deg = street_wrap(h0 * 57.2957795f);
        if (std::fabs(turn) < 0.004f) {
            s.heading_deg = std::atan2(dx, dy) * 57.2957795f;
            s.length = c;
        } else {
            s.radius = c / (2.f * std::sin(turn * 0.5f));
            s.length = s.radius * turn;
        }
        s.start_grad = g0 * 100.f, s.end_grad = g1 * 100.f;
        s.delta_height = z1 - z0;
        s.is_spline_h = s.use_delta_height = true;
        return s;
    };

    // ---- its kind ----
    auto st_retype = [&](const std::vector<std::int32_t>& ids, const std::filesystem::path& sli) {
        namespace i18n = omsi::ui::i18n;
        const auto now = sli.empty() ? nullptr : spline::load_sli_shared(sli);
        if (!now || now->profiles.empty()) return st_say(i18n::tr_lit("Primero copiá el tipo de una calle, o elegí un .sli en el catálogo."));
        std::vector<std::int32_t> v;
        for (const auto id : ids)
            if (const auto* s = st_find(id); s && s->sli_path != sli) v.push_back(id);
        if (v.empty()) return st_say(i18n::tr_lit("Esas calles ya son de ese tipo."));
        push_undo("street_type");
        std::vector<std::array<float, 2>> at;
        for (const auto id : v) {
            auto* s = st_find(id);
            if (!s) continue;
            const auto was = spline::load_sli_shared(s->sli_path);
            // (rules hang on the number of a lane: kept only where the lanes are the same)
            bool same = was && was->paths.size() == now->paths.size();
            for (std::size_t i = 0; same && i < now->paths.size(); ++i) same = was->paths[i].typ == now->paths[i].typ && was->paths[i].direction == now->paths[i].direction;
            if (!same) s->path_rules.clear();
            s->sli_path = sli;
            st_ends(*s, at);
            st_redraw(*s);
        }
        st_done();
        st_redo_ends(at);
        st_say(std::to_string(v.size()) + i18n::tr_lit(" calles cambiadas de tipo (Ctrl+Z lo deshace)"));
    };
    auto st_kind = [&]() { // the one to put: what was copied, else the catalogue's
        const auto c = panel.catalog_selected_path();
        return !st.kind.empty() ? st.kind : c.extension() == ".sli" ? c : std::filesystem::path{};
    };

    // ---- a lay-by ----
    auto st_bay = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* p = st_find(at.id);
        if (!p) return;
        const auto s = *p;
        const auto def = spline::load_sli_shared(s.sli_path);
        const int side = (at.side > 0) != static_cast<bool>(s.mirror) ? 1 : -1;
        const int way = def ? street::outer_way(*def, side) : -1;
        if (way < 0) return st_say(i18n::tr_lit("Esa calle no tiene carriles para autos."));
        const float all = st.bay_in + st.bay_len + st.bay_out;
        if (s.length < all + 2.f) {
            char b[200];
            std::snprintf(b, sizeof b, i18n::tr_lit("La dársena mide %.0f m con sus entradas y ese tramo %.0f m: achicala o elegí otro tramo."), all, s.length);
            return st_say(b);
        }
        const bool against = way == 2 ? at.side < 0 : (way == 1) != static_cast<bool>(s.mirror);
        const float a = (std::clamp)(at.along - all * 0.5f, 1.f, s.length - all - 1.f), a0 = against ? st.bay_out : st.bay_in, a1 = against ? st.bay_in : st.bay_out;
        const auto bay = street::make_bay(street::piece(s, a, a + all), side, st.bay_deep, a0, a1);
        const auto f = st_write(bay.r, "darsena", {});
        if (f.empty()) return;
        push_undo("street_bay");
        if (st.bay_stop) { // near its front, where the first bus halts
            auto q = at;
            q.along = against ? a + a0 + 5.f : a + all - a1 - 5.f;
            st_stop_at(q, st.stop_kind, st.stop_name[0] ? st.stop_name : i18n::tr_lit("Parada"), st.bay_deep);
        }
        std::vector<map::PathRuleEntry> rules; // (cars stay in their lane)
        for (const int i : bay.bus) rules.push_back({i, false, "trafficdensity", 0.f, 0});
        st_cut(at.id, a, a + all);
        junc_spawn(f, bay.r.cx, bay.r.cy, bay.r.cz, true, std::move(rules));
        st_done();
        st_say(i18n::tr_lit("Dársena puesta (Ctrl+Z la deshace)"));
    };

    // ---- a turn lane ----
    auto st_turn_lane = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* p = st_find(at.id);
        if (!p) return;
        const auto s = *p;
        const auto def = spline::load_sli_shared(s.sli_path);
        const bool end = at.along > s.length * 0.5f;
        const auto e = spline::evaluate_spline(s, end ? static_cast<float>(s.length) : 0.f);
        auto c = st_cross(s.id, e.x, e.y, 60.f);
        if (!def || c.obj == 0 || c.prm->kind != 0) return st_say(i18n::tr_lit("Esa punta de la calle no llega a un cruce hecho por Feditor."));
        const auto comes = [&](int dir) { // does a lane of that direction lead to this end?
            if (dir == 2) return true;
            return ((dir != 1) != static_cast<bool>(s.mirror)) == end;
        };
        const int r = street::outer_way(*def, 1), l = street::outer_way(*def, -1);
        const int side = r >= 0 && comes(r) ? 1 : l >= 0 && comes(l) ? -1 : 0;
        if (side == 0) return st_say(i18n::tr_lit("Por esa punta no llegan autos al cruce."));
        float T = st.turn_taper, S = st.turn_len;
        if (s.length < T + S + 1.f) T = (std::min)(T, (std::max)(8.f, s.length * 0.3f)), S = s.length - T - 1.f;
        if (S < 8.f) return st_say(i18n::tr_lit("El tramo es muy corto para un carril de giro."));
        std::string err;
        const auto wide = street::with_lane(*def, side);
        const auto sli = wide ? street::write_variant(*wide, s.sli_path, cfg.omsi_root, "giro", err) : std::filesystem::path{};
        if (sli.empty()) return st_say(err.empty() ? i18n::tr_lit("Esa calle no tiene carriles para autos.") : err);
        const float ta = end ? s.length - S - T : S, tb = ta + T;
        const auto w = street::make_widening(street::piece(s, ta, tb), side, end);
        const auto f = st_write(w, "carril_giro", {});
        if (f.empty()) return;
        push_undo("turn_lane");
        const auto [left, right] = st_cut(s.id, ta, tb);
        const auto id = end ? right : left;
        auto* q = st_find(id);
        if (!q) return;
        q->sli_path = sli;
        st_redraw(*q);
        junc_spawn(f, w.cx, w.cy, w.cz, true);
        // who may go where: kerb side first, the bus lanes of the middle last
        int cars_in = 1, buses = 0;
        for (std::size_t i = 0; i < def->paths.size(); ++i) {
            if (def->paths[i].typ != 0 || !comes(def->paths[i].direction)) continue;
            const bool bus = std::any_of(s.path_rules.begin(), s.path_rules.end(), [&](const auto& u) { return u.path_index == static_cast<int>(i) && u.keyword == "trafficdensity" && u.value <= 1e-6f; });
            ++(bus ? buses : cars_in);
        }
        editor::JunctionLaneRule rule;
        rule.spline_id = id;
        using M = std::uint8_t;
        for (int i = 0; i < cars_in; ++i) {
            const bool kerb = i == 0, in = i == cars_in - 1;
            M m = editor::kMoveStraight;
            if (st.turn_kerb) m = kerb ? M{editor::kMoveKerb} : in ? static_cast<M>(editor::kMoveStraight | editor::kMoveAcross) : m;
            else m = in ? M{editor::kMoveAcross} : kerb ? static_cast<M>(editor::kMoveStraight | editor::kMoveKerb) : m;
            rule.moves.push_back(m);
        }
        for (int i = 0; i < buses; ++i) rule.moves.push_back(0);
        std::replace(c.ids.begin(), c.ids.end(), s.id, id);
        std::erase_if(c.prm->lane_rules, [&](const auto& u) { return u.spline_id == s.id || u.spline_id == id; });
        c.prm->lane_rules.push_back(std::move(rule));
        c.prm->lane_arrows = true;
        c.prm->pole_opts.clear(); // (poles moved by hand stood by the old kerbs)
        st_redo_with(c);
        st_done();
        st_say(i18n::tr_lit("Carril de giro puesto; se está rehaciendo el cruce... (Ctrl+Z lo deshace)"));
    };

    // ---- an avenue's median through a crossing ----
    auto st_median = [&](float x, float y) {
        namespace i18n = omsi::ui::i18n;
        auto c = st_cross(0, x, y, 45.f);
        if (c.obj == 0 || c.prm->kind != 0) return st_say(i18n::tr_lit("Ahí no hay un cruce hecho por Feditor."));
        // the two arms that go straight on, the widest pair
        std::vector<StEnd> ends;
        for (const auto id : c.ids)
            if (const auto* s = st_find(id)) ends.push_back(st_end_at(*s, c.x, c.y));
        const StEnd *A = nullptr, *B = nullptr;
        int most = 0;
        for (const auto& a : ends)
            for (const auto& b : ends) {
                if (&a >= &b || !a.two || !b.two || std::cos(a.h - b.h) > -0.87f) continue;
                if (std::fabs((b.x - a.x) * std::cos(a.h) - (b.y - a.y) * std::sin(a.h)) > 5.f) continue; // (not one behind the other)
                if (a.lanes + b.lanes > most) most = a.lanes + b.lanes, A = &a, B = &b;
            }
        if (!A) return st_say(i18n::tr_lit("En ese cruce no hay una calle de doble mano que siga derecho."));
        const auto ours = [](const editor::JunctionLaneRule& r) { return r.moves.size() == 8; }; // (as laid down here)
        std::vector<std::int32_t> gone;
        for (const auto& o : edit_objects)
            if (std::hypot(o.position.x - c.x, o.position.y - c.y) < 60.f && o.sco_path.filename().native().rfind(L"cantero_cruce", 0) == 0 &&
                std::hypot(o.position.x - A->x, o.position.y - A->y) + std::hypot(o.position.x - B->x, o.position.y - B->y) < std::hypot(A->x - B->x, A->y - B->y) + 3.f)
                gone.push_back(o.id);
        std::erase_if(c.prm->lane_rules, ours);
        if (!gone.empty()) {
            push_undo("median_through");
            for (const auto id : gone) junc_remove_obj(id);
            c.prm->median_ext = true;
            st_redo_with(c);
            st_done();
            return st_say(i18n::tr_lit("Cantero del cruce sacado; se vuelve a poder cruzar..."));
        }
        const auto& s = *st_find(A->id);
        const float D = std::hypot(B->x - A->x, B->y - A->y), slope = (B->z - A->z) / (std::max)(D, 1.f);
        const auto whole = st_arc(s.sli_path, A->x, A->y, A->z, A->h, B->x, B->y, B->z, slope, slope);
        const float gap = c.prm->crossings ? 4.4f : 0.f; // (the zebras go on across it)
        if (whole.length < 2.f * gap + 2.f) return st_say(i18n::tr_lit("El cruce es muy chico para un cantero."));
        const auto r = street::make_median(street::piece(whole, gap, whole.length - gap), A->end == static_cast<bool>(s.mirror));
        const auto f = st_write(r, "cantero_cruce", {});
        if (f.empty()) return;
        push_undo("median_through");
        junc_spawn(f, r.cx, r.cy, r.cz, true);
        // nobody drives over it: the avenue goes straight on or turns to its kerb, the side streets only that
        for (const auto& e : ends) {
            editor::JunctionLaneRule u;
            u.spline_id = e.id;
            const bool axis = e.id == A->id || e.id == B->id;
            u.moves.assign(8, static_cast<std::uint8_t>((axis ? editor::kMoveStraight : editor::kMoveKerb) | editor::kMoveNone));
            u.moves[0] = static_cast<std::uint8_t>(u.moves[0] | editor::kMoveKerb);
            std::erase_if(c.prm->lane_rules, [&](const auto& q) { return q.spline_id == e.id; });
            c.prm->lane_rules.push_back(std::move(u));
        }
        c.prm->median_ext = false;
        st_redo_with(c);
        st_done();
        st_say(i18n::tr_lit("El cantero sigue por el cruce: las calles laterales sólo doblan hacia su mano. Otro clic lo saca."));
    };

    // ---- the metrobus' own lights ----
    auto st_bus_lights = [&](bool on) {
        std::unordered_set<std::int32_t> done;
        for (const auto& c : st_chains())
            for (const auto& [id, dir] : c) {
                std::vector<std::array<float, 2>> at;
                if (const auto* s = st_find(id)) st_ends(*s, at);
                for (const auto& p : at) {
                    auto x = st_cross(id, p[0], p[1], 60.f);
                    if (x.obj == 0 || done.count(x.obj) || !x.prm->signals.enabled || x.prm->signals.bus_own == on) continue;
                    x.prm->signals.bus_own = on;
                    x.prm->pole_opts.clear();
                    done.insert(x.obj);
                    st_redo_with(x);
                }
            }
        return static_cast<int>(done.size());
    };
    st.bus_lights = [&](bool on) { return st_bus_lights(on); };

    // ---- drawn by its corners ----
    // points -> the pieces: straight on, bending at each corner as wide as fits (up to st.draw_r); the same slope all along
    auto st_draw_pieces = [&](const std::vector<StreetTools::Pt>& p) {
        std::vector<map::SplineInst> v;
        const auto sli = st_sli();
        if (sli.empty() || p.size() < 2) return v;
        constexpr float kD = 57.2957795f;
        if (st.draw_kind == 0 && p[0].on && p.size() == 2) { // on from the end it was hooked to, in one bend
            const float c = std::hypot(p[1].x - p[0].x, p[1].y - p[0].y);
            const float turn = std::fabs(street_wrap((std::atan2(p[1].x - p[0].x, p[1].y - p[0].y) - p[0].h) * kD));
            if (c > 1.f && turn < 100.f) {
                auto s = st_arc(sli, p[0].x, p[0].y, p[0].z, p[0].h, p[1].x, p[1].y, p[1].z, 0.f, 0.f);
                s.start_grad = s.end_grad = (p[1].z - p[0].z) / (std::max)(static_cast<float>(s.length), 1.f) * 100.f;
                v.push_back(s);
                return v;
            }
        }
        const std::size_t n = p.size() - 1;
        std::vector<float> len(n), h(n), cut(p.size(), 0.f), turn(p.size(), 0.f);
        for (std::size_t i = 0; i < n; ++i) {
            len[i] = std::hypot(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
            h[i] = std::atan2(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
            if (len[i] < 1.f) return v;
        }
        for (std::size_t i = 1; i < n; ++i) {
            turn[i] = street_wrap((h[i] - h[i - 1]) * kD) / kD;
            const float t = std::tan(std::fabs(turn[i]) * 0.5f);
            if (std::fabs(turn[i]) > 2.9f) return v; // (straight back)
            if (std::fabs(turn[i]) < 0.01f) continue;
            const float room = (std::min)(len[i - 1] * (i == 1 ? 1.f : 0.5f), len[i] * (i == n - 1 ? 1.f : 0.5f));
            cut[i] = (std::min)(room, st.draw_r * t);
            if (room - cut[i] < 0.5f) cut[i] = room;
        }
        for (std::size_t i = 0; i < n; ++i) {
            const float sx = std::sin(h[i]), cy = std::cos(h[i]), l = len[i] - cut[i] - cut[i + 1];
            map::SplineInst s{};
            s.sli_path = sli;
            s.heading_deg = h[i] * kD;
            if (l > 0.02f) {
                s.position.x = p[i].x + sx * cut[i], s.position.y = p[i].y + cy * cut[i];
                s.length = l;
                v.push_back(s);
            }
            if (i + 1 < n && cut[i + 1] > 0.f) {
                const float R = cut[i + 1] / std::tan(std::fabs(turn[i + 1]) * 0.5f);
                s.position.x = p[i + 1].x - sx * cut[i + 1], s.position.y = p[i + 1].y - cy * cut[i + 1];
                s.radius = turn[i + 1] > 0.f ? R : -R;
                s.length = R * std::fabs(turn[i + 1]);
                v.push_back(s);
            }
        }
        float all = 0.f, on = 0.f;
        for (const auto& s : v) all += s.length;
        const float g = (p.back().z - p.front().z) / (std::max)(all, 1.f);
        for (auto& s : v) {
            s.position.z = p.front().z + g * on;
            s.start_grad = s.end_grad = g * 100.f;
            s.delta_height = g * s.length;
            on += s.length;
        }
        return v;
    };
    // with its parallels, each a row of its own: the first is the street itself
    auto st_draw_rows = [&](const std::vector<StreetTools::Pt>& p) {
        std::vector<std::vector<map::SplineInst>> rows{st_draw_pieces(p)};
        if (rows[0].empty()) rows.clear();
        for (int k = 1; !rows.empty() && st.draw_par && k <= st.par_n; ++k) {
            std::vector<map::SplineInst> r;
            for (const auto& s : rows[0])
                if (auto q = street::beside(s, (st.par_right ? 1.f : -1.f) * static_cast<float>(k) * st.par); q.length > 0.5f) r.push_back(std::move(q));
            rows.push_back(std::move(r));
        }
        return rows;
    };
    auto st_draw_points = [&]() { return st.draw_kind <= 1 ? std::size_t{2} : static_cast<std::size_t>(st.draw_kind) + 1; };
    // where a click would put a point: the end of a street near there, else the ground
    auto st_draw_at = [&](float x, float y, float z) {
        StreetTools::Pt p;
        p.x = x, p.y = y, p.z = z;
        float bd = 6.f;
        for (const auto& s : edit_splines) {
            if (std::fabs(s.position.x - x) > s.length + 8.f || std::fabs(s.position.y - y) > s.length + 8.f || panel.imgui_state().hidden_spline_ids.count(s.id) || !lc_has_cars(s)) continue;
            for (const bool end : {false, true}) {
                const auto e = spline::evaluate_spline(s, end ? static_cast<float>(s.length) : 0.f);
                const float d = std::hypot(e.x - x, e.y - y);
                if (d >= bd) continue;
                bd = d;
                p.x = e.x, p.y = e.y, p.z = e.z, p.h = e.heading_rad + (end ? 0.f : 3.14159265f), p.on = true;
            }
        }
        return p;
    };
    auto st_draw_lay = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto rows = st_draw_rows(st.pts);
        const auto pts = st.pts;
        st.pts.clear();
        if (rows.empty()) return st_say(st_sli().empty() ? i18n::tr_lit("Elegí una calle en el mapa o un .sli en el catálogo.") : i18n::tr_lit("Esos puntos no dan una calle: probá con esquinas más abiertas."));
        push_undo("street_draw");
        std::vector<std::int32_t> ids;
        for (const auto& v : rows) {
            const std::size_t from = ids.size();
            for (const auto& s : v) ids.push_back(st_add(s));
            for (std::size_t i = from; i < ids.size(); ++i)
                if (auto* s = st_find(ids[i])) {
                    s->prev_id = i > from ? ids[i - 1] : 0, s->next_id = i + 1 < ids.size() ? ids[i + 1] : 0;
                    upsert_transient_spline(*s);
                }
        }
        if (lc.join) { // its crossings with what it meets, but not where it goes on from a street or in itself
            std::vector<std::array<float, 2>> no;
            for (const auto* p : {&pts.front(), &pts.back()})
                if (p->on) no.push_back({p->x, p->y});
            for (const auto& v : rows)
                for (std::size_t i = 1; i < v.size(); ++i) no.push_back({v[i].position.x, v[i].position.y});
            for (const auto id : ids) {
                const auto* s = st_find(id);
                if (!s) continue;
                for (const auto& [x, y] : lc_meets(*s)) {
                    const auto close = [x = x, y = y](float d) { return [x, y, d](const auto& q) { return std::hypot(q[0] - x, q[1] - y) < d; }; };
                    if (std::any_of(no.begin(), no.end(), close(4.f))) continue;
                    no.push_back({x, y});
                    st.make.emplace_back(x, y);
                    st.waiting = true;
                }
            }
        }
        st_done();
        st_say(st.make.empty() ? i18n::tr_lit("Calle puesta (Ctrl+Z la deshace)") : i18n::tr_lit("Calle puesta; se están haciendo sus cruces..."));
    };

    // ---- its shape ----
    // how: 0 straight from one end of the row to the other, 1 the same slope all along, 2 on the ground
    auto st_shape = [&](int how) {
        namespace i18n = omsi::ui::i18n;
        const auto chains = st_chains();
        if (chains.empty()) return st_say(i18n::tr_lit("Elegí una o más calles con carriles para autos."));
        std::unordered_set<std::int32_t> mine;
        for (const auto& c : chains)
            for (const auto& q : c) mine.insert(q.first);
        std::vector<std::array<float, 2>> at;
        std::vector<map::SplineInst> to;
        float steep = 0.f;
        for (const auto& c : chains) {
            const std::size_t n = c.size();
            std::vector<float> x(n + 1), y(n + 1), z(n + 1), run(n + 1, 0.f), g(n + 1, 0.f);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& s = *st_find(c[i].first);
                const auto a = spline::evaluate_spline(s, c[i].second > 0 ? 0.f : static_cast<float>(s.length)), b = spline::evaluate_spline(s, c[i].second > 0 ? static_cast<float>(s.length) : 0.f);
                if (i == 0) x[0] = a.x, y[0] = a.y, z[0] = a.z;
                x[i + 1] = b.x, y[i + 1] = b.y, z[i + 1] = b.z;
                run[i + 1] = run[i] + s.length;
            }
            const float all = (std::max)(run[n], 0.1f), C = std::hypot(x[n] - x[0], y[n] - y[0]);
            if (how == 0 && C < 2.f) continue; // (a ring)
            const auto slope_of = [&](std::size_t i, bool end) { // of the row, as it is now
                const auto& s = *st_find(c[i].first);
                const float L = s.length, t = (end == (c[i].second > 0)) ? L - 0.1f : 0.f;
                return (spline::evaluate_spline(s, t + 0.1f).z - spline::evaluate_spline(s, t).z) / 0.1f * static_cast<float>(c[i].second);
            };
            if (how != 2) {
                const float k = (z[n] - z[0]) / (how == 0 ? C : all);
                for (std::size_t i = 0; i <= n; ++i) z[i] = z[0] + (z[n] - z[0]) * run[i] / all, g[i] = k;
            } else {
                // (its ends stay where a crossing or another street holds them)
                const auto held = [&](std::size_t i, std::int32_t id) { return st_goes_on(x[i], y[i], mine) || st_cross(id, x[i], y[i], 60.f).obj != 0; };
                const bool h0 = held(0, c.front().first), h1 = held(n, c.back().first);
                for (std::size_t i = 0; i <= n; ++i)
                    if (!(i == 0 && h0) && !(i == n && h1)) z[i] = sample_terrain_editor_xy(x[i], y[i]);
                for (std::size_t i = 0; i <= n; ++i) {
                    const std::size_t a = i == 0 ? 0 : i - 1, b = i == n ? n : i + 1;
                    g[i] = (z[b] - z[a]) / (std::max)(run[b] - run[a], 0.1f);
                }
                if (h0) g[0] = slope_of(0, false);
                if (h1) g[n] = slope_of(n - 1, true);
            }
            for (std::size_t i = 0; i < n; ++i) {
                auto s = *st_find(c[i].first);
                st_ends(s, at);
                const bool fwd = c[i].second > 0;
                const std::size_t a = fwd ? i : i + 1, b = fwd ? i + 1 : i;
                const float sg = fwd ? 1.f : -1.f;
                if (how == 0) {
                    const float ux = (x[n] - x[0]) / C, uy = (y[n] - y[0]) / C, d = C * run[a] / all;
                    s.position.x = x[0] + ux * d, s.position.y = y[0] + uy * d;
                    s.heading_deg = std::atan2(ux * sg, uy * sg) * 57.2957795f;
                    s.length = C * std::fabs(run[b] - run[a]) / all;
                    s.radius = 0.f;
                    s.skew_start = s.skew_end = 0.f;
                }
                s.position.z = z[a];
                s.start_grad = g[a] * sg * 100.f, s.end_grad = g[b] * sg * 100.f;
                s.delta_height = z[b] - z[a];
                s.is_spline_h = s.use_delta_height = true;
                s.set_id = 0;
                steep = (std::max)({steep, std::fabs(s.start_grad), std::fabs(s.end_grad), std::fabs(s.delta_height) / (std::max)(static_cast<float>(s.length), 0.1f) * 100.f});
                st_ends(s, at);
                to.push_back(s);
            }
        }
        if (to.empty()) return st_say(i18n::tr_lit("Esas calles forman un anillo: no se pueden enderezar."));
        push_undo("street_shape");
        for (const auto& s : to)
            if (auto* q = st_find(s.id)) *q = s, st_redraw(*q);
        st_done();
        st_redo_ends(at);
        char b[200];
        std::snprintf(b, sizeof b, i18n::tr_lit("%d calles, pendiente máxima %.1f %% (Ctrl+Z lo deshace)"), static_cast<int>(to.size()), steep);
        st_say(b);
    };
    auto st_flip = [&](const map::SplineInst& s) { // the same line from its end to its start (no links)
        auto o = s;
        const auto e = spline::evaluate_spline(s, s.length);
        const auto slope = [&](float t) { return (spline::evaluate_spline(s, t + 0.1f).z - spline::evaluate_spline(s, t).z) * 1000.f; }; // percent
        o.position.x = e.x, o.position.y = e.y, o.position.z = e.z;
        o.heading_deg = street_wrap(e.heading_rad * 57.2957795f + 180.f);
        o.radius = -s.radius;
        o.start_grad = -slope(s.length - 0.1f), o.end_grad = -slope(0.f);
        o.delta_height = s.position.z - e.z;
        o.cant_start = -s.cant_end, o.cant_end = -s.cant_start;
        o.skew_start = s.skew_end, o.skew_end = s.skew_start;
        o.next_id = o.prev_id = 0;
        o.local_length = o.length_accum = 0.f;
        o.set_id = 0;
        return o;
    };
    // the other way round: what was its left is its right
    auto st_reverse = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto chains = st_chains();
        std::unordered_set<std::int32_t> mine;
        for (const auto& c : chains)
            for (const auto& q : c) mine.insert(q.first);
        if (mine.empty()) return st_say(i18n::tr_lit("Elegí una o más calles con carriles para autos."));
        push_undo("street_reverse");
        std::vector<std::array<float, 2>> at;
        for (auto& o : edit_splines) { // (links from streets that stay as they are)
            if (mine.count(o.id) || (!mine.count(o.next_id) && !mine.count(o.prev_id))) continue;
            if (mine.count(o.next_id)) o.next_id = 0;
            if (mine.count(o.prev_id)) o.prev_id = 0;
            upsert_transient_spline(o);
        }
        for (const auto id : mine) {
            auto* p = st_find(id);
            if (!p) continue;
            const auto s = *p;
            *p = st_flip(s);
            p->next_id = mine.count(s.prev_id) ? s.prev_id : 0, p->prev_id = mine.count(s.next_id) ? s.next_id : 0;
            st_ends(*p, at);
            st_redraw(*p);
        }
        st_done();
        st_redo_ends(at);
        st_say(std::to_string(mine.size()) + i18n::tr_lit(" calles dadas vuelta: izquierda y derecha, y la mano, cambiaron de lado (Ctrl+Z lo deshace)"));
    };
    // pieces of the row that go on alike become one
    auto st_join = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto chains = st_chains();
        const auto alike = [&](const map::SplineInst& a, const map::SplineInst& b) {
            const float ka = std::fabs(a.radius) < 0.01f ? 0.f : 1.f / a.radius, kb = std::fabs(b.radius) < 0.01f ? 0.f : 1.f / b.radius;
            const auto e = spline::evaluate_spline(a, a.length);
            const float ga = (e.z - spline::evaluate_spline(a, a.length - 0.1f).z) * 10.f, gb = (spline::evaluate_spline(b, 0.1f).z - b.position.z) * 10.f;
            const float ma = (e.z - a.position.z) / (std::max)(static_cast<float>(a.length), 0.1f), eb = spline::evaluate_spline(b, b.length).z, mb = (eb - b.position.z) / (std::max)(static_cast<float>(b.length), 0.1f);
            if (std::hypot(e.x - b.position.x, e.y - b.position.y) > 0.05f || std::fabs(e.z - b.position.z) > 0.03f) return false;
            return a.sli_path == b.sli_path && a.mirror == b.mirror && std::fabs(ka - kb) < 2e-4f && std::fabs(street_wrap(e.heading_rad * 57.2957795f - b.heading_deg)) < 0.5f &&
                   std::fabs(ga - gb) < 0.004f && std::fabs(ma - mb) < 0.03f && std::fabs(a.cant_end - b.cant_start) < 0.1f && a.path_rules.size() == b.path_rules.size();
        };
        int n = 0;
        for (auto& c : chains)
            for (std::size_t i = 0; i + 1 < c.size();) {
                const auto [ia, da] = c[i];
                const auto [ib, db] = c[i + 1];
                const auto *a = st_find(da > 0 ? ia : ib), *b = st_find(da > 0 ? ib : ia); // a, then b, as they are laid
                if (da != db || !a || !b || !alike(*a, *b)) {
                    ++i;
                    continue;
                }
                if (n++ == 0) push_undo("street_join");
                const auto s = *a, t = *b;
                const auto e = spline::evaluate_spline(t, t.length);
                auto* k = st_find(s.id);
                if (!k) break;
                k->length = s.length + t.length;
                k->delta_height = e.z - s.position.z;
                k->end_grad = t.end_grad;
                k->is_spline_h = k->use_delta_height = true;
                k->cant_end = t.cant_end, k->skew_end = t.skew_end;
                k->next_id = t.next_id;
                k->set_id = 0;
                for (auto& o : edit_splines)
                    if (o.id == t.next_id && o.prev_id == t.id) o.prev_id = s.id, upsert_transient_spline(o);
                st_kin(s.id, t.id); // (a crossing at the far end holds this one from now on)
                st_redraw(*k);
                erase_spline_by_id(t.id);
                st_kin_fix({s.id});
                c[i] = {s.id, da};
                c.erase(c.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            }
        if (n == 0) return st_say(i18n::tr_lit("No hay tramos seguidos iguales para unir (mismo tipo, curva y pendiente)."));
        st_done();
        st_say(std::to_string(n) + i18n::tr_lit(" uniones hechas (Ctrl+Z lo deshace)"));
    };
    auto st_split = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* p = st_find(at.id);
        if (!p) return;
        if (at.along < 1.f || at.along > p->length - 1.f) return st_say(i18n::tr_lit("Muy cerca de la punta."));
        push_undo("street_split");
        const auto [a, b] = st_cut(at.id, at.along, at.along);
        if (auto *s = st_find(a), *t = st_find(b); s && t) {
            s->next_id = b, t->prev_id = a;
            upsert_transient_spline(*s), upsert_transient_spline(*t);
        }
        st_done();
        st_say(i18n::tr_lit("Calle cortada en dos (Ctrl+Z lo deshace)"));
    };
    // the whole road picked: from crossing to crossing, or through them
    auto st_pick_road = [&]() {
        std::vector<std::int32_t> ids;
        for (const int i : row_splines()) ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
        ids = st_run(ids, (std::max)(1, st.scope));
        group_sel_spl.clear();
        for (const auto id : ids)
            for (std::size_t i = 0; i < edit_splines.size(); ++i)
                if (edit_splines[i].id == id) group_sel_spl.push_back(static_cast<int>(i));
        group_sel_spl_ids = ids;
        st_say(std::to_string(ids.size()) + omsi::ui::i18n::tr_lit(" tramos elegidos"));
    };

    // and what runs beside them on the same level (rails, kerbs, the other carriageway): moved then as one
    auto st_pick_beside = [&]() {
        std::vector<std::int32_t> ids;
        for (const int i : row_splines()) ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
        const std::size_t had = ids.size();
        std::unordered_set<std::int32_t> in(ids.begin(), ids.end());
        for (const auto& o : edit_splines) {
            if (in.count(o.id) || panel.imgui_state().hidden_spline_ids.count(o.id)) continue;
            const auto m = spline::evaluate_spline(o, o.length * 0.5f);
            for (std::size_t k = 0; k < had; ++k) {
                const auto* s = st_find(ids[k]);
                if (!s || std::fabs(s->position.x - m.x) > s->length + 30.f || std::fabs(s->position.y - m.y) > s->length + 30.f) continue;
                const float a = street_along(*s, m.x, m.y);
                if (a < 0.f || a > s->length) continue;
                const auto e = spline::evaluate_spline(*s, a);
                const float turn = std::fabs(street_wrap((e.heading_rad - m.heading_rad) * 57.2957795f));
                if (std::hypot(e.x - m.x, e.y - m.y) > 28.f || std::fabs(e.z - m.z) > 1.5f || (std::min)(turn, 180.f - turn) > 6.f) continue;
                ids.push_back(o.id);
                in.insert(o.id);
                break;
            }
        }
        group_sel_spl.clear();
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (in.count(edit_splines[i].id)) group_sel_spl.push_back(static_cast<int>(i));
        group_sel_spl_ids = ids;
        st_say(std::to_string(ids.size() - had) + omsi::ui::i18n::tr_lit(" al costado sumadas: ahora se mueven juntas"));
    };

    // ---- one road in two at a free end ----
    struct StFork {
        std::int32_t id = 0;
        std::vector<map::SplineInst> arms; // left, right
    };
    // shape: 0 a Y, 1 straight on with a road leaving to the right, 2 to the left. Their kerbs come apart by a metre
    auto st_fork_plan = [&](float x, float y) {
        StFork f;
        float bd = 14.f;
        bool end = false;
        for (const auto& s : edit_splines) {
            if (std::fabs(s.position.x - x) > s.length + 15.f || std::fabs(s.position.y - y) > s.length + 15.f || panel.imgui_state().hidden_spline_ids.count(s.id) || !lc_has_cars(s)) continue;
            for (const bool e : {false, true}) {
                const auto p = spline::evaluate_spline(s, e ? static_cast<float>(s.length) : 0.f);
                if (const float d = std::hypot(p.x - x, p.y - y); d < bd) bd = d, f.id = s.id, end = e;
            }
        }
        const auto* s = st_find(f.id);
        if (!s) return f;
        const auto p = spline::evaluate_spline(*s, end ? static_cast<float>(s->length) : 0.f);
        if (st_goes_on(p.x, p.y, {s->id})) return f;
        for (const auto& [oid, key] : lc.objs) // (a crossing has it already)
            if (const auto it = lc.by_path.find(key); it != lc.by_path.end() && std::find(it->second.ids.begin(), it->second.ids.end(), s->id) != it->second.ids.end())
                for (const auto& o : edit_objects)
                    if (o.id == oid && std::hypot(o.position.x - p.x, o.position.y - p.y) < it->second.reach + 12.f) return f;
        const auto half = [](const std::filesystem::path& sli) {
            const auto d = spline::load_sli_shared(sli);
            const auto e = d ? street::edges(*d) : street::Edges{};
            return (std::max)({std::fabs(e.l), std::fabs(e.r), 2.f});
        };
        auto slip = st.fork_shape != 0 && st.fork_slip ? st_kind() : std::filesystem::path{};
        if (slip.empty()) slip = s->sli_path;
        const auto &ls = st.fork_shape == 2 ? slip : s->sli_path, &rs = st.fork_shape == 1 ? slip : s->sli_path;
        const float hl = half(ls), hr = half(rs), gore = 1.f, A = st.fork_angle * 0.0174532925f;
        const float h = p.heading_rad + (end ? 0.f : 3.14159265f);
        const float xl = st.fork_shape == 0 ? -(hl + gore * 0.5f) : st.fork_shape == 1 ? 0.f : -(hl + hr + gore);
        const float xr = st.fork_shape == 0 ? hr + gore * 0.5f : st.fork_shape == 1 ? hl + hr + gore : 0.f;
        const float al = st.fork_shape == 0 ? -A * 0.5f : st.fork_shape == 1 ? 0.f : -A, ar = st.fork_shape == 0 ? A * 0.5f : st.fork_shape == 1 ? A : 0.f;
        const float D = (std::clamp)((std::max)(std::fabs(xl), std::fabs(xr)) * 4.f, 15.f, 80.f); // (1 in 4)
        const auto near_ = spline::evaluate_spline(*s, end ? s->length - 0.5f : 0.5f);
        const float slope = (std::clamp)((p.z - near_.z) / 0.5f, -0.08f, 0.08f);
        const bool grounded = std::fabs(p.z - sample_terrain_editor_xy(p.x, p.y)) < 0.8f;
        for (const bool right : {false, true}) {
            const float u = right ? xr : xl, g = h + (right ? ar : al), z = p.z + slope * D;
            const float ax = p.x + std::sin(h) * D + std::cos(h) * u, ay = p.y + std::cos(h) * D - std::sin(h) * u;
            const float bx = ax + std::sin(g) * st.fork_len, by = ay + std::cos(g) * st.fork_len;
            const float zb = grounded ? sample_terrain_editor_xy(bx, by) : z, k = (std::clamp)((zb - z) / st.fork_len, -0.08f, 0.08f);
            auto q = st_arc(right ? rs : ls, ax, ay, z, g, bx, by, z + k * st.fork_len, k, k);
            q.mirror = s->mirror;
            f.arms.push_back(end ? q : st_flip(q)); // (its lanes go on as the road's)
            f.arms.back().mirror = s->mirror;
        }
        return f;
    };
    auto st_fork = [&](float x, float y) {
        namespace i18n = omsi::ui::i18n;
        const auto f = st_fork_plan(x, y);
        if (f.arms.empty()) return st_say(i18n::tr_lit("Hacé clic en la punta libre de una calle: que no siga ni llegue a un cruce."));
        push_undo("street_fork");
        StreetTools::Redo r;
        r.fresh = true;
        r.ids = {f.id};
        for (const auto& a : f.arms) r.ids.push_back(st_add(a));
        r.prm = std::make_shared<editor::JunctionParams>();
        r.prm->quiet = true;
        r.prm->corner_radius = 3.f;
        st.todo.push_back(std::move(r));
        st.waiting = true;
        st_done();
        st_say(i18n::tr_lit("Bifurcación puesta; se está haciendo su unión... Seguí las ramas con \"Dibujar con clics\"."));
    };

    // ---- against the edge of another ----
    // the picked street goes along the clicked one, sidewalk to sidewalk, at its height: as long as they go together
    auto st_stick = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto which = row_splines();
        const auto* t0 = st_find(at.id);
        if (which.size() != 1 || !t0) return st_say(i18n::tr_lit("Elegí una sola calle, y después hacé clic en la otra."));
        const auto s = edit_splines[static_cast<std::size_t>(which.front())], t = *t0;
        if (s.id == t.id) return st_say(i18n::tr_lit("Esa es la elegida: hacé clic en la otra calle."));
        const auto ds = spline::load_sli_shared(s.sli_path), dt = spline::load_sli_shared(t.sli_path);
        if (!ds || !dt) return;
        const auto es = street::edges(*ds), et = street::edges(*dt);
        // how far each reaches to the right and to the left of the way it runs
        const auto reach = [](const street::Edges& e, bool mirror, bool right) { return right != mirror ? e.r : -e.l; };
        const auto a = spline::evaluate_spline(s, 0.f), b = spline::evaluate_spline(s, s.length), c = spline::evaluate_spline(s, s.length * 0.5f);
        float u = street_along(t, a.x, a.y), v = street_along(t, b.x, b.y);
        const bool fwd = v >= u;
        if (!fwd) std::swap(u, v);
        u = (std::clamp)(u, 0.f, static_cast<float>(t.length)), v = (std::clamp)(v, 0.f, static_cast<float>(t.length));
        if (v - u < 3.f) return st_say(i18n::tr_lit("Esas calles no van una al lado de la otra."));
        const auto m = spline::evaluate_spline(t, (std::clamp)(street_along(t, c.x, c.y), 0.f, static_cast<float>(t.length)));
        const bool right = (c.x - m.x) * std::cos(m.heading_rad) - (c.y - m.y) * std::sin(m.heading_rad) >= 0.f;
        const float off = (reach(et, t.mirror, right) + reach(es, s.mirror, right != fwd)) * (right ? 1.f : -1.f);
        auto q = street::beside(street::piece(t, u, v), off);
        if (q.length < 1.f) return st_say(i18n::tr_lit("No entra dentro de esa curva."));
        if (!fwd) q = st_flip(q);
        q.id = s.id, q.sli_path = s.sli_path, q.mirror = s.mirror, q.path_rules = s.path_rules, q.flags = s.flags, q.terrain_align = s.terrain_align;
        q.set_id = 0, q.prev_id = q.next_id = 0;
        push_undo("street_stick");
        std::vector<std::array<float, 2>> ends;
        st_ends(s, ends);
        for (auto& o : edit_splines) { // (it is not end to end any more)
            if (o.id == s.id || (o.next_id != s.id && o.prev_id != s.id)) continue;
            if (o.next_id == s.id) o.next_id = 0;
            if (o.prev_id == s.id) o.prev_id = 0;
            upsert_transient_spline(o);
        }
        if (auto* p = st_find(s.id)) *p = q, st_redraw(*p);
        st_ends(q, ends);
        st_done();
        st_redo_ends(ends);
        st_say(i18n::tr_lit("Calle pegada al borde de la otra (Ctrl+Z lo deshace)"));
    };

    // ---- a lane more, little by little over the whole street ----
    auto st_grow = [&](int side) { // of the way it is laid, > 0 right
        namespace i18n = omsi::ui::i18n;
        const auto which = row_splines();
        if (which.size() != 1) return st_say(i18n::tr_lit("Elegí una sola calle."));
        const auto s = edit_splines[static_cast<std::size_t>(which.front())];
        const auto def = spline::load_sli_shared(s.sli_path);
        if (s.length < 14.f || s.length > 500.f) return st_say(i18n::tr_lit("La calle tiene que medir entre 14 y 500 m."));
        const int k = s.mirror ? -side : side;
        std::string err;
        const auto wide = def ? street::with_lane(*def, k) : std::nullopt;
        const auto sli = wide ? street::write_variant(*wide, s.sli_path, cfg.omsi_root, "carril", err) : std::filesystem::path{};
        if (sli.empty()) return st_say(err.empty() ? i18n::tr_lit("Esa calle no tiene carriles para autos.") : err);
        // (two metres of each stay at its ends, for what they are joined to)
        const auto r = street::make_widening(street::piece(s, 2.f, s.length - 2.f), k, true);
        const auto f = st_write(r, "ensanche", {});
        if (f.empty()) return;
        push_undo("street_grow");
        std::vector<std::array<float, 2>> at;
        st_ends(s, at);
        const auto [a, b] = st_cut(s.id, 2.f, s.length - 2.f);
        if (auto* q = st_find(b)) q->sli_path = sli, st_redraw(*q);
        junc_spawn(f, r.cx, r.cy, r.cz, true);
        st_done();
        st_redo_ends(at);
        st_say(i18n::tr_lit("La calle suma un carril de a poco, de principio a fin (Ctrl+Z lo deshace)"));
    };

    // ---- a deck under it as it lies ----
    auto st_deck = [&](bool on) {
        namespace i18n = omsi::ui::i18n;
        struct Do {
            std::int32_t id;
            std::filesystem::path sli;
        };
        std::vector<Do> v;
        std::string err;
        for (const auto& c : st_chains())
            for (const auto& [id, dir] : c) {
                const auto* s = st_find(id);
                if (!s) continue;
                const auto was = st_base(s->sli_path, kStDeck);
                if (!on) {
                    if (!was.empty()) v.push_back({id, was});
                    continue;
                }
                const auto from = was.empty() ? s->sli_path : was;
                const auto def = spline::load_sli_shared(from);
                if (!def) continue;
                const auto f = street::write_variant(street::with_deck(*def, static_cast<street::Deck>(static_cast<int>(street::Deck::girder) + st.rise.style)), from, cfg.omsi_root, "puente", err);
                if (f.empty()) continue;
                st_mark(f, from, kStDeck);
                v.push_back({id, f});
            }
        if (v.empty()) return st_say(!err.empty() ? err : on ? i18n::tr_lit("Elegí una o más calles con carriles para autos.") : i18n::tr_lit("Esas calles no tienen un tablero puesto con estas herramientas."));
        push_undo("street_deck");
        const auto pil = street::pillar_sco(cfg.omsi_root);
        const float under = st.rise.style == 0 ? 1.45f : st.rise.style == 1 ? 0.5f : st.rise.style == 2 ? 0.7f : 1.65f;
        int posts = 0;
        for (const auto& d : v) {
            auto* s = st_find(d.id);
            if (!s) continue;
            s->sli_path = d.sli;
            if (on) s->terrain_align = 0;
            st_redraw(*s);
            const auto now = *s;
            // (the pillars under it anew, or none)
            std::vector<std::int32_t> gone;
            for (const auto& o : edit_objects) {
                if (o.sco_path.filename() != pil.filename() || std::fabs(o.position.x - now.position.x) > now.length + 5.f || std::fabs(o.position.y - now.position.y) > now.length + 5.f) continue;
                const float a = street_along(now, o.position.x, o.position.y);
                if (a < -1.f || a > now.length + 1.f) continue;
                const auto e = spline::evaluate_spline(now, (std::clamp)(a, 0.f, static_cast<float>(now.length)));
                if (std::hypot(e.x - o.position.x, e.y - o.position.y) < 1.f) gone.push_back(o.id);
            }
            for (const auto id : gone) junc_remove_obj(id);
            if (!on || !st.rise.pillars) continue;
            for (float t = 9.f; t < now.length; t += 18.f) {
                const auto e = spline::evaluate_spline(now, t);
                if (e.z - under - sample_terrain_editor_xy(e.x, e.y) < 1.5f) continue;
                bool free = true;
                for (const auto& o : edit_splines) { // (not on a road or a track down there)
                    if (o.id == now.id || std::fabs(o.position.x - e.x) > o.length + 15.f || std::fabs(o.position.y - e.y) > o.length + 15.f) continue;
                    const auto w = spline::evaluate_spline(o, (std::clamp)(street_along(o, e.x, e.y), 0.f, static_cast<float>(o.length)));
                    float lo = 0.f, hi = 0.f;
                    if (e.z - w.z < 2.f || !street_span(o, lo, hi) || (!st_has_rails(o) && !lc_has_cars(o))) continue;
                    if (std::hypot(w.x - e.x, w.y - e.y) < (std::max)(-lo, hi) + 1.2f) free = false;
                }
                if (free && !pil.empty() && st_put(pil, e.x, e.y, e.z - under, e.heading_rad * 57.2957795f)) ++posts;
            }
        }
        terrain_align_gpu_dirty = true;
        st_done();
        char b[200];
        std::snprintf(b, sizeof b, on ? i18n::tr_lit("Tablero en %d calles, %d columnas (Ctrl+Z lo deshace)") : i18n::tr_lit("Tablero sacado de %d calles"), static_cast<int>(v.size()), posts);
        st_say(b);
    };

    // ---- the streets' left panel ----
    // (what a button asks for is done in st_tick: the panel is half drawn here, and holds the street's old values)
    auto st_scope_combo = [&]() {
        namespace i18n = omsi::ui::i18n;
        const char* how[] = {i18n::tr_lit("Sólo lo elegido"), i18n::tr_lit("Hasta los cruces"), i18n::tr_lit("Por los cruces, mientras sea la misma calle")};
        ImGui::Combo("##st_scope", &st.scope, how, 3);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Hasta dónde llegan los cambios de mano, carriles, tipo, forma, puente, Metrobús y farolas. Las flechas verdes muestran qué calles son."));
    };
    // The left panel of the streets (ui/street_menu): what can be done, by subjects. What a button asks for is done in st_tick.
    ui::set_street_panel([&]() {
        namespace i18n = omsi::ui::i18n;
        namespace sm = omsi::ui::street_menu;
        namespace dm = omsi::ui::demo;
        using D = dm::Id;
        using G = sm::Page;
        const auto L = [](const char* s) { return i18n::tr_lit(s); };
        const auto which = row_splines();
        const map::SplineInst* one = nullptr;
        for (const int i : which)
            if (lc_has_cars(edit_splines[static_cast<std::size_t>(i)])) {
                one = &edit_splines[static_cast<std::size_t>(i)];
                break;
            }
        if (!one && !which.empty()) return; // (rails, fences: only their values, below)
        st.panel_t = glfwGetTime(); // (also with no street picked: drawing and adding start from there)
        sm::Info info;
        if (one) {
            const auto def = spline::load_sli_shared(one->sli_path);
            int f = 0, g = 0, b = 0;
            if (!def) return; // (its .sli went away since)
            for (const auto& p : def->paths)
                if (p.typ == 0) ++(p.direction == 2 ? b : (p.direction == 1) != static_cast<bool>(one->mirror) ? g : f);
            const auto c = street::carriageway(*def);
            char t[160];
            if (which.size() > 1) std::snprintf(t, sizeof t, L("%d calles elegidas"), static_cast<int>(which.size()));
            else if (b > 0) std::snprintf(t, sizeof t, L("Un carril para las dos manos, calzada de %.1f m"), c.r - c.l);
            else std::snprintf(t, sizeof t, L("Carriles: %d de ida, %d de vuelta · %.1f m de ancho"), f, g, c.r - c.l);
            info.name = path_utf8(one->sli_path.stem()), info.about = t, info.picked = static_cast<int>(which.size());
        }
        info.done = [&]() { st.pick = StreetTools::none, st.pts.clear(); };
        info.all = [&]() { st.open = true; };
        info.scope = [&]() {
            const char* how[3] = {L("Sólo ésta"), L("Hasta el cruce"), L("Toda la calle")};
            const float w = (ImGui::GetContentRegionAvail().x - 12.f) / 3.f;
            for (int i = 0; i < 3; ++i) {
                const bool on = st.scope == i;
                if (i) ImGui::SameLine(0.f, 6.f);
                if (on) ImGui::PushStyleColor(ImGuiCol_Button, omsi::ui::theme::rgb(omsi::ui::theme::accent)), ImGui::PushStyleColor(ImGuiCol_Text, omsi::ui::theme::rgb(omsi::ui::theme::crust));
                if (ImGui::Button(how[i], ImVec2(w, 32.f))) st.scope = i;
                if (on) ImGui::PopStyleColor(2);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", L("Hasta dónde llegan los cambios de mano, carriles, tipo, forma, puente, Metrobús y farolas. Las flechas verdes muestran qué calles son."));
            }
        };
        std::vector<sm::Item> all;
        all.reserve(48);
        // done at once, on the street picked / a tool that waits for its click on the map
        const auto act = [&](G page, const char* group, D pic, const char* name, const char* text, std::function<void()> fn, bool off = false) {
            all.push_back({page, group, pic, name, text, [&, fn = std::move(fn)]() { st.act = fn; }, true, false, off, nullptr});
        };
        const auto pick = [&](G page, const char* group, D pic, const char* name, const char* text, int k, std::function<void()> more = nullptr, bool off = false) {
            const bool on = st.pick == k && !(k == StreetTools::walk && st.sym_on);
            all.push_back({page, group, pic, name, text,
                           [&, k, on]() {
                               st.pick = on ? static_cast<int>(StreetTools::none) : k, st.pts.clear();
                               if (k == StreetTools::walk) st.sym_on = false, st.walk_from = false;
                           },
                           false, on, off, std::move(more)});
        };
        const auto shape = [&](int kind) {
            return [&, kind]() { st.draw_kind = kind, st.pts.clear(), st.pick = StreetTools::draw; };
        };
        const auto drawing = [&](D pic, const char* name, int kind) {
            const bool on = st.pick == StreetTools::draw && st.draw_kind == kind;
            all.push_back({G::Draw, L("Punto por punto"), pic, name,
                           L("Del tipo del .sli del catálogo, o de la calle elegida. Cerca de la punta de otra calle se engancha a ella, con su altura. Donde cruza otras se hacen los cruces."),
                           shape(kind), false, on, false, nullptr});
        };
        const auto wide = []() { ImGui::SetNextItemWidth(-FLT_MIN); };
        const auto metres = [&, wide](const char* name, float* v, float lo, float hi, const char* fmt) { // (the name over its slider)
            ImGui::TextUnformatted(name, ImGui::FindRenderedTextEnd(name));
            wide();
            ImGui::PushID(v);
            ImGui::SliderFloat("##m", v, lo, hi, fmt);
            ImGui::PopID();
        };
        const auto many = [&, wide](const char* name, int* v, int lo, int hi) {
            ImGui::TextUnformatted(name);
            wide();
            ImGui::PushID(v);
            ImGui::SliderInt("##n", v, lo, hi);
            ImGui::PopID();
        };

        // ---- draw ----
        drawing(D::DrawCurve, L("Seguir una calle, con curva"), 0);
        drawing(D::DrawStraight, L("Recta"), 1);
        drawing(D::DrawCorner, L("Con una esquina redondeada"), 2);
        drawing(D::DrawTwoCorners, L("Con dos esquinas redondeadas"), 3);
        pick(G::Draw, L("Todo de una vez"), D::Blocks, L("Manzanas"), L("Poner las manzanas, con sus cruces"), StreetTools::blocks, [&, metres, many]() {
            many(L("A lo ancho"), &st.bx, 1, 8), many(L("A lo largo"), &st.by, 1, 8);
            metres(L("Ancho de la manzana"), &st.bw, 50.f, 400.f, "%.0f m"), metres(L("Largo de la manzana"), &st.bh, 50.f, 400.f, "%.0f m");
        });
        act(G::Draw, L("Todo de una vez"), D::Parallel, L("Paralelas a las elegidas"), L("Hacer las paralelas"), [&]() { st_parallel(); });
        // ---- crossings ----
        all.push_back({G::Cross, L("Unir"), D::Full, L("Crear cruce / rotonda"), L("Une calles que terminan en un hueco: arma el asfalto, las veredas, la pintura y los carriles para el tránsito."),
                       [&]() { st.act = [&]() { junc_set_active(true); }; }, false, false, false, nullptr});
        pick(G::Cross, L("Unir"), D::Oval, L("Rotonda ovalada"), L("Poner la rotonda; las calles que la tocan entran"), StreetTools::oval, [&, metres]() {
            metres(L("Medio largo"), &st.oa, 15.f, 80.f, "%.0f m");
            st.ob = (std::clamp)(st.ob, st.oa * 0.5f, st.oa);
            metres(L("Medio ancho"), &st.ob, st.oa * 0.5f, st.oa, "%.0f m");
        });
        pick(G::Cross, L("Unir"), D::ForkY, L("Bifurcación"), L("Clic en la punta libre de una calle: se abre en dos. Forma y ángulo en \"Más opciones\"."), StreetTools::fork, [&, metres]() {
            const char* forks[] = {i18n::tr_lit("En Y"), i18n::tr_lit("Sigue derecho y sale una a la derecha"), i18n::tr_lit("Sigue derecho y sale una a la izquierda")};
            static constexpr D ids[3] = {D::ForkY, D::ForkR, D::ForkL};
            dm::combo(D::ForkY, "##fork", &st.fork_shape, forks, ids, 3);
            metres(L("Ángulo"), &st.fork_angle, 10.f, 70.f, "%.0f°");
        });
        pick(G::Cross, L("Unir"), D::Level, L("Paso a nivel"), L("Hacer el paso donde una vía corta la calle"), StreetTools::level);
        pick(G::Cross, L("Cambiar los que hay"), D::MedianThrough, L("Cantero por el cruce"), L("Clic en un cruce: el cantero de la avenida sigue entero. Otro clic lo saca."), StreetTools::median);
        pick(G::Cross, L("Cambiar los que hay"), D::Zone, L("Rehacer los cruces de una zona"), L("Vuelve a hacer cada cruce con sus mismas opciones y sus calles como están ahora. Sirve también para los del mapa generado."),
             StreetTools::zone, [&, metres]() { metres(L("Radio de la zona"), &st.zone_r, 20.f, 400.f, "%.0f m"); });
        act(G::Cross, L("Cambiar los que hay"), D::Again, L("Rehacer sus cruces"), nullptr, [&]() {
            std::vector<std::array<float, 2>> at;
            for (const auto& r : st_chains())
                for (const auto& q : r)
                    if (const auto* s = st_find(q.first)) st_ends(*s, at);
            push_undo("redo_crossings");
            int n = 0;
            for (const auto& p : at) n += st_redo_at(p[0], p[1], 45.f, true);
            st_say(n ? std::to_string(n) + i18n::tr_lit(" cruces: se están rehaciendo...") : i18n::tr_lit("Ahí no hay cruces hechos por Feditor."));
        });
        // ---- lanes ----
        act(G::Lanes, L("Sumar un carril"), D::LaneMoreL, L("A la izquierda"), nullptr, [&]() { st_lane(true, -1); });
        act(G::Lanes, L("Sumar un carril"), D::LaneMoreR, L("A la derecha"), nullptr, [&]() { st_lane(true, 1); });
        act(G::Lanes, L("Sacar un carril"), D::LaneLessL, L("De la izquierda"), nullptr, [&]() { st_lane(false, -1); });
        act(G::Lanes, L("Sacar un carril"), D::LaneLessR, L("De la derecha"), nullptr, [&]() { st_lane(false, 1); });
        act(G::Lanes, L("Hacia dónde van los autos"), D::OneWay, L("Mano única"), L("Todos los carriles en el sentido de la flecha verde."), [&]() { st_ways(0); });
        act(G::Lanes, L("Hacia dónde van los autos"), D::WayBack, L("Al revés"), L("Todos los carriles contra la flecha verde."), [&]() { st_ways(1); });
        act(G::Lanes, L("Hacia dónde van los autos"), D::TwoWay, L("Doble mano"), nullptr, [&]() { st_ways(2); });
        act(G::Lanes, L("Que crezca de a poco"), D::Smooth, L("Sumar de a poco, izquierda"), L("Un carril más que crece a lo largo de toda esta calle, en el sentido en que está puesta."), [&]() { st_grow(-1); });
        act(G::Lanes, L("Que crezca de a poco"), D::Smooth, L("Sumar de a poco, derecha"), L("Un carril más que crece a lo largo de toda esta calle, en el sentido en que está puesta."), [&]() { st_grow(1); });
        // ---- things on it ----
        pick(G::Add, L("Para el colectivo"), D::Stop, L("Parada"), nullptr, StreetTools::stop, [&, wide]() {
            const char* kinds[] = {i18n::tr_lit("Poste"), i18n::tr_lit("Refugio")};
            wide(), ImGui::Combo("##stop", &st.stop_kind, kinds, 2);
            wide(), ImGui::InputTextWithHint("##stop_name", L("Nombre"), st.stop_name, sizeof st.stop_name);
        });
        pick(G::Add, L("Para el colectivo"), D::Bay, L("Dársena"), L("Del lado del mouse. La vereda se angosta hasta 1,5 m y lo que falta sale hacia afuera. Los autos no entran."), StreetTools::bay, [&, metres]() {
            metres(L("Largo para parar"), &st.bay_len, 4.f, 80.f, "%.0f m"), metres(L("Hondo"), &st.bay_deep, 1.5f, 6.f, "%.1f m");
        });
        pick(G::Add, L("Para cruzar y frenar"), D::WalkBars, L("Senda de vereda a vereda"), L("Un clic en cada vereda. Se adapta a lo que haya abajo: calles distintas, cruces, objetos o terreno."), StreetTools::walk);
        pick(G::Add, L("Para cruzar y frenar"), D::Hump, L("Lomo o badén"), nullptr, StreetTools::bump, [&, metres]() {
            const char* kinds[] = {i18n::tr_lit("Lomo de burro"), i18n::tr_lit("Cruce peatonal elevado"), i18n::tr_lit("Badén")};
            static constexpr D ids[3] = {D::Hump, D::WalkRaised, D::Ditch};
            dm::combo(D::Hump, "##bump", &st.bump_kind, kinds, ids, 3);
            metres(L("Alto"), &st.bump_cm, 3.f, 12.f, "%.0f cm");
        });
        pick(G::Add, L("Para doblar y salir"), D::TurnLane, L("Carril de giro"), L("Clic cerca del cruce: un carril más sólo para doblar, con flechas pintadas."), StreetTools::turn,
             [&, metres]() { metres(L("Largo del carril de giro"), &st.turn_len, 8.f, 150.f, "%.0f m"); });
        pick(G::Add, L("Para doblar y salir"), D::Drive, L("Entrada de garaje"), nullptr, StreetTools::drive, [&, metres]() { metres(L("Ancho de la entrada"), &st.drive_w, 2.5f, 10.f, "%.1f m"); });
        pick(G::Add, L("Para doblar y salir"), D::DeadEnd, L("Terminar sin salida"), nullptr, StreetTools::dead, [&]() { dm::check(D::DeadEnd, L("Con círculo para dar la vuelta"), &st.circle); });
        act(G::Add, L("Al costado"), D::LampRow, L("Farolas y cables"), L("Poner la fila"), [&]() { st_lamps(); });
        all.push_back({G::Add, L("Al costado"), D::Sign, L("Carteles y marcas"), L("Marcas, carteles, rejas e isletas"), [&]() { st.open = true, st.go = 2; }, false, false, false, nullptr});
        // ---- shape ----
        act(G::Shape, L("Emparejar"), D::Straighten, L("Enderezar"), L("Una recta de punta a punta."), [&]() { st_shape(0); });
        act(G::Shape, L("Emparejar"), D::EvenGrade, L("Pendiente pareja"), L("La misma pendiente de punta a punta."), [&]() { st_shape(1); });
        act(G::Shape, L("Emparejar"), D::OnGround, L("Apoyar en el terreno"), L("Las puntas de cada tramo a la altura del terreno; las que tocan un cruce u otra calle quedan."), [&]() { st_shape(2); });
        act(G::Shape, L("Emparejar"), D::Reverse, L("Dar vuelta"), L("El principio pasa a ser el final: la izquierda y la derecha cambian."), [&]() { st_reverse(); });
        pick(G::Shape, L("Cortar, unir y pegar"), D::CutClick, L("Cortar en dos"), nullptr, StreetTools::split);
        act(G::Shape, L("Cortar, unir y pegar"), D::Join, L("Unir tramos iguales"), L("Los tramos seguidos del mismo tipo, curva y pendiente quedan en uno."), [&]() { st_join(); });
        pick(G::Shape, L("Cortar, unir y pegar"), D::StickBeside, L("Pegar al borde de otra"), L("Clic en otra calle: la elegida se le pone al lado, vereda con vereda, con su misma curva y altura."), StreetTools::stick, nullptr, !one);
        act(G::Shape, L("Elegir más"), D::WholeRoad, L("Elegir la calle entera"), nullptr, [&]() { st_pick_road(); });
        act(G::Shape, L("Elegir más"), D::PickBeside, L("Sumar las de al lado"), L("Elige también lo que corre paralelo a menos de 28 m (la otra calzada, vías, cordones), para moverlo todo junto."), [&]() { st_pick_beside(); });
        // ---- kind ----
        const auto kind = st_kind();
        act(G::Kind, nullptr, D::CopyKind, L("Copiar este tipo"), L("Para ponérselo después a otras calles."), [&, sli = one ? one->sli_path : std::filesystem::path{}]() {
            st.kind = sli;
            st_say(i18n::tr_lit("Tipo copiado: ") + path_utf8(sli.stem()));
        });
        act(G::Kind, nullptr, D::PutKind, st.kind.empty() ? L("Poner el del catálogo") : L("Poner el copiado"), nullptr,
            [&]() {
                std::vector<std::int32_t> ids;
                for (const int i : st_scope()) ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
                st_retype(ids, st_kind());
            },
            kind.empty());
        pick(G::Kind, nullptr, D::ClickKind, L("Cambiar con un clic, de cruce a cruce"), L("Cada calle que toques toma ese tipo, entera de un cruce al otro, y los cruces se rehacen."), StreetTools::retype, nullptr, kind.empty());
        // ---- bridge, Metrobus ----
        act(G::Bridge, nullptr, D::Rise, L("Subir o bajar..."), L("Puentes, trincheras y túneles con sus rampas."), [&]() { st.open = true, st.go = 1, st_rise_begin(); });
        const bool bare = !one || st_base(one->sli_path, kStDeck).empty(), usual = !one || st_plain_of(one->sli_path).empty();
        act(G::Bridge, nullptr, D::Deck, bare ? L("Poner tablero") : L("Sacar tablero"), L("Un puente bajo la calle como está, sin moverla."), [&, bare]() { st_deck(bare); });
        act(G::Bus, nullptr, D::Metrobus, usual ? L("Pasar a Metrobús") : L("Sacar el Metrobús"), L("Los carriles del medio quedan para colectivos, con cordón y SOLO BUS. Si la avenida es angosta se le agrega un carril por lado."),
            [&, usual]() { st_metrobus(usual); });
        pick(G::Bus, nullptr, D::Station, L("Poner una estación"), nullptr, StreetTools::station, [&, wide, metres]() {
            wide(), ImGui::InputTextWithHint("##station", L("Nombre"), st.stop_name, sizeof st.stop_name);
            metres(L("Largo del andén"), &st.plat_len, 18.f, 80.f, "%.0f m");
        });

        ImGui::BeginDisabled(view_only || edit_mode != EditMode::None || st.rise.on);
        sm::draw(st.menu, info, all);
        if (st.menu.open && (st.menu.page == G::Home || st.menu.page == G::Draw || st.menu.page == G::Cross)) {
            ImGui::SeparatorText(L("Automático al crear con N"));
            ImGui::PushStyleColor(ImGuiCol_Text, ui::theme::rgb(ui::theme::muted));
            ImGui::TextWrapped("%s", L("Con todo apagado, la calle queda tal como la ponés."));
            ImGui::PopStyleColor();
            dm::check(D::CrossTouch, L("Cruce al arrimar una calle a otra"), &lc.join);
            dm::check(D::CrossClick, L("Cruces y calles al costado con un clic"), &lc.click, L("Donde se juntan calles, el clic hace el cruce; en medio de una, abre otra al costado."));
            dm::check(D::Again, L("Los cruces siguen a sus calles"), &lc.adapt);
            dm::check(D::Length, L("Mostrar largo, radio y ángulos en el mapa"), &lc.guides);
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
    });
