    // Test of the edits to the ground (off unless FEDITOR_EDIT_TEST=suelo): height brush, vertices, fit to a street, painted
    // layers (brush, lasso), water, slopes and AlignTerrain, traffic rules - each with undo and redo, many times over.
    //  FEDITOR_EDIT_SEED=<n>     the random part
    //  FEDITOR_EDIT_HUELLA=<f>   there: the map is only read and compared with it; not there: written after the last save
    // It gives the tools' own code the mouse and the panel's requests (nothing is changed by hand here); the log gets
    // "edit_test suelo <action> OK|FAIL: <what>" and, at the end, "edit_test suelo DONE ok=N fail=M"; then the editor closes.
    bool edit_test_ground_on = false, edit_test_ground_lmb = false;
    struct EditTestGround {
        using Print = std::map<std::string, std::uint64_t>;
        struct Act {
            std::string name;
            ui::EditorTool tool = ui::EditorTool::Terrain;
            int sub = 0; // the part of the Terrain panel that is open: 0 heights, 1 water, 2 layers
            ui::TerrainBrushUi brush{};
            bool vertex = false, lasso = false, rubber = false;
            std::vector<std::pair<float, float>> at; // the mouse goes through these points of the ground, pressed
            int frames = 12;                         // per point
            float up_px = 0.f;                       // and is pulled up so many pixels at the end (a vertex)
            std::optional<ui::EditorSidePanelState> ask; // (instead of the mouse: what the panel's button asks for)
            std::vector<std::string> may;            // the only things it may change
            bool nothing = false;                    // it must change nothing and be no step
            bool rule = false;                       // (its speed limit: brush.set_height)
            float z = 1e9f;                          // of the points, when not that of the ground under the view
        };
        int phase = 0, frame = 0, wait = 0, ok = 0, bad = 0, reps = 0, seed = 1, pt = 0, held = 0, extra = 0, back = 0;
        std::size_t at = 0, steps0 = 0, bytes = 0;
        float speed = 0.f, home_x = 0.f, home_y = 0.f;
        int tab_wait = 0;
        double water_at = 0.0;
        std::string slowest_what;
        double slowest = 0.0, asked = 0.0;
        Act act;
        std::vector<Act> list;
        std::vector<Print> trail; // the map after each step
        Print before, after, files0, files1;
        std::mt19937 rnd;
    } etg;
    const auto etg_say = [&](const std::string& what, bool good, const std::string& why = {}) {
        (good ? etg.ok : etg.bad) += 1;
        const auto s = "edit_test suelo " + what + (good ? std::string(" OK") : " FAIL: " + why);
        if (good) log::info(s);
        else log::warn(s);
    };
    const auto etg_mix = [](std::uint64_t h, const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
        return h;
    };
    const auto etg_bits = [](float v) {
        std::uint32_t u = 0;
        std::memcpy(&u, &v, sizeof(u));
        return static_cast<std::uint64_t>(u);
    };
    const auto etg_float = [](std::uint64_t b) {
        const auto u = static_cast<std::uint32_t>(b);
        float v = 0.f;
        std::memcpy(&v, &u, sizeof(v));
        return v;
    };
    constexpr std::uint64_t kEtg0 = 1469598103934665603ull;
    // a mask with nothing in it counts as none (what an undo leaves in a map saved in between)
    const auto etg_file = [&](const std::filesystem::path& p, bool mask) -> std::uint64_t {
        std::ifstream f(p, std::ios::binary);
        if (!f) return 0;
        const std::string s((std::istreambuf_iterator<char>(f)), {});
        if (mask && s.size() > 128 && std::all_of(s.begin() + 128, s.end(), [](char c) { return c == 0; })) return 0;
        return etg_mix(kEtg0, s.data(), s.size());
    };
    const auto etg_map = [&](std::int32_t gx, std::int32_t gy) {
        auto p = find_tile_path(gx, gy);
        if (cfg.workspace) p = map::workspace_tile_map_for_read(&*cfg.workspace, p);
        return p;
    };
    // (every layer the map has, and a few past them: a mask left behind)
    const auto etg_layers = [&]() { return static_cast<int>(cfg.global.ground_textures.size()) + 3; };
    const auto etg_print = [&]() {
        EditTestGround::Print f;
        const auto rules = [&](const auto& list, const char* what) {
            for (const auto& x : list) {
                std::uint64_t h = kEtg0;
                for (const auto& r : x.path_rules) {
                    h = etg_mix(h, &r.path_index, sizeof(r.path_index));
                    h = etg_mix(h, r.keyword.data(), r.keyword.size());
                    h = etg_mix(h, &r.value, sizeof(r.value));
                    h = etg_mix(h, &r.extra, sizeof(r.extra));
                    h = etg_mix(h, &r.kill, sizeof(r.kill));
                }
                if (!x.path_rules.empty()) f[std::string("rules ") + what + " " + std::to_string(x.id)] = h;
            }
        };
        rules(edit_splines, "spline");
        rules(edit_objects, "object");
        for (const auto& s : edit_splines) {
            const float v[] = {s.position.x, s.position.y, s.position.z, s.heading_deg, s.length, s.radius, s.start_grad, s.end_grad, static_cast<float>(s.terrain_align)};
            static const char* const names[] = {"x", "y", "z", "heading", "length", "radius", "grad_start", "grad_end", "align"};
            const std::string k = "spline " + std::to_string(s.id) + " ";
            for (int i = 0; i < 9; ++i) f[k + names[i]] = etg_bits(v[i] + 0.f);
        }
        f["objects"] = edit_objects.size();
        for (const auto& tf : terrain_fields) {
            const std::string t = std::to_string(tf.grid_x) + "," + std::to_string(tf.grid_y);
            f["height " + t] = etg_mix(kEtg0, tf.heights_base.data(), tf.heights_base.size() * sizeof(float));
            f["stamped " + t] = etg_mix(kEtg0, tf.heights.data(), tf.heights.size() * sizeof(float));
            if (const auto it = terrain_detail_base.find(tile_key(tf.grid_x, tf.grid_y)); it != terrain_detail_base.end() && it->second) {
                std::uint64_t h = kEtg0;
                for (const auto& v : it->second->vertices) h = etg_mix(h, v.position, sizeof(v.position)), h = etg_mix(h, v.uv, sizeof(v.uv));
                f["drawn " + t] = h;
            }
            if (const auto tpl = terrain_mesh_templates->get(tile_key(tf.grid_x, tf.grid_y))) {
                const auto n = tpl->texture_path.filename().string();
                f["texture " + t] = etg_mix(kEtg0, n.data(), n.size());
            }
            const auto map = etg_map(tf.grid_x, tf.grid_y);
            for (int l = 1; l <= etg_layers(); ++l)
                if (const auto h = etg_file(editor::ground_layer_mask_path(map, l), true)) f["mask " + t + " layer " + std::to_string(l)] = h;
            if (const auto h = etg_file(editor::ground_paint_bmp_path(map), false)) f["picture " + t] = h;
            if (const auto* w = find_water(tf.grid_x, tf.grid_y); w && w->has) f["water " + t] = etg_mix(kEtg0, w->h, sizeof(w->h));
        }
        f["water drawn"] = water_gpu_sig;
        return f;
    };
    // the first things that differ, "" when none does; `may`: those that start so are let be
    const auto etg_diff = [](const EditTestGround::Print& a, const EditTestGround::Print& b, const std::vector<std::string>& may = {}) {
        std::string s;
        int n = 0;
        std::map<std::string, int> kinds;
        const auto one = [&](const std::string& k, const char* what) {
            for (const auto& m : may)
                if (k.rfind(m, 0) == 0) return;
            ++kinds[k.substr(0, k.find(' ')) + what];
            if (++n <= 4) s += (s.empty() ? "" : "; ") + k + what;
        };
        for (const auto& [k, v] : a) {
            const auto it = b.find(k);
            if (it == b.end()) one(k, " gone");
            else if (it->second != v) one(k, " differs");
        }
        for (const auto& [k, v] : b)
            if (!a.count(k)) one(k, " new");
        if (n > 4)
            for (const auto& [k, c] : kinds) s += (&c == &kinds.begin()->second ? "; in all: " : ", ") + std::to_string(c) + " " + k;
        return s;
    };
    // the files of the edit copy that hold the ground
    const auto etg_files = [&]() {
        EditTestGround::Print f;
        for (const auto& tf : terrain_fields) {
            const auto map = etg_map(tf.grid_x, tf.grid_y);
            const auto n = map.filename().string();
            f[n] = etg_file(map, false);
            f[n + ".terrain"] = etg_file(map.string() + ".terrain", false);
            if (const auto h = etg_file(map.string() + ".water", false)) f[n + ".water"] = h;
            for (int l = 1; l <= etg_layers(); ++l)
                if (const auto h = etg_file(editor::ground_layer_mask_path(map, l), true)) f[n + "." + std::to_string(l) + ".dds"] = h;
        }
        return f;
    };
    const auto etg_quiet = [&]() {
        return !stream_busy() && !sa_pause_lists && !save_job_active && !terrain_align_gpu_dirty && !terrain_reload_active && history_step_wanted == 0 &&
               async_remesh_backlog() == 0 && undo_remesh_queue.empty() && edit_mode == EditMode::None;
    };
    const auto etg_stack_bytes = [&]() {
        std::size_t n = 0;
        for (const auto* v : {&undo_stack, &redo_stack})
            for (const auto& s : *v) {
                n += (s.objects.size() + s.transient_objects.size()) * sizeof(map::MapObjectInst) + (s.splines.size() + s.transient_splines.size()) * sizeof(map::SplineInst);
                for (const auto& t : s.terrain) n += t.h.size() * sizeof(float);
                for (const auto& l : s.layers) n += l.bytes.size();
            }
        return n;
    };
    const auto etg_make_list = [&]() {
        using Mode = ui::TerrainBrushModeUi;
        std::vector<EditTestGround::Act> v;
        const TerrainHeightField* a = nullptr;
        for (const auto& tf : terrain_fields) {
            const float lx = camera.target_x - tf.rel_x, ly = camera.target_y - tf.rel_y;
            if (lx >= 0.f && ly >= 0.f && lx <= tf.size_m && ly <= tf.size_m) a = &tf;
        }
        if (!a) return v;
        const float S = a->size_m, x0 = a->rel_x, y0 = a->rel_y;
        // a border with a tile that is there
        float bx = x0 + S * 0.5f, by = y0 + S * 0.5f;
        bool border = false;
        for (const auto& tf : terrain_fields) {
            const float dx = tf.rel_x - x0, dy = tf.rel_y - y0;
            if (std::fabs(std::fabs(dx) - S) < 1.f && std::fabs(dy) < 1.f) bx = x0 + (dx > 0.f ? S : 0.f), by = y0 + S * 0.5f, border = true;
            else if (std::fabs(std::fabs(dy) - S) < 1.f && std::fabs(dx) < 1.f) bx = x0 + S * 0.5f, by = y0 + (dy > 0.f ? S : 0.f), border = true;
        }
        const auto heights = std::vector<std::string>{"height ", "stamped ", "drawn "};
        const auto layers = std::vector<std::string>{"mask ", "picture ", "texture ", "drawn "};
        const auto add = [&](const char* name) -> EditTestGround::Act& {
            v.emplace_back();
            v.back().name = name;
            v.back().may = heights;
            return v.back();
        };
        const auto stroke = [&](const char* name, Mode m, float fx, float fy, float size) -> EditTestGround::Act& {
            auto& q = add(name);
            q.brush.mode = m;
            q.brush.brush_size_m = size;
            q.brush.speed = 12.f;
            q.brush.set_height = 7.5f;
            q.at = {{x0 + S * fx, y0 + S * fy}, {x0 + S * fx + 20.f, y0 + S * fy + 12.f}};
            if (m == Mode::PaintLayer || m == Mode::RubberLayer) q.sub = 2, q.may = layers, q.brush.ground_layer = 1;
            return q;
        };
        stroke("raise", Mode::Higher, 0.40f, 0.45f, 25.f);
        stroke("lower", Mode::Lower, 0.55f, 0.55f, 18.f);
        stroke("set_height_square", Mode::SetHeight, 0.45f, 0.60f, 22.f).brush.square = true;
        if (border) stroke("raise_border", Mode::Higher, 0.f, 0.f, 25.f).at = {{bx, by}, {bx + 6.f, by + 6.f}};
        {
            auto& q = add("vertex");
            q.vertex = true, q.up_px = 60.f;
            q.at = {{x0 + S * 25.f / 60.f, y0 + S * 30.f / 60.f}};
        }
        if (border) {
            auto& q = add("vertex_border");
            q.vertex = true, q.up_px = 45.f;
            q.at = {{bx + (bx > x0 + S * 0.9f ? -0.4f : 0.4f) * (bx != x0 + S * 0.5f), by + (by > y0 + S * 0.9f ? -0.4f : 0.4f) * (by != y0 + S * 0.5f)}};
        }
        {
            auto& q = add("vertex_click_only");
            q.vertex = true, q.nothing = true;
            q.at = {{x0 + S * 28.f / 60.f, y0 + S * 33.f / 60.f}};
        }
        stroke("layer_paint", Mode::PaintLayer, 0.42f, 0.46f, 20.f);
        stroke("layer_erase", Mode::RubberLayer, 0.43f, 0.47f, 10.f);
        stroke("layer2_square", Mode::PaintLayer, 0.50f, 0.50f, 16.f).brush.square = true;
        v.back().brush.ground_layer = 2;
        if (const int last = static_cast<int>(cfg.global.ground_textures.size()) - 1; last > 2)
            stroke("layer_last", Mode::PaintLayer, 0.48f, 0.42f, 18.f).brush.ground_layer = last;
        if (border) stroke("layer_border", Mode::PaintLayer, 0.f, 0.f, 24.f).at = {{bx, by}, {bx + 5.f, by + 5.f}};
        stroke("layer_zero", Mode::PaintLayer, 0.45f, 0.45f, 20.f).brush.ground_layer = 0;
        v.back().nothing = true;
        const auto lasso = [&](const char* name, float cx, float cy, float r, bool rubber) {
            auto& q = add(name);
            q.sub = 2, q.lasso = true, q.rubber = rubber, q.may = layers, q.frames = 2;
            q.brush.mode = Mode::PaintLayer;
            q.brush.ground_layer = 1;
            for (int i = 0; i < 16; ++i) q.at.emplace_back(cx + r * std::cos(i * 0.3927f), cy + r * std::sin(i * 0.3927f));
        };
        lasso("lasso_paint", x0 + S * 0.55f, y0 + S * 0.45f, 30.f, false);
        lasso("lasso_erase", x0 + S * 0.55f, y0 + S * 0.45f, 14.f, true);
        if (border) lasso("lasso_border", bx, by, 35.f, false);
        const auto water = [&](const char* name, int what, float h0, float h1) {
            auto& q = add(name);
            q.sub = 1, q.may = {"water "};
            ui::EditorSidePanelState e{};
            (what == 0 ? e.water_create : what == 1 ? e.water_set : e.water_delete) = true;
            for (int i = 0; i < 4; ++i) e.water_h[i] = i == 0 ? h0 : h1;
            q.ask = e;
        };
        water("water_create", 0, 2.f, 2.f);
        water("water_corner", 1, 3.5f, 2.f);
        water("water_same", 1, 3.5f, 2.f);
        v.back().nothing = true;
        water("water_delete", 2, 0.f, 0.f);
        // the street nearest to the middle of the view, for what is done to streets
        const map::SplineInst* st = nullptr;
        float best = 1e30f;
        for (const auto& s : edit_splines) {
            if (s.length < 8.f || spline_attach_spawn_ids.count(s.id)) continue;
            const auto m = spline::evaluate_spline(s, s.length * 0.5f);
            if (const float d = std::hypot(m.x - camera.target_x, m.y - camera.target_y); d < best) best = d, st = &s;
        }
        if (st) {
            const auto m = spline::evaluate_spline(*st, st->length * 0.5f);
            auto& fit = add("fit_to_street");
            fit.brush.mode = Mode::FitMesh;
            fit.brush.brush_size_m = 8.f;
            fit.at = {{m.x, m.y}};
            fit.z = m.z;
            for (const int al : {1, 0}) {
                auto& q = add(al ? "street_align_on" : "street_align_off");
                q.tool = ui::EditorTool::Spline;
                q.may = {"stamped ", "drawn ", "spline " + std::to_string(st->id) + " "};
                ui::EditorSidePanelState e{};
                e.apply_spline = e.undo_before_spline = true;
                auto& p = e.spline_edit;
                p.valid = true, p.id = st->id;
                p.x = st->position.x, p.y = st->position.y, p.z = st->position.z - (al ? 1.5f : 0.f), p.rot = st->heading_deg;
                p.skew_start = st->skew_start, p.skew_end = st->skew_end, p.length = st->length / spline_file_k(*st), p.radius = st->radius / spline_file_k(*st);
                p.start_grad = al ? 2.f : st->start_grad, p.end_grad = al ? -2.f : st->end_grad, p.use_delta_h = st->use_delta_height, p.delta_h = st->delta_height;
                p.cant_start = st->cant_start, p.cant_end = st->cant_end, p.mirror = st->mirror, p.terrain_align = al;
                q.ask = e;
            }
            auto on_path = m;
            if (const auto def = spline::load_sli_shared(st->sli_path); def && !def->paths.empty())
                on_path = spline::evaluate_spline(*st, st->length * 0.5f, def->paths.front().lateral, spline::path_shown_height(*def, def->paths.front()));
            for (int k = 0; k < 2 && std::isfinite(on_path.x); ++k) {
                auto& q = add(k ? "traffic_brush_again" : "traffic_brush");
                q.tool = ui::EditorTool::TrafficRules;
                q.rule = true;
                q.may = {"rules "};
                q.brush.set_height = k ? 60.f : 30.f;
                q.z = on_path.z;
                q.at = {{on_path.x, on_path.y}, {on_path.x, on_path.y}};
            }
        }
        return v;
    };
    // The mouse and the panel of this frame, where the tools ask for them.
    auto edit_test_ground_mouse = [&](float& mx, float& my, float fw, float fh) {
        static const bool on = [] {
            const char* e = std::getenv("FEDITOR_EDIT_TEST");
            return e && std::string(e) == "suelo";
        }();
        if (!on) return;
        auto& T = etg;
        edit_test_ground_on = T.phase > 0 && T.phase < 99;
        if (T.phase == 99) return;
        ++T.frame;
        if (T.asked > 0.0 && history_step_wanted == 0) { // (looked at every frame: from the request to the step done)
            const double ms = (glfwGetTime() - T.asked) * 1000.0;
            if (ms > T.slowest) T.slowest = ms, T.slowest_what = T.phase >= 32 && T.phase < 40 ? "random" : T.act.name;
            T.asked = 0.0;
        }
        const auto finish = [&]() {
            log::info("edit_test suelo stack " + std::to_string(T.bytes / 1024) + " KB at most, slowest undo/redo " + std::to_string(T.slowest) + " ms (" + T.slowest_what + ")");
            log::info("edit_test suelo DONE ok=" + std::to_string(T.ok) + " fail=" + std::to_string(T.bad));
            T.phase = 99;
            edit_test_ground_on = edit_test_ground_lmb = false;
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        };
        const auto screen = [&](float x, float y) {
            float wvp[16]{};
            camera.build_world_view_proj(fh > 0.f ? fw / fh : 16.f / 9.f, wvp);
            return world_to_screen(x, y, T.act.z < 1e8f ? T.act.z : camera.target_z, 0.f, 0.f, fw, fh, wvp, mx, my);
        };
        // what the panel shows as chosen, for the action going on
        const auto set_panel = [&](const EditTestGround::Act& a) {
            auto& st = panel.imgui_state();
            if (panel.current_tool() != a.tool) panel.queue_imgui_tool_tab(static_cast<int>(a.tool)); // (the open tab decides the tool)
            st.terrain_active_sub = a.sub;
            st.terrain_brush = a.brush;
            st.terrain_vertex_edit = a.vertex;
            st.terrain_lasso = a.lasso;
            st.terrain_lasso_action = a.rubber ? 1 : 0;
            st.terrain_pick_height = false;
            st.spray_enabled = false;
            if (a.rule) {
                show_path_rails = true;
                auto& r = panel.imgui_path_rule_edit();
                r = {};
                r.valid = true;
                r.has_speed = true;
                r.traffic_brush = 0;
                r.speed_kmh = a.brush.set_height;
            }
        };
        const auto step = [&](int way) {
            history_step_wanted = way;
            T.asked = glfwGetTime();
            T.wait = 0;
        };
        // true once all that was asked for is done and on the screen
        const auto settled = [&]() {
            if (!etg_quiet()) {
                T.wait = 0;
                return false;
            }
            return ++T.wait > 6;
        };
        const auto play = [&]() -> bool { // the action's own mouse; true when it is over
            set_panel(T.act);
            if (T.held == 0 && T.pt == 0 && panel.current_tool() != T.act.tool && ++T.tab_wait < 60) return false;
            T.tab_wait = 0;
            // (two pulls of a corner of the water within half a second are one step, as when it is dragged)
            if (T.act.ask && T.act.ask->water_set && T.pt == 0 && glfwGetTime() - T.water_at < 0.8) return false;
            if (T.act.ask && T.act.ask->water_set && T.pt == 0) T.water_at = glfwGetTime();
            if (T.act.ask) {
                if (T.pt == 0) {
                    panel.imgui_merge_pending(*T.act.ask);
                    T.pt = 1, T.held = 0;
                }
                return ++T.held > 4;
            }
            const int n = static_cast<int>(T.act.at.size());
            if (T.held < 3) { // over the first point, not pressed yet
                edit_test_ground_lmb = false;
                screen(T.act.at.front().first, T.act.at.front().second);
                ++T.held;
                return false;
            }
            const int k = T.held - 3, per = (std::max)(1, T.act.frames);
            const int i = (std::min)(k / per, n - 1);
            const auto &p = T.act.at[static_cast<std::size_t>(i)], &q = T.act.at[static_cast<std::size_t>((std::min)(i + 1, n - 1))];
            const float f = n > 1 ? static_cast<float>(k % per) / per : 0.f;
            screen(p.first + (q.first - p.first) * f, p.second + (q.second - p.second) * f);
            if (T.act.up_px != 0.f && k > 2) my -= T.act.up_px * (std::min)(1.f, static_cast<float>(k) / per);
            edit_test_ground_lmb = k < per * n;
            ++T.held;
            return k > per * n + 4;
        };
        const auto begin = [&](const EditTestGround::Act& a) {
            T.act = a;
            T.pt = T.held = T.wait = 0;
            // the view goes where the work is (what is behind it cannot be pointed at), and back to its tile for the rest
            float x = T.home_x, y = T.home_y;
            if (!a.at.empty()) {
                x = y = 0.f;
                for (const auto& p : a.at) x += p.first / a.at.size(), y += p.second / a.at.size();
            }
            camera.target_x = x;
            camera.target_y = y;
            camera.target_z = sample_terrain_editor_xy(x, y);
            T.before = etg_print();
            T.steps0 = undo_stack.size();
        };
        const auto random_act = [&]() {
            auto a = T.list[T.rnd() % T.list.size()];
            const float dx = static_cast<float>(T.rnd() % 61) - 30.f, dy = static_cast<float>(T.rnd() % 61) - 30.f;
            if (!a.vertex && !a.rule && a.brush.mode != ui::TerrainBrushModeUi::FitMesh)
                for (auto& p : a.at) p.first += dx, p.second += dy;
            if (a.frames > 4) a.frames = 4 + static_cast<int>(T.rnd() % 6);
            if (a.ask && (a.ask->water_set || a.ask->water_create)) {
                bool has = false; // (the panel offers to make water only where there is none)
                for (const auto& tf : terrain_fields) {
                    const float lx = T.home_x - tf.rel_x, ly = T.home_y - tf.rel_y;
                    if (lx < 0.f || ly < 0.f || lx > tf.size_m || ly > tf.size_m) continue;
                    const auto* w = find_water(tf.grid_x, tf.grid_y);
                    has = w && w->has;
                    break;
                }
                a.ask->water_create = !has;
                a.ask->water_set = has;
                a.ask->water_h[T.rnd() % 4] = static_cast<float>(T.rnd() % 90) * 0.1f;
                a.nothing = false;
            }
            if (a.ask && a.ask->apply_spline) // (its panel asks only for what is not so yet)
                for (const auto& s : edit_splines)
                    if (s.id == a.ask->spline_edit.id) {
                        a.ask->spline_edit.terrain_align = s.terrain_align ? 0 : 1;
                        a.ask->spline_edit.start_grad = s.terrain_align ? 0.f : static_cast<float>(1 + T.rnd() % 6);
                    }
            if (a.rule) {
                a.brush.set_height = T.speed == 40.f ? 80.f : 40.f;
                T.speed = a.brush.set_height;
            }
            return a;
        };
        const int last_quick = static_cast<int>(T.trail.size()) / 2;
        switch (T.phase) {
        case 0: {
            if (T.frame < 400 || !etg_quiet() || terrain_fields.empty()) return;
            if (T.frame < 700) return; // (the rest of the loading: rails, water)
            if (!cfg.global.root.string().empty() && cfg.global.root.string().find("zz137_") == std::string::npos) {
                etg_say("map", false, "not a zz137_ copy, nothing done");
                return finish();
            }
            if (const char* e = std::getenv("FEDITOR_EDIT_SEED"); e && *e) T.seed = std::atoi(e);
            T.rnd.seed(static_cast<unsigned>(T.seed));
            show_path_rails = true;
            if (const char* e = std::getenv("FEDITOR_EDIT_HUELLA"); e && *e && std::filesystem::exists(e)) {
                for (auto& tf : terrain_fields) refresh_terrain_gpu_from_memory(tf); // (what each tile is drawn with, known from now on)
                EditTestGround::Print was;
                std::ifstream f(e);
                for (std::string l; std::getline(f, l);)
                    if (const auto p = l.find('\t'); p != std::string::npos) was[l.substr(p + 1)] = std::strtoull(l.c_str(), nullptr, 10);
                auto now = etg_print();
                for (auto& [k, v] : now) // (the numbers of a street go through the text of the file)
                    if (const auto it = was.find(k); it != was.end() && k.rfind("spline ", 0) == 0) {
                        const float a = etg_float(it->second), b = etg_float(v);
                        if (std::fabs(a - b) <= (std::max)(0.002f, std::fabs(a) * 1e-5f)) v = it->second;
                    }
                const auto d = etg_diff(was, now);
                etg_say("loaded_again", !was.empty() && d.empty(), d);
                return finish();
            }
            T.list = etg_make_list();
            T.home_x = camera.target_x;
            T.home_y = camera.target_y;
            if (T.list.empty()) {
                etg_say("place", false, "no ground under the camera");
                return finish();
            }
            log::info("edit_test suelo seed " + std::to_string(T.seed) + ", " + std::to_string(T.list.size()) + " actions, " +
                      std::to_string(terrain_fields.size()) + " tiles, " + std::to_string(cfg.global.ground_textures.size()) + " ground textures");
            for (auto& tf : terrain_fields) refresh_terrain_gpu_from_memory(tf); // (what each tile is drawn with, known from now on)
            // (a save first: the .map files as this editor writes them)
            for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y);
            for (const auto& t : world.tiles()) {
                const auto n = std::to_string(t.grid_x) + "," + std::to_string(t.grid_y);
                for (const auto& o : t.objects) T.files1["object " + std::to_string(o.id) + " in " + n] += 1;
                for (const auto& s : t.splines) T.files1["spline " + std::to_string(s.id) + " in " + n] += 1;
            }
            begin_save_job();
            T.phase = 1;
            return;
        }
        case 1:
            if (!settled()) return;
            {
                EditTestGround::Print now;
                for (const auto& t : world.tiles()) {
                    const auto n = std::to_string(t.grid_x) + "," + std::to_string(t.grid_y);
                    for (const auto& o : t.objects) now["object " + std::to_string(o.id) + " in " + n] += 1;
                    for (const auto& s : t.splines) now["spline " + std::to_string(s.id) + " in " + n] += 1;
                }
                const auto d = etg_diff(T.files1, now);
                etg_say("first save keeps all", d.empty(), d);
            }
            T.files0 = etg_files();
            T.at = 0;
            begin(T.list[0]);
            T.phase = 10;
            return;
        // -- each action by itself -------------------------------------------------------------------------------------
        case 10:
            if (!play()) return;
            T.wait = 0;
            T.phase = 11;
            return;
        case 11: {
            if (!settled()) return;
            T.after = etg_print();
            T.bytes = (std::max)(T.bytes, etg_stack_bytes());
            const auto changed = etg_diff(T.before, T.after);
            const auto steps = static_cast<long long>(undo_stack.size()) - static_cast<long long>(T.steps0);
            if (T.act.nothing) {
                etg_say(T.act.name, changed.empty() && steps == 0, changed + " steps " + std::to_string(steps));
            } else {
                etg_say(T.act.name + " does", !changed.empty(), "nothing changed");
                const auto other = etg_diff(T.before, T.after, T.act.may);
                etg_say(T.act.name + " only", other.empty(), other);
                etg_say(T.act.name + " one_step", steps == 1, "steps " + std::to_string(steps));
            }
            if (T.act.name == "vertex_border" || T.act.name == "raise_border") { // no gap between the tiles
                float gap = 0.f;
                for (const auto& p : terrain_fields)
                    for (const auto& q : terrain_fields)
                        if (std::fabs(q.rel_x - p.rel_x - p.size_m) < 1.f && std::fabs(q.rel_y - p.rel_y) < 1.f && p.heights_base.size() == 3721 && q.heights_base.size() == 3721)
                            for (int i = 0; i < 61; ++i)
                                gap = (std::max)(gap, std::fabs(p.heights_base[static_cast<std::size_t>(i * 61 + 60)] - q.heights_base[static_cast<std::size_t>(i * 61)]));
                        else if (std::fabs(q.rel_y - p.rel_y - p.size_m) < 1.f && std::fabs(q.rel_x - p.rel_x) < 1.f && p.heights_base.size() == 3721 && q.heights_base.size() == 3721)
                            for (int i = 0; i < 61; ++i)
                                gap = (std::max)(gap, std::fabs(p.heights_base[static_cast<std::size_t>(60 * 61 + i)] - q.heights_base[static_cast<std::size_t>(i)]));
                etg_say(T.act.name + " no_gap", gap < 0.02f, std::to_string(gap) + " m");
            }
            if (T.act.nothing || steps < 1) {
                T.phase = 14;
                return;
            }
            T.reps = 0;
            step(-1);
            T.phase = 12;
            return;
        }
        case 12:
        case 13: {
            if (!settled()) return;
            const bool undone = T.phase == 12;
            const auto d = etg_diff(undone ? T.before : T.after, etg_print());
            if (!d.empty() || T.reps == 9) etg_say(T.act.name + (undone ? " undo " : " redo ") + std::to_string(T.reps + 1), d.empty(), d);
            if (!undone && ++T.reps >= 10) {
                T.phase = 14;
                return;
            }
            step(undone ? 1 : -1);
            T.phase = undone ? 13 : 12;
            return;
        }
        case 14:
            if (!settled()) return;
            if (++T.at < T.list.size()) {
                begin(T.list[T.at]);
                T.phase = 10;
                return;
            }
            // -- undone in the middle of a stroke ----------------------------------------------------------------------
            T.at = 0;
            begin(T.list[0]);
            T.act.frames = 60;
            T.phase = 20;
            return;
        case 20:
            if (T.held == 30) step(-1); // (the button still down: nothing more may be painted until it is up)
            if (!play()) return;
            T.wait = 0;
            T.phase = 21;
            return;
        case 21: {
            if (!settled()) return;
            const auto d = etg_diff(T.before, etg_print());
            etg_say("undo_in_stroke", d.empty(), d);
            // -- the random part: the map after each step is kept --------------------------------------------------------
            T.trail = {etg_print()};
            clear_undo("edit_test");
            T.extra = 0;
            begin(random_act());
            T.phase = 30;
            return;
        }
        case 30:
            if (!play()) return;
            T.wait = 0;
            T.phase = 31;
            return;
        case 31: {
            if (!settled()) return;
            const auto now = etg_print();
            const auto d = etg_diff(T.trail.back(), now);
            const auto steps = undo_stack.size();
            T.bytes = (std::max)(T.bytes, etg_stack_bytes());
            if (T.act.nothing && !d.empty()) etg_say("random " + T.act.name, false, d);
            if (!d.empty()) {
                if (undo_stack.empty() || !redo_stack.empty()) etg_say("random " + T.act.name, false, "changed " + d + " with no step");
                T.trail.push_back(now);
                if (T.trail.size() > kMaxUndo + 1) T.trail.erase(T.trail.begin());
            }
            if (steps + 1 != T.trail.size()) {
                etg_say("random " + T.act.name, false, "steps " + std::to_string(steps) + ", changes " + std::to_string(T.trail.size() - 1));
                clear_undo("edit_test"); // (counted anew, so one fault is not told a hundred times)
                T.trail = {now};
            }
            if (++T.extra < 200) {
                begin(random_act());
                T.phase = 30;
                return;
            }
            etg_say("random 200 actions", true);
            T.back = static_cast<int>(T.trail.size()) - 1;
            step(-1);
            T.reps = 0;
            T.phase = 32;
            return;
        }
        case 32: // all undone, and 20 more; then all redone, and 20 more
        case 33: {
            if (!settled()) return;
            const bool undo = T.phase == 32;
            const int last = static_cast<int>(T.trail.size()) - 1;
            if (undo ? T.back > 0 : T.back < last) T.back += undo ? -1 : 1;
            else ++T.reps;
            const auto d = etg_diff(T.trail[static_cast<std::size_t>(T.back)], etg_print());
            if (!d.empty()) etg_say(std::string(undo ? "undo_all " : "redo_all ") + std::to_string(T.back), false, d);
            if (T.reps < 20) {
                step(undo ? -1 : 1);
                return;
            }
            etg_say(undo ? "undo_all and 20 more" : "redo_all and 20 more", undo ? undo_stack.empty() : redo_stack.empty(), "the stack is not empty");
            T.reps = 0;
            if (undo) {
                step(1);
                T.phase = 33;
            } else {
                T.phase = 34;
            }
            return;
        }
        case 34: // one after the other without waiting: half of them back, some again
            ++T.reps;
            if (T.reps <= last_quick) step(-1);
            else if (T.reps <= last_quick + 5) step(1);
            else {
                T.wait = 0;
                T.phase = 35;
            }
            return;
        case 35: {
            if (!settled()) return;
            const int at = static_cast<int>(undo_stack.size());
            const auto d = at < static_cast<int>(T.trail.size()) ? etg_diff(T.trail[static_cast<std::size_t>(at)], etg_print()) : "steps " + std::to_string(at);
            etg_say("quick undo and redo", d.empty(), d);
            begin(T.list[1]);
            T.phase = 36;
            return;
        }
        case 36:
            if (!play()) return;
            T.wait = 0;
            T.phase = 37;
            return;
        case 37:
            if (!settled()) return;
            etg_say("new action ends redo", redo_stack.empty(), std::to_string(redo_stack.size()) + " steps to redo left");
            // -- saved, undone, saved: the files as they were --------------------------------------------------------------
            clear_undo("edit_test");
            for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y);
            begin_save_job();
            T.wait = 0;
            T.phase = 40;
            return;
        case 40:
            if (!settled()) return;
            T.files0 = etg_files();
            T.before = etg_print();
            T.trail = {T.before};
            T.extra = 0;
            {
                const auto keep = T.before;
                begin(T.list[0]);
                T.before = keep;
            }
            T.phase = 41;
            return;
        case 41:
            if (!play()) return;
            T.wait = 0;
            T.phase = 42;
            return;
        case 42:
            if (!settled()) return;
            if (++T.extra < static_cast<int>(T.list.size()) && undo_stack.size() + 1 < kMaxUndo) {
                begin(T.list[static_cast<std::size_t>(T.extra)]);
                T.phase = 41;
                return;
            }
            T.after = etg_print();
            begin_save_job();
            T.wait = 0;
            T.phase = 43;
            return;
        case 43: {
            if (!settled()) return;
            T.files1 = etg_files();
            etg_say("save writes", !etg_diff(T.files0, T.files1).empty(), "no file changed");
            std::string off;
            for (const auto& tf : terrain_fields)
                if (const auto h = editor::load_terrain_heights(etg_map(tf.grid_x, tf.grid_y)); !h || *h != tf.heights_base) off += " " + std::to_string(tf.grid_x) + "," + std::to_string(tf.grid_y);
            etg_say("save heights", off.empty(), "not in the file:" + off);
            step(-1);
            T.phase = 44;
            return;
        }
        case 44: {
            if (!settled()) return;
            if (!undo_stack.empty()) return step(-1);
            const auto d = etg_diff(T.trail.front(), etg_print(), {"texture ", "picture ", "drawn "}); // (an empty mask may stay: the picture is made all the same)
            etg_say("undo_all after save", d.empty(), d);
            begin_save_job();
            T.wait = 0;
            T.phase = 45;
            return;
        }
        case 45: {
            if (!settled()) return;
            const auto d = etg_diff(T.files0, etg_files());
            etg_say("save after undo_all", d.empty(), d);
            step(1);
            T.phase = 46;
            return;
        }
        case 46: {
            if (!settled()) return;
            if (!redo_stack.empty()) return step(1);
            const auto d = etg_diff(T.after, etg_print());
            etg_say("redo_all after save", d.empty(), d);
            begin_save_job();
            T.wait = 0;
            T.phase = 47;
            return;
        }
        case 47: {
            if (!settled()) return;
            const auto d = etg_diff(T.files1, etg_files());
            etg_say("save after redo_all", d.empty(), d);
            if (const char* e = std::getenv("FEDITOR_EDIT_HUELLA"); e && *e) {
                std::ofstream f(e, std::ios::binary);
                for (const auto& [k, v] : etg_print()) f << v << '\t' << k << '\n';
            }
            return finish();
        }
        default: return;
        }
    };
