    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Crear cruce / rotonda: 2+ road splines (with paths) that end round a gap become one .sco +
    // .o3d that closes it - road plate, rounded kerbs, sidewalk corners, island - with the lanes joined by
    // [path]s (editor::build_junction). Generate shows it on the map (a preview object), Regenerate makes
    // another, Save asks for the folder and keeps it on the map.
    // ---------------------------------------------------------------------------------------------------------------
    struct JunctionToolState {
        bool active = false;
        editor::JunctionParams prm{};
        std::vector<std::int32_t> spline_ids; // the arms of the last Generate
        std::vector<std::int32_t> added_ids;  // picked one by one ("Agregar la seleccionada", e.g. from the list)
        std::int32_t preview_obj = 0;
        std::filesystem::path preview_dir;
        std::vector<std::filesystem::path> stale_dirs; // earlier previews' folders still mapped when they went: retried
        editor::JunctionResult last{};
        bool have = false;
        char name[64] = "f4_cruce";
        std::filesystem::path last_dir;
        std::string msg;
        bool msg_err = false;
        int gen_counter = 0;
        // texture Pick from a .sco / .sli of the map (like Make mesh): slot 0 road, 1 sidewalk, 2 kerb, 3 island
        int tex_pick_kind = 0; // 0 off, 1 .sco, 2 .sli
        int tex_pick_slot = 0;
        int tex_pick_hover = -1;
        bool tex_list_open = false;
        int tex_list_slot = 0;
        std::string tex_src;
        std::vector<std::filesystem::path> tex_list;
        // traffic light poles of the preview (children of preview_obj)
        std::vector<std::int32_t> preview_poles;
        std::vector<std::int32_t> preview_props; // its trees / lamps
        // "Carriles y vehiculos" window: the lane picked (spline id + .sli path)
        bool lanes_win = false;
        std::int32_t lanes_sel_spline = 0;
        int lanes_sel_sli = -1;
        // view
        bool hide_model = false, show_width = false, gizmos = true;
        // the lane splines lying on the roads picked (invisible / [onlyeditor] ones) taken in too: one road each
        bool auto_lanes = true;
        int auto_lanes_added = 0;
        // a slider moved: the preview made again while it is dragged (at most every 0.3 s) and when it is let go
        bool live_dirty = false;
        double live_last = 0.0;
        int giz_active = -1;
        float giz_val = 0.f, giz_x = 0.f, giz_y = 0.f, giz_z = 0.f;
        int pole_menu = -1; // the pole whose kind menu is open under its handle
        // "Giros por carril": the roads outlined while it is open; the lane / move under the mouse drawn as arrows
        bool turns_open = false;
        // "Destino" window: the incoming lane (road index in the result + .sli path) whose links are picked by hand
        bool pick_win = false;
        int pick_arm = -1, pick_sli = -1;
        // the road / lane out under the mouse in that window (drawn on the map: which one is which); sli -1 = the road
        int pick_hov_arm = -1, pick_hov_sli = -1;
        // "Calle principal": the road under the mouse in that row (outlined on the map with its number)
        int main_hov_arm = -1;
        // street lamps: 0 street light pole, 1 tall pole (avenues), 2 gas lamp, 3 the object picked by the user
        int lamp_style = 0;
        bool lamp_flip = false;
        std::filesystem::path lamp_custom;
        int hl_arm = -1, hl_li = -1;
        std::uint8_t hl_bit = 0;
        // the map's AI groups (ailists.cfg [aigroup_2], in order)
        std::vector<std::string> ai_groups;
        std::filesystem::path ai_groups_of;
        bool ai_groups_read = false;
    };
    JunctionToolState junc;
    // Undo / Redo of the tool: every Generate / Regenerate is a step (its options, its arms and the result shown);
    // going back puts that preview on the map again with the options it had
    struct JunctionSnap {
        editor::JunctionParams prm{};
        std::vector<std::int32_t> spline_ids;
        editor::JunctionResult last{};
        bool have = false;
    };
    std::vector<JunctionSnap> junc_hist;
    int junc_hist_pos = -1;
    {
        // previews of earlier sessions that were never saved (their folders could not go while mapped)
        const auto prev_root = (cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root) / "Sceneryobjects" / "f4_bake" /
                               "_junction_preview";
        std::error_code ec;
        if (std::filesystem::is_directory(prev_root, ec)) {
            const auto now = std::filesystem::file_time_type::clock::now();
            for (const auto& de : std::filesystem::directory_iterator(prev_root, ec)) {
                const auto t = std::filesystem::last_write_time(de.path(), ec);
                if (!ec && now - t > std::chrono::hours(1)) std::filesystem::remove_all(de.path(), ec);
            }
        }
    }

    // a road the junction can take: one with paths (drawn or invisible / [onlyeditor]), or a drawn road whose lanes
    // are other splines laid over it
    auto junc_sli_has_paths = [](const std::filesystem::path& p) {
        const auto def = spline::load_sli_shared(p);
        return def && (!def->paths.empty() || !def->profiles.empty());
    };
    // The splines of the map that make one road with a picked one: a spline with paths (an invisible /
    // [onlyeditor] lane spline, a road's other half) ending at a picked road's end at the junction, the same way,
    // lying across it. The generator joins them into that road (its lanes from each spline).
    auto junc_lane_splines = [&](std::vector<map::SplineInst>& pack) {
        if (pack.size() < 2) return 0;
        auto end_at = [](const map::SplineInst& s, bool start) { return spline::evaluate_spline(s, start ? 0.f : s.length); };
        float cx = 0.f, cy = 0.f;
        for (const auto& s : pack) {
            const auto a = end_at(s, true), b = end_at(s, false);
            cx += a.x + b.x;
            cy += a.y + b.y;
        }
        cx /= 2.f * static_cast<float>(pack.size());
        cy /= 2.f * static_cast<float>(pack.size());
        for (int it = 0; it < 4; ++it) {
            float ax = 0.f, ay = 0.f;
            for (const auto& s : pack) {
                const auto a = end_at(s, true), b = end_at(s, false);
                const bool st = std::hypot(a.x - cx, a.y - cy) <= std::hypot(b.x - cx, b.y - cy);
                ax += st ? a.x : b.x;
                ay += st ? a.y : b.y;
            }
            cx = ax / static_cast<float>(pack.size());
            cy = ay / static_cast<float>(pack.size());
        }
        struct RoadEnd {
            float x, y, dx, dy, lo, hi;
        };
        std::vector<RoadEnd> ends;
        auto road_end = [&](const map::SplineInst& s, bool st, RoadEnd& o) {
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def) return false;
            const auto e = end_at(s, st);
            const float sg = st ? 1.f : -1.f;
            o.x = e.x;
            o.y = e.y;
            o.dx = std::sin(e.heading_rad) * sg;
            o.dy = std::cos(e.heading_rad) * sg;
            // across (right of the way out), from the .sli's paths and profiles
            const float k = sg * (s.mirror ? -1.f : 1.f);
            float lo = 1e9f, hi = -1e9f;
            for (const auto& pa : def->paths) {
                const float w = (pa.width > 0.1f ? pa.width : 3.f) * 0.5f;
                lo = (std::min)(lo, (std::min)((pa.lateral - w) * k, (pa.lateral + w) * k));
                hi = (std::max)(hi, (std::max)((pa.lateral - w) * k, (pa.lateral + w) * k));
            }
            for (const auto& pr : def->profiles)
                for (const auto& pp : pr) {
                    lo = (std::min)(lo, pp.x * k);
                    hi = (std::max)(hi, pp.x * k);
                }
            o.lo = lo;
            o.hi = hi;
            return lo < hi;
        };
        for (const auto& s : pack) {
            const auto a = end_at(s, true), b = end_at(s, false);
            RoadEnd o{};
            if (road_end(s, std::hypot(a.x - cx, a.y - cy) <= std::hypot(b.x - cx, b.y - cy), o)) ends.push_back(o);
        }
        int added = 0;
        for (const auto& s : edit_splines) {
            if (s.length < 0.05f) continue;
            if (std::any_of(pack.begin(), pack.end(), [&](const map::SplineInst& q) { return q.id == s.id; })) continue;
            const auto e0 = end_at(s, true), e1 = end_at(s, false);
            const bool st = std::hypot(e0.x - cx, e0.y - cy) <= std::hypot(e1.x - cx, e1.y - cy);
            const auto& e = st ? e0 : e1;
            if (std::hypot(e.x - cx, e.y - cy) > 120.f) continue;
            bool on = false;
            for (const auto& R : ends) {
                const float ox = e.x - R.x, oy = e.y - R.y;
                if (std::hypot(ox, oy) > 30.f) continue;
                const float sg = st ? 1.f : -1.f;
                const float dx = std::sin(e.heading_rad) * sg, dy = std::cos(e.heading_rad) * sg;
                if (dx * R.dx + dy * R.dy < 0.966f) continue;
                if (std::fabs(ox * R.dx + oy * R.dy) > 8.f) continue;
                const float u = ox * R.dy - oy * R.dx; // (right of the way out)
                if (u < R.lo - 0.3f || u > R.hi + 0.3f) continue;
                on = true;
                break;
            }
            if (!on) continue;
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def || def->paths.empty()) continue;
            if (std::none_of(def->paths.begin(), def->paths.end(), [](const spline::SliPath& pa) { return pa.typ != 1; })) continue;
            pack.push_back(s);
            ++added;
        }
        return added;
    };
    // the splines picked now: the group selection (Ctrl+click) plus the selected one
    auto junc_picked_ids = [&]() {
        std::vector<std::int32_t> ids;
        auto add = [&](int idx) {
            if (idx < 0 || static_cast<std::size_t>(idx) >= edit_splines.size()) return;
            const auto& s = edit_splines[static_cast<std::size_t>(idx)];
            if (std::find(ids.begin(), ids.end(), s.id) != ids.end()) return;
            if (!junc_sli_has_paths(s.sli_path)) return;
            ids.push_back(s.id);
        };
        for (int gi : group_sel_spl) add(gi);
        add(selected_spline);
        for (const auto id : junc.added_ids)
            for (std::size_t i = 0; i < edit_splines.size(); ++i)
                if (edit_splines[i].id == id) add(static_cast<int>(i));
        return ids;
    };
    // an object of the tool off the map (preview, its poles)
    auto junc_remove_obj = [&](std::int32_t oid) {
        mark_editor_object_deleted(oid);
        purge_path_rails_for_owner(oid, true);
        for (auto& sp : scene_places)
            if (sp.object_id == oid && sp.alive) {
                sp.alive = false;
                renderer.set_chunk_visible(sp.chunk, false);
                // (its vertex / index buffers go too, as an AI car's: every rebuild of a preview left the last
                // one's meshes in video memory - thousands of dead chunks after a while of live sliders)
                renderer.release_chunk_gpu(sp.chunk);
            }
        for (std::size_t i = 0; i < edit_objects.size(); ++i)
            if (edit_objects[i].id == oid) {
                if (selected_object == static_cast<int>(i)) selected_object = -1;
                else if (selected_object > static_cast<int>(i)) --selected_object;
                edit_objects.erase(edit_objects.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        transient_objects.erase(std::remove_if(transient_objects.begin(), transient_objects.end(),
                                               [&](const map::MapObjectInst& o) { return o.id == oid; }),
                                transient_objects.end());
    };
    auto junc_remove_preview = [&]() {
        for (const auto pid : junc.preview_props) junc_remove_obj(pid);
        junc.preview_props.clear();
        if (!junc.preview_poles.empty()) {
            for (const auto pid : junc.preview_poles) junc_remove_obj(pid);
            junc.preview_poles.clear();
            scenery_scripts.sync(edit_objects, cfg.omsi_root);
        }
        if (junc.preview_obj != 0) {
            panel.imgui_state().hidden_object_ids.erase(junc.preview_obj);
            const std::int32_t oid = junc.preview_obj;
            mark_editor_object_deleted(oid);
            purge_path_rails_for_owner(oid, true);
            for (auto& sp : scene_places)
                if (sp.object_id == oid && sp.alive) {
                    sp.alive = false;
                    renderer.set_chunk_visible(sp.chunk, false);
                    renderer.release_chunk_gpu(sp.chunk); // (see junc_remove_obj)
                }
            for (auto& mk : end_markers)
                if (mk.from_object && mk.owner_id == oid) {
                    mk.alive = false;
                    renderer.set_chunk_visible(mk.chunk, false);
                }
            for (std::size_t i = 0; i < edit_objects.size(); ++i)
                if (edit_objects[i].id == oid) {
                    if (selected_object == static_cast<int>(i)) selected_object = -1;
                    else if (selected_object > static_cast<int>(i)) --selected_object;
                    edit_objects.erase(edit_objects.begin() + static_cast<std::ptrdiff_t>(i));
                    break;
                }
            transient_objects.erase(std::remove_if(transient_objects.begin(), transient_objects.end(),
                                                   [&](const map::MapObjectInst& o) { return o.id == oid; }),
                                    transient_objects.end());
            junc.preview_obj = 0;
            refresh_editor_lists();
        }
        if (!junc.preview_dir.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(junc.preview_dir, ec); // (a mapped file may stay: retried with the next preview)
            if (std::filesystem::exists(junc.preview_dir, ec)) junc.stale_dirs.push_back(junc.preview_dir);
            junc.preview_dir.clear();
        }
        // (the folders of earlier previews whose files were still in use then: gone by now - no pile of old
        // previews while a slider regenerates it over and over)
        for (auto it = junc.stale_dirs.begin(); it != junc.stale_dirs.end();) {
            std::error_code ec;
            std::filesystem::remove_all(*it, ec);
            if (!std::filesystem::exists(*it, ec)) it = junc.stale_dirs.erase(it);
            else ++it;
        }
    };
    // the map's AI groups, in the order the .map's trafficdensity rules count them
    auto junc_ai_groups = [&]() -> const std::vector<std::string>& {
        if (junc.ai_groups_read && junc.ai_groups_of == cfg.global.root) return junc.ai_groups;
        junc.ai_groups.clear();
        junc.ai_groups_of = cfg.global.root;
        junc.ai_groups_read = true;
        const auto lines = cfg::read_cfg_lines(cfg.global.root / "ailists.cfg");
        for (std::size_t i = 0; i < lines.size(); ++i) {
            std::string t = lines[i];
            while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r')) t.pop_back();
            if (t != "[aigroup_2]") continue;
            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                std::string nm = lines[j];
                while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\t' || nm.back() == '\r')) nm.pop_back();
                if (nm.empty()) continue;
                junc.ai_groups.push_back(nm);
                break;
            }
        }
        return junc.ai_groups;
    };
    auto junc_lane_opt = [&](std::int32_t sid, int sli) -> editor::JunctionLaneOpt* {
        for (auto& o : junc.prm.lane_opts)
            if (o.spline_id == sid && o.sli_path == sli) return &o;
        return nullptr;
    };
    // the junction's [rule]s: a lane picked for one AI group lets only that group through (trafficdensity 0 for
    // the others) or blocks it; otherwise the links take the rules their road has on that lane (a bike lane
    // stays a bike lane); a speed limit when given
    auto junc_rules = [&](const editor::JunctionResult& r) {
        std::vector<map::PathRuleEntry> out;
        const int ng = static_cast<int>(junc_ai_groups().size());
        auto road_rules = [&](std::int32_t sid, int sli, int pi) {
            int n = 0;
            if (sid == 0 || sli < 0) return 0;
            for (const auto& s : edit_splines) {
                if (s.id != sid) continue;
                for (const auto& ru : s.path_rules) {
                    if (ru.path_index != sli || ru.kill) continue;
                    if (!(rule_ieq(ru.keyword, "trafficdensity") || rule_ieq(ru.keyword, "speedlimit") ||
                          rule_ieq(ru.keyword, "no_cars") || rule_ieq(ru.keyword, "buses") || rule_ieq(ru.keyword, "trucks")))
                        continue;
                    map::PathRuleEntry e = ru;
                    e.path_index = pi;
                    out.push_back(e);
                    ++n;
                }
                break;
            }
            return n;
        };
        for (std::size_t i = 0; i < r.paths.size(); ++i) {
            const auto& p = r.paths[i];
            if (p.typ != 0) continue;
            const int pi = static_cast<int>(i);
            const editor::JunctionLaneOpt* o = nullptr;
            for (const auto& lo : junc.prm.lane_opts)
                if (lo.spline_id == p.from_spline && lo.sli_path == p.from_sli) o = &lo;
            if (!o)
                for (const auto& lo : junc.prm.lane_opts)
                    if (lo.spline_id == p.to_spline && lo.sli_path == p.to_sli) o = &lo;
            const std::size_t before = out.size();
            if (o && o->group >= 0 && o->mode != 0) {
                if (o->mode == 1) {
                    for (int k = 0; k < (std::max)(ng, o->group + 1); ++k)
                        out.push_back({pi, false, "trafficdensity", k == o->group ? 1.f : 0.f, k});
                } else {
                    out.push_back({pi, false, "trafficdensity", 0.f, o->group});
                }
            } else if (road_rules(p.src_from_spline ? p.src_from_spline : p.from_spline,
                                  p.src_from_spline ? p.src_from_sli : p.from_sli, pi) == 0) {
                road_rules(p.src_to_spline ? p.src_to_spline : p.to_spline, p.src_to_spline ? p.src_to_sli : p.to_sli, pi);
            }
            if (o && o->speed_kmh > 0.5f) {
                out.erase(std::remove_if(out.begin() + static_cast<std::ptrdiff_t>(before), out.end(),
                                         [&](const map::PathRuleEntry& e) { return rule_ieq(e.keyword, "speedlimit"); }),
                          out.end());
                out.push_back({pi, false, "speedlimit", o->speed_kmh, 0});
            }
        }
        return out;
    };
    auto junc_spawn = [&](const std::filesystem::path& sco_path, float x, float y, float z, bool saved,
                          std::vector<map::PathRuleEntry> rules = {}) -> std::int32_t {
        sco::invalidate_sco_cache(sco_path);
        map::MapObjectInst o{};
        o.id = next_object_id();
        o.sco_path = sco_path;
        o.position.x = x;
        o.position.y = y;
        o.position.z = z;
        o.path_rules = std::move(rules);
        edit_objects.push_back(o);
        transient_objects.push_back(o);
        spawn_editor_object_gpu(edit_objects.back());
        if (saved) persist_editor_xy(x, y); // (a preview is not an edit: no tile write, no "keep *_actual?" on exit)
        refresh_editor_lists();
        return o.id;
    };
    // a pole as the editor puts it: where the generator put it unless moved by hand, and its kind of pole
    auto junc_pole_eff = [&](const editor::JunctionResult& r, std::size_t i, int& style) {
        editor::JunctionPole p = r.signals.poles[i];
        style = 0;
        if (i < junc.prm.pole_opts.size()) {
            const auto& o = junc.prm.pole_opts[i];
            style = o.style;
            if (o.moved) {
                p.x = o.x;
                p.y = o.y;
                p.z = o.z;
            }
        }
        if (p.kind == 2 && (style == 1 || style == 2)) style = 0; // (pedestrian heads: no beam over the road)
        // a turn arrow hangs over its lane: always on a beam (the whip unless the gibbet was picked)
        if (p.over_light >= 0 && style != 1 && style != 2) style = 1;
        // a head on another pole's mast stands where that mast is
        if (p.host >= 0 && static_cast<std::size_t>(p.host) < r.signals.poles.size()) {
            const auto& hp = r.signals.poles[static_cast<std::size_t>(p.host)];
            if (static_cast<std::size_t>(p.host) < junc.prm.pole_opts.size() && junc.prm.pole_opts[static_cast<std::size_t>(p.host)].moved) {
                const auto& o = junc.prm.pole_opts[static_cast<std::size_t>(p.host)];
                p.x = o.x;
                p.y = o.y;
                p.z = o.z;
            } else {
                p.x = hp.x;
                p.y = hp.y;
                p.z = hp.z;
            }
            style = 3;
        }
        return p;
    };
    // the traffic light poles of a result as children of the junction object (its group switches them): Grundorf's
    // vehicle signal, Berlin's turn arrow and pedestrian signal, on a small mast, a whip beam or a gibbet (L) beam with
    // a second head hanging over the road
    auto junc_spawn_poles = [&](const editor::JunctionResult& r, std::int32_t parent, bool saved) {
        std::vector<std::int32_t> ids;
        if (!junc.prm.signals.poles || r.signals.poles.empty()) return ids;
        const auto omsi = cfg.omsi_root.empty() ? cfg.global.root.parent_path().parent_path() : cfg.omsi_root;
        const auto vz = omsi / "Sceneryobjects" / "Verkehrszeichen_MC";
        const auto rue = omsi / "Sceneryobjects" / "Streetobjects_RUE";
        const std::filesystem::path scos[3] = {vz / "Ampel_Kfz_1.sco", vz / "Ampel_VacArrow.sco", vz / "Ampel_Mensch_1.sco"};
        const std::filesystem::path over_sco = vz / "Ampel_Kfz_Oh_1.sco";
        const std::filesystem::path masts[3] = {vz / "Mast_Ampel_klein_1.sco", rue / "whip_beam.sco", rue / "gibbet_beam.sco"};
        // the beams' first attachment point (their .sco): where the overhead head hangs, turned 180 degrees
        const float beam_ax[3] = {0.f, -4.060f, -4.854f};
        int missing = 0;
        // the heads hang 2.55 m over the sidewalk (their origin is their middle) on a mast just behind them, as
        // Grundorf / Berlin-Spandau hang theirs (head 2.80, sidewalk 0.25, the beam 0.46 m behind the head).
        // Objects stand on the terrain in OMSI (z over the ground) unless their .sco says otherwise: the poles'
        // heights are the sidewalk's minus the terrain there, or they float wherever the ground is not at 0.
        auto put = [&](const std::filesystem::path& sco_p, float x, float y, float z_world, float hdg, int light) {
            map::MapObjectInst o{};
            o.id = next_object_id();
            o.sco_path = sco_p;
            o.position.x = x;
            o.position.y = y;
            const auto sc = sco::load_sco(sco_p);
            const bool abs_z = sc && sco::skip_terrain_add(*sc);
            o.position.z = z_world - terrain_add(abs_z, x, y);
            float h = std::fmod(hdg, 360.f);
            if (h < 0.f) h += 360.f;
            o.rotation_deg.x = h;
            if (light >= 0) o.strings = {std::to_string(light)};
            o.varparent_id = parent; // (moves and goes with the crossing)
            edit_objects.push_back(o);
            transient_objects.push_back(o);
            spawn_editor_object_gpu(edit_objects.back());
            if (saved) persist_editor_xy(x, y);
            ids.push_back(o.id);
        };
        std::error_code ec;
        const std::filesystem::path arrow_over = vz / "Ampel_KfzL_Oh_1.sco"; // the turn arrow hanging over its lane
        // where pole i's mast stands (behind its head) and its kind of mast
        auto mast_of = [&](std::size_t i, int& style, float& mx, float& my, float& mz) {
            const auto pole = junc_pole_eff(r, i, style);
            if (style != 3 && !std::filesystem::exists(masts[(std::clamp)(style, 0, 2)], ec)) style = 0;
            const float h = pole.heading_deg * 0.0174532925f;
            const float behind = style == 0 || style == 3 ? 0.32f : 0.46f;
            mx = pole.x - std::sin(h) * behind;
            my = pole.y - std::cos(h) * behind;
            mz = pole.z;
            return behind;
        };
        for (std::size_t i = 0; i < r.signals.poles.size(); ++i) {
            int style = 0;
            const auto pole = junc_pole_eff(r, i, style);
            std::filesystem::path sp = scos[(std::clamp)(pole.kind, 0, 2)];
            if (!std::filesystem::exists(sp, ec) && pole.kind == 1) sp = scos[0];
            if (!std::filesystem::exists(sp, ec)) {
                ++missing;
                continue;
            }
            const float h = pole.heading_deg * 0.0174532925f;
            const float fx = std::sin(h), fy = std::cos(h); // the head's front (it faces the traffic it signals)
            if (pole.host >= 0 && static_cast<std::size_t>(pole.host) < r.signals.poles.size()) {
                // a guest: its head on the host's mast, on the side it faces, at its own height
                int hs = 0;
                float mx = 0.f, my = 0.f, mz = 0.f;
                const float behind = mast_of(static_cast<std::size_t>(pole.host), hs, mx, my, mz);
                put(sp, mx + fx * behind, my + fy * behind, mz + pole.head_h, pole.heading_deg, pole.light);
                continue;
            }
            float mx = 0.f, my = 0.f, mz = 0.f;
            (void)mast_of(i, style, mx, my, mz);
            put(sp, pole.x, pole.y, pole.z + pole.head_h, pole.heading_deg, pole.light);
            if (style == 3) continue;
            if (style == 0) {
                put(masts[0], mx, my, pole.z, pole.heading_deg, -1);
                continue;
            }
            // a beam with its arm (its -x side) over the road: turned round when the road is on the head's right
            // (the head at its first point, itself turned round), else its second point; the overhead head's pose
            // the same as the map's own [attachObj] gets
            bool road_right = true;
            if (pole.arm >= 0 && static_cast<std::size_t>(pole.arm) < r.arms.size()) {
                const auto& ai = r.arms[static_cast<std::size_t>(pole.arm)];
                const float u = (pole.x - ai.mouth_x) * ai.dir_y - (pole.y - ai.mouth_y) * ai.dir_x; // right of outward
                road_right = u < 0.f;
            }
            const float H = road_right ? pole.heading_deg + 180.f : pole.heading_deg;
            map::MapObjectInst beam{};
            beam.sco_path = masts[style];
            beam.position.x = mx;
            beam.position.y = my;
            beam.position.z = pole.z;
            beam.rotation_deg.x = H;
            put(masts[style], mx, my, pole.z, H, -1);
            const bool arrow = pole.over_light >= 0 && std::filesystem::exists(arrow_over, ec);
            const auto& osco = arrow ? arrow_over : over_sco;
            if (std::filesystem::exists(osco, ec)) {
                map::MapAttachObjectInst at{};
                at.sco_path = osco;
                at.attach_point_index = road_right ? 0 : 1;
                float wx = 0.f, wy = 0.f, wz = pole.z + 4.982f, wh = pole.heading_deg;
                if (const auto ps = map::compute_attach_obj_pose(at, beam)) {
                    wx = ps->x;
                    wy = ps->y;
                    wz = ps->z;
                    wh = ps->yaw_deg;
                } else {
                    const float ax = beam_ax[style], hr = H * 0.0174532925f;
                    wx = mx + ax * std::cos(hr);
                    wy = my - ax * std::sin(hr);
                }
                put(osco, wx, wy, wz, wh, arrow ? pole.over_light : pole.light);
            }
        }
        if (missing)
            junc.msg += std::string("\n") + omsi::ui::i18n::tr_lit("Faltan postes de semaforo (Sceneryobjects\\Verkehrszeichen_MC): ") +
                        std::to_string(missing);
        if (!ids.empty()) {
            refresh_editor_lists();
            scenery_scripts.sync(edit_objects, cfg.omsi_root); // the lights run now
        }
        return ids;
    };
    // trees and lamps of a result: stock OMSI objects (Trees_MC, Streetobjects_RUE), children of the junction
    auto junc_spawn_props = [&](const editor::JunctionResult& r, std::int32_t parent, bool saved) {
        std::vector<std::int32_t> ids;
        if (r.props.empty()) return ids;
        const auto omsi = cfg.omsi_root.empty() ? cfg.global.root.parent_path().parent_path() : cfg.omsi_root;
        std::error_code ec;
        auto first_of = [&](std::initializer_list<std::filesystem::path> cands) {
            for (const auto& c : cands)
                if (std::filesystem::exists(c, ec)) return c;
            return std::filesystem::path{};
        };
        const auto tr = omsi / "Sceneryobjects" / "Trees_MC";
        const auto so = omsi / "Sceneryobjects" / "Streetobjects_RUE";
        const std::filesystem::path trees[3] = {first_of({tr / "tree_medium_04.sco", tr / "tree_medium_05.sco", tr / "Tree_Small_05.sco"}),
                                                first_of({tr / "tree_medium_06.sco", tr / "tree_medium_07.sco", tr / "Tree_Small_03.sco"}),
                                                first_of({tr / "tree_medium_08.sco", tr / "Tree_Small_07.sco", tr / "Tree_Small_01.sco"})};
        const std::filesystem::path small_tree = first_of({tr / "Tree_Small_05.sco", tr / "Tree_Small_03.sco", tr / "tree_tiny_01.sco"});
        // the lamp picked in the panel (street light poles of the stock game first; a gas lamp if none is there)
        const auto mc = omsi / "Sceneryobjects" / "Streetobjects_MC";
        std::filesystem::path lamp;
        switch (junc.lamp_style) {
        case 1:
            lamp = first_of({mc / "strlt_str_ufo_big12.sco", so / "DDR_1xBG_M_Beton_7m.sco", so / "DDR_1xLBL_M_Beton_7m.sco"});
            break;
        case 2: lamp = first_of({so / "Gaslight_Pole.sco", so / "Gaslight_Whip_M.sco"}); break;
        case 3:
            if (!junc.lamp_custom.empty() && std::filesystem::exists(junc.lamp_custom, ec)) lamp = junc.lamp_custom;
            break;
        default:
            lamp = first_of({mc / "strlt_gwg_70s_1.sco", mc / "strlt_gwg_RSp_1.sco", so / "DDR_1xLBL_M_Beton_7m.sco"});
            break;
        }
        if (lamp.empty()) lamp = first_of({mc / "strlt_gwg_70s_1.sco", so / "DDR_1xLBL_M_Beton_7m.sco", so / "Gaslight_Pole.sco"});
        int missing = 0, k = 0;
        for (const auto& pr : r.props) {
            const auto& sp = pr.kind == 2 ? lamp : pr.kind == 1 ? (small_tree.empty() ? trees[0] : small_tree) : trees[(k++) % 3];
            if (sp.empty()) {
                ++missing;
                continue;
            }
            map::MapObjectInst o{};
            o.id = next_object_id();
            o.sco_path = sp;
            o.position.x = pr.x;
            o.position.y = pr.y;
            const auto sc = sco::load_sco(sp);
            const bool abs_z = sc && sco::skip_terrain_add(*sc);
            o.position.z = pr.z - terrain_add(abs_z, pr.x, pr.y);
            o.rotation_deg.x = pr.heading_deg + (pr.kind == 2 && junc.lamp_flip ? 180.f : 0.f);
            o.varparent_id = parent;
            edit_objects.push_back(o);
            transient_objects.push_back(o);
            spawn_editor_object_gpu(edit_objects.back());
            if (saved) persist_editor_xy(pr.x, pr.y);
            ids.push_back(o.id);
        }
        if (missing)
            junc.msg += std::string("\n") + omsi::ui::i18n::tr_lit("Faltan árboles / faroles (Sceneryobjects\\Trees_MC, Streetobjects_RUE): ") +
                        std::to_string(missing);
        if (!ids.empty()) refresh_editor_lists();
        return ids;
    };
    auto junc_apply_hide = [&]() {
        if (junc.preview_obj == 0) return;
        auto& hid = panel.imgui_state().hidden_object_ids;
        if (junc.hide_model) hid.insert(junc.preview_obj);
        else hid.erase(junc.preview_obj);
        for (auto& sp : scene_places)
            if (sp.alive && sp.object_id == junc.preview_obj) renderer.set_chunk_visible(sp.chunk, !junc.hide_model);
    };
    // the AI drives a junction the moment it is on the map: the removed preview's lanes retired, the new ones sent
    // now (left to the traffic's own ring of feeds, they came up to two seconds later), the bus autopilot's
    // network built again
    auto junc_ai_now = [&](float x, float y) {
        ai_net.cx = 1e9f;
        if (!ai_traffic) return;
        ai_traffic_live_refresh();
        ai_traffic_feed(x, y);
    };
    // a fresh folder for a preview (the last one may still be mapped)
    auto junc_preview_dir_new = [&]() {
        const auto root = (cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root) / "Sceneryobjects" / "f4_bake" /
                          "_junction_preview";
        ++junc.gen_counter;
        return root / ("g" + std::to_string(junc.gen_counter) + "_" +
                       std::to_string(static_cast<long long>(GetTickCount64() % 1000000)));
    };
    // the preview object of a result: written to a fresh folder and spawned (written already: a background update)
    auto junc_put_preview = [&](const editor::JunctionResult& res, const std::filesystem::path& written_sco = {},
                                const std::filesystem::path& written_dir = {}) -> bool {
        namespace i18n = omsi::ui::i18n;
        junc_remove_preview();
        std::filesystem::path dir = written_dir, sco_path = written_sco;
        if (sco_path.empty()) {
            dir = junc_preview_dir_new();
            std::string err;
            sco_path = editor::write_junction_sco(res, dir, "preview", cfg.omsi_root, err);
            if (sco_path.empty()) {
                junc.msg = i18n::tr_lit("No se pudo escribir la vista previa: ") + err;
                junc.msg_err = true;
                return false;
            }
        }
        junc.preview_dir = dir;
        junc.preview_obj = junc_spawn(sco_path, res.cx, res.cy, res.cz, false, junc_rules(res));
        junc.preview_poles = junc_spawn_poles(res, junc.preview_obj, false);
        junc.preview_props = junc_spawn_props(res, junc.preview_obj, false);
        junc_apply_hide();
        junc_ai_now(res.cx, res.cy);
        return true;
    };
    // A background update (junc_generate with update): build_junction + its .sco on a worker thread of low priority
    // (on a one or two core PC the editor's frame keeps the CPU), the preview put on the map when it is done. One at a
    // time; asked again meanwhile, the newest options are made when it ends. The worker touches only its job.
    struct JuncJob {
        std::atomic<bool> done{false};
        std::uint64_t gen = 0;
        editor::JunctionResult res;
        editor::JunctionParams prm;
        std::vector<std::int32_t> ids;
        std::filesystem::path dir, sco;
        std::string write_err;
    };
    std::shared_ptr<JuncJob> junc_job;
    std::uint64_t junc_job_gen = 0; // bumped by Generate / undo / closing the tool: a running update is dropped
    bool junc_job_again = false;
    std::function<void(editor::JunctionResult, const editor::JunctionParams&, const std::vector<std::int32_t>&, bool, bool,
                       const std::filesystem::path&, const std::filesystem::path&)>
        junc_apply_result;
    std::function<void()> junc_job_poll;
    auto junc_job_drop = [&]() {
        ++junc_job_gen;
        junc_job_again = false;
    };
    auto junc_job_start = [&](std::vector<map::SplineInst> pack, std::vector<std::int32_t> ids) {
        if (junc_job) {
            junc_job_again = true;
            return;
        }
        auto job = std::make_shared<JuncJob>();
        job->gen = junc_job_gen;
        job->prm = junc.prm;
        job->ids = std::move(ids);
        job->dir = junc_preview_dir_new();
        junc_job = job;
        std::thread([job, pack = std::move(pack), root = cfg.omsi_root]() {
#ifdef _WIN32
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
            try {
                job->res = editor::build_junction(pack, root, job->prm);
                if (job->res.error.empty()) job->sco = editor::write_junction_sco(job->res, job->dir, "preview", root, job->write_err);
            } catch (const std::exception& e) {
                job->res.error = e.what();
            } catch (...) {
                job->res.error = "junction worker failed";
            }
            job->done.store(true, std::memory_order_release);
        }).detach();
    };
    // wait for a running update and put it on the map (Save keeps what the panel shows)
    auto junc_job_finish = [&]() {
        while (junc_job && !junc_job->done.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        junc_job_again = false;
        if (junc_job_poll) junc_job_poll();
    };
    // update: the same arms, size and view again with changed options (the lane turn toggles)
    auto junc_generate = [&](bool regen, bool update = false) {
        namespace i18n = omsi::ui::i18n;
        auto ids = junc_picked_ids();
        if (update && junc.spline_ids.size() >= 2) ids = junc.spline_ids;
        if (ids.size() < 2 && regen) ids = junc.spline_ids; // Regenerate keeps the arms it had
        if (ids.size() < 2) {
            junc.msg = i18n::tr_lit("Elegí al menos 2 calles con paths (Ctrl+clic en cada una).");
            junc.msg_err = true;
            return;
        }
        std::vector<map::SplineInst> pack;
        for (const auto id : ids)
            for (const auto& s : edit_splines)
                if (s.id == id) {
                    pack.push_back(s);
                    break;
                }
        junc.auto_lanes_added = junc.auto_lanes ? junc_lane_splines(pack) : 0;
        if (update) {
        } else if (regen) {
            ++junc.prm.variant;
        } else {
            junc.prm.variant = 0;
        }
        if (!update && !regen && ids != junc.spline_ids) {
            // other roads: the last junction's dragged centre / corners / main road don't belong to this one
            junc.prm.ring_dx = junc.prm.ring_dy = 0.f;
            junc.prm.corner_radii.clear();
            junc.prm.pole_opts.clear();
            junc.prm.main_roads.clear();
        }
        if (update) {
            // a changed option of the junction shown: made on a worker (the plate's surface, the islands and the .sco
            // took up to a few hundred ms on the editor's frame - each slider step froze the view); the newest
            // request wins, the preview is swapped when it is ready (junc_job_poll)
            junc_job_start(std::move(pack), std::move(ids));
            return;
        }
        junc_job_drop(); // (Generate / Regenerate: a background update still running is out of date)
        auto res = editor::build_junction(pack, cfg.omsi_root, junc.prm);
        junc_apply_result(std::move(res), junc.prm, ids, regen, update, {}, {});
    };
    junc_apply_result = [&](editor::JunctionResult res, const editor::JunctionParams& used,
                            const std::vector<std::int32_t>& ids, bool regen, bool update,
                            const std::filesystem::path& written_sco, const std::filesystem::path& written_dir) {
        namespace i18n = omsi::ui::i18n;
        if (!res.error.empty()) {
            junc.msg = res.error;
            junc.msg_err = true;
            if (!written_dir.empty()) {
                std::error_code ec;
                std::filesystem::remove_all(written_dir, ec);
            }
            return;
        }
        if (junc_hist.empty()) junc_hist.push_back({junc.prm, junc.spline_ids, junc.last, junc.have}); // (the start)
        if (!junc_put_preview(res, written_sco, written_dir)) return;
        if (!regen && !update) {
            // the preview has to be seen: aim the camera at the junction (Regenerate leaves the view alone)
            camera_apply_silent = true;
            camera.target_x = res.cx;
            camera.target_y = res.cy;
            camera.target_z = res.cz;
            camera.ground_z = res.cz;
            camera.radius = std::max(camera.radius, 55.f);
            camera.reset_mouse();
            camera_track_last = {res.cx, res.cy, res.cz, camera.radius};
            camera_track_init = true;
            camera_apply_silent = false;
        }
        junc.spline_ids = ids;
        junc.last = std::move(res);
        junc.have = true;
        if (junc_hist_pos + 1 < static_cast<int>(junc_hist.size()))
            junc_hist.erase(junc_hist.begin() + (junc_hist_pos + 1), junc_hist.end());
        junc_hist.push_back({used, junc.spline_ids, junc.last, true});
        constexpr std::size_t kMaxHist = 40;
        if (junc_hist.size() > kMaxHist) junc_hist.erase(junc_hist.begin(), junc_hist.end() - kMaxHist);
        junc_hist_pos = static_cast<int>(junc_hist.size()) - 1;
        char buf[256];
        std::snprintf(buf, sizeof(buf), i18n::tr_lit("%s: %d calles, %d uniones de carril, %d esquinas peatonales"),
                      used.kind == 1 ? i18n::tr_lit("Rotonda") : i18n::tr_lit("Cruce"),
                      static_cast<int>(junc.last.arms.size()), junc.last.car_links, junc.last.ped_links);
        junc.msg = buf;
        junc.msg_err = false;
        panel.set_status(junc.msg);
    };
    // every frame (junc_test_tick): a background update that is done goes on the map; one asked for meanwhile starts
    junc_job_poll = [&]() {
        if (!junc_job) return;
        if (!junc_job->done.load(std::memory_order_acquire)) return;
        auto job = std::move(junc_job);
        junc_job.reset();
        if (job->gen == junc_job_gen) {
            if (job->sco.empty() && job->res.error.empty()) {
                job->res.error = omsi::ui::i18n::tr_lit("No se pudo escribir la vista previa: ") + job->write_err;
            }
            junc_apply_result(std::move(job->res), job->prm, job->ids, false, true, job->sco, job->dir);
        } else if (!job->dir.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(job->dir, ec); // (dropped: Generate came in between)
        }
        if (junc_job_again && junc.have) {
            junc_job_again = false;
            junc_generate(false, true); // (with the options as they are now)
        }
    };
    auto junc_save_to = [&](const std::filesystem::path& picked_dir) {
        namespace i18n = omsi::ui::i18n;
        junc_job_finish(); // (an option changed a moment ago: save what the panel shows)
        if (!junc.have) return;
        const std::filesystem::path* picked = &picked_dir;
        std::string stem = junc.name;
        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '\t')) stem.pop_back();
        if (stem.empty()) stem = "f4_cruce";
        for (char& c : stem)
            if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                c = '_';
        HWND owner = glfwGetWin32Window(window);
        junc.last_dir = *picked;
        std::error_code ec;
        if (std::filesystem::exists(*picked / (stem + ".sco"), ec) ||
            std::filesystem::exists(*picked / "model" / (stem + ".o3d"), ec)) {
            if (MessageBoxW(owner, i18n::tr_litw(L"El .sco/.o3d ya existe. ¿Sobrescribir?"), L"Cruce",
                            MB_YESNO | MB_ICONWARNING) != IDYES)
                return;
        }
        std::string err;
        const auto sco_path = editor::write_junction_sco(junc.last, *picked, stem, cfg.omsi_root, err);
        if (sco_path.empty()) {
            junc.msg = i18n::tr_lit("No se pudo guardar: ") + err;
            junc.msg_err = true;
            return;
        }
        const float x = junc.last.cx, y = junc.last.cy, z = junc.last.cz;
        junc_remove_preview();
        push_undo("junction_save");
        const std::int32_t jid = junc_spawn(sco_path, x, y, z, true, junc_rules(junc.last));
        junc_spawn_poles(junc.last, jid, true);
        junc_spawn_props(junc.last, jid, true);
        junc_ai_now(x, y);
        panel.remember_catalog_path(sco_path);
        junc.have = false;
        junc_hist.clear();
        junc_hist_pos = -1;
        junc.msg = i18n::tr_lit("Guardado: ") + omsi::path_utf8(sco_path);
        junc.msg_err = false;
        panel.set_status(junc.msg);
        log::info("junction saved " + omsi::path_utf8(sco_path));
    };
    auto junc_step = [&](int dir) {
        namespace i18n = omsi::ui::i18n;
        junc_job_drop(); // (a background update would put back what is being undone)
        if (junc_hist.empty() || junc_hist_pos < 0) {
            panel.set_status(i18n::tr_lit("Cruce: nada que deshacer / rehacer"));
            return;
        }
        const int to = junc_hist_pos + dir;
        if (to < 0 || to >= static_cast<int>(junc_hist.size())) {
            panel.set_status(i18n::tr_lit("Cruce: nada que deshacer / rehacer"));
            return;
        }
        const JunctionSnap s = junc_hist[static_cast<std::size_t>(to)];
        junc.prm = s.prm;
        junc.spline_ids = s.spline_ids;
        if (s.have) {
            if (!junc_put_preview(s.last)) return;
            junc.last = s.last;
            junc.have = true;
        } else {
            junc_remove_preview();
            junc.have = false;
            junc_ai_now(junc.last.cx, junc.last.cy);
        }
        junc_hist_pos = to;
        junc.msg = dir < 0 ? i18n::tr_lit("Cruce: deshecho") : i18n::tr_lit("Cruce: rehecho");
        junc.msg_err = false;
        panel.set_status(junc.msg);
    };
    auto junc_undo = [&]() { junc_step(-1); };
    auto junc_redo = [&]() { junc_step(+1); };
    auto junc_save = [&]() {
        if (!junc.have) return;
        std::filesystem::path start = junc.last_dir;
        if (start.empty()) start = cfg.omsi_root / "Sceneryobjects";
        folder_picker.request(omsi::ui::i18n::tr_lit("Guardar el cruce (.sco + .o3d) en..."), start, save_places(),
                              [&](const std::filesystem::path& dir) { junc_save_to(dir); });
    };
    auto junc_tex_field = [&](int slot) -> std::filesystem::path& {
        auto& p = junc.prm;
        return slot == 0 ? p.tex_road : slot == 1 ? p.tex_side : slot == 2 ? p.tex_kerb : p.tex_island;
    };
    // the textures of the .sco / .sli under the click (same list as Make mesh's Pick)
    auto junc_tex_pick_click = [&](float mx, float my, float fw, float fh, const float* wvp) {
        namespace i18n = omsi::ui::i18n;
        const bool obj = junc.tex_pick_kind == 1;
        const int idx = obj ? pick_object_index(mx, my, fw, fh, wvp) : pick_spline_index(mx, my, fw, fh, wvp);
        if (idx < 0 || (obj && static_cast<std::size_t>(idx) >= edit_objects.size()) ||
            (!obj && static_cast<std::size_t>(idx) >= edit_splines.size())) {
            panel.set_status(obj ? i18n::tr_lit("Pick textura: click sobre un .sco") : i18n::tr_lit("Pick textura: click sobre un .sli"));
            return;
        }
        std::vector<std::filesystem::path> out;
        std::unordered_set<std::string> seen;
        auto add = [&](const std::filesystem::path& from, const std::string& name) {
            if (name.empty()) return;
            const auto r = gfx::dx12::resolve_texture_path(from, name, cfg.omsi_root);
            if (!r) return;
            if (seen.insert(r->lexically_normal().string()).second) out.push_back(*r);
        };
        if (obj) {
            const auto& o = edit_objects[static_cast<std::size_t>(idx)];
            junc.tex_src = o.sco_path.filename().string();
            if (const auto* sco = sco::load_sco(o.sco_path)) {
                if (sco->tree.valid) add(o.sco_path, sco->tree.texture);
                for (const auto& ref : sco->meshes) {
                    if (ref.is_o3d) {
                        if (const auto m = o3d::load_mapped_shared(ref.mesh_file); m && m->valid())
                            for (const auto& mat : m->mesh().parse_materials()) add(ref.mesh_file, mat.texture);
                    } else if (const auto xf = xfile::load_x_file(ref.mesh_file)) {
                        for (const auto& part : xf->parts) add(ref.mesh_file, part.texture_filename);
                    }
                }
            }
        } else {
            const auto& s = edit_splines[static_cast<std::size_t>(idx)];
            junc.tex_src = s.sli_path.filename().string();
            if (const auto def = spline::load_sli(s.sli_path))
                for (const auto& t : def->textures) add(s.sli_path, t);
        }
        junc.tex_list = std::move(out);
        junc.tex_list_slot = junc.tex_pick_slot;
        junc.tex_list_open = true;
        junc.tex_pick_kind = 0;
        junc.tex_pick_hover = -1;
        panel.set_status(i18n::tr_lit("Texturas de ") + junc.tex_src + ": " + std::to_string(junc.tex_list.size()));
    };
    auto junc_set_active = [&](bool on) {
        if (on == junc.active) return;
        junc.active = on;
        junc.tex_pick_kind = 0;
        junc.tex_list_open = false;
        junc.main_hov_arm = junc.pick_hov_arm = -1; // (no hover outline left over)
        if (!on) {
            junc_job_drop();       // (a background update must not bring the preview back)
            junc_remove_preview(); // (not saved: the preview goes)
            junc.have = false;
            junc_hist.clear();
            junc_hist_pos = -1;
        } else {
            junc.msg.clear();
        }
    };

    // --- the view of the preview: its paths as wide as they are (lit by their traffic light), handles to drag ---
    auto junc_screen = [&](float& fw, float& fh, float* wvp, float& sx, float& sy) {
        int pw = 1, ph = 1;
        glfwGetFramebufferSize(window, &pw, &ph);
        fw = static_cast<float>((std::max)(1, pw));
        fh = static_cast<float>((std::max)(1, ph));
        camera.build_world_view_proj(fw / fh, wvp);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        sx = disp.x / fw;
        sy = disp.y / fh;
    };
    // the point of the plane z under an ImGui position
    auto junc_ground_at = [&](ImVec2 m, float z, const float* wvp_t, float fw, float fh, float sx, float sy, float& gx,
                              float& gy) -> bool {
        DirectX::XMFLOAT4X4 mt{};
        std::memcpy(&mt, wvp_t, sizeof(mt));
        const DirectX::XMMATRIX w = DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&mt));
        DirectX::XMVECTOR det{};
        const DirectX::XMMATRIX inv = DirectX::XMMatrixInverse(&det, w);
        const float nx = (m.x / sx) / fw * 2.f - 1.f, ny = 1.f - (m.y / sy) / fh * 2.f;
        DirectX::XMFLOAT4 a{}, b{};
        DirectX::XMStoreFloat4(&a, DirectX::XMVector4Transform(DirectX::XMVectorSet(nx, ny, 0.f, 1.f), inv));
        DirectX::XMStoreFloat4(&b, DirectX::XMVector4Transform(DirectX::XMVectorSet(nx, ny, 1.f, 1.f), inv));
        if (std::fabs(a.w) < 1e-8f || std::fabs(b.w) < 1e-8f) return false;
        const float ax = a.x / a.w, ay = a.y / a.w, az = a.z / a.w;
        const float bx = b.x / b.w, by = b.y / b.w, bz = b.z / b.w;
        if (std::fabs(bz - az) < 1e-6f) return false;
        const float t = (z - az) / (bz - az);
        if (t < 0.f) return false;
        gx = ax + (bx - ax) * t;
        gy = ay + (by - ay) * t;
        return true;
    };
    // the clock of the crossing's traffic lights: the one its poles run on (x5 included), so the paths shown in
    // colour change with the lights on the map; the editor's own until the controller is up
    auto junc_clock = [&](float cycle) {
        if (cycle <= 0.f) return 0.f;
        if (junc.preview_obj != 0) {
            const float e = scenery_scripts.traffic_light_elapsed(junc.preview_obj);
            if (e >= 0.f) return std::fmod(e, cycle);
        }
        const float sc = panel.imgui_state().traffic_light_x5 ? 5.f : 1.f;
        return std::fmod(static_cast<float>(ImGui::GetTime()) * sc, cycle);
    };
    auto junc_phase_now = [&](const editor::JunctionSignalLight& l, float cycle) {
        if (cycle <= 0.f || l.phases.empty()) return 0;
        const float t = junc_clock(cycle);
        float acc = 0.f;
        for (const auto& [ph, d] : l.phases) {
            acc += d;
            if (t < acc) return ph;
        }
        return l.phases.back().first;
    };
    // an incoming lane's .sli path index from its place in JunctionArmInfo::moves (kerb side first): the links'
    // first pieces start on the lanes, the kerb lane is the one farthest out on the incoming side
    auto junc_lane_sli = [&](const editor::JunctionResult& r, int ai, int li) -> int {
        const auto& a = r.arms[static_cast<std::size_t>(ai)];
        std::vector<std::pair<float, int>> v;
        for (const auto& p : r.paths) {
            if (p.typ != 0 || p.from_arm != ai || !p.first || p.from_sli < 0) continue;
            bool seen = false;
            for (const auto& q : v) seen |= q.second == p.from_sli;
            if (seen) continue;
            const float dx = p.x + r.cx - a.mouth_x, dy = p.y + r.cy - a.mouth_y;
            const float u = dx * a.dir_y - dy * a.dir_x; // (right of the outward direction)
            v.push_back({u * a.in_side, p.from_sli});
        }
        std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
        return li >= 0 && static_cast<std::size_t>(li) < v.size() ? v[static_cast<std::size_t>(li)].second : -1;
    };
    auto junc_arrow_head = [](ImDrawList* dl, ImVec2 from, ImVec2 to, ImU32 col) {
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l < 1.f) return;
        const float ux = dx / l, uy = dy / l;
        const float s = 14.f;
        dl->AddTriangleFilled(to, ImVec2(to.x - ux * s - uy * s * 0.55f, to.y - uy * s + ux * s * 0.55f),
                              ImVec2(to.x - ux * s + uy * s * 0.55f, to.y - uy * s - ux * s * 0.55f), col);
    };
    // a path as a ribbon of its width (an arrow head at its end if asked)
    auto junc_ribbon = [&](const editor::JunctionResult& r, const editor::JunctionPath& p, ImU32 col, auto& proj,
                           ImDrawList* dl, bool arrow) {
        sco::ScoPath sp{};
        sp.x = p.x;
        sp.y = p.y;
        sp.z = p.z;
        sp.heading_deg = p.heading_deg;
        sp.radius = p.radius;
        sp.length = p.length;
        const auto mini = sco::sco_path_to_spline_inst(sp);
        const int ns = (std::clamp)(static_cast<int>(p.length / 1.5f) + 1, 2, 16);
        ImVec2 pl{}, pr{}, pc{}, last_c{};
        bool have_prev = false;
        for (int k = 0; k <= ns; ++k) {
            const float s = p.length * static_cast<float>(k) / static_cast<float>(ns);
            const auto e = spline::evaluate_spline(mini, s);
            const float h = (p.heading_deg + (p.radius != 0.f ? s / p.radius * 57.2957795f : 0.f)) * 0.0174532925f;
            const float rx = std::cos(h), ry = -std::sin(h);
            const float z = p.z + p.grad_start * s + (p.grad_end - p.grad_start) * s * s / (2.f * (std::max)(p.length, 0.01f));
            const float hw = 0.5f * p.width;
            ImVec2 l{}, rr{}, c{};
            const bool ok = proj(r.cx + e.x - rx * hw, r.cy + e.y - ry * hw, r.cz + z + 0.03f, l) &&
                            proj(r.cx + e.x + rx * hw, r.cy + e.y + ry * hw, r.cz + z + 0.03f, rr) &&
                            proj(r.cx + e.x, r.cy + e.y, r.cz + z + 0.05f, c);
            if (ok && have_prev) dl->AddQuadFilled(pl, pr, rr, l, col);
            if (ok) {
                last_c = pc;
                pl = l;
                pr = rr;
                pc = c;
            }
            have_prev = ok;
        }
        // (an arrow where the link reaches a road: the piece's end on a mouth)
        if (arrow && have_prev && p.to_spline != 0) {
            bool at_mouth = false;
            const auto e = spline::evaluate_spline(mini, p.length);
            for (const auto& a : r.arms)
                at_mouth |= std::hypot(e.x + r.cx - a.mouth_x, e.y + r.cy - a.mouth_y) < 0.5f * a.road_width + 1.f;
            if (at_mouth) {
                dl->AddLine(last_c, pc, IM_COL32(255, 255, 255, 220), 2.f);
                junc_arrow_head(dl, last_c, pc, IM_COL32(255, 255, 255, 240));
            }
        }
    };
    auto junc_draw_view = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (!junc.have) return;
        const auto& r = junc.last;
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
        junc_screen(fw, fh, wvp, sx, sy);
        auto proj = [&](float x, float y, float z, ImVec2& out) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            out = ImVec2(a * sx, b * sy);
            return true;
        };
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;
        if (junc.show_width) {
            for (const auto& p : r.paths) {
                ImU32 col = p.typ == 1 ? IM_COL32(90, 220, 120, 95) : IM_COL32(80, 160, 255, 95);
                if (p.tl >= 0 && static_cast<std::size_t>(p.tl) < r.signals.lights.size()) {
                    // (the pole's own light when the crossing's controller runs: exactly what the map shows)
                    int ph = junc.preview_obj != 0 ? scenery_scripts.traffic_light_phase(junc.preview_obj, p.tl) : -1;
                    if (ph < 0) ph = junc_phase_now(r.signals.lights[static_cast<std::size_t>(p.tl)], r.signals.cycle);
                    col = ph == 6 ? IM_COL32(60, 230, 60, 150) : ph == 9 ? IM_COL32(250, 210, 40, 150)
                        : ph == 3 ? IM_COL32(250, 140, 40, 150) : IM_COL32(240, 50, 50, 150);
                }
                sco::ScoPath sp{};
                sp.x = p.x;
                sp.y = p.y;
                sp.z = p.z;
                sp.heading_deg = p.heading_deg;
                sp.radius = p.radius;
                sp.length = p.length;
                const auto mini = sco::sco_path_to_spline_inst(sp);
                const int ns = (std::clamp)(static_cast<int>(p.length / 1.5f) + 1, 2, 16);
                ImVec2 pl{}, pr{};
                bool have_prev = false;
                for (int k = 0; k <= ns; ++k) {
                    const float s = p.length * static_cast<float>(k) / static_cast<float>(ns);
                    const auto e = spline::evaluate_spline(mini, s);
                    const float h = (p.heading_deg + (p.radius != 0.f ? s / p.radius * 57.2957795f : 0.f)) * 0.0174532925f;
                    const float rx = std::cos(h), ry = -std::sin(h); // right of the heading (x east, y north)
                    const float z = p.z + p.grad_start * s + (p.grad_end - p.grad_start) * s * s / (2.f * (std::max)(p.length, 0.01f));
                    const float hw = 0.5f * p.width;
                    ImVec2 l{}, rr{};
                    const bool ok = proj(r.cx + e.x - rx * hw, r.cy + e.y - ry * hw, r.cz + z + 0.03f, l) &&
                                    proj(r.cx + e.x + rx * hw, r.cy + e.y + ry * hw, r.cz + z + 0.03f, rr);
                    if (ok && have_prev) dl->AddQuadFilled(pl, pr, rr, l, col);
                    if (ok) {
                        pl = l;
                        pr = rr;
                    }
                    have_prev = ok;
                }
            }
        }
        // "Giros por carril": each road outlined in orange (the one under the mouse brighter), the lane / turn under
        // the mouse as arrows along its paths
        // (also while picking the main road: every road with its number, the one under the mouse brighter)
        if (junc.turns_open || junc.main_hov_arm >= 0) {
            for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                const auto& a = r.arms[ai];
                if (a.moves.empty() && junc.main_hov_arm < 0) continue;
                const map::SplineInst* sp = nullptr;
                for (const auto& s : edit_splines)
                    if (s.id == a.spline_id) {
                        sp = &s;
                        break;
                    }
                if (!sp) continue;
                float lo = 1e9f, hi = -1e9f;
                for (const auto& l : a.lanes) {
                    lo = (std::min)(lo, l.lateral - 0.5f * l.width);
                    hi = (std::max)(hi, l.lateral + 0.5f * l.width);
                }
                if (lo > hi) continue;
                const bool hot = junc.hl_arm == static_cast<int>(ai) || junc.main_hov_arm == static_cast<int>(ai);
                const bool is_main = std::find(junc.prm.main_roads.begin(), junc.prm.main_roads.end(), a.spline_id) !=
                                     junc.prm.main_roads.end();
                const ImU32 col = is_main ? (hot ? IM_COL32(60, 220, 255, 255) : IM_COL32(60, 220, 255, 170))
                                          : (hot ? IM_COL32(255, 150, 30, 255) : IM_COL32(255, 150, 30, 150));
                const float th = hot ? 4.f : 2.f;
                const float L = sp->length;
                const int ns = (std::clamp)(static_cast<int>(L / 2.f) + 1, 2, 48);
                for (float lat : {lo, hi}) {
                    ImVec2 prev{};
                    bool hp = false;
                    for (int k = 0; k <= ns; ++k) {
                        const auto e = spline::evaluate_spline(*sp, L * static_cast<float>(k) / static_cast<float>(ns), lat, 0.f);
                        ImVec2 q{};
                        const bool ok = proj(e.x, e.y, e.z + 0.08f, q);
                        if (ok && hp) dl->AddLine(prev, q, col, th);
                        prev = q;
                        hp = ok;
                    }
                }
                for (float al : {0.f, L}) {
                    const auto e0 = spline::evaluate_spline(*sp, al, lo, 0.f), e1 = spline::evaluate_spline(*sp, al, hi, 0.f);
                    ImVec2 q0{}, q1{};
                    if (proj(e0.x, e0.y, e0.z + 0.08f, q0) && proj(e1.x, e1.y, e1.z + 0.08f, q1)) dl->AddLine(q0, q1, col, th);
                }
                ImVec2 m{};
                if (proj(a.mouth_x, a.mouth_y, r.cz + 1.5f, m)) {
                    char t[8];
                    std::snprintf(t, sizeof(t), "%d", static_cast<int>(ai + 1));
                    dl->AddCircleFilled(m, 11.f, IM_COL32(30, 30, 30, 200));
                    dl->AddText(ImVec2(m.x - 4.f, m.y - 7.f), col, t);
                }
            }
            if (junc.hl_arm >= 0 && junc.hl_li >= 0 && static_cast<std::size_t>(junc.hl_arm) < r.arms.size()) {
                const int sli = junc_lane_sli(r, junc.hl_arm, junc.hl_li);
                const int want = junc.hl_bit == editor::kMoveStraight ? 0 : junc.hl_bit == editor::kMoveKerb ? 1
                                 : junc.hl_bit == editor::kMoveAcross ? 2 : -1;
                bool any = false;
                for (const auto& p : r.paths) {
                    if (p.typ != 0 || p.from_arm != junc.hl_arm || p.from_sli != sli) continue;
                    if (want >= 0 && p.move != want) continue;
                    any = true;
                    junc_ribbon(r, p, IM_COL32(255, 150, 30, 170), proj, dl, true);
                }
                if (!any && want >= 0) {
                    // the turn is off: a plain arrow from the lane toward the roads it would reach
                    const auto& a = r.arms[static_cast<std::size_t>(junc.hl_arm)];
                    for (std::size_t bi = 0; bi < r.arms.size(); ++bi) {
                        if (static_cast<int>(bi) == junc.hl_arm) continue;
                        const auto& b = r.arms[bi];
                        const float in_x = -a.dir_x, in_y = -a.dir_y;
                        const float psi = std::atan2(in_x * b.dir_y - in_y * b.dir_x, in_x * b.dir_x + in_y * b.dir_y);
                        int cat = 0;
                        if (std::fabs(psi) > 0.6f) {
                            const float kx = a.dir_y * a.in_side, ky = -a.dir_x * a.in_side; // (the kerb side)
                            cat = (b.dir_x * kx + b.dir_y * ky) > 0.f ? 1 : 2;
                        }
                        if (cat != want) continue;
                        ImVec2 s0{}, s1{};
                        if (proj(a.mouth_x, a.mouth_y, r.cz + 0.2f, s0) && proj(b.mouth_x, b.mouth_y, r.cz + 0.2f, s1)) {
                            dl->AddLine(s0, s1, IM_COL32(255, 150, 30, 120), 3.f);
                            junc_arrow_head(dl, s0, s1, IM_COL32(255, 150, 30, 200));
                        }
                    }
                }
            }
        }
        // "Destino del carril": the lane in (cyan) and the lane out under the mouse (magenta) drawn on their roads, and
        // the link between them - solid where it is there, dashed where ticking the box would make it
        if (junc.pick_win && junc.pick_arm >= 0 && junc.pick_hov_arm >= 0 &&
            static_cast<std::size_t>(junc.pick_arm) < r.arms.size() && static_cast<std::size_t>(junc.pick_hov_arm) < r.arms.size()) {
            // a lane where it meets the junction: its strip along its own spline for the first metres out of the mouth;
            // mouth point + the way into the junction for the dashed preview
            auto lane_strip = [&](int ai, int sli, ImU32 col, float& mx, float& my, float& mz, float& inx, float& iny) -> bool {
                const auto& arm = r.arms[static_cast<std::size_t>(ai)];
                const editor::JunctionLaneInfo* ln = nullptr;
                for (const auto& l : arm.lanes)
                    if (l.sli == sli) ln = &l;
                if (!ln) return false;
                const std::int32_t sid = ln->spline_id != 0 ? ln->spline_id : arm.spline_id;
                const map::SplineInst* sp = nullptr;
                for (const auto& s : edit_splines)
                    if (s.id == sid) {
                        sp = &s;
                        break;
                    }
                if (!sp || sp->length < 0.05f) return false;
                const float L = sp->length;
                const auto e0 = spline::evaluate_spline(*sp, 0.f, ln->lateral, 0.f);
                const auto e1 = spline::evaluate_spline(*sp, L, ln->lateral, 0.f);
                const bool at_start = std::hypot(e0.x - arm.mouth_x, e0.y - arm.mouth_y) <= std::hypot(e1.x - arm.mouth_x, e1.y - arm.mouth_y);
                const float run = (std::min)(14.f, L);
                const int ns = (std::max)(2, static_cast<int>(run / 1.5f));
                const float hw = 0.5f * (std::max)(ln->width, 1.f);
                ImVec2 pl{}, pr{};
                bool hp = false;
                for (int k = 0; k <= ns; ++k) {
                    const float d = run * static_cast<float>(k) / static_cast<float>(ns);
                    const float al = at_start ? d : L - d;
                    const auto a0 = spline::evaluate_spline(*sp, al, ln->lateral - hw, 0.f);
                    const auto a1 = spline::evaluate_spline(*sp, al, ln->lateral + hw, 0.f);
                    ImVec2 q0{}, q1{};
                    const bool ok = proj(a0.x, a0.y, a0.z + 0.1f, q0) && proj(a1.x, a1.y, a1.z + 0.1f, q1);
                    if (ok && hp) dl->AddQuadFilled(pl, pr, q1, q0, col);
                    if (ok) {
                        pl = q0;
                        pr = q1;
                    }
                    hp = ok;
                }
                const auto& m = at_start ? e0 : e1;
                const auto& n2 = spline::evaluate_spline(*sp, at_start ? (std::min)(1.f, L) : (std::max)(0.f, L - 1.f), ln->lateral, 0.f);
                mx = m.x;
                my = m.y;
                mz = m.z;
                // into the junction: from a metre out toward the mouth
                const float dx = m.x - n2.x, dy = m.y - n2.y, dl2 = std::hypot(dx, dy);
                inx = dl2 > 1e-4f ? dx / dl2 : -arm.dir_x;
                iny = dl2 > 1e-4f ? dy / dl2 : -arm.dir_y;
                return true;
            };
            const ImU32 c_in = IM_COL32(60, 220, 255, 170), c_out = IM_COL32(255, 70, 220, 190);
            float ax = 0.f, ay = 0.f, az = 0.f, aix = 0.f, aiy = 0.f;
            const bool have_in = lane_strip(junc.pick_arm, junc.pick_sli, c_in, ax, ay, az, aix, aiy);
            const auto& tb = r.arms[static_cast<std::size_t>(junc.pick_hov_arm)];
            std::vector<int> outs;
            if (junc.pick_hov_sli >= 0) outs.push_back(junc.pick_hov_sli);
            else
                for (const auto& l : tb.lanes)
                    if (l.typ == 0 && l.out) outs.push_back(l.sli);
            for (const int s : outs) {
                float bx = 0.f, by = 0.f, bz = 0.f, bix = 0.f, biy = 0.f;
                if (!lane_strip(junc.pick_hov_arm, s, c_out, bx, by, bz, bix, biy)) continue;
                bool linked = false;
                for (const auto& p : r.paths) {
                    if (p.typ != 0 || p.from_arm != junc.pick_arm || p.from_sli != junc.pick_sli) continue;
                    if (p.to_spline != tb.spline_id || p.to_sli != s) continue;
                    linked = true;
                    junc_ribbon(r, p, IM_COL32(255, 70, 220, 200), proj, dl, true);
                }
                if (!linked && have_in) {
                    // the link ticking would ask for: a curve from the lane in to the lane out (bix/biy point into the
                    // junction at the lane out, so it leaves the other way)
                    const float dist = std::hypot(bx - ax, by - ay);
                    const float k = 0.4f * dist;
                    const float c1x = ax + aix * k, c1y = ay + aiy * k, c2x = bx + bix * k, c2y = by + biy * k;
                    ImVec2 prev{};
                    bool hp = false;
                    constexpr int kN = 24;
                    for (int i = 0; i <= kN; ++i) {
                        const float t = static_cast<float>(i) / kN, u = 1.f - t;
                        const float x = u * u * u * ax + 3.f * u * u * t * c1x + 3.f * u * t * t * c2x + t * t * t * bx;
                        const float y = u * u * u * ay + 3.f * u * u * t * c1y + 3.f * u * t * t * c2y + t * t * t * by;
                        const float z = az + (bz - az) * t + 0.25f;
                        ImVec2 q{};
                        const bool ok = proj(x, y, z, q);
                        if (ok && hp && (i % 2 == 1)) dl->AddLine(prev, q, IM_COL32(255, 70, 220, 230), 3.f); // (dashed)
                        if (ok && hp && i == kN) junc_arrow_head(dl, prev, q, IM_COL32(255, 70, 220, 240));
                        prev = q;
                        hp = ok;
                    }
                }
            }
        }
        // the stage running now (the same clock as the coloured paths)
        if (!r.signals.stages.empty() && r.signals.cycle > 0.f) {
            const float t = junc_clock(r.signals.cycle);
            const editor::JunctionSignalStage* cur = &r.signals.stages.front();
            for (const auto& s : r.signals.stages)
                if (t >= s.start) cur = &s;
            ImVec2 c{};
            if (proj(r.cx, r.cy, r.cz + 4.f, c)) {
                char b[160];
                std::snprintf(b, sizeof(b), "%s  %.0f / %.0f s", cur->name.c_str(), t, r.signals.cycle);
                dl->AddText(ImVec2(c.x - 60.f, c.y), IM_COL32(255, 255, 255, 230), b);
            }
        }
        if (!junc.gizmos) return;
        // handles: the ring's outer kerb and island, each crossing corner's kerb (drag = its radius)
        struct Hd {
            float x, y;
            int id;
            ImU32 col;
        };
        std::vector<Hd> hs;
        const bool ring = r.ring_radius_used > 0.f;
        auto circle = [&](float rad, ImU32 col) {
            ImVec2 prev{};
            bool hp = false;
            for (int k = 0; k <= 64; ++k) {
                const float a = static_cast<float>(k) / 64.f * 6.2831853f;
                ImVec2 q{};
                const bool ok = proj(r.cx + std::cos(a) * rad, r.cy + std::sin(a) * rad, r.cz + 0.05f, q);
                if (ok && hp) dl->AddLine(prev, q, col, 2.f);
                prev = q;
                hp = ok;
            }
        };
        if (ring) {
            const float ro = junc.giz_active == 0 ? junc.giz_val : r.ring_radius_used;
            const float ri = junc.giz_active == 1 ? junc.giz_val : r.island_radius_used;
            circle(ro, IM_COL32(255, 200, 60, 200));
            circle(ri, IM_COL32(60, 220, 255, 200));
            hs.push_back({r.cx + ro, r.cy, 0, IM_COL32(255, 200, 60, 255)});
            hs.push_back({r.cx + ri * 0.7071f, r.cy + ri * 0.7071f, 1, IM_COL32(60, 220, 255, 255)});
            hs.push_back({r.cx, r.cy, 2, IM_COL32(255, 255, 255, 255)}); // the centre: drag = move the roundabout
            if (junc.giz_active == 2) {
                ImVec2 a{}, b{};
                if (proj(r.cx, r.cy, r.cz + 0.1f, a) && proj(junc.giz_x, junc.giz_y, r.cz + 0.1f, b))
                    dl->AddLine(a, b, IM_COL32(255, 255, 255, 200), 2.f);
            }
        } else {
            for (std::size_t i = 0; i < r.corners.size(); ++i)
                if (r.corners[i].fillet) hs.push_back({r.corners[i].x, r.corners[i].y, 100 + static_cast<int>(i), IM_COL32(255, 120, 220, 255)});
        }
        bool regen = false;
        const ImGuiIO& io = ImGui::GetIO();
        for (const auto& h : hs) {
            ImVec2 s{};
            if (!proj(h.x, h.y, r.cz + 0.1f, s)) continue;
            if (s.x < 0.f || s.y < 0.f || s.x > io.DisplaySize.x || s.y > io.DisplaySize.y) continue;
            char wn[32];
            std::snprintf(wn, sizeof(wn), "##junc_giz%d", h.id);
            ImGui::SetNextWindowPos(ImVec2(s.x - 10.f, s.y - 10.f));
            ImGui::SetNextWindowSize(ImVec2(20.f, 20.f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(4.f, 4.f));
            ImGui::Begin(wn, nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
            ImGui::InvisibleButton("h", ImVec2(20.f, 20.f));
            const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
            if (act) {
                float gx = 0.f, gy = 0.f;
                if (junc_ground_at(io.MousePos, r.cz, wvp, fw, fh, sx, sy, gx, gy)) {
                    if (h.id == 2) {
                        junc.giz_x = gx;
                        junc.giz_y = gy;
                    } else if (h.id == 0 || h.id == 1) {
                        const float d = std::hypot(gx - r.cx, gy - r.cy);
                        junc.giz_val = h.id == 0 ? (std::clamp)(d, 3.5f, 60.f) : (std::clamp)(d, 0.8f, (std::max)(0.9f, r.ring_radius_used - 2.5f));
                    } else {
                        const auto& c = r.corners[static_cast<std::size_t>(h.id - 100)];
                        const float d0 = std::hypot(c.x - c.ax, c.y - c.ay);
                        const float k = c.radius > 0.1f && d0 > 0.01f ? d0 / c.radius : 1.f;
                        junc.giz_val = (std::clamp)(std::hypot(gx - c.ax, gy - c.ay) / k, 0.5f, 60.f);
                    }
                    junc.giz_active = h.id;
                }
            }
            if (ImGui::IsItemDeactivated() && junc.giz_active == h.id) {
                auto& p = junc.prm;
                if (h.id == 2) {
                    p.ring_dx += junc.giz_x - r.cx;
                    p.ring_dy += junc.giz_y - r.cy;
                } else if (h.id == 0) {
                    p.ring_radius = junc.giz_val;
                    p.variant = 0;
                } else if (h.id == 1) {
                    p.ring_width = (std::max)(2.5f, r.ring_radius_used - junc.giz_val);
                    p.ring_radius = r.ring_radius_used;
                    p.variant = 0;
                } else {
                    const std::size_t ci = static_cast<std::size_t>(h.id - 100);
                    if (p.corner_radii.size() < r.corners.size()) p.corner_radii.resize(r.corners.size(), 0.f);
                    p.corner_radii[ci] = junc.giz_val;
                }
                junc.giz_active = -1;
                regen = true;
            }
            if (hov || act) {
                if (h.id == 2)
                    ImGui::SetTooltip("%s", i18n::tr_lit("Mover la rotonda (arrastrá el centro)"));
                else if (h.id == 0)
                    ImGui::SetTooltip(i18n::tr_lit("Radio exterior de la rotonda: %.1f m"), act ? junc.giz_val : r.ring_radius_used);
                else if (h.id == 1) {
                    const float ri = act ? junc.giz_val : r.island_radius_used;
                    const float w = r.ring_radius_used - ri;
                    ImGui::SetTooltip(i18n::tr_lit("Centro de la rotonda: radio %.1f m\nAnillo %.1f m (carril %.1f m)"), ri, w,
                                      w / static_cast<float>((std::max)(1, junc.prm.ring_lanes)));
                } else {
                    const auto& c = r.corners[static_cast<std::size_t>(h.id - 100)];
                    ImGui::SetTooltip(i18n::tr_lit("Esquina %d: radio %.1f m (arrastrá)"), h.id - 100 + 1, act ? junc.giz_val : c.radius);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
            const ImVec2 at = act ? io.MousePos : s;
            dl->AddCircleFilled(at, hov || act ? 9.f : 7.f, h.col);
            dl->AddCircle(at, hov || act ? 9.f : 7.f, IM_COL32(20, 20, 20, 255), 0, 2.f);
        }
        // traffic light poles: drag a node to move the pole on the 3D (its head goes with it), click it for its kind
        if (!r.signals.poles.empty() && junc.prm.signals.poles) {
            auto top_z = [&](float x, float y) {
                // the crossing's own surface (any material: sidewalks too), else what is under it on the map
                std::optional<float> best;
                for (const auto& t : r.mesh.triangles) {
                    const auto& a = r.mesh.vertices[t.i0].position;
                    const auto& b = r.mesh.vertices[t.i1].position;
                    const auto& c = r.mesh.vertices[t.i2].position;
                    const float px = x - r.cx, py = y - r.cy;
                    const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
                    if (std::fabs(d) < 1e-9f) continue;
                    const float l0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / d;
                    const float l1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / d;
                    const float l2 = 1.f - l0 - l1;
                    if (l0 < -1e-4f || l1 < -1e-4f || l2 < -1e-4f) continue;
                    const float z = r.cz + l0 * a[2] + l1 * b[2] + l2 * c[2];
                    if (!best || z > *best) best = z;
                }
                if (best) return *best;
                const float terr = sample_terrain_editor_xy(x, y);
                const float hit = sample_place_world_z_ex(x, y, junc.preview_obj, 0, true, false);
                return (hit > terr + 0.f && hit < r.cz + 2.f) ? hit : terr; // (not the top of a pole's head)
            };
            static const char* kStyle[4] = {"Mástil chico", "Látigo (con semáforo arriba)", "Horca en L (con semáforo arriba)",
                                            "Solo el semáforo"};
            bool respawn = false;
            for (std::size_t i = 0; i < r.signals.poles.size(); ++i) {
                int style = 0;
                const auto pe = junc_pole_eff(r, i, style);
                if (pe.host >= 0) continue; // (its head is on another pole's mast: that one's node moves both)
                const int hid = 200 + static_cast<int>(i);
                ImVec2 s{};
                if (!proj(pe.x, pe.y, pe.z + 0.1f, s)) continue;
                if (s.x < 0.f || s.y < 0.f || s.x > io.DisplaySize.x || s.y > io.DisplaySize.y) continue;
                char wn[32];
                std::snprintf(wn, sizeof(wn), "##junc_pole%d", hid);
                ImGui::SetNextWindowPos(ImVec2(s.x - 9.f, s.y - 9.f));
                ImGui::SetNextWindowSize(ImVec2(18.f, 18.f));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(4.f, 4.f));
                ImGui::Begin(wn, nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
                ImGui::InvisibleButton("p", ImVec2(18.f, 18.f));
                const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
                if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.f)) {
                    float gx = 0.f, gy = 0.f;
                    if (junc_ground_at(io.MousePos, pe.z, wvp, fw, fh, sx, sy, gx, gy)) {
                        junc.giz_x = gx;
                        junc.giz_y = gy;
                        junc.giz_z = top_z(gx, gy);
                        junc.giz_active = hid;
                    }
                }
                if (ImGui::IsItemDeactivated()) {
                    if (junc.giz_active == hid) {
                        auto& po = junc.prm.pole_opts;
                        if (po.size() < r.signals.poles.size()) po.resize(r.signals.poles.size());
                        po[i].moved = true;
                        po[i].x = junc.giz_x;
                        po[i].y = junc.giz_y;
                        po[i].z = junc.giz_z;
                        junc.giz_active = -1;
                        respawn = true;
                    } else {
                        junc.pole_menu = junc.pole_menu == static_cast<int>(i) ? -1 : static_cast<int>(i); // a click
                    }
                }
                if ((hov || act) && junc.pole_menu != static_cast<int>(i))
                    ImGui::SetTooltip(i18n::tr_lit("Semáforo %d: %s\nArrastrá para moverlo, clic para elegir el poste"),
                                      static_cast<int>(i) + 1, i18n::tr_lit(kStyle[style]));
                ImGui::End();
                ImGui::PopStyleVar(2);
                ImVec2 at = s;
                if (act && junc.giz_active == hid) {
                    ImVec2 q{};
                    if (proj(junc.giz_x, junc.giz_y, junc.giz_z + 0.1f, q)) at = q;
                    dl->AddLine(s, at, IM_COL32(255, 80, 80, 200), 2.f);
                }
                const ImU32 col = pe.kind == 2 ? IM_COL32(255, 90, 220, 255) : pe.kind == 1 ? IM_COL32(255, 170, 40, 255) : IM_COL32(255, 70, 70, 255);
                dl->AddRectFilled(ImVec2(at.x - 6.f, at.y - 6.f), ImVec2(at.x + 6.f, at.y + 6.f), col, 2.f);
                dl->AddRect(ImVec2(at.x - 6.f, at.y - 6.f), ImVec2(at.x + 6.f, at.y + 6.f), IM_COL32(20, 20, 20, 255), 2.f, 0, 2.f);
                // the menu under the node: arrows go through the kinds of pole
                if (junc.pole_menu == static_cast<int>(i)) {
                    char mn[40];
                    std::snprintf(mn, sizeof(mn), "##junc_pole_menu%d", hid);
                    ImGui::SetNextWindowPos(ImVec2(s.x - 130.f, s.y + 14.f));
                    ImGui::Begin(mn, nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
                    const bool ped = pe.kind == 2;
                    const bool arrow = pe.over_light >= 0; // (a turn arrow: only the beams)
                    auto step = [&](int d) {
                        auto& po = junc.prm.pole_opts;
                        if (po.size() < r.signals.poles.size()) po.resize(r.signals.poles.size());
                        int st = style;
                        for (int k = 0; k < 4; ++k) {
                            st = (st + d + 4) % 4;
                            if (arrow ? (st == 1 || st == 2) : (!ped || st == 0 || st == 3)) break;
                        }
                        po[i].style = st;
                        respawn = true;
                    };
                    if (ImGui::ArrowButton("##l", ImGuiDir_Left)) step(-1);
                    ImGui::SameLine();
                    ImGui::Text("%s", i18n::tr_lit(kStyle[style]));
                    ImGui::SameLine();
                    if (ImGui::ArrowButton("##r", ImGuiDir_Right)) step(1);
                    if (i < junc.prm.pole_opts.size() && junc.prm.pole_opts[i].moved) {
                        if (ImGui::SmallButton(i18n::tr_lit("Volver a su lugar"))) {
                            junc.prm.pole_opts[i].moved = false;
                            respawn = true;
                        }
                        ImGui::SameLine();
                    }
                    if (ImGui::SmallButton(i18n::tr_lit("Igual en todos"))) {
                        auto& po = junc.prm.pole_opts;
                        if (po.size() < r.signals.poles.size()) po.resize(r.signals.poles.size());
                        for (std::size_t k = 0; k < po.size(); ++k)
                            if ((r.signals.poles[k].kind != 2 || style == 0 || style == 3) &&
                                (r.signals.poles[k].over_light < 0 || style == 1 || style == 2))
                                po[k].style = style;
                        respawn = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("x")) junc.pole_menu = -1;
                    ImGui::End();
                }
            }
            if (respawn && junc.preview_obj != 0) {
                // only the poles again (the crossing's model stays)
                for (const auto pid : junc.preview_poles) junc_remove_obj(pid);
                junc.preview_poles = junc_spawn_poles(junc.last, junc.preview_obj, false);
            }
        }
        if (regen) junc_generate(false, true);
    };
    // "Carriles y vehiculos": per road, its .sli paths side by side (as wide as they are); click one to give its
    // junction links a width, an AI vehicle group (only it / blocked) and a speed limit
    // "Destino": one incoming lane, every road it may go to with that road's lanes out - checked where it is joined
    auto junc_draw_pick_window = [&]() {
        namespace i18n = omsi::ui::i18n;
        junc.pick_hov_arm = junc.pick_hov_sli = -1; // (set again below while the mouse is on a road / lane out)
        if (!junc.pick_win || !junc.have) return;
        const auto& r = junc.last;
        if (junc.pick_arm < 0 || static_cast<std::size_t>(junc.pick_arm) >= r.arms.size()) {
            junc.pick_win = false;
            return;
        }
        const auto& a = r.arms[static_cast<std::size_t>(junc.pick_arm)];
        ImGui::SetNextWindowSize(ImVec2(360.f, 0.f), ImGuiCond_Appearing);
        if (!ImGui::Begin(i18n::tr_lit("Destino del carril###junc_pick"), &junc.pick_win,
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        int vis = 0;
        for (std::size_t i = 0; i < a.in_sli.size(); ++i)
            if (a.in_sli[i] == junc.pick_sli) vis = r.right_hand ? static_cast<int>(a.in_sli.size() - i) : static_cast<int>(i + 1);
        ImGui::Text(i18n::tr_lit("Calle %d (%s), carril %d"), junc.pick_arm + 1, a.sli_name.c_str(), vis);
        ImGui::TextDisabled("%s", i18n::tr_lit("Marcá los carriles de salida a los que se une. \"Auto\" vuelve a la regla automática."));
        ImGui::TextDisabled("%s", i18n::tr_lit("Pasá el mouse por un carril: en el mapa, celeste = este carril, magenta = el de salida "
                                               "(línea llena = unión que ya está, punteada = la que se haría)."));
        auto& p = junc.prm;
        bool changed = false;
        for (std::size_t bi = 0; bi < r.arms.size() && !changed; ++bi) {
            if (static_cast<int>(bi) == junc.pick_arm) continue;
            const auto& b = r.arms[bi];
            std::vector<int> outs;
            for (const auto& l : b.lanes)
                if (l.typ == 0 && l.out) outs.push_back(l.sli);
            if (outs.empty()) continue;
            // the move to this road (from any lane of this one): straight / turn
            int move = -1;
            std::vector<int> cur;
            bool picked = false;
            for (const auto& lk : a.links) {
                if (lk.to_arm != static_cast<int>(bi)) continue;
                move = lk.move;
                if (lk.from_sli == junc.pick_sli) {
                    cur.push_back(lk.to_sli);
                    picked = picked || lk.picked;
                }
            }
            const auto pk = std::find_if(p.link_picks.begin(), p.link_picks.end(), [&](const editor::JunctionLinkPick& q) {
                return q.from_spline == a.spline_id && q.from_sli == junc.pick_sli && q.to_spline == b.spline_id;
            });
            picked = picked || pk != p.link_picks.end();
            if (move < 0 && pk == p.link_picks.end()) continue; // no lane of this road goes there
            ImGui::PushID(static_cast<int>(bi));
            ImGui::Separator();
            const char* mv = move == 0 ? i18n::tr_lit("recto") : move == 1 ? (r.right_hand ? i18n::tr_lit("derecha") : i18n::tr_lit("izquierda"))
                           : move == 2 ? (r.right_hand ? i18n::tr_lit("izquierda") : i18n::tr_lit("derecha")) : "";
            ImGui::Text(i18n::tr_lit("-> Calle %d (%s)  %s"), static_cast<int>(bi + 1), b.sli_name.c_str(), mv);
            if (ImGui::IsItemHovered()) {
                junc.pick_hov_arm = static_cast<int>(bi);
                junc.pick_hov_sli = -1;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!picked);
            if (ImGui::SmallButton(i18n::tr_lit("Auto")) && pk != p.link_picks.end()) {
                p.link_picks.erase(pk);
                changed = true;
            }
            ImGui::EndDisabled();
            for (std::size_t k = 0; k < outs.size() && !changed; ++k) {
                const int s = outs[k];
                bool on = std::find(cur.begin(), cur.end(), s) != cur.end();
                char lbl[64];
                std::snprintf(lbl, sizeof lbl, i18n::tr_lit("Carril %d (path %d)"), static_cast<int>(k + 1), s);
                if (k) ImGui::SameLine();
                const bool clicked = ImGui::Checkbox(lbl, &on);
                if (ImGui::IsItemHovered()) {
                    junc.pick_hov_arm = static_cast<int>(bi);
                    junc.pick_hov_sli = s;
                }
                if (clicked) {
                    std::vector<int> nw = cur;
                    if (on) nw.push_back(s);
                    else nw.erase(std::remove(nw.begin(), nw.end(), s), nw.end());
                    if (pk != p.link_picks.end()) pk->to_sli = nw;
                    else p.link_picks.push_back({a.spline_id, junc.pick_sli, b.spline_id, nw});
                    changed = true;
                }
            }
            ImGui::PopID();
        }
        ImGui::End();
        if (changed) junc_generate(false, true);
    };
    auto junc_draw_lanes_window = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (!junc.lanes_win || !junc.have) return;
        ImGui::SetNextWindowSize(ImVec2(760.f, 600.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(i18n::tr_lit("Carriles y vehiculos del cruce###junc_lanes"), &junc.lanes_win)) {
            ImGui::End();
            return;
        }
        const auto& r = junc.last;
        const auto& groups = junc_ai_groups();
        bool changed = false;
        ImGui::TextWrapped("%s", i18n::tr_lit("Cada calle con sus paths de izquierda a derecha como en su .sli. Clic en uno para elegir el "
                                              "ancho de sus uniones dentro del cruce y qué vehículos de la IA pueden usarlas."));
        ImGui::TextDisabled("%s", i18n::tr_lit("Azul: autos (flecha = sentido)   Verde: peatones   Marrón: rieles"));
        for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
            const auto& a = r.arms[ai];
            ImGui::PushID(static_cast<int>(ai));
            ImGui::Separator();
            ImGui::Text("%d. %s  (id %d)", static_cast<int>(ai + 1), a.sli_name.c_str(), a.spline_id);
            float lo = 1e9f, hi = -1e9f;
            for (const auto& l : a.lanes) {
                const auto* o = junc_lane_opt(a.spline_id, l.sli);
                const float w = o && o->width > 0.05f ? o->width : l.width;
                lo = (std::min)(lo, l.lateral - 0.5f * w);
                hi = (std::max)(hi, l.lateral + 0.5f * w);
            }
            if (a.lanes.empty() || hi <= lo) {
                ImGui::PopID();
                continue;
            }
            // laid out left to right as in the .sli, each path at least wide enough for its label and the empty
            // stretches between them (a median, a verge) cut short: a 50 m avenue of nine lanes used to shrink to
            // slivers whose labels ran into the sidewalk's; wider than the window it scrolls sideways
            std::vector<const editor::JunctionLaneInfo*> order;
            for (const auto& l : a.lanes) order.push_back(&l);
            std::sort(order.begin(), order.end(), [](const auto* x, const auto* y) { return x->lateral < y->lateral; });
            const float avail = (std::max)(200.f, ImGui::GetContentRegionAvail().x - 8.f);
            const float scale = (std::clamp)(avail / (hi - lo), 12.f, 42.f);
            constexpr float kMinLane = 52.f, kMaxGap = 10.f;
            std::vector<float> px0(order.size()), px1(order.size());
            float x = 0.f, prev_r = 0.f;
            for (std::size_t i = 0; i < order.size(); ++i) {
                const auto* l = order[i];
                const auto* o = junc_lane_opt(a.spline_id, l->sli);
                const float w = o && o->width > 0.05f ? o->width : l->width;
                const float left = l->lateral - 0.5f * w;
                if (i) x += (std::clamp)((left - prev_r) * scale, 0.f, kMaxGap);
                px0[i] = x;
                x += (std::max)(kMinLane, w * scale);
                px1[i] = x;
                prev_r = (std::max)(prev_r, l->lateral + 0.5f * w);
                if (!i) prev_r = l->lateral + 0.5f * w;
            }
            const float total = x;
            const float hgt = 62.f;
            ImGui::BeginChild("##lanes_strip", ImVec2(0.f, hgt + (total > avail ? 20.f : 6.f)), ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar);
            const ImVec2 o0 = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(o0, ImVec2(o0.x + total, o0.y + hgt), IM_COL32(40, 40, 44, 255));
            for (std::size_t i = 0; i < order.size(); ++i) {
                const auto& l = *order[i];
                const auto* o = junc_lane_opt(a.spline_id, l.sli);
                const float w = o && o->width > 0.05f ? o->width : l.width;
                const float x0 = o0.x + px0[i], x1 = o0.x + px1[i];
                const bool sel = junc.lanes_sel_spline == a.spline_id && junc.lanes_sel_sli == l.sli;
                ImU32 col = l.typ == 1 ? IM_COL32(70, 150, 90, 255) : l.typ >= 2 ? IM_COL32(140, 100, 60, 255) : IM_COL32(60, 100, 170, 255);
                if (o && o->group >= 0 && o->mode != 0) col = o->mode == 1 ? IM_COL32(150, 90, 190, 255) : IM_COL32(170, 60, 60, 255);
                if (l.typ != 1 && !l.in && !l.out) col = IM_COL32(80, 80, 86, 255); // (no links: left out)
                dl->AddRectFilled(ImVec2(x0 + 1.f, o0.y + 2.f), ImVec2(x1 - 1.f, o0.y + hgt - 2.f), col, 3.f);
                if (sel) dl->AddRect(ImVec2(x0, o0.y), ImVec2(x1, o0.y + hgt), IM_COL32(255, 230, 80, 255), 3.f, 0, 3.f);
                // which way it runs at the junction, as the AI drives it (.sli direction 0 / 1 / 2, mirror)
                const char* dir = l.typ == 1 ? "" : (l.in && l.out) ? i18n::tr_lit("ambos") : l.in ? i18n::tr_lit("entra") : l.out ? i18n::tr_lit("sale") : "-";
                char lab[64];
                std::snprintf(lab, sizeof(lab), "#%d %s\n%.1fm", l.sli, dir, w);
                dl->PushClipRect(ImVec2(x0 + 1.f, o0.y), ImVec2(x1 - 1.f, o0.y + hgt), true);
                dl->AddText(ImVec2(x0 + 4.f, o0.y + 28.f), IM_COL32(255, 255, 255, 230), lab);
                if (l.typ != 1) {
                    const float cx = 0.5f * (x0 + x1), cy = o0.y + 14.f;
                    const ImU32 ac = IM_COL32(255, 255, 255, 220);
                    // (towards the junction = down, as the junction lies below the strip)
                    if (l.in) dl->AddTriangleFilled(ImVec2(cx - 6.f, cy - 6.f), ImVec2(cx + 6.f, cy - 6.f), ImVec2(cx, cy + 4.f), ac);
                    if (l.out) dl->AddTriangleFilled(ImVec2(cx - 6.f, cy + 6.f), ImVec2(cx + 6.f, cy + 6.f), ImVec2(cx, cy - 4.f), ac);
                }
                dl->PopClipRect();
                ImGui::SetCursorScreenPos(ImVec2(x0, o0.y));
                ImGui::PushID(l.sli);
                if (ImGui::InvisibleButton("ln", ImVec2((std::max)(4.f, x1 - x0), hgt))) {
                    junc.lanes_sel_spline = a.spline_id;
                    junc.lanes_sel_sli = l.sli;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip(i18n::tr_lit("Path %d: %s, lateral %.2f m, ancho %.2f m"), l.sli,
                                      l.typ == 1 ? i18n::tr_lit("peatones") : l.typ >= 2 ? i18n::tr_lit("rieles") : i18n::tr_lit("autos"),
                                      l.lateral, w);
                ImGui::PopID();
            }
            ImGui::SetCursorScreenPos(ImVec2(o0.x, o0.y + hgt));
            ImGui::Dummy(ImVec2(total, 1.f));
            ImGui::EndChild();
            ImGui::TextDisabled("%s", i18n::tr_lit("Sentido como lo maneja la IA: 0 a lo largo de la spline, 1 en contra, 2 ambos (mirror lo invierte)."));
            ImGui::PopID();
        }
        // the lane picked
        ImGui::Separator();
        const editor::JunctionArmInfo* sa = nullptr;
        const editor::JunctionLaneInfo* sl = nullptr;
        for (const auto& a : r.arms)
            if (a.spline_id == junc.lanes_sel_spline)
                for (const auto& l : a.lanes)
                    if (l.sli == junc.lanes_sel_sli) {
                        sa = &a;
                        sl = &l;
                    }
        if (!sa || !sl) {
            ImGui::TextDisabled("%s", i18n::tr_lit("Elegí un path de arriba."));
        } else {
            ImGui::Text(i18n::tr_lit("Calle %s, path %d"), sa->sli_name.c_str(), sl->sli);
            editor::JunctionLaneOpt cur{};
            cur.spline_id = sa->spline_id;
            cur.sli_path = sl->sli;
            if (const auto* o = junc_lane_opt(sa->spline_id, sl->sli)) cur = *o;
            bool edit = false, commit = false;
            ImGui::SetNextItemWidth(200.f);
            edit |= ImGui::SliderFloat(i18n::tr_lit("Ancho (0 = del .sli)"), &cur.width, 0.f, 8.f, cur.width > 0.05f ? "%.2f m" : "auto");
            commit |= ImGui::IsItemDeactivatedAfterEdit();
            {
                // which way the lane runs at the junction: a one-way road placed the other way round, or lanes
                // only to come back by, are fixed here without touching the road
                const char* fl[5] = {i18n::tr_lit("Como el .sli"), i18n::tr_lit("Solo entra al cruce"), i18n::tr_lit("Solo sale del cruce"),
                                     i18n::tr_lit("Ambos sentidos"), i18n::tr_lit("Sin uniones")};
                ImGui::SetNextItemWidth(200.f);
                if (ImGui::Combo(i18n::tr_lit("Sentido en el cruce"), &cur.flow, fl, 5)) edit = commit = true;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Como el .sli: según el sentido del path y si la calle está espejada (mirror). "
                                                         "Usalo para calles de un sentido puestas al revés o carriles que solo vuelven."));
            }
            if (sl->typ != 1) {
                std::vector<const char*> gn;
                gn.push_back(i18n::tr_lit("(ninguno)"));
                for (const auto& g : groups) gn.push_back(g.c_str());
                int gi = cur.group + 1;
                ImGui::SetNextItemWidth(200.f);
                if (ImGui::Combo(i18n::tr_lit("Tipo de vehículo (ailists)"), &gi, gn.data(), static_cast<int>(gn.size()))) {
                    cur.group = gi - 1;
                    if (cur.group >= 0 && cur.mode == 0) cur.mode = 1;
                    edit = commit = true;
                }
                if (groups.empty()) ImGui::TextDisabled("%s", i18n::tr_lit("El mapa no tiene ailists.cfg con [aigroup_2]."));
                ImGui::BeginDisabled(cur.group < 0);
                edit |= commit |= ImGui::RadioButton(i18n::tr_lit("Auto (reglas de la calle)"), &cur.mode, 0);
                ImGui::SameLine();
                edit |= commit |= ImGui::RadioButton(i18n::tr_lit("Solo este tipo"), &cur.mode, 1);
                ImGui::SameLine();
                edit |= commit |= ImGui::RadioButton(i18n::tr_lit("Bloquear este tipo"), &cur.mode, 2);
                ImGui::EndDisabled();
                ImGui::SetNextItemWidth(200.f);
                edit |= ImGui::SliderFloat(i18n::tr_lit("Velocidad máx."), &cur.speed_kmh, 0.f, 130.f, cur.speed_kmh > 0.5f ? "%.0f km/h" : "sin regla");
                commit |= ImGui::IsItemDeactivatedAfterEdit();
                if (ImGui::Checkbox(i18n::tr_lit("Ciclovía (franja verde)"), &cur.bike)) edit = commit = true;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Carril de bicis: sus uniones por el cruce llevan una franja verde con bordes blancos discontinuos."));
                ImGui::SameLine();
                if (ImGui::Checkbox(i18n::tr_lit("Metrobús / solo colectivos"), &cur.bus)) edit = commit = true;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Carril exclusivo de colectivos: sigue derecho al metrobús de enfrente, ningún auto entra ni sale de él. "
                                                         "Se detecta solo si la calle tiene la regla trafficdensity 0 para los autos."));
                // what the road itself says for this lane (copied in Auto)
                for (const auto& s : edit_splines) {
                    if (s.id != sa->spline_id) continue;
                    for (const auto& ru : s.path_rules) {
                        if (ru.path_index != sl->sli || ru.kill) continue;
                        std::string g;
                        if (rule_ieq(ru.keyword, "trafficdensity"))
                            g = ru.extra >= 0 && static_cast<std::size_t>(ru.extra) < groups.size() ? groups[static_cast<std::size_t>(ru.extra)]
                                                                                                    : std::to_string(ru.extra);
                        ImGui::TextDisabled(i18n::tr_lit("Regla de la calle: %s %.2f %s"), ru.keyword.c_str(), ru.value, g.c_str());
                    }
                    break;
                }
            }
            if (edit) {
                auto* o = junc_lane_opt(sa->spline_id, sl->sli);
                if (!o) {
                    junc.prm.lane_opts.push_back(cur);
                    o = &junc.prm.lane_opts.back();
                }
                *o = cur;
            }
            if (ImGui::SmallButton(i18n::tr_lit("Igual en todos los paths de esta calle"))) {
                for (const auto& l : sa->lanes) {
                    if (l.typ != sl->typ) continue;
                    auto* o = junc_lane_opt(sa->spline_id, l.sli);
                    if (!o) {
                        junc.prm.lane_opts.push_back(cur);
                        o = &junc.prm.lane_opts.back();
                    }
                    *o = cur;
                    o->sli_path = l.sli;
                }
                commit = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(i18n::tr_lit("Restablecer"))) {
                auto& v = junc.prm.lane_opts;
                v.erase(std::remove_if(v.begin(), v.end(),
                                       [&](const editor::JunctionLaneOpt& x) { return x.spline_id == sa->spline_id && x.sli_path == sl->sli; }),
                        v.end());
                commit = true;
            }
            changed |= commit;
        }
        ImGui::End();
        if (changed) junc_generate(false, true);
    };
    // traffic lights: stages, their green shares (the others make room), yellow / all red, pedestrians
    auto junc_draw_signals = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& sp = junc.prm.signals;
        auto& r = junc.last;
        bool regen = false, replan = false;
        if (ImGui::Checkbox(i18n::tr_lit("Semáforos automáticos"), &sp.enabled)) regen = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Un grupo de semáforos en el .sco del cruce, los paths de entrada paran en rojo y "
                                                 "los postes van al mapa como hijos del cruce (se ven funcionar)."));
        if (!sp.enabled) return;
        if (junc.prm.kind != 0) {
            ImGui::TextDisabled("%s", i18n::tr_lit("(solo en cruces, no en rotondas)"));
            return;
        }
        regen |= ImGui::Checkbox(i18n::tr_lit("Postes (Grundorf / Berlín)"), &sp.poles);
        ImGui::SameLine();
        regen |= ImGui::Checkbox(i18n::tr_lit("Peatones"), &sp.ped);
        regen |= ImGui::Checkbox(i18n::tr_lit("Calles opuestas juntas"), &sp.pair_opposite);
        ImGui::SameLine();
        regen |= ImGui::Checkbox(i18n::tr_lit("Flecha de giro"), &sp.turn_arrows);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Una etapa protegida para girar cruzando (a la izquierda en tránsito por la derecha) "
                                                 "en calles con 2 o más carriles de entrada."));
        ImGui::SetNextItemWidth(180.f);
        ImGui::SliderFloat(i18n::tr_lit("Ciclo máximo"), &sp.cycle_max, 30.f, 200.f, "%.0f s");
        replan |= ImGui::IsItemDeactivatedAfterEdit();
        const std::size_t ns = r.signals.stages.size();
        if (ns >= 2) {
            if (sp.shares.size() != ns) {
                sp.shares.assign(ns, 0.f);
                for (std::size_t i = 0; i < ns; ++i) sp.shares[i] = r.signals.stages[i].share;
            }
            ImGui::TextDisabled(i18n::tr_lit("Ciclo %.0f s%s"), r.signals.cycle,
                                r.signals.cycle_grew ? i18n::tr_lit(" (más que el máximo: no entran los mínimos)") : "");
            for (std::size_t i = 0; i < ns; ++i) {
                const auto& s = r.signals.stages[i];
                ImGui::PushID(static_cast<int>(i));
                float pct = sp.shares[i] * 100.f;
                ImGui::SetNextItemWidth(150.f);
                if (ImGui::SliderFloat("##sh", &pct, 2.f, 96.f, "%.0f %%")) {
                    // the others make room, keeping their proportions
                    const float v = pct / 100.f;
                    float rest_old = 0.f;
                    for (std::size_t j = 0; j < ns; ++j)
                        if (j != i) rest_old += sp.shares[j];
                    for (std::size_t j = 0; j < ns; ++j)
                        if (j != i)
                            sp.shares[j] = rest_old > 1e-4f ? sp.shares[j] * (1.f - v) / rest_old : (1.f - v) / static_cast<float>(ns - 1);
                    sp.shares[i] = v;
                    editor::plan_junction_signals(r, sp); // the seconds shown follow the drag
                }
                replan |= ImGui::IsItemDeactivatedAfterEdit();
                ImGui::SameLine();
                ImGui::Text("%5.1f s", r.signals.stages[i].green);
                ImGui::SameLine();
                ImGui::TextColored(s.turn_arm >= 0 ? ImVec4(0.6f, 0.8f, 1.f, 1.f) : ImVec4(0.9f, 0.9f, 0.9f, 1.f), "%s", s.name.c_str());
                if (s.turn_arm >= 0) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("x")) {
                        sp.no_arrow.push_back(r.arms[static_cast<std::size_t>(s.turn_arm)].spline_id);
                        sp.shares.clear();
                        regen = true;
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Sin flecha de giro en esta calle"));
                }
                ImGui::PopID();
            }
            if (!sp.no_arrow.empty() && ImGui::SmallButton(i18n::tr_lit("Volver a poner las flechas"))) {
                sp.no_arrow.clear();
                sp.shares.clear();
                regen = true;
            }
            for (const auto& l : r.signals.lights)
                if (l.kind == 2)
                    ImGui::TextDisabled(i18n::tr_lit("Peatones calle %d: %.1f s de verde (cruzan %.1f m)"), l.arm + 1, l.green, l.width);
        }
        if (ImGui::TreeNodeEx(i18n::tr_lit("Amarillo, todo rojo y mínimos"), 0)) {
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Amarillo (verde -> rojo)"), &sp.yellow, 0.f, 5.f, "%.1f s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Rojo-amarillo (rojo -> verde)"), &sp.red_yellow, 0.f, 3.f, "%.1f s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            if (ImGui::SmallButton(i18n::tr_lit("Sin amarillo"))) {
                sp.yellow = sp.red_yellow = 0.f;
                replan = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(i18n::tr_lit("2 s / 1 s"))) {
                sp.yellow = 2.f;
                sp.red_yellow = 1.f;
                replan = true;
            }
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Todo rojo"), &sp.all_red, 0.f, 6.f, "%.1f s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Verde mínimo por calle"), &sp.min_green, 5.f, 60.f, "%.0f s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Verde mínimo de giro"), &sp.min_turn, 4.f, 40.f, "%.0f s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat(i18n::tr_lit("Paso peatonal"), &sp.ped_speed, 0.6f, 2.f, "%.1f m/s");
            replan |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::TreePop();
        }
        if (regen) {
            junc_generate(false, true);
        } else if (replan && junc.have) {
            // timing only: the same junction written again with the new group (no rebuild)
            if (junc_job) junc_job_again = true; // (an update running has the old timing: made again after it)
            editor::plan_junction_signals(r, sp);
            if (junc_put_preview(r) && junc_hist_pos >= 0 && static_cast<std::size_t>(junc_hist_pos) < junc_hist.size()) {
                junc_hist[static_cast<std::size_t>(junc_hist_pos)].prm = junc.prm;
                junc_hist[static_cast<std::size_t>(junc_hist_pos)].last = r;
            }
        }
    };
    // Test hook (OMSI_TEST_JUNCTION=1, with --map): four roads round a gap next to the camera, a crossing with traffic
    // lights and a lane only for AI group 0; checks the preview, its poles (children of the crossing, lights
    // running), the rules; results in the log ("junction_test"), then the editor closes. Nothing is saved.
    auto junc_test_tick = [&]() {
        junc_job_poll(); // (every frame: a background update that is done goes on the map)
        static const bool on = [] {
            const char* e = std::getenv("OMSI_TEST_JUNCTION");
            return e && *e && *e != '0';
        }();
        if (!on) return;
        static int frame = 0, phase = 0;
        static std::vector<std::int32_t> ids;
        static std::set<int> seen;
        static double t0 = 0.0;
        ++frame;
        auto fail = [&](const std::string& why) {
            log::warn("junction_test FAIL " + why);
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            phase = 99;
        };
        if (phase == 0) {
            if (frame < 400 || edit_splines.size() < 10) return;
            auto sli = cfg.omsi_root / "Splines" / "Marcel" / "str_2spur_11m_SeeburgerStr1.sli";
            if (!std::filesystem::exists(sli)) sli = cfg.omsi_root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
            if (!std::filesystem::exists(sli)) return fail("no road sli");
            const float cx = camera.target_x + 200.f, cy = camera.target_y + 200.f, cz = camera.ground_z;
            std::vector<std::int32_t> nid;
            alloc_spline_ids(4, nid);
            struct R {
                float x, y, h;
                bool mirror;
            };
            const R rs[4] = {{16.f, 0.f, 90.f, false}, {0.f, 16.f, 0.f, false}, {-56.f, 0.f, 90.f, false}, {0.f, -16.f, 180.f, true}};
            for (int i = 0; i < 4; ++i) {
                map::SplineInst s{};
                s.sli_path = sli;
                s.id = nid[static_cast<std::size_t>(i)];
                s.length = 40.f;
                s.heading_deg = rs[i].h;
                s.mirror = rs[i].mirror;
                s.position = {cx + rs[i].x, cy + rs[i].y, cz, 0.f};
                edit_splines.push_back(s);
                upsert_transient_spline(edit_splines.back());
                ids.push_back(s.id);
            }
            junc_set_active(true);
            junc.added_ids = ids;
            junc.prm.crossings = true;
            junc.prm.signals.enabled = true;
            junc.prm.signals.cycle_max = 24.f;
            junc.prm.signals.min_green = 5.f;
            junc.show_width = true;
            junc.lanes_win = true;
            junc_generate(false);
            if (!junc.have || junc.preview_obj == 0) return fail("no preview: " + junc.msg);
            // an incoming car lane of the first road: only AI group 0, 40 km/h, 4 m wide
            for (const auto& a : junc.last.arms)
                if (a.spline_id == ids[0])
                    for (const auto& l : a.lanes)
                        if (l.typ == 0 && junc.prm.lane_opts.empty()) junc.prm.lane_opts.push_back({ids[0], l.sli, 4.f, 0, 1, 40.f});
            if (junc.prm.lane_opts.empty()) return fail("no car lane on the first road");
            junc.lanes_sel_spline = ids[0];
            junc.lanes_sel_sli = junc.prm.lane_opts[0].sli_path;
            junc_generate(false, true);
            junc_job_finish(); // (an update is made in the background)
            if (!junc.have || junc.preview_obj == 0) return fail("no preview after the lane option: " + junc.msg);
            const auto& r = junc.last;
            if (r.signals.lights.empty() || r.signals.poles.empty()) return fail("no lights / poles");
            // (a head for each pole, a mast for each pole not hanging its head on another's, a head at a beam's tip)
            int own_masts = 0, beams = 0;
            for (std::size_t k = 0; k < r.signals.poles.size(); ++k) {
                int st = 0;
                const auto pe = junc_pole_eff(r, k, st);
                if (pe.host < 0 && st != 3) ++own_masts;
                if (pe.host < 0 && (st == 1 || st == 2)) ++beams;
            }
            if (junc.preview_poles.size() != r.signals.poles.size() + static_cast<std::size_t>(own_masts + beams))
                return fail("poles spawned " + std::to_string(junc.preview_poles.size()) + " of " + std::to_string(r.signals.poles.size()));
            const map::MapObjectInst* jo = nullptr;
            for (const auto& o : edit_objects)
                if (o.id == junc.preview_obj) jo = &o;
            if (!jo) return fail("preview object missing");
            int td = 0, sl = 0;
            for (const auto& ru : jo->path_rules) {
                td += rule_ieq(ru.keyword, "trafficdensity") ? 1 : 0;
                sl += rule_ieq(ru.keyword, "speedlimit") ? 1 : 0;
            }
            int kids = 0;
            for (const auto& o : edit_objects)
                if (o.varparent_id == junc.preview_obj && !o.strings.empty()) ++kids;
            log::info("junction_test built: paths " + std::to_string(r.paths.size()) + " lights " + std::to_string(r.signals.lights.size()) +
                      " poles " + std::to_string(junc.preview_poles.size()) + " children " + std::to_string(kids) + " rules td " +
                      std::to_string(td) + " speed " + std::to_string(sl) + " groups " + std::to_string(junc_ai_groups().size()) +
                      " cycle " + std::to_string(r.signals.cycle));
            if (kids != static_cast<int>(r.signals.poles.size()) + beams) return fail("poles not children of the crossing");
            int masts = 0;
            for (const auto id : junc.preview_poles)
                for (const auto& o : edit_objects)
                    if (o.id == id && o.sco_path.filename().string().find("Mast") != std::string::npos) ++masts;
            log::info("junction_test masts " + std::to_string(masts));
            if (masts + beams != own_masts) return fail("a light head without its mast");
            if (td == 0 || sl == 0) return fail("no AI rules on the lane links");
            t0 = glfwGetTime();
            phase = 1;
            return;
        }
        if (phase == 1) {
            const int ph = scenery_scripts.traffic_light_phase(junc.preview_obj, 0);
            if (ph < 0 && glfwGetTime() - t0 > 5.0) return fail("no traffic light controller for the crossing");
            if (ph >= 0) seen.insert(ph);
            if (glfwGetTime() - t0 < junc.last.signals.cycle + 4.0) return;
            std::string s;
            for (const int v : seen) s += std::to_string(v) + " ";
            log::info("junction_test light 0 phases seen: " + s);
            if (!seen.count(0) || !seen.count(6)) return fail("light 0 never changed (" + s + ")");
            // the same with the timing changed only (rewritten group), then off
            junc.prm.signals.shares = {0.7f, 0.3f};
            editor::plan_junction_signals(junc.last, junc.prm.signals);
            if (!junc_put_preview(junc.last)) return fail("replan preview");
            junc.prm.dome = false;
            junc.prm.kind = 1;
            junc.prm.dome = true;
            junc_generate(false, true);
            junc_job_finish(); // (an update is made in the background)
            if (!junc.have || junc.last.ring_radius_used <= 0.f) return fail("mini roundabout: " + junc.msg);
            log::info("junction_test mini roundabout: island " + std::to_string(junc.last.island_radius_used) +
                      " poles " + std::to_string(junc.preview_poles.size()));
            if (!junc.preview_poles.empty()) return fail("a roundabout got traffic light poles");
            phase = 2;
            t0 = glfwGetTime();
            return;
        }
        if (phase == 2) {
            if (glfwGetTime() - t0 < 3.0) return;
            junc_set_active(false);
            // (the test roads go too: nothing of the test stays in the map)
            edit_splines.erase(std::remove_if(edit_splines.begin(), edit_splines.end(),
                                              [&](const map::SplineInst& s) {
                                                  return std::find(ids.begin(), ids.end(), s.id) != ids.end();
                                              }),
                               edit_splines.end());
            for (const auto& o : edit_objects)
                if (o.sco_path.string().find("_junction_preview") != std::string::npos) return fail("preview left on the map");
            log::info("junction_test PASS");
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            phase = 99;
        }
    };
    auto junc_draw_tab = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& p = junc.prm;
        const auto picked = junc_picked_ids();
        ImGui::SeparatorText(i18n::tr_lit("1 · Calles"));
        ImGui::TextWrapped("%s", i18n::tr_lit("Elegí con Ctrl+clic (herramienta Spline) 2 o más calles con paths que terminen alrededor de un hueco "
                                              "(2, 3, 4, 5, 6...). El cruce cierra el hueco."));
        ImGui::Spacing();
        const bool enough = picked.size() >= 2;
        ImGui::TextColored(enough ? ImVec4(0.45f, 0.85f, 0.5f, 1.f) : ImVec4(0.95f, 0.7f, 0.3f, 1.f),
                           i18n::tr_lit("Calles seleccionadas con paths: %d"), static_cast<int>(picked.size()));
        // one by one too: select a road (3D or the Spline tool's instance list) and add it
        {
            const bool can_add = selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size();
            ImGui::BeginDisabled(!can_add);
            if (ImGui::SmallButton(i18n::tr_lit("+ Agregar la seleccionada")) && can_add) {
                const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                if (std::find(junc.added_ids.begin(), junc.added_ids.end(), s.id) == junc.added_ids.end())
                    junc.added_ids.push_back(s.id);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(junc.added_ids.empty());
            if (ImGui::SmallButton(i18n::tr_lit("Vaciar lista"))) junc.added_ids.clear();
            ImGui::EndDisabled();
            // every road reaching a traffic light / a crossing object picked on the map (maps whose crossings are
            // invisible lane splines and drawn roads without paths): their splines taken; the ones only passing by named
            const bool can_obj = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size();
            ImGui::BeginDisabled(!can_obj);
            if (ImGui::SmallButton(i18n::tr_lit("+ Calles alrededor del objeto seleccionado")) && can_obj) {
                const auto& so = edit_objects[static_cast<std::size_t>(selected_object)];
                auto is_light = [](const map::MapObjectInst& o) {
                    const auto* sc = sco::load_sco(o.sco_path);
                    return sc && (sc->special == sco::ScoSpecial::TrafficLight || sc->traffic_lights_group.has_value());
                };
                // (a traffic light: the junction's middle is the middle of the lights standing round it)
                float cx = so.position.x, cy = so.position.y;
                if (is_light(so)) {
                    float sx = 0.f, sy = 0.f;
                    int nl = 0;
                    for (const auto& o : edit_objects) {
                        if (std::hypot(o.position.x - so.position.x, o.position.y - so.position.y) > 30.f || !is_light(o)) continue;
                        sx += o.position.x;
                        sy += o.position.y;
                        ++nl;
                    }
                    if (nl > 0) {
                        cx = sx / static_cast<float>(nl);
                        cy = sy / static_cast<float>(nl);
                    }
                }
                int added = 0, through = 0;
                std::vector<const map::SplineInst*> found;
                for (const auto& s : edit_splines) {
                    if (s.length < 0.5f) continue;
                    const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                    const float d0 = std::hypot(e0.x - cx, e0.y - cy), d1 = std::hypot(e1.x - cx, e1.y - cy);
                    const float dn = (std::min)(d0, d1), df = (std::max)(d0, d1);
                    if (dn > 35.f && std::hypot(0.5f * (e0.x + e1.x) - cx, 0.5f * (e0.y + e1.y) - cy) > s.length) continue;
                    const auto def = spline::load_sli_shared(s.sli_path);
                    if (!def) continue;
                    const bool cars = std::any_of(def->paths.begin(), def->paths.end(), [](const spline::SliPath& pa) { return pa.typ == 0; });
                    const bool drawn = !def->profiles.empty() && !def->only_editor;
                    if (!cars && !drawn) continue;
                    if (dn > 35.f) {
                        // (passing by: its nearest point in the junction)
                        float best = 1e9f;
                        for (float a = 0.f; a <= s.length; a += 1.f) {
                            const auto q = spline::evaluate_spline(s, a);
                            best = (std::min)(best, std::hypot(q.x - cx, q.y - cy));
                        }
                        if (best < 12.f && cars) ++through;
                        continue;
                    }
                    if (df < dn + 8.f) continue; // (a piece inside the junction: one of its turns)
                    if (dn < 5.f && !drawn) continue;  // (a lane spline starting in the middle: one of its own lanes)
                    found.push_back(&s);
                }
                // (a road made of short splines end to end: only the piece at the junction)
                auto near_far = [&](const map::SplineInst& s, bool far_end) {
                    const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                    const bool st = std::hypot(e0.x - cx, e0.y - cy) <= std::hypot(e1.x - cx, e1.y - cy);
                    const auto& e = (st != far_end) ? e0 : e1;
                    return std::array<float, 2>{e.x, e.y};
                };
                for (const auto* s : found) {
                    const auto n0 = near_far(*s, false);
                    bool outer = false;
                    for (const auto* q : found)
                        if (q != s) {
                            const auto f1 = near_far(*q, true);
                            outer |= std::hypot(n0[0] - f1[0], n0[1] - f1[1]) < 1.f;
                        }
                    if (outer) continue;
                    if (std::find(junc.added_ids.begin(), junc.added_ids.end(), s->id) == junc.added_ids.end()) {
                        junc.added_ids.push_back(s->id);
                        ++added;
                    }
                }
                char buf[256];
                std::snprintf(buf, sizeof buf, i18n::tr_lit("Se tomaron %d calles alrededor del objeto."), added);
                junc.msg = buf;
                if (through > 0) {
                    std::snprintf(buf, sizeof buf, i18n::tr_lit(" %d calles pasan de largo por el cruce: cortalas ahí para sumarlas."), through);
                    junc.msg += buf;
                }
                junc.msg_err = added < 2;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", i18n::tr_lit("Seleccioná un semáforo (o el objeto de un cruce) en el mapa: se toman todas las calles que "
                                                     "terminan a su alrededor, también las invisibles u onlyeditor con paths y las dibujadas sin paths."));
            if (!picked.empty()) {
                std::string ids_txt;
                for (const auto id : picked) ids_txt += (ids_txt.empty() ? "" : ", ") + std::to_string(id);
                ImGui::TextDisabled("%s", ids_txt.c_str());
            }
            if (ImGui::Checkbox(i18n::tr_lit("Sumar carriles sueltos (splines onlyeditor / invisibles) que van sobre esas calles"), &junc.auto_lanes) &&
                junc.have)
                junc_generate(false, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Una calle hecha de varias splines (una por carril, invisibles u onlyeditor, o una calle "
                                                     "dibujada sin paths con los carriles encima) se toma como una sola calle del cruce. "
                                                     "Alcanza con elegir una de ellas."));
            if (junc.have && junc.auto_lanes_added > 0)
                ImGui::TextDisabled(i18n::tr_lit("Se sumaron %d splines de carriles."), junc.auto_lanes_added);
        }
        // the main road: the two roads that keep their width through the crossing (numbers as on the map)
        junc.main_hov_arm = -1;
        if (junc.have && p.kind == 0 && junc.last.arms.size() >= 3) {
            const auto& ra = junc.last.arms;
            ImGui::TextUnformatted(i18n::tr_lit("Calle principal:"));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Marcá las dos calles de la avenida que sigue de largo (los números del mapa). "
                                                     "Mantiene su ancho de una boca a la otra: los cordones siguen sus bordes, las "
                                                     "esquinas de las calles laterales no se meten en ella y sus carriles van rectos "
                                                     "aunque la calle doble."));
            bool main_changed = false;
            for (std::size_t ai = 0; ai < ra.size(); ++ai) {
                const auto& a = ra[ai];
                bool on = std::find(p.main_roads.begin(), p.main_roads.end(), a.spline_id) != p.main_roads.end();
                char lbl[48];
                std::snprintf(lbl, sizeof lbl, "%d##junc_main%d", static_cast<int>(ai + 1), static_cast<int>(ai));
                ImGui::SameLine();
                if (ImGui::Checkbox(lbl, &on)) {
                    p.main_roads.erase(std::remove(p.main_roads.begin(), p.main_roads.end(), a.spline_id), p.main_roads.end());
                    if (on) {
                        p.main_roads.push_back(a.spline_id);
                        if (p.main_roads.size() > 2) p.main_roads.erase(p.main_roads.begin()); // (two: the oldest goes)
                    }
                    main_changed = true;
                }
                if (ImGui::IsItemHovered()) {
                    junc.main_hov_arm = static_cast<int>(ai);
                    ImGui::SetTooltip("%s", a.sli_name.c_str());
                }
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(p.main_roads.empty());
            if (ImGui::SmallButton(i18n::tr_lit("Ninguna##junc_main_none"))) {
                p.main_roads.clear();
                main_changed = true;
            }
            ImGui::EndDisabled();
            if (p.main_roads.size() == 1) ImGui::TextDisabled("%s", i18n::tr_lit("Marcá la otra calle de la avenida."));
            if (main_changed && (p.main_roads.size() != 1)) junc_generate(false, true);
        }
        // What this crossing has (the panel shows only the options that can do something here; before the first
        // Generate everything is shown - nothing is known yet)
        struct JuncHas {
            bool bus = true, bike = true, median = true, multi_in = true, two_way = true, across = true, multi_lane = true;
        } has;
        if (junc.have) {
            const auto& R = junc.last;
            has = JuncHas{false, false, false, false, false, false, false};
            has.bike = R.bike_links > 0;
            for (const auto& a : R.arms) {
                has.median |= a.median;
                has.multi_in |= a.lanes_in >= 2;
                has.two_way |= a.lanes_in > 0 && a.lanes_out > 0;
                has.multi_lane |= a.lanes_in >= 2 || a.lanes_out >= 2;
                for (const auto mv : a.moves) has.across |= (mv & editor::kMoveAcross) != 0;
                for (const auto& l : a.lanes) has.bus |= l.bus;
            }
            for (const auto& o : p.lane_opts) {
                has.bus |= o.bus;
                has.bike |= o.bike;
            }
            for (const auto& o : p.arm_opts) {
                has.bike |= o.kind == 1;
                has.bus |= o.kind == 2;
            }
            if (p.kind == 1) has.across = false;
        }
        // (each option with its tooltip: hover it for what it does)
        auto tip = [](const char* s) {
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s);
        };
        bool marks_changed = false;
        ImGui::SeparatorText(i18n::tr_lit("2 · Tipo"));
        ImGui::RadioButton(i18n::tr_lit("Cruce"), &p.kind, 0);
        ImGui::SameLine();
        ImGui::RadioButton(i18n::tr_lit("Rotonda"), &p.kind, 1);
        // presets: a plain crossing or a full European one (every detail on)
        if (ImGui::Button(i18n::tr_lit("Simple"))) {
            p.crossings = true;
            p.stop_lines = true;
            p.raised_crossings = false;
            p.refuges = true;
            p.turn_islands = true;
            p.slip_lanes = false;
            p.island_style = 0;
            p.lane_arrows = false;
            p.yellow_kerbs = false;
            p.median_ext = true;
            p.lane_lines = true;
            p.give_way_marks = true;
            p.island_frames = false;
            p.turn_guides = false;
            p.edge_lines = false;
            p.yellow_box = false;
            p.splitters = true;
            p.zebra_islands = false;
            marks_changed = true;
        }
        tip(i18n::tr_lit("Cebras, líneas de detención y placetas donde sobra lugar. Lo justo."));
        ImGui::SameLine();
        if (ImGui::Button(i18n::tr_lit("Añadir detalles"))) {
            // everything a well kept European crossing has: zebras over raised tables, stop lines, slip lanes with
            // their islands, refuges, arrows, lane and edge lines, give way, turn guides
            p.crossings = true;
            p.stop_lines = true;
            p.raised_crossings = p.kind == 0;
            p.refuges = true;
            p.turn_islands = true;
            p.slip_lanes = true;
            p.island_style = 1;
            p.lane_arrows = true;
            p.yellow_kerbs = true;
            p.median_ext = true;
            p.lane_lines = true;
            p.give_way_marks = true;
            p.island_frames = true;
            p.turn_guides = true;
            p.edge_lines = true;
            p.splitters = true;
            p.zebra_islands = p.kind == 0;
            p.bus_paint = true;
            marks_changed = true;
        }
        tip(i18n::tr_lit("Cruce europeo completo: cebras elevadas, desvíos con isleta, placetas, flechas, líneas de carril y de borde, "
                         "ceda el paso y guías de giro. Después podés sacar lo que no quieras."));

        ImGui::SeparatorText(i18n::tr_lit("3 · Peatones"));
        ImGui::Checkbox(i18n::tr_lit("Veredas y cordón"), &p.sidewalks);
        tip(i18n::tr_lit("Veredas en las esquinas, con cordón, siguiendo las de las calles."));
        ImGui::SameLine();
        ImGui::Checkbox(i18n::tr_lit("Conectar peatones"), &p.pedestrians);
        tip(i18n::tr_lit("Paths peatonales por cada esquina de vereda (de una calle a la siguiente)."));
        ImGui::Checkbox(i18n::tr_lit("Pasos peatonales (cebra)"), &p.crossings);
        tip(i18n::tr_lit("Una senda peatonal pintada en cada boca y paths para que los peatones crucen la calle ahí."));
        if (p.crossings && p.kind == 0) {
            ImGui::SameLine();
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cruces elevados"), &p.raised_crossings);
            tip(i18n::tr_lit("La senda peatonal sobre una meseta a la altura del cordón, con rampa a cada lado: el peatón cruza a nivel "
                             "de la vereda y los vehículos frenan. Desmarcalo si la calle se ve elevada."));
            if (p.refuges) { // (it moves the zebras over the islands: none without them)
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cruzar por las isletas"), &p.zebra_islands);
                tip(i18n::tr_lit("Donde las isletas de las esquinas quedan a los costados de una calle, su cebra se corre hacia adentro y pasa "
                                 "por ellas: la isleta se abre y el peatón espera en el hueco, protegido. Solo donde por ahí pasa únicamente "
                                 "el tránsito de esa calle. La posición de cada cebra también se elige a mano en \"Corregir el perfil de cada calle\"."));
            }
        }

        // 4 · Isletas: only what this crossing can have (a slip lane needs 2+ lanes in, the boulevard an avenue's
        // median, the islands' look an island to look like)
        ImGui::SeparatorText(i18n::tr_lit("4 · Isletas"));
        bool islands_on = false;
        if (p.kind == 0) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Placetas en el medio"), &p.refuges);
            tip(i18n::tr_lit("Donde ningún auto pasa (dejando su carril y medio metro a cada lado), pone una isla donde la gente espera al cruzar."));
            if (p.refuges) {
                ImGui::SameLine();
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Isletas de giro"), &p.turn_islands);
                tip(i18n::tr_lit("Las isletas llegan hasta las entradas: separan el carril que dobla del resto cuando las calles están lejos."));
            }
            if (has.multi_in) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Desvío separado"), &p.slip_lanes);
                tip(i18n::tr_lit("En calles con 2 o más carriles de entrada, el carril de la vereda solo dobla hacia ese lado y va aparte del resto, "
                                 "con una isleta que lo separa del cruce. Los que doblan no esperan detrás de los que siguen derecho."));
                if (has.median) ImGui::SameLine();
            }
            if (has.median) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Bulevar hasta el giro"), &p.median_ext);
                tip(i18n::tr_lit("El cantero central de una avenida sigue dentro del cruce mientras sus carriles van rectos (con punta amarilla)."));
            }
            islands_on = p.refuges || (has.multi_in && p.slip_lanes) || has.median;
        } else {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Isletas partidoras"), &p.splitters);
            tip(i18n::tr_lit("En cada boca de la rotonda, una isleta entre la entrada y la salida (la entrada se abre un poco para hacerle lugar)."));
            islands_on = true; // (the roundabout's island)
        }
        if (islands_on) {
            {
                const char* st[3] = {i18n::tr_lit("Auto (elevada o pintada)"), i18n::tr_lit("Elevada (vereda y cordón)"), i18n::tr_lit("Pintada (rayada)")};
                ImGui::SetNextItemWidth(200.f);
                marks_changed |= ImGui::Combo(i18n::tr_lit("Tipo de isleta"), &p.island_style, st, 3);
                tip(i18n::tr_lit("Auto: elevada donde hay lugar para pararse, si no una zona pintada rayada donde no debe circular nadie."));
            }
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cordón amarillo en isletas"), &p.yellow_kerbs);
            tip(i18n::tr_lit("El cordón de las isletas y de las puntas de los bulevares pintado de amarillo (prohibido detenerse)."));
            ImGui::SameLine();
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Borde pintado"), &p.island_frames);
            tip(i18n::tr_lit("Una línea blanca pintada alrededor de cada isleta elevada."));
        }

        // Trees, grass and lamps: their own section (they are no islands)
        ImGui::SeparatorText(i18n::tr_lit("Árboles y faroles"));
        if (has.median || p.kind == 1) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Césped"), &p.grass);
            tip(i18n::tr_lit("Césped sobre los bulevares y la isleta central de las rotondas."));
            ImGui::SameLine();
        }
        marks_changed |= ImGui::Checkbox(i18n::tr_lit("Árboles"), &p.trees);
        tip(i18n::tr_lit("Árboles en el centro de la rotonda, sobre los bulevares, en las isletas grandes y en las veredas anchas "
                         "(objetos de OMSI: Trees_MC)."));
        ImGui::SameLine();
        marks_changed |= ImGui::Checkbox(i18n::tr_lit("Faroles"), &p.lamps);
        tip(i18n::tr_lit("Un poste de luz en cada esquina (y cada 25 m alrededor de una rotonda), sobre la vereda junto al cordón."));
        if (p.lamps) {
            bool lamp_changed = false;
            const char* ls[4] = {i18n::tr_lit("Poste de luz"), i18n::tr_lit("Poste alto (avenida)"), i18n::tr_lit("Farol a gas"),
                                 i18n::tr_lit("Objeto elegido")};
            ImGui::SetNextItemWidth(170.f);
            lamp_changed |= ImGui::Combo(i18n::tr_lit("Tipo de farol"), &junc.lamp_style, ls, 4);
            tip(i18n::tr_lit("Poste de luz: Streetobjects_MC (strlt_gwg_70s_1). Poste alto: strlt_str_ufo_big12. Farol a gas: "
                             "Streetobjects_RUE. Objeto elegido: el .sco que tomes del mapa con el botón de al lado."));
            ImGui::SameLine();
            const bool can_take = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size() &&
                                  edit_objects[static_cast<std::size_t>(selected_object)].id != junc.preview_obj;
            ImGui::BeginDisabled(!can_take);
            if (ImGui::SmallButton(i18n::tr_lit("Usar el seleccionado")) && can_take) {
                junc.lamp_custom = edit_objects[static_cast<std::size_t>(selected_object)].sco_path;
                junc.lamp_style = 3;
                lamp_changed = true;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", i18n::tr_lit("Seleccioná un farol / poste de luz en el mapa (herramienta Objeto) y usalo para el cruce."));
            if (junc.lamp_style == 3)
                ImGui::TextDisabled("%s", junc.lamp_custom.empty() ? i18n::tr_lit("(ningún objeto elegido)")
                                                                   : junc.lamp_custom.filename().string().c_str());
            lamp_changed |= ImGui::Checkbox(i18n::tr_lit("Girar 180°"), &junc.lamp_flip);
            tip(i18n::tr_lit("Para un poste cuyo brazo quedó mirando a la vereda en vez de a la calle."));
            if (lamp_changed && junc.have && junc.preview_obj != 0) {
                // only the props again (the crossing's model stays)
                for (const auto pid : junc.preview_props) junc_remove_obj(pid);
                junc.preview_props = junc_spawn_props(junc.last, junc.preview_obj, false);
            }
        }

        if (ImGui::CollapsingHeader(i18n::tr_lit("5 · Pintura y señalización"), ImGuiTreeNodeFlags_DefaultOpen)) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea de detención"), &p.stop_lines);
            tip(i18n::tr_lit("Una línea blanca sobre los carriles que entran, donde frenan los vehículos (antes de la cebra). En las rotondas, línea de ceda el paso."));
            if (p.kind == 1 || (has.multi_in && p.slip_lanes)) {
                ImGui::SameLine();
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Ceda el paso pintado"), &p.give_way_marks);
                tip(i18n::tr_lit("Triángulos blancos (dientes de tiburón) donde un desvío se une a la otra calle y en las entradas de las rotondas."));
            }
            if (p.kind == 0) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Flechas en los carriles"), &p.lane_arrows);
                tip(i18n::tr_lit("Flechas pintadas en cada carril que entra (sus giros)."));
                if (has.multi_lane) {
                    ImGui::SameLine();
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Líneas de carril"), &p.lane_lines);
                    tip(i18n::tr_lit("Líneas entre los carriles dentro del cruce, hasta donde empiezan los giros (calles alejadas)."));
                }
                if (has.two_way) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea central amarilla"), &p.centre_yellow);
                    tip(i18n::tr_lit("La línea entre los dos sentidos doble y amarilla (si no, blanca)."));
                    if (has.across) ImGui::SameLine();
                }
                if (has.across) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Guías de giro"), &p.turn_guides);
                    tip(i18n::tr_lit("Línea punteada por el lado de afuera de cada giro que cruza el medio: por dónde pasan los autos."));
                    if (p.turn_guides) {
                        ImGui::SameLine();
                        marks_changed |= ImGui::Checkbox(i18n::tr_lit("amarillas"), &p.guides_yellow);
                        tip(i18n::tr_lit("Las guías de giro en amarillo en vez de blanco."));
                    }
                }
                // the kerbs at the corners: a plain edge line or a zigzag (one or the other), white or yellow
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea de borde"), &p.edge_lines);
                tip(i18n::tr_lit("Línea blanca a medio metro del cordón en las esquinas."));
                ImGui::SameLine();
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Zigzag en las esquinas"), &p.corner_zigzag);
                tip(i18n::tr_lit("Línea en zigzag junto al cordón de cada esquina: prohibido detenerse o estacionar ahí (en vez de la línea de borde)."));
                if (p.edge_lines || p.corner_zigzag) {
                    ImGui::SameLine();
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Bordes amarillos"), &p.edge_yellow);
                    tip(i18n::tr_lit("La línea de borde y el zigzag de las esquinas en amarillo."));
                }
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cuadro amarillo"), &p.yellow_box);
                tip(i18n::tr_lit("Cuadrícula amarilla en el medio del cruce: no detenerse ahí (no bloquear el cruce)."));
                ImGui::TextDisabled("%s", i18n::tr_lit("Las líneas nunca se pisan: una guía se corta antes de cruzar otra línea."));
            }
            if (has.bike) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Ciclovía roja"), &p.bike_red);
                tip(i18n::tr_lit("Las ciclovías pintadas de rojo en vez de verde."));
            }
            if (has.bus) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Metrobús pintado"), &p.bus_paint);
                tip(i18n::tr_lit("Los carriles exclusivos de colectivos pintados de rojo a través del cruce."));
                if (p.kind == 0) {
                    ImGui::SameLine();
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Sin giro cruzando el metrobús"), &p.bus_no_across);
                    tip(i18n::tr_lit("En una avenida con metrobús en el medio, los autos no doblan cruzándolo (como en Juan B. Justo o 9 de Julio)."));
                }
            }
            if (!has.bike || !has.bus)
                ImGui::TextDisabled("%s", i18n::tr_lit("Ciclovía o metrobús: marcá el carril en \"Carriles y vehículos...\" o la calle entera en \"Corregir el perfil de cada calle\"."));
        }
        ImGui::SeparatorText(i18n::tr_lit("6 · Forma y altura"));
        ImGui::SetNextItemWidth(160.f);
        junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Altura del cruce (m)"), &p.z_offset, -1.f, 1.f, "%.2f");
        tip(i18n::tr_lit("Sube o baja todo el cruce (calzada, marcas y paths) si quedó más alto o más bajo que las calles. Ctrl+click para escribir el valor."));
        if (marks_changed && junc.have) junc_generate(false, true);
        ImGui::SetNextItemWidth(160.f);
        if (p.kind == 0) {
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Radio de esquina (m)"), &p.corner_radius, 1.f, 30.f, "%.1f");
            if (junc.have && !junc.last.corners.empty() && ImGui::TreeNode(i18n::tr_lit("Radio de cada esquina"))) {
                const std::size_t nc = junc.last.corners.size();
                if (p.corner_radii.size() < nc) p.corner_radii.resize(nc, 0.f);
                for (std::size_t ci = 0; ci < nc; ++ci) {
                    ImGui::PushID(static_cast<int>(ci));
                    float v = p.corner_radii[ci] > 0.f ? p.corner_radii[ci] : p.corner_radius;
                    ImGui::SetNextItemWidth(140.f);
                    char lbl[64];
                    std::snprintf(lbl, sizeof(lbl), i18n::tr_lit("Esquina %d (m)"), static_cast<int>(ci + 1));
                    if (ImGui::SliderFloat(lbl, &v, 1.f, 30.f, "%.1f")) {
                        p.corner_radii[ci] = v;
                        junc.live_dirty = true;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
        } else {
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Radio rotonda (m)"), &p.ring_radius, 3.5f, 45.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Ancho del anillo (m)"), &p.ring_width, 2.5f, 14.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Abocinado (m)"), &p.flare, 1.f, 15.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderInt(i18n::tr_lit("Carriles del anillo"), &p.ring_lanes, 1, 3);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Cuántos carriles tiene el anillo. Al entrar, los carriles de la derecha van al "
                                                     "carril de afuera y los de la izquierda al de adentro; de cualquier carril se "
                                                     "puede salir en cualquier calle."));
            ImGui::TextDisabled(i18n::tr_lit("Carril del anillo: %.1f m   Centro: radio %.1f m"),
                                p.ring_width / static_cast<float>((std::max)(1, p.ring_lanes)), (std::max)(1.5f, p.ring_radius - p.ring_width));
            if (ImGui::Checkbox(i18n::tr_lit("Mini rotonda (domo pintado, se puede pisar)"), &p.dome) && junc.have) junc_generate(false, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Como en Londres: el centro es un domo blanco bajo, de la altura de un cordón."));
        }
        ImGui::SetNextItemWidth(160.f);
        junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Escala de textura"), &p.texture_scale, 0.25f, 4.f, "%.2f");
        // textures of the parts: from the roads, or picked from a .sco / .sli of the map
        bool tex_changed = false;
        if (ImGui::TreeNodeEx(i18n::tr_lit("Texturas"), 0)) {
            const char* names[4] = {i18n::tr_lit("Calle"), i18n::tr_lit("Vereda"), i18n::tr_lit("Bordillo"),
                                    i18n::tr_lit("Centro de rotonda")};
            for (int sl = 0; sl < 4; ++sl) {
                if (sl == 3 && p.kind != 1) continue;
                ImGui::PushID(sl);
                auto& f = junc_tex_field(sl);
                ImGui::TextUnformatted(names[sl]);
                ImGui::SameLine(120.f);
                const std::string cur = f.empty() ? std::string(i18n::tr_lit("(de la calle)")) : f.filename().string();
                ImGui::TextDisabled("%s", cur.c_str());
                ImGui::SameLine();
                const bool on_sco = junc.tex_pick_kind == 1 && junc.tex_pick_slot == sl;
                const bool on_sli = junc.tex_pick_kind == 2 && junc.tex_pick_slot == sl;
                if (ImGui::SmallButton(on_sco ? "[.sco]" : ".sco")) {
                    junc.tex_pick_kind = on_sco ? 0 : 1;
                    junc.tex_pick_slot = sl;
                    if (!on_sco) panel.set_status(i18n::tr_lit("Pick textura: click sobre un .sco"));
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Tomar la textura de un objeto .sco del mapa (clic en él)"));
                ImGui::SameLine();
                if (ImGui::SmallButton(on_sli ? "[.sli]" : ".sli")) {
                    junc.tex_pick_kind = on_sli ? 0 : 2;
                    junc.tex_pick_slot = sl;
                    if (!on_sli) panel.set_status(i18n::tr_lit("Pick textura: click sobre un .sli"));
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Tomar la textura de una spline .sli del mapa (clic en ella)"));
                if (!f.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("x")) {
                        f.clear();
                        tex_changed = true;
                    }
                }
                ImGui::PopID();
            }
            if (junc.tex_list_open) {
                ImGui::Separator();
                ImGui::Text(i18n::tr_lit("Texturas de %s -> %s"), junc.tex_src.c_str(), names[junc.tex_list_slot]);
                if (junc.tex_list.empty()) ImGui::TextDisabled("%s", i18n::tr_lit("Sin texturas resolubles"));
                if (ImGui::BeginChild("##junc_tex_list", ImVec2(0.f, (std::min)(260.f, 46.f * static_cast<float>(junc.tex_list.size()) + 8.f)), true)) {
                    for (std::size_t i = 0; i < junc.tex_list.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        const auto gpu = mesh_tex_thumb(junc.tex_list[i]);
                        if (gpu) {
                            ImGui::Image(static_cast<ImTextureID>(gpu), ImVec2(40.f, 40.f));
                            ImGui::SameLine();
                        }
                        if (ImGui::Selectable(junc.tex_list[i].filename().string().c_str(), false, 0, ImVec2(0.f, gpu ? 40.f : 0.f))) {
                            junc_tex_field(junc.tex_list_slot) = junc.tex_list[i];
                            junc.tex_list_open = false;
                            tex_changed = true;
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
                if (ImGui::SmallButton(i18n::tr_lit("Cerrar"))) junc.tex_list_open = false;
            }
            ImGui::TreePop();
        }
        // the hovered .sco / .sli while picking (yellow)
        if (junc.tex_pick_kind != 0) {
            int pw = 1, ph = 1;
            glfwGetFramebufferSize(window, &pw, &ph);
            float fw = static_cast<float>((std::max)(1, pw)), fh = static_cast<float>((std::max)(1, ph));
            float wvp[16]{};
            camera.build_world_view_proj(fw / fh, wvp);
            float mx = 0.f, my = 0.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            junc.tex_pick_hover = imgui_overlay.wants_capture_mouse() ? -1
                                  : junc.tex_pick_kind == 1   ? pick_object_index(mx, my, fw, fh, wvp)
                                                              : pick_spline_index(mx, my, fw, fh, wvp);
            const auto h = static_cast<std::size_t>(junc.tex_pick_hover);
            if (junc.tex_pick_hover >= 0) {
                if (junc.tex_pick_kind == 1 && h < edit_objects.size()) {
                    for (const auto& sp : scene_places)
                        if (sp.alive && sp.object_id == edit_objects[h].id) renderer.set_chunk_highlight(sp.chunk, 0.55f, 1.f, 0.9f, 0.15f);
                } else if (junc.tex_pick_kind == 2 && h < edit_splines.size()) {
                    if (const auto* gs = find_spline_gpu(edit_splines[h].id))
                        for (const auto c : gs->chunks) renderer.set_chunk_highlight(c, 0.55f, 1.f, 0.9f, 0.15f);
                }
            }
        }
        if (tex_changed && junc.have) junc_generate(false, true);
        // (the shape's sliders: live while dragged, at most every 0.3 s, and once more when let go)
        if (junc.live_dirty && junc.have && (ImGui::GetTime() - junc.live_last > 0.3 || !ImGui::IsAnyItemActive())) {
            junc.live_dirty = false;
            junc.live_last = ImGui::GetTime();
            junc_generate(false, true);
        } else if (!junc.have) {
            junc.live_dirty = false;
        }
        if (junc.have && !junc.last.arms.empty()) {
            std::vector<std::string> names;
            for (std::size_t i = 0; i < junc.last.arms.size(); ++i)
                names.push_back(std::to_string(i + 1) + ". " + junc.last.arms[i].sli_name);
            p.texture_arm = (std::clamp)(p.texture_arm, 0, static_cast<int>(names.size()) - 1);
            ImGui::SetNextItemWidth(220.f);
            if (ImGui::BeginCombo(i18n::tr_lit("Textura de la calle"), names[static_cast<std::size_t>(p.texture_arm)].c_str())) {
                for (int i = 0; i < static_cast<int>(names.size()); ++i)
                    if (ImGui::Selectable(names[static_cast<std::size_t>(i)].c_str(), i == p.texture_arm)) p.texture_arm = i;
                ImGui::EndCombo();
            }
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(!enough);
        if (ImGui::Button(i18n::tr_lit("Generar"), ImVec2(110.f, 0.f))) junc_generate(false);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!junc.have);
        if (ImGui::Button(i18n::tr_lit("Regenerar"), ImVec2(110.f, 0.f))) junc_generate(true);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", i18n::tr_lit("Otro intento con las opciones de ahora (cambia el radio de las esquinas / la rotonda)."));
        ImGui::EndDisabled();
        {
            const bool can_undo = junc_hist_pos > 0;
            const bool can_redo = junc_hist_pos >= 0 && junc_hist_pos + 1 < static_cast<int>(junc_hist.size());
            ImGui::BeginDisabled(!can_undo);
            if (ImGui::Button(i18n::tr_lit("Deshacer"), ImVec2(110.f, 0.f))) junc_undo();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Z");
            ImGui::SameLine();
            ImGui::BeginDisabled(!can_redo);
            if (ImGui::Button(i18n::tr_lit("Rehacer"), ImVec2(110.f, 0.f))) junc_redo();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Shift+Z");
        }
        ImGui::SetNextItemWidth(160.f);
        ImGui::InputText(i18n::tr_lit("Nombre"), junc.name, IM_ARRAYSIZE(junc.name));
        ImGui::SameLine();
        ImGui::BeginDisabled(!junc.have);
        if (ImGui::Button(i18n::tr_lit("Guardar .sco..."))) junc_save();
        ImGui::EndDisabled();
        if (!junc.msg.empty()) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, junc.msg_err ? ImVec4(1.f, 0.5f, 0.4f, 1.f) : ImVec4(0.6f, 0.9f, 0.6f, 1.f));
            ImGui::TextWrapped("%s", junc.msg.c_str());
            ImGui::PopStyleColor();
        }
        if (junc.have) {
            const auto& r = junc.last;
            ImGui::Separator();
            ImGui::TextDisabled("%s", r.right_hand ? i18n::tr_lit("Tránsito por la derecha (leído de las calles)")
                                                   : i18n::tr_lit("Tránsito por la izquierda (leído de las calles)"));
            // (from the result shown, not from the Type radio: switching type before Generate keeps the old one)
            if (r.crossings > 0) ImGui::TextDisabled(i18n::tr_lit("Pasos peatonales: %d"), r.crossings);
            if (r.ring_radius_used > 0.f)
                ImGui::TextDisabled(i18n::tr_lit("Radio de rotonda usado: %.1f m"), r.ring_radius_used);
            else if (r.corner_radius_used > 0.f)
                ImGui::TextDisabled(i18n::tr_lit("Radio de esquina usado: %.1f m"), r.corner_radius_used);
            if (ImGui::BeginTable("##junc_arms", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
                ImGui::TableSetupColumn(i18n::tr_lit("Calle"));
                ImGui::TableSetupColumn(i18n::tr_lit("Entran"));
                ImGui::TableSetupColumn(i18n::tr_lit("Salen"));
                ImGui::TableSetupColumn(i18n::tr_lit("Peat."));
                ImGui::TableSetupColumn(i18n::tr_lit("Ancho"));
                ImGui::TableHeadersRow();
                for (const auto& a : r.arms) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(a.sli_name.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%d", a.lanes_in);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("%d", a.lanes_out);
                    ImGui::TableSetColumnIndex(3);
                    ImGui::Text("%d", a.peds);
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("%.1f m", a.road_width);
                }
                ImGui::EndTable();
            }
            // the user's correction of each road's cross-section, where the automatic reading got it wrong
            if (ImGui::TreeNodeEx(i18n::tr_lit("Corregir el perfil de cada calle"))) {
                ImGui::TextDisabled("%s", i18n::tr_lit("Si una calle se leyó mal (vereda lejos de la calle, bulevar que no es, ciclovía, "
                                                       "metrobús...), corregila acá. Medidas en metros desde el centro de la calle, "
                                                       "mirando hacia afuera del cruce (izquierda negativo). 0 = automático."));
                bool arm_changed = false;
                for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                    const auto& a = r.arms[ai];
                    ImGui::PushID(static_cast<int>(ai) + 7000);
                    auto& ops = junc.prm.arm_opts;
                    auto it = std::find_if(ops.begin(), ops.end(), [&](const editor::JunctionArmOpt& o) { return o.spline_id == a.spline_id; });
                    editor::JunctionArmOpt cur = it != ops.end() ? *it : editor::JunctionArmOpt{};
                    cur.spline_id = a.spline_id;
                    const editor::JunctionArmOpt before = cur;
                    ImGui::SeparatorText(a.sli_name.c_str());
                    const char* kinds[4] = {i18n::tr_lit("Calle"), i18n::tr_lit("Ciclovía / bicisenda"), i18n::tr_lit("Metrobús / carril bus"),
                                            i18n::tr_lit("Ignorar (no es calle)")};
                    ImGui::SetNextItemWidth(170.f);
                    ImGui::Combo(i18n::tr_lit("Tipo##ak"), &cur.kind, kinds, 4);
                    ImGui::SameLine();
                    const char* meds[3] = {i18n::tr_lit("Automático"), i18n::tr_lit("Sin bulevar"), i18n::tr_lit("Con bulevar")};
                    ImGui::SetNextItemWidth(130.f);
                    ImGui::Combo(i18n::tr_lit("Bulevar##am"), &cur.median, meds, 3);
                    ImGui::TextDisabled(i18n::tr_lit("Leído: calzada %.1f / %.1f   vereda %.1f / %.1f%s"), a.u_l, a.u_r, a.side_l, a.side_r,
                                        a.median ? i18n::tr_lit("   bulevar") : "");
                    ImGui::SetNextItemWidth(200.f);
                    float road[2] = {cur.road_l, cur.road_r};
                    if (ImGui::DragFloat2(i18n::tr_lit("Calzada izq / der##ar"), road, 0.05f, -40.f, 40.f, "%.2f")) {
                        cur.road_l = (std::min)(road[0], 0.f);
                        cur.road_r = (std::max)(road[1], 0.f);
                    }
                    ImGui::SetNextItemWidth(200.f);
                    float side[2] = {cur.side_l, cur.side_r};
                    if (ImGui::DragFloat2(i18n::tr_lit("Vereda hasta izq / der##as"), side, 0.05f, -60.f, 60.f, "%.2f")) {
                        cur.side_l = (std::min)(side[0], 0.f);
                        cur.side_r = (std::max)(side[1], 0.f);
                    }
                    if (cur.median == 2) {
                        ImGui::SetNextItemWidth(200.f);
                        float med[2] = {cur.med_l, cur.med_r};
                        if (cur.med_l == 0.f && cur.med_r == 0.f && a.median) {
                            med[0] = a.med_l;
                            med[1] = a.med_r;
                        }
                        if (ImGui::DragFloat2(i18n::tr_lit("Bulevar desde / hasta##amd"), med, 0.05f, -40.f, 40.f, "%.2f")) {
                            cur.med_l = med[0];
                            cur.med_r = (std::max)(med[1], med[0] + 0.3f);
                        }
                    }
                    // where its zebra goes: automatic, none, or this far in from the mouth (round the corner it may pass
                    // over the islands; it stops short where the kerbs turn away)
                    if (p.crossings) {
                        int zm = cur.zebra_dep < 0.f ? 1 : cur.zebra_dep > 0.f ? 2 : 0;
                        const char* zms[3] = {i18n::tr_lit("Automática"), i18n::tr_lit("Sin cebra"), i18n::tr_lit("A mano")};
                        ImGui::SetNextItemWidth(130.f);
                        if (ImGui::Combo(i18n::tr_lit("Cebra##az"), &zm, zms, 3))
                            cur.zebra_dep = zm == 0 ? 0.f : zm == 1 ? -1.f : (a.zebra_dep > 0.f ? a.zebra_dep : 2.5f);
                        if (zm == 2) {
                            ImGui::SameLine();
                            ImGui::SetNextItemWidth(150.f);
                            float zd = cur.zebra_dep;
                            if (ImGui::SliderFloat(i18n::tr_lit("m desde la boca##azd"), &zd, 2.4f, 18.f, "%.1f")) cur.zebra_dep = zd;
                        }
                        if (a.zebra_dep > 0.f) {
                            ImGui::SameLine();
                            ImGui::TextDisabled(i18n::tr_lit("(ahora a %.1f m)"), a.zebra_dep);
                        }
                    }
                    {
                        // an extra lane in at the mouth: a turn pocket (2 + 2 -> 1 + 3), a metrobus exit (1 + 1 -> 1 + 2)
                        const char* pks[3] = {i18n::tr_lit("Sin carril extra"), i18n::tr_lit("Carril extra para doblar (2+2 → 1+3)"),
                                              i18n::tr_lit("Salida del metrobús (1+1 → 1+2)")};
                        ImGui::SetNextItemWidth(230.f);
                        ImGui::Combo(i18n::tr_lit("Carril extra##apk"), &cur.pocket, pks, 3);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", i18n::tr_lit("Al entrar al cruce, el carril del medio se abre en dos: uno sigue y el otro solo dobla "
                                                                 "cruzando, ocupando el lugar del carril de salida de al lado (que no recibe tránsito acá). "
                                                                 "En el metrobús, el carril de colectivos se abre en el metrobús que sigue y una salida "
                                                                 "para los colectivos que doblan."));
                    }
                    if (ImGui::SmallButton(i18n::tr_lit("Automático##arst"))) cur = editor::JunctionArmOpt{a.spline_id};
                    const bool changed = cur.kind != before.kind || cur.median != before.median || cur.med_l != before.med_l ||
                                         cur.med_r != before.med_r || cur.road_l != before.road_l || cur.road_r != before.road_r ||
                                         cur.side_l != before.side_l || cur.side_r != before.side_r || cur.zebra_dep != before.zebra_dep ||
                                         cur.pocket != before.pocket;
                    if (changed) {
                        if (it != ops.end()) *it = cur;
                        else ops.push_back(cur);
                        arm_changed = true;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
                if (arm_changed) junc_generate(false, true);
            }
            // which incoming lane may turn where (a crossing): toggles per lane, left to right as the driver sees them
            bool any_moves = false;
            for (const auto& a : r.arms) any_moves |= !a.moves.empty();
            bool rules_changed = false;
            junc.turns_open = false;
            junc.hl_arm = junc.hl_li = -1;
            junc.hl_bit = 0;
            if (any_moves && ImGui::TreeNodeEx(i18n::tr_lit("Giros por carril"), ImGuiTreeNodeFlags_DefaultOpen)) {
                junc.turns_open = true;
                ImGui::TextDisabled("%s", i18n::tr_lit("Cada calle, sus carriles de izquierda a derecha (como los ve el conductor)."));
                const std::uint8_t bit_left = r.right_hand ? editor::kMoveAcross : editor::kMoveKerb;
                const std::uint8_t bit_right = r.right_hand ? editor::kMoveKerb : editor::kMoveAcross;
                for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                    const auto& a = r.arms[ai];
                    if (a.moves.empty()) continue;
                    ImGui::PushID(static_cast<int>(ai));
                    ImGui::Text("%d. %s", static_cast<int>(ai + 1), a.sli_name.c_str());
                    if (ImGui::IsItemHovered()) junc.hl_arm = static_cast<int>(ai);
                    const int nl = static_cast<int>(a.moves.size());
                    auto rule_it = std::find_if(p.lane_rules.begin(), p.lane_rules.end(),
                                                [&](const editor::JunctionLaneRule& x) { return x.spline_id == a.spline_id; });
                    const bool custom = rule_it != p.lane_rules.end();
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!custom);
                    if (ImGui::SmallButton(i18n::tr_lit("Auto")) && custom) {
                        p.lane_rules.erase(rule_it);
                        rules_changed = true;
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", i18n::tr_lit("Regla automática: el carril de la derecha dobla a la derecha, el de la "
                                                             "izquierda a la izquierda y los del medio siguen derecho."));
                    for (int vi = 0; vi < nl && !rules_changed; ++vi) {
                        // kerb side first in the result: the kerb is on the right in right-hand traffic
                        const int li = r.right_hand ? nl - 1 - vi : vi;
                        const std::uint8_t m = a.moves[static_cast<std::size_t>(li)];
                        ImGui::PushID(li);
                        if (vi) ImGui::SameLine(0.f, 14.f);
                        ImGui::BeginGroup();
                        ImGui::TextDisabled(i18n::tr_lit("Carril %d"), vi + 1);
                        struct Tg {
                            const char* label;
                            std::uint8_t bit;
                        };
                        const Tg tg[3] = {{i18n::tr_lit("Izq."), bit_left},
                                          {i18n::tr_lit("Recto"), editor::kMoveStraight},
                                          {i18n::tr_lit("Der."), bit_right}};
                        for (const auto& t : tg) {
                            if (!(a.moves_possible & t.bit)) continue;
                            bool on = (m & t.bit) != 0;
                            const bool clicked = ImGui::Checkbox(t.label, &on);
                            if (ImGui::IsItemHovered()) {
                                junc.hl_arm = static_cast<int>(ai);
                                junc.hl_li = li;
                                junc.hl_bit = t.bit;
                            }
                            if (clicked) {
                                std::uint8_t nm = on ? static_cast<std::uint8_t>(m | t.bit) : static_cast<std::uint8_t>(m & ~t.bit);
                                if (nm == 0) nm = editor::kMoveNone; // (a lane may lead nowhere: no link from it)
                                if (rule_it == p.lane_rules.end()) {
                                    p.lane_rules.push_back({a.spline_id, a.moves});
                                    rule_it = p.lane_rules.end() - 1;
                                }
                                rule_it->moves = a.moves;
                                rule_it->moves[static_cast<std::size_t>(li)] = nm;
                                rules_changed = true;
                            }
                        }
                        if (static_cast<std::size_t>(li) < a.in_sli.size()) {
                            const bool open = junc.pick_win && junc.pick_arm == static_cast<int>(ai) &&
                                              junc.pick_sli == a.in_sli[static_cast<std::size_t>(li)];
                            if (ImGui::SmallButton(open ? i18n::tr_lit("Destino <") : i18n::tr_lit("Destino..."))) {
                                junc.pick_win = !open;
                                junc.pick_arm = static_cast<int>(ai);
                                junc.pick_sli = a.in_sli[static_cast<std::size_t>(li)];
                            }
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("%s", i18n::tr_lit("Elegir a qué carriles de cada calle se une este carril."));
                        }
                        ImGui::EndGroup();
                        if (ImGui::IsItemHovered() && junc.hl_li < 0) {
                            junc.hl_arm = static_cast<int>(ai);
                            junc.hl_li = li;
                        }
                        ImGui::PopID();
                    }
                    ImGui::PopID();
                    if (rules_changed) break;
                }
                ImGui::TreePop();
            }
            if (r.off_road_paths > 0)
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.f),
                                   i18n::tr_lit("%d uniones de carril pasan cerca de la vereda (probá otro radio)."), r.off_road_paths);
            for (const auto& w : r.warnings) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.f), "%s", w.c_str());
            ImGui::TextDisabled("%s", i18n::tr_lit("Nunca une un carril con otro que viene de frente ni con uno de su "
                                                   "misma calle: solo entrada -> salida de otra calle."));
            if (rules_changed) junc_generate(false, true);
            ImGui::Separator();
            if (ImGui::Button(i18n::tr_lit("Carriles y vehículos..."))) junc.lanes_win = !junc.lanes_win;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Ventana con los paths de cada calle: ancho y tipo de vehículo (ailists) de sus uniones."));
            if (!p.lane_opts.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled(i18n::tr_lit("%d paths con opciones"), static_cast<int>(p.lane_opts.size()));
            }
            if (ImGui::TreeNodeEx(i18n::tr_lit("Semáforos"), p.signals.enabled ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
                junc_draw_signals();
                ImGui::TreePop();
            }
            if (ImGui::TreeNodeEx(i18n::tr_lit("Vista"), ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::Checkbox(i18n::tr_lit("Ocultar modelo 3D"), &junc.hide_model)) junc_apply_hide();
                ImGui::SameLine();
                ImGui::Checkbox(i18n::tr_lit("Ver ancho real de los paths"), &junc.show_width);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Cada path del cruce con su ancho. Con semáforos se pintan del color de su luz."));
                ImGui::Checkbox(i18n::tr_lit("Manijas (radios, centro, esquinas)"), &junc.gizmos);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Arrastrá en el mapa: el borde y el centro de la rotonda, el radio de cada esquina."));
                if (!p.corner_radii.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(i18n::tr_lit("Esquinas iguales"))) {
                        p.corner_radii.clear();
                        junc_generate(false, true);
                    }
                }
                if (p.ring_dx != 0.f || p.ring_dy != 0.f) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(i18n::tr_lit("Rotonda al centro"))) {
                        p.ring_dx = p.ring_dy = 0.f;
                        junc_generate(false, true);
                    }
                }
                ImGui::TreePop();
            }
        }
        junc_draw_view();
        junc_draw_lanes_window();
        junc_draw_pick_window();
    };
