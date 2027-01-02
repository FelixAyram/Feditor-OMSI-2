// MOD: "Alinear spline a la de abajo" (G + Alt, or the inspector switch) and "Conjunto de spline".
//
// Conform: while G moves a spline over a road (any spline with a deck under it), the spline is laid on it -
// start at the cursor's point on the road, heading / radius of the road at that lateral offset (R - offset),
// heights / gradients / delta H / cant fitted so its body rides the chosen clearance above the deck
// (omsi::editor::conform_single, analytic: no rays, cheap enough for every frame). On release the exact parts
// are worked out (omsi::editor::conform_parts): one spline when one is enough, else a set.
//
// Set: the parts are real splines (that is what the .map holds, with a [feditor_spline_set] tag each that
// Omsi.exe skips). Part 0 carries the whole set as one spline (set_* fields, relative to the part). With
// "Conjunto de spline" on, selecting any part selects part 0 and it shows the whole set as one spline (the
// other parts hidden, the .map still gets the real part 0 from spline_set_stash); every edit of it re-fits the
// heights to the road; when it is let go the parts are laid again from it. With the switch off each part is a
// spline of its own, and changing one dissolves the set (undo brings it back).

    struct ConformBaseCached {
        std::uint64_t sig = 0;
        std::shared_ptr<omsi::editor::ConformBase> base; // null: no deck (no .sli / no profile)
    };
    std::unordered_map<std::int32_t, ConformBaseCached> conform_base_cache;
    auto spline_full_sig = [](const map::SplineInst& s) -> std::uint64_t {
        std::uint64_t h = 1469598103934665603ull;
        auto mixf = [&](float v) {
            std::uint32_t u = 0;
            std::memcpy(&u, &v, 4);
            h = (h ^ u) * 1099511628211ull;
        };
        mixf(s.position.x);
        mixf(s.position.y);
        mixf(s.position.z);
        mixf(s.heading_deg);
        mixf(s.length);
        mixf(s.radius);
        mixf(s.start_grad);
        mixf(s.end_grad);
        mixf(s.delta_height);
        mixf(s.cant_start);
        mixf(s.cant_end);
        mixf((s.use_delta_height || s.is_spline_h) ? 1.f : 0.f);
        mixf(s.mirror ? 1.f : 0.f);
        h = (h ^ std::hash<std::wstring>{}(s.sli_path.native())) * 1099511628211ull;
        return h;
    };
    // the part's shape, rounded (an edit of one part of a set shows here); its place is checked apart
    auto spline_part_sig = [](const map::SplineInst& s) -> std::uint64_t {
        std::uint64_t h = 1469598103934665603ull;
        auto mixq = [&](float v, float q) {
            const auto n = static_cast<std::int64_t>(std::llround(static_cast<double>(v) / q));
            h = (h ^ static_cast<std::uint64_t>(n)) * 1099511628211ull;
        };
        float dh = s.heading_deg - s.set_heading;
        while (dh > 180.f) dh -= 360.f;
        while (dh <= -180.f) dh += 360.f;
        mixq(dh, 0.05f);
        mixq(s.length, 0.01f);
        mixq(s.radius, 0.05f);
        mixq(s.start_grad, 0.01f);
        mixq(s.end_grad, 0.01f);
        mixq((s.use_delta_height || s.is_spline_h) ? s.delta_height : 0.f, 0.005f);
        mixq(s.cant_start, 0.01f);
        mixq(s.cant_end, 0.01f);
        mixq(s.mirror ? 1.f : 0.f, 1.f);
        h = (h ^ std::hash<std::wstring>{}(s.sli_path.filename().native())) * 1099511628211ull;
        return h;
    };
    auto conform_base_for = [&](const map::SplineInst& sp) -> const omsi::editor::ConformBase* {
        const std::uint64_t sig = spline_full_sig(sp);
        auto& e = conform_base_cache[sp.id];
        if (e.sig != sig || (!e.base && e.sig == 0)) {
            e.sig = sig;
            e.base.reset();
            if (const auto def = spline::load_sli_shared(sp.sli_path)) {
                if (auto b = omsi::editor::make_conform_base(sp, *def))
                    e.base = std::make_shared<omsi::editor::ConformBase>(std::move(*b));
            }
        }
        return e.base.get();
    };
    // The roads around a spot (the decks a spline laid there may sit on): every spline but the one being laid
    // and the parts of its own set.
    struct ConformScene {
        std::vector<const omsi::editor::ConformBase*> list;
        std::int32_t excl_id = 0;
        std::uint64_t excl_set = 0;
        omsi::editor::ConformWorld w;
    };
    auto conform_scene_fill = [&](ConformScene& sc, float cx, float cy, float r) {
        sc.list.clear();
        for (const auto& sp : edit_splines) {
            if (sp.id == sc.excl_id || (sc.excl_set != 0 && sp.set_id == sc.excl_set)) continue;
            if (!(sp.length > 0.05f)) continue;
            const float dx = sp.position.x - cx, dy = sp.position.y - cy;
            const float reach = r + sp.length + 40.f;
            if (dx * dx + dy * dy > reach * reach) continue;
            const auto* b = conform_base_for(sp);
            if (!b) continue;
            const float bx = b->bx - cx, by = b->by - cy;
            if (bx * bx + by * by > (b->br + r) * (b->br + r)) continue;
            sc.list.push_back(b);
        }
        sc.w.nearby = [&sc](float, float, std::vector<const omsi::editor::ConformBase*>& out) {
            out.insert(out.end(), sc.list.begin(), sc.list.end());
        };
        sc.w.by_id = [&, psc = &sc](std::int32_t id) -> const omsi::editor::ConformBase* {
            if (id == 0 || id == psc->excl_id) return nullptr;
            const map::SplineInst* sp = find_spline_by_id(id);
            if (!sp || (psc->excl_set != 0 && sp->set_id == psc->excl_set)) return nullptr;
            return conform_base_for(*sp);
        };
    };
    auto conform_top_for = [&](const map::SplineInst& s) -> std::optional<omsi::editor::ConformTop> {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def) return std::nullopt;
        return omsi::editor::conform_top_from_def(*def);
    };
    auto conform_opts_ui = [&]() {
        const auto& st = panel.imgui_state();
        omsi::editor::ConformOptions o;
        o.align_rotation = st.conform_rotation;
        o.align_radius = st.conform_radius;
        o.same_start = st.conform_same_start;
        o.to_end = st.conform_to_end;
        o.clearance = (std::clamp)(st.conform_clearance_cm, 0.f, 50.f) * 0.01f;
        return o;
    };

    // ---- live: G drag ----------------------------------------------------------------------------------------
    struct ConformDragState {
        std::int32_t sid = 0;   // the spline laid on a road during this G (0 = none)
        omsi::editor::ConformOptions opt{};
        std::int32_t base_id = 0;
        std::uint64_t sig = 0;  // the spline as last laid (still so when idle again = placed, not cancelled)
    } conform_drag;
    std::string conform_last_fail;
    double conform_fail_status_t = 0.0;
    std::int32_t conform_commit_pending = 0; // set by the G's PLACE, done by spline_sets_tick
    // Lays `s` on the road under the cursor. Returns false (s untouched) when there is none.
    auto conform_fail = [&](const char* why) -> bool {
        conform_last_fail = why;
        const double now = glfwGetTime();
        if (now - conform_fail_status_t > 0.5) {
            conform_fail_status_t = now;
            panel.set_status(std::string(omsi::ui::i18n::tr_lit("Alinear a la spline de abajo: ")) +
                             omsi::ui::i18n::tr_lit(why));
            log::info(std::string("conform: ") + why);
        }
        return false;
    };
    // What "Alinear a la spline de abajo" sees: the cursor's ray down to the deck it met and the edges of that road
    // spline (cyan), so it is clear which spline it is laying on. Drawn the frame it is worked out.
    auto conform_viz_draw = [&](const omsi::editor::SurfaceHit& h, float ox, float oy, float oz) {
        if (!ImGui::GetCurrentContext() || !h.base) return;
        float mx_ = 0.f, my_ = 0.f, fw_ = 1.f, fh_ = 1.f;
        input::cursor_to_framebuffer(window, mx_, my_, fw_, fh_);
        const float asp_ = (fh_ > 0.f) ? fw_ / fh_ : 16.f / 9.f;
        float wvp_[16]{};
        camera.build_world_view_proj(asp_, wvp_);
        const ImVec2 disp_ = ImGui::GetIO().DisplaySize;
        const float kx_ = disp_.x / (std::max)(1.f, fw_), ky_ = disp_.y / (std::max)(1.f, fh_);
        auto scr = [&](float x, float y, float z, ImVec2& out) -> bool {
            float sx = 0.f, sy = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw_, fh_, wvp_, sx, sy)) return false;
            out = ImVec2(sx * kx_, sy * ky_);
            return true;
        };
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const auto& B = h.base->sp;
        const float L = (std::max)(B.length, 0.05f);
        const int n = (std::clamp)(static_cast<int>(L / 1.5f) + 2, 2, 96);
        const float edges[2] = {h.base->umin, h.base->umax};
        for (float u : edges) {
            if (B.mirror) u = -u;
            std::vector<ImVec2> pts;
            pts.reserve(static_cast<std::size_t>(n));
            for (int i = 0; i < n; ++i) {
                const float a = L * static_cast<float>(i) / static_cast<float>(n - 1);
                const auto e = spline::evaluate_spline(B, a, u, 0.f, std::nullopt, false);
                ImVec2 p;
                if (std::isfinite(e.z) && scr(e.x, e.y, e.z + 0.05f, p)) pts.push_back(p);
            }
            if (pts.size() >= 2) {
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), IM_COL32(0, 0, 0, 150), 0, 4.f);
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), IM_COL32(60, 230, 255, 240), 0, 2.2f);
            }
        }
        const auto at = spline::evaluate_spline(B, h.along, h.lat_world, 0.f, std::nullopt, false);
        ImVec2 ph, po;
        if (scr(at.x, at.y, h.z, ph)) {
            // the ray: from a little towards the camera down to the hit
            const float dx = ox - at.x, dy = oy - at.y, dz = oz - h.z;
            const float l = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float k = l > 1.e-3f ? (std::min)(6.f, l * 0.5f) / l : 0.f;
            if (scr(at.x + dx * k, at.y + dy * k, h.z + dz * k, po)) {
                dl->AddLine(po, ph, IM_COL32(0, 0, 0, 160), 3.5f);
                dl->AddLine(po, ph, IM_COL32(255, 235, 90, 240), 1.8f);
            }
            dl->AddCircleFilled(ph, 5.f, IM_COL32(255, 235, 90, 240));
            dl->AddCircle(ph, 5.f, IM_COL32(0, 0, 0, 200), 0, 1.5f);
        }
    };
    // Every spline `s` lies on, lit up from edge to edge. (Worked out before the interface's frame is open, which empties
    // the background list: drawn once it is. Drawn at once it never reached the screen.)
    auto conform_mark = [&](const map::SplineInst& s, const ConformScene& sc) {
        struct Mark {
            map::SplineInst sp;
            float lo, hi;
        };
        std::vector<Mark> on;
        const int n = (std::clamp)(static_cast<int>(s.length / 4.f) + 2, 3, 40);
        for (int i = 0; i < n; ++i) {
            const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(i) / static_cast<float>(n - 1), 0.f, 0.f, std::nullopt, false);
            const auto h = omsi::editor::surface_under(e.x, e.y, sc.w);
            if (!h || !h->base || std::any_of(on.begin(), on.end(), [&](const Mark& m) { return m.sp.id == h->base->sp.id; })) continue;
            on.push_back({h->base->sp, h->base->umin, h->base->umax});
        }
        if (on.empty()) return;
        early_draws.push_back([&, on = std::move(on)]() {
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            camera.build_world_view_proj(fh > 0.f ? fw / fh : 16.f / 9.f, wvp);
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            const float kx = disp.x / (std::max)(1.f, fw), ky = disp.y / (std::max)(1.f, fh);
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            for (const auto& m : on) {
                const float len = (std::max)(m.sp.length, 0.05f), side = m.sp.mirror ? -1.f : 1.f;
                const int k = (std::clamp)(static_cast<int>(len / 2.f) + 2, 2, 96);
                ImVec2 was[2]{};
                bool have = false;
                for (int i = 0; i < k; ++i) {
                    ImVec2 p[2]{};
                    bool ok = true;
                    for (int q = 0; q < 2 && ok; ++q) {
                        const auto e = spline::evaluate_spline(m.sp, len * static_cast<float>(i) / static_cast<float>(k - 1), side * (q ? m.hi : m.lo), 0.f, std::nullopt, false);
                        float sx = 0.f, sy = 0.f;
                        ok = std::isfinite(e.z) && world_to_screen(e.x, e.y, e.z + 0.05f, 0.f, 0.f, fw, fh, wvp, sx, sy) && std::fabs(sx) < 20000.f && std::fabs(sy) < 20000.f;
                        p[q] = ImVec2(sx * kx, sy * ky);
                    }
                    if (ok && have) {
                        dl->AddQuadFilled(was[0], was[1], p[1], p[0], IM_COL32(60, 230, 255, 60));
                        for (int q = 0; q < 2; ++q) dl->AddLine(was[q], p[q], IM_COL32(60, 230, 255, 240), 2.5f);
                    }
                    was[0] = p[0], was[1] = p[1], have = ok;
                }
            }
        });
    };
    std::int32_t conform_prev_base = 0; // the road laid on last frame (its prev / next are preferred at a joint)
    auto conform_drag_apply = [&](map::SplineInst& s, float mx, float my, float fw, float fh, float gx,
                                  float gy) -> bool {
        const auto ti = conform_top_for(s);
        if (!ti) return conform_fail("la spline que mueves no tiene perfil (.sli)");
        ConformScene sc;
        sc.excl_id = s.id;
        sc.excl_set = s.set_id;
        // (the ray may meet a deck far from the ground point when the camera looks flat: a wide search)
        conform_scene_fill(sc, gx, gy, (std::max)(s.length, 10.f) + 60.f);
        if (sc.list.empty()) return conform_fail("no hay splines con calzada cerca");
        // detected again every frame from the cursor's ray (never stuck to the first road it met)
        std::optional<omsi::editor::SurfaceHit> hit;
        float rox = gx, roy = gy, roz = 0.f;
        if (const auto ray = camera.make_pick_ray(mx, my, fw, fh)) {
            rox = ray->origin.x;
            roy = ray->origin.y;
            roz = ray->origin.z;
            hit = omsi::editor::ray_surface_hit(ray->origin.x, ray->origin.y, ray->origin.z, ray->dir.x, ray->dir.y,
                                                ray->dir.z, gx, gy, sc.w);
        } else {
            hit = omsi::editor::surface_under(gx, gy, sc.w);
        }
        if (!hit) {
            conform_prev_base = 0;
            return conform_fail("ninguna spline debajo del cursor");
        }
        // at a joint (two decks at the same height under the cursor) keep to the chain of the road it was on:
        // the same spline or its prev / next - no flicker between the two ends of the joint
        if (conform_prev_base != 0 && hit->base->sp.id != conform_prev_base) {
            if (const auto* pb = sc.w.by_id(conform_prev_base)) {
                const auto& P = pb->sp;
                const bool chained = hit->base->sp.id == P.prev_id || hit->base->sp.id == P.next_id;
                const float pa = omsi::editor::project_along(P, gx, gy);
                if (chained && pa >= -0.3f && pa <= P.length + 0.3f) {
                    if (const auto h2 = omsi::editor::surface_under(gx, gy, sc.w);
                        h2 && h2->base == pb && std::fabs(h2->z - hit->z) < 0.05f)
                        hit = h2;
                }
            }
        }
        conform_prev_base = hit->base->sp.id;
        early_draws.push_back([&, h = *hit, base = *hit->base, rox, roy, roz]() mutable {
            h.base = &base; // (its own copy: the splines may change before the frame is drawn)
            conform_viz_draw(h, rox, roy, roz);
        });
        const auto at = spline::evaluate_spline(hit->base->sp, hit->along, hit->lat_world, 0.f, std::nullopt, false);
        auto opt = conform_opts_ui();
        omsi::editor::ConformReport rep;
        map::SplineInst t = s;
        if (!omsi::editor::conform_single(t, *ti, at.x, at.y, sc.w, opt, &rep))
            return conform_fail("ninguna spline debajo del cursor");
        s = t;
        conform_mark(s, sc);
        conform_drag.sid = s.id;
        conform_drag.opt = opt;
        conform_drag.base_id = rep.base_id;
        conform_drag.sig = spline_full_sig(s);
        conform_last_fail.clear();
        return true;
    };
    // N, second step (dragging the end): the length up to the cursor along the spline, still on the road.
    auto conform_follow_apply = [&](map::SplineInst& s, float hx, float hy) -> bool {
        if (conform_drag.sid != s.id) return false;
        const auto ti = conform_top_for(s);
        if (!ti) return false;
        const float along = omsi::editor::project_along(s, hx, hy);
        map::SplineInst t = s;
        t.length = (std::max)(0.5f, along);
        ConformScene sc;
        sc.excl_id = s.id;
        sc.excl_set = s.set_id;
        conform_scene_fill(sc, s.position.x, s.position.y, t.length + 20.f);
        auto opt = conform_drag.opt;
        opt.same_start = opt.to_end = false;
        const auto e0 = spline::evaluate_spline(s, 0.f);
        if (!omsi::editor::conform_single(t, *ti, e0.x, e0.y, sc.w, opt, nullptr)) return false;
        s = t;
        conform_mark(s, sc);
        conform_drag.sig = spline_full_sig(s);
        return true;
    };

    // RR (dragging the end) with "Alinear a la spline de abajo": the radius / rotation from the road under its
    // start, the length up to the cursor along it, the heights on the deck - live, not only on release
    auto conform_rr_apply = [&](map::SplineInst& s, float hx, float hy) -> bool {
        const auto ti = conform_top_for(s);
        if (!ti) return false;
        const auto e0 = spline::evaluate_spline(s, 0.f, 0.f, 0.f, std::nullopt, false);
        ConformScene sc;
        sc.excl_id = s.id;
        sc.excl_set = s.set_id;
        conform_scene_fill(sc, e0.x, e0.y, (std::max)(s.length, 10.f) + 40.f);
        if (sc.list.empty()) return false;
        auto opt = conform_opts_ui();
        opt.same_start = opt.to_end = false;
        if (!opt.align_rotation && !opt.align_radius) return false;
        map::SplineInst t = s;
        if (!opt.align_rotation) {
            // free angle: the start's tangent points at the cursor
            const float dx = hx - e0.x, dy = hy - e0.y;
            if (dx * dx + dy * dy > 1.e-4f) t.heading_deg = std::atan2(dx, dy) * (180.f / 3.14159265f);
        }
        if (!omsi::editor::conform_single(t, *ti, e0.x, e0.y, sc.w, opt, nullptr)) return false;
        t.length = (std::max)(0.5f, omsi::editor::project_along(t, hx, hy));
        (void)omsi::editor::conform_single(t, *ti, e0.x, e0.y, sc.w, opt, nullptr); // (heights over the new length)
        s = t;
        conform_mark(s, sc);
        return true;
    };

    // ---- "Apoyar final sobre 3D" / "Alinear gradientes" while moving: terrain + the decks of the splines under it
    // (exact, cheap) + one ray at the end for objects; the full fit with rays over the whole body comes on release
    // (end_align_grad job).
    auto rest_live_apply = [&](map::SplineInst& s) {
        const auto& st = panel.imgui_state();
        if (!st.spawn_end_on_mesh || !(s.length > 0.05f)) return;
        ConformScene sc;
        sc.excl_id = s.id;
        sc.excl_set = s.set_id;
        const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
        conform_scene_fill(sc, mid.x, mid.y, s.length * 0.5f + 10.f);
        const auto ti = conform_top_for(s);
        const float zmin = ti ? ti->zmin : 0.f;
        // the real 3D under the centre line: a few rays along it (start, quarters, end), the body between them
        // read off that profile - objects (bridges, platforms, .sco decks) are seen while moving, not only on release
        constexpr int kSt = 5;
        std::array<float, kSt> rx{}, ry{}, rz{};
        for (int k = 0; k < kSt; ++k) {
            const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / (kSt - 1), 0.f, 0.f,
                                                   std::nullopt, false);
            rx[k] = e.x;
            ry[k] = e.y;
            rz[k] = sample_place_world_z_ex(e.x, e.y, 0, s.id, true);
        }
        auto ray_z = [&](float x, float y) -> float {
            float best = 1.e30f, z = rz[0];
            for (int k = 0; k + 1 < kSt; ++k) {
                const float dx = rx[k + 1] - rx[k], dy = ry[k + 1] - ry[k];
                const float l2 = dx * dx + dy * dy;
                float t = l2 > 1.e-6f ? ((x - rx[k]) * dx + (y - ry[k]) * dy) / l2 : 0.f;
                t = (std::clamp)(t, 0.f, 1.f);
                const float px = rx[k] + dx * t - x, py = ry[k] + dy * t - y;
                const float d2 = px * px + py * py;
                if (d2 < best) {
                    best = d2;
                    z = rz[k] + (rz[k + 1] - rz[k]) * t;
                }
            }
            return z;
        };
        auto fast = [&](float x, float y) -> std::optional<float> {
            float z = (std::max)(sample_terrain_editor_xy(x, y), ray_z(x, y));
            if (const auto h = omsi::editor::surface_under(x, y, sc.w)) z = (std::max)(z, h->z);
            return z;
        };
        const auto e = spline::evaluate_spline(s, s.length);
        if (!std::isfinite(e.x) || !std::isfinite(e.y)) return;
        const float gz = *fast(e.x, e.y);
        s.use_delta_height = true;
        s.is_spline_h = true;
        // (the body's lowest point on the surface, as the start is placed - not its origin)
        s.delta_height = gz + 0.01f - zmin - s.position.z;
        if (!st.end_align_grad || !ti) return;
        omsi::editor::HeightFitOptions ho;
        ho.keep_start_z = true;
        ho.fit_cant = false;
        ho.clearance = 0.01f;
        ho.noise = 0.005f;
        ho.samples_per_m = (std::clamp)(static_cast<int>(80.f / (std::max)(s.length, 1.f)), 1, 4);
        ho.fixed_start_grad = chained_start_grad(s);
        (void)omsi::editor::fit_heights(s, *ti, fast, ho);
    };

    // ---- Inspector "Adaptar a la superficie de abajo": the whole body laid on what is under it (terrain, 3D objects,
    // the decks of other splines) with the same least-squares fit as "Alinear a la spline de abajo" - one cubic for
    // the heights plus an even cant, never into the surface, so it follows it without the old wobble. A chained
    // start keeps its height and the gradient of the spline before it.
    auto surface_adapt_apply = [&](map::SplineInst& s) -> bool {
        if (!(s.length > 0.05f)) return false;
        const auto ti = conform_top_for(s);
        const omsi::editor::ConformTop top = ti ? *ti : omsi::editor::ConformTop{};
        ConformScene sc;
        sc.excl_id = s.id;
        sc.excl_set = s.set_id;
        const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
        conform_scene_fill(sc, mid.x, mid.y, s.length * 0.5f + 10.f);
        // each sample point asked once (rays for the 3D objects are the costly part)
        std::unordered_map<std::uint64_t, float> memo;
        auto surface = [&](float x, float y) -> std::optional<float> {
            std::uint32_t ux = 0, uy = 0;
            std::memcpy(&ux, &x, 4);
            std::memcpy(&uy, &y, 4);
            const std::uint64_t key = (static_cast<std::uint64_t>(ux) << 32) | uy;
            if (const auto it = memo.find(key); it != memo.end()) return it->second;
            float z = sample_place_world_z_ex(x, y, 0, s.id, true);
            if (!std::isfinite(z)) z = sample_terrain_editor_xy(x, y);
            if (const auto h = omsi::editor::surface_under(x, y, sc.w)) z = (std::max)(z, h->z);
            memo.emplace(key, z);
            return z;
        };
        const bool chained = chained_start_grad(s).has_value();
        omsi::editor::HeightFitOptions ho;
        ho.keep_start_z = chained;
        ho.fixed_start_grad = chained_start_grad(s);
        ho.fit_cant = true;
        ho.clearance = 0.01f;
        ho.noise = 0.01f; // (ray samples over meshes are a little rough: a smooth body over them)
        ho.samples_per_m = (std::clamp)(static_cast<int>(120.f / (std::max)(s.length, 1.f)), 1, 4);
        map::SplineInst t = s;
        if (!omsi::editor::fit_heights(t, top, surface, ho)) return false;
        s = t;
        return true;
    };

    // ---- grab snap (Ctrl+Alt while G / an arrow moves a .sco / .sli): vertex / edge / face under the mouse ----
    struct GrabSnap {
        bool hit = false;
        char kind = 'F'; // V / E / F
        float tx = 0.f, ty = 0.f, tz = 0.f;
        float tri[9]{};
        float ea[3]{}, eb[3]{};
        double t = 0.0;
        float mx = -1.e9f, my = -1.e9f;
    } grab_snap{};
    // Mouse ray against the visible 3D (the moved item excluded); fills grab_snap. Light: reused while the mouse
    // stays within 1 px for 50 ms (the triangle query walks the chunk once more after the nearest hit).
    auto grab_snap_update = [&](float mx, float my, float fw, float fh, std::int32_t oid, std::int32_t sid) -> bool {
        const double now = glfwGetTime();
        if (std::fabs(mx - grab_snap.mx) + std::fabs(my - grab_snap.my) < 1.f && now - grab_snap.t < 0.05)
            return grab_snap.hit;
        grab_snap.mx = mx;
        grab_snap.my = my;
        grab_snap.t = now;
        grab_snap.hit = false;
        const auto ray = camera.make_pick_ray(mx, my, fw, fh);
        if (!ray) return false;
        static std::vector<std::size_t> excl;
        exclude_chunks_for_place(oid, sid, excl);
        // what moves with the grab is no target either (it "snapped onto itself"): the splines re-meshed live by this
        // drag (a node's two splines, the chain that follows) and what hangs from the moved object
        for (const auto pid : spline_preview_ids)
            if (pid != sid)
                if (auto* g = find_spline_gpu(pid))
                    for (const auto c : g->chunks) excl.push_back(c);
        if (oid != 0) {
            static std::vector<std::int32_t> kids;
            kids.clear();
            for (const auto& o : edit_objects)
                if (o.varparent_id == oid) kids.push_back(o.id);
            for (const auto& sp : scene_places) {
                if (!sp.alive) continue;
                if (sp.parent_id == oid || (!kids.empty() && std::find(kids.begin(), kids.end(), sp.object_id) != kids.end()))
                    excl.push_back(sp.chunk);
            }
        }
        float tri[9]{};
        float t = 0.f;
        if (!renderer.pick_surface_hit_tri(ray->origin.x, ray->origin.y, ray->origin.z, ray->dir.x, ray->dir.y,
                                           ray->dir.z, excl.empty() ? nullptr : excl.data(), excl.size(), tri, &t))
            return false;
        const float hx = ray->origin.x + ray->dir.x * t, hy = ray->origin.y + ray->dir.y * t,
                    hz = ray->origin.z + ray->dir.z * t;
        const float asp = (fh > 0.f) ? fw / fh : 16.f / 9.f;
        float wvp[16]{};
        camera.build_world_view_proj(asp, wvp);
        auto sd2 = [&](float x, float y, float z) -> float {
            float sx = 0.f, sy = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw, fh, wvp, sx, sy)) return 1.e12f;
            return (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
        };
        // nearest corner, nearest point on an edge
        int bv = 0;
        float bv_d = 1.e12f;
        for (int v = 0; v < 3; ++v) {
            const float d = sd2(tri[v * 3], tri[v * 3 + 1], tri[v * 3 + 2]);
            if (d < bv_d) {
                bv_d = d;
                bv = v;
            }
        }
        int be = 0;
        float be_d = 1.e12f, bp[3]{};
        for (int e = 0; e < 3; ++e) {
            const float* a = &tri[e * 3];
            const float* b = &tri[((e + 1) % 3) * 3];
            const float abx = b[0] - a[0], aby = b[1] - a[1], abz = b[2] - a[2];
            const float l2 = abx * abx + aby * aby + abz * abz;
            const float u = l2 > 1.e-9f
                                ? (std::clamp)(((hx - a[0]) * abx + (hy - a[1]) * aby + (hz - a[2]) * abz) / l2, 0.f, 1.f)
                                : 0.f;
            const float p[3] = {a[0] + abx * u, a[1] + aby * u, a[2] + abz * u};
            const float d = sd2(p[0], p[1], p[2]);
            if (d < be_d) {
                be_d = d;
                be = e;
                bp[0] = p[0];
                bp[1] = p[1];
                bp[2] = p[2];
            }
        }
        const int mode = panel.imgui_state().grab_snap_mode;
        char kind = 'F';
        if (mode == 1) kind = 'V';
        else if (mode == 2) kind = 'E';
        else if (mode == 0) kind = bv_d < 16.f * 16.f ? 'V' : (be_d < 11.f * 11.f ? 'E' : 'F');
        std::memcpy(grab_snap.tri, tri, sizeof(tri));
        grab_snap.kind = kind;
        if (kind == 'V') {
            grab_snap.tx = tri[bv * 3];
            grab_snap.ty = tri[bv * 3 + 1];
            grab_snap.tz = tri[bv * 3 + 2];
        } else if (kind == 'E') {
            grab_snap.tx = bp[0];
            grab_snap.ty = bp[1];
            grab_snap.tz = bp[2];
            std::memcpy(grab_snap.ea, &tri[be * 3], sizeof(float) * 3);
            std::memcpy(grab_snap.eb, &tri[((be + 1) % 3) * 3], sizeof(float) * 3);
        } else {
            grab_snap.tx = hx;
            grab_snap.ty = hy;
            grab_snap.tz = hz;
        }
        grab_snap.hit = true;
        return true;
    };
    // Marker like the mesh editor's snap (cyan): dot / thick edge / filled triangle. Drawn in the ImGui pass.
    auto grab_snap_draw = [&](float fw, float fh, const float* wvp) {
        if (!grab_snap.hit || glfwGetTime() - grab_snap.t > 0.25) return;
        if (!ImGui::GetCurrentContext()) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float ox = vp ? vp->Pos.x : 0.f, oy = vp ? vp->Pos.y : 0.f;
        auto w2s = [&](float x, float y, float z, ImVec2& o) -> bool {
            float sx = 0.f, sy = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw, fh, wvp, sx, sy)) return false;
            o = ImVec2(sx + ox, sy + oy);
            return true;
        };
        const ImU32 col = IM_COL32(40, 220, 255, 255);
        ImVec2 a, b, c;
        if (w2s(grab_snap.tri[0], grab_snap.tri[1], grab_snap.tri[2], a) &&
            w2s(grab_snap.tri[3], grab_snap.tri[4], grab_snap.tri[5], b) &&
            w2s(grab_snap.tri[6], grab_snap.tri[7], grab_snap.tri[8], c)) {
            if (grab_snap.kind == 'F') dl->AddTriangleFilled(a, b, c, IM_COL32(40, 220, 255, 70));
            dl->AddTriangle(a, b, c, grab_snap.kind == 'F' ? col : IM_COL32(40, 220, 255, 110),
                            grab_snap.kind == 'F' ? 3.f : 1.5f);
        }
        if (grab_snap.kind == 'E' && w2s(grab_snap.ea[0], grab_snap.ea[1], grab_snap.ea[2], a) &&
            w2s(grab_snap.eb[0], grab_snap.eb[1], grab_snap.eb[2], b))
            dl->AddLine(a, b, col, 4.f);
        if (w2s(grab_snap.tx, grab_snap.ty, grab_snap.tz, a)) {
            dl->AddCircleFilled(a, grab_snap.kind == 'V' ? 8.f : 5.f, col);
            dl->AddCircle(a, grab_snap.kind == 'V' ? 9.4f : 6.4f, IM_COL32(0, 0, 0, 200), 14, 1.4f);
            const char* lbl = grab_snap.kind == 'V' ? "V" : (grab_snap.kind == 'E' ? "E" : "F");
            dl->AddText(ImVec2(a.x + 11.f, a.y - 18.f), col, lbl);
        }
    };
    // ---- sets --------------------------------------------------------------------------------------------------
    auto spline_set_new_id = [&]() -> std::uint64_t {
        static std::mt19937_64 rng{std::random_device{}() ^
                                   static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};
        std::uint64_t v = 0;
        while (v == 0) v = rng();
        return v;
    };
    auto alloc_spline_ids = [&](std::size_t n, std::vector<std::int32_t>& out) {
        std::unordered_set<std::int32_t> used;
        for (const auto& s : edit_splines) used.insert(s.id);
        for (const auto& s : transient_splines) used.insert(s.id);
        std::int32_t cand = next_spline_id();
        for (std::size_t k = 0; k < n; ++k) {
            while (used.count(cand) || editor_deleted_spline_ids.count(cand)) ++cand;
            out.push_back(cand);
            used.insert(cand);
            ++cand;
        }
    };
    auto erase_spline_by_id = [&](std::int32_t sid) {
        mark_editor_spline_deleted(sid);
        purge_path_rails_for_owner(sid, false);
        if (auto* g = find_spline_gpu(sid)) {
            g->alive = false;
            for (const std::size_t c : g->chunks) renderer.set_chunk_visible(c, false);
        }
        for (auto& mk : end_markers) {
            if (!mk.from_object && mk.owner_id == sid) {
                mk.alive = false;
                renderer.set_chunk_visible(mk.chunk, false);
            }
        }
        const int sel_id = (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                               ? edit_splines[static_cast<std::size_t>(selected_spline)].id
                               : 0;
        edit_splines.erase(std::remove_if(edit_splines.begin(), edit_splines.end(),
                                          [&](const map::SplineInst& s) { return s.id == sid; }),
                           edit_splines.end());
        transient_splines.erase(std::remove_if(transient_splines.begin(), transient_splines.end(),
                                               [&](const map::SplineInst& s) { return s.id == sid; }),
                                transient_splines.end());
        selected_spline = -1;
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].id == sel_id) selected_spline = static_cast<int>(i);
        group_sel_spl.clear();
        group_sel_spl_ids.clear();
    };
    auto set_parts_visible = [&](std::uint64_t set_id, std::int32_t except_id, bool vis) {
        for (const auto& s : edit_splines) {
            if (s.set_id != set_id || s.id == except_id) continue;
            if (auto* g = find_spline_gpu(s.id))
                for (const std::size_t c : g->chunks) renderer.set_chunk_visible(c, vis);
        }
    };
    // The set as one spline, as part `p` carries it.
    auto set_virtual_of = [](const map::SplineInst& p) {
        map::SplineInst v = p;
        v.position.x = p.position.x + p.set_dx;
        v.position.y = p.position.y + p.set_dy;
        v.position.z = p.position.z + p.set_dz;
        v.heading_deg = p.set_heading;
        v.length = p.set_length;
        v.radius = p.set_radius;
        v.local_length = 0.f;
        return v;
    };
    // Puts `parts` (from conform_parts, parts[0].id = the lead's id) in place of the lead's set (or of the lead
    // alone): ids reused, extra parts added, parts no longer needed removed. `v` is the set as one spline.
    auto spline_set_apply_parts = [&](std::int32_t lead_id, std::vector<map::SplineInst> parts,
                                      const map::SplineInst& v, std::uint32_t flags, float clearance) {
        const map::SplineInst* lead0 = find_spline_by_id(lead_id);
        if (!lead0 || parts.empty()) return;
        const std::uint64_t old_set = lead0->set_id;
        std::vector<std::int32_t> old_ids;
        if (old_set != 0) {
            std::vector<std::pair<std::int32_t, std::int32_t>> idx_id;
            for (const auto& s : edit_splines)
                if (s.set_id == old_set && s.id != lead_id) idx_id.emplace_back(s.set_index, s.id);
            std::sort(idx_id.begin(), idx_id.end());
            for (const auto& p : idx_id) old_ids.push_back(p.second);
        }
        const std::size_t n = parts.size();
        std::vector<std::int32_t> ids{lead_id};
        for (std::size_t i = 1; i < n && i - 1 < old_ids.size(); ++i) ids.push_back(old_ids[i - 1]);
        if (ids.size() < n) alloc_spline_ids(n - ids.size(), ids);
        const std::uint64_t set_id = n > 1 ? (old_set != 0 ? old_set : spline_set_new_id()) : 0;
        for (std::size_t i = 0; i < n; ++i) {
            auto& p = parts[i];
            p.id = ids[i];
            p.set_collapsed = false;
            if (n > 1) {
                p.set_id = set_id;
                p.set_index = static_cast<std::int32_t>(i);
                p.set_count = static_cast<std::int32_t>(n);
                p.set_dx = v.position.x - p.position.x;
                p.set_dy = v.position.y - p.position.y;
                p.set_dz = v.position.z - p.position.z;
                p.set_heading = v.heading_deg;
                p.set_length = v.length;
                p.set_radius = v.radius;
                p.set_clearance = clearance;
                p.set_flags = flags;
                p.set_sig = spline_part_sig(p);
            } else {
                p.set_id = 0;
                p.set_index = p.set_count = 0;
                p.set_sig = 0;
            }
        }
        // parts that are not needed any more
        for (std::size_t k = n > 1 ? n - 1 : 0; k < old_ids.size(); ++k) erase_spline_by_id(old_ids[k]);
        spline_set_stash.erase(lead_id);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& p = parts[i];
            map::SplineInst* cur = find_spline_by_id(p.id);
            if (cur) {
                *cur = p;
            } else {
                edit_splines.push_back(p);
                cur = &edit_splines.back();
            }
            upsert_transient_spline(*cur);
            persist_editor_xy(cur->position.x, cur->position.y);
            set_spline_chunk_offset(cur->id, 0.f, 0.f, 0.f);
            remesh_spline_one(*cur, false, false);
            clear_spline_wireframe(*cur);
            if (auto* g = find_spline_gpu(cur->id))
                for (const std::size_t c : g->chunks) renderer.set_chunk_visible(c, true);
        }
        refresh_editor_lists();
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].id == lead_id) {
                if (selected_spline >= 0) selected_spline = static_cast<int>(i);
                if (selected_spline == static_cast<int>(i)) show_spline_at(i);
            }
    };
    // Lays the set again from its one-spline form (the lead's set_* fields) and puts the parts in place.
    auto spline_set_relay = [&](std::int32_t lead_id) {
        const map::SplineInst* lead = find_spline_by_id(lead_id);
        if (!lead || lead->set_id == 0) return;
        const map::SplineInst v = lead->set_collapsed ? *lead : set_virtual_of(*lead);
        const auto ti = conform_top_for(v);
        if (!ti) return;
        ConformScene sc;
        sc.excl_id = lead_id;
        sc.excl_set = lead->set_id;
        const auto mid = spline::evaluate_spline(v, v.length * 0.5f);
        conform_scene_fill(sc, mid.x, mid.y, v.length * 0.5f + 10.f);
        omsi::editor::ConformOptions o;
        o.align_rotation = (lead->set_flags & 1u) != 0;
        o.clearance = lead->set_clearance;
        map::SplineInst top = v;
        top.set_collapsed = false;
        auto parts = omsi::editor::conform_parts(top, *ti, sc.w, o);
        spline_set_apply_parts(lead_id, std::move(parts), v, lead->set_flags, lead->set_clearance);
    };

    // On release of a G that laid the spline on a road: the exact parts (one spline, or a set).
    auto conform_commit = [&](std::int32_t sid) -> bool {
        if (conform_drag.sid != sid || sid == 0) return false;
        conform_drag.sid = 0;
        map::SplineInst* s = find_spline_by_id(sid);
        if (!s) return false;
        const auto ti = conform_top_for(*s);
        if (!ti) return false;
        ConformScene sc;
        sc.excl_id = sid;
        sc.excl_set = s->set_id;
        const auto mid = spline::evaluate_spline(*s, s->length * 0.5f);
        conform_scene_fill(sc, mid.x, mid.y, s->length * 0.5f + 10.f);
        omsi::editor::ConformReport rep;
        map::SplineInst top = *s;
        top.set_collapsed = false;
        auto parts = omsi::editor::conform_parts(top, *ti, sc.w, conform_drag.opt, &rep);
        const map::SplineInst v = top;
        const std::uint32_t flags = (conform_drag.opt.align_rotation ? 1u : 0u) | (conform_drag.opt.same_start ? 2u : 0u) |
                                    (conform_drag.opt.to_end ? 4u : 0u);
        spline_set_apply_parts(sid, std::move(parts), v, flags, conform_drag.opt.clearance);
        if (rep.parts > 1)
            panel.set_status(std::string(omsi::ui::i18n::tr_lit("Alineada a la spline de abajo: conjunto de ")) +
                             std::to_string(rep.parts) + " splines");
        else
            panel.set_status(omsi::ui::i18n::tr_lit("Alineada a la spline de abajo"));
        log::info("conform commit id=" + std::to_string(sid) + " parts=" + std::to_string(rep.parts) +
                  " max_err=" + std::to_string(rep.max_err) + " pen=" + std::to_string(rep.penetration));
        return true;
    };

    // How many parts of each set are loaded (a set cut by an unloaded tile is left alone).
    auto set_present_count = [&](std::uint64_t set_id) {
        int n = 0;
        for (const auto& s : edit_splines)
            if (s.set_id == set_id) ++n;
        return n;
    };
    auto set_lead_index = [&](std::uint64_t set_id) -> int {
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].set_id == set_id && edit_splines[i].set_index == 0) return static_cast<int>(i);
        return -1;
    };
    std::uint64_t set_collapsed_sig = 0; // the collapsed lead as last fitted (an edit of it shows as a change)
    auto set_collapse = [&](int lead_idx) {
        auto& lead = edit_splines[static_cast<std::size_t>(lead_idx)];
        spline_set_stash[lead.id] = lead;
        map::SplineInst v = set_virtual_of(lead);
        v.set_collapsed = true;
        if (const auto ti = conform_top_for(v)) {
            ConformScene sc;
            sc.excl_id = v.id;
            sc.excl_set = v.set_id;
            const auto mid = spline::evaluate_spline(v, v.length * 0.5f);
            conform_scene_fill(sc, mid.x, mid.y, v.length * 0.5f + 10.f);
            omsi::editor::HeightFitOptions ho;
            ho.clearance = v.set_clearance;
            (void)omsi::editor::fit_heights(v, *ti,
                                            [&](float x, float y) -> std::optional<float> {
                                                const auto h = omsi::editor::surface_under(x, y, sc.w);
                                                if (!h) return std::nullopt;
                                                return h->z;
                                            },
                                            ho);
        }
        v.set_dx = v.set_dy = v.set_dz = 0.f;
        lead = v;
        set_parts_visible(lead.set_id, lead.id, false);
        set_spline_chunk_offset(lead.id, 0.f, 0.f, 0.f);
        remesh_spline_one(lead, false, false);
        set_collapsed_sig = spline_full_sig(lead);
        show_spline_at(static_cast<std::size_t>(lead_idx));
    };
    auto set_expand = [&](int lead_idx) {
        auto& lead = edit_splines[static_cast<std::size_t>(lead_idx)];
        const std::int32_t lid = lead.id;
        const std::uint64_t set_id = lead.set_id;
        // the set as one spline = the lead as it is now (the user may have moved / bent / stretched it)
        lead.set_dx = lead.set_dy = lead.set_dz = 0.f;
        if (const auto st_it = spline_set_stash.find(lid); st_it != spline_set_stash.end()) {
            // turned / bent by hand (R, RR, the panel): its own heading and radius from now on, no longer the
            // road's (a longer / shorter or moved set still follows the road)
            const map::SplineInst pv = set_virtual_of(st_it->second);
            if (std::fabs(pv.heading_deg - lead.heading_deg) > 0.01f || std::fabs(pv.radius - lead.radius) > 0.01f)
                lead.set_flags &= ~1u;
        }
        lead.set_heading = lead.heading_deg;
        lead.set_length = lead.length;
        lead.set_radius = lead.radius;
        set_parts_visible(set_id, lid, true);
        spline_set_relay(lid); // (the lead stays collapsed until here: relay takes it as the one-spline form)
        if (map::SplineInst* l2 = find_spline_by_id(lid)) l2->set_collapsed = false;
        spline_set_stash.erase(lid);
    };
    // While collapsed: an edit of the lead (RR, panel, G without Alt) re-fits its heights to the road.
    auto set_refit_collapsed = [&](int lead_idx) {
        auto& lead = edit_splines[static_cast<std::size_t>(lead_idx)];
        const auto ti = conform_top_for(lead);
        if (!ti) return;
        ConformScene sc;
        sc.excl_id = lead.id;
        sc.excl_set = lead.set_id;
        const auto mid = spline::evaluate_spline(lead, lead.length * 0.5f);
        conform_scene_fill(sc, mid.x, mid.y, lead.length * 0.5f + 10.f);
        omsi::editor::HeightFitOptions ho;
        ho.clearance = lead.set_clearance;
        const auto r = omsi::editor::fit_heights(lead, *ti,
                                                 [&](float x, float y) -> std::optional<float> {
                                                     const auto h = omsi::editor::surface_under(x, y, sc.w);
                                                     if (!h) return std::nullopt;
                                                     return h->z;
                                                 },
                                                 ho);
        if (r) remesh_spline_one(lead, edit_mode != EditMode::None, false);
        set_collapsed_sig = spline_full_sig(lead);
        update_spline_panel_live(static_cast<std::size_t>(lead_idx));
    };
    auto dissolve_set = [&](std::uint64_t set_id, std::int32_t keep_lead_collapsed_id) {
        for (auto& s : edit_splines) {
            if (s.set_id != set_id) continue;
            if (s.set_collapsed && s.id != keep_lead_collapsed_id) continue;
            s.set_id = 0;
            s.set_index = s.set_count = 0;
            s.set_sig = 0;
            s.set_collapsed = false;
            upsert_transient_spline(s);
            persist_editor_xy(s.position.x, s.position.y);
        }
        panel.set_status(omsi::ui::i18n::tr_lit("Conjunto de spline disuelto (una parte fue editada) — Ctrl+Z lo recupera"));
    };
    double set_check_t = 0.0;
    // Once a frame (cheap unless something changed).
    auto spline_sets_tick = [&]() {
        end_align_grad_tick();
        const bool mode_on = panel.imgui_state().spline_set_mode;
        const bool idle = edit_mode == EditMode::None;
        if (idle) {
            std::int32_t sid = conform_commit_pending;
            conform_commit_pending = 0;
            if (sid == 0 && conform_drag.sid != 0) {
                // placed (G click, or N + clicks) as it was last laid: lay its parts; a cancelled G put the old
                // pose back (another shape) and a cancelled N has no spline
                if (const map::SplineInst* s = find_spline_by_id(conform_drag.sid);
                    s && spline_full_sig(*s) == conform_drag.sig)
                    sid = conform_drag.sid;
            }
            if (sid != 0) {
                (void)conform_commit(sid);
                return;
            }
            conform_drag.sid = 0;
        }
        // the collapsed lead (at most one)
        int col_idx = -1;
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].set_collapsed) {
                if (col_idx < 0) col_idx = static_cast<int>(i);
                else edit_splines[i].set_collapsed = false; // (an undo can leave a second one)
            }
        if (col_idx >= 0) {
            auto& lead = edit_splines[static_cast<std::size_t>(col_idx)];
            const bool still_sel = selected_spline == col_idx;
            if (lead.set_id == 0 || lead.set_index != 0) {
                lead.set_collapsed = false;
            } else if (idle && (!mode_on || !still_sel)) {
                set_expand(col_idx);
                return;
            } else if (spline_full_sig(lead) != set_collapsed_sig && edit_mode != EditMode::Grab &&
                       edit_mode != EditMode::GrabHeight) {
                set_refit_collapsed(col_idx);
            }
        }
        // a part of a set selected with the mode on: select (and collapse) its part 0
        if (mode_on && idle && selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
            if (s.set_id != 0 && !s.set_collapsed && set_present_count(s.set_id) == s.set_count) {
                const int li = set_lead_index(s.set_id);
                if (li >= 0) {
                    if (li != selected_spline) {
                        selected_spline = li;
                        group_sel_spl.clear();
                        group_sel_spl_ids.clear();
                    }
                    if (!edit_splines[static_cast<std::size_t>(li)].set_collapsed) set_collapse(li);
                    else show_spline_at(static_cast<std::size_t>(li));
                    return;
                }
            }
        }
        // parts edited one by one (mode off, or a tool working on several splines): the set is gone
        const double now = glfwGetTime();
        if (!idle || now - set_check_t < 0.3) return;
        set_check_t = now;
        std::unordered_map<std::uint64_t, std::vector<std::size_t>> sets;
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (edit_splines[i].set_id != 0 && !edit_splines[i].set_collapsed) sets[edit_splines[i].set_id].push_back(i);
        for (auto& [sid64, idxs] : sets) {
            const auto& first = edit_splines[idxs.front()];
            if (static_cast<int>(idxs.size()) != first.set_count) continue; // not all loaded
            bool broken = false;
            const map::SplineInst v0 = set_virtual_of(first);
            for (const std::size_t i : idxs) {
                auto& p = edit_splines[i];
                if (p.set_sig == 0) p.set_sig = spline_part_sig(p); // (just loaded)
                if (spline_part_sig(p) != p.set_sig) broken = true;
                const map::SplineInst vi = set_virtual_of(p);
                if (std::fabs(vi.position.x - v0.position.x) > 0.05f || std::fabs(vi.position.y - v0.position.y) > 0.05f ||
                    std::fabs(vi.position.z - v0.position.z) > 0.05f)
                    broken = true;
            }
            if (broken) dissolve_set(sid64, 0);
        }
    };

    // Test hook (OMSI_TEST_CONFORM=1, with --map): a line laid over a road near the camera through the same path as
    // G+Alt, then select (collapse) / deselect (relay), the tile written and read back, a part edited with the
    // set mode off (dissolve); results in the log ("conform_test"), then the editor closes.
    auto spline_sets_test_tick = [&]() {
        static const bool on = [] {
            const char* e = std::getenv("OMSI_TEST_CONFORM");
            return e && *e && *e != '0';
        }();
        if (!on) return;
        static int frame = 0, phase = 0, wait_until = 0;
        static std::int32_t lead_id = 0;
        static std::uint64_t set_id = 0;
        ++frame;
        if (frame < wait_until) return;
        auto fail = [&](const std::string& why) {
            log::warn("conform_test FAIL " + why);
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            phase = 99;
        };
        if (phase == 0) {
            if (frame < 400 || edit_splines.size() < 10) return;
            const auto line_sli = cfg.omsi_root / "Splines" / "1942ertan_Spline" / "mark_1linie.sli";
            if (!std::filesystem::exists(line_sli)) return fail("no line sli");
            // a road near the camera with another road after it (the line runs over the joint)
            const float cx = camera.target_x, cy = camera.target_y;
            const map::SplineInst* road = nullptr;
            float best = 1.e30f;
            for (const auto& s : edit_splines) {
                if (s.length < 25.f || s.next_id == 0 || s.set_id != 0) continue;
                const auto* b = conform_base_for(s);
                if (!b || b->umax - b->umin < 5.f) continue;
                const float d = std::hypot(s.position.x - cx, s.position.y - cy);
                if (d < best) {
                    best = d;
                    road = &s;
                }
            }
            if (!road) return fail("no road");
            const map::SplineInst rd = *road;
            map::SplineInst ln{};
            ln.sli_path = line_sli;
            std::vector<std::int32_t> nid;
            alloc_spline_ids(1, nid);
            ln.id = nid[0];
            ln.length = rd.length + 15.f;
            ln.heading_deg = rd.heading_deg;
            const auto at = spline::evaluate_spline(rd, 6.f, 1.2f, 0.f, std::nullopt, false);
            ln.position = {at.x, at.y, at.z + 2.f, 0.f};
            edit_splines.push_back(ln);
            upsert_transient_spline(edit_splines.back());
            auto& s = edit_splines.back();
            const auto ti = conform_top_for(s);
            if (!ti) return fail("line top");
            ConformScene sc;
            sc.excl_id = s.id;
            conform_scene_fill(sc, at.x, at.y, s.length + 10.f);
            auto opt = conform_opts_ui();
            opt.align_rotation = true;
            opt.same_start = opt.to_end = false;
            // the same way as the mouse: the road point on screen, the camera ray through it, the G drag call
            {
                const auto deck = omsi::editor::surface_under(at.x, at.y, sc.w);
                if (!deck) return fail("no deck under the test point");
                float mxf = 0.f, myf = 0.f, fwf = 1.f, fhf = 1.f;
                int fbw = 0, fbh = 0;
                glfwGetFramebufferSize(window, &fbw, &fbh);
                fwf = static_cast<float>((std::max)(fbw, 1));
                fhf = static_cast<float>((std::max)(fbh, 1));
                // look at the point from above / behind first (as the user would have it on screen)
                const float ctx0 = camera.target_x, cty0 = camera.target_y;
                camera.target_x = at.x;
                camera.target_y = at.y;
                float wvp[16]{};
                camera.build_world_view_proj(fwf / fhf, wvp);
                if (!world_to_screen(at.x, at.y, deck->z, 0.f, 0.f, fwf, fhf, wvp, mxf, myf)) return fail("project");
                const auto g = camera.hit_ground_xy(mxf, myf, fwf, fhf);
                if (!g) return fail("ground hit");
                map::SplineInst probe = s;
                auto& ust = panel.imgui_state();
                const bool ss0 = ust.conform_same_start, te0 = ust.conform_to_end;
                ust.conform_same_start = ust.conform_to_end = false;
                const bool ok = conform_drag_apply(probe, mxf, myf, fwf, fhf, g->x, g->y);
                ust.conform_same_start = ss0;
                ust.conform_to_end = te0;
                camera.target_x = ctx0; // (back: a moved camera streams tiles in the middle of the test)
                camera.target_y = cty0;
                const auto pe = spline::evaluate_spline(probe, 0.f);
                log::info("conform_test mouse path: screen (" + std::to_string(mxf) + "," + std::to_string(myf) +
                          ") ground (" + std::to_string(g->x) + "," + std::to_string(g->y) + "," + std::to_string(g->z) +
                          ") ok=" + std::to_string(ok) + " fail='" + conform_last_fail + "' start err=" +
                          std::to_string(std::hypot(pe.x - at.x, pe.y - at.y)));
                if (!ok) return fail("mouse path: " + conform_last_fail);
                if (std::hypot(pe.x - at.x, pe.y - at.y) > 0.15f) return fail("mouse path: start off the point");
                conform_drag.sid = 0;
            }
            omsi::editor::ConformReport rep;
            if (!omsi::editor::conform_single(s, *ti, at.x, at.y, sc.w, opt, &rep)) return fail("conform_single");
            log::info("conform_test road id=" + std::to_string(rd.id) + " L=" + std::to_string(rd.length) + " R=" +
                      std::to_string(rd.radius) + " next=" + std::to_string(rd.next_id) + "; single base=" +
                      std::to_string(rep.base_id) + " along=" + std::to_string(rep.along) + " lat=" +
                      std::to_string(rep.lateral) + " err=" + std::to_string(rep.max_err));
            remesh_spline_one(s, false, false);
            conform_drag.sid = s.id;
            conform_drag.opt = opt;
            lead_id = s.id;
            conform_commit(lead_id);
            const auto* l = find_spline_by_id(lead_id);
            if (!l) return fail("lead gone");
            set_id = l->set_id;
            int n = 0;
            float gmin = 1e9f, gmax = -1e9f;
            ConformScene sc2;
            sc2.excl_id = lead_id;
            sc2.excl_set = set_id;
            conform_scene_fill(sc2, at.x, at.y, l->set_length + 20.f);
            for (const auto& p : edit_splines) {
                if (!(p.id == lead_id || (set_id != 0 && p.set_id == set_id))) continue;
                ++n;
                for (float a = 0.f; a <= p.length; a += 0.5f) {
                    const auto e = spline::evaluate_spline(p, a, 0.06f, ti->zmin);
                    if (const auto h = omsi::editor::surface_under(e.x, e.y, sc2.w)) {
                        gmin = (std::min)(gmin, e.z - h->z);
                        gmax = (std::max)(gmax, e.z - h->z);
                    }
                }
                log::info("conform_test part id=" + std::to_string(p.id) + " idx=" + std::to_string(p.set_index) + "/" +
                          std::to_string(p.set_count) + " L=" + std::to_string(p.length) + " R=" + std::to_string(p.radius) +
                          " h=" + std::to_string(p.heading_deg) + " g=" + std::to_string(p.start_grad) + "/" +
                          std::to_string(p.end_grad) + " dH=" + std::to_string(p.delta_height) + " cant=" +
                          std::to_string(p.cant_start) + "/" + std::to_string(p.cant_end));
            }
            log::info("conform_test commit parts=" + std::to_string(n) + " set=" + std::to_string(set_id) + " gap " +
                      std::to_string(gmin) + ".." + std::to_string(gmax));
            if (n < 2 || set_id == 0) return fail("expected a set over the road joint");
            if (gmin < -0.002f || gmax > 0.08f) return fail("gap out of range");
            // select a non-lead part: the tick must select + collapse the lead
            for (std::size_t i = 0; i < edit_splines.size(); ++i)
                if (edit_splines[i].set_id == set_id && edit_splines[i].set_index == 1) selected_spline = static_cast<int>(i);
            panel.imgui_state().spline_set_mode = true;
            phase = 1;
            wait_until = frame + 5;
        } else if (phase == 1) {
            const auto* l = find_spline_by_id(lead_id);
            const bool sel_lead = l && selected_spline >= 0 && edit_splines[static_cast<std::size_t>(selected_spline)].id == lead_id;
            log::info(std::string("conform_test collapse: selected lead=") + (sel_lead ? "1" : "0") +
                      " collapsed=" + (l && l->set_collapsed ? "1" : "0") + " L=" + (l ? std::to_string(l->length) : "-") +
                      " stash=" + std::to_string(spline_set_stash.count(lead_id)));
            if (!l || !l->set_collapsed || !sel_lead) return fail("collapse");
            // an edit of the collapsed spline (as RR / the panel would): 3 m shorter, heights re-fitted
            edit_splines[static_cast<std::size_t>(selected_spline)].length -= 3.f;
            phase = 2;
            wait_until = frame + 3;
        } else if (phase == 2) {
            selected_spline = -1; // deselect: the set is laid again
            phase = 3;
            wait_until = frame + 5;
        } else if (phase == 3) {
            const auto* l = find_spline_by_id(lead_id);
            int n = 0;
            float total = 0.f;
            for (const auto& p : edit_splines)
                if (p.set_id == set_id && set_id != 0) {
                    ++n;
                    total += p.length;
                }
            log::info("conform_test expand: collapsed=" + std::string(l && l->set_collapsed ? "1" : "0") + " parts=" +
                      std::to_string(n) + " total L=" + std::to_string(total) + " set_length=" +
                      (l ? std::to_string(l->set_length) : "-") + " flags=" + (l ? std::to_string(l->set_flags) : "-"));
            if (!l || l->set_collapsed) return fail("expand");
            // write the lead's tile to a scratch .map and read it back
            if (map::MapTileData* t = find_tile_mut_xy(l->position.x, l->position.y)) {
                map::MapTileData copy = *t;
                sync_tile_lists_only(copy);
                const auto out = std::filesystem::temp_directory_path() / "feditor_conform_test.map";
                if (!map::write_tile_map_file(out, copy, cfg.omsi_root, t->path)) return fail("write");
                const auto back = map::load_map_tile(out, cfg.omsi_root);
                int nb = 0;
                if (back)
                    for (const auto& p : back->splines)
                        if (p.set_id == set_id) ++nb;
                int nt = 0;
                for (const auto& p : copy.splines)
                    if (p.set_id == set_id) ++nt;
                log::info("conform_test map: written " + std::to_string(nt) + " read back " + std::to_string(nb) +
                          " (" + omsi::path_utf8(out) + ")");
                if (nb != nt || nb == 0) return fail("map round trip");
            }
            // set mode off + one part changed by hand: the set dissolves
            panel.imgui_state().spline_set_mode = false;
            for (auto& p : edit_splines)
                if (p.set_id == set_id && p.set_index == 1) p.length += 0.5f;
            phase = 4;
            wait_until = frame + 30;
        } else if (phase == 4) {
            int n = 0;
            for (const auto& p : edit_splines)
                if (p.set_id == set_id && set_id != 0) ++n;
            log::info("conform_test dissolve: parts still in the set=" + std::to_string(n));
            panel.imgui_state().spline_set_mode = true;
            if (n != 0) return fail("dissolve");
            log::info("conform_test PASS");
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            phase = 99;
        }
    };
